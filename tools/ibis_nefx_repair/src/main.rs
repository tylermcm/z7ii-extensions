#![cfg_attr(windows, windows_subsystem = "windows")]

mod repair;

use std::path::{Path, PathBuf};

fn use_chinese() -> bool {
    cfg!(windows) || std::env::var("Z7II_TOOLS_LANG").as_deref() == Ok("zh-Hans")
}

fn label(chinese: &'static str, english: &'static str) -> &'static str {
    if use_chinese() { chinese } else { english }
}

fn failure(path: &Path, error: &std::io::Error) -> String {
    format!("{}  {}\n  {error}", label("失败", "Failed"), path.display())
}

enum Update {
    Status(String),
    Log(String),
    Done(String),
}

fn process(paths: Vec<PathBuf>, update: impl Fn(Update)) -> bool {
    let mut sources = Vec::new();
    let mut failed = 0;
    for path in paths {
        match repair::source_files(&path) {
            Ok(files) if files.is_empty() => {
                failed += 1;
                let message = if use_chinese() {
                    format!("失败  {}\n  文件夹中没有可处理的 NEFX", path.display())
                } else {
                    format!("No NEFX files in {}", path.display())
                };
                update(Update::Log(message));
            }
            Ok(files) => sources.extend(files),
            Err(error) => {
                failed += 1;
                update(Update::Log(failure(&path, &error)));
            }
        }
    }

    let mut created = 0;
    let mut compatible = 0;
    let total = sources.len();
    for (index, source) in sources.into_iter().enumerate() {
        update(Update::Status(format!(
            "{} {}/{total}…",
            label("正在处理", "Checking"),
            index + 1
        )));
        let result = match repair::repair(&source) {
            Ok(Some(output)) => {
                created += 1;
                format!("{}  {}", label("已生成", "Saved"), output.display())
            }
            Ok(None) => {
                compatible += 1;
                format!(
                    "{}  {}",
                    label("已兼容", "Already compatible"),
                    source.display()
                )
            }
            Err(error) => {
                failed += 1;
                failure(&source, &error)
            }
        };
        update(Update::Log(result));
    }
    update(Update::Done(if use_chinese() {
        format!("完成  ·  已生成 {created}  ·  已兼容 {compatible}  ·  失败 {failed}")
    } else {
        format!("{created} saved, {compatible} already compatible, {failed} failed")
    }));
    failed == 0
}

#[cfg(windows)]
mod gui;

#[cfg(windows)]
fn main() {
    gui::start();
}

#[cfg(not(windows))]
fn main() -> std::process::ExitCode {
    use std::process::ExitCode;
    const USAGE: &str = "Usage: ibis-nefx-repair FILE.NEFX|FOLDER ...\nWrite _NX_compatible.NEFX copies of affected legacy NX Studio merges.";
    let paths: Vec<_> = std::env::args_os().skip(1).map(PathBuf::from).collect();
    if paths.len() == 1 && matches!(paths[0].to_str(), Some("-h" | "--help")) {
        println!("{USAGE}");
        return ExitCode::SUCCESS;
    }
    if paths.is_empty() {
        eprintln!("{USAGE}");
        return ExitCode::FAILURE;
    }
    let success = process(paths, |update| match update {
        Update::Status(message) => eprintln!("{message}"),
        Update::Log(message) | Update::Done(message) => println!("{message}"),
    });
    if success {
        ExitCode::SUCCESS
    } else {
        ExitCode::FAILURE
    }
}

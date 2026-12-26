#![cfg_attr(windows, windows_subsystem = "windows")]

mod fit;
use std::{io::Write, path::Path};

fn use_chinese() -> bool {
    cfg!(windows) || std::env::var("Z7II_TOOLS_LANG").as_deref() == Ok("zh-Hans")
}

fn export(input: &Path, destination: &Path) -> Result<String, String> {
    let output = destination.with_extension("LUT");
    let stem = output.file_stem().and_then(|s| s.to_str()).unwrap_or("");
    if stem.trim().is_empty()
        || stem.len() > 19
        || !stem
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b" -_".contains(&b))
    {
        return Err(if use_chinese() {
            "输出名称请用 1–19 个英文字母、数字、空格、短横线或下划线"
        } else {
            "Use 1–19 ASCII letters, digits, spaces, hyphens or underscores for the LUT name."
        }
        .into());
    }
    let companion = output.with_extension("Y3D");
    for path in [&output, &companion] {
        if path.try_exists().map_err(|e| e.to_string())? {
            let message = if use_chinese() {
                "文件已存在"
            } else {
                "File already exists"
            };
            return Err(format!("{message}  {}", path.display()));
        }
    }
    let text = std::fs::read_to_string(input).map_err(|e| format!("读取 .cube 失败，{e}"))?;
    let (preview, table) = fit::convert(&text)?;
    let dir = output
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(Path::new("."));
    let save = |path: &Path, bytes: &[u8]| -> Result<(), String> {
        let mut file = tempfile::NamedTempFile::new_in(dir).map_err(|e| e.to_string())?;
        file.write_all(bytes)
            .and_then(|_| file.as_file().sync_all())
            .map_err(|e| e.to_string())?;
        file.persist_noclobber(path)
            .map_err(|e| format!("无法保存 {}，{}", path.display(), e.error))?;
        Ok(())
    };
    save(&companion, &table)?;
    if let Err(error) = save(&output, &preview) {
        std::fs::remove_file(&companion).map_err(|e| format!("{error}。清理 Y3D 失败，{e}"))?;
        return Err(error);
    }
    if !use_chinese() {
        let format = String::from_utf8_lossy(&table[..4]);
        return Ok(format!(
            "Saved {} and {} ({format}). Copy both files to LUT/ on the module card.",
            output.display(),
            companion.display()
        ));
    }
    let note = if &table[..4] == b"Y3D4" {
        "Y3D4 未压缩表为 48 MiB，需要 v0.39.0 或更新的配套主、副模块。"
    } else if &table[..4] == b"Y3D3" {
        "Y3D3 需要 v0.39.0 或更新的配套主、副模块。"
    } else {
        "Y3D2 格式。"
    };
    Ok(format!(
        "已导出 {stem}.LUT 和 {stem}.Y3D。{note}请一起放入模块卡根目录的 LUT 文件夹并重启。"
    ))
}

#[cfg(windows)]
mod gui;

#[cfg(windows)]
fn main() {
    gui::start();
}

#[cfg(not(windows))]
fn main() -> std::process::ExitCode {
    use std::{path::PathBuf, process::ExitCode};
    const USAGE: &str = "Usage: cube-to-lut INPUT.cube OUTPUT.LUT\nGenerate a matching .LUT and .Y3D pair from an SDR 3D Cube.";
    let args: Vec<_> = std::env::args_os().skip(1).map(PathBuf::from).collect();
    if args.len() == 1 && matches!(args[0].to_str(), Some("-h" | "--help")) {
        println!("{USAGE}");
        return ExitCode::SUCCESS;
    }
    let [source, output] = args.as_slice() else {
        eprintln!("{USAGE}");
        return ExitCode::FAILURE;
    };
    if !output
        .extension()
        .is_some_and(|ext| ext.eq_ignore_ascii_case("lut"))
    {
        eprintln!("Output path must end in .LUT");
        return ExitCode::FAILURE;
    }
    match export(source, output) {
        Ok(message) => {
            println!("{message}");
            ExitCode::SUCCESS
        }
        Err(error) => {
            if use_chinese() {
                eprintln!("无法转换 Cube 文件。{error}");
            } else {
                eprintln!("Could not convert the Cube. {error}");
            }
            ExitCode::FAILURE
        }
    }
}

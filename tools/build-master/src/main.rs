#![cfg_attr(all(windows, not(debug_assertions)), windows_subsystem = "windows")]

#[cfg(windows)]
mod ui;

#[cfg(windows)]
fn main() {
    if let Err(error) = ui::run() {
        ui::startup_error(&error);
    }
}

#[cfg(not(windows))]
fn main() -> std::process::ExitCode {
    use build_master::{firmware, language::Language};
    use std::{path::PathBuf, process::ExitCode};

    const USAGE: &str = "Usage: build-master Z7_2_0170.bin OUTPUT.bin\nBuild the 1.70-r5.1 host and OUTPUT.bin.json from original Z 7II C 1.70 firmware.";
    let args: Vec<_> = std::env::args_os().skip(1).map(PathBuf::from).collect();
    if args.len() == 1 && matches!(args[0].to_str(), Some("-h" | "--help")) {
        println!("{USAGE}");
        return ExitCode::SUCCESS;
    }
    let [input, output] = args.as_slice() else {
        eprintln!("{USAGE}");
        return ExitCode::FAILURE;
    };
    let language = if std::env::var("Z7II_TOOLS_LANG").as_deref() == Ok("zh-Hans") {
        Language::Chinese
    } else {
        Language::system()
    };
    match firmware::build(input, output, |stage| {
        eprintln!("{}", language.stage(stage))
    }) {
        Ok(report) => {
            println!("{}", language.success(&report));
            ExitCode::SUCCESS
        }
        Err(error) => {
            eprintln!("{}", language.error(&error));
            ExitCode::FAILURE
        }
    }
}

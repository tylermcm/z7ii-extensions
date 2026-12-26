#![cfg_attr(windows, windows_subsystem = "windows")]

mod dng;
mod mov;
mod zrv;

#[cfg(windows)]
mod gui;

#[cfg(windows)]
fn main() {
    gui::start();
}

#[cfg(not(windows))]
mod cli;

#[cfg(not(windows))]
fn main() -> std::process::ExitCode {
    match cli::run() {
        Ok(()) => std::process::ExitCode::SUCCESS,
        Err(error) => {
            let label = if cli::use_chinese() {
                "ZRV 错误"
            } else {
                "ZRV error"
            };
            eprintln!("{label}: {error}");
            std::process::ExitCode::FAILURE
        }
    }
}

use anyhow::{Context, Result, bail, ensure};
use parsek_nefx::{Language, Options, Update, calculate_alignment, merge};
use std::env;
use std::path::PathBuf;
use std::process::ExitCode;

const USAGE: &str =
    "Usage: parsek-nefx -o OUTPUT.NEFX [--reference-motion] [--correct-ca] FRAME1.NEF FRAME2.NEF ...
       parsek-nefx --calculate-only FRAME1.NEF FRAME2.NEF ...

Merge 4, 8, 16 or 32 full-size Nikon Z7 II 14-bit NEFs of the same scene.
Inputs may be uncompressed or lossless compressed. The first frame anchors the result.
4/8 frames produce 8256 × 5504. 16/32 frames produce 16512 × 11008.
--calculate-only     Report alignment of 2 to 32 frames without writing a file.
--reference-motion   Favor raw values from the first frame in moving areas.
--correct-ca         Correct lateral chromatic aberration using the lens profile.";

fn run(language: Language) -> Result<()> {
    let mut args = env::args_os().skip(1);
    let mut files = Vec::new();
    let mut output = None;
    let mut calculate = false;
    let mut options = Options::default();
    while let Some(arg) = args.next() {
        match arg.to_str() {
            Some("-h" | "--help") => {
                println!("{USAGE}");
                return Ok(());
            }
            Some("-o" | "--output") => {
                ensure!(output.is_none(), "specify the output only once");
                output = Some(PathBuf::from(args.next().context("missing output path")?));
            }
            Some("--calculate-only") => calculate = true,
            Some("--reference-motion") => options.reference_motion = true,
            Some("--correct-ca") => options.correct_ca = true,
            Some("--") => {
                files.extend(args.map(PathBuf::from));
                break;
            }
            Some(value) if value.starts_with('-') => bail!("unknown option {value}"),
            _ => files.push(PathBuf::from(arg)),
        }
    }
    let report = |update| match update {
        Update::Status(_, message) | Update::Log(message) => eprintln!("{message}"),
    };
    if calculate {
        ensure!(
            output.is_none() && !options.reference_motion && !options.correct_ca,
            "--calculate-only does not take output or merge options"
        );
        return calculate_alignment(&files, language, report);
    }
    let output = output.context("specify -o OUTPUT.NEFX")?;
    merge(&files, &output, options, language, report)
}

fn main() -> ExitCode {
    let language = if env::var("Z7II_TOOLS_LANG").as_deref() == Ok("zh-Hans") {
        Language::Chinese
    } else {
        Language::English
    };
    match run(language) {
        Ok(()) => ExitCode::SUCCESS,
        Err(error) => {
            let label = match language {
                Language::Chinese => "错误",
                Language::English => "Error",
            };
            eprintln!("{label}: {error:#}");
            ExitCode::FAILURE
        }
    }
}

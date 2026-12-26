use crate::dng::{self, MissingFrame, Report};
use crate::zrv::ClipSequence;
use serde_json::json;
use std::io;
use std::path::{Path, PathBuf};
use std::sync::atomic::AtomicBool;

const USAGE: &str = "Usage: zrv-cinemadng [OPTIONS] -o FOLDER INPUT.ZRV
       zrv-cinemadng --info [--movie VIDEO] INPUT.ZRV

Open the first segment to join the recording, or a .Z00 etc. to export one part.
--info                 Print clip metadata as JSON without writing files
--details              Write only the detailed source frame CSV
--report               Write only timeout or synchronized frame reports
--movie VIDEO          Align output to a same-name MOV or MP4
--black-level N        Override the recorded level (0–4094, fallback 256)
--missing previous|black    Override the camera's timeout setting";

static CANCELLED: AtomicBool = AtomicBool::new(false);

pub fn use_chinese() -> bool {
    std::env::var("Z7II_TOOLS_LANG").as_deref() == Ok("zh-Hans")
}

#[cfg(target_os = "macos")]
extern "C" fn interrupt(_: libc::c_int) {
    CANCELLED.store(true, std::sync::atomic::Ordering::Relaxed);
}

fn inspect(source: &Path, movie: Option<&Path>) -> io::Result<()> {
    let sequence = ClipSequence::open(source)?;
    let info = sequence.info;
    let sound = match info.audio {
        Some(track) if track.status == 0 => "Stereo PCM",
        Some(track) if track.has_samples() => "Partial PCM",
        _ => "No audio",
    };
    let mut result = json!({
        "width": info.width, "height": info.height, "fps": info.fps(),
        "frames": info.frames, "parts": sequence.part_count(), "audio": sound,
        "blackLevel": info.black_level, "preferBlack": info.prefer_black,
        "dropped": info.dropped_frames,
        "hasReport": info.tracks_dropped_frames || info.dropped_frames > 0,
        "supportsMovie": source.extension().is_some_and(|e| e.eq_ignore_ascii_case("zrv"))
            && sequence.movie_positions(None).is_ok(),
        "end": info.end, "endLabel": info.end_label(),
    });
    if let Some(path) = movie {
        let (positions, total) = dng::movie_timeline(&sequence, source, path)?;
        let counts = sequence.movie_frame_counts(&positions, total);
        result["movie"] = json!({
            "frames": total, "timeouts": counts.timeout,
            "sync": counts.sync, "unknown": counts.unknown
        });
    }
    println!("{result}");
    Ok(())
}

fn invalid(reason: &str) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidInput, reason)
}

pub fn run() -> io::Result<()> {
    let chinese = use_chinese();
    let saved = if chinese { "已保存" } else { "Saved" };
    let mut args = std::env::args_os().skip(1);
    let (mut input, mut folder, mut movie) = (None, None, None);
    let (mut black, mut missing) = (None, None);
    let (mut info, mut report, mut details) = (false, false, false);
    while let Some(arg) = args.next() {
        let mut value = || args.next().ok_or_else(|| invalid("Missing option value"));
        match arg.to_str() {
            Some("-h" | "--help") => {
                println!("{USAGE}");
                return Ok(());
            }
            Some("--info") => info = true,
            Some("--report") => report = true,
            Some("--details") => details = true,
            Some("-o" | "--output") if folder.is_none() => folder = Some(PathBuf::from(value()?)),
            Some("--movie") if movie.is_none() => movie = Some(PathBuf::from(value()?)),
            Some("--black-level") if black.is_none() => {
                black = Some(
                    value()?
                        .to_string_lossy()
                        .parse::<u16>()
                        .ok()
                        .filter(|&n| u32::from(n) < dng::WHITE_LEVEL)
                        .ok_or_else(|| invalid("Black level must be 0–4094"))?,
                );
            }
            Some("--missing") if missing.is_none() => {
                missing = Some(match value()?.to_str() {
                    Some("previous") => MissingFrame::Previous,
                    Some("black") => MissingFrame::Black,
                    _ => return Err(invalid("Use --missing previous or --missing black")),
                });
            }
            Some(option) if option.starts_with('-') => return Err(invalid(USAGE)),
            _ if input.is_none() => input = Some(PathBuf::from(arg)),
            _ => return Err(invalid(USAGE)),
        }
    }
    let source = input.as_deref().ok_or_else(|| invalid(USAGE))?;
    let movie = movie.as_deref();
    if (info && (report || details || folder.is_some()))
        || (details && (report || movie.is_some()))
        || ((info || report || details) && (missing.is_some() || black.is_some()))
    {
        return Err(invalid(USAGE));
    }
    if movie.is_some()
        && !source
            .extension()
            .is_some_and(|e| e.eq_ignore_ascii_case("zrv"))
    {
        return Err(invalid(if chinese {
            "同步视频时请选择首段 .ZRV 文件"
        } else {
            "Movie sync requires the first .ZRV segment"
        }));
    }
    if info {
        return inspect(source, movie);
    }
    let folder = folder.as_deref().ok_or_else(|| invalid(USAGE))?;
    if report || details {
        let (path, report) =
            dng::write_frame_report(source, folder, movie, details)?.ok_or_else(|| {
                invalid(if chinese {
                    "此视频没有超时记录"
                } else {
                    "This clip has no timeout records"
                })
            })?;
        match report {
            Report::Details(n) if chinese => println!("{n} 帧"),
            Report::Dropped(n) if chinese => println!("{n} 帧超时"),
            Report::Movie(n) if chinese => println!(
                "{} 帧超时，{} 个同步帧，{} 帧未分类",
                n.timeout, n.sync, n.unknown
            ),
            Report::Details(n) => println!("{n} frames"),
            Report::Dropped(n) => println!("{n} timeouts"),
            Report::Movie(n) => println!(
                "{} timeouts, {} sync frames, {} unclassified",
                n.timeout, n.sync, n.unknown
            ),
        }
        println!("{saved} {}", path.display());
        return Ok(());
    }
    // The Mac app sends SIGINT. Let the exporter unwind and discard staging files.
    #[cfg(target_os = "macos")]
    unsafe {
        // SAFETY: interrupt has the C signal handler ABI and only sets an atomic flag.
        if libc::signal(libc::SIGINT, interrupt as *const () as libc::sighandler_t) == libc::SIG_ERR
        {
            return Err(io::Error::last_os_error());
        }
    }
    let output = dng::export(
        source,
        folder,
        black,
        missing,
        movie,
        &CANCELLED,
        |done, total| {
            if done % 8 == 0 || done == total {
                let label = if chinese { "正在导出帧" } else { "Frames" };
                eprintln!("{label} {done}/{total}");
            }
        },
    )?;
    println!("{saved} {}", output.display());
    Ok(())
}

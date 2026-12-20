#![windows_subsystem = "windows"]
mod fit;
use native_windows_gui as nwg;
use std::{io::Write, path::Path};

fn export(source: &str, destination: &str) -> Result<String, String> {
    let input = Path::new(source.trim());
    let output = Path::new(destination.trim()).with_extension("LUT");
    let stem = output.file_stem().and_then(|s| s.to_str()).unwrap_or("");
    if stem.trim().is_empty()
        || stem.len() > 19
        || !stem
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b" -_".contains(&b))
    {
        return Err("输出名称请用 1–19 个英文字母、数字、空格、短横线或下划线".into());
    }
    let text = std::fs::read_to_string(input).map_err(|e| format!("读取 .cube 失败，{e}"))?;
    let (preview, table) = fit::convert(&text)?;
    let dir = output
        .parent()
        .filter(|p| !p.as_os_str().is_empty())
        .unwrap_or(Path::new("."));
    let companion = output.with_extension("Y3D");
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

fn run() -> Result<(), nwg::NwgError> {
    nwg::init()?;
    nwg::Font::set_global_family("Microsoft YaHei UI")?;
    let mut window = nwg::Window::default();
    nwg::Window::builder()
        .title("Z 7II   ·   L 槽转换器")
        .size((580, 315))
        .center(true)
        .flags(nwg::WindowFlags::WINDOW | nwg::WindowFlags::VISIBLE)
        .build(&mut window)?;
    let mut labels = Vec::new();
    for (text, y) in [
        ("输入   ·   SDR 3D Cube", 16),
        ("输出   ·   .LUT + .Y3D", 90),
        ("原始配方 · 固定 100% 强度", 180),
    ] {
        let mut label = nwg::Label::default();
        nwg::Label::builder()
            .parent(&window)
            .text(text)
            .position((20, y))
            .size((250, 24))
            .build(&mut label)?;
        labels.push(label);
    }
    let field = |x, y, width, initial: &str| -> Result<nwg::TextInput, nwg::NwgError> {
        let mut input = nwg::TextInput::default();
        nwg::TextInput::builder()
            .parent(&window)
            .position((x, y))
            .size((width, 30))
            .text(initial)
            .build(&mut input)?;
        Ok(input)
    };
    let source = field(20, 44, 425, "")?;
    let output = field(20, 118, 425, "")?;
    let button = |x, y, w, text: &str| -> Result<nwg::Button, nwg::NwgError> {
        let mut control = nwg::Button::default();
        nwg::Button::builder()
            .parent(&window)
            .position((x, y))
            .size((w, 32))
            .text(text)
            .build(&mut control)?;
        Ok(control)
    };
    let open = button(455, 43, 105, "选择文件…")?;
    let folder = button(455, 117, 105, "选择目录…")?;
    let save = button(393, 175, 167, "生成 .LUT + .Y3D")?;
    let mut status = nwg::Label::default();
    nwg::Label::builder()
        .parent(&window)
        .position((20, 228))
        .size((540, 76))
        .text("照片 3D LUT · 中性基底预览 + 256³ JPEG。同名文件需一起复制。")
        .build(&mut status)?;
    let mut load = nwg::FileDialog::default();
    nwg::FileDialog::builder()
        .action(nwg::FileDialogAction::Open)
        .filters("3D LUT(*.cube)")
        .build(&mut load)?;
    let mut directory = nwg::FileDialog::default();
    nwg::FileDialog::builder()
        .action(nwg::FileDialogAction::OpenDirectory)
        .build(&mut directory)?;
    let parent = window.handle;
    let handler = nwg::full_bind_event_handler(&parent, move |event, _, handle| {
        if event == nwg::Event::OnWindowClose {
            nwg::stop_thread_dispatch();
        }
        if event != nwg::Event::OnButtonClick {
            return;
        }
        if handle == open && load.run(Some(&window)) {
            if let Ok(path) = load.get_selected_item() {
                let path = Path::new(&path);
                source.set_text(&path.to_string_lossy());
                let stem = path.file_stem().unwrap_or_default().to_string_lossy();
                let short: String = stem
                    .chars()
                    .filter(|c| c.is_ascii_alphanumeric() || " -_".contains(*c))
                    .take(19)
                    .collect();
                let name = if short.trim().is_empty() {
                    "COLOR"
                } else {
                    short.trim()
                };
                output.set_text(&path.with_file_name(format!("{name}.LUT")).to_string_lossy());
                status.set_text("确认输出名称后点击生成。已有文件会保留。");
            }
        } else if handle == folder && directory.run(Some(&window)) {
            if let Ok(dir) = directory.get_selected_item() {
                let current = output.text();
                let name = Path::new(&current)
                    .file_name()
                    .unwrap_or("COLOR.LUT".as_ref());
                output.set_text(&Path::new(&dir).join(name).to_string_lossy());
            }
        } else if handle == save {
            let message = export(&source.text(), &output.text())
                .unwrap_or_else(|error| format!("转换失败，{error}"));
            status.set_text(&message);
        }
    });
    nwg::dispatch_thread_events();
    nwg::unbind_event_handler(&handler);
    Ok(())
}

fn main() {
    if let Err(e) = run() {
        nwg::modal_error_message(nwg::ControlHandle::NoHandle, "启动失败", &e.to_string());
    }
}

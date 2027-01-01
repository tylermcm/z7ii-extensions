"""Boot switches for the main image. Keep IDs stable across menu and link order changes."""

REQUIRED = ("module_menu", "firmware_info", "diagnostics")

# ID in MODULES.CFG (1..96), feature names without z72_, English, Simplified and Traditional Chinese.
# Keep shared editors, callbacks and their providers in the same registration group.
MODULES = (
    (1, "hplus", "H+ speed boost", "H+ 提速", "H+ 提速"),
    (2, "pre_capture", "Pre-capture", "预拍摄", "預拍攝"),
    (3, "pixel_shift pixel_merge merge_link dng_playback", "Pixel shift and merge", "像素位移与合成", "像素位移與合成"),
    (4, "trap_focus", "Trap focus", "合焦拍摄", "合焦拍攝"),
    (39, "auto_capture", "Auto capture", "自动拍摄", "自動拍攝"),
    (5, "self_timer_lamp", "Self-timer lamp", "自拍指示灯", "自拍指示燈"),
    (6, "shoulder_countdown", "Control panel countdown", "控制面板倒计时", "控制面板倒計時"),
    (7, "shutter_sound", "Shutter sound", "快门声音", "快門聲音"),
    (8, "starlight_view", "Starlight view", "星光视图", "星光檢視"),
    (9, "composition_reference", "Composition reference", "构图参考", "構圖參考"),
    (10, "flexible_color", "Flexible Color and 3D LUT", "灵活颜色与 3D LUT", "彈性顏色與 3D LUT"),
    (40, "film_simulation", "Film simulation", "胶片模拟", "軟片模擬"),
    (41, "soft_glow", "Soft glow", "柔光", "柔光"),
    (42, "skin_softening", "Skin softening", "皮肤柔和", "皮膚柔和"),
    (43, "date_stamp", "Date stamp", "日期水印", "日期浮水印"),
    (44, "photo_xpan", "XPAN and photo crop", "XPAN 与照片裁切", "XPAN 與相片裁切"),
    (45, "digital_teleconverter", "Digital teleconverter", "数码增距镜", "數碼增距鏡"),
    (11, "photo_orientation", "Photo orientation", "照片方向", "相片方向"),
    (12, "lens_exif", "Lens brand in Exif", "补写镜头 Exif", "補寫鏡頭 Exif"),
    (13, "non_cpu_focus", "Non-CPU lens focus assist", "非 CPU 镜头合焦辅助", "非 CPU 鏡頭合焦輔助"),
    (68, "non_cpu_lens", "Non-CPU custom focal length", "非 CPU 镜头自定义焦距", "非 CPU 鏡頭自訂焦距"),
    (14, "afc_feedback", "AF-C focus feedback", "AF-C 合焦提示", "AF-C 合焦提示"),
    (15, "afc_tracking", "AF-C tracking", "追焦优化", "追焦最佳化"),
    (16, "subject_tracking tracking_reacquire", "Subject tracking", "主体追焦", "主體追焦"),
    (17, "subject_shield", "Subject occlusion guard", "主体识别防遮挡", "主體辨識防遮擋"),
    (18, "dynamic_area_af", "Dynamic-area AF", "动态区域 AF", "動態區域 AF"),
    (19, "f2_controls af_area_shortcut af_toggle", "f2 controls", "f2 自定义控制", "f2 自訂控制"),
    (48, "screenshots", "Screenshots", "截屏", "截圖"),
    (49, "custom_wide_af movie_wide", "Custom wide-area AF", "自定义宽区域 AF", "自訂寬區域 AF"),
    (50, "subject_boxes", "Subject boxes", "多主体识别框", "多主體辨識框"),
    (51, "g2_controls", "g2 and movie AF", "g2 与视频 AF", "g2 與短片 AF"),
    (20, "people_af", "Enhanced face detection", "增强人脸识别", "增強人臉辨識"),
    (21, "pet_af", "Enhanced animal detection", "增强动物识别", "增強動物辨識"),
    # These subjects need private Chinese glyphs which disappear when unregistered.
    (22, "bird_af", "Bird AF", "Bird AF", "Bird AF"),
    (23, "aircraft_af", "Aircraft AF", "Aircraft AF", "Aircraft AF"),
    (24, "vehicle_af", "Vehicle AF", "Vehicle AF", "Vehicle AF"),
    (66, "unified_af", "Auto detection AF", "自动识别 AF", "自動識別 AF"),
    (25, "usb_af", "USB external AF", "USB 外部 AF", "USB 外部 AF"),
    (26, "movie_limit", "Extended recording time", "延长录像时间", "延長錄影時間"),
    (52, "movie_rotation", "Movie rotation", "视频方向", "短片方向"),
    (53, "slow_shutter", "Movie slow shutter", "视频慢门", "短片慢門"),
    (54, "open_gate open_gate_playback", "Open Gate", "Open Gate", "Open Gate"),
    (27, "movie_raw", "RAW video", "RAW 视频", "RAW 短片"),
    (28, "movie_nlog", "N-Log", "N-Log", "N-Log"),
    (29, "movie_bitrate", "Video bitrate", "视频码率", "短片位元率"),
    (30, "movie_record_countup", "Recording count-up timer", "录制正计时", "錄製正計時"),
    (31, "custom_disp custom_movie_disp ev_display framing_grid histogram_horizon new_horizon battery_percent focal_length",
     "Custom DISP and overlays", "自定义 DISP 与显示信息", "自訂 DISP 與顯示資訊"),
    (32, "photo_highlights", "Photo highlights", "照片亮部显示", "相片高光顯示"),
    (33, "focus_distance", "Focus distance", "对焦距离", "對焦距離"),
    (34, "inverted_playback", "Rotate inverted", "倒置回放", "倒置重播"),
    (35, "filtered_playback", "Filtered playback", "按条件播放", "按條件重播"),
    (36, "lcd_hold", "LCD and EVF hold", "保持 LCD 与取景器显示", "保持 LCD 與觀景器顯示"),
    (56, "iso_double_click", "Double-press ISO", "按两次 ISO 切换", "按兩次 ISO 切換"),
    (57, "burst_playback", "Burst playback", "连拍分组回放", "連拍分組重播"),
    (58, "portrait_display", "Portrait display", "自动旋转信息显示", "自動旋轉資訊顯示"),
    (59, "release_mode c_series_switch c_series", "Release mode", "释放模式", "快門釋放模式"),
    (60, "control_panel_battery", "Control panel battery", "控制面板电量", "控制面板電量"),
    (61, "menu_scroll", "Menu scrolling", "菜单滚动", "選單捲動"),
    (37, "wifi_settings", "Wi-Fi settings", "Wi-Fi 设定", "Wi-Fi 設定"),
    (62, "ftp_upload", "FTP upload", "FTP 上传", "FTP 上傳"),
    (63, "android_mta_send", "Android transfer", "Android 传输", "Android 傳輸"),
    (64, "browser_gallery", "Browser gallery", "浏览器相册", "瀏覽器相簿"),
)

# Shared services have no switch. Each runs once if any listed client is active.
# Keep the activation rules flat: services only reference user-selectable features.
SERVICES = {
    "photo_release": ("trap_focus", "auto_capture", "f2_controls"),
    "jpeg_pipeline": ("flexible_color", "film_simulation", "soft_glow", "skin_softening",
                      "date_stamp", "photo_xpan", "digital_teleconverter"),
    "photo_crop": ("photo_xpan", "digital_teleconverter"),
    "control_grid": ("f2_controls", "g2_controls"),
    "movie_af": ("g2_controls", "subject_boxes"),
    "af_subject_labels": ("f2_controls", "subject_tracking", "dynamic_area_af", "custom_wide_af",
                          "bird_af", "aircraft_af", "vehicle_af", "usb_af", "unified_af"),
    "wireless": ("wifi_settings", "ftp_upload", "android_mta_send", "browser_gallery"),
    # Double-press ISO, Portrait display and Control panel battery have rows of their own.
    "operation_improvements": ("lcd_hold", "menu_scroll", "release_mode", "burst_playback"),
    # Extends Nikon's Reset custom settings to the Custom Settings rows and the f2 functions.
    "custom_reset": ("trap_focus", "tracking_reacquire", "pre_capture", "photo_highlights", "composition_reference",
                     "custom_disp", "custom_movie_disp", "framing_grid", "iso_double_click", "f2_controls"),
}
# A missing prerequisite suspends the module without changing its saved preference.
REQUIRES_ANY = {"afc_tracking": ("bird_af", "aircraft_af")}

# Keep the parent bit when merging. Never reuse retired IDs 38, 46, 47, 55, 65.
# Earlier two-word records disabled whole groups. Preserve every member's choice.
SPLIT_FROM = {
    39: 4, **dict.fromkeys(range(40, 46), 10), **dict.fromkeys(range(48, 52), 19),
    **dict.fromkeys(range(52, 55), 26), **dict.fromkeys(range(56, 62), 36), **dict.fromkeys(range(62, 65), 37),
}


def write(directory, features):
    names = [name.removeprefix("z72_") for name in features]
    owners = dict.fromkeys((*REQUIRED, *SERVICES), 0)
    ids = set()
    for number, members, *_ in MODULES:
        if not 1 <= number <= 96 or number in ids or not members.split():
            raise ValueError(f"Invalid or repeated module ID: {number}")
        ids.add(number)
        for name in members.split():
            if name in owners:
                raise ValueError(f"Feature registered twice: {name}")
            owners[name] = number
    if owners.keys() != set(names):
        raise ValueError(f"Module/feature mismatch: {sorted(owners.keys() ^ set(names))}")

    def mask(clients):
        ids = {owners[name] for name in clients}
        if not ids or 0 in ids or ids.intersection(owners[name] for name in REQUIRES_ANY):
            raise ValueError(f"Expected unconditional module clients: {clients}")
        bits = sum(1 << (n - 1) for n in ids)
        return ", ".join(f"{(bits >> shift) & 0xffffffff:#x}u" for shift in (0, 32, 64))

    # Reserve index zero for unconditional registration.
    rules = ["    {0},\n"]
    conditions = {}
    for name, clients in {**REQUIRES_ANY, **SERVICES}.items():
        if name not in SERVICES and not owners[name]:
            raise ValueError(f"Invalid conditional module: {name}")
        conditions[owners[name] or name] = len(rules)
        rules.append("    {" + mask(clients) + "},\n")

    rows = []
    for number, _, english, simplified, traditional in MODULES:
        rows.append(f'    {{{number}, {SPLIT_FROM.get(number, number)}, {conditions.get(number, 0)}, '
                    f'{{u"{english}", u"{simplified}", u"{traditional}"}}}},\n')
    mapping = ", ".join(f"{{{owners[name]}, {conditions.get(owners[name] or name, 0)}}}" for name in names)
    # Keep event dispatch and favorites in link order. Initialize providers first.
    order = sorted(range(len(names)), key=lambda i: names[i] not in SERVICES)
    indexes = ", ".join(map(str, order))
    (directory / "module_registry.h").write_text(
        "static const u32 any_of[][WORDS]={\n" + "".join(rules) + "};\n"
        "static const struct module modules[Z72_MODULE_COUNT]={\n" + "".join(rows) + "};\n"
        f"static const struct owner owners[Z72_FEATURE_COUNT]={{{mapping}}};\n"
        f"const unsigned short z72_feature_start_order[Z72_FEATURE_COUNT]={{{indexes}}};\n", encoding="utf-8")
    (directory / "module_ids.h").write_text(
        "".join(f"#define Z72_INDEX_{name} {i}u\n" for i, name in enumerate(names)) +
        "".join(f"#define Z72_MODULE_ROW_{members.split()[0]} {row}u\n"
                for row, (_, members, *_) in enumerate(MODULES)), encoding="ascii")

import Foundation

enum Tool: String, CaseIterable {
    case firmware = "build-master"
    case lut = "cube-to-lut"
    case merge = "parsek-nefx"
    case video = "zrv-cinemadng"
    case repair = "ibis-nefx-repair"

    var title: String {
        switch self {
        case .firmware: return tr("Camera Update")
        case .lut: return tr("Photo LUT")
        case .merge: return tr("Parsek NEFX")
        case .video: return tr("CinemaDNG")
        case .repair: return tr("NEFX Repair")
        }
    }

    var symbol: String {
        switch self {
        case .firmware: return "cpu"
        case .lut: return "cube"
        case .merge: return "square.stack.3d.up"
        case .video: return "film"
        case .repair: return "wrench.and.screwdriver"
        }
    }

    var heading: String {
        switch self {
        case .firmware: return tr("Update your Nikon Z 7II")
        case .lut: return tr("Convert a photo LUT")
        case .merge: return tr("Merge pixel-shift photos")
        case .video: return tr("Export RAW video")
        case .repair: return tr("Repair legacy NEFX files")
        }
    }

    var inputHint: String {
        switch self {
        case .firmware: return tr("Drop Z7_2_0170.bin here")
        case .lut: return tr("Drop a .cube file here")
        case .merge: return tr("Drop .NEF files here")
        case .video: return tr("Drop a .ZRV or numbered segment here")
        case .repair: return tr("Drop .NEFX files or folders here")
        }
    }

    var summary: String {
        switch self {
        case .firmware:
            return tr("Check Setup Menu → Custom firmware version. Start with the host for a first install. Already on 1.70-r5 or 1.70-r5.1? Skip to Card modules.")
        case .lut:
            return tr("Convert an SDR 3D Cube of size 2–65 at full strength. Copy the preview and JPEG lookup files together to LUT/ on the module card.")
        case .merge:
            return tr("Merge 4, 8, 16 or 32 full-size 14-bit FX NEFs. Use Calculate Only to measure alignment for 2–32 frames without writing a file.")
        case .video:
            return tr("Select the first .ZRV segment to include the whole recording, or a numbered segment to export it alone. Audio is exported when available.")
        case .repair:
            return tr("Fix the compression tag in older NX Studio pixel-shift merges. Affected files get a new _NX_compatible.NEFX copy alongside the original.")
        }
    }

    var action: String {
        switch self {
        case .firmware: return tr("Build Host Firmware")
        case .lut: return tr("Create LUT Pair")
        case .merge: return tr("Merge NEFX")
        case .video: return tr("Export CinemaDNG")
        case .repair: return tr("Check and Repair")
        }
    }

    var fileType: String {
        switch self {
        case .firmware: return "bin"
        case .lut: return "cube"
        case .merge: return "nef"
        case .video: return "zrv"
        case .repair: return "nefx"
        }
    }

    var outputSuffix: String {
        switch self {
        case .firmware: return ".bin"
        case .lut: return ".LUT"
        case .merge: return ".NEFX"
        default: return ""
        }
    }

    var allowsMultiple: Bool { self == .merge || self == .repair }

    func accepts(_ url: URL) -> Bool {
        guard url.isFileURL else { return false }
        var directory: ObjCBool = false
        guard FileManager.default.fileExists(atPath: url.path, isDirectory: &directory) else { return false }
        if directory.boolValue { return self == .repair }
        let ext = url.pathExtension.lowercased()
        if ext == fileType { return true }
        return self == .video && ext.hasPrefix("z") && ext.count >= 3
            && ext.dropFirst().allSatisfy { $0.isASCII && $0.isNumber }
    }

    func suggestedName(for input: URL) -> String {
        let stem = input.deletingPathExtension().lastPathComponent
        switch self {
        case .firmware: return "Z7_2_0170"
        case .lut:
            let name = String(stem.filter(Self.lutCharacter).prefix(19)).trimmingCharacters(in: .whitespaces)
            return name.isEmpty ? "COLOR" : name
        case .merge: return stem
        default: return ""
        }
    }

    static func lutCharacter(_ c: Character) -> Bool {
        c.isASCII && (c.isLetter || c.isNumber || " -_".contains(c))
    }
}

struct Clip: Decodable {
    let width, height, frames, parts, dropped: Int
    let fps: Double
    let audio, endLabel: String
    let hasReport, supportsMovie, preferBlack: Bool
    let blackLevel, end: Int?
    let movie: Movie?

    struct Movie: Decodable {
        let frames, timeouts, sync, unknown: Int

        var summary: String {
            let counts = [Clip.count(frames, "frame"), Clip.count(timeouts, "timeout"),
                          Clip.count(sync, "sync frame"), tr("%@ unclassified", String(unknown))]
            return "MOV  ·  " + counts.joined(separator: "  ·  ")
        }
    }

    private static func count(_ number: Int, _ unit: String) -> String {
        if InterfaceLanguage.current == .simplifiedChinese {
            switch unit {
            case "timeout": return tr("%@ timeouts", String(number))
            case "sync frame": return tr("%@ sync frames", String(number))
            default: return tr("%@ frames", String(number))
            }
        }
        return "\(number) \(unit)" + (number == 1 ? "" : "s")
    }

    private var sound: String {
        switch audio {
        case "Stereo PCM": return tr("Stereo PCM")
        case "Partial PCM": return tr("Partial PCM")
        case "No audio": return tr("No audio")
        default: return audio
        }
    }

    var summary: String {
        let rate = String(format: "%.2f", fps)
        let length = String(format: "%.2f", Double(frames) / fps)
        var text = "\(width) × \(height)  ·  \(rate) fps  ·  \(Self.count(frames, "frame")) (\(length) s)  ·  \(sound)"
        if parts > 1 { text += "  ·  " + tr("%@ segments", String(parts)) }
        if hasReport { text += "  ·  " + Self.count(dropped, "timeout") }
        if ![1, 2, 7].contains(end ?? 0) {
            text += "\n" + tr("Recording interrupted. Only complete frames can be recovered.") + " " + endLabel
        }
        return text
    }
}

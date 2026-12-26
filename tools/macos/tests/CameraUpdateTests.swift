import Foundation

@main
enum CameraUpdateTests {
    static func reject(_ body: () throws -> Void) {
        do {
            try body()
            fatalError("Expected invalid input or a changed destination to be rejected")
        } catch is UpdateError {
        } catch { fatalError("Unexpected failure \(error)") }
    }

    static func main() throws {
        let fm = FileManager.default
        let root = URL(fileURLWithPath: CommandLine.arguments[1])
        let source = root.appendingPathComponent("Bundled Files")
        let card = root.appendingPathComponent("Test Card")
        try fm.copyItem(at: URL(fileURLWithPath: CommandLine.arguments[2]), to: source)
        try fm.createDirectory(at: card, withIntermediateDirectories: false)
        try CameraUpdate.checkDestination(card, card: false)
        reject { try CameraUpdate.checkDestination(card, card: true) }
        reject { try CameraUpdate.checkDestination(URL(fileURLWithPath: "/"), card: false) }
        let version = CommandLine.arguments[3]
        reject { _ = try CameraUpdate(calibration: false, folder: source, version: "v0.0.0") }
        let modules = try CameraUpdate(calibration: false, folder: source, version: version)
        let plusColor = try CameraUpdate(calibration: true, folder: source, version: version)
        let empty = try modules.review(card, allowBackup: false)
        let host = card.appendingPathComponent(CameraUpdate.filename)
        try Data("firmware".utf8).write(to: host)
        reject { _ = try modules.copy(empty) }
        try fm.removeItem(at: host)
        let config = card.appendingPathComponent("Z72NPCAL.BIN")
        try Data("keep".utf8).write(to: config)
        _ = try modules.copy(empty)
        let kept = try Data(contentsOf: config)
        precondition(kept == Data("keep".utf8))
        reject { _ = try modules.review(card, allowBackup: false) }
        let main = card.appendingPathComponent("Z72APP.BIN")
        try Data("old".utf8).write(to: main)
        let replace = try plusColor.review(card, allowBackup: true)
        let note = try plusColor.copy(replace)
        precondition(note.contains("Z7II Backup"))
        let files = try fm.contentsOfDirectory(atPath: card.path)
        let backup = card.appendingPathComponent(files.first { $0.hasPrefix("Z7II Backup") }!)
        let old = try Data(contentsOf: backup.appendingPathComponent("Z72APP.BIN"))
        precondition(old == Data("old".utf8))
        for name in plusColor.names {
            let output = try Data(contentsOf: card.appendingPathComponent(name))
            let expected = try Data(contentsOf: source.appendingPathComponent(name))
            precondition(output == expected)
        }
        let original = try Data(contentsOf: main)
        try Data("bad module".utf8).write(to: source.appendingPathComponent("Z72APP.BIN"))
        reject { _ = try plusColor.copy(replace) }
        let invalid = CameraUpdate(hostFolder: source)
        try Data("wrong model".utf8).write(to: source.appendingPathComponent(CameraUpdate.filename))
        reject { _ = try invalid.copy(invalid.review(card, allowBackup: true)) }
        let current = try Data(contentsOf: main)
        precondition(current == original)
        let remaining = try fm.contentsOfDirectory(atPath: card.path)
        precondition(Set(remaining) == Set(files))
    }
}

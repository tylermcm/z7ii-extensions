import AppKit
import UniformTypeIdentifiers

/// A tab owns its selection and task even while another tab is visible.
@MainActor
final class Session: ObservableObject, Identifiable {
    let tool: Tool
    let runner = Runner()
    init(_ tool: Tool) { self.tool = tool }

    @Published var sources: [URL] = []
    @Published var folder: URL?
    @Published var name = ""
    @Published var modules = false { didSet { runner.clear() } }
    @Published var calibration = false { didSet { runner.clear() } }
    @Published private(set) var builtHost: URL?
    @Published var correctCA = true
    @Published var referenceMotion = false
    @Published var clip: Clip?
    @Published var movie: URL?
    @Published var sync = false
    @Published var black = ""
    @Published var missing = "camera"

    var hint: String? {
        if tool == .firmware && modules { return tr("Ready to copy %@", CameraUpdate.version) }
        if builtHost != nil { return tr("Ready to copy 1.70-r5.1") }
        guard !sources.isEmpty else { return tr("Choose input files to begin") }
        if tool == .repair { return nil }
        if tool == .merge && ![4, 8, 16, 32].contains(sources.count) {
            return tr("Merge requires 4, 8, 16 or 32 NEFs")
        }
        if tool == .video {
            guard clip != nil else { return tr("Choose a readable ZRV clip") }
            if !black.isEmpty && !(0...4094).contains(Int(black) ?? -1) {
                return tr("Enter a black level from 0 to 4094")
            }
        }
        guard folder != nil else { return tr("Choose an output folder") }
        if tool == .video { return nil }
        if name.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty || name.contains("/") {
            return tr("Enter a valid file name")
        }
        if tool == .lut && (name.count > 19 || !name.allSatisfy(Tool.lutCharacter)) {
            return tr("Check the LUT name")
        }
        return nil
    }

    func chooseFolder() {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.canCreateDirectories = true
        panel.directoryURL = folder
        if panel.runModal() == .OK {
            folder = panel.url
            builtHost = nil
            runner.clear()
        }
    }

    func copyUpdate(toCard: Bool) {
        guard tool == .firmware, !runner.busy else { return }
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.canCreateDirectories = !toCard
        panel.prompt = toCard ? tr("Review Card") : tr("Save Modules")
        panel.message = toCard ? tr("Select the top level of your camera-formatted card.") : tr("Choose a folder for the card files.")
        if toCard { panel.directoryURL = URL(fileURLWithPath: "/Volumes") }
        guard panel.runModal() == .OK, let destination = panel.url?.resolvingSymlinksInPath() else { return }
        do {
            let update: CameraUpdate
            if modules {
                update = try CameraUpdate(calibration: calibration)
            } else if let builtHost {
                update = CameraUpdate(hostFolder: builtHost)
            } else { return }
            try CameraUpdate.checkDestination(destination, card: toCard)
            let plan = try update.review(destination, allowBackup: toCard)
            if toCard {
                let alert = NSAlert()
                alert.messageText = tr("Copy %@ to %@?", modules ? CameraUpdate.version : tr("host 1.70-r5.1"),
                                       destination.lastPathComponent)
                var lines = [destination.path, tr("Write %@.", update.names.joined(separator: ", "))]
                if !plan.previous.isEmpty {
                    lines.append(tr("Move %@ to a new backup folder on this card first.",
                                    plan.previous.joined(separator: ", ")))
                }
                lines.append(modules ? tr("Use only with a Z 7II running host 1.70-r4 or r5.") :
                    tr("Modified firmware can brick a Z 7II. The camera starts the update only when you confirm it in its menu."))
                alert.informativeText = lines.joined(separator: "\n\n")
                alert.addButton(withTitle: tr("Cancel"))
                alert.addButton(withTitle: tr("Copy to Card"))
                guard alert.runModal() == .alertSecondButtonReturn else { return }
            }
            runner.copy(update, plan: plan, card: toCard)
        } catch {
            runner.error(error.localizedDescription)
        }
    }

    func clearFiles() {
        sources.removeAll()
        builtHost = nil
        name = ""
        movie = nil
        clip = nil
        sync = false
        runner.clear()
    }

    func setReference(_ url: URL) {
        sources.removeAll { $0 == url }
        sources.insert(url, at: 0)
        name = tool.suggestedName(for: url)
        runner.clear()
    }

    func calculate() {
        runner.run(.merge, ["--calculate-only", "--"] + sources.map(\.path))
    }

    func chooseInput() {
        let panel = NSOpenPanel()
        panel.allowsMultipleSelection = tool.allowsMultiple
        panel.canChooseDirectories = tool == .repair
        // Numbered ZRV continuations can have arbitrary numeric extensions.
        if tool != .video, let type = UTType(filenameExtension: tool.fileType) {
            panel.allowedContentTypes = [type]
        }
        if panel.runModal() == .OK { _ = select(panel.urls) }
    }

    func select(_ urls: [URL]) -> Bool {
        guard !runner.busy, !modules else { return false }
        guard !urls.isEmpty, tool.allowsMultiple || urls.count == 1,
              urls.allSatisfy(tool.accepts) else {
            runner.error(tr("Invalid selection. %@.", tool.inputHint))
            return false
        }
        var items = tool.allowsMultiple ? sources : []
        for url in urls.sorted(by: { $0.lastPathComponent.localizedStandardCompare($1.lastPathComponent) == .orderedAscending })
            where !items.contains(url) { items.append(url) }
        if tool == .merge && items.count > 32 {
            runner.error(tr("Select up to 32 NEFs."))
            return false
        }
        runner.clear()
        builtHost = nil
        let first = items[0]
        if sources.first != first { name = tool.suggestedName(for: first) }
        sources = items
        if tool == .video {
            clip = nil
            movie = nil
            sync = false
            black = ""
            missing = "camera"
            runner.run(.video, ["--info", first.path], inspected: { [self] info in
                clip = info
                if info.supportsMovie {
                    let base = first.deletingPathExtension()
                    for ext in ["MOV", "MP4", "mov", "mp4"] {
                        let candidate = base.appendingPathExtension(ext)
                        if FileManager.default.fileExists(atPath: candidate.path) {
                            checkMovie(candidate)
                            break
                        }
                    }
                }
            })
        }
        return true
    }

    func chooseMovie() {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = [.quickTimeMovie, .mpeg4Movie]
        panel.directoryURL = sources.first?.deletingLastPathComponent()
        if panel.runModal() == .OK, let url = panel.url { checkMovie(url) }
    }

    private func checkMovie(_ url: URL) {
        guard let first = sources.first else { return }
        movie = nil
        sync = false
        runner.run(.video, ["--info", "--movie", url.path, first.path], inspected: { [self] info in
            clip = info
            movie = url
            sync = true
        })
    }

    func run(report: String? = nil) {
        guard let first = sources.first else { return }
        if tool == .repair {
            runner.run(tool, sources.map(\.path))
            return
        }
        guard let folder else { return }
        let output = folder.appendingPathComponent(name + tool.outputSuffix)
        switch tool {
        case .firmware:
            do {
                try CameraUpdate.checkDestination(folder, card: false)
                let host = folder.appendingPathComponent(CameraUpdate.filename)
                runner.run(tool, [first.path, host.path], folder: folder, didBuild: { [self] in builtHost = folder })
            } catch {
                runner.error(error.localizedDescription)
            }
        case .lut:
            runner.run(tool, [first.path, output.path], folder: folder)
        case .merge:
            var args = ["-o", output.path]
            if correctCA { args.append("--correct-ca") }
            if referenceMotion { args.append("--reference-motion") }
            runner.run(tool, args + ["--"] + sources.map(\.path), folder: folder)
        case .video:
            var args = ["-o", folder.path]
            if sync, let movie, report != "--details" { args += ["--movie", movie.path] }
            if let report {
                args.append(report)
            } else {
                if !black.isEmpty { args += ["--black-level", black] }
                if missing != "camera" { args += ["--missing", missing] }
            }
            runner.run(tool, args + [first.path], folder: folder, cancellable: report == nil)
        case .repair: break
        }
    }
}

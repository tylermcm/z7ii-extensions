import AppKit

/// Run one bundled command at a time. No shell, environment setup or network access is needed.
@MainActor
final class Runner: ObservableObject {
    @Published private(set) var busy = false
    @Published private(set) var canCancel = false
    @Published private(set) var status = ""
    @Published private(set) var failed = false
    @Published private(set) var log = ""
    @Published private(set) var resultFolder: URL?
    private var child: Process?
    private var cancelling = false

    func clear() {
        status = ""
        failed = false
        log = ""
        resultFolder = nil
    }

    func error(_ message: String) {
        clear()
        failed = true
        status = message
    }

    func cancel() {
        guard canCancel, let child, child.isRunning else { return }
        canCancel = false
        cancelling = true
        status = tr("Cancelling…")
        child.interrupt()
    }

    func copy(_ update: CameraUpdate, plan: CameraUpdate.Plan, card: Bool) {
        guard !busy else { return }
        clear()
        busy = true
        status = tr("Copying and verifying…")
        Task {
            defer { busy = false }
            do {
                log = try await Task.detached(priority: .userInitiated) {
                    try CameraUpdate.checkDestination(plan.directory, card: card)
                    return try update.copy(plan)
                }.value
                resultFolder = plan.directory
                status = card ? tr("Card verified. Eject it in Finder.") : tr("Files saved and verified")
            } catch {
                self.error(error.localizedDescription)
            }
        }
    }

    func run(_ tool: Tool, _ arguments: [String], folder: URL? = nil,
             cancellable: Bool = false, didBuild: (() -> Void)? = nil, inspected: ((Clip) -> Void)? = nil) {
        guard !busy else { return }
        clear()
        let process = Process()
        let pipe = Pipe()
        process.executableURL = Bundle.main.bundleURL.appendingPathComponent("Contents/Helpers/\(tool.rawValue)")
        process.arguments = arguments
        var environment = ProcessInfo.processInfo.environment
        environment["Z7II_TOOLS_LANG"] = InterfaceLanguage.current.rawValue
        process.environment = environment
        process.standardOutput = pipe
        process.standardError = pipe
        process.standardInput = FileHandle.nullDevice
        do {
            try process.run()
        } catch {
            self.error(error.localizedDescription)
            return
        }
        child = process
        busy = true
        cancelling = false
        canCancel = cancellable
        status = inspected == nil ? tr("Working…") : tr("Reading clip…")

        Task {
            var last = ""
            do {
                for try await line in pipe.fileHandleForReading.bytes.lines where !line.isEmpty {
                    last = line
                    if ["Frames ", "Fusing ", "正在导出帧 ", "正在融合 "].contains(where: line.hasPrefix) {
                        if !cancelling { status = line }
                    } else if inspected == nil {
                        log += (log.isEmpty ? "" : "\n") + line
                    }
                }
            } catch {
                last = error.localizedDescription
            }
            process.waitUntilExit()
            child = nil
            busy = false
            canCancel = false
            if process.terminationStatus != 0 {
                if cancelling {
                    status = tr("Export cancelled")
                } else {
                    failed = true
                    status = tr("Couldn’t complete the task")
                    if log.isEmpty { log = last }
                }
            } else if let inspected {
                do {
                    let clip = try JSONDecoder().decode(Clip.self, from: Data(last.utf8))
                    status = ""
                    inspected(clip)
                } catch {
                    self.error(tr("Couldn’t read the clip information."))
                }
            } else {
                status = tool == .firmware ? tr("Host built and verified") : tr("Completed")
                resultFolder = folder
                didBuild?()
            }
        }
    }
}

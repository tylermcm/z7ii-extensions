// Compile with Tool.swift so file selection exercises the app's own checks.
import Foundation

let folder = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
let examples: [(Tool, String)] = [
    (.firmware, "Z7_2_0170.bin"), (.lut, "Color.CUBE"), (.merge, "Sample.NEF"),
    (.repair, "Pixel Shift.NEFX"), (.video, "Clip.ZRV"), (.video, "Clip.zrv"),
    (.video, "Clip.Z00"), (.video, "Clip.z103")
]
for (expected, name) in examples {
    let url = folder.appendingPathComponent(name)
    try Data().write(to: url)
    for tool in Tool.allCases {
        precondition(tool.accepts(url) == (tool == expected), "\(tool.title) misclassified \(name)")
    }
}
for name in ["Clip.MOV", "Clip.Z0", "Clip.ZXY", "Clip.ZRV.txt"] {
    let url = folder.appendingPathComponent(name)
    try Data().write(to: url)
    precondition(!Tool.video.accepts(url), "Unexpected video input \(name)")
}
precondition(Tool.repair.accepts(folder))
precondition(!Tool.merge.accepts(folder))
precondition(Tool.lut.suggestedName(for: folder.appendingPathComponent("色.cube")) == "COLOR")
let info = try JSONDecoder().decode(Clip.self, from: Data(contentsOf: folder.appendingPathComponent("clip.json")))
precondition(info.parts == 2 && info.movie?.frames == 3 && info.supportsMovie)

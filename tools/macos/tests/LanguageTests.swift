import Foundation

@main
enum LanguageTests {
    static func main() {
        let chinese = CommandLine.arguments[1] == "zh-Hans"
        precondition(InterfaceLanguage.current.rawValue == CommandLine.arguments[1])
        for tool in Tool.allCases {
            for text in [tool.heading, tool.summary, tool.inputHint, tool.action, tool.title] {
                precondition(text.contains(where: { !$0.isASCII && $0.isLetter }) == chinese, text)
            }
        }
        let question = tr("Copy %@ to %@?", "v1", "卡 100%")
        precondition(question == (chinese ? "将 v1 复制到「卡 100%」吗？" : "Copy v1 to 卡 100%?"))
        let movie = Clip.Movie(frames: 22, timeouts: 1, sync: 0, unknown: 3)
        precondition(movie.summary.contains(chinese ? "1 帧超时" : "1 timeout"))
    }
}

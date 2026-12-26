import Foundation

enum InterfaceLanguage: String {
    case system, english = "en", simplifiedChinese = "zh-Hans"

    static let preference = "interfaceLanguage"

    static var current: InterfaceLanguage {
        let value = UserDefaults.standard.string(forKey: preference) ?? ""
        let selection = InterfaceLanguage(rawValue: value) ?? .system
        if selection != .system { return selection }
        return Bundle.main.preferredLocalizations.first == simplifiedChinese.rawValue ? .simplifiedChinese : .english
    }

    static let chineseStrings = Bundle.main.url(forResource: "zh-Hans", withExtension: "lproj")
        .flatMap(Bundle.init(url:))
}

/// English is the source language. Only format strings from the app, never file names or tool output.
func tr(_ english: String, _ values: String...) -> String {
    let localized = InterfaceLanguage.current == .simplifiedChinese
        ? InterfaceLanguage.chineseStrings?.localizedString(forKey: english, value: english, table: nil) : nil
    let format = localized ?? english
    return values.isEmpty ? format : String(format: format, arguments: values)
}

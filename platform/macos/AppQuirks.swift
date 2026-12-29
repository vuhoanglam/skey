enum AppQuirks: Sendable {
    case normal, browser, launcher, electron, terminal, slow

    static let passthrough: Set<String> = [
        "com.apple.iphonesimulator", "com.microsoft.rdc.macos", "com.vmware.fusion",
        "com.parallels.desktop.console", "org.virtualbox.app.virtualboxvm", "com.utmapp.utm",
        "com.teamviewer.teamviewer", "com.anydesk.anydesk", "com.rustdesk.rustdesk",
        "com.realvnc.vncviewer", "com.parsec.www", "com.moonlight-stream.moonlight"
    ]

    init(_ id: String) {
        let name = id.lowercased()
        switch name {
        case "com.apple.terminal", "com.googlecode.iterm2", "com.mitchellh.ghostty",
             "dev.warp.warp-stable", "net.kovidgoyal.kitty", "org.alacritty",
             "com.github.wez.wezterm", "co.zeit.hyper", "org.tabby", "com.raphaelamorim.rio":
            self = .terminal
        case "com.apple.safari", "org.mozilla.firefox", "com.google.chrome",
             "company.thebrowser.browser", "com.brave.browser", "com.microsoft.edgemac":
            self = .browser
        case "com.apple.spotlight", "com.raycast.macos", "com.runningwithcrayons.alfred",
             "com.runningwithcrayons.alfred-3":
            self = .launcher
        case "com.openai.chat", "com.openai.codex", "com.microsoft.vscode",
             "com.tinyspeck.slackmacgap", "com.hnc.discord", "notion.id":
            self = .electron
        default:
            if name.hasPrefix("com.todesktop.") { self = .electron }
            else if name.hasPrefix("com.jetbrains.") { self = .slow }
            else { self = .normal }
        }
    }

    static func isTextInput(_ role: String?) -> Bool {
        switch role {
        case "AXTextField", "AXTextArea", "AXComboBox", "AXSearchField": return true
        default: return false
        }
    }

    // A readable empty selection always wins. Only ask for a subrole when
    // a browser exposes a text field but not its selected range.
    func hasCompletion(selectionLength: Int?, role: String?,
                       subrole: @autoclosure () -> String?, erasing: Bool = false) -> Bool {
        if let selectionLength { return selectionLength > 0 }
        // Guessing is harmless before an insertion, but Backspace needs proof.
        if erasing { return false }
        if self == .launcher { return true }
        guard self == .browser else { return false }
        switch role {
        case nil, "AXWindow", "AXList", "AXCollectionList": return true
        default: break
        }
        guard let kind = role == "AXTextField" ? subrole() : role else { return false }
        return ["AXURLField", "AXAddressField", "AXAddressBar", "AXURLBar", "AXLocationBar",
                "AXOmnibox"].contains(kind)
    }

    /// Microseconds between complete key pairs, never after the last stroke.
    func delay(after previous: HookEngine.Stroke, before next: HookEngine.Stroke) -> UInt32 {
        let spacing: (erase: UInt32, replace: UInt32, insert: UInt32)
        switch self {
        case .normal, .browser, .launcher: spacing = (500, 1_000, 250)
        case .electron: spacing = (600, 1_500, 300)
        case .terminal, .slow: spacing = (2_500, 8_000, 1_500)
        }
        guard previous == .backspace else { return spacing.insert }
        return next == .backspace ? spacing.erase : spacing.replace
    }
}

import Foundation
#if os(macOS)
import SwiftUI
#endif

/// Model a client that only sees key events. Never inspect the engine's word
/// or reconstruct an expected edit from the C state.
private final class Editor {
    let engine: HookEngine
    var document = ""
    var selection = ""
    var selectionChecks = 0
    var selectionReadable = true
    var role: String?
    var output: [HookEngine.Stroke] = []
    var toggles = 0
    var reject = false

    init(_ prefs: KeyboardPreferences = KeyboardPreferences(), app: String = "") {
        engine = HookEngine(prefs, app: AppIdentity(id: app))
        engine.toggle = { [weak self] in self?.toggles += 1 }
    }

    private func deliver(_ scalar: UInt32) {
        if scalar == 8 {
            if selection.isEmpty { document.removeLast() }
        } else if scalar != 27 {
            document.unicodeScalars.append(Unicode.Scalar(scalar)!)
        }
        selection = ""
    }

    @discardableResult
    func send(_ event: HookEngine.Input, tag: Int64 = 0, injected: Bool = false) -> Bool {
        engine.handle(event, userData: tag, injected: injected, hasCompletion: { erasing in
            selectionChecks += 1
            return engine.quirks.hasCompletion(selectionLength: selectionReadable ? selection.utf16.count : nil,
                                               role: role, subrole: nil, erasing: erasing)
        }) { batch in
            guard !reject else { return false }
            output += batch
            for stroke in batch {
                switch stroke {
                case .backspace: deliver(8)
                case .unicode(let units):
                    let text = String(decoding: units, as: UTF16.self)
                    precondition(text.unicodeScalars.count == 1 && text.utf16.elementsEqual(units))
                    selection = ""
                    document += text
                case .delimiter:
                    guard case let .down(_, _, scalar?, _) = event else { fatalError("Missing delimiter") }
                    deliver(scalar)
                }
            }
            return true
        }
    }

    func type(_ input: String) {
        for scalar in input.unicodeScalars {
            let key = scalar.value
            let code: UInt16
            switch key {
            case 8: code = 51
            case 9: code = 48
            case 13: code = 36
            case 27: code = 53
            default: code = 0
            }
            let handled = send(.down(code: code, flags: 0, scalar: key))
            if !handled { deliver(key) }
            precondition(send(.up(code)) == handled)
        }
    }
}

@main
struct Smoke {
    private static func testPreferences() throws {
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: folder) }
        let file = folder.appendingPathComponent("settings.json")
        let store = PreferenceStore(file: file)
        var loaded = try store.load()
        precondition(loaded == KeyboardPreferences())
        precondition(!loaded.custom.spelling && loaded.rules == UInt8(SK_NO_SPELL | SK_NO_RESTORE))
        let defaults = try JSONEncoder().encode(loaded)
        let roundTrip = try JSONDecoder().decode(KeyboardPreferences.self, from: defaults)
        precondition(roundTrip == loaded)
        var next = KeyboardPreferences(method: UInt8(SK_VNI), escapeRestores: false, appearance: 2)
        next.custom.spelling = true
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let old = #"{"method":1,"enabled":true,"escapeRestores":false,"appearance":2}"#
        try Data(old.utf8).write(to: file)
        loaded = try store.load()
        precondition(loaded == next)
        precondition(loaded.autoUpdate)
        next.autoUpdate = false
        next.modern = true
        try store.save(next)
        let peer = PreferenceStore(file: file)
        loaded = try peer.load()
        precondition(loaded == next)

        let partial = #"{"custom":{"macros":{"bt":"Biết"},"remembered":{"org.editor":true}}}"#
        try Data(partial.utf8).write(to: file, options: .atomic)
        precondition((try? peer.save(next)) == nil) // stale snapshot
        var migrated = try store.load()
        precondition(migrated.custom.macros == ["bt": "Biết"] && migrated.custom.spelling)
        migrated.custom.toggle = .cleared
        migrated.custom.restore = KeyChord.capture(code: 111, modifiers: 0, characters: "")!
        try store.save(migrated)
        loaded = try peer.load()
        precondition(loaded == migrated && loaded.custom.remembered["org.editor"] == true)
        precondition(loaded.custom.restore.title == "F12" && !loaded.custom.toggle.matches(49, 5))
        let definitions = try Data(contentsOf: file)
        migrated.custom.remembered["org.editor"] = false
        try store.save(migrated)
        let unchanged = try Data(contentsOf: file)
        loaded = try peer.load()
        precondition(definitions == unchanged && loaded == migrated)
        for bad in ["invalid", #"{"method":99}"#, #"{"custom":{"macros":null}}"#,
                    #"{"custom":{"spell":false,"restoreInvalid":null}}"#] {
            try Data(bad.utf8).write(to: file, options: .atomic)
            precondition((try? store.load()) == nil)
            precondition((try? store.save(next)) == nil)
            let intact = try Data(contentsOf: file)
            precondition(intact == Data(bad.utf8))
        }
        try Data(partial.utf8).write(to: file, options: .atomic)
        loaded = try store.load()
        precondition(loaded.custom.macros["bt"] == "Biết")
        loaded.modern.toggle()
        try store.save(loaded)

        loaded.custom.toggle = KeyChord.capture(code: KeyChord.modifiersOnly, modifiers: 5, characters: "")!
        try store.save(loaded)
        let saved = try peer.load()
        precondition(saved == loaded && loaded.custom.toggle.title == "⌃⇧")

        for check in [true, false] {
            for restore in [true, false] {
                let oldRules = #"{"custom":{"spell":\#(check),"restoreInvalid":\#(restore)}}"#
                try Data(oldRules.utf8).write(to: file, options: .atomic)
                var prefs = try store.load()
                let on = check && restore
                precondition(prefs.custom.spelling == on)
                precondition(prefs.rules == (on ? 0 : UInt8(SK_NO_SPELL | SK_NO_RESTORE)))
                for value in [!on, on] {
                    prefs.custom.spelling = value
                    try store.save(prefs)
                    let data = try Data(contentsOf: file)
                    let json = try JSONSerialization.jsonObject(with: data) as! [String: Any]
                    let fields = json["custom"] as! [String: Any]
                    precondition(fields["spell"] as? Bool == value && fields["restoreInvalid"] as? Bool == value)
                    let reloaded = try peer.load()
                    precondition(reloaded == prefs)
                }
            }
        }
    }

    private static func testModes() {
        var p = KeyboardPreferences(method: UInt8(SK_TELEX))
        p.custom.spelling = true
        precondition(p.rules == 0)
        let editor = AppIdentity(id: "org.editor")
        let game = AppIdentity(id: "org.game", isGame: true)
        precondition(AppIdentity.game(category: "public.app-category.action-games", path: nil))
        precondition(AppIdentity.game(category: nil, path: "/Users/u/SteamApps/common/T/App.app"))
        precondition(!AppIdentity.game(category: "public.app-category.music", path: nil))
        p.custom.remember = true
        p.toggle(in: editor)
        precondition(!p.resolved(in: editor).enabled && p.enabled)
        p.custom.expand = true
        p.custom.expandEnglish = true
        precondition(p.mode(in: game) == .exclude && !p.resolved(in: game).custom.expand)
        p.custom.modes[game.id] = .vietnamese
        precondition(p.resolved(in: game).enabled)
        p.custom.modes[game.id] = .english
        p.toggle(in: game)
        precondition(!p.resolved(in: game).enabled && p.resolved(in: game).custom.expand)
        p.custom.modes[game.id] = nil
        p.custom.detectGames = false
        precondition(p.resolved(in: game).enabled)
        p.custom.remember = false
        precondition(p.resolved(in: editor).enabled)
        precondition(p.custom.toggle.matches(49, KeyChord.control | KeyChord.shift))
        precondition(!p.custom.toggle.matches(49, KeyChord.control))

        for id in ["com.apple.iphonesimulator", "com.microsoft.rdc.macos", "com.vmware.fusion",
                   "com.parallels.desktop.console", "org.virtualbox.app.VirtualBoxVM", "com.utmapp.UTM",
                   "com.teamviewer.TeamViewer", "com.anydesk.anydesk", "com.rustdesk.RustDesk",
                   "com.realvnc.vncviewer", "com.parsec.www", "com.moonlight-stream.Moonlight"] {
            let remote = AppIdentity(id: id)
            var rules = p
            precondition(rules.mode(in: remote) == .exclude && !rules.resolved(in: remote).custom.expand)
            let native = Editor(rules, app: id)
            native.type("as")
            precondition(native.document == "as" && native.output.isEmpty)
            rules.custom.modes[id] = .vietnamese
            let override = Editor(rules, app: id)
            override.type("as")
            precondition(override.document == "á")
        }

        func result(_ input: String) -> String {
            let target = Editor(p)
            target.type(input)
            return target.document
        }
        p.methodIndex = 1
        precondition(p.method == UInt8(SK_VNI) && p.rules == 0 && result("a1 ") == "á ")
        p.methodIndex = 2
        precondition(p.method == UInt8(SK_TELEX) && p.rules == UInt8(SK_SIMPLE1))
        precondition(result("w tw uw ") == "w tw ư ")
        p.methodIndex = 3
        precondition(p.rules == UInt8(SK_SIMPLE2))
        precondition(result("w tw uw ") == "w tư ư ")
        p.methodIndex = 0
        precondition(result("w tw uw ") == "ư tư ư ")
        precondition(result("bafc, text texxt wwe dddo ") == "bafc, text text we do ")
        // The o that takes the hat back is no letter, in any way out of the word.
        precondition(result("tooo toool rooof, dooors mooon xooongs cooosc morozov ") ==
                     "too tool roof, doors moon xoóng coóc morozov ")
        precondition(result("toool\u{8}l ") == "tool " && result("toool\u{1b}") == "toool")
        p.custom.spelling = false
        precondition(p.rules == UInt8(SK_NO_SPELL | SK_NO_RESTORE))
        precondition(result("bafc, text texxt wwe dddo ") == "bàc, tẽt text we do ")
        precondition(result("tooo rooof looool ") == "too roof loôl ")
        // Nothing repairs the word, so a tone key after oo waits for c or ng.
        precondition(result("dooor mooons chooose dooorstep ROOOF ") == "door moons choose doorstep ROOF ")
        precondition(result("cooocs xooongs gooongf roooff dooorr ") == "coóc xoóng goòng roof door ")
        precondition(result("XooongNooif BooongTauf ") == "XoongNồi BoongTàu ")
        precondition(result("rooof\u{8}cs rooof\u{8}s rooof\u{1b} ") == "roóc roos rooof ")
        p.custom.spelling = true
        precondition(p.rules == 0)
        p.custom.freeTone = false
        precondition(result("bans ") == "bans ")
        p.custom.freeTone = true
        p.custom.fjwz = true
        precondition(result("fas ") == "fá ")
    }

    private static func testMacros() throws {
        let file = "\u{feff}# note\r\n[EVKey]\r\n; hi\r\nAS:bỏ\r\nas=Đã sửa 🚀\r\nT1\tmột\\nhai\r\n3D:C:\\\\Docs"
        let macros = try MacroFile.imported(Data(file.utf8), into: [:])
        precondition(macros == ["as": "Đã sửa 🚀", "t1": "một\nhai", "3d": "C:\\Docs"])
        let exported = try MacroFile.imported(MacroFile.exported(macros), into: [:])
        precondition(exported == macros)
        let wide = try MacroFile.imported("bt:Biết".data(using: .utf16)!, into: [:])
        precondition(wide["bt"] == "Biết")
        for line in ["bad", "a:", "đ:abc", "t:\0", "t:" + String(repeating: "a", count: 1025)] {
            let rejected = try? MacroFile.imported(Data(("valid:text\n" + line).utf8), into: [:])
            precondition(rejected == nil)
        }

        var p = KeyboardPreferences(method: UInt8(SK_TELEX))
        p.custom.macros = macros
        p.custom.expand = true
        p.custom.macros["tieengs1ba"] = "ok"
        p.custom.macros["rooof1ba"] = "ok"
        let long = String(repeating: "a", count: 19) + "🚀" + String(repeating: "ế", count: 23)
        p.custom.macros["xy"] = long
        for vietnamese in [true, false] {
            p.enabled = vietnamese
            p.custom.expandEnglish = true
            let target = Editor(p)
            target.type("as T1.3d_xy ")
            precondition(target.document == "Đã sửa 🚀 một\nhai.C:\\Docs_" + long + " ")
        }
        p.custom.macros["ox"] = "A🚀e\u{301}"
        let scalars = Editor(p)
        scalars.type("ox ")
        precondition(scalars.output == [.backspace, .backspace, .unicode([65]), .unicode([0xD83D, 0xDE80]),
                                        .unicode([101]), .unicode([0x301]), .delimiter])
        p.custom.expandEnglish = false
        let plain = Editor(p)
        plain.type("as ")
        precondition(plain.document == "as ")
        p.enabled = true
        let target = Editor(p)
        target.type("tieengs1ba\u{1b} tieengs1ba ")
        precondition(target.document == "tiếng1ba ok ")
        target.type("1b\u{8}as as\u{1b} ")
        precondition(target.document == "tiếng1ba ok 1á as ")
        let letters = Editor(p)
        letters.type("x rooof1ba ")
        precondition(letters.document == "x ok ")
        p.custom.spelling = true
        let repaired = Editor(p) // erases roof1ba as shown, not rooof1ba
        repaired.type("x rooof1ba ")
        precondition(repaired.document == "x ok ")
        target.type("x")
        target.send(.click)
        target.type("y ")
        precondition(target.document.hasSuffix("xy "))
    }

    private static func testTyping() {
        for (method, word, invalid, tone) in [(SK_TELEX, "tieengs", "bafc", "f"),
                                              (SK_VNI, "tie61ng", "ba2c", "2")] {
            var prefs = KeyboardPreferences(method: UInt8(method))
            prefs.custom.spelling = true
            let target = Editor(prefs)
            target.type(word)
            precondition(target.document == "tiếng")
            target.type("\u{1b}")
            precondition(target.document == word)
            precondition(!target.send(.down(code: 53, flags: 0, scalar: 27)))
            target.type(" Hoa" + tone + " ")
            prefs.modern = true
            target.engine.configure(prefs, app: AppIdentity())
            target.type("Hoa" + tone + " ")
            precondition(target.document == word + " Hòa Hoà ")
            for boundary in [" ", ",", "!", "\t", "\r"] {
                let editor = Editor(prefs)
                editor.type(invalid)
                precondition(editor.document == "bàc")
                editor.type(boundary)
                precondition(editor.document == invalid + boundary && editor.output.last == .delimiter)
            }
        }
        let editor = Editor()
        editor.type("a")
        precondition(editor.output.isEmpty)
        editor.type("s\u{8}")
        precondition(editor.output == [.backspace, .unicode([0xE1])])
        precondition(editor.document.isEmpty)
        editor.type("a")
        editor.reject = true
        editor.type("s")
        editor.reject = false
        editor.type("f")
        precondition(editor.document == "asf")
    }

    private static func testQuirks() {
        let minimal: [HookEngine.Stroke] = [.backspace, .unicode([0xE1])]
        let cocoa = ["org.editor", "com.apple.finder", "com.microsoft.Excel"]
        let launchers = ["com.apple.Spotlight", "com.raycast.macos", "com.runningwithcrayons.Alfred",
                         "com.runningwithcrayons.Alfred-3"]
        let electron = ["com.openai.chat", "com.openai.codex", "com.microsoft.VSCode", "com.todesktop.test",
                        "com.tinyspeck.slackmacgap", "com.hnc.Discord", "notion.id"]
        let terminals = ["com.apple.Terminal", "com.googlecode.iterm2", "com.mitchellh.ghostty",
                         "dev.warp.Warp-Stable", "net.kovidgoyal.kitty", "org.alacritty",
                         "com.github.wez.wezterm", "co.zeit.hyper", "org.tabby", "com.raphaelamorim.rio"]
        let browsers = ["com.google.Chrome", "company.thebrowser.Browser", "com.brave.Browser",
                        "com.microsoft.edgemac", "com.apple.Safari", "org.mozilla.firefox"]
        let slow = ["com.jetbrains.intellij", "com.jetbrains.PyCharm"]
        for app in cocoa + launchers + electron + terminals + browsers + slow {
            let profile = AppQuirks(app)
            let terminal = terminals.contains(app)
            let delays: [UInt32]
            if terminal || slow.contains(app) { delays = [2_500, 8_000, 1_500] }
            else if electron.contains(app) { delays = [600, 1_500, 300] }
            else { delays = [500, 1_000, 250] }
            precondition(profile.delay(after: .backspace, before: .backspace) == delays[0])
            precondition(profile.delay(after: .backspace, before: .unicode([97])) == delays[1])
            precondition(profile.delay(after: .unicode([97]), before: .unicode([98])) == delays[2])

            let plain = Editor(app: app)
            plain.type("tieengs vieetj")
            precondition(plain.document == "tiếng việt" && !plain.output.contains(.unicode([0x202F])))
            precondition(terminal ? plain.selectionChecks == 0 : plain.selectionChecks > 0)

            let back = Editor(app: app)
            back.type("an")
            back.selection = "y"
            precondition(!back.send(.down(code: 51, flags: 0, scalar: 127)))
            precondition(!back.send(.up(51)) && back.output.isEmpty)
            precondition(back.selectionChecks == (terminal ? 0 : 1))
            back.selection = ""
            back.type("s")
            precondition(back.document == (terminal ? "aá" : "án"))

            let selected = Editor(app: app)
            selected.type("a")
            selected.selection = "mazon.com"
            selected.type("s")
            if !terminal {
                precondition(selected.selection.isEmpty && selected.document == "á")
                precondition(selected.output == [.unicode([0x202F]), .backspace] + minimal)
                precondition(selected.selectionChecks == 1)
            } else {
                precondition(selected.output == minimal && selected.selectionChecks == 0)
            }

            var prefs = KeyboardPreferences()
            prefs.custom.autocomplete = false
            let disabled = Editor(prefs, app: app)
            disabled.type("a")
            disabled.selection = "mazon.com"
            disabled.type("s")
            precondition(disabled.output == minimal && disabled.selectionChecks == 0)
        }

        for app in launchers + browsers {
            for role: String? in [nil, "AXWindow", "AXList", "AXCollectionList", "AXSearchField"] {
                let editor = Editor(app: app)
                editor.role = role
                editor.selectionReadable = false
                editor.type("as")
                let expected = launchers.contains(app) || role != "AXSearchField"
                precondition(editor.output.contains(.unicode([0x202F])) == expected)
                precondition(editor.document == "á" && editor.selectionChecks == 1)
            }
        }
        let browser = AppQuirks.browser
        precondition(!browser.hasCompletion(selectionLength: 0, role: "AXTextField", subrole: "AXURLField"))
        precondition(!browser.hasCompletion(selectionLength: nil, role: "AXTextField", subrole: "AXSearchField"))
        precondition(!browser.hasCompletion(selectionLength: nil, role: "AXTextField", subrole: nil))
        precondition(browser.hasCompletion(selectionLength: nil, role: "AXTextField", subrole: "AXURLField"))
        precondition(browser.hasCompletion(selectionLength: nil, role: "AXAddressBar", subrole: nil))
        precondition(!AppQuirks.normal.hasCompletion(selectionLength: nil, role: nil, subrole: nil))
        precondition(!browser.hasCompletion(selectionLength: nil, role: "AXAddressBar", subrole: nil, erasing: true))
        precondition(!AppQuirks.launcher.hasCompletion(selectionLength: nil, role: nil, subrole: nil, erasing: true))
        precondition(AppQuirks.launcher.hasCompletion(selectionLength: 1, role: nil, subrole: nil, erasing: true))
    }

    private static func testCompletionBackspace() {
        for (method, circumflex, tone) in [(SK_TELEX, "tieen", "s"), (SK_VNI, "tie6n", "1")] {
            let prefs = KeyboardPreferences(method: UInt8(method))
            for (word, suggestion, expected) in [("an", "y.com", "án"), (circumflex, "phong.vn", "tiến"),
                                                 ("a", "mazon.com", "á")] {
                let editor = Editor(prefs)
                editor.type(word)
                editor.selection = suggestion
                editor.type("\u{8}" + tone)
                precondition(editor.document == expected, editor.document)
            }
        }

        // The second Backspace deletes, and typing lets the next one dismiss again.
        let twice = Editor()
        twice.type("a")
        twice.selection = "pple"
        twice.type("\u{8}n")
        twice.selection = "y"
        twice.type("\u{8}\u{8}s")
        precondition(twice.document == "á" && twice.selection.isEmpty, twice.document)

        let held = Editor()
        held.type("an")
        held.selection = "y.com"
        held.type("\u{8}")
        held.selection = "y.com" // Accessibility has yet to refresh.
        precondition(!held.send(.down(code: 51, flags: 0, scalar: 127, repeatKey: true)))
        precondition(held.selectionChecks == 1)
        held.selection = ""
        held.document.removeLast()
        held.type("s")
        precondition(held.document == "á", held.document)

        let shifted = Editor()
        shifted.type("an")
        shifted.selection = "y.com"
        precondition(!shifted.send(.down(code: 51, flags: KeyChord.shift, scalar: 127)))
        shifted.selection = ""
        shifted.type("s")
        precondition(shifted.document == "án", shifted.document)

        let idle = Editor()
        idle.selection = "text"
        idle.type("\u{8}")
        precondition(idle.selectionChecks == 0)

        // A selection the user made has already ended the word.
        let selecting: [HookEngine.Input] = [.click,
            .down(code: 123, flags: KeyChord.shift, scalar: nil),
            .down(code: 0, flags: KeyChord.command, scalar: 97)]
        let modified: [HookEngine.Input] = [KeyChord.command, KeyChord.option, KeyChord.control].map {
            .down(code: 51, flags: $0, scalar: 127)
        }
        for event in selecting + modified {
            let editor = Editor()
            editor.type("a")
            editor.selection = "mazon.com"
            precondition(!editor.send(event))
            precondition(!editor.send(.down(code: 51, flags: 0, scalar: 127)))
            precondition(editor.selectionChecks == 0)
            editor.selection = ""
            editor.type("s")
            precondition(editor.document == "as")
        }

        for (app, role) in [("com.apple.Spotlight", nil), ("com.google.Chrome", "AXAddressBar")] {
            let editor = Editor(app: app)
            editor.role = role
            editor.selectionReadable = false
            editor.type("an\u{8}s")
            precondition(editor.document == "á", editor.document)
        }

        var prefs = KeyboardPreferences()
        prefs.custom.expand = true
        prefs.custom.expandEnglish = true
        prefs.custom.macros = ["btw": "by the way"]
        for vietnamese in [true, false] {
            prefs.enabled = vietnamese
            let editor = Editor(prefs)
            editor.type("btw")
            editor.selection = ".com"
            editor.type("\u{8} ")
            precondition(editor.document == "by the way ", editor.document)
        }
    }

    private static func testReopenedWord() {
        func gives(_ keys: String, _ shown: String, _ prefs: KeyboardPreferences = KeyboardPreferences()) {
            let editor = Editor(prefs)
            editor.type(keys)
            precondition(editor.document == shown, "\(keys): \(editor.document)")
        }
        let back = "\u{8}"
        for spelling in [true, false] {
            var prefs = KeyboardPreferences()
            prefs.custom.spelling = spelling
            gives("vao \(back)f", "vào", prefs)
            gives("tie \(back)engs cuar", "tiếng của", prefs)
            gives("vao \(back)\(back)of", "vào", prefs)
            gives("vao \(back) \(back)f", "vào", prefs)
            gives("vao \(back)cuar", "vaocủa", prefs)
            gives("hello \(back)s", "hellos", prefs)
            gives("vao  \(back)\(back)f vao, \(back)f", "vào vao,f", prefs)
            gives("vao  \(back)f", "vao f", prefs)
            let four = String(repeating: back, count: 4)
            gives("xin chao \(back)\(four)\(back)f", "xìn", prefs)
            gives("xin chao\(four)banj", "xin bạn", prefs)
            gives("xin, chao\(four)\(back)\(back)f", "xinf", prefs)
            gives("vao, \(back)\(back)f", "vaof", prefs)
            if spelling {
                gives("xin task \(back)\(back)", "xin tas", prefs)
                for word in ["task", "bafc"] {
                    gives("xin \(word) \(back)\(four)\(back)f", "xìn", prefs)
                }
            }
            prefs.custom.expand = true
            prefs.custom.macros = ["vas": "ok", "s": "no"]
            gives("va \(back)s s ", "ok no ", prefs)
            gives("va chao\(four)\(back)s ", "ok ", prefs)
            gives("xin vas \(four)f", "xinf", prefs)
            gives("xin chao\(four) \(back)\(back)f", "xìn", prefs)
        }
        gives("vao \(back)2", "vào", KeyboardPreferences(method: UInt8(SK_VNI)))
        // A client substituting ". " leaves two characters to delete.
        let sentence = Editor()
        sentence.type("vao  ")
        sentence.document = "vao. "
        sentence.type("\(back)\(back)f")
        precondition(sentence.document == "vào", sentence.document)

        for event: HookEngine.Input in [.click, .focus, .down(code: 123, flags: 0, scalar: nil)] {
            for keys in [["vao \(back)", "f"], ["vao ", "\(back)f"]] {
                let editor = Editor()
                editor.type(keys[0])
                editor.send(event)
                editor.type(keys[1])
                precondition(editor.document == "vaof", editor.document)
            }
        }

        // The first Backspace takes the suggestion, and the space is still there.
        var plain = KeyboardPreferences()
        plain.custom.autocomplete = false
        for (prefs, app, role, readable): (KeyboardPreferences, String, String?, Bool) in [
            (KeyboardPreferences(), "", nil, true), (plain, "", nil, true),
            (KeyboardPreferences(), "com.google.Chrome", "AXAddressBar", false),
            (plain, "com.apple.Spotlight", nil, false)] {
            let editor = Editor(prefs, app: app)
            editor.role = role
            editor.selectionReadable = readable
            editor.type("nguyeenx ")
            editor.selection = "Văn A"
            editor.type("\(back)sown")
            precondition(editor.document == "nguyễn sơn", editor.document)
        }
        // It took the suggestion after a word too, so the caret is not behind xin.
        let search = Editor(app: "com.google.Chrome")
        search.role = "AXAddressBar"
        search.selectionReadable = false
        search.type("xin chao")
        search.selection = " viet nam"
        search.type(String(repeating: back, count: 5) + "hays")
        precondition(search.document == "xin háy", search.document)
        let page = Editor(app: "com.google.Chrome")
        page.role = "AXTextArea"
        page.selectionReadable = false
        page.type("vao \(back)f")
        precondition(page.document == "vào", page.document)
    }

    private static func testFocus() {
        for role in ["AXTextField", "AXTextArea", "AXComboBox", "AXSearchField"] {
            precondition(AppQuirks.isTextInput(role))
        }
        precondition(!AppQuirks.isTextInput(nil) && !AppQuirks.isTextInput("AXWindow"))
        let editor = Editor()
        let engine = editor.engine
        precondition(engine.needsFocus(pid: 42))
        engine.updateFocus(pid: 42, field: nil)
        editor.type("a")
        precondition(!engine.needsFocus(pid: 42) && editor.selectionChecks == 0)
        engine.updateFocus(pid: 42, field: "first" as NSString)
        editor.type("s")
        precondition(editor.document == "á")
        precondition(!engine.needsFocus(pid: 42) && engine.needsFocus(pid: 43))
        for event: HookEngine.Input in [.focus, .click, .down(code: 8, flags: KeyChord.command, scalar: 99),
                                       .down(code: 53, flags: 0, scalar: 27), .down(code: 36, flags: 0, scalar: 13),
                                       .down(code: 48, flags: 0, scalar: 9), .down(code: 126, flags: 0, scalar: nil)] {
            editor.send(event)
            precondition(engine.needsFocus(pid: 42))
            engine.updateFocus(pid: 42, field: nil)
            precondition(!engine.needsFocus(pid: 42))
        }

        for app in ["com.microsoft.VSCode", "com.todesktop.230313mzl4w4u92"] {
            let terminal = Editor(app: app)
            let hook = terminal.engine
            var reads = 0
            func describe() -> String { reads += 1; return "Terminal 1: zsh" }
            hook.updateFocus(pid: 7, field: "shell" as NSString, description: describe())
            terminal.type("a")
            hook.updateFocus(pid: 7, field: nil, description: describe())
            hook.updateFocus(pid: 7, field: NSString(string: "shell"), description: describe())
            precondition(reads == 1 && hook.quirks == .terminal)
            terminal.type("s")
            precondition(terminal.document == "á" && terminal.selectionChecks == 0)
            hook.updateFocus(pid: 7, field: "code" as NSString, description: "Editor: Terminal.swift")
            precondition(hook.quirks == .electron)
            hook.updateFocus(pid: 7, field: "shell" as NSString, description: "Terminal")
            precondition(hook.quirks == .terminal)
            hook.updateFocus(pid: 8, field: nil)
            precondition(hook.quirks == .electron)
        }
    }

    private static func testResets() {
        let key = HookEngine.Input.down(code: 51, flags: 0, scalar: nil)
        let selfEcho = Editor()
        selfEcho.type("a")
        precondition(!selfEcho.send(key, tag: skeyHookTag, injected: true))
        selfEcho.type("s")
        precondition(selfEcho.document == "á")
        let boundaries: [HookEngine.Input] = [.focus, .click, .interrupted,
            .down(code: 123, flags: 0, scalar: nil),
            .down(code: 49, flags: KeyChord.command, scalar: 32),
            .down(code: 48, flags: KeyChord.command, scalar: 9),
            .down(code: 48, flags: 0, scalar: 9),
            .down(code: 36, flags: 0, scalar: 13),
            .down(code: 8, flags: KeyChord.command, scalar: 99),
            .down(code: 8, flags: KeyChord.control, scalar: 99),
            .down(code: 51, flags: KeyChord.option, scalar: 127)]
        for event in boundaries {
            let editor = Editor()
            editor.type("a")
            precondition(!editor.send(event))
            editor.type("s")
            precondition(editor.document == "as")
        }
        let escape = Editor()
        escape.type("as\u{1b}as")
        precondition(escape.document == "asá")

        let fields = Editor()
        fields.engine.updateFocus(pid: 42, field: NSString(string: "rename"))
        fields.type("a")
        fields.engine.updateFocus(pid: 42, field: nil)
        fields.engine.updateFocus(pid: 42, field: NSString(string: "rename"))
        fields.type("s")
        precondition(fields.document == "á")
        fields.engine.updateFocus(pid: 42, field: nil)
        fields.engine.updateFocus(pid: 42, field: "search" as NSString)
        fields.type("f")
        precondition(fields.document == "áf")
        fields.engine.updateFocus(pid: 42, field: nil)
        fields.type("a")
        fields.engine.updateFocus(pid: 43, field: nil)
        fields.type("s")
        precondition(fields.document == "áfas")

        for tagged in [true, false] {
            let editor = Editor()
            editor.type("as")
            precondition(!editor.send(key, tag: tagged ? 10 : 0, injected: !tagged))
            editor.document.removeLast()
            editor.type("f")
            precondition(editor.document == "f")
        }
    }

    private static func testShortcuts() {
        let normal = Editor()
        precondition(normal.send(.down(code: 49, flags: 5, scalar: 32)))
        precondition(normal.send(.down(code: 49, flags: 5, scalar: 32, repeatKey: true)))
        precondition(normal.send(.up(49)) && normal.toggles == 1)
        var p = KeyboardPreferences()
        p.custom.toggle = KeyChord.capture(code: KeyChord.modifiersOnly, modifiers: 5, characters: "")!
        p.custom.restore = KeyChord.capture(code: KeyChord.modifiersOnly, modifiers: 12, characters: "")!
        let editor = Editor(p)
        for flags in [1, 5] as [UInt8] {
            precondition(!editor.send(.flags(flags)) && editor.toggles == 0)
        }
        precondition(!editor.send(.flags(4)) && editor.toggles == 1)
        precondition(!editor.send(.flags(0)) && editor.toggles == 1)

        let held = Editor(p)
        held.send(.flags(1))
        for count in 1...3 {
            precondition(!held.send(.flags(5)) && held.toggles == count - 1)
            precondition(!held.send(.flags(1)) && held.toggles == count)
        }
        held.send(.flags(5))
        held.send(.down(code: 49, flags: 5, scalar: 32))
        held.send(.up(49))
        held.send(.flags(1))
        held.send(.flags(0))
        precondition(held.toggles == 3)
        for flags in [1, 5, 13, 5, 1, 0] as [UInt8] { held.send(.flags(flags)) }
        precondition(held.toggles == 3)
        editor.send(.flags(13))
        precondition(!editor.send(.down(code: 8, flags: 13, scalar: 99)))
        editor.send(.flags(5))
        editor.send(.flags(0))
        precondition(editor.toggles == 1)
        editor.type("as")
        for flags in [8, 12, 4] as [UInt8] { editor.send(.flags(flags)) }
        precondition(editor.document == "á")
        editor.send(.flags(0))
        precondition(editor.document == "as")
        p.custom.restore = KeyChord.capture(code: 6, modifiers: 5, characters: "z")!
        let chord = Editor(p)
        chord.type("tieengs")
        precondition(chord.send(.down(code: 6, flags: 5, scalar: 122)))
        precondition(chord.document == "tieengs" && chord.send(.up(6)))
        p.custom.modes["org.excluded"] = .exclude
        let excluded = Editor(p, app: "org.excluded")
        excluded.type("as")
        excluded.send(.flags(5))
        excluded.send(.flags(0))
        precondition(excluded.document == "as" && excluded.toggles == 0)
    }

    private static func testUpdates() throws {
        func check(_ tag: String) -> Bool? {
            ReleaseInfo(Data("{\"tag_name\":\"\(tag)\"}".utf8))?.newer(than: "0.5.0")
        }
        precondition(check("v0.10.1") == true)
        precondition(check("0.5.0") == false && check("v0.5.0") == false)
        precondition(check("v0.4.9") == false)
        precondition(check("1.0.0-beta.2") == nil && check("v1.0") == nil)

        let name = "SKey-0.10.1-macOS-universal.pkg"
        let base = "https://github.com/vuhoanglam/skey/releases/download/v0.10.1/"
        func parse(_ prefix: String, size: Int = 3) -> ReleaseInfo? {
            ReleaseInfo(Data("""
                {"tag_name":"v0.10.1","assets":[
                    {"name":"\(name)","size":\(size),"browser_download_url":"\(prefix)\(name)"},
                    {"name":"SHA256SUMS.txt","browser_download_url":"\(base)SHA256SUMS.txt"}]}
                """.utf8))
        }
        let release = parse(base)!
        precondition(release.installable && release.package?.absoluteString == base + name)
        precondition(release.sums?.absoluteString == base + "SHA256SUMS.txt")
        precondition(release.newer(than: "0.5.0") && !release.newer(than: "0.11.0"))
        precondition(parse("http://github.com/") == nil && parse("https://github.com.evil.test/") == nil)
        precondition(parse(base + "../") == nil && parse(base, size: 134217729) == nil)
        precondition(ReleaseInfo.githubURL("https://github.com@evil.test/x") == nil)
        precondition(ReleaseInfo.githubURL("https://release-assets.githubusercontent.com/asset?sig=a%2Fb") != nil)
        precondition(ReleaseInfo(Data(#"{"tag_name":"v1.2.3","prerelease":true}"#.utf8)) == nil)
        precondition(ReleaseInfo(Data(#"{"tag_name":"v1.2.3"}"#.utf8))?.installable == false)
        let abc = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
        let line = "\(abc.uppercased())  \(name)\r\n"
        let expected = release.expectedSHA256(Data(("\(abc)  other\n" + line).utf8))
        precondition(expected == abc)
        precondition(release.expectedSHA256(Data((line + line).utf8)) == nil)
        precondition(release.expectedSHA256(Data("\(abc)  ../\(name)".utf8)) == nil)
        precondition(release.expectedSHA256(Data("x\(abc.dropFirst())  \(name)".utf8)) == nil)
        #if os(macOS)
        let file = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: file) }
        try Data("abc".utf8).write(to: file)
        precondition((try? Updater.verifySHA256(file: file, expected: expected!)) == true)
        try Data("abd".utf8).write(to: file)
        precondition((try? Updater.verifySHA256(file: file, expected: expected!)) == false)
        #endif
    }

    #if os(macOS)
    @MainActor private static func controls<T: NSView>(_ type: T.Type, in view: NSView) -> [T] {
        if view.isHidden { return [] }
        if let control = view as? T { return [control] }
        return view.subviews.flatMap { controls(type, in: $0) }
    }

    // Exercise the native controls offscreen. Do not click the real login item.
    @MainActor private static func testDashboard() throws {
        _ = NSApplication.shared
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        defer { try? FileManager.default.removeItem(at: folder) }
        let file = folder.appendingPathComponent("settings.json")
        let store = PreferenceStore(file: file)
        var prefs = try store.load()
        var binding: Binding<KeyboardPreferences> {
            Binding(get: { prefs }, set: { prefs = $0 })
        }
        // Default 850 × 560 less sidebar, heading and dashboard padding.
        let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 598, height: 454),
                              styleMask: .borderless, backing: .buffered, defer: false)
        let panel = NSHostingView(rootView: TypingPanel(options: binding))
        window.contentView = panel
        func layout() {
            panel.rootView = TypingPanel(options: binding)
            panel.layoutSubtreeIfNeeded()
            precondition(panel.fittingSize.height <= 454 && panel.fittingSize.width <= 598)
        }
        func choose(_ name: String, _ index: Int) {
            let segments = controls(NSSegmentedControl.self, in: panel)
            let picker = segments.first { $0.label(forSegment: 0) == name }!
            precondition(picker.isEnabled && picker.isEnabled(forSegment: index))
            picker.selectedSegment = index
            precondition(picker.sendAction(picker.action, to: picker.target))
            layout()
        }
        layout()
        choose("Tiếng Việt", 1)
        precondition(!prefs.enabled)
        choose("Tiếng Việt", 0)
        precondition(prefs.enabled)
        choose("Hòa", 1)
        precondition(prefs.modern)
        for i in 0..<4 {
            choose("Telex", i)
            precondition(prefs.methodIndex == i)
            for spelling in [false, true] {
                prefs.custom.spelling = spelling
                func typed(initials: Bool) -> String {
                    var sample = prefs
                    sample.custom.fjwz = initials
                    let editor = Editor(sample)
                    editor.type("wa fas fa1 ")
                    return editor.document
                }
                let useful = typed(initials: true) != typed(initials: false)
                precondition(useful == (i == 0 || spelling))
                layout()
                let switches = controls(NSSwitch.self, in: panel)
                precondition(switches.count == (useful ? 8 : 7) && switches.allSatisfy(\.isEnabled))
            }
        }

        // Each stored option must change a distinct visible switch.
        var changed = Set<ObjectIdentifier>()
        let paths: [WritableKeyPath<Customization, Bool>] = [
            \.spelling, \.fjwz, \.freeTone, \.expand, \.autocomplete, \.remember, \.detectGames
        ]
        prefs.methodIndex = 0
        layout()
        for path in paths {
            let switches = controls(NSSwitch.self, in: panel)
            let before = switches.map(\.state)
            prefs.custom[keyPath: path].toggle()
            layout()
            let updates = zip(switches, before).filter { $0.state != $1 }
            precondition(updates.count == 1 && changed.insert(ObjectIdentifier(updates[0].0)).inserted)
            prefs.custom[keyPath: path].toggle()
            layout()
        }
        func button(_ title: String) -> NSButton? {
            controls(NSButton.self, in: panel).first { $0.title == title && $0.isEnabled }
        }
        prefs.escapeRestores = false
        layout()
        precondition(button("Esc") == nil && button("Không đặt") != nil)
        prefs.escapeRestores = true
        layout()
        func record(_ button: NSButton, code: UInt16) {
            precondition(button.sendAction(button.action, to: button.target))
            precondition(window.firstResponder === button)
            let event = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: [], timestamp: 0,
                                         windowNumber: window.windowNumber, context: nil, characters: "",
                                         charactersIgnoringModifiers: "", isARepeat: false, keyCode: code)!
            button.keyDown(with: event)
            layout()
        }
        record(button("⌃⇧ Space")!, code: 101)
        precondition(prefs.custom.toggle.title == "F9")
        record(button("Esc")!, code: 101)
        precondition(prefs.custom.restore == .escape && button("Phím đã dùng") != nil)
        let rejected = button("Phím đã dùng")!
        precondition(rejected.accessibilityLabel() == "Khôi phục chữ gốc: Phím đã dùng")
        record(rejected, code: 100)
        try store.save(prefs)
        let saved = try PreferenceStore(file: file).load()
        precondition(saved.custom.toggle.title == "F9" && saved.custom.restore.title == "F8")
        record(button("F8")!, code: 51)
        precondition(!prefs.escapeRestores && prefs.restoreKey == .cleared)
        record(button("Không đặt")!, code: 53)
        precondition(prefs.escapeRestores && prefs.custom.restore == .escape)
        record(button("F9")!, code: 117)
        record(button("Esc")!, code: 51)
        try store.save(prefs)
        let cleared = try PreferenceStore(file: file).load()
        precondition(cleared.custom.toggle == .cleared && !cleared.escapeRestores)

        let macros = NSHostingView(rootView: MacroPanel(options: binding))
        window.contentView = macros
        for enabled in [false, true] {
            prefs.custom.expand = enabled
            for english in [false, true] {
                prefs.custom.expandEnglish = english
                macros.rootView = MacroPanel(options: binding)
                macros.layoutSubtreeIfNeeded()
                let switches = controls(NSSwitch.self, in: macros)
                precondition(switches.map(\.state) == [enabled ? .on : .off, english ? .on : .off])
            }
        }

        prefs = KeyboardPreferences()
        prefs.custom.expand = true
        prefs.custom.macros = ["vn": "Việt Nam"]
        macros.rootView = MacroPanel(options: binding)
        macros.layoutSubtreeIfNeeded()
        let value = controls(NSTextView.self, in: macros).first!
        precondition(window.makeFirstResponder(value))
        sendKeys("tieengs vn ", to: window)
        precondition(value.string == "tiếng vn ", value.string)
        prefs.methodIndex = 1
        macros.rootView = MacroPanel(options: binding)
        macros.layoutSubtreeIfNeeded()
        sendKeys("\rtie61ng", to: window)
        precondition(value.string == "tiếng vn \ntiếng", value.string)
        let key = controls(NSTextField.self, in: macros).first { $0.isEditable }!
        precondition(window.makeFirstResponder(key))
        sendKeys("tie61ng", to: window)
        precondition(key.stringValue == "tie61ng", key.stringValue)

        let apps = NSHostingView(rootView: AppsPanel(custom: binding.custom, recent: "test.app"))
        window.contentView = apps
        for remember in [false, true] {
            prefs.custom.remember = remember
            prefs.custom.detectGames = !remember
            apps.rootView = AppsPanel(custom: binding.custom, recent: "test.app")
            apps.layoutSubtreeIfNeeded()
            let switches = controls(NSSwitch.self, in: apps)
            precondition(switches.map(\.state) == [remember ? .on : .off, remember ? .off : .on])
        }

        var macro = MacroDraft()
        macro.key = "VN"
        macro.text = "Việt Nam"
        macro.save(in: &prefs.custom.macros)
        let id = "test.app"
        var rule = AppRuleDraft(id, in: prefs.custom)
        rule.mode = .english
        rule.save(in: &prefs.custom)
        try store.save(prefs)
        prefs = try PreferenceStore(file: file).load()
        precondition(prefs.custom.macros == ["vn": "Việt Nam"] && prefs.custom.modes == [id: .english])
        macro = MacroDraft("vn", in: prefs.custom.macros)
        rule = AppRuleDraft(id, in: prefs.custom)
        precondition(macro.text == "Việt Nam" && macro.key == "vn" && rule.mode == .english)
        macro.key = "tv"
        macro.text = "Tiếng Việt"
        macro.save(in: &prefs.custom.macros)
        rule.mode = .exclude
        rule.save(in: &prefs.custom)
        prefs.custom.remembered[id] = true
        try store.save(prefs)
        prefs = try PreferenceStore(file: file).load()
        precondition(prefs.custom.macros == ["tv": "Tiếng Việt"] && prefs.mode(in: AppIdentity(id: id)) == .exclude)
        macro.delete(in: &prefs.custom.macros)
        rule.delete(in: &prefs.custom)
        try store.save(prefs)
        prefs = try PreferenceStore(file: file).load()
        precondition(prefs.custom.macros.isEmpty && prefs.custom.modes.isEmpty && prefs.custom.remembered.isEmpty)
    }

    // Give AppKit real mouse and window events before asking whether the next
    // key equivalent is still intercepted. Never send Quit to the application.
    @MainActor private static func testRecorderCancellation() {
        var failures = [String]()
        for action in ["inside", "switch", "segment", "background", "resign", "close", "w", "q"] {
            var prefs = KeyboardPreferences()
            let binding = Binding(get: { prefs }, set: { prefs = $0 })
            let panel = NSHostingView(rootView: TypingPanel(options: binding))
            let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 598, height: 454),
                                  styleMask: [.titled, .closable], backing: .buffered, defer: false)
            window.isReleasedWhenClosed = false
            window.contentView = panel
            panel.layoutSubtreeIfNeeded()
            window.becomeKey()
            let button = controls(NSButton.self, in: panel).first { $0.title == "⌃⇧ Space" }!
            precondition(button.sendAction(button.action, to: button.target))
            precondition(window.firstResponder === button && button.title == "Nhấn tổ hợp…")
            func click(_ view: NSView, at point: NSPoint) {
                let location = view.convert(point, to: nil)
                let hit = panel.hitTest(panel.superview!.convert(location, from: nil))!
                precondition(hit === view || hit.isDescendant(of: view))
                func mouse(_ type: NSEvent.EventType) -> NSEvent {
                    NSEvent.mouseEvent(with: type, location: location, modifierFlags: [],
                                       timestamp: ProcessInfo.processInfo.systemUptime,
                                       windowNumber: window.windowNumber, context: nil,
                                       eventNumber: 1, clickCount: 1, pressure: 1)!
                }
                NSApp.postEvent(mouse(.leftMouseUp), atStart: true)
                NSApp.sendEvent(mouse(.leftMouseDown))
                _ = NSApp.nextEvent(matching: .leftMouseUp, until: .distantPast, inMode: .default, dequeue: true)
            }
            switch action {
            case "inside": click(button, at: NSPoint(x: button.bounds.midX, y: button.bounds.midY))
            case "switch":
                let toggle = controls(NSSwitch.self, in: panel).first {
                    $0.convert($0.bounds, to: panel).midX < panel.bounds.midX
                }!
                click(toggle, at: NSPoint(x: toggle.bounds.midX, y: toggle.bounds.midY))
            case "segment":
                let language = controls(NSSegmentedControl.self, in: panel).first { $0.label(forSegment: 0) == "Tiếng Việt" }!
                click(language, at: NSPoint(x: language.bounds.width * 0.75, y: language.bounds.midY))
            case "background": click(panel, at: NSPoint(x: 2, y: 78))
            case "resign": window.resignKey()
            case "close": window.close()
            default: break
            }
            let key = action == "w" || action == "q" ? action : "k"
            let event = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: .command, timestamp: 0,
                                         windowNumber: window.windowNumber, context: nil, characters: key,
                                         charactersIgnoringModifiers: key, isARepeat: false,
                                         keyCode: key == "w" ? 13 : key == "q" ? 12 : 40)!
            let consumed = window.performKeyEquivalent(with: event)
            if action == "inside" {
                precondition(consumed && prefs.custom.toggle.title == "⌘ K")
            } else if consumed || button.title != "⌃⇧ Space" || prefs.custom.toggle != .toggle {
                failures.append(action)
            }
            if action != "close" { window.close() }
        }
        precondition(failures.isEmpty, "Recorder swallowed \(failures)")
    }

    @MainActor private static func sendKeys(_ text: String, to window: NSWindow) {
        for character in text {
            let code: UInt16 = character == "\u{7f}" ? 51 : character == " " ? 49 : character == "\r" ? 36 : 0
            let event = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: [], timestamp: 0,
                                         windowNumber: window.windowNumber, context: nil, characters: String(character),
                                         charactersIgnoringModifiers: String(character), isARepeat: false, keyCode: code)!
            window.sendEvent(event)
        }
    }

    @MainActor private static func testUpdateWindow() {
        var closes = 0, retries = 0
        let panel = UpdateWindow(version: "1.2.3", dismiss: { closes += 1 }, retry: { retries += 1 })
        defer { panel.close() }
        func press(_ key: String, code: UInt16) -> Bool {
            let event = NSEvent.keyEvent(with: .keyDown, location: .zero, modifierFlags: [], timestamp: 0,
                                         windowNumber: panel.windowNumber, context: nil, characters: key,
                                         charactersIgnoringModifiers: key, isARepeat: false, keyCode: code)!
            return panel.performKeyEquivalent(with: event)
        }
        precondition(UpdateStage.downloading(123, nil).fraction == nil)
        precondition(UpdateStage.downloading(123, 100).fraction == nil)
        let download = UpdateStage.downloading(125, 500)
        precondition(download.fraction == 0.25)
        for stage in [download, .verifying, .replacing, .relaunching] {
            panel.display(stage)
            panel.contentView!.layoutSubtreeIfNeeded()
            panel.performClose(nil)
            precondition(!press("\r", code: 36) && closes == 0 && retries == 0)
        }
        let height = panel.frame.height
        panel.display(.failed(String(repeating: "Không tải được bản cập nhật. ", count: 5)))
        panel.contentView!.layoutSubtreeIfNeeded()
        precondition(panel.frame.height > height)
        precondition(press("\r", code: 36) && retries == 1)
        precondition(press("\u{1b}", code: 53) && closes == 1)
    }

    @MainActor private static func testSample() {
        var preferences = KeyboardPreferences()
        var view: PreviewPanel {
            PreviewPanel(options: Binding(get: { preferences }, set: { preferences = $0 }))
        }
        let panel = NSHostingView(rootView: view)
        let window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 598, height: 454),
                              styleMask: .borderless, backing: .buffered, defer: false)
        window.contentView = panel
        panel.layoutSubtreeIfNeeded()
        let field = controls(NSTextField.self, in: panel).first!
        let clear = controls(NSButton.self, in: panel).first!
        precondition(window.makeFirstResponder(field))
        func type(_ text: String) { sendKeys(text, to: window) }
        type("tieengs Vieetj")
        precondition(field.stringValue == "tiếng Việt", field.stringValue)
        field.currentEditor()!.selectedRange = NSRange(location: 0, length: 5)
        type("as")
        precondition(field.stringValue == "á Việt", field.stringValue)
        clear.performClick(nil)
        precondition(field.stringValue.isEmpty)
        type("ab\u{7f}s")
        precondition(field.stringValue == "á", field.stringValue)
        clear.performClick(nil)
        preferences.methodIndex = 1
        panel.rootView = view
        panel.layoutSubtreeIfNeeded()
        type("tie61ng Vie65t")
        precondition(field.stringValue == "tiếng Việt", field.stringValue)
        clear.performClick(nil)
        preferences.custom.expand = true
        preferences.custom.macros = ["vn": "Việt Nam"]
        panel.rootView = view
        panel.layoutSubtreeIfNeeded()
        type("vn ")
        precondition(field.stringValue == "Việt Nam ", field.stringValue)
        clear.performClick(nil)
        preferences.enabled = false
        panel.rootView = view
        panel.layoutSubtreeIfNeeded()
        type("a1")
        precondition(field.stringValue == "a1", field.stringValue)
    }
    #endif

    @MainActor static func main() throws {
        #if os(macOS)
        try testDashboard()
        testRecorderCancellation()
        testSample()
        testUpdateWindow()
        #endif
        try testPreferences()
        testModes()
        try testMacros()
        testTyping()
        testQuirks()
        testCompletionBackspace()
        testReopenedWord()
        testFocus()
        testResets()
        testShortcuts()
        try testUpdates()
        print("SKey hook, dashboard, preferences and update smoke passed")
    }
}

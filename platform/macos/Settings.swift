import AppKit
import SwiftUI

// The tap passes settings events through. Each composing field applies edits
// directly to its own selection without posting keys or needing Accessibility.
private final class LocalEditor: NSTextView {
    var changed: ((String) -> Void)?
    private let engine = HookEngine(KeyboardPreferences())
    private var preferences = KeyboardPreferences()
    private var caret: Int?

    func configure(_ options: KeyboardPreferences, toggle: @escaping () -> Void) {
        engine.toggle = toggle
        guard options != preferences else { return }
        preferences = options
        engine.configure(options, app: AppIdentity())
    }

    private func reset() {
        engine.handle(.interrupted) { _ in false }
        caret = nil
    }

    override func resignFirstResponder() -> Bool {
        reset()
        return super.resignFirstResponder()
    }

    override func didChangeText() {
        // Only edits from this field's key handlers renew the anchor.
        caret = nil
        super.didChangeText()
        changed?(string)
    }

    override func mouseDown(with event: NSEvent) {
        reset()
        super.mouseDown(with: event)
    }

    private func apply(_ strokes: [HookEngine.Stroke], delimiter: String) -> Bool {
        var range = selectedRange()
        let document = string as NSString
        var replacement = ""
        for stroke in strokes {
            switch stroke {
            case .backspace:
                guard range.location > 0 else { return false }
                range = NSUnionRange(range, document.rangeOfComposedCharacterSequence(at: range.location - 1))
            case .unicode(let units): replacement += String(decoding: units, as: UTF16.self)
            case .delimiter:
                if delimiter != "\r" && delimiter != "\t" { replacement += delimiter }
            }
        }
        super.insertText(replacement, replacementRange: range)
        return true
    }

    private func handle(_ key: HookEngine.Input, text: String) -> Bool {
        guard !hasMarkedText() else { reset(); return false }
        let selection = selectedRange()
        if selection.length != 0 || selection.location != caret { reset() }
        return engine.handle(key) { self.apply($0, delimiter: text) }
    }

    override func flagsChanged(with event: NSEvent) {
        _ = handle(.flags(KeyChord.flags(event)), text: "")
        super.flagsChanged(with: event)
        caret = selectedRange().location
    }

    override func keyDown(with event: NSEvent) {
        let text = event.characters ?? ""
        let scalar = text.unicodeScalars.count == 1 ? text.unicodeScalars.first?.value : nil
        let key = HookEngine.Input.down(code: event.keyCode, flags: KeyChord.flags(event),
                                         scalar: scalar, repeatKey: event.isARepeat)
        // Let the field perform its normal focus change after committing a macro.
        let handled = handle(key, text: text)
        if !handled || text == "\r" || text == "\t" { super.keyDown(with: event) }
        caret = selectedRange().location
    }

    override func keyUp(with event: NSEvent) {
        if !engine.handle(.up(event.keyCode), send: { _ in false }) {
            super.keyUp(with: event)
        }
    }
}

struct MacroInput: NSViewRepresentable {
    @Binding var text: String
    @Binding var options: KeyboardPreferences

    func makeNSView(context: Context) -> NSScrollView {
        let scroll = LocalEditor.scrollableTextView()
        scroll.drawsBackground = false
        let editor = scroll.documentView as! LocalEditor
        editor.drawsBackground = false
        editor.isRichText = false
        editor.allowsUndo = true
        editor.isAutomaticTextReplacementEnabled = false
        editor.font = .systemFont(ofSize: NSFont.systemFontSize)
        editor.setAccessibilityLabel("Thay bằng")
        return scroll
    }

    func updateNSView(_ scroll: NSScrollView, context: Context) {
        let editor = scroll.documentView as! LocalEditor
        var local = options
        local.custom.expand = false
        editor.configure(local) { options.enabled.toggle() }
        if editor.string != text {
            editor.string = text
            editor.undoManager?.removeAllActions(withTarget: editor)
        }
        editor.changed = { text = $0 }
    }
}

private final class SampleCell: NSTextFieldCell {
    let editor = LocalEditor()
    override func fieldEditor(for controlView: NSView) -> NSTextView? { editor }
}

private final class SampleField: NSTextField {
    @objc func clearSample() {
        stringValue = ""
        window?.makeFirstResponder(self)
        currentEditor()?.string = ""
    }
}

private struct SampleInput: NSViewRepresentable {
    @Binding var options: KeyboardPreferences

    func makeCoordinator() -> SampleCell { SampleCell(textCell: "") }

    func makeNSView(context: Context) -> NSStackView {
        let field = SampleField()
        context.coordinator.editor.isFieldEditor = true
        field.cell = context.coordinator
        field.isEditable = true
        field.isSelectable = true
        field.isBordered = false
        field.drawsBackground = false
        field.usesSingleLineMode = true
        field.lineBreakMode = .byClipping
        field.font = .systemFont(ofSize: 21)
        field.placeholderString = "Gõ thử…"
        field.setAccessibilityLabel("Gõ thử")
        field.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        let clear = NSButton(image: NSImage(systemSymbolName: "xmark", accessibilityDescription: "Xóa nội dung")!,
                             target: field, action: #selector(SampleField.clearSample))
        clear.isBordered = false
        clear.toolTip = "Xóa nội dung"
        return NSStackView(views: [field, clear])
    }

    func updateNSView(_ stack: NSStackView, context: Context) {
        context.coordinator.editor.configure(options) { options.enabled.toggle() }
    }
}

struct PreviewPanel: View {
    @Binding var options: KeyboardPreferences

    private var vni: Bool { options.method == UInt8(SK_VNI) }
    private var example: String {
        if !options.enabled { return "Bộ gõ đang tắt" }
        let keys = vni ? "tie61ng Vie65t" : (options.custom.freeTone ? "tieengs Vieetj" : "tieesng Vieejt")
        return "Ví dụ   \(keys)  →  tiếng Việt"
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            SampleInput(options: $options)
                .padding(.horizontal, 16).frame(height: 58)
                .background(.background.opacity(0.55), in: RoundedRectangle(cornerRadius: 13))
            Text(example).foregroundStyle(.secondary).padding(.horizontal, 16)
            settingsCard {
                HStack(spacing: 24) {
                    column([("á", "as", "a1"), ("à", "af", "a2"), ("ả", "ar", "a3"),
                            ("ã", "ax", "a4"), ("ạ", "aj", "a5"), ("đ", "dd", "d9")])
                    column([("ă", "aw", "a8"), ("â", "aa", "a6"), ("ê", "ee", "e6"),
                            ("ô", "oo", "o6"), ("ơ", "ow", "o7"), ("ư", "uw", "u7")])
                }
                .padding(.vertical, 6)
            }
        }
    }

    private func column(_ rows: [(String, String, String)]) -> some View {
        VStack(spacing: 0) {
            line("Chữ", "Telex", "VNI", header: true)
            Divider()
            ForEach(rows, id: \.0) { row in line(row.0, row.1, row.2) }
        }
    }

    private func line(_ result: String, _ telex: String, _ digits: String, header: Bool = false) -> some View {
        HStack {
            Text(result).font(header ? .body : .title3.bold())
                .foregroundColor(header ? .secondary : .primary).frame(maxWidth: .infinity)
            Text(telex).foregroundColor(vni ? .secondary : .primary).frame(maxWidth: .infinity)
            Text(digits).foregroundColor(vni ? .primary : .secondary).frame(maxWidth: .infinity)
        }
        .frame(maxHeight: .infinity)
    }
}

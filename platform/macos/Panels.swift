import AppKit
import ServiceManagement
import SwiftUI
import UniformTypeIdentifiers

// AppKit exposes per-segment help and equal widths, including on macOS 13.
private struct Choices: NSViewRepresentable {
    let label: String
    let items: [(name: String, help: String)]
    @Binding var selection: Int

    @MainActor final class Coordinator: NSObject {
        var selection: Binding<Int>
        init(_ selection: Binding<Int>) { self.selection = selection }
        @objc func choose(_ sender: NSSegmentedControl) {
            selection.wrappedValue = sender.selectedSegment
        }
    }

    func makeCoordinator() -> Coordinator { Coordinator($selection) }

    func makeNSView(context: Context) -> NSSegmentedControl {
        let control = NSSegmentedControl(labels: items.map(\.name), trackingMode: .selectOne,
                                         target: context.coordinator, action: #selector(Coordinator.choose))
        control.controlSize = .large
        control.segmentDistribution = .fillEqually
        control.setAccessibilityLabel(label)
        return control
    }

    func updateNSView(_ control: NSSegmentedControl, context: Context) {
        context.coordinator.selection = $selection
        control.selectedSegment = selection
        for i in items.indices { control.setToolTip(items[i].help, forSegment: i) }
    }

    func sizeThatFits(_ proposal: ProposedViewSize, nsView: NSSegmentedControl, context: Context) -> CGSize? {
        let size = nsView.intrinsicContentSize
        return CGSize(width: proposal.width ?? size.width, height: max(30, size.height))
    }
}

func settingsCard<Content: View>(@ViewBuilder _ content: () -> Content) -> some View {
    VStack(spacing: 0, content: content)
        .padding(.horizontal, 14)
        .background(.primary.opacity(0.045), in: RoundedRectangle(cornerRadius: 13))
        .overlay {
            RoundedRectangle(cornerRadius: 13).strokeBorder(.primary.opacity(0.12), lineWidth: 0.5)
                .allowsHitTesting(false)
        }
}

private func setting(_ title: String, _ value: Binding<Bool>, _ hint: String) -> some View {
    Toggle(isOn: value) {
        HStack { Text(title); Spacer() }
    }
    .toggleStyle(.switch).frame(minHeight: 43).help(hint)
}

@MainActor
struct TypingPanel: View {
    @Binding var options: KeyboardPreferences

    private var vni: Bool { options.method == UInt8(SK_VNI) }

    var body: some View {
        VStack(spacing: 16) {
            VStack(spacing: 10) {
                Choices(label: "Gõ Tiếng Việt mặc định", items: [
                    ("Tiếng Việt", "Gõ tiếng Việt bằng bàn phím ABC."),
                    ("Tiếng Anh", "Giữ nguyên phím gõ.")
                ], selection: Binding(get: { options.enabled ? 0 : 1 }, set: { options.enabled = $0 == 0 }))
                Choices(label: "Kiểu gõ", items: [
                    ("Telex", options.custom.fjwz ? "as → á, dd → đ, giữ nguyên w, tw → tư." : "as → á, dd → đ, w → ư, tw → tư."),
                    ("VNI", "a1 → á, d9 → đ."),
                    ("Simple Telex 1", "Giữ nguyên w và tw, uw → ư."),
                    ("Simple Telex 2", "Giữ nguyên w, tw → tư, uw → ư.")
                ], selection: $options.methodIndex)
            }

            settingsCard {
                shortcuts
                Divider()
                HStack {
                    Text("Đặt dấu")
                    Spacer()
                    Picker("Đặt dấu", selection: $options.modern) {
                        Text("Hòa").tag(false)
                        Text("Hoà").tag(true)
                    }.pickerStyle(.segmented).labelsHidden().frame(width: 168, alignment: .trailing)
                }
                .frame(minHeight: 43)
                .help(vni ? "Hoa2 → Hòa hoặc Hoà." : "Hoaf → Hòa hoặc Hoà.")
            }

            settingsCard {
                HStack(alignment: .top, spacing: 16) {
                    VStack(spacing: 0) {
                        setting("Tự khôi phục từ tiếng Anh", $options.custom.spelling,
                                vni ? "Giữ nguyên ba2c thay vì bàc." : "Giữ nguyên text thay vì tẽt.")
                        if options.custom.spelling || options.methodIndex == 0 {
                            Divider()
                            setting("Cho phép F, J, W, Z", $options.custom.fjwz,
                                    options.custom.spelling ? (vni ? "Cho phép fa1 → fá." : "Cho phép fas → fá.")
                                        : "Giữ nguyên w đầu từ: wa thay vì ưa.")
                                .accessibilityLabel("Cho phép F, J, W, Z làm phụ âm đầu")
                        }
                        Divider()
                        setting("Đặt dấu tự do", $options.custom.freeTone,
                                vni ? "Gõ dấu cuối từ: tie6ng1 → tiếng." : "Gõ dấu cuối từ: khongo → không.")
                        Divider()
                        setting("Gõ tắt", $options.custom.expand, "Gõ từ viết tắt rồi nhấn cách, ví dụ vn → Việt Nam.")
                        Divider()
                        setting("Hỗ trợ ô có gợi ý", $options.custom.autocomplete, "Xóa gợi ý đang chọn khi gõ, ví dụ trong thanh địa chỉ.")
                    }
                    Divider()
                    VStack(spacing: 0) {
                        setting("Nhớ V/E theo ứng dụng", $options.custom.remember, "Nhớ chế độ riêng, ví dụ V trong Mail, E trong Terminal.")
                            .accessibilityLabel("Nhớ Việt / Anh theo ứng dụng")
                        Divider()
                        setting("Tắt trong game", $options.custom.detectGames, "Tự tắt bộ gõ trong trò chơi, kể cả game Steam.")
                            .accessibilityLabel("Tự loại trừ trò chơi")
                        Divider()
                        LoginItem()
                    }
                }
            }
        }
    }

    @ViewBuilder private var shortcuts: some View {
        HStack {
            Text("Phím chuyển Việt / Anh")
            Spacer()
            Recorder(key: Binding(get: { options.custom.toggle }, set: { chord in
                var next = options
                // A disabled legacy binding no longer reserves a chord.
                if !next.escapeRestores && next.custom.restore.matches(chord.code, chord.modifiers) {
                    next.restoreKey = .cleared
                }
                next.custom.toggle = chord
                options = next
            }), other: options.restoreKey, label: "Chuyển Việt / Anh")
        }
        .frame(minHeight: 43)
        .help("Bấm để ghi, ví dụ ⌃⇧ hoặc F8. Delete để xóa, Esc để hủy.")
        Divider()
        HStack {
            Text("Khôi phục từ đang gõ")
            Spacer()
            Recorder(key: $options.restoreKey, other: options.custom.toggle,
                     label: "Khôi phục chữ gốc", allowEscape: true)
        }
        .frame(minHeight: 43)
        .help("Bấm để ghi, ví dụ Esc. Delete để tắt khôi phục.")
    }
}

@MainActor
private struct LoginItem: View {
    @State private var status = SMAppService.mainApp.status
    @State private var error = ""

    private func setEnabled(_ enabled: Bool) {
        let service = SMAppService.mainApp
        do {
            if enabled { try service.register() }
            else { try service.unregister() }
            error = ""
        } catch {
            self.error = "Hãy đặt SKey trong Ứng dụng rồi thử lại. " + error.localizedDescription
        }
        status = service.status
    }

    var body: some View {
        Toggle(isOn: Binding(
            get: { status == .enabled || status == .requiresApproval }, set: { setEnabled($0) })) {
            HStack { Text("Mở SKey khi đăng nhập"); Spacer() }
        }
        .toggleStyle(.switch).frame(minHeight: 43)
        .help("Tự mở SKey khi đăng nhập vào macOS.")
        .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in
            status = SMAppService.mainApp.status
        }
        if status == .requiresApproval || !error.isEmpty {
            Text(error.isEmpty ? "Cho phép SKey trong Mục đăng nhập để hoàn tất." : error)
                .font(.callout).foregroundStyle(.secondary)
            Button("Mở Mục đăng nhập…") { SMAppService.openSystemSettingsLoginItems() }
        }
    }
}

// Both editors use a fixed two-column layout. Only the list and text input scroll.
private struct EntryList<Row: View, Actions: View>: View {
    let ids: [String]
    @Binding var selection: String?
    let empty: String
    @ViewBuilder let row: (String) -> Row
    @ViewBuilder let actions: () -> Actions

    var body: some View {
        VStack(spacing: 12) {
            List(ids, id: \.self, selection: $selection) { id in
                row(id).lineLimit(1).frame(minHeight: 28).tag(id)
            }
            .listStyle(.plain).scrollContentBackground(.hidden)
            .background(.background.opacity(0.55), in: RoundedRectangle(cornerRadius: 12))
            .overlay {
                if ids.isEmpty { Text(empty).foregroundStyle(.secondary) }
            }
            HStack { actions() }.fixedSize(horizontal: true, vertical: false)
        }
        .frame(maxWidth: .infinity)
    }
}

struct AppRuleDraft {
    var id: String?
    var mode: AppMode = .automatic

    init() {}

    init(_ id: String?, in custom: Customization) {
        self.id = id
        if let id { mode = custom.modes[id] ?? .automatic }
    }

    func save(in custom: inout Customization) {
        guard let id, !id.isEmpty else { return }
        custom.modes[id] = mode
    }

    mutating func delete(in custom: inout Customization) {
        guard let id else { return }
        custom.modes[id] = nil
        custom.remembered[id] = nil
        self = AppRuleDraft()
    }
}

@MainActor
struct AppsPanel: View {
    @Binding var custom: Customization
    let recent: String
    @State private var draft = AppRuleDraft()
    @State private var message = ""

    private var appIDs: [String] {
        Set(custom.modes.keys).union(custom.remembered.keys).sorted()
    }

    private func name(_ id: String) -> String {
        guard let url = NSWorkspace.shared.urlForApplication(withBundleIdentifier: id) else { return id }
        let title = FileManager.default.displayName(atPath: url.path)
        return title.hasSuffix(".app") ? String(title.dropLast(4)) : title
    }

    private func detail(_ id: String) -> String {
        let mode = custom.modes[id] ?? .automatic
        if mode == .automatic, let on = custom.remembered[id] {
            return on ? "Đã nhớ · Việt" : "Đã nhớ · Anh"
        }
        return mode.rawValue
    }

    private func select(_ id: String?) {
        draft = AppRuleDraft(id, in: custom)
        message = ""
    }

    private func chooseApplication() {
        let panel = NSOpenPanel()
        panel.title = "Chọn ứng dụng"
        panel.allowedContentTypes = [.applicationBundle]
        panel.directoryURL = URL(fileURLWithPath: "/Applications")
        guard panel.runModal() == .OK, let url = panel.url else { return }
        guard let id = Bundle(url: url)?.bundleIdentifier, !id.isEmpty else {
            message = "Không đọc được định danh ứng dụng."
            return
        }
        select(id)
    }

    var body: some View {
        VStack(spacing: 16) {
            settingsCard {
                setting("Nhớ Việt / Anh theo ứng dụng", $custom.remember, "Ví dụ: Việt trong Mail, Anh trong Terminal.")
                Divider()
                setting("Tạm ngừng gõ và gõ tắt trong game", $custom.detectGames, "Tự loại trừ trò chơi, kể cả game Steam.")
            }
            HStack(alignment: .top, spacing: 16) {
                EntryList(ids: appIDs, selection: Binding(get: { draft.id }, set: { select($0) }),
                          empty: "Chưa có quy tắc nào") { id in
                    HStack {
                        Text(name(id)).truncationMode(.middle)
                        Spacer()
                        Text(detail(id)).foregroundStyle(.secondary)
                    }.help(id)
                } actions: {
                    Button("Chọn ứng dụng…", action: chooseApplication)
                    Button("Ứng dụng vừa dùng") { select(recent) }
                        .disabled(recent.isEmpty).help(recent)
                }
                VStack(alignment: .leading, spacing: 10) {
                    Text("Ứng dụng").foregroundStyle(.secondary)
                    Text(draft.id.map(name) ?? " ")
                        .lineLimit(1).truncationMode(.middle)
                        .padding(.horizontal, 10).frame(maxWidth: .infinity, minHeight: 32, alignment: .leading)
                        .background(.background.opacity(0.55), in: RoundedRectangle(cornerRadius: 8))
                        .accessibilityLabel("Ứng dụng: " + (draft.id.map(name) ?? "Chưa chọn"))
                        .help(draft.id ?? "Chọn một ứng dụng để đặt quy tắc.")
                    Text("Quy tắc").foregroundStyle(.secondary)
                    Picker("Quy tắc", selection: $draft.mode) {
                        ForEach(AppMode.allCases, id: \.self) { mode in
                            Text(mode == .automatic ? "Theo mặc định" : mode.rawValue).tag(mode)
                        }
                    }
                    .labelsHidden().pickerStyle(.radioGroup).padding(8)
                    .frame(maxWidth: .infinity, minHeight: 104, maxHeight: 150, alignment: .leading)
                    .background(.primary.opacity(0.045), in: RoundedRectangle(cornerRadius: 10))
                    HStack {
                        Spacer()
                        Button("Xóa") { draft.delete(in: &custom) }
                            .disabled(!appIDs.contains(draft.id ?? ""))
                        Button("Lưu") { draft.save(in: &custom) }
                            .buttonStyle(.borderedProminent).disabled(draft.id == nil)
                    }
                    Text(message.isEmpty ? "Quy tắc ở đây được ưu tiên hơn." : message)
                        .font(.callout).foregroundStyle(.secondary)
                }
                .frame(maxWidth: .infinity)
            }
        }
    }
}

struct MacroDraft {
    private(set) var id: String?
    var key: String
    var text: String

    init(_ id: String? = nil, in macros: [String: String] = [:]) {
        self.id = id
        key = id ?? ""
        text = id.flatMap { macros[$0] } ?? ""
    }

    func valid(in macros: [String: String]) -> Bool {
        MacroFile.valid(key: key, value: text)
            && (key.lowercased() == id || macros[key.lowercased()] == nil)
            && (id != nil || macros.count < MacroFile.maxEntries)
    }

    mutating func save(in macros: inout [String: String]) {
        guard valid(in: macros) else { return }
        if let id { macros[id] = nil }
        key = key.lowercased()
        id = key
        macros[key] = text
    }

    mutating func delete(in macros: inout [String: String]) {
        if let id { macros[id] = nil }
        self = MacroDraft()
    }
}

@MainActor
struct MacroPanel: View {
    @Binding var options: KeyboardPreferences
    @State private var draft = MacroDraft()
    @State private var message = ""
    @State private var candidate: [String: String]?
    @State private var confirmImport = false
    @FocusState private var enteringKey: Bool

    private func select(_ id: String?) {
        draft = MacroDraft(id, in: options.custom.macros)
        message = ""
    }

    private func load() {
        let panel = NSOpenPanel()
        panel.title = "Nhập bảng gõ tắt"
        guard panel.runModal() == .OK, let url = panel.url else { return }
        do {
            let info = try url.resourceValues(forKeys: [.fileSizeKey, .isRegularFileKey])
            guard info.isRegularFile == true, let bytes = info.fileSize, bytes <= MacroFile.maxBytes else {
                throw MacroFile.Problem("Hãy chọn một tệp văn bản tối đa 16 MB.")
            }
            candidate = try MacroFile.imported(Data(contentsOf: url), into: options.custom.macros)
            confirmImport = true
        } catch { message = error.localizedDescription }
    }

    private func export() {
        let panel = NSSavePanel()
        panel.nameFieldStringValue = "SKey-macros.txt"
        guard panel.runModal() == .OK, let url = panel.url else { return }
        do { try MacroFile.exported(options.custom.macros).write(to: url, options: .atomic) }
        catch { message = error.localizedDescription }
    }

    var body: some View {
        VStack(spacing: 16) {
            settingsCard {
                setting("Bật gõ tắt", $options.custom.expand, "Gõ từ viết tắt rồi nhấn cách, ví dụ vn → Việt Nam.")
                Divider()
                setting("Cả khi tắt tiếng Việt", $options.custom.expandEnglish, "Gõ tắt ngay cả khi chọn Tiếng Anh.")
            }
            HStack(alignment: .top, spacing: 16) {
                EntryList(ids: options.custom.macros.keys.sorted(), selection: Binding(get: { draft.id }, set: { select($0) }),
                          empty: "Chưa có mục gõ tắt nào") { id in
                    HStack {
                        Text(id).frame(width: 80, alignment: .leading).help(id)
                        Text(options.custom.macros[id] ?? "").foregroundStyle(.secondary)
                    }
                } actions: {
                    Button(action: load) { Text("Nhập…").frame(minWidth: 84) }
                    Button(action: export) { Text("Xuất…").frame(minWidth: 84) }.disabled(options.custom.macros.isEmpty)
                }
                VStack(alignment: .leading, spacing: 10) {
                    Text("Viết tắt").foregroundStyle(.secondary)
                    TextField("Viết tắt", text: $draft.key, prompt: Text(""))
                        .textFieldStyle(.roundedBorder).controlSize(.large)
                        .focused($enteringKey).help("Dùng 1–32 chữ cái A–Z hoặc số, ví dụ vn.")
                    Text("Thay bằng").foregroundStyle(.secondary)
                    MacroInput(text: $draft.text, options: $options)
                        .padding(6)
                        .frame(minHeight: 90, maxHeight: 150)
                        .background(.background.opacity(0.55), in: RoundedRectangle(cornerRadius: 8))
                        .accessibilityLabel("Thay bằng").help("Tối đa 1.024 đơn vị UTF-16, ví dụ Việt Nam.")
                    HStack {
                        Button("Mới") { select(nil); enteringKey = true }
                        Spacer()
                        Button("Xóa") { draft.delete(in: &options.custom.macros) }.disabled(draft.id == nil)
                        Button("Lưu") { draft.save(in: &options.custom.macros) }
                            .buttonStyle(.borderedProminent).disabled(!draft.valid(in: options.custom.macros))
                    }
                    Text(message.isEmpty ? "Nhấn phím cách để bung từ viết tắt." : message)
                        .font(.callout).foregroundStyle(.secondary)
                }
                .frame(maxWidth: .infinity)
            }
        }
        .alert("Gộp bảng gõ tắt?", isPresented: $confirmImport) {
            Button("Gộp") {
                if let merged = candidate { options.custom.macros = merged; draft = MacroDraft() }
                candidate = nil
            }
            Button("Hủy", role: .cancel) { candidate = nil }
        } message: {
            Text("Các từ trùng sẽ dùng nội dung mới. Sau khi gộp có \(candidate?.count ?? 0) mục.")
        }
    }
}

// Mouse and window observation lasts only for the active capture.
private final class CaptureButton: NSButton {
    var accept: (KeyChord) -> Bool = { _ in false }
    var allowEscape = false
    var label = ""
    override func accessibilityLabel() -> String? { label + ": " + title }
    var current = "" { didSet { if !recording { title = current } } }
    private var gesture = ModifierGesture()
    private static let cancelOn = [NSWindow.didResignKeyNotification, NSWindow.willCloseNotification]
    private var mouseMonitor: Any?
    private var recording: Bool { mouseMonitor != nil }
    override var acceptsFirstResponder: Bool { true }

    @objc func beginCapture() {
        guard let window, window.makeFirstResponder(self) else { return }
        gesture = ModifierGesture()
        title = "Nhấn tổ hợp…"
        guard !recording else { return }
        for name in Self.cancelOn {
            NotificationCenter.default.addObserver(self, selector: #selector(endCapture), name: name, object: window)
        }
        mouseMonitor = NSEvent.addLocalMonitorForEvents(matching: [.leftMouseDown, .rightMouseDown, .otherMouseDown]) {
            [weak self] event in
            guard let self else { return event }
            let inside = event.window === self.window
                && self.bounds.contains(self.convert(event.locationInWindow, from: nil))
            if !inside { self.endCapture() }
            return event
        }
    }

    @objc private func endCapture(_ note: Notification? = nil) {
        guard let mouseMonitor else { return }
        NSEvent.removeMonitor(mouseMonitor)
        self.mouseMonitor = nil
        for name in Self.cancelOn {
            NotificationCenter.default.removeObserver(self, name: name, object: window)
        }
        title = current
    }

    override func viewWillMove(toWindow newWindow: NSWindow?) {
        if newWindow !== window { endCapture() }
        super.viewWillMove(toWindow: newWindow)
    }

    override func resignFirstResponder() -> Bool {
        endCapture()
        return super.resignFirstResponder()
    }

    private func shouldRecord(_ event: NSEvent) -> Bool {
        guard recording else { return false }
        if KeyChord.flags(event) == KeyChord.command,
           let key = event.charactersIgnoringModifiers?.lowercased(), key == "w" || key == "q" {
            endCapture()
            return false
        }
        return true
    }

    override func performKeyEquivalent(with event: NSEvent) -> Bool {
        guard shouldRecord(event) else { return super.performKeyEquivalent(with: event) }
        capture(event)
        return true
    }

    override func flagsChanged(with event: NSEvent) {
        guard recording else { super.flagsChanged(with: event); return }
        guard let chord = gesture.change(KeyChord.flags(event)) else { return }
        guard accept(chord) else { title = "Phím đã dùng"; return }
        endCapture()
        window?.makeFirstResponder(nil)
    }

    override func keyDown(with event: NSEvent) {
        guard shouldRecord(event) else { super.keyDown(with: event); return }
        capture(event)
    }

    private func capture(_ event: NSEvent) {
        gesture.cancel()
        let flags = KeyChord.flags(event)
        let chord: KeyChord?
        switch event.keyCode {
        case 51, 117: chord = .cleared
        case 53: chord = allowEscape ? .escape : nil
        default:
            chord = KeyChord.capture(code: event.keyCode, modifiers: flags,
                                     characters: event.charactersIgnoringModifiers ?? "")
            guard chord != nil else { title = "Phím không hợp lệ"; return }
        }
        if let chord, !accept(chord) { title = "Phím đã dùng"; return }
        endCapture()
        window?.makeFirstResponder(nil)
    }
}

private struct Recorder: NSViewRepresentable {
    @Binding var key: KeyChord
    let other: KeyChord
    let label: String
    var allowEscape = false

    func sizeThatFits(_ proposal: ProposedViewSize, nsView: CaptureButton, context: Context) -> CGSize? {
        CGSize(width: 168, height: 28)
    }

    func makeNSView(context: Context) -> CaptureButton {
        let button = CaptureButton()
        button.target = button
        button.action = #selector(CaptureButton.beginCapture)
        button.bezelStyle = .rounded
        return button
    }

    func updateNSView(_ button: CaptureButton, context: Context) {
        button.isEnabled = context.environment.isEnabled
        button.current = key.title
        button.label = label
        button.allowEscape = allowEscape
        button.accept = { chord in
            guard !other.matches(chord.code, chord.modifiers) else { return false }
            key = chord
            return true
        }
    }
}

import AppKit
import SwiftUI

struct Glass: NSViewRepresentable {
    func makeNSView(context: Context) -> NSVisualEffectView {
        let view = NSVisualEffectView()
        view.material = .popover
        view.blendingMode = .behindWindow
        view.state = .active
        return view
    }

    func updateNSView(_ view: NSVisualEffectView, context: Context) {}
}

private struct MenuRow: View {
    let symbol: String
    let title: String
    var hint = ""
    var accent = false
    let action: () -> Void
    @State private var hovered = false

    var body: some View {
        Button(action: action) {
            HStack(spacing: 9) {
                Image(systemName: symbol).frame(width: 19)
                Text(title).lineLimit(1).truncationMode(.middle)
                Spacer(minLength: 2)
                if !hint.isEmpty { Text(hint).foregroundStyle(.secondary) }
            }
            .padding(.horizontal, 8).frame(height: 32)
            .foregroundColor(accent ? .accentColor : .primary)
            .background(hovered ? Color.primary.opacity(0.09) : Color.clear,
                        in: RoundedRectangle(cornerRadius: 7))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { hovered = $0 }
    }
}

@MainActor
struct PopoverView: View {
    @ObservedObject var agent: Agent
    @ObservedObject private var updater = Updater.shared

    private func card<Content: View>(@ViewBuilder _ content: () -> Content) -> some View {
        VStack(spacing: 1, content: content)
            .padding(5)
            .background(Color.primary.opacity(0.06), in: RoundedRectangle(cornerRadius: 10, style: .continuous))
    }

    private var language: some View {
        card {
            HStack(spacing: 10) {
                Image(systemName: "globe.asia.australia.fill")
                    .font(.system(size: 22)).foregroundStyle(agent.enabled ? Color.accentColor : .secondary)
                VStack(alignment: .leading, spacing: 2) {
                    Text("Gõ Tiếng Việt").fontWeight(.semibold)
                    Text(agent.mode == .automatic ? agent.options.custom.toggle.title : agent.mode.rawValue)
                        .font(.caption).foregroundStyle(.secondary)
                }
                Spacer()
                Toggle("Gõ Tiếng Việt", isOn: Binding(get: { agent.enabled },
                    set: { if $0 != agent.enabled { agent.toggleLanguage() } }))
                    .toggleStyle(.switch).labelsHidden().disabled(agent.mode != .automatic)
            }.padding(8)
        }
    }

    private func segment(_ label: String, index: Int) -> some View {
        let selected = agent.options.methodIndex == index
        let name = KeyboardPreferences.methods[index]
        return Button {
            agent.options.methodIndex = index
        } label: {
            Text(label).font(.callout.weight(.medium))
                .frame(maxWidth: .infinity).frame(height: 25)
                .foregroundColor(selected ? .white : .primary)
                .background(selected ? Color.accentColor : Color.clear, in: Capsule())
                .contentShape(Capsule())
        }
        .buttonStyle(.plain)
        .help(name)
        .accessibilityLabel(name)
        .accessibilityAddTraits(selected ? .isSelected : [])
    }

    private var methods: some View {
        card {
            VStack(alignment: .leading, spacing: 7) {
                Text("Kiểu gõ").font(.callout.weight(.semibold))
                HStack(spacing: 0) {
                    segment("Telex", index: 0)
                    segment("VNI", index: 1)
                    segment("ST1", index: 2)
                    segment("ST2", index: 3)
                }
                .padding(2)
                .background(Color.primary.opacity(0.06), in: Capsule())
            }.padding(7)
        }
    }

    private func tile(_ title: String, symbol: String, help: String, isOn: Binding<Bool>) -> some View {
        let active = isOn.wrappedValue
        return Button {
            isOn.wrappedValue.toggle()
        } label: {
            VStack(spacing: 5) {
                Image(systemName: symbol).font(.system(size: 16, weight: .medium)).frame(height: 20)
                Text(title).font(.caption.weight(.medium)).lineLimit(1)
            }
            .frame(maxWidth: .infinity).frame(height: 56)
            .foregroundColor(active ? .white : .primary)
            .background(active ? Color.accentColor : Color.primary.opacity(0.06),
                        in: RoundedRectangle(cornerRadius: 10, style: .continuous))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .help(help)
        .accessibilityLabel(help)
        .accessibilityValue(active ? "Bật" : "Tắt")
    }

    private var quickSettings: some View {
        HStack(spacing: 6) {
            tile("Chính tả", symbol: "textformat.abc", help: "Tự khôi phục từ tiếng Anh",
                 isOn: $agent.options.custom.spelling)
            tile("Gõ tắt", symbol: "bolt.fill", help: "Gõ tắt (Macro)",
                 isOn: $agent.options.custom.expand)
            tile("Theo ứng dụng", symbol: "square.grid.2x2.fill", help: "Nhớ Việt / Anh theo ứng dụng",
                 isOn: $agent.options.custom.remember)
                .frame(width: 104)
        }
    }

    private var footer: some View {
        card {
            MenuRow(symbol: "text.badge.plus", title: "Quản lý Macro…") { agent.openSettings(.macros) }
            if let release = updater.available {
                MenuRow(symbol: "arrow.triangle.2.circlepath",
                        title: updater.installing ? "Đang cập nhật…" : "Cập nhật SKey \(release.tag)…",
                        accent: true) {
                    if release.installable { updater.install(release) }
                    else { NSWorkspace.shared.open(ReleaseInfo.releases) }
                }.disabled(updater.installing)
            } else {
                MenuRow(symbol: "arrow.triangle.2.circlepath", title: "Kiểm tra cập nhật…") {
                    agent.openSettings(.about)
                    updater.checkManually()
                }.disabled(updater.checking)
            }
            MenuRow(symbol: "gearshape", title: "Bảng điều khiển…", hint: "⌘,") {
                agent.openSettings()
            }.keyboardShortcut(",", modifiers: .command)
            MenuRow(symbol: "power", title: "Thoát SKey", hint: "⌘Q") {
                NSApp.terminate(nil)
            }.keyboardShortcut("q", modifiers: .command)
        }
    }

    var body: some View {
        VStack(spacing: 7) {
            if !agent.trusted {
                card {
                    HStack {
                        Label("Cần quyền", systemImage: "hand.raised.fill")
                            .font(.caption.bold()).foregroundStyle(.orange)
                            .padding(.horizontal, 9).padding(.vertical, 4)
                            .background(.orange.opacity(0.15), in: Capsule())
                        Spacer()
                    }.padding(.horizontal, 8).padding(.top, 5)
                    MenuRow(symbol: "lock.open", title: "Cấp quyền Accessibility…",
                            action: agent.requestTrust)
                }
            } else if !agent.running {
                card { MenuRow(symbol: "arrow.clockwise", title: "Thử bật lại bộ gõ", action: agent.checkTrust) }
            }
            language
            methods
            quickSettings
            footer
        }
        .padding(10).frame(width: 292).fixedSize(horizontal: false, vertical: true)
        .background(Glass().ignoresSafeArea())
        .background {
            GeometryReader { geometry in
                Color.clear.onAppear { agent.resizePopover(geometry.size) }
                    .onChange(of: geometry.size) { agent.resizePopover($0) }
            }
        }
    }
}

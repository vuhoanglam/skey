import AppKit
import SwiftUI

enum SettingsSection: String, CaseIterable, Identifiable {
    case typing = "Bảng điều khiển"
    case macros = "Gõ tắt"
    case apps = "Ứng dụng"
    case preview = "Gõ thử"
    case about = "Giới thiệu"

    var id: Self { self }
    var symbol: String {
        switch self {
        case .typing: return "keyboard"
        case .apps: return "square.grid.2x2.fill"
        case .macros: return "bolt.fill"
        case .preview: return "pencil"
        case .about: return "info.circle.fill"
        }
    }
}

@MainActor
func makeSettingsWindow(agent: Agent) -> NSWindow {
    let controller = NSHostingController(rootView: SettingsContent(agent: agent))
    controller.sizingOptions = []
    let window = NSWindow(contentViewController: controller)
    window.styleMask = [.titled, .closable, .miniaturizable, .resizable, .fullSizeContentView]
    window.titlebarAppearsTransparent = true
    window.titleVisibility = .hidden
    window.isOpaque = false
    window.backgroundColor = .clear
    window.isMovableByWindowBackground = true
    window.title = "SKey"
    window.isReleasedWhenClosed = false
    window.contentMinSize = NSSize(width: 790, height: 480)
    window.setContentSize(NSSize(width: 850, height: 560))
    window.center()
    window.setFrameAutosaveName("SKey.Settings")
    return window
}

@MainActor
private struct SettingsContent: View {
    @ObservedObject var agent: Agent
    @ObservedObject private var updater = Updater.shared
    @Environment(\.accessibilityReduceTransparency) private var opaque

    private var sidebar: some View {
        VStack(alignment: .leading, spacing: 16) {
            HStack(spacing: 9) {
                Image(nsImage: NSApp.applicationIconImage)
                    .resizable().frame(width: 38, height: 38)
                Text("SKey").font(.title2.bold())
                Text(Updater.version).foregroundStyle(.secondary)
            }.padding(.horizontal, 16)
            List(selection: Binding<SettingsSection?>(
                get: { agent.section }, set: { if let page = $0 { agent.section = page } })) {
                ForEach(SettingsSection.allCases) { page in
                    Label(page.rawValue, systemImage: page.symbol).padding(.vertical, 6).tag(page)
                }
            }.listStyle(.sidebar).scrollContentBackground(.hidden)
            Picker("Chủ đề", selection: $agent.options.appearance) {
                Label("Hệ thống", systemImage: "display").tag(0)
                Label("Sáng", systemImage: "sun.max").tag(1)
                Label("Tối", systemImage: "moon").tag(2)
            }
            .pickerStyle(.segmented).labelStyle(.iconOnly).labelsHidden()
            .help("Chủ đề: theo hệ thống, sáng hoặc tối.")
            .padding([.horizontal, .bottom], 18)
        }
        .frame(width: 208)
        .padding(.top, 36)
        .background {
            if opaque { Color(nsColor: .windowBackgroundColor) }
            else { Glass() }
        }
    }

    private var heading: some View {
        HStack {
            Text(agent.section.rawValue).font(.title2.bold())
            Spacer()
            if agent.section == .typing {
                if !agent.trusted {
                    Button("Cấp quyền Accessibility…", action: agent.requestTrust)
                } else if !agent.running {
                    Button("Thử bật lại bộ gõ", action: agent.checkTrust)
                }
            }
        }
        .frame(height: 38)
        .padding(.horizontal, 22).padding(.top, 36)
    }

    var body: some View {
        HStack(spacing: 0) {
            sidebar
                .overlay(alignment: .trailing) { Divider() }
            VStack(alignment: .leading, spacing: 0) {
                heading
                detail
                    .padding(.horizontal, 22).padding(.vertical, 16)
                    .frame(maxWidth: .infinity, minHeight: 0, maxHeight: .infinity, alignment: .top)
                    .id(agent.section)
            }
            .background {
                if opaque { Color(nsColor: .controlBackgroundColor) }
                else { Glass().overlay(Color(nsColor: .windowBackgroundColor).opacity(0.28)) }
            }
        }
        .ignoresSafeArea()
        .alert("Không thể đọc hoặc lưu tùy chọn", isPresented: $agent.saveError) {
            Button("Đóng") {}
        } message: {
            Text("Kiểm tra tệp và quyền truy cập Application Support/SKey. Tùy chọn mới chỉ có hiệu lực trong phiên này.")
        }
    }

    @ViewBuilder private var detail: some View {
        switch agent.section {
        case .typing: ScrollView { TypingPanel(options: $agent.options) }
        case .macros: MacroPanel(options: $agent.options)
        case .apps: AppsPanel(custom: $agent.options.custom, recent: agent.target.id)
        case .preview: PreviewPanel(options: $agent.options)
        case .about: ScrollView { about }
        }
    }

    private var about: some View {
        VStack(alignment: .leading, spacing: 12) {
            settingsCard {
                HStack(spacing: 12) {
                    Image(nsImage: NSApp.applicationIconImage)
                        .resizable().frame(width: 64, height: 64)
                    VStack(alignment: .leading, spacing: 4) {
                        Text("SKey \(Updater.version)").font(.title2.bold())
                        Text("Bộ gõ tiếng Việt cho Windows và macOS · Telex và VNI")
                            .foregroundStyle(.secondary)
                    }
                    Spacer()
                }.padding(.vertical, 12)
                Divider()
                HStack {
                    Text("Tác giả").frame(width: 68, alignment: .leading)
                    Text("Vu Hoang Lam")
                    Spacer()
                    Link("vhlam.com", destination: URL(string: "https://vhlam.com")!)
                        .buttonStyle(.bordered)
                }.frame(minHeight: 48)
            }
            Text("Phiên bản").foregroundStyle(.secondary).padding(.top, 12)
            settingsCard {
                Toggle(isOn: $agent.options.autoUpdate) {
                    HStack { Text("Tự động kiểm tra cập nhật"); Spacer() }
                }
                .toggleStyle(.switch).frame(minHeight: 48)
                .help("Kiểm tra phiên bản trên GitHub khi mở máy và mỗi 3 giờ.")
                Divider()
                HStack {
                    Text(updater.status.isEmpty ? "Kiểm tra bản mới" : updater.status)
                    Spacer()
                    if let release = updater.available, release.installable {
                        Button(updater.installing ? "Đang cập nhật…" : "Cập nhật \(release.tag)…") {
                            updater.install(release)
                        }.buttonStyle(.borderedProminent).disabled(updater.installing)
                    }
                    Button("Kiểm tra…", action: updater.checkManually).disabled(updater.checking)
                }.frame(minHeight: 48)
                Divider()
                HStack {
                    Text("Trang phát hành")
                    Spacer()
                    Link("Mở GitHub", destination: ReleaseInfo.releases).buttonStyle(.bordered)
                }.frame(minHeight: 48)
            }
        }
    }
}

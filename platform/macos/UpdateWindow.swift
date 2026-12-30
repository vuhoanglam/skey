import SwiftUI

enum UpdateStage: Sendable {
    case downloading(Int, Int64?)
    case verifying, replacing, relaunching
    case failed(String)

    var fraction: Double? {
        guard case let .downloading(bytes, total?) = self, total > 0, bytes >= 0, bytes <= total else { return nil }
        return Double(bytes) / Double(total)
    }

    var title: String {
        switch self {
        case .downloading: return "Đang tải SKey…"
        case .verifying: return "Đang xác minh bản cập nhật…"
        case .replacing: return "Đang cập nhật SKey…"
        case .relaunching: return "Đang mở lại SKey…"
        case .failed: return "Không thể cập nhật SKey"
        }
    }
}

typealias UpdateReport = @Sendable (UpdateStage) -> Void

private struct UpdateCard: View {
    let version: String
    var stage: UpdateStage = .downloading(0, nil)
    let dismiss: () -> Void
    let retry: () -> Void
    @Environment(\.accessibilityReduceMotion) private var reduceMotion

    var body: some View {
        VStack(spacing: 0) {
            Image(nsImage: NSApp.applicationIconImage)
                .resizable().frame(width: 80, height: 80).accessibilityHidden(true)
            Text(stage.title).font(.system(size: 17, weight: .semibold)).padding(.top, 12)
                .accessibilityAddTraits(.isHeader)
            if case .failed(let message) = stage {
                Text(message).foregroundStyle(.secondary).multilineTextAlignment(.center)
                    .fixedSize(horizontal: false, vertical: true).padding(.top, 8)
                HStack(spacing: 10) {
                    Button("Đóng", action: dismiss).keyboardShortcut(.cancelAction)
                    Button("Thử lại", action: retry).buttonStyle(.borderedProminent)
                        .keyboardShortcut(.defaultAction)
                }
                .controlSize(.large).padding(.top, 20)
            } else {
                Text("Phiên bản \(version)").font(.callout).foregroundStyle(.secondary).padding(.top, 5)
                progress.font(.caption.monospacedDigit()).foregroundStyle(.secondary)
                    .padding(.top, 24)
            }
        }
        .padding(.horizontal, 32).padding(.vertical, 26)
        .frame(width: 336)
        .background(Color(nsColor: .windowBackgroundColor))
        .clipShape(RoundedRectangle(cornerRadius: 20))
        .overlay(RoundedRectangle(cornerRadius: 20).strokeBorder(.separator, lineWidth: 0.5))
    }

    private var progress: some View {
        VStack(spacing: 8) {
            GeometryReader { geo in
                Capsule().fill(.secondary.opacity(0.16))
                    .overlay(alignment: .leading) {
                        if let fraction = stage.fraction {
                            Capsule().fill(Color.accentColor).frame(width: geo.size.width * fraction)
                                .animation(reduceMotion ? nil : .linear(duration: 0.08), value: fraction)
                        } else {
                            TimelineView(.animation(minimumInterval: 1 / 30, paused: reduceMotion)) { time in
                                let x = reduceMotion ? 0.5 : 0.5 - cos(time.date.timeIntervalSinceReferenceDate * 4) / 2
                                Capsule().fill(Color.accentColor).frame(width: geo.size.width * 0.35)
                                    .offset(x: geo.size.width * 0.65 * x)
                            }
                        }
                    }
            }
            .frame(height: 4)
            .accessibilityRepresentation {
                ProgressView(value: stage.fraction) { Text(stage.title) }
            }
            HStack {
                if case .downloading(let bytes, let total) = stage, bytes > 0 {
                    if let total, let fraction = stage.fraction {
                        Text("\(size(Int64(bytes))) / \(size(total))")
                        Spacer()
                        Text(fraction, format: .percent.precision(.fractionLength(0)))
                    } else {
                        Text("Đã tải \(size(Int64(bytes)))")
                    }
                }
            }
            .frame(height: 14)
            .accessibilityElement(children: .combine)
        }
    }

    private func size(_ bytes: Int64) -> String {
        ByteCountFormatter.string(fromByteCount: bytes, countStyle: .file)
    }
}

/// One panel per explicit install, retained only until dismissal or relaunch.
@MainActor
final class UpdateWindow: NSPanel {
    private let host: NSHostingView<UpdateCard>
    override var canBecomeKey: Bool { true }

    init(version: String, dismiss: @escaping () -> Void, retry: @escaping () -> Void) {
        host = NSHostingView(rootView: UpdateCard(version: version, dismiss: dismiss, retry: retry))
        super.init(contentRect: NSRect(origin: .zero, size: host.fittingSize), styleMask: .borderless,
                   backing: .buffered, defer: false)
        title = "Cập nhật SKey"
        isReleasedWhenClosed = false
        hidesOnDeactivate = false
        isMovableByWindowBackground = true
        isOpaque = false
        backgroundColor = .clear
        hasShadow = true
        contentView = host
        center()
    }

    func display(_ stage: UpdateStage) {
        let previous = host.rootView.stage
        host.rootView.stage = stage
        if case .failed = stage { setContentSize(host.fittingSize) }
        guard previous.title != stage.title else { return }
        // The exchange and launch can finish within the same run loop turn.
        host.displayIfNeeded()
        let announcement: String
        if case .failed(let message) = stage { announcement = "\(stage.title). \(message)" }
        else { announcement = stage.title }
        NSAccessibility.post(element: self, notification: .announcementRequested,
                             userInfo: [.announcement: announcement, .priority: NSAccessibilityPriorityLevel.medium.rawValue])
    }

    override func performClose(_ sender: Any?) {
        if case .failed = host.rootView.stage { host.rootView.dismiss() }
    }
}

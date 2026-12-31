import AppKit
import ApplicationServices
import CoreGraphics
import CoreText
import Darwin
import os
import SwiftUI

private extension AppIdentity {
    init(_ app: NSRunningApplication) {
        let url = app.bundleURL
        let category = url.flatMap { Bundle(url: $0) }?
            .object(forInfoDictionaryKey: "LSApplicationCategoryType") as? String
        self.init(id: app.bundleIdentifier ?? "", isGame: Self.game(category: category, path: url?.path))
    }
}

private func attribute(_ element: AXUIElement, _ name: String) -> CFTypeRef? {
    var value: CFTypeRef?
    guard AXUIElementCopyAttributeValue(element, name as CFString, &value) == .success else { return nil }
    return value
}

// Non-text elements (notably Safari's Start Page) can inform completion
// policy, but must never be used as the composing field's identity.
private struct AXFocus {
    var element: AXUIElement?
    var role: String?

    func hasInlineCompletion(_ profile: AppQuirks, erasing: Bool) -> Bool {
        var length: Int?
        if let element, let raw = attribute(element, kAXSelectedTextRangeAttribute),
           CFGetTypeID(raw) == AXValueGetTypeID() {
            let value = raw as! AXValue
            var range = CFRange(location: 0, length: 0)
            if AXValueGetType(value) == .cfRange, AXValueGetValue(value, .cfRange, &range) {
                length = range.length
            }
        }
        return profile.hasCompletion(selectionLength: length, role: role,
            subrole: element.flatMap { attribute($0, kAXSubroleAttribute) as? String }, erasing: erasing)
    }
}

// CGEvent is mutable and not Sendable. Only newly created events and
// independent copies enter this batch. After construction the serial output
// queue owns them exclusively; no event reference escapes.
private struct EventBatch: @unchecked Sendable {
    private let events: [CGEvent]

    init?(_ strokes: [HookEngine.Stroke], original: CGEvent) {
        var events = [CGEvent]()
        events.reserveCapacity(strokes.count * 2)
        for stroke in strokes {
            for down in [true, false] {
                let event: CGEvent
                if stroke == .delimiter {
                    guard let copy = original.copy() else { return nil }
                    copy.type = down ? .keyDown : .keyUp
                    event = copy
                } else {
                    let code: CGKeyCode = stroke == .backspace ? 51 : 0
                    guard let key = CGEvent(keyboardEventSource: nil, virtualKey: code, keyDown: down)
                    else { return nil }
                    if case .unicode(let units) = stroke {
                        units.withUnsafeBufferPointer {
                            key.keyboardSetUnicodeString(stringLength: $0.count, unicodeString: $0.baseAddress!)
                        }
                    }
                    key.flags = []
                    event = key
                }
                event.setIntegerValueField(.eventSourceUserData, value: skeyHookTag)
                events.append(event)
            }
        }
        self.events = events
    }

    func postPair(at index: Int) {
        events[2 * index].post(tap: .cgSessionEventTap)
        events[2 * index + 1].post(tap: .cgSessionEventTap)
    }
}

private struct OutputState {
    var inFlight = 0
    var generation: UInt = 0
}

@MainActor
final class Agent: NSObject, NSApplicationDelegate, ObservableObject {
    private let store = PreferenceStore()
    private let engine = HookEngine(KeyboardPreferences())
    private let systemWide = AXUIElementCreateSystemWide()
    private var focus = AXFocus()
    private var targetPID: pid_t?
    private var sessionActive = true
    private let output = DispatchQueue(label: "skey.output", qos: .userInteractive)
    private let pending = OSAllocatedUnfairLock(initialState: OutputState())
    private var tap: CFMachPort?
    private var permissionTimer: Timer?
    private var accessibilityGuide: AccessibilityGuide?
    private var savePending = false
    private lazy var item = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
    private let popover = NSPopover()
    private var settings: NSWindow?
    @Published var section: SettingsSection = .typing
    @Published private(set) var trusted = false
    @Published private(set) var running = false
    @Published private(set) var target = AppIdentity()
    @Published var saveError = false
    @Published var options = KeyboardPreferences() {
        didSet {
            guard options != oldValue else { return }
            configure()
            if options.autoUpdate != oldValue.autoUpdate { Updater.shared.scheduleChecks(options.autoUpdate) }
            // Never coordinate files or encode the user's macro table in a tap callback.
            if !savePending {
                savePending = true
                DispatchQueue.main.async { [weak self] in self?.save() }
            }
        }
    }

    var mode: AppMode { options.mode(in: target) }
    var enabled: Bool { options.resolved(in: target).enabled }

    private func save() {
        guard savePending else { return }
        savePending = false
        do { try store.save(options) }
        catch { saveError = true }
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        let updated = AppUpdate.waitForPreviousInstance()
        item.button?.target = self
        item.button?.action = #selector(showPopover)
        popover.behavior = .transient
        let controller = NSHostingController(rootView: PopoverView(agent: self))
        controller.sizingOptions = [.intrinsicContentSize, .preferredContentSize]
        popover.contentViewController = controller
        installMenus()

        do { options = try store.load() }
        catch { saveError = true }
        engine.toggle = { [weak self] in self?.toggleLanguage() }
        let workspace = NSWorkspace.shared.notificationCenter
        workspace.addObserver(self, selector: #selector(activated(_:)),
            name: NSWorkspace.didActivateApplicationNotification, object: nil)
        workspace.addObserver(self, selector: #selector(resignedSession(_:)),
            name: NSWorkspace.sessionDidResignActiveNotification, object: nil)
        workspace.addObserver(self, selector: #selector(resumedSession(_:)),
            name: NSWorkspace.sessionDidBecomeActiveNotification, object: nil)
        workspace.addObserver(self, selector: #selector(woke(_:)),
            name: NSWorkspace.didWakeNotification, object: nil)
        activated()
        checkTrust()
        Updater.shared.scheduleChecks(options.autoUpdate)
        if !trusted && !updated { showPopover() }
    }

    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        Updater.shared.replacing ? .terminateCancel : .terminateNow
    }

    func applicationWillTerminate(_ notification: Notification) {
        save()
        permissionTimer?.invalidate()
        if let tap { CFMachPortInvalidate(tap) }
    }

    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool {
        openSettings()
        return true
    }

    private func installMenus() {
        let menu = NSMenu()
        let app = NSMenu()
        menu.addItem(withTitle: "SKey", action: nil, keyEquivalent: "").submenu = app
        app.addItem(withTitle: "Bảng điều khiển…", action: #selector(showSettings), keyEquivalent: ",").target = self
        app.addItem(withTitle: "Đóng", action: #selector(NSWindow.performClose(_:)), keyEquivalent: "w")
        app.addItem(withTitle: "Thoát SKey", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        let edit = NSMenu(title: "Sửa")
        menu.addItem(withTitle: "Sửa", action: nil, keyEquivalent: "").submenu = edit
        for (name, action, key) in [("Hoàn tác", "undo:", "z"), ("Cắt", "cut:", "x"),
                                    ("Sao chép", "copy:", "c"), ("Dán", "paste:", "v"),
                                    ("Chọn tất cả", "selectAll:", "a")] {
            edit.addItem(withTitle: name, action: NSSelectorFromString(action), keyEquivalent: key)
        }
        NSApp.mainMenu = menu
    }

    @objc private func showSettings() { openSettings() }

    func openSettings(_ page: SettingsSection = .typing) {
        popover.performClose(nil)
        section = page
        if settings == nil { settings = makeSettingsWindow(agent: self) }
        NSApp.activate(ignoringOtherApps: true)
        settings?.makeKeyAndOrderFront(nil)
    }

    @objc private func showPopover() {
        guard let button = item.button else { return }
        if popover.isShown { popover.performClose(nil); return }
        checkTrust()
        if let view = popover.contentViewController?.view { resizePopover(view.fittingSize) }
        popover.show(relativeTo: button.bounds, of: button, preferredEdge: .minY)
    }

    func resizePopover(_ size: CGSize) {
        if popover.contentSize != size { popover.contentSize = size }
    }

    func toggleLanguage() { options.toggle(in: target) }

    @objc private func activated(_ note: Notification? = nil) {
        engine.handle(.focus) { _ in false }
        if let front = NSWorkspace.shared.frontmostApplication, front != NSRunningApplication.current {
            targetPID = front.processIdentifier
            target = AppIdentity(front)
        }
        configure()
    }

    private func configure() {
        engine.configure(options, app: target)
        let appearance: NSAppearance.Name? = options.appearance == 0 ? nil : options.appearance == 1 ? .aqua : .darkAqua
        NSApp.appearance = appearance.flatMap { NSAppearance(named: $0) }
        updateBadge()
    }

    private func updateBadge() {
        let off = !running || mode == .exclude
        let vietnamese = enabled && !off
        let image = NSImage(size: NSSize(width: 20, height: 20), flipped: false) { _ in
            guard let context = NSGraphicsContext.current?.cgContext else { return false }
            context.saveGState()
            defer { context.restoreGState() }
            context.setShouldAntialias(true)
            context.setAllowsAntialiasing(true)
            context.setShouldSmoothFonts(true)

            // Standard 18x18 pt visible badge centered in a 20x20 pt canvas (1 pt margin).
            let badge = CGRect(x: 1, y: 1, width: 18, height: 18)
            let lineWidth: CGFloat = 1.25
            let alpha: CGFloat = off ? 0.45 : (vietnamese ? 1.0 : 0.82)

            let inset = badge.insetBy(dx: lineWidth / 2, dy: lineWidth / 2)
            let outline = NSBezierPath(roundedRect: inset, xRadius: 4.6, yRadius: 4.6)
            NSColor(white: 0, alpha: alpha).setStroke()
            outline.lineWidth = lineWidth
            outline.stroke()

            let label = off ? "–" : (vietnamese ? "V" : "E")
            let weight: NSFont.Weight = vietnamese ? .bold : .semibold
            let base = NSFont.systemFont(ofSize: 13.5, weight: weight)
            let font = base.fontDescriptor.withDesign(.rounded)
                .flatMap { NSFont(descriptor: $0, size: 13.5) } ?? base
            let attrs: [NSAttributedString.Key: Any] = [
                .font: font,
                .foregroundColor: NSColor(white: 0, alpha: alpha),
            ]
            let attr = NSAttributedString(string: label, attributes: attrs)
            let line = CTLineCreateWithAttributedString(attr)
            let bounds = CTLineGetBoundsWithOptions(line, .useGlyphPathBounds)
            let x = badge.midX - bounds.midX
            let y = badge.midY - bounds.midY
            context.textPosition = CGPoint(x: x, y: y)
            CTLineDraw(line, context)
            return true
        }
        image.isTemplate = true
        item.button?.image = image
        let title = off ? "Tạm ngừng" : enabled ? "Tiếng Việt" : "Tiếng Anh"
        item.button?.setAccessibilityTitle("SKey · " + title)
        item.button?.toolTip = "SKey · " + title
    }

    func requestTrust() {
        popover.performClose(nil)
        checkTrust()
        guard !trusted else { return }
        if accessibilityGuide == nil { accessibilityGuide = AccessibilityGuide() }
        accessibilityGuide?.openSettings()
    }

    private func interruptTap() {
        // Stop outstanding macros at a pair boundary, even across a quick login.
        pending.withLock { $0.generation &+= 1 }
        engine.handle(.interrupted) { _ in false }
    }

    @objc private func resignedSession(_ note: Notification) {
        sessionActive = false
        if let tap { CGEvent.tapEnable(tap: tap, enable: false) }
        interruptTap()
        running = false
        updateBadge()
    }

    @objc private func resumedSession(_ note: Notification) {
        sessionActive = true
        activated()
        checkTrust()
    }

    @objc private func woke(_ note: Notification) {
        if options.autoUpdate { Updater.shared.scheduleChecks(true) }
    }

    @objc private func pollTrust(_ timer: Timer) {
        // While waiting, don't republish unchanged state and redraw the UI every tick.
        if AXIsProcessTrusted() { checkTrust() }
    }

    func checkTrust() {
        trusted = AXIsProcessTrusted()
        if trusted {
            accessibilityGuide?.close()
            accessibilityGuide = nil
            permissionTimer?.invalidate()
            permissionTimer = nil
            if sessionActive {
                if let tap { CGEvent.tapEnable(tap: tap, enable: true) }
                else { startTap() }
            }
        } else {
            if let tap {
                CFMachPortInvalidate(tap)
                self.tap = nil
                interruptTap()
            }
            if permissionTimer == nil {
                permissionTimer = Timer.scheduledTimer(timeInterval: 1.5, target: self,
                    selector: #selector(pollTrust(_:)), userInfo: nil, repeats: true)
            }
        }
        running = sessionActive && tap != nil
        updateBadge()
    }

    private func startTap() {
        // The system-wide element sets the process default for AX requests.
        // Never wait out the normal multi-second AX timeout in the event tap.
        AXUIElementSetMessagingTimeout(systemWide, 0.01)
        let events: [CGEventType] = [.keyDown, .keyUp, .flagsChanged, .leftMouseDown,
                                     .rightMouseDown, .otherMouseDown]
        let mask = events.reduce(CGEventMask(0)) { $0 | (CGEventMask(1) << $1.rawValue) }
        guard let port = CGEvent.tapCreate(tap: .cghidEventTap, place: .headInsertEventTap,
            options: .defaultTap, eventsOfInterest: mask, callback: { _, type, event, pointer in
                let suppress = MainActor.assumeIsolated {
                    Unmanaged<Agent>.fromOpaque(pointer!).takeUnretainedValue().receive(type, event)
                }
                return suppress ? nil : Unmanaged.passUnretained(event)
            }, userInfo: Unmanaged.passUnretained(self).toOpaque()),
            let source = CFMachPortCreateRunLoopSource(nil, port, 0) else { return }
        tap = port
        CFRunLoopAddSource(CFRunLoopGetMain(), source, .commonModes)
        CGEvent.tapEnable(tap: port, enable: true)
    }

    private func syncFocus() {
        let front = NSWorkspace.shared.frontmostApplication
        let pid = front?.processIdentifier ?? 0
        guard engine.needsFocus(pid: pid) else { return }
        var field: AXUIElement?
        if let raw = attribute(systemWide, kAXFocusedUIElementAttribute),
           CFGetTypeID(raw) == AXUIElementGetTypeID() {
            field = (raw as! AXUIElement)
        }

        // Floating search panels can take focus above a browser without
        // activating their own app. Use the field's owner for app policy.
        var owner = pid
        if let element = field, AXUIElementGetPid(element, &owner) != .success {
            // Don't apply a browser's completion policy to an unknown owner.
            owner = pid
            field = nil
        }
        if owner != targetPID, owner != NSRunningApplication.current.processIdentifier {
            let app = owner == pid ? front : NSRunningApplication(processIdentifier: owner)
            targetPID = owner
            target = app.map { AppIdentity($0) } ?? AppIdentity()
            configure()
        }
        let role = field.flatMap { attribute($0, kAXRoleAttribute) as? String }
        focus = AXFocus(element: field, role: role)
        engine.updateFocus(pid: pid, field: AppQuirks.isTextInput(role) ? field : nil,
            description: field.flatMap { attribute($0, kAXDescriptionAttribute) as? String })
    }

    private func receive(_ type: CGEventType, _ event: CGEvent) -> Bool {
        if type == .tapDisabledByTimeout || type == .tapDisabledByUserInput {
            interruptTap()
            if !AXIsProcessTrusted() {
                DispatchQueue.main.async { [weak self] in self?.checkTrust() }
            } else if sessionActive, let tap {
                CGEvent.tapEnable(tap: tap, enable: true)
            }
            return false
        }
        let tag = event.getIntegerValueField(.eventSourceUserData)
        guard tag != skeyHookTag, sessionActive else { return false }
        // Never let the next physical key overtake posted edits. Key-ups
        // need no barrier, and an idle queue is never dispatched to.
        if type != .keyUp, pending.withLock({ $0.inFlight > 0 }) { output.sync {} }
        // Settings fields handle their own input, including local Vietnamese composition.
        if settings?.isKeyWindow == true || NSApp.keyWindow is UpdateWindow || NSApp.modalWindow != nil { return false }
        if type == .leftMouseDown || type == .rightMouseDown || type == .otherMouseDown {
            return engine.handle(.click) { _ in false }
        }
        let code = UInt16(truncatingIfNeeded: event.getIntegerValueField(.keyboardEventKeycode))
        let input: HookEngine.Input
        switch type {
        case .keyDown, .flagsChanged:
            guard let native = NSEvent(cgEvent: event) else {
                engine.handle(.interrupted) { _ in false }
                return false
            }
            let flags = KeyChord.flags(native)
            if type == .flagsChanged {
                if flags == 0 && options.custom.restore.code == KeyChord.modifiersOnly {
                    syncFocus()
                }
                input = .flags(flags)
            } else {
                syncFocus()
                let chars = native.characters?.unicodeScalars
                input = .down(code: code, flags: flags, scalar: chars?.count == 1 ? chars?.first?.value : nil,
                              repeatKey: event.getIntegerValueField(.keyboardEventAutorepeat) != 0)
            }
        case .keyUp: input = .up(code)
        default: return false
        }
        let injected = event.getIntegerValueField(.eventSourceUnixProcessID) > 0
        return engine.handle(input, userData: tag, injected: injected,
                             hasCompletion: { focus.hasInlineCompletion(engine.quirks, erasing: $0) }) {
            post($0, original: event, profile: engine.quirks)
        }
    }

    // Construct every event before posting any: allocation failure can still
    // safely pass the physical key. Never retry after the first post.
    private func post(_ strokes: [HookEngine.Stroke], original: CGEvent, profile: AppQuirks) -> Bool {
        guard let batch = EventBatch(strokes, original: original) else { return false }
        let generation = pending.withLock { state in
            state.inFlight += 1
            return state.generation
        }
        output.async { [pending] in
            defer { pending.withLock { $0.inFlight -= 1 } }
            for i in strokes.indices {
                if i > 0 { usleep(profile.delay(after: strokes[i - 1], before: strokes[i])) }
                guard pending.withLock({ $0.generation == generation }) else { return }
                batch.postPair(at: i)
            }
        }
        return true
    }
}

@main
enum SKey {
    @MainActor static func main() {
        let application = NSApplication.shared
        let agent = Agent()
        application.delegate = agent
        withExtendedLifetime(agent) { application.run() }
    }
}

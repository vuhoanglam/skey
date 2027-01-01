import Foundation
import CoreFoundation

let skeyHookTag: Int64 = 0x534B4559484F4F4B

/// A gesture is eligible only if it consisted entirely of modifiers. Remember
/// the peak even as the flags fall, so releasing a superset can't match a subset.
struct ModifierGesture {
    private var peak: UInt8 = 0
    private var cancelled = false

    mutating func cancel() { cancelled = peak != 0 }

    mutating func change(_ flags: UInt8, toggle: KeyChord = .cleared) -> KeyChord? {
        // Only the language toggle fires on first release. Recording and
        // restoration still wait for all modifiers to be up.
        let releasingToggle = toggle.code == KeyChord.modifiersOnly && peak == toggle.modifiers
            && flags != peak && flags & peak == flags
        if flags != 0 && !releasingToggle {
            if flags & ~peak != 0 {
                if peak & flags != peak { cancelled = true }
                peak |= flags
            }
            return nil
        }
        defer { self = ModifierGesture() }
        guard !cancelled else { return nil }
        return KeyChord.capture(code: KeyChord.modifiersOnly, modifiers: peak, characters: "")
    }
}

/// All editing decisions live here. The tap translates physical events and
/// submits a complete ordered batch; smoke uses the same path without Quartz.
final class HookEngine {
    enum Input {
        case down(code: UInt16, flags: UInt8, scalar: UInt32?, repeatKey: Bool = false)
        case up(UInt16)
        case flags(UInt8)
        case click, focus, interrupted
    }

    enum Stroke: Equatable, Sendable {
        case backspace
        case unicode([UInt16])
        case delimiter
    }

    private var state = sk_state()
    private var history = sk_macro()
    /// The words behind the caret, oldest first, and the spaces after each.
    /// Deleting back to a word gives it back.
    private var closed: [(word: sk_state, macro: sk_macro, spaces: Int)] = []
    private var gesture = ModifierGesture()
    private var consumed = Set<UInt16>()
    private var backspaced = false
    private var options = KeyboardPreferences()
    private var mode = AppMode.automatic
    private var focusedPID: Int32?
    private var focusedField: CFTypeRef?
    private var focusDirty = true
    private var appQuirks = AppQuirks.normal
    private var integratedTerminal = false
    var quirks: AppQuirks { appQuirks == .electron && integratedTerminal ? .terminal : appQuirks }
    var toggle: () -> Void = {}

    init(_ preferences: KeyboardPreferences, app: AppIdentity = AppIdentity()) {
        configure(preferences, app: app)
    }

    func configure(_ preferences: KeyboardPreferences, app: AppIdentity) {
        options = preferences.resolved(in: app)
        mode = preferences.mode(in: app)
        appQuirks = AppQuirks(app.id)
        reset()
    }

    func needsFocus(pid: Int32) -> Bool { focusDirty || focusedPID != pid }

    // AX may time out or supply a fresh proxy for the same field. Neither
    // interrupts composition, nor does first learning a field within a PID.
    func updateFocus(pid: Int32, field: CFTypeRef?, description: @autoclosure () -> String? = nil) {
        focusDirty = false
        if focusedPID != pid {
            interrupt()
            focusedPID = pid
            focusedField = nil
            integratedTerminal = false
        }
        guard let field else { return }
        if let old = focusedField {
            if CFEqual(old, field) { return }
            interrupt()
        }
        focusedField = field
        integratedTerminal = appQuirks == .electron && description()?.hasPrefix("Terminal") == true
    }

    private func interrupt() {
        gesture = ModifierGesture()
        consumed.removeAll()
        reset()
    }

    private func reset() {
        history = sk_macro()
        closed.removeAll(keepingCapacity: true)
        backspaced = false
        // An unrelated shortcut can leave two modifiers held as it unwinds.
        // Keep cancelling until all flags are up.
        gesture.cancel()
        _ = sk_init_options(&state, options.method, options.modern ? 1 : 0)
    }

    /// Return true to suppress the physical event. Never suppress flagsChanged.
    @discardableResult
    func handle(_ event: Input, userData: Int64 = 0, injected: Bool = false,
                hasCompletion: (_ erasing: Bool) -> Bool = { _ in false }, send: ([Stroke]) -> Bool) -> Bool {
        guard userData != skeyHookTag else { return false }
        let foreign = userData != 0 || injected
        switch event {
        case .interrupted:
            interrupt()
        case .focus:
            focusDirty = true
            interrupt()
        case .click:
            focusDirty = true
            reset()
        case .up(let code):
            return !foreign && consumed.remove(code) != nil
        case .flags(let flags):
            guard !foreign, mode != .exclude,
                  let chord = gesture.change(flags, toggle: options.custom.toggle) else { return false }
            if mode == .automatic && chord == options.custom.toggle {
                reset()
                toggle()
            } else if options.escapeRestores && chord == options.custom.restore {
                _ = step(UInt32(SK_ESCAPE), hasCompletion: hasCompletion, send: send)
            }
        case let .down(code, flags, scalar, repeatKey):
            // The target sees navigation after the tap, so refresh on the next key.
            let boundary = code == 36 || code == 48 || code == 53 || code == 76
            if boundary || flags & KeyChord.command != 0 || (123...126).contains(code) {
                focusDirty = true
            }
            guard !foreign, mode != .exclude else { reset(); return false }
            // Allow Return/Tab to commit macros and Esc to restore the word
            // first. No composition may survive into the next field.
            defer {
                if boundary || (code == 49 && flags & KeyChord.command != 0) { reset() }
            }
            gesture.cancel()
            let handled: Bool
            if mode == .automatic && options.custom.toggle.matches(code, flags) {
                if !repeatKey { reset(); toggle() }
                handled = true
            } else if options.escapeRestores && options.custom.restore.matches(code, flags) {
                handled = repeatKey ? consumed.contains(code)
                    : step(UInt32(SK_ESCAPE), hasCompletion: hasCompletion, send: send)
            } else if flags & (KeyChord.control | KeyChord.command) != 0 ||
                        (flags & KeyChord.option != 0 && (code == 51 || !(32...126).contains(scalar ?? 0))) ||
                        code == 53 || (123...126).contains(code) {
                reset()
                return false
            } else if code == 51 {
                // The first Backspace may take only a suggestion, even where the selection
                // cannot be read. Never count back to an earlier word from there.
                if !backspaced, !closed.isEmpty, quirks != .terminal, hasCompletion(false) { closed.removeAll() }
                // Suggestions follow typing, so a repeated Backspace cannot meet one,
                // even while Accessibility still reports the old selection.
                let dismisses = !backspaced && options.custom.autocomplete && quirks != .terminal &&
                    (state.length != 0 || history.key_length != 0) && hasCompletion(true)
                // The app spends it on the suggestion, so the word must keep every letter.
                handled = !dismisses && step(UInt32(SK_BACKSPACE), hasCompletion: hasCompletion, send: send)
                backspaced = true
            } else if let scalar, scalar == 9 || scalar == 13 || (32...126).contains(scalar) {
                handled = step(scalar, hasCompletion: hasCompletion, send: send)
            } else {
                // Navigation, unbound Esc, dead keys and unsupported layouts.
                reset()
                return false
            }
            if handled { consumed.insert(code) }
            else { consumed.remove(code) }
            return handled
        }
        return false
    }

    private func expansion() -> (Int, String)? {
        withUnsafePointer(to: history) { macro in
            guard let keys = sk_macro_keys(macro),
                  let text = options.custom.macros[String(cString: keys).lowercased()] else { return nil }
            // Only the prefix has already been committed (e.g. tiếng1 in
            // tieengs1ba). Count displayed scalars, never raw trigger bytes.
            let prefix = UnsafeBufferPointer(start: sk_macro_prefix(macro), count: Int(history.prefix_length))
            return (String(decoding: prefix, as: UTF32.self).count + Int(state.length), text)
        }
    }

    /// Adopt the last word when the caret is right behind it and the key goes on with it.
    private func reopen(before key: UInt32) {
        guard state.length == 0, key != 32, let last = closed.last else { return }
        if last.spaces > 0 {
            if key == UInt32(SK_BACKSPACE) { closed[closed.count - 1].spaces -= 1 }
        } else if key == UInt32(SK_BACKSPACE), last.word.literal != 0 {
            // A committed literal deletes as displayed. Replaying task would give tá.
            if last.word.length == 1 { closed.removeLast() }
            else { closed[closed.count - 1].word.length -= 1 }
        } else if key == UInt32(SK_BACKSPACE) ||
                    withUnsafePointer(to: last.word, { sk_continues($0, key, options.rules) }) == 1 {
            (state, history) = (last.word, last.macro)
            closed.removeLast()
        } else {
            closed.removeAll(keepingCapacity: true)
        }
    }

    /// Record what the key left behind the caret, while state is still the word it met.
    private func follow(_ key: UInt32, _ plan: sk_transition) {
        if key == UInt32(SK_BACKSPACE) { return }
        if key != 32 {
            if plan.next.length == 0 { closed.removeAll(keepingCapacity: true) }
            return
        }
        if state.length == 0 {
            if !closed.isEmpty { closed[closed.count - 1].spaces += 1 }
            return
        }
        // A literal only counts the distance to an earlier word; it never reopens.
        var word = state
        if plan.action == UInt8(SK_EDIT_COMMIT) {
            word.length = word.length - plan.edit.erase_count + plan.edit.insert_count
            word.literal = UInt8(SK_PLAIN)
        }
        if closed.isEmpty && word.literal != 0 { return }
        if closed.count == 8 { closed.removeFirst() }
        closed.append((word, history, 1))
    }

    private func step(_ key: UInt32, hasCompletion: (Bool) -> Bool, send: ([Stroke]) -> Bool) -> Bool {
        backspaced = false
        let vietnamese = options.enabled
        let macros = options.custom.expand && (vietnamese || options.custom.expandEnglish)
        guard vietnamese || macros else { return false }
        reopen(before: key)
        var plan = sk_host_plan()
        let ok = withUnsafePointer(to: state) { word in
            withUnsafePointer(to: history) { token in
                sk_host_step(vietnamese ? word : nil, macros ? token : nil, key,
                             vietnamese ? options.rules : 0, 1, &plan)
            }
        }
        guard ok == 1 else { reset(); return false }
        let action = plan.word.action
        let replacement = plan.lookup != 0 ? expansion() : nil
        if replacement != nil { closed.removeAll(keepingCapacity: true) } else { follow(key, plan.word) }
        state = plan.word.next
        history = plan.macro

        let erase: Int
        let text: String
        if let replacement {
            (erase, text) = replacement
        } else {
            guard action == UInt8(SK_EDIT) || action == UInt8(SK_EDIT_COMMIT) else { return false }
            let edit = plan.word.edit
            erase = Int(edit.erase_count)
            // Keep native edits off the string allocation and output paths.
            if action == UInt8(SK_EDIT) {
                if key == UInt32(SK_BACKSPACE), erase == 1, edit.insert_count == 0 { return false }
                if erase == 0, edit.insert_count == 1, edit.insert.0 == key { return false }
            }
            text = withUnsafeBytes(of: edit.insert) { bytes in
                String(decoding: bytes.bindMemory(to: UInt32.self).prefix(Int(edit.insert_count)), as: UTF32.self)
            }
        }

        var batch = [Stroke]()
        if erase > 0, !text.isEmpty, options.custom.autocomplete, quirks != .terminal, hasCompletion(false) {
            batch += [.unicode([0x202F]), .backspace]
        }
        batch += Array(repeating: .backspace, count: erase)
        for scalar in text.unicodeScalars {
            batch.append(.unicode(Array(scalar.utf16)))
        }
        // A physical delimiter would overtake asynchronously posted edits.
        if replacement != nil || action == UInt8(SK_EDIT_COMMIT) { batch.append(.delimiter) }
        guard send(batch) else { reset(); return false }
        return true
    }
}

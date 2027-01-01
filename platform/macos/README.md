# SKey for macOS 13+

Leave the system keyboard on ABC. SKey is a menu-bar agent. A HID tap passes ordinary typing through. A serial queue posts paced Backspace and Unicode pairs downstream at the session tap to replace just the changed suffix. A following key waits only if a batch is still in flight. There is no marked text or underline.

## Build and run

Use **full Xcode 26 or later** for the Swift compiler, macOS SDK and Icon Composer support in `actool`. Standalone Command Line Tools do not include `actool`. Run `xcrun actool --version --output-format human-readable-text` to check the selected toolchain. If needed, set `DEVELOPER_DIR` to the Xcode installation’s `Contents/Developer` directory. Python 3 is required for packaging.

From the repository root:

    bash platform/macos/build.sh
    bash packaging/macos.sh

The build stages `platform/shared/logo.png` as the single layer of an Icon Composer document. For new artwork, supply a 1024 × 1024 opaque sRGB PNG with the gradient extending to all four square corners and the mark baked in. Do not add padding, a mask, a rim or an outer shadow. Apple's compiler produces both the native icon catalog and a full set of rounded legacy ICNS sizes. The deployment target remains macOS 13.

The build links the C sources into a universal arm64/x86_64 executable and runs the native slice of the Swift smoke suite, including AppKit dashboard controls in an offscreen window. It signs the local build ad hoc. The installer puts only SKey.app in Applications. For manual installation, quit any running copy before upgrading, then open /Applications/SKey.app. Do not run a development copy at the same time.

Click **Cấp quyền Accessibility…** in the menu or at the top of **Bảng điều khiển**. SKey opens System Settings → Privacy & Security → Accessibility (called **Device Control and Data Access** on macOS 27). If SKey is missing, drag its icon from the guide into the list. Turn on SKey and confirm with macOS. SKey checks trust every 1.5 seconds, closes the guide and starts typing without a relaunch.

Rebuilding an ad hoc app may require granting permission again. **Mở SKey khi đăng nhập** on the dashboard controls launch at login. The three icons below the sidebar select system, light or dark appearance. To uninstall, disable launch at login, quit SKey and remove the app and its Accessibility permission.

## Use

- **Control + Shift + Space** toggles Vietnamese/English; **Escape** restores the active word. Click a shortcut on **Bảng điều khiển** to record F1–F12, a modified letter, digit or Space, or press and release two or more modifiers together. Press Delete to clear either shortcut. Record Esc in the restore row to re-enable the default. A modifier-only language toggle fires on the first release: hold Control and tap Shift repeatedly to toggle each time. Another key cancels the gesture. Restore waits for the final release.
- **Bảng điều khiển** holds the default language, input method, shortcuts, tone placement and typing switches. Hover over a method for examples. **Tự khôi phục từ tiếng Anh** is off for new users. When it is off, **Cho phép F, J, W, Z** only affects full Telex. Hidden settings keep their saved values.
- Deleting back to one of the last eight words gives it back: `vao`, two spaces, two Backspaces, `f` shows `vào`; `xin chao`, five Backspaces, `f` shows `xìn`. A key that cannot go on with it starts a new word, and so does any key where a suggestion may be showing.
- **Hỗ trợ ô có gợi ý** controls inline completion. Before replacing text, SKey can clear a highlighted suggestion with a temporary narrow space in any non-terminal app. An unreadable selection counts only in Spotlight, Raycast, Alfred and browser address or start-page contexts (including missing browser roles). A readable empty selection always wins. The first Backspace over a readable highlighted suggestion goes to the app unchanged and keeps the current word; an unreadable selection never counts for Backspace.
- Turn on **Nhớ V/E theo ứng dụng** on the dashboard to remember each app’s language. In **Ứng dụng**, choose an app or use **Ứng dụng vừa dùng**, select its rule and click **Lưu**. An exclusion covers macros and shortcuts too. Remote desktop clients, VMs and iOS Simulator are excluded by default. Explicit language rules override these defaults and game detection. The shortcut recorder and **Viết tắt** accept raw keys. **Thay bằng** composes Vietnamese locally with the selected method, without expanding macros or requiring Accessibility.
- Enable **Gõ tắt** on the dashboard or the **Gõ tắt** page. Only the latter has **Cả khi tắt tiếng Việt**. The **Gõ tắt** page accepts 1–32 ASCII letters/digits per trigger, 1–1,024 UTF-16 units per expansion and up to 4,096 entries. Import UTF-8 or BOM-marked UTF-16 files up to 16 MiB using colon, equals or tab separators. Space, Return, Tab or ASCII punctuation expands the original trigger, delivering the delimiter once.
- In **Gõ thử**, type `tieengs` (Telex) or `tie61ng` (VNI) to get `tiếng`. The sample field uses the current settings and the C engine locally, even before Accessibility permission is granted. Its table highlights the active method.
- Settings and remembered languages live in ~/Library/Application Support/SKey/. Typed words are held only in memory. **Giới thiệu** controls public release checks (after launch or wake-up and every 3 hours by default). Click **Cập nhật** to open the progress window. It counts the bytes downloaded and shows a percentage only when the size is known. On failure, press Return to retry or Escape to close. After checking SHA-256, the Installer team and Gatekeeper, SKey verifies the app signature, team, bundle ID and version. It swaps the bundles atomically and reopens in the menu bar. The previous process stays alive until the successor reaches AppKit startup. A failed launch swaps the original back. If the app or parent directory isn't writable, SKey opens the verified package in Installer.

## Limits and release checks

SKey refreshes Accessibility focus after app or process changes, clicks, Command shortcuts, Escape, Return, Tab and arrows. Ordinary typing skips focus queries. Selection checks run only when replacing existing text, or on the first of consecutive Backspaces during a word or macro, with completion enabled outside terminals. With an earlier word to go back to, it is also checked when that setting is off. A missing field does not reset the word within the same process. SKey does not read document text or receive a delivery acknowledgement.

Native apps, browsers and launchers use 500/1,000/250 µs gaps (between deletions, before replacement, between insertions). Electron uses 600/1,500/300 µs. Terminals, including detected VS Code/Cursor terminal fields, and JetBrains IDEs use 2,500/8,000/1,500 µs. The tap pauses on user-session switch and resumes only with Accessibility trust.

Mouse clicks, focus changes, navigation, unrelated shortcuts, foreign synthetic typing and tap interruptions discard history. When field identity is unavailable, focus detection is limited to process changes. Keys injected by another process pass through without composition, which can affect remote control software. Secure Input, clients filtering synthetic events and programmatic selection changes can interrupt typing or invalidate a suffix. Exclude affected applications. Do not enable another converting keyboard at the same time.

Before release, test the installed, signed app with and without Accessibility permission, login, V/E switching during app changes, user-session switching, rapid typing, modifier-only shortcuts, inline completion in Safari Start Page, Firefox, Excel and Spotlight, VS Code editor and terminal, Terminal, macros containing emoji and both appearances. Confirm the menu icon stays in place and the installer contains only the Applications payload.

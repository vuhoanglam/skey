# SKey for Windows

Run **SKey.exe** directly on x64 Windows 10 version 1703 or later. The standalone Win32 application composes on its **Gõ thử** page. It needs no installer, browser runtime, administrator access or TSF registration. A separate, optional **skey_tsf.dll** enables input in compatible desktop applications.

## Build and check

From the repository root in a recent Visual Studio Developer PowerShell session, run

```powershell
cmake -S . -B build/win -A x64 -DSKEY_WINDOWS=ON -DBUILD_TESTING=ON
cmake --build build/win --config Release
ctest --test-dir build/win -C Release -R "^windows_" --output-on-failure
.\build\win\platform\windows\Release\SKey.exe
```

The GUI target is `skey_app`. With a single-configuration generator such as Ninja, the executable is directly under `build/win/platform/windows`. The MinGW build statically links its C++ runtime. Both builds embed the app icon. Keep the optional TSF DLL separate when distributing the standalone preview.

`SKey.exe --self-test` creates hidden native controls, exercises all four input modes, macro expansion, settings migration, release-tag comparison, boundary restoration, Escape, Backspace, disabled input, both tone placements, theme changes, menus, the update window and every page of the settings window. It exits with zero on success. Registry operations run in a private hive, so saved preferences stay untouched, and it never opens Windows Settings. The TSF ABI test checks COM lifetime and exports. The TSF key test models an editor and checks suffix restoration, boundary delivery and overflow. The tests do not install the input service. Visible layout, accessibility and actual editor integration require manual checks.

## How the panel is drawn

`painting.hpp` holds both palettes and every primitive. Surfaces are premultiplied ARGB bitmaps drawn with GDI+ and copied over the window, alpha included. Fills and borders are flat. On Windows 11 22H2 and later DWM shows its live acrylic behind them. The canvas lets more than half of it through and the sidebar more still. Older systems, high contrast and **Transparency effects** switched off get the same layers over an opaque canvas. Owner-drawn children first repeat their parent's pixels, so a new control needs no background colour of its own. Text and icons go through `Writer`, which takes glyph coverage from DirectWrite: GDI+ rounds stems to whole pixels and makes capitals look bold.

GDI leaves alpha undefined, so native edits and lists are layered children on an opaque field. Windows neither paints those when the parent appears nor reaches them through `RDW_ALLCHILDREN`. Use `ui::repaint`.

The settings window is one table, `layout` in `companion.cpp`: each control names its page and shows only there. `scene` paints the cards and labels below them. The two pages with tables are child dialogs over the same scene, `SettingsPanel` in `dialogs.hpp`, and the message box shares their `Dialog` base. A setting offered by the tray panel must exist in the window too. The self-test checks this. `menu.hpp` tracks ordinary `HMENU`s in the same material. File pickers and the title bar's system menu still belong to Windows and follow the panel's theme from Windows 10 1903.

## Try the companion

1. **Bảng điều khiển**, the first page, holds every typing setting. One click switches between Vietnamese and English, between Hook and IME, and among Telex, VNI, Simple Telex 1 and Simple Telex 2. Rest the pointer on an option to see what it does in the keys of the active method. The self-test types those examples. Type `tieengs Vieetj` in Telex or `tie61ng Vie65t` in VNI on **Gõ thử**, which also shows the keys of both methods. Both produce **tiếng Việt**. Both simple variants preserve an initial w. During composition, Simple 1 retains tw while Simple 2 composes tư.
2. **Đặt dấu** toggles Hòa/Hoà for open syllables ending in oa, oe and uy. Try `Hoaf` or `Hoa2`. Turn on **Tự khôi phục từ tiếng Anh**, off by default, and test `bafc,` or `ba2c,`. The comma should appear once, following a restored raw word.
3. **Phím chuyển Việt / Anh** is Ctrl+Shift+Space and **Khôi phục từ đang gõ** is Escape. Click the keys and press new ones to change them. A chord of modifiers alone fires when the first one is released, so holding Ctrl and tapping Shift switches every time. The shortcut is saved on release. Backspace clears it, and Escape gives up except in the restore field, where it is a valid key. Two equal shortcuts are refused. Choose modified letters/digits/Space with Ctrl or Alt, F1–F12, Esc or Ctrl+Shift / Alt+Shift. Modifier-only combinations trigger on release. Other applications or the OS can reserve a shortcut. **Win + Space** still switches input sources.
4. **Nhớ V/E theo ứng dụng** remembers toggles made while SKey is active in each client, and **Tắt trong game** stops typing in games. The table on **Ứng dụng** manages the last client, a typed executable basename or a file selected with the native picker. Manual rules override game detection, which overrides remembered state and then the global default. **Luôn Anh** permits English-mode macro expansion if enabled. **Loại trừ** disables both typing and macros. Game detection uses known executable names, the Unreal shipping suffix, Steam and Xbox game paths. It is heuristic. Use a manual rule to handle false positives or misses.
5. The remaining switches control free tone placement, macros, inline suggestions, start-up and Admin rights. An option that would change nothing is not shown: **Cho phép F, J, W, Z** needs **Tự khôi phục từ tiếng Anh** or full Telex. With **Sửa dấu từ vừa chốt**, try `vao`, two spaces, two Backspaces, `f` → `vào` or `xin chao`, five Backspaces, `f` → `xìn`. Hook and **Gõ thử** remember up to eight words. Hook skips Excel, Explorer and Windows Search. In the address bar of Chromium browsers and in Office, the first Backspace may only dismiss a suggestion, so deleting a whole word there forgets the words before it.
6. Closing the window leaves its tray icon active when available. Click V/E to toggle, double-click to open the window, or right-click for the compact panel with methods, input mode and common switches. The icon reflects the SKey profile and does not replace the Windows input source indicator. Exiting the companion does not unregister TSF. TSF reports focus changes and toggles to the tray without polling.
7. Tab and Shift+Tab move between controls. Ctrl+1 to Ctrl+5 open the pages, the arrow keys move through the focused sidebar and Escape returns to **Bảng điều khiển**. The three icons under the sidebar choose the system, light or dark theme. Check the panel at 100%, 150% and 200% scaling.

## Macros and text import

Use **Gõ tắt** to enable expansions, save or edit an abbreviation, delete it, or import/export text. **Cả khi tắt tiếng Việt** continues to expand while SKey is the selected source in English mode. The trigger is the user's raw, case-insensitive ASCII alphanumeric sequence. A boundary such as space expands a matched abbreviation and the client receives the boundary once. Escape keeps the raw word. Backspace cancels expansion for this word. Clipboard access is unnecessary.

Import UTF-8 with optional BOM or UTF-16 with BOM, maximum 2 MiB. Each line begins with 1–32 letters/digits, a colon, tab or equals sign, then up to 1,024 UTF-16 units of text. Use `\n` for line breaks and `\\` for literal backslashes. Empty lines, bracketed headers and comment lines starting with `;` or `#` are ignored. This covers common text tables including compatible UniKey and EVKey entries. Other file formats and dynamic macro variables are unsupported. The last duplicate wins. A malformed import leaves the existing table intact. Confirm a merge before replacing duplicates. The table holds up to 4,096 entries in 1 MiB of packed UTF-16 registry data.

```text
; Example abbreviations
vn:Việt Nam
dc=Địa chỉ giao hàng
chao:Xin chào!\\nHẹn gặp lại.
```

## Preferences and updates

Each account stores global flags and shortcut chords in DWORD values `Preferences` and `Shortcuts` under `HKCU\Software\SKey`. The companion reads old 0.3 and 0.4 settings. `Macros` is a REG_MULTI_SZ containing user-provided definitions. `Apps` maps executable basenames to manual or remembered rules. Applications sharing a basename share that rule. No typing history is persisted.

The TSF service refreshes its snapshot on activation, foreground focus and document focus. Refocus the target after changing settings in the panel. Normal letter and tone keys do not read the registry. Explicit V/E shortcut changes persist the toggle. Both input modes skip the companion's own controls except **Thay bằng**, the text of a macro, which is typed in Vietnamese without expanding macros. The hook takes injected keys that carry no tag, as remote control and the on-screen keyboard send them. Tagged events and Unicode packets from other tools end the current word instead. Another window, a click, Tab, Enter, an arrow key or a shortcut ends the word too. Focus that moves inside one window does not, since a page also reports the entries of a suggestion list that way. If a page moves to its next field by itself, a mark typed first there can still change the previous word. Use `-DSKEY_TSF_VNI=ON` to default both binaries to VNI when no saved preference exists.

On first install the destination picker sends its choice through an anonymous mapping owned by setup. The installer-only `skey_path.exe` checks the local NTFS volume, every ancestor and the application's directory before installing. It creates a protected directory rather than changing the parent's permissions. `Program Files\SKey` skips these checks because Windows protects it. Both upgrades and uninstall use the machine-wide uninstall entry's `InstallLocation` and revalidate it; an older entry without that value means the original Program Files location. Uninstall removes only SKey's own files. The checker runs from the package, never from a directory being verified.

**Cập nhật & Giới thiệu → Tự động kiểm tra cập nhật** is on by default. The companion checks GitHub Releases 15 seconds after startup, wake-up or unlock, then every 3 hours, or 15 minutes after a failed check. It remembers the last tray notice in `LastUpdateNotice`. Choose **Cập nhật** in the window or the new version in the tray panel to download the x64 installer. The update window reports bytes received as a percentage when the server gives a length. A worker verifies SHA-256 with CNG, holds the file read-only through the UAC prompt and runs it with `/S`. The installer runs a temporary copy of the same dialog before the old process stops its hook and exits. NSIS shows no pages. It restores the old files on failure and starts SKey again in the tray. `PendingUpdate` tells that instance to report the finished update.

**Kiểm tra…** on the same page also works with automatic checking off. When assets are unavailable, use the fixed [releases page](https://github.com/vuhoanglam/skey/releases).

## Optional manual validation on a disposable Windows VM

The build and test leave the input settings untouched. To test live typing, use a trusted, locally built DLL on a test VM with Vietnamese language support installed. This prototype has no signed installer. Registration writes to the machine-wide COM and TSF registries. Keep the DLL at a stable location writable only by administrators. An x64 DLL only serves x64 clients.

1. In an elevated PowerShell session, copy the DLL to an administrator-controlled test directory. Register it once with `& "$env:SystemRoot\System32\regsvr32.exe" "C:\Program Files\SKeyDev\skey_tsf.dll"` using the actual DLL path.
2. In Windows language settings add the SKey keyboard under Vietnamese, then select it with Win+Space. A fresh user session may be needed.
3. In a TSF-aware desktop editor type `tieengs` in Telex or `tie61ng` in VNI. Expect **tiếng**. Press Escape before leaving the word to restore the raw input. Backspace removes one visible character.
4. Type `bafc` (Telex) or `ba2c` (VNI). Expect **bàc** until a comma restores **bafc,** or **ba2c,** with exactly one comma. Repeat with a space, Tab, Enter and a left arrow. Each key should take effect once. Add `s` or `1` before the comma and expect **bác,**.
5. Repeat with `iaw` in Telex. Expect **iaw**. Type a space, then Backspace. The editor should delete the space. Move to another field or select existing text halfway through a word. No subsequent edit should erase text from the previous caret.
6. Repeat with automatic suggestions enabled in a browser and a spreadsheet. Only the verified inline completion immediately after the typed word should be replaced. A selection of pre-existing text must not be mistaken for a completion.
7. In Telex, enter `ban`, Space, Left, then s. The result should be bán with the original space remaining. Repeat with Backspace instead of Left. Move to another field and verify the previous word is forgotten.
8. Set distinct V/E states in two clients. Switch back and check the tray, typed text and manual overrides. Import the example above, test English-mode expansion and confirm an excluded client receives literal input.
9. Switch to the original keyboard, close test editors, remove SKey from language settings, then run `& "$env:SystemRoot\System32\regsvr32.exe" /u "C:\Program Files\SKeyDev\skey_tsf.dll"` from the elevated session before deleting the test DLL.

## Host contract

The adapter composes ASCII letters and digits and handles Escape and Backspace. It reads layout translation with the state-preserving flag of [ToUnicodeEx](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-tounicodeex). Punctuation, whitespace, arrow keys, Home, End, Page Up and Page Down finalize the word before the editor handles the key. Shortcuts, unsupported input and focus changes discard local state without rewriting the document. Declared private, password, PIN, email, login and filename scopes, keyboard-disabled contexts and read-only documents are skipped. An editor may omit input-scope metadata.

[OnTestKeyDown](https://learn.microsoft.com/windows/win32/api/msctf/nf-msctf-itfkeyeventsink-ontestkeydown) previews the key without changing the session. [OnKeyDown](https://learn.microsoft.com/windows/win32/api/msctf/nf-msctf-itfkeyeventsink-onkeydown) adopts the transition. Character edits, macro expansions and eligible last-word changes request a synchronous [TSF edit session](https://learn.microsoft.com/windows/win32/api/msctf/nf-msctf-itfcontext-requesteditsession). The adapter checks the collapsed caret and preceding text against the previous edit. On a match it uses [ITfRange::SetText](https://learn.microsoft.com/windows/win32/api/msctf/nf-msctf-itfrange-settext) to replace only the changed suffix. TSF creates a temporary composition per edit. Core output uses precomposed Vietnamese and ASCII. Macro bodies independently accept valid UTF-16, including non-BMP characters.

The inline completion option accepts a single-line selection up to 512 UTF-16 units when both ends match the range of newly inserted text anchored at the previous caret. Reopening a committed word is limited to the last locally owned word after a space, one Left or Backspace and a key that actually changes a marked letter. The host revalidates the anchor and preceding text before editing.

If the range is stale, the selection cannot be verified, or TSF denies the write, the original key passes through and local state is cleared. A successful `SK_EDIT` consumes the key even if updating the selection fails. `SK_EDIT_COMMIT` rewrites only the previous word, drops its anchor and returns `FALSE` for the original key. The editor delivers that key once, including on history overflow. The adapter has no fallback injection, persistent marked range or candidate UI. Live application compatibility and undo grouping require on-device testing.

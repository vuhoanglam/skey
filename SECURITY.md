# Security & Code Signing Policy

## Privacy

SKey processes input offline. It sends no keystrokes, abbreviations, user profiles or telemetry. By default the desktop apps check the latest public GitHub release for `vuhoanglam/skey` after startup or wake-up and every 3 hours. Disable **Tự động kiểm tra cập nhật** in Settings to stop background requests. Both automatic and manual checks use the public GitHub API.

On Windows, **Universal Hook Mode receives keystrokes even in password fields**. It processes them in memory without logging or saving them. TSF skips fields the application marks as password or private; some applications omit these markers. Quit SKey before entering sensitive text if you want to stop the hook.

Installers and `SHA256SUMS.txt` are fetched only on user request, over HTTPS with GitHub host restrictions and a 128 MiB installer limit. Both platforms verify the exact filename and SHA-256. The checksum comes from the same release: it detects corruption but cannot independently authenticate the publisher. Windows requires user confirmation before elevation.

macOS verifies the Developer ID Installer team and Gatekeeper assessment before extracting the package without executing scripts. SKey strictly checks the app signature across architectures, Developer ID Application team `KBQW3MPPUJ`, bundle ID `org.skey.SKey` and release version before exchanging bundles at the running app's path. Only a write restriction routes the verified package to Installer. On the startup volume, the package's sole postinstall script gives ownership of the installed app tree to the logged-in console user only if that user is an administrator. No privileged helper is installed.

## Code Signing Policy

### Windows

Signing via [SignPath.io](https://signpath.io/) is planned, pending [SignPath Foundation](https://signpath.org/) approval. **Windows releases are unsigned** until approval and activation (`SIGNPATH_ENABLED=true`). Release notes label unsigned builds. Once enabled, signing and signature verification must succeed before publication.

- **Planned scope:** Official release binaries (`SKey.exe`, `skey_tsf.dll`, the install-time `skey_path.exe`, and the NSIS installer `SKey-<version>-Windows-x64.exe`).
- **Build provenance:** [The release workflow](.github/workflows/release.yml) builds release artifacts on GitHub-hosted runners from new tags in `vuhoanglam/skey` that match the project version. Only artifacts from that run are eligible for signing.
- **Team roles:**
  - **Authors / Committers:** Repository maintainers of `vuhoanglam/skey`.
  - **Reviewers & Approvers:** `@vuhoanglam` (repository owner) reviews and approves release tags and signing requests.

### macOS

Accessibility permission lets SKey intercept keyboard events and post edits to the foreground app. Only grant it to a trusted build. SKey does not read back the document or store typing history. Use per-app exclusions or quit SKey to stop conversion. Revoke permission in Privacy & Security → Accessibility.

Official macOS universal packages (`SKey-<version>-macOS-universal.pkg`, containing only `/Applications/SKey.app`) are signed with an Apple **Developer ID Application** and **Developer ID Installer** certificate, notarized via Apple `notarytool`, and stapled inside `.github/workflows/release.yml`. Missing signing or notarization credentials stop the release. Local and CI test packages are for development only.

## Reporting a Vulnerability

Please report security issues privately through GitHub Security Advisories on `vuhoanglam/skey` rather than opening a public issue.

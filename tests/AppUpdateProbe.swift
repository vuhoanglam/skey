// A disposable menu-bar agent. No preferences, event tap, TCC or Installer.
import AppKit

@main
@MainActor
final class AppUpdateProbe: NSObject, NSApplicationDelegate {
    static func main() {
        let app = NSApplication.shared
        let probe = AppUpdateProbe()
        app.delegate = probe
        withExtendedLifetime(probe) { app.run() }
    }

    func applicationWillTerminate(_ notification: Notification) {
        // The successor can take over only after the old agent's tap teardown.
        print("retired", getpid())
        fflush(stdout)
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        let bundle = Bundle.main
        let version = bundle.infoDictionary!["CFBundleShortVersionString"] as! String
        let mode = ProcessInfo.processInfo.environment["PROBE_MODE"]!
        if version == "0.6.1" && mode == "rollback" {
            print("aborting", version)
            fflush(stdout)
            exit(1)
        }
        if AppUpdate.waitForPreviousInstance() {
            print("ready", getpid(), version, bundle.bundlePath, NSApp.windows.filter(\.isVisible).count)
            fflush(stdout)
            // Keep the new process available for independent inspection.
            DispatchQueue.main.asyncAfter(deadline: .now() + 10) { NSApp.terminate(nil) }
            return
        }
        let pkg = URL(fileURLWithPath: CommandLine.arguments[1])
        let tag = mode == "version" ? "v0.6.2" : "v0.6.1"
        let release = ReleaseInfo(Data(#"{"tag_name":"\#(tag)"}"#.utf8))!
        Task {
            do {
                switch try await AppUpdate.replace(from: pkg, release: release, current: bundle.bundleURL,
                                                   report: { stage in print(stage); fflush(stdout) }) {
                case .installer: print("installer")
                case .relaunch(let gate):
                    withExtendedLifetime(gate) { NSApp.terminate(nil) }
                }
            } catch UpdateError.launch { print("rollback") }
              catch UpdateError.signature { print("rejected") }
              catch { print("unexpected:", error) }
            fflush(stdout)
        }
    }
}

import Foundation
import Security

/// Only used during an explicit update. The new process must reach AppKit
/// startup at the original path before the running process can give up its tap.
enum AppUpdate {
    enum Outcome {
        case installer
        case relaunch(FileHandle)
    }

    private static let relaunchArgument = "--skey-relaunch"
    private static let identifier = "org.skey.SKey"
    private static let requirement = """
    identifier "\(identifier)" and anchor apple generic and
    certificate 1[field.1.2.840.113635.100.6.2.6] exists and
    certificate leaf[field.1.2.840.113635.100.6.1.13] exists and
    certificate leaf[subject.OU] = "KBQW3MPPUJ"
    """

    private static func verify(_ app: URL, version: String) throws {
        var code: SecStaticCode?
        var rule: SecRequirement?
        let flags = SecCSFlags(rawValue: kSecCSStrictValidate | kSecCSCheckAllArchitectures | kSecCSCheckNestedCode)
        guard SecStaticCodeCreateWithPath(app as CFURL, [], &code) == errSecSuccess, let code,
              SecRequirementCreateWithString(requirement as CFString, [], &rule) == errSecSuccess, let rule,
              SecStaticCodeCheckValidity(code, flags, rule) == errSecSuccess else { throw UpdateError.signature }

        // Bundle caches metadata by path. Inspect the actual sealed plist.
        let data = try Data(contentsOf: app.appendingPathComponent("Contents/Info.plist"))
        guard let info = try PropertyListSerialization.propertyList(from: data, format: nil) as? [String: Any],
              info["CFBundleIdentifier"] as? String == identifier,
              info["CFBundleShortVersionString"] as? String == version,
              info["CFBundleExecutable"] as? String == "SKey",
              info["LSUIElement"] as? Bool == true else { throw UpdateError.signature }
    }

    // pkg has already passed the release hash, Installer signature and Gatekeeper.
    static func replace(from pkg: URL, release: ReleaseInfo, current: URL,
                        report: UpdateReport) async throws -> Outcome {
        let fm = FileManager.default
        let target = current.resolvingSymlinksInPath()
        let writable = fm.isWritableFile(atPath: target.path)
            && fm.isWritableFile(atPath: target.deletingLastPathComponent().path)
        let stage = try fm.url(for: .itemReplacementDirectory, in: .userDomainMask,
                               appropriateFor: writable ? target : pkg, create: true).resolvingSymlinksInPath()
        var keepBackup = false
        defer { if !keepBackup { try? fm.removeItem(at: stage) } }
        let expanded = stage.appendingPathComponent("expanded")
        try Package.check("/usr/sbin/pkgutil", ["--expand-full", pkg.path, expanded.path], failure: .expand)
        let candidate = expanded.appendingPathComponent("Payload/Applications/SKey.app")
        guard candidate.resolvingSymlinksInPath().path == candidate.path else { throw UpdateError.signature }
        try verify(candidate, version: String(release.tag.dropFirst()))
        guard writable else { return .installer }
        // Never exchange the containing directory of a loose executable.
        guard target.pathExtension == "app", Bundle.main.bundleIdentifier == identifier,
              Bundle.main.executableURL?.resolvingSymlinksInPath().path ==
                target.appendingPathComponent("Contents/MacOS/SKey").path else { throw UpdateError.signature }

        // No remove-then-move interval. The previous tree remains in our
        // private staging directory until the successor signals readiness.
        report(.replacing)
        if renamex_np(target.path, candidate.path, UInt32(RENAME_SWAP)) != 0 {
            let reason = errno
            if [EACCES, EPERM, EROFS].contains(reason) { return .installer }
            throw POSIXError(POSIXErrorCode(rawValue: reason) ?? .EIO)
        }
        do {
            report(.relaunching)
            return .relaunch(try launch(target))
        } catch {
            if renamex_np(target.path, candidate.path, UInt32(RENAME_SWAP)) != 0 {
                keepBackup = true
                throw UpdateError.rollback(candidate)
            }
            throw error
        }
    }

    private static func launch(_ app: URL) throws -> FileHandle {
        var pair = [Int32](repeating: -1, count: 2)
        guard socketpair(AF_UNIX, SOCK_STREAM, 0, &pair) == 0 else { throw UpdateError.launch }
        let gate = FileHandle(fileDescriptor: pair[0], closeOnDealloc: true)
        let child = FileHandle(fileDescriptor: pair[1], closeOnDealloc: true)
        var one: Int32 = 1
        for fd in pair {
            guard setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, socklen_t(MemoryLayout.size(ofValue: one))) == 0,
                  fcntl(fd, F_SETFD, FD_CLOEXEC) != -1 else { throw UpdateError.launch }
        }

        let process = Process()
        process.executableURL = app.appendingPathComponent("Contents/MacOS/SKey")
        process.arguments = [relaunchArgument]
        process.currentDirectoryURL = URL(fileURLWithPath: "/")
        process.standardInput = child
        try process.run()
        try? child.close()
        var ready = pollfd(fd: gate.fileDescriptor, events: Int16(POLLIN), revents: 0)
        var byte: UInt8 = 0
        guard poll(&ready, 1, 10000) > 0, read(ready.fd, &byte, 1) == 1, byte == 1,
              write(ready.fd, &byte, 1) == 1 else {
            if process.isRunning { process.terminate() }
            throw UpdateError.launch
        }
        return gate
    }

    /// Called before reading preferences or starting the tap. A failed launch
    /// gets no acknowledgement. EOF after acknowledgement is the old app's exit.
    static func waitForPreviousInstance() -> Bool {
        guard CommandLine.arguments.dropFirst().first == relaunchArgument else { return false }
        var byte: UInt8 = 1
        guard send(STDIN_FILENO, &byte, 1, 0) == 1,
              recv(STDIN_FILENO, &byte, 1, 0) == 1, byte == 1,
              recv(STDIN_FILENO, &byte, 1, 0) == 0 else { exit(EXIT_FAILURE) }
        return true
    }
}

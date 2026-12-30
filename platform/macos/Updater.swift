#if os(macOS)
import AppKit
import Combine
import CryptoKit
import Foundation

enum UpdateError: LocalizedError {
    case notFound, download, checksum, signature, expand, open, launch, rollback(URL)

    var errorDescription: String? {
        switch self {
        case .notFound: return "Không tìm thấy bản phát hành."
        case .download: return "Không tải được bản cập nhật từ GitHub."
        case .checksum: return "Mã SHA-256 của bộ cài không khớp hoặc không có trong SHA256SUMS.txt."
        case .signature: return "Chữ ký Developer ID hoặc kiểm tra Gatekeeper không hợp lệ."
        case .expand: return "Không thể giải nén bản cập nhật. Kiểm tra dung lượng đĩa rồi thử lại."
        case .launch: return "Không thể khởi động bản mới. SKey vẫn dùng bản hiện tại."
        case .rollback(let url): return "Không thể hoàn tác. Bản cũ vẫn chạy và được giữ tại \(url.path)."
        case .open: return "Không thể mở Trình cài đặt macOS."
        }
    }
}

// One serial delegate per request. Count delivered bytes even when the server
// omits Content-Length. Only the small JSON response is buffered in memory.
private final class Download: NSObject, URLSessionDataDelegate, @unchecked Sendable {
    private let limit: Int
    private let file: FileHandle?
    private var data = Data()
    private var received = 0
    private let report: UpdateReport?
    private var lastReport: TimeInterval = 0
    private var redirects = 0
    private var failure: Error?
    private var completion: CheckedContinuation<Data, Error>?

    private init(limit: Int, file: FileHandle?, report: UpdateReport?) {
        self.report = report
        self.limit = limit
        self.file = file
    }

    static func get(_ url: URL, limit: Int, file: FileHandle? = nil, report: UpdateReport? = nil) async throws -> Data {
        guard ReleaseInfo.githubURL(url.absoluteString) != nil else { throw UpdateError.download }
        let config = URLSessionConfiguration.ephemeral
        config.httpShouldSetCookies = false
        config.urlCredentialStorage = nil
        config.timeoutIntervalForRequest = 15
        config.timeoutIntervalForResource = 300
        let delegate = Download(limit: limit, file: file, report: report)
        let session = URLSession(configuration: config, delegate: delegate, delegateQueue: nil)
        defer { session.invalidateAndCancel() }
        let task = session.dataTask(with: url)
        return try await withTaskCancellationHandler {
            try await withCheckedThrowingContinuation { continuation in
                delegate.completion = continuation
                task.resume()
            }
        } onCancel: {
            task.cancel()
        }
    }

    func urlSession(_ session: URLSession, task: URLSessionTask,
                    willPerformHTTPRedirection response: HTTPURLResponse, newRequest request: URLRequest,
                    completionHandler: @escaping (URLRequest?) -> Void) {
        redirects += 1
        guard redirects <= 5, let url = request.url, ReleaseInfo.githubURL(url.absoluteString) != nil
        else {
            failure = UpdateError.download
            completionHandler(nil)
            return
        }
        completionHandler(request)
    }

    func urlSession(_ session: URLSession, dataTask: URLSessionDataTask, didReceive response: URLResponse,
                    completionHandler: @escaping (URLSession.ResponseDisposition) -> Void) {
        let status = (response as? HTTPURLResponse)?.statusCode
        guard status == 200, response.expectedContentLength <= Int64(limit) else {
            failure = status == 404 ? UpdateError.notFound : UpdateError.download
            completionHandler(.cancel)
            return
        }
        completionHandler(.allow)
    }

    func urlSession(_ session: URLSession, dataTask: URLSessionDataTask, didReceive chunk: Data) {
        guard failure == nil, chunk.count <= limit - received else {
            failure = UpdateError.download
            dataTask.cancel()
            return
        }
        received += chunk.count
        do {
            if let file { try file.write(contentsOf: chunk) }
            else { data.append(chunk) }
            if let report {
                let total = dataTask.countOfBytesExpectedToReceive
                let now = ProcessInfo.processInfo.systemUptime
                if now - lastReport >= 0.08 || received == total {
                    report(.downloading(received, total > 0 ? total : nil))
                    lastReport = now
                }
            }
        } catch {
            failure = error
            dataTask.cancel()
        }
    }

    func urlSession(_ session: URLSession, task: URLSessionTask, didCompleteWithError error: Error?) {
        if let reason = failure ?? error { completion?.resume(throwing: reason) }
        else if received == 0 { completion?.resume(throwing: UpdateError.download) }
        else { completion?.resume(returning: data) }
        completion = nil
    }
}

enum Package {
    static func download(_ url: URL, to target: URL, limit: Int, report: UpdateReport? = nil) async throws {
        guard FileManager.default.createFile(atPath: target.path, contents: nil) else { throw UpdateError.download }
        let file = try FileHandle(forWritingTo: target)
        defer { try? file.close() }
        _ = try await Download.get(url, limit: limit, file: file, report: report)
        try file.synchronize()
    }

    static func check(_ command: String, _ arguments: [String], team: Bool = false,
                      failure: UpdateError = .signature) throws {
        let process = Process()
        process.executableURL = URL(fileURLWithPath: command)
        process.arguments = arguments
        process.environment = ["LC_ALL": "C", "PATH": "/usr/bin:/bin:/usr/sbin:/sbin"]
        let output = Pipe()
        process.standardOutput = output
        process.standardError = FileHandle.nullDevice
        try process.run()
        let report = String(decoding: output.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
        process.waitUntilExit()
        guard process.terminationReason == .exit, process.terminationStatus == 0 else { throw failure }
        if team {
            let leaf = report.components(separatedBy: .newlines).map { $0.trimmingCharacters(in: .whitespaces) }
            guard leaf.contains(where: {
                $0.hasPrefix("1. Developer ID Installer: ") && $0.hasSuffix("(KBQW3MPPUJ)")
            }) else { throw UpdateError.signature }
        }
    }

    static func prepare(_ release: ReleaseInfo, in directory: URL, report: @escaping UpdateReport) async throws -> URL {
        guard let sums = release.sums, let package = release.package else { throw UpdateError.download }
        let manifest = directory.appendingPathComponent("SHA256SUMS.txt")
        let pkg = directory.appendingPathComponent(release.filename)
        try await download(sums, to: manifest, limit: ReleaseInfo.metadataLimit)
        guard let expected = release.expectedSHA256(try Data(contentsOf: manifest)) else { throw UpdateError.checksum }
        try await download(package, to: pkg, limit: ReleaseInfo.installerLimit, report: report)
        report(.verifying)
        guard try Updater.verifySHA256(file: pkg, expected: expected) else { throw UpdateError.checksum }
        try check("/usr/sbin/pkgutil", ["--check-signature", pkg.path], team: true)
        try check("/usr/sbin/spctl", ["-a", "-t", "install", pkg.path])
        return pkg
    }
}

@MainActor
final class Updater: ObservableObject {
    static let shared = Updater()
    static let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "0.6.1"
    @Published private(set) var available: ReleaseInfo?
    @Published private(set) var installing = false
    @Published private(set) var checking = false
    @Published private(set) var status = ""
    private(set) var replacing = false
    private var window: UpdateWindow?
    private var schedule: Task<Void, Never>?
    private let cache = UserDefaults(suiteName: "org.skey.updates")
    private let day: TimeInterval = 86400

    private init() {}

    func checkManually() {
        guard !checking else { return }
        checking = true
        status = "Đang kiểm tra trên GitHub…"
        Task {
            defer { checking = false }
            do {
                let release = try await check()
                status = release.newer(than: Self.version) ? "Đã có SKey \(release.tag)." : "Bạn đang dùng phiên bản mới nhất."
            } catch {
                status = error.localizedDescription
            }
        }
    }

    private func refreshCachedRelease() -> TimeInterval? {
        guard let record = cache?.dictionary(forKey: "latest"),
              let stamp = record["date"] as? Date, let data = record["response"] as? Data,
              let release = ReleaseInfo(data) else { return nil }
        let age = -stamp.timeIntervalSinceNow
        guard (0..<day).contains(age) else { return nil }
        publish(release)
        return max(1, day - age)
    }

    func scheduleChecks(_ enabled: Bool) {
        schedule?.cancel()
        guard enabled else { available = nil; return }
        schedule = Task { @MainActor in
            var delay = refreshCachedRelease() ?? 15
            while !Task.isCancelled {
                do { try await Task.sleep(nanoseconds: UInt64(delay * 1_000_000_000)) }
                catch { return }
                guard !Task.isCancelled else { return }
                if let remaining = refreshCachedRelease() {
                    delay = remaining
                } else {
                    _ = try? await check()
                    delay = day
                }
            }
        }
    }

    private func publish(_ release: ReleaseInfo) {
        available = release.newer(than: Self.version) ? release : nil
    }

    private func check() async throws -> ReleaseInfo {
        let url = URL(string: "https://api.github.com/repos/vuhoanglam/skey/releases/latest")!
        let data = try await Download.get(url, limit: ReleaseInfo.metadataLimit)
        try Task.checkCancellation()
        guard let release = ReleaseInfo(data) else { throw UpdateError.download }
        cache?.set(["date": Date(), "response": data], forKey: "latest")
        publish(release)
        return release
    }

    nonisolated static func verifySHA256(file: URL, expected: String) throws -> Bool {
        let input = try FileHandle(forReadingFrom: file)
        defer { try? input.close() }
        var hash = SHA256()
        while let chunk = try input.read(upToCount: 65536), !chunk.isEmpty { hash.update(data: chunk) }
        return hash.finalize().map { String(format: "%02x", $0) }.joined() == expected
    }

    func install(_ release: ReleaseInfo) {
        guard !installing, release.newer(than: Self.version) else { return }
        installing = true
        window?.close()
        let panel = UpdateWindow(version: String(release.tag.dropFirst()), dismiss: { [weak self] in
            self?.window?.close()
            self?.window = nil
        }, retry: { [weak self] in self?.install(release) })
        window = panel
        NSApp.activate(ignoringOtherApps: true)
        panel.makeKeyAndOrderFront(nil)
        let report: UpdateReport = { stage in
            DispatchQueue.main.async { panel.display(stage) }
        }
        Task { @MainActor in
            defer { installing = false }
            let fm = FileManager.default
            let directory = fm.temporaryDirectory.appendingPathComponent(UUID().uuidString, isDirectory: true)
            var created = false
            do {
                try fm.createDirectory(at: directory, withIntermediateDirectories: false,
                                       attributes: [.posixPermissions: 0o700])
                created = true
                let pkg = try await Package.prepare(release, in: directory, report: report)
                // Allow Quit during the download, but not mid-exchange.
                replacing = true
                let gate: FileHandle?
                switch try await AppUpdate.replace(from: pkg, release: release,
                                                   current: Bundle.main.bundleURL, report: report) {
                case .installer:
                    guard NSWorkspace.shared.open(pkg) else { throw UpdateError.open }
                    gate = nil
                case .relaunch(let handle):
                    try? fm.removeItem(at: directory)
                    gate = handle
                }
                replacing = false
                withExtendedLifetime(gate) { NSApp.terminate(nil) }
            } catch {
                replacing = false
                if created { try? fm.removeItem(at: directory) }
                report(.failed(error.localizedDescription))
            }
        }
    }
}
#endif

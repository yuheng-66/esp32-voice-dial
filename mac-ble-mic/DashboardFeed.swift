import Foundation

private struct PlanUsage: Decodable {
    struct Provider: Decodable {
        struct Window: Decodable {
            let available: Bool
            let remainingPercent: Double?
        }
        let driver: String
        let ok: Bool
        let weekly: Window?
        let fiveHour: Window?
    }
    let providers: [Provider]
}

private struct AntigravityUsage: Decodable {
    struct Command: Decodable {
        struct Usage: Decodable {
            struct Group: Decodable {
                struct Bucket: Decodable {
                    let id: String
                    let disabled: Bool?
                    let remainingFraction: Double?

                    enum CodingKeys: String, CodingKey {
                        case id, disabled
                        case remainingFraction = "remaining_fraction"
                    }
                }
                let buckets: [Bucket]
            }
            let groups: [Group]
        }
        let data: Usage
    }
    let status: String
    let command: Command
}

private struct MausNotifications: Decodable {
    struct Notice: Decodable {
        let id: String
        let botName: String?
        let kind: String
        let at: Double
    }
    let notifications: [Notice]
}

private struct GrokUsage: Decodable {
    struct Usage: Decodable {
        struct Window: Decodable {
            let windowMinutes: Int?
            let usedPercent: Double
        }
        let primary: Window?
        let secondary: Window?
        let tertiary: Window?
    }
    let usage: Usage?
}

private struct QuotaWindows {
    var weekly: Double?
    var fiveHour: Double?
    var fiveHourDisabled = false
}

private struct MausBots: Decodable {
    struct Bot: Decodable {
        let name: String
        let busy: Bool
        let activity: String?
    }
    let bots: [Bot]
}

final class DashboardFeed {
    private let send: (Data) -> Void
    private var lastNotices: Set<String>?
    private var nextQuota = Date.distantPast
    private var nextAntigravityQuota = Date.distantPast
    private var nextGrokQuota = Date.distantPast
    private var nextNotice = Date.distantPast
    private var nextRunningBot = Date.distantPast
    private var quotaPending = false
    private var antigravityPending = false
    private var grokPending = false
    private var noticesPending = false
    private var runningBotPending = false
    private var lastRunningBot: String?

    init(send: @escaping (Data) -> Void) {
        self.send = send
    }

    func reconnected() {
        nextQuota = .distantPast
        nextAntigravityQuota = .distantPast
        nextGrokQuota = .distantPast
        nextNotice = .distantPast
        nextRunningBot = .distantPast
        refresh()
    }

    func refresh() {
        let now = Date()
        if now >= nextQuota && !quotaPending {
            nextQuota = now.addingTimeInterval(60)
            quotaPending = true
            fetch("plan-usage", as: PlanUsage.self) { [weak self] result in
                guard let self else { return }
                quotaPending = false
                guard let providers = result?.providers.filter({ $0.driver == "codex" && $0.ok }),
                      !providers.isEmpty else { return }
                let weekly = providers.compactMap(\.weekly).first(where: { $0.available })?.remainingPercent
                let fiveHour = providers.compactMap(\.fiveHour).first(where: { $0.available })?.remainingPercent
                sendQuotas(slot: 0, windows: QuotaWindows(weekly: weekly, fiveHour: fiveHour))
            }
        }
        if now >= nextAntigravityQuota && !antigravityPending {
            nextAntigravityQuota = now.addingTimeInterval(60)
            antigravityPending = true
            DispatchQueue.global(qos: .utility).async { [weak self] in
                let remaining = Self.fetchAntigravityQuota()
                let second = Self.fetchSecondAntigravityQuota()
                DispatchQueue.main.async { [weak self] in
                    guard let self else { return }
                    antigravityPending = false
                    if let remaining { sendQuotas(slot: 1, windows: remaining) }
                    if let second { sendQuotas(slot: 2, windows: second) }
                }
            }
        }
        if now >= nextGrokQuota && !grokPending {
            nextGrokQuota = now.addingTimeInterval(60)
            grokPending = true
            DispatchQueue.global(qos: .utility).async { [weak self] in
                let remaining = Self.fetchGrokQuotas()
                DispatchQueue.main.async { [weak self] in
                    guard let self else { return }
                    grokPending = false
                    if let remaining { sendQuotas(slot: 3, windows: remaining) }
                }
            }
        }
        if now >= nextRunningBot && !runningBotPending {
            nextRunningBot = now.addingTimeInterval(5)
            runningBotPending = true
            fetch("bots?messages=0", as: MausBots.self) { [weak self] result in
                guard let self else { return }
                runningBotPending = false
                guard let result else { return }
                let names = result.bots.filter { $0.busy && $0.activity == "working" }
                    .map(\.name).sorted()
                let name = if let lastRunningBot, let index = names.firstIndex(of: lastRunningBot) {
                    names[(index + 1) % names.count]
                } else {
                    names.first
                }
                lastRunningBot = name
                if let name {
                    let latin = name.applyingTransform(.toLatin, reverse: false) ?? name
                    let ascii = latin.folding(options: [.diacriticInsensitive, .widthInsensitive], locale: nil)
                        .utf8.filter { (32...126).contains($0) }
                    send(Data([6] + (ascii.isEmpty ? Array("Agent".utf8) : Array(ascii.prefix(18)))))
                } else {
                    send(Data([6, 0]))
                }
            }
        }
        if now >= nextNotice && !noticesPending {
            nextNotice = now.addingTimeInterval(5)
            noticesPending = true
            fetch("notifications", as: MausNotifications.self) { [weak self] result in
                guard let self else { return }
                noticesPending = false
                guard let result else { return }
                let previous = lastNotices
                lastNotices = Set(result.notifications.map(\.id))
                guard let previous else { return }
                let recent = Date().timeIntervalSince1970 * 1000 - 60_000
                guard let event = result.notifications
                    .filter({ $0.kind == "done" && $0.at >= recent && !previous.contains($0.id) })
                    .max(by: { $0.at < $1.at }) else { return }
                let name = (event.botName ?? "Agent")
                    .folding(options: [.diacriticInsensitive, .widthInsensitive], locale: nil)
                let ascii = name.utf8.filter { (32...126).contains($0) }
                send(Data([3] + (ascii.isEmpty ? Array("Agent".utf8) : Array(ascii.prefix(18)))))
            }
        }
    }

    private func sendQuotas(slot: UInt8, windows: QuotaWindows) {
        func packet(_ type: UInt8, _ percent: Double?, disabled: Bool = false) {
            let tenths: UInt16
            if disabled { tenths = 1001 }
            else if let percent, percent.isFinite, (0...100).contains(percent) {
                tenths = UInt16((percent * 10).rounded())
            } else {
                tenths = 1002
            }
            send(Data([type, slot, UInt8(truncatingIfNeeded: tenths), UInt8(tenths >> 8)]))
        }
        packet(7, windows.weekly)
        packet(8, windows.fiveHour, disabled: windows.fiveHourDisabled)
    }

    private static func fetchSecondAntigravityQuota() -> QuotaWindows? {
        let envPath = ProcessInfo.processInfo.environment["VOICEDIAL_SECONDARY_HOME"]
        let secondHome = envPath.map { URL(fileURLWithPath: $0) }
            ?? FileManager.default.homeDirectoryForCurrentUser
                .appendingPathComponent(".config/voicedial/antigravity-b")
        var isDirectory: ObjCBool = false
        guard FileManager.default.fileExists(atPath: secondHome.path, isDirectory: &isDirectory),
              isDirectory.boolValue,
              let firstAccount = antigravityAccount(),
              let secondAccount = antigravityAccount(home: secondHome),
              firstAccount.caseInsensitiveCompare(secondAccount) != .orderedSame else { return nil }
        return fetchAntigravityQuota(home: secondHome)
    }

    private static func antigravityAccount(home: URL? = nil) -> String? {
        guard let data = runAntigravity(["login", "--status"], home: home),
              let line = String(data: data, encoding: .utf8),
              let prefix = line.range(of: "Signed in as "),
              let suffix = line.range(of: " (", range: prefix.upperBound..<line.endIndex)
        else { return nil }
        return String(line[prefix.upperBound..<suffix.lowerBound])
    }

    private static func fetchAntigravityQuota(home: URL? = nil) -> QuotaWindows? {
        guard let data = runAntigravity(["usage", "--json"], home: home),
              let usage = try? JSONDecoder().decode(AntigravityUsage.self, from: data),
              usage.status == "SUCCESS" else { return nil }
        let buckets = usage.command.data.groups.flatMap { $0.buckets }
        let weekly = buckets.first { $0.id == "gemini-weekly" }
        let fiveHour = buckets.first { $0.id == "gemini-5h" }
        return QuotaWindows(
            weekly: weekly?.remainingFraction.map { $0 * 100 },
            fiveHour: fiveHour?.remainingFraction.map { $0 * 100 },
            fiveHourDisabled: fiveHour?.disabled == true
        )
    }

    private static func fetchGrokQuotas() -> QuotaWindows? {
        let executable = URL(fileURLWithPath: "/opt/homebrew/bin/codexbar")
        guard let data = run(executable, ["usage", "--provider", "grok", "--source", "cli", "--format", "json"]),
              let result = try? JSONDecoder().decode([GrokUsage].self, from: data) else { return nil }
        guard let usage = result.compactMap(\.usage).first else { return nil }
        let windows = [usage.primary, usage.secondary, usage.tertiary].compactMap { $0 }
        return QuotaWindows(
            weekly: windows.first { $0.windowMinutes == 7 * 24 * 60 }.map { 100 - $0.usedPercent },
            fiveHour: windows.first { $0.windowMinutes == 5 * 60 }.map { 100 - $0.usedPercent }
        )
    }

    private static func runAntigravity(_ arguments: [String], home: URL?) -> Data? {
        let executable = FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent(".local/bin/agy")
        return run(executable, arguments, home: home)
    }

    private static func run(_ executable: URL, _ arguments: [String], home: URL? = nil) -> Data? {
        let process = Process()
        process.executableURL = executable
        process.arguments = arguments
        if let home {
            var environment = ProcessInfo.processInfo.environment
            environment["HOME"] = home.path
            environment.removeValue(forKey: "GEMINI_CLI_HOME")
            process.environment = environment
        }
        let output = Pipe()
        process.standardOutput = output
        process.standardError = FileHandle.nullDevice
        process.standardInput = FileHandle.nullDevice
        do { try process.run() } catch { return nil }
        let timeout = DispatchWorkItem {
            if process.isRunning { process.terminate() }
        }
        DispatchQueue.global(qos: .utility).asyncAfter(deadline: .now() + 12, execute: timeout)
        defer { timeout.cancel() }
        let data = output.fileHandleForReading.readDataToEndOfFile()
        process.waitUntilExit()
        return process.terminationStatus == 0 ? data : nil
    }

    private func fetch<T: Decodable>(_ endpoint: String, as _: T.Type,
                                     completion: @escaping (T?) -> Void) {
        let url = URL(string: "http://127.0.0.1:8799/api/\(endpoint)")!
        var request = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData)
        request.timeoutInterval = 4
        URLSession.shared.dataTask(with: request) { data, response, _ in
            let result: T?
            if let data, (response as? HTTPURLResponse)?.statusCode == 200 {
                result = try? JSONDecoder().decode(T.self, from: data)
            } else {
                result = nil
            }
            DispatchQueue.main.async { completion(result) }
        }.resume()
    }
}

// "Distribute" (user's spec, 2026-11-28): once every image in the list came from a vector PSD
// and has been converted (AI + PNG) and resized (sm.jpg), the Distribute button moves those
// three files into the user's drawing folders, each in a subfolder named after the year:
//   PNG     → <PNG folder>/<year>        default ~/Pictures/Drawings
//   AI      → <AI folder>/<year>         default ~/Pictures/Drawings/AI
//   sm.jpg  → <Small JPEG folder>/<year> default ~/Pictures/Drawings/sm
// The folders are set in NirPic › Settings. The year is the PSD's creation year (its XMP
// CreateDate) or, without one, the current year. A missing year folder is created, and so is a
// missing default folder; a missing folder the user chose is an error (check Settings).
// The three files keep the PSD's name ("Art.png", "Art.ai", "Art sm.jpg"); when a file of that name is
// already there, the user is asked: Replace or Skip, with "Apply to all" (ConflictAsker).

import Foundation
import SwiftUI

/// Sets a file's creation and modification dates (the PSD's creation time).
enum FileDates {
    static func apply(_ date: Date?, to urls: [URL]) {
        guard let date else { return }
        for url in urls {
            try? FileManager.default.setAttributes([.creationDate: date, .modificationDate: date],
                                                   ofItemAtPath: url.path)
        }
    }
}

/// The three base folders (the year is added automatically), kept in the app's defaults.
@MainActor
final class DistributeSettings: ObservableObject {
    static let shared = DistributeSettings()

    enum Kind: String, CaseIterable, Identifiable {
        case png, ai, small
        var id: String { rawValue }
        var title: String {
            switch self {
            case .png:   return "PNG files"
            case .ai:    return "AI files"
            case .small: return "Resized JPEGs (sm.jpg)"
            }
        }
        var key: String { "distribute.\(rawValue)" }
        var defaultURL: URL {
            let drawings = FileManager.default.homeDirectoryForCurrentUser
                .appendingPathComponent("Pictures").appendingPathComponent("Drawings")
            switch self {
            case .png:   return drawings
            case .ai:    return drawings.appendingPathComponent("AI")
            case .small: return drawings.appendingPathComponent("sm")
            }
        }
    }

    @Published private var paths: [Kind: String] = [:]

    private init() {
        for k in Kind.allCases { paths[k] = Snapshot.defaults.string(forKey: k.key) }
    }

    func folder(_ k: Kind) -> URL {
        paths[k].map { URL(fileURLWithPath: $0, isDirectory: true) } ?? k.defaultURL
    }
    func isDefault(_ k: Kind) -> Bool { folder(k).standardizedFileURL == k.defaultURL.standardizedFileURL }

    func set(_ k: Kind, _ url: URL?) {
        paths[k] = url?.path
        if let url { Snapshot.defaults.set(url.path, forKey: k.key) }
        else { Snapshot.defaults.removeObject(forKey: k.key) }
    }

    func choose(_ k: Kind) {
        let panel = NSOpenPanel()
        panel.title = "Choose the folder for \(k.title) (the year folder is added automatically)"
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.canCreateDirectories = true
        panel.prompt = "Choose"
        panel.directoryURL = folder(k)
        if panel.runModal() == .OK, let url = panel.url { set(k, url) }
    }
}

enum Distributor {
    struct Job { let id: UUID; let name: String; let created: Date?; let png: URL; let ai: URL; let small: URL }
    /// Where each file ended up (its old place when the user chose Skip), and how many were skipped.
    struct Moved { let png: URL; let ai: URL; let small: URL; let skipped: Int }
    enum Choice { case replace, skip }

    enum DistributeError: LocalizedError {
        case missingFolder(String, URL)
        var errorDescription: String? {
            switch self {
            case .missingFolder(let what, let url):
                return "The \(what) folder doesn't exist: \(url.path). Check NirPic › Settings."
            }
        }
    }

    static func year(of date: Date?) -> Int { Calendar.current.component(.year, from: date ?? Date()) }

    /// Moves one PSD's three files into <base>/<year> folders. When a file of the same name is
    /// already there, `ask` decides (user's rule, 2026-11-28): replace it, or skip this file
    /// (it then stays where it is).
    static func distribute(_ job: Job, png pngBase: URL, ai aiBase: URL, small smallBase: URL,
                           ask: (URL) async -> Choice) async throws -> Moved {
        typealias Kind = DistributeSettings.Kind
        let fm = FileManager.default
        let year = String(year(of: job.created))
        var dirs: [URL] = []
        for (what, base) in [("PNG", pngBase), ("AI", aiBase), ("resized JPEG", smallBase)] {
            var isDir: ObjCBool = false
            let exists = fm.fileExists(atPath: base.path, isDirectory: &isDir)
            if !exists, Kind.allCases.contains(where: { $0.defaultURL.standardizedFileURL == base.standardizedFileURL }) {
                try fm.createDirectory(at: base, withIntermediateDirectories: true)   // a default folder: made when needed
                isDir = true
            }
            guard isDir.boolValue else { throw DistributeError.missingFolder(what, base) }
            let dir = base.appendingPathComponent(year, isDirectory: true)
            try fm.createDirectory(at: dir, withIntermediateDirectories: true)
            dirs.append(dir)
        }
        let targets = [dirs[0].appendingPathComponent(job.name + ".png"),
                       dirs[1].appendingPathComponent(job.name + ".ai"),
                       dirs[2].appendingPathComponent(job.name + " sm.jpg")]
        var final: [URL] = [], skipped = 0
        for (src, dst) in zip([job.png, job.ai, job.small], targets) {
            if src.standardizedFileURL == dst.standardizedFileURL { final.append(dst); continue }
            if fm.fileExists(atPath: dst.path) {
                if await ask(dst) == .skip { final.append(src); skipped += 1; continue }
                try fm.removeItem(at: dst)
            }
            try fm.moveItem(at: src, to: dst)
            FileDates.apply(job.created, to: [dst])     // a move onto another volume is a copy
            final.append(dst)
        }
        return Moved(png: final[0], ai: final[1], small: final[2], skipped: skipped)
    }
}

/// The "already exists" question, asked once per conflicting file, unless the user ticked
/// "Apply to all" (Finder's wording), which keeps that answer for the rest of this Distribute.
@MainActor
final class ConflictAsker {
    private var remembered: Distributor.Choice?

    func ask(_ existing: URL) -> Distributor.Choice {
        if let remembered { return remembered }
        let alert = NSAlert()
        alert.alertStyle = .warning
        alert.messageText = "An item named “\(existing.lastPathComponent)” already exists in “\(existing.deletingLastPathComponent().lastPathComponent)”."
        alert.informativeText = "Do you want to replace it with the one you're moving, or skip this file? A skipped file stays where it is.\n\n\(existing.deletingLastPathComponent().path)"
        alert.addButton(withTitle: "Skip")       // default (Return): the safe choice
        alert.addButton(withTitle: "Replace")
        alert.showsSuppressionButton = true
        alert.suppressionButton?.title = "Apply to all"
        NSApp.activate(ignoringOtherApps: true)
        let choice: Distributor.Choice = alert.runModal() == .alertSecondButtonReturn ? .replace : .skip
        if alert.suppressionButton?.state == .on { remembered = choice }
        return choice
    }
}

/// NirPic › Settings… (⌘,)
struct SettingsView: View {
    @ObservedObject var settings = DistributeSettings.shared

    var body: some View {
        Form {
            Section {
                ForEach(DistributeSettings.Kind.allCases) { k in
                    LabeledContent(k.title) {
                        HStack {
                            Text(settings.folder(k).path)
                                .lineLimit(1).truncationMode(.head)
                                .foregroundStyle(.secondary)
                                .help(settings.folder(k).path)
                                .frame(maxWidth: .infinity, alignment: .leading)
                            Button("Change…") { settings.choose(k) }
                            Button("Default") { settings.set(k, nil) }
                                .disabled(settings.isDefault(k))
                        }
                    }
                }
            } header: {
                Text("Distribute moves the files into these folders")
            } footer: {
                Text("Each file goes into a subfolder named after the year the PSD was created (for example …/\(String(Distributor.year(of: nil)))), which is created when missing.")
                    .font(.callout).foregroundStyle(.secondary)
            }
        }
        .formStyle(.grouped)
        .frame(width: 640)
        .fixedSize(horizontal: false, vertical: true)
    }
}

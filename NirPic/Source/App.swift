// App entry point, menus, and the three ways files arrive:
//   1. File > Open… (Cmd-O)       -> AppModel.showOpenPanel()
//   2. drag & drop onto the window -> ContentView .onDrop
//      (or onto the Dock icon, which arrives like 3)
//   3. Finder "Open With"          -> AppDelegate.application(_:open:)

import SwiftUI
import AppKit
import UniformTypeIdentifiers

struct FileItem: Identifiable {
    /// done: the small JPEG, and whether the original was also replaced by a rotated version.
    /// preparing: a PSD being converted to its cropped PNG (PSDImporter).
    enum Status { case preparing, pending, working, done(URL, rotatedOriginal: Bool), failed(String) }
    let id = UUID()
    /// The file the app works on. For a PSD this becomes the PNG made from it.
    var url: URL
    /// The file the user added (the PSD, for PSDs); used to skip duplicates.
    var sourceURL: URL
    init(url: URL) { self.url = url; self.sourceURL = url }
    var isPreparing: Bool { if case .preparing = status { return true }; return false }
    /// Still a PSD: not converted (yet, or it failed). Never resized or rotated.
    var isUnconvertedPSD: Bool { PSDImporter.isPSD(url) }
    var status: Status = .pending
    /// Clockwise 90° turns the user asked for, counted up without wrapping so the on-screen turn
    /// always animates clockwise. Applied (mod 4) when Resize is clicked, then reset to 0.
    var turns: Int = 0
    var quarterTurns: Int { turns % 4 }
    /// Bumped when the original file changes on disk, so its thumbnail reloads.
    var revision: Int = 0
    /// PSD conversion progress, shown over the thumbnail: stage name and 0…1.
    var stage = ""
    var progress: Double = 0
    /// For a PSD with vector layers: the AI made from it (url is then its PNG).
    var ai: URL? = nil
    /// The PSD's creation time (XMP), applied to every file made from it.
    var created: Date? = nil
    /// Crop (user's rule, 2026-12-14): the part of the picture to keep, in upright pixels of the
    /// file (orientation applied, before the pending rotation); nil = the whole picture. Every
    /// save (Resize, Save as JPEG, Save # JPG) uses only this part. The file itself isn't cropped.
    var crop: CGRect? = nil
    /// Its AI, PNG and sm.jpg were moved to the drawing folders (Distribute).
    var distributed = false
    var smallJPEG: URL? { if case .done(let u, _) = status { return u }; return nil }
}

@MainActor
final class AppModel: ObservableObject {
    static let shared: AppModel = { migrateOldSettings(); return AppModel() }()

    /// The app was called "Image Resizer" (bundle id com.ny.imageresizer) until 2026-12-04. On the
    /// first NirPic launch its settings are copied over once: percent, quality, columns, list
    /// width, Renumber, Distribute folders and the window frame (key renamed with the window).
    private static func migrateOldSettings() {
        guard !Snapshot.isActive else { return }
        let d = UserDefaults.standard
        guard !d.bool(forKey: "migratedFromImageResizer") else { return }
        d.set(true, forKey: "migratedFromImageResizer")
        guard let old = d.persistentDomain(forName: "com.ny.imageresizer") else { return }
        for (key, value) in old where d.object(forKey: key) == nil {
            d.set(value, forKey: key.replacingOccurrences(of: "ImageResizerMainWindow", with: "NirPicMainWindow"))
        }
    }

    /// At least one image is always selected while the list has any (user's rule, 2026-12-01):
    /// the first by default. Images that leave the list leave the selection; if none is left,
    /// the first image is selected.
    @Published var files: [FileItem] = [] {
        didSet {
            let ids = Set(files.map(\.id))
            let kept = selection.intersection(ids)
            if kept != selection { selection = kept }
            if selection.isEmpty, let first = files.first { selection = [first.id]; anchorID = first.id }
        }
    }
    /// The image list shows 1 or 2 columns (default 1), sized to the list's width.
    @Published var listColumns: Int = Snapshot.defaults.object(forKey: "listColumns") as? Int ?? 1 {
        didSet { Snapshot.defaults.set(listColumns, forKey: "listColumns") }
    }
    @Published var percent: Double = Snapshot.defaults.object(forKey: "percent") as? Double ?? 50 {
        didSet { Snapshot.defaults.set(percent, forKey: "percent") }
    }
    @Published var quality: Double = Snapshot.defaults.object(forKey: "quality") as? Double ?? 85 {
        didSet { Snapshot.defaults.set(quality, forKey: "quality") }
    }
    /// nil = save each JPEG next to its original.
    @Published var outputFolder: URL? = nil
    @Published var isWorking = false
    /// The selected images (click = one, ⌘-click adds/removes, ⇧-click = a range). ⌘R and ⌘S
    /// act on all of them; the right-hand pane shows the topmost one.
    @Published var selection: Set<UUID> = []
    /// Where a ⇧-click range starts (the last plain or ⌘ click).
    private var anchorID: UUID?

    /// The first (topmost) selected image; setting it selects only that image.
    var selectedID: UUID? {
        get { files.first { selection.contains($0.id) }?.id }
        set { selection = newValue.map { [$0] } ?? []; anchorID = newValue }
    }

    /// ⌘A: every image.
    func selectAll() {
        guard !files.isEmpty else { return }
        selection = Set(files.map(\.id))
        anchorID = files.first?.id
    }

    /// A click on a thumbnail, with the modifier keys held at the time.
    func click(_ id: UUID, modifiers: NSEvent.ModifierFlags) {
        if modifiers.contains(.shift), let anchor = anchorID,
           let a = files.firstIndex(where: { $0.id == anchor }), let b = files.firstIndex(where: { $0.id == id }) {
            selection = Set(files[min(a, b)...max(a, b)].map(\.id))
        } else if modifiers.contains(.command) {
            if selection.contains(id) {
                if selection.count > 1 { selection.remove(id) }     // never leave nothing selected
            } else {
                selection.insert(id)
            }
            anchorID = id
        } else {
            selectedID = id
        }
    }

    @Published var message: String? = nil

    static let percentRange: ClosedRange<Double> = 1...1000

    var percentIsValid: Bool { Self.percentRange.contains(percent) }

    func add(_ urls: [URL]) {
        var skipped = 0
        for url in urls {
            guard Resizer.isAccepted(url) else { skipped += 1; continue }
            let std = url.standardizedFileURL
            guard !files.contains(where: { $0.sourceURL == std || $0.url == std }) else { continue }
            var item = FileItem(url: std)
            if PSDImporter.isPSD(std) {
                item.status = .preparing
                convertPSD(item.id, std)
            }
            files.append(item)
        }
        message = skipped > 0 ? "Skipped \(skipped) file\(skipped == 1 ? "" : "s") that \(skipped == 1 ? "isn't" : "aren't") JPEG, PNG, HEIC or PSD." : nil
    }

    /// PSD → PNG (and AI when it has vector layers) next to it; the item then works on the PNG.
    private func convertPSD(_ id: UUID, _ psd: URL) {
        Task.detached(priority: .userInitiated) {
            var lastSent = (stage: "", fraction: -1.0)
            let result = Result {
                try autoreleasepool {
                    try PSDImporter.convert(psd) { stage, fraction in
                        // Throttle: new stage, or at least 2% further.
                        guard stage != lastSent.stage || fraction - lastSent.fraction >= 0.02 else { return }
                        lastSent = (stage, fraction)
                        DispatchQueue.main.async {
                            let model = AppModel.shared
                            guard let i = model.files.firstIndex(where: { $0.id == id }) else { return }
                            model.files[i].stage = stage
                            model.files[i].progress = fraction
                        }
                    }
                }
            }
            await MainActor.run {
                let model = AppModel.shared
                guard let i = model.files.firstIndex(where: { $0.id == id }) else { return }
                switch result {
                case .success(let out):
                    model.files[i].url = out.png
                    model.files[i].ai = out.ai
                    model.files[i].created = out.created
                    model.files[i].status = .pending
                    model.files[i].revision += 1
                    model.message = "Saved \(out.png.lastPathComponent)"
                        + (out.ai.map { " and \($0.lastPathComponent)" } ?? "")
                        + " from \(psd.lastPathComponent)."
                case .failure(let error):
                    model.files[i].status = .failed(error.localizedDescription)
                }
            }
        }
    }

    var anyPreparing: Bool { files.contains { $0.isPreparing } }

    func showOpenPanel() {
        let panel = NSOpenPanel()
        panel.title = "Choose images to resize"
        panel.allowedContentTypes = Resizer.acceptedTypes
        panel.allowsMultipleSelection = true
        panel.canChooseDirectories = false
        if panel.runModal() == .OK { add(panel.urls) }
    }

    func chooseOutputFolder() {
        let panel = NSOpenPanel()
        panel.title = "Choose where to save the resized JPEGs"
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.canCreateDirectories = true
        panel.prompt = "Choose"
        if panel.runModal() == .OK { outputFolder = panel.url }
    }

    func remove(_ id: UUID) {
        guard !isWorking else { return }
        if selection == [id], let i = files.firstIndex(where: { $0.id == id }) {
            let next = i + 1 < files.count ? i + 1 : i - 1
            selectedID = next >= 0 ? files[next].id : nil
        }
        files.removeAll { $0.id == id }
    }

    /// Rotate Right: 90° clockwise (icon on the thumbnail, or Cmd-R on the selected image).
    func rotateRight(_ id: UUID) {
        guard !isWorking, let i = files.firstIndex(where: { $0.id == id }),
              !files[i].isPreparing, !files[i].isUnconvertedPSD else { return }
        withAnimation(.easeInOut(duration: 0.2)) { files[i].turns += 1 }
        files[i].status = .pending
    }

    func rotateSelected() {
        for item in files where selection.contains(item.id) { rotateRight(item.id) }
    }

    func clear() {
        files.removeAll()
        selection = []
        message = nil
    }

    func resizeAll() {
        guard percentIsValid, !files.isEmpty, !isWorking, !anyPreparing else { return }
        isWorking = true
        message = nil
        let pct = percent, q = quality / 100, folder = outputFolder
        // PSDs whose conversion failed stay as they are (marked failed); everything else runs.
        let ready = files.filter { !$0.isUnconvertedPSD }
        let jobs = ready.map { ($0.id, $0.url, $0.quarterTurns, $0.created, $0.crop) }
        for i in files.indices where !files[i].isUnconvertedPSD { files[i].status = .working }

        Task.detached(priority: .userInitiated) {
            await withTaskGroup(of: (UUID, FileItem.Status).self) { group in
                for (id, url, turns, created, crop) in jobs {
                    group.addTask {
                        do {
                            // Small JPEG first (from the untouched original, with the rotation),
                            // then, for rotated images only, replace the original with a rotated
                            // copy in its own size and format (user's choice, 2026-11-27).
                            let out = try autoreleasepool {
                                try Resizer.resize(url, percent: pct, quality: q, into: folder,
                                                   quarterTurns: turns, crop: crop)
                            }
                            FileDates.apply(created, to: [out])
                            if turns != 0 {
                                do {
                                    try autoreleasepool { try Resizer.rotateOriginal(url, quarterTurns: turns) }
                                    FileDates.apply(created, to: [url])
                                } catch {
                                    return (id, .failed("Saved \(out.lastPathComponent), but couldn't rotate the original: \(error.localizedDescription)"))
                                }
                            }
                            return (id, .done(out, rotatedOriginal: turns != 0))
                        } catch {
                            return (id, .failed(error.localizedDescription))
                        }
                    }
                }
                for await (id, status) in group {
                    await MainActor.run { AppModel.shared.setStatus(id, status) }
                }
            }
            await MainActor.run { AppModel.shared.finish() }
        }
    }

    private func setStatus(_ id: UUID, _ status: FileItem.Status) {
        guard let i = files.firstIndex(where: { $0.id == id }) else { return }
        files[i].status = status
        files[i].distributed = false
        if case .done(_, true) = status {
            // The original on disk now carries the rotation: show it as is (no animation).
            // A crop turns with it (it is kept in the file's upright pixels).
            if let crop = files[i].crop, let now = Resizer.uprightSize(of: files[i].url) {
                let k = files[i].quarterTurns
                let before = k % 2 == 1 ? CGSize(width: now.1, height: now.0) : CGSize(width: now.0, height: now.1)
                files[i].crop = Resizer.rotateRect(crop, in: before, quarterTurns: k)
            }
            files[i].turns = 0
            files[i].revision += 1
        }
    }

    private func finish() {
        isWorking = false
        let ok = files.filter { if case .done = $0.status { return true }; return false }.count
        let failed = files.count - ok
        let rotated = files.filter { if case .done(_, true) = $0.status { return true }; return false }.count
        message = "Saved \(ok) JPEG\(ok == 1 ? "" : "s")"
            + (rotated > 0 ? ", rotated \(rotated) original\(rotated == 1 ? "" : "s")" : "")
            + (failed > 0 ? ", \(failed) failed." : ".")
    }

    /// Distribute is offered only when every image came from a vector PSD, was converted to AI +
    /// PNG and then resized (and not rotated since), and hasn't been distributed yet.
    var canDistribute: Bool {
        !files.isEmpty && !isWorking && !anyPreparing && files.allSatisfy {
            $0.ai != nil && $0.smallJPEG != nil && !$0.distributed
        }
    }

    func distribute() {
        guard canDistribute else { return }
        isWorking = true
        message = nil
        let s = DistributeSettings.shared
        let (pngBase, aiBase, smallBase) = (s.folder(.png), s.folder(.ai), s.folder(.small))
        let jobs = files.compactMap { f -> Distributor.Job? in
            guard let ai = f.ai, let small = f.smallJPEG else { return nil }
            return Distributor.Job(id: f.id, name: f.sourceURL.deletingPathExtension().lastPathComponent,
                                   created: f.created, png: f.url, ai: ai, small: small)
        }
        let asker = ConflictAsker()
        Task.detached(priority: .userInitiated) {
            var moved = 0, skipped = 0, errors: [String] = [], years = Set<Int>(), succeeded: [UUID] = []
            for job in jobs {
                let result: Result<Distributor.Moved, Error>
                do {
                    result = .success(try await Distributor.distribute(job, png: pngBase, ai: aiBase, small: smallBase) { dst in
                        await MainActor.run { asker.ask(dst) }
                    })
                } catch { result = .failure(error) }
                switch result {
                case .success(let m):
                    skipped += m.skipped
                    succeeded.append(job.id)
                    if m.skipped < 3 { moved += 1; years.insert(Distributor.year(of: job.created)) }
                case .failure(let error): errors.append("\(job.name): \(error.localizedDescription)")
                }
                await MainActor.run {
                    let model = AppModel.shared
                    guard let i = model.files.firstIndex(where: { $0.id == job.id }) else { return }
                    switch result {
                    case .success(let m):
                        model.files[i].url = m.png
                        model.files[i].ai = m.ai
                        model.files[i].status = .done(m.small, rotatedOriginal: false)
                        model.files[i].distributed = true
                    case .failure(let error):
                        model.files[i].status = .failed("Not distributed: \(error.localizedDescription)")
                    }
                }
            }
            let summary = "Distributed \(moved) drawing\(moved == 1 ? "" : "s")"
                + (years.isEmpty ? "" : " (" + years.sorted().map(String.init).joined(separator: ", ") + ")")
                + (skipped > 0 ? ", skipped \(skipped) file\(skipped == 1 ? "" : "s") that already existed" : "")
                + (errors.isEmpty ? "." : ". Failed: " + errors.joined(separator: "; "))
            let done = succeeded
            await MainActor.run { AppModel.shared.finishDistribute(succeeded: done, summary: summary) }
        }
    }

    /// After Distribute (user's rule, 2026-11-28): each PSD whose files were distributed without an
    /// error goes to the Trash (recoverable) and leaves the list; with no errors the list ends up
    /// empty, so Resize and Distribute are disabled. Failed items stay listed.
    private func finishDistribute(succeeded: [UUID], summary: String) {
        var trashed = 0, notTrashed: [String] = []
        for id in succeeded {
            guard let item = files.first(where: { $0.id == id }) else { continue }
            let psd = item.sourceURL
            if PSDImporter.isPSD(psd), FileManager.default.fileExists(atPath: psd.path) {
                do { try FileManager.default.trashItem(at: psd, resultingItemURL: nil); trashed += 1 }
                catch { notTrashed.append(psd.lastPathComponent) }
            }
        }
        files.removeAll { succeeded.contains($0.id) }
        isWorking = false
        message = summary
            + (trashed > 0 ? " Moved \(trashed) PSD\(trashed == 1 ? "" : "s") to the Trash." : "")
            + (notTrashed.isEmpty ? "" : " Couldn't move to the Trash: " + notTrashed.joined(separator: ", ") + ".")
    }

    var selectedItem: FileItem? { files.first { $0.id == selectedID } }

    // MARK: Crop (user's rule, 2026-12-14)

    func canCrop(_ item: FileItem) -> Bool { !isWorking && !item.isPreparing && !item.isUnconvertedPSD }

    /// Opens the crop window for one image (the crop button, Image › Crop…, right-click).
    func openCrop(_ id: UUID) {
        guard let item = files.first(where: { $0.id == id }), canCrop(item) else { return }
        CropWindow.open(item) { [weak self] rect in self?.setCrop(id, rect) }
    }

    func cropSelected() { if let id = selectedID { openCrop(id) } }

    /// `rect` is in upright pixels of the file; nil or the whole picture = no crop.
    func setCrop(_ id: UUID, _ rect: CGRect?) {
        guard let i = files.firstIndex(where: { $0.id == id }) else { return }
        var r = rect?.integral
        if let rr = r, let size = Resizer.uprightSize(of: files[i].url),
           rr == CGRect(x: 0, y: 0, width: size.0, height: size.1) { r = nil }
        files[i].crop = r
        files[i].status = .pending                  // outputs must be made again from the crop
        message = r == nil ? "Crop removed from \(files[i].url.lastPathComponent)."
            : "Cropped \(files[i].url.lastPathComponent) to \(Int(r!.width)) × \(Int(r!.height)). Saves use the cropped picture."
    }

    /// Images that can be saved as a JPEG: not a JPEG already, and ready (a PSD once converted).
    /// A cropped JPEG counts too (user's report, 2026-12-14): its JPEG version doesn't exist yet.
    /// The original is never overwritten, so it gets the next free name ("Photo 2.jpg").
    private func jpegCandidates(_ items: [FileItem]) -> [FileItem] {
        items.filter { !$0.isPreparing && !$0.isUnconvertedPSD && (!Resizer.isJPEG($0.url) || $0.crop != nil) }
    }
    /// "Save # JPG" button (user's rule, 2026-12-01): every image in the list that isn't a JPEG.
    var nonJPEGCount: Int { jpegCandidates(files).count }
    var canSaveAllAsJPEG: Bool { !isWorking && !anyPreparing && nonJPEGCount > 0 }
    /// ⌘S: the selected images that aren't JPEGs (does nothing when they all are).
    var canSaveSelectedAsJPEG: Bool {
        !isWorking && !jpegCandidates(files.filter { selection.contains($0.id) }).isEmpty
    }

    func saveSelectedAsJPEG() {
        guard canSaveSelectedAsJPEG else { return }
        saveAsJPEG(jpegCandidates(files.filter { selection.contains($0.id) }))
    }

    func saveAllAsJPEG() {
        guard canSaveAllAsJPEG else { return }
        saveAsJPEG(jpegCandidates(files))
    }

    /// Full-size JPEGs (same pixel size, not resized) beside each original: "Photo.png" →
    /// "Photo.jpg" ("Photo 2.jpg" if taken), at the JPEG quality setting, with the rotation shown
    /// on screen; the originals aren't changed. PSD items use their PNG and get the PSD's date.
    private func saveAsJPEG(_ items: [FileItem]) {
        let jobs = items.map { ($0.url, $0.quarterTurns, $0.created, $0.crop) }
        let q = quality / 100
        isWorking = true
        message = "Saving \(jobs.count) JPEG\(jobs.count == 1 ? "" : "s")…"
        Task.detached(priority: .userInitiated) {
            let results = await withTaskGroup(of: (URL, Result<URL, Error>).self) { group in
                for (url, turns, created, crop) in jobs {
                    group.addTask {
                        let r = Result {
                            try autoreleasepool {
                                try Resizer.resize(url, percent: 100, quality: q, into: nil,
                                                   quarterTurns: turns, nameSuffix: "", crop: crop)
                            }
                        }
                        if case .success(let out) = r { FileDates.apply(created, to: [out]) }
                        return (url, r)
                    }
                }
                var all: [(URL, Result<URL, Error>)] = []
                for await r in group { all.append(r) }
                return all
            }
            let saved = results.compactMap { if case .success(let u) = $0.1 { return u }; return nil }
            let failed = results.compactMap { r -> String? in
                if case .failure(let e) = r.1 { return "\(r.0.lastPathComponent) (\(e.localizedDescription))" }; return nil
            }
            let summary = (saved.count == 1 && failed.isEmpty
                           ? "Saved \(saved[0].lastPathComponent) beside its original."
                           : "Saved \(saved.count) JPEG\(saved.count == 1 ? "" : "s") beside the originals.")
                + (failed.isEmpty ? "" : " Failed: " + failed.joined(separator: "; "))
            await MainActor.run {
                AppModel.shared.isWorking = false
                AppModel.shared.message = summary
            }
        }
    }

    // MARK: Rename (user's rules, 2026-12-03 / 12-04)

    /// The text in the Rename field.
    @Published var renameText = ""
    /// "Renumber": instead of keeping the rest of each name, number the images 1, 2, 3… in list
    /// order ("IMG_39", "IMG_40" + "Picture" → "Picture 1", "Picture 2").
    @Published var renumber: Bool = Snapshot.defaults.bool(forKey: "renumber") {
        didSet { Snapshot.defaults.set(renumber, forKey: "renumber") }
    }

    /// The longest start all the images' names (without extension) share. Rename works on every
    /// image in the list, selected or not; one image = its whole name.
    var commonNamePrefix: String {
        let stems = files.map { $0.url.deletingPathExtension().lastPathComponent }
        guard var prefix = stems.first else { return "" }
        for stem in stems.dropFirst() {
            prefix = String(zip(prefix, stem).prefix { $0.0 == $0.1 }.map(\.0))
        }
        return prefix
    }

    /// Needs text, and (without Renumber) names sharing ≥2 characters from the start. With
    /// Renumber the whole name is replaced, so no shared start is needed.
    var canRename: Bool {
        !renameText.isEmpty && !isWorking && !anyPreparing && !files.isEmpty
            && (renumber || commonNamePrefix.count >= 2)
    }

    /// "<new text>" + the rest of the old name; a space goes between them unless the new text
    /// ends with one (or the rest starts with one, or nothing is left).
    static func renamed(_ stem: String, prefix: String, to text: String) -> String? {
        guard stem.hasPrefix(prefix) else { return nil }
        return joined(text, String(stem.dropFirst(prefix.count)))
    }

    static func joined(_ text: String, _ rest: String) -> String {
        if rest.isEmpty { return text.hasSuffix(" ") ? String(text.dropLast()) : text }
        let needsSpace = !text.hasSuffix(" ") && !(rest.first?.isWhitespace ?? false)
        return text + (needsSpace ? " " : "") + rest
    }

    /// Renames every image in the list, in place. A file made from a PSD takes its PSD, AI and
    /// small JPEG along ("X sm.jpg" → "<new> sm.jpg"), so they stay a set for Distribute.
    /// Nothing is overwritten: an image whose new name belongs to another file is skipped and
    /// reported. Names swapping within the list are fine (two-step move via temporary names).
    func renameAll() {
        guard canRename else { return }
        let prefix = commonNamePrefix, text = renameText, numbering = renumber
        let fm = FileManager.default

        struct Plan { let index: Int; let moves: [(URL, URL)] }
        var plans: [Plan] = [], problems: [String] = []
        for (n, item) in files.enumerated() {
            let itemStem = item.url.deletingPathExtension().lastPathComponent
            let newItemStem = numbering ? Self.joined(text, String(n + 1))
                                        : Self.renamed(itemStem, prefix: prefix, to: text) ?? itemStem
            var small: URL? = nil
            if case .done(let u, _) = item.status { small = u }
            var moves: [(URL, URL)] = []
            for old in [item.url, item.sourceURL, item.ai, small].compactMap({ $0 }) {
                if moves.contains(where: { $0.0 == old }) { continue }
                let stem = old.deletingPathExtension().lastPathComponent
                let newStem: String
                if stem.hasPrefix(itemStem) {
                    newStem = newItemStem + stem.dropFirst(itemStem.count)          // "X sm" → "<new> sm"
                } else if numbering {
                    newStem = newItemStem + (stem.hasSuffix(" sm") ? " sm" : "")
                } else if let r = Self.renamed(stem, prefix: prefix, to: text) {
                    newStem = r
                } else { continue }
                guard !newStem.isEmpty, newStem != stem else { continue }
                moves.append((old, old.deletingLastPathComponent().appendingPathComponent(newStem)
                                    .appendingPathExtension(old.pathExtension)))
            }
            if !moves.isEmpty { plans.append(Plan(index: n, moves: moves)) }
        }

        // A target that exists and isn't itself being renamed away (or two images aiming at the
        // same name) → skip that image.
        let leaving = Set(plans.flatMap { $0.moves.map { $0.0.standardizedFileURL.path } })
        var claimed = Set<String>(), ok: [Plan] = []
        for plan in plans {
            let targets = plan.moves.map { $0.1.standardizedFileURL.path }
            if let t = targets.first(where: { (fm.fileExists(atPath: $0) && !leaving.contains($0)) || claimed.contains($0) }) {
                problems.append("\(files[plan.index].url.lastPathComponent) (“\((t as NSString).lastPathComponent)” already exists)")
            } else {
                claimed.formUnion(targets); ok.append(plan)
            }
        }

        let moves = ok.flatMap { $0.moves }
        let (finalOf, moveProblems) = Self.moveFiles(moves)
        problems += moveProblems
        let done = ok.filter { finalOf[files[$0.index].url] != nil }.count
        applyMoved(finalOf)
        message = "Renamed \(done) image\(done == 1 ? "" : "s")."
            + (problems.isEmpty ? "" : " Not renamed: " + problems.joined(separator: "; ") + ".")
        if problems.isEmpty { renameText = "" }
        registerRenameUndo(finalOf.map { ($0.key, $0.value) }, name: numbering ? "Renumber" : "Rename")
    }

    /// Moves files old → new in two steps (everything to a temporary name first), so names can
    /// be swapped among the files being moved. Returns old → new for each file that moved.
    private static func moveFiles(_ moves: [(URL, URL)]) -> ([URL: URL], [String]) {
        let fm = FileManager.default
        var problems: [String] = [], temp: [(old: URL, tmp: URL, new: URL)] = []
        for (old, new) in moves where fm.fileExists(atPath: old.path) {
            let tmp = old.deletingLastPathComponent()
                .appendingPathComponent(".ir-rename-\(UUID().uuidString).\(old.pathExtension)")
            do { try fm.moveItem(at: old, to: tmp); temp.append((old, tmp, new)) }
            catch { problems.append("\(old.lastPathComponent) (\(error.localizedDescription))") }
        }
        var finalOf: [URL: URL] = [:]
        for t in temp {
            if fm.fileExists(atPath: t.new.path) {                                   // taken meanwhile
                try? fm.moveItem(at: t.tmp, to: t.old)
                problems.append("\(t.old.lastPathComponent) (“\(t.new.lastPathComponent)” already exists)")
                continue
            }
            do { try fm.moveItem(at: t.tmp, to: t.new); finalOf[t.old] = t.new }
            catch {
                try? fm.moveItem(at: t.tmp, to: t.old)                              // put it back
                problems.append("\(t.old.lastPathComponent) (\(error.localizedDescription))")
            }
        }
        return (finalOf, problems)
    }

    /// Points every listed image (and its PSD, AI, small JPEG) at the files' new places.
    private func applyMoved(_ finalOf: [URL: URL]) {
        func mapped(_ u: URL) -> URL { finalOf[u] ?? u }
        for i in files.indices {
            let item = files[i]
            files[i].url = mapped(item.url)
            files[i].sourceURL = mapped(item.sourceURL)
            files[i].ai = item.ai.map(mapped)
            if case .done(let u, let r) = item.status { files[i].status = .done(mapped(u), rotatedOriginal: r) }
        }
    }

    /// ⌘Z (Edit › Undo Rename) puts the most recent rename/renumber back (user's rule,
    /// 2026-12-04); ⇧⌘Z redoes it. Each step is the list of file moves (old → new).
    struct RenameStep { let moves: [(URL, URL)]; let name: String }
    @Published private(set) var renameUndo: [RenameStep] = []
    @Published private(set) var renameRedo: [RenameStep] = []

    private func registerRenameUndo(_ moves: [(URL, URL)], name: String) {
        guard !moves.isEmpty else { return }
        renameUndo.append(RenameStep(moves: moves, name: name))
        renameRedo.removeAll()
        // Leave the Rename field, so ⌘Z reaches the rename instead of the field's typing.
        NSApp.keyWindow?.makeFirstResponder(nil)
    }

    var canUndoRename: Bool { !renameUndo.isEmpty && !isWorking }
    var canRedoRename: Bool { !renameRedo.isEmpty && !isWorking }

    func undoRename() {
        guard canUndoRename, let step = renameUndo.popLast() else { return }
        let done = replay(step.moves.map { ($0.1, $0.0) }, verb: "Undid \(step.name.lowercased())")
        if !done.isEmpty { renameRedo.append(RenameStep(moves: done.map { ($0.1, $0.0) }, name: step.name)) }
    }

    func redoRename() {
        guard canRedoRename, let step = renameRedo.popLast() else { return }
        let done = replay(step.moves, verb: "Redid \(step.name.lowercased())")
        if !done.isEmpty { renameUndo.append(RenameStep(moves: done, name: step.name)) }
    }

    /// Moves the files and updates the list; returns the moves that happened.
    private func replay(_ moves: [(URL, URL)], verb: String) -> [(URL, URL)] {
        let (finalOf, problems) = Self.moveFiles(moves)
        applyMoved(finalOf)
        message = "\(verb): \(finalOf.count) file\(finalOf.count == 1 ? "" : "s") renamed."
            + (problems.isEmpty ? "" : " Couldn't: " + problems.joined(separator: "; ") + ".")
        return finalOf.map { ($0.key, $0.value) }
    }

    func revealResults() {
        let outs = files.compactMap { item -> URL? in
            if case .done(let u, _) = item.status { return u }; return nil
        }
        if !outs.isEmpty { NSWorkspace.shared.activateFileViewerSelecting(outs) }
    }
}

final class AppDelegate: NSObject, NSApplicationDelegate {
    // Finder "Open With", double-click (if chosen as default), or a drop on the Dock icon.
    func application(_ application: NSApplication, open urls: [URL]) {
        guard !Snapshot.isActive else { return }
        Task { @MainActor in AppModel.shared.add(urls) }
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }

    private var keyMonitor: Any?

    /// ⌘A selects every image in the list (user's rule, 2026-12-03), unless a text field is being
    /// edited (the percent field), where ⌘A keeps selecting its text. Only in the main window.
    func applicationDidFinishLaunching(_ notification: Notification) {
        if Snapshot.isActive { Snapshot.run(); return }
        keyMonitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { event in
            guard event.modifierFlags.intersection(.deviceIndependentFlagsMask) == .command,
                  event.charactersIgnoringModifiers?.lowercased() == "a",
                  let window = event.window, window.identifier?.rawValue.hasPrefix("main") == true
                    || window.frameAutosaveName == WindowFrameKeeper.name,
                  !(window.firstResponder is NSText) else { return event }
            let model = AppModel.shared
            guard !model.files.isEmpty else { return event }
            model.selectAll()
            return nil
        }
    }
}

@main
struct NirPicApp: App {
    @NSApplicationDelegateAdaptor(AppDelegate.self) var delegate
    @StateObject private var model = AppModel.shared

    /// Creating the model first copies the old "Image Resizer" settings (incl. the window frame).
    init() { _ = AppModel.shared }

    /// A text field (or other text) is being edited in the front window.
    static var editingText: Bool { NSApp.keyWindow?.firstResponder is NSText }

    var body: some Scene {
        Window("NirPic", id: "main") {
            ContentView()
                .environmentObject(model)
        }
        .defaultSize(width: 680, height: 560)
        .commands {
            CommandGroup(replacing: .appInfo) {
                Button("About NirPic") { CreditsWindow.open() }
            }
            CommandGroup(replacing: .newItem) {
                Button("Open…") { model.showOpenPanel() }
                    .keyboardShortcut("o")
                Button("Choose Output Folder…") { model.chooseOutputFolder() }
                    .keyboardShortcut("o", modifiers: [.command, .shift])
                Divider()
                Button("Clear List") { model.clear() }
                    .keyboardShortcut(.delete, modifiers: [.command])
                    .disabled(model.files.isEmpty || model.isWorking)
            }
            // ⌘Z / ⇧⌘Z: while typing in a field they act on the typing as usual; otherwise they
            // undo/redo the last rename (the app's only undoable action).
            CommandGroup(replacing: .undoRedo) {
                Button(model.canUndoRename && !Self.editingText ? "Undo \(model.renameUndo.last?.name ?? "")" : "Undo") {
                    if Self.editingText { NSApp.sendAction(Selector(("undo:")), to: nil, from: nil) }
                    else { model.undoRename() }
                }
                .keyboardShortcut("z")
                Button(model.canRedoRename && !Self.editingText ? "Redo \(model.renameRedo.last?.name ?? "")" : "Redo") {
                    if Self.editingText { NSApp.sendAction(Selector(("redo:")), to: nil, from: nil) }
                    else { model.redoRename() }
                }
                .keyboardShortcut("z", modifiers: [.command, .shift])
            }
            CommandGroup(replacing: .saveItem) {
                Button("Save as JPEG") { model.saveSelectedAsJPEG() }
                    .keyboardShortcut("s")
                    .disabled(!model.canSaveSelectedAsJPEG)
            }
            CommandGroup(after: .newItem) {
                Button("Distribute") { model.distribute() }
                    .keyboardShortcut("d")
                    .disabled(!model.canDistribute)
            }
            CommandMenu("Image") {
                Button("Rotate Right") { model.rotateSelected() }
                    .keyboardShortcut("r")
                    .disabled(model.selection.isEmpty || model.isWorking)
                Button("Crop…") { model.cropSelected() }
                    .keyboardShortcut("k")
                    .disabled(model.selectedItem.map { !model.canCrop($0) } ?? true)
            }
        }

        Settings {
            SettingsView()
        }
    }
}

import SwiftUI
import UniformTypeIdentifiers
import ImageIO

struct ContentView: View {
    @EnvironmentObject var model: AppModel
    @State private var dropTargeted = false

    private static let numberFormat: NumberFormatter = {
        let f = NumberFormatter()
        f.numberStyle = .decimal
        f.minimum = 1
        f.maximum = 1000
        f.maximumFractionDigits = 2
        return f
    }()

    var body: some View {
        VStack(spacing: 0) {
            // Rename row at the very top, above the images (user's layout, 2026-12-04).
            renameRow.padding(.horizontal, 14).padding(.vertical, 10)
                .background(Panel.rowTint)
            Divider()
            Group {
                if model.files.isEmpty {
                    emptyState.frame(maxWidth: .infinity, maxHeight: .infinity)
                } else {
                    // Left: the image list; right: the selected image, large. The divider between
                    // them can be dragged (user's layout, 2026-12-01).
                    HSplitView {
                        listPane
                            .frame(minWidth: 170, idealWidth: 250, maxWidth: 700, maxHeight: .infinity)
                            .background(SplitPositionKeeper())
                        PreviewPane(item: model.selectedItem)
                            .frame(minWidth: 260, maxWidth: .infinity, maxHeight: .infinity)
                    }
                }
            }
            .overlay(dropHighlight)
            .onDrop(of: [.fileURL], isTargeted: $dropTargeted, perform: handleDrop)
            Divider()
            controls
        }
        .frame(minWidth: 860, minHeight: 440)
        .background(WindowFrameKeeper())
        .background(TitleCreditsButton())
    }

    // MARK: - File list / drop zone

    private var emptyState: some View {
        VStack(spacing: 10) {
            Image(systemName: "photo.on.rectangle.angled")
                .font(.system(size: 44, weight: .light))
                .foregroundStyle(.secondary)
            Text("Drop JPEG, PNG, HEIC or PSD images here")
                .font(.title3)
            Text("or choose File › Open… (⌘O), or right-click images in Finder › Open With › NirPic")
                .font(.callout)
                .foregroundStyle(.secondary)
                .multilineTextAlignment(.center)
                .padding(.horizontal, 30)
            Button("Open…") { model.showOpenPanel() }
                .padding(.top, 4)
        }
    }

    /// 1 or 2 columns of equal square cells that always fill the list's width exactly; each
    /// image is fitted (aspect kept) and centred in its square, so mixed shapes line up.
    private var listPane: some View {
        VStack(spacing: 0) {
            HStack {
                Text("\(model.files.count) image\(model.files.count == 1 ? "" : "s")")
                    .font(.callout).foregroundStyle(.secondary)
                Spacer()
                Picker("Columns", selection: $model.listColumns) {
                    Image(systemName: "rectangle.grid.1x2").help("One column").tag(1)
                    Image(systemName: "square.grid.2x2").help("Two columns").tag(2)
                }
                .pickerStyle(.segmented)
                .labelsHidden()
                .fixedSize()
            }
            .padding(.horizontal, 10).padding(.vertical, 6)
            Divider()
            ScrollViewReader { proxy in
                ScrollView {
                    LazyVGrid(columns: Array(repeating: GridItem(.flexible(), spacing: 12, alignment: .top),
                                             count: model.listColumns == 2 ? 2 : 1),
                              spacing: 12) {
                        ForEach(model.files) { item in
                            ThumbnailCell(item: item, percent: model.percent,
                                          isSelected: model.selection.contains(item.id),
                                          canRotate: !model.isWorking && !item.isPreparing && !item.isUnconvertedPSD,
                                          onRotate: { model.rotateRight(item.id) },
                                          onCrop: { model.openCrop(item.id) })
                                .id(item.id)
                                .contentShape(Rectangle())
                                .onTapGesture {
                                    // Leave the percent field, so ⌘A / ⌘R act on the images.
                                    NSApp.keyWindow?.makeFirstResponder(nil)
                                    model.click(item.id, modifiers: NSApp.currentEvent?.modifierFlags ?? [])
                                }
                                .contextMenu {
                                    Button("Crop…") { model.openCrop(item.id) }
                                        .disabled(!model.canCrop(item))
                                    Button("Rotate Right") { model.rotateRight(item.id) }
                                        .disabled(model.isWorking || item.isPreparing || item.isUnconvertedPSD)
                                    Button("Save as JPEG") {
                                        if !model.selection.contains(item.id) { model.selectedID = item.id }
                                        model.saveSelectedAsJPEG()
                                    }
                                    .disabled(model.isWorking || item.isPreparing || item.isUnconvertedPSD
                                              || Resizer.isJPEG(item.url))
                                    Button("Remove from List") { model.remove(item.id) }
                                        .disabled(model.isWorking)
                                }
                        }
                    }
                    .padding(12)
                }
                .onChange(of: model.selectedID) { id in
                    if let id { withAnimation { proxy.scrollTo(id) } }
                }
            }
        }
    }

    @ViewBuilder private var dropHighlight: some View {
        if dropTargeted {
            RoundedRectangle(cornerRadius: 10)
                .stroke(Color.accentColor, lineWidth: 3)
                .background(Color.accentColor.opacity(0.08).clipShape(RoundedRectangle(cornerRadius: 10)))
                .padding(6)
                .allowsHitTesting(false)
        }
    }

    private func handleDrop(_ providers: [NSItemProvider]) -> Bool {
        var found = false
        for p in providers where p.canLoadObject(ofClass: URL.self) {
            found = true
            _ = p.loadObject(ofClass: URL.self) { url, _ in
                guard let url, url.isFileURL else { return }
                Task { @MainActor in AppModel.shared.add([url]) }
            }
        }
        return found
    }

    // MARK: - Controls

    /// Rename (user's rules, 2026-12-03/04), on its own row at the top of the window: works on
    /// every image in the list. Without Renumber the start all names share is replaced by the
    /// text; with Renumber each whole name becomes "<text> 1", "<text> 2"… in list order.
    private var renameRow: some View {
        HStack(spacing: 8) {
            Text("Rename to")
            TextField("New name", text: $model.renameText)
                .textFieldStyle(.roundedBorder)
                .frame(minWidth: 120, maxWidth: 240)
                .onSubmit { model.renameAll() }
            Toggle("Renumber", isOn: $model.renumber)
                .help("Number the images 1, 2, 3… after the new name, in list order, instead of keeping the rest of each name")
            Text(renameHint)
                .font(.callout).foregroundStyle(.secondary)
                .lineLimit(1).truncationMode(.tail)
            Spacer(minLength: 8)
            Button("Rename \(model.files.count) Image\(model.files.count == 1 ? "" : "s")") { model.renameAll() }
                .buttonStyle(PanelButtonStyle(prominent: true))
                .disabled(!model.canRename)
                .fixedSize()
                .help("⌘Z undoes the last rename")
        }
    }

    /// What Rename would do, or why it can't.
    private var renameHint: String {
        let prefix = model.commonNamePrefix
        if model.files.isEmpty { return "" }
        if model.renumber {
            let t = model.renameText.isEmpty ? "Name" : model.renameText
            return "→ “\(AppModel.joined(t, "1"))”, “\(AppModel.joined(t, "2"))”…"
        }
        if prefix.count < 2 { return "The names don't share a common start" }
        return "Replaces “\(prefix)”"
    }

    private var controls: some View {
        VStack(spacing: 0) {
            // Resize row (tinted): percent, JPEG quality, where to save, and the Resize button,
            // which is always shown (user's layout, 2026-12-04).
            HStack(spacing: 8) {
                Text("Resize to").fixedSize()
                TextField("Percent", value: $model.percent, formatter: Self.numberFormat)
                    .frame(width: 60)
                    .multilineTextAlignment(.trailing)
                    .textFieldStyle(.roundedBorder)
                Stepper("", value: $model.percent, in: AppModel.percentRange, step: 5)
                    .labelsHidden()
                Text("%").fixedSize()
                Divider().frame(height: 18).padding(.horizontal, 4)
                Text("JPEG quality").fixedSize()
                Slider(value: $model.quality, in: 30...100, step: 1)
                    .frame(width: 90)
                Text("\(Int(model.quality))").monospacedDigit().frame(width: 26, alignment: .trailing)
                Divider().frame(height: 18).padding(.horizontal, 4)
                Text("Save to").fixedSize()
                folderButton
                if model.outputFolder != nil {
                    Button { model.outputFolder = nil } label: { Image(systemName: "xmark") }
                        .buttonStyle(PanelButtonStyle(compact: true))
                        .help("Save each JPEG next to its original again")
                }
                Spacer(minLength: 10)
                Button(model.isWorking ? "Resizing…" : model.anyPreparing ? "Converting PSD…" : "Resize \(model.files.count) Image\(model.files.count == 1 ? "" : "s")") {
                    model.resizeAll()
                }
                .buttonStyle(PanelButtonStyle(prominent: true))
                .keyboardShortcut(.defaultAction)
                .disabled(model.files.isEmpty || model.isWorking || model.anyPreparing || !model.percentIsValid)
                .fixedSize()
            }
            .padding(.horizontal, 14).padding(.vertical, 10)
            .background(Panel.rowTint)
            Divider()

            // Other actions, with the latest message.
            HStack(spacing: 8) {
                if let msg = model.message {
                    Text(msg).font(.callout).foregroundStyle(.secondary)
                        .lineLimit(2).truncationMode(.middle)
                        .help(msg)
                }
                Spacer(minLength: 8)
                if model.files.contains(where: { if case .done = $0.status { return true }; return false }) {
                    Button("Show in Finder") { model.revealResults() }
                        .fixedSize()
                }
                Button("Clear") { model.clear() }
                    .disabled(model.files.isEmpty || model.isWorking)
                    .fixedSize()
                Button("Save \(model.nonJPEGCount) JPG") { model.saveAllAsJPEG() }
                    .disabled(!model.canSaveAllAsJPEG)
                    .help("Save every image that isn't a JPEG, and every cropped one, as a full-size JPEG beside its original")
                    .fixedSize()
                Button("Distribute") { model.distribute() }
                    .disabled(!model.canDistribute)
                    .help(model.canDistribute
                          ? "Move each drawing's AI, PNG and sm.jpg into its year folder (folders: Settings, ⌘,)"
                          : "Available once every image is a vector PSD that has been converted and resized")
                    .fixedSize()
            }
            .padding(.horizontal, 14).padding(.vertical, 10)
        }
    }

    /// "Save to" folder: shows the folder's name (or "Same as originals"), at most ~190 pt wide,
    /// cut in the middle when longer; the full path is in the tooltip. Click to choose another.
    private var folderButton: some View {
        Button { model.chooseOutputFolder() } label: {
            let name = model.outputFolder?.lastPathComponent ?? "Same as originals"
            // As wide as the name needs, but never more than 170 pt (then cut in the middle).
            let needed = (name as NSString).size(withAttributes: [.font: NSFont.systemFont(ofSize: NSFont.systemFontSize)]).width
            HStack(spacing: 5) {
                Image(systemName: "folder")
                Text(name).lineLimit(1).truncationMode(.middle)
                    .frame(width: min(ceil(needed) + 2, 170), alignment: .leading)
            }
        }
        .buttonStyle(PanelButtonStyle())
        .help((model.outputFolder?.path ?? "Each JPEG is saved next to its original") + "\nClick to choose a folder (⇧⌘O)")
    }
}

/// Colours of the two tinted rows (rename at the top, resize at the bottom).
enum Panel {
    static let rowTint = Color.accentColor.opacity(0.2)
}

/// Buttons in the tinted rows: always on a solid, outlined background so they stand out from the
/// row even when disabled (then only their text dims). Prominent = filled with the accent colour.
struct PanelButtonStyle: ButtonStyle {
    var prominent = false
    var compact = false
    @Environment(\.isEnabled) private var isEnabled
    @Environment(\.colorScheme) private var scheme

    func makeBody(configuration: Configuration) -> some View {
        let fill: Color = prominent
            ? Color.accentColor.opacity(isEnabled ? 1 : 0.35)
            : Color(nsColor: .controlBackgroundColor)
        let text: Color = prominent
            ? .white.opacity(isEnabled ? 1 : 0.85)
            : (isEnabled ? .primary : .secondary)
        return configuration.label
            .font(.body.weight(prominent ? .semibold : .regular))
            .foregroundStyle(text)
            .padding(.horizontal, compact ? 7 : 12).padding(.vertical, compact ? 4 : 5)
            .background(fill, in: RoundedRectangle(cornerRadius: 6))
            .overlay(RoundedRectangle(cornerRadius: 6)
                .strokeBorder(Color.primary.opacity(scheme == .dark ? 0.35 : 0.28), lineWidth: 1))
            .shadow(color: .black.opacity(isEnabled ? 0.12 : 0.05), radius: 1, y: 0.5)
            .opacity(configuration.isPressed ? 0.75 : 1)
            .contentShape(RoundedRectangle(cornerRadius: 6))
    }
}

// MARK: - Thumbnail cell

/// One image: a square area with the picture fitted inside (aspect ratio kept), the file name
/// under it (truncated in the middle when too long; the image always gets the space), and a
/// status badge in the corner once resizing starts. Hover shows the full name and the result.
struct ThumbnailCell: View {
    let item: FileItem
    let percent: Double
    let isSelected: Bool
    let canRotate: Bool
    let onRotate: () -> Void
    let onCrop: () -> Void
    @State private var image: NSImage?
    @State private var originalSize: (Int, Int)?
    @State private var failedToLoad = false

    var body: some View {
        VStack(spacing: 6) {
            ZStack {
                RoundedRectangle(cornerRadius: 8)
                    .fill(Color.primary.opacity(0.05))
                if let image {
                    Image(nsImage: image)
                        .resizable()
                        .interpolation(.high)
                        .scaledToFit()
                        .clipShape(RoundedRectangle(cornerRadius: 4))
                        .shadow(color: .black.opacity(0.18), radius: 2, y: 1)
                        // Fitted in a square, so it still fits after a quarter turn.
                        .rotationEffect(.degrees(Double(item.turns) * 90))
                        .padding(8)
                } else if failedToLoad {
                    Image(systemName: "photo").font(.largeTitle).foregroundStyle(.tertiary)
                } else {
                    ProgressView().controlSize(.small)
                }
            }
            .aspectRatio(1, contentMode: .fit)
            .overlay(alignment: .bottom) {
                if item.isPreparing { psdProgress.padding(8) }
            }
            .overlay {
                RoundedRectangle(cornerRadius: 8)
                    .strokeBorder(Color.accentColor, lineWidth: 3)
                    .opacity(isSelected ? 1 : 0)
            }
            .overlay(alignment: .topTrailing) { badge.padding(5) }
            .overlay(alignment: .bottomTrailing) {
                if !item.isPreparing { rotateButton }
            }
            // Crop (user's rule, 2026-12-14): on the selected image, the corner opposite rotate.
            .overlay(alignment: .topLeading) {
                if isSelected && canRotate { cropButton }
            }

            VStack(spacing: 1) {
                Text(item.url.lastPathComponent)
                    .lineLimit(1)
                    .truncationMode(.middle)
                Text(sizeLabel)
                    .lineLimit(1)
                    .foregroundStyle(.secondary)
                    .monospacedDigit()
            }
            .font(.caption)
            .frame(maxWidth: .infinity)
        }
        .help(helpText)
        .task(id: "\(item.url.path)#\(item.revision)#\(String(describing: item.crop))") { await load() }
    }

    /// Resolution after resizing at the current percentage ("1000 × 600"); follows the field live.
    private var sizeLabel: String {
        guard !item.isPreparing, !item.isUnconvertedPSD,
              let full = originalSize, AppModel.percentRange.contains(percent) else { return "–" }
        let s = item.crop.map { (Int($0.width), Int($0.height)) } ?? full
        let (sw, sh) = item.quarterTurns % 2 == 1 ? (s.1, s.0) : (s.0, s.1)
        let (w, h) = Resizer.scaledSize(width: sw, height: sh, percent: percent)
        return "\(w) × \(h)"
    }

    private var cropButton: some View {
        Button(action: onCrop) {
            Image(systemName: "crop")
                .font(.system(size: 13, weight: .semibold))
                .frame(width: 26, height: 26)
                .background(.regularMaterial, in: Circle())
                .shadow(color: .black.opacity(0.2), radius: 1.5, y: 0.5)
                .overlay(alignment: .bottomTrailing) {
                    if item.crop != nil {                       // already cropped
                        Circle().fill(Color.accentColor).frame(width: 8, height: 8).offset(x: 1, y: 1)
                    }
                }
        }
        .buttonStyle(.plain)
        .help(item.crop == nil ? "Crop… (⌘K)" : "Change the crop… (⌘K)")
        .padding(5)
    }

    private var rotateButton: some View {
        Button(action: onRotate) {
            Image(systemName: "rotate.right")
                .font(.system(size: 13, weight: .semibold))
                .frame(width: 26, height: 26)
                .background(.regularMaterial, in: Circle())
                .shadow(color: .black.opacity(0.2), radius: 1.5, y: 0.5)
        }
        .buttonStyle(.plain)
        .disabled(!canRotate)
        .help("Rotate Right (⌘R)")
        .padding(5)
    }

    /// Small panel over the image while a PSD is converted: stage name and a progress bar.
    private var psdProgress: some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(item.stage.isEmpty ? "Starting…" : "\(item.stage)…")
                .font(.caption2.weight(.medium))
                .lineLimit(1)
            ProgressView(value: min(max(item.progress, 0), 1))
                .progressViewStyle(.linear)
                .controlSize(.small)
        }
        .padding(.horizontal, 8).padding(.vertical, 6)
        .frame(maxWidth: .infinity)
        .background(.regularMaterial, in: RoundedRectangle(cornerRadius: 6))
        .shadow(color: .black.opacity(0.15), radius: 2, y: 1)
    }

    @ViewBuilder private var badge: some View {
        switch item.status {
        case .pending, .preparing: EmptyView()
        case .working:
            ProgressView().controlSize(.small)
                .padding(3).background(.regularMaterial, in: Circle())
        case .done:
            Image(systemName: "checkmark.circle.fill")
                .font(.title3).symbolRenderingMode(.palette).foregroundStyle(.white, .green)
        case .failed:
            Image(systemName: "exclamationmark.triangle.fill")
                .font(.title3).symbolRenderingMode(.palette).foregroundStyle(.black, .orange)
        }
    }

    private var helpText: String {
        switch item.status {
        case .preparing:         return "\(item.url.lastPathComponent)\n\(item.stage.isEmpty ? "Converting" : item.stage)…"
        case .pending, .working:
            return item.url.lastPathComponent
                + (item.sourceURL != item.url ? "\nMade from \(item.sourceURL.lastPathComponent)" : "")
        case .done(let out, let rotated):
            return "\(item.url.lastPathComponent)\n→ \(out.lastPathComponent)"
                + (rotated ? "\nOriginal saved rotated" : "")
        case .failed(let msg):   return "\(item.url.lastPathComponent)\n\(msg)"
        }
    }

    private func load() async {
        let url = item.url, crop = item.crop
        let (cg, size) = await Task.detached(priority: .utility) { () -> (CGImage?, (Int, Int)?) in
            let size = Resizer.uprightSize(of: url)
            return (Self.cropped(Self.makeThumbnail(url, maxPixels: 700), crop, fullWidth: size?.0), size)
        }.value
        originalSize = size
        if let cg {
            image = NSImage(cgImage: cg, size: NSSize(width: cg.width, height: cg.height))
        } else {
            failedToLoad = true
        }
    }

    /// The part of a (downscaled, upright) preview that a crop in full-size pixels keeps.
    nonisolated static func cropped(_ image: CGImage?, _ crop: CGRect?, fullWidth: Int?) -> CGImage? {
        guard let image, let crop, let fw = fullWidth, fw > 0 else { return image }
        let k = CGFloat(image.width) / CGFloat(fw)
        let r = CGRect(x: crop.minX * k, y: crop.minY * k, width: crop.width * k, height: crop.height * k).integral
        return image.cropping(to: r) ?? image
    }

    /// Small, upright (orientation applied) preview; the original file is only read.
    nonisolated static func makeThumbnail(_ url: URL, maxPixels: Int) -> CGImage? {
        guard let src = CGImageSourceCreateWithURL(url as CFURL, nil) else { return nil }
        let opts: [CFString: Any] = [
            kCGImageSourceCreateThumbnailFromImageAlways: true,
            kCGImageSourceCreateThumbnailWithTransform: true,
            kCGImageSourceThumbnailMaxPixelSize: maxPixels,
        ]
        return CGImageSourceCreateThumbnailAtIndex(src, 0, opts as CFDictionary)
    }
}

// MARK: - Large preview

/// The selected image, as large as the right-hand side allows (aspect kept), with the rotation
/// the user has asked for; its name and full pixel size under it.
struct PreviewPane: View {
    let item: FileItem?
    @State private var base: CGImage?
    @State private var shown: NSImage?
    @State private var loadedKey = ""
    @State private var failed = false

    var body: some View {
        VStack(spacing: 8) {
            ZStack {
                if let shown {
                    Image(nsImage: shown)
                        .resizable()
                        .interpolation(.high)
                        .scaledToFit()
                        .shadow(color: .black.opacity(0.2), radius: 3, y: 1)
                } else if failed {
                    Image(systemName: "photo").font(.system(size: 48)).foregroundStyle(.tertiary)
                } else if item != nil {
                    ProgressView()
                }
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .overlay(alignment: .bottom) {
                if let item, item.isPreparing {
                    Text(item.stage.isEmpty ? "Converting…" : "\(item.stage)…")
                        .font(.callout)
                        .padding(.horizontal, 10).padding(.vertical, 5)
                        .background(.regularMaterial, in: Capsule())
                        .padding(10)
                }
            }
            if let item {
                VStack(spacing: 2) {
                    Text(item.url.lastPathComponent).lineLimit(1).truncationMode(.middle)
                    if let shownSize { Text(shownSize).foregroundStyle(.secondary).monospacedDigit() }
                }
                .font(.callout)
            }
        }
        .padding(16)
        .background(Color.primary.opacity(0.03))
        .task(id: imageKey) { await loadBase() }
        .task(id: "\(imageKey)|\(item?.quarterTurns ?? 0)") { await applyTurns() }
    }

    @State private var fullSize: (Int, Int)?
    private var imageKey: String { item.map { "\($0.url.path)#\($0.revision)#\(String(describing: $0.crop))" } ?? "" }
    private var shownSize: String? {
        guard let full = fullSize, let item else { return nil }
        let s = item.crop.map { (Int($0.width), Int($0.height)) } ?? full
        let (w, h) = item.quarterTurns % 2 == 1 ? (s.1, s.0) : (s.0, s.1)
        return "\(w) × \(h) px"
    }

    private func loadBase() async {
        guard let url = item?.url else { base = nil; shown = nil; return }
        let key = imageKey, crop = item?.crop
        failed = false
        let (cg, size) = await Task.detached(priority: .userInitiated) { () -> (CGImage?, (Int, Int)?) in
            let size = Resizer.uprightSize(of: url)
            return (ThumbnailCell.cropped(ThumbnailCell.makeThumbnail(url, maxPixels: 2400), crop, fullWidth: size?.0), size)
        }.value
        guard key == imageKey else { return }
        base = cg; fullSize = size; loadedKey = key
        failed = cg == nil
        await applyTurns()
    }

    private func applyTurns() async {
        guard let base, loadedKey == imageKey else { shown = nil; return }
        let turns = item?.quarterTurns ?? 0
        let cg: CGImage? = turns == 0 ? base : await Task.detached { Resizer.rotated(base, quarterTurns: turns) }.value
        if let cg { shown = NSImage(cgImage: cg, size: NSSize(width: cg.width, height: cg.height)) }
    }
}

// MARK: - Divider position memory

/// Remembers where the user left the divider between the list and the large image (user's
/// request, 2026-12-01): finds the NSSplitView behind SwiftUI's HSplitView, puts the divider back
/// at the saved list width, and saves the width whenever it changes (defaults key "listWidth").
struct SplitPositionKeeper: NSViewRepresentable {
    static let key = "listWidth"

    func makeNSView(context: Context) -> NSView { KeeperView() }
    func updateNSView(_ nsView: NSView, context: Context) {}

    private final class KeeperView: NSView {
        private weak var split: NSSplitView?
        private var observer: NSObjectProtocol?
        private var restoring = false

        override func viewDidMoveToWindow() {
            super.viewDidMoveToWindow()
            guard window != nil, split == nil else { return }
            // After SwiftUI and the window frame have settled.
            DispatchQueue.main.async { [weak self] in self?.attach() }
        }

        private func attach() {
            var v: NSView? = superview
            while let cur = v, !(cur is NSSplitView) { v = cur.superview }
            guard let split = v as? NSSplitView, split.subviews.count >= 2 else { return }
            self.split = split
            let saved = Snapshot.defaults.double(forKey: SplitPositionKeeper.key)
            if saved > 0 {
                restoring = true
                split.setPosition(min(saved, split.bounds.width - 260), ofDividerAt: 0)
                restoring = false
            }
            observer = NotificationCenter.default.addObserver(
                forName: NSSplitView.didResizeSubviewsNotification, object: split, queue: .main
            ) { [weak self] _ in
                guard let self, !self.restoring, let split = self.split,
                      let first = split.subviews.first, split.window?.inLiveResize == false else { return }
                Snapshot.defaults.set(Double(first.frame.width), forKey: SplitPositionKeeper.key)
            }
        }

        deinit { if let observer { NotificationCenter.default.removeObserver(observer) } }
    }
}

// MARK: - Window position & size memory

/// Makes the main window reopen where it was, at the size it was (user's request). Uses AppKit's
/// frame autosave: the frame is saved in the app's preferences on every move/resize under
/// "NSWindow Frame NirPicMainWindow" and restored when the window first appears.
/// macOS keeps the restored frame on a connected screen if that display is gone.
struct WindowFrameKeeper: NSViewRepresentable {
    static let name = "NirPicMainWindow"

    func makeNSView(context: Context) -> NSView { FrameView() }
    func updateNSView(_ nsView: NSView, context: Context) {}

    private final class FrameView: NSView {
        private var configured = false
        override func viewDidMoveToWindow() {
            super.viewDidMoveToWindow()
            guard let window, !configured else { return }
            configured = true
            // Snapshot mode: normal size, and the user's saved window position is left alone.
            guard !Snapshot.isActive else { return }
            // After SwiftUI has applied its default size, so ours wins.
            DispatchQueue.main.async {
                window.setFrameUsingName(WindowFrameKeeper.name)
                window.setFrameAutosaveName(WindowFrameKeeper.name)
                // Don't start with the cursor in the percent field: ⌘A should select the images.
                window.makeFirstResponder(nil)
            }
        }
    }
}

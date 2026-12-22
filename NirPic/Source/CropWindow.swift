// Crop window (user's spec, 2026-12-14). Opened by the crop button on a selected thumbnail
// (top-left, opposite the rotate button), Image › Crop… (⌘K) or the right-click menu.
//
// - Shows the picture as it is on screen (with the pending rotation). The window is at most the
//   screen minus 200 points on each axis and has about the picture's aspect ratio. Bigger pictures
//   are shown downscaled to fit; smaller ones at their own size (1 image pixel = 1 point, like
//   Preview's Actual Size), never enlarged.
// - A crop frame: every side and corner can be dragged, the inside moves the frame. Holding
//   Shift while dragging keeps the picture's original aspect ratio.
// - Return confirms (the crop is kept with the image and every later save uses it), Esc
//   cancels, Reset selects the whole picture again (= no crop).
// The crop is handed back in upright pixels of the file (before the pending rotation), so it
// stays right when the picture is rotated later.

import AppKit
import SwiftUI
import ImageIO

@MainActor
enum CropWindow {
    private static var window: NSWindow?
    private static var closeObserver: NSObjectProtocol?

    static func open(_ item: FileItem, done: @escaping (CGRect?) -> Void) {
        if let open = window { open.makeKeyAndOrderFront(nil); return }   // one crop window at a time
        guard let upright = Resizer.uprightSize(of: item.url) else { return }
        let turns = item.quarterTurns
        let uprightSize = CGSize(width: upright.0, height: upright.1)
        // The picture as shown: rotated by the pending turns.
        let shown = turns % 2 == 1 ? CGSize(width: uprightSize.height, height: uprightSize.width) : uprightSize
        let startRect = item.crop.map { Resizer.rotateRect($0, in: uprightSize, quarterTurns: turns) }
            ?? CGRect(origin: .zero, size: shown)

        // Display size: 1 image pixel = 1 point at most; fit within screen − 200 pt per axis.
        let screen = NSApp.keyWindow?.screen ?? NSScreen.main ?? NSScreen.screens[0]
        let scale = screen.backingScaleFactor
        let barHeight: CGFloat = 44, titleBar: CGFloat = 28
        let margin: CGFloat = 10                              // always at least 10 pt around the picture
        let maxW = screen.visibleFrame.width - 200 - 2 * margin
        let maxH = screen.visibleFrame.height - 200 - barHeight - titleBar - 2 * margin
        let natural = shown
        let fit = min(1, maxW / natural.width, maxH / natural.height)
        let display = CGSize(width: floor(natural.width * fit), height: floor(natural.height * fit))

        // A sharp enough copy of the picture for that size.
        let pixelsNeeded = Int(max(display.width, display.height) * scale)
        guard var cg = ThumbnailCell.makeThumbnail(item.url, maxPixels: max(64, pixelsNeeded)) else { return }
        if turns != 0, let r = Resizer.rotated(cg, quarterTurns: turns) { cg = r }

        // Window at least 400 × 400 pt (user's rule, 2026-12-14). A small picture then gets wide
        // margins on one axis; the other axis gets some margin too (up to 40 pt), so it doesn't
        // look squeezed against the window's edges.
        let minSide: CGFloat = 400
        var sideMargin = max(margin, (minSide - display.width) / 2)
        var topMargin = max(margin, (minSide - barHeight - display.height) / 2)
        if sideMargin > topMargin { topMargin = max(topMargin, min(sideMargin, 40)) }
        else if topMargin > sideMargin { sideMargin = max(sideMargin, min(topMargin, 40)) }
        let area = CGSize(width: display.width + 2 * sideMargin, height: display.height + 2 * topMargin)
        let contentSize = CGSize(width: area.width, height: area.height + barHeight)
        let w = NSWindow(contentRect: NSRect(origin: .zero, size: contentSize),
                         styleMask: [.titled, .closable], backing: .buffered, defer: false)
        w.title = "Crop \(item.url.lastPathComponent)"
        w.isReleasedWhenClosed = false
        let view = CropView(image: NSImage(cgImage: cg, size: display), cgImage: cg, pixelSize: shown,
                            displaySize: display, area: area, rect: startRect) { result in
            if let result {
                // Back to the file's upright pixels.
                let full = CGRect(origin: .zero, size: shown)
                let r = result.integral.intersection(full)
                done(r == full ? nil : Resizer.rotateRect(r, in: shown, quarterTurns: (4 - turns) % 4))
            }
            close()
        }
        w.contentView = NSHostingView(rootView: view)
        w.center()
        window = w
        closeObserver = NotificationCenter.default.addObserver(forName: NSWindow.willCloseNotification, object: w, queue: .main) { _ in
            MainActor.assumeIsolated {
                window = nil
                if let o = closeObserver { NotificationCenter.default.removeObserver(o); closeObserver = nil }
            }
        }
        w.makeKeyAndOrderFront(nil)
    }

    private static func close() {
        window?.close()
        // Give the keyboard back to the main window, so ⌘S, ⌘R… work right away.
        NSApp.windows.first { $0.frameAutosaveName == WindowFrameKeeper.name || $0.title == "NirPic" }?
            .makeKeyAndOrderFront(nil)
        window = nil
    }
}

/// The picture with a draggable crop frame. All rects are in picture pixels (origin top-left).
struct CropView: View {
    let image: NSImage
    let cgImage: CGImage           // the same picture, for Auto (FrameFinder)
    let pixelSize: CGSize          // the picture as shown, in pixels
    let displaySize: CGSize        // on screen, in points
    let area: CGSize               // the picture plus its margins
    private var inset: CGPoint { CGPoint(x: (area.width - displaySize.width) / 2, y: (area.height - displaySize.height) / 2) }
    @State var rect: CGRect
    let finish: (CGRect?) -> Void

    init(image: NSImage, cgImage: CGImage, pixelSize: CGSize, displaySize: CGSize, area: CGSize, rect: CGRect,
         finish: @escaping (CGRect?) -> Void) {
        self.image = image; self.cgImage = cgImage; self.pixelSize = pixelSize; self.displaySize = displaySize; self.area = area
        _rect = State(initialValue: rect); self.finish = finish
    }

    private typealias Handle = CropGeometry.Handle
    @State private var handle: Handle? = nil
    @State private var startRect = CGRect.zero
    @State private var autoMessage: String? = nil

    private var k: CGFloat { displaySize.width / pixelSize.width }      // pixels → points
    private var ratio: CGFloat { pixelSize.width / pixelSize.height }
    private let minSide: CGFloat = 8                                      // pixels

    var body: some View {
        VStack(spacing: 0) {
            ZStack(alignment: .topLeading) {
                Image(nsImage: image).resizable().interpolation(.high)
                    .frame(width: displaySize.width, height: displaySize.height)
                    .overlay(Rectangle().strokeBorder(Color.black, lineWidth: 1))   // thin black outline
                overlay
            }
            .frame(width: displaySize.width, height: displaySize.height)
            // The margins take part in dragging too, so handles at the picture's edge are easy to grab.
            .frame(width: area.width, height: area.height)
            .contentShape(Rectangle())
            .gesture(drag)
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(Color(nsColor: .windowBackgroundColor))
            bar
        }
    }

    private var shownRect: CGRect {
        CGRect(x: rect.minX * k, y: rect.minY * k, width: rect.width * k, height: rect.height * k)
    }

    private var overlay: some View {
        let r = shownRect
        return ZStack(alignment: .topLeading) {
            // Darken what will be cut away.
            Path { p in
                p.addRect(CGRect(origin: .zero, size: displaySize))
                p.addRect(r)
            }
            .fill(Color.black.opacity(0.55), style: FillStyle(eoFill: true))
            // Thirds, frame and handles.
            Path { p in
                for t in [1.0 / 3, 2.0 / 3] {
                    p.move(to: CGPoint(x: r.minX + r.width * t, y: r.minY)); p.addLine(to: CGPoint(x: r.minX + r.width * t, y: r.maxY))
                    p.move(to: CGPoint(x: r.minX, y: r.minY + r.height * t)); p.addLine(to: CGPoint(x: r.maxX, y: r.minY + r.height * t))
                }
            }
            .stroke(Color.white.opacity(0.35), lineWidth: 0.5)
            Rectangle().path(in: r).stroke(Color.white, lineWidth: 1.5)
            ForEach(Array(handlePoints(r).enumerated()), id: \.offset) { _, pt in
                Rectangle().fill(Color.white)
                    .frame(width: 9, height: 9)
                    .overlay(Rectangle().stroke(Color.black.opacity(0.5), lineWidth: 0.5))
                    .position(pt)
            }
        }
        .allowsHitTesting(false)
    }

    private func handlePoints(_ r: CGRect) -> [CGPoint] {
        [CGPoint(x: r.minX, y: r.minY), CGPoint(x: r.midX, y: r.minY), CGPoint(x: r.maxX, y: r.minY),
         CGPoint(x: r.minX, y: r.midY), CGPoint(x: r.maxX, y: r.midY),
         CGPoint(x: r.minX, y: r.maxY), CGPoint(x: r.midX, y: r.maxY), CGPoint(x: r.maxX, y: r.maxY)]
    }

    private var bar: some View {
        HStack(spacing: 10) {
            Text("\(Int(rect.width.rounded())) × \(Int(rect.height.rounded())) px")
                .monospacedDigit().foregroundStyle(.secondary).lineLimit(1).fixedSize()
            ViewThatFits(in: .horizontal) {                // the hint only when there is room
                Text(autoMessage ?? "Drag the sides or corners · ⇧ keeps the aspect ratio")
                    .font(.callout).foregroundStyle(.secondary).lineLimit(1)
                Color.clear.frame(width: 0, height: 0)
            }
            Spacer(minLength: 4)
            Button("Auto") { autoCrop() }
                .fixedSize()
                .help("Fit the frame to the rectangle (a window, a picture in the picture…) closest to it from the inside. Press again to go further in.")
            Button("Reset") { rect = CGRect(origin: .zero, size: pixelSize) }.fixedSize()
            Button("Cancel") { finish(nil) }.keyboardShortcut(.cancelAction).fixedSize()
            Button("Crop") { finish(rect) }.keyboardShortcut(.defaultAction).fixedSize()
        }
        .padding(.horizontal, 12)
        .frame(height: 44)
    }

    // MARK: Auto (user's spec, 2026-12-14)

    /// Fits the frame to the nearest rectangle inside it (FrameFinder works on the window's copy
    /// of the picture; rects are converted between its pixels and the picture's).
    private func autoCrop() {
        let f = CGFloat(cgImage.width) / pixelSize.width
        let inCopy = CGRect(x: rect.minX * f, y: rect.minY * f, width: rect.width * f, height: rect.height * f)
        if let found = FrameFinder.find(in: cgImage, inside: inCopy) {
            let r = CGRect(x: found.minX / f, y: found.minY / f, width: found.width / f, height: found.height / f)
                .integral.intersection(CGRect(origin: .zero, size: pixelSize))
            rect = r
            autoMessage = nil
        } else {
            NSSound.beep()
            autoMessage = "No frame found inside the crop"
        }
    }

    // MARK: Dragging

    private var drag: some Gesture {
        DragGesture(minimumDistance: 0, coordinateSpace: .local)
            .onChanged { g in
                if handle == nil {
                    // Gesture points are in the area (picture + margins); hit-test in picture points.
                    handle = hit(CGPoint(x: g.startLocation.x - inset.x, y: g.startLocation.y - inset.y))
                    startRect = rect
                }
                guard let h = handle else { return }
                let d = CGSize(width: g.translation.width / k, height: g.translation.height / k)
                let shift = NSEvent.modifierFlags.contains(.shift)
                rect = resized(startRect, h, d, keepRatio: shift)
            }
            .onEnded { _ in handle = nil }
    }

    /// Which part of the frame a press at `p` (points) grabs; outside the frame = nothing.
    private func hit(_ p: CGPoint) -> Handle? {
        let r = shownRect, tol: CGFloat = 10
        let nearL = abs(p.x - r.minX) <= tol, nearR = abs(p.x - r.maxX) <= tol
        let nearT = abs(p.y - r.minY) <= tol, nearB = abs(p.y - r.maxY) <= tol
        let inX = p.x >= r.minX - tol && p.x <= r.maxX + tol, inY = p.y >= r.minY - tol && p.y <= r.maxY + tol
        switch (nearL, nearR, nearT, nearB) {
        case (true, _, true, _): return .nw
        case (_, true, true, _): return .ne
        case (true, _, _, true): return .sw
        case (_, true, _, true): return .se
        default: break
        }
        if nearT && inX { return .n }
        if nearB && inX { return .s }
        if nearL && inY { return .w }
        if nearR && inY { return .e }
        return r.contains(p) ? .move : nil
    }

    private func resized(_ r0: CGRect, _ h: Handle, _ d: CGSize, keepRatio: Bool) -> CGRect {
        CropGeometry.resized(r0, h, d, keepRatio: keepRatio, in: pixelSize, minSide: minSide)
    }
}

/// The frame maths (pure, so it can be tested on its own). Rects in picture pixels, origin
/// top-left; `d` = how far the mouse moved, in pixels.
enum CropGeometry {
    enum Handle { case move, n, s, e, w, ne, nw, se, sw }

    static func resized(_ r0: CGRect, _ h: Handle, _ d: CGSize, keepRatio: Bool, in pixelSize: CGSize, minSide: CGFloat) -> CGRect {
        let W = pixelSize.width, H = pixelSize.height, ratio = pixelSize.width / pixelSize.height
        if h == .move {
            let x = min(max(0, r0.minX + d.width), W - r0.width)
            let y = min(max(0, r0.minY + d.height), H - r0.height)
            return CGRect(x: x, y: y, width: r0.width, height: r0.height)
        }
        var l = r0.minX, t = r0.minY, rr = r0.maxX, b = r0.maxY
        switch h {
        case .w, .nw, .sw: l = min(max(0, l + d.width), rr - minSide)
        case .e, .ne, .se: rr = max(min(W, rr + d.width), l + minSide)
        default: break
        }
        switch h {
        case .n, .nw, .ne: t = min(max(0, t + d.height), b - minSide)
        case .s, .sw, .se: b = max(min(H, b + d.height), t + minSide)
        default: break
        }
        guard keepRatio else { return CGRect(x: l, y: t, width: rr - l, height: b - t) }

        // Shift: keep the picture's own aspect ratio.
        var w = rr - l, hh = b - t
        switch h {
        case .e, .w:                                   // width leads, height follows, centred
            hh = w / ratio
            if hh > H { hh = H; w = hh * ratio }
            var y = r0.midY - hh / 2
            y = min(max(0, y), H - hh)
            let x = h == .e ? l : rr - w
            return fitted(CGRect(x: x, y: y, width: w, height: hh), in: pixelSize)
        case .n, .s:                                   // height leads, width follows, centred
            w = hh * ratio
            if w > W { w = W; hh = w / ratio }
            var x = r0.midX - w / 2
            x = min(max(0, x), W - w)
            let y = h == .s ? t : b - hh
            return fitted(CGRect(x: x, y: y, width: w, height: hh), in: pixelSize)
        default:                                       // corners: the bigger change leads
            if w / hh > ratio { hh = w / ratio } else { w = hh * ratio }
            let ax = (h == .nw || h == .sw) ? rr : l   // the opposite corner stays put
            let ay = (h == .nw || h == .ne) ? b : t
            // Shrink to stay inside the picture.
            let maxW = (h == .nw || h == .sw) ? ax : W - ax
            let maxH = (h == .nw || h == .ne) ? ay : H - ay
            let f = min(1, maxW / w, maxH / hh)
            w *= f; hh *= f
            let x = (h == .nw || h == .sw) ? ax - w : ax
            let y = (h == .nw || h == .ne) ? ay - hh : ay
            return CGRect(x: x, y: y, width: max(w, minSide), height: max(hh, minSide))
        }
    }

    /// Keeps an edge-dragged, ratio-locked rect inside the picture (shrinking it if needed).
    private static func fitted(_ r: CGRect, in pixelSize: CGSize) -> CGRect {
        let W = pixelSize.width, H = pixelSize.height
        var r = r
        if r.minX < 0 || r.maxX > W {
            let w = min(r.width, W - max(0, r.minX), r.maxX)
            let f = w / r.width
            r = CGRect(x: max(0, r.minX), y: r.midY - r.height * f / 2, width: w, height: r.height * f)
        }
        if r.minY < 0 || r.maxY > H {
            r.origin.y = min(max(0, r.minY), H - r.height)
        }
        return r
    }
}

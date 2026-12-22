// Snapshot mode (user's rule, 2026-12-06): a picture of the main window for the GitHub README and
// release notes, made on every publish by Tools/publish_release.sh:
//
//     NIRPIC_SNAPSHOT=/path/out.png "NirPic.app/Contents/MacOS/NirPic"
//
// The app then shows demo content only: factory settings (a separate, emptied defaults domain, so
// the user's own settings and window position are neither used nor changed) and a few pictures
// it draws itself into a temporary folder. The window gets its normal size, is rendered to the
// PNG (window contents incl. title bar, drawn by AppKit itself: no screen-recording permission,
// nothing else on screen can appear), and the app quits. The window stays invisible meanwhile.

import AppKit
import ImageIO
import UniformTypeIdentifiers

enum Snapshot {
    /// Where to write the picture; nil = normal run.
    /// A relative path goes into the build folder (never the current folder); a path inside
    /// Google Drive is refused (user's rule, 2026-12-07: nothing temporary goes into Drive).
    static let outputURL: URL? = ProcessInfo.processInfo.environment["NIRPIC_SNAPSHOT"].flatMap { p -> URL? in
        guard !p.isEmpty else { return nil }
        let url = p.hasPrefix("/") ? URL(fileURLWithPath: p)
            : FileManager.default.homeDirectoryForCurrentUser
                .appendingPathComponent("Library/Caches/NY Builds/NirPic").appendingPathComponent(p)
        if url.path.contains("/Library/CloudStorage/") || url.path.contains("/Google Drive/") {
            FileHandle.standardError.write("error: refusing to write the snapshot into Google Drive: \(url.path)\n".data(using: .utf8)!)
            exit(1)
        }
        return url
    }
    static var isActive: Bool { outputURL != nil }

    /// The window's normal size in the picture (points).
    static let windowSize = NSSize(width: 960, height: 640)

    /// The demo pictures' names: the only file names the picture may show.
    static let demoNames = ["Beach Day.jpg", "Mountain Lake.jpg", "City Lights.png", "Sunflower.png"]

    /// Settings store: the user's defaults normally; an emptied private domain in snapshot mode.
    static let defaults: UserDefaults = {
        guard isActive else { return .standard }
        let name = "com.ny.nirpic.snapshot"
        let d = UserDefaults(suiteName: name)!
        d.removePersistentDomain(forName: name)
        // Demo view settings: two columns, list narrow enough that all demo pictures show.
        d.set(2, forKey: "listColumns")
        d.set(330.0, forKey: "listWidth")
        return d
    }()

    /// Window frames AppKit/SwiftUI keep in the user's own defaults: put back as they were.
    private static let frameKeys = ["NSWindow Frame main", "NSWindow Frame \(WindowFrameKeeper.name)"]
    private static var savedFrames: [String: Any] = [:]

    @MainActor static func run() {
        NSApp.setActivationPolicy(.accessory)                 // no Dock icon, no menu bar takeover
        for k in frameKeys { savedFrames[k] = UserDefaults.standard.object(forKey: k) }
        let folder = FileManager.default.temporaryDirectory
            .appendingPathComponent("NirPic Demo \(UUID().uuidString.prefix(8))", isDirectory: true)
        try? FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        let urls = demoNames.enumerated().compactMap { i, name in drawDemo(i, to: folder.appendingPathComponent(name)) }
        AppModel.shared.add(urls)

        // Let the window appear, then size it and wait for thumbnails and the preview.
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.8) {
            guard let window = NSApp.windows.first(where: { $0.frameAutosaveName == WindowFrameKeeper.name })
                    ?? NSApp.windows.first(where: { $0.isVisible }) else { finish(nil, folder); return }
            window.setFrameAutosaveName("")                    // don't save this window's frame
            window.alphaValue = 0                              // never visible on screen
            window.setContentSize(windowSize)
            window.makeFirstResponder(nil)
            DispatchQueue.main.asyncAfter(deadline: .now() + 2.5) {
                finish(capture(window), folder)
            }
        }
        // Safety net: never hang a build.
        DispatchQueue.main.asyncAfter(deadline: .now() + 20) { exit(2) }
    }

    @MainActor private static func capture(_ window: NSWindow) -> NSBitmapImageRep? {
        window.displayIfNeeded()
        guard let view = window.contentView?.superview ?? window.contentView,
              let rep = view.bitmapImageRepForCachingDisplay(in: view.bounds) else { return nil }
        // Always 2× (Retina) pixels, whatever display the Mac has.
        rep.size = view.bounds.size
        view.cacheDisplay(in: view.bounds, to: rep)
        if rep.pixelsWide != Int(view.bounds.width * 2),
           let fixed = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: Int(view.bounds.width * 2),
                                        pixelsHigh: Int(view.bounds.height * 2), bitsPerSample: 8,
                                        samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
                                        colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0) {
            fixed.size = view.bounds.size
            NSGraphicsContext.saveGraphicsState()
            NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: fixed)
            rep.draw(in: NSRect(origin: .zero, size: view.bounds.size))
            NSGraphicsContext.restoreGraphicsState()
            return fixed
        }
        return rep
    }

    @MainActor private static func finish(_ rep: NSBitmapImageRep?, _ folder: URL) {
        var ok = false
        if let rep, let out = outputURL, let png = rep.representation(using: .png, properties: [:]) {
            ok = (try? png.write(to: out)) != nil
        }
        try? FileManager.default.removeItem(at: folder)
        for k in frameKeys {
            if let v = savedFrames[k] { UserDefaults.standard.set(v, forKey: k) }
            else { UserDefaults.standard.removeObject(forKey: k) }
        }
        UserDefaults.standard.synchronize()
        defaults.removePersistentDomain(forName: "com.ny.nirpic.snapshot")
        exit(ok ? 0 : 1)
    }

    /// A simple generated picture: sky gradient, sun or moon, hills or buildings.
    private static func drawDemo(_ i: Int, to url: URL) -> URL? {
        let sizes = [(1600, 1067), (1067, 1600), (1600, 900), (1200, 1200)]
        let (w, h) = sizes[i % sizes.count]
        let space = CGColorSpace(name: CGColorSpace.sRGB)!
        guard let ctx = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: 0,
                                  space: space, bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return nil }
        func c(_ r: CGFloat, _ g: CGFloat, _ b: CGFloat) -> CGColor { CGColor(srgbRed: r, green: g, blue: b, alpha: 1) }
        let skies: [(CGColor, CGColor)] = [(c(0.25, 0.6, 0.95), c(0.95, 0.85, 0.6)), (c(0.35, 0.55, 0.85), c(0.8, 0.9, 1)),
                                           (c(0.05, 0.05, 0.2), c(0.35, 0.15, 0.45)), (c(0.55, 0.8, 1), c(0.9, 0.97, 1))]
        let (top, bottom) = skies[i % skies.count]
        let grad = CGGradient(colorsSpace: space, colors: [bottom, top] as CFArray, locations: [0, 1])!
        ctx.drawLinearGradient(grad, start: .zero, end: CGPoint(x: 0, y: h), options: [])
        let W = CGFloat(w), H = CGFloat(h)
        switch i % 4 {
        case 0:                                                // beach: sun, sea, sand
            ctx.setFillColor(c(1, 0.85, 0.3)); ctx.fillEllipse(in: CGRect(x: W * 0.68, y: H * 0.62, width: W * 0.14, height: W * 0.14))
            ctx.setFillColor(c(0.1, 0.45, 0.7)); ctx.fill(CGRect(x: 0, y: H * 0.25, width: W, height: H * 0.2))
            ctx.setFillColor(c(0.93, 0.82, 0.6)); ctx.fill(CGRect(x: 0, y: 0, width: W, height: H * 0.25))
        case 1:                                                // mountains and a lake
            ctx.setFillColor(c(0.3, 0.38, 0.5))
            for (x, peak) in [(0.0, 0.62), (0.35, 0.75), (0.7, 0.58)] as [(CGFloat, CGFloat)] {
                ctx.move(to: CGPoint(x: W * (x - 0.2), y: H * 0.35)); ctx.addLine(to: CGPoint(x: W * (x + 0.25), y: H * peak))
                ctx.addLine(to: CGPoint(x: W * (x + 0.7), y: H * 0.35)); ctx.fillPath()
            }
            ctx.setFillColor(c(0.2, 0.5, 0.75)); ctx.fill(CGRect(x: 0, y: 0, width: W, height: H * 0.35))
        case 2:                                                // city at night
            ctx.setFillColor(c(0.95, 0.95, 0.85)); ctx.fillEllipse(in: CGRect(x: W * 0.8, y: H * 0.7, width: H * 0.15, height: H * 0.15))
            var x: CGFloat = 0, n = 0
            while x < W {
                let bw = W * (0.06 + CGFloat((n * 37) % 5) * 0.01), bh = H * (0.25 + CGFloat((n * 53) % 7) * 0.06)
                ctx.setFillColor(c(0.08, 0.08, 0.15)); ctx.fill(CGRect(x: x, y: 0, width: bw - 6, height: bh))
                ctx.setFillColor(c(1, 0.85, 0.4))
                var wy = H * 0.04
                while wy < bh - H * 0.05 {
                    var wx = x + 10
                    while wx < x + bw - 22 { if (Int(wx + wy) / 7) % 3 != 0 { ctx.fill(CGRect(x: wx, y: wy, width: 8, height: 12)) }; wx += 18 }
                    wy += 26
                }
                x += bw; n += 1
            }
        default:                                               // sunflower
            ctx.setFillColor(c(0.3, 0.65, 0.3)); ctx.fill(CGRect(x: W * 0.48, y: 0, width: W * 0.04, height: H * 0.55))
            let cx = W * 0.5, cy = H * 0.6, r = W * 0.22
            ctx.setFillColor(c(1, 0.8, 0.1))
            for k in 0..<16 {
                let a = CGFloat(k) / 16 * 2 * .pi
                ctx.fillEllipse(in: CGRect(x: cx + cos(a) * r * 0.75 - r * 0.25, y: cy + sin(a) * r * 0.75 - r * 0.25,
                                           width: r * 0.5, height: r * 0.5))
            }
            ctx.setFillColor(c(0.45, 0.28, 0.1)); ctx.fillEllipse(in: CGRect(x: cx - r * 0.45, y: cy - r * 0.45, width: r * 0.9, height: r * 0.9))
        }
        guard let image = ctx.makeImage() else { return nil }
        let type = url.pathExtension.lowercased() == "png" ? UTType.png : UTType.jpeg
        guard let dest = CGImageDestinationCreateWithURL(url as CFURL, type.identifier as CFString, 1, nil) else { return nil }
        CGImageDestinationAddImage(dest, image, nil)
        return CGImageDestinationFinalize(dest) ? url : nil
    }
}

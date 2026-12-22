// What happens when a PSD is loaded (user's spec, 2026-11-28; replaces all earlier PSD handling):
//
// 1. Check whether the PSD contains vector data: Adobe Fresco vector layers, which Photoshop
//    keeps as smart objects holding an embedded SVG.
// 2. No vector data: the flattened image is saved as "<name>.png" (transparency kept).
// 3. Vector data: the whole artwork is saved as "<name>.ai" (a PDF-based Illustrator file, the
//    format Illustrator opens with every path editable) — vector layers as real paths, other
//    visible layers placed as images, bottom to top, with their opacity and blend mode. The
//    page is the PSD canvas; artwork reaching past it stays in the file. That AI is then
//    rendered to "<name>.png" at 300 DPI (the canvas's printed size: pixels ÷ PSD ppi × 300),
//    cropped to the canvas, transparency kept.
// In both cases the PNG then becomes the item's source (rotation and resizing use it).
// The PSD itself is only read. Names never overwrite anything: "<name> 2.png"/"<name> 2.ai"…
// 4. Progress is reported as (stage, 0…1) for the thumbnail's overlay.

import Foundation
import ImageIO
import CoreGraphics
import UniformTypeIdentifiers

enum PSDImporter {
    static let psdType = UTType("com.adobe.photoshop-image") ?? UTType(filenameExtension: "psd")!
    static let exportDPI: Double = 300

    static func isPSD(_ url: URL) -> Bool {
        guard let t = UTType(filenameExtension: url.pathExtension.lowercased()) else { return false }
        return t.conforms(to: psdType)
    }

    /// created: the PSD's creation time (XMP), already applied to the files made here.
    struct Result { let png: URL; let ai: URL?; let created: Date? }
    typealias Progress = (_ stage: String, _ fraction: Double) -> Void

    enum ImportError: LocalizedError {
        case unreadable, cannotWrite(String), tooLarge
        var errorDescription: String? {
            switch self {
            case .unreadable:          return "Can't read this PSD"
            case .cannotWrite(let s):  return "Couldn't save the \(s)"
            case .tooLarge:            return "The 300 DPI image would be too large"
            }
        }
    }

    static func convert(_ psdURL: URL, progress: Progress) throws -> Result {
        progress("Reading PSD", 0.02)
        let psd = try PSDFile(url: psdURL)
        let vectorLayers = psd.layers.filter { svgData(for: $0, in: psd) != nil }

        if vectorLayers.isEmpty {
            // 2. Pixels only: flattened image → PNG.
            progress("Saving PNG", 0.4)
            guard let src = CGImageSourceCreateWithURL(psdURL as CFURL, nil),
                  let image = CGImageSourceCreateImageAtIndex(src, 0, nil) else { throw ImportError.unreadable }
            let png = freeURLs(for: psdURL, extensions: ["png"])[0]
            try writePNG(image, to: png, dpi: psd.ppi)
            FileDates.apply(psd.creationDate, to: [png])
            progress("Done", 1)
            return Result(png: png, ai: nil, created: psd.creationDate)
        }

        // 3. Vector data → AI, then PNG at 300 DPI.
        let urls = freeURLs(for: psdURL, extensions: ["ai", "png"])
        let (aiURL, pngURL) = (urls[0], urls[1])
        try writeAI(psd, to: aiURL, title: psdURL.deletingPathExtension().lastPathComponent) { f in
            progress("Saving AI", 0.05 + 0.45 * f)
        }
        progress("Rendering PNG", 0.55)
        let image: CGImage
        do { image = try render(aiURL, canvas: psd) } catch {
            try? FileManager.default.removeItem(at: aiURL); throw error
        }
        progress("Saving PNG", 0.8)
        try writePNG(image, to: pngURL, dpi: exportDPI)
        FileDates.apply(psd.creationDate, to: [aiURL, pngURL])
        progress("Done", 1)
        return Result(png: pngURL, ai: aiURL, created: psd.creationDate)
    }

    /// The embedded SVG of a Fresco vector layer (a smart object whose file is an SVG).
    static func svgData(for layer: PSDFile.Layer, in psd: PSDFile) -> Data? {
        guard let id = layer.placedID, let file = psd.embedded[id] else { return nil }
        let isSVG = file.type.uppercased().hasPrefix("SVG") || file.name.lowercased().hasSuffix(".svg")
        return isSVG && layer.placedCorners.count == 4 ? file.data : nil
    }

    // MARK: - AI (PDF-based)

    private static func writeAI(_ psd: PSDFile, to url: URL, title: String, progress: (Double) -> Void) throws {
        let k = 72 / psd.ppi                                   // canvas pixels → PDF points
        var box = CGRect(x: 0, y: 0, width: Double(psd.width) * k, height: Double(psd.height) * k)
        let info: [CFString: Any] = [kCGPDFContextTitle: title, kCGPDFContextCreator: "NirPic"]
        guard let ctx = CGContext(url as CFURL, mediaBox: &box, info as CFDictionary) else {
            throw ImportError.cannotWrite("AI file")
        }
        ctx.beginPDFPage(nil)
        // Work in canvas pixels, y down, like the PSD.
        ctx.translateBy(x: 0, y: box.height)
        ctx.scaleBy(x: k, y: -k)

        let drawable = psd.layers.filter { $0.visible && $0.sectionType == 0 }
        for (n, layer) in drawable.enumerated() {
            ctx.saveGState()
            ctx.setAlpha(CGFloat(layer.opacity))
            ctx.setBlendMode(blendMode(layer.blendKey))
            if let svg = svgData(for: layer, in: psd) {
                let art = try SVGArt(data: svg)
                let vb = art.viewBox, c = layer.placedCorners
                if vb.width > 0, vb.height > 0 {
                    // Map the SVG's box onto the 4 corners Photoshop placed it at.
                    let a = (c[1].x - c[0].x) / vb.width, b = (c[1].y - c[0].y) / vb.width
                    let cc = (c[3].x - c[0].x) / vb.height, d = (c[3].y - c[0].y) / vb.height
                    ctx.concatenate(CGAffineTransform(a: a, b: b, c: cc, d: d,
                                                      tx: c[0].x - a * vb.minX - cc * vb.minY,
                                                      ty: c[0].y - b * vb.minX - d * vb.minY))
                    if layer.opacity < 1 || layer.blendKey != "norm" {
                        ctx.beginTransparencyLayer(auxiliaryInfo: nil); art.draw(in: ctx); ctx.endTransparencyLayer()
                    } else {
                        art.draw(in: ctx)
                    }
                }
            } else if let image = try psd.pixels(of: layer) {
                // Pixel layer (or any other kind, using the pixels Photoshop stored for it).
                ctx.translateBy(x: CGFloat(layer.left), y: CGFloat(layer.bottom))
                ctx.scaleBy(x: 1, y: -1)
                ctx.draw(image, in: CGRect(x: 0, y: 0, width: layer.width, height: layer.height))
            }
            ctx.restoreGState()
            progress(Double(n + 1) / Double(drawable.count))
        }
        ctx.endPDFPage()
        ctx.closePDF()
    }

    private static func blendMode(_ key: String) -> CGBlendMode {
        switch key {
        case "mul ": return .multiply
        case "scrn": return .screen
        case "over": return .overlay
        case "dark": return .darken
        case "lite": return .lighten
        case "hLit": return .hardLight
        case "sLit": return .softLight
        case "diff": return .difference
        case "smud": return .exclusion
        case "div ": return .colorDodge
        case "idiv": return .colorBurn
        case "hue ": return .hue
        case "sat ": return .saturation
        case "colr": return .color
        case "lum ": return .luminosity
        default:     return .normal
        }
    }

    // MARK: - PNG at 300 DPI

    /// Renders the AI's page (= the canvas) at 300 DPI on a transparent background.
    private static func render(_ ai: URL, canvas psd: PSDFile) throws -> CGImage {
        guard let doc = CGPDFDocument(ai as CFURL), let page = doc.page(at: 1) else { throw ImportError.unreadable }
        let box = page.getBoxRect(.mediaBox)
        let scale = exportDPI / 72                             // points → pixels at 300 DPI
        let w = Int((box.width * scale).rounded()), h = Int((box.height * scale).rounded())
        guard w > 0, h > 0, w * h <= 400_000_000 else { throw ImportError.tooLarge }
        guard let ctx = CGContext(data: nil, width: w, height: h, bitsPerComponent: 8, bytesPerRow: 0,
                                  space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                  bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { throw ImportError.tooLarge }
        ctx.interpolationQuality = .high
        ctx.setShouldAntialias(true)
        ctx.scaleBy(x: CGFloat(w) / box.width, y: CGFloat(h) / box.height)
        ctx.translateBy(x: -box.minX, y: -box.minY)
        ctx.clip(to: box)                                      // cropped to the canvas
        ctx.drawPDFPage(page)
        guard let image = ctx.makeImage() else { throw ImportError.cannotWrite("PNG") }
        return image
    }

    private static func writePNG(_ image: CGImage, to url: URL, dpi: Double) throws {
        guard let out = CGImageDestinationCreateWithURL(url as CFURL, UTType.png.identifier as CFString, 1, nil) else {
            throw ImportError.cannotWrite("PNG")
        }
        CGImageDestinationAddImage(out, image, [kCGImagePropertyDPIWidth: dpi, kCGImagePropertyDPIHeight: dpi] as CFDictionary)
        guard CGImageDestinationFinalize(out) else {
            try? FileManager.default.removeItem(at: url)
            throw ImportError.cannotWrite("PNG")
        }
    }

    // MARK: - Names

    /// "Art.psd" + ["ai","png"] → Art.ai/Art.png beside it, or "Art 2.…" etc., so that none of
    /// the files exists yet (the pair always shares one name).
    static func freeURLs(for psd: URL, extensions: [String]) -> [URL] {
        let folder = psd.deletingLastPathComponent()
        let base = psd.deletingPathExtension().lastPathComponent
        var n = 1
        while true {
            let stem = n == 1 ? base : "\(base) \(n)"
            let urls = extensions.map { folder.appendingPathComponent(stem).appendingPathExtension($0) }
            if urls.allSatisfy({ !FileManager.default.fileExists(atPath: $0.path) }) { return urls }
            n += 1
        }
    }
}

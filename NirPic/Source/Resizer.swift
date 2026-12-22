// The image work: read a JPEG/PNG/HEIC, scale it by a percentage, write a new JPEG.
// The original file is only ever opened for reading.

import Foundation
import ImageIO
import CoreGraphics
import UniformTypeIdentifiers

enum ResizeError: LocalizedError {
    case unreadable, noImage, cannotDraw, cannotWrite

    var errorDescription: String? {
        switch self {
        case .unreadable:  return "Can't read this file as an image"
        case .noImage:     return "The file contains no image"
        case .cannotDraw:  return "Couldn't resize the image"
        case .cannotWrite: return "Couldn't write the JPEG"
        }
    }
}

enum Resizer {
    /// File types the app accepts (PSDs are first turned into PNGs by PSDImporter) (Open panel, drag and drop, Finder "Open With").
    static let acceptedTypes: [UTType] = [.jpeg, .png, .heic, .heif, PSDImporter.psdType]

    static func isJPEG(_ url: URL) -> Bool {
        UTType(filenameExtension: url.pathExtension.lowercased())?.conforms(to: .jpeg) ?? false
    }

    static func isAccepted(_ url: URL) -> Bool {
        guard let type = UTType(filenameExtension: url.pathExtension.lowercased()) else { return false }
        return acceptedTypes.contains { type.conforms(to: $0) }
    }

    /// Resizes `source` by `percent` and writes a JPEG into `folder` (or next to the
    /// source when nil). Never overwrites anything: picks a free name. Returns the new file.
    /// `quarterTurns`: extra clockwise 90° turns the user asked for (0–3).
    static func resize(_ source: URL, percent: Double, quality: Double, into folder: URL?,
                       quarterTurns: Int = 0, nameSuffix: String = " sm",
                       crop: CGRect? = nil) throws -> URL {
        guard let src = CGImageSourceCreateWithURL(source as CFURL, nil) else { throw ResizeError.unreadable }
        guard CGImageSourceGetCount(src) > 0 else { throw ResizeError.noImage }

        // Decode at full size with the EXIF/HEIC orientation applied, so the output is upright
        // (phone photos are often stored sideways with an orientation tag).
        let props = (CGImageSourceCopyPropertiesAtIndex(src, 0, nil) as? [CFString: Any]) ?? [:]
        let w = (props[kCGImagePropertyPixelWidth] as? Int) ?? 0
        let h = (props[kCGImagePropertyPixelHeight] as? Int) ?? 0
        guard w > 0, h > 0 else { throw ResizeError.noImage }
        let opts: [CFString: Any] = [
            kCGImageSourceCreateThumbnailFromImageAlways: true,
            kCGImageSourceCreateThumbnailWithTransform: true,
            kCGImageSourceThumbnailMaxPixelSize: max(w, h),
            kCGImageSourceShouldCacheImmediately: true,
        ]
        guard let decoded = CGImageSourceCreateThumbnailAtIndex(src, 0, opts as CFDictionary) else {
            throw ResizeError.unreadable
        }
        // Crop (user's rule, 2026-12-14): in upright pixels, applied before the rotation.
        var picture = decoded
        if let crop, let c = decoded.cropping(to: crop.integral.intersection(
                CGRect(x: 0, y: 0, width: decoded.width, height: decoded.height))) {
            picture = c
        }
        guard let full = rotated(picture, quarterTurns: quarterTurns) else { throw ResizeError.cannotDraw }

        let (newW, newH) = scaledSize(width: full.width, height: full.height, percent: percent)

        // JPEG has no transparency: draw onto white. Keep the image's own RGB color space
        // (e.g. Display P3 from iPhones); anything else becomes sRGB.
        var space = full.colorSpace ?? CGColorSpace(name: CGColorSpace.sRGB)!
        if space.model != .rgb { space = CGColorSpace(name: CGColorSpace.sRGB)! }
        guard let ctx = CGContext(data: nil, width: newW, height: newH, bitsPerComponent: 8,
                                  bytesPerRow: 0, space: space,
                                  bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue) else {
            throw ResizeError.cannotDraw
        }
        let rect = CGRect(x: 0, y: 0, width: newW, height: newH)
        ctx.setFillColor(CGColor(red: 1, green: 1, blue: 1, alpha: 1))
        ctx.fill(rect)
        ctx.interpolationQuality = .high
        ctx.draw(full, in: rect)
        guard let scaled = ctx.makeImage() else { throw ResizeError.cannotDraw }

        let dest = freeURL(for: source, in: folder ?? source.deletingLastPathComponent(), suffix: nameSuffix)

        // Keep the photo's metadata (camera, date, GPS…), minus what no longer applies.
        var meta = props
        for key in [kCGImagePropertyPixelWidth, kCGImagePropertyPixelHeight, kCGImagePropertyOrientation,
                    kCGImagePropertyDepth, kCGImagePropertyHasAlpha, kCGImagePropertyPNGDictionary,
                    kCGImagePropertyProfileName] {
            meta.removeValue(forKey: key)
        }
        if var tiff = meta[kCGImagePropertyTIFFDictionary] as? [CFString: Any] {
            tiff.removeValue(forKey: kCGImagePropertyTIFFOrientation)
            meta[kCGImagePropertyTIFFDictionary] = tiff
        }
        if var exif = meta[kCGImagePropertyExifDictionary] as? [CFString: Any] {
            exif[kCGImagePropertyExifPixelXDimension] = newW
            exif[kCGImagePropertyExifPixelYDimension] = newH
            meta[kCGImagePropertyExifDictionary] = exif
        }
        meta[kCGImagePropertyOrientation] = 1
        meta[kCGImageDestinationLossyCompressionQuality] = quality

        guard let out = CGImageDestinationCreateWithURL(dest as CFURL, UTType.jpeg.identifier as CFString, 1, nil) else {
            throw ResizeError.cannotWrite
        }
        CGImageDestinationAddImage(out, scaled, meta as CFDictionary)
        guard CGImageDestinationFinalize(out) else {
            try? FileManager.default.removeItem(at: dest)
            throw ResizeError.cannotWrite
        }
        return dest
    }

    // MARK: - Rotation

    /// Turns an image clockwise by 90° × `quarterTurns`, pixel for pixel (keeps transparency and
    /// 16-bit depth). Returns the image itself for 0 turns.
    /// A rectangle in an image of `size` (pixels, origin top-left) after turning the image
    /// `quarterTurns` × 90° clockwise. Used to keep a crop with the picture when it is rotated.
    static func rotateRect(_ r: CGRect, in size: CGSize, quarterTurns: Int) -> CGRect {
        var rect = r, s = size
        for _ in 0..<((quarterTurns % 4 + 4) % 4) {
            // (x, y) → (H − y, x): the top-left corner goes to the top-right.
            rect = CGRect(x: s.height - rect.maxY, y: rect.minX, width: rect.height, height: rect.width)
            s = CGSize(width: s.height, height: s.width)
        }
        return rect
    }

    static func rotated(_ image: CGImage, quarterTurns: Int) -> CGImage? {
        let k = ((quarterTurns % 4) + 4) % 4
        if k == 0 { return image }
        let (w, h) = (image.width, image.height)
        let (nw, nh) = k % 2 == 1 ? (h, w) : (w, h)
        var space = image.colorSpace ?? CGColorSpace(name: CGColorSpace.sRGB)!
        if space.model != .rgb { space = CGColorSpace(name: CGColorSpace.sRGB)! }
        let bpc = image.bitsPerComponent > 8 ? 16 : 8
        // Keep an alpha channel only if the image has one (PNGs made from PSDs must stay opaque).
        let hasAlpha = ![.none, .noneSkipLast, .noneSkipFirst].contains(image.alphaInfo)
        let alpha: CGImageAlphaInfo = hasAlpha ? .premultipliedLast : .noneSkipLast
        guard let ctx = CGContext(data: nil, width: nw, height: nh, bitsPerComponent: bpc, bytesPerRow: 0,
                                  space: space, bitmapInfo: alpha.rawValue) else {
            return nil
        }
        // Core Graphics' origin is bottom-left with y up, so a clockwise turn is a negative angle.
        ctx.translateBy(x: CGFloat(nw) / 2, y: CGFloat(nh) / 2)
        ctx.rotate(by: -CGFloat(k) * .pi / 2)
        ctx.draw(image, in: CGRect(x: -CGFloat(w) / 2, y: -CGFloat(h) / 2, width: CGFloat(w), height: CGFloat(h)))
        return ctx.makeImage()
    }

    /// EXIF orientation after an extra `quarterTurns` clockwise (handles mirrored values too).
    static func orientation(_ current: Int, plusQuarterTurns k: Int) -> Int {
        let plain = [1, 6, 3, 8], mirrored = [2, 7, 4, 5]     // 0°, 90°, 180°, 270° clockwise
        let cycle = mirrored.contains(current) ? mirrored : plain
        let i = cycle.firstIndex(of: current) ?? 0
        return cycle[(i + ((k % 4) + 4) % 4) % 4]
    }

    /// Rotates the ORIGINAL file in place (user's choice, 2026-11-27): same name, format and size.
    /// JPEG/HEIC: only the orientation tag changes (lossless, the picture data is copied as is).
    /// PNG and anything the lossless path can't do: the pixels are turned and saved in the same
    /// format (PNG is lossless anyway). The new file is written beside the original and swapped
    /// in only once complete, so a failure leaves the original as it was.
    static func rotateOriginal(_ url: URL, quarterTurns: Int) throws {
        let k = ((quarterTurns % 4) + 4) % 4
        guard k != 0 else { return }
        guard let src = CGImageSourceCreateWithURL(url as CFURL, nil),
              let type = CGImageSourceGetType(src), CGImageSourceGetCount(src) > 0 else {
            throw ResizeError.unreadable
        }
        let folder = url.deletingLastPathComponent()
        let temp = folder.appendingPathComponent(".\(UUID().uuidString)-\(url.lastPathComponent)")
        defer { try? FileManager.default.removeItem(at: temp) }

        let props = (CGImageSourceCopyPropertiesAtIndex(src, 0, nil) as? [CFString: Any]) ?? [:]
        let current = props[kCGImagePropertyOrientation] as? Int ?? 1
        let utType = UTType(type as String)
        var written = false

        if let utType, utType.conforms(to: .jpeg) || utType.conforms(to: .heic) || utType.conforms(to: .heif),
           let dest = CGImageDestinationCreateWithURL(temp as CFURL, type, 1, nil) {
            let options: [CFString: Any] = [
                kCGImageDestinationMergeMetadata: true,
                kCGImageDestinationOrientation: orientation(current, plusQuarterTurns: k),
            ]
            written = CGImageDestinationCopyImageSource(dest, src, options as CFDictionary, nil)
        }

        if !written {
            // Pixel path: decode upright, turn, save in the original format.
            let w = props[kCGImagePropertyPixelWidth] as? Int ?? 0
            let h = props[kCGImagePropertyPixelHeight] as? Int ?? 0
            let opts: [CFString: Any] = [
                kCGImageSourceCreateThumbnailFromImageAlways: true,
                kCGImageSourceCreateThumbnailWithTransform: true,
                kCGImageSourceThumbnailMaxPixelSize: max(w, h),
            ]
            guard let upright = CGImageSourceCreateThumbnailAtIndex(src, 0, opts as CFDictionary),
                  let turned = rotated(upright, quarterTurns: k) else { throw ResizeError.cannotDraw }
            var meta = props
            for key in [kCGImagePropertyPixelWidth, kCGImagePropertyPixelHeight, kCGImagePropertyOrientation] {
                meta.removeValue(forKey: key)
            }
            if var tiff = meta[kCGImagePropertyTIFFDictionary] as? [CFString: Any] {
                tiff.removeValue(forKey: kCGImagePropertyTIFFOrientation)
                meta[kCGImagePropertyTIFFDictionary] = tiff
            }
            if var exif = meta[kCGImagePropertyExifDictionary] as? [CFString: Any] {
                exif[kCGImagePropertyExifPixelXDimension] = turned.width
                exif[kCGImagePropertyExifPixelYDimension] = turned.height
                meta[kCGImagePropertyExifDictionary] = exif
            }
            meta[kCGImagePropertyOrientation] = 1
            meta[kCGImageDestinationLossyCompressionQuality] = 0.95
            guard let dest = CGImageDestinationCreateWithURL(temp as CFURL, type, 1, nil) else {
                throw ResizeError.cannotWrite
            }
            CGImageDestinationAddImage(dest, turned, meta as CFDictionary)
            guard CGImageDestinationFinalize(dest) else { throw ResizeError.cannotWrite }
        }

        // Atomic swap; keeps the original's identity (Finder tags, creation date) where possible.
        _ = try FileManager.default.replaceItemAt(url, withItemAt: temp)
    }

    /// The output pixel size for a given (upright) size and percentage. The thumbnails' size label
    /// uses this too, so what the grid shows is exactly what gets written.
    static func scaledSize(width: Int, height: Int, percent: Double) -> (Int, Int) {
        let s = percent / 100
        return (max(1, Int((Double(width) * s).rounded())), max(1, Int((Double(height) * s).rounded())))
    }

    /// The image's pixel size as displayed (width/height swapped for photos stored sideways),
    /// read from the header only.
    static func uprightSize(of url: URL) -> (Int, Int)? {
        guard let src = CGImageSourceCreateWithURL(url as CFURL, nil),
              let p = CGImageSourceCopyPropertiesAtIndex(src, 0, nil) as? [CFString: Any],
              let w = p[kCGImagePropertyPixelWidth] as? Int,
              let h = p[kCGImagePropertyPixelHeight] as? Int else { return nil }
        let o = p[kCGImagePropertyOrientation] as? Int ?? 1
        return (5...8).contains(o) ? (h, w) : (w, h)
    }

    /// "Photo.heic" -> "Photo sm.jpg", or "Photo sm 2.jpg" if that exists (user's naming scheme).
    /// "<name><suffix>.jpg", or "<name><suffix> 2.jpg"… when taken. Suffix " sm" for resizes,
    /// "" for Save as JPEG (⌘S).
    static func freeURL(for source: URL, in folder: URL, suffix: String = " sm") -> URL {
        let stem = source.deletingPathExtension().lastPathComponent + suffix
        var candidate = folder.appendingPathComponent(stem).appendingPathExtension("jpg")
        var n = 2
        while FileManager.default.fileExists(atPath: candidate.path) {
            candidate = folder.appendingPathComponent("\(stem) \(n)").appendingPathExtension("jpg")
            n += 1
        }
        return candidate
    }
}

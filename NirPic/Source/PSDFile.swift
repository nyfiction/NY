// A small reader for Photoshop .psd files (version 1), enough for PSDImporter:
//   - canvas size and resolution (ppi),
//   - the layer list (bottom to top) with visibility (including hidden groups), opacity, blend mode,
//   - each normal layer's pixels (8/16-bit, raw or RLE),
//   - "placed" smart-object layers (PlLd) and the files embedded in the PSD (liFD), which is how
//     Adobe Fresco stores its vector layers: an SVG plus the 4 canvas corners it is placed at.
// The flattened composite image is read by ImageIO instead (it handles all of that natively).

import Foundation
import CoreGraphics

struct PSDFile {
    struct Layer {
        var name = ""
        var top = 0, left = 0, bottom = 0, right = 0
        var opacity: Double = 1
        var blendKey = "norm"
        var visible = true
        /// Group markers: 1/2 = start of a group (seen from the top), 3 = its end.
        var sectionType = 0
        /// Smart object: ID of the embedded file and where its content's corners are on the
        /// canvas (top-left, top-right, bottom-right, bottom-left, in canvas pixels).
        var placedID: String? = nil
        var placedCorners: [CGPoint] = []
        var channels: [(id: Int, range: Range<Int>)] = []
        var width: Int { right - left }
        var height: Int { bottom - top }
    }

    struct EmbeddedFile { let id: String, name: String, type: String, data: Data }

    enum ReadError: LocalizedError {
        case notPSD, unsupported(String), damaged
        var errorDescription: String? {
            switch self {
            case .notPSD:              return "Not a Photoshop file"
            case .unsupported(let s):  return "Unsupported PSD: \(s)"
            case .damaged:             return "The PSD file looks damaged"
            }
        }
    }

    let data: Data
    private(set) var width = 0, height = 0, depth = 8, colorMode = 3
    private(set) var ppi: Double = 72
    /// The XMP metadata packet (image resource 0x0424), if any.
    private(set) var xmp: String? = nil
    /// Bottom layer first, as stored.
    private(set) var layers: [Layer] = []
    private(set) var embedded: [String: EmbeddedFile] = [:]

    /// When the artwork was created, from the XMP (xmp:CreateDate, else photoshop:DateCreated).
    /// Fresco and Photoshop write it, e.g. "2026-11-22T09:06:41-08:00". nil when absent.
    var creationDate: Date? {
        guard let xmp else { return nil }
        for key in ["xmp:CreateDate", "photoshop:DateCreated"] {
            if let v = Self.xmpValue(key, in: xmp), let d = Self.parseXMPDate(v) { return d }
        }
        return nil
    }

    /// `<key>value</key>` or `key="value"`.
    static func xmpValue(_ key: String, in xmp: String) -> String? {
        for pattern in ["<\(key)>([^<]+)</\(key)>", "\(key)\\s*=\\s*[\"']([^\"']+)[\"']"] {
            if let re = try? NSRegularExpression(pattern: pattern),
               let m = re.firstMatch(in: xmp, range: NSRange(xmp.startIndex..., in: xmp)),
               let r = Range(m.range(at: 1), in: xmp) {
                return xmp[r].trimmingCharacters(in: .whitespacesAndNewlines)
            }
        }
        return nil
    }

    /// XMP dates: "YYYY-MM-DDThh:mm:ss(.sss)(Z|±hh:mm)", or shorter forms ("YYYY-MM-DD",
    /// "YYYY-MM-DDThh:mm"); without a time zone the Mac's own is used.
    static func parseXMPDate(_ s: String) -> Date? {
        let re = try! NSRegularExpression(pattern:
            "^(\\d{4})(?:-(\\d{2})(?:-(\\d{2})(?:T(\\d{2}):(\\d{2})(?::(\\d{2})(?:\\.\\d+)?)?(Z|[+-]\\d{2}:?\\d{2})?)?)?)?$")
        guard let m = re.firstMatch(in: s, range: NSRange(s.startIndex..., in: s)) else { return nil }
        func part(_ i: Int) -> String? { Range(m.range(at: i), in: s).map { String(s[$0]) } }
        var c = DateComponents()
        c.year = Int(part(1)!); c.month = part(2).flatMap(Int.init) ?? 1; c.day = part(3).flatMap(Int.init) ?? 1
        c.hour = part(4).flatMap(Int.init) ?? 0; c.minute = part(5).flatMap(Int.init) ?? 0
        c.second = part(6).flatMap(Int.init) ?? 0
        var cal = Calendar(identifier: .gregorian)
        if let tz = part(7) {
            if tz == "Z" { cal.timeZone = TimeZone(secondsFromGMT: 0)! } else {
                let digits = tz.dropFirst().replacingOccurrences(of: ":", with: "")
                let secs = (Int(digits.prefix(2))! * 60 + Int(digits.suffix(2))!) * 60
                cal.timeZone = TimeZone(secondsFromGMT: tz.hasPrefix("-") ? -secs : secs)!
            }
        } else { cal.timeZone = .current }
        return cal.date(from: c)
    }

    init(url: URL) throws {
        data = try Data(contentsOf: url, options: .mappedIfSafe)
        try parse()
    }

    // MARK: - Reading primitives

    private struct Cursor {
        let d: Data; var p: Int
        init(_ d: Data, _ p: Int) { self.d = d; self.p = p }
        mutating func need(_ n: Int) throws { guard n >= 0, p + n <= d.count else { throw ReadError.damaged } }
        mutating func u8() throws -> Int { try need(1); defer { p += 1 }; return Int(d[d.startIndex + p]) }
        mutating func u16() throws -> Int { try need(2); defer { p += 2 }; return Int(d[d.startIndex + p]) << 8 | Int(d[d.startIndex + p + 1]) }
        mutating func i16() throws -> Int { let v = try u16(); return v >= 0x8000 ? v - 0x10000 : v }
        mutating func u32() throws -> Int {
            try need(4); defer { p += 4 }
            var v = 0; for i in 0..<4 { v = v << 8 | Int(d[d.startIndex + p + i]) }; return v
        }
        mutating func i32() throws -> Int { let v = try u32(); return v >= 0x8000_0000 ? v - 0x1_0000_0000 : v }
        mutating func u64() throws -> Int {
            try need(8); defer { p += 8 }
            var v: UInt64 = 0; for i in 0..<8 { v = v << 8 | UInt64(d[d.startIndex + p + i]) }
            guard v < UInt64(Int.max) else { throw ReadError.damaged }; return Int(v)
        }
        mutating func f64() throws -> Double {
            try need(8); defer { p += 8 }
            var v: UInt64 = 0; for i in 0..<8 { v = v << 8 | UInt64(d[d.startIndex + p + i]) }
            return Double(bitPattern: v)
        }
        mutating func fourCC() throws -> String {
            try need(4); defer { p += 4 }
            return String(decoding: d[(d.startIndex + p)..<(d.startIndex + p + 4)], as: UTF8.self)
        }
        mutating func bytes(_ n: Int) throws -> Data {
            try need(n); defer { p += n }
            return d[(d.startIndex + p)..<(d.startIndex + p + n)]
        }
    }

    // MARK: - Parsing

    private mutating func parse() throws {
        var c = Cursor(data, 0)
        guard try c.fourCC() == "8BPS" else { throw ReadError.notPSD }
        guard try c.u16() == 1 else { throw ReadError.unsupported("large document (PSB)") }
        c.p += 6
        _ = try c.u16()                                  // channels
        height = try c.u32(); width = try c.u32()
        depth = try c.u16(); colorMode = try c.u16()
        guard width > 0, height > 0 else { throw ReadError.damaged }

        c.p += try c.u32()                               // colour mode data

        // Image resources: resolution (0x03ED).
        let resLen = try c.u32(), resEnd = c.p + resLen
        while c.p + 12 <= resEnd {
            guard try c.fourCC() == "8BIM" else { break }
            let id = try c.u16()
            let nameLen = try c.u8(); c.p += nameLen + ((nameLen + 1) % 2)
            let size = try c.u32(), start = c.p
            if id == 0x03ED, size >= 4 {
                let fixed = try c.u32()
                if fixed > 0 { ppi = Double(fixed) / 65536 }
            }
            if id == 0x0424, size > 0, start + size <= data.count {
                xmp = String(decoding: data[data.startIndex + start ..< data.startIndex + start + size], as: UTF8.self)
            }
            c.p = start + size + (size % 2)
        }
        c.p = resEnd

        // Layer and mask information.
        let lmLen = try c.u32(), lmEnd = c.p + lmLen
        if lmLen > 0 {
            let liLen = try c.u32(), liEnd = c.p + liLen
            if liLen > 0 { try parseLayerInfo(&c, end: liEnd) }
            c.p = liEnd
            c.p += try c.u32()                           // global layer mask info
            // Global tagged blocks: embedded files (lnk2/lnkD/lnk3), or the layers themselves
            // for 16/32-bit documents (Lr16/Lr32).
            while c.p + 12 <= lmEnd {
                let sig = try c.fourCC()
                guard sig == "8BIM" || sig == "8B64" else { break }
                let key = try c.fourCC(), len = try c.u32(), start = c.p
                if (key == "Lr16" || key == "Lr32") && layers.isEmpty {
                    var lc = Cursor(data, start)
                    try parseLayerInfo(&lc, end: start + len)
                } else if ["lnk2", "lnkD", "lnk3"].contains(key) {
                    try parseEmbeddedFiles(start, start + len)
                }
                c.p = start + len
                // Lengths are sometimes stored unpadded: step to the next block's signature.
                for pad in 0...3 where blockStarts(at: c.p + pad) { c.p += pad; break }
            }
        }
        applyGroupVisibility()
    }

    private func blockStarts(at p: Int) -> Bool {
        guard p + 4 <= data.count else { return false }
        let s = data[(data.startIndex + p)..<(data.startIndex + p + 4)]
        return s.elementsEqual("8BIM".utf8) || s.elementsEqual("8B64".utf8)
    }

    private mutating func parseLayerInfo(_ c: inout Cursor, end: Int) throws {
        let count = abs(try c.i16())
        var list: [Layer] = []
        for _ in 0..<count {
            var L = Layer()
            L.top = try c.i32(); L.left = try c.i32(); L.bottom = try c.i32(); L.right = try c.i32()
            let nch = try c.u16()
            var chans: [(Int, Int)] = []
            for _ in 0..<nch { let id = try c.i16(); let len = try c.u32(); chans.append((id, len)) }
            guard try c.fourCC() == "8BIM" else { throw ReadError.damaged }
            L.blendKey = try c.fourCC()
            L.opacity = Double(try c.u8()) / 255
            _ = try c.u8()                                // clipping
            let flags = try c.u8()
            L.visible = flags & 0x02 == 0
            _ = try c.u8()
            let extraLen = try c.u32(), extraEnd = c.p + extraLen
            c.p += try c.u32()                            // layer mask data
            c.p += try c.u32()                            // blending ranges
            let nameLen = try c.u8()
            L.name = String(decoding: try c.bytes(nameLen), as: UTF8.self)
            c.p += (4 - (nameLen + 1) % 4) % 4
            while c.p + 12 <= extraEnd {
                let sig = try c.fourCC()
                guard sig == "8BIM" || sig == "8B64" else { break }
                let key = try c.fourCC(), len = try c.u32(), start = c.p
                var b = Cursor(data, start)
                switch key {
                case "luni":
                    let n = try b.u32()
                    if let s = String(data: try b.bytes(n * 2), encoding: .utf16BigEndian) {
                        L.name = s.trimmingCharacters(in: CharacterSet(charactersIn: "\0"))
                    }
                case "lsct", "lsdk":
                    L.sectionType = try b.u32()
                case "PlLd":
                    if try b.fourCC() == "plcL" {
                        _ = try b.u32()                   // version
                        let n = try b.u8()
                        L.placedID = String(decoding: try b.bytes(n), as: UTF8.self)
                        b.p += 16                         // page, total pages, anti-alias, type
                        var pts: [CGPoint] = []
                        for _ in 0..<4 { let x = try b.f64(), y = try b.f64(); pts.append(CGPoint(x: x, y: y)) }
                        L.placedCorners = pts
                    }
                default: break
                }
                c.p = start + len
                for pad in 0...3 where blockStarts(at: c.p + pad) { c.p += pad; break }
            }
            c.p = extraEnd
            L.channels = chans.map { (id: $0.0, range: 0..<$0.1) }   // filled in below
            list.append(L)
        }
        // Channel image data follows, layer by layer, channel by channel.
        for i in list.indices {
            var chans: [(id: Int, range: Range<Int>)] = []
            for ch in list[i].channels {
                let len = ch.range.count
                chans.append((id: ch.id, range: c.p..<(c.p + len)))
                c.p += len
            }
            list[i].channels = chans
        }
        guard c.p <= max(end, data.count) else { throw ReadError.damaged }
        layers = list
    }

    /// lnk2/lnkD/lnk3: a series of entries, each 8-byte length + 'liFD'/'liFE'/'liFA' record.
    private mutating func parseEmbeddedFiles(_ from: Int, _ to: Int) throws {
        var p = from
        while p + 12 <= to {
            var c = Cursor(data, p)
            let len = try c.u64(), start = c.p
            guard len > 0, start + len <= to else { break }
            let kind = try c.fourCC()
            if kind == "liFD" {
                _ = try c.u32()                           // version
                let n = try c.u8()
                let id = String(decoding: try c.bytes(n), as: UTF8.self)
                let nc = try c.u32()
                let name = String(data: try c.bytes(nc * 2), encoding: .utf16BigEndian)?
                    .trimmingCharacters(in: CharacterSet(charactersIn: "\0")) ?? ""
                let type = try c.fourCC()
                _ = try c.fourCC()                        // creator
                let dataLen = try c.u64()
                let hasDescriptor = try c.u8()
                var dataStart = c.p
                if hasDescriptor != 0 {
                    // Skip the descriptor by finding where the file itself starts.
                    let entry = data[(data.startIndex + c.p)..<(data.startIndex + start + len)]
                    let marks: [Data] = [Data("<?xml".utf8), Data("<svg".utf8), Data("%PDF".utf8)]
                    dataStart = marks.compactMap { entry.range(of: $0)?.lowerBound }.min()
                        .map { $0 - data.startIndex } ?? (start + len - dataLen)
                }
                if dataStart + dataLen <= data.count {
                    let bytes = data[(data.startIndex + dataStart)..<(data.startIndex + dataStart + dataLen)]
                    embedded[id] = EmbeddedFile(id: id, name: name, type: type, data: Data(bytes))
                }
            }
            p = start + len
            p = (p + 3) & ~3
        }
    }

    /// Hidden groups hide everything inside them; group opacity multiplies.
    private mutating func applyGroupVisibility() {
        var visibleStack: [Bool] = [true], opacityStack: [Double] = [1]
        for i in layers.indices.reversed() {                 // top to bottom
            let L = layers[i]
            switch L.sectionType {
            case 1, 2:
                visibleStack.append(visibleStack.last! && L.visible)
                opacityStack.append(opacityStack.last! * L.opacity)
                layers[i].visible = false                    // the group record itself draws nothing
            case 3:
                if visibleStack.count > 1 { visibleStack.removeLast(); opacityStack.removeLast() }
                layers[i].visible = false
            default:
                layers[i].visible = L.visible && visibleStack.last!
                layers[i].opacity = L.opacity * opacityStack.last!
            }
        }
    }

    // MARK: - Layer pixels

    /// The layer's own pixels as an RGBA image (nil for empty layers, or modes other than RGB).
    func pixels(of L: Layer) throws -> CGImage? {
        let w = L.width, h = L.height
        guard w > 0, h > 0, colorMode == 3, depth == 8 || depth == 16 else { return nil }
        let bytesPerSample = depth / 8
        var rgba = [UInt8](repeating: 255, count: w * h * 4)
        var hasAlpha = false
        for ch in L.channels {
            let slot: Int
            switch ch.id { case 0: slot = 0; case 1: slot = 1; case 2: slot = 2; case -1: slot = 3; hasAlpha = true
            default: continue }                              // layer masks etc. not applied
            let plane = try decodeChannel(ch.range, width: w, height: h, bytesPerSample: bytesPerSample)
            for i in 0..<(w * h) { rgba[i * 4 + slot] = plane[i * bytesPerSample] }   // 16-bit: high byte
        }
        // CoreGraphics wants premultiplied alpha.
        if hasAlpha {
            for i in stride(from: 0, to: rgba.count, by: 4) where rgba[i + 3] < 255 {
                let a = Int(rgba[i + 3])
                rgba[i] = UInt8(Int(rgba[i]) * a / 255); rgba[i + 1] = UInt8(Int(rgba[i + 1]) * a / 255)
                rgba[i + 2] = UInt8(Int(rgba[i + 2]) * a / 255)
            }
        }
        let provider = CGDataProvider(data: Data(rgba) as CFData)!
        return CGImage(width: w, height: h, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: w * 4,
                       space: CGColorSpace(name: CGColorSpace.sRGB)!,
                       bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.premultipliedLast.rawValue),
                       provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent)
    }

    private func decodeChannel(_ r: Range<Int>, width w: Int, height h: Int, bytesPerSample bps: Int) throws -> [UInt8] {
        var c = Cursor(data, r.lowerBound)
        let compression = try c.u16()
        let rowBytes = w * bps
        switch compression {
        case 0:
            return [UInt8](try c.bytes(rowBytes * h))
        case 1:
            var counts: [Int] = []
            for _ in 0..<h { counts.append(try c.u16()) }
            var out = [UInt8](repeating: 0, count: rowBytes * h)
            for y in 0..<h {
                var src = c.p, o = y * rowBytes
                let rowEnd = c.p + counts[y], outEnd = o + rowBytes
                guard rowEnd <= data.count else { throw ReadError.damaged }
                while src < rowEnd && o < outEnd {
                    let n = Int(Int8(bitPattern: data[data.startIndex + src])); src += 1
                    if n >= 0 {
                        let k = min(n + 1, outEnd - o, rowEnd - src)
                        for j in 0..<k { out[o + j] = data[data.startIndex + src + j] }
                        o += k; src += n + 1
                    } else if n != -128 {
                        let k = min(1 - n, outEnd - o)
                        let v = data[data.startIndex + src]; src += 1
                        for j in 0..<k { out[o + j] = v }
                        o += k
                    }
                }
                c.p = rowEnd
            }
            return out
        default:
            throw ReadError.unsupported("ZIP-compressed layer pixels")
        }
    }
}

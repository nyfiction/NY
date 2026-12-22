// "Auto" in the crop window (user's spec, 2026-12-14): find the rectangular frame (a window,
// a photo inside a photo, a screen…) closest to the current crop rectangle from the inside,
// i.e. the biggest clear rectangle that lies inside the crop and isn't the crop itself.
//
// How: the picture is worked on at ≤ 1000 px. Sharp colour steps between neighbouring rows /
// columns are "edges". Long, nearly unbroken horizontal edge runs are candidate top/bottom
// sides; a top and a bottom whose ends line up make a candidate rectangle, which counts only if
// strong vertical edges run down both of its sides too (rounded corners are allowed for). Among
// the rectangles that fit inside the crop, the biggest wins. Pressing Auto again steps further
// in. Everything here is pure CoreGraphics, so it can be tested on its own.

import CoreGraphics

enum FrameFinder {
    /// The frame closest to `crop` from the inside, in the picture's pixels (origin top-left),
    /// or nil when there is none.
    static func find(in image: CGImage, inside crop: CGRect) -> CGRect? {
        let W0 = CGFloat(image.width), H0 = CGFloat(image.height)
        let k = min(1, 1000 / max(W0, H0))                        // working scale
        let w = max(8, Int((W0 * k).rounded())), h = max(8, Int((H0 * k).rounded()))
        guard let px = rgba(image, w, h) else { return nil }
        let c = CGRect(x: crop.minX * k, y: crop.minY * k, width: crop.width * k, height: crop.height * k)
            .intersection(CGRect(x: 0, y: 0, width: w, height: h))
        guard c.width >= 24, c.height >= 24 else { return nil }
        let cx0 = Int(c.minX), cx1 = Int(c.maxX), cy0 = Int(c.minY), cy1 = Int(c.maxY)

        // Edge maps. eh[y*w+x]: step between rows y-1 and y; ev: between columns x-1 and x.
        func diff(_ a: Int, _ b: Int) -> Int {
            max(abs(Int(px[a]) - Int(px[b])), abs(Int(px[a+1]) - Int(px[b+1])), abs(Int(px[a+2]) - Int(px[b+2])))
        }
        let T = 22
        var eh = [Bool](repeating: false, count: w * h), ev = eh
        for y in 1..<h { for x in 0..<w {
            let i = (y * w + x) * 4
            if diff(i, i - w * 4) > T { eh[y * w + x] = true }
        } }
        for y in 0..<h { for x in 1..<w {
            let i = (y * w + x) * 4
            if diff(i, i - 4) > T { ev[y * w + x] = true }
        } }
        // A step can fall one row/column either side (antialiasing): look at ±1.
        func hEdge(_ x: Int, _ y: Int) -> Bool { (max(1, y - 1)...min(h - 1, y + 1)).contains { eh[$0 * w + x] } }
        func vEdge(_ x: Int, _ y: Int) -> Bool { (max(1, x - 1)...min(w - 1, x + 1)).contains { ev[y * w + $0] } }

        // Horizontal segments inside the crop: long runs with small gaps.
        struct Seg { let y: Int; let x0: Int; let x1: Int }
        let minLen = max(24, Int(c.width * 0.15)), gap = 8
        var segs: [Seg] = []
        for y in (cy0 + 1)..<max(cy0 + 2, cy1) {
            var start = -1, lastHit = -1
            for x in cx0..<cx1 {
                if eh[y * w + x] {
                    if start < 0 { start = x }
                    lastHit = x
                } else if start >= 0 && x - lastHit > gap {
                    if lastHit - start >= minLen { segs.append(Seg(y: y, x0: start, x1: lastHit)) }
                    start = -1
                }
            }
            if start >= 0 && lastHit - start >= minLen { segs.append(Seg(y: y, x0: start, x1: lastHit)) }
        }
        // Keep one segment per edge: drop ones right next to a longer one.
        segs.sort { ($0.x1 - $0.x0) > ($1.x1 - $1.x0) }
        var kept: [Seg] = []
        for s in segs where !kept.contains(where: { abs($0.y - s.y) <= 2 && $0.x0 <= s.x0 + 6 && $0.x1 >= s.x1 - 6 }) {
            kept.append(s)
            if kept.count >= 120 { break }
        }

        // Fraction of a vertical line x over rows y0..<y1 that is edge.
        func vCoverage(_ x: Int, _ y0: Int, _ y1: Int) -> Double {
            guard y1 > y0, x > 0, x < w else { return 0 }
            var n = 0
            for y in y0..<y1 where vEdge(x, y) { n += 1 }
            return Double(n) / Double(y1 - y0)
        }
        func hCoverage(_ y: Int, _ x0: Int, _ x1: Int) -> Double {
            guard x1 > x0, y > 0, y < h else { return 0 }
            var n = 0
            for x in x0..<x1 where hEdge(x, y) { n += 1 }
            return Double(n) / Double(x1 - x0)
        }

        var best: (rect: CGRect, area: Int)? = nil
        let corner = 18                         // room for rounded corners, in working pixels
        let minH = max(16, minLen / 2)
        // Each long edge is tried as the top (looking down for a matching bottom row) and as the
        // bottom (looking up). The other side only has to be mostly edge over the same span, so
        // it may be broken by gaps or things drawn across it.
        for seg in kept {
            let span0 = seg.x0 + min(corner, (seg.x1 - seg.x0) / 4), span1 = seg.x1 - min(corner, (seg.x1 - seg.x0) / 4)
            for dir in [1, -1] {
                var y = seg.y + dir * minH
                while (dir == 1 ? y < cy1 : y > cy0) {
                    defer { y += dir }
                    guard hCoverage(y, span0, span1) >= 0.7 else { continue }
                    let y0 = min(seg.y, y), y1 = max(seg.y, y)
                    let inner0 = y0 + min(corner, (y1 - y0) / 4), inner1 = y1 - min(corner, (y1 - y0) / 4)
                    // The side columns near the ends (corners may be rounded).
                    func bestColumn(_ around: Int, _ lo: Int, _ hi: Int) -> (Int, Double) {
                        var bx = around, bc = 0.0
                        for x in max(1, around + lo)...max(1, min(w - 1, around + hi)) {
                            let cov = vCoverage(x, inner0, inner1)
                            if cov > bc { bc = cov; bx = x }
                        }
                        return (bx, bc)
                    }
                    let (lx, lc) = bestColumn(seg.x0, -corner, 4)
                    let (rx, rc) = bestColumn(seg.x1 + 1, -4, corner)
                    guard lc >= 0.7, rc >= 0.7, rx - lx >= minLen else { continue }
                    guard hCoverage(y0, lx + corner, rx - corner) >= 0.7,
                          hCoverage(y1, lx + corner, rx - corner) >= 0.7 else { continue }
                    let r = CGRect(x: lx, y: y0, width: rx - lx, height: y1 - y0)
                    // Inside the crop, and not (almost) the crop itself.
                    let inside = r.minX >= c.minX - 1 && r.minY >= c.minY - 1 && r.maxX <= c.maxX + 1 && r.maxY <= c.maxY + 1
                    let same = abs(r.minX - c.minX) <= 3 && abs(r.minY - c.minY) <= 3
                        && abs(r.maxX - c.maxX) <= 3 && abs(r.maxY - c.maxY) <= 3
                    guard inside, !same else { continue }
                    let area = (rx - lx) * (y1 - y0)
                    if best == nil || area > best!.area { best = (r, area) }
                }
            }
        }
        guard let found = best?.rect else { return nil }
        // Back to full-size pixels, then each side snapped to the exact edge at full resolution
        // (the search above ran on a reduced copy, so it can be a pixel or two off).
        var r = CGRect(x: found.minX / k, y: found.minY / k, width: found.width / k, height: found.height / k)
        if k < 1, let full = rgba(image, image.width, image.height) { r = refine(r, full, image.width, image.height, slack: Int(ceil(2 / k)) + 1) }
        r = r.integral.intersection(crop)
        return r.width >= 8 && r.height >= 8 ? r : nil
    }

    /// Moves each side of `r` (within ±slack px) to the row/column with the strongest edge along it.
    private static func refine(_ r: CGRect, _ px: [UInt8], _ w: Int, _ h: Int, slack: Int) -> CGRect {
        func diff(_ a: Int, _ b: Int) -> Int {
            max(abs(Int(px[a]) - Int(px[b])), abs(Int(px[a+1]) - Int(px[b+1])), abs(Int(px[a+2]) - Int(px[b+2])))
        }
        let x0 = Int(r.minX.rounded()), x1 = Int(r.maxX.rounded()), y0 = Int(r.minY.rounded()), y1 = Int(r.maxY.rounded())
        let insetX = max(2, (x1 - x0) / 8), insetY = max(2, (y1 - y0) / 8)      // away from rounded corners
        func rowScore(_ y: Int) -> Int {          // step between rows y-1 and y
            guard y > 0, y < h else { return -1 }
            var s = 0
            for x in stride(from: max(0, x0 + insetX), to: min(w, x1 - insetX), by: 1) { s += diff((y * w + x) * 4, ((y - 1) * w + x) * 4) }
            return s
        }
        func colScore(_ x: Int) -> Int {          // step between columns x-1 and x
            guard x > 0, x < w else { return -1 }
            var s = 0
            for y in stride(from: max(0, y0 + insetY), to: min(h, y1 - insetY), by: 1) { s += diff((y * w + x) * 4, (y * w + x - 1) * 4) }
            return s
        }
        func best(_ c: Int, _ score: (Int) -> Int) -> Int {
            var bv = c, bs = score(c)
            for v in (c - slack)...(c + slack) where score(v) > bs { bs = score(v); bv = v }
            return bv
        }
        let top = best(y0, rowScore), bottom = best(y1, rowScore)
        let left = best(x0, colScore), right = best(x1, colScore)
        guard right - left >= 8, bottom - top >= 8 else { return r }
        return CGRect(x: left, y: top, width: right - left, height: bottom - top)
    }

    private static func rgba(_ image: CGImage, _ w: Int, _ h: Int) -> [UInt8]? {
        var buf = [UInt8](repeating: 0, count: w * h * 4)
        let ok = buf.withUnsafeMutableBytes { raw -> Bool in
            guard let ctx = CGContext(data: raw.baseAddress, width: w, height: h, bitsPerComponent: 8,
                                      bytesPerRow: w * 4, space: CGColorSpace(name: CGColorSpace.sRGB)!,
                                      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return false }
            ctx.interpolationQuality = .medium
            ctx.draw(image, in: CGRect(x: 0, y: 0, width: w, height: h))   // row 0 of buf = top
            return true
        }
        return ok ? buf : nil
    }
}

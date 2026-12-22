// Draws an SVG as real vector paths into a CGContext (a PDF/AI page or a bitmap).
// Made for the SVGs Adobe Fresco embeds in PSDs for its vector layers: filled <path>s using
// M/C/Z, hex colours, fill-opacity, CSS classes. Also handles the common basics other tools
// write (groups, transforms, rect/circle/ellipse/line/polyline/polygon, strokes, all path
// commands; elliptical arcs are drawn as straight segments). Not supported: gradients, patterns,
// masks, filters, text, images — such elements are skipped.

import Foundation
import CoreGraphics

final class SVGArt: NSObject, XMLParserDelegate {
    /// The SVG's own coordinate box (viewBox), which the caller maps onto the canvas.
    private(set) var viewBox = CGRect(x: 0, y: 0, width: 0, height: 0)
    private(set) var pathCount = 0

    private enum Op {
        case shape(CGPath, fill: CGColor?, rule: CGPathFillRule, stroke: CGColor?, style: Stroke)
        case beginGroup(alpha: CGFloat), endGroup
    }
    private struct Stroke { var width: CGFloat = 1, cap = CGLineCap.butt, join = CGLineJoin.miter, miter: CGFloat = 4 }
    private struct Style {
        var fill: CGColor? = CGColor(srgbRed: 0, green: 0, blue: 0, alpha: 1)
        var fillOpacity: CGFloat = 1, rule = CGPathFillRule.winding
        var stroke: CGColor? = nil, strokeOpacity: CGFloat = 1, strokeStyle = Stroke()
        var transform = CGAffineTransform.identity
    }

    private var ops: [Op] = []
    private var stack: [(style: Style, group: Bool)] = [(Style(), false)]
    private var classes: [String: [String: String]] = [:]
    private var inStyle = false, styleText = ""
    private var rootOpacity: CGFloat = 1, sawRoot = false, skipDepth = 0

    init(data: Data) throws {
        super.init()
        let parser = XMLParser(data: data)
        parser.delegate = self
        guard parser.parse(), sawRoot else {
            throw NSError(domain: "SVGArt", code: 1, userInfo: [NSLocalizedDescriptionKey: "Couldn't read the vector layer (SVG)"])
        }
    }

    /// Draws in SVG user units (viewBox coordinates, y down). The caller sets up the transform.
    func draw(in ctx: CGContext) {
        ctx.saveGState()
        if rootOpacity < 1 { ctx.setAlpha(rootOpacity); ctx.beginTransparencyLayer(auxiliaryInfo: nil) }
        for op in ops {
            switch op {
            case .beginGroup(let a):
                ctx.saveGState(); ctx.setAlpha(a); ctx.beginTransparencyLayer(auxiliaryInfo: nil)
            case .endGroup:
                ctx.endTransparencyLayer(); ctx.restoreGState()
            case .shape(let path, let fill, let rule, let stroke, let s):
                if let fill {
                    ctx.addPath(path); ctx.setFillColor(fill); ctx.fillPath(using: rule)
                }
                if let stroke, s.width > 0 {
                    ctx.addPath(path); ctx.setStrokeColor(stroke); ctx.setLineWidth(s.width)
                    ctx.setLineCap(s.cap); ctx.setLineJoin(s.join); ctx.setMiterLimit(s.miter)
                    ctx.strokePath()
                }
            }
        }
        if rootOpacity < 1 { ctx.endTransparencyLayer() }
        ctx.restoreGState()
    }

    // MARK: - XML

    func parser(_ parser: XMLParser, didStartElement name: String, namespaceURI: String?,
                qualifiedName: String?, attributes a: [String: String]) {
        let tag = name.split(separator: ":").last.map(String.init) ?? name
        if skipDepth > 0 { skipDepth += 1; return }
        switch tag {
        case "svg" where !sawRoot:
            sawRoot = true
            let vb = (a["viewBox"] ?? "").split(whereSeparator: { $0 == " " || $0 == "," }).compactMap { Double($0) }
            if vb.count == 4 { viewBox = CGRect(x: vb[0], y: vb[1], width: vb[2], height: vb[3]) }
            else { viewBox = CGRect(x: 0, y: 0, width: length(a["width"]) ?? 0, height: length(a["height"]) ?? 0) }
            rootOpacity = CGFloat(Double(a["opacity"] ?? "") ?? 1)
            stack.append((style(for: a, inheriting: stack.last!.style), false))
        case "style":
            inStyle = true; styleText = ""
            stack.append((stack.last!.style, false))
        case "g", "svg", "a":
            let s = style(for: a, inheriting: stack.last!.style)
            let opacity = CGFloat(Double(prop("opacity", a) ?? "") ?? 1)
            let group = opacity < 1
            if group { ops.append(.beginGroup(alpha: opacity)) }
            stack.append((s, group))
        case "path", "rect", "circle", "ellipse", "line", "polyline", "polygon":
            var s = style(for: a, inheriting: stack.last!.style)
            let opacity = CGFloat(Double(prop("opacity", a) ?? "") ?? 1)
            if let p = shape(tag, a) {
                var t = s.transform
                if let path = p.copy(using: &t) {
                    s.fillOpacity *= opacity; s.strokeOpacity *= opacity
                    let w = s.strokeStyle.width * scale(of: s.transform)
                    var st = s.strokeStyle; st.width = w
                    ops.append(.shape(path, fill: s.fill.map { $0.copy(alpha: $0.alpha * s.fillOpacity)! },
                                      rule: s.rule,
                                      stroke: s.stroke.map { $0.copy(alpha: $0.alpha * s.strokeOpacity)! }, style: st))
                    pathCount += 1
                }
            }
            stack.append((s, false))
        case "defs", "linearGradient", "radialGradient", "pattern", "mask", "clipPath", "filter",
             "text", "image", "symbol", "metadata", "title", "desc":
            skipDepth = 1
        default:
            stack.append((stack.last!.style, false))
        }
    }

    func parser(_ parser: XMLParser, didEndElement name: String, namespaceURI: String?, qualifiedName: String?) {
        if skipDepth > 0 { skipDepth -= 1; return }
        if inStyle { inStyle = false; parseCSS(styleText) }
        if stack.count > 1, stack.removeLast().group { ops.append(.endGroup) }
    }

    func parser(_ parser: XMLParser, foundCharacters string: String) { if inStyle { styleText += string } }
    func parser(_ parser: XMLParser, foundCDATA data: Data) { if inStyle { styleText += String(decoding: data, as: UTF8.self) } }

    // MARK: - Styles

    private func parseCSS(_ css: String) {
        let scanner = Scanner(string: css)
        while !scanner.isAtEnd {
            guard let sel = scanner.scanUpToString("{"), scanner.scanString("{") != nil,
                  let body = scanner.scanUpToString("}") else { break }
            _ = scanner.scanString("}")
            let decls = declarations(body)
            for s in sel.split(separator: ",") {
                let name = s.trimmingCharacters(in: .whitespacesAndNewlines)
                if name.hasPrefix(".") { classes[String(name.dropFirst()), default: [:]].merge(decls) { $1 } }
            }
        }
    }

    private func declarations(_ text: String) -> [String: String] {
        var out: [String: String] = [:]
        for part in text.split(separator: ";") {
            let kv = part.split(separator: ":", maxSplits: 1)
            if kv.count == 2 {
                out[kv[0].trimmingCharacters(in: .whitespacesAndNewlines)] = kv[1].trimmingCharacters(in: .whitespacesAndNewlines)
            }
        }
        return out
    }

    /// Value of a property: inline style beats class beats attribute.
    private func prop(_ key: String, _ a: [String: String]) -> String? {
        if let st = a["style"], let v = declarations(st)[key] { return v }
        for c in (a["class"] ?? "").split(separator: " ") { if let v = classes[String(c)]?[key] { return v } }
        return a[key]
    }

    private func style(for a: [String: String], inheriting parent: Style) -> Style {
        var s = parent
        if let t = a["transform"] { s.transform = parseTransform(t).concatenating(parent.transform) }
        if let v = prop("fill", a) { s.fill = color(v) }
        if let v = prop("fill-opacity", a), let d = Double(v) { s.fillOpacity = CGFloat(d) }
        if let v = prop("fill-rule", a) { s.rule = v == "evenodd" ? .evenOdd : .winding }
        if let v = prop("stroke", a) { s.stroke = color(v) }
        if let v = prop("stroke-opacity", a), let d = Double(v) { s.strokeOpacity = CGFloat(d) }
        if let v = prop("stroke-width", a), let d = length(v) { s.strokeStyle.width = CGFloat(d) }
        if let v = prop("stroke-linecap", a) { s.strokeStyle.cap = v == "round" ? .round : v == "square" ? .square : .butt }
        if let v = prop("stroke-linejoin", a) { s.strokeStyle.join = v == "round" ? .round : v == "bevel" ? .bevel : .miter }
        if let v = prop("stroke-miterlimit", a), let d = Double(v) { s.strokeStyle.miter = CGFloat(d) }
        return s
    }

    private func color(_ v: String) -> CGColor? {
        let s = v.trimmingCharacters(in: .whitespaces).lowercased()
        if s == "none" || s.hasPrefix("url(") { return nil }
        if s.hasPrefix("#") {
            var hex = String(s.dropFirst())
            if hex.count == 3 { hex = hex.map { "\($0)\($0)" }.joined() }
            guard hex.count == 6, let n = UInt32(hex, radix: 16) else { return nil }
            return CGColor(srgbRed: CGFloat(n >> 16 & 255) / 255, green: CGFloat(n >> 8 & 255) / 255,
                           blue: CGFloat(n & 255) / 255, alpha: 1)
        }
        if s.hasPrefix("rgb") {
            let nums = s.drop { $0 != "(" }.dropFirst().split(whereSeparator: { ",) ".contains($0) })
            let v = nums.compactMap { part -> CGFloat? in
                part.hasSuffix("%") ? Double(part.dropLast()).map { CGFloat($0 / 100) } : Double(part).map { CGFloat($0 / 255) }
            }
            if v.count >= 3 { return CGColor(srgbRed: v[0], green: v[1], blue: v[2], alpha: v.count > 3 ? v[3] * 255 : 1) }
            return nil
        }
        let named: [String: (CGFloat, CGFloat, CGFloat)] = ["black": (0, 0, 0), "white": (1, 1, 1), "red": (1, 0, 0),
            "green": (0, 0.5, 0), "blue": (0, 0, 1), "gray": (0.5, 0.5, 0.5), "grey": (0.5, 0.5, 0.5), "yellow": (1, 1, 0)]
        if let c = named[s] { return CGColor(srgbRed: c.0, green: c.1, blue: c.2, alpha: 1) }
        return CGColor(srgbRed: 0, green: 0, blue: 0, alpha: 1)
    }

    private func length(_ v: String?) -> Double? {
        guard let v else { return nil }
        return Double(v.trimmingCharacters(in: .whitespaces).trimmingCharacters(in: CharacterSet.letters))
    }

    private func scale(of t: CGAffineTransform) -> CGFloat { sqrt(abs(t.a * t.d - t.b * t.c)) }

    private func parseTransform(_ text: String) -> CGAffineTransform {
        var result = CGAffineTransform.identity
        let scanner = Scanner(string: text)
        while !scanner.isAtEnd {
            guard let name = scanner.scanUpToString("("), scanner.scanString("(") != nil,
                  let args = scanner.scanUpToString(")") else { break }
            _ = scanner.scanString(")")
            let n = numbers(args).map { CGFloat($0) }
            var t = CGAffineTransform.identity
            switch name.trimmingCharacters(in: CharacterSet(charactersIn: " ,\n\t")) {
            case "matrix" where n.count == 6: t = CGAffineTransform(a: n[0], b: n[1], c: n[2], d: n[3], tx: n[4], ty: n[5])
            case "translate" where n.count >= 1: t = CGAffineTransform(translationX: n[0], y: n.count > 1 ? n[1] : 0)
            case "scale" where n.count >= 1: t = CGAffineTransform(scaleX: n[0], y: n.count > 1 ? n[1] : n[0])
            case "rotate" where n.count >= 1:
                let r = n[0] * .pi / 180
                t = n.count == 3 ? CGAffineTransform(translationX: n[1], y: n[2]).rotated(by: r).translatedBy(x: -n[1], y: -n[2])
                                 : CGAffineTransform(rotationAngle: r)
            default: break
            }
            result = t.concatenating(result)
        }
        return result
    }

    // MARK: - Shapes

    private func shape(_ tag: String, _ a: [String: String]) -> CGPath? {
        func n(_ k: String) -> CGFloat { CGFloat(length(a[k]) ?? 0) }
        let p = CGMutablePath()
        switch tag {
        case "path": return pathData(a["d"] ?? "")
        case "rect":
            let r = CGRect(x: n("x"), y: n("y"), width: n("width"), height: n("height"))
            guard r.width > 0, r.height > 0 else { return nil }
            let rx = a["rx"] != nil ? n("rx") : n("ry"), ry = a["ry"] != nil ? n("ry") : rx
            p.addRoundedRect(in: r, cornerWidth: min(rx, r.width / 2), cornerHeight: min(ry, r.height / 2))
        case "circle": p.addEllipse(in: CGRect(x: n("cx") - n("r"), y: n("cy") - n("r"), width: 2 * n("r"), height: 2 * n("r")))
        case "ellipse": p.addEllipse(in: CGRect(x: n("cx") - n("rx"), y: n("cy") - n("ry"), width: 2 * n("rx"), height: 2 * n("ry")))
        case "line": p.move(to: CGPoint(x: n("x1"), y: n("y1"))); p.addLine(to: CGPoint(x: n("x2"), y: n("y2")))
        default:
            let v = numbers(a["points"] ?? "")
            guard v.count >= 4 else { return nil }
            p.move(to: CGPoint(x: v[0], y: v[1]))
            for i in stride(from: 2, to: v.count - 1, by: 2) { p.addLine(to: CGPoint(x: v[i], y: v[i + 1])) }
            if tag == "polygon" { p.closeSubpath() }
        }
        return p
    }

    private func numbers(_ s: String) -> [Double] {
        var out: [Double] = [], i = s.utf8.startIndex
        let u = s.utf8
        while i < u.endIndex {
            if let (v, next) = number(u, i) { out.append(v); i = next } else { i = u.index(after: i) }
        }
        return out
    }

    /// Reads one number starting at i (skipping separators); handles "1.5.5" and "1e-3".
    private func number(_ u: String.UTF8View, _ start: String.UTF8View.Index) -> (Double, String.UTF8View.Index)? {
        var i = start
        while i < u.endIndex, [32, 44, 9, 10, 13].contains(u[i]) { i = u.index(after: i) }
        let s = i
        if i < u.endIndex, u[i] == 43 || u[i] == 45 { i = u.index(after: i) }
        var digits = false, dot = false
        while i < u.endIndex {
            let c = u[i]
            if c >= 48 && c <= 57 { digits = true }
            else if c == 46 && !dot { dot = true }
            else if (c == 101 || c == 69) && digits {
                let n = u.index(after: i)
                if n < u.endIndex, u[n] == 45 || u[n] == 43 || (u[n] >= 48 && u[n] <= 57) {
                    i = u[n] == 45 || u[n] == 43 ? u.index(after: n) : n
                    while i < u.endIndex, u[i] >= 48 && u[i] <= 57 { i = u.index(after: i) }
                }
                break
            } else { break }
            i = u.index(after: i)
        }
        guard digits, let v = Double(String(decoding: u[s..<i], as: UTF8.self)) else { return nil }
        return (v, i)
    }

    private func pathData(_ d: String) -> CGPath? {
        let p = CGMutablePath()
        let u = d.utf8
        var i = u.startIndex
        var cmd: UInt8 = 0
        var cur = CGPoint.zero, start = CGPoint.zero, lastCtrl: CGPoint? = nil, lastQ: CGPoint? = nil
        func next() -> CGFloat? {
            guard let (v, n) = number(u, i) else { return nil }
            i = n; return CGFloat(v)
        }
        while true {
            while i < u.endIndex, [32, 44, 9, 10, 13].contains(u[i]) { i = u.index(after: i) }
            guard i < u.endIndex else { return p.isEmpty ? nil : p }
            let c = u[i]
            if (c >= 65 && c <= 90) || (c >= 97 && c <= 122) { cmd = c; i = u.index(after: i) }
            else if cmd == 0 { return p.isEmpty ? nil : p }
            let rel = cmd >= 97
            let base = rel ? cur : .zero
            func pt() -> CGPoint? { guard let x = next(), let y = next() else { return nil }; return CGPoint(x: base.x + x, y: base.y + y) }
            switch cmd | 0x20 {
            case 109: // m
                guard let q = pt() else { return p.isEmpty ? nil : p }
                p.move(to: q); cur = q; start = q; lastCtrl = nil; lastQ = nil
                cmd = rel ? 108 : 76                         // further pairs are line-tos
            case 108: guard let q = pt() else { return p.isEmpty ? nil : p }; if p.isEmpty { p.move(to: cur) }; p.addLine(to: q); cur = q; lastCtrl = nil; lastQ = nil
            case 104: guard let x = next() else { return p.isEmpty ? nil : p }; let q = CGPoint(x: (rel ? cur.x : 0) + x, y: cur.y); p.addLine(to: q); cur = q; lastCtrl = nil; lastQ = nil
            case 118: guard let y = next() else { return p.isEmpty ? nil : p }; let q = CGPoint(x: cur.x, y: (rel ? cur.y : 0) + y); p.addLine(to: q); cur = q; lastCtrl = nil; lastQ = nil
            case 99:  // c
                guard let c1 = pt(), let c2 = pt(), let q = pt() else { return p.isEmpty ? nil : p }
                p.addCurve(to: q, control1: c1, control2: c2); cur = q; lastCtrl = c2; lastQ = nil
            case 115: // s
                guard let c2 = pt(), let q = pt() else { return p.isEmpty ? nil : p }
                let c1 = lastCtrl.map { CGPoint(x: 2 * cur.x - $0.x, y: 2 * cur.y - $0.y) } ?? cur
                p.addCurve(to: q, control1: c1, control2: c2); cur = q; lastCtrl = c2; lastQ = nil
            case 113: // q
                guard let c1 = pt(), let q = pt() else { return p.isEmpty ? nil : p }
                p.addQuadCurve(to: q, control: c1); cur = q; lastQ = c1; lastCtrl = nil
            case 116: // t
                guard let q = pt() else { return p.isEmpty ? nil : p }
                let c1 = lastQ.map { CGPoint(x: 2 * cur.x - $0.x, y: 2 * cur.y - $0.y) } ?? cur
                p.addQuadCurve(to: q, control: c1); cur = q; lastQ = c1; lastCtrl = nil
            case 97:  // a: drawn as a straight segment to the end point
                guard next() != nil, next() != nil, next() != nil, next() != nil, next() != nil, let q = pt() else { return p.isEmpty ? nil : p }
                p.addLine(to: q); cur = q; lastCtrl = nil; lastQ = nil
            case 122: // z
                p.closeSubpath(); cur = start; lastCtrl = nil; lastQ = nil
                cmd = 0                                      // numbers after Z need a new command
                continue
            default: return p.isEmpty ? nil : p
            }
        }
        return p.isEmpty ? nil : p
    }
}

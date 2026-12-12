// Mug Synth icon (docs/icon/mug-icon.png = option K1b): a keyboard with a 1970s hint, same family frame and colours. 1024 x 1024.
//   swiftc -O make_icon.swift -o make_icon && ./make_icon K1b mug-icon.png   (K1, K1a, K2, K3: the other drafts)
import AppKit
let size = 1024
let cs = CGColorSpace(name: CGColorSpace.sRGB)!
let ctx = CGContext(data: nil, width: size, height: size, bitsPerComponent: 8, bytesPerRow: 0, space: cs,
                    bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
func col(_ hex: UInt32, _ a: CGFloat = 1) -> CGColor {
    CGColor(colorSpace: cs, components: [CGFloat((hex >> 16) & 255) / 255, CGFloat((hex >> 8) & 255) / 255, CGFloat(hex & 255) / 255, a])!
}
let edge = col(0x2f3c63), face = col(0x141c33), cyan = col(0x74ddff), amber = col(0xe8bf5a)
let orange = col(0xe0863a), rust = col(0xc2502e)
let cream = col(0xf0e5c9), creamLip = col(0xd6c69f), ink = col(0x0b1022), blackTop = col(0x27324f)
let walnut = col(0x75452a), walnutDark = col(0x553019), walnutLight = col(0x93603a)
let panel = col(0x1d2745)
ctx.translateBy(x: 0, y: CGFloat(size)); ctx.scaleBy(x: 1, y: -1)
let frame = CGRect(x: 92, y: 92, width: 840, height: 840)
ctx.addPath(CGPath(roundedRect: frame, cornerWidth: 196, cornerHeight: 196, transform: nil)); ctx.setFillColor(edge); ctx.fillPath()
let inner = CGPath(roundedRect: frame.insetBy(dx: 9, dy: 9), cornerWidth: 187, cornerHeight: 187, transform: nil)
ctx.addPath(inner); ctx.setFillColor(face); ctx.fillPath()

func fill(_ r: CGRect, _ c: CGColor, _ rad: CGFloat = 0) {
    ctx.addPath(CGPath(roundedRect: r, cornerWidth: min(rad, r.width / 2), cornerHeight: min(rad, r.height / 2), transform: nil))
    ctx.setFillColor(c); ctx.fillPath()
}
func stroke(_ p: CGPath, _ c: CGColor, _ w: CGFloat) {
    ctx.addPath(p); ctx.setStrokeColor(c); ctx.setLineWidth(w); ctx.setLineCap(.round); ctx.setLineJoin(.round); ctx.strokePath()
}
// A keyboard: n white keys in r, black keys where a piano has them (starting on C).
func keyboard(_ r: CGRect, white n: Int, gap: CGFloat = 7) {
    let wk = (r.width + gap) / CGFloat(n)
    for i in 0..<n {
        let k = CGRect(x: r.minX + CGFloat(i) * wk, y: r.minY, width: wk - gap, height: r.height)
        fill(k, cream, 9)
        fill(CGRect(x: k.minX, y: k.maxY - 20, width: k.width, height: 20), creamLip, 9)   // the front lip
        fill(CGRect(x: k.minX, y: k.maxY - 26, width: k.width, height: 8), creamLip)
    }
    let blackAfter: Set<Int> = [0, 1, 3, 4, 5]   // within an octave of 7 white keys
    for i in 0..<(n - 1) where blackAfter.contains(i % 7) {
        let cx = r.minX + CGFloat(i + 1) * wk - gap / 2
        let bw = wk * 0.58, bh = r.height * 0.6
        let b = CGRect(x: cx - bw / 2, y: r.minY - 2, width: bw, height: bh + 2)
        fill(b.insetBy(dx: -gap / 2, dy: 0), face, 8)                        // a dark outline round the black key
        fill(b, ink, 7)
        fill(CGRect(x: b.minX + 6, y: b.maxY - 26, width: b.width - 12, height: 18), blackTop, 5)   // its sloped front
    }
}
// A knob seen from above: a dark skirt with a cream line, an amber cap with a pointer.
func knob(_ c: CGPoint, _ r: CGFloat, angle: CGFloat, cap: CGColor = amber, tick: CGColor = edge) {
    ctx.addEllipse(in: CGRect(x: c.x - r, y: c.y - r, width: 2 * r, height: 2 * r)); ctx.setFillColor(ink); ctx.fillPath()
    for t in stride(from: -135.0, through: 135.0, by: 45.0) {          // scale ticks
        let a = CGFloat(t) * .pi / 180
        let p = CGMutablePath()
        p.move(to: CGPoint(x: c.x + sin(a) * (r + 9), y: c.y - cos(a) * (r + 9)))
        p.addLine(to: CGPoint(x: c.x + sin(a) * (r + 17), y: c.y - cos(a) * (r + 17)))
        stroke(p, tick, 5)
    }
    let cr = r * 0.62
    ctx.addEllipse(in: CGRect(x: c.x - cr, y: c.y - cr, width: 2 * cr, height: 2 * cr)); ctx.setFillColor(cap); ctx.fillPath()
    let a = angle * .pi / 180
    let p = CGMutablePath()
    p.move(to: CGPoint(x: c.x + sin(a) * cr * 0.25, y: c.y - cos(a) * cr * 0.25))
    p.addLine(to: CGPoint(x: c.x + sin(a) * (r - 6), y: c.y - cos(a) * (r - 6)))
    stroke(p, ink, 8)
}
// A walnut end-cheek with grain.
func cheek(_ r: CGRect, seed: Int) {
    fill(r, walnut, 16)
    ctx.saveGState()
    ctx.addPath(CGPath(roundedRect: r, cornerWidth: 16, cornerHeight: 16, transform: nil)); ctx.clip()
    var s = UInt32(seed * 7919 + 13)
    func rnd() -> CGFloat { s = s &* 1664525 &+ 1013904223; return CGFloat(s >> 8) / CGFloat(1 << 24) }
    let lines = 5
    for i in 0..<lines {
        let x0 = r.minX + (CGFloat(i) + 0.5) * r.width / CGFloat(lines) + (rnd() - 0.5) * 6
        let p = CGMutablePath(); p.move(to: CGPoint(x: x0, y: r.minY - 10))
        var y = r.minY - 10, x = x0
        while y < r.maxY + 10 {
            y += 40; x = x0 + sin(y / 55 + CGFloat(i) * 1.7) * 5 + (rnd() - 0.5) * 3
            p.addLine(to: CGPoint(x: x, y: y))
        }
        stroke(p, i % 2 == 0 ? walnutDark : walnutLight, i % 2 == 0 ? 4 : 3)
    }
    ctx.restoreGState()
    fill(CGRect(x: r.minX + 6, y: r.minY + 6, width: 6, height: r.height - 12), walnutLight, 3)   // a lit edge
}
// Three 1970s stripes (amber, orange, rust).
func stripes(_ x0: CGFloat, _ x1: CGFloat, _ y: CGFloat, _ h: CGFloat, _ gap: CGFloat) {
    for (i, c) in [amber, orange, rust].enumerated() { fill(CGRect(x: x0, y: y + CGFloat(i) * (h + gap), width: x1 - x0, height: h), c, h / 2) }
}

switch CommandLine.arguments[1] {
case "K1", "K1a", "K1b":   // a little 70s synth: walnut cheeks, a panel with knobs and stripes, a keyboard
    let v = CommandLine.arguments[1]
    let body = CGRect(x: 176, y: 272, width: 672, height: 480)
    if v == "K1b" {   // a walnut back rail joining the cheeks behind the panel: the case reads as one box
        // grain along the rail: draw a cheek turned on its side
        ctx.saveGState()
        ctx.translateBy(x: body.minX, y: body.minY + 36); ctx.rotate(by: -.pi / 2)
        cheek(CGRect(x: 0, y: 0, width: 40, height: body.width), seed: 3)
        ctx.restoreGState()
    }
    cheek(CGRect(x: body.minX, y: body.minY, width: 58, height: body.height), seed: 1)
    cheek(CGRect(x: body.maxX - 58, y: body.minY, width: 58, height: body.height), seed: 2)
    let mid = CGRect(x: body.minX + 66, y: body.minY, width: body.width - 132, height: body.height)
    let top = v == "K1b" ? mid.minY + 30 : mid.minY
    if v == "K1" { fill(CGRect(x: mid.minX, y: mid.minY, width: mid.width, height: 196), panel, 14) }
    else {   // a lighter panel with a lit rim, so it weighs as much as the keys
        fill(CGRect(x: mid.minX, y: top, width: mid.width, height: mid.minY + 196 - top), col(0x3d4c7c), 14)
        fill(CGRect(x: mid.minX + 5, y: top + 5, width: mid.width - 10, height: mid.minY + 196 - top - 10), col(0x2b385f), 11)
    }
    for (i, a) in [CGFloat(-60), 30, -10, 90].enumerated() {
        knob(CGPoint(x: mid.minX + 70 + CGFloat(i) * 128, y: mid.minY + 78), 36, angle: a, cap: i == 3 ? cyan : amber, tick: v == "K1" ? edge : col(0x7d8bb8))
    }
    stripes(mid.minX + 26, mid.maxX - 26, mid.minY + 144, 11, 6)
    fill(CGRect(x: mid.minX, y: mid.minY + 210, width: mid.width, height: mid.height - 210), ink, 12)
    keyboard(CGRect(x: mid.minX + 10, y: mid.minY + 218, width: mid.width - 20, height: mid.height - 228), white: 9)
case "K2":   // a 70s sunset rainbow rising behind a keyboard
    ctx.saveGState(); ctx.addPath(inner); ctx.clip()
    let c = CGPoint(x: 512, y: 600)
    for (i, cc) in [rust, orange, amber, cyan].enumerated() {
        let p = CGMutablePath()
        p.addArc(center: c, radius: 290 - CGFloat(i) * 46, startAngle: .pi, endAngle: 0, clockwise: false)
        ctx.addPath(p); ctx.setStrokeColor(cc); ctx.setLineWidth(47); ctx.setLineCap(.butt); ctx.strokePath()
    }
    ctx.restoreGState()
    let kb = CGRect(x: 172, y: 560, width: 680, height: 250)
    fill(kb.insetBy(dx: -12, dy: -12), ink, 22)
    fill(CGRect(x: kb.minX - 12, y: kb.minY - 12, width: kb.width + 24, height: 26), walnut, 12)   // walnut key slip
    fill(CGRect(x: kb.minX - 12, y: kb.minY + 6, width: kb.width + 24, height: 8), walnutDark)
    keyboard(CGRect(x: kb.minX, y: kb.minY + 20, width: kb.width, height: kb.height - 20), white: 10)
case "K3":   // the keyboard large, low on the icon, a walnut back with stripes and two wheels
    let kb = CGRect(x: 168, y: 470, width: 688, height: 300)
    fill(CGRect(x: 150, y: 250, width: 724, height: 540), walnut, 40)
    ctx.saveGState()
    ctx.addPath(CGPath(roundedRect: CGRect(x: 150, y: 250, width: 724, height: 540), cornerWidth: 40, cornerHeight: 40, transform: nil)); ctx.clip()
    for i in 0..<9 {                                             // grain, running along the case
        let y0 = 270 + CGFloat(i) * 24
        let p = CGMutablePath(); p.move(to: CGPoint(x: 140, y: y0))
        var x: CGFloat = 140
        while x < 890 { x += 40; p.addLine(to: CGPoint(x: x, y: y0 + sin(x / 70 + CGFloat(i)) * 5)) }
        stroke(p, i % 2 == 0 ? walnutDark : walnutLight, i % 2 == 0 ? 4 : 3)
    }
    ctx.restoreGState()
    fill(CGRect(x: 178, y: 282, width: 668, height: 168), panel, 18)
    stripes(210, 640, 314, 18, 9)
    knob(CGPoint(x: 730, y: 352), 44, angle: 40, cap: cyan)
    fill(kb.insetBy(dx: -10, dy: -6), ink, 14)
    let wheels = CGRect(x: kb.minX, y: kb.minY, width: 92, height: kb.height)
    for i in 0..<2 {                                             // pitch and mod wheels
        let w = CGRect(x: wheels.minX + 12 + CGFloat(i) * 40, y: wheels.minY + 40, width: 28, height: wheels.height - 80)
        fill(w, face, 10)
        fill(w.insetBy(dx: 5, dy: 8), i == 0 ? amber : cyan, 8)
        for j in 0..<6 { fill(CGRect(x: w.minX + 5, y: w.minY + 28 + CGFloat(j) * 28, width: w.width - 10, height: 5), ink, 2) }
    }
    keyboard(CGRect(x: kb.minX + 104, y: kb.minY, width: kb.width - 104, height: kb.height), white: 9)
default: break
}
let rep = NSBitmapImageRep(cgImage: ctx.makeImage()!)
try! rep.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: CommandLine.arguments[2]))

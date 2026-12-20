// Mug Synth icon (docs/icon/mug-icon.png = option D, the owner's choice 2026-12-19: a steel synth with two screens, the left
// and the right sound, over the keys), same family frame and colours. 1024 x 1024.
//   swiftc -O make_icon.swift -o make_icon && ./make_icon D mug-icon.png
// Other drafts: A, B, C (steel, 2026-12-19); K1b (walnut, the icon until then), K1, K1a, K2, K3.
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

// ---- steel (2026-12-19)
let steel = col(0x8a94a3), steelHi = col(0xc3cad3), steelLo = col(0x5c6574), steelDark = col(0x39424f), steelDeep = col(0x262d38)
func brushed(_ r: CGRect, _ base: CGColor, _ hi: CGColor, _ lo: CGColor, rad: CGFloat, across: Bool, seed: Int, n: Int) {
    fill(r, base, rad)
    ctx.saveGState()
    ctx.addPath(CGPath(roundedRect: r, cornerWidth: rad, cornerHeight: rad, transform: nil)); ctx.clip()
    var s = UInt32(seed * 7919 + 13)
    func rnd() -> CGFloat { s = s &* 1664525 &+ 1013904223; return CGFloat(s >> 8) / CGFloat(1 << 24) }
    for i in 0..<n {
        let p = CGMutablePath(), L = across ? r.width : r.height
        let t = ((CGFloat(i) + rnd()) / CGFloat(n)) * (across ? r.height : r.width)
        let a = rnd() * L * 0.7, b = a + L * (0.15 + 0.35 * rnd())
        if across { p.move(to: CGPoint(x: r.minX + a, y: r.minY + t)); p.addLine(to: CGPoint(x: r.minX + b, y: r.minY + t)) }
        else { p.move(to: CGPoint(x: r.minX + t, y: r.minY + a)); p.addLine(to: CGPoint(x: r.minX + t, y: r.minY + b)) }
        stroke(p, (i % 2 == 0 ? hi : lo).copy(alpha: 0.55)!, 3)
    }
    ctx.restoreGState()
}
func screw(_ c: CGPoint, _ r: CGFloat, _ deg: CGFloat) {
    ctx.addEllipse(in: CGRect(x: c.x - r - 3, y: c.y - r - 3, width: 2 * r + 6, height: 2 * r + 6)); ctx.setFillColor(steelDeep); ctx.fillPath()
    ctx.addEllipse(in: CGRect(x: c.x - r, y: c.y - r, width: 2 * r, height: 2 * r)); ctx.setFillColor(steelHi); ctx.fillPath()
    let a = deg * .pi / 180, p = CGMutablePath()
    p.move(to: CGPoint(x: c.x - cos(a) * r * 0.65, y: c.y - sin(a) * r * 0.65)); p.addLine(to: CGPoint(x: c.x + cos(a) * r * 0.65, y: c.y + sin(a) * r * 0.65))
    stroke(p, steelDeep, r * 0.42)
}
func screen(_ r: CGRect, _ c: CGColor, _ f: (CGFloat) -> CGFloat) {
    fill(r, steelDeep, 18); fill(r.insetBy(dx: 7, dy: 7), ink, 13)
    let p = CGMutablePath(), w = r.width - 52, h = (r.height - 56) / 2
    for i in 0...120 { let t = CGFloat(i) / 120, q = CGPoint(x: r.minX + 26 + t * w, y: r.midY - f(t) * h); if i == 0 { p.move(to: q) } else { p.addLine(to: q) } }
    ctx.saveGState(); ctx.setShadow(offset: .zero, blur: 16, color: c.copy(alpha: 0.7)!); stroke(p, c, 13); ctx.restoreGState()
}
switch CommandLine.arguments[1] {
case "A":   // today's synth, its case in brushed steel with screws
    let body = CGRect(x: 176, y: 272, width: 672, height: 480)
    brushed(CGRect(x: body.minX, y: body.minY, width: body.width, height: 60), steel, steelHi, steelLo, rad: 16, across: true, seed: 3, n: 8)
    for x in [body.minX, body.maxX - 58] {
        brushed(CGRect(x: x, y: body.minY, width: 58, height: body.height), steel, steelHi, steelLo, rad: 16, across: false, seed: x < 500 ? 1 : 2, n: 12)
        screw(CGPoint(x: x + 29, y: body.minY + 34), 15, x < 500 ? 35 : 120); screw(CGPoint(x: x + 29, y: body.maxY - 34), 15, x < 500 ? 100 : 20)
    }
    let mid = CGRect(x: body.minX + 66, y: body.minY, width: body.width - 132, height: body.height)
    fill(CGRect(x: mid.minX - 8, y: mid.minY + 30, width: mid.width + 16, height: mid.height - 30), face)
    fill(CGRect(x: mid.minX, y: mid.minY + 34, width: mid.width, height: 162), col(0x3d4c7c), 14)
    fill(CGRect(x: mid.minX + 5, y: mid.minY + 39, width: mid.width - 10, height: 152), col(0x2b385f), 11)
    for (i, a) in [CGFloat(-60), 30, -10, 90].enumerated() { knob(CGPoint(x: mid.minX + 78 + CGFloat(i) * 128, y: mid.minY + 90), 34, angle: a, cap: i == 3 ? cyan : amber, tick: col(0x7d8bb8)) }
    stripes(mid.minX + 26, mid.maxX - 26, mid.minY + 144, 11, 6)
    fill(CGRect(x: mid.minX, y: mid.minY + 210, width: mid.width, height: mid.height - 210), ink, 12)
    keyboard(CGRect(x: mid.minX + 10, y: mid.minY + 218, width: mid.width - 20, height: mid.height - 228), white: 9)
case "B":   // one steel box: the new panel itself, dark steel with a screw in each corner, and the keys set into it
    let b = CGRect(x: 164, y: 246, width: 696, height: 532)
    fill(b, steelHi, 34); brushed(b.insetBy(dx: 6, dy: 6), col(0x4d5765), col(0x7c8797), col(0x39424f), rad: 29, across: true, seed: 5, n: 46)
    for (x, y, a) in [(b.minX + 38, b.minY + 38, 35), (b.maxX - 38, b.minY + 38, 120), (b.minX + 38, b.maxY - 38, 100), (b.maxX - 38, b.maxY - 38, 20)] as [(CGFloat, CGFloat, CGFloat)] { screw(CGPoint(x: x, y: y), 16, a) }
    for (i, a) in [CGFloat(-60), 30, 90].enumerated() { knob(CGPoint(x: 512 + CGFloat(i - 1) * 176, y: b.minY + 112), 54, angle: a, cap: i == 2 ? cyan : amber, tick: steelHi) }
    let k = CGRect(x: b.minX + 70, y: b.minY + 216, width: b.width - 140, height: 268)
    fill(k.insetBy(dx: -12, dy: -12), ink, 18); keyboard(k, white: 8, gap: 8)
case "C":   // no case at all: big knobs and stripes over big keys
    for (i, a) in [CGFloat(-60), 30, 90].enumerated() { knob(CGPoint(x: 512 + CGFloat(i - 1) * 214, y: 306), 68, angle: a, cap: i == 2 ? cyan : amber, tick: col(0x7d8bb8)) }
    stripes(170, 854, 424, 18, 9)
    let k = CGRect(x: 170, y: 524, width: 684, height: 282)
    fill(k.insetBy(dx: -12, dy: -12), ink, 20); keyboard(k, white: 7, gap: 9)
case "D":   // the new panel's two screens, left and right, over the keys: Mug is two synths side by side
    let b = CGRect(x: 164, y: 246, width: 696, height: 532)
    fill(b, steelHi, 34); brushed(b.insetBy(dx: 6, dy: 6), col(0x4d5765), col(0x7c8797), col(0x39424f), rad: 29, across: true, seed: 8, n: 46)
    for (x, y, a) in [(b.minX + 30, b.minY + 30, 35), (b.maxX - 30, b.minY + 30, 120), (b.minX + 30, b.maxY - 30, 100), (b.maxX - 30, b.maxY - 30, 20)] as [(CGFloat, CGFloat, CGFloat)] { screw(CGPoint(x: x, y: y), 14, a) }
    let y = b.minY + 54
    screen(CGRect(x: b.minX + 58, y: y, width: 280, height: 158), amber) { t in let u = (t * 2).truncatingRemainder(dividingBy: 1); return t >= 1 ? 1 : u * 2 - 1 }
    screen(CGRect(x: b.maxX - 338, y: y, width: 280, height: 158), cyan) { t in sin(t * 4 * .pi) }
    let k = CGRect(x: b.minX + 70, y: b.minY + 244, width: b.width - 140, height: 240)
    fill(k.insetBy(dx: -12, dy: -12), ink, 18); keyboard(k, white: 8, gap: 8)
default: break
}
let rep = NSBitmapImageRep(cgImage: ctx.makeImage()!)
try! rep.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: CommandLine.arguments[2]))

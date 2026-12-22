// Draws the app icon into an .iconset folder (then `iconutil` makes AppIcon.icns).
//   swift Tools/make_icon.swift [output.iconset]
// Default output: ~/Library/Caches/NY Builds/NirPic/AppIcon.iconset (a relative path also goes
// there, never the current folder). Refuses to write into Google Drive (user's rule, 2026-12-07).
import AppKit

let buildDir = FileManager.default.homeDirectoryForCurrentUser
    .appendingPathComponent("Library/Caches/NY Builds/NirPic", isDirectory: true)
let arg = CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : "AppIcon.iconset"
let out = arg.hasPrefix("/") ? URL(fileURLWithPath: arg) : buildDir.appendingPathComponent(arg)
if out.path.contains("/Library/CloudStorage/") || out.path.contains("/Google Drive/") {
    FileHandle.standardError.write("error: refusing to write the icon set into Google Drive: \(out.path)\n".data(using: .utf8)!)
    exit(1)
}
try? FileManager.default.createDirectory(at: out, withIntermediateDirectories: true)

func draw(_ px: Int) -> Data {
    let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: px, pixelsHigh: px, bitsPerSample: 8,
                               samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
                               colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: rep)
    let s = CGFloat(px) / 1024
    // Background squircle
    let bg = NSBezierPath(roundedRect: NSRect(x: 100*s, y: 100*s, width: 824*s, height: 824*s), xRadius: 185*s, yRadius: 185*s)
    NSGradient(colors: [NSColor(red: 0.16, green: 0.55, blue: 0.95, alpha: 1),
                        NSColor(red: 0.30, green: 0.25, blue: 0.80, alpha: 1)])!.draw(in: bg, angle: -90)
    // Large photo (outline) and small photo (filled) = "make smaller"
    func photo(_ r: NSRect, filled: Bool) {
        let p = NSBezierPath(roundedRect: r, xRadius: 28*s, yRadius: 28*s)
        if filled {
            NSColor.white.setFill(); p.fill()
            let sky = NSBezierPath()
            sky.move(to: NSPoint(x: r.minX + r.width*0.12, y: r.minY + r.height*0.18))
            sky.line(to: NSPoint(x: r.minX + r.width*0.42, y: r.minY + r.height*0.60))
            sky.line(to: NSPoint(x: r.minX + r.width*0.62, y: r.minY + r.height*0.38))
            sky.line(to: NSPoint(x: r.minX + r.width*0.72, y: r.minY + r.height*0.50))
            sky.line(to: NSPoint(x: r.minX + r.width*0.88, y: r.minY + r.height*0.18))
            sky.close()
            NSColor(red: 0.25, green: 0.40, blue: 0.88, alpha: 1).setFill(); sky.fill()
            let sun = NSBezierPath(ovalIn: NSRect(x: r.minX + r.width*0.64, y: r.minY + r.height*0.62,
                                                  width: r.width*0.16, height: r.width*0.16))
            NSColor(red: 1, green: 0.75, blue: 0.2, alpha: 1).setFill(); sun.fill()
        } else {
            p.lineWidth = 26*s
            let dash: [CGFloat] = [60*s, 34*s]
            p.setLineDash(dash, count: 2, phase: 0)
            NSColor.white.withAlphaComponent(0.85).setStroke(); p.stroke()
        }
    }
    photo(NSRect(x: 215*s, y: 215*s, width: 594*s, height: 594*s), filled: false)
    photo(NSRect(x: 215*s, y: 215*s, width: 360*s, height: 360*s), filled: true)
    // Arrow from top-right corner toward the small photo
    let a = NSBezierPath()
    a.lineWidth = 38*s; a.lineCapStyle = .round; a.lineJoinStyle = .round
    a.move(to: NSPoint(x: 760*s, y: 760*s)); a.line(to: NSPoint(x: 625*s, y: 625*s))
    a.move(to: NSPoint(x: 625*s, y: 725*s)); a.line(to: NSPoint(x: 625*s, y: 625*s)); a.line(to: NSPoint(x: 725*s, y: 625*s))
    NSColor.white.setStroke(); a.stroke()
    NSGraphicsContext.restoreGraphicsState()
    return rep.representation(using: .png, properties: [:])!
}

for (name, px) in [("16x16", 16), ("16x16@2x", 32), ("32x32", 32), ("32x32@2x", 64), ("128x128", 128),
                   ("128x128@2x", 256), ("256x256", 256), ("256x256@2x", 512), ("512x512", 512), ("512x512@2x", 1024)] {
    try draw(px).write(to: out.appendingPathComponent("icon_\(name).png"))
}

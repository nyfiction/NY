// Compares two PNGs pixel by pixel (2.1.0: the window before / after a change). Prints the share of pixels that
// differ by more than a threshold (any channel, 0-255), the largest difference, and the box around the differences
// in a 32-point grid; writes <out> = the "after" picture dimmed with the differing pixels in red.
// Usage: compare_png <before.png> <after.png> <diff.png> [threshold 24]
// (Build: xcrun swiftc -O Tools/compare_png.swift -o <build>/compare_png)
import AppKit

func load(_ path: String) -> (data: [UInt8], w: Int, h: Int)? {
    guard let src = CGImageSourceCreateWithURL(URL(fileURLWithPath: path) as CFURL, nil),
          let img = CGImageSourceCreateImageAtIndex(src, 0, nil) else { return nil }
    let w = img.width, h = img.height
    var data = [UInt8](repeating: 0, count: w * h * 4)
    let space = CGColorSpaceCreateDeviceRGB()
    guard let ctx = CGContext(data: &data, width: w, height: h, bitsPerComponent: 8, bytesPerRow: w * 4, space: space,
                              bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { return nil }
    ctx.draw(img, in: CGRect(x: 0, y: 0, width: w, height: h))
    return (data, w, h)
}

let args = CommandLine.arguments
guard args.count >= 4, let a = load(args[1]), let b = load(args[2]) else {
    print("usage: compare_png <before.png> <after.png> <diff.png> [threshold]"); exit(2)
}
let threshold = args.count > 4 ? Int(args[4]) ?? 24 : 24
guard a.w == b.w && a.h == b.h else { print("sizes differ: \(a.w)x\(a.h) vs \(b.w)x\(b.h)"); exit(1) }
var out = [UInt8](repeating: 0, count: a.w * a.h * 4)
var differ = 0, worst = 0
var cells = Set<Int>()
for y in 0..<a.h {
    for x in 0..<a.w {
        let i = (y * a.w + x) * 4
        var d = 0
        for c in 0..<3 { d = max(d, abs(Int(a.data[i + c]) - Int(b.data[i + c]))) }
        worst = max(worst, d)
        if d > threshold {
            differ += 1
            cells.insert((y / 32) * 1000 + x / 32)
            out[i] = 255; out[i + 1] = 40; out[i + 2] = 40; out[i + 3] = 255
        } else {
            out[i] = b.data[i] / 3; out[i + 1] = b.data[i + 1] / 3; out[i + 2] = b.data[i + 2] / 3; out[i + 3] = 255
        }
    }
}
let share = Double(differ) / Double(a.w * a.h) * 100
print(String(format: "%.3f %% of pixels differ by more than %d (largest %d); %d of the 32-point cells", share, threshold, worst, cells.count))
let space = CGColorSpaceCreateDeviceRGB()
let ctx = CGContext(data: &out, width: a.w, height: a.h, bitsPerComponent: 8, bytesPerRow: a.w * 4, space: space,
                    bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
let img = ctx.makeImage()!
let dest = CGImageDestinationCreateWithURL(URL(fileURLWithPath: args[3]) as CFURL, "public.png" as CFString, 1, nil)!
CGImageDestinationAddImage(dest, img, nil)
CGImageDestinationFinalize(dest)

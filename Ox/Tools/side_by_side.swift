// The release pages' picture (0.10.1, the owner: Ox and OxLite side by side, OxLite as tall as Ox, to save space):
// Ox's panel on the left, OxLite's scaled to the same height on the right, a transparent gap between them.
//
//   swift Ox/Tools/side_by_side.swift <panel.png> <panel-lite.png> <out.png>
//
// Run by .github/workflows/ox.yml on the tests' pictures; Tools/ci_publish.sh publishes the result as screenshot.png.
import AppKit
import CoreGraphics
import Foundation

let args = CommandLine.arguments
guard args.count == 4 else { print("usage: side_by_side.swift <left.png> <right.png> <out.png>"); exit(2) }

func load(_ path: String) -> CGImage {
    guard let source = CGImageSourceCreateWithURL(URL(fileURLWithPath: path) as CFURL, nil),
          let image = CGImageSourceCreateImageAtIndex(source, 0, nil) else { print("error: can't read \(path)"); exit(1) }
    return image
}

let left = load(args[1]), right = load(args[2])
let height = left.height
let rightWidth = Int((Double(right.width) * Double(height) / Double(right.height)).rounded())
let gap = max(16, height / 50)   // (28 pixels for Ox's 1412-pixel-high picture)
let width = left.width + gap + rightWidth

guard let context = CGContext(data: nil, width: width, height: height, bitsPerComponent: 8, bytesPerRow: 0,
                              space: CGColorSpace(name: CGColorSpace.sRGB)!,
                              bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else { exit(1) }
context.interpolationQuality = .high
context.clear(CGRect(x: 0, y: 0, width: width, height: height))
context.draw(left, in: CGRect(x: 0, y: 0, width: left.width, height: height))
context.draw(right, in: CGRect(x: left.width + gap, y: 0, width: rightWidth, height: height))

guard let joined = context.makeImage(),
      let png = NSBitmapImageRep(cgImage: joined).representation(using: .png, properties: [:]) else { exit(1) }
try png.write(to: URL(fileURLWithPath: args[3]))
print("\(args[3]): \(width) x \(height)")

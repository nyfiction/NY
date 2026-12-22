// Checks a NirPic snapshot before it is published (user's rule, 2026-12-06): reads all text in
// the picture with Apple's Vision text recognition and refuses it (exit 1) when anything could
// be the user's own: a path, an e-mail address, the user's account name, a folder name like
// Downloads/Documents/Drive, or any file name other than the demo pictures.
//
//     swift Tools/check_screenshot.swift screenshot.png
import Foundation
import Vision
import AppKit

let demoNames: Set<String> = ["beach day.jpg", "mountain lake.jpg", "city lights.png", "sunflower.png"]
let denied = ["/", "@", "~", "users", "library", "drive", "downloads", "documents", "desktop",
              "drawings", "cloudstorage", ".psd", ".ai ", "utilities inst",
              NSUserName().lowercased(), NSFullUserName().lowercased()].filter { $0.count > 0 }
let fileExt = try! NSRegularExpression(pattern: "\\.(jpe?g|png|heic|heif|psd|ai|tiff?|gif)\\b", options: .caseInsensitive)

guard CommandLine.arguments.count == 2,
      let img = NSImage(contentsOfFile: CommandLine.arguments[1]),
      let cg = img.cgImage(forProposedRect: nil, context: nil, hints: nil) else {
    print("check: can't read the picture"); exit(1)
}
let request = VNRecognizeTextRequest()
request.recognitionLevel = .accurate
try VNImageRequestHandler(cgImage: cg).perform([request])
let lines = (request.results ?? []).compactMap { $0.topCandidates(1).first?.string }

var problems: [String] = []
for line in lines {
    let l = line.lowercased()
    for d in denied where l.contains(d) { problems.append("“\(line)” contains “\(d)”") }
    let range = NSRange(l.startIndex..., in: l)
    if fileExt.firstMatch(in: l, range: range) != nil,
       !demoNames.contains(where: { l.contains($0) }) {
        problems.append("“\(line)” is not a demo file name")
    }
}
guard lines.contains(where: { $0.lowercased().contains("beach day.jpg") }) else {
    print("check: the demo pictures are not in the picture"); exit(1)
}
if problems.isEmpty { print("check: OK (\(lines.count) text lines, demo content only)"); exit(0) }
print("check: refused:\n  " + problems.joined(separator: "\n  ")); exit(1)

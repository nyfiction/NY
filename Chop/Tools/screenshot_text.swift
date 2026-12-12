// Prints the text macOS's Vision framework reads in a picture, one line per text box (the publish script checks the
// release screenshot with it: no private file names, paths or addresses may show).
//   xcrun swift Tools/screenshot_text.swift <picture.png>
import Foundation
import Vision
import AppKit

guard CommandLine.arguments.count > 1,
      let image = NSImage (contentsOfFile: CommandLine.arguments[1]),
      let cg = image.cgImage (forProposedRect: nil, context: nil, hints: nil) else {
    FileHandle.standardError.write ("can't read the picture\n".data (using: .utf8)!)
    exit (1)
}
let request = VNRecognizeTextRequest()
request.recognitionLevel = .accurate
request.usesLanguageCorrection = false
try VNImageRequestHandler (cgImage: cg, options: [:]).perform ([request])
for o in request.results ?? [] {
    if let t = o.topCandidates (1).first { print (t.string) }
}

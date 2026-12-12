// MIDI monitor (PerKeyPressure test tool): lists the CoreMIDI sources; with "watch", prints every
// message from every source: time, source index, status (hex), data1, data2, [raw UMP word].
// MPE shows as note-ons on changing channels (9x) and channel pressure (Dx) on the same channels;
// poly aftertouch shows as Ax. Usage: midimon            (list)   midimon watch   (log until killed)
import CoreMIDI
import Foundation
let n = MIDIGetNumberOfSources()
func name(_ e: MIDIEndpointRef) -> String { var s: Unmanaged<CFString>?; MIDIObjectGetStringProperty(e, kMIDIPropertyDisplayName, &s); return (s?.takeRetainedValue() as String?) ?? "?" }
for i in 0..<n { print("source \(i): \(name(MIDIGetSource(i)))") }
if CommandLine.arguments.count < 2 { exit(0) }
var client = MIDIClientRef(); MIDIClientCreate("Jung Monitor" as CFString, nil, nil, &client)
var port = MIDIPortRef()
let start = Date()
MIDIInputPortCreateWithProtocol(client, "in" as CFString, ._1_0, &port) { list, src in
    let idx = Int(bitPattern: src)
    for p in list.unsafeSequence() {
        let count = Int(p.pointee.wordCount)
        let words: [UInt32] = withUnsafeBytes(of: p.pointee.words) { raw in Array(raw.bindMemory(to: UInt32.self).prefix(count)) }
        for w in words {
            let st = (w >> 16) & 0xff, d1 = (w >> 8) & 0xff, d2 = w & 0xff
            let t = String(format: "%8.3f", Date().timeIntervalSince(start))
            print("\(t) src\(idx) \(String(format: "%02X %3d %3d  [%08X]", st, d1, d2, w))"); fflush(stdout)
        }
    }
}
for i in 0..<n { MIDIPortConnectSource(port, MIDIGetSource(i), UnsafeMutableRawPointer(bitPattern: i)) }
print("watching"); fflush(stdout)
RunLoop.main.run()

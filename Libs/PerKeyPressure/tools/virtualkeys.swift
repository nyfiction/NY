// Virtual MIDI keyboard (PerKeyPressure test tool): a CoreMIDI source named "PerKey Test Keys".
// Usage: virtualkeys [command-file]   (default: $TMPDIR/perkey-keys.txt, created empty)
// Each line appended to the file is one command:
//   on N [ch]      note-on  N (MIDI note number), velocity 100, channel 1..16 (default 1)
//   off N [ch]     note-off
//   cp CH V        channel pressure V (0..127) on channel CH  -> what an MPE keyboard sends per key
//   pat N V [ch]   poly aftertouch V on note N
//   quit           remove the source and exit
// The host sees it as a MIDI input; select the plug-in's track so it receives live input.
import CoreMIDI
import Foundation
var client = MIDIClientRef()
MIDIClientCreate("Jung Test" as CFString, nil, nil, &client)
var source = MIDIEndpointRef()
MIDISourceCreate(client, "PerKey Test Keys" as CFString, &source)
func send(_ bytes: [UInt8]) {
    var list = MIDIPacketList()
    var packet = MIDIPacketListInit(&list)
    packet = MIDIPacketListAdd(&list, 1024, packet, 0, bytes.count, bytes)
    MIDIReceived(source, &list)
}
let path = CommandLine.arguments.count > 1 ? CommandLine.arguments[1]
    : (ProcessInfo.processInfo.environment["TMPDIR"] ?? "/tmp/") + "perkey-keys.txt"
FileManager.default.createFile(atPath: path, contents: Data())
var done = 0
print("ready"); fflush(stdout)
while true {
    let lines = ((try? String(contentsOfFile: path, encoding: .utf8)) ?? "").split(separator: "\n")
    while done < lines.count {
        let parts = lines[done].split(separator: " "); done += 1
        if parts.first == "quit" { MIDIEndpointDispose(source); exit(0) }
        // "on N [ch]", "off N [ch]", "cp CH V" (channel pressure), "pat N V [ch]" (poly aftertouch); ch 1..16
        if parts.count >= 2, let n = UInt8(parts[1]) {
            if parts[0] == "cp", parts.count == 3, let v = UInt8(parts[2]) {
                send([0xD0 | (n - 1), v])
            } else if parts[0] == "pat", parts.count >= 3, let v = UInt8(parts[2]) {
                let ch = parts.count == 4 ? (UInt8(parts[3]) ?? 1) : 1
                send([0xA0 | (ch - 1), n, v])
            } else {
                let ch = parts.count == 3 ? (UInt8(parts[2]) ?? 1) : 1
                send(parts[0] == "on" ? [0x90 | (ch - 1), n, 100] : [0x80 | (ch - 1), n, 0])
            }
            print(lines[done - 1]); fflush(stdout)
        }
    }
    Thread.sleep(forTimeInterval: 0.02)
}

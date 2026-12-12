// Sets the installed Ox up as hosts do (Logic: main mono or stereo, the sidechain bus off, mono or stereo) and checks
// that every combination works and keeps all its parameters; then that every parameter offers its values as text (so
// Logic shows "150.0 ms", not a 0-1 number). Built and run by check_au_buses.sh.
import AVFoundation
import AudioToolbox

func fourCC(_ s: String) -> OSType { s.utf8.reduce(0) { ($0 << 8) | OSType($1) } }
let args = CommandLine.arguments
let desc = AudioComponentDescription(componentType: fourCC(args.count > 1 ? args[1] : "aufx"),
                                     componentSubType: fourCC(args.count > 2 ? args[2] : "Oxst"),
                                     componentManufacturer: fourCC(args.count > 3 ? args[3] : "NYsy"),
                                     componentFlags: 0, componentFlagsMask: 0)
var failures = 0
for main in [1, 2] {
    for side in [0, 1, 2] {
        let done = DispatchSemaphore(value: 0)
        AUAudioUnit.instantiate(with: desc, options: []) { unit, error in
            defer { done.signal() }
            guard let u = unit else { print("could not open the unit: \(String(describing: error))"); failures += 1; return }
            func format(_ ch: Int) -> AVAudioFormat { AVAudioFormat(standardFormatWithSampleRate: 48000, channels: AVAudioChannelCount(ch))! }
            let label = "main \(main == 1 ? "mono" : "stereo"), sidechain \(["off", "mono", "stereo"][side])"
            do {
                try u.inputBusses[0].setFormat(format(main))
                try u.outputBusses[0].setFormat(format(main))
                if u.inputBusses.count > 1 {
                    if side == 0 { u.inputBusses[1].isEnabled = false }
                    else { try u.inputBusses[1].setFormat(format(side)); u.inputBusses[1].isEnabled = true }
                }
                try u.allocateRenderResources()
                let params = u.parameterTree?.allParameters.count ?? 0
                print("\(label): OK, \(params) parameters")
                if params == 0 { failures += 1 }
                u.deallocateRenderResources()
            } catch {
                print("\(label): REFUSED (\(error))")
                failures += 1
            }
        }
        done.wait()
    }
}
// value text: every parameter flagged, and a skewed one reads in its unit
let textDone = DispatchSemaphore(value: 0)
AUAudioUnit.instantiate(with: desc, options: []) { unit, _ in
    defer { textDone.signal() }
    guard let u = unit, let all = u.parameterTree?.allParameters else { print("no parameters"); failures += 1; return }
    let unflagged = all.filter { !$0.flags.contains(.flag_ValuesHaveStrings) }
    if unflagged.isEmpty { print("value text: offered for all \(all.count) parameters") }
    else { print("value text: NOT offered for \(unflagged.count) parameters, e.g. \(unflagged[0].displayName)"); failures += 1 }
    if let release = all.first(where: { $0.displayName == "Compressor Release" }) {
        let text = release.string(fromValue: nil)
        print("Compressor Release reads \"\(text)\"")
        if !text.hasSuffix("ms") { failures += 1 }
    } else { print("no Compressor Release parameter"); failures += 1 }
}
textDone.wait()
print(failures == 0 ? "ALL BUS LAYOUTS ACCEPTED, VALUES READ AS TEXT" : "\(failures) check(s) failed")
exit(failures == 0 ? 0 : 1)

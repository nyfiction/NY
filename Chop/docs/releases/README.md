# Chop

![Chop's main window](screenshot.png)

Chop is a sampler that makes its own samples, in minutes. Record (or drop in) one take of an instrument or your voice playing note after note (a bass's long, short and vibrato notes, a set of strummed chords, a drum kit) and Chop finds every note, measures its pitch and kind, and lays them out across your keyboard, ready to play. No cutting, tuning or mapping by hand: check and correct its choices if you like, then play straight away from your MIDI keyboard, with aftertouch, loops, an envelope and effects. Save it as a preset, or write the samples out as single-note WAV files and a multi-sample file. It runs as a standalone app and as an Audio Unit instrument in Logic Pro on the Mac, and as a VST3 instrument on Windows.

## Requirements

- A Mac with Apple Silicon (M1 or later)
- macOS 12 or later
- For the plug-in: Logic Pro or another Audio Unit host

## Download

**[Download the latest version](https://github.com/nyfiction/chop-releases/releases/latest)**: under "Assets", get the `Chop-<version>-macOS-AppleSilicon.zip` file and unzip it.

## Installing (first launch)

1. Double-click the `Chop <version>.pkg` installer.
2. macOS will probably say it "can't be opened" or that "Apple could not verify" it. That's because the installer isn't signed with a paid Apple developer certificate; it's expected. Click **Done** (not "Move to Trash"), then:
   - Open **System Settings > Privacy & Security**.
   - In the Security section, next to the Chop installer, click **Open Anyway**.
   - Confirm with your password or Touch ID, then click **Open Anyway** again.
3. Follow the installer. It asks for your Mac's password because it installs for all users: the Audio Unit and the app.
4. If Logic was open, quit it completely (Cmd-Q) and reopen it: Chop is under **AU Instruments > NY > Chop** on a Software Instrument track.

The download includes **Chop - Getting Started.pdf**, a short illustrated guide.

## Windows (VST3)

**Requirements**: Windows 10 or 11, 64-bit (Intel / AMD, or Arm), and a music app that loads VST3 instrument
plug-ins. Download `Chop-<version>-Windows.zip`; one installer covers both kinds of PC.

1. Unzip it and double-click `Chop <version> Setup.exe`.
2. Windows SmartScreen may say it "protected your PC", because the installer isn't signed with a paid certificate:
   click **More info**, then **Run anyway**.
3. Follow the installer. It puts `Chop.vst3` in `C:\Program Files\Common Files\VST3` and the factory presets in
   `C:\ProgramData\NY\Chop`.
4. Restart your music app (or let it rescan its plug-ins): Chop is listed under **NY**. On Windows Chop runs inside
   your music app; there is no separate Chop app yet.

## Source code

Chop is open source (MIT licence): its code is in https://github.com/nyfiction/NY, with the libraries it shares with
the other NY audio apps.

## Credits

Chop was created by **Nir Yaniv**. It is built with:

- **MakeASound** by **Eyal Amir**: the Audio Unit and the app, audio devices and MIDI.
- **eacp** by **Eyal Amir**: the window, its drawing, menus and file dialogs.
- **EA Data Structures**, **esimd**, **miro** and **resembed** by Eyal Amir, which MakeASound and eacp build on.
- Nir Yaniv's libraries **SampleCore** (finding and measuring the notes), **SamplePlay** (playing the samples), **EffectsCore** (the effects and limiters), **AudioInputsMS** (recording and Auto Detect) and **PerKeyPressure** (per-key aftertouch).
- **miniaudio** by David Reid, **Signalsmith Stretch** by Signalsmith Audio, and Apple's **AudioUnitSDK**.

Their licences are in "Credits and Licenses.txt" in the download; **Chop > About Chop** shows the credits too.

## Licence and trademarks

Chop is free and open source, under the MIT licence: see [LICENSE](LICENSE). The libraries inside keep their own
licences: see [THIRD-PARTY-LICENCES.txt](THIRD-PARTY-LICENCES.txt).

All product and company names (macOS, Windows, Logic Pro, VST and others) are trademarks of their owners. They are named
only to say what the software works with; NY isn't affiliated with those companies or endorsed by them.

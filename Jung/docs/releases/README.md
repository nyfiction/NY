# Jung

<img src="screenshot.png" alt="Jung's main window" width="1120">

Jung is a drum machine and bass player for jungle, drum & bass and their relatives (funk, dubstep), as an Audio Unit instrument for Logic Pro on the Mac and a VST3 instrument on Windows. Hold a key and a whole pattern plays, locked to your song's tempo and bar: four verses, four choruses and four breaks per groove, in 4/4, 3/4, 5/4 and 7/4. Press harder on the key for polyrhythms, push the mod wheel for busier rolls and fills, bend the whole kit with the pitch wheel, and choose the bass line's key and scale with your left hand. Every drum can be a real sample or a synthesized sound, with its own output for mixing; the presets come with acoustic and synth kits, and you can edit grooves, kits and samples, or import your own recordings.

Jung is open source (MIT licence): its code is in https://github.com/nyfiction/NY, with the libraries it shares with the other NY audio apps.

## Requirements

- **Mac**: Apple Silicon (M1 or later), macOS 12 or later, and Logic Pro, GarageBand or another Audio Unit host
- **Windows** (since 1.3.0): Windows 10 or 11, 64-bit (Intel / AMD or Arm), and a music app that loads VST3 instruments

## Download

**[Download the latest version](https://github.com/nyfiction/jung-releases/releases/latest)**: under "Assets", get `Jung-<version>-macOS-AppleSilicon.zip` (Mac) or `Jung-<version>-Windows.zip` (Windows) and unzip it.

## Installing on the Mac (first launch)

1. Double-click the `Jung <version>.pkg` installer.
2. macOS will probably say it "can't be opened" or that "Apple could not verify" it. That's because the installer isn't signed with a paid Apple developer certificate; it's expected. Click **Done** (not "Move to Trash"), then:
   - Open **System Settings > Privacy & Security**.
   - Scroll down to the Security section. Next to the Jung installer, click **Open Anyway**.
   - Confirm with your password or Touch ID, then click **Open Anyway** again.
3. Follow the installer. It asks for your Mac's password because it installs for all users: the plug-in and its factory samples.
4. If Logic or GarageBand was open, quit it completely (Cmd-Q) and reopen it. Jung is under **AU Instruments > NY > Jung** on a Software Instrument track.

The download includes **Jung - Getting Started.pdf**, a short illustrated guide: how to play patterns from the keyboard, shape them with aftertouch and the wheels, and change kits and grooves.

## Installing on Windows

1. Double-click `Jung <version> Setup.exe`.
2. Windows SmartScreen may say it "protected your PC", because the installer isn't signed with a paid certificate. Click **More info**, then **Run anyway**.
3. Follow the installer. It puts the plug-in in the standard VST3 folder (Common Files\VST3), where every VST3 host looks, and Jung's factory sounds beside it.
4. If your music app was open, close it and open it again (or let it rescan its plug-ins). Load **NY > Jung** as an instrument.

The Windows version is new in 1.3.0; the guide shows the Mac version (on Windows read Ctrl for Cmd).

## Licence and trademarks

Jung is free and open source, under the MIT licence: see [LICENSE](LICENSE). The libraries inside keep their own
licences: see [THIRD-PARTY-LICENCES.txt](THIRD-PARTY-LICENCES.txt).

All product and company names (macOS, Windows, Logic Pro, VST and others) are trademarks of their owners. They are named
only to say what the software works with; NY isn't affiliated with those companies or endorsed by them.

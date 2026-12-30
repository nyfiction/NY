# Wuvi

Wuvi (by NY) records video and sound in **shots**. A shot is one picture: its size (landscape, vertical or any
other), the pictures on it (your screen, an app, a single window, cameras, titles) and the sounds that go with it
(microphones and audio interfaces, the Mac's sound, one app's sound). Every active shot records its own file at the
same time, with one Record button: a landscape version and a vertical version of the same performance, say.

macOS 13 or later, on a Mac with Apple Silicon. Free and open source (MIT).

## Using it

- **Shots**: the list on the left. + New shot starts from a preset (Desktop, Desktop and Cam, and their vertical
  versions) or empty. The round button on a shot makes it active (it records) or inactive (it doesn't).
- **Pictures (layers)**: + Video adds a display, an app (its windows only) or one window (a plug-in's window in a
  music app, say; Wuvi's own window too, its picture shown as a still), or a camera; + Text adds a title. Drag a layer to move it (it snaps to the edges, the middle, the
  layouts' margins and the other layers; hold Command to place it freely), drag its corners to resize it (it snaps
  too). A new picture comes in lined up with the small ones there, and so does a small one
  whose source you change. The small icon on a layer opens
  its dialog (at the picture's left; drag it to move it): crop, quarter turns, zoom; a click outside
  it closes it. A picture made smaller is sharpened a little (its Edit dialog's Sharpness: Auto, or your amount).
  A camera opens in a 16:9 size; its Edit dialog's Picture size chooses another.
  The keys 1 .. 9 and 0 turn the shot's pictures on and off (each row shows its number).
  The shot's pictures are listed under the shots, titled with its name: the top one is in front; drag a row to
  change the order.
- **Layouts**: between the shots and the shot's pictures, every layout this shot can have, drawn small with its own
  cameras and screens: Screen big, Camera big, Side by side (or Grid and Column with three pictures or more), Screen
  only, Camera only; vertical shots have Stacked. Click one to use it. Click the chosen one again to swap the
  cameras, or the screens, when there are two or more (two small arrows on it say so). The Only layouts mute the other
  pictures; the next layout shows them again. Pictures you muted yourself stay muted, and turned ones stay turned. Small
  pictures in one row or column line up. **Fit** keeps screens whole, with black where nothing is; **Fill** crops the
  pictures so they cover the whole shot, the small ones all one size. Each shot has its own setting.
- **Titles**: double-click a title to write in it: bold, italic and size per letter, one font, alignment, right to
  left for Hebrew or Arabic, the letters' colour (or Pick one from the screen) and a background box.
- **Sound**: the whole project's, the same in every shot (the bottom bar, under WHOLE PROJECT). + Audio adds an
  input (a microphone, an interface's channel or pair), the Mac's sound or one app's sound. Each sound is its own
  stereo track in the file (Tracks: Separate), or all are mixed into one stereo track (Tracks: Mix). A mono sound is on
  both sides alike, unless you move its pan. The mixer sets each
  one's level, mute and solo, has a Master (the Mix track and listening), and shows the mix's waveform. Drag the
  gaps between the bottom panels to resize them.
- **The big mixer**: click a channel's name in the mixer. Each channel has Mono / Stereo, Audio Unit effects
  (plug-in slots; a click opens the plug-in's own window), an EQ (high-pass, low shelf, three bells, high shelf,
  low-pass), a compressor and a limiter, the pan and the fader; the chosen channel's EQ (over its spectrum),
  compressor and waveform are shown large on the right. Click a channel to choose it; Shift- or Cmd-click to choose
  several (the Master only alone): a control moved on one of them moves them all
  by the same amount, and + Add plug-in adds the plug-in to each. The Master shapes the Mix track and what you
  hear, never the separate tracks.
- **In step**: Wuvi lines the audio inputs up with each other before recording (they hear the same sound), and a
  camera's Edit dialog can measure how late its picture is (Measure: clap a few times).
- **Look**: at the right of the bottom bar. ON fixes each camera's brightness and colour, matches the cameras to
  each other and applies a look (Natural, Orange & Teal, Blue Moon, Warm Film, Clean & Bright, Moody, Vintage,
  Black & White), the same for every shot; knobs for brightness, contrast, hue, saturation and the tones
  (highlights, midtones, shadows, blacks), with Look on or off. Cameras only: screens, apps and titles keep their colours.
- **Recording**: the format (MOV or MP4; H.264, HEVC or ProRes 422), the frame rate and the sound format are on the
  top bar. Press Record; each active shot becomes a file in the recordings folder (~/Movies/Wuvi unless you choose
  another): one shot, its file named with the date and time; several, a folder for the take. The Gallery tab shows all the shots side by side.
- **Live streaming**: Stream (left of Record) sends the shot shown, with the project's sound after the Master, to
  YouTube, Twitch or another RTMP server. Choose a preset, paste the stream key once (the link under it opens the
  page that shows it; Wuvi keeps it in the Mac's Keychain), and Start Streaming. Wuvi works out the size, frame rate
  and bitrate for the platform (or choose a bitrate). Recording keeps working while streaming; the shot streaming
  stays chosen until the stream stops. Once it's live the dialog closes and the Stream button becomes Stop, with
  the time on air; at its left, the upload's speed and whether it keeps up.
  **The chat**: with your channel's name in the Stream dialog, the stream's chat (YouTube, Twitch) shows beside the
  shot while you're live, to read; Open in browser goes to it where you're signed in, to reply. The speech-bubble
  button shows or hides it. An unlisted YouTube stream needs its link instead of the name; a private one's chat shows
  only in the browser.
- **Quitting** while recording or streaming asks first: "Stop recording and quit" saves the recording, then quits.
- **Permissions**: macOS asks the first time Wuvi records the screen or the Mac's sound (Screen & System Audio
  Recording), a camera, or a microphone. Allow them; System Settings > Privacy & Security changes them later. A
  source's Edit dialog opens the right page if one is missing.
- **Credits**: click the NY | wuvi title (top left) for the version, what Wuvi is built with and the licence texts.

## Building

macOS (Apple Silicon), CMake 3.22 or later, Xcode's command-line tools:

    Tools/build.sh                 # builds into ~/Library/Caches/NY Builds/Wuvi and runs the tests
    Tools/install_local.sh         # copies the built app into /Applications
    Tools/make_installer.sh <dir>  # the installer (.pkg, with the Getting Started guide in the app)

Wuvi uses [makeasound](https://github.com/eyalamirmusic/makeasound) (Eyal Amir; fetched by the build) for sound
devices and its window, and `../Libs/AudioInputsMS` from this repository. The platform parts (capture, encoding,
drawing) are in `Source/Engine`; `Source/Core` is plain C++ (the project, layouts, colour, alignment).

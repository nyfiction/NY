# HostKeys

Keys an NY plug-in's panel does not use go on to the music app: the space bar starts and stops the transport, the
host's shortcuts work, while the panel is open and has been clicked. The rule for every NY plug-in (the owner,
2026-12-16).

- `ny::HostKeys hostKeys { panelView };` in the panel's root view, and in its `keyDown` / `keyUp`:
  `hostKeys.handOn (key, editor, *this);` for every key the panel does not type into (a name field is the exception).
- `editor` is the `MakeASound::Editor` showing the view (Windows: the format's host takes the key).
- macOS: eacp's `EmbedderKeyForwarder` sends the key event up the host's responder chain, or to the host's main window
  when the panel is a window of its own. Elsewhere: makeasound's `Editor::forwardUnhandledKey`, then eacp's
  `passKeyOn()`.
- Cmd-. (1.0.1): a host that shows the panel from a helper process (Logic) lost it, since macOS turns it into "cancel"
  there. The panel's view takes that command and makes it the key again. Nothing to do in the plug-in.
- No 4-second freeze (1.0.2): in that helper process the panel's main thread could wait for the host while the host
  waited for the plug-in's state (an autosave). The state request is now answered during the wait. Nothing to add in
  the plug-in, but main-queue work and common-mode timers can run during such a wait, so the panel's code must
  tolerate that.

CMake: `add_subdirectory(.../Libs/HostKeys ...)` and `target_link_libraries(MyPlugin PRIVATE HostKeys)`. An INTERFACE
library: its sources compile inside the plug-in, which already has eacp and makeasound.

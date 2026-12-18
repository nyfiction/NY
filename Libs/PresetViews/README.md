# PresetViews

An NY plug-in's preset selector, drawn with eacp: made 2026-12-18 for Mug Synth from Ox's selector (Ox 0.6.0, the
look the owner approved), so Ox / OxLite and the other NY apps can share one. Draw only: the app owns its presets and
says what a choice does. No JUCE, nothing from makeasound (only eacp-ui).

| Piece | What it is |
|---|---|
| `PresetBar` | `<` `>` (step), the current preset (category in dim type, the name, `*` once changed) that opens the browser, an optional SAVE (`showSave`) |
| `Browser` | tabs, a line per preset (title and a dim line), scrolling, the user's presets as chips at the foot (`x` asks to delete, if the app gives `askDelete`) |
| `SavePrompt` | a name field (Return saves, Escape closes), SAVE / CANCEL, "a preset of this name exists" |
| `DeletePrompt` | "<name> goes to the Trash", MOVE TO TRASH / CANCEL |

**Groupings.** A `Library` has one or more `Axis` (a grouping and its tabs). With more than one, the browser shows a
toggle above the tabs (Mug Synth: ROLE | CHARACTER) and only the chosen grouping's tabs. Every preset has one category
in each grouping (`Entry::category[axis]`, -1 = none), so the current preset's category is marked (a dot) in each
grouping: usually a different tab in each. A tab is a category, `all` (every preset, then the user's) or a `filter`
(any rule, e.g. Ox's QUICK: the presets that use Quick).

**Ox as it is** maps to one axis: tabs ALL (`all`), VOCAL .. MIX (`category` 0..5), QUICK (`filter`: usesQuick);
Init has category -1 (only in ALL); `shortTitle` drops "Vocal - " under its own tab; `showSave` true; the prompts as
Ox has them. OxLite: tabs ALL VOICE GUITARS BASS DRUMS MIX.

**Mug Synth** (1.4.14): two axes, ROLE (Bass .. SFX) and CHARACTER (Classic, Stack, Stereo, Morph, Motion); each row's
line names its category in the other grouping; `order` = the PRESET menu's order (each category's leaders first);
`showSave` false (Mug keeps its SAVE / SAVE AS); user presets deleted with `DeletePrompt`.

Colours and type from a `Theme` (default: Ox's and Mug's dark console with amber). Test hooks: `Browser::rowCount`,
`rowFactory`, `markedTab`, `clickRow`, `setAxis`.

```cmake
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Libs/PresetViews" "${CMAKE_BINARY_DIR}/PresetViews")
target_link_libraries(MyPlugin PRIVATE PresetViews)
```

Used by: Mug Synth (1.4.14). A change here: build and run each user's tests and look at its preset pictures.

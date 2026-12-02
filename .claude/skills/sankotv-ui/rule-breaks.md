# Where SankoTV breaks the UI rules today

Listed 2026-12-01 from the sources (`app/src`, line numbers of that day) and from the app's own
widgets (the gate's `uirules` checks), then marked from the user's eight answers of the same day:

- **TIDY-UP** - the **UI tidy-up round** mends it (the roadmap: right after Camera Phase 3's round
  3E, before group animation). Not before, and not as a side effect of another round.
- **STAYS** - the user's word: leave it as designed, and do not copy it into new work.
- **CONFIRM** - no answer covers it; it is put to the user when the tidy-up round is proposed.

## What the UI tidy-up round mends (the user's answers 1 to 8)

1. The older HORIZONTAL sliders become `SankoStandardSlider`: Layers Opacity, the Depth popover's,
   Shapes' Stroke, and the like (section 1).
2. The older tooltips that describe are shortened to the name and key (section 4).
3. Nothing: "on" as the border and 28 % ground is for switches made from now on (section 3).
4. Nothing: white 2 px is for the FRAMES lane's selected frames only (section 6).
5. The Ease popover's corners become 8 px, as every popover's (section 7).
6. The timeline's refusals shown at the pointer move to the status bar (section 5).
7. "Inter" goes from every font list: Segoe UI everywhere (section 7, and the slider's label).
8. Ctrl+Z closes and undoes in Ease, Quick Move, Depth and Repeat (section 8).

## Round 3C (fixed in round 3C's fix)

| Rule | Break | Where |
|---|---|---|
| Sliders | The Lens and Distance boxes used `SankoSlider` (round knob) | `StoryboardPage.cpp`, `Model3DSlideBox` |
| Text fields | Orbit, Tilt, Roll never got the keyboard (the 3D bar refused focus) | `createModel3DBar` |
| Text fields | A Lens / Distance box opened with the keyboard in no field | `openBox` |
| Text fields | Ctrl+Z did nothing while a box was open | `Model3DSlideBox` |
| Tooltips | The 3D bar's seven tips were descriptions ("Orbit: the model turned on its base, -180 to 180 degrees" ...) | `createModel3DBar` |
| Popovers | The box's ground was `#1e1e1e` (the Depth popover's), not `#161616` | `Model3DSlideBox` |
| Checks | The typed numbers were checked through a hook, never by a click and keys | `ProjectLifecycleTest.cpp`, (l3c-l) |

Seen in the retest of 2026-12-01 and fixed in round 3D: the boxes opened under the bar, over the
timeline's playback controls (now above it, `sankopop::fromBar`); a field used before showed its
number selected after another field was pressed.

## Round 3E (hand test 3E, step 6; fixed in round 3E, 2026-12-02)

A switched-off menu entry was drawn in the menu's own colour, like a live one: the menu's style
sheet gave `QMenu` a `color` and had no `QMenu::item:disabled` rule. Found in the layer menu
(the greyed "Same Angle as Previous Panel"; Depth... and Duplicate to Another Panel on the paper
too), then in every menu sheet read for the same gap:

| Menu | Where | Now |
|---|---|---|
| The Layers row's menu | `StoryboardPage::layerContextMenu` | fixed |
| The Camera bar's Ease menu (`camEaseMenu`) | `createCameraBar` | fixed |
| The Stage bar's Presets menu (`stagePresetMenu`) | the Stage bar | fixed |
| The 3D bar's Look menu (`model3DLookMenu`) | the 3D bar | fixed |
| `kSpeedMenuSheet`: the animatic's speed menu, the art-exit menu (`artExitMenu`), and every menu that adds to it | `SankoTimelineTheme.h` | fixed in the sheet itself |
| The Brush Settings Studio's menus (the sheet set on the Studio, which its menus inherit) | `BrushSettingsStudio.cpp` | fixed |
| The animatic's audio menu; the timeline's panel menu | `AnimaticPage::showAudioMenu`; `StoryboardPage.cpp` (Add Panel After ...) | were grey already (`#555555`, a shade darker than `#5c5c62`): left - TIDY-UP may make them `#5c5c62` |
| Menus with no style sheet (the menu bar's, the canvas's) | - | grey by the style itself (the gate's (uirules-d) reads it) |

Not fixed in round 3E: "Duplicate to Another Panel" is greyed on the paper with no tooltip saying
why (section 4, "Menus": why it is off is its tooltip) - TIDY-UP; its words are the user's to give.

## 1. Sliders that are not `SankoStandardSlider`

| Slider | Class | Where | Mark |
|---|---|---|---|
| Layers panel: Opacity | `LayerOpacitySlider` | `StoryboardPage.cpp:1931`, made at 14996 | **TIDY-UP** |
| Depth popover | `LayerDepthSlider` | `LayerDepthPopover.cpp:102`, made at 287 | **TIDY-UP** (it has stops at fixed depths: how the standard slider shows them is part of that round's proposal) |
| Shapes flyout: Stroke | `SankoSlider` | `StoryboardPage.cpp:8864` | **TIDY-UP** |
| Colors panel and colour picker: H, S, B | `ChannelSlider` | `ColorPanel.cpp:358`, made at 642-644 | **TIDY-UP** as "the like" (H: the hue variant) - **CONFIRM**: S and B show the colour in their track today |
| The canvas's old view bar: Zoom, Rotate | `QSlider` | `DrawingCanvas.cpp:4713, 4748` | **TIDY-UP**: dead code (`buildViewToolbar()` is never called), taken out |
| Brush size, Brush opacity (vertical, left of the canvas) | `SizeCtlSlider` | `StoryboardPage.cpp:914`, made at 4641, 4667 | **STAYS** (vertical) |
| Timeline: audio volume | `QSlider` (vertical, styled) | `AnimaticTimeline.cpp:843` | **STAYS** (vertical) |
| Brush Settings Studio: every amount | `StudioSlider` | `brushlib/StudioControls.h:74`; made in `BrushSettingsStudio.cpp:706, 791, 992` | **STAYS** (the Studio's own) |
| Zoom Toolbar: Zoom, Rotate | painted by the toolbar | `ZoomToolbar.cpp` | **CONFIRM**: the standard's origin, the same look, pictures pinned - left unless the user wants the class there too |
| Perspective bar: Density, Opacity, Thickness, Hue | `PerspSlider` | `StoryboardPage.cpp:737`, made at 5116-5128 | **CONFIRM**: the same look, pictures pinned - as the Zoom Toolbar's |

## 2. Icons

None known. (The Symmetry icon and the two bulbs were brought to their neighbours' colour and
weight in batches H, OS-1 and LR.)

## 3. On and off - all STAYS (the rule is for switches made from now on)

| Control | "On" today | Where |
|---|---|---|
| Tools bar: the active tool | solid `#7c6ef6` fill, no border | `StoryboardPage.cpp`, tools bar |
| Size bar: Flip | solid purple fill | `StoryboardPage.cpp:4666` |
| Text tool buttons made by `toolButton()` | solid accent fill, dark text, bold | `StoryboardPage.cpp:166` |
| Timeline rows: lock, eye, speaker | the ICON turns purple (`kTrackControlActive`) | `AnimaticTimeline.cpp`, `SankoTimelineTheme.h:26` |
| Dialog choices (Resize, Stage Margin) | `#2a2456` ground, accent border | `ResizeProjectDialog.cpp:55`, `StageMarginDialog.cpp:109` |
| The canvas's old view bar: Flip | blue `#4b82b6` fill | `DrawingCanvas.cpp:4735` (dead code: goes with the view bar, section 1) |

## 4. Tooltips that say more than a name and a key - TIDY-UP

Descriptions, sentences, two-part or HTML tips. Each is shortened to the name and key in the UI
tidy-up round; one that turns out to be of a kind that stays (below) is left.

```
AnimaticPage.cpp:1180, 1742   Playback speed (takes effect on the next panel)
AnimaticPage.cpp:1207         Show the timeline (the film keeps playing)
AnimaticTimeline.cpp:427      Zoom (double-click to type a percentage, 10 to 1600)
ColorPanel.cpp:680            Click: select | Right-click: remove
DrawingCanvas.cpp:4718        Zoom the view (0.25x - 4x)
DrawingCanvas.cpp:4753        Rotate the view (-180° - 180°)
StoryboardPage.cpp:1662       Animate on - a key at the playhead. Click to turn it off   (and its other states)
StoryboardPage.cpp:4248       <b>Color</b> | Choose the brush color.
StoryboardPage.cpp:4340       <b>Eyedropper (I)</b> | Pick one colour from what you see, then back to your tool.
StoryboardPage.cpp:5280       Add a camera key at the playhead
StoryboardPage.cpp:5283       Delete the camera key at the playhead
StoryboardPage.cpp:5288       Pin the camera key at the playhead to the sound   (and 5642, its other states)
StoryboardPage.cpp:5314       A whole camera move in one click: two keys over the span
StoryboardPage.cpp:5329       This panel's stage margin: drag its edges on the canvas
StoryboardPage.cpp:5466, 7622 the Quick Move tiles (shotcam::quickMoveTooltip)
StoryboardPage.cpp:6167       Left / Top / Right / Bottom margin in whole px
StoryboardPage.cpp:6217       Every side the same share of the frame
StoryboardPage.cpp:6251       A share of the frame on each side
StoryboardPage.cpp:6277       A layer on the canvas holds its whole stage. At rest a panel ...   (several lines)
StoryboardPage.cpp:6282       Back to the project's margin
StoryboardPage.cpp:6284       Leave without changing anything (Esc)
StoryboardPage.cpp:6286       One undo step (Enter)
StoryboardPage.cpp:11652      Import a reference image onto this panel (Ctrl+I)
StoryboardPage.cpp:11666      Import a 3D model onto this panel as a layer (.glb, .gltf, .obj)
StoryboardPage.cpp:13561      the panel strip's buttons (HTML tips)
StoryboardPage.cpp:15466-15784 the Layers rows' depth badges (layerdepth::badgeTooltip, memberTooltip, paperTooltip)
StoryboardPage.cpp:19464      Frame N holds no longer than frame M: there is no time before frame K to fill.
brushlib/BrushLibraryPanel.cpp:255-266   the Brush Library's rows (several lines)
devrecorder/DevRecorder.cpp:190          the recorder's chip
MainWindow.cpp:792            Export Full Artwork's explanation
ProjectSettingsDialog.cpp:95, 111        Resize..., Stage Margin... explanations
SankoColorPicker.cpp:148      the Eyedropper's explanation
AnimaticTimeline.cpp:931-973  lock / eye / animate / mute: a sentence for each state
```

Short phrases, looked at one by one in that round (a name already passes; the round's list
says which become shorter): `Mute / unmute the sound`, `Hide the timeline`, `Clear the loop
region`, `Ruler in frames`, `Ruler in timecode`, `Current | Previous`, `Back to Storyboard`,
`Delete entry`, `Close panel`, `Drag to move`, `Flip the view horizontally`, `Reset rotation to
0°`, `Previous camera key`, `Next camera key`, `Show / hide layer`, `Expand / collapse group`,
`Lock / unlock layer`.

**STAYS** - three kinds of tooltip are not a name by the user's word: a greyed-out menu
entry's reason (`sankoGreyWithReason`), a cut-short note's whole text (`StatusNoteBar`), and the
timeline's data tips (a camera key's, a frame block's).

## 5. Notes that are not in the status bar

Over the canvas: none known but the two exceptions (readouts at the pointer, the Perspective
prompt).

Over the TIMELINE, as tooltips at the pointer:

| Where | What | Mark |
|---|---|---|
| `AnimaticPage.cpp:1917` | a refusal at the pointer | **TIDY-UP**: to the status bar, amber |
| `AnimaticTimeline.cpp:1056` | a row control's refusal ("why") | **TIDY-UP**: to the status bar, amber |
| `AnimaticTimeline.cpp:530` | the drag chip | **STAYS** (a readout) |
| `AnimaticTimeline.cpp:3638` | a clip's chip | **STAYS** (a readout) |
| `AnimaticTimeline.cpp:5502` | an item's tip | **STAYS** (a data tip) |
| `AnimaticTimeline.cpp:363` | the "?" help | **CONFIRM**: neither a refusal nor a readout |

## 6. Selection outlines - all STAYS

The selected frames in the FRAMES lane are white, 2 px: the rule, and only theirs. Purple by
the user's word: the selected panel's thumbnail in the strip, the selected Layers row, the
selected clip on the timeline, the Move tool's box and the 3D layer's box. (The camera frame's
handles are purple too; they are not a selection outline.)

## 7. Popovers and pickers

| Popover | Differs how | Where | Mark |
|---|---|---|---|
| Ease popover | corners 6 px (the rule: 8) | `StoryboardPage.cpp:8570` | **TIDY-UP** |
| Depth popover | names Inter | `LayerDepthPopover.cpp:264` | **TIDY-UP** |
| Depth popover | ground `#1e1e1e` (the rule: `#161616`) | `LayerDepthPopover.cpp:264` | **CONFIRM** (no question asked it; the round touches this popover anyway) |
| Flyouts (Select shapes, Shapes) | ground `#212121`, radius 4, their own Figma (128:374) | `StoryboardPage.cpp:527` `RoundedPopupFrame` | **CONFIRM**: the user's own design - does "8 px for every popover" reach them? |
| Brush Studio drop-down list | the Studio's own design | `brushlib/StudioControls.cpp:1518` | **STAYS** (the Studio's own, as its slider) |
| Camera bar: the Ease menu; Stage bar: the presets menu | each opens UNDER its button (the rule since 2026-12-01: above the bar, never over the timeline) | `StoryboardPage.cpp`, `createCameraBar` and `createStagePanel` (`menu->exec(... height() + 4)`) | **TIDY-UP** (the user's answer 3, 2026-12-01: "The Ease and Stage presets menus open above their buttons, never over the timeline: add them to the UI tidy-up round's list." Found in round 3D, whose 3D bar's Look menu copies the Ease menu's look and opens above with `sankopop::fromBar`) |

The Windows colour picker: not used anywhere (`QColorDialog` is not in the sources). Windows'
own boxes still used for other things (not a rule today, listed for the user): `QInputDialog`
for a brush's or a set's name (`brushlib/BrushLibraryPanel.cpp:824, 1045`); `QMessageBox` for
questions and warnings.

## 8. Text fields

| Field | Break | Where | Mark |
|---|---|---|---|
| Camera popover (Quick Move): Zoom, Move, Turn | Ctrl+Z with the popover open does nothing | `StoryboardPage.cpp:5493-5504` | **TIDY-UP** |
| Repeat popover: times, frames | Ctrl+Z with it open | `StoryboardPage.cpp:19472, 19484` | **TIDY-UP** |
| Depth popover's field | Ctrl+Z with it open | `LayerDepthPopover.cpp:275` | **TIDY-UP** |
| Ease popover | Ctrl+Z with it open | `StoryboardPage.cpp:8570` | **TIDY-UP** |
| Stage bar: Left, Top, Right, Bottom | Ctrl+Z while a number is typed is the field's own (it does not undo the last step); every press on the bar - a button too - gives the bar the keyboard, not only a press on a field | `StoryboardPage.cpp`, `StageBar`, `createStagePanel` | **CONFIRM** (a bar, not one of the four popovers named) |
| Camera and Repeat popovers, Preferences > Recovery | stock `QDoubleSpinBox` / `QSpinBox` | `StoryboardPage.cpp:5493-5504, 19472, 19484`, `MainWindow.cpp:1637` | not marked: no rule is broken by the class |
| Timeline: a clip's length, the shot's frames, the mood; Consistency Board: name, tags; Layers: rename | plain `QLineEdit` | `AnimaticTimeline.cpp:3516`, `StoryboardPage.cpp:11424, 11440, 15691`, `ConsistencyBoard.cpp:482-576` | not marked: no rule is broken by the class |

No field sits in a floating bar that refuses the keyboard any more: the Stage bar and the 3D
bar accept it, and the gate now fails when a field is put in a window that refuses focus.

## 9. Fonts - TIDY-UP

"Inter" is named in 58 places of 15 files (it is not bundled, so Windows draws Segoe UI
already; the name goes, nothing should look different - pinned pictures prove it or are
re-pinned with a control): `StoryboardPage.cpp` 13, `brushlib/BrushSettingsStudio.cpp` 11,
`LayerDepthPopover.cpp` 5, `brushlib/BrushLibraryPanel.cpp` 5, `NewProjectDialog.cpp` 4,
`brushlib/StudioControls.cpp` 4, `ProjectSettingsDialog.cpp` 3, `ResizeProjectDialog.cpp` 3,
`StageMarginDialog.cpp` 3, `DrawingCanvas.cpp` 2, `RecentProjectsView.cpp` 1,
`SankoColorPicker.cpp` 1, `SankoNoteStyle.h` 1, `SankoStandardSlider.cpp` 1, `ZoomToolbar.cpp` 1.

## Checked in the gate

Built with round 3C's fix (Lifecycle family, slice `uirules`):

1. **No slider that is not `SankoStandardSlider`.** The sources are read: every `new ...Slider`,
   every `QSlider` and every `class ...Slider` must be `SankoStandardSlider` or one of the ten
   entries of section 1, at its file and count. A new one fails the gate. (The tidy-up round
   takes each slider it converts off that list, so it cannot come back.)
2. **No Windows colour picker**: `QColorDialog` nowhere in the sources.
3. **No field in a window that refuses the keyboard**: every `QLineEdit` and spin box of the
   main window and its bars lives in a window that accepts focus.
4. **The 3D bar and its boxes** (slice `l3k`, 14 checks): pressed and typed into the user's
   way - the press through the window system, Windows' own question to the window whether the
   press is to give it the keyboard, real keys to whatever has it; where the keyboard is
   afterwards; their tips are names only; the boxes' sliders are the standard one; a box's
   ground and edge are the popovers'.

Built in round 3E (2026-12-02, the user's word after hand test 3E):

5. **A switched-off entry is grey in every menu** ((uirules-d)): every menu style sheet in the
   sources is read (each statement whose strings style a `QMenu`, after `kSpeedMenuSheet` when it
   adds to it), and the style's own drawing for the menus that wear none; each is worn by a menu
   with a live and an off entry, opened, and its PICTURE read - the off entry's words at most 0.6
   of the live one's ink and at least 0.2, also with the pointer on it. A new menu sheet without
   the two `:disabled` rules fails the gate, naming its file and line. The layer menu itself is
   read the user's way in (l3e-d) (opened by a right-click through the window system).

Proposed for the UI tidy-up round (the answers they waited for are given):

6. **Tooltips**: every widget's and action's tip is one line with no HTML and matches
   `Name` or `Name (Key)`, the three kinds that stay excepted; after the round the list of
   breaks is empty and the check holds it so.
7. **Notes**: every `sayWarning` is amber `#f5a623` and every `sayNote` grey `#999999` - already
   held by the checks of each note; a single walk over all of them could replace the scattered ones.
8. **On and off**: for each switch made from now on (a list in the check), the icon's pixels are
   the same on and off; the ground and border are the rule's.
9. **Popovers**: every `Qt::Popup` window's ground and edge are `#161616` / `#2a2a2a`, its corners
   8 px, a close from code leaves no "replay" mark, Ctrl+Z closes it and undoes; one opened from
   a bar stands above the bar and clear of the timeline.
10. **Fonts**: "Inter" nowhere in the sources.
11. **Colour literals**: no new `#rrggbb` in a diff where `SankoTheme.h` has the colour (a check
    of the diff, not of the app).

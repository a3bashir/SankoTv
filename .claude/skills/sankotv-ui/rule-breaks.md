# Where SankoTV breaks the UI rules today

Listed 2026-12-01 from the sources (`app/src`, line numbers of that day) and from the app's own
widgets (the gate's `uirules` checks), then marked from the user's eight answers of the same day:

- **TIDY-UP** - the **UI tidy-up round** mends it (the roadmap: right after Camera Phase 3's round
  3E, before group animation). Not before, and not as a side effect of another round.
- **STAYS** - the user's word: leave it as designed, and do not copy it into new work.
- **CONFIRM** - no answer covers it; it is put to the user when the tidy-up round is proposed.
- **UT2** - the user's answers of 2026-12-03 (after the UI tidy-up round): built in round UT2.

## The user's answers of 2026-12-03 (the UI tidy-up round's questions) - now rules

| # | Answer | Mark |
|---|---|---|
| 1 | Figma UT-1 (809:757), option A: the Depth popover's slider is the standard slider with its five stops as ticks across the track and their names under it; a drag let go within 3 % of a named stop snaps to it; the popover's ground `#1e1e1e` becomes `#161616` | **UT2** (SKILL.md sections 1 and 7) |
| 2 | The Select and Shapes flyouts keep their 4 px corners (the user's own design; the 8 px rule is for popovers) | **STAYS** (SKILL.md section 7) |
| 3 | A drawing's Move box follows the corner rule: each corner the straight diagonal arrow along that corner as seen on screen, with the view turned or flipped and the box turned; an animated drawing's keys' box shows the diagonal arrows on its corners, not the four arrows | **UT2** (SKILL.md section 14; section 10 below). After hand test UT2's three faults (2026-12-04) the rule also holds the side handles (across the side as seen) and the curved turning arrow outside each corner (bent round where that corner points on screen), on every box, following through drags |
| 4 | Selected text in every SankoTV field is SankoTV's purple, whatever Windows' accent colour is (red on the user's PC) | the rule since 2026-11-01 (`sankoSelectionStyle`); **UT2** checks every field of the running app (SKILL.md sections 9 and 11) |
| 5 | The Stage bar follows the rule as the 3D bar does: the keyboard only when a field is pressed; Ctrl+Z while typing drops the typing and undoes | **UT2** (SKILL.md section 9; section 8 below) |
| 6 | Kept unchanged, design and behaviour: the 3D mark's file tip, the Colors panel's H, S and B sliders, the Zoom Toolbar's and the Perspective bar's own sliders, the timeline's "?" help tip | **STAYS** |

The red selection the UI tidy-up round's report showed in the Depth popover's field was the
report's own picture, not the app: the pictures pass ran without the app's style
(`sankoAppStyle()`, which main.cpp installs), so Windows' red showed. The app itself selects in
the purple since 2026-11-01 ((dp) holds the Depth popover's field to it).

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

## The UI tidy-up round (2026-12-03): what it did

Built after hand test PG, with the user's additions of that day: the Ease and Stage presets
menus above their buttons, the audio and timeline panel menus' off grey `#5c5c62`, a reason on
the paper's greyed "Duplicate to Another Panel", Copy as Ordinary Guides asking before it
replaces hand-placed vanishing points, and a 3D layer's corner (the arrow - SKILL.md section 14 -
and Shift scaling from the model's centre).

| Item | Now |
|---|---|
| 1. Sliders | Layers Opacity and Shapes' Stroke are `SankoStandardSlider`; the canvas's dead view bar is gone. The Depth popover's slider (its stops) went to the user as Figma UT-1 (answered: UT2); the colour panel's H, S, B stay (section 1) |
| 2. Tooltips | every tip in section 4 is its name and key (the list's last phrases too); the gate holds it ((uirules-e)) |
| 5. Ease popover's corners | 8 px, both Ease popovers (the camera's, a layer's) |
| 6. Refusals at the pointer over the timeline | to the status bar, amber |
| 7. Inter | gone from every font list; the gate holds it ((uirules-f)) |
| 8. Ctrl+Z in the four popovers | closes and undoes, Ctrl+Y and Ctrl+Shift+Z close and redo (`SankoPopoverUndo.h`; checked (ea.z), (lm.z), (qm.z), (dp.z), (fb.z)) |
| Ease and Stage presets menus | above their buttons (`sankopop::fromBar`'s rule), clear of the timeline |
| The audio and timeline panel menus' off entries | `#5c5c62`; the gate holds every menu sheet to one grey ((uirules-g)) |
| The paper's "Duplicate to Another Panel" | greyed with its reason: "Every panel has its own paper" |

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
| The animatic's audio menu; the timeline's panel menu | `AnimaticPage::showAudioMenu`; `StoryboardPage.cpp` (Add Panel After ...) | were grey already (`#555555`); `#5c5c62` since the UI tidy-up round |
| Menus with no style sheet (the menu bar's, the canvas's) | - | grey by the style itself (the gate's (uirules-d) reads it) |

Not fixed in round 3E: "Duplicate to Another Panel" is greyed on the paper with no tooltip saying
why (section 4, "Menus": why it is off is its tooltip). Mended in the UI tidy-up round: "Every
panel has its own paper".

## 1. Sliders that are not `SankoStandardSlider`

| Slider | Class | Where | Mark |
|---|---|---|---|
| Layers panel: Opacity | `LayerOpacitySlider` | `StoryboardPage.cpp:1931`, made at 14996 | **DONE** in the UI tidy-up round: `SankoStandardSlider` (the class is gone) |
| Depth popover | `LayerDepthSlider` | `LayerDepthPopover.cpp:102`, made at 287 | **UT2**: the user chose Figma **UT-1 (809:757)** option A - the standard slider with the five stops as ticks and their names under it, the snap within 3 % kept |
| Shapes flyout: Stroke | `SankoSlider` | `StoryboardPage.cpp:8864` | **DONE** in the UI tidy-up round (the flyout is never shown today) |
| Colors panel and colour picker: H, S, B | `ChannelSlider` | `ColorPanel.cpp:358`, made at 642-644 | **STAYS** (the user's word, 2026-12-03): S and B show the colour in their track |
| The canvas's old view bar: Zoom, Rotate | `QSlider` | `DrawingCanvas.cpp:4713, 4748` | **DONE**: dead code (`buildViewToolbar()` was never called), taken out in the UI tidy-up round |
| Brush size, Brush opacity (vertical, left of the canvas) | `SizeCtlSlider` | `StoryboardPage.cpp:914`, made at 4641, 4667 | **STAYS** (vertical) |
| Timeline: audio volume | `QSlider` (vertical, styled) | `AnimaticTimeline.cpp:843` | **STAYS** (vertical) |
| Brush Settings Studio: every amount | `StudioSlider` | `brushlib/StudioControls.h:74`; made in `BrushSettingsStudio.cpp:706, 791, 992` | **STAYS** (the Studio's own) |
| Zoom Toolbar: Zoom, Rotate | painted by the toolbar | `ZoomToolbar.cpp` | **STAYS** (the user's word, 2026-12-03): the standard's origin, the same look, pictures pinned |
| Perspective bar: Density, Opacity, Thickness, Hue | `PerspSlider` | `StoryboardPage.cpp:737`, made at 5116-5128 | **STAYS** (the user's word, 2026-12-03): the same look, pictures pinned |

## 2. Icons

None known. (The Symmetry icon and the two bulbs were brought to their neighbours' colour and
weight in batches H, OS-1 and LR.)

## 3. On and off - all STAYS (the rule is for switches made from now on) but the last row (GA-c)

| Control | "On" today | Where |
|---|---|---|
| Tools bar: the active tool | solid `#7c6ef6` fill, no border | `StoryboardPage.cpp`, tools bar |
| Size bar: Flip | solid purple fill | `StoryboardPage.cpp:4666` |
| Text tool buttons made by `toolButton()` | solid accent fill, dark text, bold | `StoryboardPage.cpp:166` |
| Timeline rows: lock, eye, speaker | the ICON turns purple (`kTrackControlActive`) | `AnimaticTimeline.cpp`, `SankoTimelineTheme.h:26` |
| Dialog choices (Resize, Stage Margin) | `#2a2456` ground, accent border | `ResizeProjectDialog.cpp:55`, `StageMarginDialog.cpp:109` |
| The canvas's old view bar: Flip | blue `#4b82b6` fill | `DrawingCanvas.cpp:4735` (dead code: goes with the view bar, section 1) |
| Move bar on a drawing: Pivot Point, Skew, Distort, Perspective, Warp (every mode button on it) | solid purple fill | `StoryboardPage.cpp`, the Move bar's `ToolButton`s | **NOT A STAYS - GA-c** (the user's word, 2026-12-05): becomes the section 3 look (border and 28 % ground), as the bar on an animated layer or group already is, so the bar looks the same everywhere; the check (gab-2)'s control encodes the solid purple and changes then. Take this row out when GA-c is built |

## 4. Tooltips that say more than a name and a key - DONE in the UI tidy-up round

Descriptions, sentences, two-part or HTML tips. Each was shortened to the name and key in the UI
tidy-up round (the list below is the one of 2026-12-01, kept as the record; the round's report
gives each tip's old and new words); one of a kind that stays (below) was left. The gate now
reads every tip of the running app ((uirules-e)): a new description fails it.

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

Short phrases, looked at one by one in that round: `Mute / unmute the sound` (Mute), `Hide the
timeline` (Hide Timeline / Show Timeline), `Clear the loop region` (Clear Loop), `Ruler in
frames` (Frames), `Ruler in timecode` (Timecode), `Current | Previous` (Current and Previous
Color), `Back to Storyboard` (a name: kept), `Delete entry` (Delete Entry), `Close panel` (Close
Panel), `Drag to move`, `Flip the view horizontally`, `Reset rotation to 0°` (gone with the dead
view bar), `Previous camera key` (Previous Key), `Next camera key` (Next Key), `Show / hide layer`
(Hide Layer / Show Layer, as the timeline's eye), `Expand / collapse group` (Collapse Group /
Expand Group), `Lock / unlock layer` (Lock Layer / Unlock Layer).

**STAYS** - three kinds of tooltip are not a name by the user's word: a greyed-out menu
entry's reason (`sankoGreyWithReason`), a cut-short note's whole text (`StatusNoteBar`), and the
timeline's data tips (a camera key's, a frame block's). A data tip set outside the timeline's
own drawing carries `setProperty("sankoDataTip", true)` so the gate leaves it: the volume's
"Playing through: ..." and the 3D mark's file tip on a Layers row (its file, or why it is
missing - round 3B's, Figma C3-1; **STAYS** a data tip, the user's word of 2026-12-03).

## 5. Notes that are not in the status bar

Over the canvas: none known but the two exceptions (readouts at the pointer, the Perspective
prompt).

Over the TIMELINE, as tooltips at the pointer:

| Where | What | Mark |
|---|---|---|
| `AnimaticPage.cpp:1917` | a refusal at the pointer | **DONE** (UI tidy-up round): the status bar, amber |
| `AnimaticTimeline.cpp:1056` | a row control's refusal ("why") | **DONE** (UI tidy-up round): the status bar, amber |
| `AnimaticTimeline.cpp:530` | the drag chip | **STAYS** (a readout) |
| `AnimaticTimeline.cpp:3638` | a clip's chip | **STAYS** (a readout) |
| `AnimaticTimeline.cpp:5502` | an item's tip | **STAYS** (a data tip) |
| `AnimaticTimeline.cpp:363` | the "?" help | **STAYS** (the user's word, 2026-12-03) |

## 6. Selection outlines - all STAYS

The selected frames in the FRAMES lane are white, 2 px: the rule, and only theirs. Purple by
the user's word: the selected panel's thumbnail in the strip, the selected Layers row, the
selected clip on the timeline, the Move tool's box and the 3D layer's box. (The camera frame's
handles are purple too; they are not a selection outline.)

## 7. Popovers and pickers

| Popover | Differs how | Where | Mark |
|---|---|---|---|
| Ease popover | corners 6 px (the rule: 8) | `StoryboardPage.cpp:8570` | **DONE** (UI tidy-up round): 8 px |
| Depth popover | names Inter | `LayerDepthPopover.cpp:264` | **DONE** (UI tidy-up round): Segoe UI |
| Depth popover | ground `#1e1e1e` (the rule: `#161616`) | `LayerDepthPopover.cpp:264` | **UT2**: `#161616` (the user's answer 1 of 2026-12-03) |
| Flyouts (Select shapes, Shapes) | ground `#212121`, radius 4, their own Figma (128:374) | `StoryboardPage.cpp:527` `RoundedPopupFrame` | **STAYS** (the user's word, 2026-12-03: their own design; the 8 px rule is for popovers) |
| Brush Studio drop-down list | the Studio's own design | `brushlib/StudioControls.cpp:1518` | **STAYS** (the Studio's own, as its slider) |
| Camera bar: the Ease menu; Stage bar: the presets menu | each opened UNDER its button (the rule since 2026-12-01: above the bar, never over the timeline) | `StoryboardPage.cpp`, `createCameraBar` and `createStagePanel` | **DONE** (UI tidy-up round; the user's answer 3 of 2026-12-01): above their buttons, clear of the timeline |

The Windows colour picker: not used anywhere (`QColorDialog` is not in the sources). Windows'
own boxes still used for other things (not a rule today, listed for the user): `QInputDialog`
for a brush's or a set's name (`brushlib/BrushLibraryPanel.cpp:824, 1045`); `QMessageBox` for
questions and warnings.

## 8. Text fields

| Field | Break | Where | Mark |
|---|---|---|---|
| Camera popover (Quick Move): Zoom, Move, Turn | Ctrl+Z with the popover open did nothing | `StoryboardPage.cpp:5493-5504` | **DONE** (UI tidy-up round, (qm.z)) |
| Repeat popover: times, frames | Ctrl+Z with it open | `StoryboardPage.cpp:19472, 19484` | **DONE** ((fb.z)) |
| Depth popover's field | Ctrl+Z with it open | `LayerDepthPopover.cpp:275` | **DONE** ((dp.z)) |
| Ease popover (the camera's and a layer's) | Ctrl+Z with it open | `StoryboardPage.cpp:8570` | **DONE** ((ea.z), (lm.z)) |
| Stage bar: Left, Top, Right, Bottom | Ctrl+Z while a number is typed is the field's own (it does not undo the last step); every press on the bar - a button too - gives the bar the keyboard, not only a press on a field | `StoryboardPage.cpp`, `StageBar`, `createStagePanel` | **UT2** (the user's answer 5 of 2026-12-03: as the 3D bar - the keyboard only when a field is pressed; Ctrl+Z while typing drops the typing and undoes) |
| Camera and Repeat popovers, Preferences > Recovery | stock `QDoubleSpinBox` / `QSpinBox` | `StoryboardPage.cpp:5493-5504, 19472, 19484`, `MainWindow.cpp:1637` | not marked: no rule is broken by the class |
| Timeline: a clip's length, the shot's frames, the mood; Consistency Board: name, tags; Layers: rename | plain `QLineEdit` | `AnimaticTimeline.cpp:3516`, `StoryboardPage.cpp:11424, 11440, 15691`, `ConsistencyBoard.cpp:482-576` | not marked: no rule is broken by the class |

No field sits in a floating bar that refuses the keyboard any more: the Stage bar and the 3D
bar accept it, and the gate now fails when a field is put in a window that refuses focus.

## 9. Fonts - DONE in the UI tidy-up round

No string of the code names Inter now (comments that say a Figma frame was drawn in Inter stay);
the gate's (uirules-f) fails a new one. The list of 2026-12-01 said Windows drew Segoe UI for
the missing "Inter" and nothing would look different: WRONG. Qt drew **Tahoma** for it (measured
by (uirules-f) through `QFontInfo`: "drew 'Tahoma' for Inter"), so the change IS visible - the
Layers rows, the Colors panel's title, the Depth popover, the New Project dialog and the other
places below now read in Segoe UI (the Layers panel's narrowest width went 220 -> 209 px; the
row pins (rp) were re-pinned and (cp0) reads "Segoe UI"; before and after pictures in the round's
report). "Inter" was named in 58 places of 15 files: `StoryboardPage.cpp` 13, `brushlib/BrushSettingsStudio.cpp` 11,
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

Built in the UI tidy-up round (2026-12-03):

6. **Tooltips** ((uirules-e)): every widget's and action's tip in the running app is one line
   with no HTML and matches `Name` or `Name (Key)` (two keys once: `Select (M, L)`), the three
   kinds that stay excepted (a greyed widget's reason; data tips marked `sankoDataTip`). It judges
   the SHAPE (`uirules::tipIsName`: at most 48 characters and 5 words, no `. : ; | ! ? ( )` in the
   name, a capital or digit first), not Title Case: "Hide the timeline" passes it, so a short
   phrase in sentence case is caught only by reading the diff. A greyed (disabled) widget's tip
   is skipped as a reason, whatever it says.
10. **Fonts** ((uirules-f)): "Inter" in no string of the sources.
12. **One grey for an off entry** ((uirules-g)): every menu sheet's `:disabled` colour is `#5c5c62`.
13. **Ctrl+Z in a popover** ((ea.z), (lm.z), (qm.z), (dp.z), (fb.z)): real keys with the popover
    up close it and undo / redo the page's history; Esc only closes it.
14. **A corner's pointer** ((ut-a1) to (ut-a4)): a 3D layer's Move box, as SKILL.md section 14.
    Since hand test UT2's fix (2026-12-04), **every handle's pointer as Windows shows it** ((ut2r-0)
    to (ut2r-33), slice `ut2r`): corners, sides and turning zones of a drawing's Move box, an
    animated drawing's keys' box and a 3D layer's box, with the view turned by the Zoom Toolbar and
    by R, flipped by its button, reset by Shift+R under a resting pen, the box turned by the pen,
    and mixes; every move of corner, side and turning drags, and a move from Windows with no button
    in the middle of a drag ((ut2r-m9), (ut2r-m9c)).

Still proposed:
7. **Notes**: every `sayWarning` is amber `#f5a623` and every `sayNote` grey `#999999` - already
   held by the checks of each note; a single walk over all of them could replace the scattered ones.
8. **On and off**: for each switch made from now on (a list in the check), the icon's pixels are
   the same on and off; the ground and border are the rule's.
9. **Popovers**: every `Qt::Popup` window's ground and edge are `#161616` / `#2a2a2a`, its corners
   8 px, a close from code leaves no "replay" mark; one opened from a bar stands above the bar and
   clear of the timeline.
11. **Colour literals**: no new `#rrggbb` in a diff where `SankoTheme.h` has the colour (a check
    of the diff, not of the app).

## 10. The pointer over a box's handles (SKILL.md section 14, the user's word of 2026-12-03 and of hand test UT2, 2026-12-04)

| Where | Break | Mark |
|---|---|---|
| A 3D layer's Move box, and its keys' box when animated | the four arrows over a corner and during the drag | **DONE** in the UI tidy-up round ((ut-a1) to (ut-a4)) |
| A drawing's Move box (`DrawingCanvas::updateXformCursor`) | each corner's arrow is chosen by the handle's NAME - top-left and bottom-right "\", the other two "/" - not by where the corner sits on screen: with the view flipped or turned past 45°, or the box itself turned, a corner shows the other diagonal. (Held through the drag, as the rule asks.) | **UT2** (the user's answer 3 of 2026-12-03: the arrow along the corner as seen on screen) |
| An animated DRAWING layer's keys' Move box | its corners show the Move tool's four arrows, hovering and dragging (the corner arrow is the 3D layer's only) | **UT2** (the user's answer 3: the diagonal arrows on its corners) |
| Every box's corners (round UT2's `cornerArrowOnScreen`, the 3D layer's `modelCornerCursorAt`) | "\" or "/" by the quarter of the box the corner sits in: a box turned about 45° (a diamond) showed "\" on all four corners (hand test UT2, step 4) | **FIXED** after hand test UT2 (2026-12-04): the corner's diagonal, nearest of Windows' four arrows ((ut2r-m4), (ut2r-p1), (ut2r-31)) |
| A drawing's Move box's SIDE handles | across or up-and-down by the side's NAME, whatever the turn: wrong with the view turned 90° (hand test UT2, step 2) or the box turned | **FIXED** after hand test UT2: across the side as seen; Skew along it ((ut2r-m1) to (ut2r-m7)) |
| A drawing's Move box's CURVED turning arrow | the glyph of the corner's NAME (the top-left's always bent up-left), whatever the view or the box; it did not follow during a turning drag (hand test UT2, steps 2 and 3) | **FIXED** after hand test UT2: bent round where the corner points on screen, following through the drag ((ut2r-m0) to (ut2r-m7)) |
| An animated drawing's keys' box's turning zone | the Move tool's four arrows where a press turns the box | **FIXED** after hand test UT2: the curved arrow of the nearest corner, following through the drag ((ut2r-p0) to (ut2r-p3)) |
| A box's handle under a RESTING pen when the view changes (Shift+R, R let go) | the old handle's arrow stayed until the pen moved | **FIXED** after hand test UT2 ((ut2r-m8)) |
| A drawing's Move box: a move from Windows with NO BUTTON between a drag's press and its lift (Windows' own pointer resting on the window while windows change round it) | taken for a hover: the four arrows; a corner's or a side's arrow did not come back for the rest of the drag (gate UT2R, 2026-12-04: one wrong reading in (ut2r-m7)) | **FIXED** 2026-12-04: the drag's arrow stays until the lift ((ut2r-m9), control (ut2r-m9c)) |
| The shot camera's frame (`shotCameraUpdateCursor`) | its corner arrow and its curved arrow by the quarter of the frame the corner sits in, as the boxes' were before hand test UT2's fix: wrong for a frame turned near 45° and for the view turned about 30° (10 of the 19 (camh) checks failed on it); a move with no button mid-drag ended the drag; the turning arrow did not follow through the drag; nothing changed under a resting pen when the view turned | **FIXED** 2026-12-04 in group animation's first round (the user's word: follow section 14): (camh-0) to (camh-11), not committed before hand test GA-a |

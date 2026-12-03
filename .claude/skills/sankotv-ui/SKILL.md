---
name: sankotv-ui
description: SankoTV's UI rules. Read this BEFORE any task that adds or changes a slider, button, icon, popover, menu, tooltip, colour picker, text field, selection outline or status-bar note in SankoTV - and before proposing one in Figma, writing its checks, or reviewing a diff that touches one. It says which existing SankoTV widget to use, the exact colours, sizes and fonts, and how the control must be checked.
---

# SankoTV UI rules

The user's decisions, gathered from the code, HANDOFF.md and their answers (written 2026-12-01;
reviewed by the user the same day, their eight answers written in).
A rule here is the user's word: do not bend it for convenience. Where the code today disagrees
with a rule, the rule wins for new work; the known breaks are in [rule-breaks.md](rule-breaks.md).
Those marked TIDY-UP there are mended in the **UI tidy-up round** (after Camera Phase 3's round
3E, before group animation) and not before; those marked STAYS are the user's word: leave them,
and do not copy them into new work.

## 0. Before adding any control

1. **Use the existing SankoTV widget** (section 10 lists them). Open the neighbouring control's
   code and copy its class, numbers and helpers. Never a stock Qt control, never a new look.
2. **If there is none: propose it in Figma and STOP** for the user's approval (the area
   "Claude Code please Start new design here 002"; memory note *Figma Proposal Frames*). Nothing
   is built before the answer.
3. Read numbers, never guess them: colours and line weights come from the neighbours' SVGs and
   code; sizes from the Figma frame, divided by the frame's scale.

## 1. Sliders

- **Every slider is `SankoStandardSlider`** (`app/src/SankoStandardSlider.h/.cpp`), the Zoom
  Toolbar's slider as a widget. For a colour: its hue variant, `Kind::Hue`.
- **Never** `SankoSlider` (the older one with a round knob), `QSlider`, or a new slider class.
- **The older horizontal sliders become `SankoStandardSlider`** in the UI tidy-up round (Layers
  Opacity, the Depth popover, Shapes' Stroke and the like: rule-breaks.md, section 1).
- **Three stay as they are** (the user's word): the vertical Brush size and Brush opacity, the
  vertical audio volume, and the Brush Settings Studio's own `StudioSlider` (inside the Studio,
  use `StudioSlider`, as CLAUDE.md says). The standard slider is horizontal only: a NEW vertical
  slider is a control SankoTV does not have (section 0, point 2).
- Use:
  ```cpp
  auto *s = new SankoStandardSlider(QStringLiteral("Opacity"));        // or (..., SankoStandardSlider::Kind::Hue)
  s->setRange(0, 100);  s->setValueSuffix(QStringLiteral("%"));  s->setValue(v);
  connect(s, &SankoStandardSlider::valueChanged, ...);   // show it live
  connect(s, &SankoStandardSlider::dragFinished, ...);   // ONE undo step per drag (dragStarted opens it)
  ```
  Hue: range 0 to 359, `setSwatch(colour)` shows the colour chosen. Examples: Preferences >
  Camera and > Onion Skin (`MainWindow.cpp`).
- Its look is fixed (do not restyle): 160 px wide by default (`kStandardWidth`; it may be made
  wider for a long range - the 3D bar's boxes use 240), 25 px high; label top left
  9 px semi-bold `#cccccc`, value top right 8 px; track 10 px high `#333333` radius 2, 14 px below
  the top; fill `#4b4397` to `#7c6ef6` under a 10 % white sheen; dragger 20 x 10 `#b3b3b3` radius 1.
- The Zoom Toolbar's own two tracks and the Perspective bar's sliders are painted by their own
  code and their pictures are pinned: leave them, and do not copy their code.
- A test target that lists its own sources needs `SankoStandardSlider.cpp` added when a file it
  compiles starts using the slider.

## 2. Icons

- An icon has **the same colour and the same line weight as the icons next to it**, read from
  those icons' SVGs (`app/icons/`, `:/icons/...`) and the code that draws them. Never guessed.
- **Drawn exactly as the user's Figma gives it** (shape and proportions). Mind the frame's scale:
  the tools bar is drawn at 1.4x in Figma (a 42 px button is 30 px in the app); other frames are
  at 2x or 4x. A stroke in the SVG = the weight wanted in the app x the frame's scale.
- Weights measured in the app: tools bar 1.0 px (Brush, Eraser, Fill) and 1.2 px (Select, Move,
  Undo, Redo, Symmetry); the timeline's row controls (Eye, Speaker, Onion Skin bulb) about
  1.17 px in `kTrackControl` `#a4a7ae`; the panel strip's (Duplicate, Delete, Light Table bulb)
  about 1.3 px in `#cccccc`. Neighbours do not all share one weight: say which one you matched.
- Measure, do not eyeball: draw the icon as the app does, 32 times larger, and read the stroke
  on its ridge (memory note *Toolbar Icon Weights*; the check "(sy2) its lines are as heavy as its
  neighbour's" does it in the gate). Send the user a picture of the icon beside its neighbours at 4x.
- An icon taken from an icon set needs the licence check first (CLAUDE.md rule 13).

## 3. On and off

- **"On" is the purple border and the purple background only. Nothing is added to the icon**: no
  dot, no badge, no colour change of the drawing.
- Numbers (the Light Table and Onion Skin buttons): border 1.5 px `#7c6ef6`; background the
  accent at 28 %, `rgba(124,110,246,71)`. Off: the button's usual ground and border.
- **This is the rule for every switch made from now on.** Two older designs stay as they are
  (the user's word) and are not copied: the tools bar's SOLID purple fill (the active tool,
  Flip) and the timeline's lock, eye and speaker, whose ICON turns purple.
- Picture: `pictures/on-off-bulbs-beside-neighbours-x4.png`.

## 4. Tooltips

- **The name and its key, nothing else, on one line**: `Light Table (Shift+L)`, `Onion Skin (O)`,
  `Zoom to Frames`. No description, no "click to...", no second line, no HTML.
- What a control does or why it refused goes to the status bar's note (section 5).
- **Three kinds of tooltip are not a name, and stay** (the user's word): (a) a greyed-out
  entry's tooltip says why it is off; (b) a note cut short with "..." shows whole as its tooltip;
  (c) the timeline's data tips ("Key 3 · pinned to ...", "24 frames").
- The older tooltips that describe (rule-breaks.md, section 4) are shortened to the name and key
  in the UI tidy-up round. Never write a new one.
- Never style a tooltip yourself: all are drawn in the one tooltip style (`SankoNoteStyle.h`,
  `SankoTip`).

### Menus

- An entry is its short name, its key at the right (the action's shortcut).
- A greyed-out entry keeps its name; why it is off is its tooltip (`sankoGreyWithReason`, the
  user's rule of 2026-11-13).
- **A switched-off entry is drawn grey, `#5c5c62`, in every menu** (the user's word, 2026-12-02,
  after hand test 3E step 6: the layer menu's greyed "Same Angle as Previous Panel" looked live).
  A menu style sheet that gives `QMenu` its own `color` colours EVERY entry, the off ones too,
  unless it also has both of these - copy them into every new menu sheet:
  ```css
  QMenu::item:disabled { color: #5c5c62; }
  QMenu::item:disabled:selected { background: transparent; color: #5c5c62; }
  ```
  `SankoTimelineTheme::kSpeedMenuSheet` has them. A menu with no style sheet is drawn grey by the
  style itself.
- **"Greyed" is checked from the picture, never only from the action's state**: `isEnabled()`
  and the tip say nothing of what the user sees. Grab the menu (opened the user's way) and compare
  the off entry's words with a live entry's of the same menu, at rest and with the pointer on the
  off entry: `menuink::of` and `menuink::greyBeside` in `ProjectLifecycleTest.cpp` (the off entry
  at most 0.6 of the live one's ink, at least 0.2). The gate holds every menu sheet in the
  sources to this by itself (rule-breaks.md, "Checked in the gate", 5).
- The click that closes a menu never reaches the canvas under it (the check "(ct)").

## 5. Notes

- **Every note is in the bottom status bar**: `StoryboardPage::sayNote` (grey, information) or
  `sayWarning` (amber, a refusal or a warning); a tool's standing note through the canvas's
  `toolNoteText`. Grey `#999999`, amber `#f5a623`, 12 px, a `#3a3a3a` separator either side.
- **Nothing is written over the canvas** - no chip, no label, no tooltip-at-the-pointer note.
  The two exceptions the user named: **the readout at the pointer** during a drag, and **the
  Perspective tool's vanishing-point prompt** (never move it).
- **Over the timeline too**: a refusal goes to the status bar, never to a tooltip at the pointer
  (the ones shown there today move in the UI tidy-up round). A drag's chip at the pointer is a
  readout and stays there.
- Picture: `pictures/note-grey.png`, `pictures/note-amber.png`.

## 6. Selection outlines

- **White, 2 px, for the FRAMES lane's selected frames only**, drawn inside the frame
  (`AnimaticTimeline::kDrawingSelectionW`).
- The selected panel thumbnail, layer row and clip, and the Move tool's box, **stay purple**
  (the user's word). A new kind of selected thing is shown in its Figma proposal first.

## 7. Popovers

- **In the look of the Ease and Camera popovers**: a `Qt::Popup | Qt::FramelessWindowHint`
  window, ground `#161616`, a 1 px `#2a2a2a` edge, **corners of 8 px for every popover** (the
  Ease popover's 6 becomes 8 in the UI tidy-up round); titles `#e5e5ed` 12 px, labels `#9a9aa2`
  11 px; buttons `#1f1f22` with a 1 px `#2a2a2a` edge, radius 6, hover = accent at 14 % with an
  accent edge.
- It opens beside what opened it, never over it; closes on Esc, on a press elsewhere, and after
  a pick. Code: `EasePopover`, `QuickPopover` (`StoryboardPage.cpp`).
- **A popover opened from a bar opens ABOVE the bar** - below it only when there is no room
  above - and **never covers the timeline or its playback controls**.
- **Ctrl+Z, Ctrl+Y and Ctrl+Shift+Z close it and undo / redo** (section 9). The older popovers
  (Ease, Quick Move, Depth, Repeat) get this in the UI tidy-up round.
- Every close from code goes through a `closeNow()` that sets `Qt::WA_NoMouseReplay` before
  `close()`, and its checks include "a press that closes a menu over the canvas does not reach
  the canvas" (memory note *Qt Menu Replay Flag*).

## 8. The colour picker

- **`SankoColorPicker::getColor(initial, parent, title)`** (`app/src/SankoColorPicker.h`) for every
  "Custom..." colour. **Never the Windows picker** (`QColorDialog`).

## 9. Text fields

- A field **takes the keyboard when it is clicked**, and a popover with a field puts the
  keyboard **in its field when it opens**. **Enter applies, Esc cancels** (the old value back),
  and the keyboard then goes back to the canvas.
- **Ctrl+Z, Ctrl+Y and Ctrl+Shift+Z still work around them**: while a number is typed they drop
  it, give the keyboard back and undo / redo; with a popover open they close it and undo / redo,
  as everywhere else (`StageField::onUndoRedo`).
- A press on a field selects its whole number, so what is typed replaces it
  (`StageField::selectsOnPress`); once something is typed, a press places the caret.
- **In a floating bar** a field gets no key unless the bar says it has fields: a
  `FloatingToolWindow` refuses the keyboard, and a field in it then shows a click's selection and
  nothing more (hand test 3C). Call **`setTakesKeyboardForFields(true)`** on the bar (the 3D bar,
  `Model3DBar`): it then takes the keyboard when a FIELD is pressed and only then - a press on a
  button or on the bar leaves the keyboard at the canvas. After Enter or Esc give it back:
  `canvas->window()->activateWindow(); canvas->setFocus();`.
- **A popover opened from such a bar** opens with the main window active: use
  `StoryboardPage::afterKeyboardBack(...)`. Qt does not hear of a new active window while a
  popup is up, and a popover opened while the bar had the keyboard hands the keys to the bar's
  field when it closes.
- Classes: `StageField` in bars and popovers (`onEnter`, `onEscape`, `onFocus`, `onUndoRedo`),
  `StudioTextField` in dialogs. Never an unstyled `QLineEdit`.
- A bar's field: text `#dddddd` on `#111111`, a 1 px `#2a2a2a` edge, radius 3, 22 px high, centred.

## 10. The widgets SankoTV already has

| Need | Use | Where |
|---|---|---|
| Slider, hue slider | `SankoStandardSlider` | `src/SankoStandardSlider.h` |
| Colour | `SankoColorPicker::getColor` | `src/SankoColorPicker.h` |
| Note, refusal | `sayNote`, `sayWarning`, `toolNoteText` | `StoryboardPage`, `DrawingCanvas` |
| Tooltip | `setToolTip("Name (Key)")` | style: `src/SankoNoteStyle.h` |
| Greyed menu entry with its reason | `sankoGreyWithReason`; the menu's sheet with the two `:disabled` rules (section 4, "Menus") | `src/SankoNoteStyle.h` |
| Floating bar over the canvas | `SelModBar`; with fields: `setTakesKeyboardForFields(true)` (as `Model3DBar`) | `StoryboardPage.cpp`, `src/FloatingToolWindow.h` |
| Popover | as `EasePopover` / `QuickPopover`; with a slider and a field: `Model3DSlideBox` | `StoryboardPage.cpp` |
| Where a popover or a menu opened from a bar goes | `sankopop::fromBar` (above the bar, clear of the timeline) | `src/SankoPopoverPlace.h` |
| A menu of choices from a bar's button, the one in use ticked | the Camera bar's Ease menu (its style sheet and drawn tick; the 3D bar's Look menu copies it) | `StoryboardPage.cpp` |
| Field | `StageField`; in dialogs `StudioTextField` | `StoryboardPage.cpp`, `src/brushlib/StudioControls.h` |
| Small on/off switch (26 x 14) | `CamSwitch`; in a bar with its label before it (the Camera bar's `addSwitch`: Animate, Safe Area; the 3D bar's Lines and Guides), the label greyed with it (`#666666`) | `StoryboardPage.cpp` |
| Tools-bar icon | `figIconPixmap`; strip: `stripIconPixmap` | `StoryboardPage.cpp` |
| Colours | `SankoTheme.h` (`kAccent` and friends); the timeline: `SankoTimelineTheme.h` | `src/` |

## 11. Numbers

| What | Value |
|---|---|
| Accent (purple) | `#7c6ef6` = rgb 124,110,246; light `#9e94f8`; hover `#8d80f8` |
| "On" | border 1.5 px `#7c6ef6`, ground accent at 28 % |
| Hover of a flat button | accent at 14 %; pressed 26 % |
| Note grey / amber | `#999999` / `#f5a623` |
| Bar and popover text | `#cccccc`, `#dddddd`; titles `#e5e5ed`; labels `#9a9aa2`; off `#666666` |
| A switched-off menu entry | `#5c5c62`, also with the pointer on it (no highlight) |
| Popover, Stage bar ground / edge | `#161616` / 1 px `#2a2a2a` |
| Floating bar ground | `rgba(33,33,33,0.65)`, radius 8, no border (solid `#212121` over a bright picture) |
| Field | `#dddddd` on `#111111`, 1 px `#2a2a2a`, radius 3 |
| Divider in a bar | 1 x 24 px `#4d4d4d` |
| Tooltip | `#dddddd` on `#161616`, 1 px `#2a2a2a`, radius 6, padding 4 x 8 |
| Selection outline | `#ffffff`, 2 px |
| Icon greys | timeline rows `#a4a7ae`; panel strip and bars `#cccccc` |
| Fonts | **Segoe UI everywhere** (the app's UI font); never name Inter - it is not bundled, and the names left in font lists go in the UI tidy-up round. Bars and notes 12 px; slider label 9 px semi-bold, value 8 px; a `QToolButton`'s font in POINTS (9 pt) |
| Sizes | tools-bar button 30 x 30; bar button 30 high; timeline row control 20 x 20; strip button 44 x 30 |

Do not add a colour literal when `SankoTheme.h` has the colour (`SankoTheme::themed("...%ACCENT%...")`).

## 12. Checks

- **Anything the user types into or presses is checked the user's way**: a press on the control
  through the window system, real keys through the window to whatever has the keyboard, then the
  effect read from the model. **Not a test hook** that sets the text or calls the handler: a hook
  proves the handler, not that the control can be reached (hand test 3C, step 10).
- The helpers are in `ProjectLifecycleTest.cpp`, namespace `l3k`: `penClick(widget, at)` (it
  asks the window Windows' own question, WM_MOUSEACTIVATE, and activates it only on a yes),
  `key(...)`, `type("45")`, `until(...)`. Copy the (l3k-a) to (l3k-l) checks for a new field,
  button or popover. Also check where the keyboard is AFTERWARDS (`QApplication::focusWidget()`
  and `QGuiApplication::focusWindow()`): two real faults were found only that way.
- **A look is checked from the picture** of the control as it is drawn - greyed, on and off, a
  colour - not from its state alone (hand test 3E, step 6: an entry that was off, with the right
  tip, was drawn like a live one, and its check had read only `isEnabled()`).
- A `...ForTest` hook may cover the many value cases only after that one real check exists.
- Never name a variable `small`, `near` or `far` in a check (windows.h).
- Each check has a control and a red run; none is judged by the clock.
- The gate checks some rules by itself: see [rule-breaks.md](rule-breaks.md), "Checked in the gate".

## 13. Pictures (`pictures/`)

- `on-off-bulbs-beside-neighbours-x4.png` - on and off, beside their neighbours, 4x.
- `note-grey.png`, `note-amber.png` - the status bar's note.
- `colour-picker-figma-634-702.png` - the SankoTV colour picker (the user's Figma).
- `standard-slider-x4.png`, `hue-slider-x4.png` - the standard slider and its hue variant, 4x.
- `lens-box-x2.png` - a popover with the standard slider and a field, its number selected, 2x.
- `3d-bar-x2.png` - a floating bar with fields, buttons and dividers, 2x.

The last four are the app's own widgets, saved by the `uirules` checks when `SANKO_UI_PICTURES`
names a folder (`SANKO_LIFECYCLE_ONLY=uirules`): run that again after a look changes.

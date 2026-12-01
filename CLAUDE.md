# SankoTV

SankoTV is a Qt6 / C++17 desktop application for animation directors — a
storyboarding and animatic tool with a real drawing engine. It is a mature
codebase (~5,200 commits): work inside its existing conventions, do not
propose fresh ones.

Recent work, discharged decisions, and deferred items live in the imported
handoff — keep that file current instead of duplicating its content here:

@HANDOFF.md

## What the app does

A director takes a screenplay through a pipeline of screens:
**Dashboard → Script Editor → Storyboard workspace**, with a
**Consistency Board** off the workspace for character/prop reference.
The Script Editor parses a screenplay into scenes; the workspace is where
everything else happens (the heart of the app): the Panel Strip on top,
the drawing canvas in the middle, and the **animatic timeline** underneath
— panels are drawn, timed and played back without leaving it. There is no
separate Animatic screen any more. The work leaves through **File >
Export**: the film as an MP4, the panels as PNGs, the board as a PDF.
The Generation screen (panels sent to
fal.ai for AI video) has been REMOVED: the application contains no network
code and reads no API key. The take data that screen wrote is still loaded
and saved by ProjectIO, exactly as saved, with no UI — Lifecycle (am) is
the only thing guarding it; HANDOFF "Pass 3" names the commit to revive
the page from.

## Architecture

- **Model:** `Scene → QVector<Panel*> → QVector<Layer>`; a Layer holds an
  ARGB32_Premultiplied QImage. Layer groups are one level deep.
- **Canvas resolution is project-driven** (two-level authority): at load,
  the artwork's real pixel size wins over the manifest
  (`ProjectIO::projectFromJson` reconciles; a mismatch shows one dialog and
  the next save corrects the file — artwork is never rescaled, cropped, or
  discarded). At runtime `Panel::canvasSize()` (first layer's pixels) is
  the truth; `DrawingCanvas::canvasSize()` forwards to the active panel.
  Every layer factory takes a required QSize — never add a size default.
- **Save format:** `.sankotv` JSON plus sibling PNGs, serialized in
  `src/ProjectIO.{h,cpp}` (version stays 1). **Load never consults the
  disk to decide what a record says** — a take's status and the audio
  path are kept as saved whether or not their files are present; "missing"
  is a display state, never a rewrite. **Media a project owns lives in
  `<name>_assets`, is named relative to the manifest, and is carried by
  Save As**, as panel images are — built for the AUDIO TRACK 2026-10-04
  (HANDOFF "The audio track travels with the project"). Import, Locate and
  Copy Audio Into Project copy the file in FIRST (`ProjectMedia::adopt`)
  and the track names the copy; a save whose assets folder does not hold
  it yet copies it in before any image and before the manifest. Nothing in
  an assets folder is ever overwritten or deleted by the app — a taken
  name is reused if identical, else stepped past (`name (2).wav`); undo
  and Remove leave the file. An absolute `audioPath` is an OLD project's
  LINKED track: it loads and saves back byte for byte, says "linked" on
  its label, and converts only by the artist (Copy Audio Into Project, or
  Locate) — never by a save. Two deliberate 960×540
  literals in ProjectIO are migration facts for pre-versioned files —
  do not remove them (each site's comment explains what breaks).
- **The workspace is ONE set of panels with two views** (`StoryboardPage`
  owns both): the strip shows the current scene, the timeline
  (`AnimaticPage` — a section under the canvas now, the name is historical
  — and `AnimaticTimeline`) shows every scene. The page owns the one
  selection and the one undo history. The timeline only REQUESTS (select,
  move, re-time, context menu) and is told the result
  (`setSelectedPanel` / `refreshStructure` / `refreshTiming`, none of which
  emit) — that is what keeps a selection from bouncing between the views.
  Anything that changes the panel lists must go through the
  `apply…ForUndo` callbacks, which refresh the animatic: its rows hold
  `Panel*` and a stale one is a use-after-free.
- **Playback never touches the drawing canvas.** It shows in a preview
  widget laid OVER the canvas (`AnimaticPage::attachPreview`): switching
  the canvas's panel would commit a floating paste / transform / QuickShape
  and clear the selection. Selecting moves the playhead; playing does not
  select.
- **Timeline keys go to where the POINTER is, never to focus** (Space,
  arrows, Home/End, Esc, Delete — `StoryboardPage::updateTimelineKeys`).
  The canvas needs keyboard focus for the Space pan modifier, so nothing in
  the timeline section may take focus (every button there is `NoFocus`).
- **Every timeline edit is a command on the one undo stack** — a duration
  drag, Import / Remove / Locate Audio, Copy Audio Into Project. None of
  them writes the model directly or emits a "document changed"; the stack
  marks the project dirty. The audio track is WHICH FILE and whether it is
  LINKED, kept whether or not the file is there (`AnimaticPage::audioPath`
  / `audioLinked` vs `audioMissing`); the copy into the project happens
  before the command is requested, so a failed or cancelled copy is no
  edit at all.
- **A track that cannot be heard must say why** (HANDOFF "A track that
  cannot be heard says why", 2026-10-05). Qt's `QAudioOutput` takes the
  system default device ONCE, at construction, and keeps it — an app
  started before the speaker was connected plays "successfully" into a
  device nobody hears, with no error anywhere. So `AnimaticPage` FOLLOWS
  the default (`syncAudioOutput`: on `QMediaDevices::audioOutputsChanged`
  and again at every Play) and never constructs an output it then leaves
  alone. A picked file is asked "can you be read?" before it is copied
  (`AudioFileCheck`, the player AND the export's decoder); a track whose
  file the player cannot open is a display state like missing
  (`audioUnplayable`, bar "CANNOT BE PLAYED"), and no output device at all
  is said on the label. None of these may be made silent again.
- **The picture keeps step with the sound** (HANDOFF 2026-10-16). Every
  seek of the player goes through `AnimaticPage::seekAudio` — Qt drops a
  `setPosition` made before the file has loaded, so it is remembered and
  applied on load, and Play checks the position again. The panel's clock
  is a wall clock that freezes on pause and resumes from where it was;
  `play()` must not zero it. The speeds are given to the player
  (`setPlaybackRate`; pitch kept by Qt's pitch compensation, BEFORE
  SELLING 11). Play waits for the player's position to move before the
  panel timers start (cap one second). Never start the film's timers from
  Play directly again, and never call `m_player->setPosition` directly.
- **The timeline follows the playhead** (HANDOFF 2026-10-16): a 60 Hz
  precise timer in `AnimaticTimeline`, running only while playing, reads
  `AnimaticPage::liveElapsedMsInCurrentPanel()` (const, reads only) once
  per tick and scrolls so the playhead holds a follow point two-thirds
  across. A scroll the user made is never undone by following; jumps move
  the view only if the playhead would be off-screen. Following writes
  `m_scrollX` through `setScrollX` and nothing else — it must never seek,
  scrub, select or hover. **"My scroll" is only what the user does to the
  scrollbar** (2026-10-17): it is read from the bar's `actionTriggered`
  (steps, pages; `SliderMove` only with the handle pressed or during a
  wheel event), never from `valueChanged`, so no programmatic change —
  zoom, Fit, resize, panels, `setSliderPosition` — can hold the view.
  Once following has engaged, a geometry change re-anchors the playhead
  to the follow point. **The wheel over the tracks** (2026-10-17) scrolls
  sideways by `kWheelNotchPx` per notch (tunable, one constant) through
  the scrollbar's own path, so it is the user's scroll for the hold rule;
  Ctrl+wheel zooms around the pointer through following's `setScrollX`
  and never holds.
- **The timeline section is never narrower than its header's floor**
  (HANDOFF 2026-10-18, "Part B"): `MainWindow` sets only a minimum
  HEIGHT, so the window's minimum width is its content's (the docks at
  their minimums plus the central column at its, and the column's
  minimum is the header's floor from `AnimaticPage::layoutHeader`). Do
  not give the window a flat minimum width again. Since Part D
  (2026-10-23) nothing in the header gives way: the zoom is a field, the
  audio name and volume are gone from the header (the Audio track's
  speaker opens the volume), and the floor is one fixed number - keep
  it that way rather than adding a give-way stage. The centre cluster (timecode |
  pill | total | speed, "animaticCentre") is placed by `layoutHeader`,
  not by the row's layout: a new header element goes into the left
  group, the right group or the cluster, never beside them. The tracks' lock / visibility /
  mute live in `src/TimelineTracks.h`; every edit path a lock blocks is
  listed in that HANDOFF section - a new edit path to the SHOTS track
  must ask `refuseShotsEdit()` first.
- **The timeline's look is the user's Figma design** (HANDOFF 2026-10-18,
  "The timeline redesign, Part A"): file Dasktop_UI_test, node 380:644,
  is the source of truth; every colour is a role-named token in
  `src/SankoTimelineTheme.h`, the icons are the design's SVGs under
  `icons/timeline/` rendered by `src/SankoIcons.h`, and the zoom
  controls are the timeline's widgets placed in the page's header
  (`zoomControls()` / `viewControls()`). Change a look value only from
  the design, and never add, drop or move a header element without the
  user: the header's give-way rule (audio name first, then the slider)
  and its floor are theirs.
- **File > Export** (MP4, PNG, PDF) is `src/export/` plus the asking and
  telling in `MainWindow`. All three read `Panel::flattenedPixmap()` —
  never a second idea of what a panel looks like. The MP4 encoder sits
  behind `MovieEncoder`; the one implementation is `MfMovieEncoder`:
  Windows' Media Foundation called directly, so Windows' own H.264 and AAC
  encoders compress and Windows writes the container. Its libraries are
  DELAY-LOADED and nothing in it may run unless `unavailableReason()` is
  empty — a Windows N edition does not have them, and a plain import would
  stop the app from starting. Do NOT route export audio through Qt's
  recorder: it writes 16 kbit/s whatever is asked (HANDOFF "Pass 4"). The
  export believes no encoder: it reads the finished file back and keeps it
  only if every frame is there and the sound track is AAC-LC at the rate
  asked, measured from the file. The film's length is the panels' length —
  audio never shortens or lengthens it. No frame files, no shared temp
  folder; outputs are written beside their name and renamed when complete.
- **The start window** (`DashboardPage`) is where recent projects live:
  three cards plus compact rows (`RecentProjectsView`), thumbnails decoded
  off the paint path (`RecentThumbnails`), store and thumbnail source in
  `RecentProjects` (the thumbnail is the first panel AS THE MANIFEST NAMES
  IT — never a guessed filename). The New Project dialog only creates.
  The menu bar is HIDDEN on the start window; a hidden menu bar kills its
  actions' shortcuts, so `MainWindow::keepMenuShortcutsAlive` attaches
  every shortcut-bearing menu action to the window as well — an action
  added to a menu later needs the same, or its key dies on that page.
- **Drawing:** custom engine (`third_party/SankoPaintEngine`) — procedural
  and imported tips, pressure/tilt dynamics, dual brush, wet edges,
  build-up, colour dynamics, noise, texture. Presets are `.sankobrush`;
  Photoshop `.abr` import is supported.
- **Brush size shown in the UI is the VISIBLE WIDTH, not the engine size**
  (display layer, `src/brushlib/BrushWidthRatio`): display = engine ×
  ratio, where the ratio is MEASURED from the brush and cached by content
  hash — never stored in a preset. The engine, `DrawingCanvas` slots,
  preset files and persisted sizes all stay engine-valued. Convert only
  at the UI boundary (Size CTL bar, library rows, studio Size row).
- **Nothing hashes a brush on the UI thread** (HANDOFF 2026-10-24). A
  brush's content hash PNG-encodes its tip (67 ms per 1254 px tip in
  Release); `BrushPreset` keeps its brush PRIVATE behind `setBrush()`,
  which drops the stored `BrushKeys` (swatch, erase swatch, width), and
  the keys are computed once off the UI thread (the preview worker, the
  model's warm-up) and stored by revision. Library rows and preview
  requests use the stored keys; the codec's encode memo is an LRU bounded
  by bytes, never cleared wholesale. Debug asserts every read of stored
  keys against a fresh hash; the gate pins the work counts (BrushLibrary
  (m1)/(m2)/(m4), Lifecycle (bw)), never the time.
- **The shot camera** (Phase 1A, 2026-10-25; spec
  `Documents\SankoTV-Design\camera\phase1-spec.md`, HANDOFF "The shot
  camera"): one camera per SCENE (`Scene::camera`), keys ANCHORED to the
  panel they were set on (`Panel::uid`, never saved, never copied), their
  time derived from the panels - so no structural command touches a key.
  ONE evaluation path, `src/camera/ShotCamera`: the preview, the SHOTS
  clips, the MP4, the PNG / PDF stills (and, from 1B, the canvas frame)
  all ask `evaluate()` at a frame and draw through it. A neutral camera
  runs the code each of them ran before the camera existed; the canvas
  view (zoom, pan, rotate - the Dev Recorder's `cameraChange`) is a
  different thing and never writes the camera. Phase 1B (the canvas
  Camera tool and the Camera bar): the canvas only DRAWS the camera it is
  given (`DrawingCanvas::setShotCameraProvider`) and ASKS for an edit on
  release (`shotCameraEditRequested`); `StoryboardPage` owns the rules
  (Animate, the single framing, the refusal) and makes every edit one
  `CameraEditCommand`. Navigation input (Space, middle drag, the wheels)
  is handled before the tool sees a press and must never reach it.
- **QuickShape** (`third_party/QuickShapeKit`): hold the pen still after a
  stroke and it snaps to a recognised, editable vector shape.
- **Perspective tool:** tap-created vanishing points, derived horizon,
  stroke snapping onto guide directions.
- **UI is hand-written Qt Widgets** with custom `paintEvent` code; designs
  come from Figma, translated by hand. Use the shared component library
  (`src/brushlib/StudioControls.h`: StudioSlider, StudioChoiceRow,
  StudioToggleRow, StudioSegmentedRow, StudioTipRing, StudioTextField,
  StudioDropdown, `paintCapsule`). Do not use stock Qt widgets — no
  QComboBox, no unstyled QLineEdit, no default button styling.
- **Theme:** `SankoTheme.h` is the single source of colour truth. Accent
  `#7C6EF6` (`kAccent`); `kAccentLight` `#9E94F8` for accent text on dark.
  A button FILLED with the accent takes its hover / pressed / disabled
  colours from the theme too (`%ACCENT_HOVER%`, `%ACCENT_PRESSED%`,
  `%ACCENT_DISABLED%`, `%ACCENT_DISABLED_TEXT%`) — never a literal beside
  the fill. Do not add new colour literals.

## Environment

- Repo root `C:\SankoTv` — git commands must `cd /c/SankoTv` first.
- App at `C:\SankoTv\app`; Qt `C:\Qt\6.11.1\msvc2022_64`.
- CMake is not on PATH: use `C:\Qt\Tools\CMake_64\bin\cmake.exe`.
- The Bash tool needs `export PATH="/usr/bin:/bin:$PATH"`.
- GitHub: https://github.com/a3bashir/SankoTv
- Claude's tool processes run inside the desktop app's MSIX package, so
  the registry and AppData they see are a PRIVATE overlay: registry
  writes never reach the user's real settings, and values once written
  from here read back stale forever. Do not trust `HKCU\Software\SankoTV`
  or the user's brush library as read from a tool. Files differ in one
  way that matters: creating or modifying a file under AppData stays
  private, but DELETING a real file there really deletes it. HANDOFF
  ("Claude's tools do not see the real registry") has the measurements
  and the read-only way to see the live store; `tests/RealStoreView.h`
  is that way in code, and Lifecycle (l) uses it to say which store a
  gate run is guarding.

## Hard rules

Learned from real defects. Follow them exactly.

1. **Report before building.** When a task says "report, then WAIT" —
   investigate, report, and stop. When it says "propose before applying" —
   propose and stop. A stated checkpoint is a hard stop even when you are
   confident. Do not start coding past one.
2. **Verification seams.** Every substantive change gets a temporary test
   executable with lettered assertions covering the listed behaviours. Run
   it in both Debug and Release. Remove the seam and archive it to
   `app/tests/_backups/` before reporting done.
3. **Beware vacuous tests.** Every visibility or absence assertion needs a
   positive control that fails when it samples the wrong place or moment.
   "X is gone" proves nothing until the same sampler, at the same
   coordinates, has seen X while it was there. Real catches include: wrong
   hit region, stale archived artifact, transparent corner pixels instead
   of glyphs, an assertion validating itself, antialiasing sampled instead
   of flat fill.
4. **Nine-family gate.** Keep these green in both configs, runs spaced
   apart: SankoBrushLibraryTest, SankoPaintPixelLock, SankoCanvasBrushLock,
   SankoQuickShapeGeometryLock, SankoDevRecorderTest, SankoCanvasEdgeLock,
   SankoCanvasSizeLock, SankoProjectLifecycle, SankoCameraTest (since the
   shot camera's Phase 1A, 2026-10-25: its 17 NEUTRAL PINS - MP4 frame,
   PNG, PDF page, playback preview, SHOTS clip at four canvas sizes - were
   recorded on f46ccbcc6, before the camera existed, and are what a project
   without camera moves must keep rendering; never re-baselined without
   the user). Preview SHA must stay
   `608366fcb169e5f9cf29a97858db6b2b6fdafe0d0b63e10c3dd1a9d0aadecf46`
   (re-baselined 2026-09-30: the soft-end pencil ladder — 2B flow 0.19,
   4B flow 0.30 / floor 0.36 — moved the swatches, which render at 16 px
   with the brush's flow and curves; before that, 2026-09-29: the
   Painting STAMP pass — all nine of the
   user's scans restored as Tip Shapes on the E1/E2/E3 engine (per-brush
   Area tip sampling from a CPU-built mip chain, seeded texture jitter,
   hardness live on custom tips with every other stamped built-in swept
   to 1.0 = identity, proved byte-identical by the 47-line render dump);
   codec v12; the eraser SHA
   `d312bc9b…` moves WITH it, same commit, per the coupled-pin note in
   BrushLibraryTest); both pixel locks byte-identical
   (`666f7b45…`, `cafcec7f…`), erase baseline `0bc24381…`. The first
   six use 960×540 fixtures; SankoCanvasSizeLock is the variable-resolution
   lock — it draws real pixels at the far edge of five canvas sizes
   (960×540, 1920×1080, 2048×1080, 3840×2160, 777×1013) and locks
   persistence round-trips, migration/mismatch behaviour, cross-size
   staleness, and the flatten-thumb cache at a non-legacy size. What
   remains legacy-size only is SCREEN-PIXEL rendering: EdgeLock samples
   real screen pixels at 960×540 fixtures only — do not claim the gate
   proves variable-size display output.
   **Running it:** `app/tools/run-gate.ps1` runs the nine families and
   prints each exit code with the reason for any failure. Every family
   links `tests/TestHarness.cpp` (through the list in CMakeLists.txt — a
   new family must be added to it), which does two things for a gate
   running unattended on a machine in use: test windows open on ONE
   screen (`SANKO_TEST_SCREEN`, else the launcher's, else the primary;
   each run prints which), and a test that cannot start prints
   `STARTUP FAILED …` and exits instead of waiting on a dialog. The gate
   runs on the REAL platform only — Qt's offscreen platform passes most
   families while measuring a different font engine and a simulated
   screen, and is not to be used for it.
   **A check may not depend on the machine's real pointer, its cursor
   position, or which window is active.** The gate runs on a machine
   someone is using: a hover-driven check passed five times and then
   failed six assertions on unchanged code because the mouse had been left
   over the test window. Anything decided by Enter/Leave or by focus needs
   a seam that takes only the test's own events
   (`StoryboardPage::setRealPointerIgnoredForTest`) and reads the window's
   focus widget, not the application's.
   **Quick check while working, the full gate before every commit** (the
   user's rule, 2026-10-31). Between edits, build incrementally (Release)
   only the targets the change touches and run only the families it can
   reach - e.g. SankoProjectLifecycle for a workspace change,
   SankoCanvasSizeLock for the canvas, SankoCameraTest for the camera
   model - instead of the full gate. The FULL gate (clean builds, all nine
   families, Release and Debug; `bash app/tools/fullgate.sh <tag>`, output
   in `app/build/_probe/split/fullgate_<tag>.log`) still runs once before
   every commit, after the last edit, and is never skipped or shortened;
   report its numbers, not a quick check's. A quick check that passes is
   not a gate result. The gate overlaps what shares no screen: the Debug
   build runs beside the Release families, and the window-free families
   (BrushLibrary, PixelLock, CanvasBrushLock) beside the window families,
   which stay one at a time. **If a check fails only under that load,
   rerun the gate the old way (`bash app/tools/fullgate.sh <tag> serial`)
   before treating it as a real failure, and note it in HANDOFF** (the
   user's rule, 2026-10-31). The log counts PASS on each family's stdout
   only (FFmpeg writes to stderr; the two are kept in separate files) and
   flags a COUNT MISMATCH against the family's own "checks=N"; the exit
   code is the verdict. The brush family writes one report per
   configuration (`app/brushlib_test_Release.txt`,
   `app/brushlib_test_Debug.txt`): read the preview and eraser pins from
   the Release file - no Release rerun after the gate. Builds compile with
   /MP (CMakeLists.txt); it changes how many files compile at once, not
   the code.
5. **Build hygiene.** Kill any running `SankoTV.exe` before building.
   Verify the exe timestamp and the real exit code; grep build output for
   `error C|error MSB|error LNK|Shader baking`. Stale exes have produced
   false results before.
6. **Commit gate.** Do not commit or push without the user's explicit
   "commit and push". Build, verify, report, stop. Never stage
   `app/tests/CanvasEdgeLockTest.cpp` or
   `app/tests/QuickShapeGeometryLockTest.cpp`; if they show modified,
   leave them dirty and say so.
7. **Verification never touches real state.** Use a scratch settings key
   and scratch directories. Never write the real registry, the real brush
   library, or a real project. Assert the cleanup of everything a seam
   creates.
8. **Screen captures** use `QScreen::grabWindow` at native resolution.
   Never use `QWidget::grab()`.
9. **On-canvas chrome gets an opaque backing.** Anything drawn over
   artwork cannot rely on contrast against an assumed background — measure
   ratios over white paper AND over dark ink.
10. **Commit messages are prose that explains WHY** — decisions reversed,
    alternatives rejected, limitations accepted. Long is intentional.
11. **File rewrites.** Modify existing source with the Edit tool only. No
    shell heredocs for C++ content; no Python rewrite-in-place of existing
    files, not even for block deletions. Six incidents so far: five
    heredoc manglings, one Python text-mode rewrite that converted three
    files CRLF→LF. New files get CRLF endings to match the tree. If a
    whole-file operation is unavoidable, work in binary mode and verify
    endings afterwards with `file` and `git diff --stat`.
12. **A promotion reads the user's REAL file, and says that it did.**
    Anything taken from the user's library to become part of the product
    — an override, a saved variation, an imported brush — must be read
    from their real folder through the outside-the-package path, never
    from that path as a tool sees it. A tool sees its own private copy
    wherever one exists (see Environment), and it looks exactly like the
    user's file: HB Pencil was promoted from a copy the user never had,
    hashed and "verified" the whole way. The procedure:
    - List the library folder from OUTSIDE the package (a process created
      with WMI `Win32_Process Create`, writing names, sizes, dates and
      SHA-256 to a path outside AppData) and from inside. Compare. A file
      that differs, or exists on one side only, is a private twin — name
      it in the report.
    - Have the outside process COPY the real file to a path outside
      AppData, check the copy's hash against the outside listing, and
      promote from that copy. Re-check the real file's hash the same way
      at build end; stop if it moved.
    - Report the real path, size, date and hash, that it was read
      outside the package, and whether the tool's view differed.
    - Never tell the user what is or is not on their disk from a tool's
      own view of AppData or the registry.
    - Remember that DELETING is real: removing the promoted file
      afterwards removes the user's file, so it still waits for their
      word.
13. **SankoTV is to be SOLD: nothing new ships without its licence
    reported first.** Do not introduce, bundle or distribute a codec, an
    FFmpeg executable or library, or any other third-party dependency
    until its exact licence and its terms for closed-source commercial
    redistribution have been identified and reported to the user, with
    primary sources. No GPL dependency without explicit approval. Do not
    assume a wrapper (Qt Multimedia, a framework) removes the obligations
    of what it wraps — find out what would actually ship. Unclear means
    flag it, not decide it. Findings are research, not legal advice.
    HANDOFF "BEFORE SELLING" is the list of open items; **no item there
    is marked done without the user's word.**
14. **During a report-only investigation, nothing opens a window or takes
    the foreground on the user's desktop without asking first and waiting
    for their go-ahead.** Permission to investigate is not permission to
    use their screens: a probe that shows a window, a console or a dialog,
    a single test, the app itself — say what will run, on which screen and
    for roughly how long, then WAIT. It happened on 2026-10-04: probes for
    a report opened windows over the user's work and one re-took the
    foreground from Explorer and Photos every time they clicked away
    (measured, 160 ms) — and the "reproduction" it produced was worthless,
    because their own clicks were in it. Reading logs, walking process
    lists and building do not need to ask.
    **THE GATE NEEDS NO ASKING** (the user's decision, same day): every
    test window opens on the Cintiq 22HD, the fixed test screen
    (`tests/TestHarness.cpp`), and the Dell is theirs. So keep it that
    way — run the tests on the Cintiq ONLY, never pass a
    `SANKO_TEST_SCREEN` that sends them elsewhere, and put any probe that
    must show a window there too.
15. **Every finished task ends with the line "ALL DONE", in capitals**
    (the user's rule, 2026-11-01), so they know the work has finished.
    It is the last line of the final message, after the report, every
    time - and only when the task is really finished, never on a pause,
    a question or a checkpoint.
16. **Every hand test runs on fresh test copies, prepared before it** (the
    user's rule, 2026-11-07). Before each hand test, make fresh copies in
    `C:\SankoTV-TestCopies` - OUTSIDE the folders Windows and antivirus
    protect (Documents, Pictures, Desktop and the like), so a security
    product cannot interfere with a hand test (the user's rule, 2026-11-08:
    Norton 360 refused SankoTV the overwrite of an image in Documents and a
    save failed; one deliberate antivirus test stays, BEFORE SELLING 14) -
    each named "TEST COPY - <what it is>"
    (for example "TEST COPY - Mansour song"), project file and folder alike,
    so the name shows in the title bar. Copy from the project's real files
    without changing them, and verify the copy. The hand-test list names
    exactly which copy each step opens; it never says "a copy of". It
    happened on 2026-11-07: a list that said "use copies" was followed by a
    test that saved over the user's real song. It had to be restored from a
    copy that happened to exist.
17. **Before any UI work, read the sankotv-ui skill** (`.claude/skills/sankotv-ui/SKILL.md`; the user's rule, 2026-12-01).

## Finding bugs

A built-in Dev Recorder captures real sessions to
`Documents/SankoTV-DevRecordings/<timestamp>/` as `events.jsonl` plus a
summary — every mouse/tablet event, widget state polls, perf samples. When
the user says "check the recordings", those events are the evidence.
A message box is logged by its title, text, informative text and buttons,
and `modalClose` says which button closed it (HANDOFF 2026-10-17).
Keys: navigation and command keys only (arrows, Home, End, Page Up/Down,
Space, Delete, Backspace, Enter, Escape, F-keys, anything with Ctrl or
Alt), never while a text field has focus, never a printable character on
its own, never the event's text (HANDOFF 2026-10-17).

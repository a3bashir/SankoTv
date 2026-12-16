cmake_minimum_required(VERSION 3.21)

project(SankoTV LANGUAGES CXX)

# --- C++ standard ---------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# --- Parallel compiling (MSVC) ---------------------------------------------
# /MP compiles a target's files at the same time (the gate speed-up,
# 2026-10-31): it changes only how many files compile at once, never the
# code generated - the pins are the proof.
if(MSVC)
    add_compile_options(/MP)
endif()

# --- Release builds carry their symbols (round FR, 2026-12-12) ------------
# The Dev Recorder's freeze watchdog names the functions on the main thread's
# stack while it is blocked, and in a Release build those names live only in
# a program database (.pdb). /Zi writes one: debug information only - the
# code /O2 makes is the same. /DEBUG alone would switch the linker's Release
# choices off, so they are named again (/OPT:REF /OPT:ICF /INCREMENTAL:NO).
# The .pdb files stay in the build folder; nothing more is shipped.
if(MSVC)
    add_compile_options($<$<CONFIG:Release>:/Zi>)
    add_link_options($<$<CONFIG:Release>:/DEBUG> $<$<CONFIG:Release>:/OPT:REF>
        $<$<CONFIG:Release>:/OPT:ICF> $<$<CONFIG:Release>:/INCREMENTAL:NO>)
endif()

# --- Qt automatic tooling -------------------------------------------------
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# --- Locate a locally installed (official installer) Qt6 ------------------
# Prefer an explicit -DCMAKE_PREFIX_PATH=... on the command line. If none is
# given, fall back to the default official-installer location so the project
# configures out of the box. This intentionally does NOT use vcpkg for Qt.
if(NOT CMAKE_PREFIX_PATH AND WIN32)
    set(CMAKE_PREFIX_PATH "C:/Qt/6.11.1/msvc2022_64" CACHE PATH
        "Path to the local Qt6 installation")
endif()

# --- Find Qt6 -------------------------------------------------------------
# Multimedia is needed for the animatic's scratch-audio track, and the MP4
# export uses it to DECODE that track (QAudioDecoder). The MP4 itself is
# made by Windows (Media Foundation, see src/export/MfMovieEncoder): no
# encoder, codec or FFmpeg binary is added for the export.
# LICENSING: HANDOFF "BEFORE SELLING" and docs/licensing/.
# Svg is required for QIcon to render .svg icon resources (without it QIcon
# silently returns a null icon for SVG files).
# NOT here any more: Network and MultimediaWidgets. Both were used by the
# Generation page alone (its fal.ai / Anthropic requests and its take
# player) and left with it. The comment that stood here said Network was
# for the Script Editor's Claude call - the Script Editor parses on-device
# and has made no network call for a long time. The application now
# contains no network code. (Qt6Network.dll still ships: Qt Multimedia
# depends on it. Nothing of ours links or calls it.)
find_package(Qt6 REQUIRED COMPONENTS
    Core Concurrent Gui GuiPrivate Widgets Multimedia ShaderTools Svg)

# (Qt Advanced Docking System was removed in the native-docking migration:
# the reusable src/docking/ classes on stock QDockWidget replace it, so no
# third-party docking library is fetched, linked, or deployed.)

# --- QuickShapeKit (hold-to-shape recognition for the drawing canvas) ------
# Static recognition/session library; owns no canvas, brush engine, or undo
# history. The canvas feeds it document-space samples and replays commits
# through the existing brush engine.
add_subdirectory(third_party/QuickShapeKit)
add_subdirectory(third_party/SankoPaintEngine)

# --- Executable -----------------------------------------------------------
qt_standard_project_setup()

qt_add_executable(SankoTV
    src/main.cpp
    src/MainWindow.cpp
    src/MainWindow.h
    src/DashboardPage.cpp
    src/NewProjectDialog.cpp
    src/ProjectIO.cpp
    src/ProjectIO.h
    # Controlled Folder Access: the plain message when Windows blocks a
    # save, an export or a recording in a protected folder (2026-10-31).
    src/ProtectedFolders.cpp
    src/ProtectedFolders.h
    # Media the project owns (the audio track) is copied into its
    # "<name>_assets" folder: ProjectMedia does the copy, MediaCopyProgress
    # is its progress window.
    src/ProjectMedia.cpp
    src/ProjectMedia.h
    src/MediaCopyProgress.cpp
    src/MediaCopyProgress.h
    # A picked audio file is asked "can you be read?" before it is copied in.
    src/AudioFileCheck.cpp
    src/AudioFileCheck.h
    # The AUDIO row's waveform (Phase 2D): the track's peaks, read once off
    # the UI thread by Qt Multimedia's decoder.
    src/AudioPeaks.cpp
    src/AudioPeaks.h
    src/NewProjectDialog.h
    src/RecentProjects.cpp
    src/RecentProjects.h
    src/RecentProjectsView.cpp
    src/RecentProjectsView.h
    src/RecentThumbnails.cpp
    src/RecentThumbnails.h
    src/ProjectSettingsDialog.cpp
    src/ProjectSettingsDialog.h
    src/ResizeProjectDialog.cpp
    src/ResizeProjectDialog.h
    src/StageMarginDialog.cpp
    src/StageMarginDialog.h
    src/ProjectResize.cpp
    src/ProjectResize.h
    src/FramelessDialogDrag.h
    src/DashboardPage.h
    src/ScriptEditorPage.cpp
    src/ScriptEditorPage.h
    src/CodeEditor.cpp
    src/CodeEditor.h
    src/StoryboardPage.cpp
    src/StoryboardPage.h
    # Batch 6b-V: the panels at rest (folded on workers, unfolded in parallel)
    src/LayerFolder.cpp
    src/LayerFolder.h
    # Camera Phase 3, round 3B: a 3D model as a layer - the one place a model is
    # read and its picture drawn for a layer (it links SankoScene3D, below).
    src/Layer3D.cpp
    src/Layer3D.h
    # Phase 2B: the Layers panel's Depth popover (Figma 2B-2).
    src/LayerDepthPopover.cpp
    src/LayerDepthPopover.h
    src/StoryboardModel.h
    src/camera/CameraModel.h
    src/LayerTiles.cpp
    src/LayerTiles.h
    src/camera/ShotCamera.cpp
    src/camera/ShotCamera.h
    # Camera Phase 4, round 4B: the 3D shot camera in the application - the camera in the set and its keys
    # (Camera3D; the lock families compile it beside ShotCamera, which evaluates a 3D scene with it) and a panel
    # drawn through it (Shot3D, with SankoScene3D's renderer).
    src/camera/Camera3D.cpp
    src/camera/Camera3D.h
    src/camera/Shot3D.cpp
    src/camera/Shot3D.h
    src/DrawingCanvas.cpp
    src/DrawingCanvas.h
    src/SankoPaintHostAdapter.cpp
    src/SankoPaintHostAdapter.h
    src/AnimaticPage.cpp
    src/AnimaticPage.h
    src/AnimaticTimeline.cpp
    src/AnimaticTimeline.h
    # File > Export: MP4 / PNG / PDF. MovieEncoder is the seam the MP4
    # encoder sits behind; the Windows implementation (MfMovieEncoder,
    # Media Foundation called directly) is added below, for WIN32 only.
    src/export/MovieEncoder.cpp
    src/export/MovieEncoder.h
    src/export/Mp4Probe.cpp
    src/export/Mp4Probe.h
    src/export/ProjectExport.cpp
    src/export/ProjectExport.h
    src/ConsistencyBoard.cpp
    src/ConsistencyBoard.h
    src/FloatingToolWindow.cpp
    src/FloatingToolWindow.h
    # The bars fade while the film plays (2026-11-02, Figma PLAYBACK-2).
    src/StageClear.cpp
    src/StageClear.h
    # Auto-save and crash recovery (2026-11-04): the recovery copy's places,
    # the session lock and the crash decision.
    src/ProjectRecovery.cpp
    src/ProjectRecovery.h
    src/SankoScrollBarStyle.h
    src/SankoNoteStyle.h
    # One tooltip look everywhere, the Brush bar's (batch C, 2026-11-13).
    src/SankoTip.cpp
    src/SankoTip.h
    src/SankoTheme.h
    # SankoDockOverlay.cpp/.h stay on disk but are ADS-specific and left out
    # of the build since the native docking migration (src/docking/).
    src/docking/DockController.cpp
    src/docking/DockController.h
    src/docking/DockOverlay.cpp
    src/docking/DockOverlay.h
    src/docking/DockTitleBar.cpp
    src/docking/DockTitleBar.h
    src/SankoSlider.cpp
    src/SankoSlider.h
    # The standard Sanko slider: the Zoom Toolbar's, as a widget (2026-11-27).
    src/SankoStandardSlider.cpp
    src/SankoStandardSlider.h
    # Where a popover opened from a bar goes (round 3D, 2026-12-01; header only).
    src/SankoPopoverPlace.h
    src/ZoomToolbar.cpp
    src/ZoomToolbar.h
    src/ColorPanel.cpp
    src/ColorPanel.h
    src/SankoColorPicker.cpp
    src/SankoColorPicker.h
    src/PerspectiveTool.cpp
    src/PerspectiveTool.h
    src/brushlib/BrushPreset.h
    src/brushlib/BrushPresetCodec.cpp
    src/brushlib/BrushPresetCodec.h
    src/brushlib/BuiltinRoster.cpp
    src/brushlib/BuiltinRoster.h
    src/brushlib/BrushLibraryModel.cpp
    src/brushlib/BrushLibraryModel.h
    src/brushlib/BrushPreviewRenderer.cpp
    src/brushlib/BrushPreviewRenderer.h
    src/brushlib/BrushWidthRatio.cpp
    src/brushlib/BrushWidthRatio.h
    src/brushlib/BrushImporter.h
    src/brushlib/AbrImporter.cpp
    src/brushlib/AbrImporter.h
    src/brushlib/BrushLibraryPanel.cpp
    src/brushlib/BrushLibraryPanel.h
    src/brushlib/StudioControls.cpp
    src/brushlib/StudioControls.h
    src/brushlib/ScratchCanvas.cpp
    src/brushlib/ScratchCanvas.h
    src/brushlib/BrushSettingsStudio.cpp
    src/brushlib/BrushSettingsStudio.h
    resources.qrc
    brush_assets.qrc
)

target_link_libraries(SankoTV PRIVATE Qt6::Widgets Qt6::Multimedia
    Qt6::Svg QuickShape::Kit SankoPaint::Engine)
# src on the include path: subdirectory units (src/brushlib/) include
# top-level headers like "SankoPaintHostAdapter.h" without ../ paths.
target_include_directories(SankoTV PRIVATE src)

# --- The MP4 encoder on Windows: Media Foundation, called directly ---------
# Windows system libraries only - nothing is redistributed. mfplat and
# mfreadwrite are DELAY-LOADED, and that is not an optimisation: a Windows
# "N" edition without the Media Feature Pack does not have them, and an
# ordinary import of a missing DLL stops the whole application from
# starting. Delay-loaded, the app starts, the export asks whether the
# libraries exist (MfMovieEncoder::unavailableReason) and says what to
# install. A function, because the lifecycle family links the same sources
# and needs exactly the same treatment.
function(sanko_link_media_foundation target)
    if(WIN32)
        target_sources(${target} PRIVATE
            src/export/MfMovieEncoder.cpp
            src/export/MfMovieEncoder.h)
        target_link_libraries(${target} PRIVATE
            mfplat mfreadwrite mfuuid ole32 delayimp)
        target_link_options(${target} PRIVATE
            /DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll)
    endif()
endfunction()

# The lifecycle family builds the whole application (it constructs
# MainWindow); reuse the executable's own source list minus its main().
# (Read BEFORE the Media Foundation sources are added to SankoTV: the
# function adds them to each target itself.)
get_target_property(_sankotv_lifecycle_srcs SankoTV SOURCES)
list(REMOVE_ITEM _sankotv_lifecycle_srcs "src/main.cpp")
sanko_link_media_foundation(SankoTV)

# Permanent brush pixel-lock test (tests/PixelLockTest.cpp): asserts the
# committed R16 baseline hash, seeded CPU determinism, and the CPU/GPU
# tolerances (R16 3/255, RGBA16 2/255, dual 3/255). The fixture is fully
# pinned in the test file so the lock ships with the code.
# Run: build/<config>/SankoPaintPixelLock.exe (exit code = failure count).
qt_add_executable(SankoPaintPixelLock
    tests/PixelLockTest.cpp
    src/SankoPaintHostAdapter.cpp
    src/SankoPaintHostAdapter.h
)
target_include_directories(SankoPaintPixelLock PRIVATE src)
target_link_libraries(SankoPaintPixelLock PRIVATE SankoPaint::Engine)

# Permanent brush-library test (tests/BrushLibraryTest.cpp): roster
# integrity, codec round-trips through the seeded render path, the RGBA16
# and tilt audits, and the preview renderer's determinism, caching,
# cancellation and shutdown behaviour. Fixtures are pinned in the test file.
# Run: build/<config>/SankoBrushLibraryTest.exe (exit code = failure count).
qt_add_executable(SankoBrushLibraryTest
    tests/BrushLibraryTest.cpp
    src/SankoPaintHostAdapter.cpp
    src/SankoPaintHostAdapter.h
    src/brushlib/BrushPresetCodec.cpp
    src/brushlib/BrushPresetCodec.h
    src/brushlib/BuiltinRoster.cpp
    src/brushlib/BuiltinRoster.h
    src/brushlib/BrushLibraryModel.cpp
    src/brushlib/BrushLibraryModel.h
    src/brushlib/AbrImporter.cpp
    src/brushlib/AbrImporter.h
    src/brushlib/BrushPreviewRenderer.cpp
    src/brushlib/BrushPreviewRenderer.h
    src/brushlib/BrushWidthRatio.cpp
    src/brushlib/BrushWidthRatio.h
    brush_assets.qrc
    tests/test_fixtures.qrc
)
target_include_directories(SankoBrushLibraryTest PRIVATE src src/brushlib)
target_link_libraries(SankoBrushLibraryTest PRIVATE SankoPaint::Engine)

# Permanent canvas brush-ASSEMBLY lock (tests/CanvasBrushLockTest.cpp): the
# pixel lock guards the render path with its own Brush; this guards the
# DrawingCanvas slider slots that assemble the working paint brush. Fixture
# and baseline hash are pinned in the test file.
# Run: build/<config>/SankoCanvasBrushLock.exe (exit code = failure count).
qt_add_executable(SankoCanvasBrushLock
    tests/CanvasBrushLockTest.cpp
    src/DrawingCanvas.cpp
    src/DrawingCanvas.h
    src/LayerTiles.cpp
    src/LayerTiles.h
    src/camera/ShotCamera.cpp
    src/camera/ShotCamera.h
    src/camera/Camera3D.cpp
    src/camera/Camera3D.h
    src/PerspectiveTool.cpp
    src/PerspectiveTool.h
    src/SankoPaintHostAdapter.cpp
    src/SankoPaintHostAdapter.h
)
target_include_directories(SankoCanvasBrushLock PRIVATE src)
target_link_libraries(SankoCanvasBrushLock PRIVATE Qt6::Widgets Qt6::Svg
    Qt6::Concurrent QuickShape::Kit SankoPaint::Engine)

# Permanent QuickShape GEOMETRY lock (tests/QuickShapeGeometryLockTest.cpp):
# raster preview-vs-commit equality once passed while Edit Shape conversions
# were geometrically wrong (both consumed the same too-sparse stream). This
# locks the deeper invariant: canonical geometry == displayed guide == the
# exact engine replay stream, across every vertex type/count, conversion
# chain, rotated frame, and the async stale-result race.
# Run: build/<config>/SankoQuickShapeGeometryLock.exe (exit = failure count).
qt_add_executable(SankoQuickShapeGeometryLock
    tests/QuickShapeGeometryLockTest.cpp
    src/DrawingCanvas.cpp
    src/DrawingCanvas.h
    src/LayerTiles.cpp
    src/LayerTiles.h
    src/camera/ShotCamera.cpp
    src/camera/ShotCamera.h
    src/camera/Camera3D.cpp
    src/camera/Camera3D.h
    src/PerspectiveTool.cpp
    src/PerspectiveTool.h
    src/SankoPaintHostAdapter.cpp
    src/SankoPaintHostAdapter.h
)
target_include_directories(SankoQuickShapeGeometryLock PRIVATE src)
target_link_libraries(SankoQuickShapeGeometryLock PRIVATE Qt6::Widgets
    Qt6::Svg Qt6::Concurrent QuickShape::Kit SankoPaint::Engine)

# Permanent canvas-border lock (tests/CanvasEdgeLockTest.cpp): the layer
# pixels reached the boundary while the SCREEN showed a one-pixel gap, twice
# (frame pen centred on the boundary path; paper leaking between separately-
# antialiased content quads on fractional device coordinates). This samples
# real screen pixels with QScreen::grabWindow at fractional zooms, both
# workspace colourings, rotation, and the corners. Requires a desktop session.
# Run: build/<config>/SankoCanvasEdgeLock.exe (exit code = failure count).
qt_add_executable(SankoCanvasEdgeLock
    tests/CanvasEdgeLockTest.cpp
    src/DrawingCanvas.cpp
    src/DrawingCanvas.h
    src/LayerTiles.cpp
    src/LayerTiles.h
    src/camera/ShotCamera.cpp
    src/camera/ShotCamera.h
    src/camera/Camera3D.cpp
    src/camera/Camera3D.h
    src/PerspectiveTool.cpp
    src/PerspectiveTool.h
    src/SankoPaintHostAdapter.cpp
    src/SankoPaintHostAdapter.h
)
target_include_directories(SankoCanvasEdgeLock PRIVATE src)
target_link_libraries(SankoCanvasEdgeLock PRIVATE Qt6::Widgets Qt6::Svg
    Qt6::Concurrent QuickShape::Kit SankoPaint::Engine)

# Permanent variable-resolution lock (tests/CanvasSizeLockTest.cpp): the
# other six families pin 960x540 fixtures, so they gate the legacy size
# only. This family draws REAL pixels at the far edge of five canvas sizes
# (960x540, 1920x1080, 2048x1080, 3840x2160, 777x1013) through the
# synthetic-event path, and locks persistence round-trips, the
# migration/mismatch behaviour, cross-size staleness, and the
# flatten-thumb cache at a non-legacy size. Needs a GUI session but never
# samples screen pixels (no grabWindow).
# Run: build/<config>/SankoCanvasSizeLock.exe (exit code = failure count).
# Section (g) — project settings — brings the Project Settings dialog, the
# shared studio controls, and the animatic timeline (whose .cpp calls into
# AnimaticPage, hence the Multimedia link) into this family: FPS must
# re-derive frame counts, and the dialog must keep edits pending.
qt_add_executable(SankoCanvasSizeLock
    tests/CanvasSizeLockTest.cpp
    src/ProjectIO.cpp
    src/ProjectIO.h
    src/ProjectMedia.cpp
    src/ProjectMedia.h
    src/MediaCopyProgress.cpp
    src/MediaCopyProgress.h
    src/AudioFileCheck.cpp
    src/AudioFileCheck.h
    # The AUDIO row's waveform (Phase 2D): the track's peaks, read once off
    # the UI thread by Qt Multimedia's decoder.
    src/AudioPeaks.cpp
    src/AudioPeaks.h
    src/ProjectResize.cpp
    src/ProjectResize.h
    src/DrawingCanvas.cpp
    src/DrawingCanvas.h
    src/PerspectiveTool.cpp
    src/PerspectiveTool.h
    src/SankoPaintHostAdapter.cpp
    src/SankoPaintHostAdapter.h
    src/ProjectSettingsDialog.cpp
    src/ProjectSettingsDialog.h
    src/AnimaticTimeline.cpp
    src/AnimaticTimeline.h
    # The timeline's hovers end through the one tooltip style's grace (batch C).
    src/SankoTip.cpp
    src/SankoTip.h
    src/AnimaticPage.cpp
    src/AnimaticPage.h
    src/brushlib/StudioControls.cpp
    src/brushlib/StudioControls.h
    src/LayerTiles.cpp
    src/LayerTiles.h
    src/camera/ShotCamera.cpp
    src/camera/ShotCamera.h
    src/camera/Camera3D.cpp
    src/camera/Camera3D.h
)
target_include_directories(SankoCanvasSizeLock PRIVATE src)
target_link_libraries(SankoCanvasSizeLock PRIVATE Qt6::Widgets Qt6::Svg
    Qt6::Concurrent Qt6::Multimedia
    QuickShape::Kit SankoPaint::Engine)

# Permanent project-LIFECYCLE lock (tests/ProjectLifecycleTest.cpp): the one
# family that constructs MainWindow, because opening a project runs behind a
# native file dialog and nothing else in the suite covered the lifecycle at
# all. It performs REAL loads through loadFromPath so the real teardown
# deletes the real panels - the free-then-load sequence where two
# use-after-frees hid (the canvas's active panel, and the animatic timeline's
# scene list rebuilt by a frame-rate change). A check that keeps both panels
# alive cannot catch these; this one lets them die.
# Run: build/<config>/SankoProjectLifecycle.exe (exit code = failure count).
qt_add_executable(SankoProjectLifecycle
    tests/ProjectLifecycleTest.cpp
    ${_sankotv_lifecycle_srcs}
)
target_include_directories(SankoProjectLifecycle PRIVATE src)
target_link_libraries(SankoProjectLifecycle PRIVATE Qt6::Widgets
    Qt6::Multimedia Qt6::Svg Qt6::Concurrent
    QuickShape::Kit SankoPaint::Engine dbghelp
    # QWindowSystemInterface (qpa): the (ct) click-through check delivers
    # its clicks at the window-system level, as a real click arrives.
    Qt6::GuiPrivate)
sanko_link_media_foundation(SankoProjectLifecycle)
# (2026-11-23, saving step 2) The family's one source file passed MSVC's limit of
# sections in an object file (error C1128); /bigobj lifts it. A compiler switch,
# nothing linked: the program and the app are unchanged by it.
if(MSVC)
    target_compile_options(SankoProjectLifecycle PRIVATE /bigobj)
endif()

# Permanent CAMERA family (tests/CameraTest.cpp; the shot camera's Phase 1A,
# 2026-10-25): the neutral pins recorded before the camera existed (MP4
# frame, PNG, PDF page, playback preview, SHOTS clip at four canvas sizes),
# and the camera's evaluation, retiming, persistence and one-path checks.
# Builds the application's own sources (it drives the real AnimaticPage,
# off screen: WA_DontShowOnScreen, no window).
# Run: build/<config>/SankoCameraTest.exe (exit code = failure count).
qt_add_executable(SankoCameraTest
    tests/CameraTest.cpp
    ${_sankotv_lifecycle_srcs}
)
target_include_directories(SankoCameraTest PRIVATE src)
target_link_libraries(SankoCameraTest PRIVATE Qt6::Widgets
    Qt6::Multimedia Qt6::Svg Qt6::Concurrent
    QuickShape::Kit SankoPaint::Engine dbghelp)
sanko_link_media_foundation(SankoCameraTest)

# --- Camera Phase 3, round 3A (2026-11-29): THE 3D DRAWING ENGINE, NO UI YET --
# src/scene3d/: a model file (glTF / GLB through cgltf, OBJ with its .mtl through
# fast_obj) read into SankoTV's own model, and that model drawn off screen into
# a picture with OpenGL 3.3 - through the classes Qt GUI already has
# (QOpenGLContext, QOffscreenSurface, QOpenGLExtraFunctions), so NO new Qt
# module is found or linked and Qt6OpenGL.dll does not ship (the user allowed
# it; it turned out not to be needed).
# A LIBRARY OF ITS OWN, AND NOT YET IN SankoTV.exe: round 3A has no UI, so the
# application does not link it - the Camera family (its (m3) checks) and the
# measuring tool below do. Round 3B links it into SankoTV with the 3D layer.
# LICENSING: cgltf and fast_obj are MIT, one header each in third_party/ with
# their LICENSE files; their notices are in docs/licensing/
# THIRD-PARTY-NOTICES.md and the report is docs/licensing/
# camera-phase3-licensing-report-2026-11-29.md (CLAUDE.md rule 13).
qt_add_library(SankoScene3D STATIC
    src/scene3d/Model3D.cpp
    src/scene3d/Model3D.h
    src/scene3d/GltfReader.cpp
    src/scene3d/ObjReader.cpp
    src/scene3d/View3D.h
    src/scene3d/ModelRenderer.cpp
    src/scene3d/ModelRenderer.h
)
target_include_directories(SankoScene3D
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/scene3d
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/cgltf
            ${CMAKE_CURRENT_SOURCE_DIR}/third_party/fast_obj)
target_link_libraries(SankoScene3D PUBLIC Qt6::Gui)
target_link_libraries(SankoCameraTest PRIVATE SankoScene3D)
# ROUND 3B (2026-11-29): THE 3D LAYER. The application links the engine now -
# src/Layer3D.cpp reads a model and draws a layer's picture with it - and so
# does the lifecycle family, which builds the application's own sources. Still
# no new Qt module, and no new file beside the exe: the engine is compiled in.
# Its two libraries' notices (cgltf with jsmn inside it, fast_obj: MIT) must go
# with SankoTV from here on - HANDOFF "BEFORE SELLING" item 16.
target_link_libraries(SankoTV PRIVATE SankoScene3D)
target_link_libraries(SankoProjectLifecycle PRIVATE SankoScene3D)
# THE SAMPLE ROOM, MADE FOR SankoTV (the user's answer D): tools/make_room_model.py
# writes it, tests/fixtures/models3d/ holds it (a .glb, the same room as a .gltf
# with its files beside it, its table as an OBJ), and the lifecycle family's (l3)
# checks import it from there. Not a resource of the application: nothing of it
# is compiled in or shipped.
target_compile_definitions(SankoProjectLifecycle PRIVATE
    SANKO_MODELS3D_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/models3d")
# THE UI RULES THE GATE CHECKS BY ITSELF (the user's word, 2026-12-01; .claude/skills/sankotv-ui): the
# lifecycle family's (uirules) checks read the application's sources - no slider that is not the standard
# one, no Windows colour picker - so the family is told where they are. Nothing of them is compiled in.
target_compile_definitions(SankoProjectLifecycle PRIVATE
    SANKO_APP_SRC_DIR="${CMAKE_CURRENT_SOURCE_DIR}/src")
# The engine's checks, (m3): models made by the checks themselves, read back
# and drawn (tests/Model3DChecks.cpp) - the Camera family's last section.
target_sources(SankoCameraTest PRIVATE
    tests/Model3DChecks.cpp
    tests/Model3DChecks.h)
# CAMERA PHASE 4, ROUND 4A (2026-12-12): THE 3D SHOT CAMERA'S ENGINE, NO UI YET - the camera in the set, its keys and
# evaluation (src/camera/Camera3D), a panel drawn through it with cards, models, Layer Order and Depth-Tested
# (src/camera/Shot3D; the set's pictures in src/scene3d/ModelRenderer). Round 4B (2026-12-14) linked both into
# SankoTV.exe (its source list, above, which the Camera family takes whole); the Camera family's (c4a) checks and its
# measurement slice (c4m) are here. No new library: OpenGL through Qt GUI, the camera's maths in SankoTV's own code.
target_sources(SankoCameraTest PRIVATE
    tests/Camera3DChecks.cpp
    tests/Camera3DChecks.h)
# The (c4m) measurements draw the sample room (made for SankoTV, as the lifecycle family's (l3) checks import it).
target_compile_definitions(SankoCameraTest PRIVATE
    SANKO_MODELS3D_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/models3d")

# SankoModel3DProbe <report.txt> <pictures-folder> <model>...: round 3A's
# MEASURING TOOL (import time, a full picture and a half-size one, memory).
# It prints what it measured and judges nothing; no gate family runs it.
qt_add_executable(SankoModel3DProbe
    tools/Model3DProbe.cpp
)
target_link_libraries(SankoModel3DProbe PRIVATE SankoScene3D Qt6::Gui)
if(WIN32)
    target_link_libraries(SankoModel3DProbe PRIVATE psapi)
endif()

# --- Preset promotion instrument (permanent tool) ---------------------------
# SankoPresetDiff <override.sankobrush>: prints the field-by-field diff of a
# built-in override against its stock recipe, in recipe vocabulary, and
# PROVES the diff complete by reconstructing the override from it (byte
# equality through the codec). The promotion workflow's first step - see
# HANDOFF "Promotion".
qt_add_executable(SankoPresetDiff
    tools/PresetDiff.cpp
    src/brushlib/BuiltinRoster.cpp
    src/brushlib/BrushPresetCodec.cpp
    src/brushlib/BrushWidthRatio.cpp
    src/brushlib/BrushWidthRatio.h
    brush_assets.qrc
)
target_include_directories(SankoPresetDiff PRIVATE src)
target_link_libraries(SankoPresetDiff PRIVATE Qt6::Gui SankoPaint::Engine)
# --- end promotion instrument ------------------------------------------------

# --- Developer recorder (TEMP) -----------------------------------------------
# Temporary bug-capture tool; remove by deleting app/src/devrecorder/ and
# THIS block (plus the one guarded block in MainWindow.cpp).
option(SANKOTV_DEV_RECORDER "Build the temporary developer recorder" ON)
if(SANKOTV_DEV_RECORDER)
    # The git hash is captured at BUILD time, not configure time: a
    # recorded session proved that a configure-time hash names whatever
    # commit was current when CMake last ran, which had drifted four
    # commits behind the binary. See cmake/WriteGitHead.cmake.
    set(SANKOTV_GIT_HEADER ${CMAKE_CURRENT_BINARY_DIR}/SankoGitHead.h)
    add_custom_target(SankoGitHead ALL
        COMMAND ${CMAKE_COMMAND}
            -DOUT=${SANKOTV_GIT_HEADER}
            -DSRC=${CMAKE_CURRENT_SOURCE_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/WriteGitHead.cmake
        BYPRODUCTS ${SANKOTV_GIT_HEADER}
        COMMENT "Capturing git HEAD for the dev recorder")
    add_dependencies(SankoTV SankoGitHead)
    target_include_directories(SankoTV PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    target_sources(SankoTV PRIVATE
        src/devrecorder/DevRecorder.cpp
        src/devrecorder/DevRecorder.h
        src/devrecorder/FreezeWatchdog.cpp
        src/devrecorder/FreezeWatchdog.h)
    target_compile_definitions(SankoTV PRIVATE SANKOTV_DEV_RECORDER
        SANKOTV_GIT_HEAD_GENERATED)
    qt_add_executable(SankoDevRecorderTest
        tests/DevRecorderTest.cpp
        src/devrecorder/DevRecorder.cpp
        src/devrecorder/DevRecorder.h
        src/devrecorder/FreezeWatchdog.cpp
        src/devrecorder/FreezeWatchdog.h)
    target_include_directories(SankoDevRecorderTest PRIVATE src)
    target_link_libraries(SankoDevRecorderTest PRIVATE Qt6::Widgets)
    # Round FR: the freeze watchdog names a blocked main thread's functions
    # with dbghelp.dll - Windows' own, in System32 on every Windows 10 and 11.
    # Nothing is redistributed, and it goes with the recorder before release.
    # In the app it is DELAY-LOADED: loaded at the first freeze, never at
    # start-up.
    if(WIN32)
        target_link_libraries(SankoTV PRIVATE dbghelp delayimp)
        target_link_options(SankoTV PRIVATE /DELAYLOAD:dbghelp.dll)
        target_link_libraries(SankoDevRecorderTest PRIVATE dbghelp)
    endif()

    # The lifecycle family gets the recorder too, so its section (k) can
    # assert PROVENANCE through the REAL wiring: MainWindow's HostInfo ->
    # Recorder -> system.txt, with a non-empty git hash. The hash has gone
    # silently wrong twice (configure-time staleness, then a generated
    # header included where nothing used it); the gate check plus the
    # #error fence in MainWindow.cpp make a third silence impossible.
    add_dependencies(SankoProjectLifecycle SankoGitHead)
    target_include_directories(SankoProjectLifecycle PRIVATE
        ${CMAKE_CURRENT_BINARY_DIR})
    target_sources(SankoProjectLifecycle PRIVATE
        src/devrecorder/DevRecorder.cpp
        src/devrecorder/DevRecorder.h
        src/devrecorder/FreezeWatchdog.cpp
        src/devrecorder/FreezeWatchdog.h)
    target_compile_definitions(SankoProjectLifecycle PRIVATE
        SANKOTV_DEV_RECORDER SANKOTV_GIT_HEAD_GENERATED)
endif()
# --- end Developer recorder (TEMP) -------------------------------------------

# --- The gate harness: linked into every family, referred to by none --------
# tests/TestHarness.cpp installs itself (before main, and again when the
# application object is created), so no family's source names it - which is
# also why it can serve the two families whose sources are not to be edited.
# It does two things for an UNATTENDED gate on a machine someone is using:
# a test that cannot start prints why and exits instead of raising a dialog
# that waits for a click, and every test window opens on one chosen screen
# (SANKO_TEST_SCREEN, else the launcher's, else the primary) instead of on
# whichever monitor the mouse happens to be over. A NEW family must be added
# to this list, or it runs without either.
foreach(_gate_family
        SankoBrushLibraryTest SankoPaintPixelLock SankoCanvasBrushLock
        SankoQuickShapeGeometryLock SankoDevRecorderTest SankoCanvasEdgeLock
        SankoCanvasSizeLock SankoProjectLifecycle SankoCameraTest)
    if(TARGET ${_gate_family})
        target_sources(${_gate_family} PRIVATE tests/TestHarness.cpp)
    endif()
endforeach()

# Build as a GUI app on Windows (no console window).
set_target_properties(SankoTV PROPERTIES
    WIN32_EXECUTABLE ON
)

# --- Deploy Qt runtime next to the exe (Windows) --------------------------
if(WIN32)
    add_custom_command(TARGET SankoTV POST_BUILD
        COMMAND Qt6::windeployqt
            --no-translations
            --no-compiler-runtime
            "$<TARGET_FILE:SankoTV>"
        COMMENT "Deploying Qt runtime with windeployqt"
        VERBATIM
    )
endif()

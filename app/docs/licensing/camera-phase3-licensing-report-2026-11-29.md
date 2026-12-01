# Camera Phase 3, round 3A - licensing report

Date: 2026-11-29. For: the 3D drawing engine (`app/src/scene3d/`), built in round 3A with no UI yet.
**This is research, not legal advice.** Every licence below was read on 2026-11-29 from the project's own
licence file or from Qt's own documentation; the sources are named so that a lawyer can check them
(CLAUDE.md rule 13; HANDOFF.md "BEFORE SELLING"). Nothing in "BEFORE SELLING" is closed by this report.

## 1. In one table

| What | Added by round 3A? | Licence | Ships with SankoTV? | What it asks |
|---|---|---|---|---|
| cgltf 1.15 (reads glTF / GLB) | YES - one header, `app/third_party/cgltf/` | MIT | Not in 3A (the engine is not linked into SankoTV.exe yet); from round 3B, compiled into the exe | Its copyright notice and permission text in every copy |
| jsmn (a JSON reader inside cgltf.h) | YES - it comes inside cgltf | MIT | As cgltf | The same, for its own author |
| fast_obj 1.3 (reads OBJ and .mtl) | YES - one header, `app/third_party/fast_obj/` | MIT | As cgltf | The same |
| Qt's OpenGL module (`Qt6OpenGL.dll`) | **NO - allowed, but not needed and not added** | LGPLv3 / GPLv2 / commercial | No | - |
| Qt GUI's OpenGL classes (`QOpenGLContext`, `QOffscreenSurface`, `QOpenGLExtraFunctions`) | No - they are part of Qt GUI, which SankoTV links and ships today | LGPLv3 / GPLv2 / commercial (as all of Qt GUI) | Already ships (`Qt6Gui.dll`) | Nothing new: BEFORE SELLING item 1 (Qt under the LGPL) as it stands |
| The computer's own OpenGL (Windows' `opengl32.dll` and the graphics driver) | No | The computer's | No - never redistributed | - |
| `opengl32sw.dll` (Mesa llvmpipe, Qt's software OpenGL) | No - **but see section 4: it already ships, and 3D layers would be the first thing to USE it** | MIT and Boost Software License 1.0 (Qt's page); LLVM inside it: University of Illinois/NCSA, BSD (Qt's page) | Already in the deploy folder | **FLAG** - section 4 |
| Qt's private interface (GuiPrivate, QRhi) | No - the engine does not use it | - | - | BEFORE SELLING item 3 is not made larger |
| The sample models (Poly Haven, ambientCG) | Downloaded for measuring; NOT in the repository, NOT in the product | CC0 1.0 | No | Nothing (section 6) |

## 2. The two libraries added

**cgltf 1.15** - https://github.com/jkuhlmann/cgltf , release tag `v1.15`, commit
`360db1a95480fe102ae9c69b27c5d101167ff5ba` (2025-02-09). Licence: MIT - the repository's `LICENSE` file
("Copyright (c) 2018-2021 Johannes Kuhlmann") and the same text at the end of `cgltf.h`; GitHub's own
licence detection for the repository says MIT. One file, `cgltf.h` (7175 lines, SHA-256
`e378a21c...11c6ec`), copied unchanged.

**jsmn** - `cgltf.h` carries a copy of the jsmn JSON tokenizer (https://github.com/zserge/jsmn) between
its "-- jsmn.h start --" and "-- jsmn.c end --" marks, with its own notice: MIT, "Copyright (c) 2010 Serge
A. Zaitsev". It is a second copyright holder whose notice has to travel with SankoTV. (Found by reading
the header; the cgltf README does not point it out.)

**fast_obj 1.3** - https://github.com/thisistherk/fast_obj , release tag `v1.3`, commit
`42629f744269e004907a6fb4f16c6c7f69acc586` (2024-06-04). Licence: MIT - the repository's `LICENSE` file
("Copyright (c) 2018 thisistherk") and the notice at the top of `fast_obj.h` ("Copyright (c) 2018-2021
Richard Knight"); GitHub's detection says MIT. One file, `fast_obj.h` (1583 lines, SHA-256
`9b3380a6...6f14f0`), copied unchanged.

**What MIT asks** (the licence text itself): "The above copyright notice and this permission notice shall
be included in all copies or substantial portions of the Software." It allows use, modification, sale and
sublicensing, closed source included, and has no patent or source-disclosure terms. So for a sold,
closed-source SankoTV the one duty is the notices: they are in `app/docs/licensing/THIRD-PARTY-NOTICES.md`
(all three, verbatim) and beside each header (`app/third_party/<name>/LICENSE`).
**Not done yet, and it must be before selling:** SankoTV has no place where a customer can read its
third-party notices (an About box, or a file installed beside the exe). That is one job for all of
SankoTV's notices (BEFORE SELLING items 1 and 9), not built in this round.

**Why these two, and what was passed over.** For OBJ, tinyobjloader is the better-known reader and is also
MIT at heart, but its repository's licence file carries more than one licence text (GitHub cannot classify
it: "NOASSERTION") and its last tagged release is from 2017; fast_obj has one plain MIT file and a 2024
release. For glTF, tinygltf (MIT) is a C++ alternative that brings more embedded code with it (a JSON
library and the stb picture readers, each with its own notice); cgltf brings one (jsmn) and leaves pictures
to Qt's own QImage, which SankoTV already uses. (tinygltf's contents are from its repository's README, not
read file by file: it was not chosen.)

## 3. Qt's OpenGL module was allowed - and is not added

C3-1 (section 8) proposed "Qt's own OpenGL module (Qt6::OpenGL ...). SankoTV does not link it yet", and you
allowed it. Writing the engine showed it is not needed: the three classes the engine draws through are in
**Qt GUI**, not in the Qt OpenGL module - Qt's documentation gives each as "CMake: find_package(Qt6 REQUIRED
COMPONENTS Gui)":

- https://doc.qt.io/qt-6/qopenglcontext.html
- https://doc.qt.io/qt-6/qoffscreensurface.html
- https://doc.qt.io/qt-6/qopenglextrafunctions.html

(and on this computer their headers are in `C:\Qt\6.11.1\msvc2022_64\include\QtGui\`). The Qt OpenGL module
holds convenience classes (`QOpenGLShaderProgram`, `QOpenGLFramebufferObject`, `QOpenGLTexture`); the engine
does those few steps itself. So **no new Qt module is found or linked, `Qt6OpenGL.dll` does not ship, and
`app/CMakeLists.txt`'s `find_package(Qt6 ...)` line is unchanged.** Qt GUI's licence, from
https://doc.qt.io/qt-6/qtgui-index.html : "available under commercial licenses from The Qt Company. In
addition, it is available under free software licenses: The GNU Lesser General Public License, version 3,
or the GNU General Public License, version 2." - the terms BEFORE SELLING item 1 already covers.

If a later round does want the Qt OpenGL module, its page (https://doc.qt.io/qt-6/qtopengl-index.html) gives
it the same three licences as Qt GUI.

**A correction to C3-1, section 8.** That row said QRhi "is kept in reserve". It should also have said that
SankoTV's brush engine ALREADY draws through QRhi (Direct3D 11) - that is where the GuiPrivate link of
BEFORE SELLING item 3 comes from. The choice stands for the reason that item gives: QRhi is Qt's private
interface, tied to one Qt version, and whether that suits the LGPL's relinking requirement is the lawyer's
question. The 3D engine adds nothing to it. The price: OpenGL needs a graphics driver that has it
(section 4), where Direct3D is on every Windows 10 / 11 computer.

## 4. FLAG - `opengl32sw.dll` would be used for the first time

What it is: Qt's Windows packages include a software OpenGL, `opengl32sw.dll`, which `windeployqt` copies
beside the exe; it is in SankoTV's deploy folder today (20.6 MB) and is listed in BEFORE SELLING item 9 as
"not examined". Qt's documentation (https://doc.qt.io/qt-6/windows-graphics.html): "When a given
environment fails to provide a proper OpenGL 2.0 implementation, it will fall back automatically to load an
alternative to opengl32.dll, the default name of which is opengl32sw.dll. The pre-built Qt packages ship a
build of Mesa llvmpipe, a software rasterizer implementation of OpenGL, under that name."

Why it matters now: until this round nothing in SankoTV asked for OpenGL in ordinary use (the brushes draw
through Direct3D 11; OpenGL is only their fallback). A 3D layer asks for it every time. On a computer whose
graphics driver has no usable OpenGL (a remote desktop session, a virtual machine, a basic display driver)
Qt would load `opengl32sw.dll`, and SankoTV would then be USING a library it has so far only carried - the
same kind of change as BEFORE SELLING item 11 (Signalsmith Stretch).

Its licence as Qt records it (https://doc.qt.io/qt-6/qt-attribution-llvmpipe.html and
https://doc.qt.io/qt-6/licenses-used-in-qt.html): "Mesa llvmpipe ... Shipped as part of the binary packages
for Windows (opengl32sw.dll). Copyright (C) 1999-2007 Brian Paul. MIT License, Boost Software License 1.0";
and for the LLVM code inside it, "LLVM Attribution: University of Illinois/NCSA Open Source License, BSD
licenses". All permissive; each asks for its notice.

The choices - **yours and the lawyer's, not decided here**:
1. Keep shipping it, and add its notices (Mesa, Boost, LLVM) to SankoTV's own list. 3D layers then work,
   slowly, even with no graphics driver.
2. Stop shipping it (`windeployqt --no-opengl-sw`): 20.6 MB less and three notices fewer. On a computer with
   no usable OpenGL, Import 3D Model... is greyed and says why; everything else is unchanged - and the
   brushes' own fallback would have to be looked at first, since it could be using this file too.

Round 3A changes nothing about what ships: the engine is not in SankoTV.exe yet.

## 5. What draws on this computer

Measured by the engine itself on 2026-11-29: "NVIDIA GeForce RTX 4090/PCIe/SSE2 - OpenGL 3.3.0 NVIDIA
610.88" - the graphics card's own driver, through Windows' `opengl32.dll`. Neither is redistributed with
SankoTV. The engine asks for OpenGL 3.3 (2010); when a driver offers less, it says so in plain words and
draws nothing.

## 6. The sample models (not shipped, not in the repository)

Downloaded on 2026-11-29 with your OK, into `C:\SankoTV-Samples3D\` (outside the repository), for measuring
and for later hand tests. Sources, files, sizes and hashes: `C:\SankoTV-Samples3D\SOURCES.md`.

- Poly Haven (https://polyhaven.com/license): "Our assets are all licensed as CC0, which is effectively
  Public Domain even in jurisdictions that do not support the Public Domain." Its API's terms
  (https://github.com/Poly-Haven/Public-API/blob/master/ToS.md, read before use): "free to access and use by
  anyone ... for any purpose, including commercial use"; it asks an automated client to name itself, which
  the download did with a generic name (no project name, no personal detail).
- ambientCG (https://docs.ambientcg.com/license/): "All ambientCG assets are provided under the Creative
  Commons CC0 1.0 Universal License."

CC0 asks for nothing, not even a credit. None of these files is in the repository or in the product; the
gate's checks do not need them (they make their own small models). If SankoTV were ever to ship a sample
model, that would be a new question for this list.

## 7. The file formats themselves

- glTF 2.0: "a royalty-free specification" (Khronos, https://www.khronos.org/gltf/), also ISO/IEC
  12113:2022. "glTF" is a trademark of the Khronos Group; SankoTV uses the name only to say which files it
  opens. FLAG for the lawyer if the name or logo is ever used in marketing: Khronos has usage guidelines,
  not read for this report.
- OBJ / MTL: Wavefront's old text format, with no licence terms known for reading it. Not researched
  further.
- Not read by SankoTV, each refused with its reason: Draco-compressed meshes (the Draco library is
  Apache-2.0), meshopt compression (meshoptimizer is MIT), KTX2 / Basis pictures. Reading any of them would
  mean a new library and a new entry here first. FBX is not read; if it is added later, through ufbx (MIT or
  Unlicense, the user's choice) and never Autodesk's FBX SDK (C3-1 section 8).

## 8. Written into HANDOFF.md's "BEFORE SELLING" (as OPEN items; nothing there is marked done)

- A new open item, 16: "CAMERA PHASE 3'S LIBRARIES" - cgltf, jsmn (inside cgltf) and fast_obj are MIT; their
  notices are in app/docs/licensing/THIRD-PARTY-NOTICES.md and must ship with SankoTV once the 3D engine is
  in the exe (round 3B); SankoTV has no place yet where a customer can read its notices. Confirm with the
  lawyer.
- Under item 9: the note that `opengl32sw.dll` would be USED by 3D layers (section 4), with its licences as
  Qt records them, and the two choices.
- Item 3 (GuiPrivate): unchanged - the 3D engine does not use it.

## 9. What was checked, and how

- Each library's licence: its `LICENSE` file at the release tag and the notice inside the header, both read
  in full; the release's commit from GitHub's API; the files' SHA-256 recorded.
- Qt's statements: the pages named above, fetched 2026-11-29 (doc.qt.io serves the current Qt 6 pages; this
  computer builds with Qt 6.11.1, and the three classes' headers were found in its QtGui folder).
- That nothing new is linked: `app/CMakeLists.txt` - the library `SankoScene3D` links `Qt6::Gui` alone; the
  `find_package(Qt6 ...)` line is as it was; `Qt6OpenGL.dll` is not in `app/build/Release`.

## 10. Round 3B (2026-11-29, the same day) - what changed, and what did not

The user OK'd this report with round 3A ("The 3A report is OK: the measurements, the licence report,
fast_obj, and the decisions you made. opengl32sw.dll and a place where customers can read the notices stay
on the BEFORE SELLING list."). Round 3B then built the 3D layer:

- **No library was added.** Round 3B uses the engine of round 3A as it is; `app/third_party/` is unchanged.
- **The engine is now in SankoTV.exe.** `app/CMakeLists.txt` links `SankoScene3D` into the application (and
  into the Lifecycle test family, which builds the application's own sources). So cgltf, jsmn and fast_obj
  are now COMPILED INTO the program that will be sold: from here on their three notices
  (`THIRD-PARTY-NOTICES.md`) have to go with every copy. Still no new Qt module, and no new file beside the
  exe: nothing is added to the folder that ships.
- **`opengl32sw.dll` (section 4) is no longer "would be used": on a computer with no usable OpenGL driver a
  3D layer's picture IS drawn through it, when it is there.** SankoTV asks for OpenGL only when a 3D
  layer's picture has to be drawn (an import; a redraw for a changed stage), never at start and never for a
  project without one - on such a computer that is when Qt loads it. Nothing was decided between the two
  ways of section 4; the flag stays on the BEFORE SELLING list by the user's word. Not tested: no such
  computer was here (the check (l3q) only pretends OpenGL is missing, and sees the import refused in
  words).
- **The sample room is SankoTV's own.** The user's answer D: "build a simple one yourself as a glTF ...
  Record it as made for SankoTV." `app/tools/make_room_model.py` writes it - the shapes, the colours and the
  two small pictures - from the numbers in the script, with Python's standard library and nothing else; no
  model, picture or code of anyone else's is in it. Its files are in the repository
  (`app/tests/fixtures/models3d/`: the room as a .glb and as a .gltf with its data and picture beside it,
  its table as an OBJ), where the Lifecycle family's (l3) checks import them; each says in itself that it
  was made for SankoTV. They are NOT compiled into SankoTV and NOT shipped; if a sample model is ever to
  ship, that is a new entry for the BEFORE SELLING list.
- **The 3D layer's cube** in the Layers panel is drawn in code (`StoryboardPage.cpp`, `layer3DThumb`): no
  icon file, no icon set.
- **A model the artist imports is copied into the project's folder** (`<name>_assets/models/<model>/`) -
  the artist's own file, as their audio file is; SankoTV copies only the files it reads from. Whose
  licence a model is under is the artist's matter, as it is for a picture or a sound they import.
- BEFORE SELLING: item 16 and the note under item 9 were updated with the user's word; nothing is marked
  done.

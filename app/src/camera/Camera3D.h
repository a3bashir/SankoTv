#pragma once

// THE 3D SHOT CAMERA'S ENGINE (Camera Phase 4, round 4A, 2026-12-12; no UI yet). The approved plan is
// Documents\SankoTV-Design\camera\phase4-plan.md with Figma C4-1 834:757 - approved 2026-12-08 with its eight fixes
// (F1-F8) and the user's eleven answers (HANDOFF, the 15:32 section of that day). Round 4B puts it on the canvas.
//
// THE SET. Metres; +X right, +Y up, +Z towards the back of the base camera, which stands at (0, 0, 0) and looks
// along -Z (OpenGL's way). THE PICTURE PLANE (Depth 100 %) is 5 m in front of it (answer 8); a drawing of Depth a is
// a CARD at 5 m / a, drawn so that the base camera sees it exactly as the drawing is - Depth 0 % is a card at
// infinity, the horizon (answer 3). The white Background is the BACKDROP behind everything (F3).
//
// PHASE 2'S DEPTH MATHS IS THIS CAMERA. A 2D camera (centre c, zoom z, rotation r) is the 3D camera slid to c on the
// picture plane's scale, pushed in by (1 - 1/z) x 5 m, rolled by r, looking straight ahead with the lens the scene was
// switched with - every card lands where layerToStage puts it (the derivation is in Camera3D.cpp). So a 2D scene
// switched to 3D keeps its picture, pixel for pixel, at keys and between them: the push-in keeps the 2D zoom's log
// curve (F1), the roll its typed degrees (F2), a passed card Phase 2C's rule (F4).
//
// THE KEYS ARE TODAY'S (the plan, section 5): a 3D key carries a 2D key's anchor - its panel and the place in it, or
// its pinned time on the film - and its ease, one of the same five; its state is the 3D camera's.

#include "camera/CameraModel.h"

#include <QPointF>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QTransform>
#include <QVector>

#include <cmath>

struct Panel;
struct Scene;

namespace shotcam {

struct Stage;
struct CameraState;

// The plan's numbers (kPlaneMetres, kLens3DLeast / kLens3DMost, kFrameWidth3DMm, kSwitchLensMm), Vec3, CameraState3D
// and World are in CameraModel.h since round 4B (a scene holds them by value).

// A turn, as a unit quaternion in doubles (QQuaternion is floats).
struct Turn
{
    double w = 1.0, x = 0.0, y = 0.0, z = 0.0;
    static Turn about(const Vec3 &axis, double degrees);
    Turn operator*(const Turn &o) const;
    Vec3 map(const Vec3 &v) const;
    Turn conjugated() const { return Turn{w, -x, -y, -z}; }
    // The shortest way from this turn to `to`, at w in [0, 1] (never the long way round: the sign is chosen).
    Turn slerp(const Turn &to, double w) const;
};

// The world of a scene whose keys live on a camera canvas of `cameraCanvas` px with frames of `frame` px.
World worldFor(const QSize &cameraCanvas, const QSize &frame, double lens = kSwitchLensMm);

// A KEY OF THE 3D CAMERA: a 2D key's anchor and ease (CameraKey: panelUid and at, or pinned and time; its ease - its
// 2D state is not used) with the 3D camera's state.
struct CameraKey3D
{
    CameraKey timing;
    CameraState3D state;
};

// A SCENE'S 3D CAMERA (answer 4: kept, inactive, while the scene is 2D - see the round's Figma frame). Not in Scene
// yet: round 4B gives Scene its switch and the project file its version.
struct SceneCamera3D
{
    bool on = false;
    World world;
    QVector<CameraKey3D> keys;
    bool isEmpty() const { return keys.isEmpty(); }
};

// --- The 2D camera as a 3D one ----------------------------------------------------------------------------------
// A 2D camera state (keys' space) as the 3D camera: slid on the picture plane's scale, pushed in by (1 - 1/z) x the
// plane's distance, rolled by its rotation, aimed straight ahead, with the world's lens.
CameraState3D from2D(const CameraState &state, const World &world);
// THE SAME CAMERA IN 2D, when there is one: aimed straight ahead (pan and tilt 0, no target) and short of the picture
// plane. `*lensTimes`: the lens against the world's (1 when they are equal) - the picture's own enlargement about its
// centre, which a 2D state has no number for. False when the camera is turned or past the plane.
bool to2D(const CameraState3D &state, const World &world, CameraState *out, double *lensTimes = nullptr);
// Every live key of a scene's 2D camera as a 3D key (the switch to 3D; answer 7's lens is the world's).
SceneCamera3D switchedTo3D(const Scene &scene, const World &world);

// --- The evaluation ---------------------------------------------------------------------------------------------
// The 3D camera at `sceneFrame`, by the 2D evaluation's own rules (live keys, their order, before the first and after
// the last; ShotCamera.h's evaluate). Between two keys at the ease's w:
//   PLACE: the slide is a straight line; the distance to the picture plane changes on a ratio scale - the 2D zoom's
//     log curve (F1), so a 1x-4x push-in is 2x at its middle, not 1.6x. (A key at or past the plane: a straight line.)
//   AIM: the shortest way round (Turn::slerp), never flipping, even past straight up or down.
//   ROLL: its typed degrees in a straight line (F2): 0 to 270 turns 270 degrees, through 135.
//   LENS: on a ratio scale (a zoom at a steady speed, as the 2D zoom).
//   TARGET: when both keys have one, the camera aims at the point between them on the same w.
// No live keys: the base camera (the world's lens).
CameraState3D evaluate3D(const Scene &scene, const SceneCamera3D &camera, double sceneFrame, int fps, int filmStart = 0);
// The aim as a turn (pan, then tilt; no roll), and the camera's whole turn (the aim, then the roll), the target's
// aim worked in.
Turn aimTurn(const CameraState3D &state);
Turn cameraTurn(const CameraState3D &state);
// Pan and tilt that aim from `from` at `at` (degrees); the camera's own pan and tilt when they are the same point.
void aimAt(const Vec3 &from, const Vec3 &at, double *pan, double *tilt);
// Aimed straight ahead: pan and tilt 0 and no target - the 2D camera's way (it may still roll).
bool aimsStraight(const CameraState3D &state);

// --- A scene's 3D camera (round 4B: the switch, Figma C4-1 section 1 and C4-2 with the user's answers) ---------------
// THE SCENE'S SET: the world of its first panel's camera canvas and frame, at `lens` (the scene's, SceneCamera::lens3D).
World sceneWorld(const Scene &scene, double lens);
World sceneWorld(const Scene &scene);
// The 3D camera of a 3D scene at `sceneFrame` (its keys in use; the base camera when it has none). A 2D scene: the
// base camera.
CameraState3D evaluateScene3D(const Scene &scene, double sceneFrame, int fps, int filmStart = 0);
// THE FIRST SWITCH'S CONVERSION: each 2D key as a 3D key - its anchor, pin and ease as they are, its framing
// from2D's (the same picture, round 4A's (c4a-7)).
QVector<CameraKey> keysMade3D(const QVector<CameraKey> &keys2D, const World &world);
// A fingerprint of 2D keys (their anchors, pins, eases and framings): what answer 2's note compares.
quint64 keysPrint(const QVector<CameraKey> &keys2D);
// ANSWER 7: the lens a scene is switched with - the one its 3D layers share, or kSwitchLensMm when they differ (or it
// has none). `*otherLenses`: each 3D layer whose own lens is not the one chosen, as "'Name' (50 mm)", once per name.
double switchLens(const Scene &scene, QStringList *otherLenses = nullptr);
// Each 3D layer of the scene whose own lens is not `lens`, as "'Name' (50 mm)", once per name and lens, in the panels'
// and layers' order: what answer 7's note names (Figma C4-3 section 2, approved 2026-12-14).
QStringList lensesApart(const Scene &scene, double lens);
// THE SWITCH (one Undo step: the whole SceneCamera before and after). To 3D the first time: the 3D keys made from the
// 2D ones at switchLens; after that the kept 3D keys come back as they were (answer 1) - `*edited2D` says whether the
// 2D keys changed since the scene last went back to 2D (answer 2's note). Back to 2D: the 2D keys come back, the 3D
// keys are kept. `*first`: this was the first switch to 3D.
SceneCamera cameraSwitched(const Scene &scene, bool to3D, bool *first = nullptr, bool *edited2D = nullptr);
// CONVERT AGAIN FROM 2D (Figma C4-2 answer 3; C4-3 section 1, approved 2026-12-14): the scene's 3D keys - in use, or
// kept while it is 2D - replaced by keys made from its 2D keys as they are now: the first switch's conversion
// (keysMade3D, the same picture), in the set the scene already has (its lens3D stays, so its cards and models stand
// where they stood). The 2D keys are not touched. In a 2D scene the kept 3D keys are then its 2D keys' twins, so the
// next switch to 3D has nothing to say about 2D edits (print2D is the 2D keys' print as they are now). A scene never
// switched to 3D has no 3D keys to replace: returned as it is.
SceneCamera cameraConvertedAgain(const Scene &scene);
// Whether a key of the scene's 3D camera turns it (pans, tilts or has a target): Stay inside artwork has no simple edge
// then (C4-1 section 2) - greyed.
bool sceneCameraTurns(const Scene &scene);
// Whether a panel holds a 3D layer (a model in the set: drawn live from the camera, so never the 2D path).
bool panelHasModels(const Panel &panel);
// The 2D framing nearest a 3D camera, in the keys' space: its 2D twin when it aims straight ahead short of the picture
// plane (to2D); otherwise its place on the picture plane's scale and its roll (what the 2D parts that need a framing -
// the strip's outline, a key's readout - show).
CameraState nearest2D(const CameraState3D &state, const World &world);
// Every 3D key's 2D framing (CameraKey::state) made again from its 3D one: after the keys are read, the lens changes or
// a key is edited. A scene never switched to 3D is left as it is.
void refreshNearest2D(Scene &scene);

// --- The Camera tool's drags in a 3D scene (round 4B) ---------------------------------------------------------
// Figma C4-1 section 2 and the user's answers 1 and 2: the frame holds still in the middle of the canvas and the camera
// moves. The same handles mean what they mean in 2D: inside the frame the camera slides (Truck and Crane), a corner
// pushes it in or pulls it out, outside a corner it rolls. The gizmo's rings turn it (pan, tilt, roll).
// How far the picture plane is along the camera's line of sight (the base camera's 5 m; a camera that looks away from it
// or stands past it: the base's 5 m).
double planeDistance(const CameraState3D &state, const World &world);
// The zoom the picture plane is seen at: its distance from the base camera over its distance now (a 2D camera's zoom
// when the 3D one aims straight ahead).
double planeZoom(const CameraState3D &state, const World &world);
// SLIDE: sideways and up or down along the camera's own right and up. THE ROOM FOLLOWS THE PEN (the user's answer 5 to
// Figma C4-3, 2026-12-15, after hand test 4B's step 6): what is under the pen at the picture plane's distance moves
// with it by `frame` of the frame's pixels (x right, y down, as the canvas shows the held frame), so the camera goes
// the OPPOSITE way to the pointer. (Until then the camera went the pointer's way, as a 2D frame dragged that way.)
CameraState3D slidCamera(const CameraState3D &start, const World &world, const QPointF &frame);
// PUSH IN OR PULL OUT: along the line of sight until the picture plane is seen at `zoom` (bounded as a 2D zoom).
CameraState3D pushedCamera(const CameraState3D &start, const World &world, double zoom);
// A key of either kind given a framing: a 3D scene's evaluated camera (with its view3D) gives the key its 3D framing
// and the nearest 2D one; a 2D framing is the key's as it is.
void setKeyState(CameraKey &key, const CameraState &state);
// A 3D FRAMING IN A 2D SCENE (Figma C4-3 section 3, approved 2026-12-14: Paste Framing, Use Last Framing and Continue
// Camera between a 3D and a 2D scene): only when it does not turn the camera (aimsStraight) - then its 2D twin
// (nearest2D), a lens that is not the set's as that much zoom, so that the picture plane shows the same. False when it
// turns the camera: no 2D framing shows that, and the entry is greyed. (The other way - a 2D framing in a 3D scene -
// is from2D, the first switch's conversion.)
bool framingAs2D(const CameraState3D &state, const World &world, CameraState *out);

// --- Seeing the set -------------------------------------------------------------------------------------------
// THE PICTURE (keys' space): where the camera sees a set point, in the target's pixels - the frame fitted (or covering,
// as the SHOTS clips) in `target` as shotTransform does. `*depth`: its distance in front of the camera along the line
// of sight (negative behind).
QPointF projectPoint(const CameraState3D &state, const World &world, const Vec3 &point, const QRectF &target,
                     bool cover = false, double *depth = nullptr);
// The lens in the target's pixels, and the camera's turn to the eye's space (the inverse of cameraTurn).
double lensPixels(const CameraState3D &state, const World &world, const QRectF &target, bool cover = false);

// A CARD: a drawing of depth `a` (0 .. 2, Panel::effectiveParallax) standing in the set. Its stage pixel p is the set
// point cardPoint(p): on the plane 5 m / a in front of the base camera, where the base camera sees p. Depth 0 % has no
// place (the horizon): cardWay gives the way it lies in instead. `stageCentre` is the panel's base framing's centre
// (Stage::frameCentre): the world's centre in the panel's space.
Vec3 cardPoint(double a, const QPointF &stagePixel, const World &world, const QPointF &stageCentre);
Vec3 cardWay(const QPointF &stagePixel, const World &world, const QPointF &stageCentre);
// The card's pixels to the target's (a perspective QTransform; affine while the camera aims straight ahead). For a = 0
// the horizon's (rotation only). False when no part of the card is in front of the camera.
bool cardToTarget(double a, const CameraState3D &state, const World &world, const QPointF &stageCentre,
                  const QRectF &target, bool cover, QTransform *out);
// A CARD THE CAMERA HAS PASSED (F4, Phase 2C's rule): not drawn. Phase 2C drops a layer whose divisor
// d = z (1 - a) + a is below kNearCut; for a camera aimed straight ahead that is a card nearer than the picture plane
// (a > 1) within passedWithin(a) of the camera's plane - 0.1 x 5 m x (a - 1) / (a (a - 0.1)) - so 3D keeps exactly
// that, measured square to the card (the camera's distance from the card's plane, whatever its aim), and adds a card
// the camera has gone past (behind its plane). A card at or behind the picture plane is never dropped short of it.
double passedWithin(double a, const World &world);
bool cardPassed(double a, const CameraState3D &state, const World &world);
// The cards passed at `state`, bottom to top, by name (shotcam::passedLayers' 3D twin, for the bar's "Passed 'Bush'").
QStringList passedCards(const Panel &panel, const CameraState3D &state, const World &world);

// THE TURN A MODEL STANDS AT (decision 7): a Phase 3 model's eye - orbit, tilt, roll, at `distance` from its centre -
// is the base camera; the model stands in the set so that the base camera sees it so: turned by roll, tilt and the
// orbit's opposite, its centre `distance` in front. Its picture's offset (x, y, frame px) moves it across the set at
// that distance (the off-centre stretch is the real camera's, measured in the round's report); its scale brings it
// nearer (a scale of 2 is half the distance: the same picture as twice the size at the same distance). A model with
// another lens than the world's is placed for its centre's size at the world's lens.
struct ModelPlacement
{
    Turn turn;           // the model's space to the set's, about its centre
    Vec3 centre;         // where its centre stands in the set
    Vec3 modelCentre;    // its own centre, in its own space (Model::centre)
    double scale = 1.0;  // its size in the set against its own (1: real size)
};
ModelPlacement placementFromPhase3(double orbit, double tilt, double roll, double lens, double distance, double x,
                                   double y, double scale, const Vec3 &modelCentre, const World &world);

} // namespace shotcam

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
#include <QPolygonF>
#include <QRgb>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QTransform>
#include <QVector>

#include <cmath>

struct Layer;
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
//   TARGET (round 4C: Look At, below): two keys with the same target hold it - the camera aims exactly at it at every
//     frame, wherever the layer it is on has got to; with different ones the camera aims at the point between them on the
//     same w; with a target on one key only, the aim swings as above.
//   A PUSH ALONG THE LINE OF SIGHT of a camera that is turned, or that holds a target (round 4C): a straight line, the
//     distance to the target (or to the picture plane) on the same ratio scale - the slide's and the travel's own curves
//     above would bow it. A camera aimed straight ahead keeps exactly the curves above.
//   AN ORBIT (CameraKey::orbit, round 4C): round the target the two keys share, or the key's pivot - the bearing in a
//     straight line of degrees, the distance across on a ratio scale, the height in a straight line; without a shared
//     target pan and tilt go in straight lines of degrees too, so the pivot stays where it was in the picture.
//   THE PATH (CameraKey::path, round 4D; Figma C4-1 section 4): what is said above of the place is a move AsIn2D, every
//     move before round 4D. Straight: the straight line between its keys. Curved: a smooth curve - the moves beside it
//     (each up to the next key) say which way the camera goes through a key they share, so it goes on round a corner
//     instead of turning on the spot; at an end of the path it runs out with no bend. NO OVERSHOOT: along the line
//     joining its two keys the camera never goes past either of them and never back, and it is never higher or lower
//     than they are. A move with no bending neighbours - two keys alone - is the straight line. Both keep the timing
//     above: the distance to what is pushed in on, or to the picture plane, on a ratio scale.
// No live keys: the base camera (the world's lens). A frame with a target has its real pan and tilt filled in.
CameraState3D evaluate3D(const Scene &scene, const SceneCamera3D &camera, double sceneFrame, int fps, int filmStart = 0);
// The aim as a turn (pan, then tilt; no roll), and the camera's whole turn (the aim, then the roll), the target's
// aim worked in.
Turn aimTurn(const CameraState3D &state);
Turn cameraTurn(const CameraState3D &state);
// Pan and tilt that aim from `from` at `at` (degrees); the camera's own pan and tilt when they are the same point.
void aimAt(const Vec3 &from, const Vec3 &at, double *pan, double *tilt);
// Aimed straight ahead: pan and tilt 0 and no target - the 2D camera's way (it may still roll).
bool aimsStraight(const CameraState3D &state);

// --- Look At (round 4C, 2026-12-16; Figma C4-1 section 3, approved 2026-12-08) -------------------------------------
// The same target on both: the same layer by name and the same place on it, or the same point of the set.
bool sameTarget(const CameraState3D &a, const CameraState3D &b);
// WHERE A TARGET IS at the place `at` (0 the first frame, 1 the end) of a panel. A layer's target is the topmost layer of
// that name in the panel - a 3D model where decision 7 stands it, a drawing on its card, posed by its motion (its centre
// is its art's: a run's, its first drawing's, so that the camera does not shake with the drawings). Where the panel has
// none, or only an empty drawing: where the nearest panel before it had it at its end; none before: the place the key
// keeps. A drawing at Depth 0 % is at the horizon and has no place.
struct TargetPlace
{
    Vec3 at;
    bool here = true;       // the panel itself has it (a Point always is)
    bool atHorizon = false; // the panel has it, at Depth 0 %
    int panel = -1;         // whose layer it is, and which; -1: the place the key keeps (or a Point)
    int layer = -1;
};
TargetPlace targetPlace(const Scene &scene, const CameraState3D &state, int panelIndex, double at, const World &world);
// A layer's place in the set: its centre, or the place `on` on it (CameraState3D::targetAt's). False: it has none (an
// empty drawing, the horizon, a folder, the Background).
bool layerPlace(const Panel &panel, const Layer &layer, double at, const World &world, bool centre, const Vec3 &on,
                Vec3 *place);
// The state with the pan and tilt its target gives it (as it is, without one); and with the target let go, aimed where
// it was.
CameraState3D withAim(const CameraState3D &state);
CameraState3D withoutTarget(const CameraState3D &state);
// "'Statue'", "a point on 'Room'", or "a point" (a place of no layer); empty without a target.
QString targetText(const CameraState3D &state);

// WHAT THE CAMERA SEES at a place of its picture - `fromCentre`, the frame's pixels from the frame's centre, y down (the
// picture goes on outside the frame): the topmost thing drawn there, as the shot is drawn (the layers in their order, a
// 3D model hidden by a nearer one, a passed card not there).
struct SetHit
{
    int layer = -1;         // the panel's layer; -1: nothing but the backdrop
    bool atHorizon = false; // a drawing at Depth 0 %: no place
    bool large = false;     // its picture covers half of the frame or more: a room, a painted backdrop, a close-up
    Vec3 place;             // where, in the set
    Vec3 on;                // the same on the layer (CameraState3D::targetAt's)
    double ahead = 0.0;     // metres in front of the camera along the line of sight
};
SetHit hitAt(const Panel &panel, double at, const CameraState3D &state, const World &world, const QPointF &fromCentre);
// DRAWING THROUGH THE CAMERA (round 4E2; Figma C4-1 section 5, C4-8): where on `layer`'s own paper (its pixel before its
// motion at `at`) the point `fromCentre` of the frame (its pixels from the frame's centre, as hitAt's) lands - the line of
// sight met with the card's plane, as the shot places it. Lands: `layerPixel` set. Missed: the line never meets the card
// (above a flat card's horizon) or its motion cannot be undone. EdgeOn: the card is seen at less than 10 degrees there.
// Behind: the card is behind the camera.
enum class ThroughCamera { Lands, Missed, EdgeOn, Behind };
inline constexpr double kEdgeOnDegrees = 10.0;
ThroughCamera cardPixelThrough(const Panel &panel, const Layer &layer, double at, const CameraState3D &state,
                               const World &world, const QPointF &fromCentre, QPointF *layerPixel);
// The card's paper (its pixels before its motion at `at`) on `target`, as the shot draws it there: its motion, then its
// place in the set seen through `state` (the one placement the shot uses). False: wholly behind the camera.
bool cardPaperToTarget(const Panel &panel, const Layer &layer, double at, const CameraState3D &state, const World &world,
                       const QRectF &target, QTransform *out);
// FRONT-ON (round 4E2; C4-1 section 5, the user's answer 6 to C4-6): the eye that sees `layer`'s card straight at its
// face, its paper the right way up and at the frame's own pixel size there - a pixel of the paper one pixel of the frame,
// the paper's `centre` (stage px) at the frame's centre - so that the set is seen from the card's side and a stroke lands
// where the pen is. The card's plane and its motion at `at` (a similarity: moved, turned, sized). False: the card stands
// (the Drawing view's own), or it has no plane.
bool frontOnEye(const Panel &panel, const Layer &layer, double at, const CameraState3D &state, const World &world,
                const QPointF &centre, CameraState3D *eye);
// `state` made to look at a hit: at the layer's centre - or, on a layer that is `large`, at the very place (Figma C4-1:
// "a 3D model, a drawing or a point on the floor or on a model"). False: nothing there, or the horizon.
bool lookAtHit(CameraState3D *state, const Panel &panel, double at, const World &world, const SetHit &hit);
// LOOK AT ON THE KEYS ("a key holds its target", Figma C4-1 section 3): `keys`, a 3D scene's, from the one at `from` and
// on through the live ones after it that hold what `was` holds - the same target, or none like it - given `to`'s target
// (none: let go, each aimed where it was). Each is worked out where its own frame is; an orbit without a target any more
// keeps going round where that was. Stops at the first key that holds something else; returns how many were given it.
int lookAtFrom(const Scene &scene, QVector<CameraKey> *keys, int from, const CameraState3D &was, const CameraState3D &to,
               int fps, int filmStart = 0);

// What the two need of a 3D model's file (installed by the app, as setDraw3D; without it a 3D layer is its picture's
// card): the model's distance, its own when the layer says one, else the one it is fitted to the frame with (0: not
// known); and where a ray first meets it - `from` + `way` x `*along`, `*on` there from its centre in its own space, the
// half of its box in `*half` - by the faces that are drawn (a single-sided one only from its front). `half` (round 4D):
// the half of its box, in its own units.
struct ModelEyes
{
    double (*distance)(const Layer &layer, const QSize &frame) = nullptr;
    bool (*meets)(const Layer &layer, const World &world, const Vec3 &from, const Vec3 &way, double *along, Vec3 *on,
                  Vec3 *half) = nullptr;
    bool (*half)(const Layer &layer, Vec3 *half) = nullptr;
    // (Round 4E: where a ray first meets the model in the set, and its face's way out there, one long.)
    bool (*face)(const Layer &layer, const World &world, const Vec3 &from, const Vec3 &way, Vec3 *point,
                 Vec3 *out) = nullptr;
};
void setModelEyes(const ModelEyes &eyes);
// ON A SURFACE'S CLICK (round 4E; Figma C4-1 section 5): the nearest face of a drawn 3D model, as it stands at `at` of
// the panel, under `fromCentre` (the picture's pixels from its centre) through the camera `state`: where (`*point`), its
// way out (`*out`, towards the camera) and its layer (`*layer`). False: no model there.
bool surfaceAt(const Panel &panel, double at, const CameraState3D &state, const World &world, const QPointF &fromCentre,
               Vec3 *point, Vec3 *out, int *layer);
// LIES FLAT'S FLOOR (round 4E; Figma C4-6 section 4): the highest face of a drawn 3D model straight under `above`, not
// lower than `lowest` (y, metres): its height (`*floor`) and its layer. False: none.
bool floorAt(const Panel &panel, double at, const World &world, const Vec3 &above, double lowest, double *floor,
             int *layer);
// A 3D LAYER'S MODEL AS A BOX OF THE SET (round 4D): its eight corners where decision 7 stands it - bit 0 of the index
// its right side, bit 1 its top, bit 2 its front. Where its keys stand it at `at` of the panel (round 4D2). False: no
// such model (or its file is not to be had).
bool modelBox(const Panel &panel, const Layer &layer, double at, const World &world, Vec3 corners[8]);
// A DRAWING'S CARD AS A LINE ON THE FLOOR PLAN (round 4D; Top View): the two ends of its art - posed by its motion at
// the place `at` of the panel - at the art's middle height, left to right as the base camera sees it. False: the
// Background, a folder, a 3D layer, an empty drawing or one at the horizon (Depth 0 %).
bool cardEnds(const Panel &panel, const Layer &layer, double at, const World &world, Vec3 *left, Vec3 *right);

// --- What Top View drags (round 4D2; Figma C4-5 sections 1 to 3, approved 2026-12-17) --------------------------------
// A CARD'S DEPTH `away` metres in front of the base camera: in whole percents, from 200 % (2.5 m) to 1 % (0.01 .. 2) -
// and how far a card of Depth `a` is (cardPoint's -z).
double depthAtMetres(double away, const World &world);
double metresAtDepth(double a, const World &world);
// HOW MANY STAGE PIXELS A CARD SLIDES so that the point of it that stood `x` metres to the right at Depth `a` stands
// `toX` metres to the right at Depth `toA`: its pixels are larger in the set the farther it is, and its height and its
// size, as the base camera sees them, do not change (answer 1).
double cardSlide(double x, double a, double toX, double toA, const World &world);
// A 3D MODEL'S NUMBERS FOR ANOTHER PLACE ON THE FLOOR: placementFromPhase3 undone. The model as it stands at the place
// `at` of the panel, its centre gone to `to` (its own height is kept: `to.y` is not read), its real size, its turn and
// its lens as they are: its offset (`*x`, `*y`, frame px) and its `*distance` there. False: not in front of the base
// camera, or it stands nowhere now (its file is not to be had).
bool modelMovedTo(const Panel &panel, const Layer &layer, double at, const Vec3 &to, const World &world, double *x,
                  double *y, double *distance);
// A DRAWING'S MAIN COLOUR ("in the drawing's main colour", section 1): the mean of the colours most of its art has - of
// a run, its first drawing with any. 0: nothing drawn.
QRgb mainColour(const Layer &layer);
// --- A scene's 3D camera (round 4B: the switch, Figma C4-1 section 1 and C4-2 with the user's answers) ---------------
// THE SCENE'S SET: the world of its first panel's camera canvas and frame, at `lens` (the scene's, SceneCamera::lens3D).
World sceneWorld(const Scene &scene, double lens);
World sceneWorld(const Scene &scene);
// The 3D camera of a 3D scene at `sceneFrame` (its keys in use; the base camera when it has none). A 2D scene: the
// base camera.
CameraState3D evaluateScene3D(const Scene &scene, double sceneFrame, int fps, int filmStart = 0);
// THE CAMERA'S PATH AS IT IS DRAWN (round 4D; Figma C4-1 section 4: in Explore view and Top View): a 3D scene's live keys
// in order, and for each move between two of them the places the camera goes through, by evaluateScene3D itself.
struct CameraPath
{
    struct Move
    {
        bool holds = false;    // a Hold: it stays, then is at the next key (nothing to draw between them)
        QVector<Vec3> points; // from its key's place to the next one's
    };
    QVector<int> keys;       // in scene.camera.keys
    QVector<double> frames;  // theirs, in the scene
    QVector<Vec3> places;    // where the camera stands at them
    QVector<Move> moves;     // one fewer than the keys
};
CameraPath cameraPath(const Scene &scene, int fps, int filmStart = 0, int steps = 32);
// The two with other keys than the scene's own: `camera` in their place (a key's point in hand, not let go yet).
CameraPath cameraPath(const Scene &scene, const SceneCamera &camera, int fps, int filmStart = 0, int steps = 32);
CameraState3D evaluateScene3D(const Scene &scene, const SceneCamera &camera, double sceneFrame, int fps, int filmStart = 0);
// A KEY'S POINT DRAGGED IN TOP VIEW (Figma C4-1 section 4, approved 2026-12-08: "Dragging a key's point in Top view moves
// the camera there at that key"): the scene's camera with that key's place at `place`. It goes on looking at its target
// when it has one; otherwise its pan, its tilt and everything else stay as they are. No such key: as it is.
SceneCamera cameraKeyMoved(const Scene &scene, int keyIndex, const Vec3 &place);

// --- The canvas's own two views of the set (round 4D; Figma C4-1 section 4, answer 6) ----------------------------
// AN EYE ROUND A PLACE: `away` metres from `middle`, `round` degrees round it from the base camera's side (+ to its right),
// `rise` degrees above it, looking at it. Its lens is the base camera's.
CameraState3D eyeRound(const Vec3 &middle, double round, double rise, double away);
// WHAT EITHER VIEW OPENS ON: the box round the camera, its path, the models and the drawings at the place `at` of the
// panel. A drawing beyond kSetReach picture planes is the distance: seen, not reached for.
inline constexpr double kSetReach = 4.0;
void setBounds(const Panel &panel, double at, const World &world, const CameraPath &path, const CameraState3D &now,
               Vec3 *least, Vec3 *most);
// The path kind of the move that starts at a key, as it is shown: a move AsIn2D is "Straight" (the two C4-1 names).
bool curvedMove(const CameraKey &key);
// A NEW KEY'S PATH: `key`, new at `sceneFrame` of a 3D scene (its camera as it is before the key is added). Put into a
// move, it goes on on that move's path; before the first key, the move to that one is Curved. After the last key, the
// move that now leads to it is a new one: Curved, in `after` - the camera the key is added to, with the scene's keys in
// the scene's order (null: left alone) - when that key says AsIn2D. A 2D scene: nothing.
void keepPath(const Scene &scene, double sceneFrame, int fps, int filmStart, CameraKey *key, SceneCamera *after = nullptr);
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
// or stands past it: the base's 5 m). With a target (round 4C): how far the target is - a push travels towards it and a
// slide goes by what is seen there.
double planeDistance(const CameraState3D &state, const World &world);
// The zoom the picture plane is seen at: its distance from the base camera over its distance now (a 2D camera's zoom
// when the 3D one aims straight ahead).
double planeZoom(const CameraState3D &state, const World &world);
// SLIDE: sideways and up or down along the camera's own right and up. THE ROOM FOLLOWS THE PEN (the user's answer 5 to
// Figma C4-3, 2026-12-15, after hand test 4B's step 6): what is under the pen at the picture plane's distance moves
// with it by `frame` of the frame's pixels (x right, y down, as the canvas shows the held frame), so the camera goes
// the OPPOSITE way to the pointer. (Until then the camera went the pointer's way, as a 2D frame dragged that way.)
CameraState3D slidCamera(const CameraState3D &start, const World &world, const QPointF &frame);
// PUSH IN OR PULL OUT: along the line of sight until the picture plane is seen at `zoom` (bounded as a 2D zoom). With a
// target: towards it, until it is seen at `zoom` (5 m over its distance), never past it - a set may be of any size, so
// only bounded to a thousandth and a thousand times the picture plane's distance.
CameraState3D pushedCamera(const CameraState3D &start, const World &world, double zoom);
// THE QUICK MOVES IN A 3D SCENE (round 4C; Figma C4-1 section 3): START is the camera as it is, END START moved by the
// amounts. Push In and Pull Out along the line of sight; Pan and Tilt turn the camera (by Turn's degrees - its END looks
// at no target); Truck and Crane slide it (by Move's share of the frame, as a drag); Rotate rolls it; Orbit takes it
// round its target, or round `*pivot` without one (`orbit` and `pivot` are then START's key's). `moves` false: nothing to
// go round, or no room (the zoom is at its limit).
struct QuickFrames3D
{
    CameraState3D start, end;
    double orbit = 0.0;
    Vec3 pivot;
    bool moves = false;
};
QuickFrames3D quickMove3D(QuickMove move, const CameraState3D &start, const QuickAmounts &amounts, const World &world,
                          const Vec3 *pivot = nullptr);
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
// ANOTHER CAMERA'S FRAME AS THIS ONE SEES IT (round 4C: a Quick Move's START and END under the pointer, Figma C4-1
// section 3): the edge of `other`'s picture where it looks - planeDistance in front of it: its target, or the picture
// plane - in the target's pixels, cut where it goes behind `eye`. The camera itself: the frame, corner for corner from
// the top left. Fewer than three corners: out of sight. `*centre`: its middle (only when it is in front; else false).
QPolygonF frameSeenFrom(const CameraState3D &eye, const CameraState3D &other, const World &world, const QRectF &target,
                        QPointF *centre = nullptr, bool *centreSeen = nullptr);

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
// The cards passed at `state`, bottom to top, by name (shotcam::passedLayers' 3D twin, for the bar's "Passed 'Bush'"),
// where they stand at the place `at` of the panel.
QStringList passedCards(const Panel &panel, const CameraState3D &state, const World &world, double at = 0.0);

// --- THE CARD'S WAY (round 4E, 2026-12-19; Figma C4-1 section 5, C4-6 section 4) ----------------------------------------
// A card that does not stand (Layer::cardWay): Lies Flat, Faces the Camera or On a Surface. Its stage pixel p is the
// set point origin + u p.x + v p.y, on its own plane; a card that stands is cardPoint's plane, pixel for pixel.
enum class CardWay { Stands = 0, LiesFlat = 1, FacesCamera = 2, OnSurface = 3 };
struct CardPlane
{
    Vec3 origin, u, v;
    Vec3 point(const QPointF &p) const { return origin + u * p.x() + v * p.y(); }
    Vec3 front() const; // its art's side, one long
};
// How the layer's card sits: a drawing in a folder, the folder's way; Stands for anything but a drawing.
CardWay cardWayOf(const Panel &panel, const Layer &layer);
// HIDE BEHIND 3D OBJECTS, ITS OWN CHOICE (round 4E1b; Figma C4-6 section 3, the user's answer 4 of 2026-12-19): a drawing
// in a folder, the folder's (its own can no longer differ); a folder, its own; else the drawing's - -1 the scene's,
// 1 hides, 0 never (Layer::hides3D). -1 for the Background and a 3D layer.
int hides3DOf(const Panel &panel, const Layer &layer);
// Whether any drawn card of the panel does not stand (the 2D camera's way then cannot draw the shot).
bool anyCardTurns(const Panel &panel);
// The box of the art the way turns about, stage px: every drawing of the layer together, or of every drawing in its
// folder when the folder's way is used.
QRect wayArtOf(const Panel &panel, const Layer &layer);
// WHERE THE CARD IS PLACED FROM (round 4E2b; hand test 4E2, step 10), stage px: the box its way's owner (its folder, or
// itself) kept when the way was chosen (Layer::wayArt) - empty while none was drawn then - or, none kept, wayArtOf.
QRectF wayPlaceOf(const Panel &panel, const Layer &layer);
// Keep the art's box of `owner` (a drawing or a folder) as where its way was chosen: set, empty when it has no art.
void keepWayPlace(const Panel &panel, Layer *owner);
// The plane of `layer`'s card of depth `a` as the camera at `eye` sees it (Faces the Camera turns to it). False for a
// card that stands, the horizon's (a = 0) and a card with no art. Placed from wayPlaceOf (round 4E2b; until then from
// wayArtOf, the art as it is now). `at` (round 4F): the place in the panel - On a Surface rides its model as it stands
// there (surfaceNow); 0, the panel's start, for the checks that ask without it.
bool cardPlaneOf(const Panel &panel, const Layer &layer, double a, const CameraState3D &eye, const World &world,
                 CardPlane *out, double at = 0.0);
// cardToTarget for any plane.
bool planeToTarget(const CardPlane &plane, const CameraState3D &state, const World &world, const QRectF &target,
                   bool cover, QTransform *out);
// Passed, for a card that does not stand: the camera on its back side or in its plane (the rule square to its plane).
bool planePassed(const CardPlane &plane, const CameraState3D &state);
// Lies Flat's lift and On a Surface's: 0.1 % of how far it is from the base camera, off its ground (C4-6 section 4).
inline constexpr double kCardLift = 0.001;
// The size kept by a card put On a Surface: metres a stage pixel at depth `a` (cardPoint's scale).
double cardMetresPerPixel(double a, const World &world);

// --- A drawing seen too near, and its cut edge (round 4C2; Figma C4-4, approved 2026-12-16) --------------------------
// HOW MANY TIMES ITS OWN SIZE A DRAWING IS SHOWN by the 3D camera, from its own distance to it (section 4): how far its
// card stands from the base camera over how far it is now - the nearest of what the frame shows of its art, along the
// line of sight, but never nearer than the camera is to the card itself (square to it), so a camera that only turns
// enlarges nothing - times the lens against the set's. Aimed straight ahead that is the 2D camera's zoom, for a drawing
// on the picture plane. At the horizon (Depth 0 %): the lens alone. 0: nothing of it is in the frame (or it is hidden,
// passed, empty, a 3D model - drawn live, never soft - the Background or a folder). A layer's own size keys are not
// counted, as 2D's "Soft" does not count them.
double drawingTimes(const Panel &panel, const Layer &layer, double at, const CameraState3D &state, const World &world);
// The drawing shown the most times its own size, by name (the topmost of equals): what "Soft 1.40x 'Hero'" names.
struct SoftDrawing
{
    QString name;
    double times = 0.0; // 0: no drawing in the frame
};
SoftDrawing softestDrawing(const Panel &panel, double at, const CameraState3D &state, const World &world);
// THE CUT EDGE OF A DRAWING (section 3): whether the frame shows any of the line `from` - `to` of the panel's layer
// (its own stage px, before its motion) - at least half a frame pixel inside the frame, in front of the camera, and not
// hidden by a solid 3D model above it in the layer list (asked at points along what shows; other drawings above are not
// asked, as in 2D). `stageCentre`: cardPoint's.
bool cardLineShows(const Panel &panel, int layer, double at, const QPointF &from, const QPointF &to,
                   const CameraState3D &state, const World &world, const QPointF &stageCentre);
// WHAT OF A DRAWING THE FRAME WOULD TAKE: the frame's four corners on the layer's own plane, in its own stage px (before
// its motion), as the box round them. False: a corner never meets the plane - no drawing, however large, fills the frame.
bool frameOnCard(const Panel &panel, const Layer &layer, double at, const CameraState3D &state, const World &world,
                 const QPointF &stageCentre, QRectF *reach);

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
// A 3D LAYER'S MODEL IN THE SET (round 4F): placementFromPhase3 from its numbers at `distance`, then as many times larger
// and farther along its ray as its keys and its folder make it there (Layer::Model3D::setSize, setFar, which
// Panel::modelInSet sets; 1 on a layer's own model). The one way the set, the clicks and Top View place a model.
ModelPlacement modelPlacement(const Layer &layer, double distance, const Vec3 &modelCentre, const World &world);
// ON A SURFACE, WHERE IT IS NOW (round 4F; Layer::surfaceModel): the ten numbers of `owner`'s surface (point, way out,
// top's way, metres a stage pixel - as Layer::surface) at `at` of the panel - on its model as that model stands there,
// or, its model not in the panel or not to be stood, where the click found it. True: on its model (a Lies Flat card
// riding its model asks this - round 4F, the user's answer 4 to Figma C4-9); false: where the click found it.
// (Until the answer: `void surfaceNow(...)`, the same numbers.)
bool surfaceNow(const Panel &panel, const Layer &owner, double at, const World &world, double out[10]);
// A CARD THAT LIES FLAT ON A 3D MODEL'S TOP (round 4F, the user's answer 4 to Figma C4-9: "rides the model, as a card On a
// Surface does: it stays on that top as the model moves, turns or changes size"): its surface as Layer::surface has it -
// the middle of its art on the floor at `floor` m (unlifted), its way out straight up, its top away from the camera, its
// size cardMetresPerPixel - exactly where Lies Flat lays it at depth `a`. False: no art, or no depth to lie at.
bool flatSurfaceOf(const Panel &panel, const Layer &layer, double a, const World &world, double floor, double out[10]);
// The other way (the click, round 4F): a surface found in the set (`surface`, as Layer::surface) on the model of
// `model` as it stands at `at`, in that model's own space (Layer::surfaceOnModel). False: the model cannot be stood.
bool surfaceOnModel(const Panel &panel, const Layer &model, double at, const World &world, const double surface[10],
                    double onModel[10]);

} // namespace shotcam

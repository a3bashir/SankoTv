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

// The plan's numbers: the picture plane's distance (answer 8), the lens's range (as the 3D bar's), the frame's width
// the lens is measured on (View3D.h's kFrameWidthMm), and the lens a scene is switched with when its 3D layers do not
// share one (answer 7).
inline constexpr double kPlaneMetres = 5.0;
inline constexpr double kLens3DLeast = 18.0, kLens3DMost = 135.0;
inline constexpr double kFrameWidth3DMm = 36.0;
inline constexpr double kSwitchLensMm = 35.0;

// A point or a way in the set, in doubles (the camera's maths is done in doubles; the graphics card gets floats).
struct Vec3
{
    double x = 0.0, y = 0.0, z = 0.0;
    Vec3() = default;
    Vec3(double ax, double ay, double az) : x(ax), y(ay), z(az) {}
    Vec3 operator+(const Vec3 &o) const { return Vec3(x + o.x, y + o.y, z + o.z); }
    Vec3 operator-(const Vec3 &o) const { return Vec3(x - o.x, y - o.y, z - o.z); }
    Vec3 operator*(double k) const { return Vec3(x * k, y * k, z * k); }
    double dot(const Vec3 &o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(const Vec3 &o) const { return Vec3(y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x); }
    double length() const { return std::sqrt(x * x + y * y + z * z); }
    bool operator==(const Vec3 &o) const { return x == o.x && y == o.y && z == o.z; }
    bool operator!=(const Vec3 &o) const { return !(*this == o); }
};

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

// THE SET'S SCALE for a scene (answers 7 and 8): the picture plane `plane` metres in front of the base camera, the
// lens the scene was switched with, the frame's pixels and the base framing's centre in the keys' space (the camera
// canvas's centre: Panel::cameraCanvas, as shotcam::neutral). One pixel of the picture plane is metresPerPixel().
struct World
{
    double plane = kPlaneMetres;
    double lens = kSwitchLensMm;
    QSizeF frame;
    QPointF centre;
    double metresPerPixel() const
    {
        return frame.width() > 0.0 && lens > 0.0 ? plane * kFrameWidth3DMm / (lens * frame.width()) : 0.0;
    }
};
// The world of a scene whose keys live on a camera canvas of `cameraCanvas` px with frames of `frame` px.
World worldFor(const QSize &cameraCanvas, const QSize &frame, double lens = kSwitchLensMm);

// ONE FRAMING OF THE 3D CAMERA (the plan, section 5): where it stands, where it aims (pan and tilt), its roll and its
// lens; optionally a target, which it aims at from wherever it stands (pan and tilt are then worked out).
struct CameraState3D
{
    Vec3 place;           // metres
    double pan = 0.0;     // degrees; + turns the camera to its right, about the set's up
    double tilt = 0.0;    // degrees, -90 (straight down) .. 90 (straight up); + aims up
    double roll = 0.0;    // degrees, clockwise as the 2D camera's rotation (the picture turns the other way); as typed
    double lens = kSwitchLensMm; // mm on a frame 36 mm wide
    bool hasTarget = false;
    Vec3 target;
    bool operator==(const CameraState3D &o) const
    {
        return place == o.place && pan == o.pan && tilt == o.tilt && roll == o.roll && lens == o.lens
            && hasTarget == o.hasTarget && (!hasTarget || target == o.target);
    }
    bool operator!=(const CameraState3D &o) const { return !(*this == o); }
};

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

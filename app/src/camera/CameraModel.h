#pragma once

// THE SHOT CAMERA'S DATA (Phase 1A, 2026-10-25; the spec is
// Documents\SankoTV-Design\camera\phase1-spec.md). Header-only on purpose:
// StoryboardModel.h holds these by value, and every target that compiles
// the model compiles them for free. The functions live in ShotCamera.h.
//
// ONE CAMERA PER SCENE, owned by the scene (never by a panel). A key is
// ANCHORED to the panel it was set on - (panel, where in it) - and its time
// in the scene is DERIVED from the panels' durations, so retiming,
// inserting, deleting and reordering panels moves every key with its
// drawing without any command touching a key (the spec's section 2, the
// user's decision 1).

#include <QMargins>
#include <QPointF>
#include <QRect>
#include <QSize>
#include <QSizeF>
#include <QString>
#include <QVector>
#include <QtGlobal>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>

namespace shotcam {

// THE STAGE (Phase 2A, the stage margin, 2026-10-31; the Phase 2 spec's
// section 3). The CANVAS is what the layers are - the stage, drawn on - and
// the FRAME is the shot at 1x, what the MP4 and the stills show. Without a
// margin they are the same size (every project made before 2A), and every
// camera function reduces, term for term, to the Phase 1 expression it
// replaced. The base framing (zoom 1) is the frame, wherever it lies on the
// stage: centred with the project's symmetric margin (Phase 2A), anywhere
// with a panel's own margins, which differ side by side (batch 6c).
struct Stage
{
    QSize canvas;
    QSize frame;
    QPoint origin; // the frame's top-left on the stage
    Stage() = default;
    // Implicit on purpose: a size alone is a stage without a margin.
    Stage(const QSize &size) : canvas(size), frame(size) {}
    Stage(const QSize &canvasSize, const QSize &frameSize)
        : canvas(canvasSize), frame(frameSize.isEmpty() ? canvasSize : frameSize),
          origin((canvas.width() - frame.width()) / 2, (canvas.height() - frame.height()) / 2)
    {
    }
    Stage(const QSize &canvasSize, const QSize &frameSize, const QPoint &frameOrigin)
        : canvas(canvasSize), frame(frameSize), origin(frameOrigin)
    {
    }
    bool hasMargin() const { return frame != canvas; }
    QSize margin() const
    {
        return QSize((canvas.width() - frame.width()) / 2,
                     (canvas.height() - frame.height()) / 2);
    }
    // The base framing in canvas px.
    QRect frameRect() const { return QRect(origin, frame); }
    QPointF frameCentre() const
    {
        return QPointF(origin.x() + frame.width() / 2.0, origin.y() + frame.height() / 2.0);
    }
};

// A stage of `canvas` with `margin` px on each side (0 x 0: none). An
// invalid margin - negative, or leaving no frame - is no margin.
inline Stage stageWithMargin(const QSize &canvas, const QSize &margin)
{
    const QSize frame(canvas.width() - 2 * margin.width(),
                      canvas.height() - 2 * margin.height());
    if (margin.width() < 0 || margin.height() < 0 || frame.width() < 1
        || frame.height() < 1)
        return Stage(canvas);
    return Stage(canvas, frame);
}

// A stage of `canvas` with each side's own margin (batch 6c). Invalid margins,
// the same: no margin.
inline Stage stageWithMargins(const QSize &canvas, const QMargins &margins)
{
    const QSize frame(canvas.width() - margins.left() - margins.right(),
                      canvas.height() - margins.top() - margins.bottom());
    if (margins.left() < 0 || margins.top() < 0 || margins.right() < 0 || margins.bottom() < 0
        || frame.width() < 1 || frame.height() < 1)
        return Stage(canvas);
    return Stage(canvas, frame, QPoint(margins.left(), margins.top()));
}

// --- THE 3D SHOT CAMERA'S DATA (Camera Phase 4; round 4A's engine in Camera3D.h, round 4B puts it in the scene and
// the project file) --------------------------------------------------------------------------------------------------
// Here, not in Camera3D.h, because a scene holds them by value (StoryboardModel.h) and every target that compiles the
// model compiles them. Metres; +X right, +Y up, the base camera at the origin looking along -Z; the picture plane
// (Depth 100 %) 5 m in front of it (answer 8); the lens in mm on a frame 36 mm wide, 18 to 135 mm as the 3D bar's.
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

// WHAT A TARGET IS (round 4C, 2026-12-16; Figma C4-1 section 3, Look At): a place in the set (Point); a layer's centre
// (Layer) or a place on a layer (LayerPoint), the layer held BY ITS NAME, so that the target follows the layer of that
// name from panel to panel; or, only in an evaluated frame, a place on the way from one target to another (Between).
enum class TargetKind { Point, Layer, LayerPoint, Between };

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
    // Where the target is in the set. For a Layer or a LayerPoint: where it was when the key was written - what the
    // camera keeps aiming at where no panel has the layer (shotcam::targetPlace finds it anew at every frame).
    Vec3 target;
    TargetKind targetKind = TargetKind::Point;
    QString targetLayer; // Layer, LayerPoint: the layer's name
    // LayerPoint: where on it - on a 3D model, from the model's centre in its own space; on a drawing, the drawing's own
    // pixel (before its motion) from the frame's centre, so that neither a margin nor a canvas resize moves it.
    Vec3 targetAt;
    bool operator==(const CameraState3D &o) const
    {
        return place == o.place && pan == o.pan && tilt == o.tilt && roll == o.roll && lens == o.lens
            && hasTarget == o.hasTarget
            && (!hasTarget
                || (target == o.target && targetKind == o.targetKind && targetLayer == o.targetLayer
                    && targetAt == o.targetAt));
    }
    bool operator!=(const CameraState3D &o) const { return !(*this == o); }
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
    bool operator==(const World &o) const
    {
        return plane == o.plane && lens == o.lens && frame == o.frame && centre == o.centre;
    }
    bool operator!=(const World &o) const { return !(*this == o); }
};

// A 3D SCENE'S CAMERA AT ONE FRAME, carried by the CameraState every consumer already passes (round 4B): the
// canvas, the preview, the SHOTS clips, the panel strip and the exports evaluate a scene's camera once
// (shotcam::evaluateAtPanel) and draw what it returns, so a 3D scene's frame reaches all of them on the one road.
// `exact2D`: the 2D camera that the CameraState's own numbers are draws this frame pixel for pixel (a camera aimed
// straight ahead with the world's lens, short of the picture plane, its frame inside the stage, and no 3D layer in
// the panel - a 2D scene switched to 3D shows exactly as before), so the 2D paths draw it; otherwise the 3D one does
// (ShotCamera.h, needs3D).
// WHICH PICTURE OF THE SET (round 4D): the shot, as everything above draws it; or one of the canvas's own two views,
// which are never a shot: EXPLORE, the set from anywhere on a dark ground, each drawing behind whatever of the set is
// nearer (the layers' order says nothing when it is looked at from the side); MODELS ALONE, on nothing - Top View's
// floor plan, which draws the cards itself.
enum class SetPicture { Shot, Explore, ModelsAlone };
inline constexpr unsigned int kExploreGround = 0xff2f3239; // Explore view's ground, as a QRgb (Figma C4-1 section 4)

struct View3D
{
    CameraState3D camera;
    World world;
    bool exact2D = false;
    SetPicture picture = SetPicture::Shot;
    // ART KEPT PAST THE STAGE (round 4D2; Figma C4-5 section 5, Way B, the user's answer 5): once any of the scene's
    // camera keys turns, tilts or looks at something, every frame of the scene shows the art its drawings keep past
    // their stage, so none of it comes into the picture in the middle of a shot. False: a still drawing at Depth 100 %
    // ends at its stage, as in 2D.
    bool keepsArt = false;
    // THE SCENE'S DRAWINGS (round 4E): Depth-Tested, its drawings hidden behind the 3D objects nearer the camera
    // (SceneCamera::depthTested), each drawing's own choice aside (Layer::hides3D).
    bool depthTested = false;
    // THE HIDDEN PART'S EDGE (round 4E; the plan, section 4: "playback may use the plain edge, exports the smooth one"):
    // 1 the plain edge, 2 the smooth one (the depth worked at twice the size each way). The exports set 2 (renderShot).
    int edgeTimes = 1;
    bool operator==(const View3D &o) const
    {
        return camera == o.camera && world == o.world && exact2D == o.exact2D && picture == o.picture
            && keepsArt == o.keepsArt && depthTested == o.depthTested && edgeTimes == o.edgeTimes;
    }
};

// One framing. The frame has the CANVAS's aspect: width = canvasW / zoom,
// height = canvasH / zoom, centred on (cx, cy), turned by `rotation`
// degrees clockwise about its centre. NEUTRAL = {canvasW/2, canvasH/2, 1,
// 0}: the whole canvas, which is exactly the shot every project had before
// the camera existed.
struct CameraState
{
    double cx = 0.0;       // canvas px
    double cy = 0.0;       // canvas px
    double zoom = 1.0;     // 1 = the whole canvas; 2 = half its width
    double rotation = 0.0; // degrees, clockwise
    // A 3D SCENE'S FRAME (round 4B): its 3D camera, beside the nearest 2D framing (the numbers above: the 2D twin when
    // the camera aims straight ahead). Null in a 2D scene: every 2D frame is exactly what it was.
    std::shared_ptr<const View3D> view3D;
    bool operator==(const CameraState &o) const
    {
        return cx == o.cx && cy == o.cy && zoom == o.zoom
            && rotation == o.rotation
            && (view3D == o.view3D || (view3D && o.view3D && *view3D == *o.view3D));
    }
    bool operator!=(const CameraState &o) const { return !(*this == o); }
};

// The ease of the segment that STARTS at a key.
enum class Ease { Linear, EaseIn, EaseOut, EaseInOut, Hold };

// w(u) for u in [0, 1], the one curve of every key's ease - the camera's (shotcam::ease
// reads it) and a layer's (batch I-1): Linear u; Ease In u^2; Ease Out 1-(1-u)^2; Ease
// In/Out 3u^2-2u^3; Hold 0 until the next key. Here, header-only, so the model's own
// flatten (StoryboardModel.h) poses a layer with the camera's curve, in every target.
inline double easeCurve(Ease e, double u)
{
    u = u < 0.0 ? 0.0 : (u > 1.0 ? 1.0 : u);
    switch (e) {
    case Ease::Linear:
        return u;
    case Ease::EaseIn:
        return u * u;
    case Ease::EaseOut:
        return 1.0 - (1.0 - u) * (1.0 - u);
    case Ease::EaseInOut:
        return u * u * (3.0 - 2.0 * u);
    case Ease::Hold:
        return u >= 1.0 ? 1.0 : 0.0;
    }
    return u;
}

// WHAT A MOVE DOES (2026-11-06, Figma CAM-2): a segment's end key against
// its start key, for the canvas's movement glyphs - editing guides only,
// never drawn by anything that renders the shot. shotcam::motionBetween /
// segmentMotion (ShotCamera.h) work it out.
struct Motion
{
    int zoom = 0;   // +1 pushes in, -1 pulls out, 0 neither
    QPointF pan;    // the centre's travel in canvas px; null: no pan
    int rotate = 0; // +1 clockwise, -1 anticlockwise, 0 neither
    bool any() const { return zoom != 0 || !pan.isNull() || rotate != 0; }
};

// THE PATH OF A 3D MOVE (round 4D, 2026-12-17; Figma C4-1 section 4, approved 2026-12-08): how the camera's place gets
// from one 3D key to the next. Curved: a smooth curve through the keys, never past them (Camera3D.h, evaluate3D) - what
// a new 3D move is. Straight: the straight line. AsIn2D: exactly as before round 4D - the slide in a straight line and
// the travel towards the picture plane on the 2D zoom's curve - so a 2D scene switched to 3D stays the same picture;
// every key converted from a 2D one, and every key of a file older than version 13.
enum class MovePath { AsIn2D, Curved, Straight };

struct CameraKey
{
    quint64 panelUid = 0; // the panel it was set on (PanelUid::value)
    double at = 0.0;      // where in that panel: 0 = its first frame, 1 = its end
    CameraState state;
    Ease ease = Ease::EaseInOut;
    // PINNED TO THE SOUND (Phase 2E, 2026-11-01; the Phase 2 spec's 5.2,
    // decisions D16-D21): the key holds its TIME on the film instead of its
    // panel, so a retime moves the drawings under it and it stays on its
    // beat. panelUid / at are unused while pinned. A pinned key whose time
    // falls outside its scene's span is STRANDED (derived, never stored):
    // kept, saved, drawn, not evaluated, live again when the scene covers
    // its time again.
    bool pinned = false;
    double time = 0.0; // seconds from the film's start; used only when pinned
    // A 3D KEY'S FRAMING (round 4B): in a 3D scene's list (SceneCamera::is3D) this is the key's camera and `state`
    // is not read; a 2D key's is not read. The anchor, the pin and the ease above are the same for both.
    CameraState3D state3D;
    // AN ORBIT STARTS HERE (round 4C; Figma C4-1 section 3): the move to the next key goes round - by `orbit` degrees,
    // + the way Orbit Left goes (the camera to its left, turning right) - about the target the two keys share, or about
    // `pivot` when they share none. 0: a straight move, as every key before round 4C. The move's, as the ease is, so it
    // is not part of the framing: a copied framing carries no orbit.
    double orbit = 0.0;
    Vec3 pivot;
    // THE PATH of the move to the next key (round 4D), in a 3D scene; an orbit goes round whatever it says. The move's, as
    // the ease and the orbit are. A key with no move after it says AsIn2D; the move it gets then is Curved (keepPath).
    MovePath path = MovePath::AsIn2D;
};

// A SCENE'S CAMERA. `keys` is the list IN USE. A scene switched to the 3D camera (round 4B; Figma C4-1 section 1,
// C4-2 and the user's answers of 2026-12-13) keeps TWO LISTS: its 2D keys and its 3D keys, one in use, the other
// kept as it was (`other`). The first switch to 3D makes the 3D keys from the 2D ones (the same picture); after that a
// switch only swaps the lists, so keys edited in 2D never change the kept 3D keys (answer 1), and the whole switch is
// one Undo step (the camera's edit command holds the whole SceneCamera). Both lists are anchored to the panels, so a
// panel added, retimed or deleted moves (or strands) both alike.
struct SceneCamera
{
    QVector<CameraKey> keys; // the list in use; empty in a 2D scene = the neutral camera
    bool is3D = false;       // the 3D camera is in use: `keys` are 3D keys (state3D), `other` the 2D ones
    bool made3D = false;     // the scene has been switched to 3D once: `other` holds its 3D keys while it is 2D
    QVector<CameraKey> other; // the list not in use (see above); empty and unused while made3D is false
    double lens3D = kSwitchLensMm; // the set's lens (answer 7): the lens the scene was first switched with
    // The 2D keys' fingerprint when the scene last went back to 2D (0: it never did): switching to 3D again after
    // they changed says so (answer 2's grey note). shotcam::keysPrint.
    quint64 print2D = 0;
    // DRAWINGS: LAYER ORDER OR DEPTH-TESTED (round 4E, 2026-12-19; Figma C4-1 section 6, decision 2): false, the
    // default, the Layers panel's order decides what is on top, as in 2D; true, each drawing is hidden where a 3D object
    // is nearer the camera than it (a drawing may say otherwise: Layer::hides3D). Saved as "drawings" (version 15).
    bool depthTested = false;
    // A 3D scene is never "the neutral camera": its frames are the set seen from its 3D camera.
    bool isEmpty() const { return keys.isEmpty() && !is3D; }
    const QVector<CameraKey> &keys2D() const { return is3D ? other : keys; }
    const QVector<CameraKey> &keys3D() const { return is3D ? keys : other; }
};

// LAYER MOTION (batch I-1, 2026-11-24; Figma I-1 693:755, approved with the user's answers
// that evening). A layer's own move over its panel, before its depth and the camera place
// it: where it is moved from where it is drawn, turned and sized about its PIVOT (the
// centre of its drawn art when it first animated), and its opacity. The identity pose is
// the layer as drawn.
struct LayerPose
{
    double dx = 0.0, dy = 0.0; // stage px, from where it is drawn
    double rotation = 0.0;     // degrees, clockwise, about the pivot
    double scale = 1.0;        // one size for both directions, about the pivot (1 = as drawn)
    double opacity = 1.0;      // 0 .. 1, the Layers panel's slider
    // A 3D MODEL'S TURN IN A 3D SCENE'S SET (round 4F, 2026-12-21; Figma C4-1's plan row 4F: "add the turn, rather than a
    // second kind of key, so a 3D model and a drawing animate the same way"): degrees added to its model's own orbit and
    // tilt (Layer::Model3D) at this pose - its roll is `rotation` and its size in the set `scale` (Panel::modelInSet).
    // 0 for every other layer, and read in 3D scenes only, as a key's distance is.
    double orbit = 0.0, tilt = 0.0;
    bool operator==(const LayerPose &o) const
    {
        return dx == o.dx && dy == o.dy && rotation == o.rotation && scale == o.scale && opacity == o.opacity
            && orbit == o.orbit && tilt == o.tilt;
    }
    bool operator!=(const LayerPose &o) const { return !(*this == o); }
};

// One key of a layer's motion. ANCHORED TO ITS PANEL as the camera's keys are (the user's
// answer 1): `at` is where in the panel - 0 its first frame, 1 its end - so a panel made
// longer stretches the move with it. A layer belongs to one panel, so no uid is needed.
struct LayerKey
{
    double at = 0.0;
    LayerPose pose;
    Ease ease = Ease::EaseInOut; // the move that STARTS at this key
    // HOW FAR IT STANDS IN A 3D SCENE'S SET AT THIS KEY (round 4D2, 2026-12-17; Figma C4-5 section 3, Way A, the user's
    // answer 2: "a key that holds sideways and distance together"). A drawing's key and a folder's hold the Depth there
    // (0.01 .. 2, the Layers panel's 1 % .. 200 %); a 3D layer's holds its model's distance (Model3D::distance's unit).
    // 0: the key holds none, as every key before this round. Read in 3D scenes only: a 2D scene uses the layer's one
    // Depth (or its model's one distance). Once one key of a layer holds a number, all its keys do (keysGivenDepth).
    double depth = 0.0;
    bool operator==(const LayerKey &o) const
    {
        return at == o.at && pose == o.pose && ease == o.ease && depth == o.depth;
    }
    bool operator!=(const LayerKey &o) const { return !(*this == o); }
};

inline bool keysHoldDepth(const QVector<LayerKey> &keys)
{
    for (const LayerKey &k : keys)
        if (k.depth > 0.0)
            return true;
    return false;
}
// Every key that holds no number gets `depth`: where the thing stood before its first key with one was made.
inline void keysGivenDepth(QVector<LayerKey> &keys, double depth)
{
    for (LayerKey &k : keys)
        if (k.depth <= 0.0)
            k.depth = depth;
}

// The pose a part of the way from key `a` to key `b`: turn, size and opacity at `w` (the ease's), the place at `placeW`
// (the same number, but for a walk in a 3D scene's set: below).
inline LayerPose poseBetween(const LayerPose &a, const LayerPose &b, double w, double placeW)
{
    LayerPose p;
    p.dx = a.dx + (b.dx - a.dx) * placeW;
    p.dy = a.dy + (b.dy - a.dy) * placeW;
    p.rotation = a.rotation + (b.rotation - a.rotation) * w;
    p.scale = a.scale == b.scale || a.scale <= 0.0 || b.scale <= 0.0
        ? (w < 1.0 ? a.scale : b.scale)
        : std::exp(std::log(a.scale) + (std::log(b.scale) - std::log(a.scale)) * w);
    p.opacity = a.opacity + (b.opacity - a.opacity) * w;
    // A 3D model's turn (round 4F): in a straight line on w, in the degrees as typed - as `rotation` and the camera's roll
    // (0 to 360 turns once round).
    p.orbit = a.orbit + (b.orbit - a.orbit) * w;
    p.tilt = a.tilt + (b.tilt - a.tilt) * w;
    return p;
}
// Whether any key holds a 3D model's orbit or tilt (round 4F): what the file version and the fingerprints follow.
inline bool keysTurnModel(const QVector<LayerKey> &keys)
{
    for (const LayerKey &k : keys)
        if (k.pose.orbit != 0.0 || k.pose.tilt != 0.0)
            return true;
    return false;
}

// The keys sorted by time, and the two that `at` is between (null: at or past the first or the last key, which is then
// the other one alone).
struct KeysAround
{
    const LayerKey *from = nullptr, *to = nullptr; // both: between them; `from` alone: that key's own pose
    double w = 0.0;                                // the ease's weight from `from` to `to`
};
inline KeysAround keysAround(const QVector<LayerKey> &keys, double at)
{
    KeysAround around;
    if (keys.isEmpty())
        return around;
    QVector<const LayerKey *> sorted;
    sorted.reserve(keys.size());
    for (const LayerKey &k : keys)
        sorted.append(&k);
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const LayerKey *a, const LayerKey *b) { return a->at < b->at; });
    around.from = sorted.first();
    if (at <= sorted.first()->at)
        return around;
    around.from = sorted.last();
    if (at >= sorted.last()->at)
        return around;
    int i = int(sorted.size()) - 2;
    while (i > 0 && sorted.at(i)->at > at)
        --i;
    const double span = sorted.at(i + 1)->at - sorted.at(i)->at;
    if (span <= 0.0) {
        around.from = sorted.at(i + 1);
        return around;
    }
    around.from = sorted.at(i);
    around.to = sorted.at(i + 1);
    around.w = easeCurve(around.from->ease, (at - around.from->at) / span);
    return around;
}

// A layer's pose at `at` from its keys, sorted or not: before the first key that key's,
// after the last the last's; between two, position, turn and opacity in a straight line
// on the ease's w, the size on a ratio scale (as the camera's zoom: 50 % - 100 % - 200 %
// are even steps). No keys: the identity pose with `restOpacity`. Header-only (above).
inline LayerPose poseFromKeys(const QVector<LayerKey> &keys, double at, double restOpacity)
{
    const KeysAround k = keysAround(keys, at);
    if (!k.from) {
        LayerPose rest;
        rest.opacity = restOpacity;
        return rest;
    }
    return k.to ? poseBetween(k.from->pose, k.to->pose, k.w, k.w) : k.from->pose;
}

// THE SAME IN A 3D SCENE'S SET (round 4D2): between two keys that hold how far the thing stands, it WALKS - in a
// straight line on the floor plan, its way in METRES on the ease's w. The key's numbers are not metres: a Depth a is the
// card 5 m / a away, and dx is stage px, which are as many metres as the card is far. So the place goes by
//   placeW = w D1 / (D0 (1 - w) + D1 w)          (D: how far, at the two keys)
// and then so does the Depth (a straight line in 1 / D). Turn, size and opacity go by w, as ever. Two keys equally far:
// placeW = w, exactly poseFromKeys. `restDepth`: what a key without the number stands for. `isDistance`: the numbers
// are distances (a 3D layer's keys), not Depths. `*depth`: the Depth (or the distance) there.
inline LayerPose poseInSet(const QVector<LayerKey> &keys, double at, double restOpacity, double restDepth, bool isDistance,
                           double *depth)
{
    const KeysAround k = keysAround(keys, at);
    if (!k.from) {
        if (depth)
            *depth = restDepth;
        LayerPose rest;
        rest.opacity = restOpacity;
        return rest;
    }
    const double first = k.from->depth > 0.0 ? k.from->depth : restDepth;
    const double last = k.to ? (k.to->depth > 0.0 ? k.to->depth : restDepth) : first;
    if (!k.to || first == last) {
        if (depth)
            *depth = first;
        return k.to ? poseBetween(k.from->pose, k.to->pose, k.w, k.w) : k.from->pose;
    }
    constexpr double kLeast = 1e-6; // (a Depth of 0 %: the horizon, as far as can be)
    const double d0 = isDistance ? qMax(first, kLeast) : 1.0 / qMax(first, kLeast);
    const double d1 = isDistance ? qMax(last, kLeast) : 1.0 / qMax(last, kLeast);
    const double there = d0 + (d1 - d0) * k.w;
    const double placeW = k.w >= 1.0 ? 1.0 : k.w * d1 / there;
    if (depth)
        *depth = k.w >= 1.0 ? last : k.w <= 0.0 ? first : isDistance ? there : 1.0 / there;
    return poseBetween(k.from->pose, k.to->pose, k.w, placeW);
}

// One panel of a scene's layout as an edit will leave it (batch F1): its camera uid
// and its frames at the project's rate (shotcam::keysKeepingFrames).
struct PanelSpan
{
    quint64 uid = 0;
    int frames = 1;
};

// THE QUICK MOVES (Phase 1D): the data; shotcam::quickMove (ShotCamera.h)
// works them out.
enum class QuickMove { PushIn, PullOut, PanLeft, PanRight, TiltUp, TiltDown,
                       RotateLeft, RotateRight,
                       // A 3D SCENE'S OWN (round 4C; Figma C4-1 section 3): there Pan and Tilt turn the camera, as on a
                       // film set, and the slides are Truck and Crane; Orbit goes round a place (Camera3D.h, quickMove3D).
                       TruckLeft, TruckRight, CraneUp, CraneDown, OrbitLeft, OrbitRight };
struct QuickAmounts
{
    double zoom = 1.25; // Push In multiplies, Pull Out divides
    double move = 0.25; // of the frame's width (Pan; 3D: Truck) or height (Tilt; 3D: Crane)
    double turn = 10.0; // degrees (Rotate; 3D: Pan and Tilt too)
    double orbit = 90.0; // degrees, 5 to 180 (3D: Orbit)
};
// A layer whose art reaches an edge of the stage, off the picture plane:
// what Stay inside with depth holds the frame in by (Phase 2C;
// shotcam::depthEdges works them out).
struct DepthEdge
{
    double parallax = 1.0; // the layer's depth (Panel::effectiveParallax)
    bool left = false, top = false, right = false, bottom = false;
    // How far the layer's art goes past each of those edges, its art kept outside
    // the stage included (batch B2: it holds the frame at its real art's edge), in
    // stage px; 0: to the stage's edge, as before kept art.
    double leftPast = 0.0, topPast = 0.0, rightPast = 0.0, bottomPast = 0.0;
    QString name;
};

struct QuickFrames
{
    CameraState start; // may differ from the given start (see quickMove)
    CameraState end;
    bool moves = false; // false: no move fits (the zoom is at its limit)
    // Phase 2C (the give-way note, Q7): the START as given, placed on the
    // artwork before it gave way (compare with `start`), and the depth
    // layer that made it give way - its name and depth; empty: the stage.
    CameraState placedStart;
    QString stoppedBy;
    double stoppedByDepth = 1.0;
};

// A panel's identity for the camera. Minted per OBJECT: a copied Panel
// (duplicate, paste, clipboard) gets a new one, an assignment keeps the
// target's own, and it is never saved - in the file a key names its panel
// by index. A key holds this number, never a pointer, so a panel that is
// deleted (or destroyed with a truncated undo history) can only make its
// keys INERT, never dangling.
class PanelUid
{
public:
    PanelUid() : m_value(next()) {}
    PanelUid(const PanelUid &) : m_value(next()) {}
    PanelUid &operator=(const PanelUid &) { return *this; }
    quint64 value() const { return m_value; }

private:
    static quint64 next()
    {
        static std::atomic<quint64> counter{0};
        return ++counter;
    }
    quint64 m_value;
};

} // namespace shotcam

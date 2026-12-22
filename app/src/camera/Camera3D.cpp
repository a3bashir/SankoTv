#include "camera/Camera3D.h"

#include "camera/ShotCamera.h"
#include "StoryboardModel.h"

#include <QHash>
#include <QImage>
#include <QMutex>
#include <QMutexLocker>
#include <QPolygonF>
#include <QtMath>

#include <algorithm>
#include <limits>

// WHY PHASE 2'S DEPTH MATHS IS A PINHOLE CAMERA (the derivation the round's checks hold the code to).
// A layer of depth a under the 2D camera (c, z) puts its pixel p at q = c + (a (c0 - c) + (p - c0)) / d with
// d = z (1 - a) + a (ShotCamera.h), and the shot enlarges the stage z times about c: on the picture, p lands
//     s0 z (q - c) = s0 (a (c0 - c) + (p - c0)) / ((1 - a) + a / z)                                   (2D)
// from the picture's centre, s0 being the frame's fit in the target. The card of depth a stands at 5 m / a; its pixel
// p is the set point ((p - c0) m / a, 5 m / a in front), m the metres of one picture-plane pixel. A camera slid by
// X = (c - c0) m and pushed in by T sees it at
//     f ((p - c0) m / a - X) / (5 / a - T) = s0 5 ((p - c0) / a - (c - c0)) / (5 / a - T)                  (3D)
// (f = s0 x 5 / m, the lens in the target's pixels, since 1 px of the picture plane is m metres at 5 m). With
// T = 5 (1 - 1/z) the two are the same for every a: the 2D zoom is the travel. The roll turns both the same way.

namespace shotcam {

namespace {

double radians(double degrees)
{
    return degrees * (M_PI / 180.0);
}

// The frame's scale in the target, as shotTransform fits it (the camera's zoom aside).
double frameFit(const World &world, const QRectF &target, bool cover)
{
    if (world.frame.width() <= 0.0 || world.frame.height() <= 0.0)
        return 0.0;
    const double sx = target.width() / world.frame.width();
    const double sy = target.height() / world.frame.height();
    return cover ? qMax(sx, sy) : qMin(sx, sy);
}

bool straightAhead(const CameraState3D &s)
{
    return s.pan == 0.0 && s.tilt == 0.0 && !s.hasTarget;
}

ModelEyes g_modelEyes;

// THE ART'S BOX of one drawing, in its stage's pixels: what is at least a tenth solid, as the Ctrl+click pick and the
// edge marks see it. Kept by the drawing's identity (it changes with every edit); any thread.
QMutex g_artMutex;
QHash<qint64, QRect> g_artBoxes;

QRect artBoxOf(const LayerPixels &px)
{
    if (!px.hasPixels())
        return QRect();
    const qint64 key = px.placedKey();
    {
        QMutexLocker lock(&g_artMutex);
        const auto it = g_artBoxes.constFind(key);
        if (it != g_artBoxes.constEnd())
            return it.value();
    }
    const QImage image = px.pixels();
    const QImage img = image.format() == QImage::Format_ARGB32_Premultiplied || image.format() == QImage::Format_ARGB32
        ? image
        : image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    int left = img.width(), top = -1, right = -1, bottom = -1;
    for (int y = 0; y < img.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        int first = -1, last = -1;
        for (int x = 0; x < img.width(); ++x)
            if (qAlpha(line[x]) > 25) {
                if (first < 0)
                    first = x;
                last = x;
            }
        if (first < 0)
            continue;
        if (top < 0)
            top = y;
        bottom = y;
        left = qMin(left, first);
        right = qMax(right, last);
    }
    const QRect box = top < 0 ? QRect() : QRect(QPoint(left, top), QPoint(right, bottom));
    QMutexLocker lock(&g_artMutex);
    if (g_artBoxes.size() > 1024)
        g_artBoxes.clear(); // keys of drawings long since edited
    g_artBoxes.insert(key, box);
    return box;
}

// A layer's art: its one drawing's, or a run's first drawing that has any (steady while the drawings change).
QRect artBoxOf(const Layer &layer)
{
    const int n = layer.hasRun() ? int(layer.drawings.size()) : 1;
    for (int i = 0; i < n; ++i)
        if (const QRect box = artBoxOf(layer.pixelsOf(i)); !box.isEmpty())
            return box;
    return QRect();
}

// The same with what the drawing keeps past its stage, the stage's px (round 4D2): what Top View draws of a card, so that
// one dragged over the stage's edge is as wide on the plan as it is, and never gone from it.
QRect artBoxWithKept(const Panel &panel, const Layer &layer)
{
    static QHash<qint64, QRect> kept; // by the tiles and where the stage lies on them (under g_artMutex)
    const int n = layer.hasRun() ? int(layer.drawings.size()) : 1;
    for (int i = 0; i < n; ++i) {
        const LayerPixels &px = layer.pixelsOf(i);
        QRect box = artBoxOf(px);
        if (px.tiles && px.hasPixels()) {
            const QRect stage(-panel.frameAt(), px.pixelSize());
            const qint64 key = px.tiles->key ^ qint64(qHash(stage.topLeft(), qHash(stage.size())));
            QRect hidden;
            bool known = false;
            {
                QMutexLocker lock(&g_artMutex);
                const auto it = kept.constFind(key);
                known = it != kept.constEnd();
                if (known)
                    hidden = it.value();
            }
            if (!known) {
                hidden = layertiles::hiddenBounds(*px.tiles, stage);
                QMutexLocker lock(&g_artMutex);
                if (kept.size() > 1024)
                    kept.clear();
                kept.insert(key, hidden);
            }
            if (!hidden.isEmpty())
                box = box.isEmpty() ? hidden.translated(panel.frameAt()) : box.united(hidden.translated(panel.frameAt()));
        }
        if (!box.isEmpty())
            return box;
    }
    return QRect();
}

// A 3D layer with its model where its keys stand it at `at` of the panel (round 4D2, Panel::modelInSet; round 4F: its
// moving folder too); the layer itself when nothing moves it. `there` holds the copy.
const Layer &standing(const Panel &panel, const Layer &layer, double at, Layer *there)
{
    if (!panel.modelMovesInSet(layer)) // (until round 4F: !layer.is3D() || !layer.moves())
        return layer;
    *there = layer;
    there->model = panel.modelInSet(layer, at);
    return *there;
}

// Where a 3D layer's model stands at `at` of its panel, when its distance is known (its own, or the one it is fitted
// with).
bool standsAt(const Panel &panel, const Layer &asked, double at, const World &world, ModelPlacement *out)
{
    if (!asked.is3D() || !g_modelEyes.distance)
        return false;
    Layer there;
    const Layer &layer = standing(panel, asked, at, &there);
    const double distance = g_modelEyes.distance(layer, world.frame.toSize());
    if (!(distance > 0.0))
        return false;
    *out = modelPlacement(layer, distance, Vec3(), world); // (round 4F: with its size and farness in the set)
    return true;
}

// The panel a scene's frame is in, and the place in it (0 its first frame, 1 its end).
void placeInScene(const Scene &scene, double sceneFrame, int fps, int *panel, double *at)
{
    double start = 0.0;
    *panel = -1;
    *at = 0.0;
    for (int i = 0; i < scene.panels.size(); ++i) {
        const double n = panelFrames(*scene.panels.at(i), fps);
        if (sceneFrame < start + n || i == scene.panels.size() - 1) {
            *panel = i;
            *at = n > 0.0 ? qBound(0.0, (sceneFrame - start) / n, 1.0) : 0.0;
            return;
        }
        start += n;
    }
}

double onRatio(double a, double b, double w)
{
    return a == b ? a : std::exp(std::log(a) + (std::log(b) - std::log(a)) * w);
}

// `turn` the same way round as `like`: the whole turn added or taken away that brings it nearest.
double sameWayRound(double turn, double like)
{
    double best = turn;
    for (const double t : {turn - 360.0, turn + 360.0})
        if (std::abs(t - like) < std::abs(best - like) - 1e-6)
            best = t;
    return best;
}

// AN ORBIT'S PLACE (CameraKey::orbit): round `centre`, from `a` to `b`. The bearing is the pan that would aim at the
// centre, so Orbit Left is +. False when a key stands straight above or below the centre: no way round.
bool orbitPlace(const Vec3 &a, const Vec3 &b, const Vec3 &centre, double orbit, double w, Vec3 *place, double *turned)
{
    const Vec3 oa = a - centre, ob = b - centre;
    const double ra = std::hypot(oa.x, oa.z), rb = std::hypot(ob.x, ob.z);
    if (ra < 1e-6 || rb < 1e-6)
        return false;
    const double from = std::atan2(-oa.x, oa.z);
    const double turn =
        sameWayRound(std::remainder(qRadiansToDegrees(std::atan2(-ob.x, ob.z) - from), 360.0), orbit);
    const double bearing = from + radians(turn * w), r = onRatio(ra, rb, w);
    *place = centre + Vec3(-r * std::sin(bearing), oa.y + (ob.y - oa.y) * w, r * std::cos(bearing));
    *turned = turn;
    return true;
}

// A PUSH ALONG THE LINE OF SIGHT (round 4C; Camera3D.h, evaluate3D): both keys on one line through the target they
// share - where it stood when they were written, so the way never jumps when the target moves - or on the line a turned
// camera looks along. False: another move.
bool pushPlace(const CameraState3D &a, const CameraState3D &b, const World &world, double w, Vec3 *place)
{
    const Vec3 way = b.place - a.place;
    const double length = way.length();
    if (length < 1e-9)
        return false;
    if (sameTarget(a, b)) {
        const Vec3 da = a.target - a.place, db = b.target - b.place;
        const double la = da.length(), lb = db.length();
        if ((a.target - b.target).length() > 1e-6 || la < 1e-9 || lb < 1e-9 || da.dot(db) <= 0.0
            || da.cross(db).length() > 1e-6 * la * lb)
            return false;
        *place = a.target - da * (onRatio(la, lb, w) / la);
        return true;
    }
    if (a.hasTarget || b.hasTarget || straightAhead(a) || a.pan != b.pan || a.tilt != b.tilt)
        return false;
    const Vec3 ahead = aimTurn(a).map(Vec3(0.0, 0.0, -1.0));
    if (way.cross(ahead).length() > 1e-6 * length)
        return false;
    const double da = planeDistance(a, world), db = planeDistance(b, world), along = way.dot(ahead);
    const bool seesPlane = da > 1e-6 && db > 1e-6 && std::abs((da - db) - along) < 1e-6 * qMax(1.0, length);
    *place = a.place + ahead * (seesPlane ? da - onRatio(da, db, w) : along * w);
    return true;
}

// THE LIVE KEYS, by the 2D evaluation's own order (ShotCamera.cpp, evaluate): by frame, at one frame the anchored first.
struct LiveKey
{
    double frame;
    const CameraKey3D *key;
};

QVector<LiveKey> liveKeys(const Scene &scene, const SceneCamera3D &camera, int fps, int filmStart)
{
    QVector<LiveKey> live;
    live.reserve(camera.keys.size());
    for (const CameraKey3D &k : camera.keys) {
        const double f = keyFrame(scene, k.timing, fps, filmStart);
        if (f >= 0.0)
            live.append({f, &k});
    }
    std::stable_sort(live.begin(), live.end(), [](const LiveKey &a, const LiveKey &b) {
        if (a.frame != b.frame)
            return a.frame < b.frame;
        return !a.key->timing.pinned && b.key->timing.pinned;
    });
    return live;
}

// --- The path (round 4D; Camera3D.h, evaluate3D) ------------------------------------------------------------------

// HOW FAR ALONG the way from `a` to `b` a move is at w, 0 to 1, on the move's own line or curve: the 2D camera's timing -
// the distance to the target (a push) or to the picture plane on a ratio scale, else even.
double travelled(const CameraState3D &a, const CameraState3D &b, const World &world, double w)
{
    const Vec3 way = b.place - a.place;
    const double length2 = way.dot(way);
    if (length2 < 1e-18)
        return w;
    Vec3 at;
    if (pushPlace(a, b, world, w, &at))
        return (at - a.place).dot(way) / length2;
    const double planeA = world.plane + a.place.z, planeB = world.plane + b.place.z;
    if (std::abs(planeB - planeA) > 1e-9 && planeA > 0.0 && planeB > 0.0)
        return (onRatio(planeA, planeB, w) - planeA) / (planeB - planeA);
    return w;
}

// A MOVE THAT DOES NOT BEND, at w: round `centre` (an orbit), as every move went before round 4D, or the straight line.
struct PlaceOnMove
{
    Vec3 at;
    double turned = 0.0;  // an orbit: the whole turn, degrees
    bool circles = false; // it went round
};

PlaceOnMove placeOnMove(const CameraKey3D &from, const CameraKey3D &to, const Vec3 &centre, const World &world, double w)
{
    PlaceOnMove m;
    const CameraState3D &a = from.state, &b = to.state;
    if (from.timing.orbit != 0.0 && orbitPlace(a.place, b.place, centre, from.timing.orbit, w, &m.at, &m.turned)) {
        m.circles = true;
        return m;
    }
    if (from.timing.path != MovePath::AsIn2D) {
        m.at = a.place + (b.place - a.place) * travelled(a, b, world, w);
        return m;
    }
    if (pushPlace(a, b, world, w, &m.at))
        return m;
    // THE SLIDE in a straight line; THE TRAVEL TOWARDS THE PICTURE PLANE on a ratio scale (F1): the distance to the
    // plane is what the 2D zoom divides, so its log in a straight line is the 2D zoom's log curve.
    m.at.x = a.place.x + (b.place.x - a.place.x) * w;
    m.at.y = a.place.y + (b.place.y - a.place.y) * w;
    const double planeA = world.plane + a.place.z, planeB = world.plane + b.place.z;
    if (a.place.z == b.place.z)
        m.at.z = a.place.z;
    else if (planeA > 0.0 && planeB > 0.0)
        m.at.z = std::exp(std::log(planeA) + (std::log(planeB) - std::log(planeA)) * w) - world.plane;
    else
        m.at.z = a.place.z + (b.place.z - a.place.z) * w;
    return m;
}

bool bends(const CameraKey3D &from)
{
    return from.timing.orbit == 0.0 && from.timing.path == MovePath::Curved;
}

double across(const Vec3 &v) // its length on the floor
{
    return std::hypot(v.x, v.z);
}

// HOW A CURVED MOVE LEAVES OR REACHES ONE OF ITS KEYS: move `i` (from live key i to i + 1), at its end or its start. The
// tangent there as the curve's own (per whole move). Across the floor: halfway between the ways of the two moves that meet
// there, as long as this move - so each side goes on smoothly and neither turns back; a move beside it that does not bend
// gives its own way. The height: the two slopes' harmonic mean, and level where one goes up and the other down, so the
// camera is never higher or lower than its keys. False: no move beside it there (an end of the path, a Hold, a camera
// that stands still); `*plan` false: none across the floor.
bool wayThrough(const QVector<LiveKey> &live, int i, bool atEnd, const World &world, Vec3 *tangent, bool *plan)
{
    const int n = atEnd ? i + 1 : i - 1;
    *plan = false;
    if (n < 0 || n + 1 >= live.size() || live.at(n + 1).frame <= live.at(n).frame)
        return false;
    const CameraKey3D &from = *live.at(n).key, &to = *live.at(n + 1).key;
    if (from.timing.ease == Ease::Hold)
        return false;
    const Vec3 beside = to.state.place - from.state.place, own = live.at(i + 1).key->state.place - live.at(i).key->state.place;
    if (beside.length() < 1e-9)
        return false;
    Vec3 way = beside;
    if (!bends(from)) { // where it is heading at this key
        const Vec3 centre = sameTarget(from.state, to.state) ? from.state.target : from.timing.pivot;
        constexpr double e = 1e-4;
        way = atEnd ? placeOnMove(from, to, centre, world, e).at - from.state.place
                    : to.state.place - placeOnMove(from, to, centre, world, 1.0 - e).at;
        if (way.length() < 1e-12)
            return false;
    }
    const double ownAcross = across(own), wayAcross = across(way);
    double ownLength = own.length(), wayLength = way.length(), keeps = 1.0; // for the height: along the floor when both go across it
    *tangent = Vec3();
    if (ownAcross > 1e-9 && wayAcross > 1e-9) {
        *plan = true;
        ownLength = ownAcross;
        wayLength = wayAcross;
        const double ux = own.x / ownAcross, uz = own.z / ownAcross, vx = way.x / wayAcross, vz = way.z / wayAcross;
        if (bends(from)) {
            tangent->x = (ux + vx) * 0.5 * ownAcross;
            tangent->z = (uz + vz) * 0.5 * ownAcross;
        } else {
            keeps = qMax(0.0, ux * vx + uz * vz); // the more it would turn back, the slower through the key
            tangent->x = vx * keeps * ownAcross;
            tangent->z = vz * keeps * ownAcross;
        }
    }
    if (own.y * way.y > 0.0) {
        const double mine = std::abs(own.y) / ownLength, theirs = std::abs(way.y) / wayLength;
        const double up = bends(from) ? 2.0 * mine * theirs / (mine + theirs) : qMin(3.0 * mine, theirs * keeps);
        tangent->y = std::copysign(up * ownLength, own.y);
    }
    return true;
}

// A CURVED MOVE at w: a cubic between its two keys, by its tangents there; at an end of the path the curve runs out
// with no bend (the natural end). With no move beside it, the straight line.
Vec3 placeOnCurve(const QVector<LiveKey> &live, int i, const World &world, double w)
{
    const CameraState3D &a = live.at(i).key->state, &b = live.at(i + 1).key->state;
    const Vec3 way = b.place - a.place;
    const double s = travelled(a, b, world, w);
    Vec3 t0, t1;
    bool plan0 = false, plan1 = false;
    const bool has0 = wayThrough(live, i, false, world, &t0, &plan0), has1 = wayThrough(live, i, true, world, &t1, &plan1);
    auto end = [](double whole, double other) { return (3.0 * whole - other) * 0.5; };
    if (!plan0 && !plan1) {
        t0.x = t1.x = way.x;
        t0.z = t1.z = way.z;
    } else if (!plan0) {
        t0.x = end(way.x, t1.x);
        t0.z = end(way.z, t1.z);
    } else if (!plan1) {
        t1.x = end(way.x, t0.x);
        t1.z = end(way.z, t0.z);
    }
    if (!has0 && !has1)
        t0.y = t1.y = way.y;
    else if (!has0)
        t0.y = end(way.y, t1.y);
    else if (!has1)
        t1.y = end(way.y, t0.y);
    const double s2 = s * s, s3 = s2 * s;
    return a.place + t0 * (s3 - 2.0 * s2 + s) + way * (3.0 * s2 - 2.0 * s3) + t1 * (s3 - s2);
}

} // namespace

void setModelEyes(const ModelEyes &eyes)
{
    g_modelEyes = eyes;
}

// --- Turn --------------------------------------------------------------------------------------------------------

Turn Turn::about(const Vec3 &axis, double degrees)
{
    const double len = axis.length();
    if (len <= 0.0 || degrees == 0.0)
        return Turn();
    const double h = radians(degrees) * 0.5;
    const double s = std::sin(h) / len;
    return Turn{std::cos(h), axis.x * s, axis.y * s, axis.z * s};
}

Turn Turn::operator*(const Turn &o) const
{
    return Turn{w * o.w - x * o.x - y * o.y - z * o.z, w * o.x + x * o.w + y * o.z - z * o.y,
                w * o.y - x * o.z + y * o.w + z * o.x, w * o.z + x * o.y - y * o.x + z * o.w};
}

Vec3 Turn::map(const Vec3 &v) const
{
    // The rotation matrix of the unit quaternion, row by row: a term with a zero part of the turn stays exactly zero,
    // so a turn about Z alone leaves z exactly as it was (the straight-ahead camera's affine card).
    const double xx = x * x, yy = y * y, zz = z * z, xy = x * y, xz = x * z, yz = y * z, wx = w * x, wy = w * y,
                 wz = w * z;
    return Vec3((1.0 - 2.0 * (yy + zz)) * v.x + 2.0 * (xy - wz) * v.y + 2.0 * (xz + wy) * v.z,
                2.0 * (xy + wz) * v.x + (1.0 - 2.0 * (xx + zz)) * v.y + 2.0 * (yz - wx) * v.z,
                2.0 * (xz - wy) * v.x + 2.0 * (yz + wx) * v.y + (1.0 - 2.0 * (xx + yy)) * v.z);
}

Turn Turn::slerp(const Turn &to, double t) const
{
    double dot = w * to.w + x * to.x + y * to.y + z * to.z;
    Turn b = to;
    if (dot < 0.0) { // the other sign is the same turn the short way round
        dot = -dot;
        b = Turn{-to.w, -to.x, -to.y, -to.z};
    }
    if (dot > 1.0 - 1e-12) {
        if (t <= 0.0)
            return *this;
        if (t >= 1.0)
            return to;
        Turn r{w + (b.w - w) * t, x + (b.x - x) * t, y + (b.y - y) * t, z + (b.z - z) * t};
        const double n = std::sqrt(r.w * r.w + r.x * r.x + r.y * r.y + r.z * r.z);
        return Turn{r.w / n, r.x / n, r.y / n, r.z / n};
    }
    const double theta = std::acos(qBound(-1.0, dot, 1.0));
    const double s = std::sin(theta);
    const double ka = std::sin((1.0 - t) * theta) / s, kb = std::sin(t * theta) / s;
    return Turn{w * ka + b.w * kb, x * ka + b.x * kb, y * ka + b.y * kb, z * ka + b.z * kb};
}

// --- The world and the 2D camera ---------------------------------------------------------------------------------

World worldFor(const QSize &cameraCanvas, const QSize &frame, double lens)
{
    World w;
    w.lens = qBound(kLens3DLeast, lens, kLens3DMost);
    w.frame = QSizeF(frame);
    w.centre = QPointF(cameraCanvas.width() / 2.0, cameraCanvas.height() / 2.0);
    return w;
}

CameraState3D from2D(const CameraState &state, const World &world)
{
    const double m = world.metresPerPixel();
    CameraState3D s;
    s.place = Vec3((state.cx - world.centre.x()) * m, -(state.cy - world.centre.y()) * m,
                   world.plane * (1.0 / state.zoom - 1.0));
    s.roll = state.rotation;
    s.lens = world.lens;
    return s;
}

bool to2D(const CameraState3D &state, const World &world, CameraState *out, double *lensTimes)
{
    if (!straightAhead(state))
        return false;
    const double toPlane = world.plane + state.place.z; // the camera's distance from the picture plane
    const double m = world.metresPerPixel();
    if (!(toPlane > 0.0) || !(m > 0.0))
        return false;
    if (out) {
        out->cx = world.centre.x() + state.place.x / m;
        out->cy = world.centre.y() - state.place.y / m;
        out->zoom = world.plane / toPlane;
        out->rotation = state.roll;
    }
    if (lensTimes)
        *lensTimes = state.lens == world.lens ? 1.0 : state.lens / world.lens;
    return true;
}

SceneCamera3D switchedTo3D(const Scene &scene, const World &world)
{
    SceneCamera3D camera;
    camera.on = true;
    camera.world = world;
    for (const CameraKey &key : scene.camera.keys) {
        CameraKey3D k;
        k.timing = key; // the anchor (or the pinned time) and the ease, as they are
        k.state = from2D(key.state, world);
        camera.keys.append(k);
    }
    return camera;
}

// --- The evaluation ----------------------------------------------------------------------------------------------

void aimAt(const Vec3 &from, const Vec3 &at, double *pan, double *tilt)
{
    const Vec3 d = at - from;
    const double level = std::sqrt(d.x * d.x + d.z * d.z);
    if (level <= 0.0 && d.y == 0.0)
        return; // the same point: the camera keeps its own aim
    // Pan 0 looks along -Z; + turns right (towards +X).
    if (level > 0.0)
        *pan = qRadiansToDegrees(std::atan2(d.x, -d.z));
    *tilt = qRadiansToDegrees(std::atan2(d.y, level));
}

Turn aimTurn(const CameraState3D &state)
{
    double pan = state.pan, tilt = state.tilt;
    if (state.hasTarget)
        aimAt(state.place, state.target, &pan, &tilt);
    // Pan about the set's up (+ to the right: a turn about +Y by its opposite), then the tilt about the camera's own
    // right (+ up).
    return Turn::about(Vec3(0.0, 1.0, 0.0), -pan) * Turn::about(Vec3(1.0, 0.0, 0.0), tilt);
}

Turn cameraTurn(const CameraState3D &state)
{
    // The roll last, about the line of sight: clockwise as the 2D rotation, seen from behind the camera (a turn
    // about +Z, which points back at the viewer, by its opposite) - the picture turns the other way, as in 2D.
    return aimTurn(state) * Turn::about(Vec3(0.0, 0.0, 1.0), -state.roll);
}

CameraState3D evaluate3D(const Scene &scene, const SceneCamera3D &camera, double sceneFrame, int fps, int filmStart)
{
    const QVector<LiveKey> live = liveKeys(scene, camera, fps, filmStart); // the 2D evaluation's own order and ends
    if (live.isEmpty()) {
        CameraState3D base;
        base.lens = camera.world.lens;
        return base;
    }
    // WHERE THE TARGETS ARE NOW (round 4C): each key's target looked up in the panel this frame is in, at this place in
    // it - a target on a layer goes where the layer goes. A key without one is as it is.
    int panelNow = -1;
    double atNow = 0.0;
    placeInScene(scene, sceneFrame, fps, &panelNow, &atNow);
    auto now = [&](const CameraState3D &key) {
        CameraState3D s = key;
        if (s.hasTarget)
            s.target = targetPlace(scene, key, panelNow, atNow, camera.world).at;
        return s;
    };
    if (sceneFrame <= live.first().frame) {
        int j = 0;
        while (j + 1 < live.size() && live.at(j + 1).frame == live.first().frame)
            ++j;
        return withAim(now(live.at(j).key->state));
    }
    if (sceneFrame >= live.last().frame)
        return withAim(now(live.last().key->state));
    int i = live.size() - 2;
    while (i > 0 && live.at(i).frame > sceneFrame)
        --i;
    const LiveKey &a = live.at(i);
    const LiveKey &b = live.at(i + 1);
    const double span = b.frame - a.frame;
    if (span <= 0.0)
        return withAim(now(b.key->state));
    const double w = ease(a.key->timing.ease, (sceneFrame - a.frame) / span);
    const CameraState3D sa = now(a.key->state);
    const CameraState3D sb = now(b.key->state);
    const bool together = sameTarget(sa, sb);
    if ((sa.hasTarget || sb.hasTarget || a.key->timing.orbit != 0.0 || a.key->timing.path != MovePath::AsIn2D)
        && (w <= 0.0 || w >= 1.0))
        return withAim(w <= 0.0 ? sa : sb); // exactly the key (a 4A move keeps its own rounding)
    CameraState3D s;
    // THE PLACE: on the smooth curve (round 4D), else round, as in 2D or along the straight line.
    const PlaceOnMove on = bends(*a.key)
        ? PlaceOnMove{placeOnCurve(live, i, camera.world, w)}
        : placeOnMove(*a.key, *b.key, together ? sa.target : a.key->timing.pivot, camera.world, w);
    s.place = on.at;
    const bool circles = on.circles;
    const double turned = on.turned;
    // THE ROLL as typed (F2).
    s.roll = sa.roll + (sb.roll - sa.roll) * w;
    // THE LENS on a ratio scale.
    s.lens = sa.lens == sb.lens ? sa.lens : std::exp(std::log(sa.lens) + (std::log(sb.lens) - std::log(sa.lens)) * w);
    // THE AIM: both keys aimed straight ahead stay so (exactly: the 2D camera's case); the target both keys share is
    // held, one on each is followed from the one to the other; an orbit round a pivot turns with it; anything else turns
    // the shortest way.
    if (sa.hasTarget && sb.hasTarget) {
        s.hasTarget = true;
        if (together) {
            s.target = sa.target;
            s.targetKind = sa.targetKind;
            s.targetLayer = sa.targetLayer;
            s.targetAt = sa.targetAt;
        } else {
            s.target = sa.target + (sb.target - sa.target) * w;
            s.targetKind = TargetKind::Between;
        }
        s.pan = w < 0.5 ? sa.pan : sb.pan; // (only for a camera straight above or below its target)
        s = withAim(s);
    } else if (circles && !sa.hasTarget && !sb.hasTarget) {
        s.pan = normalisedAngle(sa.pan + sameWayRound(std::remainder(sb.pan - sa.pan, 360.0), turned) * w);
        s.tilt = sa.tilt + (sb.tilt - sa.tilt) * w;
    } else if (!(straightAhead(sa) && straightAhead(sb))) {
        const Turn aim = aimTurn(sa).slerp(aimTurn(sb), w);
        // Back to pan and tilt: the line of sight (-Z turned) gives both; past straight up or down the pan is the
        // way the camera turned through it.
        const Vec3 sight = aim.map(Vec3(0.0, 0.0, -1.0));
        const double level = std::sqrt(sight.x * sight.x + sight.z * sight.z);
        s.tilt = qRadiansToDegrees(std::atan2(sight.y, level));
        if (level > 1e-12) {
            s.pan = qRadiansToDegrees(std::atan2(sight.x, -sight.z));
        } else {
            // Straight up or down: the camera's right says which way it faces (pan p turns it to (cos p, 0, sin p)).
            const Vec3 right = aim.map(Vec3(1.0, 0.0, 0.0));
            s.pan = qRadiansToDegrees(std::atan2(right.z, right.x));
        }
    }
    return s;
}

bool aimsStraight(const CameraState3D &state)
{
    return straightAhead(state);
}

// --- Look At (round 4C) -------------------------------------------------------------------------------------------

bool sameTarget(const CameraState3D &a, const CameraState3D &b)
{
    if (!a.hasTarget || !b.hasTarget || a.targetKind != b.targetKind)
        return false;
    switch (a.targetKind) {
    case TargetKind::Layer:
        return a.targetLayer == b.targetLayer;
    case TargetKind::LayerPoint:
        return a.targetLayer == b.targetLayer && a.targetAt == b.targetAt;
    case TargetKind::Point:
    case TargetKind::Between:
        break;
    }
    return a.target == b.target;
}

bool layerPlace(const Panel &panel, const Layer &layer, double at, const World &world, bool centre, const Vec3 &on,
                Vec3 *place)
{
    if (layer.type == QLatin1String("group") || layer.type == QLatin1String("background"))
        return false;
    ModelPlacement stands;
    if (standsAt(panel, layer, at, world, &stands)) {
        *place = centre ? stands.centre : stands.centre + stands.turn.map(on) * stands.scale;
        return true;
    }
    // A drawing on its card (or a 3D layer whose model is not to be had: its picture's card, as the shot draws it).
    const double a = panel.depthInSet(layer, at);
    if (!(a > 0.0))
        return false; // the horizon
    const QPointF c0 = panel.stage().frameCentre();
    QPointF p = c0 + QPointF(on.x, on.y);
    if (centre) {
        const QRect art = artBoxOf(layer);
        if (art.isEmpty())
            return false;
        p = QRectF(art).center();
    }
    CardPlane plane; // a card that does not stand (round 4E): on its own plane, as the base camera sees it
    if (cardPlaneOf(panel, layer, a, CameraState3D(), world, &plane, at)) {
        *place = plane.point(panel.motionAt(layer, at, true).map(p));
        return true;
    }
    *place = cardPoint(a, panel.motionAt(layer, at, true).map(p), world, c0);
    return true;
}

bool modelBox(const Panel &panel, const Layer &layer, double at, const World &world, Vec3 corners[8])
{
    ModelPlacement stands;
    Vec3 half;
    if (!g_modelEyes.half || !standsAt(panel, layer, at, world, &stands) || !g_modelEyes.half(layer, &half))
        return false;
    for (int i = 0; i < 8; ++i)
        corners[i] = stands.centre
            + stands.turn.map(Vec3(i & 1 ? half.x : -half.x, i & 2 ? half.y : -half.y, i & 4 ? half.z : -half.z))
                * stands.scale;
    return true;
}

bool cardEnds(const Panel &panel, const Layer &layer, double at, const World &world, Vec3 *left, Vec3 *right)
{
    if (layer.is3D() || layer.type == QLatin1String("group") || layer.type == QLatin1String("background"))
        return false;
    const double a = panel.depthInSet(layer, at);
    const QRectF art = artBoxWithKept(panel, layer);
    if (!(a > 0.0) || art.isEmpty())
        return false;
    const QRectF posed = panel.motionAt(layer, at, true).mapRect(art);
    const QPointF c0 = panel.stage().frameCentre();
    CardPlane plane; // a card that does not stand (round 4E): its ends on its own plane (a flat card's across the floor)
    if (cardPlaneOf(panel, layer, a, CameraState3D(), world, &plane, at)) {
        *left = plane.point(QPointF(posed.left(), posed.center().y()));
        *right = plane.point(QPointF(posed.right(), posed.center().y()));
        return true;
    }
    *left = cardPoint(a, QPointF(posed.left(), posed.center().y()), world, c0);
    *right = cardPoint(a, QPointF(posed.right(), posed.center().y()), world, c0);
    return true;
}

// The cards' surfaces (round 4E): the faces of the drawn 3D models, as they stand at `at`, along one ray - the nearest.
namespace {
bool nearestFace(const Panel &panel, double at, const World &world, const Vec3 &from, const Vec3 &way, Vec3 *point,
                 Vec3 *out, int *layer)
{
    if (!g_modelEyes.face)
        return false;
    double nearest = -1.0;
    for (int i = 0; i < panel.layers.size(); ++i) {
        const Layer &model = panel.layers.at(i);
        ModelPlacement stands;
        if (!model.is3D() || !panel.layerDrawn(model) || !standsAt(panel, model, at, world, &stands))
            continue;
        Layer there;
        Vec3 p, n;
        if (!g_modelEyes.face(standing(panel, model, at, &there), world, from, way, &p, &n))
            continue;
        const double along = (p - from).dot(way);
        if (nearest >= 0.0 && along >= nearest)
            continue;
        nearest = along;
        *point = p;
        *out = n;
        *layer = i;
    }
    return nearest >= 0.0;
}
} // namespace

bool surfaceAt(const Panel &panel, double at, const CameraState3D &state, const World &world, const QPointF &fromCentre,
               Vec3 *point, Vec3 *out, int *layer)
{
    const double f = world.frame.width() * state.lens / kFrameWidth3DMm;
    if (!(f > 0.0))
        return false;
    const Vec3 way = cameraTurn(state).map(Vec3(fromCentre.x() / f, -fromCentre.y() / f, -1.0));
    return nearestFace(panel, at, world, state.place, way, point, out, layer);
}

bool floorAt(const Panel &panel, double at, const World &world, const Vec3 &above, double lowest, double *floor,
             int *layer)
{
    Vec3 point, out;
    if (!nearestFace(panel, at, world, above, Vec3(0.0, -1.0, 0.0), &point, &out, layer) || point.y < lowest)
        return false;
    *floor = point.y;
    return true;
}

double depthAtMetres(double away, const World &world)
{
    const double a = away > 0.0 ? world.plane / away : kMaxParallax;
    return qBound(1, qRound(qMin(a, kMaxParallax) * 100.0), qRound(kMaxParallax * 100.0)) / 100.0;
}

double metresAtDepth(double a, const World &world)
{
    return a > 0.0 ? world.plane / a : std::numeric_limits<double>::infinity();
}

double cardSlide(double x, double a, double toX, double toA, const World &world)
{
    const double m = world.metresPerPixel(); // (cardPoint: x = px * m / a)
    return m > 0.0 ? (toX * toA - x * a) / m : 0.0;
}

bool modelMovedTo(const Panel &panel, const Layer &layer, double at, const Vec3 &to, const World &world, double *x,
                  double *y, double *distance)
{
    if (!layer.is3D() || !g_modelEyes.distance)
        return false;
    Layer there;
    const Layer &now = standing(panel, layer, at, &there);
    const Layer::Model3D &m = now.model;
    const double s = m.scale > 0.0 ? m.scale : 1.0;
    const double lens = m.lens > 0.0 ? world.lens / m.lens : 1.0;
    const double farness = m.setFar > 0.0 ? m.setFar : 1.0; // (round 4F: as far again as a walking folder takes it)
    const double f = world.frame.width() * world.lens / kFrameWidth3DMm;
    const double was = g_modelEyes.distance(now, world.frame.toSize()) / s * lens * farness; // metres in front of the
    const double away = -to.z;                                                               // base camera, as
    if (!(was > 0.0) || !(away > 0.0) || !(f > 0.0) || !(lens > 0.0))                       // modelPlacement's
        return false;
    *distance = away * s / lens / farness;
    *x = to.x * f / away;
    *y = m.y * was / away; // (its height in metres, -y / f * was, stays)
    // ROUND 4F: that is where it must STAND. When its keys turn or size it about their pivot, or a moving folder carries
    // it, its own numbers are not those: the folder's motion is undone, and then - its keys moving it - the key's move is
    // changed by as much as its centre must go (StoryboardPage::applySetMove takes x - model.x as the key's move), or -
    // they do not - its own place is the centre's. Neither: exactly as in round 4D2.
    const Layer *folder = panel.movingFolderOf(layer);
    const shotcam::LayerPose own = layer.moves() ? panel.layerPoseAt(layer, at, true) : shotcam::LayerPose();
    if (!folder && own.rotation == 0.0 && own.scale == 1.0)
        return true;
    const QPointF c0 = panel.stage().frameCentre();
    QPointF wanted = c0 + QPointF(*x, *y);
    if (folder) {
        bool undone = false;
        const QTransform back = panel.motionOf(*folder, panel.layerPoseAt(*folder, at, true)).inverted(&undone);
        if (!undone)
            return false;
        wanted = back.map(wanted);
    }
    if (layer.moves()) {
        const QPointF stood = panel.motionOf(layer, own).map(c0 + QPointF(layer.model.x, layer.model.y));
        *x = layer.model.x + own.dx + (wanted.x() - stood.x());
        *y = layer.model.y + own.dy + (wanted.y() - stood.y());
    } else {
        *x = wanted.x() - c0.x();
        *y = wanted.y() - c0.y();
    }
    return true;
}

QRgb mainColour(const Layer &layer)
{
    static QHash<qint64, QRgb> kept; // by the drawing's identity, as the art's boxes (under their lock)
    const int n = layer.hasRun() ? int(layer.drawings.size()) : 1;
    for (int i = 0; i < n; ++i) {
        const LayerPixels &px = layer.pixelsOf(i);
        const QRect box = artBoxOf(px);
        if (box.isEmpty())
            continue;
        const qint64 key = px.placedKey();
        {
            QMutexLocker lock(&g_artMutex);
            const auto it = kept.constFind(key);
            if (it != kept.constEnd())
                return it.value();
        }
        // Looked at in at most 200 x 200 places of the art, its colours in boxes of 32 levels: the fullest one's mean.
        struct Box
        {
            double r = 0.0, g = 0.0, b = 0.0, weight = 0.0;
        };
        QVector<Box> boxes(512);
        const QImage image = px.pixels();
        const int stepX = qMax(1, box.width() / 200), stepY = qMax(1, box.height() / 200);
        for (int y = box.top(); y <= box.bottom(); y += stepY)
            for (int x = box.left(); x <= box.right(); x += stepX) {
                const QRgb c = image.pixel(x, y); // (not premultiplied)
                const double a = qAlpha(c) / 255.0;
                if (a < 0.1)
                    continue;
                Box &in = boxes[(qRed(c) >> 5) * 64 + (qGreen(c) >> 5) * 8 + (qBlue(c) >> 5)];
                in.r += qRed(c) * a;
                in.g += qGreen(c) * a;
                in.b += qBlue(c) * a;
                in.weight += a;
            }
        const Box *most = &boxes.constFirst();
        for (const Box &in : std::as_const(boxes))
            if (in.weight > most->weight)
                most = &in;
        if (!(most->weight > 0.0)) // (art thinner than the steps between the places)
            return qRgb(0, 0, 0);
        const QRgb colour = qRgb(qRound(most->r / most->weight), qRound(most->g / most->weight), qRound(most->b / most->weight));
        QMutexLocker lock(&g_artMutex);
        if (kept.size() > 1024)
            kept.clear();
        kept.insert(key, colour);
        return colour;
    }
    return 0;
}

TargetPlace targetPlace(const Scene &scene, const CameraState3D &state, int panelIndex, double at, const World &world)
{
    TargetPlace found;
    found.at = state.target;
    if (!state.hasTarget || state.targetKind == TargetKind::Point || state.targetKind == TargetKind::Between)
        return found;
    for (int i = qMin(panelIndex, int(scene.panels.size()) - 1); i >= 0; --i) {
        const Panel *panel = scene.panels.at(i);
        for (int l = panel ? int(panel->layers.size()) - 1 : -1; l >= 0; --l) {
            const Layer &layer = panel->layers.at(l);
            if (layer.name != state.targetLayer)
                continue;
            Vec3 where;
            if (layerPlace(*panel, layer, i == panelIndex ? at : 1.0, world, state.targetKind == TargetKind::Layer,
                           state.targetAt, &where)) {
                found.at = where;
                found.here = i == panelIndex;
                found.panel = i;
                found.layer = l;
                return found;
            }
            if (i == panelIndex && !layer.is3D() && layer.type != QLatin1String("group")
                && layer.type != QLatin1String("background") && !(panel->depthInSet(layer, at) > 0.0))
                found.atHorizon = true;
        }
    }
    found.here = false;
    return found;
}

CameraState3D withAim(const CameraState3D &state)
{
    CameraState3D s = state;
    if (s.hasTarget)
        aimAt(s.place, s.target, &s.pan, &s.tilt);
    return s;
}

CameraState3D withoutTarget(const CameraState3D &state)
{
    CameraState3D s = withAim(state);
    s.hasTarget = false;
    s.target = Vec3();
    s.targetKind = TargetKind::Point;
    s.targetLayer.clear();
    s.targetAt = Vec3();
    return s;
}

QString targetText(const CameraState3D &state)
{
    if (!state.hasTarget)
        return QString();
    if (state.targetKind == TargetKind::Layer)
        return QStringLiteral("‘%1’").arg(state.targetLayer);
    if (state.targetKind == TargetKind::LayerPoint)
        return QStringLiteral("a point on ‘%1’").arg(state.targetLayer);
    return QStringLiteral("a point");
}

namespace {

// Whether the picture of a box of the set (its corners) covers half of the frame or more: what of it is in the frame,
// by the rectangle round it. A corner behind the camera: the camera is in it or beside it - large.
bool coversHalf(const QVector<Vec3> &corners, const CameraState3D &state, const World &world)
{
    const QRectF frame(QPointF(0, 0), world.frame);
    QPolygonF seen;
    for (const Vec3 &corner : corners) {
        double ahead = 0.0;
        const QPointF p = projectPoint(state, world, corner, frame, false, &ahead);
        if (!(ahead > kCardNearClip))
            return true;
        seen.append(p);
    }
    const QRectF in = seen.boundingRect().intersected(frame);
    return !in.isEmpty() && in.width() * in.height() >= 0.5 * frame.width() * frame.height();
}

} // namespace

SetHit hitAt(const Panel &panel, double at, const CameraState3D &state, const World &world, const QPointF &fromCentre)
{
    SetHit hit;
    const double f = world.frame.width() * state.lens / kFrameWidth3DMm, m = world.metresPerPixel();
    if (!(f > 0.0) || !(m > 0.0))
        return hit;
    const Vec3 from = state.place;
    const Vec3 way = cameraTurn(state).map(Vec3(fromCentre.x() / f, -fromCentre.y() / f, -1.0)); // 1 along it: 1 m ahead
    const QPointF c0 = panel.stage().frameCentre();
    // THE MODELS FIRST: they hide each other by how near they are (F7), so only the nearest one is seen here.
    int nearestModel = -1;
    double modelAlong = 0.0;
    Vec3 modelOn, modelHalf;
    QVector<bool> asCard(panel.layers.size(), true);
    for (int i = 0; i < panel.layers.size(); ++i) {
        const Layer &layer = panel.layers.at(i);
        ModelPlacement stands;
        if (!layer.is3D() || !panel.layerDrawn(layer) || !g_modelEyes.meets
            || !standsAt(panel, layer, at, world, &stands))
            continue;
        asCard[i] = false;
        double along = 0.0;
        Vec3 on, half;
        Layer there;
        if (g_modelEyes.meets(standing(panel, layer, at, &there), world, from, way, &along, &on, &half)
            && (nearestModel < 0 || along < modelAlong)) {
            nearestModel = i;
            modelAlong = along;
            modelOn = on;
            modelHalf = half;
        }
    }
    // Then the layers from the top, as the shot lays them down (Layer Order).
    for (int i = int(panel.layers.size()) - 1; i >= 0; --i) {
        const Layer &layer = panel.layers.at(i);
        if (i == nearestModel) {
            ModelPlacement stands;
            standsAt(panel, layer, at, world, &stands);
            hit.layer = i;
            hit.ahead = modelAlong;
            hit.place = from + way * modelAlong;
            hit.on = modelOn;
            QVector<Vec3> corners;
            for (int k = 0; k < 8; ++k)
                corners.append(stands.centre
                               + stands.turn.map(Vec3(k & 1 ? modelHalf.x : -modelHalf.x, k & 2 ? modelHalf.y : -modelHalf.y,
                                                      k & 4 ? modelHalf.z : -modelHalf.z))
                                   * stands.scale);
            hit.large = coversHalf(corners, state, world);
            return hit;
        }
        if (!asCard.at(i) || layer.type == QLatin1String("group") || layer.type == QLatin1String("background")
            || !panel.layerDrawn(layer) || !(panel.layerOpacityAt(layer, at) > 0.0))
            continue;
        const double a = panel.depthInSet(layer, at);
        // A card that does not stand (round 4E): the ray meets its own plane.
        CardPlane plane;
        const bool turned = cardPlaneOf(panel, layer, a, state, world, &plane, at);
        double along = 0.0;
        Vec3 there;
        QPointF posed;
        if (turned) {
            const Vec3 n = plane.front();
            const double towards = n.dot(way);
            if (planePassed(plane, state) || !(std::abs(towards) > 1e-12))
                continue;
            along = n.dot(plane.origin - from) / towards;
            if (!(along > kCardNearClip))
                continue;
            there = from + way * along;
            const Vec3 d = there - plane.origin; // its two axes are square to each other
            posed = QPointF(d.dot(plane.u) / plane.u.dot(plane.u), d.dot(plane.v) / plane.v.dot(plane.v));
        } else {
            if (cardPassed(a, state, world) || !(way.z < -1e-12))
                continue; // behind the camera, or never met (every card stands across -Z)
            along = a > 0.0 ? (-world.plane / a - from.z) / way.z : 1.0;
            if (!(along > kCardNearClip))
                continue;
            // The card's pixel there (cardPoint undone; the horizon's by the way alone, cardWay), then the drawing's own.
            there = a > 0.0 ? from + way * along : way * (world.plane / -way.z);
            posed = c0 + QPointF(there.x, -there.y) * ((a > 0.0 ? a : 1.0) / m);
        }
        bool undone = false;
        const QTransform back = panel.motionAt(layer, at, true).inverted(&undone);
        if (!undone)
            continue;
        const QPointF p = back.map(posed);
        const QImage image = layer.pixelsOf(panel.drawingAtPlace(layer, at)).pixels();
        bool solid = false; // within 3 px, so that a thin line can be clicked
        for (int dy = -3; dy <= 3 && !solid; ++dy)
            for (int dx = -3; dx <= 3 && !solid; ++dx) {
                const QPoint q(qFloor(p.x()) + dx, qFloor(p.y()) + dy);
                solid = image.rect().contains(q) && qAlpha(image.pixel(q)) > 25;
            }
        if (!solid)
            continue;
        hit.layer = i;
        hit.atHorizon = !(a > 0.0);
        if (hit.atHorizon)
            return hit;
        hit.ahead = along;
        hit.place = there;
        hit.on = Vec3(p.x() - c0.x(), p.y() - c0.y(), 0.0);
        const QPolygonF art = panel.motionAt(layer, at, true).map(QPolygonF(QRectF(artBoxOf(layer))));
        QVector<Vec3> corners;
        for (const QPointF &corner : art)
            corners.append(turned ? plane.point(corner) : cardPoint(a, corner, world, c0));
        hit.large = !corners.isEmpty() && coversHalf(corners, state, world);
        return hit;
    }
    return hit;
}

ThroughCamera cardPixelThrough(const Panel &panel, const Layer &layer, double at, const CameraState3D &state,
                               const World &world, const QPointF &fromCentre, QPointF *layerPixel)
{
    // As hitAt's card, for the one layer, whatever its pixels there: the line of sight from the camera's place through
    // the frame's point, met with the card's plane - a turned card's own (round 4E), a standing card's at its distance -
    // then the layer's motion undone.
    const double f = world.frame.width() * state.lens / kFrameWidth3DMm, m = world.metresPerPixel();
    if (!(f > 0.0) || !(m > 0.0))
        return ThroughCamera::Missed;
    const Vec3 from = state.place;
    const Vec3 way = cameraTurn(state).map(Vec3(fromCentre.x() / f, -fromCentre.y() / f, -1.0));
    const double wayLength = way.length();
    const double edgeOn = std::sin(qDegreesToRadians(kEdgeOnDegrees));
    const QPointF c0 = panel.stage().frameCentre();
    const double a = panel.depthInSet(layer, at);
    CardPlane plane;
    QPointF posed;
    if (cardPlaneOf(panel, layer, a, state, world, &plane, at)) {
        if (planePassed(plane, state))
            return ThroughCamera::Behind;
        const Vec3 n = plane.front();
        const double towards = n.dot(way);
        if (std::abs(towards) < edgeOn * wayLength)
            return ThroughCamera::EdgeOn;
        const double along = n.dot(plane.origin - from) / towards;
        if (!(along > kCardNearClip))
            return ThroughCamera::Missed;
        const Vec3 d = from + way * along - plane.origin; // its two axes are square to each other
        posed = QPointF(d.dot(plane.u) / plane.u.dot(plane.u), d.dot(plane.v) / plane.v.dot(plane.v));
    } else {
        if (cardPassed(a, state, world))
            return ThroughCamera::Behind;
        if (std::abs(way.z) < edgeOn * wayLength)
            return ThroughCamera::EdgeOn;
        if (!(way.z < -1e-12))
            return ThroughCamera::Missed; // every standing card is across -Z
        const double along = a > 0.0 ? (-world.plane / a - from.z) / way.z : 1.0;
        if (!(along > kCardNearClip))
            return ThroughCamera::Missed;
        const Vec3 there = a > 0.0 ? from + way * along : way * (world.plane / -way.z);
        posed = c0 + QPointF(there.x, -there.y) * ((a > 0.0 ? a : 1.0) / m);
    }
    bool undone = false;
    const QTransform back = panel.motionAt(layer, at, true).inverted(&undone);
    if (!undone)
        return ThroughCamera::Missed;
    if (layerPixel)
        *layerPixel = back.map(posed);
    return ThroughCamera::Lands;
}

bool cardPaperToTarget(const Panel &panel, const Layer &layer, double at, const CameraState3D &state, const World &world,
                       const QRectF &target, QTransform *out)
{
    // The shot's own placement (Shot3D's Placer): the layer's motion, then its card on the target.
    const double a = panel.depthInSet(layer, at);
    CardPlane plane;
    QTransform cardTo;
    if (cardPlaneOf(panel, layer, a, state, world, &plane, at)) {
        if (planePassed(plane, state) || !planeToTarget(plane, state, world, target, false, &cardTo))
            return false;
    } else if (cardPassed(a, state, world)
               || !cardToTarget(a, state, world, panel.stage().frameCentre(), target, false, &cardTo)) {
        return false;
    }
    *out = panel.motionAt(layer, at, true) * cardTo;
    return true;
}

bool frontOnEye(const Panel &panel, const Layer &layer, double at, const CameraState3D &state, const World &world,
                const QPointF &centre, CameraState3D *eye)
{
    const double a = panel.depthInSet(layer, at);
    CardPlane plane;
    if (!cardPlaneOf(panel, layer, a, state, world, &plane, at))
        return false;
    // The paper's pixel p is the set point plane(motion(p)): its centre, and a pixel's step along each of its two ways.
    const QTransform motion = panel.motionAt(layer, at, true);
    const Vec3 c = plane.point(motion.map(centre));
    const Vec3 stepX = plane.point(motion.map(centre + QPointF(1.0, 0.0))) - c;
    const Vec3 stepY = plane.point(motion.map(centre + QPointF(0.0, 1.0))) - c;
    const double size = stepX.length();
    if (!(size > 0.0) || !(stepY.length() > 0.0))
        return false;
    const Vec3 right = stepX * (1.0 / size);
    Vec3 back = right.cross(stepY * (-1.0 / stepY.length())); // the camera's right x up = its back
    if (!(back.length() > 0.5) || back.dot(plane.front()) <= 0.0)
        return false; // a mirrored motion: the paper would be seen from behind
    back = back * (1.0 / back.length());
    const double f = world.frame.width() * world.lens / kFrameWidth3DMm; // the frame's px for a metre a metre away
    if (!(f > 0.0))
        return false;
    CameraState3D e;
    e.lens = world.lens;
    e.place = c + back * (size * f); // a pixel of the paper one of the frame
    const Vec3 ahead = back * -1.0;
    e.tilt = qRadiansToDegrees(std::asin(qBound(-1.0, ahead.y, 1.0)));
    e.pan = std::abs(ahead.y) < 1.0 - 1e-12 ? qRadiansToDegrees(std::atan2(ahead.x, -ahead.z)) : 0.0;
    e.roll = 0.0;
    const Turn aim = cameraTurn(e);
    const Vec3 r0 = aim.map(Vec3(1.0, 0.0, 0.0)), u0 = aim.map(Vec3(0.0, 1.0, 0.0));
    e.roll = qRadiansToDegrees(std::atan2(-right.dot(u0), right.dot(r0))); // its right = cos r0 - sin u0
    *eye = e;
    return true;
}

bool lookAtHit(CameraState3D *state, const Panel &panel, double at, const World &world, const SetHit &hit)
{
    if (hit.layer < 0 || hit.layer >= panel.layers.size() || hit.atHorizon)
        return false;
    const Layer &layer = panel.layers.at(hit.layer);
    Vec3 centre;
    const bool whole = !hit.large && layerPlace(panel, layer, at, world, true, Vec3(), &centre);
    state->hasTarget = true;
    state->targetKind = whole ? TargetKind::Layer : TargetKind::LayerPoint;
    state->targetLayer = layer.name;
    state->targetAt = whole ? Vec3() : hit.on;
    state->target = whole ? centre : hit.place;
    *state = withAim(*state);
    return true;
}

int lookAtFrom(const Scene &scene, QVector<CameraKey> *keys, int from, const CameraState3D &was, const CameraState3D &to,
               int fps, int filmStart)
{
    if (!keys || from < 0 || from >= keys->size())
        return 0;
    const World world = sceneWorld(scene);
    const double first = keyFrame(scene, keys->at(from), fps, filmStart);
    QVector<QPair<double, int>> later; // the live keys from it on, in the film's order
    for (int i = 0; i < keys->size(); ++i) {
        const double f = keyFrame(scene, keys->at(i), fps, filmStart);
        if (f >= 0.0 && (i == from || f > first + 0.5))
            later.append({f, i});
    }
    std::stable_sort(later.begin(), later.end(),
                     [](const QPair<double, int> &a, const QPair<double, int> &b) { return a.first < b.first; });
    int given = 0;
    for (const auto &[frame, i] : std::as_const(later)) {
        CameraKey &key = (*keys)[i];
        CameraState3D s = key.state3D;
        if (i != from && !(s.hasTarget == was.hasTarget && (!s.hasTarget || sameTarget(s, was))))
            break;
        int panel = -1;
        double at = 0.0;
        placeInScene(scene, frame, fps, &panel, &at);
        if (s.hasTarget) // aimed where it aims now, whatever its target has done since the key was written
            s.target = targetPlace(scene, s, panel, at, world).at;
        if (to.hasTarget) {
            s.hasTarget = true;
            s.targetKind = to.targetKind;
            s.targetLayer = to.targetLayer;
            s.targetAt = to.targetAt;
            s.target = to.target;
            s.target = targetPlace(scene, s, panel, at, world).at;
            s = withAim(s);
        } else {
            if (key.orbit != 0.0 && s.hasTarget)
                key.pivot = s.target;
            s = withoutTarget(s);
        }
        key.state3D = s;
        key.state = nearest2D(s, world);
        ++given;
    }
    return given;
}

// --- A scene's 3D camera (round 4B) -------------------------------------------------------------------------------

World sceneWorld(const Scene &scene, double lens)
{
    for (const Panel *panel : scene.panels)
        if (panel)
            return worldFor(panel->cameraCanvas(), panel->stage().frame, lens);
    return worldFor(QSize(1920, 1080), QSize(1920, 1080), lens);
}

World sceneWorld(const Scene &scene)
{
    return sceneWorld(scene, scene.camera.lens3D);
}

namespace {

// The scene's set with the keys of `from` (its own, or others in their place).
SceneCamera3D keysInSet(const Scene &scene, const SceneCamera &from)
{
    SceneCamera3D camera;
    camera.on = from.is3D;
    camera.world = sceneWorld(scene);
    if (from.is3D) {
        camera.keys.reserve(from.keys.size());
        for (const CameraKey &key : from.keys)
            camera.keys.append(CameraKey3D{key, key.state3D});
    }
    return camera;
}

} // namespace

CameraState3D evaluateScene3D(const Scene &scene, double sceneFrame, int fps, int filmStart)
{
    return evaluateScene3D(scene, scene.camera, sceneFrame, fps, filmStart);
}

CameraState3D evaluateScene3D(const Scene &scene, const SceneCamera &camera, double sceneFrame, int fps, int filmStart)
{
    return evaluate3D(scene, keysInSet(scene, camera), sceneFrame, fps, filmStart);
}

SceneCamera cameraKeyMoved(const Scene &scene, int keyIndex, const Vec3 &place)
{
    SceneCamera after = scene.camera;
    if (!after.is3D || keyIndex < 0 || keyIndex >= after.keys.size())
        return after;
    CameraKey &key = after.keys[keyIndex];
    key.state3D.place = place;
    key.state3D = withAim(key.state3D);
    key.state = nearest2D(key.state3D, sceneWorld(scene));
    return after;
}

CameraState3D eyeRound(const Vec3 &middle, double round, double rise, double away)
{
    const double r = qDegreesToRadians(round), u = qDegreesToRadians(rise);
    CameraState3D eye;
    eye.place = middle + Vec3(std::sin(r) * std::cos(u), std::sin(u), std::cos(r) * std::cos(u)) * away;
    eye.pan = -round; // (positive pan turns right: from the right of the set, the eye looks back to its left)
    eye.tilt = -rise;
    return eye;
}

void setBounds(const Panel &panel, double at, const World &world, const CameraPath &path, const CameraState3D &now,
               Vec3 *least, Vec3 *most)
{
    *least = *most = now.place;
    auto take = [&](const Vec3 &p) {
        *least = Vec3(qMin(least->x, p.x), qMin(least->y, p.y), qMin(least->z, p.z));
        *most = Vec3(qMax(most->x, p.x), qMax(most->y, p.y), qMax(most->z, p.z));
    };
    for (const Vec3 &p : path.places)
        take(p);
    for (const CameraPath::Move &move : path.moves)
        for (const Vec3 &p : move.points)
            take(p);
    for (const Layer &layer : panel.layers) {
        if (!panel.layerDrawn(layer))
            continue;
        Vec3 corners[8], left, right;
        if (modelBox(panel, layer, at, world, corners)) {
            for (const Vec3 &p : corners)
                take(p);
        } else if (cardEnds(panel, layer, at, world, &left, &right) && -left.z <= kSetReach * world.plane) {
            take(left);
            take(right);
        }
    }
}

CameraPath cameraPath(const Scene &scene, int fps, int filmStart, int steps)
{
    return cameraPath(scene, scene.camera, fps, filmStart, steps);
}

CameraPath cameraPath(const Scene &scene, const SceneCamera &from, int fps, int filmStart, int steps)
{
    CameraPath path;
    if (!from.is3D)
        return path;
    const SceneCamera3D camera = keysInSet(scene, from);
    const QVector<LiveKey> live = liveKeys(scene, camera, fps, filmStart);
    for (const LiveKey &k : live) {
        path.keys.append(int(k.key - camera.keys.constData()));
        path.frames.append(k.frame);
        path.places.append(k.key->state.place);
    }
    for (int i = 0; i + 1 < live.size(); ++i) {
        CameraPath::Move move;
        const double span = live.at(i + 1).frame - live.at(i).frame;
        move.holds = live.at(i).key->timing.ease == Ease::Hold || span <= 0.0;
        move.points.append(live.at(i).key->state.place);
        for (int j = 1; !move.holds && j < steps; ++j)
            move.points.append(evaluate3D(scene, camera, live.at(i).frame + span * j / steps, fps, filmStart).place);
        move.points.append(live.at(i + 1).key->state.place);
        path.moves.append(move);
    }
    return path;
}

bool curvedMove(const CameraKey &key)
{
    return key.orbit == 0.0 && key.path == MovePath::Curved;
}

void keepPath(const Scene &scene, double sceneFrame, int fps, int filmStart, CameraKey *key, SceneCamera *after)
{
    if (!key || !scene.camera.is3D)
        return;
    int before = -1, last = -1;
    double beforeFrame = -1.0, lastFrame = -1.0;
    bool later = false;
    for (int i = 0; i < scene.camera.keys.size(); ++i) {
        const double f = keyFrame(scene, scene.camera.keys.at(i), fps, filmStart);
        if (f < 0.0)
            continue;
        if (f <= sceneFrame && f >= beforeFrame) {
            before = i;
            beforeFrame = f;
        }
        if (f >= lastFrame) {
            last = i;
            lastFrame = f;
        }
        later = later || f > sceneFrame;
    }
    if (later) // it starts a move: the one it is put into goes on, or a new one
        key->path = before >= 0 ? scene.camera.keys.at(before).path : MovePath::Curved;
    else
        key->path = MovePath::AsIn2D;
    if (!later && after && last >= 0 && lastFrame < sceneFrame && last < after->keys.size()
        && after->keys.at(last).path == MovePath::AsIn2D)
        after->keys[last].path = MovePath::Curved;
}

QVector<CameraKey> keysMade3D(const QVector<CameraKey> &keys2D, const World &world)
{
    QVector<CameraKey> keys = keys2D; // the anchor (or the pinned time) and the ease, as they are
    for (CameraKey &key : keys)
        key.state3D = from2D(key.state, world);
    return keys;
}

quint64 keysPrint(const QVector<CameraKey> &keys2D)
{
    // FNV-1a over the numbers that make a 2D key: two lists print alike only when every key is the same key.
    quint64 h = 1469598103934665603ull;
    auto mix = [&h](const void *data, size_t n) {
        const unsigned char *b = static_cast<const unsigned char *>(data);
        for (size_t i = 0; i < n; ++i) {
            h ^= b[i];
            h *= 1099511628211ull;
        }
    };
    const int n = keys2D.size();
    mix(&n, sizeof(n));
    for (const CameraKey &k : keys2D) {
        mix(&k.panelUid, sizeof(k.panelUid));
        mix(&k.at, sizeof(k.at));
        const double s[4] = {k.state.cx, k.state.cy, k.state.zoom, k.state.rotation};
        mix(s, sizeof(s));
        const int e = int(k.ease);
        mix(&e, sizeof(e));
        const int p = k.pinned ? 1 : 0;
        mix(&p, sizeof(p));
        if (k.pinned)
            mix(&k.time, sizeof(k.time));
    }
    return h == 0 ? 1 : h; // 0 means "never printed"
}

double switchLens(const Scene &scene, QStringList *otherLenses)
{
    QVector<double> lenses;
    for (const Panel *panel : scene.panels) {
        if (!panel)
            continue;
        for (const Layer &layer : panel->layers)
            if (layer.is3D())
                lenses.append(qBound(kLens3DLeast, layer.model.lens, kLens3DMost));
    }
    double lens = kSwitchLensMm;
    if (!lenses.isEmpty() && std::all_of(lenses.cbegin(), lenses.cend(), [&](double l) { return l == lenses.first(); }))
        lens = lenses.first();
    if (otherLenses)
        *otherLenses = lensesApart(scene, lens);
    return lens;
}

QStringList lensesApart(const Scene &scene, double lens)
{
    QStringList apart;
    for (const Panel *panel : scene.panels) {
        if (!panel)
            continue;
        for (const Layer &layer : panel->layers) {
            if (!layer.is3D())
                continue;
            const double own = qBound(kLens3DLeast, layer.model.lens, kLens3DMost);
            if (own == lens)
                continue;
            const QString entry = QStringLiteral("‘%1’ (%2 mm)").arg(layer.name).arg(own, 0, 'g', 4);
            if (!apart.contains(entry))
                apart.append(entry);
        }
    }
    return apart;
}

SceneCamera cameraSwitched(const Scene &scene, bool to3D, bool *first, bool *edited2D)
{
    SceneCamera after = scene.camera;
    if (first)
        *first = false;
    if (edited2D)
        *edited2D = false;
    if (to3D == after.is3D)
        return after;
    if (to3D) {
        if (!after.made3D) {
            // THE FIRST SWITCH: the 3D keys made from the 2D ones (the same picture), at answer 7's lens.
            const double lens = switchLens(scene);
            after.lens3D = lens;
            after.other = after.keys;
            after.keys = keysMade3D(after.other, sceneWorld(scene, lens));
            after.made3D = true;
            if (first)
                *first = true;
        } else {
            // The kept 3D keys come back exactly as they were; the 2D keys, edited or not, are kept for 2D.
            if (edited2D)
                *edited2D = after.print2D != 0 && keysPrint(after.keys) != after.print2D;
            after.keys.swap(after.other);
        }
        after.is3D = true;
    } else {
        after.keys.swap(after.other);
        after.is3D = false;
        after.print2D = keysPrint(after.keys);
    }
    return after;
}

SceneCamera cameraConvertedAgain(const Scene &scene)
{
    SceneCamera after = scene.camera;
    if (!after.made3D)
        return after; // never switched to 3D: no 3D keys to replace
    const World world = sceneWorld(scene); // the set the scene has: its lens3D stays
    if (after.is3D) {
        after.keys = keysMade3D(after.other, world); // the picture changes at once; the kept 2D keys as they are
    } else {
        after.other = keysMade3D(after.keys, world); // only the kept 3D keys change
        after.print2D = keysPrint(after.keys);       // they are the 2D keys' twins now: no "2D edits" to speak of
    }
    return after;
}

bool sceneCameraTurns(const Scene &scene)
{
    for (const CameraKey &key : scene.camera.keys3D())
        if (!straightAhead(key.state3D))
            return true;
    return false;
}

bool panelHasModels(const Panel &panel)
{
    for (const Layer &layer : panel.layers)
        if (layer.is3D())
            return true;
    return false;
}

CameraState nearest2D(const CameraState3D &state, const World &world)
{
    CameraState out;
    if (to2D(state, world, &out))
        return out;
    const double m = world.metresPerPixel();
    out.cx = world.centre.x() + (m > 0.0 ? state.place.x / m : 0.0);
    out.cy = world.centre.y() - (m > 0.0 ? state.place.y / m : 0.0);
    const double toPlane = world.plane + state.place.z;
    out.zoom = toPlane > 0.0 ? qBound(0.05, world.plane / toPlane, 1000.0) : 1000.0;
    out.rotation = state.roll;
    return out;
}

void refreshNearest2D(Scene &scene)
{
    SceneCamera &camera = scene.camera;
    if (!camera.made3D)
        return;
    const World world = sceneWorld(scene);
    for (CameraKey &key : camera.is3D ? camera.keys : camera.other)
        key.state = nearest2D(key.state3D, world);
}

// --- The Camera tool's drags in a 3D scene ------------------------------------------------------------------------

double planeDistance(const CameraState3D &state, const World &world)
{
    if (state.hasTarget) { // what it looks at (round 4C)
        const double d = (state.target - state.place).length();
        return d > 1e-6 ? d : world.plane;
    }
    const Vec3 ahead = cameraTurn(state).map(Vec3(0.0, 0.0, -1.0));
    if (ahead.z < -1e-6) {
        const double t = (-world.plane - state.place.z) / ahead.z;
        if (t > 1e-3)
            return t;
    }
    return world.plane;
}

double planeZoom(const CameraState3D &state, const World &world)
{
    const double d = planeDistance(state, world);
    return d > 0.0 ? world.plane / d : 1.0;
}

CameraState3D slidCamera(const CameraState3D &start, const World &world, const QPointF &frame)
{
    CameraState3D s = start;
    if (world.frame.width() <= 0.0 || start.lens <= 0.0)
        return s;
    // The frame's pixel at the picture plane, in metres, with the camera's own lens and distance.
    const double m = planeDistance(start, world) * kFrameWidth3DMm / (start.lens * world.frame.width());
    const Turn turn = cameraTurn(start);
    const Vec3 right = turn.map(Vec3(1.0, 0.0, 0.0)), up = turn.map(Vec3(0.0, 1.0, 0.0));
    // THE ROOM FOLLOWS THE PEN (the user's answer 5, 2026-12-15): the pen goes right, what is under it goes right with
    // it, so the camera goes LEFT by as much; the pen goes down (y down), the camera goes UP.
    s.place = start.place - right * (frame.x() * m) + up * (frame.y() * m);
    return withAim(s); // a target stays in the middle (round 4C)
}

CameraState3D pushedCamera(const CameraState3D &start, const World &world, double zoom)
{
    CameraState3D s = start;
    const double from = planeDistance(start, world);
    if (start.hasTarget) { // towards what it looks at, along the line to it, never past it (round 4C)
        const double to = world.plane / qBound(1e-3, zoom, 1e3);
        s.place = start.target - (start.target - start.place) * (to / from);
        return withAim(s);
    }
    const double to = world.plane / qBound(kMinZoom, zoom, kMaxZoom);
    const Vec3 ahead = cameraTurn(start).map(Vec3(0.0, 0.0, -1.0));
    s.place = start.place + ahead * (from - to);
    return s;
}

QuickFrames3D quickMove3D(QuickMove move, const CameraState3D &start, const QuickAmounts &amounts, const World &world,
                          const Vec3 *pivot)
{
    QuickFrames3D r;
    r.start = withAim(start);
    r.end = r.start;
    const double zoom = amounts.zoom > 0.0 ? amounts.zoom : 1.0;
    // A slide by a share of the frame, as a drag of the room the other way (slidCamera).
    const QPointF slide(amounts.move * world.frame.width(), amounts.move * world.frame.height());
    auto turnedBy = [&](double pan, double tilt) {
        r.end = withoutTarget(r.start); // its END looks where it is turned to
        r.end.pan = normalisedAngle(r.start.pan + pan);
        r.end.tilt = qBound(-90.0, r.start.tilt + tilt, 90.0);
    };
    switch (move) {
    case QuickMove::PushIn:
        r.end = pushedCamera(r.start, world, planeZoom(r.start, world) * zoom);
        break;
    case QuickMove::PullOut:
        r.end = pushedCamera(r.start, world, planeZoom(r.start, world) / zoom);
        break;
    case QuickMove::PanLeft:
        turnedBy(-amounts.turn, 0.0);
        break;
    case QuickMove::PanRight:
        turnedBy(amounts.turn, 0.0);
        break;
    case QuickMove::TiltUp:
        turnedBy(0.0, amounts.turn);
        break;
    case QuickMove::TiltDown:
        turnedBy(0.0, -amounts.turn);
        break;
    case QuickMove::TruckLeft:
        r.end = slidCamera(r.start, world, QPointF(slide.x(), 0.0));
        break;
    case QuickMove::TruckRight:
        r.end = slidCamera(r.start, world, QPointF(-slide.x(), 0.0));
        break;
    case QuickMove::CraneUp:
        r.end = slidCamera(r.start, world, QPointF(0.0, slide.y()));
        break;
    case QuickMove::CraneDown:
        r.end = slidCamera(r.start, world, QPointF(0.0, -slide.y()));
        break;
    case QuickMove::RotateLeft:
        r.end.roll = r.start.roll - amounts.turn;
        break;
    case QuickMove::RotateRight:
        r.end.roll = r.start.roll + amounts.turn;
        break;
    case QuickMove::OrbitLeft:
    case QuickMove::OrbitRight: {
        if (!r.start.hasTarget && !pivot)
            return r; // nothing to go round
        const Vec3 centre = r.start.hasTarget ? r.start.target : *pivot;
        const Vec3 off = r.start.place - centre;
        if (std::hypot(off.x, off.z) < 1e-6)
            return r; // straight above or below it: no way round
        const double turn = move == QuickMove::OrbitLeft ? amounts.orbit : -amounts.orbit;
        r.orbit = turn;
        r.pivot = centre;
        r.end.place = centre + Turn::about(Vec3(0.0, 1.0, 0.0), -turn).map(off);
        r.end.pan = normalisedAngle(r.start.pan + turn); // turned with it: the pivot stays where it was in the picture
        r.end = withAim(r.end);
        break;
    }
    }
    const bool still = (r.end.place - r.start.place).length() < 1e-9 && r.end.roll == r.start.roll
        && r.end.pan == r.start.pan && r.end.tilt == r.start.tilt;
    r.moves = !still;
    return r;
}

void setKeyState(CameraKey &key, const CameraState &state)
{
    key.state = state;
    if (state.view3D) {
        key.state3D = state.view3D->camera;
        if (key.state3D.hasTarget && key.state3D.targetKind == TargetKind::Between)
            key.state3D = withoutTarget(key.state3D); // on the way between two targets: aimed there, at neither
        key.state = nearest2D(key.state3D, state.view3D->world);
    }
    key.state.view3D.reset();
}

bool framingAs2D(const CameraState3D &state, const World &world, CameraState *out)
{
    if (!straightAhead(state))
        return false; // it turns the camera: no 2D framing shows that
    CameraState s = nearest2D(state, world); // its twin short of the picture plane
    if (state.lens > 0.0 && world.lens > 0.0 && state.lens != world.lens)
        s.zoom = qBound(kMinZoom, s.zoom * state.lens / world.lens, kMaxZoom); // a longer lens: that much zoom
    if (out)
        *out = s;
    return true;
}

// --- Seeing the set ----------------------------------------------------------------------------------------------

double lensPixels(const CameraState3D &state, const World &world, const QRectF &target, bool cover)
{
    return frameFit(world, target, cover) * world.frame.width() * state.lens / kFrameWidth3DMm;
}

QPointF projectPoint(const CameraState3D &state, const World &world, const Vec3 &point, const QRectF &target,
                     bool cover, double *depth)
{
    const Vec3 e = cameraTurn(state).conjugated().map(point - state.place);
    const double ahead = -e.z;
    if (depth)
        *depth = ahead;
    if (ahead == 0.0)
        return target.center();
    const double f = lensPixels(state, world, target, cover);
    return target.center() + QPointF(f * e.x / ahead, -f * e.y / ahead);
}

QPolygonF frameSeenFrom(const CameraState3D &eye, const CameraState3D &other, const World &world, const QRectF &target,
                        QPointF *centre, bool *centreSeen)
{
    const double f = lensPixels(eye, world, target);
    const double d = planeDistance(other, world);
    if (centreSeen)
        *centreSeen = false;
    if (!(f > 0.0) || !(other.lens > 0.0) || world.frame.isEmpty())
        return QPolygonF();
    const Turn looks = cameraTurn(other), back = cameraTurn(eye).conjugated();
    const double w = d * kFrameWidth3DMm / other.lens / 2.0, h = w * world.frame.height() / world.frame.width();
    auto inEye = [&](double x, double y) { return back.map(other.place + looks.map(Vec3(x, y, -d)) - eye.place); };
    auto onTarget = [&](const Vec3 &e) { return target.center() + QPointF(f * e.x / -e.z, -f * e.y / -e.z); };
    const double nearest = 0.05 * world.plane; // a corner less than this in front is cut off: 0.25 m
    const Vec3 middle = inEye(0.0, 0.0);
    if (-middle.z >= nearest) {
        if (centre)
            *centre = onTarget(middle);
        if (centreSeen)
            *centreSeen = true;
    }
    const QVector<Vec3> corners = {inEye(-w, h), inEye(w, h), inEye(w, -h), inEye(-w, -h)};
    QPolygonF seen;
    for (int i = 0; i < corners.size(); ++i) {
        const Vec3 &a = corners.at(i), &b = corners.at((i + 1) % corners.size());
        const double da = -a.z - nearest, db = -b.z - nearest;
        if (da >= 0.0)
            seen << onTarget(a);
        if ((da >= 0.0) != (db >= 0.0))
            seen << onTarget(a + (b - a) * (da / (da - db)));
    }
    return seen;
}

Vec3 cardPoint(double a, const QPointF &p, const World &world, const QPointF &c0)
{
    const double m = world.metresPerPixel();
    const double k = a > 0.0 ? 1.0 / a : 0.0;
    return Vec3((p.x() - c0.x()) * m * k, -(p.y() - c0.y()) * m * k, -world.plane * k);
}

Vec3 cardWay(const QPointF &p, const World &world, const QPointF &c0)
{
    const double m = world.metresPerPixel();
    return Vec3((p.x() - c0.x()) * m, -(p.y() - c0.y()) * m, -world.plane);
}

bool cardToTarget(double a, const CameraState3D &state, const World &world, const QPointF &c0, const QRectF &target,
                  bool cover, QTransform *out)
{
    // The card's pixel p (stage px) is the set point A p + B (cardPoint; for a = 0 the way cardWay, which has no
    // place - the camera's own place drops out); in the eye's space M p + t; on the target, the lens divides by how
    // far in front it is. As a QTransform (x' = m11 x + m21 y + m31, y' = m12 x + m22 y + m32, w' = m13 x + m23 y +
    // m33): w = -(row 3), x' = cx w + f (row 1), y' = cy w - f (row 2).
    const double m = world.metresPerPixel();
    const double k = a > 0.0 ? 1.0 / a : 1.0;
    const Turn toEye = cameraTurn(state).conjugated();
    const Vec3 colX = toEye.map(Vec3(m * k, 0.0, 0.0));
    const Vec3 colY = toEye.map(Vec3(0.0, -m * k, 0.0));
    const Vec3 origin(-c0.x() * m * k, c0.y() * m * k, -world.plane * k);
    const Vec3 t = toEye.map(a > 0.0 ? origin - state.place : origin);
    const double f = lensPixels(state, world, target, cover);
    const double cx = target.center().x(), cy = target.center().y();
    double m13 = -colX.z, m23 = -colY.z, m33 = -t.z;
    double m11 = cx * m13 + f * colX.x, m21 = cx * m23 + f * colY.x, m31 = cx * m33 + f * t.x;
    double m12 = cy * m13 - f * colX.y, m22 = cy * m23 - f * colY.y, m32 = cy * m33 - f * t.y;
    if (m13 == 0.0 && m23 == 0.0) {
        // Aimed straight ahead: an affine card, in front of the camera or wholly behind it.
        if (!(m33 > 0.0))
            return false;
        *out = QTransform(m11 / m33, m12 / m33, 0.0, m21 / m33, m22 / m33, 0.0, m31 / m33, m32 / m33, 1.0);
        return true;
    }
    *out = QTransform(m11, m12, m13, m21, m22, m23, m31, m32, m33);
    return true;
}

double passedWithin(double a, const World &world)
{
    if (!(a > 1.0))
        return 0.0;
    return kNearCut * world.plane * (a - 1.0) / (a * (a - kNearCut));
}

bool cardPassed(double a, const CameraState3D &state, const World &world)
{
    if (!(a > 0.0))
        return false; // the horizon is never reached
    const double ahead = state.place.z + world.plane / a; // the camera's distance in front of the card's plane
    if (a > 1.0)
        return ahead < passedWithin(a, world);
    return !(ahead > 0.0);
}

QStringList passedCards(const Panel &panel, const CameraState3D &state, const World &world, double at)
{
    QStringList names;
    for (const Layer &layer : panel.layers) {
        if (!panel.layerDrawn(layer) || layer.is3D() || layer.type == QLatin1String("background"))
            continue;
        const double a = panel.depthInSet(layer, at);
        CardPlane plane; // a card that does not stand: square to its own plane (round 4E)
        if (cardPlaneOf(panel, layer, a, state, world, &plane, at) ? planePassed(plane, state) : cardPassed(a, state, world))
            names.append(layer.name);
    }
    return names;
}

// --- The card's way (round 4E) --------------------------------------------------------------------------------------

Vec3 CardPlane::front() const
{
    const Vec3 n = u.cross(v) * -1.0; // a standing card's: (0, 0, 1), towards the base camera
    const double l = n.length();
    return l > 0.0 ? n * (1.0 / l) : Vec3(0.0, 0.0, 1.0);
}

CardWay cardWayOf(const Panel &panel, const Layer &layer)
{
    if (layer.is3D() || layer.type == QLatin1String("background") || layer.type == QLatin1String("group"))
        return CardWay::Stands;
    const Layer *folder = panel.groupOf(layer);
    const int way = folder ? folder->cardWay : layer.cardWay;
    return way >= 1 && way <= 3 ? CardWay(way) : CardWay::Stands;
}

int hides3DOf(const Panel &panel, const Layer &layer)
{
    if (layer.is3D() || layer.type == QLatin1String("background"))
        return -1;
    const Layer *folder = panel.groupOf(layer);
    const int own = folder ? folder->hides3D : layer.hides3D;
    return own == 0 || own == 1 ? own : -1;
}

bool anyCardTurns(const Panel &panel)
{
    for (const Layer &layer : panel.layers)
        if (cardWayOf(panel, layer) != CardWay::Stands && panel.layerDrawn(layer))
            return true;
    return false;
}

namespace {
QRect allArtOf(const Layer &layer)
{
    QRect box;
    const int n = layer.hasRun() ? int(layer.drawings.size()) : 1;
    for (int i = 0; i < n; ++i)
        box |= artBoxOf(layer.pixelsOf(i));
    return box;
}
} // namespace

QRect wayArtOf(const Panel &panel, const Layer &layer)
{
    // (A folder's own: its drawings' together.)
    const Layer *folder = layer.type == QLatin1String("group") ? &layer : panel.groupOf(layer);
    if (!folder || (folder != &layer && folder->cardWay == 0))
        return allArtOf(layer);
    QRect box;
    for (const Layer &member : panel.layers)
        if (member.groupId == folder->id && !member.is3D())
            box |= allArtOf(member);
    return box;
}

QRectF wayPlaceOf(const Panel &panel, const Layer &layer)
{
    const Layer *folder = layer.type == QLatin1String("group") ? &layer : panel.groupOf(layer);
    const Layer &owner = folder ? *folder : layer;
    if (owner.wayArtSet && !owner.wayArt.isEmpty())
        return owner.wayArt.translated(QPointF(panel.frameAt()));
    return QRectF(wayArtOf(panel, layer));
}

void keepWayPlace(const Panel &panel, Layer *owner)
{
    const QRect art = wayArtOf(panel, *owner);
    owner->wayArt = art.isEmpty() ? QRectF() : QRectF(art).translated(-QPointF(panel.frameAt()));
    owner->wayArtSet = true;
}

double cardMetresPerPixel(double a, const World &world)
{
    return a > 0.0 ? world.metresPerPixel() / a : 0.0;
}

bool surfaceNow(const Panel &panel, const Layer &owner, double at, const World &world, double out[10])
{
    std::copy(owner.surface, owner.surface + 10, out);
    if (owner.surfaceModel.isEmpty())
        return false;
    const Layer *model = nullptr;
    for (const Layer &l : panel.layers)
        if (l.id == owner.surfaceModel && l.is3D())
            model = &l;
    ModelPlacement p;
    if (!model || !standsAt(panel, *model, at, world, &p) || !(p.scale > 0.0))
        return false; // where the click found it
    const double *s = owner.surfaceOnModel;
    const Vec3 point = p.centre + p.turn.map(Vec3(s[0], s[1], s[2]) * p.scale);
    const Vec3 way = p.turn.map(Vec3(s[3], s[4], s[5])), up = p.turn.map(Vec3(s[6], s[7], s[8]));
    const double now[10] = {point.x, point.y, point.z, way.x, way.y, way.z, up.x, up.y, up.z, s[9] * p.scale};
    std::copy(now, now + 10, out);
    return true;
}

bool flatSurfaceOf(const Panel &panel, const Layer &layer, double a, const World &world, double floor, double out[10])
{
    // As cardPlaneOf's Lies Flat below, read the other way: its pixel p lies at origin + u p.x + v p.y, u = (k, 0, 0),
    // v = (0, 0, k), origin = (-c0.x k, floor, -away - edge k) - so the middle of its art lies at ((mid.x - c0.x) k,
    // floor, -away + (mid.y - edge) k), x right (u), its top the way of -v.
    const QRectF art = wayPlaceOf(panel, layer);
    if (art.isEmpty() || !(a > 0.0))
        return false;
    const QPointF c0 = panel.stage().frameCentre(), mid = art.center();
    const double k = cardMetresPerPixel(a, world), away = world.plane / a, edge = art.y() + art.height();
    const double s[10] = {(mid.x() - c0.x()) * k, floor, -away + (mid.y() - edge) * k, 0.0, 1.0, 0.0, 0.0, 0.0, -1.0, k};
    std::copy(s, s + 10, out);
    return true;
}

bool surfaceOnModel(const Panel &panel, const Layer &model, double at, const World &world, const double surface[10],
                    double onModel[10])
{
    ModelPlacement p;
    if (!model.is3D() || !standsAt(panel, model, at, world, &p) || !(p.scale > 0.0))
        return false;
    const Turn back = p.turn.conjugated();
    const Vec3 point = back.map(Vec3(surface[0], surface[1], surface[2]) - p.centre) * (1.0 / p.scale);
    const Vec3 way = back.map(Vec3(surface[3], surface[4], surface[5])), up = back.map(Vec3(surface[6], surface[7], surface[8]));
    const double own[10] = {point.x, point.y, point.z, way.x, way.y, way.z, up.x, up.y, up.z, surface[9] / p.scale};
    std::copy(own, own + 10, onModel);
    return true;
}

bool cardPlaneOf(const Panel &panel, const Layer &layer, double a, const CameraState3D &eye, const World &world,
                 CardPlane *out, double at)
{
    const CardWay way = cardWayOf(panel, layer);
    if (way == CardWay::Stands)
        return false;
    const Layer &owner = panel.groupOf(layer) ? *panel.groupOf(layer) : layer; // whose way, floor and surface
    // Where its way was chosen, not its art as it is now (round 4E2b; hand test 4E2, step 10): a stroke that widens the
    // art moves neither the card nor the view. (Until then `const QRect art = wayArtOf(panel, layer);`.)
    const QRectF art = wayPlaceOf(panel, layer);
    if (art.isEmpty())
        return false;
    const QPointF c0 = panel.stage().frameCentre();
    if (way == CardWay::OnSurface) {
        // Where the click found the face: the middle of its art there, lifted a hair, its front out, its top the face's
        // up, its size as it was at its Depth then - on its model as the model stands at `at` (round 4F: it rides it).
        // (Until round 4F: `const double *s = owner.surface;`.)
        double s[10];
        surfaceNow(panel, owner, at, world, s);
        const Vec3 on(s[0], s[1], s[2]), out3(s[3], s[4], s[5]), up(s[6], s[7], s[8]); // (until round 4F named `at`)
        const double size = s[9];
        if (!(size > 0.0) || !(out3.length() > 0.5) || !(up.length() > 0.5))
            return false;
        const Vec3 right = up.cross(out3);
        const QPointF mid = QRectF(art).center();
        const Vec3 lifted = on + out3 * (kCardLift * on.length());
        out->u = right * size;
        out->v = up * -size;
        out->origin = lifted - out->u * mid.x() - out->v * mid.y();
        return true;
    }
    if (!(a > 0.0))
        return false; // the horizon has no place to lie or turn in
    const double k = cardMetresPerPixel(a, world), away = world.plane / a;
    if (way == CardWay::LiesFlat) {
        // ON A MODEL'S TOP THAT IT RIDES (round 4F, the user's answer 4 to Figma C4-9): the same spot of that top wherever the
        // model's keys or its folder stand it, turn it or size it - as On a Surface above, its lift off the top the one
        // below (0.1 % of how far it lies). Its model gone or not to be stood: where it was laid, as below.
        if (owner.floorOnModel && !owner.surfaceModel.isEmpty()) {
            double s[10];
            if (surfaceNow(panel, owner, at, world, s)) {
                const Vec3 on(s[0], s[1], s[2]), out3(s[3], s[4], s[5]), up(s[6], s[7], s[8]);
                const double size = s[9];
                if (size > 0.0 && out3.length() > 0.5 && up.length() > 0.5) {
                    const Vec3 right = up.cross(out3);
                    const QPointF mid = QRectF(art).center();
                    const Vec3 lifted = on + out3 * (kCardLift * away);
                    out->u = right * size;
                    out->v = up * -size;
                    out->origin = lifted - out->u * mid.x() - out->v * mid.y();
                    return true;
                }
            }
        }
        // Fallen back about its art's bottom edge, which stays where it stood: on the 3D floor found under it, or at that
        // edge's own height; lifted a hair so its edge never flickers into the floor.
        const double edge = art.y() + art.height();
        const double ground = (owner.floorOnModel ? owner.cardFloor : -(edge - c0.y()) * k) + kCardLift * away;
        out->u = Vec3(k, 0.0, 0.0);
        out->v = Vec3(0.0, 0.0, k);
        out->origin = Vec3(-c0.x() * k, ground, -away - edge * k);
        return true;
    }
    // FACES THE CAMERA: turned about the upright line through its art's middle until it faces the camera's place;
    // upright only (it never leans back).
    const double mid = QRectF(art).center().x();
    const Vec3 pivot((mid - c0.x()) * k, 0.0, -away);
    Vec3 toward(eye.place.x - pivot.x, 0.0, eye.place.z - pivot.z);
    const double l = toward.length();
    toward = l > 1e-9 ? toward * (1.0 / l) : Vec3(0.0, 0.0, 1.0);
    const Vec3 right(toward.z, 0.0, -toward.x);
    out->u = right * k;
    out->v = Vec3(0.0, -k, 0.0);
    out->origin = pivot - out->u * mid + Vec3(0.0, c0.y() * k, 0.0);
    return true;
}

bool planeToTarget(const CardPlane &plane, const CameraState3D &state, const World &world, const QRectF &target,
                   bool cover, QTransform *out)
{
    // As cardToTarget, for any plane: the pixel p is the set point origin + u p.x + v p.y.
    const Turn toEye = cameraTurn(state).conjugated();
    const Vec3 colX = toEye.map(plane.u), colY = toEye.map(plane.v);
    const Vec3 t = toEye.map(plane.origin - state.place);
    const double f = lensPixels(state, world, target, cover);
    const double cx = target.center().x(), cy = target.center().y();
    const double m13 = -colX.z, m23 = -colY.z, m33 = -t.z;
    const double m11 = cx * m13 + f * colX.x, m21 = cx * m23 + f * colY.x, m31 = cx * m33 + f * t.x;
    const double m12 = cy * m13 - f * colX.y, m22 = cy * m23 - f * colY.y, m32 = cy * m33 - f * t.y;
    if (m13 == 0.0 && m23 == 0.0) {
        if (!(m33 > 0.0))
            return false;
        *out = QTransform(m11 / m33, m12 / m33, 0.0, m21 / m33, m22 / m33, 0.0, m31 / m33, m32 / m33, 1.0);
        return true;
    }
    *out = QTransform(m11, m12, m13, m21, m22, m23, m31, m32, m33);
    return true;
}

bool planePassed(const CardPlane &plane, const CameraState3D &state)
{
    return !((state.place - plane.origin).dot(plane.front()) > 1e-9);
}

// --- A drawing seen too near, and its cut edge (round 4C2) --------------------------------------------------------

namespace {

// A card's pixels in the camera's own space: x right, y up, `z` the distance in front of it along the line of sight.
// (The horizon's: the way they lie in, one picture plane away - no distance of its own.)
struct CardInEye
{
    CardInEye(double depth, const CameraState3D &state, const World &world, const QPointF &stageCentre)
        : a(depth), place(state.place), toEye(cameraTurn(state).conjugated()), world(world), c0(stageCentre)
    {
        // The frame at 1 m in front of the camera, from its middle.
        halfW = state.lens > 0.0 ? kFrameWidth3DMm / state.lens / 2.0 : 0.0;
        halfH = world.frame.width() > 0.0 ? halfW * world.frame.height() / world.frame.width() : 0.0;
    }
    Vec3 at(const QPointF &p) const
    {
        const Vec3 e = toEye.map(a > 0.0 ? cardPoint(a, p, world, c0) - place : cardWay(p, world, c0));
        return Vec3(e.x, e.y, -e.z);
    }
    // How far inside the frame's four sides and the near cut a point is (each below 0: outside), `w` and `h` the
    // frame's halves asked for.
    static void insides(const Vec3 &e, double w, double h, double out[5])
    {
        out[0] = e.z - kCardNearClip;
        out[1] = w * e.z - e.x;
        out[2] = w * e.z + e.x;
        out[3] = h * e.z - e.y;
        out[4] = h * e.z + e.y;
    }
    double a = 1.0;
    Vec3 place;
    Turn toEye;
    const World &world;
    QPointF c0;
    double halfW = 0.0, halfH = 0.0;
};

// Whether the panel's layer is a card that is drawn at `at`, and not passed.
bool cardShown(const Panel &panel, const Layer &layer, double at, const CameraState3D &state, const World &world)
{
    return !layer.is3D() && layer.type != QLatin1String("background") && layer.type != QLatin1String("group")
        && panel.layerDrawn(layer) && panel.layerOpacityAt(layer, at) > 0.0
        && !cardPassed(panel.depthInSet(layer, at), state, world);
}

} // namespace

double drawingTimes(const Panel &panel, const Layer &layer, double at, const CameraState3D &state, const World &world)
{
    if (!cardShown(panel, layer, at, state, world) || !(world.lens > 0.0))
        return 0.0;
    const QRect box = artBoxOf(layer.pixelsOf(panel.drawingAtPlace(layer, at)));
    if (box.isEmpty())
        return 0.0;
    const double a = panel.depthInSet(layer, at);
    const CardInEye card(a, state, world, panel.stage().frameCentre());
    const QTransform motion = panel.motionAt(layer, at, true);
    // What of its art's box is in the frame: the box's corners, cut by the near side and the frame's four.
    QVector<Vec3> shown;
    for (const QPointF &corner : {QPointF(box.left(), box.top()), QPointF(box.left() + box.width(), box.top()),
                                  QPointF(box.left() + box.width(), box.top() + box.height()),
                                  QPointF(box.left(), box.top() + box.height())})
        shown.append(card.at(motion.map(corner)));
    for (int side = 0; side < 5 && !shown.isEmpty(); ++side) {
        QVector<Vec3> cut;
        for (int i = 0; i < shown.size(); ++i) {
            const Vec3 &p = shown.at(i), &q = shown.at((i + 1) % shown.size());
            double ip[5], iq[5];
            CardInEye::insides(p, card.halfW, card.halfH, ip);
            CardInEye::insides(q, card.halfW, card.halfH, iq);
            if (ip[side] >= 0.0)
                cut.append(p);
            if ((ip[side] >= 0.0) != (iq[side] >= 0.0))
                cut.append(p + (q - p) * (ip[side] / (ip[side] - iq[side])));
        }
        shown = cut;
    }
    if (shown.size() < 3)
        return 0.0;
    const double lensTimes = state.lens == world.lens ? 1.0 : state.lens / world.lens;
    if (!(a > 0.0))
        return lensTimes;
    double nearest = shown.first().z;
    for (const Vec3 &e : std::as_const(shown))
        nearest = qMin(nearest, e.z);
    const double from = world.plane / a;
    return from / qMax(nearest, state.place.z + from) * lensTimes;
}

SoftDrawing softestDrawing(const Panel &panel, double at, const CameraState3D &state, const World &world)
{
    SoftDrawing softest;
    for (const Layer &layer : panel.layers) {
        const double times = drawingTimes(panel, layer, at, state, world);
        if (times > 0.0 && times >= softest.times - 1e-9) {
            softest.times = qMax(softest.times, times);
            softest.name = layer.name;
        }
    }
    return softest;
}

bool cardLineShows(const Panel &panel, int index, double at, const QPointF &from, const QPointF &to,
                   const CameraState3D &state, const World &world, const QPointF &stageCentre)
{
    if (index < 0 || index >= panel.layers.size() || !cardShown(panel, panel.layers.at(index), at, state, world))
        return false;
    const Layer &layer = panel.layers.at(index);
    const CardInEye card(panel.depthInSet(layer, at), state, world, stageCentre);
    if (!(card.halfW > 0.0) || !(card.halfH > 0.0))
        return false;
    const QTransform motion = panel.motionAt(layer, at, true);
    const Vec3 p = card.at(motion.map(from)), q = card.at(motion.map(to));
    // The part of it half a frame pixel or more inside the frame.
    const double w = card.halfW * (1.0 - 1.0 / world.frame.width()), h = card.halfH * (1.0 - 1.0 / world.frame.height());
    double ip[5], iq[5], begin = 0.0, end = 1.0;
    CardInEye::insides(p, w, h, ip);
    CardInEye::insides(q, w, h, iq);
    for (int side = 0; side < 5; ++side) {
        if (ip[side] < 0.0 && iq[side] < 0.0)
            return false;
        if (ip[side] < 0.0)
            begin = qMax(begin, ip[side] / (ip[side] - iq[side]));
        else if (iq[side] < 0.0)
            end = qMin(end, ip[side] / (ip[side] - iq[side]));
    }
    if (!(end - begin > 1e-9))
        return false;
    // A SOLID 3D MODEL ABOVE IT IN THE LIST hides what is behind it on the picture (Layer Order): asked at points along
    // what shows, the first that nothing covers ends it.
    QVector<Layer> models; // (where their keys stand them at `at`)
    for (int i = index + 1; i < panel.layers.size(); ++i) {
        const Layer &above = panel.layers.at(i);
        ModelPlacement stands;
        Layer there;
        if (above.is3D() && panel.layerDrawn(above) && panel.layerOpacityAt(above, at) > 0.999 && g_modelEyes.meets
            && standsAt(panel, above, at, world, &stands))
            models.append(standing(panel, above, at, &there));
    }
    if (models.isEmpty())
        return true;
    const Turn looks = cameraTurn(state);
    constexpr int kPoints = 9;
    for (int k = 0; k < kPoints; ++k) {
        const Vec3 e = p + (q - p) * (begin + (end - begin) * (k + 0.5) / kPoints);
        const Vec3 way = looks.map(Vec3(e.x / e.z, e.y / e.z, -1.0));
        bool covered = false;
        double along = 0.0;
        Vec3 on, half;
        for (const Layer &model : std::as_const(models))
            covered = covered || g_modelEyes.meets(model, world, state.place, way, &along, &on, &half);
        if (!covered)
            return true;
    }
    return false;
}

bool frameOnCard(const Panel &panel, const Layer &layer, double at, const CameraState3D &state, const World &world,
                 const QPointF &stageCentre, QRectF *reach)
{
    const double a = panel.depthInSet(layer, at), m = world.metresPerPixel();
    bool undone = false;
    const QTransform back = panel.motionAt(layer, at, true).inverted(&undone);
    if (!undone || !(m > 0.0) || !(state.lens > 0.0))
        return false;
    const double w = kFrameWidth3DMm / state.lens / 2.0, h = w * world.frame.height() / world.frame.width();
    const Turn looks = cameraTurn(state);
    double left = 0.0, top = 0.0, right = 0.0, bottom = 0.0;
    bool first = true;
    for (const QPointF &corner : {QPointF(-w, h), QPointF(w, h), QPointF(w, -h), QPointF(-w, -h)}) {
        const Vec3 way = looks.map(Vec3(corner.x(), corner.y(), -1.0));
        if (!(way.z < -1e-9))
            return false; // level with the card, or away from it
        const double along = a > 0.0 ? (-world.plane / a - state.place.z) / way.z : 1.0;
        if (!(along > 0.0))
            return false;
        // The card's pixel there (cardPoint and cardWay undone), then the drawing's own.
        const Vec3 there = a > 0.0 ? state.place + way * along : way * (world.plane / -way.z);
        const QPointF p = back.map(stageCentre + QPointF(there.x, -there.y) * ((a > 0.0 ? a : 1.0) / m));
        left = first ? p.x() : qMin(left, p.x());
        right = first ? p.x() : qMax(right, p.x());
        top = first ? p.y() : qMin(top, p.y());
        bottom = first ? p.y() : qMax(bottom, p.y());
        first = false;
    }
    *reach = QRectF(QPointF(left, top), QPointF(right, bottom));
    return true;
}

ModelPlacement placementFromPhase3(double orbit, double tilt, double roll, double lens, double distance, double x,
                                   double y, double scale, const Vec3 &modelCentre, const World &world)
{
    // Phase 3's eye (View3D.h, eyeMatrix): the model's point q is seen at Rz(roll) Rx(tilt) Ry(-orbit) (q - centre)
    // + (0, 0, -distance). The base camera is that eye, so the model stands turned by that turn, its centre that far in
    // front - nearer by its scale, and for its centre's size at the world's lens.
    ModelPlacement p;
    p.modelCentre = modelCentre;
    p.turn = Turn::about(Vec3(0.0, 0.0, 1.0), roll) * Turn::about(Vec3(1.0, 0.0, 0.0), tilt)
        * Turn::about(Vec3(0.0, 1.0, 0.0), -orbit);
    const double s = scale > 0.0 ? scale : 1.0;
    const double away = distance / s * (lens > 0.0 ? world.lens / lens : 1.0);
    // The offset (frame px, y down) moves the centre across at that distance: f px of the frame are `away` metres.
    const double f = world.frame.width() * world.lens / kFrameWidth3DMm;
    p.centre = Vec3(x / f * away, -y / f * away, -away);
    return p;
}

ModelPlacement modelPlacement(const Layer &layer, double distance, const Vec3 &modelCentre, const World &world)
{
    const Layer::Model3D &m = layer.model;
    ModelPlacement p = placementFromPhase3(m.orbit, m.tilt, m.roll, m.lens, distance, m.x, m.y, m.scale, modelCentre, world);
    if (m.setFar > 0.0)
        p.centre = p.centre * m.setFar; // along its ray: the base camera stands at the set's origin
    if (m.setSize > 0.0)
        p.scale *= m.setSize;
    return p;
}

} // namespace shotcam

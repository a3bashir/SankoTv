#include "camera/Camera3D.h"

#include "camera/ShotCamera.h"
#include "StoryboardModel.h"

#include <QtMath>

#include <algorithm>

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

} // namespace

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
    struct Live
    {
        double frame;
        const CameraKey3D *key;
    };
    QVector<Live> live;
    live.reserve(camera.keys.size());
    for (const CameraKey3D &k : camera.keys) {
        const double f = keyFrame(scene, k.timing, fps, filmStart);
        if (f >= 0.0)
            live.append({f, &k});
    }
    if (live.isEmpty()) {
        CameraState3D base;
        base.lens = camera.world.lens;
        return base;
    }
    // The 2D evaluation's own order and ends (ShotCamera.cpp, evaluate).
    std::stable_sort(live.begin(), live.end(), [](const Live &a, const Live &b) {
        if (a.frame != b.frame)
            return a.frame < b.frame;
        return !a.key->timing.pinned && b.key->timing.pinned;
    });
    if (sceneFrame <= live.first().frame) {
        int j = 0;
        while (j + 1 < live.size() && live.at(j + 1).frame == live.first().frame)
            ++j;
        return live.at(j).key->state;
    }
    if (sceneFrame >= live.last().frame)
        return live.last().key->state;
    int i = live.size() - 2;
    while (i > 0 && live.at(i).frame > sceneFrame)
        --i;
    const Live &a = live.at(i);
    const Live &b = live.at(i + 1);
    const double span = b.frame - a.frame;
    if (span <= 0.0)
        return b.key->state;
    const double w = ease(a.key->timing.ease, (sceneFrame - a.frame) / span);
    const CameraState3D &sa = a.key->state;
    const CameraState3D &sb = b.key->state;
    CameraState3D s;
    // THE SLIDE in a straight line; THE TRAVEL TOWARDS THE PICTURE PLANE on a ratio scale (F1): the distance to the
    // plane is what the 2D zoom divides, so its log in a straight line is the 2D zoom's log curve.
    s.place.x = sa.place.x + (sb.place.x - sa.place.x) * w;
    s.place.y = sa.place.y + (sb.place.y - sa.place.y) * w;
    const double planeA = camera.world.plane + sa.place.z, planeB = camera.world.plane + sb.place.z;
    if (sa.place.z == sb.place.z)
        s.place.z = sa.place.z;
    else if (planeA > 0.0 && planeB > 0.0)
        s.place.z = std::exp(std::log(planeA) + (std::log(planeB) - std::log(planeA)) * w) - camera.world.plane;
    else
        s.place.z = sa.place.z + (sb.place.z - sa.place.z) * w;
    // THE ROLL as typed (F2).
    s.roll = sa.roll + (sb.roll - sa.roll) * w;
    // THE LENS on a ratio scale.
    s.lens = sa.lens == sb.lens ? sa.lens : std::exp(std::log(sa.lens) + (std::log(sb.lens) - std::log(sa.lens)) * w);
    // THE AIM: both keys aimed straight ahead stay so (exactly: the 2D camera's case); a target on both keys is
    // followed; anything else turns the shortest way.
    if (sa.hasTarget && sb.hasTarget) {
        s.hasTarget = true;
        s.target = sa.target + (sb.target - sa.target) * w;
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

CameraState3D evaluateScene3D(const Scene &scene, double sceneFrame, int fps, int filmStart)
{
    SceneCamera3D camera;
    camera.on = scene.camera.is3D;
    camera.world = sceneWorld(scene);
    if (scene.camera.is3D) {
        camera.keys.reserve(scene.camera.keys.size());
        for (const CameraKey &key : scene.camera.keys)
            camera.keys.append(CameraKey3D{key, key.state3D});
    }
    return evaluate3D(scene, camera, sceneFrame, fps, filmStart);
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
    return s;
}

CameraState3D pushedCamera(const CameraState3D &start, const World &world, double zoom)
{
    CameraState3D s = start;
    const double from = planeDistance(start, world);
    const double to = world.plane / qBound(kMinZoom, zoom, kMaxZoom);
    const Vec3 ahead = cameraTurn(start).map(Vec3(0.0, 0.0, -1.0));
    s.place = start.place + ahead * (from - to);
    return s;
}

void setKeyState(CameraKey &key, const CameraState &state)
{
    key.state = state;
    if (state.view3D) {
        key.state3D = state.view3D->camera;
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

QStringList passedCards(const Panel &panel, const CameraState3D &state, const World &world)
{
    QStringList names;
    for (const Layer &layer : panel.layers)
        if (panel.layerDrawn(layer) && !layer.is3D() && layer.type != QLatin1String("background")
            && cardPassed(panel.effectiveParallax(layer), state, world))
            names.append(layer.name);
    return names;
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

} // namespace shotcam

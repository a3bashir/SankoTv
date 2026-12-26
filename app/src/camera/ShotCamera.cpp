#include "camera/ShotCamera.h"

#include "camera/Camera3D.h"
#include "StoryboardModel.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QMutex>
#include <QMutexLocker>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QSet>
#include <QThread>
#include <QThreadPool>
#include <QWaitCondition>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

namespace shotcam {

CameraState neutral(const QSize &canvas)
{
    CameraState s;
    s.cx = canvas.width() / 2.0;
    s.cy = canvas.height() / 2.0;
    s.zoom = 1.0;
    s.rotation = 0.0;
    return s;
}

namespace {
// The 2D framing alone (a 3D scene's frame that its 2D framing draws exactly is that framing to every 2D path).
bool same2D(const CameraState &a, const CameraState &b)
{
    return a.cx == b.cx && a.cy == b.cy && a.zoom == b.zoom && a.rotation == b.rotation;
}
Draw3D g_draw3D = nullptr;
} // namespace

bool needs3D(const CameraState &state)
{
    return state.view3D && !state.view3D->exact2D;
}

void setDraw3D(Draw3D draw)
{
    g_draw3D = draw;
}

bool hasDraw3D()
{
    return g_draw3D != nullptr;
}

namespace {
Hidden3D g_hidden3D = nullptr; // round 4E1b
} // namespace

void setHidden3D(Hidden3D hidden)
{
    g_hidden3D = hidden;
}

QHash<int, QImage> hidden3D(const Panel &panel, const Stage &stage, const View3D &view, const QSize &out,
                            const QRectF &frame)
{
    return g_hidden3D ? g_hidden3D(panel, stage, view, out, frame) : QHash<int, QImage>();
}

bool isNeutral(const CameraState &state, const QSize &canvas)
{
    if (needs3D(state) && g_draw3D)
        return false;
    return same2D(state, neutral(canvas));
}

CameraState neutral(const Stage &stage)
{
    CameraState s;
    s.cx = stage.frameCentre().x();
    s.cy = stage.frameCentre().y();
    s.zoom = 1.0;
    s.rotation = 0.0;
    return s;
}

bool isNeutral(const CameraState &state, const Stage &stage)
{
    if (needs3D(state) && g_draw3D)
        return false;
    return same2D(state, neutral(stage));
}

bool takesOldPath(const CameraState &state, const Stage &stage)
{
    return !stage.hasMargin() && isNeutral(state, stage.canvas);
}

Stage panelStage(const Panel &panel, const QSize &projectMargin)
{
    return panel.ownMargin ? panel.stage() : stageWithMargin(panel.canvasSize(), projectMargin);
}

namespace {
// THE CUT EDGE of a drawing that reaches the edge of its stage (round 4C2): the line its art ends on there, in its own
// stage px - as long as its ink along that side, and as far out as what it keeps past the stage (`kept`: where the
// shot draws that).
struct CutEdge
{
    int side = 0; // 0 left, 1 top, 2 right, 3 bottom
    QPointF from, to;
};
QVector<CutEdge> cutEdgesOf(const Layer &layer, bool kept); // below, with the depth edges

// A 3D scene's (round 4C2; ShotCamera.h): frame by frame, each drawing that reaches its stage's edge.
ArtExit artExit3D(const Scene &scene, int panelIndex, int fps, int filmStart, const Stage &stage)
{
    ArtExit out;
    const Panel &panel = *scene.panels.at(panelIndex);
    const double W = stage.canvas.width(), H = stage.canvas.height();
    const QPointF centre = stage.frameCentre();
    double need[4] = {0.0, 0.0, 0.0, 0.0}; // left, top, right, bottom: as QMargins has them
    const int frames = panelFrames(panel, fps);
    for (int f = 0; f < frames; ++f) {
        const CameraState s = evaluateAtPanel(scene, panelIndex, f, fps, filmStart);
        if (!s.view3D)
            continue;
        const CameraState3D &camera = s.view3D->camera;
        const World &world = s.view3D->world;
        const double at = panelAt(f, frames);
        // Aimed straight ahead, the shot draws a still drawing on the picture plane as the 2D camera does: without what
        // it keeps past the stage (paintLayers) - so there the stage is where it ends. Not in a scene whose camera turns
        // anywhere: all its frames show what the drawings keep (round 4D2, View3D::keepsArt).
        CameraState flat;
        double lensTimes = 1.0;
        const bool straight = !s.view3D->keepsArt && to2D(camera, world, &flat, &lensTimes);
        bool off = false;
        for (int i = 0; i < panel.layers.size(); ++i) {
            const Layer &stored = panel.layers.at(i);
            if (stored.is3D() || !panel.layerDrawn(stored) || stored.type == QLatin1String("background")
                || stored.type == QLatin1String("group"))
                continue;
            const bool kept = !straight || panel.depthInSet(stored, at) != 1.0
                || !panel.motionAt(stored, at, true).isIdentity();
            const QVector<CutEdge> edges = cutEdgesOf(panel.layerHasRun(stored)
                                                          ? stored.asDrawing(panel.drawingAtPlace(stored, at)) : stored, kept);
            bool shows = false;
            for (const CutEdge &edge : edges)
                shows = shows || cardLineShows(panel, i, at, edge.from, edge.to, camera, world, centre);
            if (!shows)
                continue;
            off = true;
            QRectF reach;
            if (!frameOnCard(panel, stored, at, camera, world, centre, &reach)) {
                out.tooFar = true;
                continue;
            }
            // Every side it reaches: a margin given and drawn on at one side shows the next one's edge.
            const double past[4] = {-reach.left(), -reach.top(), reach.right() - W, reach.bottom() - H};
            for (const CutEdge &edge : edges)
                need[edge.side] = qMax(need[edge.side], past[edge.side]);
        }
        if (!off)
            continue;
        ++out.frames;
        if (out.first < 0)
            out.first = f;
        out.last = f;
    }
    // A turned camera's frame may reach further along the drawing than any stage can.
    if (stage.frame.width() + need[0] + need[2] > kMaxStageSide || stage.frame.height() + need[1] + need[3] > kMaxStageSide)
        out.tooFar = out.tooFar || sceneCameraTurns(scene);
    if (out.tooFar)
        return out;
    auto px = [](double v) { return v < 1e-6 ? 0 : int(std::ceil(qMin(v, 1e6) - 1e-6)); };
    out.grow = QMargins(px(need[0]), px(need[1]), px(need[2]), px(need[3]));
    return out;
}
} // namespace

ArtExit artExit(const Scene &scene, int panelIndex, int fps, int filmStart, const Stage &stage)
{
    ArtExit out;
    if (panelIndex < 0 || panelIndex >= scene.panels.size() || !scene.panels.at(panelIndex)
        || stage.canvas.isEmpty() || liveKeyCount(scene, fps, filmStart) == 0)
        return out;
    if (scene.camera.is3D)
        return artExit3D(scene, panelIndex, fps, filmStart, stage);
    const Panel &panel = *scene.panels.at(panelIndex);
    const QVector<DepthEdge> edges = depthEdges(panel);
    const double W = stage.canvas.width(), H = stage.canvas.height();
    double needL = 0.0, needT = 0.0, needR = 0.0, needB = 0.0;
    const int frames = panelFrames(panel, fps);
    for (int f = 0; f < frames; ++f) {
        const CameraState s = evaluateAtPanel(scene, panelIndex, f, fps, filmStart);
        const QRectF box = frameQuad(s, stage).boundingRect();
        double l = qMax(0.0, -box.left()), t = qMax(0.0, -box.top());
        double r = qMax(0.0, box.right() - W), b = qMax(0.0, box.bottom() - H);
        // A depth layer reaching the edge holds the frame in further (2C): what the
        // stage's clamp with the layers moves it by, beyond the stage's own.
        if (!edges.isEmpty()) {
            const CameraState held = clampInside(s, stage, edges);
            const CameraState plain = clampInside(s, stage);
            const double dx = held.cx - plain.cx, dy = held.cy - plain.cy;
            if (dx > 0.5)
                l += dx;
            else if (dx < -0.5)
                r += -dx;
            if (dy > 0.5)
                t += dy;
            else if (dy < -0.5)
                b += -dy;
        }
        if (l < 0.5 && t < 0.5 && r < 0.5 && b < 0.5)
            continue;
        ++out.frames;
        if (out.first < 0)
            out.first = f;
        out.last = f;
        needL = qMax(needL, l);
        needT = qMax(needT, t);
        needR = qMax(needR, r);
        needB = qMax(needB, b);
    }
    auto px = [](double v) { return v < 0.5 ? 0 : int(std::ceil(v - 1e-9)); };
    out.grow = QMargins(px(needL), px(needT), px(needR), px(needB));
    return out;
}

CameraState toPanelSpace(const Panel &panel, const CameraState &state)
{
    CameraState s = state;
    s.cx += panel.keyShift.x();
    s.cy += panel.keyShift.y();
    return s;
}

CameraState toCameraSpace(const Panel &panel, const CameraState &state)
{
    CameraState s = state;
    s.cx -= panel.keyShift.x();
    s.cy -= panel.keyShift.y();
    return s;
}

double ease(Ease e, double u)
{
    return easeCurve(e, u); // the one curve, a layer's keys' too (CameraModel.h, batch I-1)
}

QString easeName(Ease e)
{
    switch (e) {
    case Ease::Linear:
        return QStringLiteral("linear");
    case Ease::EaseIn:
        return QStringLiteral("easeIn");
    case Ease::EaseOut:
        return QStringLiteral("easeOut");
    case Ease::EaseInOut:
        return QStringLiteral("easeInOut");
    case Ease::Hold:
        return QStringLiteral("hold");
    }
    return QStringLiteral("easeInOut");
}

QString easeLabel(Ease e)
{
    switch (e) {
    case Ease::Linear: return QStringLiteral("Linear");
    case Ease::EaseIn: return QStringLiteral("Ease In");
    case Ease::EaseOut: return QStringLiteral("Ease Out");
    case Ease::EaseInOut: return QStringLiteral("Ease In/Out");
    case Ease::Hold: return QStringLiteral("Hold");
    }
    return QString();
}

Ease easeFromName(const QString &name, bool *known)
{
    const Ease all[] = {Ease::Linear, Ease::EaseIn, Ease::EaseOut,
                        Ease::EaseInOut, Ease::Hold};
    for (Ease e : all)
        if (name == easeName(e)) {
            if (known)
                *known = true;
            return e;
        }
    if (known)
        *known = false;
    return Ease::EaseInOut;
}

int frameInPanelFromMs(qint64 ms, int fps)
{
    // IN WHOLE NUMBERS (round 4G; the user's answer of 2026-12-25: "The 60
    // fps fault (frame 63's 1050 ms read back as frame 62): fix it now in
    // 4G"). Until 4G this was AnimaticTimeline::playheadFrame's expression,
    //   static_cast<int>(ms / (1000.0 / qMax(1, fps)))
    // and a frame that begins on a whole millisecond could be read as the
    // frame before it: a double holds 1000.0 / 60 only nearly, and
    // 1050 / 16.666... came to 62.99999999999999. Counted over an hour:
    // 22847 such milliseconds at 60 fps, 11423 at 30, none at 24 or 25 -
    // so at 30 and 60 fps the playhead could not be put on frame 63 (or
    // 123, 126, 246 ...), and Right stopped at frame 62.
    // ms x fps / 1000 in whole numbers is the frame, exactly, at every
    // rate; the timeline's playhead and the timecode ask here too.
    return int(ms * qint64(qMax(1, fps)) / 1000);
}

int msForFrameInPanel(int frame, int fps)
{
    // The first whole millisecond inside the frame: frameInPanelFromMs of
    // it gives the frame back, and of the millisecond before it the frame
    // before. In whole numbers too (round 4G); until then
    //   int(std::ceil(frame * (1000.0 / qMax(1, fps))))
    // which at 30 and 60 fps could name the millisecond after it (frame
    // 15 at 30 fps: 501, not 500).
    const qint64 rate = qMax(1, fps);
    const qint64 n = qint64(frame) * 1000;
    return int(n >= 0 ? (n + rate - 1) / rate : -((-n) / rate));
}

int framesAtRate(int frames, int fromFps, int toFps)
{
    frames = qMax(1, frames);
    fromFps = qMax(1, fromFps);
    toFps = qMax(1, toFps);
    if (fromFps == toFps)
        return frames;
    // Integers only: frames * to / from, to the nearest frame, a half up.
    const qint64 twice = qint64(frames) * toFps * 2 + fromFps;
    return int(qMax<qint64>(1, twice / (2 * qint64(fromFps))));
}

int panelFrames(const Panel &panel, int fps)
{
    return framesAtRate(panel.frames, panel.rate, fps);
}

QString lengthText(int frames, int fps)
{
    fps = qMax(1, fps);
    frames = qMax(0, frames);
    const int s = frames / fps, f = frames % fps;
    if (s == 0)
        return QStringLiteral("%1f").arg(f);
    if (f == 0)
        return QStringLiteral("%1s").arg(s);
    return QStringLiteral("%1s %2f").arg(s).arg(f);
}

QString framesText(int frames)
{
    return QStringLiteral("%1f").arg(frames);
}

int panelStartFrame(const Scene &scene, int panelIndex, int fps)
{
    int frames = 0;
    for (int i = 0; i < panelIndex && i < scene.panels.size(); ++i)
        frames += panelFrames(*scene.panels.at(i), fps);
    return frames;
}

int panelIndexOfUid(const Scene &scene, quint64 uid)
{
    for (int i = 0; i < scene.panels.size(); ++i)
        if (scene.panels.at(i) && scene.panels.at(i)->uid.value() == uid)
            return i;
    return -1;
}

int sceneFrameCount(const Scene &scene, int fps)
{
    int frames = 0;
    for (const Panel *panel : scene.panels)
        if (panel)
            frames += panelFrames(*panel, fps);
    return frames;
}

double keyFilmFrame(const CameraKey &key, int fps)
{
    const double f = key.time * fps;
    const double whole = std::round(f);
    return qAbs(f - whole) < 1e-6 ? whole : f;
}

// Stranded (Phase 2E, D17): a pinned key outside the scene's span. The
// scene's end frame itself counts as inside, as an anchored key at a
// panel's end (at = 1) does.
bool pinnedOutside(const CameraKey &key, int fps, int filmStart, int frameCount)
{
    const double f = keyFilmFrame(key, fps) - filmStart;
    return f < 0.0 || f > frameCount;
}

double keyFrame(const Scene &scene, const CameraKey &key, int fps, int filmStart)
{
    if (key.pinned) {
        if (pinnedOutside(key, fps, filmStart, sceneFrameCount(scene, fps)))
            return -1.0;
        return keyFilmFrame(key, fps) - filmStart;
    }
    const int index = panelIndexOfUid(scene, key.panelUid);
    if (index < 0)
        return -1.0;
    return panelStartFrame(scene, index, fps)
        + key.at * panelFrames(*scene.panels.at(index), fps);
}

QVector<CameraKey> keysKeepingFrames(const Scene &scene, int fps, const QVector<PanelSpan> &after)
{
    return keysKeepingFrames(scene, scene.camera.keys, fps, after);
}

QVector<CameraKey> keysKeepingFrames(const Scene &scene, const QVector<CameraKey> &keys, int fps,
                                     const QVector<PanelSpan> &after)
{
    QVector<CameraKey> out = keys;
    if (after.isEmpty())
        return out;
    QVector<int> starts;
    int total = 0;
    for (const PanelSpan &p : after) {
        starts.append(total);
        total += qMax(1, p.frames);
    }
    for (CameraKey &key : out) {
        if (key.pinned)
            continue;
        const double f = keyFrame(scene, key, fps); // where it is now
        if (f < 0.0)
            continue; // inert: its panel is not in the scene
        int target = -1;
        for (int i = 0; i < after.size() && target < 0; ++i) // its own panel, if it still holds f
            if (after.at(i).uid == key.panelUid && f >= starts.at(i) - 1e-9
                && f <= starts.at(i) + qMax(1, after.at(i).frames) + 1e-9)
                target = i;
        for (int i = 0; i < after.size() && target < 0; ++i) // else the panel that does
            if (f < starts.at(i) + qMax(1, after.at(i).frames) || i == after.size() - 1)
                target = i;
        const PanelSpan &p = after.at(target);
        key.panelUid = p.uid;
        key.at = qBound(0.0, (f - starts.at(target)) / double(qMax(1, p.frames)), 1.0);
    }
    return out;
}

bool isStranded(const Scene &scene, const CameraKey &key, int fps, int filmStart)
{
    return key.pinned && keyFrame(scene, key, fps, filmStart) < 0.0;
}

int strandedCount(const Scene &scene, int fps, int filmStart)
{
    int n = 0;
    for (const CameraKey &key : scene.camera.keys)
        if (isStranded(scene, key, fps, filmStart))
            ++n;
    return n;
}

int liveKeyCount(const Scene &scene, int fps, int filmStart)
{
    int n = 0;
    for (const CameraKey &key : scene.camera.keys)
        if (keyFrame(scene, key, fps, filmStart) >= 0.0)
            ++n;
    return n;
}

CameraKey makePinnedKey(double filmFrame, int fps, const CameraState &state, Ease e)
{
    CameraKey key;
    key.pinned = true;
    key.time = filmFrame / qMax(1, fps);
    key.ease = e;
    setKeyState(key, state); // an evaluated 3D scene's camera (round 4B): its 3D framing is the key's
    return key;
}

CameraKey makePinnedKeyLike(double filmFrame, int fps, const CameraKey &like)
{
    CameraKey key = makePinnedKey(filmFrame, fps, like.state, like.ease);
    key.state3D = like.state3D;
    key.orbit = like.orbit; // the move that starts at it, as its ease (round 4C)
    key.pivot = like.pivot;
    key.path = like.path; // (round 4D)
    return key;
}

CameraKey makeKeyLike(const Scene &scene, int panelIndex, int frameInPanel, int fps, const CameraKey &like)
{
    CameraKey key = makeKey(scene, panelIndex, frameInPanel, fps, like.state, like.ease);
    key.state3D = like.state3D;
    key.orbit = like.orbit; // the move that starts at it, as its ease (round 4C)
    key.pivot = like.pivot;
    key.path = like.path; // (round 4D)
    return key;
}

void keepOrbit(const Scene &scene, double sceneFrame, int fps, int filmStart, CameraKey *key)
{
    const int at = segmentKeyIndex(scene, sceneFrame, fps, filmStart);
    if (!key || at < 0 || scene.camera.keys.at(at).orbit == 0.0)
        return;
    const double from = keyFrame(scene, scene.camera.keys.at(at), fps, filmStart);
    for (const CameraKey &next : scene.camera.keys)
        if (keyFrame(scene, next, fps, filmStart) > qMax(from, sceneFrame) + 0.5) { // the orbit goes on past it
            key->orbit = scene.camera.keys.at(at).orbit;
            key->pivot = scene.camera.keys.at(at).pivot;
            return;
        }
}

QString strandingText(int strandedBefore, int strandedAfter, int sceneNumber)
{
    if (strandedAfter == strandedBefore)
        return QString();
    const int n = qAbs(strandedAfter - strandedBefore);
    const QString keys = n == 1 ? QStringLiteral("1 pinned camera key")
                                : QStringLiteral("%1 pinned camera keys").arg(n);
    return strandedAfter > strandedBefore
        ? QStringLiteral(" (%1 now outside scene %2)").arg(keys).arg(sceneNumber)
        : QStringLiteral(" (%1 back inside scene %2)").arg(keys).arg(sceneNumber);
}

int liveKeysOnPanel(const Scene &scene, const Panel *panel)
{
    if (!panel || panelIndexOfUid(scene, panel->uid.value()) < 0)
        return 0;
    int n = 0;
    for (const CameraKey &key : scene.camera.keys)
        if (key.panelUid == panel->uid.value())
            ++n;
    return n;
}

CameraKey makeKey(const Scene &scene, int panelIndex, int frameInPanel,
                  int fps, const CameraState &state, Ease e)
{
    CameraKey key;
    key.ease = e;
    setKeyState(key, state); // an evaluated 3D scene's camera (round 4B): its 3D framing is the key's
    if (panelIndex < 0 || panelIndex >= scene.panels.size())
        return key;
    const Panel *panel = scene.panels.at(panelIndex);
    const int frames = panelFrames(*panel, fps);
    key.panelUid = panel->uid.value();
    key.at = qBound(0.0, double(qBound(0, frameInPanel, frames)) / frames, 1.0);
    return key;
}

CameraState evaluate(const Scene &scene, double sceneFrame, int fps,
                     const QSize &canvas, int filmStart)
{
    if (scene.camera.is3D) {
        // A 3D SCENE (round 4B): its 3D camera, beside the nearest 2D framing (keys' space).
        auto view = std::make_shared<View3D>();
        view->world = sceneWorld(scene);
        view->camera = evaluateScene3D(scene, sceneFrame, fps, filmStart);
        view->keepsArt = sceneCameraTurns(scene); // (round 4D2: one of its keys turns, tilts or looks at something)
        view->depthTested = scene.camera.depthTested; // its drawings behind the 3D objects nearer the camera (round 4E)
        CameraState s = nearest2D(view->camera, view->world);
        s.view3D = view;
        return s;
    }
    struct Live
    {
        double frame;
        int order;
        const CameraKey *key;
    };
    QVector<Live> live;
    live.reserve(scene.camera.keys.size());
    for (int i = 0; i < scene.camera.keys.size(); ++i) {
        const double f = keyFrame(scene, scene.camera.keys.at(i), fps, filmStart);
        if (f >= 0.0)
            live.append({f, i, &scene.camera.keys.at(i)});
    }
    if (live.isEmpty())
        return neutral(canvas);
    // By frame; at one frame the anchored key first, the pinned after (Phase
    // 2E: they can only meet through a retime, and the pinned one's framing
    // shows from that frame).
    std::stable_sort(live.begin(), live.end(), [](const Live &a, const Live &b) {
        if (a.frame != b.frame)
            return a.frame < b.frame;
        return !a.key->pinned && b.key->pinned;
    });
    if (sceneFrame <= live.first().frame) {
        // Before the first key, its framing - and AT the first frame, the
        // last key on that frame: a pinned key that met the anchored one
        // there sorts after it (above) and shows from that frame. One key
        // on the frame, the path every project took before 2E.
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
    const double w = ease(a.key->ease, (sceneFrame - a.frame) / span);
    const CameraState &sa = a.key->state;
    const CameraState &sb = b.key->state;
    CameraState s;
    s.cx = sa.cx + (sb.cx - sa.cx) * w;
    s.cy = sa.cy + (sb.cy - sa.cy) * w;
    s.rotation = sa.rotation + (sb.rotation - sa.rotation) * w;
    s.zoom = sa.zoom == sb.zoom
        ? sa.zoom
        : std::exp(std::log(sa.zoom) + (std::log(sb.zoom) - std::log(sa.zoom)) * w);
    return s;
}

CameraState evaluateAtPanel(const Scene &scene, int panelIndex,
                            int frameInPanel, int fps, int filmStart)
{
    if (panelIndex < 0 || panelIndex >= scene.panels.size()
        || !scene.panels.at(panelIndex))
        return CameraState();
    // Evaluated in the keys' one space, so a move across panels of different
    // stages stays smooth (batch 6c), then read on this panel's stage.
    const Panel &panel = *scene.panels.at(panelIndex);
    const QSize canvas = panel.cameraCanvas();
    if (scene.camera.isEmpty())
        return toPanelSpace(panel, neutral(canvas));
    CameraState s = toPanelSpace(panel, evaluate(scene, panelStartFrame(scene, panelIndex, fps) + frameInPanel,
                                                 fps, canvas, filmStart));
    if (s.view3D) {
        // WHETHER THE 2D FRAMING DRAWS THIS FRAME EXACTLY (View3D::exact2D): aimed straight ahead with the set's lens,
        // short of the picture plane, its frame inside the stage (beyond it the 3D camera sees the white backdrop, the
        // 2D one black), no model in the panel (a 3D layer is drawn live in the set) and no drawing that walks in the set
        // (round 4D2: the 2D paths read its one Depth). Then a 2D scene switched to 3D is drawn by exactly the paths it
        // was drawn by before.
        // (Nor a card that does not stand - round 4E2: until then a panel with no model, its camera straight ahead, drew
        // a card that lies flat, sits on a surface or faces the camera standing in the preview, the clips, the strip and
        // the exports, while the Camera tool showed it turned; the 3D drawing itself already left them to its general
        // way, Shot3D's `straight`.)
        auto view = std::make_shared<View3D>(*s.view3D);
        CameraState twin;
        double lensTimes = 0.0;
        bool exact = to2D(view->camera, view->world, &twin, &lensTimes) && lensTimes == 1.0 && !panelHasModels(panel)
            && !panel.cardsWalk() && !anyCardTurns(panel);
        if (exact) {
            const Stage stage = panel.stage();
            const QRectF stageRect(QPointF(0, 0), QSizeF(stage.canvas));
            for (const QPointF &corner : frameQuad(s, stage))
                if (!stageRect.adjusted(-1e-6, -1e-6, 1e-6, 1e-6).contains(corner))
                    exact = false;
        }
        view->exact2D = exact;
        s.view3D = view;
    }
    return s;
}

QPolygonF frameQuad(const CameraState &state, const Stage &stage)
{
    const double hw = stage.frame.width() / state.zoom / 2.0;
    const double hh = stage.frame.height() / state.zoom / 2.0;
    QTransform t;
    t.translate(state.cx, state.cy);
    t.rotate(state.rotation);
    return t.map(QPolygonF({QPointF(-hw, -hh), QPointF(hw, -hh),
                            QPointF(hw, hh), QPointF(-hw, hh)}));
}

QTransform shotTransform(const CameraState &state, const Stage &stage,
                         const QRectF &target, bool cover)
{
    const double fw = stage.frame.width() / state.zoom;
    const double fh = stage.frame.height() / state.zoom;
    const double sx = target.width() / fw;
    const double sy = target.height() / fh;
    const double s = cover ? qMax(sx, sy) : qMin(sx, sy);
    QTransform t; // applied last-call-first: p -> centre + s * R(-r) * (p - c)
    t.translate(target.center().x(), target.center().y());
    t.scale(s, s);
    t.rotate(-state.rotation);
    t.translate(-state.cx, -state.cy);
    return t;
}

QRect shotFrameRect(const Stage &stage, const QRect &target)
{
    if (stage.frame.isEmpty() || target.isEmpty())
        return QRect();
    const double s = qMin(target.width() / double(stage.frame.width()),
                          target.height() / double(stage.frame.height()));
    const double w = stage.frame.width() * s, h = stage.frame.height() * s;
    const QPointF c = QRectF(target).center();
    // The pixels whose centres lie inside the frame: never one past its edge.
    return QRect(QPoint(qCeil(c.x() - w / 2.0 - 0.5), qCeil(c.y() - h / 2.0 - 0.5)),
                 QPoint(qFloor(c.x() + w / 2.0 - 0.5), qFloor(c.y() + h / 2.0 - 0.5)))
        & target;
}

namespace {
bool g_filmBarsOpenForTest = false;
}

void setFilmBarsOpenForTest(bool open)
{
    g_filmBarsOpenForTest = open;
}

void fillOutsideFrame(QPainter &painter, const Stage &stage, const QRect &target)
{
    const QRect shown = shotFrameRect(stage, target);
    if (shown == target)
        return;
    painter.save();
    painter.resetTransform();
    painter.setClipping(false);
    for (const QRect &bar : QRegion(target).subtracted(shown))
        painter.fillRect(bar, Qt::black);
    painter.restore();
}

QImage renderShot(const QImage &flat, const CameraState &state,
                  const QSize &out)
{
    return renderShot(flat, state, Stage(flat.size()), out);
}

QImage renderShot(const QImage &flat, const CameraState &state, const Stage &stage,
                  const QSize &out)
{
    QImage frame(out, QImage::Format_RGBX8888);
    frame.fill(Qt::black);
    if (flat.isNull() || out.isEmpty())
        return frame;
    const QTransform toOut = shotTransform(state, stage, QRectF(QPointF(0, 0), out));
    // Only the artwork the frame can see: the quad's bounds, in source px.
    const QRect src =
        frameQuad(state, stage).boundingRect().adjusted(-2, -2, 2, 2).toAlignedRect()
        & flat.rect();
    if (src.isEmpty())
        return frame;
    const double scale = qMin(out.width() / (stage.frame.width() / state.zoom),
                              out.height() / (stage.frame.height() / state.zoom));
    QImage piece = flat.copy(src);
    if (scale < 1.0) {
        // Area-average down to the output scale first (the export's own
        // filter, renderMovieFrame): the bilinear placement below then
        // works near 1:1 and does not thin fine lines.
        piece = piece.scaled(qMax(1, qRound(src.width() * scale)),
                             qMax(1, qRound(src.height() * scale)),
                             Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    QTransform pieceToCanvas;
    pieceToCanvas.translate(src.x(), src.y());
    pieceToCanvas.scale(src.width() / double(piece.width()),
                        src.height() / double(piece.height()));
    QPainter p(&frame);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.setTransform(pieceToCanvas * toOut);
    p.drawImage(0, 0, piece);
    // ONLY WHAT THE CAMERA SEES, as the preview (2026-11-07): the film's frame
    // is 16:9, and a project of another shape has bars the stage's art filled.
    if (!g_filmBarsOpenForTest)
        fillOutsideFrame(p, stage, frame.rect());
    p.end();
    return frame;
}

void drawShot(QPainter &painter, const QPixmap &picture, const Stage &stage,
              const CameraState &state, const QRectF &target, bool cover)
{
    if (picture.isNull() || stage.canvas.isEmpty())
        return;
    QTransform pictureToCanvas;
    pictureToCanvas.scale(stage.canvas.width() / double(picture.width()),
                          stage.canvas.height() / double(picture.height()));
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setTransform(pictureToCanvas * shotTransform(state, stage, target, cover),
                         true);
    painter.drawPixmap(0, 0, picture);
    painter.restore();
}

double sharpLimit(const Stage &stage, const QSize &out)
{
    if (out.isEmpty())
        return 1.0;
    return qMax(stage.frame.width() / double(out.width()),
                stage.frame.height() / double(out.height()));
}

bool shotSoft(const Panel &panel, const CameraState &state, double at, double limit, QString *text)
{
    double times = state.zoom;
    QString whose;
    if (state.view3D) {
        const SoftDrawing softest = softestDrawing(panel, at, state.view3D->camera, state.view3D->world);
        times = softest.times;
        whose = QStringLiteral(" ") + QChar(0x2018) + softest.name + QChar(0x2019);
    }
    // ROUND 4G (the user's answer d, 2026-12-22: "No false warning at a true 1.00x; keep genuine quality warnings").
    // (1) THE THRESHOLD: soft is past the art's own size as well as past the film's pixels. A project smaller than the
    // 1920 x 1080 film (the 4F copy is 1280 x 720, a limit of 0.67) is enlarged by the film whatever the camera does, so
    // every shot in it said "Soft 1.00x 'Sign'" at its own size; that is the project's size, not the camera's to warn of.
    // A larger project keeps its own limit (3840 x 2160: 2.00).
    // (2) THE ROUNDING: judged at the hundredths the note shows, so the note can never say "Soft 1.00x" - a zoom of
    // 1.004 (shown "1.00x") was soft by 1e-9 before.
    const qint64 shown = qRound64(times * 100.0);
    const bool soft = shown > qRound64(qMax(limit, 1.0) * 100.0);
    if (text)
        *text = soft ? QStringLiteral("Soft ") + QString::number(shown / 100.0, 'f', 2) + QChar(0x00D7) + whose : QString();
    return soft;
}

// --- Depth (Phase 2B) ----------------------------------------------------------

double depthDivisor(double a, const CameraState &state)
{
    return state.zoom * (1.0 - a) + a;
}

QTransform layerToStage(double a, const CameraState &state, const Stage &stage)
{
    // q = k p + (c + a (c0 - c) k - c0 k), k = 1 / d.
    const double d = depthDivisor(a, state);
    const double k = d > 0.0 ? 1.0 / d : 0.0;
    const double c0x = stage.frameCentre().x(), c0y = stage.frameCentre().y();
    return QTransform(k, 0.0, 0.0, k, state.cx + a * (c0x - state.cx) * k - c0x * k,
                      state.cy + a * (c0y - state.cy) * k - c0y * k);
}

bool layerShown(double a, const CameraState &state)
{
    return depthDivisor(a, state) >= kNearCut;
}

bool offBaseFraming(const CameraState &state, const Stage &stage)
{
    return state.zoom != 1.0 || state.cx != stage.frameCentre().x()
        || state.cy != stage.frameCentre().y();
}

bool layeredShot(const Panel &panel, const CameraState &state, const Stage &stage)
{
    if (needs3D(state) && g_draw3D)
        return true; // the 3D camera's own drawing (round 4B), through the layered functions
    return offBaseFraming(state, stage) && panel.hasDepth();
}

bool layeredPaint(const Panel &panel, const CameraState &state, const Stage &stage)
{
    // A run of drawings (batch I-2) is painted layer by layer too: the flat paint is the
    // panel's first frame.
    return layeredShot(panel, state, stage) || panel.changesOverTime();
}

double panelAt(int frameInPanel, int frames)
{
    return frames > 0 ? qBound(0.0, double(qBound(0, frameInPanel, frames)) / frames, 1.0) : 0.0;
}

namespace {
// THE MIP CACHE: a layer reduced to a quarter-octave level, by the image's
// cacheKey (which changes on every edit) and the level. Shared by every
// consumer and thread; the entries longest unused go past 256 MB.
// NEVER ONE THE PAINT UNDER WAY USES (group animation round GA-d, 2026-12-08): the measurements found a real Play of
// 60 moving 1080p layers painting 13 frames a second in a maximised window - once the group grew past a level, the
// 60 copies were a little over the budget, and letting go of the longest unused pushed out, every frame, the very
// copies the next frame needed: all 60 made again each frame. Now a copy the paint under way has used is never let
// go of to make room, and the copies ONE paint needs are kept past the budget, up to kMipMost (the 60 layers at the
// playing preview's 1280 x 720 need about 352 MB): the copies no paint uses any more are let go of first, down to the
// budget, so the cache is larger than 256 MB only while a frame needs it. Past kMipMost a crowd keeps what fits and
// the rest are drawn and not kept. What is drawn never changes: only which copies are kept.
// (Cutting each copy to its art was tried too and taken out: it moves where Qt's smooth drawing starts each row, and
// its stepping is rounded, so pictures changed by up to 12 levels - check (gad-8)'s first run.)
// THE COPIES A PLAY WILL NEED, MADE AHEAD (round GA-d2, 2026-12-08; hand test GA-d step 8: "in the 2-second crowd
// scene, playback lags in the middle of the move"). A move that grows a crowd past a level needs a new copy of every
// layer in ONE frame (60 layers at the playing preview: 60 copies, a 75-105 ms frame), and the copies of both levels
// are over the budget together, so each Play made both levels again - the lag in the middle of the move, and at the
// start of every pass. While the preview plays (warmShot, from PanelDisplay) every copy the panel's frames will need
// is worked out once, in the order they are first needed, and made ahead on one worker thread by the very code a
// paint makes them with (reduceTo); the planned copies are never let go of while the Play lasts (up to kMipMost), so
// a pass again makes none. A paint that needs a copy the worker is making waits for it; one the worker has not
// begun, it makes itself. Pause, a stop or the preview's end (warmEnds) lets them go back to the budget's rule.
// What is drawn never changes: only WHEN a copy is made, and which are kept (check (gad2-4): pixel for pixel).
struct MipEntry
{
    QImage image;
    quint64 used = 0;
};
QMutex g_depthMutex;
QHash<QPair<qint64, int>, MipEntry> g_mips;
qint64 g_mipBytes = 0;
quint64 g_mipClock = 0;
quint64 g_paintStart = 0; // the clock when the latest layered paint began (round GA-d)
int g_mipsMade = 0;       // round GA-d's measurements (layerMipsMadeForTest)
constexpr qint64 kMipBudget = 256ll * 1024 * 1024;
constexpr qint64 kMipMost = 768ll * 1024 * 1024; // one paint's copies, past the budget (round GA-d)
qint64 g_mipBudget = kMipBudget; // setMipBudgetForTest
qint64 g_mipMost = kMipMost;

// The Play's plan (round GA-d2), all under g_depthMutex.
using MipKey = QPair<qint64, int>;
struct MipNeed
{
    MipKey key;
    LayerPixels px;   // the pixels it is made from (shared, never copied)
    QRect whole;      // a copy with its kept art (layerKeptMip): the frame-space rect unfolded; else null
    int n = 0;
};
QSet<MipKey> g_plan;          // every copy the playing panel needs: never let go of while g_planHeld
QVector<MipNeed> g_queue;     // the worker's, first needed first
QVector<quint64> g_planKey;   // what the plan was made for (depthKey with the camera)
QVector<quint64> g_planPanel; // the same without the camera: a camera that moves is not planned for
bool g_planHeld = false;
bool g_planCameraMoves = false;
bool g_workerBusy = false;    // the worker's job is running
MipKey g_working(0, -1);      // the copy the worker is making now
bool g_workingSet = false;
QWaitCondition g_made;        // the worker made a copy, or ran out of work
bool g_warmOn = true;         // setWarmForTest
WarmStats g_warmStats;

// A layered paint begins: the copies it uses from here are the ones keepMip never lets go of to make room.
void paintBegins()
{
    QMutexLocker lock(&g_depthMutex);
    g_paintStart = g_mipClock + 1;
}

// The level a layer drawn at `scale` (target px per layer px) is reduced to: itself (0) at 1 and above, else n for
// 2^(-n/4) >= scale - quarter octaves.
int mipLevel(double scale)
{
    return scale >= 1.0 ? 0 : qMax(0, int(std::floor(-std::log2(qMax(scale, 1e-6)) * 4.0)));
}

// THE ONE REDUCTION (round GA-d2): every copy, a paint's or the worker's, is made here, area-averaged to 2^(-n/4).
QImage reduceTo(const QImage &image, int n)
{
    if (n == 0)
        return image;
    const double level = std::pow(2.0, -n / 4.0);
    return image.scaled(qMax(1, qRound(image.width() * level)), qMax(1, qRound(image.height() * level)),
                        Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

// A copy with its kept art (batch B2): the frame-space rect `whole` unfolded from the tiles, the stage from the full
// image when the layer has one (the tiles' may be older), reduced to level n.
QImage keptCopy(const LayerPixels &px, const QRect &whole, int n)
{
    QImage image = layertiles::unfold(*px.tiles, whole);
    if (!px.image.isNull()) {
        QPainter p(&image);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(px.stageRect.topLeft() - whole.topLeft(), px.image);
    }
    return reduceTo(image, n);
}

// What a need makes: layerKeptMip's copy, or layerMip's.
QImage makeNeed(const MipNeed &need)
{
    return need.whole.isNull() ? reduceTo(need.px.pixels(), need.n) : keptCopy(need.px, need.whole, need.n);
}

// A copy kept is protected while the paint under way uses it (round GA-d) or while the Play's plan holds it (GA-d2).
bool protectedLocked(const MipKey &key, const MipEntry &entry)
{
    return entry.used >= g_paintStart || (g_planHeld && g_plan.contains(key));
}

// Keeps `mip` under `key` (g_depthMutex held). Room within the budget is made by letting go of the copies longest
// unused - never of one the paint under way has used (round GA-d), nor of one the playing panel's plan holds (round
// GA-d2). When every copy kept is protected, this one is kept past the budget as long as all of them stay within
// kMipMost; beyond it, it is drawn and not kept.
void keepMipLocked(const MipKey &key, const QImage &mip)
{
    if (g_mips.contains(key))
        return;
    const qint64 bytes = mip.sizeInBytes();
    while (g_mipBytes + bytes > g_mipBudget && !g_mips.isEmpty()) {
        auto oldest = g_mips.end();
        for (auto it = g_mips.begin(); it != g_mips.end(); ++it)
            if (!protectedLocked(it.key(), it.value()) && (oldest == g_mips.end() || it->used < oldest->used))
                oldest = it;
        if (oldest == g_mips.end())
            break; // every copy kept is protected
        g_mipBytes -= oldest->image.sizeInBytes();
        g_mips.erase(oldest);
        ++g_warmStats.dropped;
    }
    if (!g_mips.isEmpty() && g_mipBytes + bytes > g_mipMost)
        return; // the protected copies past the most: this one is not kept
    g_mips.insert(key, MipEntry{mip, ++g_mipClock});
    g_mipBytes += bytes;
}

// A paint made `mip` itself: counted (the app's own thread's apart from a worker's paint), and kept.
void keepMip(const MipKey &key, const QImage &mip)
{
    const QCoreApplication *app = QCoreApplication::instance();
    const bool appThread = app && QThread::currentThread() == app->thread();
    QMutexLocker lock(&g_depthMutex);
    ++g_mipsMade;
    ++(appThread ? g_warmStats.madeInPaint : g_warmStats.madeElsewhere);
    keepMipLocked(key, mip);
}

// A copy kept: marked used and returned. One the worker is making now is waited for (round GA-d2); one queued for
// the worker and not begun is taken off its queue - the paint makes it, at once. A null image: make it.
QImage foundMip(const MipKey &key)
{
    QMutexLocker lock(&g_depthMutex);
    for (;;) {
        auto it = g_mips.find(key);
        if (it != g_mips.end()) {
            it->used = ++g_mipClock;
            return it->image;
        }
        if (!(g_workingSet && g_working == key))
            break;
        ++g_warmStats.waited;
        g_made.wait(&g_depthMutex);
    }
    for (int i = 0; i < g_queue.size(); ++i)
        if (g_queue.at(i).key == key) {
            g_queue.remove(i);
            break;
        }
    return QImage();
}

// `layer` reduced for drawing at `scale` (target px per layer px): itself at
// 1 and above, else area-averaged to 2^(-n/4) >= scale. A layer at rest (batch
// 6b-V) is unfolded when a level is first made; its level 0, the full image, is
// cached like the others, so a shot held for many frames unfolds it once.
QImage layerMip(const Layer &layer, double scale)
{
    const int n = mipLevel(scale);
    if (n == 0 && !layer.image.isNull())
        return layer.image;
    if (!layer.hasPixels())
        return QImage();
    const MipKey key(layer.placedKey(), n);
    const QImage found = foundMip(key);
    if (!found.isNull())
        return found;
    const QImage mip = reduceTo(layer.pixels(), n);
    keepMip(key, mip);
    return mip;
}

QRect hiddenArtOf(const Layer &layer); // below, with the depth edges

// The key layerKeptMip keeps a copy with its kept art under.
MipKey keptKey(const Layer &layer, int n)
{
    return MipKey(layer.placedKey() ^ qint64(quint64(layer.tiles->key) * 0x9E3779B97F4A7C15ull), n + 1000);
}

// A DEPTH LAYER'S ART PAST THE STAGE (batch B2). A layer at another depth than the
// picture plane's moves against the frame, so what it keeps outside the stage (batch
// B1) can come into the shot - and the frame may now go as far as that art goes
// (depthEdges). Its art, the stage and the kept part, as one image covering
// `*extent` (stage px), reduced as layerMip reduces; the stage's image alone when
// it keeps nothing.
QImage layerKeptMip(const Layer &layer, double scale, QRect *extent)
{
    *extent = QRect(QPoint(0, 0), layer.pixelSize());
    const QRect hidden = hiddenArtOf(layer);
    if (hidden.isEmpty())
        return layerMip(layer, scale);
    const QRect whole = layer.stageRect.united(hidden); // frame space
    *extent = whole.translated(-layer.stageRect.topLeft());
    const int n = mipLevel(scale);
    const MipKey key = keptKey(layer, n);
    const QImage found = foundMip(key);
    if (!found.isNull())
        return found;
    const QImage mip = keptCopy(layer, whole, n); // the stage from the full image: the tiles' may be older
    keepMip(key, mip);
    return mip;
}

// THE PLAY'S PLAN (round GA-d2): every copy the panel's frames 0 .. frames-1 will draw, found as paintLayers finds
// them (a drawing exposed, drawn, shown at its depth, its motion and opacity, the sharp 3D picture, the kept art) -
// without the canvas's Move box, which no preview has - in the order a Play from `from` first needs them (it goes
// round). The frames are walked in that order, so each copy is listed the first time it is met.
// WHAT DOES NOT CHANGE WITH THE FRAME IS ASKED ONCE (the first measurement: 123 ms on the app's thread for the 324-frame
// panel, every Panel question about a folder a walk of all the layers): a layer without a run is asked once whether it
// is drawn, shown, moves, its depth, its folder and its kept art; a moving folder's motion and opacity are asked once
// a frame for all its layers. Its motion is then Panel::motionAt's own product, ownMotionAt x folderMotionAt (the
// one chain), and its opacity layerOpacityAt's, ownOpacityAt x folderOpacityAt - the same numbers the paint gets.
// A layer with a run (its drawing changes) is asked frame by frame, as paintLayers asks.
struct PlannedNeed
{
    MipNeed need;
    int first = 0;
    qint64 bytes = 0;
};
QVector<PlannedNeed> planShot(const Panel &panel, const CameraState &state, const Stage &stage,
                              const QTransform &canvasToTarget, int frames, int from)
{
    QSet<MipKey> known;
    QVector<PlannedNeed> needs;
    // The copy `layer` is drawn from at depth `a` through `motion`, listed when first met (`order`).
    auto want = [&](const Layer &layer, double a, const QTransform &motion, const QRect &keptArt, int order) {
        const QTransform toTarget = motion * layerToStage(a, state, stage) * canvasToTarget;
        const double scale = std::sqrt(qAbs(toTarget.determinant()));
        if (layer.sharpAt(scale))
            return; // the sharp 3D picture: no copy
        const int n = mipLevel(scale);
        MipNeed need;
        need.n = n;
        QSize size = layer.pixelSize();
        const QRect hidden = a != 1.0 || !motion.isIdentity() ? keptArt : QRect();
        if (!hidden.isEmpty()) {
            need.whole = layer.stageRect.united(hidden);
            need.key = keptKey(layer, n);
            size = need.whole.size();
        } else {
            if ((n == 0 && !layer.image.isNull()) || !layer.hasPixels())
                return; // drawn from the layer's own image: no copy
            need.key = MipKey(layer.placedKey(), n);
        }
        if (known.contains(need.key))
            return;
        known.insert(need.key);
        need.px = layer;
        const double level = std::pow(2.0, -n / 4.0);
        const qint64 bytes = n == 0 ? qint64(size.width()) * size.height() * 4
                                    : qint64(qMax(1, qRound(size.width() * level)))
                * qMax(1, qRound(size.height() * level)) * 4;
        needs.append(PlannedNeed{need, order, bytes});
    };
    // Each layer without a run, asked once.
    struct Fixed
    {
        bool drawn = false; // drawn and shown
        double a = 1.0;
        bool moves = false;
        double opacity = 0.0;          // when it does not move
        const Layer *folder = nullptr; // its moving folder, when it moves
        QRect keptArt;
    };
    QVector<Fixed> fixed(panel.layers.size());
    QHash<const Layer *, QVector<QTransform>> folderMotion; // a frame each
    QHash<const Layer *, QVector<double>> folderOpacity;
    for (int i = 0; i < panel.layers.size(); ++i) {
        const Layer &layer = panel.layers.at(i);
        Fixed &x = fixed[i];
        if (panel.layerHasRun(layer) || !panel.layerDrawn(layer))
            continue;
        x.a = panel.effectiveParallax(layer);
        if (!layerShown(x.a, state))
            continue;
        x.drawn = true;
        x.moves = panel.layerMoves(layer);
        x.opacity = panel.layerEffectiveOpacity(layer);
        if (x.a != 1.0 || x.moves)
            x.keptArt = hiddenArtOf(layer);
        if (!x.moves)
            continue;
        x.folder = panel.movingFolderOf(layer);
        if (x.folder && !folderMotion.contains(x.folder)) {
            QVector<QTransform> motions(frames);
            QVector<double> opacities(frames);
            for (int f = 0; f < frames; ++f) {
                motions[f] = panel.folderMotionAt(layer, panelAt(f, frames));
                opacities[f] = panel.folderOpacityAt(layer, panelAt(f, frames));
            }
            folderMotion.insert(x.folder, motions);
            folderOpacity.insert(x.folder, opacities);
        }
    }
    for (int k = 0; k < frames; ++k) {
        const int f = (from + k) % frames;
        const double at = panelAt(f, frames);
        for (int i = 0; i < panel.layers.size(); ++i) {
            const Layer &stored = panel.layers.at(i);
            if (panel.layerHasRun(stored)) { // its drawing at this frame, asked as paintLayers asks
                const Layer layer = stored.asDrawing(panel.drawingAtPlace(stored, at));
                if (!panel.layerDrawn(layer))
                    continue;
                const double a = panel.effectiveParallax(layer);
                if (!layerShown(a, state))
                    continue;
                double opacity = panel.layerEffectiveOpacity(layer);
                QTransform motion;
                if (panel.layerMoves(layer)) {
                    motion = panel.motionAt(layer, at);
                    opacity = panel.layerOpacityAt(layer, at);
                }
                if (opacity > 0.0)
                    want(layer, a, motion, a != 1.0 || !motion.isIdentity() ? hiddenArtOf(layer) : QRect(), k);
                continue;
            }
            const Fixed &x = fixed.at(i);
            if (!x.drawn)
                continue;
            if (!x.moves) { // the same copy at every frame
                if (k == 0 && x.opacity > 0.0)
                    want(stored, x.a, QTransform(), x.keptArt, 0);
                continue;
            }
            const QTransform own = panel.ownMotionAt(stored, at);
            const QTransform motion = x.folder ? own * folderMotion.value(x.folder).at(f) : own;
            // ownOpacityAt is layerEffectiveOpacity for a layer without keys of its own: the value asked once.
            const double ownOpacity = stored.moves() ? panel.ownOpacityAt(stored, at) : x.opacity;
            const double opacity = ownOpacity * (x.folder ? folderOpacity.value(x.folder).at(f) : 1.0);
            if (opacity > 0.0)
                want(stored, x.a, motion, x.keptArt, k);
        }
    }
    return needs;
}

// The worker: makes the queue's copies, first needed first, until it is empty. Each is made outside the lock, by
// the paint's own code (makeNeed), and kept as a paint keeps one.
void warmWork()
{
    QMutexLocker lock(&g_depthMutex);
    while (!g_queue.isEmpty()) {
        const MipNeed need = g_queue.takeFirst();
        if (g_mips.contains(need.key) || !g_planHeld)
            continue;
        g_working = need.key;
        g_workingSet = true;
        lock.unlock();
        const QImage mip = makeNeed(need);
        lock.relock();
        g_workingSet = false;
        ++g_mipsMade;
        ++g_warmStats.madeAhead;
        keepMipLocked(need.key, mip);
        g_made.wakeAll();
    }
    g_workerBusy = false;
    g_made.wakeAll();
}

QThreadPool *warmPool()
{
    static QThreadPool *pool = [] {
        auto *p = new QThreadPool(QCoreApplication::instance());
        p->setMaxThreadCount(1);
        return p;
    }();
    return pool;
}

// THE LAYERED PAINT, every depth consumer's: the paper on the picture
// plane's stage, then each drawn layer through layerToStage and
// `canvasToTarget` (stage px -> the painter's own coordinates), only what
// falls inside `visible` (the painter's coordinates).
// THE STAGE BACKGROUND (2026-11-17, batch E's hand test): `paper`, when it is
// given and not white, is multiplied over the stage once the Background
// layer is down - before the first other layer, or at the end if there is
// none - as DrawingCanvas::tintPaper does in the Drawing view, so every
// drawing stays as drawn. Only the Camera tool's canvas passes it (drawStage);
// the film, the preview, the strip and every export pass none: white.
// LAYER MOTION (batch I-1): a layer that moves is posed first - Panel::motionAt(`at`), in
// stage px - and drawn with its keyed opacity; then its depth and the consumer's transform,
// as every layer. `override`: one layer at a given pose (the canvas's Move box mid-drag).
// THE 3D CAMERA (round 4A): `placer` (ShotCamera.h, LayerPlacer) places the cards and draws the
// 3D layers when given; `backdrop` leaves the stage's white to the caller. Neither: as before.
// A CARD SEEN IN PERSPECTIVE (round 4A): the part of `rect` (its source px) in front of the
// camera - `toTarget`'s third column is the distance in front, in metres - cut where it comes
// nearer than kCardNearClip, in target px.
QPolygonF frontPolygon(const QRectF &rect, const QTransform &toTarget)
{
    const QPointF corners[4] = {rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft()};
    auto ahead = [&](const QPointF &p) {
        return toTarget.m13() * p.x() + toTarget.m23() * p.y() + toTarget.m33() - kCardNearClip;
    };
    QPolygonF cut;
    for (int i = 0; i < 4; ++i) {
        const QPointF p = corners[i], q = corners[(i + 1) % 4];
        const double wp = ahead(p), wq = ahead(q);
        if (wp >= 0.0)
            cut << p;
        if ((wp >= 0.0) != (wq >= 0.0))
            cut << p + (q - p) * (wp / (wp - wq));
    }
    QPolygonF out;
    for (const QPointF &p : std::as_const(cut))
        out << toTarget.map(p);
    return out;
}

// How many target px one source px is at the source point `p` of a perspective transform: the
// map's area scale there, det / w^3.
double perspectiveScale(const QTransform &t, const QPointF &p)
{
    const double w = t.m13() * p.x() + t.m23() * p.y() + t.m33();
    return w > 0.0 ? std::sqrt(qAbs(t.determinant() / (w * w * w))) : 0.0;
}

// A LAYER'S POSE AT `at`, as paintLayers draws it: its keys' motion (and its folder's) and its opacity there, or the
// Move box's pose while one is dragged. `layer` is the layer as drawn (a run's drawing exposed at `at`), `index` its
// place in the panel. (Round 4E1b: taken out of paintLayers as it was, so that layerPlacement - the onion skin's
// place - and the paint can never place a layer apart.)
struct LayerPoseAt
{
    bool overridden = false; // the box dragged is this layer's
    QTransform motion;
    double opacity = 1.0;
};
LayerPoseAt layerPoseAt(const Panel &panel, int index, const Layer &layer, double at, const PoseOverride &override)
{
    LayerPoseAt out;
    out.overridden = index == override.layerIndex && !isGroupLayer(layer)
        && layer.type != QLatin1String("background") && layer.hasPixels()
        && panel.layerEffectivelyVisible(layer);
    // THE GROUP'S BOX DRAGGED (round GA-a): the override names the folder - each of its layers goes
    // through its own pose, then the box's.
    const Layer *folder = panel.groupOf(layer);
    const bool folderOverridden = !out.overridden && folder && override.layerIndex >= 0
        && override.layerIndex < panel.layers.size() && &panel.layers.at(override.layerIndex) == folder;
    out.opacity = panel.layerEffectiveOpacity(layer);
    if (out.overridden) {
        // A layer of a moving group: its box's pose, then the group's (round GA-a).
        out.motion = layerPoseTransform(override.pivot, override.pose) * panel.folderMotionAt(layer, at);
        out.opacity = qBound(0.0, override.pose.opacity, 1.0) * (folder ? qBound(0.0, folder->opacity, 1.0) : 1.0)
            * panel.folderOpacityAt(layer, at);
    } else if (folderOverridden) {
        out.motion = panel.ownMotionAt(layer, at) * layerPoseTransform(override.pivot, override.pose);
        out.opacity = panel.ownOpacityAt(layer, at) * qBound(0.0, override.pose.opacity, 1.0);
    } else if (panel.layerMoves(layer)) {
        out.motion = panel.motionAt(layer, at);
        out.opacity = panel.layerOpacityAt(layer, at);
    }
    return out;
}

void paintLayers(QPainter &painter, const Panel &panel, const CameraState &state,
                 const Stage &stage, const QTransform &canvasToTarget, const QRectF &visible,
                 const QColor &paper = QColor(), double at = 0.0,
                 const PoseOverride &override = PoseOverride(), const LayerPlacer *placer = nullptr,
                 bool backdrop = false)
{
    paintBegins(); // the copies this paint uses are not let go of to make room for its others (round GA-d)
    painter.save();
    const QTransform base = painter.transform();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setTransform(canvasToTarget * base);
    const QRectF stageRect(QPointF(0, 0), QSizeF(stage.canvas));
    if (!backdrop)
        painter.fillRect(stageRect, Qt::white);
    bool paperDone = !paper.isValid() || paper == QColor(Qt::white);
    auto tintPaper = [&] {
        painter.save();
        painter.setTransform(canvasToTarget * base);
        painter.setOpacity(1.0);
        painter.setCompositionMode(QPainter::CompositionMode_Multiply);
        painter.fillRect(stageRect, paper);
        painter.restore();
        paperDone = true;
    };
    for (int index = 0; index < panel.layers.size(); ++index) {
        // A RUN OF DRAWINGS (batch I-2): the layer as the drawing exposed at `at` - whichever
        // one it shows on the canvas. A layer without a run is itself, as before.
        const Layer &stored = panel.layers.at(index);
        const bool run = panel.layerHasRun(stored);
        Layer exposed;
        if (run)
            exposed = stored.asDrawing(panel.drawingAtPlace(stored, at));
        const Layer &layer = run ? exposed : stored;
        if (!paperDone && layer.type != QLatin1String("background"))
            tintPaper();
        // Its pose at `at` (round 4E1b: worked out where layerPlacement works it out too).
        const LayerPoseAt pose = layerPoseAt(panel, index, layer, at, override);
        const bool overridden = pose.overridden;
        if (!overridden && !panel.layerDrawn(layer))
            continue;
        const double a = panel.effectiveParallax(layer);
        // The 3D camera's cards (round 4A): placed by the placer, or by the 2D camera; its 3D layers are models.
        const bool placesCards = placer && placer->placesCards();
        const bool model = placer && layer.is3D();
        QTransform cardTo;
        if (!model && (placesCards ? !placer->placeLayer(stored, a, &cardTo) : !layerShown(a, state)))
            continue;
        double opacity = pose.opacity;
        const QTransform motion = pose.motion;
        if (opacity <= 0.0)
            continue;
        if (model) {
            if (placer->drawModel(painter, index, opacity, base))
                continue;
            // No picture of the set (no OpenGL 3.3, answer 10): its last picture, as a card.
            if (placesCards ? !placer->place(a, &cardTo) : !layerShown(a, state))
                continue;
        }
        const QTransform toTarget = placesCards ? motion * cardTo
                                                : motion * layerToStage(a, state, stage) * canvasToTarget;
        // A card in perspective (round 4A): its part in front of the camera and inside `visible`, and its scale there.
        const bool perspective = !toTarget.isAffine();
        QPolygonF front;
        double scale = 0.0;
        if (perspective) {
            front = frontPolygon(QRectF(QPointF(0, 0), QSizeF(layer.pixelSize())), toTarget)
                        .intersected(QPolygonF(visible));
            if (front.size() < 3)
                continue;
            QPointF middle; // the corners' average: inside, as the part is convex
            for (const QPointF &p : std::as_const(front))
                middle += p / double(front.size());
            scale = perspectiveScale(toTarget, toTarget.inverted().map(middle));
        } else {
            scale = std::sqrt(qAbs(toTarget.determinant()));
        }
        // Off the picture plane, with its kept art (batch B2); on it, the stage's
        // image as always (its kept art lies outside the frame).
        // A layer that moves may bring its kept art into the frame too (batch I-1).
        // A 3D LAYER SHOWN LARGER THAN ITS PIXELS (round 3D, 2026-12-01; the user's word: "a size key
        // draws the model again sharp ... instead of enlarging the pixels"): the picture its model was
        // drawn larger for (Layer::modelSharp - the same stage, more pixels), reduced to this size,
        // instead of its stage-size pixels enlarged. Every other layer, and a 3D layer at or under its
        // own size, as before.
        // (The 3D camera's cards, round 4A, with their kept art at every depth: a turned camera can see past the
        // stage's edge at the picture plane too - and so every frame of a scene whose camera turns, round 4D2.)
        QRect extent(QPoint(0, 0), layer.pixelSize());
        const bool kept = a != 1.0 || !motion.isIdentity() || placesCards || (placer && placer->keepsArt());
        const QImage mip = layer.sharpAt(scale) ? layer.modelSharp
            : kept ? layerKeptMip(layer, scale, &extent) : layerMip(layer, scale);
        if (mip.isNull())
            continue;
        const QTransform mipToTarget =
            QTransform::fromScale(extent.width() / double(mip.width()),
                                  extent.height() / double(mip.height()))
            * QTransform::fromTranslate(extent.x(), extent.y()) * toTarget;
        QRect src;
        QPainterPath clip; // a card in perspective: only its part in front of the camera
        if (perspective) {
            const QPolygonF part = frontPolygon(QRectF(mip.rect()), mipToTarget).intersected(QPolygonF(visible));
            if (part.size() < 3)
                continue;
            const QTransform back = mipToTarget.inverted();
            QPolygonF source;
            for (const QPointF &p : part)
                source << back.map(p);
            src = source.boundingRect().adjusted(-2, -2, 2, 2).toAlignedRect() & mip.rect();
            clip.addPolygon(part);
            clip.closeSubpath();
        } else {
            src = mipToTarget.inverted()
                      .mapRect(visible)
                      .adjusted(-2, -2, 2, 2)
                      .toAlignedRect()
                & mip.rect();
        }
        if (src.isEmpty())
            continue;
        if (placer && placer->drawCard(painter, index, mip, src, mipToTarget, clip, opacity, base))
            continue;
        if (perspective) {
            painter.save();
            painter.setTransform(base);
            painter.setClipPath(clip, painter.hasClipping() ? Qt::IntersectClip : Qt::ReplaceClip);
        }
        painter.setTransform(mipToTarget * base);
        painter.setOpacity(opacity);
        painter.drawImage(QPointF(src.topLeft()), mip, src);
        if (perspective)
            painter.restore();
    }
    if (!paperDone) // only the Background layer (or none)
        tintPaper();
    painter.restore();
}

// Everything a cached layered picture depends on.
QVector<quint64> depthKey(const Panel &panel, const CameraState &state, const Stage &stage,
                          const QSize &size, int kind, double at = 0.0)
{
    QVector<quint64> key = panel.flattenFingerprint();
    auto bits = [](double v) {
        quint64 b = 0;
        memcpy(&b, &v, sizeof(b));
        return b;
    };
    for (const Layer &layer : panel.layers)
        key.append(bits(panel.effectiveParallax(layer)));
    key << bits(state.cx) << bits(state.cy) << bits(state.zoom) << bits(state.rotation)
        << quint64(stage.canvas.width()) << quint64(stage.canvas.height())
        << quint64(stage.frame.width()) << quint64(stage.frame.height())
        << quint64(stage.origin.x()) << quint64(stage.origin.y())
        << quint64(size.width()) << quint64(size.height()) << quint64(kind)
        << panel.uid.value();
    // A frame the 3D camera draws (round 4B): its camera and its set, every number of them.
    if (needs3D(state)) {
        const CameraState3D &c = state.view3D->camera;
        const World &w = state.view3D->world;
        key << quint64(0x3344ull) << bits(c.place.x) << bits(c.place.y) << bits(c.place.z) << bits(c.pan)
            << bits(c.tilt) << bits(c.roll) << bits(c.lens) << quint64(c.hasTarget ? 1 : 0) << bits(c.target.x)
            << bits(c.target.y) << bits(c.target.z) << bits(w.plane) << bits(w.lens) << bits(w.frame.width())
            << bits(w.frame.height()) << bits(w.centre.x()) << bits(w.centre.y())
            << quint64(state.view3D->picture) // the shot, or one of the canvas's own two views (round 4D)
            << quint64(state.view3D->keepsArt ? 1 : 0)
            // the scene's Layer Order / Depth-Tested, the hidden edge, and each drawing's own choice (round 4E)
            << quint64(state.view3D->depthTested ? 1 : 0) << quint64(state.view3D->edgeTimes);
        for (const Layer &layer : panel.layers) {
            key << quint64(layer.hides3D + 2) << quint64(layer.cardWay); // and how each card sits (round 4E)
            if (layer.cardWay != 0) {
                key << quint64(layer.floorOnModel ? 1 : 0) << bits(layer.cardFloor);
                for (double s : layer.surface)
                    key << bits(s);
                if (!layer.surfaceModel.isEmpty()) { // and the model it rides (round 4F)
                    key << quint64(qHash(layer.surfaceModel)) << quint64(0x52494445ull); // "RIDE"
                    for (double s : layer.surfaceOnModel)
                        key << bits(s);
                }
                // and where its way was chosen (round 4E2b)
                key << quint64(layer.wayArtSet ? 1 : 0) << bits(layer.wayArt.x()) << bits(layer.wayArt.y())
                    << bits(layer.wayArt.width()) << bits(layer.wayArt.height());
            }
        }
        // Where each model stands (round 4D2): Top View moves a model in the set, and its layer's own picture - which the
        // fingerprint reads - is drawn again only when the pen lifts.
        for (const Layer &layer : panel.layers)
            if (layer.is3D()) {
                const Layer::Model3D &m = layer.model;
                key << quint64(0x4d33ull) << bits(m.orbit) << bits(m.tilt) << bits(m.roll) << bits(m.lens)
                    << bits(m.distance) << bits(m.x) << bits(m.y) << bits(m.scale);
            }
    }
    // The keys themselves are in the fingerprint (Panel::appendMotion); the time only
    // where a layer moves, so a still panel's pictures are one entry whatever `at`.
    if (panel.hasMotion())
        key << bits(at) << quint64(0x414bull); // "AK": the time asked
    // A run of drawings (batch I-2): WHICH drawing is exposed at the time asked, by its
    // pixels - so every frame of one drawing is one entry. Nothing without a run.
    for (const Layer &layer : panel.layers)
        if (panel.layerHasRun(layer))
            key << quint64(layer.pixelsOf(panel.drawingAtPlace(layer, at)).contentKey()) << quint64(0x4452ull); // "DR"
    return key;
}

struct ThumbEntry
{
    QImage image;
    quint64 used = 0;
};
QHash<QVector<quint64>, ThumbEntry> g_thumbs;
constexpr int kThumbBudget = 160; // entries: a scene's clips and strip

QImage cachedThumb(const QVector<quint64> &key, const std::function<QImage()> &make)
{
    {
        QMutexLocker lock(&g_depthMutex);
        auto it = g_thumbs.find(key);
        if (it != g_thumbs.end()) {
            it->used = ++g_mipClock;
            return it->image;
        }
    }
    const QImage image = make();
    QMutexLocker lock(&g_depthMutex);
    g_thumbs.insert(key, ThumbEntry{image, ++g_mipClock});
    while (g_thumbs.size() > kThumbBudget) {
        auto oldest = g_thumbs.begin();
        for (auto it = g_thumbs.begin(); it != g_thumbs.end(); ++it)
            if (it->used < oldest->used)
                oldest = it;
        g_thumbs.erase(oldest);
    }
    return image;
}
} // namespace

void paintLayersPlaced(QPainter &painter, const Panel &panel, const CameraState &state, const Stage &stage,
                       const QTransform &canvasToTarget, const QRectF &visible, double at, const LayerPlacer &placer,
                       bool backdrop)
{
    if (stage.canvas.isEmpty())
        return;
    paintLayers(painter, panel, state, stage, canvasToTarget, visible, QColor(), at, PoseOverride(), &placer, backdrop);
}

QImage renderShot(const Panel &panel, const CameraState &state, const Stage &stage,
                  const QSize &out, double at)
{
    QImage frame(out, QImage::Format_RGBX8888);
    frame.fill(Qt::black);
    if (out.isEmpty() || stage.canvas.isEmpty())
        return frame;
    if (needs3D(state) && g_draw3D) { // the 3D camera's frame (round 4B): black outside the frame, as below
        View3D view = *state.view3D;
        view.edgeTimes = 2; // THE EXPORTS (renderShot's only callers): the smooth hidden edge (round 4E)
        return g_draw3D(panel, stage, view, out, false, at).convertToFormat(QImage::Format_RGBX8888);
    }
    const QRectF target(QPointF(0, 0), out);
    QPainter p(&frame);
    paintLayers(p, panel, state, stage, shotTransform(state, stage, target), target, QColor(), at);
    if (!g_filmBarsOpenForTest) // as the flat paint's
        fillOutsideFrame(p, stage, frame.rect());
    p.end();
    return frame;
}

void drawShot(QPainter &painter, const Panel &panel, const Stage &stage,
              const CameraState &state, const QRectF &target, bool cover, double at)
{
    if (stage.canvas.isEmpty())
        return;
    if (needs3D(state) && g_draw3D) {
        // The 3D camera's frame (round 4B), drawn at the device's own pixels into the target.
        const qreal dpr = painter.device() ? painter.device()->devicePixelRatioF() : 1.0;
        const QSize out(qMax(1, qRound(target.width() * dpr)), qMax(1, qRound(target.height() * dpr)));
        QImage picture = g_draw3D(panel, stage, *state.view3D, out, cover, at);
        picture.setDevicePixelRatio(dpr);
        painter.drawImage(target, picture);
        return;
    }
    QRectF visible = target;
    if (painter.hasClipping())
        visible &= painter.clipBoundingRect();
    paintLayers(painter, panel, state, stage, shotTransform(state, stage, target, cover),
                visible, QColor(), at);
}

QImage stageImage(const Panel &panel, const CameraState &state, const Stage &stage,
                  const QSize &target, double at)
{
    QImage image(target, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    if (target.isEmpty() || stage.canvas.isEmpty())
        return image;
    QPainter p(&image);
    if (needs3D(state) && g_draw3D && !stage.frame.isEmpty()) {
        // A 3D CAMERA (round 4B; phase4-plan.md, "same picture everywhere"): the whole stage as the canvas shows it -
        // the frame held still at its place, the camera's picture in it, and round it what the same camera sees with
        // a lens as much shorter as the stage reaches past the frame. Without a margin it is the shot.
        const QPointF c = stage.frameCentre();
        const double halfW = stage.frame.width() / 2.0, halfH = stage.frame.height() / 2.0;
        const double times = qMax(1.0, qMax(qMax(c.x(), stage.canvas.width() - c.x()) / halfW,
                                            qMax(c.y(), stage.canvas.height() - c.y()) / halfH));
        const double k = target.width() / double(stage.canvas.width()); // target px per stage px
        const QRectF area((c.x() - halfW * times) * k, (c.y() - halfH * times) * k, 2.0 * halfW * times * k,
                          2.0 * halfH * times * k);
        View3D view = *state.view3D;
        view.camera.lens = view.camera.lens / times;
        const QSize out(qMax(1, qRound(area.width())), qMax(1, qRound(area.height())));
        p.drawImage(area, g_draw3D(panel, stage, view, out, true, at));
        p.end();
        return image;
    }
    paintLayers(p, panel, state, stage,
                QTransform::fromScale(target.width() / double(stage.canvas.width()),
                                      target.height() / double(stage.canvas.height())),
                QRectF(QPointF(0, 0), target), QColor(), at);
    p.end();
    return image;
}

void drawStage(QPainter &painter, const Panel &panel, const CameraState &state,
               const Stage &stage, const QRectF &visible, const QColor &paper, double at,
               const PoseOverride &override)
{
    if (stage.canvas.isEmpty())
        return;
    paintLayers(painter, panel, state, stage, QTransform(), visible, paper, at, override);
}

bool layerPlacement(const Panel &panel, int index, const CameraState &state, const Stage &stage, double at,
                    const PoseOverride &override, QTransform *toStage)
{
    if (index < 0 || index >= panel.layers.size() || !toStage)
        return false;
    // As paintLayers: the layer as the drawing its run exposes at `at`, placed for its depth if the camera shows it.
    const Layer &stored = panel.layers.at(index);
    const bool run = panel.layerHasRun(stored);
    Layer exposed;
    if (run)
        exposed = stored.asDrawing(panel.drawingAtPlace(stored, at));
    const Layer &layer = run ? exposed : stored;
    const double a = panel.effectiveParallax(layer);
    if (!layerShown(a, state))
        return false;
    *toStage = layerPoseAt(panel, index, layer, at, override).motion * layerToStage(a, state, stage);
    return true;
}

QImage shotThumb(const Panel &panel, const CameraState &state, const Stage &stage,
                 const QSize &size, bool cover, double at)
{
    return cachedThumb(depthKey(panel, state, stage, size, cover ? 1 : 0, at), [&] {
        QImage image(size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::black);
        QPainter p(&image);
        drawShot(p, panel, stage, state, QRectF(QPointF(0, 0), size), cover, at);
        p.end();
        return image;
    });
}

QImage stageThumb(const Panel &panel, const CameraState &state, const Stage &stage,
                  const QSize &size, double at)
{
    return cachedThumb(depthKey(panel, state, stage, size, 2, at),
                       [&] { return stageImage(panel, state, stage, size, at); });
}

QImage viewThrough3D(const Panel &panel, const Stage &stage, const CameraState &state, double times, const QSize &out,
                     double at, bool keep)
{
    if (!state.view3D || !g_draw3D || out.isEmpty() || stage.canvas.isEmpty() || !(times >= 1.0))
        return QImage();
    // One picture kept (the canvas asks at every paint): drawn again when the panel, the camera, the size or the
    // place in the panel changes. (Round 4E2b: a picture asked for with `keep` false - the set with a card not hiding,
    // which the canvas keeps itself, answer 2 to C4-8 - is drawn without touching the kept one.)
    static QVector<quint64> keptKey;
    static QImage kept;
    QVector<quint64> key = keep ? depthKey(panel, state, stage, out, 7, at) : QVector<quint64>();
    const CameraState3D &c = state.view3D->camera;
    for (double v : {times, c.place.x, c.place.y, c.place.z, c.pan, c.tilt, c.roll, c.lens,
                     state.view3D->world.lens, state.view3D->world.frame.width()}) {
        quint64 b = 0;
        memcpy(&b, &v, sizeof(b));
        key << b;
    }
    if (keep && key == keptKey && !kept.isNull())
        return kept;
    // `times` the frame each way, about its centre: the same camera with a lens `times` shorter (a pinhole camera's
    // picture only widens), so the frame's part of the picture is the shot exactly.
    View3D view = *state.view3D;
    view.camera.lens = view.camera.lens / times;
    // Covering `out` (not fitted in it): `out` is the frame's shape to a pixel's rounding, and a fitted picture would
    // leave a band of that pixel unpainted at an edge.
    if (!keep)
        return g_draw3D(panel, stage, view, out, true, at);
    kept = g_draw3D(panel, stage, view, out, true, at);
    keptKey = key;
    return kept;
}

void warmShot(const Panel &panel, const Stage &stage, const CameraState &state, const QRectF &target,
              int frames, double at)
{
    if (stage.canvas.isEmpty() || frames < 1 || target.isEmpty())
        return;
    const QSize size = target.size().toSize();
    QVector<quint64> whole = depthKey(panel, state, stage, size, 3);
    QVector<quint64> still = depthKey(panel, CameraState(), stage, size, 3);
    whole << quint64(frames);
    still << quint64(frames);
    {
        QMutexLocker lock(&g_depthMutex);
        if (!g_warmOn)
            return;
        if (g_planPanel == still && (g_planCameraMoves || (g_planHeld && g_planKey == whole)))
            return; // planned; or a camera that moves, not planned for (its levels change with every frame)
        if (g_planPanel != still || g_planKey != whole) {
            // The panel's first playing paint is only noted: it is planned at the next paint through the same
            // camera. The same panel through another camera than the last paint's: the camera moves.
            g_planCameraMoves = g_planPanel == still;
            g_planPanel = still;
            g_planKey = whole;
            g_planHeld = false;
            g_plan.clear();
            g_queue.clear();
            return;
        }
    }
    const int from = qBound(0, qRound(at * frames), frames - 1);
    QElapsedTimer planning;
    planning.start();
    const QVector<PlannedNeed> needs =
        planShot(panel, state, stage, shotTransform(state, stage, target, false), frames, from);
    const double planMs = planning.nsecsElapsed() / 1.0e6;
    QMutexLocker lock(&g_depthMutex);
    g_warmStats.planMs = planMs;
    g_planKey = whole;
    g_planPanel = still;
    g_planCameraMoves = false;
    g_planHeld = true;
    g_plan.clear();
    g_queue.clear();
    qint64 bytes = 0;
    for (const PlannedNeed &p : needs) {
        if (bytes + p.bytes > g_mipMost)
            break; // past the most a Play may hold: the rest are made when drawn, as before
        bytes += p.bytes;
        g_plan.insert(p.need.key);
        if (!g_mips.contains(p.need.key))
            g_queue.append(p.need);
    }
    ++g_warmStats.plans;
    g_warmStats.planned = g_plan.size();
    g_warmStats.plannedBytes = bytes;
    const bool start = !g_queue.isEmpty() && !g_workerBusy;
    if (start)
        g_workerBusy = true;
    lock.unlock();
    // NEVER UNDER THE LOCK: the pool's first making sends the application an event (ChildAdded), and an event filter
    // that asks this cache anything would wait for the lock its own thread holds (the first gad2 run hung so).
    if (start)
        warmPool()->start([] { warmWork(); });
}

void warmEnds()
{
    QMutexLocker lock(&g_depthMutex);
    g_planHeld = false;
    g_planCameraMoves = false;
    g_plan.clear();
    g_queue.clear();
    g_planKey.clear();
    g_planPanel.clear();
    // THE PLAY HAS ENDED: THE COPIES GO BACK TO THE BUDGET (round FR, the user's answer 5 of 2026-12-12). The review of
    // recording 20261210-091948 found the working set up to 1.4 GB higher after Play for many minutes: the copies past
    // the budget (up to kMipMost, 768 MB) were let go of only when a later paint needed the room. Now, as the Play ends
    // (a pause, a stop, the preview's end), the copies longest unused go until the cache holds no more than the budget
    // (256 MB). Nothing drawn changes: a copy let go of is made again, the same, by the paint that needs it. (No paint
    // runs here: this is called on the app's thread as the Play stops. The worker's copy under way is not in the cache
    // yet; it is kept by the usual rule when it is done.)
    const qint64 from = g_mipBytes;
    while (g_mipBytes > g_mipBudget && !g_mips.isEmpty()) {
        auto oldest = g_mips.begin();
        for (auto it = g_mips.begin(); it != g_mips.end(); ++it)
            if (it->used < oldest->used)
                oldest = it;
        g_mipBytes -= oldest->image.sizeInBytes();
        g_mips.erase(oldest);
        ++g_warmStats.trimmedCopies; // counted apart from `dropped` (the copies let go of while painting)
    }
    if (from > g_mipBytes) {
        ++g_warmStats.trims;
        g_warmStats.trimmedFrom = from;
        g_warmStats.trimmedTo = g_mipBytes;
    }
}

void setWarmForTest(bool on)
{
    {
        QMutexLocker lock(&g_depthMutex);
        g_warmOn = on;
    }
    if (!on)
        warmEnds();
}

void waitWarmIdleForTest()
{
    QMutexLocker lock(&g_depthMutex);
    while (g_workerBusy)
        g_made.wait(&g_depthMutex);
}

WarmStats warmStatsForTest()
{
    QMutexLocker lock(&g_depthMutex);
    WarmStats s = g_warmStats;
    s.held = g_planHeld;
    s.cameraMoves = g_planCameraMoves;
    return s;
}

int layerMipCountForTest()
{
    QMutexLocker lock(&g_depthMutex);
    return g_mips.size();
}

void clearDepthCachesForTest()
{
    waitWarmIdleForTest();
    QMutexLocker lock(&g_depthMutex);
    g_mips.clear();
    g_mipBytes = 0;
    g_thumbs.clear();
}

int layerMipsMadeForTest()
{
    QMutexLocker lock(&g_depthMutex);
    return g_mipsMade;
}

qint64 layerMipBytesForTest()
{
    QMutexLocker lock(&g_depthMutex);
    return g_mipBytes;
}

void setMipBudgetForTest(qint64 bytes, qint64 most)
{
    QMutexLocker lock(&g_depthMutex);
    g_mipBudget = bytes > 0 ? bytes : kMipBudget;
    g_mipMost = most > 0 ? most : kMipMost;
}

CameraState clampZoom(const CameraState &state)
{
    CameraState s = state;
    s.zoom = qBound(kMinZoom, s.zoom, kMaxZoom);
    return s;
}

double insideMinZoom(double rotation, const Stage &stage)
{
    if (stage.canvas.isEmpty())
        return 1.0;
    const double r = qDegreesToRadians(rotation);
    const double c = qAbs(std::cos(r)), s = qAbs(std::sin(r));
    const double W = stage.canvas.width(), H = stage.canvas.height();
    const double FW = stage.frame.width(), FH = stage.frame.height();
    // The turned frame's bounding box (fw c + fh s) x (fw s + fh c), with
    // fw = FW / z and fh = FH / z, must fit W x H.
    return qMax((FW * c + FH * s) / W, (FW * s + FH * c) / H);
}

CameraState clampInside(const CameraState &state, const Stage &stage)
{
    CameraState s = clampZoom(state);
    const QSize &canvas = stage.canvas;
    if (canvas.isEmpty())
        return s;
    s.zoom = qMin(kMaxZoom, qMax(s.zoom, insideMinZoom(s.rotation, stage)));
    const double r = qDegreesToRadians(s.rotation);
    const double c = qAbs(std::cos(r)), sn = qAbs(std::sin(r));
    const double fw = stage.frame.width() / s.zoom, fh = stage.frame.height() / s.zoom;
    const double bw = fw * c + fh * sn, bh = fw * sn + fh * c;
    // qBound's own order, written out: at exactly insideMinZoom the box is
    // the canvas give or take a rounding, so the two bounds can cross by
    // ~1e-13 - Debug's qBound asserts on that, Release takes the lower one.
    s.cx = qMax(bw / 2.0, qMin(canvas.width() - bw / 2.0, s.cx));
    s.cy = qMax(bh / 2.0, qMin(canvas.height() - bh / 2.0, s.cy));
    return s;
}

// --- Stay inside with depth (Phase 2C) ------------------------------------------

namespace {
// The centres the frame may have at this zoom and turn: the stage's (the
// paper's) and each edge-reaching depth layer's bounds, with the index of
// the layer that sets each side (-1: the stage). False: none fits.
struct CentreRange
{
    double lo = 0.0, hi = 0.0;
    int loBy = -1, hiBy = -1;
};
bool depthRanges(double zoom, double rotation, const Stage &stage,
                 const QVector<DepthEdge> &edges, CentreRange *x, CentreRange *y)
{
    const double r = qDegreesToRadians(rotation);
    const double c = qAbs(std::cos(r)), sn = qAbs(std::sin(r));
    const double fw = stage.frame.width() / zoom, fh = stage.frame.height() / zoom;
    const double bw = fw * c + fh * sn, bh = fw * sn + fh * c;
    const double W = stage.canvas.width(), H = stage.canvas.height();
    const double c0x = stage.frameCentre().x(), c0y = stage.frameCentre().y();
    *x = CentreRange{bw / 2.0, W - bw / 2.0, -1, -1};
    *y = CentreRange{bh / 2.0, H - bh / 2.0, -1, -1};
    for (int i = 0; i < edges.size(); ++i) {
        const DepthEdge &e = edges.at(i);
        const double a = e.parallax;
        const double d = zoom * (1.0 - a) + a;
        if (a <= 0.0 || d < kNearCut)
            continue; // fixed to the camera, or passed: no bound
        // The footprint: centre c0 + a (c - c0), half extents d * box / 2. It stays
        // inside the layer's art: the stage's edge, or as far past it as the art
        // goes (its kept art, batch B2; 0 before kept art).
        const double hx = d * bw / 2.0, hy = d * bh / 2.0;
        if (e.left) {
            const double lo = c0x - (c0x - hx + e.leftPast) / a;
            if (lo > x->lo) { x->lo = lo; x->loBy = i; }
        }
        if (e.right) {
            const double hi = c0x + (W + e.rightPast - c0x - hx) / a;
            if (hi < x->hi) { x->hi = hi; x->hiBy = i; }
        }
        if (e.top) {
            const double lo = c0y - (c0y - hy + e.topPast) / a;
            if (lo > y->lo) { y->lo = lo; y->loBy = i; }
        }
        if (e.bottom) {
            const double hi = c0y + (H + e.bottomPast - c0y - hy) / a;
            if (hi < y->hi) { y->hi = hi; y->hiBy = i; }
        }
    }
    return x->lo <= x->hi + 1e-9 && y->lo <= y->hi + 1e-9;
}

// THE ART PAST THE STAGE (batch B2): the tight bounds, frame space, of what a layer
// keeps outside its stage (LayerTiles::hiddenBounds), by the tiles' identity and the
// stage's place - worked out once per change, as the edge bits are.
QHash<qint64, QRect> g_hiddenBounds;

QRect hiddenArtOf(const Layer &layer)
{
    if (!layer.tiles || layer.stageRect.isEmpty() || layer.type == QLatin1String("background"))
        return QRect();
    const qint64 key = layer.tiles->key ^ qint64(qHash(layer.stageRect.topLeft(), qHash(layer.stageRect.size())));
    {
        QMutexLocker lock(&g_depthMutex);
        auto it = g_hiddenBounds.constFind(key);
        if (it != g_hiddenBounds.constEnd())
            return it.value();
    }
    const QRect hidden = layertiles::hiddenBounds(*layer.tiles, layer.stageRect);
    QMutexLocker lock(&g_depthMutex);
    if (g_hiddenBounds.size() > 1024)
        g_hiddenBounds.clear(); // tiles long since replaced
    g_hiddenBounds.insert(key, hidden);
    return hidden;
}

// THE EDGE CACHE: which edges a layer's art reaches, by its cacheKey (which
// changes on every edit). Bits: 1 left, 2 top, 4 right, 8 bottom.
QHash<qint64, quint8> g_edgeBits;

quint8 edgeBitsOf(const Layer &layer)
{
    // The edges it reaches are its stage's (batch 6c).
    const qint64 key = layer.placedKey();
    {
        QMutexLocker lock(&g_depthMutex);
        auto it = g_edgeBits.constFind(key);
        if (it != g_edgeBits.constEnd())
            return it.value();
    }
    constexpr int kBand = 2;        // px from the edge
    constexpr int kVisible = 26;    // alpha: 10 % (the user's Q6)
    const QImage image = layer.pixels();
    const QImage img = (image.format() == QImage::Format_ARGB32_Premultiplied
                        || image.format() == QImage::Format_ARGB32)
        ? image
        : image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int w = img.width(), h = img.height();
    quint8 bits = 0;
    auto visible = [&](int x, int y) {
        return qAlpha(reinterpret_cast<const QRgb *>(img.constScanLine(y))[x]) >= kVisible;
    };
    for (int y = 0; y < h && !(bits & 2 && bits & 8); ++y) {
        if (y >= kBand && y < h - kBand)
            y = h - kBand; // only the top and bottom bands
        for (int x = 0; x < w; ++x)
            if (visible(x, y)) {
                bits |= y < kBand ? 2 : 8;
                break;
            }
    }
    for (int y = 0; y < h && !(bits & 1 && bits & 4); ++y) {
        for (int x = 0; x < qMin(kBand, w); ++x)
            if (visible(x, y))
                bits |= 1;
        for (int x = qMax(0, w - kBand); x < w; ++x)
            if (visible(x, y))
                bits |= 4;
    }
    QMutexLocker lock(&g_depthMutex);
    if (g_edgeBits.size() > 1024)
        g_edgeBits.clear(); // keys of images long since edited
    g_edgeBits.insert(key, bits);
    return bits;
}

// HOW FAR ALONG EACH EDGE THE INK GOES (round 4C2, a 3D scene's cut edges): the first and last pixel at 10 % opacity or
// more within 2 px of the side (edgeBitsOf's own band and opacity), down the left and right sides, along the top and the
// bottom; -1: the art does not reach that side. Kept as the edge bits are.
struct InkSpans
{
    int first[4] = {-1, -1, -1, -1}; // left, top, right, bottom
    int last[4] = {-1, -1, -1, -1};
};
QHash<qint64, InkSpans> g_inkSpans;

InkSpans inkSpansOf(const Layer &layer)
{
    const qint64 key = layer.placedKey();
    {
        QMutexLocker lock(&g_depthMutex);
        auto it = g_inkSpans.constFind(key);
        if (it != g_inkSpans.constEnd())
            return it.value();
    }
    constexpr int kBand = 2, kVisible = 26;
    InkSpans spans;
    const QImage image = layer.pixels();
    const QImage img = (image.format() == QImage::Format_ARGB32_Premultiplied || image.format() == QImage::Format_ARGB32)
        ? image
        : image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int w = img.width(), h = img.height();
    auto inked = [&spans](int side, int place) {
        spans.first[side] = spans.first[side] < 0 ? place : qMin(spans.first[side], place);
        spans.last[side] = qMax(spans.last[side], place);
    };
    for (int y = 0; y < h; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < qMin(kBand, w); ++x)
            if (qAlpha(line[x]) >= kVisible)
                inked(0, y);
        for (int x = qMax(0, w - kBand); x < w; ++x)
            if (qAlpha(line[x]) >= kVisible)
                inked(2, y);
        if (y < kBand || y >= h - kBand)
            for (int x = 0; x < w; ++x)
                if (qAlpha(line[x]) >= kVisible) {
                    if (y < kBand)
                        inked(1, x);
                    if (y >= h - kBand)
                        inked(3, x);
                }
    }
    QMutexLocker lock(&g_depthMutex);
    if (g_inkSpans.size() > 1024)
        g_inkSpans.clear(); // keys of images long since edited
    g_inkSpans.insert(key, spans);
    return spans;
}

QVector<CutEdge> cutEdgesOf(const Layer &layer, bool withKept)
{
    QVector<CutEdge> edges;
    if (!layer.hasPixels())
        return edges;
    const InkSpans spans = inkSpansOf(layer);
    const QSize size = layer.pixelSize();
    // What it keeps past the stage (batch B1) is its own art: its edge is where that ends (as depthEdges has it), and
    // runs as far along.
    const QRect hidden = withKept ? hiddenArtOf(layer) : QRect();
    const QRect kept = hidden.isEmpty() ? QRect() : hidden.translated(-layer.stageRect.topLeft());
    for (int side = 0; side < 4; ++side) {
        if (spans.first[side] < 0)
            continue;
        const bool upright = side == 0 || side == 2;
        double from = spans.first[side], to = spans.last[side] + 1.0;
        double out = side == 0 || side == 1 ? 0.0 : side == 2 ? size.width() : size.height();
        if (!kept.isEmpty()) {
            const int pastEach[4] = {-kept.left(), -kept.top(), kept.left() + kept.width() - size.width(),
                                     kept.top() + kept.height() - size.height()};
            const double past = pastEach[side];
            if (past > 0.0) {
                out += side == 0 || side == 1 ? -past : past;
                from = qMin(from, double(upright ? kept.top() : kept.left()));
                to = qMax(to, double(upright ? kept.top() + kept.height() : kept.left() + kept.width()));
            }
        }
        CutEdge edge;
        edge.side = side;
        edge.from = upright ? QPointF(out, from) : QPointF(from, out);
        edge.to = upright ? QPointF(out, to) : QPointF(to, out);
        edges.append(edge);
    }
    return edges;
}

int g_keptReleases = 0; // releaseKeptCopies's runs (round 4G, P1)
} // namespace

void releaseKeptCopies()
{
    // (Round 4G, P1: see ShotCamera.h.) The Play's plan goes first - its queue emptied, so the worker stops after the
    // copy under way - then that copy is waited for, as clearDepthCachesForTest does: a copy finished after the clear
    // would be kept again. Waiting sends no event (the worker never posts to this thread).
    {
        QMutexLocker lock(&g_depthMutex);
        g_planHeld = false;
        g_planCameraMoves = false;
        g_plan.clear();
        g_queue.clear();
        g_planKey.clear();
        g_planPanel.clear();
    }
    waitWarmIdleForTest();
    // Swapped out under the lock and let go of after it: freeing hundreds of MB holds no other thread up.
    QHash<QPair<qint64, int>, MipEntry> mips;
    QHash<QVector<quint64>, ThumbEntry> thumbs;
    QHash<qint64, QRect> hidden;
    QHash<qint64, quint8> edges;
    QHash<qint64, InkSpans> spans;
    {
        QMutexLocker lock(&g_depthMutex);
        mips.swap(g_mips);
        g_mipBytes = 0;
        thumbs.swap(g_thumbs);
        hidden.swap(g_hiddenBounds);
        edges.swap(g_edgeBits);
        spans.swap(g_inkSpans);
        ++g_keptReleases;
    }
}

int thumbCountForTest()
{
    QMutexLocker lock(&g_depthMutex);
    return g_thumbs.size();
}

int keptReleasesForTest()
{
    QMutexLocker lock(&g_depthMutex);
    return g_keptReleases;
}

QVector<DepthEdge> depthEdges(const Panel &panel)
{
    QVector<DepthEdge> out;
    for (const Layer &layer : panel.layers) {
        if (!panel.layerDrawn(layer))
            continue;
        const double a = panel.effectiveParallax(layer);
        if (a <= 0.0 || a == 1.0)
            continue;
        const quint8 bits = edgeBitsOf(layer);
        if (!bits)
            continue;
        DepthEdge e;
        e.parallax = a;
        e.left = bits & 1;
        e.top = bits & 2;
        e.right = bits & 4;
        e.bottom = bits & 8;
        e.name = layer.name;
        // Its real art's edge (batch B2): a layer scaled past the stage keeps what is
        // past it (batch B1), and the frame may go as far as that art goes.
        const QRect hidden = hiddenArtOf(layer);
        if (!hidden.isEmpty()) {
            const QRect stage = layer.stageRect;
            e.leftPast = e.left ? qMax(0, stage.left() - hidden.left()) : 0.0;
            e.topPast = e.top ? qMax(0, stage.top() - hidden.top()) : 0.0;
            e.rightPast = e.right ? qMax(0, hidden.right() - stage.right()) : 0.0;
            e.bottomPast = e.bottom ? qMax(0, hidden.bottom() - stage.bottom()) : 0.0;
        }
        out.append(e);
    }
    return out;
}

CameraState clampInside(const CameraState &state, const Stage &stage,
                        const QVector<DepthEdge> &edges, int *stoppedBy)
{
    if (stoppedBy)
        *stoppedBy = -1;
    CameraState s = clampInside(state, stage);
    if (edges.isEmpty() || stage.canvas.isEmpty())
        return s;
    CentreRange x, y;
    if (!depthRanges(s.zoom, s.rotation, stage, edges, &x, &y)) {
        // No centre fits at this zoom: pushed in by Phase 1D's search.
        const int by = x.lo > x.hi ? (x.loBy >= 0 ? x.loBy : x.hiBy)
                                   : (y.loBy >= 0 ? y.loBy : y.hiBy);
        double lo = s.zoom, hi = s.zoom;
        bool found = false;
        CentreRange tx, ty;
        while (hi < kMaxZoom) {
            hi = qMin(kMaxZoom, hi * 1.05);
            if (depthRanges(hi, s.rotation, stage, edges, &tx, &ty)) {
                found = true;
                break;
            }
            lo = hi;
        }
        if (!found)
            return s; // at the zoom's limit: the stage's clamp stands
        for (int i = 0; i < 40; ++i) {
            const double mid = (lo + hi) / 2.0;
            if (depthRanges(mid, s.rotation, stage, edges, &tx, &ty))
                hi = mid;
            else
                lo = mid;
        }
        s.zoom = hi;
        depthRanges(s.zoom, s.rotation, stage, edges, &x, &y);
        if (stoppedBy)
            *stoppedBy = by;
    }
    // qBound's order written out, as clampInside: at a pushed-in zoom the
    // two bounds can cross by a rounding.
    const double cx = qMax(x.lo, qMin(x.hi, s.cx));
    const double cy = qMax(y.lo, qMin(y.hi, s.cy));
    if (stoppedBy && *stoppedBy < 0) {
        if (cx != s.cx)
            *stoppedBy = cx == x.lo ? x.loBy : x.hiBy;
        if (*stoppedBy < 0 && cy != s.cy)
            *stoppedBy = cy == y.lo ? y.loBy : y.hiBy;
    }
    s.cx = cx;
    s.cy = cy;
    return s;
}

QStringList passedLayers(const Panel &panel, const CameraState &state)
{
    QStringList out;
    for (const Layer &layer : panel.layers)
        if (panel.layerDrawn(layer) && !layerShown(panel.effectiveParallax(layer), state))
            out << layer.name;
    return out;
}

QStringList passedShown(const Panel &panel, const CameraState &state, double at)
{
    return state.view3D ? passedCards(panel, state.view3D->camera, state.view3D->world, at) : passedLayers(panel, state);
}

QString passedText(const QStringList &names)
{
    const QChar l(0x2018), r(0x2019);
    if (names.isEmpty())
        return QString();
    if (names.size() == 1)
        return QStringLiteral("Passed ") + l + names.at(0) + r;
    if (names.size() == 2)
        return QStringLiteral("Passed ") + l + names.at(0) + r + QStringLiteral(", ") + l
            + names.at(1) + r;
    return QStringLiteral("Passed %1 layers").arg(names.size());
}

int depthEdgeCacheCountForTest()
{
    QMutexLocker lock(&g_depthMutex);
    return g_edgeBits.size();
}

double normalisedAngle(double degrees)
{
    double a = std::fmod(degrees, 360.0);
    if (a <= -180.0)
        a += 360.0;
    else if (a > 180.0)
        a -= 360.0;
    return a;
}

int keyIndexAtFrame(const Scene &scene, double sceneFrame, int fps, int filmStart)
{
    // At one frame the anchored key is the one (the pinned sorts after it).
    int found = -1;
    for (int i = 0; i < scene.camera.keys.size(); ++i) {
        const double f = keyFrame(scene, scene.camera.keys.at(i), fps, filmStart);
        if (f >= 0.0 && qAbs(f - sceneFrame) < 0.5) {
            if (!scene.camera.keys.at(i).pinned)
                return i;
            if (found < 0)
                found = i;
        }
    }
    return found;
}

int segmentKeyIndex(const Scene &scene, double sceneFrame, int fps, int filmStart)
{
    // The key whose segment the frame is in: the last live key at or before
    // it (within half a frame counts as at it). Two keys on one frame (Phase
    // 2E, a pinned key met by a retime): the pinned one, which sorts after
    // the anchored and starts the move from there.
    int best = -1;
    double bestFrame = -1.0;
    for (int i = 0; i < scene.camera.keys.size(); ++i) {
        const double f = keyFrame(scene, scene.camera.keys.at(i), fps, filmStart);
        if (f < 0.0 || f >= sceneFrame + 0.5)
            continue;
        const bool later = best < 0 || f > bestFrame + 0.5;
        const bool same = best >= 0 && qAbs(f - bestFrame) < 0.5;
        if (later || (same && scene.camera.keys.at(i).pinned && !scene.camera.keys.at(best).pinned)) {
            best = i;
            bestFrame = f;
        }
    }
    return best;
}

Motion motionBetween(const CameraState &from, const CameraState &to, const Stage &stage)
{
    Motion m;
    if (from.zoom > 0.0 && to.zoom > 0.0) {
        const double ratio = to.zoom / from.zoom;
        if (ratio > 1.01)
            m.zoom = 1;
        else if (ratio < 1.0 / 1.01)
            m.zoom = -1;
    }
    const QPointF travel(to.cx - from.cx, to.cy - from.cy);
    if (std::hypot(travel.x(), travel.y()) > 0.02 * stage.frame.width())
        m.pan = travel;
    const double turn = normalisedAngle(to.rotation - from.rotation);
    if (turn > 0.5)
        m.rotate = 1;
    else if (turn < -0.5)
        m.rotate = -1;
    return m;
}

Motion segmentMotion(const Scene &scene, double sceneFrame, int fps, const Stage &stage,
                     int filmStart)
{
    // The live keys in evaluate()'s order: by frame, and at one frame the
    // anchored key before the pinned one.
    struct Live
    {
        double frame;
        const CameraKey *key;
    };
    QVector<Live> live;
    for (const CameraKey &key : scene.camera.keys) {
        const double f = keyFrame(scene, key, fps, filmStart);
        if (f >= 0.0)
            live.append({f, &key});
    }
    std::stable_sort(live.begin(), live.end(), [](const Live &a, const Live &b) {
        if (a.frame != b.frame)
            return a.frame < b.frame;
        return !a.key->pinned && b.key->pinned;
    });
    // The segment: the last live key at or before the frame (within half a
    // frame counts as at it, as segmentKeyIndex has it), and the next one.
    int at = -1;
    for (int i = 0; i < live.size(); ++i)
        if (live.at(i).frame < sceneFrame + 0.5)
            at = i;
    if (at < 0 || at + 1 >= live.size() || live.at(at).key->ease == Ease::Hold)
        return Motion();
    return motionBetween(live.at(at).key->state, live.at(at + 1).key->state, stage);
}

QVector<double> liveKeyFrames(const Scene &scene, int fps, int filmStart)
{
    QVector<double> frames;
    for (const CameraKey &key : scene.camera.keys) {
        const double f = keyFrame(scene, key, fps, filmStart);
        if (f >= 0.0)
            frames.append(f);
    }
    std::sort(frames.begin(), frames.end());
    return frames;
}

QPainterPath motionGlyphPath(const QPolygonF &quad, const Motion &motion,
                             const QPointF &screenPanDir, double scale)
{
    QPainterPath path;
    if (quad.size() < 4 || !motion.any() || !(scale > 0.0))
        return path;
    // Built in the frame's own axes - x along its top edge, y down its left
    // edge, the origin at its first corner - and mapped onto the quad, so a
    // turned or mirrored frame carries its glyphs with it.
    const double w = QLineF(quad.at(0), quad.at(1)).length();
    const double h = QLineF(quad.at(0), quad.at(3)).length();
    if (w < 1e-6 || h < 1e-6)
        return path;
    const QPointF ex = (quad.at(1) - quad.at(0)) / w, ey = (quad.at(3) - quad.at(0)) / h;
    const QTransform toQuad(ex.x(), ex.y(), ey.x(), ey.y(), quad.at(0).x(), quad.at(0).y());
    const double s = scale;
    QPainterPath local;
    auto head = [&](const QPointF &tip, const QPointF &u) { // u: the unit way it points
        const QPointF n(-u.y(), u.x());
        const QPointF back = tip - u * (5.16 * s); // 6.3 px barbs at 35 degrees
        local.moveTo(tip);
        local.lineTo(back + n * (3.61 * s));
        local.moveTo(tip);
        local.lineTo(back - n * (3.61 * s));
    };
    auto arrow = [&](const QPointF &from, const QPointF &to) {
        const QPointF d = to - from;
        const double l = std::hypot(d.x(), d.y());
        if (l < 1e-9)
            return;
        local.moveTo(from);
        local.lineTo(to);
        head(to, d / l);
    };
    const QPointF corner[4] = {QPointF(0, 0), QPointF(w, 0), QPointF(w, h), QPointF(0, h)};
    const QPointF inward[4] = {QPointF(1, 1), QPointF(-1, 1), QPointF(-1, -1), QPointF(1, -1)};
    if (motion.zoom != 0) {
        for (int i = 0; i < 4; ++i) {
            const QPointF a = corner[i] + inward[i] * (6.0 * s);         // 6 px in from both edges
            const QPointF b = corner[i] + inward[i] * ((6.0 + 9.9) * s); // 14 px on the 45 degree line
            if (motion.zoom > 0)
                arrow(a, b); // Push In: pointing in
            else
                arrow(b, a); // Pull Out: pointing at the corner
        }
    }
    const double travel = std::hypot(screenPanDir.x(), screenPanDir.y());
    if (!motion.pan.isNull() && travel > 1e-9) {
        // The way the frame travels, in its own axes.
        const QPointF u(QPointF::dotProduct(screenPanDir, ex) / travel,
                        QPointF::dotProduct(screenPanDir, ey) / travel);
        const double slope = std::tan(qDegreesToRadians(22.5));
        auto chevron = [&](const QPointF &mid, const QPointF &t) {
            const QPointF n(-t.y(), t.x());
            local.moveTo(mid + t * (3.0 * s) + n * (4.0 * s));
            local.lineTo(mid + t * (8.0 * s));
            local.lineTo(mid + t * (3.0 * s) - n * (4.0 * s));
        };
        if (qAbs(u.y()) <= qAbs(u.x()) * slope) { // a pan: on the top and the bottom edge
            const QPointF t(u.x() > 0.0 ? 1.0 : -1.0, 0.0);
            chevron(QPointF(w / 2.0, 0.0), t);
            chevron(QPointF(w / 2.0, h), t);
        } else if (qAbs(u.x()) <= qAbs(u.y()) * slope) { // a tilt: on the two sides
            const QPointF t(0.0, u.y() > 0.0 ? 1.0 : -1.0);
            chevron(QPointF(0.0, h / 2.0), t);
            chevron(QPointF(w, h / 2.0), t);
        } else { // diagonal: an arrow behind each corner, along the travel
            for (const QPointF &c : corner) {
                const QPointF tip = c - u * (7.0 * s);
                arrow(tip - u * (15.0 * s), tip);
            }
        }
    }
    if (motion.rotate != 0) {
        // Over the top edge, outside the frame: clockwise runs from the
        // left end over to the right one and turns down at it.
        const double r = 12.0 * s;
        const QPointF centre(w / 2.0, -3.6 * s);
        const QRectF box(centre.x() - r, centre.y() - r, 2.0 * r, 2.0 * r);
        if (motion.rotate > 0) {
            local.moveTo(centre.x() - r, centre.y());
            local.arcTo(box, 180.0, -180.0);
            head(QPointF(centre.x() + r, centre.y()), QPointF(0.0, 1.0));
        } else {
            local.moveTo(centre.x() + r, centre.y());
            local.arcTo(box, 0.0, 180.0);
            head(QPointF(centre.x() - r, centre.y()), QPointF(0.0, 1.0));
        }
    }
    return toQuad.map(local);
}

QString timecodeText(int filmFrame, int fps)
{
    fps = qMax(1, fps);
    filmFrame = qMax(0, filmFrame);
    const int ff = filmFrame % fps;
    const int totalSec = filmFrame / fps;
    return QStringLiteral("%1:%2:%3:%4")
        .arg(totalSec / 3600, 2, 10, QChar('0'))
        .arg((totalSec / 60) % 60, 2, 10, QChar('0'))
        .arg(totalSec % 60, 2, 10, QChar('0'))
        .arg(ff, 2, 10, QChar('0'));
}

namespace {

QJsonArray vec3Json(const Vec3 &v)
{
    return QJsonArray{v.x, v.y, v.z};
}

bool vec3FromJson(const QJsonValue &value, Vec3 *out)
{
    const QJsonArray a = value.toArray();
    if (a.size() != 3)
        return false;
    const Vec3 v(a.at(0).toDouble(qQNaN()), a.at(1).toDouble(qQNaN()), a.at(2).toDouble(qQNaN()));
    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
        return false;
    *out = v;
    return true;
}

// One list of keys: the 2D camera's framing (x, y, zoom, rotation), or with `with3D` the 3D camera's (round 4B).
QJsonArray keyListJson(const Scene &scene, const QVector<CameraKey> &list, const QPointF &frameOrigin, bool with3D)
{
    QJsonArray keys;
    for (const CameraKey &key : list) {
        QJsonObject k;
        if (key.pinned) { // Phase 2E: its time, stranded or not
            k[QStringLiteral("pinned")] = true;
            k[QStringLiteral("time")] = key.time;
        } else {
            const int index = panelIndexOfUid(scene, key.panelUid);
            if (index < 0)
                continue; // inert: its panel is deleted
            k[QStringLiteral("panel")] = index;
            k[QStringLiteral("at")] = key.at;
        }
        if (with3D) {
            const CameraState3D &s = key.state3D;
            k[QStringLiteral("place")] = vec3Json(s.place);
            k[QStringLiteral("pan")] = s.pan;
            k[QStringLiteral("tilt")] = s.tilt;
            k[QStringLiteral("roll")] = s.roll;
            k[QStringLiteral("lens")] = s.lens;
            if (s.hasTarget) {
                k[QStringLiteral("target")] = vec3Json(s.target);
                // VERSION 12 (round 4C): the layer it is on, by name, and where on it (without: its centre).
                if (s.targetKind == TargetKind::Layer || s.targetKind == TargetKind::LayerPoint)
                    k[QStringLiteral("targetLayer")] = s.targetLayer;
                if (s.targetKind == TargetKind::LayerPoint)
                    k[QStringLiteral("targetAt")] = vec3Json(s.targetAt);
            }
            if (key.orbit != 0.0) { // version 12 too: the move that starts here goes round
                k[QStringLiteral("orbit")] = key.orbit;
                k[QStringLiteral("pivot")] = vec3Json(key.pivot);
            }
            if (key.path != MovePath::AsIn2D) // VERSION 13 (round 4D): the path of the move that starts here
                k[QStringLiteral("path")] =
                    key.path == MovePath::Curved ? QStringLiteral("curved") : QStringLiteral("straight");
        } else {
            k[QStringLiteral("x")] = key.state.cx - frameOrigin.x();
            k[QStringLiteral("y")] = key.state.cy - frameOrigin.y();
            k[QStringLiteral("zoom")] = key.state.zoom;
            k[QStringLiteral("rotation")] = key.state.rotation;
        }
        k[QStringLiteral("ease")] = easeName(key.ease);
        keys.append(k);
    }
    return keys;
}

QJsonObject keysJson(const Scene &scene, const QPointF &frameOrigin)
{
    const SceneCamera &camera = scene.camera;
    const QJsonArray keys = keyListJson(scene, camera.keys2D(), frameOrigin, false);
    if (!camera.made3D) {
        // A scene never switched to 3D writes exactly what it wrote before round 4B.
        if (keys.isEmpty())
            return QJsonObject();
        QJsonObject root;
        root[QStringLiteral("keys")] = keys;
        return root;
    }
    // VERSION 11: the scene's 3D camera - whether it is in use, its lens, its own keys, and the 2D keys' print when it
    // last went back to 2D (answer 2) - beside the 2D keys, which stay "keys".
    QJsonObject root;
    root[QStringLiteral("keys")] = keys;
    root[QStringLiteral("is3D")] = camera.is3D;
    root[QStringLiteral("lens3D")] = camera.lens3D;
    root[QStringLiteral("keys3D")] = keyListJson(scene, camera.keys3D(), frameOrigin, true);
    if (camera.print2D != 0)
        root[QStringLiteral("print2D")] = QString::number(camera.print2D);
    // VERSION 15 (round 4E): the scene's drawings Depth-Tested; without, Layer Order (the default).
    if (camera.depthTested)
        root[QStringLiteral("drawings")] = QStringLiteral("depthTested");
    return root;
}

} // namespace

QJsonObject toJson(const Scene &scene)
{
    return keysJson(scene, QPointF());
}

QJsonObject toFrameSpaceJson(const Scene &scene, const QPointF &frameOrigin)
{
    return keysJson(scene, frameOrigin);
}

bool writesTargetOrOrbit(const Scene &scene)
{
    if (!scene.camera.made3D)
        return false;
    for (const CameraKey &key : scene.camera.keys3D())
        if ((key.state3D.hasTarget || key.orbit != 0.0) && (key.pinned || panelIndexOfUid(scene, key.panelUid) >= 0))
            return true;
    return false;
}

bool writesPath(const Scene &scene)
{
    if (!scene.camera.made3D)
        return false;
    for (const CameraKey &key : scene.camera.keys3D())
        if (key.path != MovePath::AsIn2D && (key.pinned || panelIndexOfUid(scene, key.panelUid) >= 0))
            return true;
    return false;
}

void keysToStage(Scene &scene, const QPointF &frameOrigin)
{
    // The 2D keys, whichever list holds them (round 4B). A 3D key's framing is in metres: its 2D one is made again
    // from it (refreshNearest2D).
    for (CameraKey &key : scene.camera.is3D ? scene.camera.other : scene.camera.keys) {
        key.state.cx += frameOrigin.x();
        key.state.cy += frameOrigin.y();
    }
    refreshNearest2D(scene);
}

namespace {
// A list of keys from the file; a key out of range is dropped and counted.
QVector<CameraKey> keyListFromJson(const QJsonArray &keys, const Scene &scene, bool with3D, int *bad)
{
    QVector<CameraKey> out;
    for (const QJsonValue &v : keys) {
        const QJsonObject k = v.toObject();
        const bool pinned = k.value(QStringLiteral("pinned")).toBool(false);
        const double time = k.value(QStringLiteral("time")).toDouble(-1.0);
        const int index = k.value(QStringLiteral("panel")).toInt(-1);
        const double at = k.value(QStringLiteral("at")).toDouble(-1.0);
        const bool where = pinned
            ? std::isfinite(time) && time >= 0.0
            : index >= 0 && index < scene.panels.size() && std::isfinite(at) && at >= 0.0
                && at <= 1.0;
        CameraState s;
        CameraState3D s3;
        double orbit = 0.0;
        Vec3 pivot;
        bool ok = where;
        if (with3D) {
            ok = ok && vec3FromJson(k.value(QStringLiteral("place")), &s3.place);
            s3.pan = k.value(QStringLiteral("pan")).toDouble(qQNaN());
            s3.tilt = k.value(QStringLiteral("tilt")).toDouble(qQNaN());
            s3.roll = k.value(QStringLiteral("roll")).toDouble(qQNaN());
            s3.lens = k.value(QStringLiteral("lens")).toDouble(qQNaN());
            ok = ok && std::isfinite(s3.pan) && std::isfinite(s3.tilt) && s3.tilt >= -90.0 && s3.tilt <= 90.0
                && std::isfinite(s3.roll) && std::isfinite(s3.lens) && s3.lens >= kLens3DLeast
                && s3.lens <= kLens3DMost;
            if (k.contains(QStringLiteral("target"))) {
                s3.hasTarget = true;
                ok = ok && vec3FromJson(k.value(QStringLiteral("target")), &s3.target);
                s3.targetLayer = k.value(QStringLiteral("targetLayer")).toString();
                if (!s3.targetLayer.isEmpty()) {
                    const bool on = k.contains(QStringLiteral("targetAt"));
                    s3.targetKind = on ? TargetKind::LayerPoint : TargetKind::Layer;
                    ok = ok && (!on || vec3FromJson(k.value(QStringLiteral("targetAt")), &s3.targetAt));
                }
            }
            if (k.contains(QStringLiteral("orbit"))) {
                // An orbit that cannot be read is a straight move: the key itself is sound.
                orbit = k.value(QStringLiteral("orbit")).toDouble(qQNaN());
                if (!std::isfinite(orbit) || std::abs(orbit) > 360.0
                    || !vec3FromJson(k.value(QStringLiteral("pivot")), &pivot))
                    orbit = 0.0;
            }
        } else {
            s.cx = k.value(QStringLiteral("x")).toDouble(qQNaN());
            s.cy = k.value(QStringLiteral("y")).toDouble(qQNaN());
            s.zoom = k.value(QStringLiteral("zoom")).toDouble(qQNaN());
            s.rotation = k.value(QStringLiteral("rotation")).toDouble(qQNaN());
            ok = ok && std::isfinite(s.cx) && std::isfinite(s.cy)
                && std::isfinite(s.zoom) && s.zoom >= 0.01 && s.zoom <= 100.0
                && std::isfinite(s.rotation);
        }
        if (!ok) {
            ++*bad;
            continue;
        }
        CameraKey key;
        if (pinned) {
            key.pinned = true;
            key.time = time;
        } else {
            key.panelUid = scene.panels.at(index)->uid.value();
            key.at = at;
        }
        key.state = s;
        key.state3D = s3;
        key.orbit = orbit;
        if (with3D) { // (an unknown word is a move as before round 4D: the key itself is sound)
            const QString path = k.value(QStringLiteral("path")).toString();
            key.path = path == QLatin1String("curved") ? MovePath::Curved
                : path == QLatin1String("straight")   ? MovePath::Straight
                                                      : MovePath::AsIn2D;
        }
        key.pivot = pivot;
        key.ease = easeFromName(k.value(QStringLiteral("ease")).toString());
        out.append(key);
    }
    return out;
}
} // namespace

void fromJson(const QJsonObject &obj, Scene &scene, int *dropped)
{
    scene.camera = SceneCamera();
    int bad = 0;
    scene.camera.keys = keyListFromJson(obj.value(QStringLiteral("keys")).toArray(), scene, false, &bad);
    if (obj.contains(QStringLiteral("keys3D"))) {
        // VERSION 11 (round 4B): the scene's 3D camera. Its lens within the 3D camera's range; its keys' 2D framings
        // are the nearest ones (nearest2D), in the keys' space - keysToStage moves them with the 2D keys.
        SceneCamera &camera = scene.camera;
        camera.made3D = true;
        camera.lens3D = qBound(kLens3DLeast, obj.value(QStringLiteral("lens3D")).toDouble(kSwitchLensMm), kLens3DMost);
        if (!std::isfinite(camera.lens3D))
            camera.lens3D = kSwitchLensMm;
        camera.print2D = obj.value(QStringLiteral("print2D")).toString().toULongLong();
        // VERSION 15 (round 4E): an unknown word is Layer Order, the default (nothing is hidden that the file did not ask).
        camera.depthTested = obj.value(QStringLiteral("drawings")).toString() == QLatin1String("depthTested");
        camera.other = keyListFromJson(obj.value(QStringLiteral("keys3D")).toArray(), scene, true, &bad);
        if (obj.value(QStringLiteral("is3D")).toBool(false)) {
            camera.keys.swap(camera.other);
            camera.is3D = true;
        }
        refreshNearest2D(scene); // the 3D keys' 2D framings, in the keys' space
    }
    if (dropped)
        *dropped = bad;
}

void remapForResize(SceneCamera &camera, const Stage &oldStage,
                    const Stage &newStage, const QPoint &offset)
{
    if (oldStage.frame.isEmpty() || newStage.frame.isEmpty())
        return;
    const double k = newStage.frame.width() / double(oldStage.frame.width());
    // Both lists' 2D framings (round 4B: a 3D key's is its nearest one, which moves the same way).
    for (QVector<CameraKey> *list : {&camera.keys, &camera.other})
        for (CameraKey &key : *list) {
            key.state.cx += offset.x();
            key.state.cy += offset.y();
            key.state.zoom *= k;
        }
    // A 3D key's place: the set's metres across are the frame's pixels over k (the frame centre-anchored, as the art
    // is), its distance to the picture plane over k as the zoom is - exactly the 2D keys' change for a camera aimed
    // straight ahead. A target is a point of the set: across over k, its depth as it was.
    if (k != 1.0)
        for (CameraKey &key : camera.is3D ? camera.keys : camera.other) {
            CameraState3D &s = key.state3D;
            s.place.x /= k;
            s.place.y /= k;
            s.place.z = (kPlaneMetres + s.place.z) / k - kPlaneMetres;
            if (s.hasTarget) {
                s.target.x /= k;
                s.target.y /= k;
            }
            key.pivot.x /= k; // an orbit's pivot is a point of the set too (round 4C)
            key.pivot.y /= k;
        }
}

// --- The quick moves (Phase 1D) ----------------------------------------------

QString quickMoveLabel(QuickMove move)
{
    switch (move) {
    case QuickMove::PushIn: return QStringLiteral("Push In");
    case QuickMove::PullOut: return QStringLiteral("Pull Out");
    case QuickMove::PanLeft: return QStringLiteral("Pan Left");
    case QuickMove::PanRight: return QStringLiteral("Pan Right");
    case QuickMove::TiltUp: return QStringLiteral("Tilt Up");
    case QuickMove::TiltDown: return QStringLiteral("Tilt Down");
    case QuickMove::RotateLeft: return QStringLiteral("Rotate Left");
    case QuickMove::RotateRight: return QStringLiteral("Rotate Right");
    case QuickMove::TruckLeft: return QStringLiteral("Truck Left");
    case QuickMove::TruckRight: return QStringLiteral("Truck Right");
    case QuickMove::CraneUp: return QStringLiteral("Crane Up");
    case QuickMove::CraneDown: return QStringLiteral("Crane Down");
    case QuickMove::OrbitLeft: return QStringLiteral("Orbit Left");
    case QuickMove::OrbitRight: return QStringLiteral("Orbit Right");
    }
    return QString();
}

bool quickMoveIs3DOnly(QuickMove move)
{
    return move >= QuickMove::TruckLeft;
}

namespace {

bool sameFraming(const CameraState &a, const CameraState &b)
{
    return qAbs(a.cx - b.cx) < 0.5 && qAbs(a.cy - b.cy) < 0.5
        && qAbs(a.zoom / b.zoom - 1.0) < 1e-6 && qAbs(a.rotation - b.rotation) < 1e-6;
}

// A pan or tilt with Stay inside on, at zoom `z`: the START as near the
// given one as the move allows (where it is; else slid back along the move
// so the whole distance stays on the artwork). False: it does not fit.
// With depth (Phase 2C) every clamp is clampInside's with the panel's
// edge-reaching layers; *by: the layer that held the END in (-1: the stage).
bool travelFits(const CameraState &start, double z, double dx, double dy,
                const Stage &stage, const QVector<DepthEdge> &edges,
                CameraState *s, CameraState *e, int *by = nullptr)
{
    CameraState a = start;
    a.zoom = z;
    a = clampInside(a, stage, edges);
    const double tx = dx / z, ty = dy / z; // the move scales with the frame
    CameraState b = a;
    b.cx += tx;
    b.cy += ty;
    int endBy = -1;
    CameraState bc = clampInside(b, stage, edges, &endBy);
    if (by)
        *by = endBy;
    if (qAbs(bc.cx - b.cx) < 0.5 && qAbs(bc.cy - b.cy) < 0.5) {
        *s = a;
        *e = bc;
        return true;
    }
    // Slide the start back: the end where the artwork lets it be, the start
    // the whole distance behind it.
    CameraState a2 = bc;
    a2.cx -= tx;
    a2.cy -= ty;
    const CameraState a2c = clampInside(a2, stage, edges);
    if (qAbs(a2c.cx - a2.cx) < 0.5 && qAbs(a2c.cy - a2.cy) < 0.5) {
        *s = a2c;
        *e = bc;
        return true;
    }
    return false;
}

} // namespace

QuickFrames quickMove(QuickMove move, const CameraState &start,
                      const QuickAmounts &amounts, const Stage &stage,
                      bool stayInside)
{
    return quickMove(move, start, amounts, stage, stayInside, QVector<DepthEdge>());
}

QuickFrames quickMove(QuickMove move, const CameraState &start,
                      const QuickAmounts &amounts, const Stage &stage,
                      bool stayInside, const QVector<DepthEdge> &edges)
{
    QuickFrames r;
    r.start = stayInside ? clampInside(start, stage, edges) : clampZoom(start);
    r.placedStart = r.start;
    int lastBy = -1; // the depth layer behind the latest clamp that held
    auto place = [&](const CameraState &s) {
        if (!stayInside)
            return clampZoom(s);
        int by = -1;
        const CameraState c = clampInside(s, stage, edges, &by);
        if (by >= 0)
            lastBy = by;
        return c;
    };
    switch (move) {
    case QuickMove::PushIn: {
        CameraState e = r.start;
        e.zoom *= amounts.zoom;
        r.end = place(e);
        break;
    }
    case QuickMove::PullOut: {
        CameraState e = r.start;
        e.zoom /= amounts.zoom;
        r.end = place(e);
        if (stayInside && r.end.zoom >= r.start.zoom * (1.0 - 1e-9)) {
            // No room to pull out (decision 4): start pushed in by the Zoom,
            // end at the whole artwork - with a margin, the largest framing
            // the stage holds (Phase 2A).
            const double whole = insideMinZoom(r.start.rotation, stage);
            CameraState s = r.start;
            s.zoom = whole * amounts.zoom;
            r.start = place(s);
            CameraState w = r.start;
            w.zoom = whole;
            r.end = place(w);
        }
        break;
    }
    case QuickMove::PanLeft:
    case QuickMove::PanRight:
    case QuickMove::TiltUp:
    case QuickMove::TiltDown: {
        // Along the frame's own axes: x = (cos r, sin r), y = (-sin r, cos r)
        // in canvas px (y down, the rotation clockwise). The distance at zoom
        // 1 is the Move's share of the FRAME (the canvas without a margin);
        // it scales as 1 / zoom.
        const double rad = qDegreesToRadians(r.start.rotation);
        const bool pan = move == QuickMove::PanLeft || move == QuickMove::PanRight;
        const double sign = (move == QuickMove::PanRight || move == QuickMove::TiltDown) ? 1.0 : -1.0;
        const double d = sign * amounts.move * (pan ? stage.frame.width() : stage.frame.height());
        const double dx = pan ? d * std::cos(rad) : -d * std::sin(rad);
        const double dy = pan ? d * std::sin(rad) : d * std::cos(rad);
        if (!stayInside) {
            CameraState e = r.start;
            e.cx += dx / e.zoom;
            e.cy += dy / e.zoom;
            r.end = e;
            break;
        }
        // Decision 3: the start gives way just enough - slid back, then
        // pushed in (the smallest zoom that fits, found by halving).
        CameraState s, e;
        int by = -1;
        const bool fitsHere = travelFits(r.start, r.start.zoom, dx, dy, stage, edges, &s, &e, &by);
        if (by >= 0)
            lastBy = by; // what held the END in at the start's own zoom
        if (fitsHere) {
            r.start = s;
            r.end = e;
            break;
        }
        double lo = r.start.zoom, hi = lo;
        bool found = false;
        while (hi < kMaxZoom) {
            hi = qMin(kMaxZoom, hi * 1.05);
            if (travelFits(r.start, hi, dx, dy, stage, edges, &s, &e)) {
                found = true;
                break;
            }
            lo = hi;
        }
        if (!found) {
            r.end = r.start;
            break;
        }
        for (int i = 0; i < 40; ++i) {
            const double mid = (lo + hi) / 2.0;
            CameraState ms, me;
            if (travelFits(r.start, mid, dx, dy, stage, edges, &ms, &me))
                hi = mid;
            else
                lo = mid;
        }
        travelFits(r.start, hi, dx, dy, stage, edges, &s, &e);
        r.start = s;
        r.end = e;
        break;
    }
    case QuickMove::RotateLeft:
    case QuickMove::RotateRight: {
        CameraState e = r.start;
        e.rotation = normalisedAngle(e.rotation
                                     + (move == QuickMove::RotateRight ? amounts.turn
                                                                       : -amounts.turn));
        if (stayInside) {
            // Decision 3: the START gives way - pushed in just enough that
            // the turned frame fits at the same zoom, so the move stays a
            // pure turn (no zoom hidden in it).
            CameraState s = r.start;
            s.zoom = qMax(s.zoom, insideMinZoom(e.rotation, stage));
            e.zoom = s.zoom;
            e = place(e);
            s.cx = e.cx;
            s.cy = e.cy;
            r.start = place(s);
            e.cx = r.start.cx;
            e.cy = r.start.cy;
        }
        r.end = place(e);
        break;
    }
    default: // a 3D scene's own moves (Camera3D.h, quickMove3D): no 2D camera makes them
        r.end = r.start;
        break;
    }
    r.moves = !sameFraming(r.start, r.end);
    // The START gave way (Phase 2C's note): name the depth layer behind it.
    if (r.moves && !sameFraming(r.placedStart, r.start) && lastBy >= 0
        && lastBy < edges.size()) {
        r.stoppedBy = edges.at(lastBy).name;
        r.stoppedByDepth = edges.at(lastBy).parallax;
    }
    return r;
}

} // namespace shotcam

// SankoTV CAMERA family, section (c4a) - PERMANENT (Camera Phase 4, round 4A, 2026-12-12; the plan is
// Documents\SankoTV-Design\camera\phase4-plan.md with Figma C4-1, approved with its fixes F1-F8 and the user's
// eleven answers). The 3D shot camera's engine, with no UI yet: its state, keys and evaluation (src/camera/Camera3D),
// a panel's drawings as cards and its 3D layers as models through it (src/camera/Shot3D), the set's pictures and the
// depth picture (src/scene3d/ModelRenderer, drawSet).
//
// THE CHECK THE ROUND STANDS ON (the user's (d)): a 2D scene switched to 3D gives the same picture, pixel for pixel,
// at its keys and on the frames between them - a push-in that keeps the 2D zoom's log curve, a roll past 180 degrees
// and a card the camera has passed among them. Each check has a control that shows it can fail; the round's red runs
// (HANDOFF) break the code itself. None is judged by the clock.
//
// SANKO_CAMERA_ONLY=c4a runs this section alone; c4m runs the measurements (never judged).

#include "Camera3DChecks.h"

#include "camera/Camera3D.h"
#include "camera/Shot3D.h"
#include "camera/ShotCamera.h"
#include "export/MovieEncoder.h"
#include "StoryboardModel.h"

#include "Model3D.h"
#include "ModelRenderer.h"
#include "View3D.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QPainter>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h> // the (c4m) measurement: the process's memory as Windows counts it

namespace {

using namespace shotcam;

QString num(double v, int digits = 6)
{
    return QString::number(v, 'g', digits);
}

// ---- the depth scene ------------------------------------------------------------------------------------------
// The family's (dp) scene (CameraTest.cpp, depthPanel): Sky 0 %, Mountains 50 %, House on the picture plane, Bush
// 150 %, each a card with line work, a 40 px MARKER square in its own colour, and an 80 px patch of a one-pixel
// checker - so that a quarter of a pixel's difference in where a card lands shows in the picture.
struct Marker
{
    const char *name;
    QPointF centre;
    QColor colour;
    double depth;
};
const Marker kMarkers[4] = {{"Sky", {300, 260}, QColor(220, 30, 30), 0.0},
                            {"Mountains", {900, 500}, QColor(30, 170, 60), 0.5},
                            {"House", {1400, 620}, QColor(30, 60, 220), 1.0},
                            {"Bush", {620, 820}, QColor(200, 30, 200), 1.5}};

Panel *depthPanel(const QSize &size = QSize(1920, 1080))
{
    Panel *panel = makeBlankPanel(size);
    panel->layers.removeLast();
    for (int i = 0; i < 4; ++i) {
        const Marker &mk = kMarkers[i];
        Layer layer = makeRasterLayer(QString::fromLatin1(mk.name), size);
        QPainter p(&layer.image);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(mk.colour.darker(150), 3));
        for (int k = 0; k < 6; ++k)
            p.drawLine(QPointF(160 * (i + 1) + 90 * k, 960), QPointF(160 * (i + 1) + 90 * k + 300, 1060));
        p.setRenderHint(QPainter::Antialiasing, false);
        const QPoint at = (mk.centre + QPointF(40, -40)).toPoint();
        for (int y = 0; y < 80; ++y)
            for (int x = y % 2; x < 80; x += 2)
                p.fillRect(QRect(at.x() + x, at.y() + y, 1, 1), mk.colour.darker(200));
        p.fillRect(QRectF(mk.centre - QPointF(20, 20), QSizeF(40, 40)), mk.colour);
        if (i == 3) // the Bush: a mark by the stage's centre too, in view while the push-in nears it
            p.fillRect(QRectF(965, 545, 30, 30), mk.colour);
        p.end();
        layer.parallax = mk.depth;
        panel->layers.append(layer);
    }
    panel->activeLayerIndex = 1;
    panel->setLength(3 * 24, 24); // 3 s
    return panel;
}

CameraKey keyAt(const Panel &panel, double at, double cx, double cy, double zoom, double rotation,
                Ease ease = Ease::Linear)
{
    CameraKey k;
    k.panelUid = panel.uid.value();
    k.at = at;
    k.state.cx = cx;
    k.state.cy = cy;
    k.state.zoom = zoom;
    k.state.rotation = rotation;
    k.ease = ease;
    return k;
}

CameraKey3D key3At(const Panel &panel, double at, const CameraState3D &state, Ease ease = Ease::Linear)
{
    CameraKey3D k;
    k.timing.panelUid = panel.uid.value();
    k.timing.at = at;
    k.timing.ease = ease;
    k.state = state;
    return k;
}

// How two pictures differ: how many pixels, and by how much at most (any of red, green, blue).
struct Diff
{
    int count = 0;
    int most = 0;
};
Diff differ(const QImage &a, const QImage &b)
{
    Diff d;
    if (a.size() != b.size()) {
        d.count = -1;
        return d;
    }
    const QImage x = a.convertToFormat(QImage::Format_RGBX8888), y = b.convertToFormat(QImage::Format_RGBX8888);
    for (int r = 0; r < x.height(); ++r) {
        const uchar *p = x.constScanLine(r), *q = y.constScanLine(r);
        for (int c = 0; c < x.width(); ++c) {
            int most = 0;
            for (int k = 0; k < 3; ++k)
                most = qMax(most, qAbs(int(p[4 * c + k]) - int(q[4 * c + k])));
            if (most > 0) {
                ++d.count;
                d.most = qMax(d.most, most);
            }
        }
    }
    return d;
}

// The mean colour of the 5 x 5 pixels about `at`.
QColor around(const QImage &image, const QPointF &at)
{
    const QImage x = image.convertToFormat(QImage::Format_ARGB32);
    int r = 0, g = 0, b = 0, n = 0;
    for (int dy = -2; dy <= 2; ++dy)
        for (int dx = -2; dx <= 2; ++dx) {
            const QPoint p = (at + QPointF(dx, dy)).toPoint();
            if (!x.rect().contains(p))
                continue;
            const QColor c = x.pixelColor(p);
            r += c.red();
            g += c.green();
            b += c.blue();
            ++n;
        }
    return n ? QColor(r / n, g / n, b / n) : QColor();
}

bool near3(const QColor &a, const QColor &b, int tol = 12)
{
    return qAbs(a.red() - b.red()) <= tol && qAbs(a.green() - b.green()) <= tol && qAbs(a.blue() - b.blue()) <= tol;
}

QString colourText(const QColor &c)
{
    return QStringLiteral("(%1,%2,%3)").arg(c.red()).arg(c.green()).arg(c.blue());
}

bool hasColour(const QImage &image, const QColor &colour)
{
    const QImage x = image.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < x.height(); ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(x.constScanLine(y));
        for (int c = 0; c < x.width(); ++c)
            if (near3(QColor(row[c]), colour, 6))
                return true;
    }
    return false;
}

// ---- models made here -------------------------------------------------------------------------------------------
// A box `size` wide, high and deep about its own centre (0, 0, 0), one colour, every face its own corners and normal
// (counter-clockwise seen from outside).
sanko3d::Model boxModel(const QVector3D &size, const QColor &colour)
{
    sanko3d::Model m;
    m.name = QStringLiteral("box");
    m.format = QStringLiteral("made");
    sanko3d::Material material;
    material.base = QVector4D(colour.redF(), colour.greenF(), colour.blueF(), 1.0f);
    m.materials.append(material);
    const float x0 = -size.x() / 2, y0 = -size.y() / 2, z0 = -size.z() / 2;
    const float x1 = -x0, y1 = -y0, z1 = -z0;
    struct Face
    {
        QVector3D n;
        QVector3D c[4];
    };
    const Face faces[6] = {
        {{0, 0, 1}, {{x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}}},
        {{0, 0, -1}, {{x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}}},
        {{1, 0, 0}, {{x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}}},
        {{-1, 0, 0}, {{x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}}},
        {{0, 1, 0}, {{x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0}}},
        {{0, -1, 0}, {{x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1}}},
    };
    for (const Face &f : faces) {
        const quint32 b = quint32(m.vertices.size());
        for (const QVector3D &c : f.c) {
            sanko3d::Vertex v;
            v.px = c.x();
            v.py = c.y();
            v.pz = c.z();
            v.nx = f.n.x();
            v.ny = f.n.y();
            v.nz = f.n.z();
            m.vertices.append(v);
        }
        m.indices << b << b + 1 << b + 2 << b << b + 2 << b + 3;
    }
    sanko3d::Part part;
    part.first = 0;
    part.count = quint32(m.indices.size());
    part.material = 0;
    m.parts.append(part);
    m.boundsMin = QVector3D(x0, y0, z0);
    m.boundsMax = QVector3D(x1, y1, z1);
    return m;
}

ModelPlacement standing(const Vec3 &centre)
{
    ModelPlacement p;
    p.centre = centre;
    return p;
}

// A view whose colours are the model's own (the even light alone).
sanko3d::View evenLight()
{
    sanko3d::View v;
    v.ambient = 1.0f;
    return v;
}

int countAlpha(const QImage &image, int least)
{
    int n = 0;
    const QImage x = image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    for (int y = 0; y < x.height(); ++y) {
        const uchar *row = x.constScanLine(y);
        for (int c = 0; c < x.width(); ++c)
            n += row[4 * c + 3] >= least ? 1 : 0;
    }
    return n;
}

// The columns and rows a picture's solid pixels span (alpha at least 128): its width and height in pixels.
QSize solidSpan(const QImage &image)
{
    const QImage x = image.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
    int left = x.width(), right = -1, top = x.height(), bottom = -1;
    for (int y = 0; y < x.height(); ++y) {
        const uchar *row = x.constScanLine(y);
        for (int c = 0; c < x.width(); ++c)
            if (row[4 * c + 3] >= 128) {
                left = qMin(left, c);
                right = qMax(right, c);
                top = qMin(top, y);
                bottom = qMax(bottom, y);
            }
    }
    return right < 0 ? QSize() : QSize(right - left + 1, bottom - top + 1);
}

} // namespace

void runCamera3DChecks(const QString &scratch, const Camera3DCheck &check, const Camera3DSay &say)
{
    Q_UNUSED(scratch);
    const int fps = 24;

    // Scene A: a push-in from 2x to 4x with a roll from 0 to 270 degrees, straight on (the 2D zoom's log curve, a
    // roll past 180, and the Bush card passed from 2.8x on). Scene B: a slide, a gentle zoom out and a roll, eased.
    Panel *panelA = depthPanel();
    Panel *panelB = depthPanel();
    Scene sceneA, sceneB;
    sceneA.number = 1;
    sceneB.number = 2;
    sceneA.panels.append(panelA);
    sceneB.panels.append(panelB);
    sceneA.camera.keys << keyAt(*panelA, 0.0, 960, 540, 2.0, 0.0) << keyAt(*panelA, 1.0, 960, 540, 4.0, 270.0);
    sceneB.camera.keys << keyAt(*panelB, 0.0, 900, 500, 1.6, -15.0, Ease::EaseInOut)
                       << keyAt(*panelB, 1.0, 1040, 560, 1.4, 10.0, Ease::EaseInOut);
    const Stage stage = panelA->stage();
    const QSize canvas = panelA->cameraCanvas();
    const World world = worldFor(canvas, stage.frame);
    const SceneCamera3D cameraA = switchedTo3D(sceneA, world), cameraB = switchedTo3D(sceneB, world);
    const QSize out(960, 540);
    const QRectF target(QPointF(0, 0), QSizeF(out));
    const QPointF c0 = stage.frameCentre();

    // ---- (c4a-1) THE 2D CAMERA IS THE 3D CAMERA, AND BACK -----------------------------------------------------
    {
        double worst = 0.0;
        int pairs = 0;
        bool all = true;
        for (const Scene *scene : {&sceneA, &sceneB})
            for (int f = 0; f <= 72; f += 4) {
                const CameraState s = evaluate(*scene, f, fps, canvas);
                CameraState back;
                double times = 0.0;
                all = to2D(from2D(s, world), world, &back, &times) && times == 1.0 && all;
                worst = qMax(worst, qMax(qAbs(back.cx - s.cx), qAbs(back.cy - s.cy)));
                worst = qMax(worst, qAbs(back.zoom - s.zoom) / s.zoom * 1000.0);
                worst = qMax(worst, qAbs(back.rotation - s.rotation));
                ++pairs;
            }
        check(QStringLiteral("(c4a-1) A 2D CAMERA AS THE 3D ONE AND BACK IS THE SAME CAMERA: every framing of two "
                             "scenes (a push-in with a roll past 180, a slide with a zoom out) - the 3D camera slid on "
                             "the picture plane's scale, pushed in by (1 - 1/zoom) x 5 m, rolled by the rotation, "
                             "straight ahead - comes back with its centre, zoom and rotation within 1e-9"),
              all && pairs == 38 && worst <= 1e-9,
              QStringLiteral("%1 framings, worst %2 (px, thousandths of the zoom, degrees)").arg(pairs).arg(num(worst)));
        CameraState3D turned = from2D(evaluate(sceneA, 36, fps, canvas), world);
        turned.pan = 10.0;
        CameraState3D past = from2D(evaluate(sceneA, 36, fps, canvas), world);
        past.place.z = -world.plane - 0.5;
        CameraState3D aimed = from2D(evaluate(sceneA, 36, fps, canvas), world);
        aimed.hasTarget = true;
        aimed.target = Vec3(0.0, 0.0, -10.0);
        CameraState none;
        check(QStringLiteral("(c4a-1) control: a camera panned 10 degrees, one past the picture plane and one aimed at a "
                             "target (even straight ahead) have no 2D twin - they are drawn the 3D way"),
              !to2D(turned, world, &none) && !to2D(past, world, &none) && !to2D(aimed, world, &none), QString());
    }

    // ---- (c4a-2) A CARD LANDS WHERE THE 2D CAMERA PUTS ITS LAYER ------------------------------------------------
    {
        double worst = 0.0, worstSeen = 0.0;
        int points = 0;
        const QPointF corners[4] = {QPointF(0, 0), QPointF(1920, 0), QPointF(1920, 1080), QPointF(0, 1080)};
        for (const Scene *scene : {&sceneA, &sceneB})
            for (int f = 0; f <= 72; f += 6) {
                const CameraState s = evaluate(*scene, f, fps, canvas);
                const CameraState3D s3 = from2D(s, world);
                for (double a : {0.0, 0.5, 1.0, 1.5}) {
                    if (!layerShown(a, s))
                        continue;
                    const QTransform flat = layerToStage(a, s, stage) * shotTransform(s, stage, target);
                    QTransform card;
                    if (!cardToTarget(a, s3, world, c0, target, false, &card)) {
                        worst = 1e9;
                        continue;
                    }
                    QVector<QPointF> ps;
                    for (const Marker &mk : kMarkers)
                        ps << mk.centre;
                    for (const QPointF &p : corners)
                        ps << p;
                    for (const QPointF &p : std::as_const(ps)) {
                        const QPointF d = card.map(p) - flat.map(p);
                        worst = qMax(worst, std::hypot(d.x(), d.y()));
                        if (a > 0.0) {
                            const QPointF seen = projectPoint(s3, world, cardPoint(a, p, world, c0), target);
                            const QPointF e = seen - flat.map(p);
                            worstSeen = qMax(worstSeen, std::hypot(e.x(), e.y()));
                        }
                        ++points;
                    }
                }
            }
        check(QStringLiteral("(c4a-2) A CARD LANDS WHERE THE 2D CAMERA PUTS ITS LAYER: at 26 framings of the two "
                             "scenes, every shown card's markers and corners - Depth 0, 50, 100 and 150 % - fall within "
                             "1e-6 px of the 2D camera's own transform (layerToStage then shotTransform), through the "
                             "card's transform and through the set point the camera sees"),
              points > 500 && worst <= 1e-6 && worstSeen <= 1e-6,
              QStringLiteral("%1 points, worst %2 px (transform), %3 px (set point)")
                  .arg(points)
                  .arg(num(worst))
                  .arg(num(worstSeen)));
        const CameraState s = evaluate(sceneA, 72, fps, canvas);
        CameraState3D wrong = from2D(s, world);
        wrong.place.z *= 0.98; // pushed in 2 % short
        QTransform card;
        cardToTarget(1.0, wrong, world, c0, target, false, &card);
        const QTransform flat = layerToStage(1.0, s, stage) * shotTransform(s, stage, target);
        const QPointF d = card.map(kMarkers[2].centre) - flat.map(kMarkers[2].centre);
        check(QStringLiteral("(c4a-2) control: the camera pushed in 2 % short of the 2D zoom's travel puts the House "
                             "marker more than 1 px away"),
              std::hypot(d.x(), d.y()) > 1.0, QStringLiteral("%1 px").arg(num(std::hypot(d.x(), d.y()))));
    }

    // ---- (c4a-3) THE 3D KEYS EVALUATE AS THE 2D ONES ----------------------------------------------------------
    {
        double worstPx = 0.0, worstZoom = 0.0, worstRoll = 0.0;
        int frames = 0;
        for (const auto &pair : {std::make_pair(&sceneA, &cameraA), std::make_pair(&sceneB, &cameraB)})
            for (int f = -4; f <= 76; ++f) {
                const CameraState s = evaluate(*pair.first, f, fps, canvas);
                CameraState back;
                if (!to2D(evaluate3D(*pair.first, *pair.second, f, fps), world, &back)) {
                    worstPx = 1e9;
                    continue;
                }
                worstPx = qMax(worstPx, qMax(qAbs(back.cx - s.cx), qAbs(back.cy - s.cy)));
                worstZoom = qMax(worstZoom, qAbs(back.zoom - s.zoom) / s.zoom);
                worstRoll = qMax(worstRoll, qAbs(back.rotation - s.rotation));
                ++frames;
            }
        CameraState mid;
        to2D(evaluate3D(sceneA, cameraA, 36, fps), world, &mid);
        check(QStringLiteral("(c4a-3) THE 3D KEYS EVALUATE AS THE 2D ONES: on every frame of both scenes, before the "
                             "first key and after the last too, the switched camera is the 2D camera - within 1e-9 px, "
                             "1e-12 of the zoom and 1e-9 degrees - with the push-in's log curve (F1: 2x to 4x is "
                             "2.828x at its middle, not 3x) and the roll as typed (F2: 0 to 270 is 135 at its middle)"),
              frames == 162 && worstPx <= 1e-9 && worstZoom <= 1e-12 && worstRoll <= 1e-9
                  && qAbs(mid.zoom - 2.0 * std::sqrt(2.0)) <= 1e-12 && qAbs(mid.rotation - 135.0) <= 1e-9,
              QStringLiteral("%1 frames; worst %2 px, %3 of the zoom, %4 deg; middle zoom %5, roll %6")
                  .arg(frames)
                  .arg(num(worstPx))
                  .arg(num(worstZoom))
                  .arg(num(worstRoll))
                  .arg(num(mid.zoom, 12))
                  .arg(num(mid.rotation, 12)));
        // Control: the plain straight line between the keys' places is another camera.
        const CameraState3D a = cameraA.keys.at(0).state, b = cameraA.keys.at(1).state;
        CameraState3D line = a;
        line.place.z = (a.place.z + b.place.z) / 2.0;
        CameraState lineMid;
        to2D(line, world, &lineMid);
        check(QStringLiteral("(c4a-3) control: the travel in a straight line instead (the middle of the two keys' "
                             "places) would be a 2.667x framing (8/3) at the middle, not the log curve's 2.828x - the "
                             "log curve is what the check holds"),
              qAbs(lineMid.zoom - 8.0 / 3.0) <= 1e-9 && qAbs(lineMid.zoom - mid.zoom) > 0.15,
              QStringLiteral("straight line %1x against %2x").arg(num(lineMid.zoom, 12)).arg(num(mid.zoom, 12)));
    }

    // ---- (c4a-4) THE AIM TURNS THE SHORTEST WAY, THE ROLL AS TYPED ---------------------------------------------
    {
        Scene scene;
        Panel *panel = depthPanel(QSize(64, 36));
        scene.panels.append(panel);
        SceneCamera3D cam;
        cam.on = true;
        cam.world = world;
        CameraState3D ka, kb;
        ka.pan = 170.0;
        kb.pan = -170.0;
        cam.keys << key3At(*panel, 0.0, ka) << key3At(*panel, 1.0, kb);
        const CameraState3D middle = evaluate3D(scene, cam, 36, fps), quarter = evaluate3D(scene, cam, 18, fps);
        check(QStringLiteral("(c4a-4) THE AIM TURNS THE SHORTEST WAY: from pan 170 to pan -170 the camera turns 20 "
                             "degrees through 180 (175 a quarter of the way), not 340 through 0"),
              qAbs(qAbs(middle.pan) - 180.0) <= 1e-9 && qAbs(quarter.pan - 175.0) <= 1e-9 && middle.tilt == 0.0,
              QStringLiteral("middle pan %1, quarter %2").arg(num(middle.pan, 12)).arg(num(quarter.pan, 12)));
        // Near straight up, a turn that also tilts: the line of sight moves at an even speed, the pan and tilt worked
        // back from it are the same turn, and the camera never turns over.
        CameraState3D pa, pb;
        pa.pan = -40.0;
        pa.tilt = 10.0;
        pb.pan = 60.0;
        pb.tilt = 89.5;
        SceneCamera3D up = cam;
        up.keys.clear();
        up.keys << key3At(*panel, 0.0, pa) << key3At(*panel, 1.0, pb);
        const Turn ta = aimTurn(pa), tb = aimTurn(pb);
        double leastStep = 1e9, mostStep = 0.0, worstSight = 0.0, leastUp = 1.0;
        Vec3 last;
        for (int f = 0; f <= 72; ++f) {
            const CameraState3D s = evaluate3D(scene, up, f, fps);
            const Vec3 sight = aimTurn(s).map(Vec3(0, 0, -1));
            const Vec3 slerped = ta.slerp(tb, f / 72.0).map(Vec3(0, 0, -1));
            worstSight = qMax(worstSight, (sight - slerped).length());
            leastUp = qMin(leastUp, cameraTurn(s).map(Vec3(0, 1, 0)).y);
            if (f > 0) {
                const double step = std::acos(qBound(-1.0, sight.dot(last), 1.0));
                leastStep = qMin(leastStep, step);
                mostStep = qMax(mostStep, step);
            }
            last = sight;
        }
        check(QStringLiteral("(c4a-4) NEAR STRAIGHT UP NOTHING FLIPS: from pan -40 tilt 10 to pan 60 tilt 89.5 the line "
                             "of sight moves the same angle every frame (within 0.1 %), the pan and tilt worked back "
                             "give the same line of sight within 1e-9, and the camera's up never points down"),
              mostStep > 0.0 && mostStep / leastStep <= 1.001 && worstSight <= 1e-9 && leastUp >= 0.0,
              QStringLiteral("steps %1 .. %2 rad, sight %3, least up %4")
                  .arg(num(leastStep))
                  .arg(num(mostStep))
                  .arg(num(worstSight))
                  .arg(num(leastUp)));
        // Straight up on a key (tilt 90): the pan worked back from the camera's right is the key's own.
        CameraState3D top, level;
        top.pan = 30.0;
        top.tilt = 90.0;
        level.pan = 30.0;
        level.tilt = 90.0;
        level.roll = 40.0; // differing in roll alone: the aim is the same at every frame, and straight up
        SceneCamera3D pole = cam;
        pole.keys.clear();
        pole.keys << key3At(*panel, 0.0, top) << key3At(*panel, 1.0, level);
        const CameraState3D atPole = evaluate3D(scene, pole, 36, fps);
        check(QStringLiteral("(c4a-4) STRAIGHT UP BETWEEN TWO KEYS keeps the way the camera faces: pan 30 at tilt 90 on "
                             "both keys stays pan 30 between them (read from the camera's right), the roll 20 at the "
                             "middle"),
              qAbs(atPole.pan - 30.0) <= 1e-6 && qAbs(atPole.tilt - 90.0) <= 1e-6 && qAbs(atPole.roll - 20.0) <= 1e-9,
              QStringLiteral("pan %1, tilt %2, roll %3").arg(num(atPole.pan, 12)).arg(num(atPole.tilt, 12))
                  .arg(num(atPole.roll, 12)));
        check(QStringLiteral("(c4a-4) control: the pan between them in a straight line would be 0 at the middle - 180 "
                             "degrees from the shortest way"),
              qAbs((ka.pan + kb.pan) / 2.0 - middle.pan) >= 179.0,
              QStringLiteral("straight line %1, shortest way %2").arg(num((ka.pan + kb.pan) / 2.0)).arg(num(middle.pan)));
    } // (the scene deletes its panel)

    // ---- (c4a-5) A TARGET STAYS IN THE MIDDLE -------------------------------------------------------------------
    {
        double worst = 0.0;
        CameraState3D s;
        s.hasTarget = true;
        s.target = Vec3(-0.5, 0.2, -4.0);
        const Vec3 places[4] = {Vec3(1.0, 0.5, 2.0), Vec3(-2.0, 1.5, -1.0), Vec3(0.0, -1.0, -8.0), Vec3(3.0, 0.0, -4.0)};
        for (const Vec3 &p : places)
            for (double roll : {0.0, 33.0, 200.0}) {
                s.place = p;
                s.roll = roll;
                const QPointF at = projectPoint(s, world, s.target, target);
                worst = qMax(worst, std::hypot(at.x() - target.center().x(), at.y() - target.center().y()));
            }
        CameraState3D free = s;
        free.hasTarget = false;
        free.place = places[0];
        const QPointF off = projectPoint(free, world, s.target, target);
        check(QStringLiteral("(c4a-5) A CAMERA WITH A TARGET SEES IT IN THE MIDDLE of the picture from four places on "
                             "every side of it (behind it too), at three rolls; control: the camera at the first place "
                             "without its target does not"),
              worst <= 1e-9 && std::hypot(off.x() - 480, off.y() - 270) > 50,
              QStringLiteral("worst %1 px; without the target %2 px away").arg(num(worst))
                  .arg(num(std::hypot(off.x() - 480, off.y() - 270))));
    }

    // ---- (c4a-6) PHASE 2C'S RULE FOR PASSED CARDS (F4) --------------------------------------------------------
    {
        int agree = 0, differ2 = 0, edge = 0;
        for (double a : {1.05, 1.3, 1.5, 2.0})
            for (double z = 0.5; z <= 12.0; z += 0.005) {
                CameraState s;
                s.cx = 960;
                s.cy = 540;
                s.zoom = z;
                const bool flat = !layerShown(a, s);
                const bool deep = cardPassed(a, from2D(s, world), world);
                const double d = z * (1.0 - a) + a;
                if (flat == deep)
                    ++agree;
                else if (qAbs(d - kNearCut) <= 1e-9)
                    ++edge;
                else
                    ++differ2;
            }
        CameraState3D before, beyond, sideways;
        before.place.z = -4.5; // half a metre short of the picture plane
        beyond.place.z = -5.2; // past it
        sideways.place.z = -3.3;
        sideways.pan = 90.0;
        check(QStringLiteral("(c4a-6) A CARD THE CAMERA HAS PASSED IS NOT DRAWN, BY PHASE 2C'S RULE: for Depth 105, "
                             "130, 150 and 200 % over a push from 0.5x to 12x, the 3D camera drops a card exactly when "
                             "the 2D camera drops its layer; and in 3D a card at or behind the picture plane goes when "
                             "the camera has gone past it, the horizon never, whatever way it looks"),
              differ2 == 0 && agree > 9000 && !cardPassed(1.0, before, world) && cardPassed(1.0, beyond, world)
                  && !cardPassed(0.0, beyond, world) && cardPassed(1.5, sideways, world)
                  && !cardPassed(0.5, beyond, world),
              QStringLiteral("%1 agree, %2 differ, %3 on the edge itself").arg(agree).arg(differ2).arg(edge));
        check(QStringLiteral("(c4a-6) control: a camera 0.2 m in front of the Bush card's place (150 %) keeps it - "
                             "the rule drops it only within 0.119 m"),
              !cardPassed(1.5, [&] {
                  CameraState3D s;
                  s.place.z = -world.plane / 1.5 + 0.2;
                  return s;
              }(), world) && qAbs(passedWithin(1.5, world) - 0.5 * 0.5 / (1.5 * 1.4)) <= 1e-12,
              QStringLiteral("within %1 m").arg(num(passedWithin(1.5, world))));
    }

    // ---- (c4a-7) THE SWITCHED SCENE'S PICTURE IS THE 2D ONE, PIXEL FOR PIXEL ------------------------------------
    {
        QStringList rows;
        bool all = true;
        int renders = 0;
        bool bushPassed = false, bushShownBefore = false;
        for (const auto &pair : {std::make_pair(&sceneA, &cameraA), std::make_pair(&sceneB, &cameraB)}) {
            const Panel &panel = *pair.first->panels.first();
            for (int f : {0, 12, 24, 36, 48, 60, 72}) {
                const CameraState s = toPanelSpace(panel, evaluate(*pair.first, f, fps, canvas));
                const CameraState3D s3 = evaluate3D(*pair.first, *pair.second, f, fps);
                const QSize size = (f == 0 || f == 72) && pair.first == &sceneA ? QSize(1920, 1080) : out;
                const QImage flat = renderShot(panel, s, panel.stage(), size);
                Shot3DStats stats;
                const QImage deep = renderShot3D(panel, panel.stage(), s3, world, {}, nullptr, size, Shot3DOptions(),
                                                 &stats);
                const Diff d = differ(flat, deep);
                all = all && d.count == 0 && stats.straight;
                ++renders;
                if (pair.first == &sceneA && f >= 36)
                    bushPassed = (f == 36 || bushPassed) && stats.passed == QStringList{QStringLiteral("Bush")}
                        && !hasColour(deep, kMarkers[3].colour);
                if (pair.first == &sceneA && f == 0)
                    bushShownBefore = stats.passed.isEmpty() && hasColour(deep, kMarkers[3].colour);
                rows << QStringLiteral("%1 f%2 %3x%4: %5 px differ")
                            .arg(pair.first == &sceneA ? QStringLiteral("A") : QStringLiteral("B"))
                            .arg(f)
                            .arg(size.width())
                            .arg(size.height())
                            .arg(d.count);
            }
        }
        check(QStringLiteral("(c4a-7) A 2D SCENE SWITCHED TO 3D GIVES THE SAME PICTURE, PIXEL FOR PIXEL: the depth scene "
                             "(Sky 0, Mountains 50, House 100, Bush 150 %, one-pixel checkers on every card) through "
                             "the push-in with a roll from 0 to 270 and the eased slide, at both keys and five frames "
                             "between, two of them at the full 1920 x 1080 - not one pixel differs; from the push-in's "
                             "middle on, the Bush card is passed in both (its mark by the centre gone) - and at the "
                             "first key, shown"),
              all && renders == 14 && bushPassed && bushShownBefore, rows.join(QStringLiteral("; ")));
        // Control: the comparison sees a quarter of a pixel.
        const CameraState s = toPanelSpace(*panelB, evaluate(sceneB, 36, fps, canvas));
        CameraState moved = s;
        moved.cx += 0.25;
        const QImage flat = renderShot(*panelB, moved, panelB->stage(), out);
        const QImage deep = renderShot3D(*panelB, panelB->stage(), evaluate3D(sceneB, cameraB, 36, fps), world, {},
                                         nullptr, out);
        const Diff d = differ(flat, deep);
        check(QStringLiteral("(c4a-7) control: the 2D camera moved a quarter of a stage pixel makes the two pictures "
                             "differ"),
              d.count > 100, QStringLiteral("%1 px differ, by up to %2").arg(d.count).arg(d.most));
        // The general way (the cards in perspective, as once the camera turns) for the same frames: reported.
        QStringList general;
        for (int f : {12, 36, 60}) {
            const CameraState sa = toPanelSpace(*panelA, evaluate(sceneA, f, fps, canvas));
            Shot3DOptions o;
            o.forcePerspective = true;
            const Diff g = differ(renderShot(*panelA, sa, panelA->stage(), out),
                                  renderShot3D(*panelA, panelA->stage(), evaluate3D(sceneA, cameraA, f, fps), world,
                                               {}, nullptr, out, o));
            general << QStringLiteral("A f%1: %2 px differ, by up to %3").arg(f).arg(g.count).arg(g.most);
        }
        say(QStringLiteral("INFO (c4a-7) the same frames drawn the general (perspective) way, never used for a straight "
                           "camera - reported, not judged: ")
            + general.join(QStringLiteral("; ")));
    }

    // ---- (c4a-8) A TURNED CAMERA SEES THE CARDS IN PERSPECTIVE ------------------------------------------------
    {
        CameraState s;
        s.cx = 960;
        s.cy = 540;
        s.zoom = 1.3;
        CameraState3D turned = from2D(s, world);
        turned.pan = 8.0;
        turned.tilt = -4.0;
        turned.roll = 5.0;
        Shot3DStats stats;
        const QImage deep = renderShot3D(*panelA, stage, turned, world, {}, nullptr, out, Shot3DOptions(), &stats);
        QStringList seen;
        bool all = !stats.straight;
        int inside = 0;
        for (int i = 0; i < 4; ++i) {
            QTransform t;
            cardToTarget(kMarkers[i].depth, turned, world, c0, target, false, &t);
            const QPointF at = t.map(kMarkers[i].centre);
            const QColor got = around(deep, at);
            const bool in = target.adjusted(8, 8, -8, -8).contains(at);
            inside += in ? 1 : 0;
            all = all && (!in || near3(got, kMarkers[i].colour));
            seen << QStringLiteral("%1 at (%2,%3) %4").arg(QString::fromLatin1(kMarkers[i].name))
                        .arg(num(at.x(), 5)).arg(num(at.y(), 5)).arg(colourText(got));
        }
        check(QStringLiteral("(c4a-8) A TURNED CAMERA SEES THE CARDS IN PERSPECTIVE: panned 8, tilted -4 and rolled 5 "
                             "degrees, each card's marker is drawn where the camera sees its set point - Sky at the "
                             "horizon, Mountains at 10 m, House on the picture plane, Bush at 3.3 m"),
              all && inside >= 3, seen.join(QStringLiteral("; ")));
        const QImage straight = renderShot3D(*panelA, stage, from2D(s, world), world, {}, nullptr, out);
        QTransform t;
        cardToTarget(0.5, turned, world, c0, target, false, &t);
        const QColor there = around(straight, t.map(kMarkers[1].centre));
        check(QStringLiteral("(c4a-8) control: the camera straight ahead does not show the Mountains marker where the "
                             "turned one does"),
              !near3(there, kMarkers[1].colour), colourText(there));
        // The edge of the card: a card turned away is narrower at its far side (the House's 40 px marker).
        QTransform house;
        cardToTarget(1.0, turned, world, c0, target, false, &house);
        const double leftSide = QLineF(house.map(kMarkers[2].centre + QPointF(-20, -20)),
                                       house.map(kMarkers[2].centre + QPointF(-20, 20))).length();
        const double rightSide = QLineF(house.map(kMarkers[2].centre + QPointF(20, -20)),
                                        house.map(kMarkers[2].centre + QPointF(20, 20))).length();
        check(QStringLiteral("(c4a-8) THE CARD IS NOT A FLAT PICTURE TURNED: with the camera panned right, the House "
                             "marker's right side - now further from the camera - is shorter than its left: a "
                             "perspective transform, not an affine one"),
              !house.isAffine() && rightSide < leftSide - 0.01,
              QStringLiteral("left %1 px, right %2 px").arg(num(leftSide)).arg(num(rightSide)));
    }

    // ---- (c4a-9) THE BACKDROP (F3) -----------------------------------------------------------------------------
    {
        CameraState s;
        s.cx = 960;
        s.cy = 540;
        s.rotation = 30.0;
        const QImage flat = renderShot(*panelA, s, stage, out);
        const QImage deep = renderShot3D(*panelA, stage, from2D(s, world), world, {}, nullptr, out);
        const QColor flatCorner = flat.pixelColor(3, 3), deepCorner = deep.pixelColor(3, 3);
        const QImage square = renderShot3D(*panelA, stage, from2D(s, world), world, {}, nullptr, QSize(800, 800));
        const QImage squareFlat = renderShot(*panelA, s, stage, QSize(800, 800));
        check(QStringLiteral("(c4a-9) THE WHITE BACKGROUND IS THE BACKDROP (F3): rolled 30 degrees at 1x, the frame's "
                             "corner sees past the stage - black in 2D, white in 3D; the bars outside the frame in a "
                             "square picture stay black in both"),
              flatCorner == QColor(Qt::black) && deepCorner == QColor(Qt::white)
                  && square.pixelColor(400, 3) == QColor(Qt::black) && squareFlat.pixelColor(400, 3) == QColor(Qt::black),
              QStringLiteral("corner 2D %1, 3D %2; bar %3").arg(colourText(flatCorner), colourText(deepCorner),
                                                              colourText(square.pixelColor(400, 3))));
    }

    // ---- (c4a-ans4) ANSWER 4: THE 3D CAMERA KEPT WHILE THE SCENE IS 2D ----------------------------------------
    {
        // Two panels; the 2D keys switched to 3D; back in 2D the keys are edited and a panel deleted; the 3D keys,
        // kept as they were, come back - the deleted panel's key inert until the delete is undone.
        Scene scene;
        Panel *p1 = depthPanel(QSize(64, 36));
        Panel *p2 = depthPanel(QSize(64, 36));
        scene.panels << p1 << p2;
        const World w = worldFor(p1->cameraCanvas(), p1->stage().frame);
        scene.camera.keys << keyAt(*p1, 0.0, 32, 18, 1.0, 0.0) << keyAt(*p2, 0.5, 40, 20, 2.0, 30.0);
        const SceneCamera3D kept = switchedTo3D(scene, w);
        const QVector<CameraKey3D> keysThen = kept.keys;
        // Back in 2D: a key moved, one added, the second panel deleted.
        scene.camera.keys[0].state.cx = 20;
        scene.camera.keys << keyAt(*p1, 1.0, 30, 15, 1.5, -10.0);
        scene.panels.removeAll(p2);
        const bool untouched = kept.keys.size() == keysThen.size() && kept.keys.at(0).state == keysThen.at(0).state
            && kept.keys.at(1).state == keysThen.at(1).state;
        const double inert = keyFrame(scene, kept.keys.at(1).timing, fps);
        const CameraState3D alone = evaluate3D(scene, kept, 60, fps);
        scene.panels << p2; // the delete undone
        const double live = keyFrame(scene, kept.keys.at(1).timing, fps);
        const CameraState3D back = evaluate3D(scene, kept, live, fps);
        check(QStringLiteral("(c4a-ans4) ANSWER 4 IS FEASIBLE - THE 3D CAMERA KEPT, INACTIVE, WHILE THE SCENE IS 2D: "
                             "its keys are its own (the 2D keys edited and one added leave them as they were); a key on "
                             "a panel deleted in 2D is inert (not evaluated) and live again when the delete is undone"),
              untouched && inert < 0.0 && alone == keysThen.at(0).state && live >= 0.0 && back == keysThen.at(1).state,
              QStringLiteral("inert at %1, live at %2").arg(num(inert)).arg(num(live)));
    } // (the scene deletes both panels: the second is back in it)

    // ---- THE MODELS ---------------------------------------------------------------------------------------------
    sanko3d::ModelRenderer renderer;
    QString notReady;
    const bool ready = renderer.ready(&notReady);
    check(QStringLiteral("(c4a-m0) THE SET CAN BE DRAWN ON THIS COMPUTER (OpenGL 3.3, as the 3D layers)"), ready,
          ready ? renderer.driver() : notReady);
    if (ready) {
        const QSize frame(960, 540);
        const World w = worldFor(frame, frame);
        const CameraState3D base; // the base camera, the world's lens
        sanko3d::SetView view;
        view.toEye = setToEye(base);
        view.focal = lensPixels(base, w, QRectF(QPointF(0, 0), QSizeF(frame)));
        view.centre = QPointF(480, 270);
        view.size = frame;

        // (c4a-m1) DECISION 7: a centred model is the 3D layer's own picture.
        {
            const sanko3d::Model box = boxModel(QVector3D(1.0f, 0.7f, 0.5f), QColor(200, 120, 60));
            sanko3d::View v;
            v.orbitDeg = 30.0f;
            v.tiltDeg = 20.0f;
            v.rollDeg = 10.0f;
            v.lensMm = 35.0f;
            const QImage phase3 = renderer.draw(box, v, frame);
            auto setPicture = [&](double roll) {
                const QVector3D c = box.centre();
                const ModelPlacement p = placementFromPhase3(30.0, 20.0, roll, 35.0,
                                                             sanko3d::distanceOf(box, v, frame), 0.0, 0.0, 1.0,
                                                             Vec3(c.x(), c.y(), c.z()), w);
                sanko3d::SetModel m;
                m.model = &box;
                m.place = modelToSet(p);
                m.view = v;
                const sanko3d::SetPictures got = renderer.drawSet({m}, view, {}, 1, false);
                return got.pictures.isEmpty() ? QImage() : got.pictures.first();
            };
            const QImage inSet = setPicture(10.0);
            // Where the two may differ: the edges (a pixel unlike a neighbour in the 3D layer's picture) and next to them.
            auto offEdges = [&](const QImage &a, const QImage &b, int *all) {
                const QImage x = a.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
                const QImage y = b.convertToFormat(QImage::Format_RGBA8888_Premultiplied);
                if (x.size() != y.size() || x.isNull()) {
                    *all = -1;
                    return -1;
                }
                auto at = [&](int c, int r, int k) { return int(x.constScanLine(r)[4 * c + k]); };
                int off = 0;
                *all = 0;
                for (int r = 0; r < x.height(); ++r)
                    for (int c = 0; c < x.width(); ++c) {
                        int most = 0;
                        for (int k = 0; k < 4; ++k)
                            most = qMax(most, qAbs(at(c, r, k) - int(y.constScanLine(r)[4 * c + k])));
                        if (most <= 4)
                            continue;
                        ++*all;
                        bool edge = false;
                        for (int dy = -2; dy <= 2 && !edge; ++dy)
                            for (int dx = -2; dx <= 2 && !edge; ++dx) {
                                const int cc = qBound(0, c + dx, x.width() - 1), rr = qBound(0, r + dy, x.height() - 1);
                                for (int k = 0; k < 4; ++k)
                                    edge = edge || qAbs(at(cc, rr, k) - at(c, r, k)) > 8;
                            }
                        off += edge ? 0 : 1;
                    }
                return off;
            };
            int all = 0;
            const int off = offEdges(phase3, inSet, &all);
            check(QStringLiteral("(c4a-m1) DECISION 7 - A CENTRED MODEL IN THE SET IS ITS 3D LAYER'S PICTURE: a box seen "
                                 "at orbit 30, tilt 20, roll 10, 35 mm, fitted, stands in the set turned and as far away "
                                 "as its layer's eye; the base camera's picture of it differs from the layer's own only "
                                 "along its edges (no pixel off them by more than 4 levels)"),
                  off == 0 && all >= 0 && countAlpha(inSet, 255) > 20000,
                  QStringLiteral("%1 px differ, %2 of them off the edges; %3 solid px").arg(all).arg(off)
                      .arg(countAlpha(inSet, 255)));
            int allWrong = 0;
            const int offWrong = offEdges(phase3, setPicture(-10.0), &allWrong);
            check(QStringLiteral("(c4a-m1) control: the box turned with its roll the other way differs off its edges"),
                  offWrong > 1000, QStringLiteral("%1 px off the edges").arg(offWrong));
        }

        // (c4a-m2) F7: THE MODELS OF A SET HIDE EACH OTHER.
        {
            const sanko3d::Model nearBox = boxModel(QVector3D(1, 1, 1), QColor(220, 40, 40));
            const sanko3d::Model farBox = boxModel(QVector3D(1.4f, 1.4f, 1.4f), QColor(40, 60, 220));
            sanko3d::SetModel a, b;
            a.model = &nearBox;
            a.place = modelToSet(standing(Vec3(-0.25, 0.0, -4.0)));
            a.view = evenLight();
            b.model = &farBox;
            b.place = modelToSet(standing(Vec3(0.35, 0.1, -5.5)));
            b.view = evenLight();
            const sanko3d::SetPictures ba = renderer.drawSet({b, a}, view, {}, 1, false);
            const sanko3d::SetPictures ab = renderer.drawSet({a, b}, view, {}, 1, false);
            const sanko3d::SetPictures bAlone = renderer.drawSet({b}, view, {}, 1, false);
            int both = 0, hidden = 0;
            if (ba.pictures.size() == 2 && bAlone.pictures.size() == 1) {
                const QImage pa = ba.pictures.at(1).convertToFormat(QImage::Format_RGBA8888_Premultiplied);
                const QImage pb = ba.pictures.at(0).convertToFormat(QImage::Format_RGBA8888_Premultiplied);
                const QImage pbAlone = bAlone.pictures.at(0).convertToFormat(QImage::Format_RGBA8888_Premultiplied);
                for (int r = 0; r < pa.height(); ++r)
                    for (int c = 0; c < pa.width(); ++c) {
                        const int aa = pa.constScanLine(r)[4 * c + 3], bb = pb.constScanLine(r)[4 * c + 3];
                        const int lone = pbAlone.constScanLine(r)[4 * c + 3];
                        both += aa == 255 && bb == 255 ? 1 : 0;
                        hidden += aa == 255 && lone == 255 ? 1 : 0;
                    }
            }
            const bool sameEitherOrder = ab.pictures.size() == 2 && ba.pictures.size() == 2
                && ab.pictures.at(0) == ba.pictures.at(1) && ab.pictures.at(1) == ba.pictures.at(0);
            check(QStringLiteral("(c4a-m2) THE MODELS OF A SET HIDE EACH OTHER (F7): a red box in front of a blue one - "
                                 "the blue one's picture is empty wherever the red one is solid, whichever comes first "
                                 "in the list (the same pictures either way)"),
                  both == 0 && hidden > 1000 && sameEitherOrder,
                  QStringLiteral("%1 px solid in both, %2 px of the blue box hidden; same either order: %3")
                      .arg(both).arg(hidden).arg(sameEitherOrder));
            check(QStringLiteral("(c4a-m2) control: the blue box drawn alone is solid where the red one hides it"),
                  hidden > 1000, QStringLiteral("%1 px").arg(hidden));
        }

        // (c4a-m3) LAYER ORDER AND DEPTH-TESTED, through the camera.
        {
            const sanko3d::Model box = boxModel(QVector3D(1, 1, 1), QColor(220, 40, 40));
            Panel *panel = makeBlankPanel(frame);
            panel->layers.removeLast();
            Layer model = makeRasterLayer(QStringLiteral("Box"), frame);
            model.type = QStringLiteral("model3d");
            Layer farCard = makeRasterLayer(QStringLiteral("Far"), frame);
            QPainter(&farCard.image).fillRect(QRect(280, 120, 400, 300), QColor(40, 180, 60));
            farCard.parallax = 0.5;
            Layer nearCard = makeRasterLayer(QStringLiteral("Near"), frame);
            QPainter(&nearCard.image).fillRect(QRect(430, 330, 100, 50), QColor(210, 40, 210));
            nearCard.parallax = 1.5;
            panel->layers << model << farCard << nearCard; // the Background, Box, Far, Near
            panel->setLength(24, 24);
            const Stage st = panel->stage();
            SetLayer layer;
            layer.index = 1;
            layer.model = &box;
            layer.placement = standing(Vec3(0.0, 0.0, -4.0));
            layer.look = evenLight();
            const QVector<SetLayer> set{layer};
            const QPointF overBox(480, 200), overBoth(480, 355), farOnly(300, 200);
            Shot3DOptions order;
            const QImage inOrder = renderShot3D(*panel, st, base, w, set, &renderer, frame, order);
            Shot3DOptions tested;
            tested.visibility = Visibility::DepthTested;
            Shot3DStats stats;
            const QImage inDepth = renderShot3D(*panel, st, base, w, set, &renderer, frame, tested, &stats);
            const QColor red(220, 40, 40), green(40, 180, 60), magenta(210, 40, 210);
            const QColor o1 = around(inOrder, overBox), o2 = around(inOrder, overBoth), o3 = around(inOrder, farOnly);
            const QColor d1 = around(inDepth, overBox), d2 = around(inDepth, overBoth), d3 = around(inDepth, farOnly);
            check(QStringLiteral("(c4a-m3) LAYER ORDER: the Layers panel decides - the Far card (Depth 50 %, behind the "
                                 "box in the set) lies above the 3D layer in the list and covers it; the Near card (150 %) "
                                 "covers both"),
                  near3(o1, green) && near3(o2, magenta) && near3(o3, green),
                  QStringLiteral("over the box %1, over both %2, the Far card alone %3")
                      .arg(colourText(o1), colourText(o2), colourText(o3)));
            check(QStringLiteral("(c4a-m3) DEPTH-TESTED: a card is hidden where a model is nearer - the box shows through "
                                 "the Far card; the Near card, in front of the box, still covers it; the Far card is "
                                 "whole beside the box"),
                  near3(d1, red) && near3(d2, magenta) && near3(d3, green) && stats.models == 1
                      && stats.hidingCards == 2,
                  QStringLiteral("over the box %1, over both %2, the Far card alone %3; %4 model, %5 cards masked")
                      .arg(colourText(d1), colourText(d2), colourText(d3))
                      .arg(stats.models)
                      .arg(stats.hidingCards));
            Shot3DOptions never = tested;
            never.layerHides = QVector<int>{-1, -1, 0, -1}; // the Far card: "never hides" (decision 9)
            const QColor n1 = around(renderShot3D(*panel, st, base, w, set, &renderer, frame, never), overBox);
            check(QStringLiteral("(c4a-m3) control: Depth-Tested with the Far card set not to hide behind 3D objects - it "
                                 "covers the box again"),
                  near3(n1, green), colourText(n1));
            // Answer 10: no renderer - the 3D layer's last picture as a card.
            Panel *lastPicture = new Panel(*panel);
            QPainter(&lastPicture->layers[1].image).fillRect(QRect(0, 0, 200, 100), QColor(20, 20, 20));
            const QColor seenLast = around(renderShot3D(*lastPicture, st, base, w, set, nullptr, frame, order),
                                           QPointF(100, 50));
            check(QStringLiteral("(c4a-m3) ANSWER 10: with nothing to draw the set with, a 3D layer shows its last "
                                 "picture, as a card"),
                  near3(seenLast, QColor(20, 20, 20)), colourText(seenLast));
            delete lastPicture;
            delete panel;
        }

        // (c4a-m4) THE DEPTH PICTURE (F8), and a card standing on a model's face.
        {
            const sanko3d::Model box = boxModel(QVector3D(1, 1, 1), QColor(220, 40, 40));
            sanko3d::SetModel m;
            m.model = &box;
            m.place = modelToSet(standing(Vec3(0.0, 0.0, -4.0))); // its front face 3.5 m away
            m.view = evenLight();
            const sanko3d::SetPictures d = renderer.drawSet({m}, view, {}, 1, true);
            const float centre = d.distance.isEmpty() ? -1.0f : d.distance.at(270 * 960 + 480);
            const float corner = d.distance.isEmpty() ? -1.0f : d.distance.at(5 * 960 + 5);
            check(QStringLiteral("(c4a-m4) THE DEPTH PICTURE IS THE SET'S DISTANCES: a box 4 m away, its front face at "
                                 "3.5 m - read 3.5 m at the picture's centre (within 0.1 %), nothing (infinity) beside it"),
                  d.distanceSize == frame && qAbs(centre - 3.5f) <= 0.0035f && std::isinf(corner),
                  QStringLiteral("centre %1 m, corner %2").arg(num(centre)).arg(num(corner)));
            m.place = modelToSet(standing(Vec3(0.0, 0.0, -5.0)));
            const sanko3d::SetPictures moved = renderer.drawSet({m}, view, {}, 1, true);
            const float movedCentre = moved.distance.isEmpty() ? -1.0f : moved.distance.at(270 * 960 + 480);
            check(QStringLiteral("(c4a-m4) control: the box a metre further away reads 4.5 m"),
                  qAbs(movedCentre - 4.5f) <= 0.0045f, QStringLiteral("%1 m").arg(num(movedCentre)));
            // A card ON the box's front face is not hidden by it (a hair nearer); a card 1 % behind it is.
            m.place = modelToSet(standing(Vec3(0.0, 0.0, -4.0)));
            auto cardAt = [&](double metres) {
                sanko3d::SetCard card;
                const float h = float(metres);
                card.corners[0] = QVector3D(-3 * h, -2 * h, -h);
                card.corners[1] = QVector3D(3 * h, -2 * h, -h);
                card.corners[2] = QVector3D(3 * h, 2 * h, -h);
                card.corners[3] = QVector3D(-3 * h, 2 * h, -h);
                return card;
            };
            const sanko3d::SetPictures on = renderer.drawSet({m}, view, {cardAt(3.5), cardAt(3.535)}, 1, false);
            const int onFace = on.hidden.size() == 2 ? on.hidden.at(0).constScanLine(270)[480] : -1;
            const int behind = on.hidden.size() == 2 ? on.hidden.at(1).constScanLine(270)[480] : -1;
            check(QStringLiteral("(c4a-m4) A CARD STANDING ON A MODEL'S FACE IS NOT CUT BY IT (pulled a hair, 0.1 %, "
                                 "towards the camera); control: the card 1 % further away is hidden"),
                  onFace == 0 && behind == 255, QStringLiteral("on the face %1, behind %2").arg(onFace).arg(behind));

            // (c4a-m5) THE SMOOTH EDGE: worked at twice the size each way.
            const sanko3d::SetPictures plain = renderer.drawSet({m}, view, {cardAt(10.0)}, 1, false);
            const sanko3d::SetPictures smooth = renderer.drawSet({m}, view, {cardAt(10.0)}, 2, false);
            int plainBetween = -1, smoothBetween = -1;
            qint64 plainSum = 0, smoothSum = 0;
            if (plain.hidden.size() == 1 && smooth.hidden.size() == 1 && smooth.hidden.at(0).size() == frame) {
                plainBetween = smoothBetween = 0;
                for (int r = 0; r < frame.height(); ++r)
                    for (int c = 0; c < frame.width(); ++c) {
                        const int p = plain.hidden.at(0).constScanLine(r)[c];
                        const int s = smooth.hidden.at(0).constScanLine(r)[c];
                        plainBetween += p > 0 && p < 255 ? 1 : 0;
                        smoothBetween += s > 0 && s < 255 ? 1 : 0;
                        plainSum += p;
                        smoothSum += s;
                    }
            }
            const double edgeShare = plainSum > 0 ? double(qAbs(smoothSum - plainSum)) / 255.0 : -1.0;
            check(QStringLiteral("(c4a-m5) THE SMOOTH EDGE: Depth-Tested with the smooth edge, the part of a card a model "
                                 "hides has an edge of partly hidden pixels (four samples a pixel); the plain edge has "
                                 "none - and both hide the same area, but for the edge"),
                  plainBetween == 0 && smoothBetween > 200 && edgeShare >= 0.0 && edgeShare < 1200.0,
                  QStringLiteral("partly hidden: plain %1, smooth %2; the areas differ by %3 px")
                      .arg(plainBetween).arg(smoothBetween).arg(num(edgeShare)));
        }
    }
    // (sceneA and sceneB delete their panels)

    // ---- (c4c) ROUND 4C (2026-12-16): LOOK AT, AND WHAT THE QUICK MOVES STAND ON --------------------------------
    // Two panels of the depth scene, 72 frames each, seen by the 3D camera; a key's target held by its layer's name.
    {
        Panel *one = depthPanel();
        Panel *two = depthPanel();
        Scene scene;
        scene.panels << one << two;
        scene.camera.is3D = scene.camera.made3D = true;
        const World set = sceneWorld(scene);
        const QRectF frame(-set.frame.width() / 2.0, -set.frame.height() / 2.0, set.frame.width(), set.frame.height());
        auto looksAt = [&](const QString &name, const Vec3 &from) {
            CameraState3D s;
            s.place = from;
            s.hasTarget = true;
            s.targetKind = TargetKind::Layer;
            s.targetLayer = name;
            return s;
        };
        auto key = [&](const Panel &panel, double at, const CameraState3D &state, Ease ease = Ease::Linear) {
            CameraKey k;
            k.panelUid = panel.uid.value();
            k.at = at;
            k.state3D = state;
            k.ease = ease;
            return k;
        };
        auto layerOf = [](Panel *panel, const char *name) -> Layer & {
            for (Layer &l : panel->layers)
                if (l.name == QLatin1String(name))
                    return l;
            return panel->layers.first();
        };
        auto centreOf = [&](const Panel &panel, const char *name, double at) {
            Vec3 place;
            for (const Layer &l : panel.layers)
                if (l.name == QLatin1String(name))
                    layerPlace(panel, l, at, set, true, Vec3(), &place);
            return place;
        };
        auto off = [&](const CameraState3D &s, const Vec3 &place) {
            const QPointF at = projectPoint(s, set, place, frame);
            return std::hypot(at.x(), at.y());
        };

        // (c4c-1) THE TARGET IN THE MIDDLE IN EVERY FRAME, the camera sliding, the layer itself moving.
        Layer &house = layerOf(one, "House");
        house.animate = true;
        LayerKey from, to;
        from.at = 0.0;
        to.at = 1.0;
        to.pose.dx = 240.0;
        to.pose.dy = -90.0;
        house.keys << from << to;
        scene.camera.keys = {key(*one, 0.0, looksAt(QStringLiteral("House"), Vec3(-1.0, 0.2, 0.0)), Ease::EaseInOut),
                             key(*one, 1.0, looksAt(QStringLiteral("House"), Vec3(1.2, 0.6, -1.0)))};
        double worst = 0.0, still = 0.0;
        const Vec3 atStart = centreOf(*one, "House", 0.0);
        for (int f = 0; f < 72; ++f) {
            const CameraState3D s = evaluateScene3D(scene, f, fps);
            worst = qMax(worst, off(s, centreOf(*one, "House", f / 72.0)));
            still = qMax(still, off(s, atStart));
        }
        check(QStringLiteral("(c4c-1) A TARGET IS IN THE MIDDLE IN EVERY FRAME: between two keys that look at the House the "
                             "camera slides past it while the House itself moves by its own keys - its art's centre within "
                             "a millionth of a pixel of the middle in all 72 frames; control: the place it had at the start "
                             "goes more than 100 px away"),
              worst < 1e-6 && still > 100.0, QStringLiteral("worst %1 px; the start's place %2 px").arg(num(worst)).arg(num(still)));
        house.animate = false;
        house.keys.clear();

        // (c4c-2) BETWEEN TWO TARGETS THE AIM SWINGS from one to the other.
        scene.camera.keys = {key(*one, 0.0, looksAt(QStringLiteral("Mountains"), Vec3())),
                             key(*one, 1.0, looksAt(QStringLiteral("House"), Vec3()))};
        const Vec3 hills = centreOf(*one, "Mountains", 0.0), home = centreOf(*one, "House", 0.0);
        double last = 1e9;
        bool nearing = true;
        for (int f = 0; f <= 71; ++f) {
            const double now = off(evaluateScene3D(scene, f, fps), home);
            nearing = nearing && now < last + 1e-9;
            last = now;
        }
        const CameraState3D mid = evaluateScene3D(scene, 36, fps);
        check(QStringLiteral("(c4c-2) BETWEEN DIFFERENT TARGETS THE AIM SWINGS from the Mountains to the House with the move: at "
                             "the first key the one is in the middle, the House comes nearer it in every frame, and halfway "
                             "neither is there"),
              off(evaluateScene3D(scene, 0, fps), hills) < 1e-6 && nearing && last < 20.0 && off(mid, hills) > 20.0
                  && off(mid, home) > 20.0 && mid.targetKind == TargetKind::Between,
              QStringLiteral("at the end %1 px from the House; halfway %2 and %3 px").arg(num(last)).arg(num(off(mid, hills)))
                  .arg(num(off(mid, home))));

        // (c4c-3) FROM PANEL TO PANEL, BY NAME: the House elsewhere in panel 2; then no House there.
        scene.camera.keys = {key(*one, 0.0, looksAt(QStringLiteral("House"), Vec3()))};
        {
            Layer &other = layerOf(two, "House");
            QImage moved(other.image.size(), other.image.format());
            moved.fill(Qt::transparent);
            QPainter p(&moved);
            p.drawImage(QPointF(-500, 100), other.image);
            p.end();
            other.image = moved;
        }
        const Vec3 homeTwo = centreOf(*two, "House", 0.0);
        const double followed = off(evaluateScene3D(scene, 100, fps), homeTwo);
        const double apart = (homeTwo - home).length();
        layerOf(two, "House").name = QStringLiteral("Barn");
        const CameraState3D kept = evaluateScene3D(scene, 100, fps);
        const TargetPlace gone = targetPlace(scene, kept, 1, 0.5, set);
        check(QStringLiteral("(c4c-3) THE TARGET FOLLOWS THE LAYER OF THE SAME NAME: in panel 2, where the House stands more than "
                             "a metre away, the camera looks at it there; with no House in panel 2 it keeps aiming where "
                             "panel 1 had it, and the place says it is not the panel's own"),
              followed < 1e-6 && apart > 1.0 && off(kept, home) < 1e-6 && !gone.here && gone.panel == 0,
              QStringLiteral("followed %1 px, %2 m apart; without it %3 px from panel 1's, here %4, panel %5").arg(num(followed))
                  .arg(num(apart)).arg(num(off(kept, home))).arg(gone.here).arg(gone.panel));
        layerOf(two, "Barn").name = QStringLiteral("House");

        // (c4c-4) LOOK AT ON THE KEYS: this one and the later ones that held the same, up to one that holds another.
        {
            CameraState3D none;
            none.pan = 4.0;
            const CameraState3D sees = looksAt(QStringLiteral("House"), Vec3()), other = looksAt(QStringLiteral("Bush"), Vec3());
            scene.camera.keys = {key(*one, 0.0, none), key(*one, 0.5, none), key(*one, 1.0, other), key(*two, 0.5, none)};
            QVector<CameraKey> keys = scene.camera.keys;
            const int given = lookAtFrom(scene, &keys, 0, none, sees, fps);
            const bool on = keys.at(0).state3D.targetLayer == QLatin1String("House")
                && keys.at(1).state3D.targetLayer == QLatin1String("House") && keys.at(2).state3D.targetLayer == QLatin1String("Bush")
                && !keys.at(3).state3D.hasTarget;
            scene.camera.keys = keys;
            const CameraState3D aimed = withAim(evaluateScene3D(scene, 36, fps));
            const int let = lookAtFrom(scene, &keys, 1, keys.at(1).state3D, withoutTarget(aimed), fps);
            const bool offAgain = keys.at(0).state3D.hasTarget && !keys.at(1).state3D.hasTarget && keys.at(2).state3D.hasTarget
                && qAbs(keys.at(1).state3D.pan - aimed.pan) < 1e-9 && qAbs(keys.at(1).state3D.tilt - aimed.tilt) < 1e-9;
            check(QStringLiteral("(c4c-4) LOOK AT ON THE KEYS: given at key 1, the House is held by keys 1 and 2 - key 3 looks at "
                                 "the Bush and stops it, key 4 is left; let go at key 2, that key alone lets go, aimed where "
                                 "it was, and key 1 still holds the House"),
                  given == 2 && on && let == 1 && offAgain,
                  QStringLiteral("given %1 (%2), let go %3 (%4), pan %5 was %6").arg(given).arg(on).arg(let).arg(offAgain)
                      .arg(num(keys.at(1).state3D.pan)).arg(num(aimed.pan)));
        }

        // (c4c-5) WHAT IS UNDER A CLICK: the topmost drawing there, within 3 px of its ink; Depth 0 % is the horizon;
        // where nothing is drawn, nothing; a large layer gives the very place, the others their centre.
        {
            const CameraState3D base;
            const QPointF middle = one->stage().frameCentre();
            auto name = [&](const QPointF &stagePoint, SetHit *hit) {
                *hit = hitAt(*one, 0.0, base, set, stagePoint - middle);
                return hit->layer >= 0 ? one->layers.at(hit->layer).name : QStringLiteral("nothing");
            };
            SetHit h, sky, empty;
            const QString atHouse = name(kMarkers[2].centre, &h), atSky = name(kMarkers[0].centre, &sky);
            const QString beside = name(kMarkers[2].centre + QPointF(22.0, 0.0), &empty);
            const QString away = name(kMarkers[2].centre + QPointF(-60.0, 0.0), &empty);
            CameraState3D looks = base, horizon = base;
            const bool found = lookAtHit(&looks, *one, 0.0, set, h);
            const bool none = lookAtHit(&horizon, *one, 0.0, set, sky);
            Layer wide = makeRasterLayer(QStringLiteral("Wall"), one->canvasSize());
            wide.image.fill(QColor(90, 90, 90));
            one->layers << wide;
            SetHit wall;
            const QPointF spot = middle + QPointF(300, 120);
            const QString atWall = name(spot, &wall);
            CameraState3D point = base;
            const bool onWall = lookAtHit(&point, *one, 0.0, set, wall);
            const QPointF seenAt = projectPoint(base, set, wall.place, frame);
            one->layers.removeLast();
            check(QStringLiteral("(c4c-5) WHAT IS UNDER A CLICK: the House's marker gives the House and looks at its art's "
                                 "centre, 2 px beside it still does, 60 px beside it nothing; the Sky at Depth 0 % is the "
                                 "horizon and cannot be looked at; a wall over the whole frame, on top, gives the very point "
                                 "clicked"),
                  atHouse == QLatin1String("House") && found && looks.targetKind == TargetKind::Layer && off(looks, home) < 1e-6
                      && beside == QLatin1String("House") && away == QLatin1String("nothing") && atSky == QLatin1String("Sky")
                      && sky.atHorizon && !none && !horizon.hasTarget && atWall == QLatin1String("Wall") && wall.large && onWall
                      && point.targetKind == TargetKind::LayerPoint && std::hypot(seenAt.x() - 300, seenAt.y() - 120) < 1e-6
                      && off(point, wall.place) < 1e-6,
                  QStringLiteral("'%1' found %2, beside '%3', away '%4'; '%5' horizon %6 looks %7; '%8' large %9 at %10,%11")
                      .arg(atHouse).arg(found).arg(beside, away, atSky).arg(sky.atHorizon).arg(none).arg(atWall).arg(wall.large)
                      .arg(num(seenAt.x())).arg(num(seenAt.y())));
        }

        // (c4c-7) AN ORBIT BETWEEN TWO KEYS: round the target they share, and round a pivot without one.
        {
            QuickAmounts amounts;
            amounts.orbit = 120.0;
            CameraState3D sees = looksAt(QStringLiteral("House"), Vec3(0.0, 0.5, 0.0));
            sees.target = home;
            CameraState3D free; // no target: the House's place is the pivot, off the middle of the frame
            free.pan = 3.0;
            QStringList lines;
            bool all = true;
            for (bool held : {true, false}) {
                const CameraState3D start = held ? withAim(sees) : free;
                const QuickFrames3D q = quickMove3D(QuickMove::OrbitRight, start, amounts, set, &home);
                CameraKey first = key(*one, 0.0, q.start, Ease::EaseInOut), last = key(*one, 1.0, q.end);
                first.orbit = q.orbit;
                first.pivot = q.pivot;
                scene.camera.keys = {first, last};
                const QPointF was = projectPoint(withAim(start), set, home, frame);
                const double radius = (start.place - home).length();
                double worstAt = 0.0, worstFar = 0.0, turned = 0.0;
                Vec3 before = start.place - home;
                for (int f = 0; f < 72; ++f) {
                    const CameraState3D s = evaluateScene3D(scene, f, fps);
                    const QPointF at = projectPoint(s, set, home, frame);
                    worstAt = qMax(worstAt, std::hypot(at.x() - was.x(), at.y() - was.y()));
                    worstFar = qMax(worstFar, qAbs((s.place - home).length() - radius));
                    const Vec3 now = s.place - home;
                    turned += std::atan2(before.z * now.x - before.x * now.z, before.x * now.x + before.z * now.z);
                    before = now;
                }
                const Vec3 end = q.end.place - home;
                turned += std::atan2(before.z * end.x - before.x * end.z, before.x * end.x + before.z * end.z);
                const double degrees = qAbs(turned) * 180.0 / 3.14159265358979323846;
                all = all && q.moves && worstAt < 1e-6 && worstFar < 1e-9 && qAbs(degrees - 120.0) < 1e-6;
                lines << QStringLiteral("%1: worst %2 px, radius %3 m, round %4").arg(held ? QStringLiteral("target") : QStringLiteral("pivot"))
                             .arg(num(worstAt)).arg(num(worstFar)).arg(num(degrees));
            }
            for (CameraKey &k : scene.camera.keys)
                k.orbit = 0.0;
            const double across = (evaluateScene3D(scene, 36, fps).place - home).length() / (free.place - home).length();
            check(QStringLiteral("(c4c-7) AN ORBIT goes round - 120 degrees over 72 frames: round the target both keys look at, "
                                 "and without one round its pivot, which keeps its place in the picture; as far from it in "
                                 "every frame; control: the same keys without the orbit go across, nearer than 0.6 of the "
                                 "way at the middle"),
                  all && across < 0.6, lines.join(QStringLiteral("; ")) + QStringLiteral("; across %1").arg(num(across)));
        }

        // (c4c-6) ANOTHER CAMERA'S FRAME AS THIS ONE SEES IT (the preview of a Quick Move's end).
        {
            const CameraState3D base;
            const QPolygonF same = frameSeenFrom(base, base, set, frame);
            const QPolygonF nearer = frameSeenFrom(base, quickMove3D(QuickMove::PushIn, base, QuickAmounts(), set).end, set, frame);
            CameraState3D sees = looksAt(QStringLiteral("House"), Vec3());
            sees.target = home;
            QuickAmounts amounts;
            amounts.orbit = 90.0;
            const QuickFrames3D round = quickMove3D(QuickMove::OrbitLeft, withAim(sees), amounts, set);
            QPointF middle;
            bool seen = false;
            const QRectF edgeOn = frameSeenFrom(withAim(sees), round.end, set, frame, &middle, &seen).boundingRect();
            const QRectF s = same.boundingRect(), n = nearer.boundingRect();
            check(QStringLiteral("(c4c-6) A CAMERA'S FRAME SEEN BY ANOTHER: by itself it is the frame, corner for corner; pushed in "
                                 "1.25 times it is the frame over 1.25, in its middle; after a 90 degree orbit its middle is "
                                 "still the target, seen from the side"),
                  same.size() >= 4 && std::hypot(s.left() - frame.left(), s.top() - frame.top()) < 1e-6
                      && qAbs(s.width() - frame.width()) < 1e-6 && qAbs(n.width() - frame.width() / 1.25) < 1e-6
                      && qAbs(n.center().x()) < 1e-6 && round.moves && seen && std::hypot(middle.x(), middle.y()) < 1e-6
                      && !edgeOn.isEmpty(),
                  QStringLiteral("itself %1 x %2; nearer %3 x %4; after the orbit its middle at %5,%6 (seen %7)")
                      .arg(num(s.width())).arg(num(s.height())).arg(num(n.width())).arg(num(n.height()))
                      .arg(num(middle.x())).arg(num(middle.y())).arg(seen));
        }
    }

    // ---- (c42) ROUND 4C2 (2026-12-16; Figma C4-4 sections 3 and 4): A DRAWING SEEN TOO NEAR, ITS CUT EDGE, PASSED -----
    // Panels of filled boxes: one over the whole stage reaches its four edges (a backdrop cut at the stage), a small one
    // none. All on 1920 x 1080 frames, the camera's set the app's own (35 mm).
    {
        struct Box
        {
            const char *name;
            double depth;
            QRect at; // frame px; empty: the whole stage
        };
        const QSize frameSize(1920, 1080);
        auto panelOf = [&](const QVector<Box> &boxes, const QMargins &margin = QMargins(), int lessRight = 0) {
            const QSize size = frameSize.grownBy(margin);
            Panel *panel = makeBlankPanel(size);
            panel->layers.removeLast();
            for (const Box &box : boxes) {
                Layer layer = makeRasterLayer(QString::fromLatin1(box.name), size);
                QPainter p(&layer.image);
                p.fillRect(box.at.isEmpty() ? QRect(QPoint(0, 0), size - QSize(lessRight, 0))
                                            : box.at.translated(margin.left(), margin.top()),
                           QColor(90, 120, 150));
                p.end();
                layer.parallax = box.depth;
                panel->layers.append(layer);
            }
            panel->margin = margin;
            panel->setLength(3 * 24, 24);
            return panel;
        };
        const World set = worldFor(frameSize, frameSize);
        const double perMetre = 1.0 / set.metresPerPixel(); // the picture plane's px
        auto seen = [&](const CameraState3D &camera) {
            CameraState s = nearest2D(camera, set);
            auto view = std::make_shared<View3D>();
            view->camera = camera;
            view->world = set;
            s.view3D = view;
            return s;
        };
        auto aimed = [](double pan, double tilt = 0.0, const Vec3 &place = Vec3()) {
            CameraState3D s;
            s.place = place;
            s.pan = pan;
            s.tilt = tilt;
            return s;
        };
        const QRect middleBox(860, 440, 200, 200);

        // (c42-1) SOFT: each drawing from its own distance; the softest named; a turn alone enlarges nothing.
        {
            Scene scene;
            Panel *panel = panelOf({{"Sky", 0.0, QRect()}, {"Wall", 0.5, QRect()}, {"Hero", 1.0, middleBox}});
            scene.panels << panel;
            const double limit = sharpLimit(panel->stage());
            Layer &sky = panel->layers[1], &wall = panel->layers[2], &hero = panel->layers[3];
            double worst = 0.0;
            for (double zoom : {1.0, 1.2, 1.4, 2.0, 3.0})
                for (double roll : {0.0, 30.0}) {
                    CameraState s;
                    s.cx = 990.0;
                    s.cy = 520.0;
                    s.zoom = zoom;
                    s.rotation = roll;
                    const CameraState3D c = from2D(s, set);
                    worst = qMax(worst, qAbs(drawingTimes(*panel, hero, 0.0, c, set) - zoom));
                    worst = qMax(worst, qAbs(drawingTimes(*panel, wall, 0.0, c, set) - zoom / depthDivisor(0.5, s)));
                }
            CameraState in;
            in.cx = 960.0;
            in.cy = 540.0;
            in.zoom = 1.4;
            QString text2D, text3D;
            const bool soft2D = shotSoft(*panel, in, 0.0, limit, &text2D);
            const bool soft3D = shotSoft(*panel, seen(from2D(in, set)), 0.0, limit, &text3D);
            check(QStringLiteral("(c42-1) SOFT, EACH DRAWING FROM ITS OWN DISTANCE: aimed straight ahead a drawing on the picture "
                                 "plane is shown the 2D camera's zoom times its own size and one at Depth 50 % as many as 2D's depth "
                                 "gives, at five zooms, rolled or not; the note names the softest - \"Soft 1.40x 'Hero'\" - and a 2D "
                                 "scene's says what it always did, \"Soft 1.40x\""),
                  worst < 1e-9 && limit == 1.0 && soft2D && soft3D && text2D == QString::fromUtf8("Soft 1.40\xC3\x97")
                      && text3D == QString::fromUtf8("Soft 1.40\xC3\x97 \xE2\x80\x98Hero\xE2\x80\x99"),
                  QStringLiteral("worst %1; '%2' and '%3'").arg(num(worst)).arg(text2D, text3D));

            double most = 0.0;
            int turned = 0, named = 0;
            for (int pan = -50; pan <= 50; pan += 5)
                for (int tilt = -30; tilt <= 30; tilt += 10) {
                    const SoftDrawing softest = softestDrawing(*panel, 0.0, aimed(pan, tilt), set);
                    most = qMax(most, softest.times);
                    named += softest.times > 0.0 ? 1 : 0;
                    ++turned;
                }
            const SoftDrawing nearer = softestDrawing(*panel, 0.0, aimed(25.0, 0.0, Vec3(0.0, 0.0, -1.5)), set);
            check(QStringLiteral("(c42-2) A CAMERA THAT ONLY TURNS ENLARGES NOTHING: from its first place, turned up to 50 degrees "
                                 "across and 30 up or down, no drawing is shown more than its own size; control: turned 25 "
                                 "degrees 1.5 m nearer, it is soft"),
                  most <= 1.0 + 1e-12 && named == turned && nearer.times > 1.1,
                  QStringLiteral("%1 cameras, %2 with a drawing in the frame, the most %3; nearer: '%4' %5 times")
                      .arg(turned).arg(named).arg(num(most, 12)).arg(nearer.name).arg(num(nearer.times)));

            const SoftDrawing past = softestDrawing(*panel, 0.0, aimed(0.0, 0.0, Vec3(0.0, 0.0, -6.0)), set);
            const SoftDrawing aside = softestDrawing(*panel, 0.0, aimed(35.0, 0.0, Vec3(0.0, 0.0, -2.0)), set);
            CameraState3D longLens;
            longLens.lens = 2.0 * set.lens;
            const double atHorizon = drawingTimes(*panel, sky, 0.0, longLens, set);
            const SoftDrawing away = softestDrawing(*panel, 0.0, aimed(180.0), set);
            QString none;
            const bool softAway = shotSoft(*panel, seen(aimed(180.0)), 0.0, limit, &none);
            hero.visible = false;
            const SoftDrawing hidden = softestDrawing(*panel, 0.0, aimed(0.0, 0.0, Vec3(0.0, 0.0, -2.0)), set);
            hero.visible = true;
            const SoftDrawing shown = softestDrawing(*panel, 0.0, aimed(0.0, 0.0, Vec3(0.0, 0.0, -2.0)), set);
            check(QStringLiteral("(c42-3) ONLY WHAT THE FRAME SHOWS IS NAMED: with the Hero passed, hidden or out of the frame the "
                                 "Wall is the softest (2.5 times from 4 m off its 10); the horizon is enlarged by the lens alone, "
                                 "twice at twice the lens; turned away from everything, nothing is soft; control: shown, the Hero "
                                 "is, 1.67 times"),
                  past.name == QLatin1String("Wall") && qAbs(past.times - 2.5) < 1e-9 && aside.name == QLatin1String("Wall")
                      && hidden.name == QLatin1String("Wall") && atHorizon == 2.0 && away.times == 0.0 && !softAway
                      && none.isEmpty() && shown.name == QLatin1String("Hero") && qAbs(shown.times - 5.0 / 3.0) < 1e-9,
                  QStringLiteral("passed: '%1' %2; aside '%3'; hidden '%4'; horizon %5; away %6; shown '%7' %8")
                      .arg(past.name).arg(num(past.times)).arg(aside.name, hidden.name).arg(num(atHorizon)).arg(num(away.times))
                      .arg(shown.name).arg(num(shown.times)));

            // (c42-4) PASSED: only what the camera has gone past.
            const CameraState3D turnedAway = aimed(180.0), through = aimed(0.0, 0.0, Vec3(0.0, 0.0, -6.0));
            const CameraState3D throughTurned = aimed(150.0, 0.0, Vec3(0.0, 0.0, -6.0));
            const QStringList turnedOnly = passedShown(*panel, seen(turnedAway)), gone = passedShown(*panel, seen(through));
            const QStringList goneTurned = passedShown(*panel, seen(throughTurned));
            const QStringList by2D = passedLayers(*panel, seen(turnedAway)), flat = passedShown(*panel, in);
            CameraState close = in;
            close.zoom = 40.0;
            check(QStringLiteral("(c42-4) PASSED IS GONE PAST, NOT TURNED AWAY FROM: at its first place and turned right round the "
                                 "camera has passed nothing; 6 m ahead it has passed the Hero, aimed ahead or turned back to it; a 2D "
                                 "scene's are read as before"),
                  turnedOnly.isEmpty() && gone == QStringList{QStringLiteral("Hero")} && goneTurned == gone && flat.isEmpty()
                      && passedShown(*panel, close) == passedLayers(*panel, close),
                  QStringLiteral("turned '%1' (its nearest 2D framing says '%2'), gone '%3', gone and turned '%4'")
                      .arg(turnedOnly.join(QLatin1Char(',')), by2D.join(QLatin1Char(',')), gone.join(QLatin1Char(',')),
                           goneTurned.join(QLatin1Char(','))));
        }

        // THE CUT EDGE. One panel of 72 frames, its keys given by their 3D cameras.
        auto exitOf = [&](Panel *panel, const QVector<CameraState3D> &keys, bool is3D = true) {
            Scene scene;
            scene.panels << panel;
            scene.camera.is3D = scene.camera.made3D = is3D;
            for (int i = 0; i < keys.size(); ++i) {
                CameraKey k;
                k.panelUid = panel->uid.value();
                k.at = keys.size() < 2 ? 0.0 : double(i) / (keys.size() - 1);
                k.state = nearest2D(keys.at(i), set);
                k.state3D = keys.at(i);
                scene.camera.keys << k;
            }
            const ArtExit e = artExit(scene, 0, fps, 0, panel->stage());
            scene.panels.clear(); // the caller's
            return e;
        };
        auto text = [](const ArtExit &e) {
            return QStringLiteral("%1 frames %2 to %3, %4/%5/%6/%7%8").arg(e.frames).arg(e.first).arg(e.last).arg(e.grow.left())
                .arg(e.grow.top()).arg(e.grow.right()).arg(e.grow.bottom()).arg(e.tooFar ? QStringLiteral(", too far") : QString());
        };
        auto alike = [](const ArtExit &a, const ArtExit &b) {
            return a.frames == b.frames && a.first == b.first && a.last == b.last && a.grow == b.grow && a.tooFar == b.tooFar;
        };

        // (c42-5) AIMED STRAIGHT AHEAD, on the picture plane, it is the 2D rule's answer. (2D counts the stage itself, for
        // every drawing; in a 3D scene the amounts are the drawing's own, so one at Depth 50 % needs half of them.)
        {
            const std::unique_ptr<Panel> wall(panelOf({{"Wall", 0.5, QRect()}, {"Hero", 1.0, middleBox}}));
            const std::unique_ptr<Panel> floor(panelOf({{"Floor", 1.0, QRect(0, 900, 1920, 180)}}));
            CameraState a, b;
            a.cx = 960.0;
            a.cy = 540.0;
            b = a;
            b.cx = 1500.0;
            b.cy = 600.0;
            b.zoom = 1.2;
            const QVector<CameraState3D> slide{from2D(a, set), from2D(b, set)};
            const ArtExit wall3 = exitOf(wall.get(), slide);
            const ArtExit floor3 = exitOf(floor.get(), slide), floor2 = exitOf(floor.get(), slide, false);
            const ArtExit still = exitOf(wall.get(), {CameraState3D()}), zoomed = exitOf(wall.get(), {from2D(a, set), [&] {
                                                                                                 CameraState z = a;
                                                                                                 z.zoom = 2.0;
                                                                                                 return from2D(z, set);
                                                                                             }()});
            check(QStringLiteral("(c42-5) AIMED STRAIGHT AHEAD THE MARKS ARE THE 2D SCENE'S, frame for frame and pixel for pixel: a "
                                 "slide off a floor along the bottom on the picture plane; a backdrop at Depth 50 % needs half of it, "
                                 "for it moves half as far; none at the first framing and none for a push-in"),
                  floor2.leaves() && alike(floor3, floor2) && wall3.leaves() && wall3.last == floor3.last
                      && 2 * wall3.grow.right() == floor3.grow.right() && wall3.grow.left() == 0 && !still.leaves()
                      && !zoomed.leaves(),
                  QStringLiteral("floor: 3D %1; 2D %2; wall %3; still %4").arg(text(floor3), text(floor2), text(wall3), text(still)));
        }

        // (c42-5p) THE DRAWN PICTURE IS THE JUDGE: a wall over the whole stage, the white backdrop behind it.
        {
            const std::unique_ptr<Panel> wall(panelOf({{"Wall", 0.5, QRect()}}));
            wall->setLength(1, 24);
            const QSize small4(480, 270);
            auto white = [](const QImage &picture) {
                const QImage x = picture.convertToFormat(QImage::Format_RGB32);
                int n = 0;
                for (int y = 0; y < x.height(); ++y) {
                    const QRgb *row = reinterpret_cast<const QRgb *>(x.constScanLine(y));
                    for (int c = 0; c < x.width(); ++c)
                        n += qRed(row[c]) >= 250 ? 1 : 0;
                }
                return n;
            };
            int cameras = 0, marked = 0;
            QStringList wrong;
            for (const Vec3 &place : {Vec3(), Vec3(0.6, 0.2, -1.0), Vec3(0.1, -0.1, -4.0), Vec3(-0.3, -0.1, -6.0)})
                for (int pan = -50; pan <= 50; pan += 10)
                    for (int tilt : {-16, 0, 8}) {
                        const CameraState3D c = aimed(pan, tilt, place);
                        const bool leaves = exitOf(wall.get(), {c}).leaves();
                        const int seenWhite = white(renderShot3D(*wall, wall->stage(), c, set, {}, nullptr, small4));
                        ++cameras;
                        marked += leaves ? 1 : 0;
                        if (leaves != (seenWhite > 0))
                            wrong << QStringLiteral("pan %1 tilt %2 from %3: marked %4, white %5 px").arg(pan).arg(tilt)
                                         .arg(num(place.z)).arg(leaves).arg(seenWhite);
                    }
            check(QStringLiteral("(c42-5p) A FRAME IS MARKED WHEN, AND ONLY WHEN, ITS PICTURE SHOWS PAST THE WALL: 132 cameras, turned and "
                                 "moved, each one's drawn picture looked at for the white behind the wall; some are marked and some "
                                 "not"),
                  cameras == 132 && wrong.isEmpty() && marked > 10 && marked < cameras - 10,
                  QStringLiteral("%1 marked of %2; wrong: %3").arg(marked).arg(cameras)
                      .arg(wrong.isEmpty() ? QStringLiteral("none") : wrong.join(QStringLiteral("; "))));
        }

        // (c42-6) TURNED: the amounts are what the drawing needs, no less and not much more.
        {
            QStringList lines;
            bool all = true;
            for (const CameraState3D &camera : {aimed(20.0), aimed(-12.0, 8.0), aimed(15.0, -5.0, Vec3(0.6, 0.0, -1.0))}) {
                const std::unique_ptr<Panel> wall(panelOf({{"Wall", 0.5, QRect()}}));
                const ArtExit e = exitOf(wall.get(), {camera});
                const std::unique_ptr<Panel> grown(panelOf({{"Wall", 0.5, QRect()}}, e.grow));
                const ArtExit after = exitOf(grown.get(), {camera});
                const QMargins less = e.grow - QMargins(e.grow.left() > 3 ? 3 : 0, 0, e.grow.right() > 3 ? 3 : 0, 0);
                const std::unique_ptr<Panel> tight(panelOf({{"Wall", 0.5, QRect()}}, less));
                const ArtExit under = exitOf(tight.get(), {camera});
                all = all && e.frames == 72 && !e.tooFar && !e.grow.isNull() && !after.leaves() && under.leaves();
                lines << QStringLiteral("pan %1: %2; grown and drawn on: %3; 3 px less: %4").arg(num(camera.pan))
                             .arg(text(e), text(after), text(under));
            }
            check(QStringLiteral("(c42-6) A TURNED CAMERA SEES PAST THE BACKDROP: the amounts are measured on the drawing itself - given "
                                 "them and drawn on, the same camera shows no cut edge; control: 3 px less and it does (three "
                                 "cameras)"),
                  all, lines.join(QStringLiteral(" | ")));
        }

        // (c42-7) TOO FAR, and what never counts.
        {
            const std::unique_ptr<Panel> wall(panelOf({{"Wall", 0.5, QRect()}}));
            const std::unique_ptr<Panel> hero(panelOf({{"Hero", 1.0, middleBox}}));
            const std::unique_ptr<Panel> paper(panelOf({}));
            const ArtExit at40 = exitOf(wall.get(), {aimed(40.0)}), at50 = exitOf(wall.get(), {aimed(50.0)});
            const ArtExit never = exitOf(wall.get(), {aimed(65.0, 0.0, Vec3(-4.0, 0.0, 0.0))});
            const ArtExit round = exitOf(wall.get(), {aimed(180.0)});
            const ArtExit past = exitOf(wall.get(), {aimed(20.0, 0.0, Vec3(0.0, 0.0, -11.0))});
            const ArtExit noEdge = exitOf(hero.get(), {aimed(20.0)}), noPaper = exitOf(paper.get(), {aimed(20.0)});
            wall->layers[1].visible = false;
            const ArtExit hidden = exitOf(wall.get(), {aimed(20.0)});
            wall->layers[1].visible = true;
            check(QStringLiteral("(c42-7) WHEN NO MARGIN COULD FILL THE FRAME it says so and gives no amounts: turned 50 degrees (more than "
                                 "the largest stage) and 65 from 4 m aside (a side of the frame never meets the drawing); at 40 it still "
                                 "gives them. Never off the art: turned wholly away, past the drawing, a drawing that reaches no edge, the "
                                 "Background alone, a hidden drawing"),
                  at40.leaves() && !at40.tooFar && !at40.grow.isNull() && at50.leaves() && at50.tooFar && at50.grow.isNull()
                      && never.leaves() && never.tooFar && never.grow.isNull() && !round.leaves() && !round.tooFar && !past.leaves()
                      && !noEdge.leaves() && !noPaper.leaves() && !hidden.leaves(),
                  QStringLiteral("40: %1; 50: %2; 65 aside: %3; round: %4; past: %5; no edge: %6; paper: %7; hidden: %8")
                      .arg(text(at40), text(at50), text(never), text(round), text(past), text(noEdge), text(noPaper), text(hidden)));
        }

        // (c42-8) ART KEPT PAST THE STAGE is art wherever the shot draws it: its edge is where it ends. (Aimed straight ahead
        // the shot leaves out what a still drawing on the picture plane keeps, as in 2D: there the stage is the edge.)
        {
            struct Case
            {
                double depth, pan, aside; // aside: the picture plane's px
                bool leaves;
                int right; // the amount asked for at the right; -1: some
            };
            QStringList lines;
            bool all = true;
            for (const Case &each : {Case{1.0, 0.0, 150.0, true, 150}, Case{1.0, 1.0, 150.0, false, 0}, Case{1.0, 1.0, 300.0, true, -1},
                                     Case{0.5, 0.0, 300.0, false, 0}, Case{0.5, 0.0, 500.0, true, 250}}) {
                const std::unique_ptr<Panel> wall(panelOf({{"Wall", each.depth, QRect()}}, QMargins(200, 200, 200, 200)));
                wall->marginTo(QMargins(), frameSize);
                const CameraState3D c = aimed(each.pan, 0.0, Vec3(each.aside / perMetre, 0.0, 0.0));
                const ArtExit e = exitOf(wall.get(), {c});
                // The picture's right side: the wall, or the white past it.
                const QImage shot = renderShot3D(*wall, wall->stage(), c, set, {}, nullptr, QSize(960, 540))
                                        .convertToFormat(QImage::Format_RGB32);
                const bool whiteAtRight = qRed(shot.pixel(957, 270)) >= 250;
                all = all && e.leaves() == each.leaves && whiteAtRight == each.leaves
                    && (each.right < 0 ? e.grow.right() > 200 : e.grow.right() == each.right);
                lines << QStringLiteral("Depth %1, turned %2, %3 px aside: %4, white at the right %5").arg(num(each.depth))
                             .arg(num(each.pan)).arg(num(each.aside)).arg(text(e)).arg(whiteAtRight);
            }
            check(QStringLiteral("(c42-8) ART KEPT 200 PX PAST THE STAGE IS ART WHERE THE SHOT DRAWS IT: the mark goes with the white at the "
                                 "picture's right side in five shots - a drawing on the picture plane seen straight and turned, one at "
                                 "Depth 50 %, within what it keeps and past it"),
                  all, lines.join(QStringLiteral(" | ")));
        }
    }

    // ---------------------------------------------------------------------------------------------------------------
    // (c4d) THE SMOOTH PATH, AND THE CANVAS'S OWN TWO VIEWS OF THE SET (round 4D, 2026-12-17; Figma C4-1 section 4).
    {
        Scene scene;
        Panel *one = depthPanel(), *two = depthPanel();
        scene.panels << one << two; // frames 0 to 144
        scene.camera.is3D = true;
        const World set = sceneWorld(scene);
        const QRectF frame(QPointF(-960, -540), QSizeF(1920, 1080));
        auto put = [&](CameraKey *k, double at) { // at a frame of the scene
            const bool second = at >= 72.0;
            k->panelUid = (second ? two : one)->uid.value();
            k->at = (second ? at - 72.0 : at) / 72.0;
        };
        auto placeAt = [&](double f) { return evaluateScene3D(scene, f, fps).place; };

        // (c4d-1) EVERY MOVE MADE BEFORE ROUND 4D, as it was: the fingerprint was recorded with the committed code of
        // 2026-12-16 (13802627b, this very block in a worktree of it).
        {
            auto old = [&](double at, const Vec3 &place, double pan, double tilt, double roll, double lens, Ease ease) {
                CameraKey k;
                put(&k, at);
                k.ease = ease;
                k.state3D.place = place;
                k.state3D.pan = pan;
                k.state3D.tilt = tilt;
                k.state3D.roll = roll;
                k.state3D.lens = lens;
                return k;
            };
            CameraKey round = old(60, Vec3(2.0, 0.5, -1.0), 0.0, 0.0, 0.0, 35.0, Ease::Linear);
            round.state3D.hasTarget = true;
            round.state3D.target = Vec3(0.3, 0.1, -5.0);
            round.orbit = 60.0;
            CameraKey held = round;
            put(&held, 90);
            held.orbit = 0.0;
            held.ease = Ease::EaseInOut;
            held.state3D.place = Vec3(-1.6, 0.7, -2.2);
            CameraKey pushed = held;
            put(&pushed, 110);
            pushed.ease = Ease::Linear;
            pushed.state3D.place = held.state3D.place + (held.state3D.target - held.state3D.place) * 0.4;
            scene.camera.keys = {old(0, Vec3(), 0.0, 0.0, 0.0, 35.0, Ease::Linear),
                                 old(18, Vec3(-0.8, 0.2, -1.5), 0.0, 0.0, 0.0, 35.0, Ease::EaseInOut),
                                 old(40, Vec3(1.4, 0.4, -2.5), 25.0, -8.0, 30.0, 50.0, Ease::EaseOut), round, held, pushed,
                                 old(130, Vec3(0.2, 0.0, -6.0), -12.0, 3.0, 0.0, 28.0, Ease::Hold),
                                 old(144, Vec3(), 0.0, 0.0, 0.0, 35.0, Ease::Linear)};
            quint64 print = 1469598103934665603ull;
            for (int half = 0; half <= 290; ++half) {
                const CameraState3D s = evaluateScene3D(scene, half * 0.5, fps);
                for (double v : {s.place.x, s.place.y, s.place.z, s.pan, s.tilt, s.roll, s.lens}) {
                    const qint64 n = std::llround(v * 1e6);
                    for (int b = 0; b < 8; ++b) {
                        print ^= quint64(n >> (8 * b)) & 0xffull;
                        print *= 1099511628211ull;
                    }
                }
            }
            check(QStringLiteral("(c4d-1) THE MOVES MADE BEFORE ROUND 4D ARE AS THEY WERE: a slide and push, a turn with a roll and "
                                 "another lens, an orbit, a push at a target, a move past the picture plane and a Hold - the camera "
                                 "at every half frame, to a millionth of a metre and of a degree"),
                  QString::number(print, 16) == QLatin1String("bab6fd884f0bb4e0"), QStringLiteral("recorded ") + QString::number(print, 16));
        }

        auto key = [&](double at, const Vec3 &place, MovePath path, Ease ease = Ease::Linear) {
            CameraKey k;
            put(&k, at);
            k.ease = ease;
            k.path = path;
            k.state3D.place = place;
            return k;
        };
        auto between = [](const Vec3 &a, const Vec3 &b) { // the angle between two ways, degrees
            const double l = a.length() * b.length();
            return l > 0.0 ? qRadiansToDegrees(std::atan2(a.cross(b).length(), a.dot(b))) : 180.0;
        };
        // The corner the camera turns on the spot at a frame: the way it comes against the way it goes.
        auto cornerAt = [&](double f) { return between(placeAt(f) - placeAt(f - 0.01), placeAt(f + 0.01) - placeAt(f)); };

        // (c4d-2) ROUND A CORNER.
        {
            const QVector<QPair<double, Vec3>> stops = {{0.0, Vec3()}, {36.0, Vec3(1.5, 0.3, -1.0)}, {60.0, Vec3(0.5, 0.9, -3.0)},
                                                        {108.0, Vec3(2.5, 1.0, -3.5)}, {144.0, Vec3(3.0, 0.2, -1.0)}};
            double worst[2] = {0.0, 0.0}, least[2] = {999.0, 999.0};
            double atKeys = 0.0;
            for (int curved = 0; curved < 2; ++curved) {
                scene.camera.keys.clear();
                for (const auto &stop : stops)
                    scene.camera.keys << key(stop.first, stop.second, curved ? MovePath::Curved : MovePath::Straight);
                for (double f : {36.0, 60.0, 108.0}) {
                    worst[curved] = qMax(worst[curved], cornerAt(f));
                    least[curved] = qMin(least[curved], cornerAt(f));
                }
                for (const auto &stop : stops)
                    atKeys = qMax(atKeys, (placeAt(stop.first) - stop.second).length());
            }
            check(QStringLiteral("(c4d-2) THE CAMERA GOES SMOOTHLY THROUGH ITS KEYS: five keys in a zigzag, curved - at each key "
                                 "between it goes on the way it came, within half a degree, and it is exactly at every key; "
                                 "control: the same keys set to Straight turn 30 degrees or more on the spot at each"),
                  worst[1] < 0.5 && least[0] > 30.0 && atKeys < 1e-12,
                  QStringLiteral("curved %1 degrees at most; straight %2 at least; at the keys %3 m off").arg(num(worst[1]))
                      .arg(num(least[0])).arg(num(atKeys)));
        }

        // (c4d-3) NO OVERSHOOT, on three hundred paths drawn by lot (the same each time).
        {
            quint32 lot = 20261217u;
            auto draw = [&](double from, double to) {
                lot = lot * 1664525u + 1013904223u;
                return from + (to - from) * double(lot >> 8) / double(1u << 24);
            };
            int pieces = 0, over = 0, back = 0, high = 0, plain = 0;
            double bow = 0.0;
            for (int trip = 0; trip < 300; ++trip) {
                QVector<Vec3> stops;
                for (int i = 0; i < 6; ++i)
                    stops << Vec3(draw(-4.0, 4.0), trip % 5 == 0 ? 0.0 : draw(-1.0, 3.0), draw(-6.0, 2.0));
                if (trip % 7 == 0)
                    stops[3] = stops.at(2) + Vec3(0.0, draw(0.2, 1.0), 0.0); // straight up
                scene.camera.keys.clear();
                for (int i = 0; i < 6; ++i)
                    scene.camera.keys << key(24.0 * i, stops.at(i), MovePath::Curved, Ease(trip % 4));
                for (int i = 0; i + 1 < 6; ++i) {
                    const Vec3 a = stops.at(i), b = stops.at(i + 1);
                    const double dx = b.x - a.x, dz = b.z - a.z, across = std::hypot(dx, dz);
                    const double low = qMin(a.y, b.y), top = qMax(a.y, b.y);
                    ++pieces;
                    double lastAlong = 0.0, lastY = a.y;
                    bool past = false, returns = false, above = false;
                    for (int f = 1; f < 24; ++f) {
                        const Vec3 p = placeAt(24.0 * i + f);
                        if (across > 1e-6) {
                            const double along = ((p.x - a.x) * dx + (p.z - a.z) * dz) / (across * across);
                            past = past || along < -1e-9 || along > 1.0 + 1e-9;
                            returns = returns || along < lastAlong - 1e-9;
                            lastAlong = along;
                            bow = qMax(bow, qAbs((p.x - a.x) * dz - (p.z - a.z) * dx) / (across * across));
                        }
                        above = above || p.y < low - 1e-9 || p.y > top + 1e-9;
                        returns = returns || (p.y - lastY) * (b.y - a.y) < -1e-9;
                        lastY = p.y;
                    }
                    over += past;
                    back += returns;
                    high += above;
                    // The control: the usual curve through points (each key's way is half the way from the one before it to the
                    // one after), on the same piece.
                    const Vec3 t0 = i > 0 ? (b - stops.at(i - 1)) * 0.5 : b - a, t1 = i + 2 < 6 ? (stops.at(i + 2) - a) * 0.5 : b - a;
                    bool out = false;
                    for (int n = 1; n < 24; ++n) {
                        const double s = n / 24.0, s2 = s * s, s3 = s2 * s;
                        const Vec3 p = a + t0 * (s3 - 2.0 * s2 + s) + (b - a) * (3.0 * s2 - 2.0 * s3) + t1 * (s3 - s2);
                        const double along = across > 1e-6 ? ((p.x - a.x) * dx + (p.z - a.z) * dz) / (across * across) : 0.5;
                        out = out || along < -1e-9 || along > 1.0 + 1e-9 || p.y < low - 1e-9 || p.y > top + 1e-9;
                    }
                    plain += out;
                }
            }
            check(QStringLiteral("(c4d-3) NO OVERSHOOT: on 1500 moves of 300 paths drawn by lot - every ease, keys past the picture "
                                 "plane, straight up, at one height - the camera never goes past either key along the line between "
                                 "them, never back, never higher or lower than they are, and bows aside by no more than 15 % of "
                                 "the move; control: the usual curve through the same keys goes past on more than 300 of them"),
                  pieces == 1500 && over == 0 && back == 0 && high == 0 && bow > 0.02 && bow < 0.15 && plain > 300,
                  QStringLiteral("%1 moves: past %2, back %3, higher or lower %4, bow %5; the usual curve past on %6").arg(pieces)
                      .arg(over).arg(back).arg(high).arg(num(bow)).arg(plain));
        }

        // (c4d-4) STRAIGHT, and two keys alone.
        {
            const Vec3 a(0.0, 0.0, 0.0), b(2.0, 1.0, -3.0);
            QStringList lines;
            double offLine[3] = {0.0, 0.0, 0.0};
            Vec3 half[3];
            const MovePath kinds[3] = {MovePath::Straight, MovePath::Curved, MovePath::AsIn2D};
            for (int i = 0; i < 3; ++i) {
                scene.camera.keys = {key(0, a, kinds[i]), key(72, b, MovePath::AsIn2D)};
                scene.camera.keys[1].state3D.pan = 30.0;
                for (int f = 1; f < 72; ++f)
                    offLine[i] = qMax(offLine[i], (placeAt(f) - a).cross(b - a).length() / (b - a).length());
                half[i] = placeAt(36);
                lines << QStringLiteral("off the line %1 m, halfway %2, %3, %4").arg(num(offLine[i])).arg(num(half[i].x))
                             .arg(num(half[i].y)).arg(num(half[i].z));
            }
            const double nearer = std::sqrt(5.0 * 2.0); // metres from the picture plane at the middle of the push, as in 2D
            check(QStringLiteral("(c4d-4) STRAIGHT IS STRAIGHT: the camera keeps to the line between the two keys in every frame, "
                                 "with the 2D camera's timing (halfway it is sqrt(5 x 2) m from the picture plane), and Curved with "
                                 "no move beside it is the same; control: the 2D camera's own way between them is 5 cm or more off "
                                 "the line"),
                  offLine[0] < 1e-12 && offLine[1] < 1e-12 && (half[0] - half[1]).length() < 1e-12
                      && qAbs(half[0].z + (5.0 - nearer)) < 1e-9 && offLine[2] > 0.05,
                  QStringLiteral("Straight: %1 | Curved: %2 | as in 2D: %3").arg(lines.at(0), lines.at(1), lines.at(2)));
        }

        // (c4d-5) A TARGET STAYS IN THE MIDDLE on the curve; (c4d-6) the moves beside it.
        {
            const Vec3 statue(0.4, 0.2, -5.5);
            auto sees = [&](CameraKey k) {
                k.state3D.hasTarget = true;
                k.state3D.target = statue;
                k.state3D = withAim(k.state3D);
                return k;
            };
            scene.camera.keys = {sees(key(0, Vec3(-2.0, 0.0, -1.0), MovePath::Curved, Ease::EaseInOut)),
                                 sees(key(72, Vec3(0.0, 1.0, 1.0), MovePath::Curved, Ease::EaseInOut)),
                                 sees(key(143, Vec3(2.5, 0.2, -1.5), MovePath::AsIn2D))};
            double worst = 0.0, offLine = 0.0;
            for (int f = 0; f <= 143; ++f) {
                const CameraState3D s = evaluateScene3D(scene, f, fps);
                const QPointF at = projectPoint(s, set, statue, frame);
                worst = qMax(worst, std::hypot(at.x(), at.y()));
                if (f < 72) {
                    const Vec3 a = scene.camera.keys.at(0).state3D.place, way = scene.camera.keys.at(1).state3D.place - a;
                    offLine = qMax(offLine, (s.place - a).cross(way).length() / way.length());
                }
            }
            check(QStringLiteral("(c4d-5) WHAT THE CAMERA LOOKS AT STAYS IN THE MIDDLE ON A CURVED PATH, within a millionth of a pixel "
                                 "in all 144 frames, while the path bends 10 cm or more off the straight line"),
                  worst < 1e-6 && offLine > 0.1, QStringLiteral("%1 px; %2 m off the line").arg(num(worst)).arg(num(offLine)));

            // An orbit into a curved move; a Hold; a curved move into a straight one.
            CameraKey round = sees(key(0, Vec3(0.4, 0.2, -1.5), MovePath::Curved)); // 4 m in front of it
            round.orbit = 90.0;
            const CameraKey from = sees(key(48, Vec3(4.4, 0.2, -5.5), MovePath::Curved));
            scene.camera.keys = {round, from, sees(key(96, Vec3(4.0, 0.2, -9.0), MovePath::AsIn2D))};
            const double afterOrbit = cornerAt(48);
            const double radius = (placeAt(24) - statue).length();
            scene.camera.keys = {key(0, Vec3(-2.0, 0.0, 0.0), MovePath::Curved, Ease::Hold), key(48, Vec3(), MovePath::Curved),
                                 key(96, Vec3(1.0, 0.0, -2.0), MovePath::AsIn2D)};
            double afterHold = 0.0;
            for (int f = 49; f < 96; ++f)
                afterHold = qMax(afterHold, placeAt(f).cross(Vec3(1.0, 0.0, -2.0)).length() / std::sqrt(5.0));
            const bool holds = (placeAt(40) - Vec3(-2.0, 0.0, 0.0)).length() < 1e-12;
            scene.camera.keys = {key(0, Vec3(), MovePath::Curved), key(48, Vec3(1.0, 0.0, -2.0), MovePath::Straight),
                                 key(96, Vec3(3.0, 0.0, -2.0), MovePath::AsIn2D)};
            const double intoStraight = cornerAt(48);
            double straight = 0.0;
            for (int f = 49; f < 96; ++f)
                straight = qMax(straight, qAbs(placeAt(f).z + 2.0));
            check(QStringLiteral("(c4d-6) THE MOVES BESIDE A CURVED ONE: it goes on the way an orbit let it go, and turns to the way "
                                 "of a straight move before that begins, each within half a degree - the orbit stays round and the "
                                 "straight move straight; after a Hold it starts afresh, in a straight line"),
                  afterOrbit < 0.5 && qAbs(radius - 4.0) < 1e-9 && intoStraight < 0.5 && straight < 1e-12 && holds && afterHold < 1e-12,
                  QStringLiteral("after the orbit %1 degrees (radius %2 m), into the straight %3 (off %4 m), after the Hold %5 m off a line")
                      .arg(num(afterOrbit)).arg(num(radius)).arg(num(intoStraight)).arg(num(straight)).arg(num(afterHold)));
        }

        // (c4d-7) WHICH PATH A NEW KEY'S MOVE HAS, and (c4d-8) the file.
        {
            auto kindOf = [](MovePath p) {
                return p == MovePath::Curved ? QStringLiteral("curved")
                                             : p == MovePath::Straight ? QStringLiteral("straight") : QStringLiteral("as in 2D");
            };
            auto added = [&](double at, QString *before) { // a key put at a frame: its own path, and the one's before it
                CameraKey k = key(at, Vec3(0.5, 0.0, -0.5), MovePath::AsIn2D);
                SceneCamera after = scene.camera;
                keepPath(scene, at, fps, 0, &k, &after);
                *before = kindOf(after.keys.at(1).path);
                return kindOf(k.path);
            };
            QString b0, b1, b2, b3;
            scene.camera.keys = {key(24, Vec3(), MovePath::AsIn2D), key(72, Vec3(1.0, 0.0, -1.0), MovePath::AsIn2D)};
            const QString first = added(0, &b0), inside = added(48, &b1), last = added(120, &b2);
            scene.camera.keys[0].path = MovePath::Straight;
            const QString inStraight = added(48, &b3);
            check(QStringLiteral("(c4d-7) A NEW KEY'S MOVE IS CURVED: added after the last key it makes the move that leads to it "
                                 "curved, and before the first key its own; put into a move it goes on on that move's path - the "
                                 "2D camera's way in a scene switched to 3D, or Straight - and changes no other"),
                  first == QLatin1String("curved") && b0 == QLatin1String("as in 2D") && inside == QLatin1String("as in 2D")
                      && b1 == QLatin1String("as in 2D") && last == QLatin1String("as in 2D") && b2 == QLatin1String("curved")
                      && inStraight == QLatin1String("straight") && b3 == QLatin1String("as in 2D"),
                  QStringLiteral("before the first %1 (%2); inside %3 (%4); after the last %5 (%6); in a straight one %7 (%8)")
                      .arg(first, b0, inside, b1, last, b2, inStraight, b3));

            scene.camera.made3D = true;
            scene.camera.keys = {key(0, Vec3(), MovePath::AsIn2D), key(48, Vec3(1.0, 0.0, -1.0), MovePath::AsIn2D)};
            const bool plainWrites = writesPath(scene);
            const QByteArray plain = QJsonDocument(toJson(scene)).toJson(QJsonDocument::Compact);
            scene.camera.keys[0].path = MovePath::Curved;
            scene.camera.keys.insert(1, key(24, Vec3(0.5, 0.0, 0.0), MovePath::Straight));
            const bool writes = writesPath(scene);
            const QJsonObject saved = toJson(scene);
            const QVector<CameraKey> were = scene.camera.keys;
            scene.camera = SceneCamera();
            fromJson(saved, scene);
            QStringList read;
            for (const CameraKey &k : scene.camera.keys)
                read << kindOf(k.path);
            check(QStringLiteral("(c4d-8) A MOVE'S PATH IS SAVED AND READ: curved, straight and the 2D camera's way come back as they "
                                 "were, the last not written - so a scene with none but those is saved as before round 4D"),
                  scene.camera.is3D && read == QStringList({QStringLiteral("curved"), QStringLiteral("straight"), QStringLiteral("as in 2D")})
                      && writes && !plainWrites && !plain.contains("\"path\"") && were.size() == 3,
                  QStringLiteral("read %1; writes %2, plain %3").arg(read.join(QStringLiteral(", "))).arg(writes).arg(plainWrites));
        }

        // (c4d-9) THE PATH AS IT IS DRAWN, and a key's point moved.
        {
            scene.camera.keys = {key(0, Vec3(), MovePath::Curved), key(48, Vec3(1.0, 0.5, -1.0), MovePath::Curved, Ease::Hold),
                                 key(72, Vec3(2.0, 0.5, 0.0), MovePath::Curved), key(120, Vec3(3.0, 0.0, -2.0), MovePath::AsIn2D)};
            scene.camera.keys[1].state3D.hasTarget = true;
            scene.camera.keys[1].state3D.target = Vec3(0.0, 0.0, -5.0);
            const CameraPath path = cameraPath(scene, fps);
            double apart = 0.0;
            for (int i = 0; i < path.moves.size(); ++i)
                for (int j = 0; j < path.moves.at(i).points.size() && !path.moves.at(i).holds; ++j) {
                    const double f = path.frames.at(i) + (path.frames.at(i + 1) - path.frames.at(i)) * j / 32.0;
                    apart = qMax(apart, (path.moves.at(i).points.at(j) - placeAt(f)).length());
                }
            const bool shape = path.keys == QVector<int>({0, 1, 2, 3}) && path.moves.size() == 3 && !path.moves.at(0).holds
                && path.moves.at(1).holds && path.moves.at(0).points.size() == 33 && path.moves.at(1).points.size() == 2;
            const Vec3 to(1.5, 0.5, -2.0);
            const SceneCamera after = cameraKeyMoved(scene, 1, to);
            CameraState3D aimed = scene.camera.keys.at(1).state3D;
            aimed.place = to;
            aimed = withAim(aimed);
            bool others = after.keys.size() == 4;
            for (int i : {0, 2, 3})
                others = others && after.keys.at(i).state3D == scene.camera.keys.at(i).state3D;
            const CameraPath moved = cameraPath(scene, after, fps);
            const Vec3 sight = cameraTurn(after.keys.at(1).state3D).map(Vec3(0.0, 0.0, -1.0));
            check(QStringLiteral("(c4d-9) THE PATH AS IT IS DRAWN is where the camera goes, with nothing between a Hold's keys; a key's "
                                 "point moved to another place moves that key alone, which goes on looking at its target, and the "
                                 "path drawn with it goes through the new place while the scene's own keys are as they were"),
                  shape && apart < 1e-12 && others && after.keys.at(1).state3D == aimed && moved.places.at(1) == to
                      && path.places.at(1) == Vec3(1.0, 0.5, -1.0) && scene.camera.keys.at(1).state3D.place == Vec3(1.0, 0.5, -1.0)
                      && between(sight, Vec3(0.0, 0.0, -5.0) - to) < 1e-6,
                  QStringLiteral("shape %1, apart %2 m, the others %3, aimed %4 degrees off").arg(shape).arg(num(apart)).arg(others)
                      .arg(num(between(sight, Vec3(0.0, 0.0, -5.0) - to))));
        }

        // (c4d-10) EXPLORE VIEW'S PICTURE: the set from behind, the drawings by how far they are, on the dark ground.
        {
            std::unique_ptr<Panel> cards(makeBlankPanel(QSize(960, 540)));
            cards->layers.removeLast();
            for (int i = 0; i < 2; ++i) { // a red drawing at Depth 50 %, and a blue one before it on the picture plane
                Layer layer = makeRasterLayer(i ? QStringLiteral("Blue") : QStringLiteral("Red"), QSize(960, 540));
                QPainter p(&layer.image);
                p.fillRect(QRect(400, 190, 160, 160), i ? QColor(30, 60, 220) : QColor(220, 30, 30));
                p.end();
                layer.parallax = i ? 1.0 : 0.5;
                cards->layers << layer;
            }
            const World w = worldFor(cards->cameraCanvas(), cards->stage().frame);
            auto middleOf = [&](const CameraState3D &eye, SetPicture picture, QColor *corner) {
                Shot3DOptions options;
                options.picture = picture;
                const bool explore = picture == SetPicture::Explore;
                const QImage seen = renderShot3D(explore ? exploreOrder(*cards, eye, w) : *cards, cards->stage(), eye, w, {}, nullptr,
                                                 QSize(480, 270), options);
                *corner = seen.pixelColor(3, 3);
                return seen.pixelColor(240, 135);
            };
            const CameraState3D front, behind = eyeRound(Vec3(0.0, 0.0, -7.5), 180.0, 0.0, 12.0); // 19.5 m back, looking forward
            QColor c0, c1, c2;
            const QColor shot = middleOf(front, SetPicture::Shot, &c0), explored = middleOf(front, SetPicture::Explore, &c1);
            const QColor fromBehind = middleOf(behind, SetPicture::Explore, &c2);
            QColor c3;
            const QColor shotBehind = middleOf(behind, SetPicture::Shot, &c3);
            const QColor blue(30, 60, 220), red(220, 30, 30), white(Qt::white), ground = QColor::fromRgb(kExploreGround);
            check(QStringLiteral("(c4d-10) EXPLORE VIEW SHOWS THE SET FROM ANYWHERE: from behind it the drawing at Depth 50 % is before "
                                 "the one on the picture plane, whatever the Layers panel says, and round them is the dark ground; "
                                 "from the front it is the shot's order; control: the shot's own picture from behind shows neither "
                                 "(a camera past a card does not draw it), on white"),
                  near3(shot, blue) && near3(c0, white) && near3(explored, blue) && near3(c1, ground) && near3(fromBehind, red)
                      && near3(c2, ground) && near3(shotBehind, white) && near3(c3, white),
                  QStringLiteral("shot %1 on %2; explored %3 on %4; from behind %5 on %6; the shot from there %7")
                      .arg(shot.name(), c0.name(), explored.name(), c1.name(), fromBehind.name(), c2.name(), shotBehind.name()));
        }

        // (c4d-11) WHERE THINGS STAND ON THE FLOOR PLAN, and the eye round the set.
        {
            std::unique_ptr<Panel> cards(makeBlankPanel(QSize(960, 540)));
            cards->layers.removeLast();
            Layer layer = makeRasterLayer(QStringLiteral("Card"), QSize(960, 540));
            {
                QPainter p(&layer.image);
                p.fillRect(QRect(200, 100, 480, 300), Qt::black);
            }
            layer.parallax = 0.5; // 10 m
            cards->layers << layer;
            const World w = worldFor(cards->cameraCanvas(), cards->stage().frame);
            Vec3 left, right;
            const bool found = cardEnds(*cards, cards->layers.last(), 0.0, w, &left, &right); // (the first is the Background)
            const double perPx = 2.0 * w.metresPerPixel();
            Layer sky = layer;
            sky.parallax = 0.0;
            cards->layers << sky;
            Vec3 skyLeft, skyRight;
            const bool horizon = cardEnds(*cards, cards->layers.last(), 0.0, w, &skyLeft, &skyRight);
            const CameraState3D eye = eyeRound(Vec3(1.0, 0.5, -4.0), 90.0, 0.0, 6.0), high = eyeRound(Vec3(1.0, 0.5, -4.0), 30.0, 40.0, 6.0);
            auto looksAtIt = [&](const CameraState3D &s) {
                return between(cameraTurn(s).map(Vec3(0.0, 0.0, -1.0)), Vec3(1.0, 0.5, -4.0) - s.place);
            };
            check(QStringLiteral("(c4d-11) ON THE FLOOR PLAN a drawing at Depth 50 % stands 10 m away, as wide there as its art - 480 px of "
                                 "it twice as large as on the picture plane - and one at Depth 0 % stands nowhere; the eye a quarter "
                                 "round the set stands at its right, and from anywhere looks at its middle"),
                  found && !horizon && qAbs(left.z + 10.0) < 1e-9 && qAbs(right.x - left.x - 480.0 * perPx) < 1e-9
                      && qAbs(left.x - (200.0 - 480.0) * perPx) < 1e-9 && (eye.place - Vec3(7.0, 0.5, -4.0)).length() < 1e-9
                      && looksAtIt(eye) < 1e-6 && looksAtIt(high) < 1e-6 && high.place.y > 4.0,
                  QStringLiteral("from %1 to %2 at %3; the eye at %4, %5, %6").arg(num(left.x)).arg(num(right.x)).arg(num(left.z))
                      .arg(num(eye.place.x)).arg(num(eye.place.y)).arg(num(eye.place.z)));
        }
    }

    // ---------------------------------------------------------------------------------------------------------------
    // (c4d2) WHAT TOP VIEW DRAGS, THE KEY THAT HOLDS HOW FAR A THING STANDS, AND THE ART KEPT PAST THE STAGE IN A SCENE
    // WHOSE CAMERA TURNS (round 4D2, 2026-12-17; Figma C4-5 with the user's answers 1, 2 and 5 of that day).
    {
        const QSize size(1920, 1080);
        const QColor orange(240, 150, 60);
        Scene scene;
        Panel *panel = makeBlankPanel(size);
        panel->layers.removeLast();
        panel->setLength(72, 24);
        scene.panels << panel;
        scene.camera.is3D = scene.camera.made3D = true;
        const World set = sceneWorld(scene);
        const double m = set.metresPerPixel();
        const Ease eases[5] = {Ease::Linear, Ease::EaseIn, Ease::EaseOut, Ease::EaseInOut, Ease::Hold};
        {
            Layer made = makeRasterLayer(QStringLiteral("Hero"), size);
            QPainter p(&made.image);
            p.fillRect(QRect(860, 400, 200, 300), orange);
            p.end();
            made.pivot = QPointF(960, 550);
            made.animate = true;
            panel->layers << made;
        }
        Layer &hero = panel->layers[1];
        auto walkKey = [](double at, double dx, double depth, Ease ease) {
            LayerKey k;
            k.at = at;
            k.pose.dx = dx;
            k.depth = depth;
            k.ease = ease;
            return k;
        };
        auto middleAt = [&](double at, Vec3 *l = nullptr, Vec3 *r = nullptr) { // the card's middle on the plan
            Vec3 left, right;
            if (!cardEnds(*panel, hero, at, set, &left, &right))
                return Vec3(1e9, 0.0, 0.0);
            if (l)
                *l = left;
            if (r)
                *r = right;
            return (left + right) * 0.5;
        };
        auto cameraKey = [&](double at, double pan, const Vec3 &place) {
            CameraState3D s;
            s.place = place;
            s.pan = pan;
            CameraKey k;
            k.panelUid = panel->uid.value();
            k.at = at;
            k.ease = Ease::Hold;
            k.state3D = s;
            k.state = nearest2D(s, set);
            return k;
        };
        // The shot as the app draws it: through the 3D camera where the 2D framing would not draw it exactly. (The app's own
        // way there, layer3d's, is not linked here; the l4d2 slice goes through it.)
        auto shotOfState = [](const Panel &of, const CameraState &s, const QSize &out, double at) {
            if (!s.view3D || s.view3D->exact2D)
                return renderShot(of, s, of.stage(), out, at);
            Shot3DOptions options;
            options.at = at;
            options.keepsArt = s.view3D->keepsArt;
            return renderShot3D(of, of.stage(), s.view3D->camera, s.view3D->world, {}, nullptr, out, options);
        };

        // (c4d2-1) KEYS WITHOUT THE NUMBER, as every one before this round.
        {
            quint32 lot = 4207u;
            auto next = [&lot] {
                lot = lot * 1664525u + 1013904223u;
                return double(lot >> 8) / double(1 << 24);
            };
            int asked = 0, apart = 0, walked = 0;
            for (int t = 0; t < 300; ++t) {
                hero.keys.clear();
                const int n = 2 + int(next() * 3.0);
                for (int i = 0; i < n; ++i) {
                    LayerKey k = walkKey((i + next()) / n, 400.0 * next() - 200.0, 0.0, eases[int(next() * 5.0) % 5]);
                    k.pose.dy = 300.0 * next() - 150.0;
                    k.pose.rotation = 90.0 * next() - 45.0;
                    k.pose.scale = 0.5 + next();
                    k.pose.opacity = next();
                    hero.keys << k;
                }
                Layer numbered = hero;
                for (LayerKey &k : numbered.keys)
                    k.depth = 0.2 + 1.7 * next();
                for (int f = 0; f < 72; f += 5) {
                    const double at = panelAt(f, 72);
                    const LayerPose plain = panel->layerPoseAt(hero, at);
                    ++asked;
                    apart += panel->layerPoseAt(hero, at, true) != plain || panel->layerPoseAt(numbered, at) != plain ? 1 : 0;
                    const LayerPose walks = panel->layerPoseAt(numbered, at, true);
                    walked += walks.dx != plain.dx ? 1 : 0;
                    apart += walks.rotation != plain.rotation || walks.scale != plain.scale || walks.opacity != plain.opacity ? 1 : 0;
                }
            }
            check(QStringLiteral("(c4d2-1) A KEY WITHOUT A DISTANCE PLAYS AS IT DID, in a 3D scene as in a 2D one, and a 2D scene does not "
                                 "read the distance a key has: 300 layers of keys drawn by lot, every fifth frame, the same to the last "
                                 "bit; a walk changes only the place - turn, size and opacity go as ever; control: with distances, a 3D "
                                 "scene puts them elsewhere"),
                  asked == 300 * 15 && apart == 0 && walked > 1500, // (before its first key and after its last a layer stands still)
                  QStringLiteral("%1 asked, %2 apart, %3 walked").arg(asked).arg(apart).arg(walked));
        }

        // (c4d2-2) THE WALK: from 5 m, 1.5 m or so left, to 12.5 m at the right; and a model's from 4 to 9 m.
        {
            double worst = 0.0, worstModel = 0.0, plainOff = 0.0, sized = 0.0;
            Layer statue = makeRasterLayer(QStringLiteral("Statue"), size);
            statue.type = QStringLiteral("model3d");
            statue.model.lens = 50.0;
            statue.model.distance = 4.0;
            statue.model.scale = 1.6;
            statue.model.x = 120.0;
            statue.model.y = 30.0;
            statue.animate = true;
            auto standsAt = [&](double at) {
                const Layer::Model3D now = panel->modelInSet(statue, at);
                return placementFromPhase3(now.orbit, now.tilt, now.roll, now.lens, now.distance, now.x, now.y, now.scale, Vec3(), set);
            };
            for (Ease e : eases) {
                hero.keys = {walkKey(0.0, -300.0, 1.0, e), walkKey(1.0, 200.0, 0.4, e)};
                statue.keys = {walkKey(0.0, -250.0, 4.0, e), walkKey(1.0, 420.0, 9.0, e)};
                const Vec3 from = middleAt(0.0), to = middleAt(1.0), modelFrom = standsAt(0.0).centre, modelTo = standsAt(1.0).centre;
                for (int f = 0; f < 72; ++f) {
                    const double at = panelAt(f, 72), w = shotcam::ease(e, at);
                    worst = qMax(worst, (middleAt(at) - (from + (to - from) * w)).length());
                    const ModelPlacement stands = standsAt(at);
                    Vec3 flat = stands.centre - (modelFrom + (modelTo - modelFrom) * w);
                    flat.y = 0.0; // (its height is on the plan's other side: it goes with the way the base camera sees it)
                    worstModel = qMax(worstModel, flat.length());
                    sized = qMax(sized, qAbs(stands.scale - standsAt(0.0).scale));
                    // The control: the key's own numbers on the ease's w, the way they would go without it.
                    const double plainX = (-300.0 + 500.0 * w) * m / (1.0 - 0.6 * w), plainZ = -5.0 / (1.0 - 0.6 * w);
                    plainOff = qMax(plainOff, (Vec3(plainX, 0.0, plainZ) - (from + (to - from) * w)).length());
                }
            }
            const Vec3 from = middleAt(0.0), to = middleAt(1.0);
            check(QStringLiteral("(c4d2-2) BETWEEN TWO KEYS A CARD AND A 3D MODEL WALK STRAIGHT THROUGH THE SET, the metres going by the key's "
                                 "ease: a card from 5 m to 12.5 m and a model from 4 to 9 of its distances, on each of the five eases, "
                                 "every frame on the straight line, within a millionth of a millimetre; the model keeps its size; control: "
                                 "the key's bare numbers on the ease would bow more than half a metre off it"),
                  worst < 1e-9 && worstModel < 1e-9 && sized < 1e-12 && plainOff > 0.5 && qAbs(from.z + 5.0) < 1e-9
                      && qAbs(to.z + 12.5) < 1e-9 && qAbs(to.x - 200.0 * m / 0.4) < 1e-9,
                  QStringLiteral("card %1 m, model %2 m, its size %3, the bare numbers %4 m; from %5,%6 to %7,%8").arg(num(worst))
                      .arg(num(worstModel)).arg(num(sized)).arg(num(plainOff)).arg(num(from.x)).arg(num(from.z)).arg(num(to.x)).arg(num(to.z)));
        }

        // (c4d2-3) THE DRAWN PICTURE shows it where the plan says, from a camera that looks straight and from one turned.
        {
            hero.keys = {walkKey(0.0, -300.0, 1.0, Ease::Linear), walkKey(1.0, 200.0, 0.4, Ease::Linear)};
            const QSize out(1920, 1080);
            auto edgesOf = [&](const QImage &picture) { // the first and the last column of orange
                const QImage x = picture.convertToFormat(QImage::Format_RGB32);
                int first = -1, last = -1;
                for (int c = 0; c < x.width(); ++c)
                    for (int y = 0; y < x.height(); y += 4)
                        if (near3(QColor(x.pixel(c, y)), orange, 60)) {
                            first = first < 0 ? c : first;
                            last = c;
                            break;
                        }
                return QPair<int, int>(first, last);
            };
            QStringList lines;
            double worst = 0.0, without = 0.0;
            bool live = true;
            for (double pan : {0.0, 18.0}) {
                scene.camera.keys = {cameraKey(0.0, pan, pan == 0.0 ? Vec3() : Vec3(-1.2, 0.0, -0.5))};
                for (int f : {0, 23, 47, 71}) {
                    const double at = panelAt(f, 72);
                    const CameraState s = evaluateAtPanel(scene, 0, f, fps, 0);
                    live = live && s.view3D && !s.view3D->exact2D;
                    if (!s.view3D)
                        break;
                    Vec3 left, right;
                    middleAt(at, &left, &right);
                    double ahead = 0.0, ahead2 = 0.0;
                    const QRectF whole(QPointF(0, 0), QSizeF(out));
                    const QPointF a = projectPoint(s.view3D->camera, set, left, whole, false, &ahead),
                                  b = projectPoint(s.view3D->camera, set, right, whole, false, &ahead2);
                    const auto drawn = edgesOf(shotOfState(*panel, s, out, at));
                    worst = qMax(worst, qMax(qAbs(drawn.first - a.x()), qAbs(drawn.second + 1 - b.x())));
                    live = live && ahead > 0.0 && ahead2 > 0.0 && drawn.first >= 0;
                    if (pan != 0.0 && f == 71) { // the control: the same keys without their numbers
                        const QVector<LayerKey> were = hero.keys;
                        for (LayerKey &k : hero.keys)
                            k.depth = 0.0;
                        const auto plain = edgesOf(shotOfState(*panel, s, out, at));
                        without = qAbs(plain.first - a.x());
                        hero.keys = were;
                    }
                    lines << QStringLiteral("%1/%2: %3-%4").arg(num(pan)).arg(f).arg(drawn.first).arg(drawn.second);
                }
            }
            check(QStringLiteral("(c4d2-3) THE SHOT SHOWS THE CARD WHERE IT HAS WALKED TO: in four frames of the walk, from the base camera "
                                 "and from one turned and moved aside, its two sides are drawn where its place on the plan falls in the "
                                 "frame, within 2 px of 1920; control: the same keys without their distances are drawn more than 100 px "
                                 "away"),
                  live && worst < 2.0 && without > 100.0,
                  QStringLiteral("live %1, worst %2 px, without %3 px; %4").arg(live).arg(num(worst)).arg(num(without))
                      .arg(lines.join(QStringLiteral(" "))));
            // ...and what the note calls passed is asked at the place in the panel.
            hero.keys = {walkKey(0.0, 0.0, 1.0, Ease::Linear), walkKey(1.0, 0.0, 2.0, Ease::Linear)};
            CameraState3D nearerBy;
            nearerBy.place = Vec3(0.0, 0.0, -3.0);
            const QStringList first = passedCards(*panel, nearerBy, set, 0.0), last = passedCards(*panel, nearerBy, set, 1.0);
            check(QStringLiteral("(c4d2-3) A CARD THAT WALKS PAST THE CAMERA IS PASSED FROM THEN ON: from 5 m to 2.5 m with the camera 3 m "
                                 "ahead - not at the panel's start, and at its end"),
                  first.isEmpty() && last == QStringList{QStringLiteral("Hero")},
                  QStringLiteral("'%1' then '%2'").arg(first.join(QLatin1Char(',')), last.join(QLatin1Char(','))));
        }

        // (c4d2-4) THE NUMBERS OF A DRAG: whole percents both ways, and the point under the pen stays under it.
        {
            bool round = true;
            for (int p = 1; p <= 200; ++p)
                round = round && qAbs(depthAtMetres(metresAtDepth(p / 100.0, set), set) - p / 100.0) < 1e-12;
            const double ends[4] = {depthAtMetres(0.3, set), depthAtMetres(1e7, set), depthAtMetres(6.25, set), depthAtMetres(6.21, set)};
            double worst = 0.0;
            int tried = 0;
            for (double a : {0.3, 1.0, 1.7})
                for (double toA : {0.25, 0.8, 2.0})
                    for (double x : {-2.0, 0.4})
                        for (double toX : {-3.0, 1.1}) {
                            const double px = x * a / m; // where that point is drawn, stage px from the frame's centre
                            worst = qMax(worst, qAbs((px + cardSlide(x, a, toX, toA, set)) * m / toA - toX));
                            ++tried;
                        }
            check(QStringLiteral("(c4d2-4) A CARD'S DEPTH FOLLOWS THE PEN IN WHOLE PERCENTS, from 200 % at 2.5 m to 1 % far away, and the point "
                                 "of it that was taken stays under the pen: 36 drags, within a billionth of a metre; 6.25 m and 6.21 m "
                                 "are both 80 and 81 %, never between"),
                  round && ends[0] == 2.0 && ends[1] == 0.01 && ends[2] == 0.8 && ends[3] == 0.81 && tried == 36 && worst < 1e-9,
                  QStringLiteral("round %1, ends %2 %3 %4 %5, worst %6").arg(round).arg(num(ends[0])).arg(num(ends[1])).arg(num(ends[2]))
                      .arg(num(ends[3])).arg(num(worst)));
        }

        // (c4d2-5) ART KEPT PAST THE STAGE (answer 5, Way B).
        {
            // A wall drawn 200 px past the frame each way, its margins then taken in: the stage ends where the wall goes on.
            const QSize wide = size.grownBy(QMargins(200, 200, 200, 200));
            Panel *walled = makeBlankPanel(wide);
            walled->layers.removeLast();
            Layer wall = makeRasterLayer(QStringLiteral("Wall"), wide);
            wall.image.fill(QColor(90, 120, 150));
            { // a pattern over its middle, or a picture that has shifted would look the same (the red run's finding)
                QPainter p(&wall.image);
                p.setRenderHint(QPainter::Antialiasing, true);
                for (int i = 0; i < 12; ++i)
                    p.fillRect(QRectF(700.3 + 70 * i, 400.7 + 31 * i, 33.5, 47.5), QColor(240 - 15 * i, 60 + 12 * i, 90));
            }
            walled->layers << wall;
            walled->margin = QMargins(200, 200, 200, 200);
            walled->setLength(72, 24);
            walled->marginTo(QMargins(), size);
            Scene kept;
            kept.panels << walled;
            const World w = sceneWorld(kept);
            struct Shot
            {
                QColor right;
                QImage picture;
                ArtExit marks;
            };
            auto shotOf = [&](bool is3D, const QVector<QPair<double, CameraState3D>> &keys, int f) {
                kept.camera = SceneCamera();
                kept.camera.is3D = is3D;
                kept.camera.made3D = is3D;
                for (const auto &k : keys) {
                    CameraKey c;
                    c.panelUid = walled->uid.value();
                    c.at = k.first;
                    c.ease = Ease::Hold;
                    c.state3D = k.second;
                    c.state = nearest2D(k.second, w);
                    kept.camera.keys << c;
                }
                Shot s;
                s.picture = shotOfState(*walled, evaluateAtPanel(kept, 0, f, fps, 0), QSize(960, 540), panelAt(f, 72))
                                .convertToFormat(QImage::Format_RGB32);
                s.right = QColor(s.picture.pixel(950, 270));
                s.marks = artExit(kept, 0, fps, 0, walled->stage());
                return s;
            };
            CameraState3D aside, inside, turned, looking;
            aside.place = Vec3(150.0 * w.metresPerPixel(), 0.0, 0.0); // straight ahead, 150 px past the stage's right side
            inside.place = Vec3(0.0, 0.0, -1.5);                     // straight ahead, the frame inside the stage
            turned.pan = 8.0;
            looking.hasTarget = true;
            looking.target = Vec3(0.0, 0.0, -5.0);
            const Shot alone = shotOf(true, {{0.0, aside}}, 0);
            const Shot withTurn = shotOf(true, {{0.0, aside}, {0.5, turned}}, 0);
            const Shot withTarget = shotOf(true, {{0.0, aside}, {0.5, looking}}, 0);
            const Shot flat = shotOf(false, {{0.0, aside}}, 0);
            const Shot in3D = shotOf(true, {{0.0, inside}}, 0), in2D = shotOf(false, {{0.0, inside}}, 0);
            const Shot inTurning = shotOf(true, {{0.0, inside}, {0.5, turned}}, 0);
            const QColor blue(90, 120, 150);
            check(QStringLiteral("(c4d2-5) ART KEPT PAST THE STAGE SHOWS IN EVERY FRAME OF A SCENE WHOSE CAMERA TURNS: a wall drawn 200 px past "
                                 "the stage, the camera straight ahead and 150 px aside - with another key that pans, or looks at "
                                 "something, the wall goes on to the frame's side and nothing is marked; without one it ends at the stage "
                                 "and is marked, as today, and a 2D scene's is as it was"),
                  near3(withTurn.right, blue) && withTurn.marks.first != 0 && near3(withTarget.right, blue)
                      && near3(alone.right, QColor(255, 255, 255)) && alone.marks.first == 0 && near3(flat.right, QColor(0, 0, 0))
                      && flat.marks.first == 0,
                  QStringLiteral("turning %1 marked from %2, looking %3, alone %4 marked from %5, 2D %6").arg(withTurn.right.name())
                      .arg(withTurn.marks.first).arg(withTarget.right.name(), alone.right.name()).arg(alone.marks.first)
                      .arg(flat.right.name()));
            const Diff same = differ(in3D.picture, in2D.picture), sameTurning = differ(inTurning.picture, in2D.picture);
            check(QStringLiteral("(c4d2-5) A SCENE JUST SWITCHED TO 3D IS PIXEL FOR PIXEL THE 2D ONE'S with such a wall, its frame inside the "
                                 "stage; control: the frame 150 px aside is not"),
                  same.count == 0 && sameTurning.most <= 2 && differ(alone.picture, in2D.picture).count > 1000,
                  QStringLiteral("%1 px apart; in the turning scene %2 px, %3 at most").arg(same.count).arg(sameTurning.count)
                      .arg(sameTurning.most));
        }

        // (c4d2-6) A DRAWING'S MAIN COLOUR, for its bar on the plan.
        {
            Layer art = makeRasterLayer(QStringLiteral("Art"), size);
            QPainter p(&art.image);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(QPen(QColor(20, 20, 24), 6));
            p.setBrush(QColor(60, 140, 90));
            p.drawEllipse(QRectF(700, 300, 420, 380));
            p.setBrush(QColor(200, 60, 60));
            p.drawRect(QRectF(820, 420, 90, 90));
            p.end();
            const QColor most(mainColour(art));
            const QRgb none = mainColour(makeRasterLayer(QStringLiteral("Empty"), size));
            check(QStringLiteral("(c4d2-6) A DRAWING'S MAIN COLOUR IS THE ONE MOST OF IT HAS: a green figure with a red patch and dark lines is "
                                 "green, and an empty drawing has none"),
                  near3(most, QColor(60, 140, 90), 6) && qAlpha(none) == 0, QStringLiteral("%1, empty %2").arg(most.name()).arg(none));
        }
    }
}

// ===================================================================================================================
// (c4m) THE MEASUREMENTS - reported, never judged (the user's (g); decision 8 comes after them).

namespace {

double privateMb()
{
    PROCESS_MEMORY_COUNTERS_EX counters;
    ZeroMemory(&counters, sizeof(counters));
    counters.cb = sizeof(counters);
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
                                sizeof(counters)))
        return double(counters.PrivateUsage) / (1024.0 * 1024.0);
    return 0.0;
}

// Frames through the platform's MP4 encoder, as the export does; the time it all took.
bool encodeMovie(const QString &path, const QSize &size, int frames, const std::function<QImage(int)> &frameAt,
                 double *ms, QString *why)
{
    std::unique_ptr<sankoexport::MovieEncoder> encoder(sankoexport::createMovieEncoder());
    if (!encoder) {
        *why = QStringLiteral("no encoder on this computer");
        return false;
    }
    bool done = false, ok = false;
    QString error;
    QObject::connect(encoder.get(), &sankoexport::MovieEncoder::finished, [&](bool o, const QString &e) {
        done = true;
        ok = o;
        error = e;
    });
    QElapsedTimer clock;
    clock.start();
    sankoexport::MovieSpec spec;
    spec.path = path;
    spec.frameSize = size;
    spec.fps = 24;
    if (!encoder->begin(spec, &error)) {
        *why = error;
        return false;
    }
    for (int i = 0; i < frames && !done; ++i) {
        const QImage f = frameAt(i);
        while (!encoder->addFrame(f, i) && !done)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    }
    while (!done && !encoder->endVideo())
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    QElapsedTimer wait;
    wait.start();
    while (!done && wait.elapsed() < 300000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    *ms = clock.nsecsElapsed() / 1e6;
    if (!ok)
        *why = done ? error : QStringLiteral("the encoder did not finish");
    return ok;
}

} // namespace

void runCamera3DMeasurements(const QString &scratch, const Camera3DSay &say)
{
    const int fps = 24;
#ifdef QT_DEBUG
    const QString build = QStringLiteral("Debug");
#else
    const QString build = QStringLiteral("Release");
#endif
    say(QStringLiteral("(c4m) THE 3D CAMERA'S MEASUREMENTS on this PC, %1 build - reported, never judged").arg(build));
    sanko3d::ModelRenderer renderer;
    QString why;
    if (!renderer.ready(&why)) {
        say(QStringLiteral("(c4m) not measured: the set cannot be drawn here (%1)").arg(why));
        return;
    }
    say(QStringLiteral("(c4m) drawn by %1").arg(renderer.driver()));

    // The scene: the depth panel (1920 x 1080, four cards and the Background) switched to 3D, 3 s, its camera pushing
    // in from 1.2x to 2x while it pans 15 degrees and tilts down 5 - the cards in perspective all the way.
    Panel *panel = depthPanel();
    Scene scene;
    scene.number = 1;
    scene.panels.append(panel);
    const Stage stage = panel->stage();
    const World world = worldFor(panel->cameraCanvas(), stage.frame);
    SceneCamera3D camera;
    camera.on = true;
    camera.world = world;
    {
        CameraState s;
        s.cx = 960;
        s.cy = 540;
        s.zoom = 1.2;
        CameraState3D a = from2D(s, world);
        s.zoom = 2.0;
        CameraState3D b = from2D(s, world);
        b.pan = 15.0;
        b.tilt = -5.0;
        camera.keys << key3At(*panel, 0.0, a, Ease::EaseInOut) << key3At(*panel, 1.0, b, Ease::EaseInOut);
        scene.camera.keys << keyAt(*panel, 0.0, 960, 540, 1.2, 0.0, Ease::EaseInOut)
                          << keyAt(*panel, 1.0, 960, 540, 2.0, 0.0, Ease::EaseInOut);
    }
    // The 3D room: the sample room made for SankoTV, as a 3D layer above the Sky and below the Mountains.
    sanko3d::Model room;
    const QString roomPath = QStringLiteral(SANKO_MODELS3D_DIR) + QStringLiteral("/sanko_room.glb");
    QString roomWhy;
    const bool roomRead = sanko3d::readModel(roomPath, &room, &roomWhy);
    Panel *withRoom = new Panel(*panel);
    {
        Layer layer = makeRasterLayer(QStringLiteral("Room"), stage.canvas);
        layer.type = QStringLiteral("model3d");
        layer.model.orbit = 25.0;
        layer.model.tilt = 12.0;
        layer.model.lens = 35.0;
        withRoom->layers.insert(2, layer);
    }
    QVector<SetLayer> roomSet;
    if (roomRead)
        roomSet << setLayerFromPhase3(withRoom->layers.at(2), 2, room, world, stage.frame);
    else
        say(QStringLiteral("(c4m) the sample room was not read: %1").arg(roomWhy));

    struct Row
    {
        QString name;
        const Panel *panel;
        QVector<SetLayer> set;
        Shot3DOptions options;
        bool flat = false; // the 2D camera, as today (for comparison)
    };
    Shot3DOptions plain, smooth;
    plain.visibility = Visibility::DepthTested;
    smooth.visibility = Visibility::DepthTested;
    smooth.edgeTimes = 2;
    const QVector<Row> rows = {
        {QStringLiteral("2D camera, as today (the same cards, no turn)"), panel, {}, Shot3DOptions(), true},
        {QStringLiteral("3D: cards only"), panel, {}, Shot3DOptions(), false},
        {QStringLiteral("3D: cards and the 3D room, Layer Order"), withRoom, roomSet, Shot3DOptions(), false},
        {QStringLiteral("3D: Depth-Tested, plain edge"), withRoom, roomSet, plain, false},
        {QStringLiteral("3D: Depth-Tested, smooth edge (2x)"), withRoom, roomSet, smooth, false},
    };
    const QSize preview(1280, 720), canvasSize(1920, 1080);
    say(QStringLiteral("(c4m) | scene | playback 1280x720 (72 frames in order) | scrubbing 1920x1080 (24 frames "
                       "jumping) | MP4 export 1920x1080 (72 frames) | memory: private MB before -> after (the set's "
                       "surfaces) |"));
    for (const Row &row : rows) {
        auto frameAt = [&](int f, const QSize &size) {
            if (row.flat)
                return renderShot(*row.panel, toPanelSpace(*row.panel, evaluate(scene, f, fps, row.panel->cameraCanvas())),
                                  stage, size);
            return renderShot3D(*row.panel, stage, evaluate3D(scene, camera, f, fps), world, row.set, &renderer, size,
                                row.options);
        };
        frameAt(0, preview); // the first frame (the model's copy on the graphics card made) is not counted
        const double before = privateMb();
        QElapsedTimer clock;
        clock.start();
        for (int f = 0; f < 72; ++f)
            frameAt(f, preview);
        const double playMs = clock.nsecsElapsed() / 1e6 / 72.0;
        clock.start();
        for (int i = 0; i < 24; ++i)
            frameAt((i * 37) % 72, canvasSize);
        const double scrubMs = clock.nsecsElapsed() / 1e6 / 24.0;
        double movieMs = 0.0;
        QString movieWhy;
        const QString moviePath = scratch + QStringLiteral("/c4m_%1.mp4").arg(&row - rows.constData());
        const bool movie = encodeMovie(moviePath, canvasSize, 72, [&](int f) { return frameAt(f, canvasSize); }, &movieMs,
                                       &movieWhy);
        QFile::remove(moviePath);
        const double after = privateMb();
        say(QStringLiteral("(c4m) | %1 | %2 ms a frame (%3 fps) | %4 ms a frame | %5 | %6 -> %7 (%8 MB) |")
                .arg(row.name)
                .arg(num(playMs, 4))
                .arg(num(1000.0 / playMs, 3))
                .arg(num(scrubMs, 4))
                .arg(movie ? QStringLiteral("%1 s, %2 ms a frame").arg(num(movieMs / 1000.0, 3)).arg(num(movieMs / 72.0, 4))
                           : QStringLiteral("not written: ") + movieWhy)
                .arg(num(before, 4))
                .arg(num(after, 4))
                .arg(num(renderer.setSurfaceBytes() / (1024.0 * 1024.0), 3)));
    }
    renderer.rest();

    // (e) DECISION 7'S OFF-CENTRE STRETCH, on a real model: the gothic statue (Poly Haven, CC0) moved across the frame
    // in the set, against the 3D layer's picture, which only slides (the same size everywhere).
    const QString statuePath = QStringLiteral("C:/SankoTV-Samples3D/made_glb/gothic_statue_2k.glb");
    sanko3d::Model statue;
    QString statueWhy;
    if (!sanko3d::readModel(statuePath, &statue, &statueWhy)) {
        say(QStringLiteral("(c4m) (e) not measured: %1 was not read (%2)").arg(statuePath, statueWhy));
    } else {
        const QSize frame(960, 540);
        for (double lens : {35.0, 18.0}) {
            const World w = worldFor(frame, frame, lens);
            CameraState3D base;
            base.lens = lens;
            sanko3d::View v;
            v.lensMm = float(lens);
            v.orbitDeg = 20.0f;
            const double distance = sanko3d::distanceOf(statue, v, frame) * 2.0; // half the frame's height
            sanko3d::SetView view;
            view.toEye = setToEye(base);
            view.size = QSize(frame.width() * 3, frame.height()); // wide enough for the statue at the frame's edge
            view.centre = QPointF(view.size.width() / 2.0, frame.height() / 2.0);
            view.focal = lensPixels(base, w, QRectF(QPointF(0, 0), QSizeF(frame)));
            QStringList line;
            QSize centred;
            for (double share : {0.0, 1.0 / 3.0, 1.0}) {
                const double x = share * frame.width() / 2.0; // a third of the way out; the frame's edge
                const QVector3D c = statue.centre();
                const ModelPlacement p = placementFromPhase3(20.0, 0.0, 0.0, lens, distance, x, 0.0, 1.0,
                                                             Vec3(c.x(), c.y(), c.z()), w);
                sanko3d::SetModel m;
                m.model = &statue;
                m.place = modelToSet(p);
                m.view = v;
                const sanko3d::SetPictures got = renderer.drawSet({m}, view, {}, 1, false);
                const QSize span = got.pictures.isEmpty() ? QSize() : solidSpan(got.pictures.first());
                if (share == 0.0)
                    centred = span;
                line << QStringLiteral("%1: %2 x %3 px (%4 % wider, %5 % taller)")
                            .arg(share == 0.0 ? QStringLiteral("centred")
                                              : share < 0.5 ? QStringLiteral("a third out")
                                                            : QStringLiteral("at the edge"))
                            .arg(span.width())
                            .arg(span.height())
                            .arg(num(centred.width() > 0 ? (double(span.width()) / centred.width() - 1.0) * 100.0 : 0.0, 3))
                            .arg(num(centred.height() > 0 ? (double(span.height()) / centred.height() - 1.0) * 100.0 : 0.0,
                                     3));
            }
            say(QStringLiteral("(c4m) (e) the statue at %1 mm, its centre moved across at the same distance (the 3D "
                               "layer's picture keeps the centred size): ")
                    .arg(num(lens))
                + line.join(QStringLiteral("; ")));
        }
        renderer.rest();
    }
    delete withRoom; // (the scene deletes `panel`)
}

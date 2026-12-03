#pragma once

// THE ANGLE A 3D MODEL IS SEEN FROM (Camera Phase 3, round 3A; Figma C3-1 section 3). The model stays
// where it is; the eye goes around it: ORBIT left-right, TILT up-down, ROLL around the line of sight, at a
// DISTANCE from the model's centre, through a LENS. In Phase 3 a panel holds one such angle (the user's
// answer 1: keys for it come with Phase 4's 3D camera).
//
// WHICH WAY IS WHICH (pinned by the Camera family's (m3) checks):
//   orbit 0, tilt 0  the eye in front of the model, on its +Z side, looking at its centre, +Y up;
//   orbit +90        the eye has gone round to the model's +X side (the model's right, seen from the front);
//   tilt +90         the eye is above, looking straight down on its +Y side;
//   roll +           the picture turns anticlockwise.
//   lens             the focal length in mm on a frame 36 mm wide: 18 is wide, 135 long.
//   distance         from the eye to the model's centre in the model's own units; 0 = fitted (the whole
//                    model in the picture, with a little air).
//   sun              where the one light comes FROM, in the model's space (it stays with the set when the
//                    eye goes around); the rest of the light is even (`ambient`, 0..1).
//
// THE LOOK (round 3D, 2026-12-01; Figma C3-1 section 4 with the user's answer 3 and their word of that
// day): SHADED - the model's colours and pictures, lit by the sun and the even light; CLAY - all one grey,
// lit the same way, for drawing over with no colours in the way; FLAT - its colours and pictures with no
// light at all; OUTLINE - black lines on white: the model's outer edges and its sharp edges, easy to trace
// over, `lineWidth` pixels of the picture wide. No shadows in any of them.
//
// THE SUN'S DIRECTION AS ONE NUMBER (the user's word: "on a standard slider, 0 to 359 degrees, not a new
// dial"): where the light comes from, going round the model as orbit counts - 0 from its front (+Z), 90 from
// its +X side - always from the height the plain sun has (sunFrom). The plain sun, what every model had
// before round 3D, comes from 318.4 degrees: the front left.

#include "Model3D.h"

#include <QMatrix4x4>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QVector3D>
#include <QtMath>

#include <cmath>

namespace sanko3d {

enum class Look { Shaded = 0, Clay = 1, Flat = 2, Outline = 3 };

struct View
{
    float orbitDeg = 0.0f;
    float tiltDeg = 0.0f;
    float rollDeg = 0.0f;
    float lensMm = 35.0f;
    float distance = 0.0f;
    QVector3D sun{-0.40f, 0.80f, 0.45f};
    float ambient = 0.35f;
    Look look = Look::Shaded;
    float lineWidth = 2.0f; // Outline: how wide a line is, in the pixels of the picture drawn
    // The Outline's lines, `lineWidth` wide, drawn over a Shaded, Clay or Flat picture (round 3E: the 3D
    // bar's Lines switch). Nothing in the Outline look, which is its lines.
    bool lines = false;
};

// The grey a Clay model is, before the light.
constexpr float kClayGrey = 0.78f;
// An Outline's lines: an edge is "sharp" when its two surfaces turn from one another by more than this many
// degrees; a surface standing in front of another shows an edge when the far one lies this much further
// from the eye than the near one's own plane would be there (a share of the distance). 0.1 %: the sample
// room's door frame stands 3 cm in front of its wall seen from some 18 units - 0.16 % - and had no line at
// 1.5 % (round 3D's first outline). The test is exact for a flat surface; the normals it uses are kept as
// 16-bit floats, so that a surface seen at a slant gives no line of its own (ModelRenderer.cpp).
constexpr float kCreaseDegrees = 40.0f;
constexpr float kDepthJump = 0.001f;
constexpr float kLineLeast = 0.5f, kLineMost = 20.0f;

// The plain sun, and the sun coming from `degrees` round the model (0 its front, 90 its +X side) at the
// plain sun's own height; and back: the degrees a sun comes from, 0 up to 360.
inline QVector3D plainSun()
{
    return QVector3D(-0.40f, 0.80f, 0.45f);
}
inline QVector3D sunFrom(float degrees)
{
    const QVector3D plain = plainSun();
    const float level = std::sqrt(plain.x() * plain.x() + plain.z() * plain.z());
    const float a = qDegreesToRadians(degrees);
    return QVector3D(level * std::sin(a), plain.y(), level * std::cos(a));
}
inline float sunDegreesOf(const QVector3D &sun)
{
    const float a = qRadiansToDegrees(std::atan2(sun.x(), sun.z()));
    return a < 0.0f ? a + 360.0f : a;
}

constexpr float kFrameWidthMm = 36.0f;
constexpr float kFitAir = 1.06f; // a fitted model fills the picture but for this much air

// Half the angle of view across the picture and up it, in radians, for a picture of this shape.
inline void halfAngles(const View &view, const QSize &picture, float *across, float *up)
{
    const float lens = qBound(4.0f, view.lensMm, 2000.0f);
    const float tanAcross = (kFrameWidthMm * 0.5f) / lens;
    const float aspect = picture.height() > 0 ? float(picture.width()) / float(picture.height()) : 1.0f;
    *across = std::atan(tanAcross);
    *up = std::atan(tanAcross / qMax(aspect, 1e-6f));
}

// The distance at which the ball around the model just fits the picture.
inline float fittedDistance(const Model &model, const View &view, const QSize &picture)
{
    float across = 0.0f, up = 0.0f;
    halfAngles(view, picture, &across, &up);
    const float radius = qMax(model.radius(), 1e-6f);
    return radius / std::sin(qMin(across, up)) * kFitAir;
}

inline float distanceOf(const Model &model, const View &view, const QSize &picture)
{
    return view.distance > 0.0f ? view.distance : fittedDistance(model, view, picture);
}

// The model's space to the eye's: the centre goes to (0, 0, -distance), turned by the angle.
inline QMatrix4x4 eyeMatrix(const Model &model, const View &view, const QSize &picture)
{
    QMatrix4x4 m;
    m.translate(0.0f, 0.0f, -distanceOf(model, view, picture));
    m.rotate(view.rollDeg, 0.0f, 0.0f, 1.0f);
    m.rotate(view.tiltDeg, 1.0f, 0.0f, 0.0f);
    m.rotate(-view.orbitDeg, 0.0f, 1.0f, 0.0f);
    m.translate(-model.centre());
    return m;
}

// The eye's space to the picture's. The near and far planes hug the ball around the model, so the depth
// has all its steps where the model is.
inline QMatrix4x4 lensMatrix(const Model &model, const View &view, const QSize &picture)
{
    float across = 0.0f, up = 0.0f;
    halfAngles(view, picture, &across, &up);
    const float distance = distanceOf(model, view, picture);
    const float radius = qMax(model.radius(), 1e-6f);
    const float nearPlane = qMax(distance - radius * 1.05f, qMax(distance, radius) * 0.002f);
    const float farPlane = qMax(distance + radius * 1.05f, nearPlane * 1.5f);
    const float aspect = picture.height() > 0 ? float(picture.width()) / float(picture.height()) : 1.0f;
    QMatrix4x4 m;
    m.perspective(float(qRadiansToDegrees(up * 2.0f)), aspect, nearPlane, farPlane);
    return m;
}

// A PART OF THE PICTURE, OR MORE THAN THE PICTURE (round 3B): the view is always worked out for the whole
// picture - in SankoTV the panel's FRAME, so a model is fitted to the frame whatever the stage's margin -
// and `part` is the rectangle of it that is drawn, in the picture's pixels from its top left. It may
// reach past the picture on any side: a stage with a margin is the frame and more around it. This turns
// the whole picture's space into the part's (applied after lensMatrix).
// (Round 3C: the rectangle need not lie on whole pixels - a model moved or made larger in its picture is
// the same picture seen through another rectangle, see placedPart.)
inline QMatrix4x4 partMatrix(const QSize &picture, const QRectF &part)
{
    QMatrix4x4 m;
    if (picture.isEmpty() || part.width() <= 0.0 || part.height() <= 0.0)
        return m;
    const float sx = float(picture.width() / part.width());
    const float sy = float(picture.height() / part.height());
    m.translate(sx - 2.0f * float(part.x() / part.width()) - 1.0f,
                1.0f - sy + 2.0f * float(part.y() / part.height()), 0.0f);
    m.scale(sx, sy, 1.0f);
    return m;
}

inline QMatrix4x4 partMatrix(const QSize &picture, const QRect &part)
{
    return partMatrix(picture, QRectF(part));
}

// A MODEL MOVED AND MADE LARGER OR SMALLER IN ITS PICTURE (round 3C; Figma C3-2 section 4, the user's
// answer 4: "the corners make the picture bigger or smaller, drawn again sharp; Distance moves the eye and
// changes the perspective"). The view does not change - the same eye, the same lens, the same perspective.
// The picture is enlarged `scale` times about its own centre and then moved by `offset` (the picture's
// pixels, y down). Drawing that is drawing the plain picture through another rectangle: this is the
// rectangle of the PLAIN picture that lands on `part` of the placed one.
inline QRectF placedPart(const QSize &picture, const QRectF &part, const QPointF &offset, double scale)
{
    const double s = scale > 0.0 ? scale : 1.0;
    const QPointF c(picture.width() * 0.5, picture.height() * 0.5);
    return QRectF(c + (part.topLeft() - c - offset) / s, part.size() / s);
}

// Where a point of the plain picture is in the placed one, and back.
inline QPointF placedPoint(const QSize &picture, const QPointF &plain, const QPointF &offset, double scale)
{
    const QPointF c(picture.width() * 0.5, picture.height() * 0.5);
    return c + (plain - c) * (scale > 0.0 ? scale : 1.0) + offset;
}

// Where a point of the model lands in a picture of this size, in pixels from its top left (y down);
// `*behind` when it is behind the eye.
inline QPointF pictureOf(const Model &model, const View &view, const QSize &picture, const QVector3D &point,
                         bool *behind = nullptr)
{
    const QVector4D clip = lensMatrix(model, view, picture) * eyeMatrix(model, view, picture) * QVector4D(point, 1.0f);
    if (behind)
        *behind = clip.w() <= 0.0f;
    if (qFuzzyIsNull(clip.w()))
        return QPointF();
    return QPointF((clip.x() / clip.w() * 0.5 + 0.5) * picture.width(),
                   (1.0 - (clip.y() / clip.w() * 0.5 + 0.5)) * picture.height());
}

// WHERE THE MODEL'S OWN LINES MEET (round PG, 2026-12-02; Figma PG-1 798:757 with the user's nine answers):
// the vanishing points of its three directions - X (left-right), Z (front-back) and Y (up-down) - and the
// horizon, the line the floor's directions meet on, in a picture of this size (pixels from its top left, y
// down). Only the angle and the lens decide them: the eye's distance and the model's centre do not, so no
// model is needed. A direction lying across the picture (parallel to it) has no vanishing point: its lines
// stay parallel, running `dir` across the picture; looking straight down or up there is no horizon. Worked
// out with the same turn as eyeMatrix and the same lens as lensMatrix, so they are where the drawn edges
// meet (pinned by the Camera family's (m3v) checks against the drawn picture).
struct Vanishing
{
    bool has[3] = {false, false, false}; // X, Z, Y
    QPointF at[3];
    QPointF dir[3];                      // each direction's way across the picture, a unit vector
    bool hasHorizon = false;
    QPointF horizonAt;                   // the horizon's point nearest the picture's centre
    QPointF horizonDir;                  // along it, a unit vector: the model's +X side's way at roll 0
    double lensPx = 0.0;                 // the lens's length in the picture's pixels
};

inline Vanishing vanishingOf(const View &view, const QSize &picture)
{
    Vanishing out;
    if (picture.isEmpty())
        return out;
    float across = 0.0f, up = 0.0f;
    halfAngles(view, picture, &across, &up);
    const double f = picture.width() * 0.5 / std::tan(double(across));
    out.lensPx = f;
    const QPointF c(picture.width() * 0.5, picture.height() * 0.5);
    QMatrix4x4 turn; // eyeMatrix's turn: the roll, the tilt, then the orbit
    turn.rotate(view.rollDeg, 0.0f, 0.0f, 1.0f);
    turn.rotate(view.tiltDeg, 1.0f, 0.0f, 0.0f);
    turn.rotate(-view.orbitDeg, 0.0f, 1.0f, 0.0f);
    const QVector3D dirs[3] = {QVector3D(1.0f, 0.0f, 0.0f), QVector3D(0.0f, 0.0f, 1.0f), QVector3D(0.0f, 1.0f, 0.0f)};
    for (int i = 0; i < 3; ++i) {
        const QVector3D v = turn.mapVector(dirs[i]);
        const double side = std::hypot(double(v.x()), double(v.y()));
        out.dir[i] = side > 1e-12 ? QPointF(v.x() / side, -v.y() / side) : QPointF(1.0, 0.0);
        // Seen end on, a direction's lines meet where the lens puts it; across the picture they never do.
        // (A line runs both ways, so +d and -d meet at the same point.)
        if (std::abs(double(v.z())) > 1e-9) {
            const double k = f / -double(v.z());
            out.has[i] = true;
            out.at[i] = c + QPointF(double(v.x()) * k, -double(v.y()) * k);
        }
    }
    // The horizon: the picture's points whose ray from the eye runs level, (X, -Y, -f) . n = 0 for the floor's
    // normal n in the eye's space, with X, Y from the picture's centre (Y down).
    const QVector3D n = turn.mapVector(QVector3D(0.0f, 1.0f, 0.0f));
    const double nn = double(n.x()) * n.x() + double(n.y()) * n.y();
    if (nn > 1e-12) {
        const double s = double(n.z()) * f / nn;
        out.hasHorizon = true;
        out.horizonAt = c + QPointF(s * n.x(), -s * n.y());
        const double len = std::sqrt(nn);
        out.horizonDir = QPointF(n.y() / len, n.x() / len);
    }
    return out;
}

// How bright a surface facing `normal` is under the view's light, 0..1: the even light, plus the sun's
// share by how squarely it is faced. The drawing side's shader does the same sum (ModelRenderer.cpp).
inline float lightOn(const View &view, const QVector3D &normal)
{
    const float facing = qMax(0.0f, QVector3D::dotProduct(normal.normalized(), view.sun.normalized()));
    const float ambient = qBound(0.0f, view.ambient, 1.0f);
    return ambient + (1.0f - ambient) * facing;
}

} // namespace sanko3d

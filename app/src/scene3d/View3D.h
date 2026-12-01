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

#include "Model3D.h"

#include <QMatrix4x4>
#include <QPointF>
#include <QRect>
#include <QSize>
#include <QVector3D>
#include <QtMath>

#include <cmath>

namespace sanko3d {

struct View
{
    float orbitDeg = 0.0f;
    float tiltDeg = 0.0f;
    float rollDeg = 0.0f;
    float lensMm = 35.0f;
    float distance = 0.0f;
    QVector3D sun{-0.40f, 0.80f, 0.45f};
    float ambient = 0.35f;
};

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
inline QMatrix4x4 partMatrix(const QSize &picture, const QRect &part)
{
    QMatrix4x4 m;
    if (picture.isEmpty() || part.isEmpty())
        return m;
    const float sx = float(picture.width()) / float(part.width());
    const float sy = float(picture.height()) / float(part.height());
    m.translate(sx - 2.0f * float(part.x()) / float(part.width()) - 1.0f,
                1.0f - sy + 2.0f * float(part.y()) / float(part.height()), 0.0f);
    m.scale(sx, sy, 1.0f);
    return m;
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

// How bright a surface facing `normal` is under the view's light, 0..1: the even light, plus the sun's
// share by how squarely it is faced. The drawing side's shader does the same sum (ModelRenderer.cpp).
inline float lightOn(const View &view, const QVector3D &normal)
{
    const float facing = qMax(0.0f, QVector3D::dotProduct(normal.normalized(), view.sun.normalized()));
    const float ambient = qBound(0.0f, view.ambient, 1.0f);
    return ambient + (1.0f - ambient) * facing;
}

} // namespace sanko3d

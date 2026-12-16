#include "camera/Shot3D.h"

#include "ModelRenderer.h"
#include "StoryboardModel.h"

#include <QElapsedTimer>
#include <QHash>
#include <QMatrix4x4>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace shotcam {

namespace {

// A turn as a 4 x 4 matrix (floats, for the graphics card).
QMatrix4x4 matrixOf(const Turn &t)
{
    const Vec3 cx = t.map(Vec3(1.0, 0.0, 0.0)), cy = t.map(Vec3(0.0, 1.0, 0.0)), cz = t.map(Vec3(0.0, 0.0, 1.0));
    return QMatrix4x4(float(cx.x), float(cy.x), float(cz.x), 0.0f, //
                      float(cx.y), float(cy.y), float(cz.y), 0.0f, //
                      float(cx.z), float(cy.z), float(cz.z), 0.0f, //
                      0.0f, 0.0f, 0.0f, 1.0f);
}

bool isCard(const Layer &layer)
{
    return !layer.is3D() && layer.type != QLatin1String("background") && layer.type != QLatin1String("group");
}

// THE 3D CAMERA'S PART IN THE PAINT (ShotCamera.h, LayerPlacer).
class Placer : public LayerPlacer
{
public:
    bool general = false;
    const CameraState3D *state = nullptr;
    const World *world = nullptr;
    QPointF stageCentre;
    QRectF target;
    bool cover = false;
    QHash<int, QImage> modelPictures; // by layer index
    QHash<int, QImage> hidden;        // by layer index: Grayscale8, 255 where a model hides the card
    QSize out;

    bool placesCards() const override { return general; }
    bool place(double a, QTransform *t) const override
    {
        if (cardPassed(a, *state, *world))
            return false;
        return cardToTarget(a, *state, *world, stageCentre, target, cover, t);
    }
    bool drawModel(QPainter &painter, int index, double opacity, const QTransform &base) const override
    {
        const auto it = modelPictures.constFind(index);
        if (it == modelPictures.constEnd())
            return false;
        painter.save();
        painter.setTransform(base);
        painter.setOpacity(opacity);
        painter.drawImage(QPointF(0, 0), it.value());
        painter.restore();
        return true;
    }
    bool drawCard(QPainter &painter, int index, const QImage &image, const QRect &source,
                  const QTransform &imageToTarget, const QPainterPath &clip, double opacity,
                  const QTransform &base) const override
    {
        const auto it = hidden.constFind(index);
        if (it == hidden.constEnd())
            return false;
        // The card alone, as the paint draws it, then its hidden part taken away, then laid down at its opacity.
        QImage alone(out, QImage::Format_ARGB32_Premultiplied);
        alone.fill(Qt::transparent);
        {
            QPainter p(&alone);
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            if (!clip.isEmpty())
                p.setClipPath(clip);
            p.setTransform(imageToTarget);
            p.drawImage(QPointF(source.topLeft()), image, source);
            p.resetTransform();
            p.setClipping(false);
            const QImage &mask = it.value();
            const QImage alpha(mask.constBits(), mask.width(), mask.height(), mask.bytesPerLine(),
                               QImage::Format_Alpha8);
            p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
            p.drawImage(QPointF(0, 0), alpha);
        }
        painter.save();
        painter.setTransform(base);
        painter.setOpacity(opacity);
        painter.drawImage(QPointF(0, 0), alone);
        painter.restore();
        return true;
    }
};

} // namespace

QMatrix4x4 setToEye(const CameraState3D &state)
{
    QMatrix4x4 m = matrixOf(cameraTurn(state).conjugated());
    m.translate(-float(state.place.x), -float(state.place.y), -float(state.place.z));
    return m;
}

QMatrix4x4 modelToSet(const ModelPlacement &p)
{
    QMatrix4x4 m;
    m.translate(float(p.centre.x), float(p.centre.y), float(p.centre.z));
    m *= matrixOf(p.turn);
    m.scale(float(p.scale));
    m.translate(-float(p.modelCentre.x), -float(p.modelCentre.y), -float(p.modelCentre.z));
    return m;
}

SetLayer setLayerFromPhase3(const Layer &layer, int index, const sanko3d::Model &model, const World &world,
                            const QSize &frame)
{
    SetLayer s;
    s.index = index;
    s.model = &model;
    const Layer::Model3D &m = layer.model;
    sanko3d::View view;
    view.orbitDeg = float(m.orbit);
    view.tiltDeg = float(m.tilt);
    view.rollDeg = float(m.roll);
    view.lensMm = float(m.lens);
    view.distance = float(m.distance);
    // Its look and light as Layer3D.cpp's viewOf gives them.
    view.look = sanko3d::Look(qBound(0, m.look, 3));
    if (m.sun >= 0.0)
        view.sun = sanko3d::sunFrom(float(m.sun));
    view.lineWidth = float(qBound(0.5, m.line, 20.0));
    view.lines = m.lines && view.look != sanko3d::Look::Outline;
    s.look = view;
    const double distance = sanko3d::distanceOf(model, view, frame);
    const QVector3D c = model.centre();
    s.placement = placementFromPhase3(m.orbit, m.tilt, m.roll, m.lens, distance, m.x, m.y, m.scale,
                                      Vec3(c.x(), c.y(), c.z()), world);
    return s;
}

QImage renderShot3D(const Panel &panel, const Stage &stage, const CameraState3D &state, const World &world,
                    const QVector<SetLayer> &set, sanko3d::ModelRenderer *renderer, const QSize &out,
                    const Shot3DOptions &options, Shot3DStats *stats, QString *error)
{
    QImage frame(out, QImage::Format_RGBX8888);
    frame.fill(Qt::black);
    if (out.isEmpty() || stage.canvas.isEmpty())
        return frame;
    QElapsedTimer clock;
    Shot3DStats st;
    const QRectF target(QPointF(0, 0), QSizeF(out));

    CameraState flat;
    double lensTimes = 1.0;
    const bool straight = !options.forcePerspective && to2D(state, world, &flat, &lensTimes);
    st.straight = straight;

    Placer placer;
    placer.general = !straight;
    placer.state = &state;
    placer.world = &world;
    placer.stageCentre = stage.frameCentre();
    placer.target = target;
    placer.cover = options.cover;
    placer.out = out;

    // THE SET: its models and, Depth-Tested, the cards that hide behind them.
    clock.start();
    if (renderer && !set.isEmpty()) {
        QVector<sanko3d::SetModel> models;
        QVector<int> modelIndex;
        for (const SetLayer &s : set) {
            if (!s.model || s.index < 0 || s.index >= panel.layers.size()
                || !panel.layerDrawn(panel.layers.at(s.index)))
                continue;
            sanko3d::SetModel m;
            m.model = s.model;
            m.place = modelToSet(s.placement);
            m.view = s.look;
            models.append(m);
            modelIndex.append(s.index);
        }
        QVector<sanko3d::SetCard> cards;
        QVector<int> cardIndex;
        if (options.visibility == Visibility::DepthTested || !options.layerHides.isEmpty()) {
            const QRectF rect(QPointF(0, 0), QSizeF(stage.canvas));
            const QPointF c = rect.center();
            for (int i = 0; i < panel.layers.size(); ++i) {
                const Layer &layer = panel.layers.at(i);
                if (!isCard(layer) || !panel.layerDrawn(layer))
                    continue;
                const int own = i < options.layerHides.size() ? options.layerHides.at(i) : -1;
                const bool hides = own >= 0 ? own == 1 : options.visibility == Visibility::DepthTested;
                if (!hides)
                    continue;
                const double a = panel.effectiveParallax(layer);
                if (cardPassed(a, state, world))
                    continue;
                // Its plane, five times the stage each way (only the plane counts: a moving card stays on it); the
                // horizon very far away.
                const double depth = a > 0.0 ? a : 1e-6;
                sanko3d::SetCard card;
                const QPointF corners[4] = {c + (rect.topLeft() - c) * 5.0, c + (rect.topRight() - c) * 5.0,
                                            c + (rect.bottomRight() - c) * 5.0, c + (rect.bottomLeft() - c) * 5.0};
                for (int k = 0; k < 4; ++k) {
                    const Vec3 p = cardPoint(depth, corners[k] + (placer.stageCentre - c), world, placer.stageCentre);
                    card.corners[k] = QVector3D(float(p.x), float(p.y), float(p.z));
                }
                cards.append(card);
                cardIndex.append(i);
            }
        }
        if (!models.isEmpty()) {
            sanko3d::SetView view;
            view.toEye = setToEye(state);
            view.focal = lensPixels(state, world, target, options.cover);
            view.centre = target.center();
            view.size = out;
            QString why;
            const sanko3d::SetPictures pictures =
                renderer->drawSet(models, view, cards, options.edgeTimes, false, &why);
            if (pictures.pictures.size() == models.size()) {
                for (int k = 0; k < models.size(); ++k)
                    placer.modelPictures.insert(modelIndex.at(k), pictures.pictures.at(k));
                for (int k = 0; k < cards.size() && k < pictures.hidden.size(); ++k)
                    placer.hidden.insert(cardIndex.at(k), pictures.hidden.at(k));
                st.models = models.size();
                st.hidingCards = cards.size();
            } else if (error) {
                *error = why; // the models show their last pictures, as cards (answer 10)
            }
        }
    }
    st.setMs = clock.nsecsElapsed() / 1e6;

    clock.start();
    {
        QPainter p(&frame);
        // THE BACKDROP (F3): the white behind everything, wherever the camera looks.
        p.fillRect(frame.rect(), Qt::white);
        if (straight) {
            // The 2D camera's way, exactly (to2D: in the keys' space, then the panel's).
            const CameraState s = toPanelSpace(panel, flat);
            QTransform canvasToTarget = shotTransform(s, stage, target, options.cover);
            if (lensTimes != 1.0) {
                const QPointF c = target.center();
                canvasToTarget = canvasToTarget * QTransform::fromTranslate(-c.x(), -c.y())
                    * QTransform::fromScale(lensTimes, lensTimes) * QTransform::fromTranslate(c.x(), c.y());
            }
            paintLayersPlaced(p, panel, s, stage, canvasToTarget, target, options.at, placer, true);
        } else {
            paintLayersPlaced(p, panel, neutral(stage), stage, QTransform(), target, options.at, placer, true);
        }
        if (!options.cover) // a covering frame has nothing outside it in the target (the 2D drawShot's way)
            fillOutsideFrame(p, stage, frame.rect());
    }
    st.cardsMs = clock.nsecsElapsed() / 1e6;
    if (straight) {
        CameraState s = toPanelSpace(panel, flat);
        for (const Layer &layer : panel.layers)
            if (panel.layerDrawn(layer) && isCard(layer) && !layerShown(panel.effectiveParallax(layer), s))
                st.passed.append(layer.name);
    } else {
        st.passed = passedCards(panel, state, world);
    }
    if (stats)
        *stats = st;
    return frame;
}

} // namespace shotcam

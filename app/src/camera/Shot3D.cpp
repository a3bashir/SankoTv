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
#include <limits>
#include <optional>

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
    bool everyCard = false; // Explore view (round 4D): the cards its eye is behind too - F4's rule is the shot's
    const CameraState3D *state = nullptr;
    const World *world = nullptr;
    QPointF stageCentre;
    QRectF target;
    bool cover = false;
    QHash<int, QImage> modelPictures; // by layer index
    QHash<int, QImage> hidden;        // by layer index: Grayscale8, 255 where a model hides the card
    QSize out;
    bool keeps = false; // the art kept past the stage, in this whole scene (round 4D2)

    bool placesCards() const override { return general; }
    bool keepsArt() const override { return keeps; }
    bool place(double a, QTransform *t) const override
    {
        if (!everyCard && cardPassed(a, *state, *world))
            return false;
        return cardToTarget(a, *state, *world, stageCentre, target, cover, t);
    }
    const Panel *panel = nullptr; // whose cards (round 4E: their ways)
    double at = 0.0;              // the place in the panel (round 4F: a card On a Surface rides its model as it stands there)
    bool placeLayer(const Layer &layer, double a, QTransform *t) const override
    {
        CardPlane plane; // a card that lies flat, faces the camera or sits on a surface (round 4E)
        if (!panel || !cardPlaneOf(*panel, layer, a, *state, *world, &plane, at))
            return place(a, t);
        if (!everyCard && planePassed(plane, *state))
            return false;
        return planeToTarget(plane, *state, *world, target, cover, t);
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
    // (Round 4F: with its size and farness in the set - modelPlacement; until then placementFromPhase3 alone.)
    s.placement = modelPlacement(layer, distance, Vec3(c.x(), c.y(), c.z()), world);
    return s;
}

Panel exploreOrder(const Panel &panel, const CameraState3D &eye, const World &world, double at)
{
    Panel seen = panel;
    QVector<Layer> models, rest;
    QVector<QPair<double, Layer>> cards;
    for (const Layer &layer : panel.layers) {
        if (layer.is3D()) {
            models.append(layer);
        } else if (isCard(layer)) {
            const double a = panel.depthInSet(layer, at);
            const double away = a > 0.0 ? std::abs(eye.place.z + world.plane / a) : std::numeric_limits<double>::infinity();
            cards.append(qMakePair(away, layer));
        } else if (layer.type != QLatin1String("background")) {
            rest.append(layer); // the folders: their layers ask them for their Depth, their eye and their opacity
        }
    }
    std::stable_sort(cards.begin(), cards.end(),
                     [](const QPair<double, Layer> &x, const QPair<double, Layer> &y) { return x.first > y.first; });
    seen.layers = rest + models;
    for (const QPair<double, Layer> &card : std::as_const(cards))
        seen.layers.append(card.second);
    seen.activeLayerIndex = -1;
    return seen;
}

namespace {
// THE SET AS THE GRAPHICS CARD GETS IT: its models, and - Depth-Tested, or a drawing that says so - the cards that hide
// behind them, each with its layer's index. (Round 4E1b: taken out of renderShot3D as it was, so that the Drawing
// view's hidden parts - hiddenParts - are worked out by the film's own code.)
void setForGraphicsCard(const Panel &panel, const Stage &stage, const CameraState3D &state, const World &world,
                        const QVector<SetLayer> &set, const Shot3DOptions &options, bool explore,
                        QVector<sanko3d::SetModel> *models, QVector<int> *modelIndex, QVector<sanko3d::SetCard> *cards,
                        QVector<int> *cardIndex)
{
    for (const SetLayer &s : set) {
        if (!s.model || s.index < 0 || s.index >= panel.layers.size() || !panel.layerDrawn(panel.layers.at(s.index)))
            continue;
        sanko3d::SetModel m;
        m.model = s.model;
        m.place = modelToSet(s.placement);
        m.view = s.look;
        models->append(m);
        modelIndex->append(s.index);
    }
    if (options.visibility != Visibility::DepthTested && options.layerHides.isEmpty())
        return;
    const QPointF stageCentre = stage.frameCentre();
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
        CardPlane plane; // a card that does not stand (round 4E): its own plane (On a Surface: on its model at `at`, 4F)
        const bool turned = cardPlaneOf(panel, layer, a, state, world, &plane, options.at);
        if (!explore && (turned ? planePassed(plane, state) : cardPassed(a, state, world)))
            continue;
        // Its plane, five times the stage each way (only the plane counts: a moving card stays on it); the
        // horizon very far away.
        const double depth = a > 0.0 ? a : 1e-6;
        sanko3d::SetCard card;
        const QPointF corners[4] = {c + (rect.topLeft() - c) * 5.0, c + (rect.topRight() - c) * 5.0,
                                    c + (rect.bottomRight() - c) * 5.0, c + (rect.bottomLeft() - c) * 5.0};
        for (int k = 0; k < 4; ++k) {
            const QPointF corner = corners[k] + (stageCentre - c);
            const Vec3 p = turned ? plane.point(corner) : cardPoint(depth, corner, world, stageCentre);
            card.corners[k] = QVector3D(float(p.x), float(p.y), float(p.z));
        }
        cards->append(card);
        cardIndex->append(i);
    }
}
} // namespace

QHash<int, QImage> hiddenParts(const Panel &panel, const Stage &stage, const CameraState3D &state, const World &world,
                               const QVector<SetLayer> &set, sanko3d::ModelRenderer *renderer, const QSize &out,
                               const QRectF &frame, const Shot3DOptions &options, QString *error)
{
    QHash<int, QImage> hidden;
    if (!renderer || set.isEmpty() || out.isEmpty() || frame.isEmpty() || stage.canvas.isEmpty())
        return hidden;
    QVector<sanko3d::SetModel> models;
    QVector<int> modelIndex;
    QVector<sanko3d::SetCard> cards;
    QVector<int> cardIndex;
    setForGraphicsCard(panel, stage, state, world, set, options, false, &models, &modelIndex, &cards, &cardIndex);
    if (models.isEmpty() || cards.isEmpty())
        return hidden;
    // The film's lens for a frame at `frame` in the picture: the frame where `frame` says, the picture round it what
    // the same camera sees past it.
    sanko3d::SetView view;
    view.toEye = setToEye(state);
    view.focal = lensPixels(state, world, frame, false);
    view.centre = frame.center();
    view.size = out;
    QString why;
    const sanko3d::SetPictures pictures = renderer->drawSet(models, view, cards, options.edgeTimes, false, &why);
    if (pictures.hidden.size() != cards.size()) {
        if (error)
            *error = why;
        return hidden;
    }
    for (int k = 0; k < cards.size(); ++k)
        hidden.insert(cardIndex.at(k), pictures.hidden.at(k));
    return hidden;
}

QImage renderShot3D(const Panel &asked, const Stage &stage, const CameraState3D &state, const World &world,
                    const QVector<SetLayer> &set, sanko3d::ModelRenderer *renderer, const QSize &out,
                    const Shot3DOptions &options, Shot3DStats *stats, QString *error)
{
    // Cards that walk in the set (round 4D2) stand where they are at this moment: a copy of the panel, its pixels
    // shared, from which everything below reads their place and their Depth.
    std::optional<Panel> still;
    if (asked.cardsWalk())
        still.emplace(asked.standingInSet(options.at));
    const Panel &panel = still ? *still : asked;
    QImage frame(out, QImage::Format_RGBX8888);
    frame.fill(Qt::black);
    if (out.isEmpty() || stage.canvas.isEmpty())
        return frame;
    QElapsedTimer clock;
    Shot3DStats st;
    const QRectF target(QPointF(0, 0), QSizeF(out));

    const bool explore = options.picture == SetPicture::Explore, modelsAlone = options.picture == SetPicture::ModelsAlone;
    CameraState flat;
    double lensTimes = 1.0;
    // (A card that does not stand - round 4E - is never the 2D camera's to draw.)
    const bool straight = !options.forcePerspective && !explore && !modelsAlone && !anyCardTurns(panel)
        && to2D(state, world, &flat, &lensTimes);
    st.straight = straight;

    Placer placer;
    placer.panel = &panel;
    placer.at = options.at;
    placer.general = !straight;
    placer.everyCard = explore;
    placer.state = &state;
    placer.world = &world;
    placer.stageCentre = stage.frameCentre();
    placer.target = target;
    placer.cover = options.cover;
    placer.out = out;
    placer.keeps = options.keepsArt;

    // THE SET: its models and, Depth-Tested, the cards that hide behind them.
    clock.start();
    if (renderer && !set.isEmpty()) {
        // (Round 4E1b: worked out in setForGraphicsCard, which hiddenParts shares.)
        QVector<sanko3d::SetModel> models;
        QVector<int> modelIndex;
        QVector<sanko3d::SetCard> cards;
        QVector<int> cardIndex;
        setForGraphicsCard(panel, stage, state, world, set, options, explore, &models, &modelIndex, &cards, &cardIndex);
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
    if (modelsAlone) { // Top View's floor plan (round 4D): the models, in the layers' order, on nothing
        frame = QImage(out, QImage::Format_ARGB32_Premultiplied);
        frame.fill(Qt::transparent);
        QPainter p(&frame);
        for (int i = 0; i < panel.layers.size(); ++i)
            if (placer.modelPictures.contains(i))
                placer.drawModel(p, i, panel.layerOpacityAt(panel.layers.at(i), options.at), QTransform());
    } else {
        QPainter p(&frame);
        // THE BACKDROP (F3): the white behind everything, wherever the camera looks. (Explore view's: its dark ground.)
        p.fillRect(frame.rect(), explore ? QColor::fromRgb(kExploreGround) : QColor(Qt::white));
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
            if (panel.layerDrawn(layer) && isCard(layer) && !layerShown(panel.depthInSet(layer, options.at), s))
                st.passed.append(layer.name);
    } else {
        st.passed = passedCards(panel, state, world, options.at);
    }
    if (stats)
        *stats = st;
    return frame;
}

} // namespace shotcam

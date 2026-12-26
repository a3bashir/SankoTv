#include "Layer3D.h"

#include "ModelRenderer.h"
#include "camera/Camera3D.h"
#include "camera/Shot3D.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>

#include <algorithm>
#include <cmath>
#include <limits>

namespace layer3d {

QString importedNote(const QString &layerName, const ModelFacts &facts)
{
    const QString base = QStringLiteral("%1 imported as a 3D layer").arg(layerName);
    if (facts.picturesMadeSmaller <= 0)
        return base;
    const int cap = sanko3d::kImportedPictureSide;
    if (facts.picturesMadeSmaller == 1)
        return base + QStringLiteral(": 1 picture of %1 px is kept at 2K (%2 px)").arg(facts.largestPictureSide).arg(cap);
    return base + QStringLiteral(": %1 pictures of up to %2 px are kept at 2K (%3 px)")
                      .arg(facts.picturesMadeSmaller)
                      .arg(facts.largestPictureSide)
                      .arg(cap);
}

struct Host::Private
{
    struct Kept
    {
        sanko3d::Model model;
        QDateTime modified;
        qint64 size = -1;
        // WHERE ITS FACES ARE, FOR A RAY (round 4C2): every kFacesEach faces of a part in a row, with the box round them -
        // a ray that misses the box misses them all, so rayMeets need not ask each (the timeline asks whether a model
        // hides a drawing's cut edge, over every frame of a move). Made at the first ray.
        struct Faces
        {
            quint32 first = 0, count = 0; // of the model's indices
            bool bothSides = true;
            QVector3D least, most;
        };
        QVector<Faces> faces;
    };
    static constexpr quint32 kFacesEach = 64;
    QHash<QString, Kept> models;      // by key(): the models read and still held
    QHash<QString, ModelFacts> facts; // by key(): what is known of each, kept past rest()
    std::unique_ptr<sanko3d::ModelRenderer> renderer;
    int modelsRead = 0, picturesDrawn = 0, renderersMade = 0;
    bool noOpenGl = false;
    // A drag's live pictures (round 3C, drawLive): `liveFirst` until one has been drawn - the first may
    // carry the model's copy to the graphics card, so it is never judged; `liveSlowNow` once a full one
    // was too slow, for the rest of the drag; `liveHalfLast` the last one drawn was a half-size one.
    bool liveFirst = true, liveSlowNow = false, liveHalfLast = false;
    int liveSlow = -1; // the checks': 1 always slow, 0 never, -1 as timed
    int halfPictures = 0;
    int sharpPictures = 0; // round 3D: sharp pictures drawn (refreshSharp)
    int shots3D = 0;       // round 4B: frames drawn through a 3D scene's camera (shot3D)
    ShotTimes shotTimes;   // round 4G, P4: where shot3D's time goes (reported only)
    int hiddenDrawn = 0;   // round 4E1b: the Drawing view's hidden parts worked out (hiddenParts)
    int driverChecked = 0; // round 4B: 0 not asked yet, 1 OpenGL 3.3 draws, -1 it does not (canDraw3D)
    int driverProbes = 0;  // renderers made only to ask the driver (canDraw3D), let go again

    // One name for a file however it is spelt (Windows compares names without case).
    static QString key(const QString &file)
    {
        return QDir::cleanPath(QFileInfo(file).absoluteFilePath()).toLower();
    }

    // The model at `file`: the one held when the file is as it was read, else read now.
    const sanko3d::Model *modelFor(const QString &file, QString *error)
    {
        const QFileInfo info(file);
        const QString k = key(file);
        if (file.isEmpty() || !info.isFile()) {
            if (error)
                *error = file.isEmpty()
                    ? QStringLiteral("The 3D layer names no model file")
                    : QStringLiteral("The model's file was not found at %1").arg(QDir::toNativeSeparators(info.absoluteFilePath()));
            return nullptr;
        }
        const auto held = models.constFind(k);
        if (held != models.constEnd() && held->size == info.size() && held->modified == info.lastModified())
            return &held->model;
        Kept kept;
        QString why;
        sanko3d::ReadOptions options;
        options.largestPictureSide = sanko3d::kImportedPictureSide;
        ++modelsRead;
        if (!sanko3d::readModel(info.absoluteFilePath(), &kept.model, &why, nullptr, options)) {
            ModelFacts failed;
            failed.error = why;
            failed.name = info.completeBaseName();
            facts.insert(k, failed);
            models.remove(k);
            if (error)
                *error = why;
            return nullptr;
        }
        kept.modified = info.lastModified();
        kept.size = info.size();
        ModelFacts f;
        f.ok = true;
        f.name = kept.model.name;
        f.format = kept.model.format;
        f.files = kept.model.files;
        f.triangles = kept.model.triangleCount();
        f.picturesMadeSmaller = kept.model.picturesMadeSmaller;
        f.largestPictureSide = kept.model.largestPictureSide;
        f.notes = kept.model.notes;
        f.radius = kept.model.radius();
        f.lowest = kept.model.boundsMin.y();
        const QVector3D half = (kept.model.boundsMax - kept.model.boundsMin) * 0.5f;
        f.half = shotcam::Vec3(half.x(), half.y(), half.z());
        facts.insert(k, f);
        return &models.insert(k, kept)->model;
    }

    // The faces of a model held (modelFor gave it), in boxes.
    const QVector<Kept::Faces> &facesOf(const QString &file)
    {
        Kept &kept = models[key(file)];
        if (!kept.faces.isEmpty())
            return kept.faces;
        const sanko3d::Model &model = kept.model;
        for (const sanko3d::Part &part : model.parts) {
            const bool bothSides = part.material < 0 || part.material >= model.materials.size()
                || model.materials.at(part.material).doubleSided;
            const quint32 whole = part.count / 3 * 3;
            for (quint32 k = 0; k < whole; k += kFacesEach * 3) {
                Kept::Faces f;
                f.first = part.first + k;
                f.count = qMin(kFacesEach * 3, whole - k);
                f.bothSides = bothSides;
                for (quint32 i = 0; i < f.count; ++i) {
                    const sanko3d::Vertex &v = model.vertices.at(int(model.indices.at(int(f.first + i))));
                    const QVector3D p(v.px, v.py, v.pz);
                    f.least = i == 0 ? p : QVector3D(qMin(f.least.x(), p.x()), qMin(f.least.y(), p.y()), qMin(f.least.z(), p.z()));
                    f.most = i == 0 ? p : QVector3D(qMax(f.most.x(), p.x()), qMax(f.most.y(), p.y()), qMax(f.most.z(), p.z()));
                }
                kept.faces.append(f);
            }
        }
        return kept.faces;
    }
};

Host::Host() : d(std::make_unique<Private>())
{
    // The renderer holds an OpenGL context: it must be gone before the application is.
    if (QCoreApplication *app = QCoreApplication::instance())
        QObject::connect(app, &QCoreApplication::aboutToQuit, app, [this] { close(); });
}

Host::~Host() = default;

Host &Host::instance()
{
    static Host *host = new Host; // lives as long as the process; close() is what lets OpenGL go
    return *host;
}

ModelFacts Host::read(const QString &file)
{
    QString why;
    d->modelFor(file, &why);
    ModelFacts facts = d->facts.value(Private::key(file));
    if (!facts.ok && facts.error.isEmpty())
        facts.error = why;
    return facts;
}

ModelFacts Host::known(const QString &file) const
{
    return d->facts.value(Private::key(file));
}

QStringList Host::filesOf(const QString &file)
{
    ModelFacts facts = known(file);
    if (!facts.ok)
        facts = read(file);
    if (facts.ok && !facts.files.isEmpty())
        return facts.files;
    return {QFileInfo(file).absoluteFilePath()};
}

void Host::knownAlsoAt(const QString &original, const QString &copy)
{
    ModelFacts facts = known(original);
    if (!facts.ok || Private::key(original) == Private::key(copy))
        return;
    const QDir from(QFileInfo(original).absolutePath()), to(QFileInfo(copy).absolutePath());
    QStringList files;
    for (const QString &file : std::as_const(facts.files)) {
        const QString place = QDir::cleanPath(from.relativeFilePath(file));
        // (A file outside the model's own folder was not copied: it is read where it is.)
        files << (place.startsWith(QLatin1String("..")) || QDir::isAbsolutePath(place) ? file : to.absoluteFilePath(place));
    }
    facts.files = files;
    d->facts.insert(Private::key(copy), facts);
}

namespace {
// `lineTimes`: how many of the picture's pixels one of the stage's is - 1 for the layer's own picture, a
// half for the quick one, more for the sharp one: an Outline's lines keep their width on the stage.
sanko3d::View viewOf(const Layer::Model3D &model, double lineTimes = 1.0)
{
    sanko3d::View view;
    view.orbitDeg = float(model.orbit);
    view.tiltDeg = float(model.tilt);
    view.rollDeg = float(model.roll);
    view.lensMm = float(model.lens);
    view.distance = float(model.distance);
    // ITS LOOK AND ITS LIGHT (round 3D). A sun nobody has set is the plain sun, untouched: every picture
    // drawn before round 3D is drawn the same now.
    view.look = sanko3d::Look(qBound(0, model.look, 3));
    if (model.sun >= 0.0)
        view.sun = sanko3d::sunFrom(float(model.sun));
    view.lineWidth = float(qBound(kLineLeast, model.line, kLineMost) * qMax(lineTimes, 1e-3));
    // THE LINES OVER THE LOOK (round 3E): the Outline's own lines on a Shaded, Clay or Flat picture.
    view.lines = model.lines && view.look != sanko3d::Look::Outline;
    return view;
}

// A step for the ground's grid that suits a model of this size: 1, 2 or 5 times a power of ten, some
// six to a dozen squares across the ball around the model.
float gridStep(float radius)
{
    const float want = qMax(radius, 1e-6f) / 4.0f;
    const float power = std::pow(10.0f, std::floor(std::log10(want)));
    const float lead = want / power;
    return (lead < 1.5f ? 1.0f : lead < 3.5f ? 2.0f : lead < 7.5f ? 5.0f : 10.0f) * power;
}
} // namespace

double sunShown(const Layer::Model3D &model)
{
    const double degrees = model.sun >= 0.0 ? model.sun : double(sanko3d::sunDegreesOf(sanko3d::plainSun()));
    const double whole = std::round(degrees);
    return whole >= 360.0 ? 0.0 : whole;
}

namespace {
double sharpByForSize(double asked, const QSize &stage);
} // namespace

double sharpByFor(const Layer &layer, const QSize &stage)
{
    if (!layer.is3D() || stage.isEmpty())
        return 1.0;
    return sharpByForSize(layer.largestKeySize(), stage);
}

double sharpByFor(const Layer &layer, const Panel &panel)
{
    const QSize stage = panel.canvasSize();
    const Layer *folder = layer.is3D() ? panel.movingFolderOf(layer) : nullptr;
    if (!folder)
        return sharpByFor(layer, stage); // in no moving group: its own keys, exactly as in round 3D
    if (stage.isEmpty())
        return 1.0;
    // Every place a key of either set is at; before the first and after the last nothing changes.
    QVector<double> places;
    if (layer.moves())
        for (const shotcam::LayerKey &key : layer.keys)
            places.append(key.at);
    for (const shotcam::LayerKey &key : folder->keys)
        places.append(key.at);
    std::sort(places.begin(), places.end());
    places.erase(std::unique(places.begin(), places.end()), places.end());
    auto own = [&](double at) { return layer.moves() ? qAbs(panel.layerPoseAt(layer, at).scale) : 1.0; };
    auto group = [&](double at) { return qAbs(panel.layerPoseAt(*folder, at).scale); };
    double most = 1.0;
    for (int i = 0; i < places.size(); ++i) {
        const double at = places.at(i), next = places.at(qMin(i + 1, int(places.size()) - 1));
        most = qMax(most, qMax(own(at), own(next)) * qMax(group(at), group(next)));
    }
    return sharpByForSize(most, stage);
}

namespace {
double sharpByForSize(double asked, const QSize &stage)
{
    if (asked < 1.02)
        return 1.0; // its keys do not make it larger: its own picture is sharp enough
    // In quarter steps, so that a size nudged a little does not ask for another picture; no more than
    // kSharpMost times, kSharpMostPixels pixels, or kSharpMostSide pixels along its longer side.
    double by = std::ceil(qMin(asked, kSharpMost) * 4.0) / 4.0;
    const double pixels = double(stage.width()) * stage.height();
    by = qMin(by, std::sqrt(kSharpMostPixels / pixels));
    by = qMin(by, kSharpMostSide / double(qMax(stage.width(), stage.height())));
    by = std::floor(by * 4.0) / 4.0;
    return by < 1.25 ? 1.0 : by;
}
} // namespace

QImage Host::picture(const Layer::Model3D &model, const QSize &frame, const QRect &stageInFrame, QString *error,
                     int divide, double times)
{
    const sanko3d::Model *read = d->modelFor(model.file, error);
    if (!read)
        return QImage();
    if (d->noOpenGl) {
        if (error)
            *error = QStringLiteral("This computer's graphics driver has no OpenGL 3.3, which SankoTV's 3D layers "
                                    "are drawn with: update the graphics driver");
        return QImage();
    }
    if (!d->renderer) {
        d->renderer = std::make_unique<sanko3d::ModelRenderer>();
        ++d->renderersMade;
    }
    QString why;
    if (!d->renderer->ready(&why)) {
        d->renderer.reset(); // nothing to keep: the next try asks the driver again
        if (error)
            *error = why;
        return QImage();
    }
    // WHERE IT IS PLACED AND HOW LARGE (round 3C): the same view of the model, seen through the
    // rectangle of the plain picture that lands on the stage once the picture is enlarged about its
    // centre and moved - so a larger model is DRAWN larger, never its pixels stretched. `divide` 2: the
    // same rectangle into half the pixels each way.
    // `times` above 1 (round 3D): the same rectangle into that many times the pixels each way - the
    // sharp picture of a layer its keys make larger.
    const QRectF part = sanko3d::placedPart(frame, QRectF(stageInFrame), QPointF(model.x, model.y), model.scale);
    const int div = divide >= 2 ? 2 : 1;
    const double by = div == 1 && times > 1.0 ? times : 1.0;
    const QSize size(qMax(1, qRound(stageInFrame.width() * by) / div), qMax(1, qRound(stageInFrame.height() * by) / div));
    const QImage drawn = d->renderer->drawPartSized(*read, viewOf(model, by / div), frame, part, size, error);
    if (drawn.isNull())
        return QImage();
    ++d->picturesDrawn;
    // A layer's pixels are ARGB32, premultiplied; the renderer's are RGBA, premultiplied: the same colours.
    return drawn.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

bool Host::draw(Layer *layer, const Panel &panel, QString *error)
{
    if (!layer || !layer->is3D()) {
        if (error)
            *error = QStringLiteral("Not a 3D layer");
        return false;
    }
    const QSize size = panel.canvasSize();
    const QRect stageInFrame(-panel.frameAt(), size);
    const QImage image = picture(layer->model, panel.stage().frame, stageInFrame, error);
    if (image.isNull())
        return false;
    layer->image = image;
    layer->tiles.reset();
    layer->tilesOf = 0;
    layer->stageRect = stageInFrame;
    d->liveHalfLast = false; // the full picture
    // Its sharp picture with it (round 3D): the model has just been drawn anew, so whatever sharp
    // picture the layer had is of the model as it was.
    layer->modelSharp = QImage();
    layer->modelSharpBy = 1.0;
    refreshSharp(layer, panel);
    return true;
}

bool Host::refreshSharp(Layer *layer, const Panel &panel, QString *error)
{
    if (!layer || !layer->is3D())
        return false;
    const QSize size = panel.canvasSize();
    const double by = sharpByFor(*layer, panel); // its own keys and, in a moving group, its group's (round GA-d)
    const bool has = !layer->modelSharp.isNull();
    if (by <= 1.0) {
        if (!has)
            return false;
        layer->modelSharp = QImage(); // no key makes it larger any more
        layer->modelSharpBy = 1.0;
        return true;
    }
    if (has && layer->modelSharpBy == by)
        return false; // the one it has is the one its keys ask for
    const QRect stageInFrame(-panel.frameAt(), size);
    const QImage sharp = picture(layer->model, panel.stage().frame, stageInFrame, error, 1, by);
    if (sharp.isNull()) {
        // It cannot be drawn (the model's file is gone, the card has no room): the layer is shown from
        // its own pixels, as before round 3D.
        layer->modelSharp = QImage();
        layer->modelSharpBy = 1.0;
        return has;
    }
    layer->modelSharp = sharp.size() == size ? QImage() : sharp;
    layer->modelSharpBy = layer->modelSharp.isNull() ? 1.0 : by;
    ++d->sharpPictures;
    return true;
}

int Host::sharpPicturesDrawnForTest() const
{
    return d->sharpPictures;
}

bool Host::beginLive(const Layer::Model3D &model, QString *error)
{
    d->liveFirst = true;
    d->liveSlowNow = false;
    d->liveHalfLast = false;
    return d->modelFor(model.file, error) != nullptr; // read now: reading is no part of a picture's time
}

bool Host::drawLive(Layer *layer, const Panel &panel, QString *error)
{
    if (!layer || !layer->is3D()) {
        if (error)
            *error = QStringLiteral("Not a 3D layer");
        return false;
    }
    const QSize size = panel.canvasSize();
    const QRect stageInFrame(-panel.frameAt(), size);
    const bool half = d->liveSlowNow && size.width() >= 2 && size.height() >= 2;
    QElapsedTimer timer;
    timer.start();
    QImage image = picture(layer->model, panel.stage().frame, stageInFrame, error, half ? 2 : 1);
    if (image.isNull())
        return false;
    if (half) {
        // Half the pixels each way, made the stage's size again: soft until the pen lifts.
        image = image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                    .convertToFormat(QImage::Format_ARGB32_Premultiplied);
        ++d->halfPictures;
    } else if (d->liveSlow == 1
               || (d->liveSlow < 0 && !d->liveFirst && double(timer.nsecsElapsed()) / 1.0e6 > kLiveBudgetMs)) {
        d->liveSlowNow = true; // this full picture was too slow: half-size ones for the rest of the drag
    }
    d->liveFirst = false;
    d->liveHalfLast = half;
    layer->image = image;
    layer->tiles.reset();
    layer->tilesOf = 0;
    layer->stageRect = stageInFrame;
    // While the pen moves, no sharp picture (round 3D): the one it had is of the model as it was. It is
    // drawn again when the pen lifts (StoryboardPage::pushLayerCommand -> refreshSharp).
    layer->modelSharp = QImage();
    layer->modelSharpBy = 1.0;
    return true;
}

bool Host::liveHalf() const
{
    return d->liveHalfLast;
}

Sight Host::sight(const Layer::Model3D &model, const QSize &frame, QString *error)
{
    Sight sight;
    sight.centre = QPointF(frame.width() * 0.5 + model.x, frame.height() * 0.5 + model.y);
    const sanko3d::Model *read = d->modelFor(model.file, error);
    if (!read || frame.isEmpty())
        return sight;
    const sanko3d::View view = viewOf(model);
    const QMatrix4x4 eye = sanko3d::eyeMatrix(*read, view, frame), lens = sanko3d::lensMatrix(*read, view, frame);
    const QPointF offset(model.x, model.y);
    // A point of the eye's space onto the frame, placed as the model is.
    auto onFrame = [&](const QVector3D &inEye) {
        const QVector4D clip = lens * QVector4D(inEye, 1.0f);
        const QPointF plain((clip.x() / clip.w() * 0.5 + 0.5) * frame.width(),
                            (1.0 - (clip.y() / clip.w() * 0.5 + 0.5)) * frame.height());
        return sanko3d::placedPoint(frame, plain, offset, model.scale);
    };
    // THE GRID, on the ground's plane, around the model: each line cut where it would pass behind the
    // eye (a line of a floor the eye stands on runs under it).
    const float radius = qMax(read->radius(), 1e-6f), step = gridStep(radius);
    const QVector3D c = read->centre();
    const float y = float(model.ground);
    const int half = qBound(4, int(std::ceil(radius * 2.5f / step)), 40);
    const float x0 = std::round(c.x() / step) * step, z0 = std::round(c.z() / step) * step, reach = half * step;
    const float nearest = -qMax(sanko3d::distanceOf(*read, view, frame), radius) * 0.004f; // just in front of the eye
    auto line = [&](const QVector3D &a, const QVector3D &b) {
        QVector3D p = eye.map(a), q = eye.map(b);
        if (p.z() > nearest && q.z() > nearest)
            return; // all of it behind the eye
        if (p.z() > nearest)
            p = q + (p - q) * ((nearest - q.z()) / (p.z() - q.z()));
        else if (q.z() > nearest)
            q = p + (q - p) * ((nearest - p.z()) / (q.z() - p.z()));
        sight.grid.append(QLineF(onFrame(p), onFrame(q)));
    };
    for (int i = -half; i <= half; ++i) {
        line(QVector3D(x0 + i * step, y, z0 - reach), QVector3D(x0 + i * step, y, z0 + reach));
        line(QVector3D(x0 - reach, y, z0 + i * step), QVector3D(x0 + reach, y, z0 + i * step));
    }
    // THE HORIZON: where level ground far away meets the sky - the height of the eye, whatever the
    // ground's own height. Two level directions ahead of the eye, as far as far goes; none when the eye
    // looks straight up or down.
    if (std::abs(view.tiltDeg) < 89.5f) {
        const float o = qDegreesToRadians(view.orbitDeg);
        QVector<QPointF> far;
        for (const float turn : {-0.5f, 0.5f}) {
            const QVector4D clip = lens * (eye * QVector4D(-std::sin(o + turn), 0.0f, -std::cos(o + turn), 0.0f));
            if (clip.w() > 1e-6f) {
                const QPointF plain((clip.x() / clip.w() * 0.5 + 0.5) * frame.width(),
                                    (1.0 - (clip.y() / clip.w() * 0.5 + 0.5)) * frame.height());
                far.append(sanko3d::placedPoint(frame, plain, offset, model.scale));
            }
        }
        if (far.size() == 2 && QLineF(far.at(0), far.at(1)).length() > 1e-3) {
            const QLineF through(far.at(0), far.at(1));
            const QPointF middle = through.pointAt(0.5);
            const QPointF along = (through.p2() - through.p1()) / through.length();
            const double reachPx = 8.0 * (frame.width() + frame.height()) * qMax(1.0, model.scale);
            sight.horizon = QLineF(middle - along * reachPx, middle + along * reachPx);
        }
    }
    sight.ok = true;
    return sight;
}

double Host::fittedDistance(const Layer::Model3D &model, const QSize &frame)
{
    ModelFacts facts = known(model.file);
    if (!facts.ok) {
        // Read for its size alone: a model nothing else holds is let go again at once (a drag's stays).
        const QString k = Private::key(model.file);
        const bool held = d->models.contains(k);
        facts = read(model.file);
        if (!held)
            d->models.remove(k);
    }
    if (!facts.ok || frame.isEmpty())
        return 0.0;
    sanko3d::View view;
    view.lensMm = float(model.lens);
    float across = 0.0f, up = 0.0f;
    sanko3d::halfAngles(view, frame, &across, &up);
    return double(qMax(facts.radius, 1e-6f) / std::sin(qMin(across, up)) * sanko3d::kFitAir);
}

void Host::rest()
{
    if (d->renderer) {
        for (const Private::Kept &kept : std::as_const(d->models))
            d->renderer->forget(kept.model.id);
        d->renderer->rest();
    }
    d->models.clear();
}

void Host::close()
{
    rest();
    d->facts.clear();
    d->renderer.reset();
}

QImage Host::shot3D(const Panel &asked, const shotcam::Stage &stage, const shotcam::View3D &view, const QSize &out,
                    bool cover, double at, QString *error)
{
    // Explore view's own order of the layers (round 4D; exploreOrder): a copy of the panel, its pixels shared.
    std::unique_ptr<Panel> ordered;
    if (view.picture == shotcam::SetPicture::Explore)
        ordered = std::make_unique<Panel>(shotcam::exploreOrder(asked, view.camera, view.world, at));
    const Panel &panel = ordered ? *ordered : asked;
    // THE SET: each 3D layer of the panel as a model where decision 7 stands it - when OpenGL can draw it. Without
    // (answer 10), or for a model that cannot be read, the layer's last picture stands as a card.
    // (Round 4E1b: worked out in setOf, which hiddenParts shares.)
    QVector<shotcam::SetLayer> set;
    QElapsedTimer spent; // (round 4G, P4: where the frame's time goes, reported - it decides nothing)
    spent.start();
    sanko3d::ModelRenderer *renderer = setOf(panel, stage, view.world, at, &set, error);
    const double setOfMs = spent.nsecsElapsed() / 1.0e6;
    shotcam::Shot3DOptions options;
    options.at = at;
    options.cover = cover;
    options.keepsArt = view.keepsArt; // the whole scene's drawings with the art they keep past the stage (round 4D2)
    options.picture = view.picture; // Explore view's, Top View's (round 4D), or the shot
    options.edgeTimes = view.edgeTimes; // the plain hidden edge, or the exports' smooth one (round 4E)
    if (view.picture == shotcam::SetPicture::Explore) { // each drawing behind what is nearer than it
        options.visibility = shotcam::Visibility::DepthTested;
    } else {
        // THE SCENE'S DRAWINGS (round 4E; Figma C4-1 section 6): Layer Order or Depth-Tested, and each drawing's own
        // choice against it (Hide Behind 3D Objects).
        if (view.depthTested)
            options.visibility = shotcam::Visibility::DepthTested;
        // (Round 4E1b: a drawing in a folder follows the folder's choice - shotcam::hides3DOf.)
        bool own = false;
        for (const Layer &layer : panel.layers)
            own = own || shotcam::hides3DOf(panel, layer) >= 0;
        if (own) {
            options.layerHides.reserve(panel.layers.size());
            for (const Layer &layer : panel.layers)
                options.layerHides.append(shotcam::hides3DOf(panel, layer));
        }
    }
    ++d->shots3D;
    // (Round 4G, P4: until then the stats were not asked for - `..., options, nullptr, error);`. The same call, the
    // same picture; its own times added up.)
    shotcam::Shot3DStats stats;
    const QImage frame = shotcam::renderShot3D(panel, stage, view.camera, view.world, set, renderer, out, options, &stats,
                                               error);
    ShotTimes &t = d->shotTimes;
    ++t.frames;
    t.setOfMs += setOfMs;
    t.setMs += stats.setMs;
    t.cardsMs += stats.cardsMs;
    if (renderer && stats.models > 0) {
        const sanko3d::ModelRenderer::SetTiming set3d = renderer->lastSetTiming();
        t.modelsMs += set3d.modelsMs;
        t.masksMs += set3d.masksMs;
        t.readMs += set3d.readMs;
    }
    t.wholeMs += spent.nsecsElapsed() / 1.0e6;
    return frame;
}

sanko3d::ModelRenderer *Host::setOf(const Panel &panel, const shotcam::Stage &stage, const shotcam::World &world,
                                    double at, QVector<shotcam::SetLayer> *set, QString *error)
{
    if (d->noOpenGl || !shotcam::panelHasModels(panel))
        return nullptr;
    if (!d->renderer) {
        d->renderer = std::make_unique<sanko3d::ModelRenderer>();
        ++d->renderersMade;
    }
    QString why;
    if (!d->renderer->ready(&why)) {
        d->renderer.reset();
        if (error)
            *error = why;
        return nullptr;
    }
    for (int i = 0; i < panel.layers.size(); ++i) {
        const Layer &layer = panel.layers.at(i);
        if (!layer.is3D())
            continue;
        const sanko3d::Model *model = d->modelFor(layer.model.file, nullptr);
        if (!model)
            continue;
        if (!panel.modelMovesInSet(layer)) { // (until round 4F: !layer.moves() - a moving folder carried no model)
            set->append(shotcam::setLayerFromPhase3(layer, i, *model, world, stage.frame));
            continue;
        }
        Layer there = layer; // where its keys (round 4D2) and its moving folder (round 4F) stand it at this moment
        there.model = panel.modelInSet(layer, at);
        set->append(shotcam::setLayerFromPhase3(there, i, *model, world, stage.frame));
    }
    return d->renderer.get();
}

QHash<int, QImage> Host::hiddenParts(const Panel &panel, const shotcam::Stage &stage, const shotcam::View3D &view,
                                     const QSize &out, const QRectF &frame, QString *error)
{
    QVector<shotcam::SetLayer> set;
    sanko3d::ModelRenderer *renderer = setOf(panel, stage, view.world, 0.0, &set, error);
    if (!renderer || set.isEmpty())
        return {};
    // A Depth-Tested scene's drawings, each drawing's (or its folder's) own choice aside - as the film has them.
    shotcam::Shot3DOptions options;
    options.visibility = shotcam::Visibility::DepthTested;
    options.edgeTimes = 1;
    options.layerHides.reserve(panel.layers.size());
    for (const Layer &layer : panel.layers)
        options.layerHides.append(shotcam::hides3DOf(panel, layer));
    ++d->hiddenDrawn;
    return shotcam::hiddenParts(panel, stage, view.camera, view.world, set, renderer, out, frame, options, error);
}

int Host::hiddenDrawnForTest() const
{
    return d->hiddenDrawn;
}

bool Host::canDraw3D(QString *why)
{
    // THE DRIVER CHECK (answer 10; Figma C4-1 section 1): asked once a run, the first time the Camera bar shows. A
    // renderer made only to ask is let go again, so a project without a 3D layer keeps OpenGL off (answer A).
    if (d->noOpenGl) {
        if (why)
            *why = QStringLiteral("This computer's graphics driver has no OpenGL 3.3");
        return false;
    }
    if (d->driverChecked == 0) {
        const bool had = d->renderer != nullptr;
        if (!had) { // (not counted with the renderers made to draw: renderersMadeForTest counts those)
            d->renderer = std::make_unique<sanko3d::ModelRenderer>();
            ++d->driverProbes;
        }
        QString reason;
        d->driverChecked = d->renderer->ready(&reason) ? 1 : -1;
        if (!had || d->driverChecked < 0)
            d->renderer.reset();
    }
    if (d->driverChecked < 0 && why)
        *why = QStringLiteral("This computer's graphics driver has no OpenGL 3.3");
    return d->driverChecked > 0;
}

int Host::shots3DForTest() const
{
    return d->shots3D;
}

Host::ShotTimes Host::shotTimesForTest() const
{
    return d->shotTimes;
}

void Host::resetShotTimesForTest()
{
    d->shotTimes = ShotTimes();
}

bool Host::rayMeets(const Layer &layer, const shotcam::World &world, const shotcam::Vec3 &from, const shotcam::Vec3 &way,
                    double *along, shotcam::Vec3 *on, shotcam::Vec3 *half, shotcam::Vec3 *out)
{
    const double distance = modelDistance(layer, world.frame.toSize());
    const sanko3d::Model *model = distance > 0.0 ? d->modelFor(layer.model.file, nullptr) : nullptr;
    if (!model)
        return false;
    const QVector3D c = model->centre();
    // (Round 4F: with its size and farness in the set - shotcam::modelPlacement; until then placementFromPhase3 alone.)
    const shotcam::ModelPlacement stands = shotcam::modelPlacement(layer, distance, shotcam::Vec3(c.x(), c.y(), c.z()), world);
    // The ray in the model's own space, from its centre.
    const shotcam::Turn back = stands.turn.conjugated();
    const shotcam::Vec3 o = back.map(from - stands.centre) * (1.0 / stands.scale), w = back.map(way) * (1.0 / stands.scale);
    auto corner = [&](quint32 i) {
        const sanko3d::Vertex &v = model->vertices.at(int(i));
        return shotcam::Vec3(double(v.px) - c.x(), double(v.py) - c.y(), double(v.pz) - c.z());
    };
    double nearestAlong = -1.0;
    shotcam::Vec3 nearestFace; // its face's way across (ab x ac), in the model's own space (round 4E)
    // Whether the ray goes through a box of faces (its edges given a hair: a face may lie flat in one).
    const double hair = 1e-6 * double((model->boundsMax - model->boundsMin).length());
    auto through = [&](const Private::Kept::Faces &f) {
        double enter = 0.0, leave = std::numeric_limits<double>::infinity();
        const double from[3] = {o.x, o.y, o.z}, to[3] = {w.x, w.y, w.z};
        for (int axis = 0; axis < 3; ++axis) {
            const double least = double(f.least[axis]) - double(c[axis]) - hair, most = double(f.most[axis]) - double(c[axis]) + hair;
            if (to[axis] == 0.0) {
                if (from[axis] < least || from[axis] > most)
                    return false;
                continue;
            }
            const double s = (least - from[axis]) / to[axis], t = (most - from[axis]) / to[axis];
            enter = qMax(enter, qMin(s, t));
            leave = qMin(leave, qMax(s, t));
        }
        return enter <= leave;
    };
    for (const Private::Kept::Faces &faces : d->facesOf(layer.model.file)) {
        if (!through(faces))
            continue;
        const bool bothSides = faces.bothSides;
        for (quint32 k = faces.first; k + 2 < faces.first + faces.count; k += 3) {
            const shotcam::Vec3 a = corner(model->indices.at(int(k)));
            const shotcam::Vec3 ab = corner(model->indices.at(int(k + 1))) - a, ac = corner(model->indices.at(int(k + 2))) - a;
            const shotcam::Vec3 p = w.cross(ac);
            const double det = ab.dot(p); // above 0: its front (counter-clockwise) faces the ray
            if (bothSides ? det == 0.0 : !(det > 0.0))
                continue;
            const shotcam::Vec3 t = o - a;
            const double u = t.dot(p) / det;
            if (u < 0.0 || u > 1.0)
                continue;
            const shotcam::Vec3 q = t.cross(ab);
            const double v = w.dot(q) / det;
            if (v < 0.0 || u + v > 1.0)
                continue;
            const double s = ac.dot(q) / det;
            if (s > double(sanko3d::kSetNear) && (nearestAlong < 0.0 || s < nearestAlong)) {
                nearestAlong = s;
                nearestFace = ab.cross(ac);
            }
        }
    }
    if (nearestAlong < 0.0)
        return false;
    *along = nearestAlong;
    *on = o + w * nearestAlong;
    const QVector3D size = (model->boundsMax - model->boundsMin) * 0.5f;
    *half = shotcam::Vec3(size.x(), size.y(), size.z());
    if (out) {
        // Into the set (the scale is the same each way: the way is kept), towards where the ray came from.
        shotcam::Vec3 n = stands.turn.map(nearestFace);
        if (n.dot(way) > 0.0)
            n = n * -1.0;
        const double l = n.length();
        *out = l > 0.0 ? n * (1.0 / l) : way * -1.0;
    }
    return true;
}

bool rayMeetsFace(const Layer &layer, const shotcam::World &world, const shotcam::Vec3 &from, const shotcam::Vec3 &way,
                  shotcam::Vec3 *point, shotcam::Vec3 *out)
{
    double along = 0.0;
    shotcam::Vec3 on, half;
    if (!Host::instance().rayMeets(layer, world, from, way, &along, &on, &half, out))
        return false;
    *point = from + way * along;
    return true;
}

double modelDistance(const Layer &layer, const QSize &frame)
{
    if (!layer.is3D() || frame.isEmpty())
        return 0.0;
    if (layer.model.distance > 0.0)
        return layer.model.distance;
    // Fitted to the frame: worked out from the file's facts, on the app's own thread; another thread takes what that has
    // worked out (none yet: its picture's card stands in for the model).
    static QMutex mutex;
    static QHash<QString, double> fitted;
    const QString key = QStringLiteral("%1|%2|%3x%4")
                            .arg(layer.model.file, QString::number(layer.model.lens, 'g', 17), QString::number(frame.width()),
                                 QString::number(frame.height()));
    const QCoreApplication *app = QCoreApplication::instance();
    if (app && QThread::currentThread() != app->thread()) {
        QMutexLocker lock(&mutex);
        return fitted.value(key, 0.0);
    }
    Host &host = Host::instance();
    const ModelFacts facts = host.known(layer.model.file);
    // (A file that could not be read is not read again at every frame: its error is known.)
    const double distance = facts.ok || facts.error.isEmpty() ? host.fittedDistance(layer.model, frame) : 0.0;
    QMutexLocker lock(&mutex);
    fitted.insert(key, distance);
    return distance;
}

bool rayMeetsModel(const Layer &layer, const shotcam::World &world, const shotcam::Vec3 &from, const shotcam::Vec3 &way,
                   double *along, shotcam::Vec3 *on, shotcam::Vec3 *half)
{
    return Host::instance().rayMeets(layer, world, from, way, along, on, half);
}

bool modelHalf(const Layer &layer, shotcam::Vec3 *half)
{
    if (!layer.is3D() || layer.model.file.isEmpty())
        return false;
    Host &host = Host::instance();
    ModelFacts facts = host.known(layer.model.file);
    if (!facts.ok && facts.error.isEmpty()) // (a file that could not be read is not read again: its error is known)
        facts = host.read(layer.model.file);
    if (facts.ok)
        *half = facts.half;
    return facts.ok;
}

QImage drawShot3D(const Panel &panel, const shotcam::Stage &stage, const shotcam::View3D &view, const QSize &out,
                  bool cover, double at)
{
    return Host::instance().shot3D(panel, stage, view, out, cover, at);
}

QHash<int, QImage> drawHidden3D(const Panel &panel, const shotcam::Stage &stage, const shotcam::View3D &view,
                                const QSize &out, const QRectF &frame)
{
    return Host::instance().hiddenParts(panel, stage, view, out, frame);
}

bool Host::openGlOn() const
{
    return d->renderer != nullptr;
}

QString Host::driver() const
{
    return d->renderer ? d->renderer->driver() : QString();
}

int Host::modelsReadForTest() const
{
    return d->modelsRead;
}

int Host::picturesDrawnForTest() const
{
    return d->picturesDrawn;
}

int Host::renderersMadeForTest() const
{
    return d->renderersMade;
}

void Host::setNoOpenGlForTest(bool none)
{
    d->noOpenGl = none;
}

void Host::setLiveSlowForTest(int slow)
{
    d->liveSlow = slow;
}

int Host::halfPicturesDrawnForTest() const
{
    return d->halfPictures;
}

} // namespace layer3d

#include "Layer3D.h"

#include "ModelRenderer.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHash>

#include <cmath>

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
    };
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
        facts.insert(k, f);
        return &models.insert(k, kept)->model;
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
sanko3d::View viewOf(const Layer::Model3D &model)
{
    sanko3d::View view;
    view.orbitDeg = float(model.orbit);
    view.tiltDeg = float(model.tilt);
    view.rollDeg = float(model.roll);
    view.lensMm = float(model.lens);
    view.distance = float(model.distance);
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

QImage Host::picture(const Layer::Model3D &model, const QSize &frame, const QRect &stageInFrame, QString *error,
                     int divide)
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
    const QRectF part = sanko3d::placedPart(frame, QRectF(stageInFrame), QPointF(model.x, model.y), model.scale);
    const int div = divide >= 2 ? 2 : 1;
    const QSize size(qMax(1, stageInFrame.width() / div), qMax(1, stageInFrame.height() / div));
    const QImage drawn = d->renderer->drawPartSized(*read, viewOf(model), frame, part, size, error);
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
    return true;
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

#include "Layer3D.h"

#include "ModelRenderer.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QHash>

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

QImage Host::picture(const Layer::Model3D &model, const QSize &frame, const QRect &stageInFrame, QString *error)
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
    sanko3d::View view;
    view.orbitDeg = float(model.orbit);
    view.tiltDeg = float(model.tilt);
    view.rollDeg = float(model.roll);
    view.lensMm = float(model.lens);
    view.distance = float(model.distance);
    const QImage drawn = d->renderer->drawPart(*read, view, frame, stageInFrame, error);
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
    return true;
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

} // namespace layer3d

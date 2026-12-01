#include "Model3D.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>

#include <atomic>
#include <cmath>

namespace sanko3d {

QStringList modelFileEndings()
{
    return {QStringLiteral("glb"), QStringLiteral("gltf"), QStringLiteral("obj")};
}

bool readModel(const QString &path, Model *out, QString *error, ReadTiming *timing, const ReadOptions &options)
{
    const QString ending = QFileInfo(path).suffix().toLower();
    if (ending == QLatin1String("glb") || ending == QLatin1String("gltf"))
        return readGltf(path, out, error, timing, options);
    if (ending == QLatin1String("obj"))
        return readObj(path, out, error, timing, options);
    if (error)
        *error = QStringLiteral("%1 is not a model SankoTV reads: it takes glTF (.glb, .gltf) and OBJ (.obj) files")
                     .arg(QFileInfo(path).fileName());
    return false;
}

namespace detail {

quint64 nextModelId()
{
    static std::atomic<quint64> next{1};
    return next.fetch_add(1);
}

namespace {
// `largestSide` > 0: a picture whose longer side is more is decoded AT that size where the format can
// (a JPEG is - it costs less time and memory than decoding it whole first), and made that size after
// decoding where it cannot. `*sideInFile`: its longer side as the file has it; `*madeSmaller`: it was.
QImage decoded(QImageReader &reader, int largestSide = 0, int *sideInFile = nullptr, bool *madeSmaller = nullptr)
{
    reader.setAutoTransform(true);
    const QSize inFile = reader.size(); // known before decoding for PNG and JPEG; invalid when it is not
    bool asked = false;
    if (largestSide > 0 && inFile.isValid() && qMax(inFile.width(), inFile.height()) > largestSide) {
        reader.setScaledSize(inFile.scaled(largestSide, largestSide, Qt::KeepAspectRatio));
        asked = true;
    }
    QImage image = reader.read();
    if (image.isNull())
        return image;
    int side = inFile.isValid() ? qMax(inFile.width(), inFile.height()) : qMax(image.width(), image.height());
    if (largestSide > 0 && qMax(image.width(), image.height()) > largestSide) {
        // (The size was not known beforehand, or the format's reader did not scale.)
        side = qMax(side, qMax(image.width(), image.height()));
        image = image.scaled(largestSide, largestSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        asked = true;
    }
    if (sideInFile)
        *sideInFile = side;
    if (madeSmaller)
        *madeSmaller = asked;
    return image.convertToFormat(QImage::Format_RGBA8888);
}

void tally(Model &model, const QImage &picture, int sideInFile, bool madeSmaller)
{
    if (picture.isNull())
        return;
    model.largestPictureSide = qMax(model.largestPictureSide, sideInFile);
    if (madeSmaller)
        ++model.picturesMadeSmaller;
}
} // namespace

QImage readPictureFor(Model &model, const ReadOptions &options, const QString &path, qint64 *bytesRead)
{
    QFile file(path); // QFile, not the C library: a path may hold any Unicode
    if (!file.open(QIODevice::ReadOnly))
        return QImage();
    if (bytesRead)
        *bytesRead += file.size();
    QImageReader reader(&file);
    int side = 0;
    bool smaller = false;
    const QImage picture = decoded(reader, options.largestPictureSide, &side, &smaller);
    tally(model, picture, side, smaller);
    if (!picture.isNull()) {
        const QString absolute = QFileInfo(path).absoluteFilePath();
        if (!model.files.contains(absolute))
            model.files.append(absolute);
    }
    return picture;
}

QImage readPictureFor(Model &model, const ReadOptions &options, const QByteArray &bytes)
{
    QBuffer buffer;
    buffer.setData(bytes);
    if (!buffer.open(QIODevice::ReadOnly))
        return QImage();
    QImageReader reader(&buffer);
    int side = 0;
    bool smaller = false;
    const QImage picture = decoded(reader, options.largestPictureSide, &side, &smaller);
    tally(model, picture, side, smaller);
    return picture;
}

QImage readPicture(const QString &path, qint64 *bytesRead)
{
    QFile file(path); // QFile, not the C library: a path may hold any Unicode
    if (!file.open(QIODevice::ReadOnly))
        return QImage();
    if (bytesRead)
        *bytesRead += file.size();
    QImageReader reader(&file);
    return decoded(reader);
}

QImage readPicture(const QByteArray &bytes)
{
    QBuffer buffer;
    buffer.setData(bytes);
    if (!buffer.open(QIODevice::ReadOnly))
        return QImage();
    QImageReader reader(&buffer);
    return decoded(reader);
}

void fillMissingNormals(QVector<Vertex> &vertices, const QVector<quint32> &indices)
{
    QVector<char> missing(vertices.size(), 0);
    bool any = false;
    for (int i = 0; i < vertices.size(); ++i) {
        const Vertex &v = vertices.at(i);
        if (v.nx == 0.0f && v.ny == 0.0f && v.nz == 0.0f) {
            missing[i] = 1;
            any = true;
        }
    }
    if (!any)
        return;
    for (qsizetype t = 0; t + 2 < indices.size(); t += 3) {
        const quint32 ia = indices.at(t), ib = indices.at(t + 1), ic = indices.at(t + 2);
        if (!missing.at(ia) && !missing.at(ib) && !missing.at(ic))
            continue;
        const Vertex &a = vertices.at(ia), &b = vertices.at(ib), &c = vertices.at(ic);
        // The cross product's length is twice the triangle's area: the weight, for free.
        const QVector3D face = QVector3D::crossProduct(QVector3D(b.px - a.px, b.py - a.py, b.pz - a.pz),
                                                       QVector3D(c.px - a.px, c.py - a.py, c.pz - a.pz));
        for (quint32 i : {ia, ib, ic})
            if (missing.at(i)) {
                vertices[i].nx += face.x();
                vertices[i].ny += face.y();
                vertices[i].nz += face.z();
            }
    }
    for (int i = 0; i < vertices.size(); ++i) {
        if (!missing.at(i))
            continue;
        Vertex &v = vertices[i];
        const float length = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
        if (length > 1e-20f) {
            v.nx /= length;
            v.ny /= length;
            v.nz /= length;
        } else {
            v.nx = 0.0f;
            v.ny = 0.0f;
            v.nz = 1.0f; // a corner of triangles with no area: any way will do
        }
    }
}

bool measureBounds(Model &model)
{
    if (model.vertices.isEmpty())
        return false;
    QVector3D lo(model.vertices.first().px, model.vertices.first().py, model.vertices.first().pz), hi = lo;
    for (const Vertex &v : std::as_const(model.vertices)) {
        lo.setX(qMin(lo.x(), v.px));
        lo.setY(qMin(lo.y(), v.py));
        lo.setZ(qMin(lo.z(), v.pz));
        hi.setX(qMax(hi.x(), v.px));
        hi.setY(qMax(hi.y(), v.py));
        hi.setZ(qMax(hi.z(), v.pz));
    }
    model.boundsMin = lo;
    model.boundsMax = hi;
    return true;
}

void PartBuilder::finish(Model &model) const
{
    qsizetype total = 0;
    for (const QVector<quint32> &list : byMaterial)
        total += list.size();
    model.indices.clear();
    model.indices.reserve(total);
    model.parts.clear();
    for (int m = 0; m < byMaterial.size(); ++m) {
        const QVector<quint32> &list = byMaterial.at(m);
        if (list.isEmpty())
            continue;
        Part part;
        part.first = quint32(model.indices.size());
        part.count = quint32(list.size());
        part.material = m;
        model.indices += list;
        model.parts.append(part);
    }
}

} // namespace detail

} // namespace sanko3d

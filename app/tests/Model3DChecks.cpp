// THE CAMERA FAMILY'S (m3) CHECKS - Camera Phase 3, round 3A (2026-11-29): the 3D drawing engine,
// src/scene3d/, with no UI yet (Figma C3-1 770:757, the user's answers of 2026-11-29).
//
// Every model here is MADE BY THE CHECKS THEMSELVES, in the family's scratch folder - a cube with a colour
// to each face, a square with a four-coloured picture - written out as .gltf (its data inside it, or in a
// .bin beside it), as .glb and as .obj with its .mtl, then read back through the engine's own readers and
// drawn through its own renderer. So each check knows exactly what the right answer is: which face must
// be at the picture's centre, which colour, how wide. No sample model from the web is needed to run the
// gate, and NOTHING HERE IS JUDGED BY THE CLOCK (round 3A's timings are measurements, made by
// tools/Model3DProbe.cpp).
//
// The renderer draws off screen: no window opens.

#include "Model3DChecks.h"

#include "Model3D.h"
#include "ModelRenderer.h"
#include "View3D.h"

#include <QBuffer>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVector2D>
#include <QVector3D>
#include <QtMath>

#include <cmath>
#include <cstring>

namespace {

using sanko3d::Model;
using sanko3d::View;

// ---- the fixtures' own description ---------------------------------------------------------------------

struct MeshPart
{
    QVector<QVector3D> positions, normals; // normals may be empty: the file has none then
    QVector<QVector2D> uvs;                // glTF's way (v = 0 at the picture's top); may be empty
    QVector<quint16> indices;
    int material = -1;
};

struct Spec
{
    QVector<MeshPart> parts;
    QJsonArray materials;          // as glTF writes them
    QVector<QByteArray> pictures;  // PNG bytes; picture i is glTF image i and texture i
    QJsonObject node;              // more of the one node: "scale", "rotation", "translation", "matrix"
    QStringList required;          // "extensionsRequired"
};

// A flat face of four corners: its centre and two edges; it looks along u x v, and its corners go
// anticlockwise seen from there.
MeshPart quad(const QVector3D &centre, const QVector3D &u, const QVector3D &v, int material, bool withNormals = true,
              bool withUvs = false)
{
    MeshPart p;
    p.positions = {centre - u * 0.5f - v * 0.5f, centre + u * 0.5f - v * 0.5f, centre + u * 0.5f + v * 0.5f,
                   centre - u * 0.5f + v * 0.5f};
    if (withNormals) {
        const QVector3D n = QVector3D::crossProduct(u, v).normalized();
        p.normals = {n, n, n, n};
    }
    if (withUvs)
        p.uvs = {QVector2D(0, 1), QVector2D(1, 1), QVector2D(1, 0), QVector2D(0, 0)};
    p.indices = {0, 1, 2, 0, 2, 3};
    p.material = material;
    return p;
}

QJsonObject material(const QString &name, const QColor &colour, int texture = -1, bool doubleSided = false,
                     const QString &alphaMode = QString())
{
    QJsonObject pbr;
    pbr.insert(QStringLiteral("baseColorFactor"),
               QJsonArray{colour.redF(), colour.greenF(), colour.blueF(), colour.alphaF()});
    pbr.insert(QStringLiteral("metallicFactor"), 0.0);
    if (texture >= 0)
        pbr.insert(QStringLiteral("baseColorTexture"), QJsonObject{{QStringLiteral("index"), texture}});
    QJsonObject m;
    m.insert(QStringLiteral("name"), name);
    m.insert(QStringLiteral("pbrMetallicRoughness"), pbr);
    if (doubleSided)
        m.insert(QStringLiteral("doubleSided"), true);
    if (!alphaMode.isEmpty())
        m.insert(QStringLiteral("alphaMode"), alphaMode);
    return m;
}

// THE CUBE: one unit wide around the origin, a colour to each face.
struct Face
{
    QVector3D n, u, v;
    QColor colour;
    const char *name;
};
const Face kFaces[6] = {
    {QVector3D(0, 0, 1), QVector3D(1, 0, 0), QVector3D(0, 1, 0), QColor(255, 0, 0), "front +Z red"},
    {QVector3D(0, 0, -1), QVector3D(-1, 0, 0), QVector3D(0, 1, 0), QColor(0, 255, 255), "back -Z cyan"},
    {QVector3D(1, 0, 0), QVector3D(0, 0, -1), QVector3D(0, 1, 0), QColor(0, 255, 0), "right +X green"},
    {QVector3D(-1, 0, 0), QVector3D(0, 0, 1), QVector3D(0, 1, 0), QColor(255, 0, 255), "left -X magenta"},
    {QVector3D(0, 1, 0), QVector3D(1, 0, 0), QVector3D(0, 0, -1), QColor(0, 0, 255), "top +Y blue"},
    {QVector3D(0, -1, 0), QVector3D(1, 0, 0), QVector3D(0, 0, 1), QColor(255, 255, 0), "bottom -Y yellow"},
};

Spec cubeSpec()
{
    Spec s;
    for (int i = 0; i < 6; ++i) {
        s.parts << quad(kFaces[i].n * 0.5f, kFaces[i].u, kFaces[i].v, i);
        s.materials.append(material(QString::fromLatin1(kFaces[i].name), kFaces[i].colour));
    }
    return s;
}

QByteArray pngOf(const QImage &image)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

// THE FOUR-COLOURED PICTURE: top left red, top right green, bottom left blue, bottom right white.
QImage quadrantPicture()
{
    QImage image(64, 64, QImage::Format_RGBA8888);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x)
            image.setPixelColor(x, y, y < 32 ? (x < 32 ? QColor(255, 0, 0) : QColor(0, 255, 0))
                                             : (x < 32 ? QColor(0, 0, 255) : QColor(255, 255, 255)));
    return image;
}

// THE HALF-GONE PICTURE: its left half green and wholly see-through, its right half orange and solid.
QImage halfGonePicture()
{
    QImage image(64, 64, QImage::Format_RGBA8888);
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x)
            image.setPixelColor(x, y, x < 32 ? QColor(0, 255, 0, 0) : QColor(255, 128, 0, 255));
    return image;
}

// The square with a picture on it: two units wide in the XY plane, looking along +Z.
Spec picturedSquare(const QColor &colour = QColor(255, 255, 255), const QImage &picture = quadrantPicture(),
                    const QString &alphaMode = QString())
{
    Spec s;
    s.parts << quad(QVector3D(0, 0, 0), QVector3D(2, 0, 0), QVector3D(0, 2, 0), 0, true, true);
    s.materials.append(material(QStringLiteral("pictured"), colour, 0, false, alphaMode));
    s.pictures << pngOf(picture);
    return s;
}

// ---- the writers ---------------------------------------------------------------------------------------

enum class Form { Embedded, WithBin, Glb };

void pad4(QByteArray &bytes, char fill)
{
    while (bytes.size() % 4 != 0)
        bytes.append(fill);
}

bool writeBytes(const QString &path, const QByteArray &bytes)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
}

bool writeGltf(const QString &path, const Spec &spec, Form form)
{
    QByteArray bin;
    QJsonArray views, accessors, primitives;
    auto addView = [&](const QByteArray &bytes) {
        pad4(bin, '\0');
        QJsonObject view;
        view.insert(QStringLiteral("buffer"), 0);
        view.insert(QStringLiteral("byteOffset"), int(bin.size()));
        view.insert(QStringLiteral("byteLength"), int(bytes.size()));
        bin += bytes;
        views.append(view);
        return int(views.size()) - 1;
    };
    auto addAccessor = [&](int view, int componentType, int count, const QString &type) {
        QJsonObject a;
        a.insert(QStringLiteral("bufferView"), view);
        a.insert(QStringLiteral("componentType"), componentType);
        a.insert(QStringLiteral("count"), count);
        a.insert(QStringLiteral("type"), type);
        accessors.append(a);
        return int(accessors.size()) - 1;
    };
    auto floats = [](const QVector<float> &values) {
        return QByteArray(reinterpret_cast<const char *>(values.constData()), values.size() * qsizetype(sizeof(float)));
    };
    for (const MeshPart &part : spec.parts) {
        QJsonObject attributes;
        QVector<float> p;
        QVector3D lo = part.positions.first(), hi = lo;
        for (const QVector3D &q : part.positions) {
            p << q.x() << q.y() << q.z();
            lo = QVector3D(qMin(lo.x(), q.x()), qMin(lo.y(), q.y()), qMin(lo.z(), q.z()));
            hi = QVector3D(qMax(hi.x(), q.x()), qMax(hi.y(), q.y()), qMax(hi.z(), q.z()));
        }
        const int positions = addAccessor(addView(floats(p)), 5126, int(part.positions.size()), QStringLiteral("VEC3"));
        QJsonObject withBounds = accessors.at(positions).toObject();
        withBounds.insert(QStringLiteral("min"), QJsonArray{lo.x(), lo.y(), lo.z()});
        withBounds.insert(QStringLiteral("max"), QJsonArray{hi.x(), hi.y(), hi.z()});
        accessors.replace(positions, withBounds);
        attributes.insert(QStringLiteral("POSITION"), positions);
        if (!part.normals.isEmpty()) {
            QVector<float> n;
            for (const QVector3D &q : part.normals)
                n << q.x() << q.y() << q.z();
            attributes.insert(QStringLiteral("NORMAL"),
                              addAccessor(addView(floats(n)), 5126, int(part.normals.size()), QStringLiteral("VEC3")));
        }
        if (!part.uvs.isEmpty()) {
            QVector<float> t;
            for (const QVector2D &q : part.uvs)
                t << q.x() << q.y();
            attributes.insert(QStringLiteral("TEXCOORD_0"),
                              addAccessor(addView(floats(t)), 5126, int(part.uvs.size()), QStringLiteral("VEC2")));
        }
        const QByteArray indexBytes(reinterpret_cast<const char *>(part.indices.constData()),
                                    part.indices.size() * qsizetype(sizeof(quint16)));
        QJsonObject primitive;
        primitive.insert(QStringLiteral("attributes"), attributes);
        primitive.insert(QStringLiteral("indices"),
                         addAccessor(addView(indexBytes), 5123, int(part.indices.size()), QStringLiteral("SCALAR")));
        if (part.material >= 0)
            primitive.insert(QStringLiteral("material"), part.material);
        primitives.append(primitive);
    }
    QJsonArray images, textures;
    const QString baseName = QFileInfo(path).completeBaseName();
    for (int i = 0; i < spec.pictures.size(); ++i) {
        QJsonObject image;
        if (form == Form::Glb) {
            image.insert(QStringLiteral("bufferView"), addView(spec.pictures.at(i)));
            image.insert(QStringLiteral("mimeType"), QStringLiteral("image/png"));
        } else {
            const QString name = QStringLiteral("%1_picture%2.png").arg(baseName).arg(i);
            if (!writeBytes(QFileInfo(path).absolutePath() + QLatin1Char('/') + name, spec.pictures.at(i)))
                return false;
            image.insert(QStringLiteral("uri"), name);
        }
        images.append(image);
        textures.append(QJsonObject{{QStringLiteral("source"), i}});
    }
    pad4(bin, '\0');
    QJsonObject buffer;
    buffer.insert(QStringLiteral("byteLength"), int(bin.size()));
    if (form == Form::Embedded) {
        buffer.insert(QStringLiteral("uri"),
                      QStringLiteral("data:application/octet-stream;base64,") + QString::fromLatin1(bin.toBase64()));
    } else if (form == Form::WithBin) {
        const QString name = baseName + QStringLiteral(".bin");
        if (!writeBytes(QFileInfo(path).absolutePath() + QLatin1Char('/') + name, bin))
            return false;
        buffer.insert(QStringLiteral("uri"), name);
    }
    QJsonObject node = spec.node;
    node.insert(QStringLiteral("mesh"), 0);
    QJsonObject doc;
    doc.insert(QStringLiteral("asset"), QJsonObject{{QStringLiteral("version"), QStringLiteral("2.0")}});
    doc.insert(QStringLiteral("scene"), 0);
    doc.insert(QStringLiteral("scenes"), QJsonArray{QJsonObject{{QStringLiteral("nodes"), QJsonArray{0}}}});
    doc.insert(QStringLiteral("nodes"), QJsonArray{node});
    doc.insert(QStringLiteral("meshes"), QJsonArray{QJsonObject{{QStringLiteral("primitives"), primitives}}});
    if (!spec.materials.isEmpty())
        doc.insert(QStringLiteral("materials"), spec.materials);
    if (!images.isEmpty()) {
        doc.insert(QStringLiteral("images"), images);
        doc.insert(QStringLiteral("textures"), textures);
    }
    doc.insert(QStringLiteral("accessors"), accessors);
    doc.insert(QStringLiteral("bufferViews"), views);
    doc.insert(QStringLiteral("buffers"), QJsonArray{buffer});
    if (!spec.required.isEmpty()) {
        doc.insert(QStringLiteral("extensionsRequired"), QJsonArray::fromStringList(spec.required));
        doc.insert(QStringLiteral("extensionsUsed"), QJsonArray::fromStringList(spec.required));
    }
    QByteArray json = QJsonDocument(doc).toJson(QJsonDocument::Compact);
    if (form != Form::Glb)
        return writeBytes(path, json);
    pad4(json, ' ');
    QByteArray glb;
    auto u32 = [&](quint32 value) { glb.append(reinterpret_cast<const char *>(&value), 4); };
    glb.append("glTF", 4);
    u32(2);
    u32(quint32(12 + 8 + json.size() + 8 + bin.size()));
    u32(quint32(json.size()));
    glb.append("JSON", 4);
    glb += json;
    u32(quint32(bin.size()));
    glb.append("BIN\0", 4);
    glb += bin;
    return writeBytes(path, glb);
}

struct ObjMaterial
{
    QString name;
    QColor colour;
    QString map; // a picture file beside the .mtl, or empty
};

// Each part as ONE face of however many corners it has (a square is one four-cornered face: the reader
// must cut it in two), with its own v / vt / vn lines; `vt` written the OBJ way (v from the bottom).
bool writeObj(const QString &path, const QVector<MeshPart> &parts, const QVector<ObjMaterial> &materials, bool withMtl)
{
    const QString baseName = QFileInfo(path).completeBaseName();
    QByteArray obj;
    if (withMtl)
        obj += "mtllib " + baseName.toUtf8() + ".mtl\n";
    int firstP = 1, firstT = 1, firstN = 1;
    for (const MeshPart &part : parts) {
        for (const QVector3D &q : part.positions)
            obj += QStringLiteral("v %1 %2 %3\n").arg(q.x()).arg(q.y()).arg(q.z()).toLatin1();
        for (const QVector2D &q : part.uvs)
            obj += QStringLiteral("vt %1 %2\n").arg(q.x()).arg(1.0f - q.y()).toLatin1();
        for (const QVector3D &q : part.normals)
            obj += QStringLiteral("vn %1 %2 %3\n").arg(q.x()).arg(q.y()).arg(q.z()).toLatin1();
        if (part.material >= 0 && part.material < materials.size())
            obj += "usemtl " + materials.at(part.material).name.toUtf8() + "\n";
        obj += "f";
        for (int i = 0; i < part.positions.size(); ++i) {
            obj += " " + QByteArray::number(firstP + i);
            if (!part.uvs.isEmpty() || !part.normals.isEmpty())
                obj += "/";
            if (!part.uvs.isEmpty())
                obj += QByteArray::number(firstT + i);
            if (!part.normals.isEmpty())
                obj += "/" + QByteArray::number(firstN + i);
        }
        obj += "\n";
        firstP += int(part.positions.size());
        firstT += int(part.uvs.size());
        firstN += int(part.normals.size());
    }
    if (!writeBytes(path, obj))
        return false;
    if (!withMtl)
        return true;
    QByteArray mtl;
    for (const ObjMaterial &m : materials) {
        mtl += "newmtl " + m.name.toUtf8() + "\n";
        mtl += QStringLiteral("Kd %1 %2 %3\n").arg(m.colour.redF()).arg(m.colour.greenF()).arg(m.colour.blueF()).toLatin1();
        if (!m.map.isEmpty())
            mtl += "map_Kd " + m.map.toUtf8() + "\n";
    }
    return writeBytes(QFileInfo(path).absolutePath() + QLatin1Char('/') + baseName + QStringLiteral(".mtl"), mtl);
}

// ---- reading pictures back -----------------------------------------------------------------------------

QColor pixelAt(const QImage &image, const QPointF &p)
{
    if (image.isNull())
        return QColor(1, 2, 3, 4); // no colour a check asks for
    return image.pixelColor(qBound(0, int(std::floor(p.x())), image.width() - 1),
                            qBound(0, int(std::floor(p.y())), image.height() - 1));
}

bool closeTo(const QColor &a, const QColor &b, int tolerance = 2)
{
    return qAbs(a.red() - b.red()) <= tolerance && qAbs(a.green() - b.green()) <= tolerance
        && qAbs(a.blue() - b.blue()) <= tolerance && qAbs(a.alpha() - b.alpha()) <= tolerance;
}

QString hex(const QColor &c)
{
    return c.name(QColor::HexArgb);
}

QColor lit(const QColor &base, float light)
{
    return QColor(qRound(base.red() * light), qRound(base.green() * light), qRound(base.blue() * light));
}

// The box around the pixels more than half solid, and how many there are.
struct Covered
{
    QRect box;
    int count = 0;
};
Covered coveredOf(const QImage &image)
{
    Covered c;
    int x0 = image.width(), y0 = image.height(), x1 = -1, y1 = -1;
    for (int y = 0; y < image.height(); ++y) {
        const uchar *row = image.constScanLine(y);
        for (int x = 0; x < image.width(); ++x)
            if (row[x * 4 + 3] > 127) {
                ++c.count;
                x0 = qMin(x0, x);
                x1 = qMax(x1, x);
                y0 = qMin(y0, y);
                y1 = qMax(y1, y);
            }
    }
    if (c.count > 0)
        c.box = QRect(QPoint(x0, y0), QPoint(x1, y1));
    return c;
}

QString text(const QVector3D &v)
{
    return QStringLiteral("(%1, %2, %3)").arg(v.x(), 0, 'f', 3).arg(v.y(), 0, 'f', 3).arg(v.z(), 0, 'f', 3);
}

QVector3D normalOf(const sanko3d::Vertex &v)
{
    return QVector3D(v.nx, v.ny, v.nz);
}

QVector3D positionOf(const sanko3d::Vertex &v)
{
    return QVector3D(v.px, v.py, v.pz);
}

// Every corner's normal within a hair of `want`.
bool normalsAre(const Model &model, const QVector3D &want, QString *seen)
{
    bool all = !model.vertices.isEmpty();
    for (const sanko3d::Vertex &v : model.vertices)
        all = all && QVector3D::dotProduct(normalOf(v), want.normalized()) > 0.9999f;
    if (seen && !model.vertices.isEmpty())
        *seen = text(normalOf(model.vertices.first()));
    return all;
}

// Every triangle winds anticlockwise seen from the side its corners' normals point to.
bool windsOutward(const Model &model)
{
    bool all = model.indices.size() >= 3;
    for (qsizetype t = 0; t + 2 < model.indices.size(); t += 3) {
        const sanko3d::Vertex &a = model.vertices.at(model.indices.at(t)), &b = model.vertices.at(model.indices.at(t + 1)),
                              &c = model.vertices.at(model.indices.at(t + 2));
        const QVector3D face = QVector3D::crossProduct(positionOf(b) - positionOf(a), positionOf(c) - positionOf(a));
        all = all && QVector3D::dotProduct(face, normalOf(a)) > 0.0f;
    }
    return all;
}

QString colourList(const QVector<QColor> &colours)
{
    QStringList list;
    for (const QColor &c : colours)
        list << hex(c);
    return list.join(QLatin1Char(' '));
}

} // namespace

void runModel3DChecks(const QString &scratch, const Model3DCheck &check)
{
    const QString dir = scratch + QStringLiteral("/m3");
    QDir(dir).removeRecursively();
    QDir().mkpath(dir);
    const QSize size(400, 300);
    auto flat = [](float orbit, float tilt) { // no sun: every surface shows its own colour
        View v;
        v.orbitDeg = orbit;
        v.tiltDeg = tilt;
        v.ambient = 1.0f;
        return v;
    };
    auto read = [](const QString &path, QString *error = nullptr) {
        Model m;
        QString why;
        if (!sanko3d::readModel(path, &m, &why))
            m = Model();
        if (error)
            *error = why;
        return m;
    };
    auto counts = [](const Model &m) {
        return QStringLiteral("%1 %2 triangles, %3 corners, %4 parts, %5 materials, box %6 .. %7, %8 notes")
            .arg(m.format)
            .arg(m.triangleCount())
            .arg(m.vertices.size())
            .arg(m.parts.size())
            .arg(m.materials.size())
            .arg(text(m.boundsMin), text(m.boundsMax))
            .arg(m.notes.size());
    };
    const QString cubeCounts = QStringLiteral("12 triangles, 24 corners, 6 parts, 6 materials, box (-0.500, -0.500, "
                                              "-0.500) .. (0.500, 0.500, 0.500), 0 notes");
    const Spec cube = cubeSpec();
    QVector<ObjMaterial> cubeMtl;
    QVector<MeshPart> cubeFaces;
    for (int i = 0; i < 6; ++i) {
        cubeMtl << ObjMaterial{QStringLiteral("face%1").arg(i), kFaces[i].colour, QString()};
        cubeFaces << cube.parts.at(i);
    }

    // (m3a) THE THREE FORMS OF glTF.
    const QString cubeGltf = dir + QStringLiteral("/cube.gltf"), cubeGlb = dir + QStringLiteral("/cube.glb");
    // A folder named in Cyrillic and Japanese: the .bin beside the .gltf is opened through QFile.
    const QString farDir = dir + QStringLiteral("/") + QString::fromUtf8("\xD0\xBC\xD0\xBE\xD0\xB4\xD0\xB5\xD0\xBB\xD1\x8C "
                                                                           "\xE9\x83\xA8\xE5\xB1\x8B");
    const QString cubeWithBin = farDir + QStringLiteral("/cube.gltf");
    const bool wrote = writeGltf(cubeGltf, cube, Form::Embedded) && writeGltf(cubeGlb, cube, Form::Glb)
        && writeGltf(cubeWithBin, cube, Form::WithBin);
    {
        const Model a = read(cubeGltf), b = read(cubeGlb), c = read(cubeWithBin);
        check(QStringLiteral("(m3a) A glTF MODEL IS READ IN ITS THREE FORMS: a cube with a colour to each face - as a "
                             ".gltf with its data inside it, as a .glb, and as a .gltf with its .bin beside it in a "
                             "folder named in Cyrillic and Japanese - each 12 triangles, 24 corners, 6 parts, the box one "
                             "unit wide around the middle, nothing left out"),
              wrote && counts(a) == QStringLiteral("glTF ") + cubeCounts && counts(b) == QStringLiteral("GLB ") + cubeCounts
                  && counts(c) == QStringLiteral("glTF ") + cubeCounts && a.id != 0 && a.id != b.id,
              QStringLiteral("wrote %1; '%2' | '%3' | '%4'").arg(wrote).arg(counts(a), counts(b), counts(c)));
        QString why;
        const bool gone = QFile::remove(farDir + QStringLiteral("/cube.bin"));
        const Model d = read(cubeWithBin, &why);
        check(QStringLiteral("(m3a) control: with its .bin taken away the same .gltf is not read, and the reason says a "
                             "file beside it is not there"),
              gone && d.indices.isEmpty() && why.contains(QLatin1String("is not there")), why);
    }

    // (m3b) OBJ WITH ITS .mtl.
    const QString cubeObj = dir + QStringLiteral("/cube.obj");
    {
        const bool wroteObj = writeObj(cubeObj, cubeFaces, cubeMtl, true);
        const Model m = read(cubeObj);
        bool colours = m.materials.size() == 6, bothSides = m.materials.size() == 6;
        for (int i = 0; i < m.materials.size() && i < 6; ++i) {
            const QVector4D b = m.materials.at(i).base;
            colours = colours && closeTo(QColor::fromRgbF(b.x(), b.y(), b.z()), kFaces[i].colour, 1);
            bothSides = bothSides && m.materials.at(i).doubleSided;
        }
        check(QStringLiteral("(m3b) AN OBJ MODEL IS READ WITH ITS .mtl: the same cube, each face one four-cornered face "
                             "- cut into 12 triangles, 24 corners, 6 parts in the .mtl's six colours, every material "
                             "drawn from both sides"),
              wroteObj && counts(m) == QStringLiteral("OBJ ") + cubeCounts && colours && bothSides,
              QStringLiteral("'%1'; colours %2, both sides %3").arg(counts(m)).arg(colours).arg(bothSides));
        const QString bare = dir + QStringLiteral("/bare/cube.obj");
        const bool wroteBare = writeObj(bare, cubeFaces, cubeMtl, false);
        const Model n = read(bare);
        check(QStringLiteral("(m3b) control: the same OBJ with no .mtl is still read - one grey material - and says no "
                             ".mtl file was found beside it"),
              wroteBare && n.triangleCount() == 12 && n.materials.size() == 1
                  && n.notes.join(QLatin1Char('|')).contains(QLatin1String("No .mtl file")),
              QStringLiteral("'%1'; notes '%2'").arg(counts(n), n.notes.join(QLatin1Char('|'))));
    }

    // (m3c) WHAT IS REFUSED, AND WHY.
    {
        QStringList whys;
        bool refused = true;
        for (const QString &need : {QStringLiteral("KHR_draco_mesh_compression"), QStringLiteral("EXT_meshopt_compression"),
                                    QStringLiteral("KHR_texture_basisu")}) {
            Spec s = cube;
            s.required << need;
            const QString path = dir + QStringLiteral("/needs_") + need + QStringLiteral(".gltf");
            QString why;
            refused = writeGltf(path, s, Form::Embedded) && read(path, &why).indices.isEmpty() && refused;
            whys << why;
        }
        const bool named = whys.size() == 3 && whys.at(0).contains(QLatin1String("Draco"))
            && whys.at(1).contains(QLatin1String("meshopt")) && whys.at(2).contains(QLatin1String("KTX2"));
        QString notGltfWhy, notModelWhy, missingWhy;
        writeBytes(dir + QStringLiteral("/words.glb"), QByteArray("this is not a model"));
        const bool notGltf = read(dir + QStringLiteral("/words.glb"), &notGltfWhy).indices.isEmpty();
        writeBytes(dir + QStringLiteral("/thing.fbx"), QByteArray("Kaydara FBX Binary"));
        const bool notModel = read(dir + QStringLiteral("/thing.fbx"), &notModelWhy).indices.isEmpty();
        const bool missing = read(dir + QStringLiteral("/nothing_here.glb"), &missingWhy).indices.isEmpty();
        check(QStringLiteral("(m3c) WHAT IS REFUSED SAYS WHY: a glTF that needs Draco, one that needs meshopt and one "
                             "that needs KTX2 pictures are not read and each reason names it; a .glb that is not glTF, "
                             "an .fbx file and a file that is not there are refused with their own reasons"),
              refused && named && notGltf && notGltfWhy.contains(QLatin1String("not a glTF file")) && notModel
                  && notModelWhy.contains(QLatin1String("glTF (.glb, .gltf) and OBJ (.obj)")) && missing
                  && missingWhy.contains(QLatin1String("cannot be opened")),
              QStringLiteral("'%1' | '%2' | '%3' | '%4'").arg(whys.join(QStringLiteral("' | '")), notGltfWhy, notModelWhy,
                                                              missingWhy));
        Spec known = cube;
        known.required << QStringLiteral("KHR_mesh_quantization");
        const QString path = dir + QStringLiteral("/needs_known.gltf");
        const bool wroteKnown = writeGltf(path, known, Form::Embedded);
        const Model m = read(path);
        check(QStringLiteral("(m3c) control: the same cube asking only for something SankoTV reads "
                             "(KHR_mesh_quantization) is read as before"),
              wroteKnown && counts(m) == QStringLiteral("glTF ") + cubeCounts, counts(m));
    }

    // ---- from here on, drawn -------------------------------------------------------------------------
    sanko3d::ModelRenderer renderer;
    QString notReady;
    const bool ready = renderer.ready(&notReady);
    check(QStringLiteral("(m3d) THE RENDERER CAN DRAW ON THIS COMPUTER and says what draws (the graphics card and its "
                         "OpenGL version)"),
          ready && !renderer.driver().isEmpty() && renderer.largestSide() >= 4096,
          ready ? QStringLiteral("%1; largest side %2").arg(renderer.driver()).arg(renderer.largestSide()) : notReady);
    auto draw = [&](const Model &model, const View &view, const QSize &pictureSize = QSize(400, 300)) {
        return renderer.draw(model, view, pictureSize);
    };

    // (m3e) WHICH WAY IS WHICH, the same for a glTF and an OBJ.
    {
        struct Seen
        {
            float orbit, tilt;
            int face;
        };
        const Seen views[6] = {{0, 0, 0}, {90, 0, 2}, {-90, 0, 3}, {180, 0, 1}, {0, 90, 4}, {0, -90, 5}};
        const Model fromGltf = read(cubeGlb), fromObj = read(cubeObj);
        bool gltfOk = true, objOk = true, cornersClear = true;
        QVector<QColor> gltfSeen, objSeen;
        for (const Seen &s : views) {
            const QImage a = draw(fromGltf, flat(s.orbit, s.tilt)), b = draw(fromObj, flat(s.orbit, s.tilt));
            const QColor ca = pixelAt(a, QPointF(200, 150)), cb = pixelAt(b, QPointF(200, 150));
            gltfSeen << ca;
            objSeen << cb;
            gltfOk = gltfOk && closeTo(ca, kFaces[s.face].colour, 1);
            objOk = objOk && closeTo(cb, kFaces[s.face].colour, 1);
            cornersClear = cornersClear && pixelAt(a, QPointF(0, 0)).alpha() == 0 && pixelAt(a, QPointF(399, 299)).alpha() == 0
                && a.format() == QImage::Format_RGBA8888_Premultiplied && a.size() == size;
        }
        check(QStringLiteral("(m3e) WHICH WAY IS WHICH: at orbit 0 the picture's centre is the cube's front (+Z, red); "
                             "orbit +90 its right side (+X, green), -90 its left (magenta), 180 its back (cyan); tilt "
                             "+90 its top (+Y, blue), -90 its bottom (yellow) - and the picture's corners are "
                             "see-through, the picture the size asked"),
              gltfOk && cornersClear, QStringLiteral("seen %1; corners clear %2").arg(colourList(gltfSeen)).arg(cornersClear));
        check(QStringLiteral("(m3e) ...and the OBJ of the same cube shows the same six faces at the same six angles"),
              objOk, QStringLiteral("seen %1").arg(colourList(objSeen)));
    }

    // The pictured square, in its four forms.
    const QString squareGltf = dir + QStringLiteral("/square.gltf"), squareGlb = dir + QStringLiteral("/square.glb");
    const QString squareObj = dir + QStringLiteral("/sq/square.obj");
    const Spec square = picturedSquare();
    const bool wroteSquares = writeGltf(squareGltf, square, Form::Embedded) && writeGltf(squareGlb, square, Form::Glb)
        && writeBytes(dir + QStringLiteral("/sq/four.png"), square.pictures.first())
        && writeObj(squareObj, square.parts, {ObjMaterial{QStringLiteral("pictured"), QColor(255, 255, 255),
                                                          QStringLiteral("four.png")}}, true);
    // Where the square's four quarters' middles land in a picture (top left, top right, bottom left,
    // bottom right), worked out by the engine's own maths.
    auto quarters = [&](const Model &m, const View &v) {
        return QVector<QPointF>{sanko3d::pictureOf(m, v, size, QVector3D(-0.5f, 0.5f, 0)),
                                sanko3d::pictureOf(m, v, size, QVector3D(0.5f, 0.5f, 0)),
                                sanko3d::pictureOf(m, v, size, QVector3D(-0.5f, -0.5f, 0)),
                                sanko3d::pictureOf(m, v, size, QVector3D(0.5f, -0.5f, 0))};
    };
    auto fourOf = [&](const Model &m, const View &v, const QVector<QPointF> &at) {
        const QImage image = draw(m, v);
        QVector<QColor> seen;
        for (const QPointF &p : at)
            seen << pixelAt(image, p);
        return seen;
    };
    auto sameFour = [](const QVector<QColor> &seen, const QVector<QColor> &want) {
        bool all = seen.size() == want.size();
        for (int i = 0; all && i < want.size(); ++i)
            all = closeTo(seen.at(i), want.at(i), 2);
        return all;
    };
    const QVector<QColor> upright{QColor(255, 0, 0), QColor(0, 255, 0), QColor(0, 0, 255), QColor(255, 255, 255)};

    // (m3f) THE PICTURE ON A SURFACE.
    {
        const Model a = read(squareGltf), b = read(squareGlb), c = read(squareObj);
        const View v = flat(0, 0);
        const QVector<QPointF> at = quarters(a, v);
        const QVector<QColor> sa = fourOf(a, v, at), sb = fourOf(b, v, at), sc = fourOf(c, v, at);
        check(QStringLiteral("(m3f) A MATERIAL'S PICTURE SITS THE RIGHT WAY UP: a square with a four-coloured picture - "
                             "red top left, green top right, blue bottom left, white bottom right - shows them so from "
                             "a .gltf (the picture a file beside it) and from a .glb (the picture inside it)"),
              wroteSquares && a.textures.size() == 1 && b.textures.size() == 1 && sameFour(sa, upright) && sameFour(sb, upright),
              QStringLiteral(".gltf %1 | .glb %2").arg(colourList(sa), colourList(sb)));
        check(QStringLiteral("(m3f) ...and from an OBJ, whose picture coordinates count from the bottom: the same four "
                             "colours in the same four places"),
              c.textures.size() == 1 && sameFour(sc, upright), colourList(sc));
        Spec plain;
        plain.parts << quad(QVector3D(0, 0, 0), QVector3D(2, 0, 0), QVector3D(0, 2, 0), 0, true, true);
        plain.materials.append(material(QStringLiteral("plain"), QColor(255, 255, 255)));
        const QString plainPath = dir + QStringLiteral("/plain.gltf");
        writeGltf(plainPath, plain, Form::Embedded);
        const QVector<QColor> sp = fourOf(read(plainPath), v, at);
        const QVector<QColor> white{QColor(255, 255, 255), QColor(255, 255, 255), QColor(255, 255, 255), QColor(255, 255, 255)};
        check(QStringLiteral("(m3f) control: the same square with no picture is white in all four places"),
              sameFour(sp, white), colourList(sp));
        const QString tintedPath = dir + QStringLiteral("/tinted.gltf");
        writeGltf(tintedPath, picturedSquare(QColor(128, 255, 255)), Form::Embedded);
        const QVector<QColor> st = fourOf(read(tintedPath), v, at);
        const QVector<QColor> tinted{QColor(128, 0, 0), QColor(0, 255, 0), QColor(0, 0, 255), QColor(128, 255, 255)};
        check(QStringLiteral("(m3f) THE BASE COLOUR TINTS THE PICTURE: with a base colour of half red the picture's red "
                             "and white quarters have half their red, its green and blue quarters are as they were"),
              sameFour(st, tinted), colourList(st));
        View rolled = v;
        rolled.rollDeg = 90.0f;
        const QVector<QColor> sr = fourOf(a, rolled, at);
        const QVector<QColor> turned{QColor(0, 255, 0), QColor(255, 255, 255), QColor(255, 0, 0), QColor(0, 0, 255)};
        check(QStringLiteral("(m3f) ROLL TURNS THE PICTURE ANTICLOCKWISE: at roll +90 the red quarter (top left) is at "
                             "the bottom left, green at the top left, white top right, blue bottom right"),
              sameFour(sr, turned), colourList(sr));
    }

    // (m3g) WHERE AND HOW BIG: the lens and the distance.
    {
        const Model m = read(squareGltf);
        const View v = flat(0, 0);
        const Covered seen = coveredOf(draw(m, v));
        const QPointF topLeft = sanko3d::pictureOf(m, v, size, QVector3D(-1, 1, 0)),
                      bottomRight = sanko3d::pictureOf(m, v, size, QVector3D(1, -1, 0));
        const bool placed = qAbs(seen.box.left() - topLeft.x()) <= 1.5 && qAbs(seen.box.top() - topLeft.y()) <= 1.5
            && qAbs(seen.box.right() + 1 - bottomRight.x()) <= 1.5 && qAbs(seen.box.bottom() + 1 - bottomRight.y()) <= 1.5;
        View longLens = v, twiceAway = v;
        longLens.distance = twiceAway.distance = sanko3d::fittedDistance(m, v, size);
        longLens.lensMm = 70.0f;
        twiceAway.distance *= 2.0f;
        const Covered zoomed = coveredOf(draw(m, longLens)), halved = coveredOf(draw(m, twiceAway));
        const double zoomRatio = seen.box.width() > 0 ? double(zoomed.box.width()) / seen.box.width() : 0;
        const double farRatio = seen.box.width() > 0 ? double(halved.box.width()) / seen.box.width() : 0;
        check(QStringLiteral("(m3g) WHERE AND HOW BIG: the square's edges in the picture are where the engine's own "
                             "maths puts its corners, to 1.5 px; a 70 mm lens at the same distance shows it twice as "
                             "wide as a 35 mm one; twice the distance shows it half as wide"),
              placed && qAbs(zoomRatio - 2.0) <= 0.03 && qAbs(farRatio - 0.5) <= 0.03,
              QStringLiteral("box %1,%2 %3x%4 (want %5,%6 to %7,%8); 70 mm x%9; twice as far x%10")
                  .arg(seen.box.left()).arg(seen.box.top()).arg(seen.box.width()).arg(seen.box.height())
                  .arg(topLeft.x(), 0, 'f', 1).arg(topLeft.y(), 0, 'f', 1).arg(bottomRight.x(), 0, 'f', 1)
                  .arg(bottomRight.y(), 0, 'f', 1).arg(zoomRatio, 0, 'f', 3).arg(farRatio, 0, 'f', 3));
        const Model cubeModel = read(cubeGlb);
        const QImage fitted = draw(cubeModel, flat(30, 20));
        const Covered whole = coveredOf(fitted);
        bool edgeClear = !fitted.isNull();
        for (int x = 0; edgeClear && x < fitted.width(); ++x)
            edgeClear = qAlpha(fitted.pixel(x, 0)) == 0 && qAlpha(fitted.pixel(x, fitted.height() - 1)) == 0;
        for (int y = 0; edgeClear && y < fitted.height(); ++y)
            edgeClear = qAlpha(fitted.pixel(0, y)) == 0 && qAlpha(fitted.pixel(fitted.width() - 1, y)) == 0;
        check(QStringLiteral("(m3g) FITTED (distance 0): the whole cube, turned, is inside the picture - nothing of it "
                             "on the picture's edge - and takes more than 40 % of its height"),
              edgeClear && whole.box.height() > 0.4 * size.height(),
              QStringLiteral("edge clear %1; %2 px high of %3").arg(edgeClear).arg(whole.box.height()).arg(size.height()));
    }

    // (m3h) THE LIGHT: one sun and the even light.
    {
        const Model m = read(cubeGlb);
        View v;
        v.orbitDeg = 45.0f; // the front (+Z) on the left, the right side (+X) on the right
        v.ambient = 0.35f;
        const QVector3D frontMiddle(0, 0, 0.5f), rightMiddle(0.5f, 0, 0);
        auto two = [&](const QVector3D &sun, float ambient) {
            View w = v;
            w.sun = sun;
            w.ambient = ambient;
            const QImage image = draw(m, w);
            return QVector<QColor>{pixelAt(image, sanko3d::pictureOf(m, w, size, frontMiddle)),
                                   pixelAt(image, sanko3d::pictureOf(m, w, size, rightMiddle))};
        };
        auto want = [&](const QVector3D &sun, float ambient) {
            View w = v;
            w.sun = sun;
            w.ambient = ambient;
            return QVector<QColor>{lit(kFaces[0].colour, sanko3d::lightOn(w, kFaces[0].n)),
                                   lit(kFaces[2].colour, sanko3d::lightOn(w, kFaces[2].n))};
        };
        const QVector3D fromFront(0, 0, 1), fromAbove(0, 1, 0);
        const QVector<QColor> a = two(fromFront, 0.35f), b = two(fromAbove, 0.35f), c = two(View().sun, 0.35f);
        check(QStringLiteral("(m3h) ONE SUN AND THE EVEN LIGHT: with the sun square on the cube's front, the front is "
                             "its full red and the right side has the even light alone (35 % of its green: #005900); "
                             "with the sun overhead both have the even light alone; with SankoTV's own sun the front "
                             "is brighter than the side - each the sum the engine's lightOn() gives, to 2 levels"),
              sameFour(a, want(fromFront, 0.35f)) && sameFour(b, want(fromAbove, 0.35f)) && sameFour(c, want(View().sun, 0.35f))
                  && closeTo(a.at(0), QColor(255, 0, 0)) && closeTo(a.at(1), QColor(0, 89, 0)) && closeTo(b.at(0), QColor(89, 0, 0))
                  && c.at(0).red() > 150 && c.at(0).red() < 180,
              QStringLiteral("sun in front %1 (want %2); overhead %3 (want %4); own sun %5 (want %6)")
                  .arg(colourList(a), colourList(want(fromFront, 0.35f)), colourList(b), colourList(want(fromAbove, 0.35f)),
                       colourList(c), colourList(want(View().sun, 0.35f))));
        const QVector<QColor> even = two(fromAbove, 1.0f);
        check(QStringLiteral("(m3h) control: with the even light at 100 % the same two faces are their own red and green, "
                             "wherever the sun is"),
              closeTo(even.at(0), QColor(255, 0, 0), 1) && closeTo(even.at(1), QColor(0, 255, 0), 1), colourList(even));
    }

    // (m3i) THE NEARER SURFACE HIDES THE FARTHER, whatever order they come in.
    {
        Spec s;
        s.parts << quad(QVector3D(0, 0, 0.5f), QVector3D(1, 0, 0), QVector3D(0, 1, 0), 0);  // near, small, drawn FIRST
        s.parts << quad(QVector3D(0, 0, -0.5f), QVector3D(3, 0, 0), QVector3D(0, 3, 0), 1); // far, large, drawn after
        s.materials.append(material(QStringLiteral("near red"), QColor(255, 0, 0)));
        s.materials.append(material(QStringLiteral("far blue"), QColor(0, 0, 255)));
        const QString path = dir + QStringLiteral("/depth.gltf");
        writeGltf(path, s, Form::Embedded);
        const Model m = read(path);
        const View v = flat(0, 0);
        const QImage image = draw(m, v);
        const QColor middle = pixelAt(image, QPointF(200, 150));
        const QColor beside = pixelAt(image, sanko3d::pictureOf(m, v, size, QVector3D(1.2f, 0, -0.5f)));
        check(QStringLiteral("(m3i) THE NEARER SURFACE HIDES THE FARTHER: a small red square in front of a large blue "
                             "one, the red drawn first and the blue after it - the picture's centre is red, beside the "
                             "red it is blue"),
              m.parts.size() == 2 && closeTo(middle, QColor(255, 0, 0), 1) && closeTo(beside, QColor(0, 0, 255), 1),
              QStringLiteral("centre %1, beside %2; parts %3").arg(hex(middle), hex(beside)).arg(m.parts.size()));
        Spec farOnly;
        farOnly.parts << s.parts.at(1);
        farOnly.parts[0].material = 0;
        farOnly.materials.append(material(QStringLiteral("far blue"), QColor(0, 0, 255)));
        const QString farPath = dir + QStringLiteral("/depth_far.gltf");
        writeGltf(farPath, farOnly, Form::Embedded);
        const QColor alone = pixelAt(draw(read(farPath), v), QPointF(200, 150));
        check(QStringLiteral("(m3i) control: with the red square left out the picture's centre is the blue one"),
              closeTo(alone, QColor(0, 0, 255), 1), hex(alone));
    }

    // (m3j) A PART'S PLACE, TURN AND SCALE ARE WORKED IN - its normals too.
    {
        // A roof at 45 degrees (it looks along (1, 1, 0)), stretched three times upward by its node: the
        // surface is steeper then, so its normal leans the other way - (1, 1/3, 0) - not (1, 3, 0).
        Spec roof;
        roof.parts << quad(QVector3D(0, 0, 0), QVector3D(1, -1, 0).normalized(), QVector3D(0, 0, -1), 0);
        roof.materials.append(material(QStringLiteral("roof"), QColor(200, 100, 50)));
        const QString plainPath = dir + QStringLiteral("/roof.gltf"), tallPath = dir + QStringLiteral("/roof_tall.gltf");
        writeGltf(plainPath, roof, Form::Embedded);
        Spec tall = roof;
        tall.node.insert(QStringLiteral("scale"), QJsonArray{1.0, 3.0, 1.0});
        tall.node.insert(QStringLiteral("translation"), QJsonArray{5.0, 0.0, 0.0});
        writeGltf(tallPath, tall, Form::Embedded);
        const Model a = read(plainPath), b = read(tallPath);
        QString seenA, seenB;
        const bool plainOk = normalsAre(a, QVector3D(1, 1, 0), &seenA);
        const bool tallOk = normalsAre(b, QVector3D(1, 1.0f / 3.0f, 0), &seenB);
        const bool placed = qAbs(b.centre().x() - 5.0f) < 1e-4f
            && qAbs((b.boundsMax.y() - b.boundsMin.y()) - 3.0f * (a.boundsMax.y() - a.boundsMin.y())) < 1e-4f;
        check(QStringLiteral("(m3j) A PART'S PLACE AND SCALE ARE WORKED IN, ITS NORMALS TOO: a roof at 45 degrees "
                             "stretched three times upward and moved 5 along by its node is three times as high, 5 "
                             "along, and its normals lean to (1, 1/3, 0) - square to the steeper roof - and its "
                             "triangles still wind outward"),
              tallOk && placed && windsOutward(b),
              QStringLiteral("normal %1 (want (0.949, 0.316, 0.000)); centre x %2; winds outward %3")
                  .arg(seenB).arg(b.centre().x()).arg(windsOutward(b)));
        check(QStringLiteral("(m3j) control: the same roof with no scale has its normals as written, (1, 1, 0)"),
              plainOk && windsOutward(a), seenA);
        // Mirrored by its node (x scaled by -1), and turned a quarter by its node (about Y: the front faces +X).
        Spec front;
        front.parts << quad(QVector3D(0.3f, 0, 0), QVector3D(1, 0, 0), QVector3D(0, 1, 0), 0);
        front.materials.append(material(QStringLiteral("one side"), QColor(40, 200, 120)));
        Spec mirrored = front, turned = front;
        mirrored.node.insert(QStringLiteral("scale"), QJsonArray{-1.0, 1.0, 1.0});
        turned.node.insert(QStringLiteral("rotation"), QJsonArray{0.0, 0.70710678, 0.0, 0.70710678});
        const QString mirrorPath = dir + QStringLiteral("/mirrored.gltf"), turnPath = dir + QStringLiteral("/turned.gltf");
        writeGltf(mirrorPath, mirrored, Form::Embedded);
        writeGltf(turnPath, turned, Form::Embedded);
        const Model c = read(mirrorPath), d = read(turnPath);
        QString seenC, seenD;
        const bool mirrorNormal = normalsAre(c, QVector3D(0, 0, 1), &seenC);
        const bool turnNormal = normalsAre(d, QVector3D(1, 0, 0), &seenD);
        const QColor mirrorSeen = pixelAt(draw(c, flat(0, 0)), QPointF(200, 150));
        const QColor turnSeen = pixelAt(draw(d, flat(90, 0)), QPointF(200, 150));
        const QColor turnFromFront = pixelAt(draw(d, flat(-90, 0)), QPointF(200, 150));
        check(QStringLiteral("(m3j) MIRRORED AND TURNED PARTS: a one-sided square mirrored by its node (now around x = "
                             "-0.3) still looks along +Z, its triangles wind outward and it is drawn seen from the "
                             "front; turned a quarter by its node it looks along +X: drawn from orbit +90, not from "
                             "orbit -90 (its back, not drawn)"),
              mirrorNormal && windsOutward(c) && qAbs(c.centre().x() + 0.3f) < 1e-4f && closeTo(mirrorSeen, QColor(40, 200, 120), 1)
                  && turnNormal && windsOutward(d) && closeTo(turnSeen, QColor(40, 200, 120), 1) && turnFromFront.alpha() == 0,
              QStringLiteral("mirrored: normal %1, centre x %2, winds outward %3, seen %4; turned: normal %5, seen %6, "
                             "from behind %7")
                  .arg(seenC).arg(c.centre().x()).arg(windsOutward(c)).arg(hex(mirrorSeen), seenD, hex(turnSeen),
                                                                             hex(turnFromFront)));
    }

    // (m3k) ONE SIDE, BOTH SIDES.
    {
        Spec one;
        one.parts << quad(QVector3D(0, 0, 0), QVector3D(2, 0, 0), QVector3D(0, 2, 0), 0);
        one.materials.append(material(QStringLiteral("one side"), QColor(200, 160, 40)));
        Spec both = one;
        both.materials = QJsonArray{material(QStringLiteral("both sides"), QColor(200, 160, 40), -1, true)};
        const QString onePath = dir + QStringLiteral("/oneside.gltf"), bothPath = dir + QStringLiteral("/bothsides.gltf");
        const QString objPath = dir + QStringLiteral("/sides/oneside.obj");
        writeGltf(onePath, one, Form::Embedded);
        writeGltf(bothPath, both, Form::Embedded);
        writeObj(objPath, one.parts, {ObjMaterial{QStringLiteral("m"), QColor(200, 160, 40), QString()}}, true);
        const Model a = read(onePath), b = read(bothPath), c = read(objPath);
        View behind;
        behind.orbitDeg = 180.0f;
        behind.ambient = 0.35f;
        behind.sun = QVector3D(0, 0, -1); // shining on the square's back
        View front = behind;
        front.orbitDeg = 0.0f;
        const QColor oneBehind = pixelAt(draw(a, behind), QPointF(200, 150));
        const QColor bothBehind = pixelAt(draw(b, behind), QPointF(200, 150));
        const QColor bothFront = pixelAt(draw(b, front), QPointF(200, 150));
        const QColor objBehind = pixelAt(draw(c, behind), QPointF(200, 150));
        const QColor full(200, 160, 40), dim = lit(full, 0.35f);
        check(QStringLiteral("(m3k) ONE SIDE, BOTH SIDES: seen from behind, a glTF square of a one-sided material is "
                             "not drawn; of a double-sided one it is, lit as the side that faces the eye - full colour "
                             "with the sun on its back, and from the front (the sun behind it) the even light alone; "
                             "an OBJ's square is drawn from behind too"),
              oneBehind.alpha() == 0 && closeTo(bothBehind, full) && closeTo(bothFront, dim) && closeTo(objBehind, full)
                  && !a.materials.value(0).doubleSided && b.materials.value(0).doubleSided,
              QStringLiteral("one-sided from behind %1; double-sided from behind %2 (want %3), from the front %4 (want "
                             "%5); OBJ from behind %6")
                  .arg(hex(oneBehind), hex(bothBehind), hex(full), hex(bothFront), hex(dim), hex(objBehind)));
        const QColor oneFront = pixelAt(draw(a, flat(0, 0)), QPointF(200, 150));
        check(QStringLiteral("(m3k) control: the one-sided square is drawn seen from the front"),
              closeTo(oneFront, full, 1), hex(oneFront));
    }

    // (m3l) CUT-OUT MATERIALS.
    {
        const QString maskPath = dir + QStringLiteral("/mask.gltf"), blendPath = dir + QStringLiteral("/blend.gltf"),
                      solidPath = dir + QStringLiteral("/solid.gltf");
        writeGltf(maskPath, picturedSquare(QColor(255, 255, 255), halfGonePicture(), QStringLiteral("MASK")), Form::Embedded);
        writeGltf(blendPath, picturedSquare(QColor(255, 255, 255), halfGonePicture(), QStringLiteral("BLEND")), Form::Embedded);
        writeGltf(solidPath, picturedSquare(QColor(255, 255, 255), halfGonePicture()), Form::Embedded);
        const Model a = read(maskPath), b = read(blendPath), c = read(solidPath);
        const View v = flat(0, 0);
        const QPointF left = sanko3d::pictureOf(a, v, size, QVector3D(-0.5f, 0, 0)),
                      right = sanko3d::pictureOf(a, v, size, QVector3D(0.5f, 0, 0));
        const QImage ia = draw(a, v), ib = draw(b, v), ic = draw(c, v);
        const QColor orange(255, 128, 0);
        check(QStringLiteral("(m3l) A CUT-OUT MATERIAL: a square whose picture is see-through on its left half and "
                             "orange on its right - as a glTF MASK material its left half is not drawn and its right "
                             "half is orange; a BLEND material is cut out the same way, and the model says so"),
              pixelAt(ia, left).alpha() == 0 && closeTo(pixelAt(ia, right), orange) && pixelAt(ib, left).alpha() == 0
                  && closeTo(pixelAt(ib, right), orange) && a.notes.isEmpty()
                  && b.notes.join(QLatin1Char('|')).contains(QLatin1String("cut out")),
              QStringLiteral("MASK left %1 right %2; BLEND left %3 right %4; notes '%5'")
                  .arg(hex(pixelAt(ia, left)), hex(pixelAt(ia, right)), hex(pixelAt(ib, left)), hex(pixelAt(ib, right)),
                       b.notes.join(QLatin1Char('|'))));
        check(QStringLiteral("(m3l) control: as an ordinary (solid) material the same square's left half IS drawn, in "
                             "the picture's own green"),
              closeTo(pixelAt(ic, left), QColor(0, 255, 0)) && closeTo(pixelAt(ic, right), orange),
              QStringLiteral("left %1 right %2").arg(hex(pixelAt(ic, left)), hex(pixelAt(ic, right))));
    }

    // (m3m) SMOOTH EDGES, THE PICTURE'S FORM, HALF SIZE, THE SAME PICTURE AGAIN.
    {
        const Model m = read(cubeGlb), other = read(squareGlb);
        const View v = flat(30, 20);
        const QImage full = draw(m, v);
        int partly = 0, overBright = 0;
        for (int y = 0; y < full.height(); ++y) {
            const uchar *row = full.constScanLine(y);
            for (int x = 0; x < full.width(); ++x) {
                const int a = row[x * 4 + 3];
                if (a > 0 && a < 255)
                    ++partly;
                if (row[x * 4] > a || row[x * 4 + 1] > a || row[x * 4 + 2] > a)
                    ++overBright;
            }
        }
        check(QStringLiteral("(m3m) SMOOTH EDGES, AND THE PICTURE'S FORM: the turned cube's outline has pixels that are "
                             "partly solid (the edge is smoothed), and no pixel's colour is over its alpha - the "
                             "premultiplied form a layer's picture is kept in"),
              partly > 20 && overBright == 0 && full.format() == QImage::Format_RGBA8888_Premultiplied,
              QStringLiteral("%1 partly solid pixels; %2 over their alpha").arg(partly).arg(overBright));
        // The smoothing can be set (4 samples a pixel as made; 2; none): fewer cost less graphics memory.
        auto partlySolid = [](const QImage &image) {
            int n = 0;
            for (int y = 0; y < image.height(); ++y) {
                const uchar *row = image.constScanLine(y);
                for (int x = 0; x < image.width(); ++x)
                    if (row[x * 4 + 3] > 0 && row[x * 4 + 3] < 255)
                        ++n;
            }
            return n;
        };
        renderer.setSmoothing(0);
        const QImage rough = draw(m, v);
        const qint64 roughSurfaces = renderer.surfaceBytes();
        renderer.setSmoothing(2);
        const QImage lighter = draw(m, v);
        const qint64 lighterSurfaces = renderer.surfaceBytes();
        renderer.setSmoothing(4);
        const QImage asMade = draw(m, v);
        const qint64 madeSurfaces = renderer.surfaceBytes();
        check(QStringLiteral("(m3m) THE SMOOTHING CAN BE SET: with none, the same picture has no partly solid pixel and "
                             "its drawing surfaces are the smallest; with 2 samples a pixel it has some, and the surfaces "
                             "are between; set back to 4 the picture is the first one, byte for byte"),
              partlySolid(rough) == 0 && partlySolid(lighter) > 20 && asMade == full && rough != full && lighter != full
                  && roughSurfaces < lighterSurfaces && lighterSurfaces < madeSurfaces && renderer.smoothing() == 4,
              QStringLiteral("partly solid: none %1, two %2, four %3; surfaces %4, %5, %6 bytes; back to the first %7")
                  .arg(partlySolid(rough)).arg(partlySolid(lighter)).arg(partly).arg(roughSurfaces).arg(lighterSurfaces)
                  .arg(madeSurfaces).arg(asMade == full));
        const QImage half = draw(m, v, QSize(200, 150));
        const double fullShare = double(coveredOf(full).count) / (400.0 * 300.0),
                     halfShare = double(coveredOf(half).count) / (200.0 * 150.0);
        const QColor fullMiddle = pixelAt(full, QPointF(200, 150)), halfMiddle = pixelAt(half, QPointF(100, 75));
        check(QStringLiteral("(m3m) THE HALF-SIZE PICTURE IS THE SAME PICTURE, SMALLER: 200 x 150 pixels, the cube "
                             "covering the same share of it as of the full one (to 1 % of the picture) and the same "
                             "colour at its centre"),
              half.size() == QSize(200, 150) && fullShare > 0.05 && qAbs(fullShare - halfShare) < 0.01
                  && closeTo(fullMiddle, halfMiddle),
              QStringLiteral("covered %1 % and %2 %; centres %3 and %4")
                  .arg(fullShare * 100, 0, 'f', 2).arg(halfShare * 100, 0, 'f', 2).arg(hex(fullMiddle), hex(halfMiddle)));
        const QImage again = draw(m, v);
        const QImage between = draw(other, flat(0, 0));
        const QImage third = draw(m, v);
        renderer.forget(m.id);
        renderer.rest();
        const QImage fresh = draw(m, v);
        check(QStringLiteral("(m3m) THE SAME MODEL AND ANGLE GIVE THE SAME PICTURE, byte for byte: drawn twice, drawn "
                             "again after another model, and after its copy on the graphics card and the drawing "
                             "surfaces were let go and made again"),
              !full.isNull() && again == full && third == full && fresh == full && !between.isNull() && between != full
                  && renderer.cardBytes(m.id) > 0 && renderer.surfaceBytes() > 0,
              QStringLiteral("again %1, after another %2, after letting go %3; card bytes %4, surfaces %5")
                  .arg(again == full).arg(third == full).arg(fresh == full).arg(renderer.cardBytes(m.id)).arg(renderer.surfaceBytes()));
        const QImage turnedView = draw(m, flat(31, 20));
        check(QStringLiteral("(m3m) control: one degree more of orbit gives another picture"),
              !turnedView.isNull() && turnedView != full, QStringLiteral("differs %1").arg(turnedView != full));
    }

    // (m3n) WHAT THE RENDERER REFUSES.
    {
        const Model m = read(cubeGlb);
        QString tooBig, noSize, noModel;
        const QImage a = renderer.draw(m, flat(0, 0), QSize(renderer.largestSide() + 1, 16), &tooBig);
        const QImage b = renderer.draw(m, flat(0, 0), QSize(0, 300), &noSize);
        const QImage c = renderer.draw(Model(), flat(0, 0), size, &noModel);
        check(QStringLiteral("(m3n) WHAT THE RENDERER REFUSES SAYS WHY: a picture wider than the graphics card draws, a "
                             "picture with no width, and a model with nothing in it give no picture and a reason each"),
              a.isNull() && b.isNull() && c.isNull() && tooBig.contains(QLatin1String("larger than this graphics card"))
                  && noSize.contains(QLatin1String("needs a size")) && noModel.contains(QLatin1String("no surfaces")),
              QStringLiteral("'%1' | '%2' | '%3'").arg(tooBig, noSize, noModel));
        const QImage ok = draw(m, flat(0, 0));
        check(QStringLiteral("(m3n) control: after the refusals the same renderer still draws the cube"),
              closeTo(pixelAt(ok, QPointF(200, 150)), QColor(255, 0, 0), 1), hex(pixelAt(ok, QPointF(200, 150))));
        // Models with no id of their own (0: made by hand, not by a reader) cannot be told apart by it: each
        // must be drawn as itself, never as the copy kept of another.
        Model handCube = read(cubeGlb), handSquare = read(squareGlb);
        handCube.id = 0;
        handSquare.id = 0;
        const QColor first = pixelAt(draw(handCube, flat(0, 0)), QPointF(200, 150));
        const QVector<QColor> second = fourOf(handSquare, flat(0, 0), quarters(handSquare, flat(0, 0)));
        const QColor third = pixelAt(draw(handCube, flat(90, 0)), QPointF(200, 150));
        check(QStringLiteral("(m3n) A MODEL WITH NO ID IS DRAWN AS ITSELF: the cube and the pictured square, both with "
                             "id 0, drawn one after the other - the cube's red front, the square's four colours, the "
                             "cube's green side - and no copy of either is kept on the graphics card"),
              closeTo(first, QColor(255, 0, 0), 1) && sameFour(second, upright) && closeTo(third, QColor(0, 255, 0), 1)
                  && renderer.cardBytes(0) == 0,
              QStringLiteral("cube %1; square %2; cube turned %3; kept %4 bytes").arg(hex(first), colourList(second), hex(third))
                  .arg(renderer.cardBytes(0)));
    }

    // (m3o) NORMALS MADE WHEN THE FILE HAS NONE; ONLY THE BASE COLOUR PICTURE IS READ, ONCE.
    {
        Spec bare;
        bare.parts << quad(QVector3D(0, 0, 0), QVector3D(1, -1, 0).normalized(), QVector3D(0, 0, -1), 0, false);
        bare.materials.append(material(QStringLiteral("bare"), QColor(120, 120, 120)));
        const QString gltfPath = dir + QStringLiteral("/bare.gltf"), objPath = dir + QStringLiteral("/barenormals/bare.obj");
        writeGltf(gltfPath, bare, Form::Embedded);
        writeObj(objPath, bare.parts, {ObjMaterial{QStringLiteral("bare"), QColor(120, 120, 120), QString()}}, true);
        QString seenA, seenB;
        const bool a = normalsAre(read(gltfPath), QVector3D(1, 1, 0), &seenA);
        const bool b = normalsAre(read(objPath), QVector3D(1, 1, 0), &seenB);
        check(QStringLiteral("(m3o) A FILE WITH NO NORMALS GETS THEM: the 45-degree roof written with no normals - as a "
                             "glTF and as an OBJ - is read with every corner's normal square to it, (1, 1, 0)"),
              a && b, QStringLiteral("glTF %1, OBJ %2").arg(seenA, seenB));
        // Two materials that share one base colour picture; the first has a normal picture as well.
        Spec shared = picturedSquare();
        shared.parts << quad(QVector3D(3, 0, 0), QVector3D(2, 0, 0), QVector3D(0, 2, 0), 1, true, true);
        QJsonObject first = shared.materials.at(0).toObject();
        first.insert(QStringLiteral("normalTexture"), QJsonObject{{QStringLiteral("index"), 1}});
        shared.materials.replace(0, first);
        shared.materials.append(material(QStringLiteral("second"), QColor(255, 255, 255), 0));
        shared.pictures << pngOf(halfGonePicture());
        const QString sharedPath = dir + QStringLiteral("/shared.gltf");
        writeGltf(sharedPath, shared, Form::Embedded);
        const Model m = read(sharedPath);
        check(QStringLiteral("(m3o) ONLY THE BASE COLOUR PICTURE IS READ, AND ONCE: two materials that share one base "
                             "colour picture, the first with a normal picture too - one picture is kept (64 x 64), both "
                             "materials use it, and the model says the other pictures are not used"),
              m.textures.size() == 1 && m.textures.value(0).size() == QSize(64, 64) && m.materials.size() == 2
                  && m.materials.at(0).texture == 0 && m.materials.at(1).texture == 0
                  && m.notes.join(QLatin1Char('|')).contains(QLatin1String("other pictures")),
              QStringLiteral("%1 pictures; materials' pictures %2, %3; notes '%4'")
                  .arg(m.textures.size()).arg(m.materials.value(0).texture).arg(m.materials.value(1).texture)
                  .arg(m.notes.join(QLatin1Char('|'))));
    }

    // ---- round 3B (2026-11-29): what the 3D layer needs of the engine ---------------------------------

    // (m3p) THE STAGE AROUND THE FRAME: the view is the frame's; drawPart gives a rectangle of it that may
    // reach past it (a stage with a margin), or lie inside it.
    {
        const Model cubeModel = read(cubeGlb);
        const View turned = flat(30, 20);
        const QSize frame(400, 300);
        const QImage whole = draw(cubeModel, turned, frame);
        // How many pixels of `part` (the frame's rectangle `where` in it) are not the whole picture's.
        auto unlike = [&](const QImage &part, const QPoint &where, const QRect &ofWhole) {
            int n = 0;
            for (int y = 0; y < ofWhole.height(); ++y)
                for (int x = 0; x < ofWhole.width(); ++x) {
                    const QRgb a = part.pixel(where.x() + x, where.y() + y);
                    const QRgb b = whole.pixel(ofWhole.x() + x, ofWhole.y() + y);
                    if (qAbs(qRed(a) - qRed(b)) > 2 || qAbs(qGreen(a) - qGreen(b)) > 2 || qAbs(qBlue(a) - qBlue(b)) > 2
                        || qAbs(qAlpha(a) - qAlpha(b)) > 2)
                        ++n;
                }
            return n;
        };
        const QRect stage(-100, -50, 600, 400); // the frame with 100 px of margin left and right, 50 above and below
        const QImage staged = renderer.drawPart(cubeModel, turned, frame, stage);
        const int stagedUnlike = staged.size() == stage.size() ? unlike(staged, QPoint(100, 50), QRect(QPoint(0, 0), frame)) : -1;
        const Covered wholeCover = coveredOf(whole), stagedCover = coveredOf(staged);
        check(QStringLiteral("(m3p) THE STAGE AROUND THE FRAME: the turned cube drawn for a 400 x 300 frame, and again as "
                             "a stage 100 px wider on each side and 50 px taller above and below - the stage's picture is "
                             "600 x 400, the frame's own pixels in it are the frame's picture (no pixel more than 2 "
                             "levels off), and the cube covers as many pixels in both"),
              staged.size() == QSize(600, 400) && staged.format() == QImage::Format_RGBA8888_Premultiplied
                  && stagedUnlike >= 0 && stagedUnlike <= 8 && wholeCover.count > 1000
                  && qAbs(wholeCover.count - stagedCover.count) <= 8,
              QStringLiteral("stage %1 x %2; %3 pixels unlike; solid pixels: frame %4, stage %5")
                  .arg(staged.width()).arg(staged.height()).arg(stagedUnlike).arg(wholeCover.count).arg(stagedCover.count));
        // Nearer than fitted: the cube's red front is wider than the frame. Its left edge, by the engine's
        // own maths, is left of the frame - in the stage's margin.
        View close = flat(0, 0);
        close.distance = 1.2f;
        const QPointF leftEdge = sanko3d::pictureOf(cubeModel, close, frame, QVector3D(-0.5f, 0.0f, 0.5f));
        const QImage closeFrame = draw(cubeModel, close, frame);
        const QImage closeStage = renderer.drawPart(cubeModel, close, frame, stage);
        const QColor inMargin = pixelAt(closeStage, QPointF(leftEdge.x() + 100 + 4, 200));
        const QColor pastIt = pixelAt(closeStage, QPointF(leftEdge.x() + 100 - 4, 200));
        const QColor frameLeft = pixelAt(closeFrame, QPointF(1, 150));
        check(QStringLiteral("(m3p) WHAT IS OUTSIDE THE FRAME IS IN THE MARGIN: nearer than fitted, the cube's red front "
                             "is wider than the frame (the frame's left edge is red); in the stage's picture its left "
                             "edge is where the maths says, in the margin - red 4 px inside it, nothing 4 px outside"),
              leftEdge.x() < -20 && leftEdge.x() > -96 && closeTo(frameLeft, QColor(255, 0, 0), 1)
                  && closeTo(inMargin, QColor(255, 0, 0), 1) && pastIt.alpha() == 0,
              QStringLiteral("left edge at frame x %1; frame's edge %2; margin inside %3, outside %4 (alpha %5)")
                  .arg(leftEdge.x(), 0, 'f', 1).arg(hex(frameLeft), hex(inMargin), hex(pastIt)).arg(pastIt.alpha()));
        const QRect inside(100, 75, 200, 150);
        const QImage cut = renderer.drawPart(cubeModel, turned, frame, inside);
        const int cutUnlike = cut.size() == inside.size() ? unlike(cut, QPoint(0, 0), inside) : -1;
        check(QStringLiteral("(m3p) control: a part inside the frame (200 x 150 from its middle) is that part of the "
                             "frame's picture, and the frame asked for as its own whole part is the frame's picture "
                             "byte for byte"),
              cutUnlike >= 0 && cutUnlike <= 8 && renderer.drawPart(cubeModel, turned, frame, QRect(QPoint(0, 0), frame)) == whole,
              QStringLiteral("%1 pixels unlike").arg(cutUnlike));
        QString whyNot;
        const QImage none = renderer.drawPart(cubeModel, turned, frame, QRect(0, 0, 0, 10), &whyNot);
        check(QStringLiteral("(m3p) control: a part with no width is refused in words, and nothing is drawn"),
              none.isNull() && !whyNot.isEmpty(), whyNot);

        // (m3r) A MODEL MOVED AND MADE LARGER IN ITS PICTURE (round 3C, 2026-12-01; Figma C3-2 section 4):
        // the same view, drawn through the rectangle of the plain picture that lands on the placed one
        // (placedPart) - so a larger model is drawn larger, at full sharpness, not its pixels enlarged.
        const QRectF all(QPointF(0, 0), QSizeF(frame));
        const QPointF moveBy(60.0, -30.0);
        const QImage moved = renderer.drawPartSized(cubeModel, turned, frame, sanko3d::placedPart(frame, all, moveBy, 1.0), frame);
        // Every pixel of the plain picture, 60 px further right and 30 px higher.
        int movedUnlike = moved.size() == frame ? 0 : -1;
        for (int y = 30; movedUnlike >= 0 && y < frame.height(); ++y)
            for (int x = 0; x < frame.width() - 60; ++x) {
                const QRgb a = moved.pixel(x + 60, y - 30), b = whole.pixel(x, y);
                if (qAbs(qRed(a) - qRed(b)) > 2 || qAbs(qGreen(a) - qGreen(b)) > 2 || qAbs(qBlue(a) - qBlue(b)) > 2
                    || qAbs(qAlpha(a) - qAlpha(b)) > 2)
                    ++movedUnlike;
            }
        check(QStringLiteral("(m3r) A MODEL MOVED IN ITS PICTURE: the turned cube drawn 60 px to the right and 30 px up is "
                             "the plain picture's every pixel, that much further right and up - the same view, nothing "
                             "about the perspective changed - and the cube covers as many pixels"),
              movedUnlike >= 0 && movedUnlike <= 8 && qAbs(coveredOf(moved).count - wholeCover.count) <= 8,
              QStringLiteral("%1 pixels unlike; solid pixels %2 (plain %3)").arg(movedUnlike).arg(coveredOf(moved).count)
                  .arg(wholeCover.count));
        // Half as large again, about the picture's centre, seen from the front: the red face's left edge is
        // where the maths puts it, and it is an edge - red inside, nothing outside - not a blur.
        const View front = flat(0, 0);
        const QImage plainFront = draw(cubeModel, front, frame);
        const QImage larger = renderer.drawPartSized(cubeModel, front, frame, sanko3d::placedPart(frame, all, QPointF(), 1.5), frame);
        const QPointF plainEdge = sanko3d::pictureOf(cubeModel, front, frame, QVector3D(-0.5f, 0.0f, 0.5f));
        const QPointF largerEdge = sanko3d::placedPoint(frame, plainEdge, QPointF(), 1.5);
        const QColor justIn = pixelAt(larger, largerEdge + QPointF(2, 0)), justOut = pixelAt(larger, largerEdge - QPointF(2, 0));
        const double grew = coveredOf(plainFront).count > 0 ? double(coveredOf(larger).count) / coveredOf(plainFront).count : 0.0;
        check(QStringLiteral("(m3r) A MODEL MADE LARGER IS DRAWN LARGER, SHARP: the cube from the front, 1.5 times as large "
                             "about the picture's centre - its red face's left edge is 1.5 times as far from the centre, "
                             "red 2 px inside it and nothing 2 px outside it (an edge as sharp as the plain picture's), "
                             "and the face covers 2.25 times the pixels"),
              larger.size() == frame && qAbs((frame.width() * 0.5 - largerEdge.x()) - 1.5 * (frame.width() * 0.5 - plainEdge.x())) < 0.01
                  && closeTo(justIn, QColor(255, 0, 0), 1) && justOut.alpha() == 0 && qAbs(grew - 2.25) < 0.06,
              QStringLiteral("edge at x %1 (plain %2); 2 px inside %3, 2 px outside alpha %4; covers %5 times the pixels")
                  .arg(largerEdge.x(), 0, 'f', 1).arg(plainEdge.x(), 0, 'f', 1).arg(hex(justIn)).arg(justOut.alpha())
                  .arg(grew, 0, 'f', 3));
        // The same rectangle into half the pixels: the quick picture of a slow computer.
        const QImage half = renderer.drawPartSized(cubeModel, turned, frame, all, frame / 2);
        const QImage halfFrame = draw(cubeModel, turned, frame / 2);
        int halfUnlike = half.size() == frame / 2 && halfFrame.size() == half.size() ? 0 : -1;
        for (int y = 0; halfUnlike >= 0 && y < half.height(); ++y)
            for (int x = 0; x < half.width(); ++x) {
                const QRgb a = half.pixel(x, y), b = halfFrame.pixel(x, y);
                if (qAbs(qRed(a) - qRed(b)) > 2 || qAbs(qGreen(a) - qGreen(b)) > 2 || qAbs(qBlue(a) - qBlue(b)) > 2
                    || qAbs(qAlpha(a) - qAlpha(b)) > 2)
                    ++halfUnlike;
            }
        check(QStringLiteral("(m3r) THE SAME PICTURE IN HALF THE PIXELS: the frame's whole rectangle drawn 200 x 150 is the "
                             "view drawn for a frame of 200 x 150 - the same angle, the same lens, a quarter of the pixels"),
              halfUnlike >= 0 && halfUnlike <= 8,
              QStringLiteral("%1 x %2, %3 pixels unlike").arg(half.width()).arg(half.height()).arg(halfUnlike));
        check(QStringLiteral("(m3r) control: not moved and not made larger, the placed picture is the plain one byte for "
                             "byte; and one moved is not"),
              renderer.drawPartSized(cubeModel, turned, frame, sanko3d::placedPart(frame, all, QPointF(), 1.0), frame) == whole
                  && moved != whole,
              QStringLiteral("plain picture %1 x %2").arg(whole.width()).arg(whole.height()));
    }

    // (m3q) THE FILES A MODEL IS READ FROM, AND THE CAP ON ITS PICTURES (the user's answer B: 2K).
    {
        auto names = [](const Model &m) {
            QStringList n;
            for (const QString &f : m.files)
                n << QFileInfo(f).fileName();
            return n.join(QLatin1Char(','));
        };
        bool absolute = true;
        // (Its own .gltf with a .bin: (m3a)'s control took the first one's .bin away.)
        const QString besideBin = dir + QStringLiteral("/files/cube.gltf");
        writeGltf(besideBin, cube, Form::WithBin);
        const Model glb = read(cubeGlb), withBin = read(besideBin), obj = read(cubeObj), sq = read(squareObj),
                    bareObj = read(dir + QStringLiteral("/bare/cube.obj"));
        for (const Model *m : {&glb, &withBin, &obj, &sq})
            for (const QString &f : m->files)
                absolute = absolute && QFileInfo(f).isAbsolute() && QFileInfo::exists(f);
        check(QStringLiteral("(m3q) A MODEL SAYS WHICH FILES IT WAS READ FROM, its own first: a .glb is one file; a .gltf "
                             "with its data beside it is two (the .gltf, the .bin); an OBJ with its .mtl is two, and "
                             "with a picture three (the .obj, the .mtl, the picture) - each a whole path to a file that "
                             "is there"),
              names(glb) == QLatin1String("cube.glb") && names(withBin) == QLatin1String("cube.gltf,cube.bin")
                  && names(obj) == QLatin1String("cube.obj,cube.mtl") && names(sq) == QLatin1String("square.obj,square.mtl,four.png")
                  && absolute,
              QStringLiteral("glb '%1'; gltf '%2'; obj '%3'; pictured obj '%4'; whole paths %5")
                  .arg(names(glb), names(withBin), names(obj), names(sq)).arg(absolute));
        check(QStringLiteral("(m3q) control: an OBJ whose .mtl is not there is read from one file, the .obj alone"),
              names(bareObj) == QLatin1String("cube.obj"), names(bareObj));

        auto readCapped = [](const QString &path, int side) {
            Model m;
            QString why;
            sanko3d::ReadOptions options;
            options.largestPictureSide = side;
            if (!sanko3d::readModel(path, &m, &why, nullptr, options))
                m = Model();
            return m;
        };
        const View v = flat(0, 0);
        // The 64 x 64 four-coloured picture, capped at 32: inside the .glb (bytes) and beside the .obj (a file).
        const Model glbCapped = readCapped(squareGlb, 32), objCapped = readCapped(squareObj, 32);
        const QVector<QColor> glbSeen = fourOf(glbCapped, v, quarters(glbCapped, v));
        const QVector<QColor> objSeen = fourOf(objCapped, v, quarters(objCapped, v));
        check(QStringLiteral("(m3q) A PICTURE LARGER THAN THE CAP IS MADE THE CAP'S SIZE AS IT IS READ: the 64 x 64 "
                             "four-coloured picture read with a cap of 32 - from inside a .glb and from a file beside "
                             "an .obj - is kept 32 x 32, the model counts one picture made smaller and remembers the "
                             "64, and the square still shows its four colours the right way up"),
              glbCapped.textures.size() == 1 && glbCapped.textures.value(0).size() == QSize(32, 32)
                  && glbCapped.picturesMadeSmaller == 1 && glbCapped.largestPictureSide == 64
                  && objCapped.textures.value(0).size() == QSize(32, 32) && objCapped.picturesMadeSmaller == 1
                  && objCapped.largestPictureSide == 64 && sameFour(glbSeen, upright) && sameFour(objSeen, upright),
              QStringLiteral("glb %1 x %2, made smaller %3, largest %4, shows %5; obj %6 x %7, made smaller %8, largest %9, "
                             "shows %10")
                  .arg(glbCapped.textures.value(0).width()).arg(glbCapped.textures.value(0).height())
                  .arg(glbCapped.picturesMadeSmaller).arg(glbCapped.largestPictureSide).arg(colourList(glbSeen))
                  .arg(objCapped.textures.value(0).width()).arg(objCapped.textures.value(0).height())
                  .arg(objCapped.picturesMadeSmaller).arg(objCapped.largestPictureSide).arg(colourList(objSeen)));
        // A picture that is not square keeps its shape: 64 wide, 16 high, capped at 32 -> 32 x 8.
        QImage wide(64, 16, QImage::Format_RGBA8888);
        wide.fill(QColor(200, 120, 40));
        const Spec wideSquare = picturedSquare(QColor(255, 255, 255), wide);
        const QString widePath = dir + QStringLiteral("/wide.gltf");
        writeGltf(widePath, wideSquare, Form::Embedded);
        const Model wideCapped = readCapped(widePath, 32);
        const Model atCap = readCapped(squareGlb, 64), noCap = read(squareGlb);
        check(QStringLiteral("(m3q) ...and keeps its shape: a 64 x 16 picture capped at 32 is 32 x 8"),
              wideCapped.textures.value(0).size() == QSize(32, 8) && wideCapped.picturesMadeSmaller == 1
                  && wideCapped.largestPictureSide == 64,
              QStringLiteral("%1 x %2").arg(wideCapped.textures.value(0).width()).arg(wideCapped.textures.value(0).height()));
        check(QStringLiteral("(m3q) control: a picture AT the cap, or read with no cap, is kept as the file has it - 64 x "
                             "64, none made smaller, the largest side still told (64); and the cap SankoTV imports with "
                             "is 2048 px (2K)"),
              atCap.textures.value(0).size() == QSize(64, 64) && atCap.picturesMadeSmaller == 0 && atCap.largestPictureSide == 64
                  && noCap.textures.value(0).size() == QSize(64, 64) && noCap.picturesMadeSmaller == 0
                  && noCap.largestPictureSide == 64 && read(cubeGlb).largestPictureSide == 0
                  && sanko3d::kImportedPictureSide == 2048,
              QStringLiteral("at the cap %1 x %2 (%3 smaller); no cap %4 x %5 (%6 smaller); a model with no picture says %7")
                  .arg(atCap.textures.value(0).width()).arg(atCap.textures.value(0).height()).arg(atCap.picturesMadeSmaller)
                  .arg(noCap.textures.value(0).width()).arg(noCap.textures.value(0).height()).arg(noCap.picturesMadeSmaller)
                  .arg(read(cubeGlb).largestPictureSide));
    }

    // (m3s) THE LOOKS AND THE SUN'S DIRECTION (round 3D, 2026-12-01; the user's word: "Shaded, Clay, Flat and
    // Outline. Outline is black lines on white: the model's outer edges and its sharp edges ... with a
    // line-thickness setting"; "the sun's direction ... 0 to 359 degrees ... no shadows").
    {
        const Model m = read(cubeGlb);
        View v;
        v.orbitDeg = 45.0f; // the front (+Z) on the left, the right side (+X) on the right
        const QVector3D frontMiddle(0, 0, 0.5f), rightMiddle(0.5f, 0, 0);
        auto two = [&](const View &w) {
            const QImage image = draw(m, w);
            return QVector<QColor>{pixelAt(image, sanko3d::pictureOf(m, w, size, frontMiddle)),
                                   pixelAt(image, sanko3d::pictureOf(m, w, size, rightMiddle))};
        };
        auto wantLit = [&](const View &w) {
            return QVector<QColor>{lit(kFaces[0].colour, sanko3d::lightOn(w, kFaces[0].n)),
                                   lit(kFaces[2].colour, sanko3d::lightOn(w, kFaces[2].n))};
        };
        auto grey = [](float light) {
            const int g = qRound(255.0f * sanko3d::kClayGrey * light);
            return QColor(g, g, g);
        };
        auto isGrey = [](const QColor &c) { return c.red() == c.green() && c.green() == c.blue(); };
        View clay = v, flatLook = v, flatElsewhere = v;
        clay.look = sanko3d::Look::Clay;
        flatLook.look = sanko3d::Look::Flat;
        flatElsewhere.look = sanko3d::Look::Flat;
        flatElsewhere.sun = QVector3D(0, -1, 0); // from below: Shaded, both faces would have the even light alone
        const QVector<QColor> shaded = two(v), clayed = two(clay), flatted = two(flatLook), flatted2 = two(flatElsewhere);
        const QVector<QColor> clayWant{grey(sanko3d::lightOn(v, kFaces[0].n)), grey(sanko3d::lightOn(v, kFaces[2].n))};
        check(QStringLiteral("(m3s) CLAY IS ONE GREY UNDER THE SAME LIGHT: the cube's red front and green side are both "
                             "grey - no colour left - each the clay's grey (78 %) times the light the engine's lightOn() "
                             "gives that face, to 2 levels; the front, which the sun reaches, is the brighter"),
              sameFour(clayed, clayWant) && isGrey(clayed.at(0)) && isGrey(clayed.at(1)) && clayed.at(0).red() > clayed.at(1).red() + 30,
              QStringLiteral("clay %1 (want %2)").arg(colourList(clayed), colourList(clayWant)));
        check(QStringLiteral("(m3s) FLAT IS THE MODEL'S OWN COLOURS WITH NO LIGHT: the front is its full red and the side "
                             "its full green - and the same with the sun put under the cube"),
              closeTo(flatted.at(0), QColor(255, 0, 0), 1) && closeTo(flatted.at(1), QColor(0, 255, 0), 1) && flatted2 == flatted,
              QStringLiteral("flat %1; sun below %2").arg(colourList(flatted), colourList(flatted2)));
        check(QStringLiteral("(m3s) control: Shaded, the same view is lit as before - the front brighter than the side, "
                             "each lightOn()'s sum - so the three looks are three pictures"),
              sameFour(shaded, wantLit(v)) && shaded != clayed && shaded != flatted && clayed != flatted,
              QStringLiteral("shaded %1 (want %2)").arg(colourList(shaded), colourList(wantLit(v))));

        // THE SUN'S DIRECTION AS ONE NUMBER: 0 from the model's front, 90 from its +X side, as orbit counts.
        auto sunny = [&](float degrees) {
            View w = v;
            w.sun = sanko3d::sunFrom(degrees);
            return w;
        };
        const QVector<QColor> s0 = two(sunny(0)), s90 = two(sunny(90)), s180 = two(sunny(180)), s45 = two(sunny(45));
        const QColor evenRed = lit(kFaces[0].colour, 0.35f), evenGreen = lit(kFaces[2].colour, 0.35f);
        bool sameHeight = true;
        for (int d = 0; d < 360; d += 15)
            sameHeight = sameHeight && qAbs(sanko3d::sunFrom(float(d)).y() - sanko3d::plainSun().y()) < 1e-6f
                && qAbs(sanko3d::sunFrom(float(d)).length() - sanko3d::plainSun().length()) < 1e-5f;
        check(QStringLiteral("(m3s) THE SUN COMES FROM THE DIRECTION ASKED: from 0 degrees (the model's front) the front "
                             "is lit and the right side has the even light alone; from 90 (its +X side) the other way "
                             "round; from 180 both have the even light alone; from 45 the two are lit alike - each face "
                             "lightOn()'s sum, to 2 levels - and the sun keeps its height all the way round"),
              sameFour(s0, wantLit(sunny(0))) && sameFour(s90, wantLit(sunny(90))) && sameFour(s180, wantLit(sunny(180)))
                  && sameFour(s45, wantLit(sunny(45))) && s0.at(0).red() > evenRed.red() + 60 && closeTo(s0.at(1), evenGreen)
                  && closeTo(s90.at(0), evenRed) && s90.at(1).green() > evenGreen.green() + 60 && closeTo(s180.at(0), evenRed)
                  && closeTo(s180.at(1), evenGreen) && qAbs(s45.at(0).red() - s45.at(1).green()) <= 2 && sameHeight,
              QStringLiteral("0: %1; 90: %2; 180: %3; 45: %4; same height %5")
                  .arg(colourList(s0), colourList(s90), colourList(s180), colourList(s45)).arg(sameHeight));
        const float plainDegrees = sanko3d::sunDegreesOf(sanko3d::plainSun());
        check(QStringLiteral("(m3s) control: the plain sun is the one every picture had before round 3D - a view nobody "
                             "has touched still has (-0.40, 0.80, 0.45) - and it comes from 318.4 degrees: a sun put at "
                             "that number is the plain one again"),
              View().sun == QVector3D(-0.40f, 0.80f, 0.45f) && View().look == sanko3d::Look::Shaded
                  && qAbs(plainDegrees - 318.37f) < 0.01f
                  && (sanko3d::sunFrom(plainDegrees) - sanko3d::plainSun()).length() < 1e-4f,
              QStringLiteral("plain sun %1, from %2 degrees; put back %3").arg(text(View().sun)).arg(plainDegrees, 0, 'f', 2)
                  .arg(text(sanko3d::sunFrom(plainDegrees))));

        // OUTLINE: black lines on white.
        View o;
        o.orbitDeg = 30.0f; // the front, the right side and (tilt) the top: three faces, three sharp edges
        o.tiltDeg = 20.0f;
        o.look = sanko3d::Look::Outline;
        // How much ink lies along the row through `at`, `reach` pixels each way: 1 for a black pixel.
        auto inkAlong = [](const QImage &image, const QPointF &at, int reach) {
            double ink = 0.0;
            const int y = qBound(0, int(std::floor(at.y())), image.height() - 1);
            const uchar *row = image.constScanLine(y); // the picture's own bytes: red, green, blue, alpha
            for (int x = int(std::floor(at.x())) - reach; x <= int(std::floor(at.x())) + reach; ++x) {
                if (x < 0 || x >= image.width())
                    continue;
                ink += (row[x * 4 + 3] - row[x * 4]) / 255.0; // premultiplied: its alpha with no white in it
            }
            return ink;
        };
        auto isWhite = [](const QColor &c) {
            return c.red() == 255 && c.green() == 255 && c.blue() == 255 && c.alpha() == 255;
        };
        auto outlineOf = [&](float width, const QSize &pictureSize) {
            View w = o;
            w.lineWidth = width;
            return draw(m, w, pictureSize);
        };
        const QImage line2 = outlineOf(2.0f, size), line6 = outlineOf(6.0f, size), line1 = outlineOf(1.0f, size);
        const QPointF crease = sanko3d::pictureOf(m, o, size, QVector3D(0.5f, 0.0f, 0.5f));  // front meets right side
        const QPointF outer = sanko3d::pictureOf(m, o, size, QVector3D(-0.5f, 0.0f, 0.5f)); // the front's left edge
        const QPointF frontAt = sanko3d::pictureOf(m, o, size, frontMiddle), sideAt = sanko3d::pictureOf(m, o, size, rightMiddle);
        const QPointF topAt = sanko3d::pictureOf(m, o, size, QVector3D(0, 0.5f, 0));
        int coloured = 0, solid = 0;
        for (int y = 0; y < line2.height(); ++y) {
            const uchar *row = line2.constScanLine(y);
            for (int x = 0; x < line2.width(); ++x) {
                const uchar *p = row + x * 4;
                if (p[0] != p[1] || p[1] != p[2] || p[0] > p[3])
                    ++coloured;
                if (p[3] == 255)
                    ++solid;
            }
        }
        const QColor atCrease = pixelAt(line2, crease), atOuter = pixelAt(line2, outer);
        const QColor outside = pixelAt(line2, outer - QPointF(4, 0)), inside = pixelAt(line2, outer + QPointF(4, 0));
        check(QStringLiteral("(m3s) OUTLINE IS BLACK LINES ON WHITE: the cube's three faces are white, the sharp edge where "
                             "its front meets its side is black, its outer edge is black with nothing 4 px outside it and "
                             "white 4 px inside it, the picture's corners are see-through - and no pixel has a colour"),
              line2.size() == size && line2.format() == QImage::Format_RGBA8888_Premultiplied
                  && isWhite(pixelAt(line2, frontAt)) && isWhite(pixelAt(line2, sideAt)) && isWhite(pixelAt(line2, topAt))
                  && atCrease.alpha() == 255 && atCrease.red() < 40 && atOuter.alpha() == 255 && atOuter.red() < 40
                  && outside.alpha() == 0 && isWhite(inside) && pixelAt(line2, QPointF(0, 0)).alpha() == 0
                  && pixelAt(line2, QPointF(399, 299)).alpha() == 0 && coloured == 0 && solid > 20000,
              QStringLiteral("faces %1 %2 %3; sharp edge %4; outer edge %5, 4 px outside alpha %6, 4 px inside %7; %8 "
                             "pixels with a colour; %9 solid")
                  .arg(hex(pixelAt(line2, frontAt)), hex(pixelAt(line2, sideAt)), hex(pixelAt(line2, topAt)), hex(atCrease),
                       hex(atOuter)).arg(outside.alpha()).arg(hex(inside)).arg(coloured).arg(solid));
        const double ink1 = inkAlong(line1, crease, 14), ink2 = inkAlong(line2, crease, 14), ink6 = inkAlong(line6, crease, 14);
        const double outer2 = inkAlong(line2, outer, 14);
        check(QStringLiteral("(m3s) A LINE IS AS WIDE AS ASKED: across the sharp edge the ink is 1 px wide at a width of 1, "
                             "2 px at 2 and 6 px at 6 (each within a third of a pixel and the edge's slant), and the outer "
                             "edge's line at 2 is 2 px - half of it over the cube, half outside it"),
              ink1 > 0.7 && ink1 < 1.45 && ink2 > 1.65 && ink2 < 2.5 && ink6 > 5.5 && ink6 < 6.8 && outer2 > 1.65 && outer2 < 2.5,
              QStringLiteral("ink across the sharp edge: %1 / %2 / %3 px; across the outer edge at 2: %4 px")
                  .arg(ink1, 0, 'f', 2).arg(ink2, 0, 'f', 2).arg(ink6, 0, 'f', 2).arg(outer2, 0, 'f', 2));
        // The same picture in half the pixels with half the width: the quick picture of a slow computer.
        const QImage halfLine = outlineOf(1.0f, size / 2);
        const double halfInk = inkAlong(halfLine, crease / 2.0, 8);
        check(QStringLiteral("(m3s) THE WIDTH IS IN THE PICTURE'S OWN PIXELS: the outline drawn 200 x 150 with a width of 1 "
                             "has 1 px of ink across the same edge - the same share of the picture as 2 px at 400 x 300"),
              halfLine.size() == size / 2 && halfInk > 0.7 && halfInk < 1.45,
              QStringLiteral("%1 px").arg(halfInk, 0, 'f', 2));

        // (m3t) THE LINES OVER THE LOOK (round 3E, 2026-12-01; the user's answer 2 after hand test 3D: "A 'Lines'
        // switch in the 3D bar that draws the Outline's black lines on top of Shaded, Clay or Flat").
        {
            auto withLook = [&](sanko3d::Look look, bool lines, float width = 2.0f) {
                View w = o;
                w.look = look;
                w.lines = lines;
                w.lineWidth = width;
                return draw(m, w);
            };
            // How dark the row through `at` is made, `reach` pixels each way, against the same row of `plain`:
            // 1 for a pixel made black, 0 for one left as it was.
            auto darkened = [](const QImage &lined, const QImage &plain, const QPointF &at, int reach) {
                double dark = 0.0;
                const int y = qBound(0, int(std::floor(at.y())), lined.height() - 1);
                const uchar *a = lined.constScanLine(y), *b = plain.constScanLine(y);
                for (int x = int(std::floor(at.x())) - reach; x <= int(std::floor(at.x())) + reach; ++x) {
                    if (x < 0 || x >= lined.width())
                        continue;
                    const int was = b[x * 4] + b[x * 4 + 1] + b[x * 4 + 2];
                    if (was > 30)
                        dark += 1.0 - double(a[x * 4] + a[x * 4 + 1] + a[x * 4 + 2]) / was;
                }
                return dark;
            };
            auto sameAt = [&](const QImage &a, const QImage &b, const QPointF &at) {
                return closeTo(pixelAt(a, at), pixelAt(b, at), 1);
            };
            const QImage shadedPlain = withLook(sanko3d::Look::Shaded, false), shadedLined = withLook(sanko3d::Look::Shaded, true);
            const QImage clayPlain = withLook(sanko3d::Look::Clay, false), clayLined = withLook(sanko3d::Look::Clay, true);
            const QImage flatPlain = withLook(sanko3d::Look::Flat, false), flatLined = withLook(sanko3d::Look::Flat, true);
            const QImage shaded6 = withLook(sanko3d::Look::Shaded, true, 6.0f);
            auto faceKept = [&](const QImage &lined, const QImage &plain) {
                return sameAt(lined, plain, frontAt) && sameAt(lined, plain, sideAt) && sameAt(lined, plain, topAt);
            };
            auto blackAt = [&](const QImage &image, const QPointF &at) {
                const QColor c = pixelAt(image, at);
                return c.alpha() == 255 && c.red() < 40 && c.green() < 40 && c.blue() < 40;
            };
            int colouredLined = 0;
            for (int y = 0; y < shadedLined.height(); ++y) {
                const uchar *row = shadedLined.constScanLine(y);
                for (int x = 0; x < shadedLined.width(); ++x)
                    if (row[x * 4] != row[x * 4 + 1] || row[x * 4 + 1] != row[x * 4 + 2])
                        ++colouredLined;
            }
            const double dark2 = darkened(shadedLined, shadedPlain, crease, 14), dark6 = darkened(shaded6, shadedPlain, crease, 14);
            const QColor outsideLined = pixelAt(shadedLined, outer - QPointF(4, 0));
            check(QStringLiteral("(m3t) THE LINES OVER SHADED: the cube's faces keep their lit colours (the middle of each "
                                 "face as in the plain Shaded picture, to 1 level), the sharp edge where its front meets "
                                 "its side and its outer edge are black, nothing is drawn 4 px outside it - and the picture "
                                 "keeps its colours (thousands of coloured pixels, where the Outline look has none)"),
                  faceKept(shadedLined, shadedPlain) && blackAt(shadedLined, crease) && blackAt(shadedLined, outer)
                      && outsideLined.alpha() == 0 && colouredLined > 20000,
                  QStringLiteral("faces %1 %2 %3 (plain %4 %5 %6); sharp edge %7, outer edge %8, 4 px outside alpha %9; "
                                 "%10 coloured pixels")
                      .arg(hex(pixelAt(shadedLined, frontAt)), hex(pixelAt(shadedLined, sideAt)), hex(pixelAt(shadedLined, topAt)),
                           hex(pixelAt(shadedPlain, frontAt)), hex(pixelAt(shadedPlain, sideAt)), hex(pixelAt(shadedPlain, topAt)),
                           hex(pixelAt(shadedLined, crease)), hex(pixelAt(shadedLined, outer)))
                      .arg(outsideLined.alpha()).arg(colouredLined));
            check(QStringLiteral("(m3t) THE SAME LINES OVER CLAY AND OVER FLAT, AS WIDE AS SET: their faces kept, both edges "
                                 "black; across the sharp edge the lines darken some 2 px at a width of 2 and some 6 px at "
                                 "6, as the Outline look's own"),
                  faceKept(clayLined, clayPlain) && blackAt(clayLined, crease) && blackAt(clayLined, outer)
                      && faceKept(flatLined, flatPlain) && blackAt(flatLined, crease) && blackAt(flatLined, outer)
                      && dark2 > 1.5 && dark2 < 2.6 && dark6 > 5.3 && dark6 < 6.9,
                  QStringLiteral("clay: faces kept %1, edges %2 %3; flat: faces kept %4, edges %5 %6; darkened across the "
                                 "sharp edge %7 px at 2, %8 px at 6")
                      .arg(faceKept(clayLined, clayPlain)).arg(hex(pixelAt(clayLined, crease)), hex(pixelAt(clayLined, outer)))
                      .arg(faceKept(flatLined, flatPlain)).arg(hex(pixelAt(flatLined, crease)), hex(pixelAt(flatLined, outer)))
                      .arg(dark2, 0, 'f', 2).arg(dark6, 0, 'f', 2));
            const QImage outlineLined = withLook(sanko3d::Look::Outline, true);
            check(QStringLiteral("(m3t) control: the switch off is the look as it was, byte for byte, in Shaded, Clay and "
                                 "Flat; and on, the Outline look is its own picture unchanged (it is lines already)"),
                  shadedPlain == draw(m, [&] { View w = o; w.look = sanko3d::Look::Shaded; return w; }())
                      && shadedPlain != shadedLined && clayPlain != clayLined && flatPlain != flatLined
                      && outlineLined == line2,
                  QStringLiteral("shaded off as before %1; lined differ %2 %3 %4; outline with the switch the same %5")
                      .arg(shadedPlain == draw(m, [&] { View w = o; w.look = sanko3d::Look::Shaded; return w; }()))
                      .arg(shadedPlain != shadedLined).arg(clayPlain != clayLined).arg(flatPlain != flatLined)
                      .arg(outlineLined == line2));
            // For looking at (never a check): SANKO_3D_PICTURES, as the cube's looks below.
            const QString keepLines = qEnvironmentVariable("SANKO_3D_PICTURES");
            if (!keepLines.isEmpty()) {
                shadedLined.save(keepLines + QStringLiteral("/cube_shaded_lines.png"));
                clayLined.save(keepLines + QStringLiteral("/cube_clay_lines.png"));
                flatLined.save(keepLines + QStringLiteral("/cube_flat_lines.png"));
            }
        }

        // NO LINE WHERE A SURFACE MERELY GOES ON: a flat square is two triangles; the seam between them is no edge.
        const Model flatSquare = read(squareGlb);
        View sq = o;
        sq.orbitDeg = 40.0f;
        sq.tiltDeg = 0.0f;
        sq.lineWidth = 2.0f;
        const QImage squareLines = draw(flatSquare, sq);
        int seamWhite = 0, seamSeen = 0;
        for (int i = -12; i <= 12; ++i) {
            const float t = i * 0.05f; // along the seam, corner to corner, well inside the outer edge
            ++seamSeen;
            if (isWhite(pixelAt(squareLines, sanko3d::pictureOf(flatSquare, sq, size, QVector3D(t, t, 0)))))
                ++seamWhite;
        }
        const QPointF squareEdge = sanko3d::pictureOf(flatSquare, sq, size, QVector3D(1.0f, 0, 0));
        check(QStringLiteral("(m3s) NO LINE WHERE A SURFACE MERELY GOES ON: a flat square seen at a slant - two triangles "
                             "- is white all along the seam between them, and has its line at its outer edge"),
              seamWhite == seamSeen && inkAlong(squareLines, squareEdge, 10) > 1.3,
              QStringLiteral("%1 of %2 places on the seam white; ink across its right edge %3 px")
                  .arg(seamWhite).arg(seamSeen).arg(inkAlong(squareLines, squareEdge, 10), 0, 'f', 2));

        // ONE THING IN FRONT OF ANOTHER: a small square half a unit in front of a large one, both facing the
        // eye - the same normal, no sharp edge, the model everywhere - still shows the small one's edge.
        Spec twoSquares;
        twoSquares.parts << quad(QVector3D(0, 0, 0), QVector3D(2, 0, 0), QVector3D(0, 2, 0), 0)
                         << quad(QVector3D(0, 0, 0.5f), QVector3D(0.6f, 0, 0), QVector3D(0, 0.6f, 0), 1);
        twoSquares.materials.append(material(QStringLiteral("large"), QColor(200, 200, 200)));
        twoSquares.materials.append(material(QStringLiteral("small"), QColor(90, 90, 90)));
        Spec oneSquare;
        oneSquare.parts << twoSquares.parts.first();
        oneSquare.materials.append(material(QStringLiteral("large"), QColor(200, 200, 200)));
        const QString twoPath = dir + QStringLiteral("/lines/two.glb"), onePath = dir + QStringLiteral("/lines/one.glb");
        const bool wroteTwo = writeGltf(twoPath, twoSquares, Form::Glb) && writeGltf(onePath, oneSquare, Form::Glb);
        const Model two3 = read(twoPath), one3 = read(onePath);
        View ahead;
        ahead.look = sanko3d::Look::Outline;
        ahead.lineWidth = 2.0f;
        const QImage twoLines = draw(two3, ahead), oneLines = draw(one3, ahead);
        const QPointF smallEdge = sanko3d::pictureOf(two3, ahead, size, QVector3D(0.3f, 0, 0.5f));
        const QPointF smallMiddle = sanko3d::pictureOf(two3, ahead, size, QVector3D(0, 0, 0.5f));
        const QPointF between = sanko3d::pictureOf(two3, ahead, size, QVector3D(0.7f, 0, 0));
        const double jumpInk = inkAlong(twoLines, smallEdge, 10);
        const double noneInk = inkAlong(oneLines, sanko3d::pictureOf(one3, ahead, size, QVector3D(0.33f, 0, 0)), 10);
        check(QStringLiteral("(m3s) ONE THING IN FRONT OF ANOTHER SHOWS ITS EDGE: a small square in front of a large one, "
                             "both facing the eye, has a 2 px line at its edge; the small one's middle and the large one "
                             "beside it are white"),
              wroteTwo && jumpInk > 1.65 && jumpInk < 2.5 && isWhite(pixelAt(twoLines, smallMiddle))
                  && isWhite(pixelAt(twoLines, between)),
              QStringLiteral("ink across the small square's edge %1 px; its middle %2; beside it %3")
                  .arg(jumpInk, 0, 'f', 2).arg(hex(pixelAt(twoLines, smallMiddle)), hex(pixelAt(twoLines, between))));
        check(QStringLiteral("(m3s) control: the large square alone has no ink there"), noneInk < 0.01,
              QStringLiteral("%1 px").arg(noneInk, 0, 'f', 3));

        // ...EVEN WHEN IT STANDS ONLY A LITTLE IN FRONT: the sample room's door frame is 3 cm in front of its
        // wall, seen from some 18 units - 0.16 % of the distance - and round 3D's first outline drew no line
        // there. Here a small square stands 0.2 % of the eye's distance in front of a large one.
        Spec flush = twoSquares;
        const float eyeAt = sanko3d::distanceOf(two3, ahead, size);
        const float gap = eyeAt * 0.002f;
        flush.parts[1] = quad(QVector3D(0, 0, gap), QVector3D(0.6f, 0, 0), QVector3D(0, 0.6f, 0), 1);
        const QString flushPath = dir + QStringLiteral("/lines/flush.glb");
        const bool wroteFlush = writeGltf(flushPath, flush, Form::Glb);
        const Model flush3 = read(flushPath);
        const QImage flushLines = draw(flush3, ahead);
        const QPointF flushEdge = sanko3d::pictureOf(flush3, ahead, size, QVector3D(0.3f, 0, gap));
        const double flushInk = inkAlong(flushLines, flushEdge, 10);
        // A large square seen at a steep slant - 86 degrees from square on - is one flat surface: no line of
        // its own across it, however finely it is sampled.
        View steep = ahead;
        steep.tiltDeg = 86.0f;
        const QImage steepLines = draw(one3, steep);
        int steepInside = 0, steepInk = 0;
        for (int i = -8; i <= 8; ++i) {
            const QPointF p = sanko3d::pictureOf(one3, steep, size, QVector3D(i * 0.1f, i * 0.08f, 0));
            ++steepInside;
            if (!isWhite(pixelAt(steepLines, p)))
                ++steepInk;
        }
        check(QStringLiteral("(m3s) ...EVEN A LITTLE IN FRONT: a small square only 0.2 % of the eye's distance in front of "
                             "a large one (the room's door frame stands 0.16 % in front of its wall) still has its 2 px "
                             "line; and a flat square seen 86 degrees from square on has no line across it"),
              wroteFlush && flushInk > 1.65 && flushInk < 2.5 && steepInk == 0,
              QStringLiteral("gap %1 units at %2: ink across its edge %3 px; the steep square: %4 of %5 places inside it "
                             "not white").arg(gap, 0, 'f', 4).arg(eyeAt, 0, 'f', 2).arg(flushInk, 0, 'f', 2).arg(steepInk)
                  .arg(steepInside));

        // For looking at (never a check): SANKO_3D_PICTURES names a folder the cube's looks are saved into.
        const QString keep = qEnvironmentVariable("SANKO_3D_PICTURES");
        if (!keep.isEmpty() && QDir().mkpath(keep)) {
            View big = o;
            big.lineWidth = 2.0f;
            renderer.draw(m, big, QSize(800, 600)).save(keep + QStringLiteral("/cube_outline_2px.png"));
            big.lineWidth = 6.0f;
            renderer.draw(m, big, QSize(800, 600)).save(keep + QStringLiteral("/cube_outline_6px.png"));
            for (const auto &[look, name] : {std::pair{sanko3d::Look::Shaded, "shaded"}, {sanko3d::Look::Clay, "clay"},
                                             {sanko3d::Look::Flat, "flat"}}) {
                View w = o;
                w.look = look;
                renderer.draw(m, w, QSize(800, 600)).save(keep + QStringLiteral("/cube_%1.png").arg(QLatin1String(name)));
            }
            twoLines.save(keep + QStringLiteral("/two_squares_outline.png"));
        }

        // The outline's own drawing surfaces are counted, and let go with the others.
        draw(m, o); // (an outline at the checks' size: the pictures above may have changed the surfaces')
        const qint64 held = renderer.surfaceBytes();
        renderer.rest();
        const qint64 afterRest = renderer.surfaceBytes();
        draw(m, v);
        const qint64 shadedOnly = renderer.surfaceBytes();
        check(QStringLiteral("(m3s) THE OUTLINE'S DRAWING SURFACES ARE COUNTED AND LET GO: after an outline the renderer "
                             "holds more than a Shaded picture's surfaces, rest() lets all of them go, and a Shaded "
                             "picture drawn next makes none of the outline's again"),
              held > shadedOnly && afterRest == 0 && shadedOnly > 0,
              QStringLiteral("after an outline %1 bytes; after rest() %2; after a Shaded picture %3").arg(held).arg(afterRest)
                  .arg(shadedOnly));
        renderer.rest();
    }

    // (m3v) WHERE THE MODEL'S LINES MEET (round PG, 2026-12-02; Figma PG-1 798:757 with the user's nine answers):
    // sanko3d::vanishingOf - the vanishing points and the horizon a 3D layer's perspective guides are made from -
    // against the engine itself: its own maths for many views, and the edges it draws for some.
    {
        const Model m = read(cubeGltf);
        // How far an edge from a to b strays from its guide: the line from the vanishing point through the edge's
        // end farther from it (or, with none, the line through a running `dir`) - the distance of the other end
        // from it. An edge drawn along its guide strays 0. -1: not measured (the edge seen end on).
        auto strays = [](const QPointF &a, const QPointF &b, bool hasVp, const QPointF &vp, const QPointF &dir) {
            const bool fromB = hasVp && QLineF(vp, a).length() < QLineF(vp, b).length();
            const QPointF anchor = fromB ? b : a, other = fromB ? a : b;
            QPointF way = hasVp ? vp - anchor : dir;
            const double len = std::hypot(way.x(), way.y());
            if (len < 1e-9 || QLineF(a, b).length() < 1.0)
                return -1.0;
            way /= len;
            const QPointF rel = other - anchor;
            return std::abs(rel.x() * way.y() - rel.y() * way.x());
        };
        auto distanceToLine = [](const QPointF &p, const QPointF &at, const QPointF &dir) {
            const QPointF rel = p - at;
            return std::abs(rel.x() * dir.y() - rel.y() * dir.x()) / qMax(1e-12, std::hypot(dir.x(), dir.y()));
        };
        // The cube's twelve edges: along X, Z and Y (vanishingOf's order), each at the four corners across.
        struct Edge
        {
            int axis;
            QVector3D a, b;
        };
        QVector<Edge> edges;
        for (int axis = 0; axis < 3; ++axis)
            for (const float s : {-0.5f, 0.5f})
                for (const float t : {-0.5f, 0.5f}) {
                    const QVector3D a = axis == 0 ? QVector3D(-0.5f, s, t) : axis == 1 ? QVector3D(s, t, -0.5f)
                                                                                      : QVector3D(s, -0.5f, t);
                    const QVector3D b = axis == 0 ? QVector3D(0.5f, s, t) : axis == 1 ? QVector3D(s, t, 0.5f)
                                                                                     : QVector3D(s, 0.5f, t);
                    edges.append({axis, a, b});
                }
        auto viewOf = [](float orbit, float tilt, float roll, float lens) {
            View v;
            v.orbitDeg = orbit;
            v.tiltDeg = tilt;
            v.rollDeg = roll;
            v.lensMm = lens;
            v.ambient = 1.0f;
            return v;
        };
        // The most any edge strays from the guides `guides` gives, over the views `views` at the picture size `at`,
        // counting the edges measured and those straying more than half a pixel; and how far from the horizon the
        // level ground's distant points land (each within 20 picture widths of the centre).
        struct Sweep
        {
            double most = 0.0, horizonMost = 0.0;
            int measured = 0, over = 0, horizonPoints = 0;
            QString worst;
        };
        auto sweep = [&](const QVector<View> &views, const QSize &at, float orbitOff, float tiltOff) {
            Sweep s;
            for (const View &v : views) {
                View g = v;
                g.orbitDeg += orbitOff;
                g.tiltDeg += tiltOff;
                const sanko3d::Vanishing vp = sanko3d::vanishingOf(g, at);
                for (const Edge &e : edges) {
                    bool behindA = false, behindB = false;
                    const QPointF a = sanko3d::pictureOf(m, v, at, e.a, &behindA), b = sanko3d::pictureOf(m, v, at, e.b, &behindB);
                    if (behindA || behindB)
                        continue;
                    const double d = strays(a, b, vp.has[e.axis], vp.at[e.axis], vp.dir[e.axis]);
                    if (d < 0.0)
                        continue;
                    ++s.measured;
                    if (d > 0.5)
                        ++s.over;
                    if (d > s.most) {
                        s.most = d;
                        s.worst = QStringLiteral("orbit %1 tilt %2 roll %3 lens %4, axis %5: %6 px").arg(v.orbitDeg)
                                      .arg(v.tiltDeg).arg(v.rollDeg).arg(v.lensMm).arg(e.axis).arg(d, 0, 'f', 4);
                    }
                }
                if (orbitOff != 0.0f || tiltOff != 0.0f || !vp.hasHorizon)
                    continue;
                const QPointF c(at.width() * 0.5, at.height() * 0.5);
                // (10^9 units out: at 10^6 a level direction nearly across the picture is still so little ahead of
                // the eye that the eye's height above the ground shows - 1.6 px with the 200 mm lens - the first run.)
                for (int deg = 0; deg < 360; deg += 30) {
                    const float r = qDegreesToRadians(float(deg));
                    bool behind = false;
                    const QPointF p = sanko3d::pictureOf(m, v, at, QVector3D(std::cos(r), 0.0f, std::sin(r)) * 1.0e9f, &behind);
                    if (behind || QLineF(c, p).length() > 20.0 * at.width())
                        continue;
                    ++s.horizonPoints;
                    s.horizonMost = qMax(s.horizonMost, distanceToLine(p, vp.horizonAt, vp.horizonDir));
                }
                for (int i = 0; i < 2; ++i)
                    if (vp.has[i] && QLineF(c, vp.at[i]).length() <= 20.0 * at.width()) {
                        ++s.horizonPoints;
                        s.horizonMost = qMax(s.horizonMost, distanceToLine(vp.at[i], vp.horizonAt, vp.horizonDir));
                    }
            }
            return s;
        };
        QVector<View> views;
        for (const float orbit : {0.0f, 11.4f, 30.0f, 45.0f, 63.0f, 90.0f, 135.0f, 200.0f, 300.0f})
            for (const float tilt : {-60.0f, -25.0f, -5.0f, 0.0f, 3.2f, 20.0f, 45.0f, 80.0f})
                for (const float roll : {0.0f, 15.0f, -40.0f, 170.0f})
                    for (const float lens : {18.0f, 35.0f, 85.0f, 200.0f})
                        views.append(viewOf(orbit, tilt, roll, lens));
        const Sweep sd = sweep(views, QSize(400, 300), 0.0f, 0.0f), hd = sweep(views, QSize(1920, 1080), 0.0f, 0.0f);
        check(QStringLiteral("(m3v) THE VANISHING POINTS ARE WHERE THE ENGINE'S OWN EDGES MEET: for 1152 views - nine orbits, "
                             "eight tilts (-60 to 80), four rolls (0, 15, -40, 170) and four lenses (18 to 200 mm) - in a "
                             "400 x 300 picture and a 1920 x 1080 one, every edge of the cube, where the engine's maths "
                             "puts it, runs along its vanishing point's guide (or, with none, the way its lines run) to "
                             "half a pixel; the level ground's distant points and the floor's two vanishing points lie on "
                             "the horizon to half a pixel"),
              !m.indices.isEmpty() && sd.measured > 10000 && hd.measured > 10000 && sd.most <= 0.5
                  && hd.most <= 0.5 && sd.horizonPoints > 2000 && hd.horizonPoints > 2000
                  && sd.horizonMost <= 0.5 && hd.horizonMost <= 0.5,
              QStringLiteral("400 x 300: %1 edges, the most %2 (%3), horizon %4 points, the most %5 px | 1920 x 1080: %6 "
                             "edges, the most %7 (%8), horizon %9 points, the most %10 px")
                  .arg(sd.measured).arg(sd.most, 0, 'f', 4).arg(sd.worst).arg(sd.horizonPoints)
                  .arg(sd.horizonMost, 0, 'f', 4).arg(hd.measured).arg(hd.most, 0, 'f', 4).arg(hd.worst)
                  .arg(hd.horizonPoints).arg(hd.horizonMost, 0, 'f', 4));
        const Sweep off = sweep(views, QSize(1920, 1080), 10.0f, 10.0f);
        check(QStringLiteral("(m3v) control: the guides of a view 10 degrees off in orbit and in tilt miss the same edges - "
                             "most of them by more than half a pixel, the worst by more than 20 px"),
              off.measured == hd.measured && off.over * 2 > off.measured && off.most > 20.0,
              QStringLiteral("%1 of %2 edges more than half a pixel off, the most %3 px").arg(off.over).arg(off.measured)
                  .arg(off.most, 0, 'f', 1));

        // THE EDGES AS DRAWN: where the picture's solid part ends, read across the edge from a to b on each row (a
        // steep edge) or column between 15 % and 85 % of its length, from how solid the pixels are (an edge's pixel
        // is as solid as it is covered), where the pixels 6 px either side are empty and solid. The line through what
        // was read, fitted by least squares, from its first point to its last.
        struct Drawn
        {
            bool ok = false;
            QPointF p1, p2;
            int read = 0;
        };
        auto drawnEdge = [](const QImage &picture, const QPointF &a, const QPointF &b) {
            Drawn out;
            const QImage img = picture.convertToFormat(QImage::Format_ARGB32);
            auto alpha = [&](int x, int y) {
                return x < 0 || y < 0 || x >= img.width() || y >= img.height() ? -1 : qAlpha(img.pixel(x, y));
            };
            const QPointF d = b - a;
            const bool steep = std::abs(d.y()) > std::abs(d.x());
            const double along = steep ? d.y() : d.x();
            if (std::abs(along) < 30.0)
                return out;
            QVector<QPointF> pts;
            const double from = (steep ? a.y() : a.x()) + 0.15 * along, to = (steep ? a.y() : a.x()) + 0.85 * along;
            for (int line = int(std::floor(qMin(from, to))); line <= int(std::ceil(qMax(from, to))); ++line) {
                const double mid = line + 0.5;
                const double t = ((mid) - (steep ? a.y() : a.x())) / along;
                if (t < 0.15 || t > 0.85)
                    continue;
                const double across = (steep ? a.x() + t * d.x() : a.y() + t * d.y());
                const int start = int(std::floor(across)) - 6;
                auto at = [&](int i) { return steep ? alpha(start + i, line) : alpha(line, start + i); };
                const int first = at(0), last = at(12);
                if (first < 0 || last < 0)
                    continue;
                double sum = 0.0;
                for (int i = 0; i <= 12; ++i)
                    sum += at(i) / 255.0;
                double crossing = 0.0;
                if (first <= 3 && last >= 252)
                    crossing = start + 13 - sum; // solid after the edge
                else if (first >= 252 && last <= 3)
                    crossing = start + sum; // solid before it
                else
                    continue;
                pts.append(steep ? QPointF(crossing, mid) : QPointF(mid, crossing));
            }
            out.read = pts.size();
            if (pts.size() < 20)
                return out;
            double mx = 0.0, my = 0.0;
            for (const QPointF &p : pts) {
                mx += p.x();
                my += p.y();
            }
            mx /= pts.size();
            my /= pts.size();
            double sxx = 0.0, syy = 0.0, sxy = 0.0;
            for (const QPointF &p : pts) {
                sxx += (p.x() - mx) * (p.x() - mx);
                syy += (p.y() - my) * (p.y() - my);
                sxy += (p.x() - mx) * (p.y() - my);
            }
            const double angle = 0.5 * std::atan2(2.0 * sxy, sxx - syy);
            const QPointF dir(std::cos(angle), std::sin(angle)), centre(mx, my);
            auto onLine = [&](const QPointF &p) { return centre + dir * QPointF::dotProduct(p - centre, dir); };
            out.p1 = onLine(pts.constFirst());
            out.p2 = onLine(pts.constLast());
            out.ok = true;
            return out;
        };
        const QSize big(800, 600);
        const QVector<View> drawnViews{viewOf(11.4f, 3.2f, 0.0f, 35.0f), viewOf(45.0f, 25.0f, 0.0f, 35.0f),
                                       viewOf(30.0f, -30.0f, 15.0f, 24.0f), viewOf(120.0f, 40.0f, -30.0f, 50.0f),
                                       viewOf(200.0f, 15.0f, 170.0f, 85.0f), viewOf(300.0f, 60.0f, 5.0f, 18.0f),
                                       viewOf(63.0f, -10.0f, 0.0f, 200.0f), viewOf(10.0f, 80.0f, 0.0f, 35.0f)};
        int measuredEdges = 0, viewsMeasured = 0, controlViewsOff = 0;
        double mostDrawn = 0.0;
        QStringList perView;
        for (const View &v : drawnViews) {
            const QImage picture = draw(m, v, big);
            const sanko3d::Vanishing vp = sanko3d::vanishingOf(v, big);
            View tilted = v;
            tilted.orbitDeg += 3.0f;
            const sanko3d::Vanishing wrong = sanko3d::vanishingOf(tilted, big);
            // The eye in the model's space: a face of the cube faces it when the eye is on its outer side, and its
            // edges with a face that does not are the outline the picture's solid part ends at.
            const QVector3D eye = sanko3d::eyeMatrix(m, v, big).inverted().map(QVector3D(0.0f, 0.0f, 0.0f));
            auto facing = [&](const QVector3D &n) { return QVector3D::dotProduct(n, eye - n * 0.5f) > 0.0f; };
            int here = 0;
            double hereMost = 0.0, wrongMost = 0.0;
            for (const Edge &e : edges) {
                // Its two faces: the two axes across it, each on the side the edge is.
                const QVector3D mid = (e.a + e.b) * 0.5f;
                QVector3D n1, n2;
                for (int k = 0; k < 3; ++k) {
                    const float c = k == 0 ? mid.x() : k == 1 ? mid.y() : mid.z();
                    if (qFuzzyIsNull(c))
                        continue;
                    const QVector3D n(k == 0 ? (c > 0 ? 1.0f : -1.0f) : 0.0f, k == 1 ? (c > 0 ? 1.0f : -1.0f) : 0.0f,
                                      k == 2 ? (c > 0 ? 1.0f : -1.0f) : 0.0f);
                    (n1.isNull() ? n1 : n2) = n;
                }
                if (facing(n1) == facing(n2))
                    continue;
                const Drawn seen = drawnEdge(picture, sanko3d::pictureOf(m, v, big, e.a), sanko3d::pictureOf(m, v, big, e.b));
                if (!seen.ok)
                    continue;
                const double d = strays(seen.p1, seen.p2, vp.has[e.axis], vp.at[e.axis], vp.dir[e.axis]);
                const double dw = strays(seen.p1, seen.p2, wrong.has[e.axis], wrong.at[e.axis], wrong.dir[e.axis]);
                if (d < 0.0)
                    continue;
                ++here;
                hereMost = qMax(hereMost, d);
                wrongMost = qMax(wrongMost, dw);
            }
            measuredEdges += here;
            if (here >= 3)
                ++viewsMeasured;
            if (wrongMost > 0.5)
                ++controlViewsOff;
            mostDrawn = qMax(mostDrawn, hereMost);
            perView << QStringLiteral("(%1, %2, %3, %4 mm) %5 edges, the most %6 px, 3 degrees off %7 px")
                           .arg(v.orbitDeg).arg(v.tiltDeg).arg(v.rollDeg).arg(v.lensMm).arg(here).arg(hereMost, 0, 'f', 3)
                           .arg(wrongMost, 0, 'f', 2);
        }
        check(QStringLiteral("(m3v) THE CUBE'S EDGES AS DRAWN MEET AT THEM: in eight views (orbits 10 to 300, tilts -30 to "
                             "80, rolls 0 to 170, lenses 18 to 200 mm) drawn 800 x 600, each outline edge of the cube - "
                             "read from the drawn picture's pixels, how solid they are, along its length - runs along its "
                             "vanishing point's guide to half a pixel, at least three edges read in every view"),
              viewsMeasured == drawnViews.size() && mostDrawn <= 0.5,
              QStringLiteral("%1 edges in %2 views, the most %3 px: %4").arg(measuredEdges).arg(viewsMeasured)
                  .arg(mostDrawn, 0, 'f', 3).arg(perView.join(QStringLiteral("; "))));
        check(QStringLiteral("(m3v) control: the same drawn edges miss the guides of a view 3 degrees more in orbit by more "
                             "than half a pixel, in every view"),
              controlViewsOff == drawnViews.size(), QStringLiteral("%1 of %2 views").arg(controlViewsOff).arg(drawnViews.size()));
        renderer.rest();
    }
}

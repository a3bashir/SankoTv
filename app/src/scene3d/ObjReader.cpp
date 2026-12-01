// Wavefront OBJ (with its .mtl and the pictures it names) into a sanko3d::Model, through fast_obj (MIT, one
// C header: app/third_party/fast_obj, its notice in app/docs/licensing/THIRD-PARTY-NOTICES.md). Camera
// Phase 3, round 3A (the user's answer 2 to Figma C3-1: OBJ in Phase 3). Every file is opened with QFile,
// through fast_obj's callbacks, so a path may hold any Unicode.
//
// AN OBJ'S WAYS, MADE THE MODEL'S: its picture coordinates count v from the BOTTOM - turned here (v = 1 -
// v); a face may have more than three corners - cut into a fan of triangles; a corner is three numbers
// (position / picture / normal), each its own list - corners with the same three become one; the format
// has no word for a one-sided surface, and files in the wild wind their faces either way - every OBJ
// material is drawn from both sides.

#include "Model3D.h"

#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>

#include <cmath>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#define FAST_OBJ_IMPLEMENTATION
#include "fast_obj.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace sanko3d {

namespace {

struct ObjFiles
{
    qint64 bytes = 0;
    QStringList files; // every file the library opened (the .obj, its .mtl), absolute, in that order
};

void *openFile(const char *path, void *user)
{
    QFile *file = new QFile(QString::fromUtf8(path));
    if (!file->open(QIODevice::ReadOnly)) {
        delete file;
        return nullptr;
    }
    if (user) {
        ObjFiles *files = static_cast<ObjFiles *>(user);
        const QString absolute = QFileInfo(*file).absoluteFilePath();
        if (!files->files.contains(absolute))
            files->files.append(absolute);
    }
    return file;
}

void closeFile(void *file, void *)
{
    delete static_cast<QFile *>(file);
}

size_t readFile(void *file, void *destination, size_t bytes, void *user)
{
    const qint64 n = static_cast<QFile *>(file)->read(static_cast<char *>(destination), qint64(bytes));
    if (n > 0 && user)
        static_cast<ObjFiles *>(user)->bytes += n;
    return n > 0 ? size_t(n) : 0;
}

unsigned long sizeOfFile(void *file, void *)
{
    return static_cast<unsigned long>(static_cast<QFile *>(file)->size());
}

struct MeshHolder
{
    fastObjMesh *mesh = nullptr;
    ~MeshHolder()
    {
        if (mesh)
            fast_obj_destroy(mesh);
    }
};

struct CornerKey
{
    quint32 p, t, n;
    bool operator==(const CornerKey &o) const { return p == o.p && t == o.t && n == o.n; }
};

size_t qHash(const CornerKey &k, size_t seed = 0)
{
    return qHashMulti(seed, k.p, k.t, k.n);
}

} // namespace

bool readObj(const QString &path, Model *out, QString *error, ReadTiming *timing, const ReadOptions &options)
{
    const QString fileName = QFileInfo(path).fileName();
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    QElapsedTimer clock;
    clock.start();
    ObjFiles files;
    fastObjCallbacks callbacks;
    callbacks.file_open = &openFile;
    callbacks.file_close = &closeFile;
    callbacks.file_read = &readFile;
    callbacks.file_size = &sizeOfFile;
    MeshHolder holder;
    const QByteArray pathUtf8 = QFileInfo(path).absoluteFilePath().toUtf8();
    holder.mesh = fast_obj_read_with_callbacks(pathUtf8.constData(), &callbacks, &files);
    if (!holder.mesh)
        return fail(QStringLiteral("%1 cannot be opened").arg(fileName));
    const fastObjMesh *mesh = holder.mesh;
    const double fileMs = clock.nsecsElapsed() / 1e6;
    if (mesh->face_count == 0 || mesh->position_count <= 1)
        return fail(QStringLiteral("%1 has no surfaces to show").arg(fileName));

    // THE MATERIALS, and the pictures their map_Kd names (each decoded once).
    Model model;
    model.name = QFileInfo(path).completeBaseName();
    model.format = QStringLiteral("OBJ");
    // The files read so far: the .obj first, then its .mtl; its pictures join as they are decoded.
    model.files << QFileInfo(path).absoluteFilePath();
    for (const QString &opened : std::as_const(files.files))
        if (!model.files.contains(opened))
            model.files << opened;
    double texturesMs = 0;
    int unreadPictures = 0, fallbacks = 0, seeThrough = 0;
    QHash<unsigned int, int> pictureOf;
    // fast_obj's material -> the model's; -1 for one a face names but no .mtl describes (fast_obj makes a
    // stand-in for it, `fallback`): those faces take the one grey "no material" below.
    QVector<int> materialOf(int(mesh->material_count), -1);
    for (unsigned int i = 0; i < mesh->material_count; ++i) {
        const fastObjMaterial &m = mesh->materials[i];
        if (m.fallback) {
            ++fallbacks;
            continue;
        }
        Material made;
        made.name = m.name ? QString::fromUtf8(m.name) : QStringLiteral("material %1").arg(i + 1);
        made.base = QVector4D(m.Kd[0], m.Kd[1], m.Kd[2], 1.0f);
        made.doubleSided = true;
        materialOf[int(i)] = int(model.materials.size());
        if (m.d < 1.0f)
            ++seeThrough;
        if (m.map_Kd > 0 && m.map_Kd < mesh->texture_count) {
            const auto known = pictureOf.constFind(m.map_Kd);
            if (known != pictureOf.constEnd()) {
                made.texture = known.value();
            } else {
                QElapsedTimer t;
                t.start();
                const fastObjTexture &map = mesh->textures[m.map_Kd];
                const QImage picture = map.path ? detail::readPictureFor(model, options, QString::fromUtf8(map.path),
                                                                         &files.bytes)
                                                : QImage();
                texturesMs += t.nsecsElapsed() / 1e6;
                int index = -1;
                if (picture.isNull()) {
                    ++unreadPictures;
                } else {
                    index = int(model.textures.size());
                    model.textures.append(picture);
                }
                pictureOf.insert(m.map_Kd, index);
                made.texture = index;
            }
            // A material with a picture and a black Kd (some exporters write 0 0 0 beside map_Kd) would
            // show black: the picture is its colour then.
            if (made.texture >= 0 && m.Kd[0] <= 0.0f && m.Kd[1] <= 0.0f && m.Kd[2] <= 0.0f)
                made.base = QVector4D(1.0f, 1.0f, 1.0f, 1.0f);
        }
        model.materials.append(made);
    }
    int plainMaterial = -1;
    auto materialFor = [&](unsigned int index) {
        if (index < mesh->material_count && materialOf.at(int(index)) >= 0)
            return materialOf.at(int(index));
        if (plainMaterial < 0) {
            Material plain;
            plain.name = QStringLiteral("no material");
            plain.base = QVector4D(0.8f, 0.8f, 0.8f, 1.0f);
            plain.doubleSided = true;
            plainMaterial = int(model.materials.size());
            model.materials.append(plain);
        }
        return plainMaterial;
    };

    // THE CORNERS AND TRIANGLES.
    clock.restart();
    detail::PartBuilder parts;
    QHash<CornerKey, quint32> cornerOf;
    cornerOf.reserve(qsizetype(mesh->index_count));
    model.vertices.reserve(qsizetype(mesh->position_count));
    auto corner = [&](const fastObjIndex &index) -> quint32 {
        const CornerKey key{quint32(index.p), quint32(index.t), quint32(index.n)};
        const auto known = cornerOf.constFind(key);
        if (known != cornerOf.constEnd())
            return known.value();
        Vertex v;
        if (key.p < mesh->position_count) {
            v.px = mesh->positions[key.p * 3];
            v.py = mesh->positions[key.p * 3 + 1];
            v.pz = mesh->positions[key.p * 3 + 2];
        }
        if (key.t > 0 && key.t < mesh->texcoord_count) {
            v.u = mesh->texcoords[key.t * 2];
            v.v = 1.0f - mesh->texcoords[key.t * 2 + 1]; // an OBJ counts v from the bottom
        }
        if (key.n > 0 && key.n < mesh->normal_count) {
            v.nx = mesh->normals[key.n * 3];
            v.ny = mesh->normals[key.n * 3 + 1];
            v.nz = mesh->normals[key.n * 3 + 2];
            const float length = std::sqrt(v.nx * v.nx + v.ny * v.ny + v.nz * v.nz);
            if (length > 1e-20f) {
                v.nx /= length;
                v.ny /= length;
                v.nz /= length;
            }
        } else {
            v.nx = v.ny = v.nz = 0.0f; // made after the read (fillMissingNormals)
        }
        const quint32 made = quint32(model.vertices.size());
        model.vertices.append(v);
        cornerOf.insert(key, made);
        return made;
    };
    unsigned int at = 0;
    for (unsigned int f = 0; f < mesh->face_count; ++f) {
        const unsigned int corners = mesh->face_vertices[f];
        if (at + corners > mesh->index_count)
            break;
        if (corners >= 3) {
            const int material = materialFor(mesh->face_materials ? mesh->face_materials[f] : 0);
            const quint32 first = corner(mesh->indices[at]);
            quint32 previous = corner(mesh->indices[at + 1]);
            for (unsigned int k = 2; k < corners; ++k) {
                const quint32 next = corner(mesh->indices[at + k]);
                parts.add(material, first, previous, next);
                previous = next;
            }
        }
        at += corners;
    }
    parts.finish(model);
    if (model.indices.isEmpty())
        return fail(QStringLiteral("%1 has no surfaces to show").arg(fileName));
    detail::fillMissingNormals(model.vertices, model.indices);
    detail::measureBounds(model);
    const double geometryMs = clock.nsecsElapsed() / 1e6;

    if (plainMaterial >= 0)
        model.notes << (int(mesh->material_count) == fallbacks
                            ? QStringLiteral("No .mtl file was found beside it: it is shown in one grey")
                            : QStringLiteral("Some of its faces name a material its .mtl file does not have: they "
                                             "show grey"));
    if (unreadPictures > 0)
        model.notes << (unreadPictures == 1
                            ? QStringLiteral("1 picture could not be read: its material shows its colour alone")
                            : QStringLiteral("%1 pictures could not be read: their materials show their colour alone")
                                  .arg(unreadPictures));
    if (seeThrough > 0)
        model.notes << QStringLiteral("Its see-through materials are shown solid");
    if (mesh->color_count > 1)
        model.notes << QStringLiteral("Its colours painted on the corners (vertex colours) are not shown");
    model.id = detail::nextModelId();
    if (timing) {
        timing->fileMs = fileMs;
        timing->geometryMs = geometryMs;
        timing->texturesMs = texturesMs;
        timing->fileBytes = files.bytes;
    }
    *out = model;
    return true;
}

} // namespace sanko3d

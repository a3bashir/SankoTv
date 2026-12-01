// glTF 2.0 (.gltf with its .bin and pictures, and .glb) into a sanko3d::Model, through cgltf (MIT, one C
// header: app/third_party/cgltf, its notice in app/docs/licensing/THIRD-PARTY-NOTICES.md). Camera Phase 3,
// round 3A. Every file is opened with QFile - cgltf's own opener is the C library's, which on Windows
// cannot open a path outside the system's code page (a folder named in Arabic or Japanese).

#include "Model3D.h"

#include <QByteArray>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QUrl>

#include <cmath>
#include <cstdlib>
#include <cstring>

#if defined(_MSC_VER)
#pragma warning(push, 0)
#endif
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#define CGLTF_IMPLEMENTATION
#include "cgltf.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

namespace sanko3d {

namespace {

struct FileTally
{
    qint64 bytes = 0;
    QStringList files; // every file the library opened through readWholeFile (a .gltf's .bin), absolute
};

cgltf_result readWholeFile(const cgltf_memory_options *, const cgltf_file_options *options, const char *path,
                           cgltf_size *size, void **data)
{
    QFile file(QString::fromUtf8(path));
    if (!file.open(QIODevice::ReadOnly))
        return cgltf_result_file_not_found;
    const qint64 length = file.size();
    void *bytes = std::malloc(size_t(qMax<qint64>(length, 1)));
    if (!bytes)
        return cgltf_result_out_of_memory;
    if (file.read(static_cast<char *>(bytes), length) != length) {
        std::free(bytes);
        return cgltf_result_io_error;
    }
    if (options && options->user_data) {
        FileTally *tally = static_cast<FileTally *>(options->user_data);
        tally->bytes += length;
        const QString absolute = QFileInfo(file).absoluteFilePath();
        if (!tally->files.contains(absolute))
            tally->files.append(absolute);
    }
    if (size)
        *size = cgltf_size(length);
    *data = bytes;
    return cgltf_result_success;
}

void releaseWholeFile(const cgltf_memory_options *, const cgltf_file_options *, void *data)
{
    std::free(data);
}

struct DataHolder
{
    cgltf_data *data = nullptr;
    ~DataHolder()
    {
        if (data)
            cgltf_free(data);
    }
};

// What a model may ask for that SankoTV does not read: the words for the refusal, or empty.
QString refusalFor(const QByteArray &extension)
{
    if (extension == "KHR_draco_mesh_compression")
        return QStringLiteral("its meshes are compressed with Draco");
    if (extension == "EXT_meshopt_compression" || extension == "KHR_meshopt_compression")
        return QStringLiteral("its meshes are compressed with meshopt");
    if (extension == "KHR_texture_basisu")
        return QStringLiteral("its pictures are KTX2 (Basis) files");
    return QString();
}

Wrap wrapOf(cgltf_wrap_mode mode)
{
    return mode == cgltf_wrap_mode_clamp_to_edge ? Wrap::Clamp
        : mode == cgltf_wrap_mode_mirrored_repeat ? Wrap::Mirror : Wrap::Repeat;
}

struct Reading
{
    const cgltf_data *data = nullptr;
    QString folder;
    Model model;
    detail::PartBuilder parts;
    QHash<const cgltf_image *, int> pictureOf;
    FileTally *tally = nullptr;
    ReadOptions options;
    double texturesMs = 0;
    int defaultMaterial = -1;
    int skippedPrimitives = 0, unreadPictures = 0, secondUvSets = 0, uvTransforms = 0, blended = 0;
    bool vertexColours = false, morphs = false, skinned = false;
    QString error;
};

// A material's base colour picture, decoded once however many materials use it; -1 when it has none
// that can be read (counted in unreadPictures).
int pictureFor(Reading &r, const cgltf_texture *texture)
{
    if (!texture || !texture->image)
        return -1;
    const cgltf_image *image = texture->image;
    const auto known = r.pictureOf.constFind(image);
    if (known != r.pictureOf.constEnd())
        return known.value();
    QElapsedTimer t;
    t.start();
    QImage picture;
    if (image->buffer_view && image->buffer_view->buffer && image->buffer_view->buffer->data) {
        const cgltf_buffer_view *view = image->buffer_view;
        const char *bytes = view->data ? static_cast<const char *>(view->data)
                                       : static_cast<const char *>(view->buffer->data) + view->offset;
        picture = detail::readPictureFor(r.model, r.options, QByteArray::fromRawData(bytes, qsizetype(view->size)));
    } else if (image->uri) {
        const QByteArray uri(image->uri);
        if (uri.startsWith("data:")) {
            const qsizetype comma = uri.indexOf(',');
            if (comma > 0)
                picture = detail::readPictureFor(r.model, r.options, QByteArray::fromBase64(uri.mid(comma + 1)));
        } else {
            const QString name = QUrl::fromPercentEncoding(uri);
            picture = detail::readPictureFor(r.model, r.options, QDir(r.folder).filePath(name),
                                             r.tally ? &r.tally->bytes : nullptr);
        }
    }
    r.texturesMs += t.nsecsElapsed() / 1e6;
    int index = -1;
    if (picture.isNull()) {
        ++r.unreadPictures;
    } else {
        index = int(r.model.textures.size());
        r.model.textures.append(picture);
    }
    r.pictureOf.insert(image, index);
    return index;
}

void readMaterials(Reading &r)
{
    const cgltf_data *d = r.data;
    bool otherPictures = false;
    for (cgltf_size i = 0; i < d->materials_count; ++i) {
        const cgltf_material &m = d->materials[i];
        Material out;
        out.name = m.name ? QString::fromUtf8(m.name) : QStringLiteral("material %1").arg(i + 1);
        const cgltf_texture_view *view = nullptr;
        if (m.has_pbr_metallic_roughness) {
            const cgltf_float *c = m.pbr_metallic_roughness.base_color_factor;
            out.base = QVector4D(c[0], c[1], c[2], c[3]);
            view = &m.pbr_metallic_roughness.base_color_texture;
            otherPictures = otherPictures || m.pbr_metallic_roughness.metallic_roughness_texture.texture;
        } else if (m.has_pbr_specular_glossiness) {
            const cgltf_float *c = m.pbr_specular_glossiness.diffuse_factor;
            out.base = QVector4D(c[0], c[1], c[2], c[3]);
            view = &m.pbr_specular_glossiness.diffuse_texture;
        }
        otherPictures = otherPictures || m.normal_texture.texture || m.occlusion_texture.texture
            || m.emissive_texture.texture;
        if (view && view->texture) {
            if (view->texcoord != 0)
                ++r.secondUvSets;
            if (view->has_transform)
                ++r.uvTransforms;
            out.texture = pictureFor(r, view->texture);
            if (view->texture->sampler) {
                out.wrapU = wrapOf(view->texture->sampler->wrap_s);
                out.wrapV = wrapOf(view->texture->sampler->wrap_t);
            }
        }
        out.doubleSided = m.double_sided != 0;
        if (m.alpha_mode == cgltf_alpha_mode_mask) {
            out.cutOut = true;
            out.cutoff = m.alpha_cutoff;
        } else if (m.alpha_mode == cgltf_alpha_mode_blend) {
            out.cutOut = true;
            out.cutoff = 0.5f;
            ++r.blended;
        }
        r.model.materials.append(out);
    }
    if (otherPictures)
        r.model.notes << QStringLiteral("Its materials' other pictures (normal, roughness, metal, emission) are not "
                                        "used: each shows its base colour");
}

int materialIndex(Reading &r, const cgltf_material *material)
{
    if (material)
        return int(material - r.data->materials);
    if (r.defaultMaterial < 0) {
        Material plain;
        plain.name = QStringLiteral("no material");
        r.defaultMaterial = int(r.model.materials.size());
        r.model.materials.append(plain);
    }
    return r.defaultMaterial;
}

bool readPrimitive(Reading &r, const cgltf_primitive &prim, const cgltf_float *m)
{
    if (prim.type != cgltf_primitive_type_triangles && prim.type != cgltf_primitive_type_triangle_strip
        && prim.type != cgltf_primitive_type_triangle_fan) {
        ++r.skippedPrimitives; // points and lines: nothing to fill
        return true;
    }
    const cgltf_accessor *positions = cgltf_find_accessor(&prim, cgltf_attribute_type_position, 0);
    if (!positions || positions->count == 0)
        return true;
    if (prim.has_draco_mesh_compression && !positions->buffer_view) {
        r.error = refusalFor("KHR_draco_mesh_compression");
        return false;
    }
    if (cgltf_num_components(positions->type) != 3) {
        r.error = QStringLiteral("a mesh's positions are not three numbers each");
        return false;
    }
    const cgltf_accessor *normals = cgltf_find_accessor(&prim, cgltf_attribute_type_normal, 0);
    const cgltf_accessor *uvs = cgltf_find_accessor(&prim, cgltf_attribute_type_texcoord, 0);
    r.vertexColours = r.vertexColours || cgltf_find_accessor(&prim, cgltf_attribute_type_color, 0);
    r.morphs = r.morphs || prim.targets_count > 0;
    const cgltf_size count = positions->count;
    if (normals && (normals->count != count || cgltf_num_components(normals->type) != 3))
        normals = nullptr;
    if (uvs && (uvs->count != count || cgltf_num_components(uvs->type) != 2))
        uvs = nullptr;

    QVector<cgltf_float> p(qsizetype(count * 3)), n, t;
    if (cgltf_accessor_unpack_floats(positions, p.data(), count * 3) != count * 3) {
        r.error = QStringLiteral("a mesh's positions cannot be read");
        return false;
    }
    if (normals) {
        n.resize(qsizetype(count * 3));
        if (cgltf_accessor_unpack_floats(normals, n.data(), count * 3) != count * 3)
            n.clear();
    }
    if (uvs) {
        t.resize(qsizetype(count * 2));
        if (cgltf_accessor_unpack_floats(uvs, t.data(), count * 2) != count * 2)
            t.clear();
    }

    // The part's place worked in: positions by the node's matrix (column-major, as glTF writes it: row r,
    // column c is m[c * 4 + r]), normals by the transpose of its inverse - its COFACTORS, row by row (the
    // inverse's transpose times the determinant: the size falls out in the normalising below, the sign is
    // put back by the determinant's). A part scaled unevenly keeps its normals square to its faces so.
    const float c00 = m[5] * m[10] - m[9] * m[6], c01 = m[9] * m[2] - m[1] * m[10], c02 = m[1] * m[6] - m[5] * m[2];
    const float c10 = m[8] * m[6] - m[4] * m[10], c11 = m[0] * m[10] - m[8] * m[2], c12 = m[4] * m[2] - m[0] * m[6];
    const float c20 = m[4] * m[9] - m[8] * m[5], c21 = m[8] * m[1] - m[0] * m[9], c22 = m[0] * m[5] - m[4] * m[1];
    const float determinant = m[0] * c00 + m[4] * c01 + m[8] * c02;
    const float sign = determinant < 0.0f ? -1.0f : 1.0f;
    const quint32 base = quint32(r.model.vertices.size());
    r.model.vertices.resize(qsizetype(base + count));
    Vertex *out = r.model.vertices.data() + base;
    for (cgltf_size i = 0; i < count; ++i) {
        const float x = p[i * 3], y = p[i * 3 + 1], z = p[i * 3 + 2];
        Vertex &v = out[i];
        v.px = m[0] * x + m[4] * y + m[8] * z + m[12];
        v.py = m[1] * x + m[5] * y + m[9] * z + m[13];
        v.pz = m[2] * x + m[6] * y + m[10] * z + m[14];
        if (!n.isEmpty()) {
            const float a = n[i * 3], b = n[i * 3 + 1], c = n[i * 3 + 2];
            float nx = (c00 * a + c01 * b + c02 * c) * sign;
            float ny = (c10 * a + c11 * b + c12 * c) * sign;
            float nz = (c20 * a + c21 * b + c22 * c) * sign;
            const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (length > 1e-20f) {
                nx /= length;
                ny /= length;
                nz /= length;
            }
            v.nx = nx;
            v.ny = ny;
            v.nz = nz;
        } else {
            v.nx = v.ny = v.nz = 0.0f; // made after the read (fillMissingNormals)
        }
        if (!t.isEmpty()) {
            v.u = t[i * 2];
            v.v = t[i * 2 + 1]; // glTF's v is 0 at the picture's top: the model's own way
        }
    }

    QVector<quint32> index;
    if (prim.indices) {
        index.resize(qsizetype(prim.indices->count));
        if (cgltf_accessor_unpack_indices(prim.indices, index.data(), sizeof(quint32), prim.indices->count)
            != prim.indices->count) {
            r.error = QStringLiteral("a mesh's triangles cannot be read");
            return false;
        }
    } else {
        index.resize(qsizetype(count));
        for (cgltf_size i = 0; i < count; ++i)
            index[qsizetype(i)] = quint32(i);
    }
    const int material = materialIndex(r, prim.material);
    const bool mirrored = determinant < 0.0f; // a mirrored part: its triangles turn the other way
    auto triangle = [&](quint32 a, quint32 b, quint32 c) {
        if (a >= count || b >= count || c >= count)
            return;
        if (mirrored)
            r.parts.add(material, base + a, base + c, base + b);
        else
            r.parts.add(material, base + a, base + b, base + c);
    };
    if (prim.type == cgltf_primitive_type_triangles) {
        for (qsizetype i = 0; i + 2 < index.size(); i += 3)
            triangle(index.at(i), index.at(i + 1), index.at(i + 2));
    } else if (prim.type == cgltf_primitive_type_triangle_strip) {
        for (qsizetype i = 0; i + 2 < index.size(); ++i) {
            if (i % 2 == 0)
                triangle(index.at(i), index.at(i + 1), index.at(i + 2));
            else
                triangle(index.at(i + 1), index.at(i), index.at(i + 2));
        }
    } else {
        for (qsizetype i = 1; i + 1 < index.size(); ++i)
            triangle(index.at(0), index.at(i), index.at(i + 1));
    }
    return true;
}

bool readNode(Reading &r, const cgltf_node *node, int depth)
{
    if (!node || depth > 256)
        return true;
    if (node->mesh) {
        cgltf_float matrix[16];
        cgltf_node_transform_world(node, matrix);
        r.skinned = r.skinned || node->skin;
        for (cgltf_size i = 0; i < node->mesh->primitives_count; ++i)
            if (!readPrimitive(r, node->mesh->primitives[i], matrix))
                return false;
    }
    for (cgltf_size i = 0; i < node->children_count; ++i)
        if (!readNode(r, node->children[i], depth + 1))
            return false;
    return true;
}

} // namespace

bool readGltf(const QString &path, Model *out, QString *error, ReadTiming *timing, const ReadOptions &readOptions)
{
    const QString fileName = QFileInfo(path).fileName();
    auto fail = [&](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    QElapsedTimer clock;
    clock.start();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("%1 cannot be opened").arg(fileName));
    const QByteArray bytes = file.readAll();
    file.close();
    FileTally tally;
    tally.bytes = bytes.size();
    cgltf_options options;
    std::memset(&options, 0, sizeof(options));
    options.file.read = &readWholeFile;
    options.file.release = &releaseWholeFile;
    options.file.user_data = &tally;
    DataHolder holder;
    if (cgltf_parse(&options, bytes.constData(), cgltf_size(bytes.size()), &holder.data) != cgltf_result_success
        || !holder.data)
        return fail(QStringLiteral("%1 is not a glTF file SankoTV can read (it may be damaged, or not glTF 2.0)")
                        .arg(fileName));
    cgltf_data *data = holder.data;

    // REFUSED BEFORE ANYTHING IS LOADED: what the file says it cannot be shown without.
    QStringList unknownNeeds;
    for (cgltf_size i = 0; i < data->extensions_required_count; ++i) {
        const QByteArray need(data->extensions_required[i]);
        const QString why = refusalFor(need);
        if (!why.isEmpty())
            return fail(QStringLiteral("%1 cannot be imported: %2, which SankoTV does not read. Export it again "
                                       "without that.").arg(fileName, why));
        if (need != "KHR_mesh_quantization" && need != "KHR_texture_transform" && !need.startsWith("KHR_materials_")
            && need != "KHR_lights_punctual")
            unknownNeeds << QString::fromUtf8(need);
    }

    const QByteArray pathUtf8 = path.toUtf8();
    const cgltf_result loaded = cgltf_load_buffers(&options, data, pathUtf8.constData());
    if (loaded != cgltf_result_success)
        return fail(loaded == cgltf_result_file_not_found
                        ? QStringLiteral("%1 names a file beside it (its .bin) that is not there").arg(fileName)
                        : QStringLiteral("%1's data cannot be read (it may be damaged)").arg(fileName));
    if (cgltf_validate(data) != cgltf_result_success)
        return fail(QStringLiteral("%1 is damaged: its data does not fit together").arg(fileName));
    const double fileMs = clock.nsecsElapsed() / 1e6;

    clock.restart();
    Reading r;
    r.data = data;
    r.folder = QFileInfo(path).absolutePath();
    r.tally = &tally;
    r.options = readOptions;
    // The files read so far: the model's own, then what it keeps its data in (a .gltf's .bin). Its
    // pictures join the list as they are decoded (readPictureFor).
    r.model.files << QFileInfo(path).absoluteFilePath();
    for (const QString &beside : std::as_const(tally.files))
        if (!r.model.files.contains(beside))
            r.model.files << beside;
    r.model.name = QFileInfo(path).completeBaseName();
    r.model.format = data->file_type == cgltf_file_type_glb ? QStringLiteral("GLB") : QStringLiteral("glTF");
    readMaterials(r);
    const double materialsMs = clock.nsecsElapsed() / 1e6;

    clock.restart();
    bool ok = true;
    if (data->scene || data->scenes_count > 0) {
        const cgltf_scene *scene = data->scene ? data->scene : &data->scenes[0];
        for (cgltf_size i = 0; ok && i < scene->nodes_count; ++i)
            ok = readNode(r, scene->nodes[i], 0);
    } else {
        for (cgltf_size i = 0; ok && i < data->nodes_count; ++i)
            if (!data->nodes[i].parent)
                ok = readNode(r, &data->nodes[i], 0);
    }
    if (!ok)
        return fail(QStringLiteral("%1 cannot be imported: %2").arg(fileName, r.error));
    r.parts.finish(r.model);
    if (r.model.indices.isEmpty())
        return fail(QStringLiteral("%1 has no surfaces to show").arg(fileName));
    detail::fillMissingNormals(r.model.vertices, r.model.indices);
    detail::measureBounds(r.model);
    const double geometryMs = clock.nsecsElapsed() / 1e6;

    if (r.blended > 0)
        r.model.notes << QStringLiteral("Its see-through materials are cut out where they are less than half solid, "
                                        "not blended");
    if (r.unreadPictures > 0)
        r.model.notes << (r.unreadPictures == 1
                              ? QStringLiteral("1 picture could not be read: its material shows its colour alone")
                              : QStringLiteral("%1 pictures could not be read: their materials show their colour alone")
                                    .arg(r.unreadPictures));
    if (r.secondUvSets > 0 || r.uvTransforms > 0)
        r.model.notes << QStringLiteral("Some pictures are placed by a second set of coordinates or a transform, which "
                                        "is not read: they may sit wrongly");
    if (r.vertexColours)
        r.model.notes << QStringLiteral("Its colours painted on the corners (vertex colours) are not shown");
    if (r.skinned || r.morphs || data->animations_count > 0)
        r.model.notes << QStringLiteral("It is shown as it stands in the file: its skeleton, shapes and animations are "
                                        "not played");
    if (r.skippedPrimitives > 0)
        r.model.notes << QStringLiteral("Its points and lines are not drawn");
    if (!unknownNeeds.isEmpty())
        r.model.notes << QStringLiteral("It asks for %1, which SankoTV does not know: it may not look right")
                             .arg(unknownNeeds.join(QStringLiteral(", ")));
    r.model.id = detail::nextModelId();
    if (timing) {
        timing->fileMs = fileMs;
        timing->geometryMs = geometryMs + (materialsMs - r.texturesMs);
        timing->texturesMs = r.texturesMs;
        timing->fileBytes = tally.bytes;
    }
    *out = r.model;
    return true;
}

} // namespace sanko3d

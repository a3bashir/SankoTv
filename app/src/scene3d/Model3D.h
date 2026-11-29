#pragma once

// A 3D MODEL AS SANKOTV HOLDS IT (Camera Phase 3, round 3A - the drawing engine, no UI yet; Figma C3-1
// 770:757, the user's answers of 2026-11-29). A model file (glTF / GLB through cgltf, OBJ with its .mtl
// through fast_obj) is read once into ONE list of corners and ONE list of triangles, in the model's own
// space with every part's place already worked in, plus its materials and the pictures they use. The
// drawing side (ModelRenderer) takes it from here; nothing in this file knows a graphics API.
//
// WHAT IS READ: positions, normals (made here when the file has none), the first set of texture
// coordinates, each material's base colour and base colour picture (PNG / JPEG, read by QImage), its
// double-sided and cut-out switches. WHAT IS LEFT OUT, said in Model::notes: the other pictures of a
// material (normal, roughness, metal, emission), vertex colours, skins, morph targets, animations,
// cameras and lights of the file. WHAT IS REFUSED, with the reason as the error: compressed meshes
// (Draco, meshopt) and KTX2 / Basis pictures - each would need a library of its own (C3-1 section 8).

#include <QImage>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QVector3D>
#include <QVector4D>

namespace sanko3d {

// One corner: where, which way its surface faces, where in the picture. 32 bytes, as it goes to the
// graphics card. `v` is 0 at the picture's TOP row for every format (glTF's way; an OBJ's is turned).
struct Vertex
{
    float px = 0, py = 0, pz = 0;
    float nx = 0, ny = 0, nz = 1;
    float u = 0, v = 0;
};

enum class Wrap { Repeat, Mirror, Clamp };

struct Material
{
    QString name;
    QVector4D base{1.0f, 1.0f, 1.0f, 1.0f}; // base colour (and how solid), as the file gives it
    int texture = -1;                       // its base colour picture in Model::textures, or -1
    Wrap wrapU = Wrap::Repeat, wrapV = Wrap::Repeat;
    bool doubleSided = false; // drawn from both sides (every OBJ material is: the format has no word for it)
    bool cutOut = false;      // see-through where the colour's alpha is under `cutoff` (never blended)
    float cutoff = 0.5f;
};

// A run of triangles with one material: `count` indices from `first`.
struct Part
{
    quint32 first = 0;
    quint32 count = 0;
    int material = 0;
};

struct Model
{
    QString name;   // the file's name without its ending
    QString format; // "glTF", "GLB" or "OBJ"
    QVector<Vertex> vertices;
    QVector<quint32> indices; // three to a triangle, counter-clockwise seen from outside
    QVector<Part> parts;      // one per material used, in the materials' order
    QVector<Material> materials;
    QVector<QImage> textures; // Format_RGBA8888, as decoded
    QVector3D boundsMin, boundsMax;
    QStringList notes; // what of the file is not shown, in plain words
    quint64 id = 0;    // its own number, new for every model read (the drawing side keeps its copies by it)

    int triangleCount() const { return int(indices.size() / 3); }
    QVector3D centre() const { return (boundsMin + boundsMax) * 0.5f; }
    float radius() const { return (boundsMax - boundsMin).length() * 0.5f; } // of the ball around it
    qint64 geometryBytes() const
    {
        return qint64(vertices.size()) * qint64(sizeof(Vertex)) + qint64(indices.size()) * qint64(sizeof(quint32));
    }
    qint64 textureBytes() const
    {
        qint64 n = 0;
        for (const QImage &t : textures)
            n += t.sizeInBytes();
        return n;
    }
};

// How long the parts of a read took (milliseconds) - measurements for the round's report, never a check.
struct ReadTiming
{
    double fileMs = 0;     // reading the file's bytes and parsing them (the library's part)
    double geometryMs = 0; // making the corners and triangles
    double texturesMs = 0; // decoding the pictures
    qint64 fileBytes = 0;  // the model file and every file it names that was read
};

// Reads `path` by its ending (.glb, .gltf, .obj - any case). False with `*error` in plain words when it
// cannot be read or holds something refused; `*out` is untouched then.
bool readModel(const QString &path, Model *out, QString *error, ReadTiming *timing = nullptr);
bool readGltf(const QString &path, Model *out, QString *error, ReadTiming *timing = nullptr);
bool readObj(const QString &path, Model *out, QString *error, ReadTiming *timing = nullptr);

// The file endings readModel takes, lower case, without the dot.
QStringList modelFileEndings();

// Shared by the readers (Model3D.cpp).
namespace detail {
quint64 nextModelId();
// One picture decoded to Format_RGBA8888: from a file (a path that may hold any Unicode) or from bytes.
// Null when it is not a picture QImage reads.
QImage readPicture(const QString &path, qint64 *bytesRead = nullptr);
QImage readPicture(const QByteArray &bytes);
// Corners with no normal (0, 0, 0) get one: the average of their triangles' faces, weighted by area.
void fillMissingNormals(QVector<Vertex> &vertices, const QVector<quint32> &indices);
// The box around every corner; false when there is none.
bool measureBounds(Model &model);
// Triangles gathered per material while reading, then laid end to end as the model's parts.
struct PartBuilder
{
    QVector<QVector<quint32>> byMaterial;
    void add(int material, quint32 a, quint32 b, quint32 c)
    {
        if (material >= byMaterial.size())
            byMaterial.resize(material + 1);
        byMaterial[material] << a << b << c;
    }
    void finish(Model &model) const;
};
} // namespace detail

} // namespace sanko3d

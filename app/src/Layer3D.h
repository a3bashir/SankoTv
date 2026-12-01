#pragma once

// THE 3D LAYER'S PICTURE (Camera Phase 3, round 3B, 2026-11-29; Figma C3-1 770:757 section 2, the user's
// answers A and B). A layer of type "model3d" (StoryboardModel.h, Layer::model) shows a model file; its
// pixels are the model's picture. This is the ONE place SankoTV reads a model for a layer and draws that
// picture: Import 3D Model..., and every redraw the stage asks for - a new margin, a new project size, the
// layer copied to a panel with another stage, its file located again. The canvas, the film, the exports and
// the thumbnails never come here: they show the picture kept, as they show a drawing.
//
// OPENGL IS SWITCHED ON ONLY WHEN A PROJECT HAS A 3D LAYER (the user's answer A, after round 3A measured the
// graphics driver taking some 107 MB of the process the moment its context is made): nothing here makes the
// renderer until a 3D layer's picture has to be drawn, so a project without one never pays it, and opening
// a project whose 3D layers have their pictures saved draws nothing either. close() - a project closed, the
// window gone - lets it go again.
//
// IMPORTED PICTURES ARE CAPPED AT 2K (answer B): every model is read with sanko3d::kImportedPictureSide, and
// the import says so in a grey note when a picture was larger.
//
// The GUI thread's, like the renderer under it. No widgets here.

#include "StoryboardModel.h"

#include <QImage>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>

#include <memory>

namespace layer3d {

// The layer type's name in a Layer and in the project file.
inline QString typeName()
{
    return QStringLiteral("model3d");
}

// What a model file is, read once (Host::read).
struct ModelFacts
{
    bool ok = false;
    QString error;              // why it cannot be read, in plain words (the reader's)
    QString name;               // the file's name without its ending: the layer's name
    QString format;             // "glTF", "GLB", "OBJ"
    QStringList files;          // every file it is read from, absolute, its own first
    int triangles = 0;
    int picturesMadeSmaller = 0; // pictures larger than the cap, kept at the cap
    int largestPictureSide = 0;  // the longest side any of its pictures had in the file
    QStringList notes;          // what of the file is not shown, in plain words
};

// The grey note an import says (StoryboardPage::importModelToPanel), e.g.
//   "Room imported as a 3D layer"
//   "Statue imported as a 3D layer: its 4096 px picture is kept at 2K (2048 px)"
//   "Facade imported as a 3D layer: 3 of its pictures, up to 4096 px, are kept at 2K (2048 px)"
QString importedNote(const QString &layerName, const ModelFacts &facts);

class Host
{
public:
    static Host &instance();
    ~Host();
    Host(const Host &) = delete;
    Host &operator=(const Host &) = delete;

    // Reads the model at `file` (kept in memory until rest()) with the cap on its pictures.
    ModelFacts read(const QString &file);
    // What was learnt of `file` the last time it was read in this run of the app, without reading it
    // again: ok false when it has not been.
    ModelFacts known(const QString &file) const;
    // Every file `file` is read from - from what is known, or by reading it now; its own file alone when
    // it cannot be read. For the save that copies a model into the project (ProjectIO::SaveData::modelSets).
    QStringList filesOf(const QString &file);
    // The model read at `original` has been copied, file for file, to `copy` (the project's own): what is
    // known of the one is known of the other, its files at their places beside the copy.
    void knownAlsoAt(const QString &original, const QString &copy);

    // THE PICTURE: `layer`'s model drawn for `panel`'s stage - the view worked out for the panel's frame,
    // the picture the whole stage (the frame and its margin) - and made the layer's pixels: a full image,
    // its tiles let go, its stage rectangle set. False with `*error` in plain words when the model cannot
    // be read or drawn; the layer is untouched then.
    bool draw(Layer *layer, const Panel &panel, QString *error = nullptr);
    // The same picture, not put anywhere.
    QImage picture(const Layer::Model3D &model, const QSize &frame, const QRect &stageInFrame, QString *error = nullptr);

    // The work is over: the models read, their copies on the graphics card and the drawing surfaces are
    // let go (round 3A measured the surfaces at 100 MB for a 1080p stage, 285 MB at 4K). OpenGL stays on.
    void rest();
    // The project has been closed: all of that, what was known of its models, and OpenGL off.
    void close();

    // True while the renderer and its OpenGL context exist.
    bool openGlOn() const;
    // What draws, as OpenGL names it; empty while OpenGL is off.
    QString driver() const;

    // For the checks: how often a model file was read, a picture drawn, and the renderer made, since the
    // app started; and a computer whose graphics driver has no OpenGL 3.3 (every draw is refused with the
    // renderer's own words, nothing is made).
    int modelsReadForTest() const;
    int picturesDrawnForTest() const;
    int renderersMadeForTest() const;
    void setNoOpenGlForTest(bool none);

private:
    Host();
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace layer3d

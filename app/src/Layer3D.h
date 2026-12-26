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

#include <QHash>
#include <QImage>
#include <QLineF>
#include <QPointF>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QtGlobal>

#include <cmath>
#include <memory>

namespace sanko3d {
class ModelRenderer;
}
namespace shotcam {
struct SetLayer;
}

namespace layer3d {

// The layer type's name in a Layer and in the project file.
inline QString typeName()
{
    return QStringLiteral("model3d");
}

// A file SankoTV reads as a 3D model, by its name's ending: .glb, .gltf, .obj - what Import 3D Model...
// offers, and what a drop on the window takes (round 3D). (In the header: the canvas asks it of a drop.)
inline bool isModelFileName(const QString &path)
{
    return path.endsWith(QLatin1String(".glb"), Qt::CaseInsensitive) || path.endsWith(QLatin1String(".gltf"), Qt::CaseInsensitive)
        || path.endsWith(QLatin1String(".obj"), Qt::CaseInsensitive);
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
    float radius = 0.0f;        // of the ball around it, in its own units (round 3C: the fitted distance)
    float lowest = 0.0f;        // its lowest point's height, in its own units (the 3D bar's Ground)
    shotcam::Vec3 half;         // the half of the box around it, in its own units (round 4D: its place on Top View's plan)
};

// THE 3D VIEW'S NUMBERS, AS SHOWN AND AS KEPT (round 3C; Figma C3-2 sections 1 and 7): orbit and roll run
// from -180 to 180 degrees (180 itself, never -180), tilt from -90 (straight below) to 90 (straight
// above), the lens from 18 to 135 mm.
// (In the header: the canvas works a ring's drag out with them, and the canvas is built into test
// programs that have no 3D engine to link.)
constexpr double kLensLeast = 18.0, kLensMost = 135.0;
inline double wrappedAngle(double degrees) // into (-180, 180]
{
    if (!std::isfinite(degrees))
        return 0.0;
    double a = std::fmod(degrees, 360.0);
    if (a > 180.0)
        a -= 360.0;
    else if (a <= -180.0)
        a += 360.0;
    return a == 0.0 ? 0.0 : a; // never "-0"
}
inline double boundedTilt(double degrees) // into [-90, 90]
{
    return std::isfinite(degrees) ? qBound(-90.0, degrees, 90.0) : 0.0;
}
inline double steppedAngle(double degrees, double step) // the nearest multiple of `step`, counted from 0
{
    return step > 0.0 ? std::round(degrees / step) * step : degrees;
}

// THE LOOK, THE SUN AND AN OUTLINE'S LINE (round 3D, 2026-12-01; Layer::Model3D look, sun, line). The four
// looks' names, as the 3D bar and the file's reader know them; the line's width in the stage's pixels,
// 0.5 to 20 (the bar's slider runs 1 to 10); where the sun is shown to come from when nobody has set it
// (sunShown: 318, the plain sun's own direction to the nearest degree).
constexpr int kLooks = 4;
constexpr double kLineLeast = 0.5, kLineMost = 20.0;
inline QString lookName(int look)
{
    static const char *const names[kLooks] = {"Shaded", "Clay", "Flat", "Outline"};
    return QLatin1String(names[qBound(0, look, kLooks - 1)]);
}
inline bool lookIsLit(int look) // the sun does something: Shaded and Clay
{
    return look == 0 || look == 1;
}
double sunShown(const Layer::Model3D &model); // 0 .. 359, whole degrees

// THE SHARP PICTURE OF A LAYER ITS KEYS MAKE LARGER (round 3D; Layer::modelSharp): how many times the
// stage's pixels each way it is drawn - the largest size its keys in use ask for, in quarter steps, never
// more than 4 times, 16 million pixels (64 MB, held in memory as long as the key is in use: a 1080p stage
// gets it up to 2.75 times) or 8192 along its longer side; 1 when it needs none.
constexpr double kSharpMost = 4.0, kSharpMostPixels = 16.0e6, kSharpMostSide = 8192.0;
double sharpByFor(const Layer &layer, const QSize &stage);
// THE SAME FOR A 3D LAYER IN A MOVING GROUP (group animation round GA-d; the user's word: "a 3D layer inside a sized
// group drawn sharp at the group's size"): the largest size the layer is DRAWN at - by the one chain, its own pose and
// then its group's (Panel::motionAt), so its own size times its group's. Between two neighbouring keys of the two sets
// each size only grows or only shrinks (every ease is monotone, the size on a ratio scale), so the most it reaches
// there is at most its larger end times the group's larger end: that is what is asked for - never less than is drawn,
// and exactly it at the keys. A layer in no moving group: sharpByFor(layer, stage), as before.
double sharpByFor(const Layer &layer, const Panel &panel);

// What the eye sees of the ground while a model is turned (Host::sight): the ground's grid and the
// horizon, in the frame's pixels (y down, the frame's top left at 0, 0), the model where it is placed.
struct Sight
{
    bool ok = false;
    QVector<QLineF> grid; // each line cut to what lies in front of the eye
    QLineF horizon;       // across the whole picture; null when the eye looks straight up or down
    QPointF centre;       // the model's centre: the middle of the rings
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
    // The same picture, not put anywhere. `divide`: 1 the stage's own pixels; 2 half as many each way
    // (round 3C: the quick picture of a slow computer) - the same view of the same rectangle.
    // `times` above 1 (round 3D): that many times the stage's pixels each way - the sharp picture.
    QImage picture(const Layer::Model3D &model, const QSize &frame, const QRect &stageInFrame, QString *error = nullptr,
                   int divide = 1, double times = 1.0);
    // THE SHARP PICTURE (round 3D; Layer::modelSharp, sharpByFor): made, made anew or let go so that it is
    // the one `layer`'s keys ask for now. draw() does it for a layer whose picture it draws; call this
    // when a layer's keys changed and its picture did not, and for each 3D layer when a project opens.
    // True when the layer was changed. A sharp picture that cannot be drawn is none: the layer is shown
    // from its own pixels.
    bool refreshSharp(Layer *layer, const Panel &panel, QString *error = nullptr);

    // THE PICTURE WHILE THE MODEL IS TURNED, MOVED OR SIZED (round 3C; the user's answer C: "the full
    // picture follows the pen while turning when the computer is fast enough; half size only when it is
    // not"). beginLive() when the pen goes down: the model is read and its copy sent to the graphics card
    // once, before anything is timed. drawLive() for each move of the pen: the full picture, as draw()
    // makes it - unless a full picture of this drag took longer than kLiveBudgetMs, after which the rest
    // of the drag gets half-size pictures, made the stage's size again. The pen lifts: draw() makes the
    // full picture and rest() lets the model go. liveHalf(): the last live picture was a half-size one.
    static constexpr double kLiveBudgetMs = 30.0;
    bool beginLive(const Layer::Model3D &model, QString *error = nullptr);
    bool drawLive(Layer *layer, const Panel &panel, QString *error = nullptr);
    bool liveHalf() const;

    // The ground's grid and the horizon as the eye of `model` sees them in a frame of this size, and
    // the model's centre there. Reads the model when it is not held (a drag holds it).
    Sight sight(const Layer::Model3D &model, const QSize &frame, QString *error = nullptr);
    // The distance at which `model` is fitted to a frame of this size with its lens - what "Distance
    // 100 %" is. 0 when the model cannot be read. From what is known of the file; read when it is not.
    double fittedDistance(const Layer::Model3D &model, const QSize &frame);

    // The work is over: the models read, their copies on the graphics card and the drawing surfaces are
    // let go (round 3A measured the surfaces at 100 MB for a 1080p stage, 285 MB at 4K). OpenGL stays on.
    void rest();
    // The project has been closed: all of that, what was known of its models, and OpenGL off.
    void close();

    // A 3D SCENE'S FRAME (Camera Phase 4, round 4B): the panel through the scene's 3D camera at `view`, `out` pixels,
    // the frame fitted (or covering) and black outside it - its 3D layers drawn live as models in the set (decision 7),
    // its drawings as cards at their Depth, the white backdrop (camera/Shot3D.h). Without OpenGL 3.3 (answer 10) or
    // for a model that cannot be read, a 3D layer's last picture stands as a card. The models stay held until rest().
    QImage shot3D(const Panel &panel, const shotcam::Stage &stage, const shotcam::View3D &view, const QSize &out,
                  bool cover, double at, QString *error = nullptr);
    // THE DRAWING VIEW'S HIDDEN PARTS (round 4E1b; Figma C4-6 section 3, the user's answer 5 of 2026-12-19): for a
    // scene whose drawings are Depth-Tested, where each drawing that hides (its own or its folder's choice aside) is
    // covered by a 3D model nearer `view`'s camera - by layer index, `out` pixels with the frame at `frame`
    // (shotcam::hiddenParts with the panel's set). Asked with the panel as drawn, nothing moved. Empty without OpenGL,
    // a model or a drawing that hides. Counted for the checks.
    QHash<int, QImage> hiddenParts(const Panel &panel, const shotcam::Stage &stage, const shotcam::View3D &view,
                                   const QSize &out, const QRectF &frame, QString *error = nullptr);
    int hiddenDrawnForTest() const;
    // THE DRIVER CHECK (answer 10): whether this computer's graphics driver draws OpenGL 3.3 - asked once a run; a
    // renderer made only to ask is let go again. `*why`, when it does not: the greyed 3D switch's tooltip.
    bool canDraw3D(QString *why = nullptr);
    int shots3DForTest() const;
    // WHERE A 3D SCENE'S FRAMES SPEND THEIR TIME (round 4G, P4; the user's answer 1 of 2026-12-23: "measure where 3D
    // export spends its time and report it; no change from it without my approval"): summed over the shot3D frames since
    // the last reset - the set worked out (each model read or found, placed: setOf), the set drawn on the graphics card
    // (renderShot3D's setMs: the models, the hidden parts' masks, the pictures read back - the renderer's own split), the
    // cards and drawings painted round it (cardsMs), and the whole call. Measured, never judged; it changes nothing drawn.
    struct ShotTimes
    {
        int frames = 0;
        double setOfMs = 0.0, setMs = 0.0, modelsMs = 0.0, masksMs = 0.0, readMs = 0.0, cardsMs = 0.0, wholeMs = 0.0;
    };
    ShotTimes shotTimesForTest() const;
    void resetShotTimesForTest();
    // WHERE A RAY FIRST MEETS A 3D LAYER'S MODEL in a 3D scene's set (round 4C, Look At): `from` + `way` x `*along`,
    // `*on` from the model's centre in its own space, `*half` the half of its box there. By the faces the shot draws: a
    // single-sided one only from its front. False: it does not meet it, or the model cannot be read.
    bool rayMeets(const Layer &layer, const shotcam::World &world, const shotcam::Vec3 &from, const shotcam::Vec3 &way,
                  double *along, shotcam::Vec3 *on, shotcam::Vec3 *half, shotcam::Vec3 *out = nullptr);
    // (`*out`, round 4E: the face's way out in the set, one long, towards where the ray came from - On a Surface.)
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
    // A computer too slow for the full picture while the pen moves, or one never too slow, whatever the
    // clock says: 1 every live picture after a drag's first is a half-size one, 0 none is, -1 as timed.
    void setLiveSlowForTest(int slow);
    int halfPicturesDrawnForTest() const;
    int sharpPicturesDrawnForTest() const; // round 3D: sharp pictures drawn since the app started

private:
    Host();
    // The panel's 3D layers as the set's models at `at`, and the renderer that draws them; null (and `*error` when
    // OpenGL refuses) without (round 4E1b: shot3D's own, shared with hiddenParts).
    sanko3d::ModelRenderer *setOf(const Panel &panel, const shotcam::Stage &stage, const shotcam::World &world, double at,
                                  QVector<shotcam::SetLayer> *set, QString *error);
    struct Private;
    std::unique_ptr<Private> d;
};

// The 3D camera's drawing as ShotCamera asks for it (shotcam::setDraw3D): Host::instance().shot3D.
QImage drawShot3D(const Panel &panel, const shotcam::Stage &stage, const shotcam::View3D &view, const QSize &out,
                  bool cover, double at);
// The Drawing view's hidden parts as ShotCamera asks for them (shotcam::setHidden3D; round 4E1b): Host::hiddenParts.
QHash<int, QImage> drawHidden3D(const Panel &panel, const shotcam::Stage &stage, const shotcam::View3D &view,
                                const QSize &out, const QRectF &frame);
// What Look At needs of the models' files (round 4C; shotcam::setModelEyes): how far away a 3D layer's model stands, and
// where a ray first meets it. The distance may be asked on any thread - only the app's own reads a file for it, another
// gets what is known by then; the ray is asked on the app's own thread alone.
double modelDistance(const Layer &layer, const QSize &frame);
bool rayMeetsModel(const Layer &layer, const shotcam::World &world, const shotcam::Vec3 &from, const shotcam::Vec3 &way,
                   double *along, shotcam::Vec3 *on, shotcam::Vec3 *half);
// Where a ray first meets a 3D layer's model in the set (round 4E: On a Surface and Lies Flat's floor): the point and the
// face's way out there, one long. The app's own thread.
bool rayMeetsFace(const Layer &layer, const shotcam::World &world, const shotcam::Vec3 &from, const shotcam::Vec3 &way,
                  shotcam::Vec3 *point, shotcam::Vec3 *out);
// The half of a 3D layer's model's box, in its own units (round 4D; shotcam::ModelEyes::half): the app's own thread.
bool modelHalf(const Layer &layer, shotcam::Vec3 *half);

} // namespace layer3d

#pragma once

// A 3D MODEL DRAWN INTO A PICTURE, OFF SCREEN (Camera Phase 3, round 3A - the drawing engine, no UI yet;
// Figma C3-1 770:757 sections 7 and 8). Give it a Model and a View and a size: it hands back a QImage, the
// model lit by one sun over a see-through ground, smoothed at its edges - the picture a 3D layer will show
// (round 3B). Nothing here opens a window.
//
// WHAT IT DRAWS WITH: OpenGL 3.3, through the classes Qt GUI already has (QOpenGLContext,
// QOffscreenSurface, QOpenGLExtraFunctions) - Qt GUI ships with SankoTV today, so NO new Qt module is
// linked and no new file ships (the user allowed Qt's OpenGL module, Qt6OpenGL.dll; its convenience classes
// turned out not to be needed). Deliberately NOT QRhi, which the brush engine draws through: that is Qt's
// private interface (BEFORE SELLING item 3, the GuiPrivate version lock) and this adds nothing to it.
//
// THE PICTURE: Format_RGBA8888_Premultiplied, the size asked; alpha 0 where the model is not. The model is
// drawn only when asked - the canvas, the Brush and playback will use the picture kept.
//
// THE LOOKS (round 3D; View3D.h, Look): Shaded, Clay and Flat are the one drawing with another colour and
// light; OUTLINE is black lines on white, found on the graphics card from what each pixel's surface faces
// and how far it is (ModelRenderer.cpp). Its surfaces are made the first time an outline is drawn and let
// go with the others (rest()). View::lines (round 3E): the same lines laid over a Shaded, Clay or Flat
// picture - the look drawn, then the lines alone, then the one over the other.
//
// ONE RENDERER, ONE THREAD: make it and call it on the GUI thread. It keeps each model's copy on the
// graphics card (by Model::id) until forget() or its own end.

#include "Model3D.h"
#include "View3D.h"

#include <QImage>
#include <QMatrix4x4>
#include <QPointF>
#include <QSize>
#include <QString>
#include <QVector>
#include <QVector3D>

#include <memory>

namespace sanko3d {

// A SET OF MODELS SEEN BY ONE CAMERA (Camera Phase 4, round 4A, 2026-12-12; Figma C4-1, fixes F7 and F8). Every model
// is drawn from the same eye into the same depth, so the models hide each other (F7), and each comes back as its own
// picture - itself where it is the nearest - so that a drawing between two 3D layers in the Layers panel stays between
// them (Layer Order). THE DEPTH PICTURE (F8; Phase 3 read colour only): the cards of a Depth-Tested scene are hidden
// where a model is nearer than them, a hair (kCardHair) pulled towards the camera so that a card standing on a 3D
// floor is not cut at its feet; with a smooth edge the depth is worked at twice the picture's size each way and the
// hidden part's edge comes back as coverage.
struct SetModel
{
    const Model *model = nullptr;
    QMatrix4x4 place; // its own space to the set's (metres)
    View view;        // its look, its sun (in its own space), the even light, Lines and the line's width; not its angle
};
// The camera: the set's space to the eye's (the eye looks along -Z, +Y up), and the lens as a pinhole - `focal`
// pixels, the line of sight at `centre` (pixels from the picture's top left) - for a picture of `size` pixels.
struct SetView
{
    QMatrix4x4 toEye;
    double focal = 1.0;
    QPointF centre;
    QSize size;
};
// A card's quad in the set (metres): only its plane counts, so it may be drawn as large as it likes.
struct SetCard
{
    QVector3D corners[4];
};
struct SetPictures
{
    QVector<QImage> pictures; // per model: Format_RGBA8888_Premultiplied, `size`; transparent where it is not seen
    QVector<QImage> hidden;   // per card: Format_Grayscale8, `size`: 255 where a model is in front of it
    QVector<float> distance;  // when asked: the nearest model's distance in front of the eye (metres) for each pixel
    QSize distanceSize;       //   of `size` x `edgeTimes`, row 0 the top; infinity where there is none
};
// How far a Depth-Tested card is pulled towards the camera: this share of its distance.
constexpr float kCardHair = 0.001f;
// The near plane of the cards' depth test (metres): a card nearer than this is cut (shotcam::kCardNearClip).
constexpr float kSetNear = 0.01f;

class ModelRenderer
{
public:
    ModelRenderer();
    ~ModelRenderer();
    ModelRenderer(const ModelRenderer &) = delete;
    ModelRenderer &operator=(const ModelRenderer &) = delete;

    // True when it can draw. The first call makes the OpenGL context; false, with `*why` in plain words,
    // when this computer's graphics driver has no OpenGL 3.3 (then Import 3D Model... will be greyed).
    bool ready(QString *why = nullptr);
    // What draws: the graphics card and driver, as OpenGL names them ("NVIDIA GeForce ... - 4.6.0 ...").
    QString driver() const;
    // True when Qt fell back to its software OpenGL (opengl32sw.dll): it draws, slowly.
    bool softwareDriver() const;

    // The model seen from `view`, `size` pixels. A null image, with `*error`, when it cannot be drawn.
    QImage draw(const Model &model, const View &view, const QSize &size, QString *error = nullptr);
    // THE SAME FOR A STAGE (round 3B): the view is for a picture of `frame` pixels (the panel's frame),
    // and what comes back is `part` of it - a rectangle in the frame's pixels that may reach past the
    // frame on any side (the stage: the frame and its margin) - `part.size()` pixels. The frame's own
    // pixels in it are the ones draw(model, view, frame) gives.
    QImage drawPart(const Model &model, const View &view, const QSize &frame, const QRect &part,
                    QString *error = nullptr);
    // THE SAME, ANY RECTANGLE INTO ANY SIZE (round 3C): `part` of the frame's picture - it need not lie on
    // whole pixels - drawn `size` pixels large. A model moved or made larger in its picture is the plain
    // picture through another rectangle (placedPart); a picture at half size for a slow computer is the
    // same rectangle into half the pixels. drawPart(part) is drawPartSized(part, part.size()).
    QImage drawPartSized(const Model &model, const View &view, const QSize &frame, const QRectF &part,
                         const QSize &size, QString *error = nullptr);

    // THE SET (round 4A, above): every model of `models` seen by `view`, each in its own picture, and for each card of
    // `cards` where a model hides it - its edge worked at `edgeTimes` (1 the plain edge, 2 the smooth one) the
    // picture's size each way. `wantDistance`: the depth picture itself too, as distances (for the checks and the
    // measurements). Empty pictures with `*error` when it cannot be drawn.
    SetPictures drawSet(const QVector<SetModel> &models, const SetView &view, const QVector<SetCard> &cards,
                        int edgeTimes, bool wantDistance, QString *error = nullptr);
    // How long the last drawSet's parts took (milliseconds): the models' pictures, the cards' masks, the reading back.
    struct SetTiming
    {
        double modelsMs = 0, masksMs = 0, readMs = 0;
    };
    SetTiming lastSetTiming() const;
    // The bytes of the set's own drawing surfaces kept from the last drawSet (the masks' depth and colour).
    qint64 setSurfaceBytes() const;

    // How smooth the model's edges are drawn: the samples taken per pixel - 4 (as made), 2, or 0 for
    // none. Fewer cost less of the graphics card's memory (the drawing surfaces are that many times the
    // picture) and leave the edges rougher. Takes effect at the next draw.
    void setSmoothing(int samples);
    int smoothing() const;

    // The largest picture side this graphics card takes.
    int largestSide() const;
    // Frees a model's copy on the graphics card (its buffers and pictures).
    void forget(quint64 modelId);
    // Lets go of the drawing surfaces kept from the last draw (they are kept so that a turn's pictures,
    // all one size, do not make them again each time). Call it when the turning is over: at 4K they are
    // some 285 MB. The next draw makes them again.
    void rest();
    // The bytes of a model's copy on the graphics card (its pictures with their smaller copies), 0 when
    // it has none; and of the drawing surfaces kept for the last size drawn.
    qint64 cardBytes(quint64 modelId) const;
    qint64 surfaceBytes() const;

    // How long the parts of the last draw() took, in milliseconds - measurements for the round's report,
    // never a check. `uploadMs` is 0 but for a model's first draw.
    struct Timing
    {
        double uploadMs = 0; // the model's copy sent to the graphics card (first draw only)
        double drawMs = 0;   // drawn and finished on the graphics card
        double readMs = 0;   // the picture brought back into memory
    };
    Timing lastTiming() const;

private:
    // One drawing of drawPartSized: `onlyLines` (with an Outline view) gives the Outline's lines alone,
    // black and see-through elsewhere - what the Lines switch lays over a Shaded, Clay or Flat picture.
    QImage drawOnce(const Model &model, const View &view, const QSize &frame, const QRectF &part, const QSize &size,
                    bool onlyLines, QString *error);
    struct Private;
    std::unique_ptr<Private> d;
};

} // namespace sanko3d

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
#include <QSize>
#include <QString>

#include <memory>

namespace sanko3d {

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

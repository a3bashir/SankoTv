#pragma once

// A PANEL THROUGH THE 3D CAMERA (Camera Phase 4, round 4A, 2026-12-12; no UI yet - round 4B puts it in the canvas,
// the preview, the clips, the strip and the exports). Its drawings are CARDS in the set at their Depth (Camera3D.h),
// its 3D layers MODELS in the set (decision 7), and the white Background the BACKDROP (F3).
//
// THE TWO WAYS A SCENE SHOWS ITS DRAWINGS (the plan, section 4; Layer Order by default, decision 2):
//   LAYER ORDER   the Layers panel's order decides, as today: each 3D layer's picture - the model where it is the
//                 nearest of the set (F7) - lies at its own place in the list, a card above it is on top.
//   DEPTH-TESTED  a card is hidden where a 3D model is nearer than it (the depth picture, F8). Between cards the
//                 Layers panel's order still decides. A layer may say otherwise ("Hide Behind 3D Objects", decision 9).
//
// THE SAME PICTURE AS 2D. A camera aimed straight ahead is a 2D camera (Camera3D.h, to2D): its cards are placed by the
// 2D camera's own code, so a 2D scene switched to 3D gives the 2D picture pixel for pixel. Once the camera turns, the
// cards are drawn in perspective (ShotCamera.h, LayerPlacer).

#include "camera/Camera3D.h"
#include "camera/ShotCamera.h"

#include "Model3D.h"
#include "View3D.h"

#include <QHash>
#include <QImage>
#include <QMatrix4x4>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>

struct Layer;

namespace sanko3d {
class ModelRenderer;
}

namespace shotcam {

enum class Visibility { LayerOrder, DepthTested };

// A 3D layer of the panel as a model of the set.
struct SetLayer
{
    int index = -1; // in the panel's layers
    const sanko3d::Model *model = nullptr;
    ModelPlacement placement;
    sanko3d::View look; // its look, sun, even light, Lines and line width (its angle is the placement's)
};
// The set's space to the camera's eye (its turn undone about its place), and a model's own space to the set's (about
// its centre, turned and sized, its centre where it stands) - as the graphics card gets them.
QMatrix4x4 setToEye(const CameraState3D &state);
QMatrix4x4 modelToSet(const ModelPlacement &placement);
// A Phase 3 3D layer as a model of the set (decision 7): its angle the model's turn, its distance (fitted when 0,
// for a frame of `frame` pixels), offset and scale its place, its look and light kept.
SetLayer setLayerFromPhase3(const Layer &layer, int index, const sanko3d::Model &model, const World &world,
                            const QSize &frame);

struct Shot3DOptions
{
    Visibility visibility = Visibility::LayerOrder;
    int edgeTimes = 1;      // Depth-Tested: 1 the plain edge, 2 the smooth one (worked at twice the size)
    // Per layer (the panel's index), when it says otherwise than the scene: 1 hides behind 3D objects, 0 never hides.
    QVector<int> layerHides;
    double at = 0.0;        // the place in the panel its moving layers are posed at (shotcam::panelAt)
    bool cover = false;     // the frame covering the target (the SHOTS clips) rather than fitted in it
    bool forcePerspective = false; // the checks: draw the cards through their perspective transform even when the
                                   // camera aims straight ahead (the general way, against the 2D one)
    SetPicture picture = SetPicture::Shot; // Explore view's or Top View's picture of the set (round 4D; CameraModel.h)
    bool keepsArt = false; // every drawing with the art it keeps past its stage (round 4D2; View3D::keepsArt)
};
// A PANEL'S LAYERS AS EXPLORE VIEW DRAWS THEM (round 4D): the layers' order is the shot's, and says nothing once the set
// is looked at from the side or from behind - so the 3D models first (they hide each other), then the drawings from the
// farthest to the nearest (their cards are parallel: how far the eye is from each one's plane), each hidden where a
// model is nearer (Visibility::DepthTested). Without the Background, which is the backdrop.
Panel exploreOrder(const Panel &panel, const CameraState3D &eye, const World &world, double at = 0.0);

struct Shot3DStats
{
    bool straight = false;     // drawn the 2D camera's way (aimed straight ahead)
    QStringList passed;        // the cards passed (Phase 2C's rule, F4)
    int models = 0;            // the models drawn in the set
    int hidingCards = 0;       // the Depth-Tested cards masked
    double setMs = 0.0;        // the set's pictures and masks, on the graphics card and read back
    double cardsMs = 0.0;      // the cards and the rest, on the computer
};

// The panel through the 3D camera at `state`, `out` pixels, the frame fitted (or covering) as renderShot does, black
// outside the frame. `set`: its 3D layers as models (drawn by `renderer`; none, or no renderer: their last pictures, as
// cards - answer 10). The panel's own stage and its world (Camera3D.h).
QImage renderShot3D(const Panel &panel, const Stage &stage, const CameraState3D &state, const World &world,
                    const QVector<SetLayer> &set, sanko3d::ModelRenderer *renderer, const QSize &out,
                    const Shot3DOptions &options = Shot3DOptions(), Shot3DStats *stats = nullptr,
                    QString *error = nullptr);

// THE HIDDEN PARTS (round 4E1b; Figma C4-6 section 3, the user's answer 5 of 2026-12-19): for each drawing that hides
// behind 3D objects at `state` (`options`: the scene's Depth-Tested and each drawing's own choice), where a model nearer
// the camera covers it - by its layer's index, Format_Grayscale8 pictures of `out` pixels, 255 where hidden - with the
// frame drawn at `frame` in that picture (the rest of it what the same camera sees past the frame). The film's own
// work (renderShot3D masks the same cards). The Drawing view asks it for the base framing in the canvas's pixels.
// Empty without a model, a card that hides, or the renderer.
QHash<int, QImage> hiddenParts(const Panel &panel, const Stage &stage, const CameraState3D &state, const World &world,
                               const QVector<SetLayer> &set, sanko3d::ModelRenderer *renderer, const QSize &out,
                               const QRectF &frame, const Shot3DOptions &options, QString *error = nullptr);

} // namespace shotcam

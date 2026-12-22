#pragma once

#include "LayerTiles.h"
#include "camera/CameraModel.h"

#include <QColor>
#include <QHash>
#include <QImage>
#include <QMargins>
#include <QPainter>
#include <QPixmap>
#include <QString>
#include <QStringList>
#include <QTransform>
#include <QUuid>
#include <QVector>

#include <algorithm> // std::sort in Layer::normalizeCycles
#include <climits>   // INT_MAX: a cycle that fills to the panel's end
#include <cmath>     // std::floor
#include <cstring>   // memcpy in Panel::flattenFingerprint

// One AI-generated "take" of a panel: a single Seedance render attempt. A panel
// can accumulate many takes; the director selects the best one.
struct GeneratedTake
{
    QString id;                 // UUID
    QString videoPath;          // relative filename of this take's mp4
    QString promptUsed;         // the Claude-generated prompt for this take
    QString timestamp;          // when generated (QDateTime::toString)
    QString status;             // "Complete" or "Failed"
    double costEstimate = 0.0;  // e.g. 0.05
};

// THE PIXELS OF ONE DRAWING (batch I-2, 2026-11-26; Figma I-2 727:757, approved): what a
// Layer held as its own before a layer could hold a run of drawings. A Layer IS the pixels of
// the drawing it shows (Layer::shown) - it inherits these - so everything that reads or draws
// on `layer.image` works on that drawing, as it always has; the run's other drawings keep
// theirs in Layer::drawings.
struct LayerPixels
{
    // THE PIXELS (batch 6b-V, 2026-11-07). `image` is the full image, stage-sized,
    // ARGB32_Premultiplied: only the panel on the canvas is sure to have it, so
    // that every tool works as it always has. Any other panel's layer is at rest:
    // a null image and `tiles`, read at `stageRect` (LayerTiles.h). A layer can
    // hold both: then `tilesOf` is the cacheKey() of the image the tiles hold, and
    // an edit shows by the key moving on. Whatever reads ANOTHER panel's pixels
    // reads hasPixels, pixelSize, contentKey, pixels and paintTo below; only what
    // works on the panel on the canvas may read `image`. Folding: LayerFolder.
    QImage image;
    layertiles::TilesPtr tiles;
    QRect stageRect;        // frame space: where the stage lies, for `tiles`
    qint64 tilesOf = 0;

    bool atRest() const { return image.isNull() && tiles; }
    bool hasPixels() const { return !image.isNull() || tiles; }
    QSize pixelSize() const { return !image.isNull() ? image.size() : tiles ? stageRect.size() : QSize(); }
    // The tiles still say what the image says.
    bool tilesCurrent() const { return tiles && !image.isNull() && image.cacheKey() == tilesOf; }
    // THE IDENTITY OF THE PIXELS, what cacheKey() was before there were tiles: it
    // moves on with every edit and stays put through a fold and an unfold, so a
    // thumbnail, a mip and the save's ledger see the same pixels as the same.
    qint64 contentKey() const
    {
        if (image.isNull())
            return tiles ? tiles->key : 0;
        return tilesCurrent() ? tiles->key : image.cacheKey();
    }
    // NOTHING DRAWN (2026-11-26, the user's note 7 after hand test I2-1: a new, empty frame is
    // grey on the timeline until it is drawn on): every pixel clear. The tiles say it at once
    // - a fold keeps no tile that is all its fill - and a full image is read through to its
    // first drawn pixel, so whoever asks often keeps the answer by contentKey().
    bool blank() const
    {
        if (image.isNull() || tilesCurrent())
            return !tiles || (tiles->tiles.isEmpty() && (tiles->fill >> 24) == 0);
        if (image.depth() != 32)
            return false; // (never a layer's)
        for (int y = 0; y < image.height(); ++y) {
            const quint32 *line = reinterpret_cast<const quint32 *>(image.constScanLine(y));
            for (int x = 0, w = image.width(); x < w; ++x)
                if (line[x] >> 24)
                    return false;
        }
        return true;
    }
    // The same, where they are read: the same pixels on another stage are another
    // picture, and a margin change moves no pixel, so the identity stays put through
    // it (batch 6c). What a cache of the stage's image asks by.
    qint64 placedKey() const
    {
        return contentKey() ^ qint64(qHash(stageRect.topLeft(), qHash(pixelSize())));
    }
    // The stage's pixels as a full image: the layer's own, or one made for the
    // caller from the tiles. A copy of nothing when the layer holds the image.
    QImage pixels() const
    {
        if (!image.isNull() || !tiles)
            return image;
        return layertiles::unfold(*tiles, stageRect);
    }
    // The full image back on this layer.
    void unfoldNow()
    {
        if (atRest()) {
            image = layertiles::unfold(*tiles, stageRect);
            tilesOf = image.cacheKey();
        }
    }
    // Paints the stage's pixels with the painter's opacity, the stage's top-left
    // at the painter's origin (identity transform), as drawImage(0, 0, pixels()).
    void paintTo(QPainter &painter) const
    {
        if (!image.isNull())
            painter.drawImage(0, 0, image);
        else if (tiles)
            layertiles::paint(painter, *tiles, stageRect);
    }
};

// ONE DRAWING OF A LAYER'S RUN (batch I-2). `start`: the frame of the panel it is first
// shown at, counted at Layer::runRate frames per second - 0 for the first; it is shown until
// the next one starts, the last to the panel's end. `px`: its pixels, EMPTY for the drawing
// the layer shows (those are the layer's own).
struct LayerDrawing
{
    QString id;      // UUID: the name of its file (ProjectIO)
    int start = 0;
    LayerPixels px;
};

// A CYCLE (round FC-b, 2026-11-28; Figma FC-1 757:757 section 4 and the user's answers 4 to 8):
// a run's drawings `firstId` .. `lastId` (two or more, in the run's order) played again and
// again after themselves. The drawings stay as they are - the repeats are no pictures of their
// own, so a stroke on a drawing is on every repeat of it (answer 4). Each pass is the drawn
// frames' time with the last one `lastLength` long (a last frame that held to the panel's end
// counts as long as the one before it). The repeats fill the last one's hold from where the
// first pass ends: up to the next drawing or the panel's end (`end` -1), or up to `end`, after
// which the frame they end on holds on until the next drawing (the panel's end). All in frames
// at the layer's runRate, as the drawings' starts are.
struct LayerCycle
{
    QString firstId, lastId;
    int lastLength = 1;
    int end = -1;
};

// ONE BLOCK OF THE FRAMES LANE (round FC-b): a drawing; with a cycle, each repeat of one, and
// the hold after a cycle that ends before the next drawing. Frames at the layer's runRate.
// Without a cycle block i is drawing i, so the lane and its selection count as they always have.
struct RunBlock
{
    int start = 0, end = 0; // end exclusive; the panel's end for the last block
    int drawing = 0;        // the drawing it shows
    int cycle = -1;         // the cycle it is part of (its drawn frames, a repeat, the hold after it)
    int pass = 0;           // in a cycle: 1 its drawn frames, 2, 3 ... the times through after them
    bool hold = false;      // the frame a cycle ended on, held after its end
    QString key;            // the selection's name for it: the drawing's id; "<first id>~<n>" for
                            // a cycle's n-th repeat block (from 0), "<first id>~h" for its hold
    bool repeat() const { return pass >= 2 || hold; }
};

// One drawing layer inside a panel. QImage (not QPixmap) so strokes and
// compositing work at pixel level off the GPU.
struct Layer : LayerPixels
{
    QString id;             // UUID
    QString name;           // "Layer 1", "Reference", ...
    QString type;           // "raster" (drawn), "image" (imported), "background", "group" (a folder),
                            // "model3d" (a 3D model: `model` below)
    bool visible = true;
    double opacity = 1.0;   // 0.0 - 1.0
    bool locked = false;
    // Optional organisational colour label (Photoshop-style layer colour),
    // shown as an edge stripe in the Layers panel. Empty = none.
    QString colorTag;       // "#RRGGBB"
    // Layer groups (folders). A group is a Layer entry with type "group"
    // (null image, never drawn on); its members carry groupId == the group
    // entry's id and sit CONTIGUOUSLY directly beneath it in the vector, so
    // the block moves/duplicates/deletes as one. One level deep (groups
    // cannot nest). groupExpanded is UI state on the group entry only.
    QString groupId;        // member -> owning group's id; empty = root
    bool groupExpanded = true;
    // DEPTH (Phase 2B, the Phase 2 spec's 4.2): how far the layer moves
    // when the camera does, as a parallax. 1 = the picture plane (Phase 1's
    // behaviour, every older layer), 0 = fixed to the camera, 0.5 = half as
    // far, 1.5 = a near layer; 0 .. 2. A folder's value is its members';
    // a member's own is kept for when it leaves (Panel::effectiveParallax).
    double parallax = 1.0;
    // HIDE BEHIND 3D OBJECTS (round 4E, 2026-12-19; Figma C4-1 section 6, decision 9): a drawing's own choice against
    // its scene's Layer Order / Depth-Tested (SceneCamera::depthTested) - -1 the scene's, 1 hidden behind the 3D
    // objects nearer the camera, 0 never (an FX layer on top in a Depth-Tested scene). Held only while it differs from
    // the scene's when chosen; a 2D scene does not read it. Saved as "hides3D" when not -1 (version 15).
    // A folder's since round 4E1b (the user's answer 4 to Figma C4-6): its drawings follow it, their own kept for when
    // they leave (shotcam::hides3DOf).
    int hides3D = -1;
    // THE CARD'S WAY IN A 3D SCENE (round 4E; Figma C4-1 section 5, C4-6 section 4): 0 Stands (as before every round
    // 4E), 1 Lies Flat, 2 Faces the Camera, 3 On a Surface. A folder's drawings follow the folder's. Chosen in the Depth
    // popover's Card row; a 2D scene does not read it. Saved as "card" when not Stands (version 15).
    int cardWay = 0;
    // Lies Flat: lies on a 3D model's face found under its art's bottom edge when it was laid down (`floorOnModel`, at
    // the height `cardFloor`, metres) - or, none found, at that edge's own height.
    bool floorOnModel = false;
    double cardFloor = 0.0;
    // On a Surface: where the middle of its art sits (set metres), its face's way out, its top's way, and its size (metres
    // a stage pixel), as the click on the face found them.
    double surface[10] = {0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 1.0, 0.0, 0.0};
    // ON A SURFACE THAT RIDES ITS MODEL (round 4F, 2026-12-21; Figma C4-1 section 5: "It moves with the model in round
    // 4F", C4-6 section 4, the user's word c): the id of the 3D layer of this panel whose face it sits on, and the same
    // ten numbers on that model as it stands in its own space - the place from its centre and the two ways in its own
    // units, the size in its own units a stage pixel - so the card stays on that spot of that face wherever the model's
    // keys or its folder stand it, turn it or size it (shotcam::surfaceNow). Empty (a card placed before round 4F, or
    // whose model is gone or cannot be stood): `surface`, where the click found it. Saved as "surfaceModel" and
    // "onModel" with "surface" (version 16). A card that LIES FLAT on a model's top rides it so too (the user's answer 4 to
    // Figma C4-9): the spot it lies on, laid by Lies Flat (shotcam::flatSurfaceOf), saved with its "floor".
    QString surfaceModel;
    double surfaceOnModel[10] = {0.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 1.0, 0.0, 0.0};
    // WHERE ITS WAY WAS CHOSEN (round 4E2b, 2026-12-20; hand test 4E2, step 10): the box of its art - a folder's, its
    // drawings' together - in FRAME px (stage px less the panel's frameAt(), as `pivot`) when the way was chosen. A card
    // that does not stand is placed from it - its middle on its surface, its bottom edge on its floor, its middle line
    // the one it turns about - never from its art as it is now, so drawing on it moves neither the card nor the view
    // (until round 4E2b each stroke that widened the art moved them). Moved with the art by a drag in Top View, as the
    // card was before. Chosen on a layer with no art yet: set, empty, and filled the first time it is drawn on. Unset (a
    // file saved before round 4E2b until it is read, a check that sets the way by hand): the art as it is now. Saved as
    // "wayArt" with the way.
    QRectF wayArt;
    bool wayArtSet = false;
    // LAYER MOTION (batch I-1, 2026-11-24; Figma I-1 693:755). The layer's own keys and
    // whether they are used: the Animate diamond in the Layers panel. Switched off, the keys
    // are kept, unused (greyed on the LAYER row), until it is on again (the user's answer
    // b). `pivot`: the centre of the layer's drawn art when it first animated (answer 2),
    // in FRAME space - stage px less the panel's frameAt() - so a margin change leaves it on
    // the art. Copied with the layer: a duplicated panel or layer has the same move.
    bool animate = false;
    QVector<shotcam::LayerKey> keys;
    QPointF pivot;
    // THE POSING PIVOT (group animation round GA-b, reworked 2026-12-05 with the user's decisions a to h after hand
    // test GA-b): the cross the Move bar's Pivot Point moves - where the Move box turns and sizes a key of this layer
    // (or group). A point of the art as drawn, in frame space as `pivot`; unset, `pivot` itself (an older file opens
    // so). It changes NO frame: the in-betweens always turn and size about `pivot`, the motion centre (decision c).
    // Saved as "posingPivot" in "motion" when set; in no picture's fingerprint.
    QPointF posingPivot;
    bool posingPivotSet = false;
    // HOW FAR A DRAG IN TOP VIEW HAS SLID THE DRAWING SO FAR (round 4D2, 2026-12-17), stage px: only while the pen is
    // down, on a layer whose Animate is off - its pixels are moved once, when the pen lifts (StoryboardPage::setThingMoved),
    // and until then every picture of it is drawn that far along. Null at all other times; never saved.
    QPointF slide;
    // The keys are in use: Animate on, at least one key, a layer that has pixels to move.
    bool moves() const
    {
        return animate && !keys.isEmpty() && type != QLatin1String("group")
            && type != QLatin1String("background");
    }
    // A FOLDER'S MOTION (group animation, round GA-a, 2026-12-04; Figma GA-1 766:757 and the user's answers):
    // a folder's `animate`, `keys` and `pivot` are the GROUP's - every layer in it is drawn through its own
    // pose first, then the folder's (Panel::motionAt), so an outline and its fill move as one. The pivot is
    // the centre of its layers' art when it first animated, in frame space as a layer's.
    bool folderMoves() const { return animate && !keys.isEmpty() && type == QLatin1String("group"); }
    // What the file and the version follow: a layer with motion of any kind kept.
    bool hasMotionData() const { return animate || !keys.isEmpty(); }

    // A 3D MODEL AS A LAYER (Camera Phase 3, round 3B, 2026-11-29; Figma C3-1 770:757 section 2, the
    // user's answers). A layer of type "model3d" shows a model file - glTF / GLB or OBJ. ITS PIXELS ARE
    // THE MODEL'S PICTURE: the model drawn once for this panel's stage, seen from the angle `model`
    // holds, and kept as any layer's pixels are - so the canvas, the film, the exports, the thumbnails, Depth,
    // Opacity, the Animate diamond's keys and a folder treat it as the picture it is, and a project
    // opens with its 3D layers showing whether or not the model's file can be found. It is drawn
    // again only when the picture must change (the stage's size or margin; from round 3C the angle),
    // never painted on (DrawingCanvas::layerRefusal).
    //   `file`  where the model's own file is NOW, absolute: inside the project's folder once the
    //           project has one ("<name>_assets/models/<model>/...", copied in once however many
    //           panels use it - ProjectMedia::adoptModel), the place it was imported from until then.
    //   `orbit` .. `distance`  the angle it is seen from (sanko3d::View's numbers; each panel's layer
    //           holds its own - the user's answer 1: no keys for it in Phase 3). Round 3B draws every
    //           model at these defaults, in front and fitted to the frame; round 3C turns it.
    // Copied with the layer: a duplicated panel or layer shows the same model at the same angle.
    struct Model3D
    {
        QString file;
        double orbit = 0.0, tilt = 0.0, roll = 0.0; // degrees
        double lens = 35.0;                         // mm on a frame 36 mm wide
        double distance = 0.0;                      // the model's units; 0 = fitted to the frame
        // ITS PLACE AND ITS SIZE IN THE PICTURE (round 3C; Figma C3-2 section 4, the user's answer 4):
        // the Move tool's box moves the model and its corners make it larger or smaller - the same
        // eye, lens and perspective, the picture drawn again from the model at its new size (never
        // its pixels stretched). `x`, `y`: how far the model's centre is from the frame's centre, in
        // the frame's pixels (y down). `scale`: how large it is drawn about that centre; 1 as it is
        // fitted, or as its distance makes it.
        double x = 0.0, y = 0.0;
        double scale = 1.0;
        // THE GROUND UNDER IT (the 3D bar's Ground): the height of the ground's plane in the model's
        // own units - where the grid lies while the model is turned. 0 is the model file's own
        // ground; Ground puts it at the model's lowest point.
        double ground = 0.0;
        // ITS LOOK AND ITS LIGHT (round 3D, 2026-12-01; the user's word of that day; sanko3d::Look and
        // sunFrom, View3D.h). `look`: 0 Shaded, 1 Clay, 2 Flat, 3 Outline. `sun`: where the sun comes
        // from, 0 up to 360 degrees round the model (0 its front, 90 its +X side) - below 0: THE PLAIN
        // SUN, the one every model had before round 3D (from 318.4 degrees: the 3D bar shows 318).
        // `line`: how wide an Outline's lines are, in the stage's pixels.
        int look = 0;
        double sun = -1.0;
        double line = 2.0;
        // THE OUTLINE'S LINES OVER THE LOOK (round 3E, 2026-12-01; the user's answer 2 after hand test 3D: "A
        // 'Lines' switch in the 3D bar that draws the Outline's black lines on top of Shaded, Clay or Flat"):
        // on, the picture is the look with the Outline's lines, `line` wide, drawn over it. The Outline look
        // is lines already: there it changes nothing.
        bool lines = false;
        // ITS PERSPECTIVE GUIDES (round PG, 2026-12-02; Figma PG-1 798:757 with the user's nine answers): on,
        // the panel's Perspective guides - its horizon and vanishing points - are worked out from this
        // layer's view and follow it (DrawingCanvas::roomGuides). One 3D layer of a panel at a time: the
        // last switched on wins (answer 9). A hidden layer keeps giving them (answer 6).
        bool guides = false;
        // WHERE ITS KEYS AND ITS FOLDER STAND IT IN A 3D SCENE'S SET (round 4F, 2026-12-21): set only on the copy
        // Panel::modelInSet returns, never saved, 1 on every layer's own model. `setSize`: how many times larger than
        // its own size the model is in the set, about its centre (a key's or its folder's Size); `setFar`: how many
        // times farther its centre is along its ray (a walking folder's). shotcam::modelPlacement applies them.
        double setSize = 1.0;
        double setFar = 1.0;

        friend bool operator==(const Model3D &a, const Model3D &b)
        {
            return a.file == b.file && a.orbit == b.orbit && a.tilt == b.tilt && a.roll == b.roll && a.lens == b.lens
                && a.distance == b.distance && a.x == b.x && a.y == b.y && a.scale == b.scale && a.ground == b.ground
                && a.look == b.look && a.sun == b.sun && a.line == b.line && a.lines == b.lines
                && a.guides == b.guides && a.setSize == b.setSize && a.setFar == b.setFar;
        }
        friend bool operator!=(const Model3D &a, const Model3D &b) { return !(a == b); }
    };
    Model3D model;
    bool is3D() const { return type == QLatin1String("model3d"); }
    // THE MODEL'S PICTURE FOR A LAYER ITS KEYS MAKE LARGER (round 3D; the user's word: "with the
    // Animate diamond on, a size key draws the model again sharp, as the corners do without the
    // diamond, instead of enlarging the pixels"). A layer key's size works on the layer's pixels,
    // whatever the layer is. So that a 3D layer is sharp at a size above 1, its model is ALSO drawn
    // `modelSharpBy` times as large each way - the same stage, that many times the pixels - and
    // whoever poses the layer larger than its own pixels (shotcam::paintLayers: the canvas, the film,
    // the exports; Panel::flattenedImage: the thumbnails) draws from this picture instead. Null while
    // no key in use makes the layer larger. NEVER SAVED: it is drawn from the model
    // (layer3d::Host::refreshSharp) - with the layer's picture, when its keys change, when a project
    // opens. Copied with the layer (the pixels are shared, not doubled). In a moving group (round GA-d) it is the
    // size its own keys and its group's draw it at together (layer3d::sharpByFor(layer, panel)).
    QImage modelSharp;
    double modelSharpBy = 1.0;
    // The largest size its keys in use ask for (1 when it does not move), and whether a pose this many
    // times the layer's own pixels is to be drawn from the sharp picture.
    double largestKeySize() const
    {
        double most = 1.0;
        if (moves())
            for (const shotcam::LayerKey &key : keys)
                most = qMax(most, key.pose.scale);
        return most;
    }
    bool sharpAt(double pixelsPerPixel) const
    {
        return is3D() && !modelSharp.isNull() && modelSharpBy > 1.0 && pixelsPerPixel > 1.0;
    }

    // A RUN OF DRAWINGS (batch I-2, 2026-11-26; Figma I-2 727:757, approved). Empty: the
    // layer has one drawing, its own pixels, as every layer before I-2 (and no project
    // without a run changes). Otherwise two or more, in time order (LayerDrawing): the frames
    // they start at rise, the first one's is 0. `shown` is the drawing the layer's own pixels
    // are - the one under the playhead for the panel on the canvas, so every tool draws on
    // it (Panel::showDrawingsAtPlace); the others keep theirs in `px`. The starts are FRAMES,
    // counted at `runRate`: a panel made longer or shorter moves no drawing (the user's
    // answer 6: "the drawings keep their frames and the last one holds, while the keys
    // stretch"), and one past the panel's end is kept, unseen, until the panel is long
    // enough again. Copied with the layer, as its keys are.
    QVector<LayerDrawing> drawings;
    int shown = 0;
    int runRate = 24;
    // THE RUN'S CYCLES (round FC-b; LayerCycle), in time order, none sharing a drawing.
    QVector<LayerCycle> cycles;
    bool hasRun() const { return drawings.size() > 1; }
    bool hasCycles() const { return hasRun() && !cycles.isEmpty(); }
    int drawingCount() const { return hasRun() ? int(drawings.size()) : 1; }
    int drawingStart(int i) const { return hasRun() && i >= 0 && i < drawings.size() ? drawings.at(i).start : 0; }
    // The drawing whose own time holds `frame` (counted at runRate): the last that starts at or
    // before it, as if there were no cycle - what an edit of the run's order works on.
    int plainDrawingAt(int frame) const
    {
        int at = 0;
        for (int i = 1; i < drawings.size() && drawings.at(i).start <= frame; ++i)
            at = i;
        return at;
    }
    // Where cycle `c` is (round FC-b), worked out from its drawings: false when it names a
    // drawing the run has not, or fewer than two.
    struct CycleSpan
    {
        int a = -1, b = -1; // its first and last drawn frame
        int from = 0;       // where its drawn frames start
        int period = 1;     // one pass
        int repeats = 0;    // where its repeats start (from + period)
        int next = INT_MAX; // the next drawing's start (none: INT_MAX)
        int until = INT_MAX; // where its repeats stop (INT_MAX: the panel's end)
    };
    bool cycleSpan(int c, CycleSpan *out) const
    {
        if (!hasRun() || c < 0 || c >= cycles.size())
            return false;
        const LayerCycle &cy = cycles.at(c);
        CycleSpan s;
        s.a = drawingIndexOf(cy.firstId);
        s.b = drawingIndexOf(cy.lastId);
        if (s.a < 0 || s.b <= s.a)
            return false;
        s.from = drawings.at(s.a).start;
        s.period = qMax(1, drawings.at(s.b).start - s.from + qMax(1, cy.lastLength));
        s.repeats = s.from + s.period;
        s.next = s.b + 1 < drawings.size() ? drawings.at(s.b + 1).start : INT_MAX;
        s.until = cy.end < 0 ? s.next : qMin(cy.end, s.next);
        *out = s;
        return true;
    }
    // The drawn frame a cycle shows at `frame` (one of its repeats): its place in a pass.
    int drawingInCycle(const CycleSpan &s, int frame) const
    {
        const int phase = ((frame - s.from) % s.period + s.period) % s.period;
        int k = s.a;
        for (int i = s.a + 1; i <= s.b && drawings.at(i).start - s.from <= phase; ++i)
            k = i;
        return k;
    }
    // The cycle whose drawn frames hold drawing `i`, -1: none.
    int cycleOfDrawing(int i) const
    {
        for (int c = 0; c < cycles.size(); ++c) {
            CycleSpan s;
            if (cycleSpan(c, &s) && i >= s.a && i <= s.b)
                return c;
        }
        return -1;
    }
    // The drawing shown at `frame` (counted at runRate): the last that starts at or before it -
    // or, on a cycle's repeat, the drawn frame it repeats; after a cycle's end, the one it ended on.
    int drawingAt(int frame) const
    {
        const int at = plainDrawingAt(frame);
        for (int c = 0; c < cycles.size(); ++c) {
            CycleSpan s;
            if (cycleSpan(c, &s) && at == s.b && frame >= s.repeats && s.until > s.repeats)
                return drawingInCycle(s, frame < s.until ? frame : s.until - 1);
        }
        return at;
    }
    // THE FRAMES LANE IN TIME (round FC-b; RunBlock): every block up to `frames` (the panel's
    // length at runRate) - a block that starts at or past it is not seen, the last one ends there.
    QVector<RunBlock> runBlocks(int frames) const
    {
        QVector<RunBlock> out;
        const int count = drawingCount();
        frames = qMax(1, frames);
        auto add = [&](RunBlock block) {
            if (block.start >= frames || block.end <= block.start)
                return false;
            block.end = qMin(block.end, frames);
            out.append(block);
            return true;
        };
        for (int i = 0; i < count; ++i) {
            const int start = drawingStart(i);
            const int next = i + 1 < count ? drawingStart(i + 1) : INT_MAX;
            int c = -1;
            CycleSpan s;
            for (int k = 0; k < cycles.size() && c < 0; ++k)
                if (cycleSpan(k, &s) && i >= s.a && i <= s.b)
                    c = k;
            RunBlock block;
            block.start = start;
            block.drawing = i;
            block.key = hasRun() ? drawings.at(i).id : QString();
            if (c < 0) {
                block.end = next;
                if (!add(block))
                    break;
                continue;
            }
            block.cycle = c;
            block.pass = 1;
            block.end = i < s.b ? next : qMin(s.repeats, next);
            if (!add(block))
                break;
            if (i < s.b)
                continue;
            // The repeats, pass after pass, to where they stop; then the frame they ended on.
            const QString first = cycles.at(c).firstId;
            int n = 0;
            bool seen = true;
            for (int passStart = s.repeats, pass = 2; seen && passStart < s.until && passStart < frames;
                 passStart += s.period, ++pass) {
                for (int k = s.a; k <= s.b; ++k) {
                    RunBlock rep;
                    rep.start = passStart + drawings.at(k).start - s.from;
                    if (rep.start >= s.until)
                        break;
                    rep.end = qMin(s.until, k < s.b ? passStart + drawings.at(k + 1).start - s.from
                                                    : passStart + s.period);
                    rep.drawing = k;
                    rep.cycle = c;
                    rep.pass = pass;
                    rep.key = first + QStringLiteral("~") + QString::number(n++);
                    if (!add(rep)) {
                        seen = false;
                        break;
                    }
                }
            }
            if (seen && s.until < next && s.until > s.repeats) {
                RunBlock held;
                held.start = s.until;
                held.end = next;
                held.drawing = drawingInCycle(s, s.until - 1);
                held.cycle = c;
                held.hold = true;
                held.key = first + QStringLiteral("~h");
                add(held);
            }
        }
        return out;
    }
    // The block of `blocks` (runBlocks) that holds `frame`; -1: none.
    static int runBlockAt(const QVector<RunBlock> &blocks, int frame)
    {
        for (int i = 0; i < blocks.size(); ++i)
            if (frame >= blocks.at(i).start && frame < blocks.at(i).end)
                return i;
        return -1;
    }
    // After an edit of the run: every cycle still names two of its drawings and has room for a
    // repeat, its last frame no longer than its hold, its end inside that hold - else it goes.
    // Cycles that come to share a drawing keep the first.
    void normalizeCycles()
    {
        if (!hasRun()) {
            cycles.clear();
            return;
        }
        QVector<LayerCycle> kept;
        int lastB = -1;
        for (int c = 0; c < cycles.size(); ++c) {
            LayerCycle cy = cycles.at(c);
            const int a = drawingIndexOf(cy.firstId), b = drawingIndexOf(cy.lastId);
            if (a < 0 || b <= a || a <= lastB)
                continue;
            const int next = b + 1 < drawings.size() ? drawings.at(b + 1).start : INT_MAX;
            const int hold = next == INT_MAX ? INT_MAX : next - drawings.at(b).start;
            cy.lastLength = qBound(1, cy.lastLength, qMax(1, hold));
            const int repeats = drawings.at(b).start + cy.lastLength;
            if (cy.end >= 0)
                cy.end = qMin(cy.end, next);
            if ((cy.end >= 0 ? cy.end : next) <= repeats)
                continue; // no room left for a repeat
            kept.append(cy);
            lastB = b;
        }
        std::sort(kept.begin(), kept.end(), [this](const LayerCycle &x, const LayerCycle &y) {
            return drawingIndexOf(x.firstId) < drawingIndexOf(y.firstId);
        });
        cycles = kept;
    }
    // Drawing `i` is about to leave the run: each cycle keeps its time - the frame before it in
    // a cycle holds over it, its first frame's place goes to the one after (Delete Frame's rule).
    void forgetDrawingInCycles(int i)
    {
        for (LayerCycle &cy : cycles) {
            const int a = drawingIndexOf(cy.firstId), b = drawingIndexOf(cy.lastId);
            if (a < 0 || b < 0)
                continue;
            if (i == a && a + 1 <= b) {
                cy.firstId = drawings.at(a + 1).id;
            } else if (i == b && b - 1 >= a) {
                cy.lastLength += drawings.at(b).start - drawings.at(b - 1).start;
                cy.lastId = drawings.at(b - 1).id;
            }
        }
    }
    // Drawings `i` onward moved `delta` frames (later or sooner): a cycle whose drawn frames move
    // keeps its length - its end moves with them - and one that ended where drawing `i` started
    // still ends there.
    void shiftDrawingsFrom(int i, int delta)
    {
        if (!hasRun() || delta == 0 || i < 0 || i >= drawings.size())
            return;
        for (int c = 0; c < cycles.size(); ++c) {
            CycleSpan s;
            if (!cycleSpan(c, &s) || cycles.at(c).end < 0)
                continue;
            if (s.b >= i || (s.b + 1 == i && cycles.at(c).end == s.next))
                cycles[c].end += delta;
        }
        for (int k = i; k < drawings.size(); ++k)
            drawings[k].start += delta;
        normalizeCycles();
    }
    // The cut where drawing `i` starts, moved to `start` (frames at runRate): with the drawings
    // after it, or `alone`. Alone, a cycle's last frame keeps where its repeats start, and a
    // cycle that ended at the cut still ends there.
    void moveCut(int i, int start, bool alone)
    {
        if (!hasRun() || i < 1 || i >= drawings.size() || start == drawings.at(i).start)
            return;
        if (!alone) {
            shiftDrawingsFrom(i, start - drawings.at(i).start);
            return;
        }
        const int old = drawings.at(i).start;
        for (int c = 0; c < cycles.size(); ++c) {
            CycleSpan s;
            if (!cycleSpan(c, &s))
                continue;
            if (i == s.b)
                cycles[c].lastLength = qMax(1, cycles.at(c).lastLength - (start - old));
            else if (i == s.b + 1 && cycles.at(c).end == old)
                cycles[c].end = start;
        }
        drawings[i].start = start;
        normalizeCycles();
    }
    // CYCLE EDITS (round FC-b; Figma FC-1 section 4). Drawings a .. b (two or more, in no cycle)
    // made a cycle: `total` frames from its first frame (the repeats put in after the drawn ones,
    // the drawings after moved later by what they need, as a paste moves them - answer 5), or,
    // `total` -1, filling the last frame's hold up to the next drawing or the panel's end
    // (nothing moves). The last frame counts as long as the one before it when it holds longer.
    // False when nothing can be made so (the caller has said why).
    bool makeCycle(int a, int b, int total)
    {
        if (!hasRun() || a < 0 || b <= a || b >= drawings.size())
            return false;
        for (int i = a; i <= b; ++i)
            if (cycleOfDrawing(i) >= 0)
                return false;
        const int next = b + 1 < drawings.size() ? drawings.at(b + 1).start : INT_MAX;
        const int hold = next == INT_MAX ? INT_MAX : next - drawings.at(b).start;
        LayerCycle cy;
        cy.firstId = drawings.at(a).id;
        cy.lastId = drawings.at(b).id;
        cy.lastLength = qMax(1, qMin(hold, drawings.at(b).start - drawings.at(b - 1).start));
        const int from = drawings.at(a).start;
        const int period = drawings.at(b).start - from + cy.lastLength;
        if (total < 0) {
            if (next != INT_MAX && from + period >= next)
                return false; // no time before the next drawing to fill
            cy.end = -1;
        } else {
            if (total <= period)
                return false;
            cy.end = from + total;
            if (b + 1 < drawings.size()) {
                // The repeats go in where the drawn frames end; what came after moves on.
                const int shift = total - period;
                for (int k = b + 1; k < drawings.size(); ++k)
                    drawings[k].start += shift;
            }
        }
        cycles.append(cy);
        normalizeCycles();
        return cycleOfDrawing(a) >= 0;
    }
    // Cycle `c` to be `total` frames long from its first frame (-1: filling up to the next drawing
    // or the panel's end). The drawings after it move by the change, sooner or later. `frames`:
    // the panel's length at runRate - a cycle to its end has that as its old end.
    bool setCycleLength(int c, int total, int frames)
    {
        CycleSpan s;
        if (!cycleSpan(c, &s))
            return false;
        if (total < 0) {
            if (s.next != INT_MAX && s.repeats >= s.next)
                return false;
            cycles[c].end = -1;
            normalizeCycles();
            return true;
        }
        if (total <= s.period)
            return false;
        const int oldUntil = s.until == INT_MAX ? qMax(frames, s.repeats + 1) : s.until;
        const int until = s.from + total;
        if (s.b + 1 < drawings.size() && until != oldUntil)
            for (int k = s.b + 1; k < drawings.size(); ++k)
                drawings[k].start += until - oldUntil;
        cycles[c].end = until;
        normalizeCycles();
        return true;
    }
    // Cycle `c`'s end handle let go at `endFrame`: the length setCycleLength takes - -1 (to the
    // panel's end, `frames` at runRate) when it reaches the end with no drawing after it.
    int cycleTotalForEnd(int c, int endFrame, int frames) const
    {
        CycleSpan s;
        if (!cycleSpan(c, &s))
            return -1;
        if (s.b + 1 >= drawings.size() && endFrame >= frames)
            return -1;
        return qMax(s.period + 1, endFrame - s.from);
    }
    // Cycle `c`'s first repeat to start at `repeatsAt` (its last drawn frame longer or shorter -
    // the cut after it dragged); the repeats follow; nothing after the cycle moves.
    bool setCycleRepeatsAt(int c, int repeatsAt)
    {
        CycleSpan s;
        if (!cycleSpan(c, &s))
            return false;
        const int bStart = drawings.at(s.b).start;
        const int most = s.until == INT_MAX ? repeatsAt : s.until - 1;
        cycles[c].lastLength = qMax(1, qMin(repeatsAt, most) - bStart);
        normalizeCycles();
        return true;
    }
    // The drawing that the frame `frame` shows when it is in a cycle's repeats or the hold after
    // it - the cycle in `*cycle`, the repeat block in `*block` (runBlocks) - or -1 outside them.
    int repeatAt(int frame, int frames, int *cycle = nullptr, RunBlock *block = nullptr) const
    {
        const QVector<RunBlock> blocks = runBlocks(frames);
        const int at = runBlockAt(blocks, frame);
        if (at < 0 || !blocks.at(at).repeat())
            return -1;
        if (cycle)
            *cycle = blocks.at(at).cycle;
        if (block)
            *block = blocks.at(at);
        return blocks.at(at).drawing;
    }
    int drawingIndexOf(const QString &drawingId) const
    {
        for (int i = 0; i < drawings.size(); ++i)
            if (drawings.at(i).id == drawingId)
                return i;
        return -1;
    }
    // The id of the drawing the layer shows; empty for a layer without a run.
    QString shownId() const { return hasRun() && shown >= 0 && shown < drawings.size() ? drawings.at(shown).id : QString(); }
    // The pixels of drawing `i`, wherever they are kept.
    const LayerPixels &pixelsOf(int i) const
    {
        return !hasRun() || i == shown || i < 0 || i >= drawings.size() ? static_cast<const LayerPixels &>(*this)
                                                                       : drawings.at(i).px;
    }
    LayerPixels &pixelsOf(int i)
    {
        return !hasRun() || i == shown || i < 0 || i >= drawings.size() ? static_cast<LayerPixels &>(*this)
                                                                       : drawings[i].px;
    }
    // This layer as drawing `i` alone - its pixels the layer's own, no run: for whatever
    // draws, measures or writes one drawing with the code that takes a layer. Shared pixels,
    // nothing copied.
    Layer asDrawing(int i) const
    {
        Layer one = *this;
        static_cast<LayerPixels &>(one) = pixelsOf(i);
        one.drawings.clear();
        one.cycles.clear();
        one.shown = 0;
        return one;
    }
    // Drawing `i` onto the layer: the one shown goes back among the others. No pixel is
    // copied or changed. False when it is there already (or there is no such drawing).
    bool show(int i)
    {
        if (!hasRun() || i == shown || i < 0 || i >= drawings.size())
            return false;
        drawings[shown].px = static_cast<const LayerPixels &>(*this);
        static_cast<LayerPixels &>(*this) = drawings.at(i).px;
        drawings[i].px = LayerPixels();
        shown = i;
        return true;
    }
    // The starts counted at `rate` from now on, each drawing at its time to the nearest frame
    // and never on the frame of the one before it. What an edit does first, so that it works
    // in the project's frames; nothing for a run already at that rate.
    void countRunAt(int rate)
    {
        rate = rate < 1 ? 1 : rate;
        if (!hasRun() || rate == runRate) {
            runRate = hasRun() ? runRate : rate;
            return;
        }
        for (int i = 1; i < drawings.size(); ++i) {
            const int moved = int(std::floor(double(drawings.at(i).start) * rate / runRate + 0.5));
            drawings[i].start = moved > drawings.at(i - 1).start ? moved : drawings.at(i - 1).start + 1;
        }
        // A cycle's last frame and its end, counted the same way (round FC-b).
        for (LayerCycle &cy : cycles) {
            cy.lastLength = qMax(1, int(std::floor(double(cy.lastLength) * rate / runRate + 0.5)));
            if (cy.end >= 0)
                cy.end = int(std::floor(double(cy.end) * rate / runRate + 0.5));
        }
        runRate = rate;
        normalizeCycles();
    }
    // Every drawing's pixels, the shown one's first: for whatever must reach all of them (a
    // fold, a margin, a resize).
    template <typename Visit>
    void forEachPixels(Visit visit)
    {
        visit(static_cast<LayerPixels &>(*this));
        if (hasRun())
            for (int i = 0; i < drawings.size(); ++i)
                if (i != shown)
                    visit(drawings[i].px);
    }
    template <typename Visit>
    void forEachPixels(Visit visit) const
    {
        visit(static_cast<const LayerPixels &>(*this));
        if (hasRun())
            for (int i = 0; i < drawings.size(); ++i)
                if (i != shown)
                    visit(drawings.at(i).px);
    }
};

// LAYER MOTION (batch I-1): a pose as a transform of stage px about `pivot` (stage px):
// sized and turned about it, then moved. Panel::motionOf, and the canvas's Move box.
inline QTransform layerPoseTransform(const QPointF &pivot, const shotcam::LayerPose &pose)
{
    QTransform t;
    t.translate(pivot.x() + pose.dx, pivot.y() + pose.dy);
    t.rotate(pose.rotation);
    t.scale(pose.scale, pose.scale);
    t.translate(-pivot.x(), -pivot.y());
    return t;
}

// THE SWING POINT RULE (group animation round GA-c; Figma GA-3 826:757 sections 1 and 2, the user's answer 3 of
// 2026-12-05). Keys that all turn alike and are all one size - or one key - make no difference in turn or size: the
// motion centre then shows nowhere in the film, and moving it changes no frame. Once they differ, it is the point
// every in-between turns and sizes about.
inline bool layerKeysTurnOrSize(const QVector<shotcam::LayerKey> &keys)
{
    for (const shotcam::LayerKey &k : keys)
        if (k.pose.rotation != keys.first().pose.rotation || k.pose.scale != keys.first().pose.scale)
            return true;
    return false;
}

// The keys' moves for a motion centre moved from `from` to `to` (both frame px, or both stage px): each key's
// transform maps every point where it did before - it maps `to` where it mapped it, and its turn and size are kept.
// While the keys neither turn nor size differently, every in-between is kept exactly too.
inline void moveMotionCentreKeepingFrames(QVector<shotcam::LayerKey> &keys, const QPointF &from, const QPointF &to)
{
    for (shotcam::LayerKey &k : keys) {
        const QPointF d = layerPoseTransform(from, k.pose).map(to) - to;
        k.pose.dx = d.x();
        k.pose.dy = d.y();
    }
}

// The frame of a panel of `frames` a layer key sits on: its place, to the nearest frame, on
// one of the panel's frames (batch I-1). "A key at the playhead" is a key on its frame.
inline int layerKeyFrame(const shotcam::LayerKey &key, int frames)
{
    frames = frames < 1 ? 1 : frames;
    const int f = int(std::floor(key.at * frames + 0.5));
    return f < 0 ? 0 : (f > frames - 1 ? frames - 1 : f);
}

// The depth range and the picture plane (Phase 2B).
inline constexpr double kMinParallax = 0.0;
inline constexpr double kMaxParallax = 2.0;

// True for a group (folder) entry — a UI/organisation row, never a paint
// target.
inline bool isGroupLayer(const Layer &layer)
{
    return layer.type == QLatin1String("group");
}

// A fresh, fully transparent layer image at the PROJECT'S canvas size.
// There is no default size: the caller must know what document it is
// creating pixels for — a silent 960x540 here is exactly the class of
// defect the resolution epic removed.
inline QImage makeLayerImage(const QSize &size)
{
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    return img;
}

// A new raster layer with a fresh UUID and a transparent image.
inline Layer makeRasterLayer(const QString &name, const QSize &size)
{
    Layer layer;
    layer.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    layer.name = name;
    layer.type = QStringLiteral("raster");
    layer.image = makeLayerImage(size);
    return layer;
}

// One storyboard panel: its layered drawing plus shot metadata and undo history.
struct Panel
{
    // Layer stack, index 0 = bottom-most. Drawing goes to the active layer.
    QVector<Layer> layers;
    int activeLayerIndex = 0;

    QString shotType = QStringLiteral("Medium");
    QString cameraAngle = QStringLiteral("Eye level");
    QString lens = QStringLiteral("Normal (35-50mm)");
    QString mood;
    QString notes;
    // THE PANEL'S LENGTH (2026-11-06, batch 5 of the proposals of
    // 2026-11-06; it was whole seconds, 1 to 30): `frames` counted at
    // `rate` frames per second - the project's rate when the length was
    // last set. Read it ONLY through shotcam::panelFrames(panel, fps),
    // which counts it at the rate asked for (rounded to the nearest frame,
    // at least 1). So a frame-rate change keeps every panel's TIME and
    // rewrites no panel, and whatever holds a panel or a length (the undo
    // history, the panel clipboard) stays right at any rate. At least 1
    // frame, no maximum. 72 at 24 is the old default, 3 s, for a panel
    // made without a length; the app's own new panels get 1 s
    // (StoryboardPage::makeProjectPanel, MainWindow::buildScenesFromJson).
    int frames = 72;
    int rate = 24;
    void setLength(int frameCount, int fps)
    {
        frames = frameCount < 1 ? 1 : frameCount;
        rate = fps < 1 ? 1 : fps;
    }
    // Undo/redo lives in the app-wide QUndoStack (MainWindow), not per panel.

    // THE PANEL'S STAGE MARGIN (2026-11-06, batch 6a of the proposals of
    // 2026-11-06): the px of stage around the shot's frame on each side -
    // this panel's own, where it was the project's alone (Phase 2A). The
    // layers are the frame plus this margin; pixels stay the truth for the
    // size (canvasSize()). Until Stage mode (batch 6c) can change one
    // panel's, every panel holds the project's margin: the loader gives it
    // from the pixels, a new panel the project's, a margin change every
    // panel the new one, and Duplicate and Paste the source's with its
    // pixels. Saved per panel as "margin": [left, top, right, bottom]
    // (omitted when 0, file version 2). stage() is the panel's stage.
    //
    // ITS OWN MARGIN (batch 6c, Stage mode): `ownMargin` when this panel's
    // differs from the project's, side by side if it likes. The camera's keys
    // stay in one space across the scene's panels - the stage px of the
    // project's margin, which is frame space plus that margin - so a move
    // between panels of different stages is smooth and every panel at the
    // project's margin reads them as it always has. `keyShift` is what this
    // panel adds to read a key on its own stage (shotcam::toPanelSpace), zero
    // unless ownMargin. The pages and the exports ask shotcam::panelStage.
    QMargins margin;
    bool ownMargin = false;
    QPoint keyShift;
    shotcam::Stage stage() const { return shotcam::stageWithMargins(canvasSize(), margin); }
    // A new margin and the stage size it makes: EVERY LAYER AT REST, then only its
    // rectangle, nothing to copy (batch 6b-V). What a full image holds that its
    // tiles do not yet is folded first. The caller reopens the panel on the canvas.
    void marginTo(const QMargins &newMargin, const QSize &newSize)
    {
        const QRect stageRect(QPoint(-newMargin.left(), -newMargin.top()), newSize);
        for (Layer &layer : layers) {
            if (layer.type == QLatin1String("group"))
                continue;
            const bool paper = layer.type == QLatin1String("background");
            const QPoint at = frameAt();
            // Every drawing of a run (batch I-2), each as the layer's own pixels always were.
            layer.forEachPixels([&](LayerPixels &px) {
                if (!px.image.isNull() && !px.tilesCurrent()) {
                    const QImage image = layertiles::foldable(px.image)
                        ? px.image
                        : px.image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
                    const quint32 fill = paper ? layertiles::paperFill(image, px.tiles) : 0u;
                    px.tiles = layertiles::fold(image, at, fill, px.tiles, px.image.cacheKey());
                }
                px.image = QImage();
                px.tilesOf = 0;
                if (px.tiles) // a drawing that holds nothing yet stays nothing
                    px.stageRect = stageRect;
            });
            layer.stageRect = stageRect;
        }
        margin = newMargin;
    }
    // Whether this panel holds the project's margin or its own, after the
    // project's or the panel's changed.
    void settleMargin(const QSize &projectMargin)
    {
        const QMargins project(projectMargin.width(), projectMargin.height(), projectMargin.width(),
                               projectMargin.height());
        ownMargin = margin != project;
        keyShift = ownMargin
            ? QPoint(margin.left() - projectMargin.width(), margin.top() - projectMargin.height())
            : QPoint();
    }
    // The stage this panel would have at the project's margin: what the keys'
    // space measures. Its own size unless it has its own margin.
    QSize cameraCanvas() const
    {
        const QSize size = canvasSize();
        if (!ownMargin)
            return size;
        const QSize frame = stage().frame;
        return QSize(frame.width() + 2 * (margin.left() - keyShift.x()),
                     frame.height() + 2 * (margin.top() - keyShift.y()));
    }

    // The shot camera's name for this panel (camera/CameraModel.h): a key
    // is anchored to it. Minted per object, never copied, never saved.
    shotcam::PanelUid uid;
    // THE PANEL'S STABLE ID (2026-11-04, batch 2 of the proposals of
    // 2026-11-02): a UUID minted when the panel is made, saved in the
    // manifest as "id", and the name of its image files
    // (p_<id12>.png, p_<id12>_l_<layer id12>.png - ProjectIO), so an
    // insert, move or delete changes the manifest and no file. A clone
    // (StoryboardPage::clonePanel) is a new Panel: its own id. A loaded
    // panel without one is given one and saved with it.
    QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);

    // AI video generation. KEPT DATA WITH NO UI: the Generation screen that
    // wrote these was removed (HANDOFF "Pass 3"), and nothing in the app
    // reads or shows them now. ProjectIO still loads and saves every one,
    // exactly as saved, so a project that carries takes keeps them -
    // Lifecycle (am) is the only thing that will notice if that stops
    // being true.
    QString generationStatus = QStringLiteral("Not Queued"); // Not Queued, Queued,
                                                             // Generating, Complete, Failed
    QString generatedVideoPath; // mirrors the SELECTED take's videoPath (Export/Save compat)
    QString falRequestId;       // fal.ai request id, for polling

    // Version tree: multiple generated takes; one is selected as the chosen shot.
    QVector<GeneratedTake> takes;
    QString selectedTakeId;     // id of the currently chosen take

    Layer *activeLayer()
    {
        if (activeLayerIndex < 0 || activeLayerIndex >= layers.size())
            return nullptr;
        return &layers[activeLayerIndex];
    }
    const Layer *activeLayer() const
    {
        if (activeLayerIndex < 0 || activeLayerIndex >= layers.size())
            return nullptr;
        return &layers.at(activeLayerIndex);
    }

    // The group entry owning `layer`, or null (root layer / group row).
    const Layer *groupOf(const Layer &layer) const
    {
        if (layer.groupId.isEmpty())
            return nullptr;
        for (const Layer &candidate : layers)
            if (candidate.id == layer.groupId
                && candidate.type == QLatin1String("group"))
                return &candidate;
        return nullptr;
    }

    // Group-aware render state: a member inherits its folder's visibility
    // (both eyes must be on) and multiplies by the folder's opacity.
    bool layerEffectivelyVisible(const Layer &layer) const
    {
        if (!layer.visible)
            return false;
        const Layer *group = groupOf(layer);
        return !group || group->visible;
    }
    double layerEffectiveOpacity(const Layer &layer) const
    {
        const double own = qBound(0.0, layer.opacity, 1.0);
        const Layer *group = groupOf(layer);
        return group ? own * qBound(0.0, group->opacity, 1.0) : own;
    }

    // THE FOLDER RULE (Phase 2B, the user's decision D11), its one place: a
    // member uses its folder's depth (its own is kept, unused); the paper
    // is always the picture plane.
    double effectiveParallax(const Layer &layer) const
    {
        if (layer.type == QLatin1String("background"))
            return 1.0;
        const Layer *group = groupOf(layer);
        return qBound(kMinParallax, group ? group->parallax : layer.parallax, kMaxParallax);
    }
    // A layer that is drawn: not a folder, has pixels, visible and not clear. A layer that
    // moves (batch I-1) has its opacity in its keys, so its slider's value does not hide it.
    bool layerDrawn(const Layer &layer) const
    {
        return !isGroupLayer(layer) && layer.hasPixels() && layerEffectivelyVisible(layer)
            && (layer.moves() || layerEffectiveOpacity(layer) > 0.0);
    }

    // --- LAYER MOTION (batch I-1) ------------------------------------------------------
    // THE LAYER'S MOTION FIRST, THEN ITS DEPTH AND THE CAMERA (the user's words): every
    // consumer that draws a panel at a time - the canvas, the preview, the SHOTS clips, the
    // strip, the MP4 and the stills - poses a moving layer with motionOf(layerPoseAt) in
    // stage px, and only then places it for its depth (shotcam::layerToStage) and the
    // camera. `at` is the place in the panel: 0 its first frame, 1 its end.
    // THE GROUP'S MOTION (round GA-a): a layer's folder when that folder moves (Animate on, a key kept).
    const Layer *movingFolderOf(const Layer &layer) const
    {
        if (layer.type == QLatin1String("background") || isGroupLayer(layer))
            return nullptr;
        const Layer *group = groupOf(layer);
        return group && group->folderMoves() ? group : nullptr;
    }
    // A layer moves when its own keys move it or its folder's do (or while a drag in Top View slides it: round 4D2).
    bool layerMoves(const Layer &layer) const
    {
        return (layer.moves() || !layer.slide.isNull() || movingFolderOf(layer)) && layerDrawn(layer);
    }
    bool hasMotion() const
    {
        for (const Layer &layer : layers)
            if (layerMoves(layer))
                return true;
        return false;
    }
    // A layer's own pose at `at`; a folder's, the group's pose (its keyed opacity from 1: it multiplies the
    // folder's Opacity, the user's answer 6 to GA-1).
    // `inSet` (round 4D2; here and in the chain below): the place it has in a 3D SCENE'S SET, where a key may also hold
    // how far it stands and the layer walks (CameraModel.h, poseInSet). The 3D camera's code says so, and the canvas in
    // a 3D scene; everything else reads exactly what it did.
    shotcam::LayerPose layerPoseAt(const Layer &layer, double at, bool inSet = false) const
    {
        if (isGroupLayer(layer)) {
            if (!layer.folderMoves())
                return shotcam::LayerPose();
            return inSet ? shotcam::poseInSet(layer.keys, at, 1.0, qBound(kMinParallax, layer.parallax, kMaxParallax), false,
                                              nullptr)
                         : shotcam::poseFromKeys(layer.keys, at, 1.0);
        }
        if (!layer.moves()) {
            shotcam::LayerPose rest;
            rest.opacity = layer.opacity;
            return rest;
        }
        if (inSet && walksItself(layer))
            return shotcam::poseInSet(layer.keys, at, layer.opacity,
                                      layer.is3D() ? layer.model.distance : qBound(kMinParallax, layer.parallax, kMaxParallax),
                                      layer.is3D(), nullptr);
        return shotcam::poseFromKeys(layer.keys, at, layer.opacity);
    }
    // A layer whose OWN keys say how far it stands in a 3D scene's set (round 4D2). Never one in a folder: there the
    // distance is the folder's (effectiveParallax's rule, D11) and a member's own number is kept, unused - but a 3D
    // model's, whose distance is always its own.
    bool walksItself(const Layer &layer) const
    {
        return layer.moves() && shotcam::keysHoldDepth(layer.keys) && (layer.is3D() || !groupOf(layer));
    }
    // The folder whose keys say how far a drawing in it stands; null when none do.
    const Layer *walkingFolderOf(const Layer &layer) const
    {
        const Layer *folder = layer.is3D() ? nullptr : movingFolderOf(layer);
        return folder && shotcam::keysHoldDepth(folder->keys) ? folder : nullptr;
    }
    // THE DEPTH OF A DRAWING'S CARD IN A 3D SCENE at `at` (round 4D2): its key's, or its folder's key's, else its one
    // Depth (effectiveParallax) - and that one for everything in a 2D scene.
    double depthInSet(const Layer &layer, double at) const
    {
        const double rest = effectiveParallax(layer);
        double there = rest;
        if (layer.type == QLatin1String("background"))
            return rest;
        if (isGroupLayer(layer)) {
            if (layer.folderMoves())
                shotcam::poseInSet(layer.keys, at, 1.0, rest, false, &there);
        } else if (const Layer *folder = walkingFolderOf(layer)) {
            shotcam::poseInSet(folder->keys, at, 1.0, rest, false, &there);
        } else if (!layer.is3D() && walksItself(layer)) {
            shotcam::poseInSet(layer.keys, at, layer.opacity, rest, false, &there);
        }
        return qBound(kMinParallax, there, kMaxParallax);
    }
    // THE MODEL OF A 3D LAYER WHERE ITS KEYS STAND IT in a 3D scene at `at` (round 4D2: its place keys; round 4F, 2026-12-21:
    // its turn and its size keys, and a moving folder carries it - the user's words a and b). Its keys first, then its
    // folder's, as a drawing's motion (motionAt): each pose moves the model's centre as it moves that point of its picture
    // - about the pose's pivot, so a turn or a size about a pivot off the model carries it round or away - its Rotate
    // turns it about the camera's line of sight (its roll; clockwise as the picture's), its Size makes it larger in the
    // set (Model3D::setSize), its orbit and tilt are added to its own; a walking folder takes it nearer or farther along
    // its ray as it takes its drawings (Model3D::setFar). A key without a distance stands for the model's own (0: fitted,
    // layer3d::modelDistance). Until round 4F (the 4D2 lines, for the record): model.x += pose.dx; model.y += pose.dy;
    // model.distance = there - which is what this gives for a key that neither turns nor sizes.
    bool modelMovesInSet(const Layer &layer) const { return layer.is3D() && (layer.moves() || movingFolderOf(layer)); }
    Layer::Model3D modelInSet(const Layer &layer, double at) const
    {
        Layer::Model3D model = layer.model;
        if (!modelMovesInSet(layer))
            return model;
        const QPointF c0 = stage().frameCentre();
        if (layer.moves()) {
            double there = model.distance;
            const shotcam::LayerPose pose = shotcam::poseInSet(layer.keys, at, layer.opacity, model.distance, true, &there);
            poseModel(&model, pose, pivotOnStage(layer), c0);
            model.orbit += pose.orbit;
            model.tilt += pose.tilt;
            model.distance = there;
        }
        if (const Layer *folder = movingFolderOf(layer)) {
            poseModel(&model, layerPoseAt(*folder, at, true), pivotOnStage(*folder), c0);
            if (shotcam::keysHoldDepth(folder->keys)) { // a walking folder: as far again as its Depth is less
                const double rest = qBound(kMinParallax, folder->parallax, kMaxParallax);
                double there = rest;
                shotcam::poseInSet(folder->keys, at, 1.0, rest, false, &there);
                if (there > 0.0)
                    model.setFar *= rest / qBound(kMinParallax, there, kMaxParallax);
            }
        }
        return model;
    }
    // One pose on a model (modelInSet): its centre, `c0` + (x, y) in stage px, goes where the pose takes that point of the
    // picture - pivot + d + R S (centre - pivot), exactly + d when it neither turns nor sizes - and it turns and grows.
    static void poseModel(Layer::Model3D *model, const shotcam::LayerPose &pose, const QPointF &pivot, const QPointF &c0)
    {
        const double s = pose.scale > 0.0 ? pose.scale : 1.0, r = pose.rotation * (3.14159265358979323846 / 180.0);
        const double cs = std::cos(r) * s, sn = std::sin(r) * s;
        const double qx = c0.x() + model->x - pivot.x(), qy = c0.y() + model->y - pivot.y();
        model->x += (cs - 1.0) * qx - sn * qy + pose.dx;
        model->y += sn * qx + (cs - 1.0) * qy + pose.dy;
        model->roll -= pose.rotation; // the picture's clockwise is the model's roll the other way (y up in its space)
        model->setSize *= s;
    }
    // Any drawing of the panel that walks in a 3D scene's set: its picture is never the 2D camera's (evaluateAtPanel).
    bool cardsWalk() const
    {
        for (const Layer &layer : layers)
            if (!layer.is3D() && layerDrawn(layer) && (walksItself(layer) || walkingFolderOf(layer)))
                return true;
        return false;
    }
    QPointF pivotOnStage(const Layer &layer) const { return layer.pivot + QPointF(frameAt()); }
    // The posing pivot (round GA-b, reworked): stage px, the art as drawn - the motion centre until moved.
    QPointF posingPivotOnStage(const Layer &layer) const
    {
        return layer.posingPivotSet ? layer.posingPivot + QPointF(frameAt()) : pivotOnStage(layer);
    }
    // Stage px to stage px: sized and turned about the pivot, then moved.
    QTransform motionOf(const Layer &layer, const shotcam::LayerPose &pose) const
    {
        return layerPoseTransform(pivotOnStage(layer), pose);
    }
    // THE ONE CHAIN (round GA-a; Camera Phase 4 places its cards with it - HANDOFF, "the parent transform"):
    // a layer's own pose, then its folder's - a point of the drawing goes through the layer's motion and then
    // the group's (QTransform maps row vectors: own * folder applies own first). A layer in no moving folder:
    // its own, exactly as before; a folder itself: identity (it has no pixels).
    QTransform ownMotionAt(const Layer &layer, double at, bool inSet = false) const
    {
        if (layer.moves())
            return motionOf(layer, layerPoseAt(layer, at, inSet));
        return layer.slide.isNull() ? QTransform() : QTransform::fromTranslate(layer.slide.x(), layer.slide.y());
    }
    QTransform folderMotionAt(const Layer &layer, double at, bool inSet = false) const
    {
        const Layer *folder = movingFolderOf(layer);
        return folder ? motionOf(*folder, layerPoseAt(*folder, at, inSet)) : QTransform();
    }
    QTransform motionAt(const Layer &layer, double at, bool inSet = false) const
    {
        if (!movingFolderOf(layer))
            return ownMotionAt(layer, at, inSet);
        return ownMotionAt(layer, at, inSet) * folderMotionAt(layer, at, inSet);
    }
    // THE PANEL A 3D CAMERA'S FRAME IS PAINTED FROM (round 4D2): each card and folder that walks in the set stands still
    // at `at`'s place - one key with its pose there, its Depth the one there - so the painter, which asks a layer's
    // motion and its one Depth, needs to know nothing of the walk. A 3D layer is left as it is: its model is stood by
    // modelInSet - but with `models`, for the Move tool's view of the stage, a 3D layer's picture is posed there too. Its
    // pixels are shared, not copied.
    Panel standingInSet(double at, bool models = false) const
    {
        Panel still = *this;
        for (int i = 0; i < layers.size(); ++i) {
            const Layer &layer = layers.at(i);
            const bool folderWalks = isGroupLayer(layer) && layer.folderMoves() && shotcam::keysHoldDepth(layer.keys);
            if (!folderWalks && ((layer.is3D() && !models) || !walksItself(layer)))
                continue;
            shotcam::LayerKey key;
            key.at = at;
            key.pose = layerPoseAt(layer, at, true);
            Layer &there = still.layers[i];
            if (!layer.is3D())
                there.parallax = depthInSet(layer, at);
            there.keys = {key};
        }
        return still;
    }
    // What it is drawn with at `at`, its own part: its keyed opacity when it moves, times its folder's Opacity.
    double ownOpacityAt(const Layer &layer, double at) const
    {
        if (!layer.moves())
            return layerEffectiveOpacity(layer);
        const double own = qBound(0.0, layerPoseAt(layer, at).opacity, 1.0);
        const Layer *group = groupOf(layer);
        return group ? own * qBound(0.0, group->opacity, 1.0) : own;
    }
    // The group's keyed opacity at `at` (1 for a layer in no moving folder).
    double folderOpacityAt(const Layer &layer, double at) const
    {
        const Layer *folder = movingFolderOf(layer);
        return folder ? qBound(0.0, layerPoseAt(*folder, at).opacity, 1.0) : 1.0;
    }
    double layerOpacityAt(const Layer &layer, double at) const
    {
        return ownOpacityAt(layer, at) * folderOpacityAt(layer, at);
    }

    // --- DRAWINGS (batch I-2) ----------------------------------------------------------
    // A layer with a run shows, at every frame, the drawing exposed there. Every consumer
    // that draws a panel at a time asks drawnAtPlace(layer, at) for the layer to draw - the
    // layer itself when it has no run, so a project without one draws exactly as before.
    // `at` is the place in the panel, as for the motion: 0 its first frame, 1 its end.
    bool layerHasRun(const Layer &layer) const { return layer.hasRun() && !isGroupLayer(layer); }
    bool hasRuns() const
    {
        for (const Layer &layer : layers)
            if (layerHasRun(layer))
                return true;
        return false;
    }
    // The frame of the layer's run (counted at its runRate) at the place `at`.
    int runFrameAtPlace(const Layer &layer, double at) const
    {
        const double f = at * frames * double(layer.runRate < 1 ? 1 : layer.runRate) / double(rate < 1 ? 1 : rate);
        return f <= 0.0 ? 0 : int(std::floor(f + 1e-6));
    }
    int drawingAtPlace(const Layer &layer, double at) const
    {
        return layerHasRun(layer) ? layer.drawingAt(runFrameAtPlace(layer, at)) : 0;
    }
    // A run with a drawing that starts inside the panel: its picture changes over its time.
    bool runChangesIn(const Layer &layer) const
    {
        if (!layerHasRun(layer) || !layerEffectivelyVisible(layer))
            return false;
        return layer.drawings.at(1).start
            < double(frames) * double(layer.runRate < 1 ? 1 : layer.runRate) / double(rate < 1 ? 1 : rate);
    }
    bool hasLiveRuns() const
    {
        for (const Layer &layer : layers)
            if (runChangesIn(layer))
                return true;
        return false;
    }
    // The picture is not one picture: a layer moves, or a run changes drawing.
    bool changesOverTime() const { return hasMotion() || hasLiveRuns(); }
    // On every layer with a run, the drawing exposed at `at` (the canvas draws on what a
    // layer shows). True when any layer changed drawing; no pixel is copied.
    bool showDrawingsAtPlace(double at)
    {
        bool changed = false;
        for (Layer &layer : layers)
            if (layerHasRun(layer))
                changed = layer.show(layer.drawingAt(runFrameAtPlace(layer, at))) || changed;
        return changed;
    }
    // True when any drawn layer is off the picture plane: only then does
    // the camera place the layers one by one (shotcam's layered path).
    bool hasDepth() const
    {
        for (const Layer &layer : layers)
            if (layerDrawn(layer) && effectiveParallax(layer) != 1.0)
                return true;
        return false;
    }
    int depthLayerCount() const
    {
        int n = 0;
        for (const Layer &layer : layers)
            if (layerDrawn(layer) && effectiveParallax(layer) != 1.0)
                ++n;
        return n;
    }

    // The panel's canvas size — THE runtime size authority. Pixels are the
    // truth: the size is whatever the layers actually are (the manifest
    // shaped them at load/create). Derived from the first layer owning an
    // image, because group folders deliberately own none. Invalid when the
    // panel has no image layers, which no creation or load path produces.
    QSize canvasSize() const
    {
        for (const Layer &layer : layers)
            if (layer.hasPixels())
                return layer.pixelSize();
        return QSize();
    }

    // Where the frame's top-left is in this panel's full images.
    QPoint frameAt() const { return QPoint(margin.left(), margin.top()); }
    // The full images back, one after another (LayerFolder::open does it in
    // parallel, and this is then nothing). The panel on the canvas has them.
    void unfoldNow()
    {
        for (Layer &layer : layers)
            layer.unfoldNow();
    }

    // Composite all VISIBLE layers bottom-to-top with per-layer opacity onto
    // white paper. This is the single merged view — thumbnails, onion skin,
    // the animatic preview, and Export all read this instead of raw pixels.
    // Group folders paint nothing themselves; members composite with the
    // folder's visibility/opacity applied. Sized from the panel's OWN
    // layers, so it can never crop a document to some other size.
    // `at` (2026-11-26, the user's answer 2 to hand test I2-1): the place in the panel the
    // picture is of - 0, the first frame, for everyone who shows a panel as one picture; the
    // onion skin asks for the previous panel's LAST frame (what was on screen just before the
    // cut): each run's drawing there, each moving layer's pose there.
    QPixmap flattenedPixmap(double at = 0.0) const
    {
        const QImage out = flattenedImage(at);
        return out.isNull() ? QPixmap() : QPixmap::fromImage(out);
    }
    // The same composite as an image - usable on a worker thread (a QPixmap
    // belongs to the UI thread), for the strip's parallel thumbnails.
    QImage flattenedImage(double at = 0.0) const
    {
        const QSize size = canvasSize();
        if (!size.isValid())
            return QImage();
        QImage out(size, QImage::Format_ARGB32_Premultiplied);
        out.fill(Qt::white); // paper — keeps blank checks / ghosts / export identical
        QPainter painter(&out);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        for (const Layer &stored : layers) {
            if (stored.type == QLatin1String("group"))
                continue;
            // A run of drawings (batch I-2): its FIRST drawing, whichever the layer shows -
            // the flatten is the panel's first frame, as for a layer that moves. (At another
            // place: the drawing exposed there.)
            Layer first;
            if (layerHasRun(stored))
                first = stored.asDrawing(drawingAtPlace(stored, at));
            const Layer &layer = layerHasRun(stored) ? first : stored;
            if (!layerEffectivelyVisible(layer) || !layer.hasPixels())
                continue;
            // A layer that moves (batch I-1): AT THE PANEL'S FIRST FRAME (the user's answer
            // 8: the strip's thumbnails and the SHOTS clips show the first frame), its
            // whole image through its pose - never tile by tile, which would seam when
            // turned or sized.
            if (layerMoves(layer)) {
                const double posed = layerOpacityAt(layer, at);
                if (posed <= 0.0)
                    continue;
                painter.save();
                painter.setOpacity(posed);
                const QTransform motion = motionAt(layer, at);
                painter.setTransform(motion);
                // A 3D layer posed larger than its pixels (round 3D): from the picture its model was
                // drawn larger for, so it is sharp - not its stage-size pixels enlarged.
                if (layer.sharpAt(std::sqrt(qAbs(motion.determinant())))) {
                    painter.scale(double(size.width()) / layer.modelSharp.width(),
                                  double(size.height()) / layer.modelSharp.height());
                    painter.drawImage(0, 0, layer.modelSharp);
                } else {
                    painter.drawImage(0, 0, layer.pixels());
                }
                painter.restore();
                continue;
            }
            const double opacity = layerEffectiveOpacity(layer);
            if (opacity <= 0.0)
                continue;
            painter.setOpacity(opacity);
            layer.paintTo(painter);
        }
        painter.end();
        return out;
    }
    // Everything of a layer's motion that shapes a picture (batch I-1), for the
    // fingerprints: nothing for a layer without motion, so theirs read as before.
    static void appendMotion(QVector<quint64> &fp, const Layer &layer)
    {
        auto bits = [](double v) {
            quint64 b = 0;
            memcpy(&b, &v, sizeof(b));
            return b;
        };
        if (!layer.slide.isNull()) // (a drag in Top View, round 4D2)
            fp << 0x534c494445ull << bits(layer.slide.x()) << bits(layer.slide.y()); // "SLIDE"
        if (!layer.hasMotionData())
            return;
        fp.append(0x4d4f54494f4eull ^ quint64(layer.animate)); // "MOTION"
        fp.append(bits(layer.pivot.x()));
        fp.append(bits(layer.pivot.y()));
        for (const shotcam::LayerKey &k : layer.keys)
            fp << bits(k.at) << bits(k.pose.dx) << bits(k.pose.dy) << bits(k.pose.rotation)
               << bits(k.pose.scale) << bits(k.pose.opacity) << quint64(k.ease);
        if (shotcam::keysTurnModel(layer.keys)) { // a 3D model's turn (round 4F): only keys that hold one, so others read as before
            fp.append(0x5455524eull); // "TURN"
            for (const shotcam::LayerKey &k : layer.keys)
                fp << bits(k.pose.orbit) << bits(k.pose.tilt);
        }
        if (!shotcam::keysHoldDepth(layer.keys)) // (round 4D2: keys without the number read as before it)
            return;
        fp.append(0x4445505448ull); // "DEPTH"
        for (const shotcam::LayerKey &k : layer.keys)
            fp << bits(k.depth);
    }

    // --- Flattened-THUMBNAIL cache (performance pass 3b) --------------------
    // The hot consumers of the flatten (timeline clip thumbs, panel-strip
    // thumbs) all want SMALL images, yet each call
    // paid a full-resolution composite: 16 ms per panel at 3840x2160, per
    // clip, per timeline repaint. This caches one ~512 px long-edge mip per
    // panel (~0.6 MB at 4K) and VALIDATES it on every read instead of
    // relying on invalidation calls: a fingerprint of everything that shapes
    // the flatten — layer order/count, each layer's QImage::cacheKey(), and
    // the visibility/opacity/type/group fields — is recomputed per read
    // (measured 0.11 us/panel) and the mip is rebuilt only when it differs.
    // cacheKey() changes on every detach, and every mutation path in the app
    // (engine publish, undo/redo restore, clear, merge, transform commit,
    // import, load) either assigns a new QImage or paints through
    // QPainter/bits(), both of which detach — so NO call site is trusted to
    // remember to invalidate; the cache proves its own freshness. The only
    // way to go stale is mutating pixels behind a const_cast of constBits(),
    // which nothing does. Full-resolution consumers (save, export, payloads,
    // onion skin, light table, playback display) keep calling
    // flattenedPixmap(), which stays uncached: one 4K flatten is 33 MB, and
    // caching it per panel would cost gigabytes per scene.
    QVector<quint64> flattenFingerprint() const
    {
        QVector<quint64> fp;
        fp.reserve(layers.size() * 3);
        for (const Layer &layer : layers) {
            // A run (batch I-2): its first drawing's pixels are the flatten's, whichever the
            // layer shows. A layer without one: its own, as before.
            fp.append(quint64(layer.pixelsOf(0).contentKey()));
            quint64 opacityBits = 0;
            static_assert(sizeof(opacityBits) == sizeof(layer.opacity),
                          "opacity bits must fit the fingerprint word");
            memcpy(&opacityBits, &layer.opacity, sizeof(opacityBits));
            fp.append(opacityBits);
            fp.append(quint64(layer.visible)
                      | (quint64(isGroupLayer(layer)) << 1)
                      | (quint64(qHash(layer.groupId)) << 2));
            appendMotion(fp, layer); // batch I-1: a key moved is another picture
            // Round 3D: the picture a 3D layer is drawn from when its keys make it larger (nothing for
            // any layer without one, so theirs read as before).
            if (!layer.modelSharp.isNull())
                fp.append(quint64(layer.modelSharp.cacheKey()));
        }
        // The stage they are read at (batch 6c): a margin moves no pixel, and the
        // flatten is another picture.
        const QSize stageSize = canvasSize();
        fp.append((quint64(quint32(stageSize.width())) << 32) | quint32(stageSize.height()));
        fp.append((quint64(quint32(margin.left())) << 32) | quint32(margin.top()));
        return fp;
    }
    QPixmap flattenedThumb() const
    {
        constexpr int kThumbLongEdge = 512; // strip wells reach ~480 device px
        QVector<quint64> fp = flattenFingerprint();
        if (m_thumbCache.isNull() || fp != m_thumbKey) {
            const QPixmap full = flattenedPixmap();
            m_thumbCache = (full.width() > kThumbLongEdge
                            || full.height() > kThumbLongEdge)
                ? full.scaled(kThumbLongEdge, kThumbLongEdge,
                              Qt::KeepAspectRatio, Qt::SmoothTransformation)
                : full; // small canvases are already thumb-sized: never upscale
            m_thumbKey = fp;
        }
        return m_thumbCache;
    }
    // THE STRIP IN PARALLEL (2026-10-31): the open builds every stale strip
    // thumbnail on worker threads. flattenedThumbImage is flattenedThumb's
    // composite and scale in images (worker-safe), with the fingerprint it
    // was built from; adoptThumb (UI thread) puts it in the cache only if
    // the panel still matches that fingerprint.
    bool thumbFresh() const
    {
        return !m_thumbCache.isNull() && flattenFingerprint() == m_thumbKey;
    }
    QImage flattenedThumbImage(QVector<quint64> *fingerprint) const
    {
        constexpr int kThumbLongEdge = 512; // as flattenedThumb()
        *fingerprint = flattenFingerprint();
        const QImage full = flattenedImage();
        return (full.width() > kThumbLongEdge || full.height() > kThumbLongEdge)
            ? full.scaled(kThumbLongEdge, kThumbLongEdge, Qt::KeepAspectRatio,
                          Qt::SmoothTransformation)
            : full;
    }
    void adoptThumb(const QImage &thumb, const QVector<quint64> &fingerprint) const
    {
        if (thumb.isNull() || fingerprint != flattenFingerprint())
            return;
        m_thumbCache = QPixmap::fromImage(thumb);
        m_thumbKey = fingerprint;
    }
    // THE FRAME'S THUMBNAIL (Phase 2A, the stage margin): the SHOTS clip of
    // the base framing is the frame cut out of the flatten and reduced as
    // flattenedThumb() reduces a whole panel, so a margin project's clip is
    // the picture a frame-sized panel's is. Validated the same way, plus
    // the rectangle.
    QPixmap flattenedFrameThumb(const QRect &frame) const
    {
        constexpr int kThumbLongEdge = 512; // as flattenedThumb()
        QVector<quint64> fp = flattenFingerprint();
        if (m_frameThumbCache.isNull() || fp != m_frameThumbKey
            || frame != m_frameThumbRect) {
            const QPixmap full = flattenedPixmap().copy(frame);
            m_frameThumbCache = (full.width() > kThumbLongEdge
                                 || full.height() > kThumbLongEdge)
                ? full.scaled(kThumbLongEdge, kThumbLongEdge,
                              Qt::KeepAspectRatio, Qt::SmoothTransformation)
                : full;
            m_frameThumbKey = fp;
            m_frameThumbRect = frame;
        }
        return m_frameThumbCache;
    }

private:
    mutable QPixmap m_thumbCache;
    mutable QVector<quint64> m_thumbKey;
    mutable QPixmap m_frameThumbCache;
    mutable QVector<quint64> m_frameThumbKey;
    mutable QRect m_frameThumbRect;
};

// A scene carried over from the Script Editor, owning its panels.
struct Scene
{
    int number = 0;
    QString location;
    QString timeOfDay;
    QString action;
    QVector<Panel *> panels;
    // THE SHOT CAMERA (Phase 1A, 2026-10-25): one per scene, keys anchored
    // to panels (camera/ShotCamera.h evaluates it). Empty = the neutral
    // camera, the whole canvas: the shot every project had before.
    shotcam::SceneCamera camera;
    // THE SCENE LENGTH LOCK (batch F1, 2026-11-12; Figma F-1): its length - the sum
    // of its panels - holds. Inside it a new panel splits the one it follows, a
    // deleted panel's time goes to the one before, an edge rolls, a typed duration
    // takes from its neighbour, and its camera keys keep their film frames.
    // Locking is an undo step; saved as "lengthLocked" (file version 5).
    bool lengthLocked = false;
    // THE SCENE'S COLOUR (batch E, 2026-11-15; Figma E-1): "#RRGGBB" once chosen; empty is
    // Auto - the colour of the muted set at the scene's place (SceneColors.h). Shown on the
    // SCENES row, along its clips and on its card; never in the picture. Saved as "colorTag"
    // only when chosen.
    QString colorTag;

    ~Scene()
    {
        for (Panel *panel : panels)
            delete panel;
    }
};

// The locked white Background layer that sits beneath every drawing layer.
// Drawing layers stay transparent, so moving/selecting art never carries an
// opaque white fill — the paper comes from this layer instead. Marked type
// "background" (persisted) so migration is idempotent.
inline Layer makeBackgroundLayer(const QSize &size)
{
    Layer layer;
    layer.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    layer.name = QStringLiteral("Background");
    layer.type = QStringLiteral("background");
    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white);
    layer.image = img;
    layer.locked = true; // not drawn on during normal work
    return layer;
}

// True if the image looks like a LEGACY opaque white canvas (all four corners
// opaque and near-white) rather than a transparent art layer (transparent
// corners). Used to migrate old projects without touching real art layers.
inline bool looksLikeWhiteCanvas(const QImage &img)
{
    if (img.isNull() || img.width() < 2 || img.height() < 2)
        return false;
    const int w = img.width(), h = img.height();
    const QPoint corners[4] = {{0, 0}, {w - 1, 0}, {0, h - 1}, {w - 1, h - 1}};
    for (const QPoint &p : corners) {
        const QColor c = img.pixelColor(p);
        if (c.alpha() < 250 || c.red() < 240 || c.green() < 240 || c.blue() < 240)
            return false;
    }
    return true;
}

// Migrate a legacy white-canvas raster layer to a transparent art layer:
// fully-opaque near-white pixels become transparent (the paper moves to the
// Background layer), while black/grey art and anti-aliased edges are kept.
inline void keyWhiteToTransparent(QImage &img)
{
    img = img.convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < img.height(); ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const QRgb c = line[x];
            if (qAlpha(c) == 255 && qRed(c) >= 250 && qGreen(c) >= 250 && qBlue(c) >= 250)
                line[x] = qRgba(0, 0, 0, 0);
        }
    }
    img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

// Ensure a panel has a locked white Background layer at the bottom and that
// drawing layers are transparent. Safe & idempotent:
//  - a panel that already has a Background layer is left untouched;
//  - legacy opaque-white RASTER canvases are keyed to transparency (image
//    layers are never keyed);
//  - the Background is inserted beneath everything and activeLayerIndex is
//    shifted so it keeps pointing at the same drawing layer.
inline void migratePanelToBackground(Panel *panel)
{
    if (!panel || panel->layers.isEmpty())
        return;
    if (panel->layers.first().type == QLatin1String("background"))
        return; // already migrated

    for (Layer &layer : panel->layers) {
        if (layer.type == QLatin1String("raster") && looksLikeWhiteCanvas(layer.image))
            keyWhiteToTransparent(layer.image);
    }

    // The inserted paper matches the panel's OWN pixels (pixels are the
    // authority) — never a fixed size into a stack of another size.
    const QSize size = panel->canvasSize();
    if (!size.isValid())
        return; // no image layers: nothing to put paper behind
    panel->layers.prepend(makeBackgroundLayer(size));
    panel->activeLayerIndex += 1; // everything shifted up by one
    if (panel->activeLayerIndex <= 0 && panel->layers.size() > 1)
        panel->activeLayerIndex = 1; // never leave the Background active
}

// The user-facing text shown when a project's manifest disagrees with its
// artwork's real pixel size (written by the stored-not-applied era). ONE
// place, so the load path and the verification seam assert the same string.
// Policy: pixels win, artwork is never rescaled/cropped, the manifest is
// corrected on the next save — and the user is always told.
inline QString canvasMismatchDialogText(const QSize &manifest,
                                        const QSize &pixels)
{
    return QStringLiteral(
               "This project's file says %1 \xC3\x97 %2, but its artwork is "
               "%3 \xC3\x97 %4.\n\nOpening at %3 \xC3\x97 %4. Your artwork "
               "is not modified; the file will be corrected on the next "
               "save.")
        .arg(manifest.width())
        .arg(manifest.height())
        .arg(pixels.width())
        .arg(pixels.height());
}

// Would pasting `clipboard` into a project of `projectSize` leave that
// project holding panels of two different sizes? THE decision behind the
// paste refusal, kept here — free of any widget — so the gate can assert
// the real function on real panels instead of a restatement of it.
// False for a null clipboard and for anything whose size cannot be read:
// a refusal must be certain, never a guess.
inline bool pasteWouldMixSizes(const Panel *clipboard, const QSize &projectSize)
{
    if (!clipboard)
        return false;
    // A panel's own margin (batch 6c) is no other size: the frame is what must agree.
    const QSize source = clipboard->cameraCanvas();
    return source.isValid() && projectSize.isValid() && source != projectSize;
}

// A fresh panel: a locked white Background plus one transparent drawing layer
// ("Layer 1"), which is the active layer.
inline Panel *makeBlankPanel(const QSize &size)
{
    Panel *panel = new Panel;
    panel->layers.append(makeBackgroundLayer(size));                  // index 0 (locked white)
    panel->layers.append(
        makeRasterLayer(QStringLiteral("Layer 1"), size));            // index 1 (transparent)
    panel->activeLayerIndex = 1;                                      // draw on the transparent layer
    return panel;
}

// A character or location reference, used by the Consistency Board to keep
// designs consistent across shots.
struct ConsistencyEntry
{
    QString id;          // UUID, generated on creation
    QString name;        // e.g. "Elena", "Warehouse Interior"
    QString type;        // "Character" or "Location"
    QString description; // costume, hair, distinguishing features
    QPixmap thumbnail;   // reference image, stored 320x180 (null = placeholder)
    QStringList tags;    // e.g. ["protagonist", "scene 1", "blue coat"]
};

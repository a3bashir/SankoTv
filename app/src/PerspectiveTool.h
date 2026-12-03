#pragma once

#include <QColor>
#include <QLineF>
#include <QPointF>
#include <QRectF>
#include <QVector>

class QJsonObject;
class QPainter;
class QTransform;

// Tap-created 1/2/3-point perspective guides with optional stroke snapping
// ("Support Drawing").
//
// Pure model + geometry: DrawingCanvas owns one instance, renders the guides
// as a DISPLAY-ONLY overlay in canvas space (never into any layer, never in
// flattenedPixmap or exports), routes taps/drags to it while the Perspective
// tool is active, and asks it to constrain stroke points while Support
// Drawing is on. The Perspective Modifier toolbar (StoryboardPage) and
// project save/load (MainWindow) talk to the same instance.
//
// Workflow: the first tap creates VP1 and the horizon line (#311DE2 by
// default) — anywhere in the workspace, inside or outside the canvas; a
// second tap creates VP2; with two VPs a tap clearly off the
// horizon creates VP3. Each VP moves independently — the horizon is DERIVED,
// always passing through VP1 (and VP2 when it exists), so it tilts when the
// VPs sit at different heights. Every VP carries its own guide color and
// opacity; density and thickness are shared.
//
// Geometry lives in CANVAS coordinates; vanishing points may sit far outside
// the canvas bounds. Snapping receives canvas-space points (already through
// the inverse view transform), so it is correct at any zoom/rotation/flip.
class PerspectiveTool
{
public:
    struct VanishingPoint {
        QPointF pos;
        QColor color;
        qreal opacity = 0.45;
    };

    void reset(); // removes every VP; keeps density/thickness/snap defaults

    // --- A ROOM'S GUIDES (round PG, 2026-12-02; Figma PG-1 798:757 with the user's nine answers) ----------
    // A 3D layer with its Guides switch on gives its panel's guides: its horizon and vanishing points,
    // worked out from its view (DrawingCanvas::roomGuides), not placed by hand. While a room is set (`on`)
    // its guides are what is SHOWN - drawn, snapped to, their handles drawn and hit, and the bar's colour
    // edits the selected one of them. The project's own vanishing points, placed by hand and saved at the
    // file's root, stay untouched underneath and come back on a panel without a room's guides (answer 7).
    // A room's vanishing points are never added, moved or removed by hand (answer 5: the canvas refuses,
    // with a note). Density, thickness, opacity, the horizon's colour, Show Guides and Support Drawing are
    // the tool's own, one set for both (answer 8: the Perspective tool's colours, as today); each of the
    // room's three vanishing points keeps its own colour (roomColor), saved with the tool.
    struct Room {
        bool on = false;
        QString name;                 // the 3D layer's, for the notes
        QVector<QPointF> floor;       // VP1, VP2: on the horizon, left then right (none to two)
        bool hasUpright = false;      // VP3: where the uprights meet
        QPointF upright;
        QLineF horizon;               // null: none (the room seen straight from above or below)
        QPointF uprightDir{0.0, 1.0}; // the uprights' way down the paper when they do not meet (a roll leans them)
        QPointF middle;               // the placed picture's centre, and how far from it a vanishing point
        qreal reach = 0.0;            // still counts (DrawingCanvas::kGuidesFarthest frame widths)
    };
    void setRoom(const Room &room);
    const Room &room() const { return m_room; }
    // The colour the room's VP1, VP2 or VP3 (slot 0, 1, 2) is drawn in.
    QColor roomColor(int slot) const
    {
        return slot >= 0 && slot < 3 && m_roomColors[slot].isValid() ? m_roomColors[slot] : m_defaultColor;
    }
    bool linked() const { return m_room.on; }
    // What is SHOWN, the room's or the hand-placed: how many vanishing points, where each is, and whether
    // it is the uprights' (VP3: drawn without the fade, with the single density).
    int shownCount() const;
    QPointF shownPoint(int index) const;
    bool shownUpright(int index) const;
    QLineF shownHorizon() const; // the room's, or horizonLine(); null when there is none
    // A FAR VANISHING POINT'S LINES (round PG; the user's answer 4): how many lines at least cross the
    // paper from a vanishing point off it, spread evenly over the angle the paper takes up from it.
    int spreadLeast() const { return qMax(2, qRound(m_density * 0.4)); }
    // The angles (radians) of the lines through `vp` paintGuides draws: the fan of `rays` lines from
    // `baseAngle` over half a turn, as it always was - unless fewer than `least` of them would cross
    // `paper`, when `least` lines are spread evenly over the angle the paper takes up from the point.
    static QVector<qreal> guideAngles(const QPointF &vp, const QRectF &paper, qreal baseAngle, int rays,
                                      int least);

    // --- Support Drawing (stroke snapping) ------------------------------------
    bool snapEnabled() const { return m_snap; }
    void setSnapEnabled(bool on) { m_snap = on; }

    // --- shared guide settings -------------------------------------------------
    int density() const { return m_density; }
    void setDensity(int lines) { m_density = qBound(2, lines, 72); }
    qreal thickness() const { return m_thickness; }
    void setThickness(qreal px) { m_thickness = qBound(0.5, px, 8.0); }

    // --- vanishing points --------------------------------------------------------
    int count() const { return m_vps.size(); }
    QPointF vanishingPoint(int index) const;
    // Creates a VP at the tap position and returns its index; returns -1 when
    // three already exist, or when two exist and the tap is too close to the
    // horizon to define a third point cleanly.
    int addVanishingPoint(const QPointF &canvasPos);
    void removeVanishingPoint(int index);
    void moveVanishingPoint(int index, const QPointF &canvasPos);
    // Canvas resize: geometry lives in CANVAS coordinates, so a centre-
    // anchored resize moves every VP by exactly the same known offset. They
    // are translated rather than cleared — the offset is exact and a VP is
    // user work; VPs legitimately sit outside the canvas, so no clamping.
    void translateAll(const QPointF &delta)
    {
        for (VanishingPoint &vp : m_vps)
            vp.pos += delta;
    }

    // Selected VP: the one the Opacity and Hue Colors sliders edit.
    QColor vpColor(int index) const;
    qreal vpOpacity(int index) const;

    // While a room's guides are shown these are of the shown vanishing points (round PG): the bar's colour
    // edits the selected one of the room's.
    int selected() const { return m_room.on ? m_roomSelected : m_selected; }
    void setSelected(int index);
    QColor selectedColor() const;    // falls back to the new-VP default
    void setSelectedColor(const QColor &color);
    qreal selectedOpacity() const;
    void setSelectedOpacity(qreal opacity);
    // The Modifier-bar Opacity slider: shared across ALL VPs (like density
    // and thickness); guide COLOUR stays independent per VP.
    void setOpacityAll(qreal opacity);

    // Show/Hide Guides (the Modifier-bar toggle); guides render only while
    // this is on AND at least one VP exists.
    bool guidesVisible() const { return m_guidesVisible; }
    void setGuidesVisible(bool on) { m_guidesVisible = on; }
    bool isVisible() const { return m_guidesVisible && shownCount() > 0; }
    // The derived horizon: horizontal through VP1 alone, through VP1 and VP2
    // when both exist (so it tilts with them). Null when no VPs exist.
    QLineF horizonLine() const;
    QColor horizonColor() const { return m_horizonColor; }
    void setHorizonColor(const QColor &color) { m_horizonColor = color; }

    // --- rendering (painter already in CANVAS space) --------------------------
    void paintGuides(QPainter &p, const QRectF &canvasRect) const;
    // Off-canvas beacon for ONE vp: a triangle anchored to the VP plus two
    // FIXED canvas anchors chosen ADAPTIVELY from the VP's position — the
    // top/bottom corners of the nearest side when it escapes left/right, the
    // left/right corners of the nearest horizontal edge when it escapes
    // above/below — so the triangle never breaks wherever the VP goes. Filled
    // with the VP's guide colour at 40%. DrawingCanvas draws one for EVERY
    // off-canvas VP whenever guides are visible, clipped strictly OUTSIDE the
    // canvas so the artwork is never covered.
    void paintEdgeIndicator(QPainter &p, const QRectF &canvasRect, int index) const;
    // Editing handles, WIDGET space (constant screen size; may be off-canvas).
    // The hovered handle draws slightly larger for feedback.
    void paintHandles(QPainter &p, const QTransform &canvasToWidget,
                      int hoveredIndex = -1) const;

    // --- interaction -----------------------------------------------------------
    // VP handle under the cursor, or -1.
    int hitTest(const QPointF &widgetPos, const QTransform &canvasToWidget) const;

    // --- snapping ---------------------------------------------------------------
    // Stroke assist: beginStroke() anchors at the stroke start and clears the
    // ray lock; snapPoint() locks onto the best guide direction once the
    // stroke has direction — the rays to every VP plus PURE VERTICAL, so
    // upright lines stay drawable — and projects every later point onto it.
    // Returns the input unchanged while Support Drawing is off or no VPs exist.
    void beginStroke(const QPointF &anchorCanvas);
    QPointF snapPoint(const QPointF &canvasPos);
    // Stateless variant for two-point tools (shape Line): projects onto the
    // best guide direction through the given anchor.
    QPointF snapToRay(const QPointF &anchorCanvas, const QPointF &canvasPos) const;

    // --- persistence -------------------------------------------------------------
    QJsonObject toJson() const;
    // Accepts the legacy fixed-mode schema. canvasSize sizes the legacy
    // branch's DEFAULT guide positions as fractions of the document
    // (0.4h horizon, 0.15w/0.85w VPs, 0.5w/1.6h zenith — the exact
    // 216/144/816/480/864 of every 960x540-era file); an invalid size
    // keeps those historical absolutes. NOTE: proportional placement on
    // unusual aspect ratios has not been visually validated — the tool's
    // behaviour for non-16:9 canvases is untuned, deliberately unchanged
    // in the resolution pass (see HANDOFF.md).
    void fromJson(const QJsonObject &object,
                  const QSize &canvasSize = QSize());

private:
    // One vanishing point as shown: the hand-placed one, or the room's.
    struct Shown {
        QPointF pos;
        QColor color;
        qreal opacity = 0.45;
        bool upright = false; // VP3
        int slot = 0;         // the room's: 0 VP1, 1 VP2, 2 VP3 (its colour's place in m_roomColors)
    };
    QVector<Shown> shown() const;
    // Best guide direction through `anchor` for a stroke heading toward
    // `pos`; false when none applies (no VPs / anchor on a VP with no
    // alternative).
    bool bestDirection(const QPointF &anchor, const QPointF &pos, QPointF *dir) const;
    static QPointF projectOntoDir(const QPointF &a, const QPointF &dir,
                                  const QPointF &p);

    QVector<VanishingPoint> m_vps; // 0..3, in creation order
    int m_selected = -1;
    bool m_snap = false;
    bool m_guidesVisible = true;
    int m_density = 40;
    qreal m_thickness = 1.0;
    QColor m_horizonColor{0x31, 0x1d, 0xe2}; // #311DE2 by default
    QColor m_defaultColor{0x4d, 0x9f, 0xff}; // colour given to new VPs
    qreal m_defaultOpacity = 0.45;

    // A room's guides (round PG): set by the canvas from the panel, never saved; their colours (invalid:
    // the default colour) are saved with the tool, and which of them is selected is not.
    Room m_room;
    QColor m_roomColors[3];
    int m_roomSelected = -1;

    // Stroke-assist state.
    QPointF m_strokeAnchor;
    bool m_dirLocked = false;
    QPointF m_lockedDir;
};

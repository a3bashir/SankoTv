#include "SankoTheme.h"
#include "SankoSettings.h"
#include "SankoKeyColors.h" // the keys' colours, Preferences > Keyframes (batch I-1b round 2)
#include "SankoOnionSkin.h" // the onion skin's counts, colours and opacities (batch I-2)
#include "SankoLightTable.h" // the Light Table's colours and opacities (OS-1)
#include "DrawingCanvas.h"

#include "StageMarginDialog.h" // stagemargin::kMaxSide
#include "Layer3D.h" // the 3D view's angles, wrapped and stepped (round 3C; its header-only part)
#include "scene3d/View3D.h" // where a room's lines meet (round PG; header-only: sanko3d::vanishingOf)
#include "StoryboardModel.h"
#include "camera/ShotCamera.h"
#include "camera/Camera3D.h" // the 3D camera's drags and readouts (Camera Phase 4, round 4B)

#include <QDir>
#include <QHelpEvent>
#include <QToolTip>
#include <QActionGroup>
#include <QApplication>
#include <QContextMenuEvent>
#include <QCryptographicHash>
#include <QCoreApplication>
#include <QDateTime>
#include <QRandomGenerator>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMenu>
#include <QEventLoop>
#include <QFileInfo>
#include <QFocusEvent>
#include <QFutureWatcher>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineF>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPolygonF>
#include <QPainter>
#include <QSvgRenderer> // the rotation indicator's arcs (batch C)
#include <QFontMetricsF> // ...its number's line, laid out as Figma lays it (Tile 3)
#include <QRawFont>      // ...with the font's own line gap, from its hhea table
#include <QtEndian>
#include <QFile>        // the eyedropper's drawing, read to make its white outline (D-3)
#include <QPaintEvent>
#include <QPointingDevice> // whose pointer an event is (batch G: the gate hears its own)
#include <QWindow>         // ...and the window's own pointer, which the pen leaves alone (batch G)
#include <QPushButton>
#include <QRegion>
#include <QResizeEvent>
#include <QSettings>
#include <QSlider>
#include <QHash>
#include <QStack>
#include <QTabletEvent>
#include <QTimer>
#include <QThreadPool>
#include <QThread>
#include <QToolButton>
#include <QUrl>
#include <QWheelEvent>
#include <Qt>
#include <QUndoCommand>
#include <QUndoStack>
#include <QtMath>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <utility>

namespace {

// (buildGhost, the onion skin's ghost of the previous panel, went with OS-1, 2026-11-27: the
// panels are the Light Table's.)

// Light-table ghost: the panel's dark art becomes `tint` (alpha by darkness), white paper
// becomes transparent.
QPixmap buildTintedGhost(const QPixmap &flattened, const QColor &tint)
{
    if (flattened.isNull())
        return QPixmap();
    QImage img = flattened.toImage().convertToFormat(QImage::Format_ARGB32);
    const int w = img.width();
    const int h = img.height();
    const int tr = tint.red(), tg = tint.green(), tb = tint.blue();
    for (int y = 0; y < h; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const int alpha = 255 - qGray(line[x]); // dark art opaque, white clear
            line[x] = qRgba(tr, tg, tb, alpha);
        }
    }
    return QPixmap::fromImage(img);
}

bool isImagePath(const QString &path)
{
    const QString lower = path.toLower();
    return lower.endsWith(QLatin1String(".png")) || lower.endsWith(QLatin1String(".jpg"))
        || lower.endsWith(QLatin1String(".jpeg")) || lower.endsWith(QLatin1String(".webp"));
}

bool firstImageUrl(const QMimeData *mime, QString *outPath)
{
    if (!mime || !mime->hasUrls())
        return false;
    const QList<QUrl> urls = mime->urls();
    if (urls.isEmpty() || !urls.first().isLocalFile())
        return false;
    const QString path = urls.first().toLocalFile();
    if (!isImagePath(path))
        return false;
    if (outPath)
        *outPath = path;
    return true;
}

// A CLICK THAT CLOSES A MENU NEVER REACHES THE CANVAS (the user's rule,
// 2026-10-26, after the second 1B hand test: a pen tap that closed the
// canvas's context menu was replayed to the canvas and became a camera
// drag). Qt replays a press that closes a popup to the widget under it
// unless the popup carries Qt::WA_NoMouseReplay - and Qt 6.11 CLEARS that
// attribute on the popup just before each press is delivered to it
// (QApplication::notify), so it cannot be set in advance. This filter,
// on the application, sees the press after that clear and before the
// popup handles it: a press outside a popup, over this canvas (or the
// preview laid on it), marks the popup "no replay". Every tool, every
// popup (menus, dropdowns). Since 2026-10-27 the same for a press over a
// floating bar (any window marked "sankoNoClickThrough" - every
// FloatingToolWindow: the Camera, Selection, Move and Perspective bars and
// the toolbars): the third 1B hand test pressed Next Key with the click
// that closed a menu. Presses anywhere else replay as before.
// A KEY THAT CLOSES A POPUP NEVER LEAVES A PRESS BEHIND (the user's word of 2026-12-20, round 4E2: "the one app-wide
// guard so a menu closed by a key never leaves a press behind"). Closed by a key - Esc, or Enter picking an entry - with
// the last press outside it (the button that opened it), a popup without Qt::WA_NoMouseReplay has Qt keep its "replay"
// flag set, and the NEXT click that closes a menu over the canvas is then handed to the canvas (a stroke, or a camera
// drag). Found in round 4E1b on the Depth, Quick Move and Shapes popovers and the dialogs' dropdown list (each mended in
// its own class) and on every plain menu (a probe). So every key pressed while a popup is up marks each popup that is
// showing "no replay": the key may close it, or a pick may close the whole chain of menus. Qt clears the mark before the
// next press it delivers to a popup, so a popup closed by a click is judged by that click, as before.
class PopupClickGuard : public QObject
{
public:
    explicit PopupClickGuard(QWidget *canvas) : QObject(canvas), m_canvas(canvas) {}

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() == QEvent::KeyPress) {
            if (QApplication::activePopupWidget()) {
                const QWidgetList tops = QApplication::topLevelWidgets();
                for (QWidget *top : tops)
                    if (top->isVisible() && top->windowType() == Qt::Popup)
                        top->setAttribute(Qt::WA_NoMouseReplay, true);
            }
            return false;
        }
        if (event->type() != QEvent::MouseButtonPress
            && event->type() != QEvent::MouseButtonDblClick)
            return false;
        auto *popup = qobject_cast<QWidget *>(object);
        if (!popup || !popup->isWindow() || popup->windowType() != Qt::Popup)
            return false;
        auto *press = static_cast<QMouseEvent *>(event);
        if (popup->rect().contains(press->position().toPoint()))
            return false; // inside the popup: its own click
        QWidget *under = QApplication::widgetAt(press->globalPosition().toPoint());
        if (under && (under == m_canvas || m_canvas->isAncestorOf(under)
                      || under->window()->property("sankoNoClickThrough").toBool()))
            popup->setAttribute(Qt::WA_NoMouseReplay, true);
        return false;
    }

private:
    QWidget *m_canvas;
};

// THE BRUSH'S CIRCLE (batch G, Figma G-1): under 6 px across it would be lost, so today's
// crosshair shows instead; from 100 px a small cross marks its centre, where the pen is.
constexpr double kOutlineMinPx = 6.0;
constexpr double kOutlineCrossFromPx = 100.0;

// The circle, on a see-through widget of its own laid just above the canvas: the canvas's
// sibling, the canvas's size and place, taking no input. Drawn there and not in the canvas
// so that the canvas's own picture - grab(), what every pixel check reads - is never touched
// by where the pointer happens to be. Only the band round the circle is repainted as it
// moves (a ring, not its box: a 2,000 px brush must not redraw the whole view per move).
class PointerOutline : public QWidget
{
public:
    explicit PointerOutline(QWidget *parent) : QWidget(parent)
    {
        setObjectName(QStringLiteral("pointerOutline"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
    }

    void setOutline(bool shown, const QPointF &centre, double diameter)
    {
        if (shown == m_shown && (!shown || (centre == m_centre && diameter == m_diameter)))
            return;
        if (m_shown)
            update(band(m_centre, m_diameter));
        if (m_shown && m_mirrorShown) // the mirror's circle is this one's size, and goes with it
            update(band(m_mirrorCentre, m_diameter));
        m_shown = shown;
        m_centre = centre;
        m_diameter = diameter;
        if (m_shown)
            update(band(m_centre, m_diameter));
        if (m_shown && m_mirrorShown)
            update(band(m_mirrorCentre, m_diameter));
    }
    bool outlineShown() const { return m_shown; }
    QPointF centre() const { return m_centre; }
    double diameter() const { return m_diameter; }

    // SYMMETRY (batch H; H-1, the user's answer 3): a second, lighter circle of the same
    // size where the mirrored stroke will land. Only beside the circle itself.
    void setMirror(bool shown, const QPointF &centre)
    {
        if (shown == m_mirrorShown && (!shown || centre == m_mirrorCentre))
            return;
        if (m_mirrorShown)
            update(band(m_mirrorCentre, m_diameter));
        m_mirrorShown = shown;
        m_mirrorCentre = centre;
        if (m_mirrorShown)
            update(band(m_mirrorCentre, m_diameter));
    }
    bool mirrorShown() const { return m_shown && m_mirrorShown; }
    QPointF mirrorCentre() const { return m_mirrorCentre; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (!m_shown)
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setBrush(Qt::NoBrush);
        // 1 px black inside 1 px white: one of the two always shows - on white paper, on
        // black ink, on the dark gutter, on grey (G-1, section 2).
        const double r = m_diameter / 2.0;
        if (m_mirrorShown) {
            // The mirror's circle first, the same two lines at 45 %: lighter, and under the
            // pointer's own where the two meet at the axis.
            p.setPen(QPen(QColor(255, 255, 255, 115), 1.0));
            p.drawEllipse(m_mirrorCentre, r + 0.5, r + 0.5);
            p.setPen(QPen(QColor(0, 0, 0, 115), 1.0));
            p.drawEllipse(m_mirrorCentre, r - 0.5, r - 0.5);
        }
        p.setPen(QPen(QColor(255, 255, 255), 1.0));
        p.drawEllipse(m_centre, r + 0.5, r + 0.5);
        p.setPen(QPen(QColor(0, 0, 0), 1.0));
        p.drawEllipse(m_centre, r - 0.5, r - 0.5);
        if (m_diameter >= kOutlineCrossFromPx) {
            // The centre: a 7 px cross, black on a white edge, on whole pixels.
            p.setRenderHint(QPainter::Antialiasing, false);
            const QPoint c(qFloor(m_centre.x()), qFloor(m_centre.y()));
            p.fillRect(QRect(c.x() - 4, c.y() - 1, 9, 3), QColor(255, 255, 255));
            p.fillRect(QRect(c.x() - 1, c.y() - 4, 3, 9), QColor(255, 255, 255));
            p.fillRect(QRect(c.x() - 3, c.y(), 7, 1), QColor(0, 0, 0));
            p.fillRect(QRect(c.x(), c.y() - 3, 1, 7), QColor(0, 0, 0));
        }
    }

private:
    // What a circle of this size covers on screen: its band (3 px each side of the line),
    // and the centre cross; a small one, its whole box.
    static QRegion band(const QPointF &c, double d)
    {
        const double r = d / 2.0;
        const QRect outer = QRectF(c.x() - r - 3.0, c.y() - r - 3.0, d + 6.0, d + 6.0).toAlignedRect();
        if (d < 48.0)
            return QRegion(outer);
        const QRect inner = QRectF(c.x() - r + 3.0, c.y() - r + 3.0, d - 6.0, d - 6.0).toRect();
        QRegion region = QRegion(outer, QRegion::Ellipse).subtracted(QRegion(inner, QRegion::Ellipse));
        if (d >= kOutlineCrossFromPx)
            region += QRect(qFloor(c.x()) - 6, qFloor(c.y()) - 6, 13, 13);
        return region;
    }

    bool m_shown = false;
    QPointF m_centre;
    double m_diameter = 0.0;
    bool m_mirrorShown = false;
    QPointF m_mirrorCentre;
};

// WHERE THE POINTER IS, FROM ITS OWN EVENTS (the page's way for Space, batch A). A real pen or
// mouse event goes first to the widget under the pointer, and passes this application filter
// on its way - even a mouse move the canvas does not track, which Qt would drop. The canvas or
// anything on it: over the canvas (the canvas itself, or a control on it); anything else, in
// any window: not. The canvas's Leave cannot be relied on for this: with the Brush or the
// Eraser the canvas keeps the pen's events, so Qt makes no mouse move of them. Only REAL
// events count (spontaneous: from the window system): an event a program sends a widget is
// nobody's pointer (SankoCanvasEdgeLock's strokes are sent so, and its corners are read
// from the screen).
class PointerWatch : public QObject
{
public:
    explicit PointerWatch(DrawingCanvas *canvas) : QObject(canvas), m_canvas(canvas) {}

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::MouseMove:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::TabletMove:
        case QEvent::TabletPress:
        case QEvent::TabletRelease:
            if (object->isWidgetType()) // which events count: pointerEventCounts, alone
                m_canvas->notePointerEvent(object, event);
            break;
        default:
            break;
        }
        return false;
    }

private:
    DrawingCanvas *m_canvas;
};

// FILL: the toolbar's own bucket (fill.svg), black with a white edge - made as the dropper is
// (outlinedDropper, D-3) - its drop's lowest point on the hot spot: it fills where the drop
// points. No drawing (the lock tests have no resources): the crosshair.
QCursor bucketCursor(qreal dpr)
{
    static QHash<int, QCursor> made;
    const int key = qRound(dpr * 100);
    if (made.contains(key))
        return made.value(key);
    QFile file(QStringLiteral(":/icons/fill.svg"));
    const QByteArray grey = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    if (grey.isEmpty())
        return QCursor(Qt::CrossCursor);
    QByteArray dark = grey;
    dark.replace("fill=\"#CCCCCC\"", "fill=\"black\"");
    QByteArray edge = grey;
    edge.replace("fill=\"#CCCCCC\"",
                 "fill=\"white\" stroke=\"white\" stroke-width=\"2\" stroke-linejoin=\"round\"");
    // fill.svg's box is 18.67 x 17.43; laid at (2, 2) in 23 x 22 with room for the edge.
    const QRectF at(2.0, 2.0, 18.6656, 17.4302);
    QPixmap pm(QSize(qCeil(23 * dpr), qCeil(22 * dpr)));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QSvgRenderer(edge).render(&p, at);
    QSvgRenderer(dark).render(&p, at);
    p.end();
    // The drop's lowest point: (1.46, 14.01) in fill.svg.
    const QCursor cursor(pm, 3, 16);
    made.insert(key, cursor);
    return cursor;
}

// THE SELECTION TOOLS: a crosshair - black, 1 px, on a white edge, arms of 9 px - with the
// mode's sign at its lower right: + for Add (the default), - for Remove.
QCursor selectionCursor(bool add, qreal dpr)
{
    static QHash<int, QCursor> made;
    const int key = qRound(dpr * 100) * 2 + (add ? 1 : 0);
    if (made.contains(key))
        return made.value(key);
    QPixmap pm(QSize(qCeil(26 * dpr), qCeil(26 * dpr)));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    const QColor white(255, 255, 255), black(0, 0, 0);
    p.fillRect(QRectF(0, 8, 19, 3), white);
    p.fillRect(QRectF(8, 0, 3, 19), white);
    p.fillRect(QRectF(0, 9, 19, 1), black);
    p.fillRect(QRectF(9, 0, 1, 19), black);
    p.fillRect(QRectF(16, 19, 9, 3), white); // the sign, centred on (20, 20)
    if (add)
        p.fillRect(QRectF(19, 16, 3, 9), white);
    p.fillRect(QRectF(17, 20, 7, 1), black);
    if (add)
        p.fillRect(QRectF(20, 17, 1, 7), black);
    p.end();
    const QCursor cursor(pm, 9, 9);
    made.insert(key, cursor);
    return cursor;
}

// THE CURVED TURNING ARROW for a box's turning zones: a curved DOUBLE-headed arrow in the same design language as the
// system resize cursors the other handles use - white body with a black outline, same weight. Drawn as one glyph twice:
// a fat black pass (the outline), then the white body inset inside it. As drawn it bends round an UP-LEFT corner (its
// ink lies towards 225 degrees on screen from its middle, the hot spot 13, 13); `turnDeg` turns it about that middle
// (clockwise on screen), so it can bend round a corner sitting any way (hand test UT2, 2026-12-04). All its ink lies
// within 12 px of the middle, so a turned glyph stays whole in its 26 px.
QPixmap turnGlyph(qreal turnDeg)
{
    QPixmap pm(26, 26);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    if (turnDeg != 0.0) {
        p.translate(13.0, 13.0);
        p.rotate(turnDeg);
        p.translate(-13.0, -13.0);
    }
    const QRectF arcR(6.5, 6.5, 13.0, 13.0); // arc centreline circle
    const QPointF c = arcR.center();
    const qreal R = arcR.width() / 2.0;
    // Arrowhead triangle at an arc endpoint, tangent-aligned. dir = +1
    // points clockwise on screen, -1 anticlockwise. Grown for the outline
    // pass by scaling about its own centroid.
    auto headPoly = [&](qreal angleDeg, int dir, qreal grow) {
        const qreal a = qDegreesToRadians(angleDeg);
        const QPointF tip0(c.x() + R * qCos(a), c.y() - R * qSin(a));
        const QPointF tangent(dir * qSin(a), dir * qCos(a)); // screen coords
        const QPointF normal(-tangent.y(), tangent.x());
        QPolygonF tri({tip0 + tangent * 6.0,
                       tip0 - normal * 3.2, tip0 + normal * 3.2});
        const QPointF g = (tri[0] + tri[1] + tri[2]) / 3.0;
        for (QPointF &v : tri)
            v = g + (v - g) * grow;
        return tri;
    };
    for (int pass = 0; pass < 2; ++pass) {
        const QColor col = pass ? Qt::white : QColor(0, 0, 0);
        QPen pen(col, pass ? 2.4 : 4.6);
        pen.setCapStyle(Qt::FlatCap);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawArc(arcR, 205 * 16, -140 * 16); // sweep from 205deg to 65deg
        p.setPen(Qt::NoPen);
        p.setBrush(col);
        p.drawPolygon(headPoly(205.0, -1, pass ? 1.0 : 1.45));
        p.drawPolygon(headPoly(65.0, 1, pass ? 1.0 : 1.45));
    }
    p.end();
    return pm;
}

} // namespace

DrawingCanvas::DrawingCanvas(QWidget *parent)
    : QWidget(parent)
{
    qApp->installEventFilter(new PopupClickGuard(this)); // see the class
    qApp->installEventFilter(new PointerWatch(this));    // where the pointer is (batch G)
    setMouseTracking(false);
    setTabletTracking(true); // deliver stylus events (with pressure) to tabletEvent
    setCursor(Qt::CrossCursor);
    setMinimumHeight(220);
    setAcceptDrops(true); // import images by dropping files onto the canvas
    setFocusPolicy(Qt::ClickFocus); // needed for the spacebar pan modifier

    // One serial QRhi worker owns the D3D11 device. CPU tile work uses Qt's
    // shared pool, so it cooperates with SankoTV instead of reserving sixteen
    // app-exclusive threads. Pipeline creation is paid during the first idle
    // turn rather than on the artist's first stroke.
    m_paintGpuPool = std::make_unique<QThreadPool>();
    m_paintGpuPool->setMaxThreadCount(1);
    m_paintGpuPool->setExpiryTimeout(-1);
    QTimer::singleShot(0, this, [this] {
        if (!m_paintGpuPool)
            return;
        m_paintGpuPool->start([] {
            SankoPaintHostAdapter::warmUpGpu();
        });
    });

    // The default eraser: hard-round (hardness 1.0 - the classic pen's
    // edge), erase composite on, the same pressure response as the default
    // brush (engine defaults). The dead per-tool eraser hardness that
    // persisted-but-never-applied is deliberately NOT read here: honouring
    // it now would soften the eraser based on a knob the user never saw
    // act. Size/opacity follow the Size CTL via setEraserSize/Opacity.
    m_eraserBrush.setEraseMode(true);
    m_eraserBrush.setHardness(1.0);
    m_eraserBrush.setSize(m_eraserSize);
    m_eraserBrush.setOpacity(m_eraserBaseOpacity * m_eraserOpacity);

    // Persisted safe-area guide opacities (Preferences > Camera).
    const QSettings settings = sankoSettings();
    // The 3D gizmo's size, as last left on this computer (round 3C, the user's answer 5).
    m_gizmoSize = qBound(kGizmoLeast, settings.value(QStringLiteral("canvas/gizmo3D/size"), kGizmoPlain).toInt(),
                         kGizmoMost);
    m_actionSafeMaskPct =
        qBound(0, settings.value(QStringLiteral("camera/actionSafeOpacity"), 50).toInt(), 100);
    m_titleSafeMaskPct =
        qBound(0, settings.value(QStringLiteral("camera/titleSafeOpacity"), 50).toInt(), 100);
    // ...and their lines' thickness (2026-11-27).
    m_actionSafeLinePx =
        qBound(1, settings.value(QStringLiteral("camera/actionSafeThickness"), 1).toInt(), kSafeLineMax);
    m_titleSafeLinePx =
        qBound(1, settings.value(QStringLiteral("camera/titleSafeThickness"), 1).toInt(), kSafeLineMax);

    // App-level stroke stabilization (Brush Settings studio > Smoothing).
    // 0 by default: the input path is byte-identical to the pre-studio app.
    m_strokeStabilization = qBound(
        0.0,
        settings.value(QStringLiteral("paint/v1/stabilization"), 0.0)
            .toDouble(),
        1.0);

    // Initial working brush: the exact state the old stroke-start rebuild
    // used to produce from the default slider values. With the working-brush
    // model this is assembled ONCE here; the sliders edit fields afterward.
    // (Guarded byte-for-byte by SankoCanvasBrushLock.)
    {
        ::Brush &b = m_paintEngine.brush();
        b.setColor(m_color);
        b.setSize(m_brushToolSize);
        b.setSpacing(0.05);
        b.setOpacity(m_brushBaseOpacity * m_brushToolOpacity);
        b.setHardness(m_brushHardness);
        b.sizePressureCurve().setControlPoints(
            m_pressureToSize ? QVector<QPointF>{{0.0, 0.0}, {1.0, 1.0}}
                             : QVector<QPointF>{{0.0, 1.0}, {1.0, 1.0}});
        b.opacityPressureCurve().setControlPoints(
            m_pressureToOpacity ? QVector<QPointF>{{0.0, 0.0}, {1.0, 1.0}}
                                : QVector<QPointF>{{0.0, 1.0}, {1.0, 1.0}});
        b.hardnessPressureCurve().setControlPoints({{0.0, 1.0}, {1.0, 1.0}});
    }

    // Workspace grid: persisted view furniture + its show/hide shortcut.
    // Ctrl+' (unused elsewhere; the Photoshop grid-toggle convention).
    // WindowShortcut so it works without canvas focus; the handler ignores
    // it while another page is frontmost.
    loadGridSettings();
    auto *gridToggleAct = new QAction(tr("Show Grid"), this);
    gridToggleAct->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Apostrophe));
    gridToggleAct->setShortcutContext(Qt::WindowShortcut);
    connect(gridToggleAct, &QAction::triggered, this, [this] {
        if (isVisible())
            setGridVisible(!m_gridVisible);
    });
    addAction(gridToggleAct);

    // (The Canvas View Controls toolbar is the custom-painted ZoomToolbar,
    // created and wired by StoryboardPage. This canvas exposes the view
    // transform engine — setViewZoom/Rotation, toggleFlipH, viewZoomChanged.)

    // Marching ants: advance the dash offset while a selection or floating
    // paste is on screen (updateAntsTimer() starts/stops it).
    m_antsTimer = new QTimer(this);
    m_perspective.reset();

    // --- QuickShape wiring ------------------------------------------------
    // overlayPathChanged drives the display-only vector overlay; on
    // recognition the rough freehand pixels are rolled back to the
    // beginLayerEdit() snapshot (nothing reaches the undo stack yet); a
    // commit replays the corrected path through the normal brush engine.
    // freehandStrokeFinished needs no handler: the ordinary endBrushStroke
    // release path already commits unrecognized strokes unchanged.
    m_qsPreviewTimer = new QTimer(this);
    m_qsPreviewTimer->setSingleShot(true);
    m_qsPreviewTimer->setInterval(16); // coalesce to ~one render per frame
    connect(m_qsPreviewTimer, &QTimer::timeout,
            this, &DrawingCanvas::renderQuickShapePreview);
    connect(&m_quickShape, &quickshape::QuickShapeSession::overlayPathChanged,
            this, [this](const QPainterPath &path) {
        m_quickShapeOverlay = path;
        scheduleQuickShapePreview();
        update();
    });
    connect(&m_quickShape, &quickshape::QuickShapeSession::shapeRecognized,
            this, [this](const quickshape::QuickShapeResult &) {
        discardRoughStroke();
    });
    connect(&m_quickShape, &quickshape::QuickShapeSession::commitRequested,
            this, [this](const quickshape::QuickShapeCommit &commit) {
        replayQuickShape(commit);
    });
    // Hold feedback (repair stage 9): the previously unconsumed
    // statusChanged signal now drives immediate repaints on state
    // transitions, and a light tick repaints the hold-progress ring while
    // the pen is down. Self-stopping: the tick dies with m_qsHeld.
    connect(&m_quickShape, &quickshape::QuickShapeSession::statusChanged,
            this, [this](const QString &, const QString &) { update(); });
    m_qsHoldTick = new QTimer(this);
    m_qsHoldTick->setInterval(33);
    connect(m_qsHoldTick, &QTimer::timeout, this, [this] {
        if (!m_qsHeld) {
            // FINAL frame before stopping: the tick used to stop silently
            // here, and nothing else invalidated the overlay region — the
            // session only emits statusChanged on the freehand branch — so
            // the last painted frame, hint included, survived on screen
            // after release (Dev Recorder session 20260816-210133). Paint
            // once with the flag down so the overlay's disappearance never
            // depends on the session choosing to emit anything.
            update();
            m_qsHoldTick->stop();
            return;
        }
        update();
    });
    connect(&m_quickShape, &quickshape::QuickShapeSession::activeShapeChanged,
            this, [this](bool available) {
        if (!available) {
            m_qsEditing = false;
            m_qsNode = -1;
            m_qsHover = -1;
            m_qsGeometry = {}; // canonical geometry dies with its shape
            m_qsPreview = QImage(); // never leave a stale preview behind
            clearPenUiLatch();      // the latched button may be going away
            ++m_qsPreviewGen; // in-flight renders land in the void
            m_qsPreviewShownGen = m_qsPreviewGen; // and can never resurrect
            m_qsPreviewDirty = false;
            if (m_qsPreviewTimer)
                m_qsPreviewTimer->stop();
        }
        updateQuickShapeUi();
        update();
    });

    // Edit Shape entry button + shape-type selector: canvas CHILDREN, so they
    // receive their own mouse events and interacting with them can never draw.
    // NoFocus keeps them from stealing canvas focus (focus loss bakes shapes).
    m_qsTabletClock.start();
    m_qsEditButton = new QPushButton(QStringLiteral("Edit Shape"), this);
    m_qsEditButton->setFocusPolicy(Qt::NoFocus);
    m_qsEditButton->setCursor(Qt::PointingHandCursor);
    m_qsEditButton->setStyleSheet(SankoTheme::themed("QPushButton { background:#212121; color:#cccccc; border:1px solid #2a2a2a;"
        " border-radius:6px; padding:6px 16px; font-size:12px; font-weight:600; }"
        "QPushButton:hover { color:#ffffff; border-color:%PURPLE%; }"));
    m_qsEditButton->hide();
    connect(m_qsEditButton, &QPushButton::clicked,
            this, [this] { enterQuickShapeEdit(); });

    m_qsDoneButton = new QPushButton(QStringLiteral("Done"), this);
    m_qsDoneButton->setFocusPolicy(Qt::NoFocus);
    m_qsDoneButton->setCursor(Qt::PointingHandCursor);
    m_qsDoneButton->setStyleSheet(SankoTheme::themed("QPushButton { background:%PURPLE%; color:#ffffff; border:none;"
        " border-radius:6px; padding:6px 16px; font-size:12px; font-weight:600; }"
        "QPushButton:hover { background:#8d80f8; }"
        "QPushButton:disabled { background:#3d3766; color:#8a86a8; }"));
    m_qsDoneButton->hide();
    connect(m_qsDoneButton, &QPushButton::clicked, this, [this] {
        // One press = exactly one commit; the guard blocks any duplicate
        // activation while the (synchronous) commit runs.
        if (m_qsCommitting || !m_quickShape.hasActiveShape())
            return;
        // Writability pre-flight (repair stage 8): requestCommit() clears
        // the session whether or not the bake can land, so the check must
        // run FIRST — the shape stays fully pending for a retry after the
        // user unlocks/shows the layer (or Esc discards it).
        if (!editableActiveLayer()) {
            QMessageBox::warning(this, QStringLiteral("QuickShape"),
                QStringLiteral("The target layer is locked or hidden, so the "
                               "shape cannot be baked yet.\n\nUnlock or show "
                               "the layer and press Done again — the shape is "
                               "still editable. Press Esc to discard it."));
            return;
        }
        m_qsCommitting = true;
        m_qsDoneButton->setEnabled(false);
        m_quickShape.requestCommit();
        m_qsDoneButton->setEnabled(true);
        m_qsCommitting = false;
    });

    m_qsTypeBar = new QWidget(this);
    m_qsTypeBar->setObjectName(QStringLiteral("qsTypeBar"));
    m_qsTypeBar->setAttribute(Qt::WA_StyledBackground, true);
    m_qsTypeBar->setStyleSheet(QStringLiteral(
        "#qsTypeBar { background:#212121; border:1px solid #2a2a2a;"
        " border-radius:6px; }"));
    auto *qsTypeLayout = new QHBoxLayout(m_qsTypeBar);
    qsTypeLayout->setContentsMargins(6, 4, 6, 4);
    qsTypeLayout->setSpacing(4);
    m_qsTypeBar->hide();

    m_antsTimer->setInterval(150);
    connect(m_antsTimer, &QTimer::timeout, this, [this] {
        m_antsPhase = (m_antsPhase + 1) % 8;
        update();
    });

    // The turning arrow in its four quarter turns, for the shot camera's frame (shotCameraUpdateCursor): it picks one
    // by the quarter of the screen its corner sits in. The Move tool's boxes turn the same glyph to where each corner
    // sits (turnCursorTowards, hand test UT2).
    {
        const QPixmap pm = turnGlyph(0.0);
        // One cursor per corner: the base glyph reads as the TOP-LEFT corner
        // arrow (it bends around an upper-left corner); the other corners get
        // the same glyph rotated to bend around THEIR corner.
        for (int corner = 0; corner < 4; ++corner) { // TL, TR, BR, BL
            QTransform rot;
            rot.rotate(90.0 * corner);
            m_rotateCursors[corner] =
                QCursor(pm.transformed(rot, Qt::SmoothTransformation), 13, 13);
        }
    }

}

DrawingCanvas::~DrawingCanvas()
{
    if (!m_paintGpuPool)
        return;
    m_paintGpuPool->clear();
    if (!m_paintGpuPool->waitForDone(1500)) {
        (void)m_paintGpuPool.release();
        return;
    }
    // Destroy D3D/QRhi objects on their owning worker before Qt and the
    // worker thread itself are torn down.
    m_paintGpuPool->start([] {
        SankoPaintHostAdapter::shutdownGpuForCurrentThread();
    });
    m_paintGpuPool->waitForDone();
}

namespace {

// One drawing edit in the app-wide chronological undo history: before/after
// pixels of just the affected region on one layer (memory-efficient — never
// two whole-layer copies). The first redo() is skipped because the edit has
// already been applied interactively by the time the command is pushed.
class DrawingCommand : public QUndoCommand
{
public:
    DrawingCommand(DrawingCanvas *canvas, Panel *panel, const QString &layerId,
                   const QRect &region, const QImage &before, const QImage &after,
                   const QString &text)
        : QUndoCommand(text), m_canvas(canvas), m_panel(panel),
          m_layerId(layerId), m_region(region), m_before(before), m_after(after),
          // The drawing of a run it was made on (batch I-2): the one the layer shows now.
          m_drawingId(canvas ? canvas->shownDrawingIdOf(panel, layerId) : QString())
    {
    }
    // KEPT ART (batch B1): the layer's tiles before and after as well - they hold
    // what the edit kept past the stage. Immutable and shared, so two pointers.
    void setTiles(const layertiles::TilesPtr &before, const layertiles::TilesPtr &after)
    {
        m_withTiles = true;
        m_tilesBefore = before;
        m_tilesAfter = after;
    }
    void undo() override
    {
        m_canvas->showDrawingForUndo(m_panel, m_layerId, m_drawingId);
        m_canvas->applyLayerRegionForUndo(m_panel, m_layerId, m_region, m_before,
                                          m_withTiles ? &m_tilesBefore : nullptr);
    }
    void redo() override
    {
        if (m_firstRedo) {
            m_firstRedo = false; // already applied interactively
            return;
        }
        m_canvas->showDrawingForUndo(m_panel, m_layerId, m_drawingId);
        m_canvas->applyLayerRegionForUndo(m_panel, m_layerId, m_region, m_after,
                                          m_withTiles ? &m_tilesAfter : nullptr);
    }

private:
    DrawingCanvas *m_canvas;
    Panel *m_panel;
    QString m_layerId;
    QString m_drawingId;
    QRect m_region;
    QImage m_before;
    QImage m_after;
    bool m_withTiles = false;
    layertiles::TilesPtr m_tilesBefore;
    layertiles::TilesPtr m_tilesAfter;
    bool m_firstRedo = true;
};

// Brush-only command on SankoTV's shared chronological stack.  Its retention
// policy may discard only its own after pixels; neighbouring panel/layer/
// transform commands are never removed or rebuilt.
class SankoPaintStrokeCommand final : public QUndoCommand
{
public:
    SankoPaintStrokeCommand(DrawingCanvas *canvas, Panel *panel,
                            const QString &layerId,
                            const SankoPaintHostAdapter::StrokeResult &result)
        : QUndoCommand(QStringLiteral("Brush Stroke")), m_canvas(canvas),
          m_panel(panel), m_layerId(layerId),
          // The drawing of a run the stroke was made on (batch I-2).
          m_drawingId(canvas ? canvas->shownDrawingIdOf(panel, layerId) : QString()),
          m_commit(result.commit), m_replay(result.replay)
    {
        for (const BrushTilePatch &patch : m_commit.tilePatches) {
            m_afterBytes += patch.after.sizeInBytes();
        }
        m_afterHashes = result.afterHashes;
    }

    void undo() override
    {
        if (!m_canvas)
            return;
        m_canvas->showDrawingForUndo(m_panel, m_layerId, m_drawingId);
        m_canvas->applyBrushCommitForUndo(m_panel, m_layerId, m_commit, false);
    }

    void redo() override
    {
        if (!m_canvas)
            return;
        if (m_firstRedo) {
            m_firstRedo = false;
            return; // pixels were published before QUndoStack::push()
        }
        m_canvas->showDrawingForUndo(m_panel, m_layerId, m_drawingId);
        if (m_hasAfterPixels) {
            m_canvas->applyBrushCommitForUndo(m_panel, m_layerId, m_commit, true);
            return;
        }
        // Old entries re-render from their immutable captured settings and
        // resolved samples. Publish only after every tile passes SHA-256.
        const auto regenerated = SankoPaintHostAdapter::render(m_replay);
        if (!regenerated.succeeded
            || regenerated.commit.tilePatches.size() != m_afterHashes.size())
            return;
        for (const BrushTilePatch &patch : regenerated.commit.tilePatches) {
            const QByteArray digest = QCryptographicHash::hash(
                QByteArrayView(reinterpret_cast<const char *>(patch.after.constBits()),
                               patch.after.sizeInBytes()),
                QCryptographicHash::Sha256);
            if (m_afterHashes.value(patch.coordinate) != digest)
                return;
        }
        m_canvas->applyBrushCommitForUndo(
            m_panel, m_layerId, regenerated.commit, true);
    }

    qsizetype afterBytes() const { return m_afterBytes; }
    bool hasAfterPixels() const { return m_hasAfterPixels; }
    void dropAfterPixels()
    {
        if (!m_hasAfterPixels)
            return;
        for (BrushTilePatch &patch : m_commit.tilePatches)
            patch.after = QImage();
        m_afterBytes = 0;
        m_hasAfterPixels = false;
    }

private:
    DrawingCanvas *m_canvas = nullptr;
    Panel *m_panel = nullptr;
    QString m_layerId;
    QString m_drawingId;
    BrushStrokeCommit m_commit;
    SankoPaintHostAdapter::StrokeWork m_replay;
    QHash<QPoint, QByteArray> m_afterHashes;
    qsizetype m_afterBytes = 0;
    bool m_hasAfterPixels = true;
    bool m_firstRedo = true;
};

// One selection-region change in the app-wide history (create/add/remove,
// select all, inverse, deselect, outline moves). Restores the previous
// vector path; never touches layer pixels.
class SelectionCommand : public QUndoCommand
{
public:
    SelectionCommand(DrawingCanvas *canvas, const QPainterPath &before,
                     const QPainterPath &after)
        : QUndoCommand(QStringLiteral("Selection")), m_canvas(canvas),
          m_before(before), m_after(after)
    {
    }
    // Changing what is SELECTED does not change the document. The window's
    // unsaved-changes flag watches the undo stack so that every undoable
    // change marks the project dirty by construction — including command
    // types added later — and this id is how that watcher tells the one
    // command apart that must NOT. Without it, dragging a marquee would
    // claim there is work to save and prompt on close for nothing, which is
    // how people learn to dismiss save prompts.
    static constexpr int kNotADocumentChange = 0x5E1EC7;
    int id() const override { return kNotADocumentChange; }

    void undo() override { m_canvas->applySelectionPathForUndo(m_before); }
    void redo() override
    {
        if (m_firstRedo) {
            m_firstRedo = false;
            return;
        }
        m_canvas->applySelectionPathForUndo(m_after);
    }

private:
    DrawingCanvas *m_canvas;
    QPainterPath m_before;
    QPainterPath m_after;
    bool m_firstRedo = true;
};

// Perspective model change (VP create/move/delete, guide-settings edit) as
// ONE chronological entry in the shared app stack: full before/after JSON
// snapshots of the PerspectiveTool, applied via fromJson on undo/redo. The
// live edit already happened, so the first redo() is skipped.
class PerspectiveCommand : public QUndoCommand
{
public:
    PerspectiveCommand(DrawingCanvas *canvas, const QJsonObject &before,
                       const QJsonObject &after, const QString &text)
        : QUndoCommand(text), m_canvas(canvas), m_before(before), m_after(after)
    {
    }
    void undo() override { m_canvas->applyPerspectiveForUndo(m_before); }
    void redo() override
    {
        if (m_firstRedo) {
            m_firstRedo = false;
            return;
        }
        m_canvas->applyPerspectiveForUndo(m_after);
    }

private:
    DrawingCanvas *m_canvas;
    QJsonObject m_before;
    QJsonObject m_after;
    bool m_firstRedo = true;
};

// Single tuning point for the QuickShape hold behaviour. Values are
// SCREEN-space; applyQuickShapeTiming() converts them into document units at
// each stroke start so the feel is identical at every zoom level.
struct QuickShapeTuning
{
    // 900 ms, raised from 550 after measuring the Dev Recorder sessions:
    // natural mid-stroke pauses reach 170 ms with a pen (24 canvas strokes,
    // 20260802-144716) and 335 ms with a mouse, while the one deliberate
    // pre-snap hold in the data measured 1039 ms. 900 clears the worst
    // natural pause by 2.7x and still sits under the observed intentional
    // hold, so a thinking pause no longer snaps a stroke the user meant to
    // keep freehand.
    int holdDurationMs = 900;
    // The dwell runs SILENTLY until this fraction of it has elapsed; the
    // ring then appears and sweeps the remaining quarter. Both numbers
    // live here so the reveal point and the hold length are read and
    // tuned together — a reveal fraction means nothing without the
    // duration it is a fraction OF. At 900 ms x 0.75 the ring is hidden
    // for 675 ms and visible for the final 225 ms.
    qreal ringRevealFraction = 0.75;
    int morphDurationMs = 220;
    qreal dwellRadiusScreenPx = 8.0;
    qreal maxDwellVelocityScreenPxPerSec = 20.0;
};
constexpr QuickShapeTuning kQuickShapeTuning{};

// Whole-stroke dwell indicator geometry (screen px). The ring sits BELOW
// the slot where Edit Shape | Done appear after recognition (top-centre,
// y = kQsChromeY in updateQuickShapeUi), so the user is already looking
// there when the buttons arrive and the buttons never move into space the
// ring occupied. Ring and buttons also never coexist: the buttons need
// hasActiveShape && !m_qsHeld, the ring needs m_qsHeld && !hasActiveShape.
constexpr int kQsChromeY = 10;       // the buttons' y in updateQuickShapeUi
constexpr int kQsRingGap = 8;        // below the buttons' slot
constexpr qreal kQsRingR = 8.0;      // the progress arc's radius
constexpr qreal kQsRingBackR = 14.0; // the opaque backing disc's radius

// Closed-shape pressure seam policy — THE single home for every seam tuning
// constant (no magic values in replay code). A closed QuickShape replays the
// ORIGINAL stroke's pressures resampled onto the ideal path, so the
// touchdown and lift-off — the two lightest moments of a real pen stroke —
// both land on the SAME visible edge, and a hexagon can read as a broken
// pentagon (dev recording 20260802-144716). For CLOSED shapes only,
// quickShapePointStream() blends the pressures across the closing seam and
// applies a conservative local floor:
//   * blendFraction: the fraction of the path, on EACH side of the seam,
//     cross-faded (smoothstep) toward the join pressure — the average of
//     the pressures just outside the two blend windows;
//   * minSeamPressure: floor applied INSIDE the blend windows only, and
//     never above the stroke's median pressure — a deliberately light
//     stroke stays uniformly light instead of growing a heavy seam bump.
// Pressure variation outside the windows is untouched, and because the
// closing point repeats the (corrected) start pressure, the overlapping
// stamps at the join match their neighbours — no double-stamp bump. Open
// shapes (lines, arcs, polylines, open ellipses) are NEVER corrected: their
// start/end taper is the artist's.
struct QuickShapeSeamPolicy
{
    qreal blendFraction = 0.12;
    qreal minSeamPressure = 0.35;
};
constexpr QuickShapeSeamPolicy kQuickShapeSeamPolicy{};

// Circumcircle through three points; false when they are collinear.
bool circumcircle(const QPointF &a, const QPointF &b, const QPointF &p,
                  QPointF *center, qreal *radius)
{
    const qreal d = 2.0 * (a.x() * (b.y() - p.y()) + b.x() * (p.y() - a.y())
                           + p.x() * (a.y() - b.y()));
    if (qAbs(d) < 1e-6)
        return false;
    const qreal a2 = a.x() * a.x() + a.y() * a.y();
    const qreal b2 = b.x() * b.x() + b.y() * b.y();
    const qreal p2 = p.x() * p.x() + p.y() * p.y();
    center->setX((a2 * (b.y() - p.y()) + b2 * (p.y() - a.y())
                  + p2 * (a.y() - b.y())) / d);
    center->setY((a2 * (p.x() - b.x()) + b2 * (a.x() - p.x())
                  + p2 * (b.x() - a.x())) / d);
    *radius = QLineF(*center, a).length();
    return true;
}

// Tight bounding rect of the pixels that differ between two same-sized
// images (empty when identical).
QRect diffRegion(const QImage &a, const QImage &b)
{
    if (a.size() != b.size() || a.isNull())
        return b.rect(); // shape changed: treat everything as affected
    const int w = a.width(), hgt = a.height();
    int top = -1, bottom = -1;
    for (int y = 0; y < hgt; ++y) {
        if (memcmp(a.constScanLine(y), b.constScanLine(y), size_t(w) * 4) != 0) {
            if (top < 0)
                top = y;
            bottom = y;
        }
    }
    if (top < 0)
        return QRect();
    int left = w, right = -1;
    for (int y = top; y <= bottom; ++y) {
        const QRgb *ra = reinterpret_cast<const QRgb *>(a.constScanLine(y));
        const QRgb *rb = reinterpret_cast<const QRgb *>(b.constScanLine(y));
        for (int x = 0; x < left; ++x)
            if (ra[x] != rb[x]) {
                left = x;
                break;
            }
        for (int x = w - 1; x > right; --x)
            if (ra[x] != rb[x]) {
                right = x;
                break;
            }
    }
    return QRect(QPoint(left, top), QPoint(right, bottom));
}

} // namespace

// THE canvas-size authority guard — one shape, used at every document-space
// entry point that could otherwise run with no active panel. Reaching such
// a path panel-less is a CODING DEFECT (every UI route is gated), never a
// state the user can create. Debug builds stop at the fault. Release
// builds refuse the operation, log the site once, and leave the document
// untouched — the user keeps a correct canvas (the no-document workspace),
// never a silently wrong one. No computation ever proceeds on QSize(-1,-1)
// and no 960x540 stand-in exists anywhere.
#define SANKO_REQUIRE_PANEL(returnValue) \
    do { \
        if (Q_UNLIKELY(!m_panel)) { \
            Q_ASSERT_X(m_panel, __func__, \
                       "no active panel: canvas size unavailable"); \
            static bool sankoWarnedOnce = false; \
            if (!sankoWarnedOnce) { \
                sankoWarnedOnce = true; \
                qCritical("SankoTV: %s reached with no active panel; " \
                          "operation refused", __func__); \
            } \
            return returnValue; \
        } \
    } while (false)

QSize DrawingCanvas::canvasSize() const
{
    // Pixels are the truth: the active panel's layers carry the size the
    // project's manifest shaped at create/load. No panel -> INVALID size,
    // never a default.
    return m_panel ? m_panel->canvasSize() : QSize();
}

void DrawingCanvas::setActivePanel(Panel *panel)
{
    // A GPU brush commit captures the current Panel pointer.  Finish that
    // short publication before the host changes panel ownership so the
    // completion callback can never observe a detached/deleted panel.
    flushPaintCommit();
    m_poseDrag = PoseNone; // the Move box's drag on an animated layer ends (batch I-1)
    modelRelease(true);    // ...and a 3D layer's, put back where it began (round 3C)
    m_modelHover = ModelNone;
    releaseHeldNotes();    // ...and a stroke's hold on the notes (batch I-1b)
    queueNoteBarSync();    // the status bar's note follows the panel, painted or not

    // Leaving a panel (or re-clicking it) with live canvas-side state: bake
    // everything into the CURRENT panel's own layers FIRST. A floating paste
    // commits; a live transform session commits WITHOUT relifting — the
    // default relift used to hollow the layer again right before the switch,
    // stranding the artwork in m_transformBuf (the panel's data model went
    // empty and undo appeared to skip back past committed transforms).
    commitQuickShape(); // bake into the panel we are LEAVING
    commitFloating();
    if (m_xformActive)
        commitTransform(false);

    // THE PANEL ON THE CANVAS HAS FULL IMAGES (batch 6b-V): every tool works on
    // them as it always has. The host unfolds in parallel before this
    // (LayerFolder::open); then this is nothing.
    if (panel)
        panel->unfoldNow();

    // THE VIEW STAYS ON THE FRAME (batch 6c): panels with different stages line up
    // by the shot, so a switch keeps the frame where it was on screen, at the same
    // size. The same stage: nothing to do, as every panel always was.
    viewHoldBegin();
    // One canvas mode at a time: Stage mode is this panel's session.
    if (m_stageMode && panel != m_panel)
        emit stageModeAbandoned();

    // What is in hand in Top View is the panel's that goes (round 4D2): it goes back, nothing is written.
    if (panel != m_panel && setDragUnderWay())
        setDragOver();

    // DEFENCE IN DEPTH: nothing below may DEREFERENCE the panel we are
    // leaving. freeScenes() now detaches before it destroys, so this should
    // never see a dead panel — but this function used to invalidate the
    // caches through canvasSize(), which read the outgoing panel, and a
    // project load had already deleted it. Dropping the caches needs no
    // panel at all: clear the flags directly, and let the invalidated rect
    // describe the panel being switched TO, which is what the next repaint
    // covers anyway.
    m_compValid = false;
    m_compPanel = nullptr; // never compare against a pointer that may be dead
    m_panel = panel;
    viewHoldEnd();
    perspectiveFollowPanel();
    invalidateComposite();
    m_brushStroke = false;
    m_strokeMask = StrokeMaskNone;
    m_strokeBuf = QImage();
    m_editPanel = nullptr; // any in-flight edit snapshot dies with the switch
    cancelShape(); // preview state never carries across panels
    m_floatActive = false;
    m_floatDragging = false;
    m_moveActive = false;
    m_layerBackup = QImage();
    m_moveMask = QImage();
    m_floatImg = QImage();
    m_floatDelta = QPointF();
    clearSelection(); // the selection mask never carries across panels
    // The Move tool's transform box follows onto the newly-active panel.
    if (m_tool == Move && m_panel)
        liftDefaultTransformBox();
    update();
}

void DrawingCanvas::setOnionSkinEnabled(bool enabled)
{
    m_onionSkin = enabled;
    update();
}

// --- THE DRAWINGS BEFORE AND AFTER (batch I-2) -----------------------------------------------

void DrawingCanvas::setDrawingGhosts(const QVector<OnionGhost> &ghosts)
{
    if (ghosts.isEmpty() && m_drawingGhosts.isEmpty())
        return;
    m_drawingGhosts = ghosts;
    update();
}

// A drawing is its own pixels on nothing (no paper), so the ghost takes each pixel's alpha:
// the tint as opaque as the drawing is there, whatever colour it was drawn in.
QPixmap DrawingCanvas::drawingGhost(const QImage &pixels, const QColor &tint)
{
    if (pixels.isNull())
        return QPixmap();
    QImage img = pixels.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int w = img.width();
    const int h = img.height();
    const int tr = tint.red(), tg = tint.green(), tb = tint.blue();
    for (int y = 0; y < h; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            const int a = qAlpha(line[x]);
            if (a)
                line[x] = qPremultiply(qRgba(tr, tg, tb, a));
        }
    }
    return QPixmap::fromImage(img);
}

void DrawingCanvas::recolourGhost(QPixmap &ghost, const QColor &tint)
{
    if (ghost.isNull())
        return;
    QPainter p(&ghost);
    p.setCompositionMode(QPainter::CompositionMode_SourceIn); // the colour in, the alpha kept
    p.fillRect(ghost.rect(), QColor(tint.rgb()));
}

QString DrawingCanvas::shownDrawingIdOf(const Panel *panel, const QString &layerId) const
{
    if (panel)
        for (const Layer &layer : panel->layers)
            if (layer.id == layerId)
                return layer.shownId();
    return QString();
}

// A PIXEL STEP LANDS ON THE DRAWING IT WAS MADE ON (batch I-2): a stroke, a fill, an erase on
// one drawing of a run is undone and redone on that drawing, wherever the playhead is by then.
// For the panel on the canvas the page is asked to put the playhead on the drawing first, so
// the step shows; whatever it did, the drawing is on the layer when this returns.
void DrawingCanvas::showDrawingForUndo(Panel *panel, const QString &layerId, const QString &drawingId)
{
    if (!panel || drawingId.isEmpty())
        return;
    for (int index = 0; index < panel->layers.size(); ++index) {
        if (panel->layers.at(index).id != layerId)
            continue;
        const int wanted = panel->layers.at(index).drawingIndexOf(drawingId);
        if (wanted < 0 || wanted == panel->layers.at(index).shown)
            return;
        if (panel == m_panel)
            emit drawingNeededForUndo(panel, layerId, drawingId);
        Layer &layer = panel->layers[index]; // (the page may have swapped: read again)
        const int now = layer.drawingIndexOf(drawingId);
        if (now >= 0 && layer.show(now)) {
            if (panel == m_panel)
                layer.unfoldNow();
            invalidateComposite();
            update();
        }
        return;
    }
}

QString DrawingCanvas::runNoteText() const
{
    // THE FILM'S FRAME (round FC-a, the user's word after hand test LT): while the preview is up,
    // the panel it shows names its layer's frame - the page works it out; null: not up.
    if (m_previewNoteProvider) {
        const QString film = m_previewNoteProvider();
        if (!film.isNull())
            return film;
    }
    const Layer *layer = m_panel ? m_panel->activeLayer() : nullptr;
    if (!layer || !m_panel->layerHasRun(*layer))
        return QString();
    // TWO FRAMES OR MORE SELECTED on the FRAMES lane (round FC-a): the selection, not the frame.
    if (!m_frameSelectionNote.isEmpty())
        return m_frameSelectionNote;
    const MotionView v = motionView();
    if (layer->hasCycles() && v.valid) {
        // (Round FC-b: the frame under the playhead may be one of a cycle's repeats.)
        const double toRun = double(qMax(1, layer->runRate)) / qMax(1, v.fps);
        return runNoteAt(*layer, int(std::floor(v.frame * toRun + 1e-6)), qMax(1, int(std::lround(v.frames * toRun))),
                         v.fps);
    }
    return runNoteFor(*layer, layer->shown, v.valid ? v.fps : layer->runRate);
}

QString DrawingCanvas::runNoteAt(const Layer &layer, int runFrame, int runFrames, int fps)
{
    if (!layer.hasCycles())
        return runNoteFor(layer, layer.drawingAt(runFrame), fps);
    const QVector<RunBlock> blocks = layer.runBlocks(runFrames);
    const int at = Layer::runBlockAt(blocks, runFrame);
    if (at < 0)
        return runNoteFor(layer, layer.drawingAt(runFrame), fps);
    const RunBlock &block = blocks.at(at);
    const QString dot = QStringLiteral("  ") + QChar(0x00B7) + QStringLiteral("  ");
    QString text = layer.name + dot + QStringLiteral("frame %1 of %2").arg(block.drawing + 1).arg(layer.drawingCount());
    if (block.pass >= 2) {
        Layer::CycleSpan s;
        if (layer.cycleSpan(block.cycle, &s)) {
            const int until = qMin(s.until, runFrames);
            const int passes = (until - s.from + s.period - 1) / s.period;
            text += dot + QStringLiteral("repeat %1 of %2").arg(block.pass).arg(qMax(block.pass, passes));
        }
    } else if (block.hold) {
        text += dot + QStringLiteral("after its cycle");
    }
    const bool toEnd = at + 1 >= blocks.size() && (block.pass < 2 || block.hold);
    if (toEnd)
        return text + dot + QStringLiteral("held to the panel's end");
    const double perRunFrame = double(fps) / qMax(1, layer.runRate);
    const int frames = qMax(1, int(std::lround((block.end - block.start) * perRunFrame)));
    return text + dot + (frames == 1 ? QStringLiteral("held 1 frame") : QStringLiteral("held %1 frames").arg(frames));
}

QString DrawingCanvas::runNoteFor(const Layer &layer, int shownIndex, int fps)
{
    const int count = layer.drawingCount();
    const int shown = qBound(0, shownIndex, count - 1);
    const QString dot = QStringLiteral("  ") + QChar(0x00B7) + QStringLiteral("  ");
    // "Bird · frame 3 of 24 · held 2 frames" (the user's wording, 2026-11-27: "frame" everywhere;
    // until then "Bird · drawing 3 of 24 · 2 frames" and "... · holds to the panel's end").
    QString text = layer.name + dot + QStringLiteral("frame %1 of %2").arg(shown + 1).arg(count);
    if (shown + 1 < count) {
        // Its length in the project's frames (the run's are counted at its own rate).
        const double perRunFrame = double(fps) / qMax(1, layer.runRate);
        const int frames = qMax(1, int(std::lround((layer.drawingStart(shown + 1) - layer.drawingStart(shown))
                                                   * perRunFrame)));
        text += dot + (frames == 1 ? QStringLiteral("held 1 frame") : QStringLiteral("held %1 frames").arg(frames));
    } else {
        text += dot + QStringLiteral("held to the panel's end");
    }
    return text;
}

void DrawingCanvas::setFrameSelectionNote(const QString &note)
{
    if (note == m_frameSelectionNote)
        return;
    m_frameSelectionNote = note;
    refreshNoteBar();
}

void DrawingCanvas::setPreviewNoteProvider(std::function<QString()> provider)
{
    m_previewNoteProvider = std::move(provider);
    refreshNoteBar();
}

void DrawingCanvas::setLightTableEnabled(bool enabled)
{
    m_lightTable = enabled;
    update();
}

void DrawingCanvas::setLightTablePixmaps(const QPixmap &previous, const QPixmap &next,
                                         const QRect &previousOnStage, const QRect &nextOnStage)
{
    using SankoLightTable::Side;
    m_ltPrevGhost = buildTintedGhost(previous, SankoLightTable::choice(Side::Before).color); // red by default
    m_ltNextGhost = buildTintedGhost(next, SankoLightTable::choice(Side::After).color);     // green by default
    m_ltBuilds += int(!previous.isNull()) + int(!next.isNull());
    m_ltPrevRect = previousOnStage;
    m_ltNextRect = nextOnStage;
    update();
}

void DrawingCanvas::recolourLightTable()
{
    recolourGhost(m_ltPrevGhost, SankoLightTable::choice(SankoLightTable::Side::Before).color);
    recolourGhost(m_ltNextGhost, SankoLightTable::choice(SankoLightTable::Side::After).color);
    update();
}

// Draw the neighbour ghosts (previous under next), each at its opacity - 35 % unless
// Preferences > Light Table says another - by the frame on a panel with another stage and no
// further than this stage (batch 6c).
void DrawingCanvas::drawLightTable(QPainter &painter, const QRect &d) const
{
    using SankoLightTable::Side;
    painter.save();
    painter.setClipRect(d, Qt::IntersectClip);
    if (!m_ltPrevGhost.isNull()) {
        painter.setOpacity(SankoLightTable::opacity(Side::Before));
        painter.drawPixmap(m_ltPrevRect.isEmpty() ? d : m_ltPrevRect.translated(d.topLeft()), m_ltPrevGhost);
    }
    if (!m_ltNextGhost.isNull()) {
        painter.setOpacity(SankoLightTable::opacity(Side::After));
        painter.drawPixmap(m_ltNextRect.isEmpty() ? d : m_ltNextRect.translated(d.topLeft()), m_ltNextGhost);
    }
    painter.setOpacity(1.0);
    painter.restore();
}

void DrawingCanvas::setCameraFrameEnabled(bool enabled)
{
    m_cameraFrame = enabled;
    update();
}

void DrawingCanvas::setSafeAreaEnabled(bool enabled)
{
    m_safeArea = enabled;
    update();
}

void DrawingCanvas::setTitleSafeEnabled(bool enabled)
{
    m_titleSafe = enabled;
    update();
}

void DrawingCanvas::setGridEnabled(bool enabled)
{
    m_grid = enabled;
    update();
}

void DrawingCanvas::setActionSafeMaskOpacity(int percent)
{
    m_actionSafeMaskPct = qBound(0, percent, 100);
    update();
}

void DrawingCanvas::setTitleSafeMaskOpacity(int percent)
{
    m_titleSafeMaskPct = qBound(0, percent, 100);
    update();
}

void DrawingCanvas::setActionSafeLineWidth(int px)
{
    m_actionSafeLinePx = qBound(1, px, kSafeLineMax);
    update();
}

void DrawingCanvas::setTitleSafeLineWidth(int px)
{
    m_titleSafeLinePx = qBound(1, px, kSafeLineMax);
    update();
}

// --- The shot camera's tool (Phase 1B) ---------------------------------------
// The approved design (Figma 1B-1 .. 1B-3, 2026-10-25). Everything here is
// display and pointer handling: the camera itself lives in the scene, and
// the workspace answers shotCameraEditRequested with one undo command.

namespace {
const QColor kCamAccent(0x7c, 0x6e, 0xf6);   // the Sanko accent
const QColor kCamSoft(0xf5, 0xa6, 0x23);     // past the sharp limit
constexpr double kCamHandle = 8.0;           // handle side, screen px
constexpr double kCamHandleTol = 8.0;        // grab reach about a handle centre
constexpr double kCamRotateZone = 22.0;      // outside a corner: turn
constexpr double kCamTargetRing = 9.0;       // Look At's ring (round 4C; Figma C4-1 836:1134: 18 px across, 2 px, a cross)
constexpr double kCamTargetGrab = 11.0;      // grab reach about its middle
constexpr double kCamSmallSide = 40.0;       // a side below this: handles step out
constexpr double kCamStepOut = 8.0;
constexpr double kGlyphPen = 1.0;           // CAM-2's glyph strokes (as adjusted 2026-11-06)
constexpr double kGlyphSmall = 10.0 / 14.0; // a drawing tool's glyphs against the Camera tool's

// The canvas chips, in the PREVIEW chip's own style (AnimaticPage's
// PanelDisplay): 24 px tall, radius 6, 11 px text, 10 px padding.
void paintCamChip(QPainter &painter, const QRectF &r, const QString &text,
                  const QColor &fill, const QColor &border,
                  const QColor &textColor, bool diamond)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(border.isValid() ? QPen(border, 1.0) : QPen(Qt::NoPen));
    painter.setBrush(fill);
    painter.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
    QRectF textR = r.adjusted(10, 0, -10, 0);
    if (diamond) {
        const QPointF c(r.left() + 13.5, r.center().y());
        QPolygonF d({c + QPointF(0, -3.5), c + QPointF(3.5, 0),
                     c + QPointF(0, 3.5), c + QPointF(-3.5, 0)});
        painter.setPen(Qt::NoPen);
        painter.setBrush(textColor);
        painter.drawPolygon(d);
        textR.setLeft(r.left() + 22);
    }
    painter.setPen(textColor);
    painter.drawText(textR, Qt::AlignVCenter | Qt::AlignLeft, text);
    painter.restore();
}

QFont camChipFont(const QFont &base)
{
    QFont f = base;
    f.setPixelSize(11);
    return f;
}

} // namespace

// --- THE NOTE IN THE STATUS BAR (batch I-1b round 1, 2026-11-25) ------------------------------
// The user's change after hand test I1b-1: every note moves from the top centre of the canvas
// to the bottom status bar (StoryboardPage's StatusNoteBar). Nothing is drawn over the art.

// The active tool's own note: the Camera tool's mode, the Move tool's key on an animated layer,
// "Drawing view - ..." with a drawing tool (they were chips painted on the canvas). None while
// the stage is being sized.
// THE PERSPECTIVE TOOL'S PROMPT, with no vanishing point yet: a dark chip at the canvas's centre,
// as it was before batch I-1b round 1 - the user's deliberate exception to "no notes over the
// canvas" (2026-11-25, after hand test I1b-2). Not a note of the status bar's.
QString DrawingCanvas::perspectivePromptText()
{
    return QStringLiteral("Tap anywhere to create the first Vanishing Point.");
}

QFont DrawingCanvas::perspectivePromptFont()
{
    QFont chipFont(QStringLiteral("Segoe UI"));
    chipFont.setPixelSize(12);
    chipFont.setWeight(QFont::DemiBold);
    return chipFont;
}

// Where the chip is painted (widget px), or a null rect when it is not.
QRectF DrawingCanvas::perspectivePromptRect() const
{
    if (m_tool != Perspective || !m_panel || m_perspective.count() != 0 || roomGuides().on)
        return QRectF();
    const QFontMetricsF fm(perspectivePromptFont());
    QRectF chip(0, 0, fm.horizontalAdvance(perspectivePromptText()) + 28, fm.height() + 16);
    chip.moveCenter(QRectF(displayRect()).center());
    return chip;
}

QString DrawingCanvas::toolNoteText() const
{
    if (m_stageMode)
        return QString();
    // PLAYBACK MODE (round PM): the film's note - what the preview shows, how to leave it, and its
    // layer's frame there - whatever the tool; the canvas and its tool are under the picture.
    if (m_previewNoteProvider) {
        const QString film = m_previewNoteProvider();
        if (!film.isNull())
            return film;
    }
    // THE CAMERA TOOL IN A 3D SCENE (round 4B; Figma C4-1 section 7): in Gizmo Resize mode its note, else the ring under
    // the pointer or in hand says what it does; at rest, the camera's own note below.
    if (m_tool == Camera && shotCamera3D(shotCameraView())) {
        // THE MODE LABEL (round 4D; Figma C4-1 section 4): which view of the set the canvas is, for as long as it is.
        const QString dot = QStringLiteral("  ") + QChar(0x00B7) + QStringLiteral("  ");
        if (m_setView == SetView::Explore)
            return QStringLiteral("Explore view") + dot + QStringLiteral("looking around: the shot does not change") + dot
                + QStringLiteral("Esc: back to the camera");
        if (m_setView == SetView::Top) { // ...or what is under the pointer or in hand (round 4D2; Figma C4-5 section 1)
            if (const QString thing = setThingWords(); !thing.isEmpty())
                return thing;
            return QStringLiteral("Top view") + dot
                + QStringLiteral("the set from above: drag the camera, a key's point, a card or a 3D model") + dot
                + QStringLiteral("Esc: back to the camera");
        }
        if (m_camPicking) // Look At's button is down (round 4C), or On a Surface's (round 4E)
            return m_camPickPrompt.isEmpty()
                ? QStringLiteral("Look At: click a 3D model, a drawing or a point in the set - Esc to stop")
                : m_camPickPrompt;
        if (gizmoResizeMode())
            return QStringLiteral("Gizmo Resize: [ smaller, ] bigger - the rings are %1 px across - Insert to leave")
                .arg(m_gizmoSize);
        const QString shift = QStringLiteral(" - Shift: 15") + QChar(0x00B0) + QStringLiteral(" steps");
        switch (m_camDrag >= 0 ? m_camDrag : m_camHover) {
        case kCamPan:
            return QStringLiteral("Pan ring: drag along it to turn the camera left or right") + shift;
        case kCamTilt:
            return QStringLiteral("Tilt band: drag up or down to aim the camera higher or lower") + shift;
        case kCamRoll:
            return QStringLiteral("Roll ring: drag around it to turn the picture") + shift;
        case kCamFree:
            return QStringLiteral("Free turn: left and right pan the camera, up and down tilt it") + shift;
        case kCamTarget:
            return QStringLiteral("Target: drag it onto another 3D model, drawing or point");
        default:
            break;
        }
    }
    if (const QString camera = shotCameraChipForTest(); !camera.isEmpty())
        return camera;
    // A ROOM'S GUIDES WITH THE PERSPECTIVE TOOL (round PG; Figma PG-1 section 2's grey note): where they
    // come from and that they follow it - and so why a tap adds no vanishing point.
    if (m_tool == Perspective && m_panel) {
        const PerspectiveTool::Room room = roomGuides();
        if (room.on)
            return QStringLiteral("Perspective guides from %1: %2. They follow its angle")
                .arg(room.name, roomGuidesWords(room));
    }
    // A 3D LAYER WITH THE MOVE TOOL (round 3C): Gizmo Resize mode, or the ring under the pen or in
    // hand, says what it does; else an animated layer's keys speak as on any layer, and a 3D layer at
    // rest names its view ("sanko_room · 3D view · orbit 30°, tilt 15°, roll 0°, lens 35 mm").
    if (modelMode()) {
        if (const QString ring = modelNoteText(); !ring.isEmpty())
            return ring;
        if (!poseMode())
            return modelRestNoteText();
    }
    if (poseMode()) {
        const Layer *posed = poseLayer();
        // THE POSING PIVOT BY HAND (round GA-b; Figma GA-2 section 2, the user's decision g of 2026-12-05): what
        // Pivot Point on does, grey. Since round GA-c (Figma GA-3 sections 1 and 2, the user's answer 3 of
        // 2026-12-05): whether the cross is the swing point - the keys neither turn nor size differently - or for
        // posing, the turns going about the ring on the path. (Until then: "... · drag the pivot: you turn and size
        // the group about it".)
        if (posePivotOn())
            return posed->name + QStringLiteral("  ") + QChar(0x00B7)
                + (swingKeysDiffer() ? QStringLiteral("  the cross is for posing; the turns go about the ring on the path")
                                     : QStringLiteral("  the cross is the swing point"));
        // A layer of a moving group (round GA-b; GA-1 section 6): "... · moved by Ball".
        return poseChipText() + movedByText(*posed);
    }
    // DRAWING THROUGH THE CAMERA (round 4E2; Figma C4-1 section 5's words): what the canvas is, for as long as it is. (On
    // a layer with a run of drawings its run's note, below, as before: how the two go together is C4-8's question 5.)
    // (Round 4E2b, the user's answer 5 to C4-8: on a layer with a run, the mode first and then the run's words -
    // "Drawing through the camera  ·  Boat  ·  frame 2 of 2  ·  held 25 frames".)
    const QString dot = QStringLiteral("  ") + QChar(0x00B7) + QStringLiteral("  ");
    const bool through = drawsThroughCamera();
    if (through && runNoteText().isEmpty())
        return QStringLiteral("Drawing through the camera") + dot + QStringLiteral("strokes land on ") + QChar(0x2018)
            + m_panel->activeLayer()->name + QChar(0x2019) + QStringLiteral(" where you see them");
    // A layer with a run of drawings (batch I-2): which drawing is on the canvas - and, in a moving group,
    // "color_ball · frame 3 of 7 · held 2 frames · moved by Ball" (round GA-b; GA-1 section 6).
    if (const QString run = runNoteText(); !run.isEmpty()) {
        const Layer *active = m_panel ? m_panel->activeLayer() : nullptr;
        const bool ownRun = active && m_panel->layerHasRun(*active) && m_frameSelectionNote.isEmpty()
            && !(m_previewNoteProvider && !m_previewNoteProvider().isNull());
        const QString mode = through ? QStringLiteral("Drawing through the camera") + dot : QString();
        return mode + (ownRun ? run + movedByText(*active) : run);
    }
    // (The Perspective tool's "Tap anywhere to create the first Vanishing Point." is not a note of
    // the bar's: it is painted at the canvas's centre - the user's deliberate exception, paintEvent.)
    // FRONT-ON (round 4E2; C4-1 section 5's words): a card that lies flat or sits on a surface, seen from its side.
    if (shotcam::CameraState eye; frontOnState(&eye))
        return QStringLiteral("Drawing view") + dot + QChar(0x2018) + m_panel->activeLayer()->name + QChar(0x2019)
            + QStringLiteral(" front-on");
    if (shotCameraDrawingViewChip())
        return drawingViewChipText();
    return QString();
}

// What the bar says now: a said note while it is up, else the tool's own note. While a
// drawing tool's stroke is under way nothing changes (the user's rule: the words update when
// the pen lifts).
void DrawingCanvas::syncNoteBar()
{
    m_noteBarSyncQueued = false;
    if (m_notesHeld)
        return;
    QString text;
    NoteKind kind = NoteKind::Tool;
    QString tip;
    int amberFrom = -1;
    if (!m_noteText.isEmpty()) {
        text = m_noteText;
        kind = m_noteWarning ? NoteKind::Warning : NoteKind::Said;
    } else {
        text = toolNoteText();
        // The Camera tool's "Passed 3 layers" names them on a hover (Phase 2C, Q1) - the bar's
        // tooltip now, as the chip's was.
        if (!text.isEmpty() && m_tool == Camera && m_panel) {
            const ShotCameraView v = shotCameraView();
            if (v.valid) {
                const shotcam::CameraState s = shotCameraShownState(v);
                const QStringList passed = shotcam::passedShown(*m_panel, s, motionView().at); // (the 3D camera's, round 4C2)
                if (passed.size() >= 3)
                    tip = QStringLiteral("Passed: ") + passed.join(QStringLiteral(", "));
                // ...and its "Soft 1.43x", past the sharp limit, is a warning: amber, like the
                // other warnings (batch I-1b round 2, the user's answer); the rest stays grey.
                // (It ends the note; a 3D scene's names a drawing, whose name may hold "Soft " too.)
                QString softText;
                if (shotCameraSoft(v, s, &softText))
                    amberFrom = int(text.lastIndexOf(softText));
            }
        }
    }
    if (text == m_noteBarText && kind == m_noteBarKind && tip == m_noteBarTip
        && amberFrom == m_noteBarAmberFrom)
        return;
    m_noteBarText = text;
    m_noteBarKind = kind;
    m_noteBarTip = tip;
    m_noteBarAmberFrom = amberFrom;
    emit noteBarChanged();
}

// A repaint follows whatever may change the tool's note - a tool, a layer, the playhead, a
// drag of the Move box or of the camera's frame - as the chips on the canvas did: the bar is
// brought up to date once the event that asked for the paint is over.
void DrawingCanvas::queueNoteBarSync()
{
    if (m_noteBarSyncQueued || m_notesHeld)
        return;
    m_noteBarSyncQueued = true;
    QMetaObject::invokeMethod(this, [this] { syncNoteBar(); }, Qt::QueuedConnection);
}

void DrawingCanvas::showNote(const QString &text, int ms, bool warning)
{
    if (text.isEmpty())
        return;
    if (m_notesHeld) { // a stroke is under way: it is said at the release
        m_notePending = text;
        m_notePendingMs = ms;
        m_notePendingWarning = warning;
        return;
    }
    if (!m_noteTimer) {
        m_noteTimer = new QTimer(this);
        m_noteTimer->setSingleShot(true);
        connect(m_noteTimer, &QTimer::timeout, this, [this] { expireNote(); });
    }
    m_noteText = text;
    m_noteWarning = warning;
    m_noteTimer->start(qMax(500, ms));
    syncNoteBar();
}

// The said note's time is up: the tool's own note comes back (at the release, if a stroke is
// under way).
void DrawingCanvas::expireNote()
{
    if (m_noteTimer)
        m_noteTimer->stop();
    m_noteText.clear();
    m_noteWarning = false;
    syncNoteBar();
}

// A drawing tool's press: the bar is brought up to date, then its words stay as they are
// until the release; a note said meanwhile waits for it.
void DrawingCanvas::holdNotesForStroke()
{
    if (m_notesHeld)
        return;
    syncNoteBar();
    m_notesHeld = true;
    m_notePending.clear();
}

void DrawingCanvas::releaseHeldNotes()
{
    if (!m_notesHeld)
        return;
    m_notesHeld = false;
    const QString pending = m_notePending;
    m_notePending.clear();
    if (!pending.isEmpty())
        showNote(pending, m_notePendingMs, m_notePendingWarning);
    else
        syncNoteBar();
}

void DrawingCanvas::setShotCameraProvider(std::function<ShotCameraView()> provider)
{
    m_shotCamProvider = std::move(provider);
    update();
}

DrawingCanvas::ShotCameraView DrawingCanvas::shotCameraView() const
{
    if (!m_shotCamProvider || !m_panel || canvasSize().isEmpty())
        return ShotCameraView();
    return m_shotCamProvider();
}

shotcam::CameraState DrawingCanvas::shotCameraShownState(const ShotCameraView &v) const
{
    return m_camDrag >= 0 ? m_camLive : v.state;
}

QPolygonF DrawingCanvas::shotCameraWidgetQuad(const shotcam::CameraState &s) const
{
    // THE CAMERA TOOL IN A 3D SCENE (round 4B; the user's answer 1): the frame holds still at the base framing and the
    // set moves under it. (A drawing tool's frame overlay, and a target without the 3D drawing, show its nearest 2D
    // framing.)
    // (Round 4E2: and a drawing tool drawing through the camera, which shows the same picture.)
    if (s.view3D && (m_tool == Camera || drawsThroughCamera()) && !m_stageMode && shotcam::hasDraw3D())
        return viewTransform().map(shotcam::frameQuad(shotcam::neutral(stage()), stage()));
    return viewTransform().map(shotcam::frameQuad(s, stage()));
}

bool DrawingCanvas::shotCamera3D(const ShotCameraView &v) const
{
    return v.valid && v.state.view3D && m_tool == Camera && !m_stageMode && shotcam::hasDraw3D();
}

// --- The camera guides (2026-11-06, Figma CAM-1 / CAM-2) ----------------------
// Editing guides on the canvas only: nothing that renders the shot (the
// preview, the strip, the clips, the MP4, PNG and PDF exports) draws them.

bool DrawingCanvas::shotCameraFrameShown(const ShotCameraView &v) const
{
    // The frame's own rule (paintShotCamera): with the Camera tool, always. With a drawing
    // tool only when View > Drawing Overlays > Camera Frame is ticked (the user's point 3,
    // 2026-11-21: off by default) - and then, as it always was, when the scene has keys or
    // the stage a margin.
    // (Round 4E2b, the user's answer 1 to C4-8: drawing through the camera in a 2D scene shows what the Camera tool
    // shows - the camera's frame with it, the margin under the drawing tools' veil.)
    return v.valid
        && (m_tool == Camera || (drawsThroughCamera() && !v.state.view3D)
            || (m_drawingOverlays[OverlayCameraFrame] && (v.sceneHasKeys || stage().hasMargin())));
}

// The dashed white border the paint draws. The Camera tool: the base framing, unless the
// frame sits on it (it would hide under the frame's own line). A drawing tool (View > Drawing
// Overlays > Stage Border): the same while the camera's frame shows; with the frame hidden
// - the default - the base framing of a margin project, always (there is no frame over it),
// and nothing in a project without a margin (it would only trace the paper's edge).
QPolygonF DrawingCanvas::shotCameraBorderQuad(const ShotCameraView &v, const QPolygonF &frameQuad) const
{
    if (!v.valid)
        return QPolygonF();
    if (m_tool == Camera)
        return shotCameraBaseQuad(frameQuad);
    if (!m_drawingOverlays[OverlayStageBorder])
        return QPolygonF();
    if (shotCameraFrameShown(v))
        return shotCameraBaseQuad(frameQuad);
    return stage().hasMargin() ? shotCameraWidgetQuad(shotcam::neutral(stage())) : QPolygonF();
}

// THE OUTLINE OF A STAGE'S MARGIN - the paper outside the base framing - in canvas px
// (2026-11-22, the margin veil's shape): a closed loop for each piece of it, clockwise, a hole
// the other way round; no edge twice, and none along a side where the frame lies on the
// paper's own edge. A margin on every side: the paper's outline and the frame's, a hole. On
// two facing sides only: two strips. Otherwise an L, a U, or one strip. (The frame cuts the
// paper into a grid of up to 3 x 3 cells; a side without a margin has no column or row. An
// edge of the outline is a cell's side with no margin cell beyond it.)
static QVector<QPolygonF> stageMarginOutline(const QSize &paper, const QRect &frame)
{
    const int frameRight = frame.left() + frame.width(), frameBottom = frame.top() + frame.height();
    QVector<int> xs{0}, ys{0};
    for (int x : {frame.left(), frameRight, paper.width()})
        if (x > xs.last())
            xs.append(x);
    for (int y : {frame.top(), frameBottom, paper.height()})
        if (y > ys.last())
            ys.append(y);
    const int nx = xs.size() - 1, ny = ys.size() - 1;
    auto margin = [&](int i, int j) { // a cell of the margin: on the paper, and not the frame
        if (i < 0 || j < 0 || i >= nx || j >= ny)
            return false;
        return !(xs.at(i) == frame.left() && xs.at(i + 1) == frameRight && ys.at(j) == frame.top()
                 && ys.at(j + 1) == frameBottom);
    };
    struct Edge
    {
        QPoint from, to;
    };
    QVector<Edge> edges;
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            if (!margin(i, j))
                continue;
            const QPoint tl(xs.at(i), ys.at(j)), tr(xs.at(i + 1), ys.at(j)), br(xs.at(i + 1), ys.at(j + 1)),
                bl(xs.at(i), ys.at(j + 1));
            if (!margin(i, j - 1))
                edges.append({tl, tr});
            if (!margin(i + 1, j))
                edges.append({tr, br});
            if (!margin(i, j + 1))
                edges.append({br, bl});
            if (!margin(i - 1, j))
                edges.append({bl, tl});
        }
    QVector<QPolygonF> loops;
    QVector<bool> used(edges.size(), false);
    for (int first = 0; first < edges.size(); ++first) {
        if (used.at(first))
            continue;
        QVector<QPoint> corners;
        for (int at = first; at >= 0;) {
            used[at] = true;
            corners.append(edges.at(at).from);
            int next = -1;
            for (int k = 0; k < edges.size() && next < 0; ++k)
                if (!used.at(k) && edges.at(k).from == edges.at(at).to)
                    next = k;
            at = next;
        }
        // A straight side keeps its two ends only.
        QPolygonF loop;
        const int n = corners.size();
        for (int k = 0; k < n; ++k) {
            const QPoint before = corners.at((k + n - 1) % n), here = corners.at(k), after = corners.at((k + 1) % n);
            const bool straight = (before.x() == here.x() && here.x() == after.x())
                || (before.y() == here.y() && here.y() == after.y());
            if (!straight)
                loop << QPointF(here);
        }
        if (loop.size() >= 4)
            loops.append(loop);
    }
    return loops;
}

// A drawing tool's veil (the user's decision D5: the margin reads as off camera and still
// takes strokes) - over THE STAGE MARGIN ONLY, fixed: the paper outside the base framing,
// wherever the camera is (the user's point 3, 2026-11-21; until then everything outside the
// camera's frame, the gutter with it, following the camera). View > Drawing Overlays >
// Margin Veil.
QPainterPath DrawingCanvas::drawingToolVeil(const ShotCameraView &v) const
{
    QPainterPath veil;
    if (!v.valid || m_tool == Camera || m_stageMode || !stage().hasMargin()
        || !m_drawingOverlays[OverlayMarginVeil])
        return veil;
    // THE MARGIN'S OWN OUTLINE, ONE FILL, NO PATH SUBTRACTION (the user's point 4,
    // 2026-11-22: the canvas flickered and its edges looked broken while the view was turned
    // or zoomed). Until then this was paper.subtracted(frame). On a stage with a margin on
    // two sides only, or on one, the frame's other edges lie exactly ON the paper's, and Qt's
    // path clipper goes wrong with coincident edges once the view is turned by any amount:
    // the veil came out as the wrong area - the frame veiled, a margin bright - in about a
    // third of the views, right in one and wrong in the next (measured: 162 of 543 views in
    // this build, 9,075 of 25,207 stand-alone; 0 with a margin on every side). So no boolean
    // operation: with a margin on every side the paper's outline and the frame's inside it,
    // filled odd-even - one shape, the frame its hole. Where the frame lies on the paper's
    // edge the outline simply does not go along that edge (stageMarginOutline): the first
    // build drew the hole there too, the two outlines on one line, and (do9) read a hairline
    // of veil, 1 level of 255, left along it in the antialiased fill.
    const QTransform view = viewTransform();
    veil.setFillRule(Qt::OddEvenFill);
    for (const QPolygonF &loop : stageMarginOutline(canvasSize(), stage().frameRect())) {
        veil.addPolygon(view.map(loop));
        veil.closeSubpath();
    }
    return veil;
}

void DrawingCanvas::setDrawingOverlayShown(DrawingOverlay which, bool shown)
{
    if (which < 0 || which >= DrawingOverlayCount || m_drawingOverlays[which] == shown)
        return;
    m_drawingOverlays[which] = shown;
    update();
}

// --- Symmetry (batch H, 2026-11-22; Figma H-1 657:735) -----------------------------------
// The switch, the axis and its grip: see the header. The mirror image itself is made by the
// engine's adapter in the stroke's own commit (SankoPaintHostAdapter::render), told the
// axis as each stroke begins (beginBrushStroke); while the stroke is being drawn the canvas
// shows its preview a second time, flipped (paintEvent).

namespace {
const QColor kSymmetryPurple(0x7c, 0x6e, 0xf6); // SankoTV's purple, the axis and its grip
constexpr double kSymmetryGripRadius = 9.0;     // screen px (H-1's grip: an 18 px disc)
constexpr double kSymmetryGripAbove = 24.0;     // the grip's centre, above the paper's top edge
constexpr double kSymmetryPastFoot = 20.0;      // the line goes on past the paper's bottom edge
constexpr double kSymmetryGripReach = 12.0;     // a press this near its centre takes the grip
constexpr double kSymmetryGripInset = 18.0;     // where the grip waits, in from the view's edge
} // namespace

bool DrawingCanvas::symmetryLive() const
{
    return m_symmetry && m_panel && !m_stageMode && (m_tool == Brush || m_tool == Eraser);
}

int DrawingCanvas::symmetryAxis() const
{
    return m_symmetryAxisSet ? m_symmetryAxis : stage().frame.width() / 2;
}

int DrawingCanvas::symmetryAxisOnCanvas() const
{
    const shotcam::Stage s = stage();
    return qBound(0, s.origin.x() + symmetryAxis(), qMax(0, s.canvas.width()));
}

void DrawingCanvas::setSymmetry(bool on)
{
    if (m_symmetry == on)
        return;
    m_symmetry = on;
    m_symmetryDrag = false;
    updateSymmetryOverlay();
    emit symmetryChanged(on);
}

void DrawingCanvas::setSymmetryAxis(int framePx)
{
    if (m_symmetryAxisSet && m_symmetryAxis == framePx)
        return;
    m_symmetryAxisSet = true;
    m_symmetryAxis = framePx;
    updateSymmetryOverlay();
}

void DrawingCanvas::resetSymmetryAxis()
{
    if (!m_symmetryAxisSet)
        return;
    m_symmetryAxisSet = false;
    m_symmetryAxis = 0;
    updateSymmetryOverlay();
}

void DrawingCanvas::updateSymmetryOverlay()
{
    update();            // the axis and the grip, wherever they were and are
    refreshToolCursor(); // the pointer's second circle, and the grip's own cursor
}

// The axis on screen: the paper's whole height at the axis, through the view, reaching up to
// where the grip sits above the paper and a little past the paper's foot (H-1, section 2).
QLineF DrawingCanvas::symmetryAxisLine() const
{
    const QTransform view = viewTransform();
    const double x = symmetryAxisOnCanvas();
    const QPointF top = view.map(QPointF(x, 0.0));
    const QPointF foot = view.map(QPointF(x, double(canvasSize().height())));
    const double length = QLineF(top, foot).length();
    if (length < 1.0)
        return QLineF(top, foot);
    const QPointF down = (foot - top) / length;
    return QLineF(top - down * kSymmetryGripAbove, foot + down * kSymmetryPastFoot);
}

// The grip: above the paper, at the top of the axis. When that place is out of the view -
// zoomed in on a face, say - the grip waits where the axis comes into the view instead, so
// the axis can always be moved without zooming out first.
QPointF DrawingCanvas::symmetryGrip() const
{
    const QLineF axis = symmetryAxisLine();
    const QRectF view = QRectF(rect()).adjusted(kSymmetryGripInset, kSymmetryGripInset, -kSymmetryGripInset,
                                                -kSymmetryGripInset);
    if (view.contains(axis.p1()) || axis.length() < 1.0 || view.isEmpty())
        return axis.p1();
    // Where the line from the grip's own place towards the foot first lies inside the view.
    double enter = 0.0, leave = 1.0;
    const double dx = axis.dx(), dy = axis.dy();
    const double edges[4][2] = {{-dx, axis.x1() - view.left()},
                                {dx, view.right() - axis.x1()},
                                {-dy, axis.y1() - view.top()},
                                {dy, view.bottom() - axis.y1()}};
    for (const auto &edge : edges) {
        if (qFuzzyIsNull(edge[0])) {
            if (edge[1] < 0.0)
                return axis.p1(); // beside the view all the way: the axis is not in it
            continue;
        }
        const double t = edge[1] / edge[0];
        if (edge[0] < 0.0)
            enter = qMax(enter, t);
        else
            leave = qMin(leave, t);
    }
    return enter <= leave ? axis.pointAt(enter) : axis.p1();
}

bool DrawingCanvas::symmetryGripAt(const QPointF &widgetPos) const
{
    return symmetryLive() && QLineF(widgetPos, symmetryGrip()).length() <= kSymmetryGripReach;
}

void DrawingCanvas::paintSymmetry(QPainter &painter) const
{
    if (!symmetryLive())
        return;
    const QLineF axis = symmetryAxisLine();
    const QPointF grip = symmetryGrip();
    painter.save();
    painter.resetTransform();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(kSymmetryPurple, 1.0));
    painter.drawLine(axis);
    // The grip as H-1 draws it (Figma 657:901 / 657:902): an 18 px purple disc, a 1.5 px
    // white edge inside it, and a small white left-right arrow (9 x 4, 1 px, round ends) -
    // laid along the way the grip moves the axis, so it turns with a turned view.
    painter.setPen(QPen(QColor(255, 255, 255), 1.5));
    painter.setBrush(kSymmetryPurple);
    painter.drawEllipse(grip, kSymmetryGripRadius - 0.75, kSymmetryGripRadius - 0.75);
    const QPointF down = axis.length() >= 1.0 ? QPointF(axis.dx(), axis.dy()) / axis.length() : QPointF(0.0, 1.0);
    const QPointF along(down.y(), -down.x()); // across the axis
    auto at = [&](double a, double d) { return grip + along * a + down * d; };
    QPen arrow(QColor(255, 255, 255), 1.0);
    arrow.setCapStyle(Qt::RoundCap);
    arrow.setJoinStyle(Qt::RoundJoin);
    painter.setPen(arrow);
    painter.setBrush(Qt::NoBrush);
    painter.drawLine(at(-4.5, 0.0), at(4.5, 0.0));
    painter.drawPolyline(QPolygonF({at(-2.5, -2.0), at(-4.5, 0.0), at(-2.5, 2.0)}));
    painter.drawPolyline(QPolygonF({at(2.5, -2.0), at(4.5, 0.0), at(2.5, 2.0)}));
    painter.restore();
}

QPolygonF DrawingCanvas::shotCameraBaseQuad(const QPolygonF &frameQuad) const
{
    // THE ORIGINAL CANVAS BORDER (CAM-1 option A): the base framing - the
    // project's own canvas at 1x, centred on the stage - fixed to the stage,
    // never moving with the camera. Not drawn while the frame sits on it
    // (it would hide under the frame's own outline).
    const QPolygonF base = shotCameraWidgetQuad(shotcam::neutral(stage()));
    if (base.size() < 4 || frameQuad.size() < 4)
        return base;
    double apart = 0.0;
    for (int i = 0; i < 4; ++i)
        apart = qMax(apart, QLineF(base.at(i), frameQuad.at(i)).length());
    return apart < 0.5 ? QPolygonF() : base;
}

shotcam::Motion DrawingCanvas::shotCameraGlyphMotion(const ShotCameraView &v, bool *onEnd) const
{
    if (onEnd)
        *onEnd = false;
    // Where the paint draws the camera at all: the Camera tool, or a scene with keys, or a
    // stage with a margin.
    if (!v.valid || !(m_tool == Camera || v.sceneHasKeys || stage().hasMargin()))
        return shotcam::Motion();
    if (v.previewValid) { // a Quick Move under the pointer: the move it would make
        if (onEnd)
            *onEnd = true;
        return shotcam::motionBetween(v.previewStart, v.previewEnd, stage());
    }
    if (!shotCameraFrameShown(v)) // the arrows lie on the frame: none without it (2026-11-21)
        return shotcam::Motion();
    if (m_camDrag >= 0) // the frame is being dragged: the keys are about to change
        return shotcam::Motion();
    return v.motion;
}

QPointF DrawingCanvas::motionWidgetDir(const QPointF &canvasTravel) const
{
    const QTransform t = viewTransform();
    const QPointF d = t.map(canvasTravel) - t.map(QPointF(0.0, 0.0));
    const double len = std::hypot(d.x(), d.y());
    return len < 1e-9 ? QPointF() : d / len;
}

// CAM-2's glyphs on a frame, in widget px, purple only, as adjusted in
// Figma on 2026-11-06: thin (1 px) corner arrows for a push or a pull,
// chevrons on the edges along a pan or a tilt, arrows behind the corners for
// a diagonal pan, a curved arrow above the top edge for a turn, nothing in
// the middle (shotcam::motionGlyphPath has the numbers). The Camera tool's
// size, or a drawing tool's (10/14 of it).
QPainterPath DrawingCanvas::motionGlyphStrokes(const QPolygonF &quad, const shotcam::Motion &m,
                                               bool big) const
{
    return shotcam::motionGlyphPath(quad, m, m.pan.isNull() ? QPointF() : motionWidgetDir(m.pan),
                                    big ? 1.0 : kGlyphSmall);
}

void DrawingCanvas::paintMotionGlyphs(QPainter &painter, const QPolygonF &quad,
                                      const shotcam::Motion &m, bool big) const
{
    const QPainterPath strokes = motionGlyphStrokes(quad, m, big);
    if (strokes.isEmpty())
        return;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(kCamAccent, kGlyphPen, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(strokes);
    painter.restore();
}

QPolygonF DrawingCanvas::shotCameraBaseQuadForTest() const
{
    // As the paint draws it: nowhere the paint draws no camera at all.
    const ShotCameraView v = shotCameraView();
    if (!v.valid || !(m_tool == Camera || v.sceneHasKeys || stage().hasMargin()))
        return QPolygonF();
    return shotCameraBorderQuad(v, shotCameraWidgetQuad(shotCameraShownState(v)));
}

QVariantMap DrawingCanvas::shotCameraGuidesForTest() const
{
    const ShotCameraView v = shotCameraView();
    bool onEnd = false;
    const shotcam::Motion m = shotCameraGlyphMotion(v, &onEnd);
    const QPointF d = m.pan.isNull() ? QPointF() : motionWidgetDir(m.pan);
    QVariantMap out;
    out.insert(QStringLiteral("drawn"), m.any() && (m_moveArrowsShown || onEnd)); // as the paint decides
    out.insert(QStringLiteral("motion"), m.any()); // what the segment does, shown or not
    out.insert(QStringLiteral("zoom"), m.zoom);
    out.insert(QStringLiteral("rotate"), m.rotate);
    out.insert(QStringLiteral("panX"), d.x());
    out.insert(QStringLiteral("panY"), d.y());
    out.insert(QStringLiteral("onEnd"), onEnd);
    out.insert(QStringLiteral("big"), m_tool == Camera);
    return out;
}

QPainterPath DrawingCanvas::shotCameraGlyphPathForTest(double *penWidth) const
{
    // The paint's own choice (paintShotCamera): the frame, or the Quick
    // Move's END, at the Camera tool's size there or a drawing tool's.
    if (penWidth)
        *penWidth = kGlyphPen;
    const ShotCameraView v = shotCameraView();
    bool onEnd = false;
    const shotcam::Motion m = shotCameraGlyphMotion(v, &onEnd);
    if (!m.any() || !(m_moveArrowsShown || onEnd))
        return QPainterPath();
    const QPolygonF quad = onEnd ? shotCameraWidgetQuad(v.previewEnd)
                                 : shotCameraWidgetQuad(shotCameraShownState(v));
    return motionGlyphStrokes(quad, m, m_tool == Camera || onEnd);
}

QVector<QPointF> DrawingCanvas::shotCameraHandles(const QPolygonF &quad) const
{
    QVector<QPointF> handles;
    if (quad.size() < 4)
        return handles;
    const QPointF c = (quad.at(0) + quad.at(2)) / 2.0;
    double minSide = std::numeric_limits<double>::max();
    for (int i = 0; i < 4; ++i)
        minSide = qMin(minSide, QLineF(quad.at(i), quad.at((i + 1) % 4)).length());
    // A frame small on screen: the handles step out along the diagonals so
    // the body between them stays pressable.
    const double out = minSide < kCamSmallSide ? kCamStepOut : 0.0;
    for (int i = 0; i < 4; ++i) {
        QPointF p = quad.at(i);
        const double len = QLineF(c, p).length();
        if (out > 0.0 && len > 1e-9)
            p += (p - c) * (out / len);
        handles.append(p);
    }
    return handles;
}

int DrawingCanvas::shotCameraHitTest(const QPointF &p, Qt::KeyboardModifiers mods) const
{
    if (m_tool != Camera)
        return -1;
    const ShotCameraView v = shotCameraView();
    if (!v.valid)
        return -1;
    if (const SetView on = setViewNow(v); on != SetView::Camera) { // Explore only looks; Top View has the path's points
        if (on != SetView::Top)                                    // (4D), and the camera, the cards and the models (4D2)
            return -1;
        const PlanHit hit = planHitAt(p, v, cameraPathView());
        return hit.refused ? -1 : hit.kind;
    }
    const QPolygonF quad = shotCameraWidgetQuad(shotCameraShownState(v));
    const QVector<QPointF> h = shotCameraHandles(quad);
    if (h.size() < 4)
        return -1;
    for (int i = 0; i < 4; ++i)
        if (qAbs(p.x() - h.at(i).x()) <= kCamHandleTol
            && qAbs(p.y() - h.at(i).y()) <= kCamHandleTol)
            return 1 + i;
    // A 3D scene (round 4B): after the corners, the gizmo's rings - and Alt inside the blue circle, the free turn. The
    // target's ring before them (round 4C): it lies where the red band crosses the middle.
    if (shotCamera3D(v)) {
        if (QPointF target; !(mods & Qt::AltModifier) && shotCameraTargetAt(v, &target)
            && QLineF(target, p).length() <= kCamTargetGrab)
            return kCamTarget;
        if (const int ring = camera3DRingHit(p, mods); ring >= 0)
            return ring;
    }
    if (quad.containsPoint(p, Qt::OddEvenFill))
        return 0;
    for (int i = 0; i < 4; ++i)
        if (QLineF(h.at(i), p).length() <= kCamRotateZone)
            return 5 + i;
    return -1;
}

namespace {
// The UI skill's section 14 (defined below, with the Move tool's boxes).
double cornerOutOnScreen(const QPolygonF &box, int corner);
Qt::CursorShape cornerArrowOnScreen(const QPolygonF &box, int corner);
} // namespace

// THE POINTER OVER THE SHOT CAMERA'S FRAME (the user's word of 2026-12-04, group animation's first round; the UI skill's
// section 14, as the Move tool's boxes): a corner's two-headed arrow along that corner's diagonal as it sits ON SCREEN,
// and outside a corner the curved turning arrow bent round where that corner points - the view turned or flipped and the
// frame rolled, all in (the frame's quad is in widget px). Until then the frame took the quarter of the frame its corner
// sat in: "\" or "/" whatever the turn, and one of four curved arrows. The frame has no side handles. The window gets the
// cursor too (syncWindowCursor: the pen makes no Enter).
void DrawingCanvas::shotCameraUpdateCursor(int hit)
{
    if (m_panning || m_spaceHeld || m_rotateHeld || m_rotating)
        return;
    if (hit >= kCamPathKey) { // a key's point in Top View (round 4D), and the rest of 4D2: any way across the floor
        setCursor(Qt::SizeAllCursor);
        syncWindowCursor();
        return;
    }
    if (hit < 0 || hit >= kCamPan) { // (a 3D scene's rings: the tool's own pointer, as over the 3C gizmo's)
        setCursor(toolCursor());
        syncWindowCursor();
        return;
    }
    if (hit == 0) {
        setCursor(Qt::SizeAllCursor);
        syncWindowCursor();
        return;
    }
    const QPolygonF quad =
        shotCameraWidgetQuad(shotCameraShownState(shotCameraView()));
    if (quad.size() < 4)
        return;
    if (hit <= 4)
        setCursor(cornerArrowOnScreen(quad, (hit - 1) % 4));
    else
        setCursor(turnCursorTowards(cornerOutOnScreen(quad, (hit - 5) % 4)));
    syncWindowCursor();
}

shotcam::CameraState DrawingCanvas::shotCameraDragState(const QPointF &widgetPos,
                                                        bool shift, int *stoppedBy) const
{
    if (stoppedBy)
        *stoppedBy = -1;
    if (m_camDrag >= kCamPathKey && m_camDrag != kCamSelf) // a key's point in Top View (round 4D) moves that key, a card
        return m_camStart;                                 // or a model itself (4D2) - not the framing at the playhead
    if (m_camStart.view3D && shotcam::hasDraw3D()) // a 3D scene (round 4B): the camera moves, the frame holds still
        return shotCamera3DDragState(widgetPos, shift, stoppedBy);
    shotcam::CameraState s = m_camStart;
    const QPointF cp = toCanvasF(widgetPos); // back through the view
    const QPointF c(m_camStart.cx, m_camStart.cy);
    if (m_camDrag == 0) {
        s.cx += cp.x() - m_camPressCanvas.x();
        s.cy += cp.y() - m_camPressCanvas.y();
    } else if (m_camDrag >= 1 && m_camDrag <= 4) {
        // Scale about the centre: the frame's corner follows the pointer.
        const double d0 = QLineF(c, m_camPressCanvas).length();
        const double d1 = QLineF(c, cp).length();
        if (d0 > 1e-6 && d1 > 1e-6)
            s.zoom = m_camStart.zoom * d0 / d1;
    } else if (m_camDrag >= 5) {
        const double a0 = std::atan2(m_camPressCanvas.y() - c.y(),
                                     m_camPressCanvas.x() - c.x());
        const double a1 = std::atan2(cp.y() - c.y(), cp.x() - c.x());
        double r = m_camStart.rotation + qRadiansToDegrees(a1 - a0);
        if (shift)
            r = std::round(r / 15.0) * 15.0;
        s.rotation = shotcam::normalisedAngle(r);
    }
    // Stay inside with depth (Phase 2C): the layers that reach an edge hold
    // the frame in too; with none it is 2A's clamp exactly.
    return shotCameraView().stayInside ? shotcam::clampInside(s, stage(), m_camEdges, stoppedBy)
                                       : shotcam::clampZoom(s);
}

QString DrawingCanvas::shotCameraEdgeText() const
{
    if (m_camDrag != 0 || m_camStoppedBy < 0 || m_camStoppedBy >= m_camEdges.size())
        return QString();
    return QStringLiteral("Edge of ") + QChar(0x2018) + m_camEdges.at(m_camStoppedBy).name
        + QChar(0x2019);
}

bool DrawingCanvas::shotCameraSoft(const ShotCameraView &v,
                                   const shotcam::CameraState &s, QString *text) const
{
    // (A 3D scene's: the drawing shown the most times its own size, posed where the playhead is - round 4C2.)
    return m_panel && shotcam::shotSoft(*m_panel, s, s.view3D ? motionView().at : 0.0, v.sharpLimit, text);
}

namespace {
QString degreesText(double degrees); // "-15°" (with the 3D gizmo's code, below)
} // namespace

QString DrawingCanvas::shotCameraChipText(const ShotCameraView &v,
                                          const shotcam::CameraState &s) const
{
    const QString dot = QStringLiteral("  ") + QChar(0x00B7) + QStringLiteral("  ");
    // A 3D SCENE (round 4B; Figma C4-1 section 7): "SHOT CAMERA · 3D · ANIMATE ON · pan -15°, tilt -5°, roll 0°, lens
    // 35 mm · key at ..." - its aim, roll and lens in place of DEPTH, and the cards it has passed as today.
    const bool threeD = s.view3D != nullptr;
    QString t = QStringLiteral("SHOT CAMERA") + (threeD ? dot + QStringLiteral("3D") : QString()) + dot
        + (v.animate ? QStringLiteral("ANIMATE ON") : QStringLiteral("ANIMATE OFF"));
    if (threeD) {
        const shotcam::CameraState3D &c = s.view3D->camera;
        const double mm = std::round(c.lens * 10.0) / 10.0;
        t += dot
            + QStringLiteral("pan %1, tilt %2, roll %3, lens %4 mm")
                  .arg(degreesText(c.pan), degreesText(c.tilt), degreesText(c.roll),
                       mm == std::round(mm) ? QString::number(qRound(mm)) : QString::number(mm, 'f', 1));
        if (c.hasTarget && c.targetKind != shotcam::TargetKind::Between) // (on the way between two: neither yet)
            t += dot + QStringLiteral("looks at ") + shotcam::targetText(c);
        if (m_panel) {
            const QString passed = shotcam::passedText(shotcam::passedCards(*m_panel, c, s.view3D->world, motionView().at));
            if (!passed.isEmpty())
                t += dot + passed;
        }
    } else {
        // The panel has a layer off the picture plane (Phase 2B, Q4)...
        if (m_panel && m_panel->hasDepth())
            t += dot + QStringLiteral("DEPTH");
        // ...and the layers the camera has passed (Phase 2C, D10 / Q1).
        if (m_panel) {
            const QString passed = shotcam::passedText(shotcam::passedLayers(*m_panel, s));
            if (!passed.isEmpty())
                t += dot + passed;
        }
    }
    // With Animate on the frame a drag writes is always named; past the
    // sharp limit "Soft" is ADDED after it (the user's rule, 2026-10-26: the
    // key's frame stays visible when the frame is soft), amber.
    if (v.animate)
        t += dot + (v.keyAtPlayhead ? QStringLiteral("key at ")
                                    : QStringLiteral("new key at "))
            + v.timecode;
    // In a 3D scene it names the softest drawing: "Soft 1.40x 'Hero'" (round 4C2; Figma C4-4 section 4).
    QString softText;
    if (shotCameraSoft(v, s, &softText))
        t += dot + softText;
    return t;
}

void DrawingCanvas::shotCameraPress(const QPointF &widgetPos, Qt::KeyboardModifiers mods)
{
    const ShotCameraView v = shotCameraView();
    if (!v.valid)
        return;
    // EXPLORE VIEW only looks: its press goes round the set and never comes here. TOP VIEW (round 4D): a key's point is
    // taken - whatever Animate says, as it is that key and no other - unless the CAMERA track is locked. And the camera
    // itself, as a drag in its own view; a card or a 3D model, unless its layer or its folder is locked (round 4D2).
    if (const SetView on = setViewNow(v); on != SetView::Camera) {
        if (on != SetView::Top)
            return;
        const CameraPathView way = cameraPathView();
        const PlanHit hit = planHitAt(widgetPos, v, way);
        if (hit.kind < 0)
            return;
        // A CARD OR A 3D MODEL PRESSED IS CHOSEN (round 4E1b; Figma C4-7 as answered): the page selects its layer in the
        // Layers panel before anything is taken - a locked one too, whose press is its click as it is never dragged; with
        // Ctrl it is added to the selection or taken out of it, and nothing is dragged. The camera, a key's point and the
        // floor leave the selection as it is.
        if ((hit.kind == kCamCard || hit.kind == kCamModel) && hit.layer >= 0) {
            const QString id = m_panel->layers.at(hit.layer).id;
            emit setThingPressed(id, mods);
            if (!m_panel || hit.layer >= m_panel->layers.size() || m_panel->layers.at(hit.layer).id != id)
                return; // (the page changed the layers: nothing more of this press)
            if (mods & Qt::ControlModifier)
                return;
            if (hit.refused)
                emit setThingClicked(id);
        }
        if (hit.kind == kCamPathKey ? way.locked : hit.refused) {
            if (hit.layer < 0) {
                emit shotCameraEditRefused();
            } else {
                const Layer &layer = m_panel->layers.at(hit.layer);
                const Layer *folder = layer.locked ? nullptr : m_panel->groupOf(layer);
                emit editRefused((folder ? folder->name : layer.name) + QStringLiteral(" is locked"), mapToGlobal(widgetPos));
            }
            return;
        }
        m_setMove = SetMove();
        m_setMove.kind = hit.kind;
        m_setPress = planPlace(widgetPos);
        m_setPlace = hit.place;
        m_setWay = way;
        m_setWas.clear();
        m_setLayer.reset();
        m_setName.clear();
        if (hit.kind == kCamPathKey) {
            m_pathKey = m_setMove.key = way.path.keys.at(hit.point);
            m_pathFrom = m_pathLive = m_setMove.place = way.path.places.at(hit.point);
        } else if (hit.layer >= 0) {
            const Layer &layer = m_panel->layers.at(hit.layer);
            const MotionView motion = motionView();
            const double at = motion.valid ? motion.at : 0.0;
            m_setLayer = std::make_shared<Layer>(layer);
            m_setMove.layer = layer.id;
            m_setName = layer.name;
            m_setDepth = m_setMove.depth = m_panel->depthInSet(layer, at);
            shotcam::Vec3 corners[8], left, right;
            if (hit.kind == kCamCard && shotcam::cardEnds(*m_panel, layer, at, v.state.view3D->world, &left, &right))
                m_setWas = {left, right};
            else if (hit.kind == kCamModel && shotcam::modelBox(*m_panel, layer, at, v.state.view3D->world, corners))
                m_setWas = QVector<shotcam::Vec3>(corners, corners + 8);
        }
        m_camStart = m_camLive = v.state;
        m_camShift = false;
        m_camEdges = hit.kind == kCamSelf && v.stayInside ? shotcam::depthEdges(*m_panel) : QVector<shotcam::DepthEdge>();
        m_camStoppedBy = -1;
        m_camPressCanvas = toCanvasF(widgetPos);
        m_camPressWidget = m_camPointer = widgetPos;
        m_camDrag = hit.kind;
        update();
        queueNoteBarSync();
        return;
    }
    if (m_camPicking && shotCamera3D(v)) { // Look At (round 4C): what is there, anywhere on the picture; nothing is dragged
        emit shotCameraLookAtPicked(fromFrameCentre(widgetPos));
        return;
    }
    const int hit = shotCameraHitTest(widgetPos, mods);
    if (hit < 0)
        return; // outside the frame and its zones: nothing
    if (!v.editable) {
        emit shotCameraEditRefused();
        return;
    }
    m_camDrag = hit;
    m_camStart = v.state;
    m_camLive = v.state;
    m_camShift = false;
    m_camEdges = (v.stayInside && m_panel) ? shotcam::depthEdges(*m_panel)
                                           : QVector<shotcam::DepthEdge>();
    m_camStoppedBy = -1;
    m_camPressCanvas = toCanvasF(widgetPos);
    m_camPressWidget = widgetPos;
    m_camPointer = widgetPos;
    // A 3D scene's blue circle (round 4B): where round it the pointer went down (counter-clockwise from the right, as
    // the 3C gizmo's), so the picture turns by the angle it goes round.
    m_camRollRaw = 0.0;
    const QPointF c = stage().frameCentre();
    m_camRollLast = std::atan2(-(m_camPressCanvas.y() - c.y()), m_camPressCanvas.x() - c.x());
    update();
    queueNoteBarSync();
}

void DrawingCanvas::shotCameraMove(const QPointF &widgetPos,
                                   Qt::MouseButtons buttons,
                                   Qt::KeyboardModifiers mods)
{
    if (m_camDrag >= 0) {
        // A MOVE WITH NO BUTTON WHILE THE DRAG IS OPEN: Windows sends the window under its own pointer a move when
        // windows change round it, with the buttons as Windows knows them - and a pen is not Windows' mouse (the
        // Move tool's boxes, gate UT2R). It is not the release: the drag and its arrow stay until the release, the
        // pointer leaving the canvas's grab, the keyboard leaving or another tool (each lands the drag). Until
        // 2026-12-04 it ended the drag there and then ("the release went elsewhere").
        if (!(buttons & Qt::LeftButton))
            return;
        m_camShift = mods & Qt::ShiftModifier;
        m_camPointer = widgetPos;
        if (m_camDrag >= kCamPathKey) { // a drag in Top View (rounds 4D and 4D2): across the floor, its height kept
            setDragTo(widgetPos);
            return;
        }
        if (m_camDrag == kCamRoll) { // how far round the blue circle, whatever the turns
            const QPointF p = toCanvasF(widgetPos), c = stage().frameCentre();
            const double at = std::atan2(-(p.y() - c.y()), p.x() - c.x());
            m_camRollRaw += std::remainder(at - m_camRollLast, 2.0 * M_PI);
            m_camRollLast = at;
        }
        m_camLive = shotCameraDragState(widgetPos, m_camShift, &m_camStoppedBy);
        // A TURNING DRAG: the curved arrow follows the corner it took round as the frame rolls. A corner's arrow
        // and the body's stay as they were at the press.
        if (m_camDrag >= 5 && m_camDrag <= 8) { // (a 3D scene's rings keep the tool's pointer)
            const QPolygonF quad = shotCameraWidgetQuad(m_camLive);
            if (quad.size() >= 4) {
                setCursor(turnCursorTowards(cornerOutOnScreen(quad, (m_camDrag - 5) % 4)));
                syncWindowCursor();
            }
        }
        update();
        return;
    }
    if (setViewNow(shotCameraView()) == SetView::Top) {
        setHoverAt(widgetPos);
        return;
    }
    const int hit = m_camPicking ? -1 : shotCameraHitTest(widgetPos); // (Look At picks anywhere: no handle is offered)
    if (hit != m_camHover || m_pathHover >= 0) {
        m_camHover = hit;
        m_pathHover = -1;
        update();
    }
    shotCameraUpdateCursor(hit);
}

void DrawingCanvas::shotCameraFinishDrag()
{
    if (m_camDrag < 0)
        return;
    if (m_camDrag >= kCamPathKey) { // let go in Top View: a key's point - the camera stands there at that key (round 4D)
        const SetMove move = m_setMove; // ...or the camera, a card or a 3D model (round 4D2)
        const bool point = move.kind == kCamPathKey && move.place != m_pathFrom;
        const bool camera = move.kind == kCamSelf && m_camPointer != m_camPressWidget && move.camera.view3D
            && m_camLive != m_camStart;
        // A card or a model let go where it was pressed, nothing moved: a click (round 4E1b) - that layer alone.
        const bool clicked = (move.kind == kCamCard || move.kind == kCamModel) && !move.moved()
            && QLineF(m_camPointer, m_camPressWidget).length() < 3.0;
        setDragOver();
        if (point)
            emit cameraPathKeyMoved(move.key, move.place);
        else if (camera)
            emit shotCameraEditRequested(move.camera, ShotCameraMove);
        else if (move.moved())
            emit setThingMoved(move);
        else if (clicked)
            emit setThingClicked(move.layer);
        return;
    }
    if (m_camDrag == kCamTarget) { // the target's ring let go: the camera looks at what is there (round 4C)
        const QPointF at = m_camPointer;
        const bool dragged = QLineF(at, m_camPressWidget).length() >= 3.0;
        m_camDrag = -1;
        queueNoteBarSync();
        update();
        if (dragged)
            emit shotCameraLookAtPicked(fromFrameCentre(at));
        return;
    }
    const int kind = m_camDrag == 0 ? ShotCameraMove
        : (m_camDrag <= 4 ? ShotCameraZoom : (m_camDrag >= kCamPan ? ShotCameraTurn : ShotCameraRotate));
    queueNoteBarSync(); // a ring's note gives way to the tool's own
    const bool moved = m_camPointer != m_camPressWidget;
    const shotcam::CameraState state = m_camLive;
    const shotcam::CameraState start = m_camStart;
    m_camDrag = -1;
    update();
    if (moved && state != start)
        emit shotCameraEditRequested(state, kind);
}

// The safe-area guides INSIDE THE CAMERA'S FRAME: the same 5 % / 10 %
// insets, colours and labels as the canvas guides, in the frame's own
// (turned) space. Canvas space, through T, like the canvas guides.
void DrawingCanvas::paintShotCameraGuides(QPainter &painter, const shotcam::Stage &stage,
                                          const shotcam::CameraState &s)
{
    // (`px`: the line in screen pixels; 1 is the hairline these guides always had.)
    auto cosmetic = [](const QColor &c, int px = 1) {
        QPen p(c, px <= 1 ? 0.0 : qreal(px));
        p.setCosmetic(true);
        return p;
    };
    const double fw = stage.frame.width() / s.zoom;
    const double fh = stage.frame.height() / s.zoom;
    const QRectF frame(-fw / 2.0, -fh / 2.0, fw, fh);
    painter.save();
    painter.translate(s.cx, s.cy);
    painter.rotate(s.rotation);
    painter.setBrush(Qt::NoBrush);
    QFont f = font();
    f.setPointSize(7);
    painter.setFont(f);
    if (m_safeArea) {
        const QRectF r = frame.adjusted(fw * 0.05, fh * 0.05, -fw * 0.05, -fh * 0.05);
        painter.setPen(cosmetic(QColor(0xf5, 0xa6, 0x23, m_actionSafeMaskPct * 255 / 100), m_actionSafeLinePx));
        painter.drawRect(r);
        painter.setPen(cosmetic(QColor(0xf5, 0xa6, 0x23, m_actionSafeMaskPct * 255 / 100)));
        painter.drawText(r.adjusted(4, 2, -4, -2), Qt::AlignTop | Qt::AlignLeft,
                         QStringLiteral("ACTION SAFE"));
    }
    if (m_titleSafe) {
        const QRectF r = frame.adjusted(fw * 0.10, fh * 0.10, -fw * 0.10, -fh * 0.10);
        painter.setPen(cosmetic(QColor(0x4d, 0x9f, 0xff, m_titleSafeMaskPct * 255 / 100), m_titleSafeLinePx));
        painter.drawRect(r);
        painter.setPen(cosmetic(QColor(0x4d, 0x9f, 0xff, m_titleSafeMaskPct * 255 / 100)));
        painter.drawText(r.adjusted(4, 2, -4, -2), Qt::AlignTop | Qt::AlignLeft,
                         QStringLiteral("TITLE SAFE"));
    }
    painter.restore();
}

// Widget space, after the canvas: the frame, its handles and chips.
void DrawingCanvas::paintShotCamera(QPainter &painter)
{
    m_cam3DRingsPainted = false;
    const ShotCameraView v = shotCameraView();
    if (m_stageMode) {
        paintStageMode(painter, v);
        return;
    }
    if (!v.valid)
        return;
    const bool tool = m_tool == Camera;
    // With a stage margin (Phase 2A) the shot is never the whole canvas, so
    // every tool shows it; without one, outside the tool only when there
    // are keys.
    const bool margin = stage().hasMargin();
    // (Round 4E2b, the user's answer 1 to C4-8: drawing through the camera in a 2D scene shows the camera's frame, as the
    // Camera tool does - shotCameraFrameShown. Until then: `if (!tool && !v.sceneHasKeys && !margin)`.)
    const bool through2D = !tool && !v.state.view3D && drawsThroughCamera();
    if (!tool && !v.sceneHasKeys && !margin && !through2D)
        return;
    const shotcam::CameraState s = shotCameraShownState(v);
    const bool soft = shotCameraSoft(v, s);
    const QColor accent = soft ? kCamSoft : kCamAccent;
    const QPolygonF quad = shotCameraWidgetQuad(s);
    if (quad.size() < 4)
        return;

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath inside;
    inside.addPolygon(quad);
    inside.closeSubpath();
    if (tool) {
        QPainterPath outside;
        outside.addRect(QRectF(rect()));
        painter.fillPath(outside.subtracted(inside), QColor(0, 0, 0, 102)); // 40 %
        const int hover = m_camDrag >= 0 ? m_camDrag : m_camHover;
        if (hover == 0) {
            QColor tint = accent;
            tint.setAlpha(26); // 10 %
            painter.fillPath(inside, tint);
        }
    } else if (const QPainterPath veil = drawingToolVeil(v); !veil.isEmpty()) {
        // A drawing tool: the stage margin under a light veil (drawingToolVeil) - fixed to
        // the stage, wherever the camera is.
        painter.fillPath(veil, shotcam::kStageVeil);
    }
    // A DRAWING TOOL (the user's point 3, 2026-11-21) shows the camera's frame - its purple
    // or amber line - and its move arrows only with View > Drawing Overlays > Camera Frame;
    // they are the Camera tool's. Switching tools changes nothing of the camera itself.
    const bool frameShown = shotCameraFrameShown(v);
    // THE ORIGINAL CANVAS BORDER (2026-11-06, Figma CAM-1 option A): the
    // base framing, fixed to the stage, 1 px dashed 4 / 3 in white at 55 %,
    // over the dim and the veil - where every move starts from. A drawing tool's is View >
    // Drawing Overlays > Stage Border (shotCameraBorderQuad).
    const QPolygonF base = shotCameraBorderQuad(v, quad);
    if (base.size() == 4) {
        QPen dashed(QColor(255, 255, 255, 140), 1.0, Qt::CustomDashLine);
        dashed.setDashPattern({4.0, 3.0});
        dashed.setJoinStyle(Qt::MiterJoin);
        painter.setPen(dashed);
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(base);
    }
    // 1 px with a drawing tool in a margin project (Q5): never the Camera
    // tool's 1.5 px frame with handles.
    if (frameShown) {
        QPen outline(accent, (!tool && margin) ? 1.0 : 1.5);
        outline.setJoinStyle(Qt::MiterJoin);
        painter.setPen(outline);
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(quad);
    }

    // A QUICK MOVE under the pointer (Phase 1D): START solid, END dashed,
    // and an arrow from centre to centre when the frame travels.
    if (v.previewValid) {
        // (In a 3D scene, round 4C: the two cameras' frames as the canvas's camera sees them in the set - the part of
        // each that is in front of it.)
        QPointF ca, cb;
        bool seenA = false, seenB = false;
        const QPolygonF a = shotCameraPreviewQuad(v, v.previewStart, &ca, &seenA);
        const QPolygonF b = shotCameraPreviewQuad(v, v.previewEnd, &cb, &seenB);
        const bool in3D = shotCamera3D(v);
        if (in3D || (a.size() == 4 && b.size() == 4)) {
            QPen solid(kCamAccent, 2.0);
            solid.setJoinStyle(in3D ? Qt::BevelJoin : Qt::MiterJoin); // (seen edge on, a mitre would run far out)
            painter.setPen(solid);
            if (a.size() >= 3)
                painter.drawPolygon(a);
            QPen dashed(kCamAccent, 2.0, Qt::CustomDashLine);
            dashed.setDashPattern({3.0, 2.0});
            dashed.setJoinStyle(in3D ? Qt::BevelJoin : Qt::MiterJoin);
            painter.setPen(dashed);
            if (b.size() >= 3)
                painter.drawPolygon(b);
            const QPointF d = cb - ca;
            const double len = std::hypot(d.x(), d.y());
            if (seenA && seenB && len > 12.0) {
                const QPointF u = d / len, n(-u.y(), u.x());
                painter.setPen(QPen(kCamAccent, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter.drawLine(ca, cb);
                painter.drawLine(cb, cb - u * 8.0 + n * 5.0);
                painter.drawLine(cb, cb - u * 8.0 - n * 5.0);
            }
        }
    }

    // THE MOVEMENT GLYPHS (2026-11-06, Figma CAM-2): what the segment at the
    // playhead does, on the frame - or, while a Quick Move is hovered, what
    // it would do, on its END.
    {
        // View > Camera Move Arrows (batch C, the user's choice): off by default. A hovered
        // Quick Move's, on its END, shows a move not yet made and stays.
        bool onEnd = false;
        const shotcam::Motion motion = shotCameraGlyphMotion(v, &onEnd);
        // (Not in a 3D scene with the Camera tool, round 4B: the frame holds still - the 2D glyphs would say the
        // wrong move.)
        if (!m_glyphsHiddenForTest && !shotCamera3D(v) && (m_moveArrowsShown || onEnd))
            paintMotionGlyphs(painter, onEnd ? shotCameraWidgetQuad(v.previewEnd) : quad, motion,
                              tool || onEnd);
    }

    if (tool) {
        const QPointF c = (quad.at(0) + quad.at(2)) / 2.0;
        // (What a 3D camera looks at is drawn there with its own cross, round 4C: not one over the other.)
        QPointF target;
        const bool targetShown = shotCamera3D(v) && shotCameraTargetAt(v, &target);
        if (!targetShown || QLineF(target, c).length() > kCamTargetRing) {
            painter.setPen(QPen(accent, 1.0));
            painter.drawLine(c - QPointF(4.5, 0), c + QPointF(4.5, 0));
            painter.drawLine(c - QPointF(0, 4.5), c + QPointF(0, 4.5));
        }

        const QVector<QPointF> h = shotCameraHandles(quad);
        const int active = (m_camDrag >= 1 && m_camDrag <= 4) ? m_camDrag - 1 : -1;
        for (int i = 0; i < h.size(); ++i) {
            QRectF r(0, 0, kCamHandle, kCamHandle);
            r.moveCenter(h.at(i));
            painter.setPen(QPen(accent, 1.0));
            painter.setBrush(i == active ? accent : QColor(Qt::white));
            painter.drawRect(r);
        }
        const int ringAt = m_camDrag >= 5 && m_camDrag <= 8 ? m_camDrag - 5
            : (m_camDrag < 0 && m_camHover >= 5 && m_camHover <= 8 ? m_camHover - 5 : -1);
        if (ringAt >= 0 && ringAt < h.size()) {
            QPen ring(accent, 1.0);
            ring.setStyle(Qt::DashLine);
            painter.setPen(ring);
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(h.at(ringAt), kCamRotateZone, kCamRotateZone);
        }

        // A 3D SCENE (round 4B): the gizmo's rings round the held frame's centre (hidden while the frame's own handles
        // are dragged), and the readout of the number that is changing.
        const bool threeD = shotCamera3D(v);
        if (threeD && (m_camDrag < 0 || m_camDrag >= kCamPan))
            paintCamera3DRings(painter, s);
        if (targetShown) // what it looks at (round 4C)
            paintCamera3DTarget(painter, target);
        painter.setFont(camChipFont(font()));
        const QFontMetricsF fm(painter.font());
        if (threeD) {
            if (const QString t = shotCamera3DReadout(); !t.isEmpty()) {
                const double w = qCeil(fm.horizontalAdvance(t) + 20.0);
                QRectF r(m_camPointer + QPointF(14, 10), QSizeF(w, 24));
                r.moveLeft(qBound(4.0, r.left(), width() - w - 4.0));
                r.moveTop(qBound(4.0, r.top(), height() - 28.0));
                paintCamChip(painter, r, t, QColor(0x16, 0x16, 0x16), QColor(0x2a, 0x2a, 0x2a),
                             QColor(0xdd, 0xdd, 0xdd), false);
            }
        } else if (m_camDrag >= 1) {
            // The drag chip, at the pointer: the zoom or the angle.
            QString t = m_camDrag <= 4
                ? QString::number(s.zoom, 'f', 2) + QChar(0x00D7)
                : QString::number(s.rotation, 'f', 1) + QChar(0x00B0);
            if (soft && m_camDrag <= 4) // "Soft" names the zoom; a turn shows its angle
                t = QStringLiteral("Soft ") + t;
            const double w = qCeil(fm.horizontalAdvance(t) + 20.0);
            QRectF r(m_camPointer + QPointF(14, 10), QSizeF(w, 24));
            r.moveLeft(qBound(4.0, r.left(), width() - w - 4.0));
            r.moveTop(qBound(4.0, r.top(), height() - 28.0));
            if (soft)
                paintCamChip(painter, r, t, kCamSoft, QColor(), QColor(0x1c, 0x1e, 0x25), false);
            else
                paintCamChip(painter, r, t, QColor(0x16, 0x16, 0x16),
                             QColor(0x2a, 0x2a, 0x2a), QColor(0xdd, 0xdd, 0xdd), false);
        } else if (const QString edge = shotCameraEdgeText(); !edge.isEmpty()) {
            // A frame drag a depth layer holds in (Phase 2C, Q3): which one.
            const double w = qCeil(fm.horizontalAdvance(edge) + 20.0);
            QRectF r(m_camPointer + QPointF(14, 10), QSizeF(w, 24));
            r.moveLeft(qBound(4.0, r.left(), width() - w - 4.0));
            r.moveTop(qBound(4.0, r.top(), height() - 28.0));
            paintCamChip(painter, r, edge, QColor(0x16, 0x16, 0x16), QColor(0x2a, 0x2a, 0x2a),
                         QColor(0xdd, 0xdd, 0xdd), false);
        }
        // The mode chip ("SHOT CAMERA - ANIMATE ON - ...") and, with a drawing tool,
        // "Drawing view - ..." are said in the status bar since batch I-1b round 1
        // (toolNoteText): nothing is drawn over the art.
    }
    painter.restore();
}

QString DrawingCanvas::drawingViewChipText() const
{
    // With the Move tool on a depth layer the chip names the dashed outline (B2).
    QPolygonF quad;
    double depth = 1.0;
    QString name;
    if (depthOutline(&quad, &depth, &name))
        return QStringLiteral("Drawing view  ") + QChar(0x00B7) + QStringLiteral("  dashed: ") + name
            + QStringLiteral(" in the shot");
    // LAYER MOTION (batch I-1): a panel with a layer that moves - its motion is not on the
    // Drawing view either (a stroke lands where the pen is), and the chip says where it is.
    const ShotCameraView v = shotCameraView();
    const bool depthToo = v.valid && m_panel && shotcam::layeredShot(*m_panel, shotCameraShownState(v), stage());
    if (m_panel && m_panel->hasMotion())
        return QStringLiteral("Drawing view  ") + QChar(0x00B7)
            + (depthToo ? QStringLiteral("  depth shows with the Camera tool, motion with the Move tool on an "
                                      "animated layer")
                     : QStringLiteral("  motion shows with the Move tool on an animated layer"));
    return QStringLiteral("Drawing view  ") + QChar(0x00B7)
        + QStringLiteral("  depth shows with the Camera tool");
}

// DEPTH WHILE MOVING (batch B2, 2026-11-11; Figma B-1; the user's note 1.7, cause 1,
// and Q-B3). The Move tool shows every layer as drawn, so a stroke lands where the pen
// is - and art lined up with the frame there lands elsewhere in the shot when its
// layer has depth. With the box up on such a layer, the box is drawn once more, dashed,
// where the shot at the playhead puts it (the one placement, layerToStage); it follows
// the box while it moves, scales or turns. Lifted rows of different depths show none.
bool DrawingCanvas::depthOutline(QPolygonF *quad, double *depth, QString *name) const
{
    // View > Drawing Overlays > Depth Outline (the user's point 3, 2026-11-21): off by
    // default - no box, no tag, and the chip keeps its plain wording.
    if (!m_drawingOverlays[OverlayDepthOutline])
        return false;
    if (m_tool != Move || !m_xformActive || !m_panel || m_xformLayerIds.isEmpty() || m_quad.size() != 4)
        return false;
    const ShotCameraView v = shotCameraView();
    if (!v.valid)
        return false;
    double a = -1.0;
    QString which;
    for (const QString &id : m_xformLayerIds)
        for (const Layer &layer : m_panel->layers)
            if (layer.id == id) {
                const MotionView mv = motionView();
                const double here = mv.inSet ? m_panel->depthInSet(layer, mv.at) : m_panel->effectiveParallax(layer);
                if (a < 0.0) {
                    a = here;
                    which = layer.name;
                } else if (here != a) {
                    return false;
                }
            }
    if (a < 0.0 || a == 1.0)
        return false;
    if (m_xformLayerIds.size() > 1)
        if (const Layer *active = m_panel->activeLayer())
            which = active->name; // a folder: its own name
    const shotcam::CameraState state = shotCameraShownState(v);
    if (!shotcam::layerShown(a, state))
        return false; // the camera has passed it: not in the shot
    *quad = shotcam::layerToStage(a, state, stage()).map(m_quad);
    *depth = a;
    *name = which;
    return true;
}

// --- LAYER MOTION (batch I-1, 2026-11-24; Figma I-1 693:755) ------------------------------
// See setMotionProvider in the header. The pose box is the layer's drawn art posed at the
// playhead; nothing of the layer's pixels changes - the page writes a key.

void DrawingCanvas::setMotionProvider(std::function<MotionView()> provider)
{
    m_motionProvider = std::move(provider);
    update();
}

QPointF DrawingCanvas::artCentreOf(const Layer &layer) const
{
    // A folder (round GA-a; GA-1 section 4): the centre of its layers' art, as they are drawn at the playhead.
    if (m_panel && isGroupLayer(layer)) {
        const QRectF art = folderArt(layer);
        return art.isEmpty() ? QPointF(stage().frameCentre()) : art.center();
    }
    const QRect art = m_panel ? layerArtBounds(layer) : QRect();
    return art.isEmpty() ? QPointF(stage().frameCentre()) : QRectF(art).center();
}

QRect DrawingCanvas::artBoundsOf(const Layer &layer) const
{
    return m_panel && !isGroupLayer(layer) ? cachedArtBounds(layer) : QRect();
}

QRect DrawingCanvas::cachedArtBounds(const Layer &layer) const
{
    const QPoint at = m_panel ? m_panel->frameAt() : QPoint();
    const qint64 key = layer.contentKey() ^ (qint64(at.x()) << 40) ^ (qint64(at.y()) << 24);
    const auto it = m_artBoundsCache.constFind(layer.id);
    if (it != m_artBoundsCache.constEnd() && it->first == key)
        return it->second;
    if (m_artBoundsCache.size() > 512)
        m_artBoundsCache.clear();
    const QRect art = layerArtBounds(layer);
    m_artBoundsCache.insert(layer.id, qMakePair(key, art));
    return art;
}

QRectF DrawingCanvas::folderArt(const Layer &folder) const
{
    QRectF art;
    if (!m_panel)
        return art;
    const MotionView mv = motionView();
    const double at = mv.valid ? mv.at : 0.0;
    for (const Layer &layer : m_panel->layers) {
        if (layer.groupId != folder.id || isGroupLayer(layer) || !m_panel->layerDrawn(layer))
            continue;
        const QRect own = cachedArtBounds(layer);
        if (own.isEmpty())
            continue;
        const QRectF posed = m_panel->ownMotionAt(layer, at, mv.inSet).mapRect(QRectF(own));
        art = art.isEmpty() ? posed : art.united(posed);
    }
    return art;
}

QTransform DrawingCanvas::poseParent() const
{
    const Layer *layer = poseLayer();
    if (!layer || isGroupLayer(*layer))
        return QTransform();
    const MotionView mv = motionView();
    return m_panel->folderMotionAt(*layer, mv.valid ? mv.at : 0.0, mv.inSet);
}

QTransform DrawingCanvas::poseMotion() const
{
    return layerPoseTransform(posePivot(), poseNow()) * poseParent();
}

const Layer *DrawingCanvas::poseLayer() const
{
    if (m_tool != Move || m_stageMode || !m_panel)
        return nullptr;
    // AN ANIMATED GROUP (round GA-a; GA-1 section 6): the folder itself - its box goes round its layers' art
    // and a drag makes the group's key. Locked or hidden: nothing, as a layer.
    if (const Layer *active = m_panel->activeLayer(); active && isGroupLayer(*active)) {
        if (!active->animate || active->locked || !active->visible)
            return nullptr;
        return motionView().valid ? active : nullptr;
    }
    const Layer *layer = usableActiveLayer(); // a 3D layer too: its keys move its picture (round 3B)
    if (!layer || !layer->animate || isGroupLayer(*layer) || layer->type == QLatin1String("background")
        || layer->image.isNull())
        return nullptr;
    return motionView().valid ? layer : nullptr;
}

bool DrawingCanvas::poseMode() const
{
    return poseLayer() != nullptr;
}

shotcam::LayerPose DrawingCanvas::poseNow() const
{
    const Layer *layer = poseLayer();
    if (!layer)
        return shotcam::LayerPose();
    // (Not while the cross is dragged - round GA-b, reworked: the art stays still, so its pose is the keys'.)
    if (m_poseDrag != PoseNone && m_poseDrag != PosePivot)
        return m_poseLive;
    const MotionView mv = motionView();
    return m_panel->layerPoseAt(*layer, mv.at, mv.inSet);
}

QPointF DrawingCanvas::posePivot() const
{
    const Layer *layer = poseLayer();
    if (!layer)
        return QPointF();
    // Its pivot (the motion centre: the in-betweens turn and size about it) once it has a key; before, the centre of
    // its art as it is now - the pivot the first key gives it (the user's answer 2). The cross Pivot Point moves is
    // another point, the posing pivot (round GA-b, reworked: posingPivot) - this one never moves with it.
    return layer->keys.isEmpty() ? artCentreOf(*layer) : m_panel->pivotOnStage(*layer);
}

// THE POSING PIVOT BY HAND (group animation round GA-b; Figma GA-2 814:757, the user's answers 1, 2 and 4, reworked
// 2026-12-05 with their decisions a to h).
bool DrawingCanvas::posePivotOn() const
{
    const Layer *layer = poseLayer();
    // Not on a 3D layer: its 3D bar stands in the Move bar's place (round 3C), so no Pivot Point reaches it.
    return layer && m_xformUiMode == XformPivot && !layer->keys.isEmpty() && !layer->is3D();
}

QPointF DrawingCanvas::posingPivot() const
{
    const Layer *layer = poseLayer();
    if (!layer)
        return QPointF();
    if (m_poseDrag == PosePivot) // dragged by hand: where the pen has it
        return m_pivotLive;
    return layer->keys.isEmpty() ? posePivot() : m_panel->posingPivotOnStage(*layer);
}

QPointF DrawingCanvas::crossFor(const shotcam::LayerPose &pose) const
{
    const QPointF pivot = posePivot(), posing = posingPivot();
    // At the motion centre (every layer until its cross is moved) the cross is where it always was: the pivot plus
    // the move - written so, not through the turn, so nothing of the older drawing shifts by a rounding.
    if (posing == pivot)
        return pivot + QPointF(pose.dx, pose.dy);
    return layerPoseTransform(pivot, pose).map(posing);
}

// THE SWING POINT (group animation round GA-c; Figma GA-3 826:757 sections 1 and 2, the user's answer 3 of 2026-12-05
// and answer 1 of 2026-12-07). One rule decides it, the model's (layerKeysTurnOrSize): the page moves the motion centre
// with the cross by the same one (StoryboardPage::setLayerPivot).
bool DrawingCanvas::swingKeysDiffer() const
{
    const Layer *layer = poseLayer();
    return layer && layerKeysTurnOrSize(layer->keys);
}

QPointF DrawingCanvas::pathPointFor(const shotcam::LayerPose &pose) const
{
    const QPointF pivot = posePivot();
    // The cross dragged as the swing point (section 1): the path comes with it - the cross's point moved by the pose,
    // which is exactly where the keys the page corrects on release put the moved motion centre.
    if (m_poseDrag == PosePivot && !swingKeysDiffer() && m_pivotLive != pivot)
        return layerPoseTransform(pivot, pose).map(m_pivotLive);
    return pivot + QPointF(pose.dx, pose.dy); // written so, as before, so nothing of the path shifts by a rounding
}

QPointF DrawingCanvas::swingRingForTest() const
{
    if (!poseMode() || !swingKeysDiffer())
        return QPointF(); // no ring: the cross is the swing point (section 1), or nothing is posed
    const QTransform toWidget = poseParent() * viewTransform(); // a layer of a moving group: through it (GA-a)
    const shotcam::LayerPose pose = poseNow();
    const QPointF ring = toWidget.map(pathPointFor(pose));
    const QPointF cross = toWidget.map(crossFor(pose));
    // Where they meet - the ring (5 px) would touch the cross's own ring - the cross alone.
    const qreal crossRing = posePivotOn() ? 7.5 : 5.5;
    if (QLineF(ring, cross).length() < crossRing + 5.0)
        return QPointF();
    return ring;
}

bool DrawingCanvas::posePivotHandleAt(const QPointF &widgetPos) const
{
    return posePivotOn() && QLineF(posePivotForTest(), widgetPos).length() <= 12.0;
}

QString DrawingCanvas::movedByText(const Layer &layer) const
{
    const Layer *group = m_panel ? m_panel->movingFolderOf(layer) : nullptr;
    if (!group || !m_panel->layerDrawn(layer))
        return QString();
    return QStringLiteral("  ") + QChar(0x00B7) + QStringLiteral("  moved by ") + group->name;
}

QRect DrawingCanvas::poseArt() const
{
    const Layer *layer = poseLayer();
    if (!layer)
        return QRect();
    if (isGroupLayer(*layer)) // round GA-a: round all its layers' art
        return folderArt(*layer).toAlignedRect();
    // A 3D MODEL TURNED BY ITS KEYS (round 4F): the box goes round the picture the view shows of it, drawn at the
    // playhead's orbit and tilt (showTurnedModels) - not round its own picture at its own angle.
    if (layer->is3D() && m_modelDrag == ModelNone) {
        const auto kept = m_turnedPictures.constFind(layer->id);
        if (kept != m_turnedPictures.cend() && !kept->image.isNull() && kept->own == layer->image.cacheKey()
            && kept->model == modelShownAt(*layer) && !(kept->model == layer->model)) {
            const qint64 key = kept->image.cacheKey() ^ qint64(qHash(layer->id)) ^ (qint64(m_panel->frameAt().x()) << 40);
            if (key != m_poseArtKey) {
                Layer shown = *layer; // (a 3D layer keeps no art past the stage: its picture alone)
                shown.image = kept->image;
                shown.tiles.reset();
                shown.tilesOf = 0;
                m_poseArtRect = layerArtBounds(shown);
                m_poseArtKey = key;
            }
            return m_poseArtRect;
        }
    }
    const qint64 key = layer->contentKey() ^ qint64(qHash(layer->id)) ^ (qint64(m_panel->frameAt().x()) << 40);
    if (key != m_poseArtKey) {
        m_poseArtRect = layerArtBounds(*layer);
        m_poseArtKey = key;
    }
    return m_poseArtRect;
}

QPolygonF DrawingCanvas::poseQuad(const shotcam::LayerPose &pose) const
{
    const QRect art = poseArt();
    if (art.isEmpty())
        return QPolygonF();
    return (layerPoseTransform(posePivot(), pose) * poseParent()).map(QPolygonF(QRectF(art)));
}

DrawingCanvas::PoseDrag DrawingCanvas::poseHit(const QPointF &widgetPos) const
{
    const QPolygonF quadC = poseQuad(poseNow());
    if (quadC.size() < 4)
        return PoseNone;
    const QPolygonF quad = viewTransform().map(quadC);
    for (int i = 0; i < 4; ++i)
        if (QLineF(quad.at(i), widgetPos).length() <= 7.0)
            return PoseScale;
    if (quad.containsPoint(widgetPos, Qt::OddEvenFill))
        return PoseMove;
    // Just outside the box: a turn (the transform box's rule, a band of 28 px).
    for (int i = 0; i < 4; ++i) {
        const QLineF edge(quad.at(i), quad.at((i + 1) % 4));
        const QPointF d = edge.p2() - edge.p1();
        const double len2 = d.x() * d.x() + d.y() * d.y();
        const double t = len2 > 0 ? qBound(0.0, QPointF::dotProduct(widgetPos - edge.p1(), d) / len2, 1.0) : 0.0;
        if (QLineF(edge.p1() + d * t, widgetPos).length() <= 28.0)
            return PoseRotate;
    }
    return PoseNone;
}

QString DrawingCanvas::poseChipText() const
{
    const Layer *layer = poseLayer();
    if (!layer)
        return QString();
    const MotionView mv = motionView();
    const QString dot = QStringLiteral("  ") + QChar(0x00B7) + QStringLiteral("  ");
    // THE DRAWING UNDER THE PLAYHEAD (round 4E1b; Figma C4-6 section 2, the user's answer 1 of 2026-12-19): on a layer
    // drawn frame by frame, which of its drawings is on the canvas - "Boat · frame 3 · drawing 2 of 2 · between key 1
    // and key 2" - and " (blank)" after the note while that drawing is empty, so that a new frame (blank on purpose)
    // reads as one. A layer without a run says what it said before.
    QString frame = QStringLiteral("frame %1").arg(mv.frame + 1);
    QString blank;
    if (m_panel && m_panel->layerHasRun(*layer)) {
        frame += dot + QStringLiteral("drawing %1 of %2").arg(layer->shown + 1).arg(layer->drawingCount());
        const LayerPixels &px = *layer; // the drawing on the canvas
        if (px.contentKey() != m_noteBlankKey || px.contentKey() == 0) {
            m_noteBlankKey = px.contentKey();
            m_noteBlank = px.blank();
        }
        if (m_noteBlank)
            blank = QStringLiteral(" (blank)");
    }
    if (layer->keys.isEmpty())
        return layer->name + dot + QStringLiteral("no keys yet") + dot + QStringLiteral("drag to set one at ") + frame
            + blank;
    QVector<shotcam::LayerKey> keys = layer->keys;
    std::stable_sort(keys.begin(), keys.end(),
                     [](const shotcam::LayerKey &a, const shotcam::LayerKey &b) { return a.at < b.at; });
    const double here = double(mv.frame);
    const double frames = qMax(1, mv.frames);
    const int n = int(keys.size());
    for (int i = 0; i < n; ++i)
        if (layerKeyFrame(keys.at(i), mv.frames) == mv.frame) {
            QString t = layer->name + dot + QStringLiteral("key %1 of %2").arg(i + 1).arg(n) + dot + frame;
            if (i + 1 < n)
                t += dot + shotcam::easeLabel(keys.at(i).ease) + QStringLiteral(" to key %1").arg(i + 2);
            return t + blank;
        }
    if (here < keys.first().at * frames)
        return layer->name + dot + frame + dot + QStringLiteral("before key 1") + blank;
    if (here > keys.last().at * frames)
        return layer->name + dot + frame + dot + QStringLiteral("after key %1").arg(n) + blank;
    int i = 0;
    while (i + 1 < n && keys.at(i + 1).at * frames < here)
        ++i;
    return layer->name + dot + frame + dot + QStringLiteral("between key %1 and key %2").arg(i + 1).arg(i + 2) + blank;
}

bool DrawingCanvas::paintPosedOnion(QPainter &painter, const Panel &drawn, const shotcam::CameraState &state, double at,
                                    const shotcam::PoseOverride &override) const
{
    QTransform toStage;
    if (!m_panel || !shotcam::layerPlacement(drawn, m_panel->activeLayerIndex, state, stage(), at, override, &toStage))
        return false;
    // The ghosts are stage-sized, as the layer's own picture: through the same transform, over the canvas rect.
    painter.save();
    painter.setTransform(toStage * painter.transform());
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QRectF canvasR(QPointF(0, 0), QSizeF(canvasSize()));
    bool painted = false;
    for (const OnionGhost &ghost : std::as_const(m_drawingGhosts)) {
        if (ghost.pixmap.isNull())
            continue;
        painter.setOpacity(ghost.opacity);
        painter.drawPixmap(canvasR, ghost.pixmap, QRectF(ghost.pixmap.rect()));
        painted = true;
    }
    painter.restore();
    return painted;
}

// The faint copies of the layer at its other keys (canvas space), with the Move tool only
// (the user's answer c).
void DrawingCanvas::paintPoseGhosts(QPainter &painter) const
{
    const Layer *layer = poseLayer();
    if (!layer || layer->keys.isEmpty())
        return;
    const MotionView mv = motionView();
    const QPointF pivot = posePivot();
    const QTransform parent = poseParent(); // a layer of a moving group: the group's pose at the playhead (GA-a)
    // A 3D MODEL'S KEYS TURN IT (round 4G, part c; Figma C4-10, the user's answers A, A, A of 2026-12-23): each ghost the
    // model at its key's orbit and tilt - Panel::modelInSet at the key's own moment, as modelShownAt asks it at the
    // playhead's - wherever the Move tool's view draws the model turned (a 3D scene's set). Elsewhere, and for a key whose
    // turn is the model's own, today's ghost exactly.
    if (m_keyGhostLayer != layer->id) {
        letGoKeyGhosts(); // another layer chosen: its pictures go
        m_keyGhostLayer = layer->id;
    }
    const bool turns = !isGroupLayer(*layer) && layer->is3D() && mv.valid && mv.inSet && m_panel->modelMovesInSet(*layer);
    // While the model or its box is dragged the layer holds the drag's live picture: the pictures kept are shown still
    // (its own model is as it was), none drawn, none let go.
    const bool dragged = m_modelDrag != ModelNone || m_poseDrag != PoseNone;
    QVector<Layer::Model3D> needed; // the turns the keys give now (the playhead's key's too: the view has its picture)
    m_keyGhostShown.clear();
    m_keyGhostUsed.clear();
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    const QTransform base = painter.worldTransform();
    for (const shotcam::LayerKey &key : layer->keys) {
        const bool here = layerKeyFrame(key, mv.frames) == mv.frame;
        Layer::Model3D shown;
        bool turned = false;
        if (turns) {
            const Layer::Model3D set = m_panel->modelInSet(*layer, key.at);
            shown = layer->model;
            shown.orbit = set.orbit;
            shown.tilt = set.tilt;
            turned = !(shown == layer->model);
        }
        if (turned) {
            if (!needed.contains(shown))
                needed.append(shown);
            const KeyGhostPicture *kept = keyGhostOf(*layer, shown, dragged);
            if (!kept) {
                // The view's own picture of the playhead's turn, when it is this one: shared, never drawn again - so
                // that the playhead leaving a key leaves its picture behind for its ghost.
                const auto view = m_turnedPictures.constFind(layer->id);
                if (view != m_turnedPictures.cend() && !view->image.isNull() && view->model == shown
                    && view->own == layer->image.cacheKey()) {
                    KeyGhostPicture seen;
                    seen.model = shown;
                    seen.own = view->own;
                    seen.layerStage = layer->stageRect;
                    seen.pictureStage = view->stageRect;
                    seen.image = view->image;
                    m_keyGhostPictures.append(seen);
                } else if (!here && !m_keyGhostWanted.contains(shown)) {
                    m_keyGhostWanted.append(shown); // drawn after the paint (answer 2: today's ghost until then)
                }
            }
        }
        if (here)
            continue; // the key at the playhead is the layer itself
        painter.setOpacity(0.22 * qBound(0.0, key.pose.opacity, 1.0) + 0.06);
        if (isGroupLayer(*layer)) {
            // A GROUP (round GA-a): each of its layers at the group's key, through its own pose at the playhead.
            for (const Layer &member : m_panel->layers)
                if (member.groupId == layer->id && !isGroupLayer(member) && m_panel->layerDrawn(member)) {
                    painter.setWorldTransform(m_panel->ownMotionAt(member, mv.at, mv.inSet) * layerPoseTransform(pivot, key.pose)
                                              * base);
                    painter.drawImage(0, 0, member.image);
                }
            continue;
        }
        painter.setWorldTransform(layerPoseTransform(pivot, key.pose) * parent * base);
        const KeyGhostPicture *own = turned ? keyGhostOf(*layer, shown, dragged) : nullptr;
        if (own && !own->image.isNull()) {
            // Its key's own turn (round 4G, part c): the picture where the layer's would be, through the same pose.
            painter.drawImage(QPointF(own->pictureStage.topLeft() - layer->stageRect.topLeft()), own->image);
            m_keyGhostShown.append(1);
            m_keyGhostUsed.append(own->image);
        } else {
            painter.drawImage(0, 0, layer->image); // today's ghost (before round 4G, every ghost)
            m_keyGhostShown.append(0);
            m_keyGhostUsed.append(QImage());
        }
    }
    painter.restore();
    // Only the turns the keys give now are kept (a key's turn changed: its old picture goes), and only they are wanted -
    // the pictures not while the model or its box is dragged (the drag's live picture and turn are in the layer then, and
    // a ring's drag puts the layer back as it was before its key is made: the pictures are wanted again after it).
    for (int i = m_keyGhostPictures.size() - 1; i >= 0 && !dragged; --i)
        if (!needed.contains(m_keyGhostPictures.at(i).model) || m_keyGhostPictures.at(i).layerStage != layer->stageRect
            || m_keyGhostPictures.at(i).own != layer->image.cacheKey())
            m_keyGhostPictures.remove(i);
    for (int i = m_keyGhostWanted.size() - 1; i >= 0; --i)
        if (!needed.contains(m_keyGhostWanted.at(i)) || keyGhostOf(*layer, m_keyGhostWanted.at(i)))
            m_keyGhostWanted.remove(i);
    // Drawn after this paint, one at a time - never while the model or its box is dragged (the paint after the drag asks).
    if (!m_keyGhostWanted.isEmpty() && !m_keyGhostAsked && !dragged) {
        m_keyGhostAsked = true;
        QTimer::singleShot(0, const_cast<DrawingCanvas *>(this), [canvas = const_cast<DrawingCanvas *>(this)] {
            canvas->drawWantedKeyGhost();
        });
    }
}

const DrawingCanvas::KeyGhostPicture *DrawingCanvas::keyGhostOf(const Layer &layer, const Layer::Model3D &shown,
                                                                bool anyOwn) const
{
    // (Its own picture the same too: a new light, a model file read again or a sharper picture draws them again. A drag's
    // live picture, `anyOwn`, is not its own.)
    for (const KeyGhostPicture &kept : std::as_const(m_keyGhostPictures))
        if (kept.model == shown && kept.layerStage == layer.stageRect && (anyOwn || kept.own == layer.image.cacheKey()))
            return &kept;
    return nullptr;
}

void DrawingCanvas::drawWantedKeyGhost()
{
    // (Round 4G, part c.) One wanted picture drawn, by the 3D host as the view's own turned pictures are, then a paint -
    // which asks for the next. The layer gone or changed, a drag begun: nothing (the paint after asks again).
    m_keyGhostAsked = false;
    const Layer *layer = poseLayer();
    if (!layer || !m_panel || layer->id != m_keyGhostLayer || m_keyGhostWanted.isEmpty() || m_modelDrag != ModelNone
        || m_poseDrag != PoseNone)
        return;
    Layer::Model3D shown;
    bool wanted = false;
    while (!wanted && !m_keyGhostWanted.isEmpty()) { // (one kept since it was wanted - after a drag - is passed over)
        shown = m_keyGhostWanted.takeFirst();
        wanted = !keyGhostOf(*layer, shown);
    }
    if (!wanted)
        return;
    KeyGhostPicture kept;
    kept.model = shown;
    kept.own = layer->image.cacheKey();
    kept.layerStage = layer->stageRect;
    Layer copy = *layer;
    copy.model = shown;
    ++m_keyGhostAsks;
    if (m_modelPictureDrawer && m_modelPictureDrawer(&copy, *m_panel) && !copy.image.isNull()) {
        kept.image = copy.image;
        kept.pictureStage = copy.stageRect;
        ++m_keyGhostsDrawn;
    } else {
        kept.failed = true; // answer 3: today's ghost - asked again once its own picture changes
    }
    m_keyGhostPictures.append(kept);
    update();
}

void DrawingCanvas::letGoKeyGhosts() const
{
    m_keyGhostPictures.clear();
    m_keyGhostWanted.clear();
    m_keyGhostLayer.clear();
    m_keyGhostShown.clear();
    m_keyGhostUsed.clear();
}

int DrawingCanvas::keyGhostPicturesKeptForTest() const
{
    int n = 0;
    for (const KeyGhostPicture &kept : std::as_const(m_keyGhostPictures))
        n += kept.image.isNull() ? 0 : 1;
    return n;
}

QImage DrawingCanvas::poseGhostsImageForTest(const QSize &size, const QTransform &canvasToImage) const
{
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setTransform(canvasToImage);
    paintPoseGhosts(painter);
    painter.end();
    return image;
}

QVector<QPolygonF> DrawingCanvas::poseGhostsForTest() const
{
    QVector<QPolygonF> out;
    const Layer *layer = poseLayer();
    if (!layer)
        return out;
    const MotionView mv = motionView();
    for (const shotcam::LayerKey &key : layer->keys)
        if (layerKeyFrame(key, mv.frames) != mv.frame)
            out.append(viewTransform().map(poseQuad(key.pose)));
    return out;
}

QPolygonF DrawingCanvas::posePathForTest() const
{
    const Layer *layer = poseLayer();
    if (!layer || layer->keys.size() < 2)
        return QPolygonF();
    const MotionView mv = motionView();
    const int frames = qMax(1, mv.frames);
    double first = 2.0, last = -1.0;
    for (const shotcam::LayerKey &k : layer->keys) {
        first = qMin(first, k.at);
        last = qMax(last, k.at);
    }
    QPolygonF path;
    const QTransform toWidget = poseParent() * viewTransform(); // a layer of a moving group: through it (GA-a)
    for (int f = qFloor(first * frames); f <= qCeil(last * frames); ++f) {
        const shotcam::LayerPose p = m_panel->layerPoseAt(*layer, shotcam::panelAt(f, frames), mv.inSet);
        path << toWidget.map(pathPointFor(p)); // through the motion centre - the cross, dragged as the swing point (GA-c)
    }
    return path;
}

QPolygonF DrawingCanvas::poseBoxForTest() const
{
    return poseMode() ? viewTransform().map(poseQuad(poseNow())) : QPolygonF();
}

QPointF DrawingCanvas::posePivotForTest() const
{
    if (!poseMode())
        return QPointF();
    return (poseParent() * viewTransform()).map(crossFor(poseNow()));
}

// The box, its four corners, the pivot, the dotted path with a diamond at each key, and
// the chip naming the key (widget space).
void DrawingCanvas::paintPoseBox(QPainter &painter) const
{
    const Layer *layer = poseLayer();
    if (!layer)
        return;
    const QColor accent(0x7c, 0x6e, 0xf6);
    // The path and the key marks in the layer keys' colour, in full (Preferences > Keyframes, batch
    // I-1b round 2): every key a diamond filled with it, outlined white - the one at the playhead
    // larger, with a thicker ring. The box keeps the accent.
    using SankoKeyColors::Row;
    const QColor keyColor = SankoKeyColors::key(Row::Layer);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    // The path through the keys, dotted, with a diamond at each key's place.
    const QPolygonF path = posePathForTest();
    if (path.size() >= 2) {
        QColor dotInk = keyColor;
        dotInk.setAlpha(230);
        QPen dots(dotInk, 1.6, Qt::CustomDashLine, Qt::RoundCap);
        dots.setDashPattern({1.0, 3.0});
        painter.setPen(dots);
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(path);
    }
    const MotionView mv = motionView();
    const QTransform toWidget = poseParent() * viewTransform(); // a layer of a moving group: through it (GA-a)
    for (const shotcam::LayerKey &k : layer->keys) {
        const QPointF c = toWidget.map(pathPointFor(k.pose)); // on the path, with it (round GA-c)
        const bool here = layerKeyFrame(k, mv.frames) == mv.frame;
        const qreal h = here ? 6.5 : 5.0;
        QPolygonF d;
        d << c + QPointF(0, -h) << c + QPointF(h, 0) << c + QPointF(0, h) << c + QPointF(-h, 0);
        painter.setPen(QPen(Qt::white, here ? 2.0 : 1.2));
        painter.setBrush(keyColor);
        painter.drawPolygon(d);
    }
    // The box and its corners.
    const shotcam::LayerPose pose = poseNow();
    const QPolygonF quad = viewTransform().map(poseQuad(pose));
    if (quad.size() >= 4) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(accent, 1.5));
        painter.drawPolygon(quad);
        for (int i = 0; i < 4; ++i) {
            const QPointF p = quad.at(i);
            painter.setBrush(Qt::white);
            painter.setPen(QPen(accent, 1.5));
            painter.drawRect(QRectF(p.x() - 4, p.y() - 4, 8, 8));
        }
    }
    // THE SWING POINT'S RING (round GA-c; Figma GA-3 section 2, the user's answer 1 of 2026-12-07): once the keys turn
    // or size, where the in-betweens turn about at the playhead - on the dotted path, 10 px across, the key colour
    // over a white edge as the diamonds are drawn; only while the cross is away from it.
    if (const QPointF rw = swingRingForTest(); !rw.isNull()) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(Qt::white, 4.4));
        painter.drawEllipse(rw, 5.0, 5.0);
        painter.setPen(QPen(keyColor, 2.2));
        painter.drawEllipse(rw, 5.0, 5.0);
    }
    // The posing pivot: a ringed cross, where the box's turn and size are about. With Pivot Point on it is a handle
    // (round GA-b; Figma GA-2 section 2): drawn larger - its ring, arms and lines 1.4 times as large. Moved, it is a
    // point of the art (round GA-b, reworked): the dotted path and the key diamonds above stay the motion centre's.
    const QPointF pw = toWidget.map(crossFor(pose));
    const bool handle = posePivotOn();
    const qreal ring = handle ? 7.5 : 5.5, armIn = handle ? 4.0 : 3.0, armOut = handle ? 13.0 : 9.0;
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QColor(0, 0, 0, 150), handle ? 4.0 : 3.0));
    painter.drawEllipse(pw, ring, ring);
    painter.setPen(QPen(Qt::white, handle ? 2.0 : 1.4));
    painter.drawEllipse(pw, ring, ring);
    painter.drawLine(QPointF(pw.x() - armOut, pw.y()), QPointF(pw.x() - armIn, pw.y()));
    painter.drawLine(QPointF(pw.x() + armIn, pw.y()), QPointF(pw.x() + armOut, pw.y()));
    painter.drawLine(QPointF(pw.x(), pw.y() - armOut), QPointF(pw.x(), pw.y() - armIn));
    painter.drawLine(QPointF(pw.x(), pw.y() + armIn), QPointF(pw.x(), pw.y() + armOut));
    // The key's words ("Boat - key 2 of 3 - frame 93 - ...") are said in the status bar since
    // batch I-1b round 1 (toolNoteText; it was a chip just above the box, over the art, then at
    // the top centre). They follow the box while it is dragged (the user's answer 5).
    painter.restore();
}

// --- A 3D LAYER WITH THE MOVE TOOL (Camera Phase 3, round 3C, 2026-12-01; Figma C3-2 784:757) ---------
// See modelMode in the header. The rings are worked out in the eye's own space - x right, y up, the
// ring's radius 1 - and carried to the widget through the picture's place on the stage, the layer's
// pose when it is animated, and the view (its zoom, turn and flip): so they sit on the model's centre
// and face as the picture faces, at one size on screen.

namespace {
const QColor kRingRed(0xef, 0x53, 0x50), kRingGreen(0x5f, 0xcf, 0x6f), kRingBlue(0x4a, 0xa3, 0xff);
constexpr int kRingPoints = 96; // 3.75 degrees apart: every fourth is a 15 degree step

// How far `p` is from the nearest of these lines' segments.
double distanceToLines(const QVector<QPolygonF> &lines, const QPointF &p)
{
    double best = 1e18;
    for (const QPolygonF &line : lines)
        for (int i = 0; i + 1 < line.size(); ++i) {
            const QPointF a = line.at(i), d = line.at(i + 1) - a;
            const double len2 = d.x() * d.x() + d.y() * d.y();
            const double t = len2 > 0 ? qBound(0.0, QPointF::dotProduct(p - a, d) / len2, 1.0) : 0.0;
            best = qMin(best, QLineF(a + d * t, p).length());
        }
    return best;
}

// "30°", "-7.5°": a tenth of a degree at most, no "-0".
QString degreesText(double degrees)
{
    double v = std::round(degrees * 10.0) / 10.0;
    if (v == 0.0)
        v = 0.0;
    return (v == std::round(v) ? QString::number(qRound(v)) : QString::number(v, 'f', 1)) + QChar(0x00B0);
}

// TOP VIEW'S WORDS (rounds 4D and 4D2): "6.3 m", never "-0.0 m"; a place on the floor, metres right of the base camera
// and in front of it, "1.4 m, -1.1 m"; a layer's name in single quotes, as Look At's.
QString metresText(double v)
{
    v = std::round(v * 10.0) / 10.0;
    return QString::number(v == 0.0 ? 0.0 : v, 'f', 1) + QStringLiteral(" m");
}
QString onFloorText(const shotcam::Vec3 &place)
{
    return metresText(place.x) + QStringLiteral(", ") + metresText(-place.z);
}
QString quotedName(const QString &name)
{
    return QChar(0x2018) + name + QChar(0x2019);
}
} // namespace

const Layer *DrawingCanvas::modelLayer() const
{
    // Not while a Move box of drawings is open (several rows selected, a 3D layer among them: the box is
    // the drawings', and rules) nor while a paste floats: their presses are theirs.
    if (m_tool != Move || m_stageMode || !m_panel || m_xformActive || m_floatActive)
        return nullptr;
    const Layer *layer = usableActiveLayer();
    return layer && layer->is3D() && !layer->image.isNull() ? layer : nullptr;
}

bool DrawingCanvas::modelMode() const
{
    return modelLayer() != nullptr;
}

Layer::Model3D DrawingCanvas::modelNow() const
{
    if (m_modelDrag != ModelNone)
        return m_modelLive;
    const Layer *layer = modelLayer();
    // (Round 4F: as the Move tool's view shows it - turned by its keys at the playhead in a 3D scene. Until then
    // `return layer ? layer->model : Layer::Model3D();`, which this still is everywhere else.)
    return layer ? modelShownAt(*layer) : Layer::Model3D();
}

Layer::Model3D DrawingCanvas::modelShownAt(const Layer &layer) const
{
    // THE MOVE TOOL'S VIEW OF A 3D SCENE (round 4F; the user's answer 2 to Figma C4-9: "A, the model drawn again at the
    // playhead's orbit and tilt"): where an animated layer's box is on the stage and the keys' motion is shown at the
    // playhead (poseMode), a 3D layer's orbit and tilt are those its keys give it there (Panel::modelInSet) - its roll,
    // place and size stay its own, which the keys' pose of its picture shows, as before round 4F. Anywhere else, and in
    // a 2D scene, its own model.
    if (!m_panel || !layer.is3D() || !poseMode())
        return layer.model;
    const MotionView mv = motionView();
    if (!mv.valid || !mv.inSet || !m_panel->modelMovesInSet(layer))
        return layer.model;
    const Layer::Model3D set = m_panel->modelInSet(layer, mv.at);
    Layer::Model3D shown = layer.model;
    shown.orbit = set.orbit;
    shown.tilt = set.tilt;
    return shown;
}

void DrawingCanvas::showTurnedModels(Panel &walked, double at)
{
    // Each 3D layer its keys turn at the playhead: its picture drawn again at that orbit and tilt, for this view alone (the
    // copy of the panel the view paints) - kept while it stays the same, so the playhead resting on a frame draws it once
    // and playing draws one a frame (C4-9 section 2). None drawn anew while a model is dragged - the 3D host is the drag's
    // then, and the one a ring turns has its live picture in its layer (which is then not its own: not the one kept).
    Q_UNUSED(at) // (modelShownAt asks the motion view, which is at `at`)
    if (!m_panel || !m_modelPictureDrawer)
        return;
    for (int i = 0; i < m_panel->layers.size() && i < walked.layers.size(); ++i) {
        const Layer &layer = m_panel->layers.at(i);
        if (!layer.is3D() || layer.image.isNull())
            continue;
        const Layer::Model3D shown = modelShownAt(layer);
        if (shown == layer.model)
            continue;
        TurnedPicture &kept = m_turnedPictures[layer.id];
        if (!(kept.model == shown) || kept.own != layer.image.cacheKey()) {
            if (m_modelDrag != ModelNone)
                continue;
            kept = TurnedPicture();
            kept.model = shown;
            kept.own = layer.image.cacheKey();
            Layer copy = layer;
            copy.model = shown;
            if (m_modelPictureDrawer(&copy, *m_panel)) {
                kept.image = copy.image;
                kept.sharp = copy.modelSharp;
                kept.sharpBy = copy.modelSharpBy;
                kept.stageRect = copy.stageRect;
                ++m_turnedDrawn;
            }
        }
        if (kept.image.isNull())
            continue; // (not drawn: its own picture, as before)
        Layer &there = walked.layers[i];
        there.image = kept.image;
        there.tiles.reset();
        there.tilesOf = 0;
        there.modelSharp = kept.sharp;
        there.modelSharpBy = kept.sharpBy;
        there.stageRect = kept.stageRect;
    }
}

QTransform DrawingCanvas::modelToWidget() const
{
    // An animated layer's picture is shown posed (its keys', at the playhead): the rings go with it - and,
    // in a moving group, with the group too (round GA-a).
    return poseMode() ? poseMotion() * viewTransform() : viewTransform();
}

QPointF DrawingCanvas::modelCentreC(const Layer::Model3D &m) const
{
    return stage().frameCentre() + QPointF(m.x, m.y);
}

QRect DrawingCanvas::modelArt(const Layer &layer) const
{
    const qint64 key = layer.image.cacheKey() ^ (qint64(m_panel ? m_panel->frameAt().x() : 0) << 40);
    if (key != m_modelArtKey) {
        m_modelArtRect = layerArtBounds(layer);
        m_modelArtKey = key;
    }
    return m_modelArtRect;
}

QPointF DrawingCanvas::modelGizmoPoint(const Layer::Model3D &m, double x, double y) const
{
    const QTransform t = modelToWidget();
    const double k = std::sqrt(std::abs(t.determinant()));
    const double r = k > 1e-9 ? m_gizmoSize * 0.5 / k : m_gizmoSize * 0.5; // the radius in the picture's pixels
    return t.map(modelCentreC(m) + QPointF(x, -y) * r);
}

DrawingCanvas::ModelRings DrawingCanvas::modelRings(const Layer::Model3D &m, bool clearMiddle) const
{
    ModelRings rings;
    rings.radius = m_gizmoSize * 0.5;
    rings.centre = modelGizmoPoint(m, 0.0, 0.0);
    const double tilt = qDegreesToRadians(m.tilt), roll = qDegreesToRadians(m.roll);
    const double gap = clearMiddle ? kRingClear : 0.0;
    const double cr = std::cos(roll), sr = std::sin(roll);
    auto at = [&](double x, double y) { return modelGizmoPoint(m, x * cr - y * sr, x * sr + y * cr); }; // turned by the roll
    // BLUE, the roll: round the line of sight - the full circle, whatever the angle.
    for (int i = 0; i <= kRingPoints; ++i) {
        const double a = 2.0 * M_PI * i / kRingPoints;
        rings.blueAll << modelGizmoPoint(m, std::cos(a), std::sin(a));
    }
    rings.blue << rings.blueAll;
    // RED, the tilt: round the picture's left-right axis - the eye is always in its plane, so it is
    // always seen from its edge: a straight band, upright in the picture.
    rings.red << QPolygonF({at(0.0, gap), at(0.0, 1.0)}) << QPolygonF({at(0.0, -gap), at(0.0, -1.0)});
    // GREEN, the orbit: round the model's up axis - level, like its floor. Seen from its edge while the
    // eye looks level; an ellipse once it looks from above or below, its near half the stronger.
    for (int i = 0; i <= kRingPoints; ++i) {
        const double a = 2.0 * M_PI * i / kRingPoints;
        rings.greenAll << at(std::cos(a), -std::sin(a) * std::sin(tilt));
    }
    if (std::abs(std::sin(tilt)) * rings.radius < 1.5) {
        rings.greenFront << QPolygonF({at(gap, 0.0), at(1.0, 0.0)}) << QPolygonF({at(-gap, 0.0), at(-1.0, 0.0)});
    } else {
        QPolygonF run;
        bool runFront = true;
        auto flush = [&] {
            if (run.size() >= 2)
                (runFront ? rings.greenFront : rings.greenBack) << run;
            run.clear();
        };
        for (int i = 0; i <= kRingPoints; ++i) {
            const double a = 2.0 * M_PI * i / kRingPoints;
            const double x = std::cos(a), y = -std::sin(a) * std::sin(tilt);
            const bool front = std::sin(a) * std::cos(tilt) >= 0.0; // the half nearer the eye
            if (std::hypot(x, y) < gap) { // the middle stays clear
                flush();
                continue;
            }
            const QPointF p = rings.greenAll.at(i);
            if (!run.isEmpty() && front != runFront) {
                run << p;
                flush();
            }
            if (run.isEmpty())
                runFront = front;
            run << p;
        }
        flush();
    }
    return rings;
}

QPolygonF DrawingCanvas::modelBoxW() const
{
    const Layer *layer = modelLayer();
    if (!layer)
        return QPolygonF();
    if (poseMode()) { // animated: the keys' own box, as on any layer
        const QPolygonF quad = poseQuad(poseNow());
        return quad.size() >= 4 ? viewTransform().map(quad) : QPolygonF();
    }
    const QRect art = modelArt(*layer);
    if (art.isEmpty())
        return QPolygonF();
    const QRectF r(art);
    return viewTransform().map(QPolygonF({r.topLeft(), r.topRight(), r.bottomRight(), r.bottomLeft()}));
}

// WHO TAKES A PRESS (Figma C3-2 section 4): a corner handle, then a ring's grab area - Alt inside the
// blue circle is the free turn - then the box's inside and the rest of the blue circle (a move).
// Where two rings cross, the nearer one.
DrawingCanvas::ModelPart DrawingCanvas::modelHit(const QPointF &widgetPos, Qt::KeyboardModifiers mods, int *corner,
                                                 bool *backHalf, double *grabAt) const
{
    if (!modelLayer())
        return ModelNone;
    const QPolygonF box = modelBoxW();
    for (int i = 0; i < 4 && i < box.size(); ++i)
        if (QLineF(box.at(i), widgetPos).length() <= 8.0) {
            if (corner)
                *corner = i;
            return ModelScale;
        }
    const ModelRings rings = modelRings(modelNow(), true);
    if ((mods & Qt::AltModifier) && QLineF(rings.centre, widgetPos).length() <= rings.radius)
        return ModelFree;
    const double toFront = distanceToLines(rings.greenFront, widgetPos), toBack = distanceToLines(rings.greenBack, widgetPos);
    const double toGreen = qMin(toFront, toBack), toRed = distanceToLines(rings.red, widgetPos),
                 toBlue = distanceToLines(rings.blue, widgetPos);
    const double nearest = qMin(toGreen, qMin(toRed, toBlue));
    if (nearest <= kRingGrab) {
        if (nearest == toGreen) {
            if (backHalf)
                *backHalf = toBack < toFront;
            if (grabAt) { // where round the ring: the nearest of its points on the half taken
                int best = 0;
                double bestD = 1e18;
                const double tilt = qDegreesToRadians(modelNow().tilt);
                for (int i = 0; i < kRingPoints; ++i) {
                    const bool front = std::sin(2.0 * M_PI * i / kRingPoints) * std::cos(tilt) >= 0.0;
                    if (toBack < toFront ? front : !front)
                        continue;
                    const double d = QLineF(rings.greenAll.at(i), widgetPos).length();
                    if (d < bestD) {
                        bestD = d;
                        best = i;
                    }
                }
                *grabAt = 2.0 * M_PI * best / kRingPoints;
            }
            return ModelOrbit;
        }
        if (nearest == toRed)
            return ModelTilt;
        return ModelRoll;
    }
    if (box.size() >= 4 && box.containsPoint(widgetPos, Qt::OddEvenFill))
        return ModelMove;
    // NO DEAD SPOTS (the user's answer after hand test 3C, 2026-12-01): "anywhere on the gizmo that is
    // not a ring or a corner handle moves it" - inside the blue circle too, where the box does not
    // reach. In that hand test the statue stood at 484 % with its centre below the paper: the rings
    // were outside its box (a layer's picture ends at the paper), and four drags at their middle did
    // nothing.
    if (QLineF(rings.centre, widgetPos).length() <= rings.radius)
        return ModelMove;
    return ModelNone;
}

// A CORNER'S CURSOR (the user's A after hand test PG, 2026-12-03; the UI rule since): over a corner
// handle of a 3D layer's Move box, the straight diagonal resize arrow for that corner's direction, as a
// drawing's Move box shows - never the four arrows, never a turning arrow. The direction is the corner's
// as it sits ON SCREEN (the view may be turned or flipped), as the shot camera's corners have it: up-left
// or down-right of the box's middle, the one diagonal; up-right or down-left, the other. Animated, the
// box is the keys' own and its press is theirs (7 px): the arrow shows only where that press sizes.

namespace {
// Degrees on screen: 0 to the right, 90 down; 0 to 360.
double screenDegOf(const QPointF &d)
{
    const double a = qRadiansToDegrees(std::atan2(d.y(), d.x()));
    return a < 0.0 ? a + 360.0 : a;
}

// THE POINTER OVER A BOX'S HANDLES GOES BY WHERE THEY SIT ON SCREEN (round UT2; hand test UT2's three faults,
// 2026-12-04; the sankotv-ui skill's section 14). `box`: its four corners in widget px, in their order round it - the
// view turned or flipped and the box itself turned, all in. A corner's way out of the box: the bisector of its two
// sides, away from the box.
double cornerOutOnScreen(const QPolygonF &box, int corner)
{
    const QPointF a = box.at(corner) - box.at((corner + 1) % 4), b = box.at(corner) - box.at((corner + 3) % 4);
    const double la = std::hypot(a.x(), a.y()), lb = std::hypot(b.x(), b.y());
    const QPointF bisector = la > 1e-9 && lb > 1e-9 ? a / la + b / lb : QPointF();
    if (std::hypot(bisector.x(), bisector.y()) < 1e-9) // a flat corner, or none: away from the middle
        return screenDegOf(box.at(corner) - (box.at(0) + box.at(2)) / 2.0);
    return screenDegOf(bisector);
}

// A side's way out of the box (the side from corner `side` to the next): across it, away from the box.
double sideOutOnScreen(const QPolygonF &box, int side)
{
    const QPointF e = box.at((side + 1) % 4) - box.at(side);
    QPointF across(-e.y(), e.x());
    const QPointF mid = (box.at(side) + box.at((side + 1) % 4)) / 2.0, centre = (box.at(0) + box.at(2)) / 2.0;
    if (QPointF::dotProduct(across, mid - centre) < 0.0)
        across = -across;
    return screenDegOf(across);
}

// Windows' two-headed arrow nearest a direction, either way along it. Windows has four - across, "\", up and down,
// "/" - and the nearest is what is shown: a corner of a box turned 30 degrees has the up-and-down arrow, 15 degrees off
// its diagonal. (Arrows turned exactly would be a new look: the user's to choose, in Figma first.)
Qt::CursorShape arrowAlongOnScreen(double deg)
{
    static const Qt::CursorShape arrows[] = {Qt::SizeHorCursor, Qt::SizeFDiagCursor, Qt::SizeVerCursor,
                                             Qt::SizeBDiagCursor};
    double a = std::fmod(deg, 180.0);
    if (a < 0.0)
        a += 180.0;
    return arrows[int(std::floor(a / 45.0 + 0.5)) % 4];
}

// A corner's two-headed arrow: along its diagonal on screen. (Until hand test UT2, "\" or "/" by the quarter of the box
// the corner sat in: every corner of a box turned 45 degrees showed "\".)
Qt::CursorShape cornerArrowOnScreen(const QPolygonF &box, int corner)
{
    return arrowAlongOnScreen(cornerOutOnScreen(box, corner));
}

// The drawing's Move box's corners as they sit on screen.
QPolygonF cornersOnScreen(const QVector<QPointF> &handles, const QTransform &toWidget)
{
    QPolygonF box;
    for (int i = 0; i < 4 && i < handles.size(); ++i)
        box << toWidget.map(handles.at(i));
    return box;
}

// The kind toolCursorKind says for a corner's arrow.
QString cornerKindOf(Qt::CursorShape shape)
{
    switch (shape) {
    case Qt::SizeFDiagCursor: return QStringLiteral("corner-fdiag");
    case Qt::SizeBDiagCursor: return QStringLiteral("corner-bdiag");
    case Qt::SizeHorCursor: return QStringLiteral("corner-hor");
    case Qt::SizeVerCursor: return QStringLiteral("corner-ver");
    default: return QString();
    }
}
} // namespace

Qt::CursorShape DrawingCanvas::modelCornerCursorAt(const QPointF &widgetPos) const
{
    if (!modelMode())
        return Qt::ArrowCursor;
    int corner = -1;
    if (modelHit(widgetPos, Qt::NoModifier, &corner) != ModelScale || corner < 0)
        return Qt::ArrowCursor;
    if (poseMode() && poseHit(widgetPos) != PoseScale)
        return Qt::ArrowCursor;
    const QPolygonF box = modelBoxW();
    if (box.size() < 4 || corner >= 4)
        return Qt::ArrowCursor;
    return cornerArrowOnScreen(box, corner);
}

// AN ANIMATED DRAWING'S KEYS' BOX (round UT2, the user's answer 3 of 2026-12-03): its corners show the
// straight diagonal arrow for their direction on screen, as a 3D layer's do - until then they showed the
// Move tool's four arrows. The corner that would take a press there (poseHit's 7 px).
Qt::CursorShape DrawingCanvas::poseCornerCursorAt(const QPointF &widgetPos) const
{
    if (!poseMode() || modelMode())
        return Qt::ArrowCursor;
    const QPolygonF quadC = poseQuad(poseNow());
    if (quadC.size() < 4)
        return Qt::ArrowCursor;
    const QPolygonF quad = viewTransform().map(quadC);
    for (int i = 0; i < 4; ++i)
        if (QLineF(quad.at(i), widgetPos).length() <= 7.0)
            return cornerArrowOnScreen(quad, i);
    return Qt::ArrowCursor;
}

// A DRAWING'S MOVE BOX (round UT2, the user's answer 3): a corner's arrow by where the corner sits on screen -
// with the view turned or flipped, or the box itself turned - not by its name (until then top-left and
// bottom-right "\" always, the other two "/").
Qt::CursorShape DrawingCanvas::xformCornerCursor(int corner) const
{
    const QVector<QPointF> handles = boxHandlesCanvas();
    if (handles.size() < 4 || corner < 0 || corner > 3)
        return corner == 0 || corner == 2 ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor;
    return cornerArrowOnScreen(cornersOnScreen(handles, viewTransform()), corner);
}

// A SIDE HANDLE OF THE DRAWING'S MOVE BOX (hand test UT2, 2026-12-04): the two-headed arrow across that side as it sits
// on screen (side 0 top, 1 right, 2 bottom, 3 left of the box as made); Skew slides a side along itself, so there the
// arrow along it. Until then by its name: top and bottom up-and-down, left and right across, whatever the turn.
Qt::CursorShape DrawingCanvas::xformSideCursor(int side) const
{
    const QVector<QPointF> handles = boxHandlesCanvas();
    if (handles.size() < 4 || side < 0 || side > 3)
        return (side == 0 || side == 2) == (m_xformUiMode == XformSkew) ? Qt::SizeHorCursor : Qt::SizeVerCursor;
    const QPolygonF box = cornersOnScreen(handles, viewTransform());
    return arrowAlongOnScreen(m_xformUiMode == XformSkew ? screenDegOf(box.at((side + 1) % 4) - box.at(side))
                                                          : sideOutOnScreen(box, side));
}

// THE TURNING ZONE OUTSIDE A CORNER OF THE DRAWING'S MOVE BOX (hand test UT2): the curved arrow bent round where that
// corner sits on screen - until then the glyph of the corner's name (the top-left's bent up-left whatever the turn).
QCursor DrawingCanvas::xformTurnCursor(int corner) const
{
    const QVector<QPointF> handles = boxHandlesCanvas();
    if (handles.size() < 4 || corner < 0 || corner > 3)
        return m_rotateCursors[corner & 3];
    return turnCursorTowards(cornerOutOnScreen(cornersOnScreen(handles, viewTransform()), corner));
}

// The curved turning arrow bent towards `screenDeg` (0 right, 90 down): the glyph (drawn bent up-left, 225) turned to
// it - one cursor kept per 5 degrees, so the same place gives the same cursor (sameCursor) and Windows gets no new one
// on every move.
QCursor DrawingCanvas::turnCursorTowards(double screenDeg) const
{
    int step = qRound(screenDeg / 5.0) % 72;
    if (step < 0)
        step += 72;
    const auto kept = m_turnCursors.constFind(step);
    if (kept != m_turnCursors.constEnd())
        return kept.value();
    const QCursor made(turnGlyph(step * 5.0 - 225.0), 13, 13);
    m_turnCursors.insert(step, made);
    return made;
}

// THE KEYS' BOX'S TURNING ZONE (hand test UT2): a press within 28 px outside an animated drawing's keys' box turns it
// (poseHit); the pointer there is the curved arrow of the corner nearest the pen, bent round where that corner sits on
// screen - until then the four arrows. The corner, or -1 where a press would not turn the box (an animated 3D layer's
// rings take a press first).
int DrawingCanvas::poseTurnCornerAt(const QPointF &widgetPos) const
{
    if (!poseMode() || poseHit(widgetPos) != PoseRotate)
        return -1;
    if (modelMode() && modelHit(widgetPos, Qt::NoModifier) >= ModelOrbit)
        return -1;
    const QPolygonF quad = viewTransform().map(poseQuad(poseNow()));
    if (quad.size() < 4)
        return -1;
    int nearest = 0;
    for (int i = 1; i < 4; ++i)
        if (QLineF(quad.at(i), widgetPos).length() < QLineF(quad.at(nearest), widgetPos).length())
            nearest = i;
    return nearest;
}

// Where corner `corner` of the keys' box sits now (the drag's pose, live): its way out on screen.
double DrawingCanvas::poseCornerOutDeg(int corner) const
{
    const QPolygonF quad = viewTransform().map(poseQuad(poseNow()));
    return quad.size() >= 4 && corner >= 0 && corner < 4 ? cornerOutOnScreen(quad, corner) : 225.0;
}

// The view turned or flipped under a pen resting on the canvas (R let go, a key, the Zoom Toolbar while the pen is on
// the canvas): the pointer for what is under it now, as the next move would give it.
void DrawingCanvas::refreshBoxCursorAfterViewChange()
{
    if (!m_pointerIn || m_rotating || m_rotateHeld || m_panning || m_spaceHeld
        || (m_tool != Move && m_tool != Camera) || QGuiApplication::mouseButtons() != Qt::NoButton)
        return;
    // The shot camera's frame (group animation's first round): its corner or turning zone under the pen, by the view now.
    if (m_tool == Camera) {
        if (m_stageMode || m_camDrag >= 0)
            return;
        const int hit = shotCameraHitTest(m_pointerPos);
        if (hit != m_camHover) {
            m_camHover = hit;
            update();
        }
        shotCameraUpdateCursor(hit);
        return;
    }
    if (m_xformActive) {
        if (m_xformMode != XNone)
            return;
        const XformMode hover = hitTestBox(m_pointerPos);
        updateXformCursor(hover == XNone && m_xformUiMode != XformWarp ? XMove : hover);
    } else {
        refreshToolCursor();
    }
    syncWindowCursor();
}

Qt::CursorShape DrawingCanvas::boxCornerCursorAt(const QPointF &widgetPos) const
{
    return modelMode() ? modelCornerCursorAt(widgetPos) : poseCornerCursorAt(widgetPos);
}

void DrawingCanvas::modelPress(const QPointF &widgetPos, ModelPart part, int corner, bool backHalf, double grabAt)
{
    const Layer *layer = modelLayer();
    if (!layer || part == ModelNone)
        return;
    // (Round 4F: from the model as the view shows it - turned by its keys at the playhead in a 3D scene, where the page
    // writes the drag into the key there. Until then `= layer->model`, which this still is everywhere else.)
    m_modelStart = m_modelLive = modelShownAt(*layer);
    m_modelCorner = corner;
    m_modelBack = backHalf;
    m_modelGrabAt = grabAt;
    m_modelPressT = modelToWidget();
    m_modelPressP = m_modelPressT.inverted().map(widgetPos);
    m_modelPointerW = widgetPos;
    m_modelBoxStart = QRectF(modelArt(*layer));
    m_modelSwept = 0.0;
    m_modelRollRaw = 0.0;
    m_modelShift = false;
    if (part == ModelRoll) {
        const QPointF c = modelCentreC(m_modelStart);
        m_modelRollLast = std::atan2(-(m_modelPressP.y() - c.y()), m_modelPressP.x() - c.x());
        m_modelGrabAt = m_modelRollLast;
    }
    m_modelDrag = part;
    m_modelHover = ModelNone;
    emit modelDragBegan(m_panel->activeLayerIndex, int(part));
    update();
    queueNoteBarSync();
}

// THE PART OF A RING UNDER THE PEN FOLLOWS THE PEN. Along the green band, the model's near side goes
// with the pen (taken by its far half, the far side does); up and down the red band, the near side
// goes up and down; round the blue circle, the picture turns by the angle the pen has gone round. One
// radius of the ring is one radian - the middle of the model's near side stays under the pen.
void DrawingCanvas::modelMove(const QPointF &widgetPos, Qt::KeyboardModifiers mods)
{
    if (m_modelDrag == ModelNone || !m_panel)
        return;
    m_modelPointerW = widgetPos;
    m_modelShift = mods & Qt::ShiftModifier;
    const QPointF p = m_modelPressT.inverted().map(widgetPos), d = p - m_modelPressP;
    const double k = std::sqrt(std::abs(m_modelPressT.determinant()));
    const double radius = k > 1e-9 ? m_gizmoSize * 0.5 / k : m_gizmoSize * 0.5; // the picture's pixels
    const double roll = qDegreesToRadians(m_modelStart.roll);
    const QPointF level(std::cos(roll), -std::sin(roll)), up(-std::sin(roll), -std::cos(roll)); // the picture's, y down
    // Shift: steps of 15 degrees counted from 0; otherwise a tenth of a degree is as fine as it goes.
    auto stepped = [&](double degrees) {
        return m_modelShift ? layer3d::steppedAngle(degrees, 15.0) : std::round(degrees * 10.0) / 10.0;
    };
    Layer::Model3D live = m_modelStart;
    switch (m_modelDrag) {
    case ModelMove:
        live.x = m_modelStart.x + d.x();
        live.y = m_modelStart.y + d.y();
        break;
    case ModelScale: {
        // About the corner opposite the one taken, as a drawing's box: evenly, the model drawn again.
        // SHIFT (the user's B after hand test PG, 2026-12-03): about the model's own centre - the middle of
        // its rings - so it grows or shrinks evenly towards that point and stays where it stands. Read at
        // every move, as Shift's steps on a ring are: let go of Shift and the opposite corner holds again.
        const QPointF corners[4] = {m_modelBoxStart.topLeft(), m_modelBoxStart.topRight(),
                                    m_modelBoxStart.bottomRight(), m_modelBoxStart.bottomLeft()};
        const QPointF c0 = modelCentreC(m_modelStart);
        const QPointF anchor = m_modelShift ? c0 : corners[(qBound(0, m_modelCorner, 3) + 2) % 4];
        const double r0 = QLineF(anchor, m_modelPressP).length(), r1 = QLineF(anchor, p).length();
        if (r0 > 1e-3) {
            const double scale = qBound(0.02, m_modelStart.scale * r1 / r0, 50.0), by = scale / m_modelStart.scale;
            const QPointF c1 = anchor + (c0 - anchor) * by;
            live.scale = scale;
            live.x = m_modelStart.x + (c1.x() - c0.x());
            live.y = m_modelStart.y + (c1.y() - c0.y());
        }
        break;
    }
    case ModelOrbit: {
        const double turned = qRadiansToDegrees(QPointF::dotProduct(d, level) / radius) * (m_modelBack ? -1.0 : 1.0);
        const double made = stepped(m_modelStart.orbit - turned);
        m_modelSwept = made - m_modelStart.orbit;
        live.orbit = layer3d::wrappedAngle(made);
        break;
    }
    case ModelTilt: {
        const double turned = qRadiansToDegrees(QPointF::dotProduct(d, up) / radius);
        live.tilt = layer3d::boundedTilt(stepped(m_modelStart.tilt - turned));
        m_modelSwept = live.tilt - m_modelStart.tilt;
        break;
    }
    case ModelRoll: {
        const QPointF c = modelCentreC(m_modelStart);
        const double at = std::atan2(-(p.y() - c.y()), p.x() - c.x());
        m_modelRollRaw += std::remainder(at - m_modelRollLast, 2.0 * M_PI);
        m_modelRollLast = at;
        const double made = stepped(m_modelStart.roll + qRadiansToDegrees(m_modelRollRaw));
        m_modelSwept = made - m_modelStart.roll;
        live.roll = layer3d::wrappedAngle(made);
        break;
    }
    case ModelFree:
        // Orbit and tilt together; the roll is left alone, so the horizon stays as level as it was.
        live.orbit = layer3d::wrappedAngle(
            stepped(m_modelStart.orbit - qRadiansToDegrees(QPointF::dotProduct(d, level) / radius)));
        live.tilt = layer3d::boundedTilt(
            stepped(m_modelStart.tilt - qRadiansToDegrees(QPointF::dotProduct(d, up) / radius)));
        break;
    default:
        break;
    }
    if (live != m_modelLive) {
        m_modelLive = live;
        emit modelDragged(m_panel->activeLayerIndex, live);
    }
    update();
}

void DrawingCanvas::modelRelease(bool cancelled)
{
    if (m_modelDrag == ModelNone)
        return;
    const int part = int(m_modelDrag);
    const Layer::Model3D made = cancelled ? m_modelStart : m_modelLive;
    m_modelDrag = ModelNone;
    m_modelShift = false;
    m_modelGrid.clear();
    m_modelHorizon = QLineF();
    m_modelSightNow = false;
    m_cornerShapeHeld = Qt::ArrowCursor;
    emit modelDragEnded(m_panel ? m_panel->activeLayerIndex : -1, m_modelStart, made, part, cancelled);
    update();
    queueNoteBarSync();
    refreshToolCursor(); // the corner's arrow, held through the drag, gives way to what is under the pen now
    syncWindowCursor();
}

void DrawingCanvas::setModelSight(const QVector<QLineF> &grid, const QLineF &horizon, bool showNow)
{
    m_modelGrid = grid;
    m_modelHorizon = horizon;
    m_modelSightNow = showNow;
    update();
}

void DrawingCanvas::setGizmoSize(int px)
{
    px = qBound(kGizmoLeast, px, kGizmoMost);
    if (px == m_gizmoSize)
        return;
    m_gizmoSize = px;
    sankoSettings().setValue(QStringLiteral("canvas/gizmo3D/size"), px); // remembered on this computer
    update();
    queueNoteBarSync();
}

bool DrawingCanvas::gizmoResizeMode() const
{
    // (The Camera tool in a 3D scene has the gizmo too, round 4B.)
    if (m_gizmoResize && !modelMode() && !shotCamera3D(shotCameraView()))
        m_gizmoResize = false; // another tool, another layer: the mode is left
    return m_gizmoResize;
}

bool DrawingCanvas::toggleGizmoResize()
{
    const bool camera = shotCamera3D(shotCameraView());
    if ((!modelMode() && !camera) || m_modelDrag != ModelNone || (camera && m_camDrag >= 0))
        return false;
    m_gizmoResize = !m_gizmoResize;
    update();
    queueNoteBarSync();
    return true;
}

bool DrawingCanvas::stepGizmoSize(int direction)
{
    if (!gizmoResizeMode())
        return false;
    setGizmoSize(m_gizmoSize + (direction < 0 ? -kGizmoStep : kGizmoStep));
    return true;
}

QString DrawingCanvas::modelReadoutText() const
{
    const QString dot = QStringLiteral(" ") + QChar(0x00B7) + QStringLiteral(" ");
    switch (m_modelDrag) {
    case ModelOrbit:
        return QStringLiteral("orbit ") + degreesText(m_modelLive.orbit);
    case ModelTilt:
        return QStringLiteral("tilt ") + degreesText(m_modelLive.tilt);
    case ModelRoll:
        return QStringLiteral("roll ") + degreesText(m_modelLive.roll);
    case ModelFree:
        return QStringLiteral("orbit ") + degreesText(m_modelLive.orbit) + dot + QStringLiteral("tilt ")
            + degreesText(m_modelLive.tilt);
    default:
        return QString();
    }
}

QString DrawingCanvas::modelNoteText() const
{
    const Layer *layer = modelLayer();
    if (!layer)
        return QString();
    if (gizmoResizeMode())
        return QStringLiteral("Gizmo Resize: [ smaller, ] bigger - the rings are %1 px across - Insert to leave")
            .arg(m_gizmoSize);
    const QString name = layer->name.isEmpty() ? QStringLiteral("the model") : layer->name;
    const QString shift = QStringLiteral(" - Shift: 15") + QChar(0x00B0) + QStringLiteral(" steps");
    switch (m_modelDrag != ModelNone ? m_modelDrag : m_modelHover) {
    case ModelOrbit:
        return QStringLiteral("Orbit ring: drag along it to turn %1 on its base").arg(name) + shift;
    case ModelTilt:
        return QStringLiteral("Tilt ring: drag up or down to see %1 from higher or lower").arg(name) + shift;
    case ModelRoll:
        return QStringLiteral("Roll ring: drag around it to turn the picture") + shift;
    case ModelFree:
        return QStringLiteral("Free turn: left and right orbit %1, up and down tilt it").arg(name) + shift;
    default:
        return QString();
    }
}

QString DrawingCanvas::modelRestNoteText() const
{
    const Layer *layer = modelLayer();
    if (!layer)
        return QString();
    const Layer::Model3D m = modelNow();
    const QString dot = QStringLiteral("  ") + QChar(0x00B7) + QStringLiteral("  ");
    QString text = (layer->name.isEmpty() ? QStringLiteral("3D layer") : layer->name) + dot + QStringLiteral("3D view")
        + dot + QStringLiteral("orbit %1, tilt %2, roll %3, lens %4 mm")
              .arg(degreesText(m.orbit), degreesText(m.tilt), degreesText(m.roll))
              .arg(qRound(m.lens));
    if (qAbs(m.scale - 1.0) > 0.005)
        text += QStringLiteral(", size %1 %").arg(qRound(m.scale * 100.0));
    // Its look when it is not the plain one (round 3D): "... lens 35 mm  ·  Outline look"; and its lines over
    // the look (round 3E): "...  ·  Clay look with lines", "...  ·  lines".
    const bool lines = m.lines && m.look != 3;
    if (m.look != 0)
        text += dot + layer3d::lookName(m.look) + QStringLiteral(" look") + (lines ? QStringLiteral(" with lines") : QString());
    else if (lines)
        text += dot + QStringLiteral("lines");
    return text;
}

QPointF DrawingCanvas::modelCentreForTest() const
{
    return modelLayer() ? modelGizmoPoint(modelNow(), 0.0, 0.0) : QPointF();
}

QPolygonF DrawingCanvas::modelBoxForTest() const
{
    return modelBoxW();
}

QPointF DrawingCanvas::modelRingPointForTest(ModelPart ring, double along) const
{
    if (!modelLayer())
        return QPointF();
    const Layer::Model3D m = modelNow();
    const double tilt = qDegreesToRadians(m.tilt), roll = qDegreesToRadians(m.roll);
    const double cr = std::cos(roll), sr = std::sin(roll);
    auto at = [&](double x, double y) { return modelGizmoPoint(m, x * cr - y * sr, x * sr + y * cr); };
    if (ring == ModelOrbit) { // degrees round the ring: 0 its right end, 90 the point nearest the eye
        const double a = qDegreesToRadians(along);
        return at(std::cos(a), -std::sin(a) * std::sin(tilt));
    }
    if (ring == ModelTilt) // -1 .. 1 up the band
        return at(0.0, along);
    const double a = qDegreesToRadians(along); // roll: degrees round the circle, 0 right, 90 up
    return modelGizmoPoint(m, std::cos(a), std::sin(a));
}

DrawingCanvas::ModelPart DrawingCanvas::modelHitForTest(const QPointF &widgetPos, Qt::KeyboardModifiers mods) const
{
    return modelHit(widgetPos, mods);
}

void DrawingCanvas::paintModelGizmo(QPainter &painter) const
{
    m_modelGridPainted = m_modelRingsPainted = m_modelBoxPainted = false;
    m_modelTicksPainted = 0;
    gizmoResizeMode(); // left behind with the Move tool or the 3D layer
    const Layer *layer = modelLayer();
    if (!layer)
        return;
    const Layer::Model3D now = modelNow();
    const bool turning = m_modelDrag >= ModelOrbit;
    const bool placing = m_modelDrag == ModelMove || m_modelDrag == ModelScale;
    const QTransform toWidget = modelToWidget();
    const QColor accent(0x7c, 0x6e, 0xf6);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    // WHILE IT IS TURNED: the ground's grid and the horizon, over the paper only - and gone when the
    // pen lifts (the page gives them, from the 3D host).
    if ((turning || m_modelSightNow) && (!m_modelGrid.isEmpty() || !m_modelHorizon.isNull())) {
        painter.save();
        QPainterPath paper;
        paper.addPolygon(viewTransform().map(QPolygonF(QRectF(QPointF(0, 0), QSizeF(canvasSize())))));
        painter.setClipPath(paper);
        painter.setPen(QPen(QColor(0x8f, 0xd3, 0xff, 210), 1.0));
        for (const QLineF &line : m_modelGrid)
            painter.drawLine(toWidget.map(line));
        if (!m_modelHorizon.isNull()) {
            const QColor ink(0x1f, 0x6b, 0xa8);
            const QLineF horizon = toWidget.map(m_modelHorizon);
            painter.setPen(QPen(ink, 1.4));
            painter.drawLine(horizon);
            // Its name, where it comes onto the paper from the left.
            const QRectF seen = paper.boundingRect() & QRectF(rect());
            if (qAbs(horizon.dx()) > 1.0 && !seen.isEmpty()) {
                const double x = seen.left() + 6.0;
                const double y = horizon.y1() + (x - horizon.x1()) * horizon.dy() / horizon.dx();
                QFont f = font();
                f.setPixelSize(10);
                f.setWeight(QFont::DemiBold);
                painter.setFont(f);
                painter.setPen(ink);
                painter.drawText(QPointF(x, y - 5.0), QStringLiteral("horizon"));
            }
        }
        painter.restore();
        m_modelGridPainted = true;
    }

    // THE BOX: the picture's bounds and four corner handles (an animated layer paints its keys' box
    // itself). Hidden while a ring is dragged.
    if (!turning && !poseMode()) {
        const QPolygonF box = modelBoxW();
        if (box.size() >= 4) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(accent, 1.5));
            painter.drawPolygon(box);
            for (int i = 0; i < 4; ++i) {
                painter.setBrush(Qt::white);
                painter.setPen(QPen(accent, 1.5));
                painter.drawRect(QRectF(box.at(i).x() - 4, box.at(i).y() - 4, 8, 8));
            }
            m_modelBoxPainted = true;
        }
    }

    // THE RINGS. Hidden while the box moves or sizes the model.
    if (!placing) {
        const ModelRings rings = modelRings(now, !turning);
        auto ring = [&](const QVector<QPolygonF> &lines, const QColor &colour, double width, double strength) {
            if (lines.isEmpty() || strength <= 0.0)
                return;
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(0, 0, 0, qRound(115 * strength)), width + 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            for (const QPolygonF &line : lines)
                painter.drawPolyline(line);
            QColor c = colour;
            c.setAlphaF(strength);
            painter.setPen(QPen(c, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            for (const QPolygonF &line : lines)
                painter.drawPolyline(line);
        };
        // The one in hand or under the pen is 3 px at full strength, the others fainter.
        const ModelPart lit = turning ? m_modelDrag : m_modelHover;
        auto widthOf = [&](ModelPart part) { return lit == part ? 3.0 : 2.0; };
        auto strengthOf = [&](ModelPart part) {
            if (turning)
                return m_modelDrag == part ? 1.0 : m_modelDrag == ModelFree ? 0.4 : 0.0;
            return lit >= ModelOrbit && lit <= ModelRoll ? (lit == part ? 1.0 : 0.35) : 0.92;
        };
        // The wedge the ring has been turned through, from where it was taken.
        if (turning && qAbs(m_modelSwept) > 0.05 && (m_modelDrag == ModelOrbit || m_modelDrag == ModelRoll)) {
            const QPolygonF &round = m_modelDrag == ModelOrbit ? rings.greenAll : rings.blueAll;
            const bool open = m_modelDrag == ModelRoll || std::abs(std::sin(qDegreesToRadians(now.tilt))) * rings.radius >= 6.0;
            if (open && round.size() == kRingPoints + 1) {
                const double from = m_modelGrabAt / (2.0 * M_PI) * kRingPoints;
                const double span = qBound(-double(kRingPoints), m_modelSwept / 360.0 * kRingPoints, double(kRingPoints));
                auto pointAt = [&](double index) {
                    const double wrapped = index - std::floor(index / kRingPoints) * kRingPoints;
                    const int i = int(std::floor(wrapped));
                    const double part = wrapped - i;
                    return round.at(i) + (round.at(i + 1) - round.at(i)) * part;
                };
                QPolygonF wedge;
                wedge << rings.centre;
                const int steps = qMax(2, int(std::ceil(qAbs(span))));
                for (int i = 0; i <= steps; ++i)
                    wedge << pointAt(from + span * i / steps);
                QColor fill = m_modelDrag == ModelOrbit ? kRingGreen : kRingBlue;
                fill.setAlpha(70);
                painter.setPen(Qt::NoPen);
                painter.setBrush(fill);
                painter.drawPolygon(wedge);
            }
        }
        // Shift: the 15 degree steps, ticked round the ring in hand (not round a ring seen from its edge:
        // every tick would lie on its line).
        const bool ringOpen = m_modelDrag == ModelRoll
            || std::abs(std::sin(qDegreesToRadians(now.tilt))) * rings.radius >= 6.0;
        if (turning && m_modelShift && ringOpen && (m_modelDrag == ModelOrbit || m_modelDrag == ModelRoll)) {
            const QPolygonF &round = m_modelDrag == ModelOrbit ? rings.greenAll : rings.blueAll;
            QColor ink = m_modelDrag == ModelOrbit ? kRingGreen.darker(140) : kRingBlue.darker(140);
            painter.setPen(QPen(ink, 1.2));
            for (int i = 0; i < kRingPoints && round.size() == kRingPoints + 1; i += 4) {
                const QPointF out = round.at(i) - rings.centre;
                const double length = std::hypot(out.x(), out.y());
                if (length < 4.0)
                    continue;
                const QPointF unit = out / length;
                painter.drawLine(round.at(i) + unit * 4.0, round.at(i) + unit * (i % 24 == 0 ? 12.0 : 8.0));
                ++m_modelTicksPainted;
            }
        }
        ring(rings.blue, kRingBlue, widthOf(ModelRoll), strengthOf(ModelRoll));
        ring(rings.greenBack, kRingGreen, widthOf(ModelOrbit), strengthOf(ModelOrbit) * 0.4);
        ring(rings.greenFront, kRingGreen, widthOf(ModelOrbit), strengthOf(ModelOrbit));
        ring(rings.red, kRingRed, widthOf(ModelTilt), strengthOf(ModelTilt));
        m_modelRingsPainted = true; // (3C's: the camera's own rings are paintCamera3DRings)
        // The readout at the pointer: the number that is changing.
        if (const QString text = modelReadoutText(); !text.isEmpty()) {
            painter.setFont(camChipFont(font()));
            const QFontMetricsF fm(painter.font());
            const double w = qCeil(fm.horizontalAdvance(text) + 20.0);
            QRectF r(m_modelPointerW + QPointF(14, 10), QSizeF(w, 24));
            r.moveLeft(qBound(4.0, r.left(), width() - w - 4.0));
            r.moveTop(qBound(4.0, r.top(), height() - 28.0));
            paintCamChip(painter, r, text, QColor(0x16, 0x16, 0x16), QColor(0x2a, 0x2a, 0x2a), QColor(0xdd, 0xdd, 0xdd), false);
        }
    }
    painter.restore();
}

// --- The Camera tool in a 3D scene (Camera Phase 4, round 4B) -----------------------------------------------------
// Figma C4-1 section 2 and the user's answers 1 and 2. The canvas looks through the camera: the frame holds still at the
// base framing and the set moves under it (paintCamera3DView). The 3C gizmo is reused to aim the camera: its rings stand
// round the frame's centre as a model's would there - the green ring level with the set as the camera sees it (it opens
// as the camera tilts), all three turned with the picture by the roll - and here they turn the camera, not the set.

Layer::Model3D DrawingCanvas::camera3DRingsAs(const shotcam::CameraState &s) const
{
    Layer::Model3D m; // at the frame's centre (x, y 0): modelGizmoPoint's place for it
    if (s.view3D) {
        m.tilt = -s.view3D->camera.tilt; // aimed down, the camera sees its level ring from above, as an eye above a model
        m.roll = s.view3D->camera.roll;  // the picture turns the other way from the frame, as a model's picture by its roll
    }
    return m;
}

int DrawingCanvas::camera3DRingHit(const QPointF &widgetPos, Qt::KeyboardModifiers mods) const
{
    const ShotCameraView v = shotCameraView();
    if (!shotCamera3D(v))
        return -1;
    const ModelRings rings = modelRings(camera3DRingsAs(shotCameraShownState(v)), true);
    if ((mods & Qt::AltModifier) && QLineF(rings.centre, widgetPos).length() <= rings.radius)
        return kCamFree;
    const double toGreen = qMin(distanceToLines(rings.greenFront, widgetPos), distanceToLines(rings.greenBack, widgetPos));
    const double toRed = distanceToLines(rings.red, widgetPos), toBlue = distanceToLines(rings.blue, widgetPos);
    const double nearest = qMin(toGreen, qMin(toRed, toBlue));
    if (nearest > kRingGrab)
        return -1; // inside the circle off the rings: the frame's own (a slide)
    return nearest == toGreen ? kCamPan : (nearest == toRed ? kCamTilt : kCamRoll);
}

shotcam::CameraState DrawingCanvas::shotCamera3DDragState(const QPointF &widgetPos, bool shift, int *stoppedBy) const
{
    if (stoppedBy)
        *stoppedBy = -1;
    shotcam::CameraState s = m_camStart;
    if (!m_camStart.view3D || !m_panel)
        return s;
    const shotcam::World &world = m_camStart.view3D->world;
    const shotcam::CameraState3D start = m_camStart.view3D->camera;
    shotcam::CameraState3D cam = start;
    const QPointF cp = toCanvasF(widgetPos), d = cp - m_camPressCanvas; // the held frame's pixels are the stage's
    const QPointF c = stage().frameCentre();
    auto stepped = [shift](double degrees) {
        return shift ? layer3d::steppedAngle(degrees, 15.0) : std::round(degrees * 10.0) / 10.0;
    };
    // The gizmo's radius in the stage's pixels, and the picture's level and up on the canvas (y down), turned by the roll.
    const QTransform t = viewTransform();
    const double k = std::sqrt(std::abs(t.determinant()));
    const double radius = k > 1e-9 ? m_gizmoSize * 0.5 / k : m_gizmoSize * 0.5;
    const double roll = qDegreesToRadians(start.roll);
    const QPointF level(std::cos(roll), -std::sin(roll)), up(-std::sin(roll), -std::cos(roll));
    if (m_camDrag == kCamSelf) {
        // THE CAMERA ON THE PLAN (Top View, round 4D2): it goes with the pen, at its own height; it keeps its aim, or stays
        // turned to its target.
        cam.place = start.place + planSlide(widgetPos, shift);
        cam = shotcam::withAim(cam);
    } else if (m_camDrag == 0) {
        // SLIDE (Truck and Crane): THE ROOM FOLLOWS THE PEN - what is under the pen moves with it, so the camera goes the
        // opposite way (the user's answer 5 to Figma C4-3, 2026-12-15; until then the camera went the pointer's way).
        cam = shotcam::slidCamera(start, world, d);
    } else if (m_camDrag >= 1 && m_camDrag <= 4) {
        // PUSH IN OR PULL OUT: as a 2D corner - the frame's corner out from its centre is a wider shot.
        const double d0 = QLineF(c, m_camPressCanvas).length(), d1 = QLineF(c, cp).length();
        if (d0 > 1e-6 && d1 > 1e-6)
            cam = shotcam::pushedCamera(start, world, shotcam::planeZoom(start, world) * d0 / d1);
    } else if (m_camDrag >= 5 && m_camDrag <= 8) {
        // ROLL, outside a corner: as a 2D frame turned round its centre that way.
        const double a0 = std::atan2(m_camPressCanvas.y() - c.y(), m_camPressCanvas.x() - c.x());
        const double a1 = std::atan2(cp.y() - c.y(), cp.x() - c.x());
        double r = start.roll + qRadiansToDegrees(a1 - a0);
        if (shift)
            r = std::round(r / 15.0) * 15.0;
        cam.roll = shotcam::normalisedAngle(r);
    } else if (m_camDrag == kCamPan) {
        // THE GREEN RING: dragged right, the camera turns right. One radius of the ring is one radian. (Turned by hand it
        // looks at no target any more, as with the red band and the free turn: round 4C.)
        cam = shotcam::withoutTarget(start);
        cam.pan = layer3d::wrappedAngle(stepped(start.pan + qRadiansToDegrees(QPointF::dotProduct(d, level) / radius)));
    } else if (m_camDrag == kCamTilt) {
        // THE RED BAND: dragged up, the camera aims higher.
        cam = shotcam::withoutTarget(start);
        cam.tilt = layer3d::boundedTilt(stepped(start.tilt + qRadiansToDegrees(QPointF::dotProduct(d, up) / radius)));
    } else if (m_camDrag == kCamRoll) {
        // THE BLUE CIRCLE: the picture turns by the angle the pointer has gone round.
        cam.roll = stepped(start.roll + qRadiansToDegrees(m_camRollRaw));
    } else if (m_camDrag == kCamFree) {
        // ALT INSIDE THE BLUE CIRCLE: left and right pan, up and down tilt; the roll is left alone.
        cam = shotcam::withoutTarget(start);
        cam.pan = layer3d::wrappedAngle(stepped(start.pan + qRadiansToDegrees(QPointF::dotProduct(d, level) / radius)));
        cam.tilt = layer3d::boundedTilt(stepped(start.tilt + qRadiansToDegrees(QPointF::dotProduct(d, up) / radius)));
    }
    // STAY INSIDE ARTWORK (Figma C4-1 section 2): kept while the camera only slides, travels and rolls - Phase 2C's
    // limits on its 2D twin (the page greys the switch, and sends it off, once a key turns the camera).
    shotcam::CameraState twin;
    double lensTimes = 0.0;
    if (shotCameraView().stayInside && shotcam::to2D(cam, world, &twin, &lensTimes) && lensTimes == 1.0) {
        twin.cx += m_panel->keyShift.x();
        twin.cy += m_panel->keyShift.y();
        const shotcam::CameraState held = shotcam::clampInside(twin, stage(), m_camEdges, stoppedBy);
        if (!(held == twin)) {
            shotcam::CameraState back = held;
            back.cx -= m_panel->keyShift.x();
            back.cy -= m_panel->keyShift.y();
            const double lens = cam.lens;
            cam = shotcam::from2D(back, world);
            cam.lens = lens;
        }
    }
    if (cam == start)
        return s;
    auto view = std::make_shared<shotcam::View3D>(*m_camStart.view3D);
    view->camera = cam;
    view->exact2D = false; // drawn through the 3D drawing while it moves
    const shotcam::CameraState near2D = shotcam::nearest2D(cam, world); // the keys' space...
    s.cx = near2D.cx + m_panel->keyShift.x();                            // ...on this panel's stage
    s.cy = near2D.cy + m_panel->keyShift.y();
    s.zoom = near2D.zoom;
    s.rotation = near2D.rotation;
    s.view3D = view;
    return s;
}

QString DrawingCanvas::shotCamera3DReadout() const
{
    if (m_camDrag < 1 || !m_camLive.view3D)
        return QString();
    const shotcam::CameraState3D &c = m_camLive.view3D->camera;
    const QString dot = QStringLiteral(" ") + QChar(0x00B7) + QStringLiteral(" ");
    if (m_camDrag <= 4) // a corner: the picture plane's zoom, as a 2D corner's "1.25x"
        return QString::number(shotcam::planeZoom(c, m_camLive.view3D->world), 'f', 2) + QChar(0x00D7);
    if (m_camDrag <= 8) // outside a corner: the roll's angle, as a 2D turn's
        return QString::number(c.roll, 'f', 1) + QChar(0x00B0);
    switch (m_camDrag) {
    case kCamPan:
        return QStringLiteral("pan ") + degreesText(c.pan);
    case kCamTilt:
        return QStringLiteral("tilt ") + degreesText(c.tilt);
    case kCamRoll:
        return QStringLiteral("roll ") + degreesText(c.roll);
    case kCamFree:
        return QStringLiteral("pan ") + degreesText(c.pan) + dot + QStringLiteral("tilt ") + degreesText(c.tilt);
    case kCamPathKey: // a key's point in Top View (round 4D): metres right of the base camera, and in front of it
        return onFloorText(m_pathLive);
    case kCamSelf: // ...the camera itself the same (round 4D2)
        return onFloorText(c.place);
    case kCamCard: // ...a card: its Depth, and how far that is
        return quotedName(m_setName) + dot + QStringLiteral("Depth %1%").arg(qRound(m_setMove.depth * 100.0)) + dot
            + metresText(shotcam::metresAtDepth(m_setMove.depth, m_camLive.view3D->world));
    case kCamModel:
        return quotedName(m_setName) + dot + onFloorText(modelInHandAt());
    default:
        return QString();
    }
}

void DrawingCanvas::shotCameraCancelDrag()
{
    // Esc (round 4B, Figma C4-1 section 2: "Esc puts the camera back"): the drag ends with nothing written.
    if (m_camDrag < 0)
        return;
    if (m_camDrag >= kCamPathKey) // (what is in hand in Top View goes back, rounds 4D and 4D2)
        setDragOver();
    m_camDrag = -1;
    m_camLive = m_camStart;
    update();
    queueNoteBarSync();
    shotCameraUpdateCursor(shotCameraHitTest(m_pointerPos));
}

bool DrawingCanvas::paintCamera3DView(QPainter &painter, const ShotCameraView &v, double at)
{
    // THE SET THROUGH THE CAMERA, the frame at the base framing: the frame's own picture in the middle, and round it, as
    // far as the canvas shows (up to three frames across), what the same camera sees with a lens that much shorter.
    // Painted in the stage's pixels (the painter's world is the view). Half size while a drag is under way.
    const shotcam::CameraState s = shotCameraShownState(v);
    if (!s.view3D || !m_panel)
        return false;
    const shotcam::Stage st = stage();
    const QSizeF fs(st.frame);
    if (fs.isEmpty())
        return false;
    const QPointF c = st.frameCentre();
    const QTransform t = viewTransform();
    double times = 1.0;
    const QPolygonF seen = t.inverted().map(QPolygonF(QRectF(rect())));
    for (const QPointF &p : seen)
        times = qMax(times, qMax(2.0 * std::abs(p.x() - c.x()) / fs.width(), 2.0 * std::abs(p.y() - c.y()) / fs.height()));
    times = qMin(times, 3.0);
    const QRectF area(c.x() - fs.width() * times / 2.0, c.y() - fs.height() * times / 2.0, fs.width() * times,
                      fs.height() * times);
    double scale = std::sqrt(std::abs(t.determinant())) * devicePixelRatioF();
    if (m_camDrag >= 0)
        scale /= 2.0;
    QSizeF px = area.size() * scale;
    const double most = 4096.0;
    if (px.width() > most || px.height() > most)
        px *= most / qMax(px.width(), px.height());
    const QSize out(qMax(2, qRound(px.width())), qMax(2, qRound(px.height())));
    // DRAWING THROUGH THE CAMERA (round 4E2): while a stroke is drawn and until it is published, the set as it was at the
    // press, held still; the stroke itself is drawn over it on the card (paintThroughPreview). Then drawn anew.
    const bool held = m_throughHold && (m_brushStroke || m_paintCommitPending || !m_pendingPreview.isNull())
        && !m_throughPicture.isNull();
    if (!held)
        m_throughHold = false;
    const QImage picture = held ? m_throughPicture : shotcam::viewThrough3D(*m_panel, st, s, times, out, at);
    if (picture.isNull())
        return false;
    const QRectF drawnAt = held ? m_throughArea : area;
    painter.drawImage(drawnAt, picture);
    const bool through = drawsThroughCamera();
    if (!held && through) {
        m_throughPicture = picture;
        m_throughArea = area;
        // (Round 4E2b, answer 2: made again with each new picture, and for another layer.)
        if (picture.cacheKey() != m_throughBuiltFrom || m_panel->activeLayerIndex != m_throughBuiltLayer) {
            m_throughBuiltFrom = picture.cacheKey();
            m_throughBuiltLayer = m_panel->activeLayerIndex;
            buildThroughHidden(st, s, times, out, at, area);
        }
    }
    // THE HIDDEN PART AT 30 % (round 4E2b; the user's answer 2 to C4-8): the set with the card not hiding, over the part
    // of it a nearer 3D object hides - where nothing of the card is, the two pictures are one, so only its art shows
    // through. The film still hides it.
    if (through && !m_throughWhole.isNull() && !m_throughHidden.isEmpty()) {
        painter.save();
        painter.setClipPath(m_throughHidden, Qt::IntersectClip);
        painter.setOpacity(0.3);
        painter.drawImage(drawnAt, m_throughWhole);
        painter.restore();
    }
    m_cam3DViewPainted = true;
    return true;
}

void DrawingCanvas::buildThroughHidden(const shotcam::Stage &st, const shotcam::CameraState &s, double times,
                                       const QSize &out, double at, const QRectF &area)
{
    // The selected card's part a nearer 3D object hides in the picture through the camera (`out` px covering `area`, the
    // frame its middle 1/times each way), as the film hides it: only a card that hides behind 3D objects (its own choice,
    // or the scene's Depth-Tested), in a panel with a 3D model.
    m_throughWhole = QImage();
    m_throughHidden = QPainterPath();
    const Layer *layer = m_panel ? m_panel->activeLayer() : nullptr;
    if (!layer || !s.view3D || out.isEmpty() || !shotcam::panelHasModels(*m_panel))
        return;
    const int own = shotcam::hides3DOf(*m_panel, *layer);
    if (!(own >= 0 ? own == 1 : s.view3D->depthTested))
        return;
    const QRectF frameIn((out.width() - out.width() / times) / 2.0, (out.height() - out.height() / times) / 2.0,
                         out.width() / times, out.height() / times);
    const Panel standing = m_panel->cardsWalk() ? m_panel->standingInSet(at) : *m_panel; // (cards where they walk to)
    const QImage mask = shotcam::hidden3D(standing, st, *s.view3D, out, frameIn).value(m_panel->activeLayerIndex);
    if (mask.isNull())
        return;
    // 255 where hidden: each row's runs one rectangle (as drawingViewHidden), then to the stage.
    const QImage mono = mask.convertToFormat(QImage::Format_Grayscale8);
    QVector<QRect> runs;
    for (int y = 0; y < mono.height(); ++y) {
        const uchar *row = mono.constScanLine(y);
        for (int x = 0; x < mono.width();) {
            if (row[x] < 128) {
                ++x;
                continue;
            }
            const int from = x;
            while (x < mono.width() && row[x] >= 128)
                ++x;
            runs.append(QRect(from, y, x - from, 1));
        }
    }
    if (runs.isEmpty())
        return;
    QRegion region;
    region.setRects(runs.constData(), int(runs.size()));
    QPainterPath inPicture;
    inPicture.addRegion(region);
    QTransform toStage;
    toStage.translate(area.x(), area.y());
    toStage.scale(area.width() / mono.width(), area.height() / mono.height());
    m_throughHidden = toStage.map(inPicture);
    // The set with this card (or its folder, whose choice it follows) not hiding.
    Panel whole = *m_panel;
    const Layer *folder = m_panel->groupOf(*layer);
    for (Layer &l : whole.layers)
        if (l.id == (folder ? folder->id : layer->id))
            l.hides3D = 0;
    m_throughWhole = shotcam::viewThrough3D(whole, st, s, times, out, at, false);
}

// --- Draw Through the Camera (round 4E2, 2026-12-20; Figma C4-1 section 5, C4-8) ------------------------------------
// The switch is View > Draw Through the Camera. In a 3D scene, with the Brush, the Eraser or Fill on a card, the canvas
// is the Camera tool's picture of the set at the playhead (the frame at the base framing, the set round it), and a
// stroke's every point is carried from where the pen is, along the line of sight, onto the card's plane and back
// through its motion to its own paper (shotcam::cardPixelThrough): it lands where it is seen. A card seen almost
// edge-on, or behind the camera, refuses the press in amber. Nothing of it writes a camera key.

void DrawingCanvas::setDrawThroughCamera(bool on)
{
    if (m_drawThroughCamera == on)
        return;
    m_drawThroughCamera = on;
    m_throughHold = false;
    m_throughPicture = QImage();
    m_throughWhole = QImage(); // (round 4E2b)
    m_throughHidden = QPainterPath();
    m_throughBuiltFrom = 0;
    m_throughBuiltLayer = -1;
    update();
    queueNoteBarSync();
}

bool DrawingCanvas::drawsThroughCamera() const
{
    if (!m_drawThroughCamera || m_stageMode || !m_panel || !(m_tool == Brush || m_tool == Eraser || m_tool == Fill))
        return false;
    const Layer *layer = m_panel->activeLayer();
    if (!layer || layer->is3D() || isGroupLayer(*layer) || layer->type == QLatin1String("background"))
        return false;
    const ShotCameraView v = shotCameraView();
    // (Round 4E2b, the user's answer 1 to C4-8: in a 2D scene too - what the Camera tool shows. Until then:
    // `return v.valid && v.state.view3D && shotcam::hasDraw3D();`)
    return v.valid && (v.state.view3D ? shotcam::hasDraw3D() : true);
}

// IN A 2D SCENE (round 4E2b; Figma C4-8 section 1, the user's answer 1): the Camera tool's view - every layer where the
// film has it at the playhead (shotcam::drawStage through the camera, when the panel is painted layer by layer) - and a
// point there carried back onto the layer's paper through the one transform drawStage draws it with
// (shotcam::layerPlacement: its keys' move, turn and size, its folder's, its depth's place). A panel drawn flat shows
// every layer as drawn: the point is under the pen. A layer the camera has passed (not drawn) says Behind.
int DrawingCanvas::throughCameraPoint2D(const QPointF &widgetPos, const shotcam::CameraState &s, QPointF *layerPixel,
                                        QTransform *paperToStage) const
{
    const shotcam::Stage st = stage();
    if (!shotcam::layeredPaint(*m_panel, s, st)) {
        if (layerPixel)
            *layerPixel = toCanvasF(widgetPos);
        if (paperToStage)
            *paperToStage = QTransform();
        return int(shotcam::ThroughCamera::Lands);
    }
    const MotionView mv = motionView();
    QTransform toStage;
    if (!shotcam::layerPlacement(*m_panel, m_panel->activeLayerIndex, s, st, mv.valid ? mv.at : 0.0,
                                 shotcam::PoseOverride(), &toStage))
        return int(shotcam::ThroughCamera::Behind);
    bool invertible = false;
    const QTransform back = toStage.inverted(&invertible);
    if (!invertible)
        return int(shotcam::ThroughCamera::Missed);
    if (layerPixel)
        *layerPixel = back.map(viewTransform().inverted().map(widgetPos));
    if (paperToStage)
        *paperToStage = toStage;
    return int(shotcam::ThroughCamera::Lands);
}

int DrawingCanvas::throughCameraPoint(const QPointF &widgetPos, QPointF *layerPixel) const
{
    const ShotCameraView v = shotCameraView();
    const shotcam::CameraState s = v.valid ? shotCameraShownState(v) : shotcam::CameraState();
    const Layer *layer = m_panel ? m_panel->activeLayer() : nullptr;
    if (v.valid && layer && !s.view3D) // (round 4E2b: a 2D scene)
        return throughCameraPoint2D(widgetPos, s, layerPixel, nullptr);
    if (!s.view3D || !layer)
        return int(shotcam::ThroughCamera::Missed);
    const shotcam::Stage st = stage();
    const QSizeF fs(st.frame);
    const shotcam::World &world = s.view3D->world;
    if (fs.isEmpty() || world.frame.isEmpty())
        return int(shotcam::ThroughCamera::Missed);
    // The frame is at the base framing (paintCamera3DView): a stage pixel's offset from its centre is the frame's.
    const QPointF onStage = viewTransform().inverted().map(widgetPos);
    const QPointF fromCentre = (onStage - st.frameCentre()) * (world.frame.width() / fs.width());
    const MotionView mv = motionView();
    return int(shotcam::cardPixelThrough(*m_panel, *layer, mv.valid ? mv.at : 0.0, s.view3D->camera, world, fromCentre,
                                         layerPixel));
}

int DrawingCanvas::throughCameraPointForTest(const QPointF &widgetPos, QPointF *layerPixel) const
{
    return drawsThroughCamera() ? throughCameraPoint(widgetPos, layerPixel) : -1;
}

bool DrawingCanvas::throughCameraPress(const QPointF &widgetPos, QPointF *layerPixel)
{
    // A press through the camera: where it lands, and the card's paper on the stage for the stroke's live picture. A card
    // seen almost edge-on or behind the camera refuses it, saying why in amber (C4-1's words); a press beside a flat
    // card's horizon draws nothing.
    const Layer *layer = m_panel ? m_panel->activeLayer() : nullptr;
    const QString name = layer ? QChar(0x2018) + layer->name + QChar(0x2019) : QString();
    switch (shotcam::ThroughCamera(throughCameraPoint(widgetPos, layerPixel))) {
    case shotcam::ThroughCamera::Lands:
        break;
    case shotcam::ThroughCamera::EdgeOn:
        emit editRefused(name + QStringLiteral(" is seen almost edge-on: draw on it front-on"), mapToGlobal(widgetPos));
        return false;
    case shotcam::ThroughCamera::Behind:
        emit editRefused(name + QStringLiteral(" is behind the camera: it cannot be drawn on through the camera"),
                         mapToGlobal(widgetPos));
        return false;
    default:
        return false;
    }
    const ShotCameraView v = shotCameraView();
    const shotcam::CameraState s = shotCameraShownState(v);
    const shotcam::Stage st = stage();
    const QRectF frameRect(st.frameCentre() - QPointF(st.frame.width(), st.frame.height()) / 2.0, QSizeF(st.frame));
    const MotionView mv = motionView();
    m_throughPaper = QTransform();
    m_throughPaperSet = false;
    if (!s.view3D) {
        // A 2D SCENE (round 4E2b): the layer's paper on the stage as the Camera tool's view draws it - held while the
        // stroke is drawn on a panel painted layer by layer (paintThroughPreview); drawn flat, the stroke is the
        // Drawing view's own.
        m_throughPaperSet = shotcam::layeredPaint(*m_panel, s, st)
            && throughCameraPoint2D(widgetPos, s, nullptr, &m_throughPaper) == int(shotcam::ThroughCamera::Lands);
        m_throughHold = m_throughPaperSet;
        return true;
    }
    m_throughPaperSet = shotcam::cardPaperToTarget(*m_panel, *layer, mv.valid ? mv.at : 0.0, s.view3D->camera,
                                                   s.view3D->world, frameRect, &m_throughPaper);
    m_throughHold = !m_throughPicture.isNull();
    return true;
}

QPointF DrawingCanvas::strokeCanvasF(const QPointF &widgetPos, bool *lands) const
{
    // A stroke's point: where the pen is on the paper - or, through the camera, where it lands on the card's paper (a
    // point that misses the card, or meets it almost edge-on, is left out of the stroke).
    if (lands)
        *lands = true;
    if (!m_throughStroke)
        return toCanvasF(widgetPos);
    QPointF on;
    const bool ok = throughCameraPoint(widgetPos, &on) == int(shotcam::ThroughCamera::Lands);
    if (lands)
        *lands = ok;
    return ok ? on : m_lastBrushPt;
}

void DrawingCanvas::paintThroughPreview(QPainter &painter, double opacityTimes)
{
    // The stroke under way (the engine's preview tiles) or waiting to be published (the frozen bridge image), drawn on
    // the card where the set's picture shows it: the card's paper on the stage at the press. In the stage's pixels.
    // (Round 4E2b: `opacityTimes` - 0.3 over the part a nearer 3D object hides, answer 2; and the paper's place known by
    // m_throughPaperSet, a 2D scene's being no move at all when the layer stands where it was drawn. Until then:
    // `if (!m_throughHold || m_throughPaper.isIdentity())`.)
    if (!m_throughHold || !m_throughPaperSet)
        return;
    QImage stroke;
    QPoint at;
    bool erase = false;
    if (const TiledImage *preview = m_paintEngine.previewTiles(); preview && preview->allocatedTileCount() > 0
        && m_paintEngine.previewScale() == 1) {
        QRect bounds;
        for (auto it = preview->allocatedTiles().cbegin(); it != preview->allocatedTiles().cend(); ++it)
            bounds |= TiledImage::tileLayerRect(it.key());
        stroke = QImage(bounds.size(), QImage::Format_ARGB32_Premultiplied);
        stroke.fill(Qt::transparent);
        QPainter sp(&stroke);
        for (auto it = preview->allocatedTiles().cbegin(); it != preview->allocatedTiles().cend(); ++it)
            sp.drawImage(TiledImage::tileLayerRect(it.key()).topLeft() - bounds.topLeft(), it.value());
        sp.end();
        at = bounds.topLeft();
        erase = m_paintEngine.brush().eraseMode();
    } else if (!m_pendingPreview.isNull()) {
        stroke = m_pendingPreview;
        at = m_pendingPreviewRect.topLeft();
        erase = m_pendingPreviewErase;
    }
    if (stroke.isNull() || erase) // (an erase stroke shows once it is published: the set is drawn anew)
        return;
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setWorldTransform(m_throughPaper * painter.worldTransform());
    const Layer *layer = m_panel ? m_panel->activeLayer() : nullptr;
    painter.setOpacity((layer && m_panel ? m_panel->layerEffectiveOpacity(*layer) : 1.0) * opacityTimes);
    painter.drawImage(at, stroke);
    painter.restore();
}

// FRONT-ON (round 4E2; C4-1 section 5, the user's answer 6 to C4-6): in a 3D scene the Drawing view of a card that lies
// flat or sits on a surface shows the set seen from the card's side - straight down onto a flat card, straight at a
// surface card's face - the card's paper at its own size where the canvas has it, so that a stroke lands where the pen
// is, as on any drawing. The set is drawn without the card; the card, with the stroke under way, over it.
bool DrawingCanvas::frontOnState(shotcam::CameraState *eye) const
{
    if (m_stageMode || !m_panel || drawsThroughCamera())
        return false;
    if (m_tool == Move || m_tool == Camera || m_tool == Perspective)
        return false;
    const Layer *layer = m_panel->activeLayer();
    if (!layer || layer->is3D() || isGroupLayer(*layer) || layer->type == QLatin1String("background"))
        return false;
    const shotcam::CardWay way = shotcam::cardWayOf(*m_panel, *layer);
    if (way != shotcam::CardWay::LiesFlat && way != shotcam::CardWay::OnSurface)
        return false;
    const ShotCameraView v = shotCameraView();
    if (!v.valid || !v.state.view3D || !shotcam::hasDraw3D())
        return false;
    const shotcam::CameraState s = shotCameraShownState(v);
    if (!s.view3D)
        return false;
    const MotionView mv = motionView();
    shotcam::CameraState3D e;
    if (!shotcam::frontOnEye(*m_panel, *layer, mv.valid ? mv.at : 0.0, s.view3D->camera, s.view3D->world,
                             stage().frameCentre(), &e))
        return false;
    auto view = std::make_shared<shotcam::View3D>(*s.view3D);
    view->camera = e;
    view->exact2D = false;
    view->picture = shotcam::SetPicture::Shot;
    *eye = s;
    eye->view3D = view;
    return true;
}

bool DrawingCanvas::paintFrontOnSet(QPainter &painter, double at)
{
    shotcam::CameraState s;
    if (!frontOnState(&s))
        return false;
    // Sized as the Camera tool's picture (paintCamera3DView): the frame and as much round it as the canvas shows.
    const shotcam::Stage st = stage();
    const QSizeF fs(st.frame);
    if (fs.isEmpty())
        return false;
    const QPointF c = st.frameCentre();
    const QTransform t = viewTransform();
    double times = 1.0;
    for (const QPointF &p : t.inverted().map(QPolygonF(QRectF(rect()))))
        times = qMax(times, qMax(2.0 * std::abs(p.x() - c.x()) / fs.width(), 2.0 * std::abs(p.y() - c.y()) / fs.height()));
    times = qMin(times, 3.0);
    const QRectF area(c.x() - fs.width() * times / 2.0, c.y() - fs.height() * times / 2.0, fs.width() * times,
                      fs.height() * times);
    QSizeF px = area.size() * (std::sqrt(std::abs(t.determinant())) * devicePixelRatioF());
    if (px.width() > 4096.0 || px.height() > 4096.0)
        px *= 4096.0 / qMax(px.width(), px.height());
    const QSize out(qMax(2, qRound(px.width())), qMax(2, qRound(px.height())));
    // Drawn once for as long as nothing but the card changes (the layers' cache's own rebuilds say when the others did):
    // a stroke on the card does not draw the set again.
    ensureComposite(nullptr);
    const bool same = !m_frontOnPicture.isNull() && m_frontOnPanel == m_panel && m_frontOnCamera == s.view3D->camera
        && m_frontOnArea == area && m_frontOnOut == out && m_frontOnAt == at && m_frontOnBuilds == m_compBuilds
        && m_frontOnActive == m_panel->activeLayerIndex;
    if (!same) {
        Panel others = *m_panel;
        if (m_panel->activeLayerIndex >= 0 && m_panel->activeLayerIndex < others.layers.size())
            others.layers[m_panel->activeLayerIndex].visible = false;
        const QImage picture = shotcam::viewThrough3D(others, st, s, times, out, at);
        if (picture.isNull())
            return false;
        m_frontOnPicture = picture;
        m_frontOnPanel = m_panel;
        m_frontOnCamera = s.view3D->camera;
        m_frontOnArea = area;
        m_frontOnOut = out;
        m_frontOnAt = at;
        m_frontOnBuilds = m_compBuilds;
        m_frontOnActive = m_panel->activeLayerIndex;
    }
    painter.drawImage(area, m_frontOnPicture);
    m_frontOnPainted = true;
    return true;
}

void DrawingCanvas::paintCamera3DRings(QPainter &painter, const shotcam::CameraState &s)
{
    // The 3C gizmo's look: each ring over a dark edge, the one in hand or under the pointer 3 px at full strength and the
    // others fainter; only the ring in hand while it turns (the green and the red together for the free turn). The
    // readout at the pointer names the number that is changing.
    const bool turning = m_camDrag >= kCamPan;
    const ModelRings rings = modelRings(camera3DRingsAs(s), !turning);
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    auto ring = [&](const QVector<QPolygonF> &lines, const QColor &colour, double width, double strength) {
        if (lines.isEmpty() || strength <= 0.0)
            return;
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(0, 0, 0, qRound(115 * strength)), width + 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        for (const QPolygonF &line : lines)
            painter.drawPolyline(line);
        QColor ink = colour;
        ink.setAlphaF(strength);
        painter.setPen(QPen(ink, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        for (const QPolygonF &line : lines)
            painter.drawPolyline(line);
    };
    const int lit = turning ? m_camDrag : (m_camDrag < 0 && m_camHover >= kCamPan ? m_camHover : -1);
    auto widthOf = [&](int part) { return lit == part ? 3.0 : 2.0; };
    auto strengthOf = [&](int part) {
        if (turning)
            return m_camDrag == part || (m_camDrag == kCamFree && part != kCamRoll) ? 1.0 : 0.0;
        return lit >= kCamPan && lit <= kCamRoll ? (lit == part ? 1.0 : 0.35) : 0.92;
    };
    ring(rings.blue, kRingBlue, widthOf(kCamRoll), strengthOf(kCamRoll));
    ring(rings.greenBack, kRingGreen, widthOf(kCamPan), strengthOf(kCamPan) * 0.4);
    ring(rings.greenFront, kRingGreen, widthOf(kCamPan), strengthOf(kCamPan));
    ring(rings.red, kRingRed, widthOf(kCamTilt), strengthOf(kCamTilt));
    m_cam3DRingsPainted = true;
    painter.restore();
}

// --- Explore view and Top View (round 4D, 2026-12-17; Figma C4-1 section 4, approved 2026-12-08) ------------------
// See setSetView in the header. Both are drawn from the set itself - the panel at the playhead, the scene's camera and
// its path - and neither is ever a shot: the preview, the strip, the clips and the exports draw the camera's.

namespace {
constexpr double kExploreLens = 35.0;      // the eye's lens, mm over the canvas's width
constexpr double kExploreRound = 35.0;     // where it opens: degrees round the set from behind the base camera,
constexpr double kExploreRise = 25.0;      // ...and above it
constexpr double kExploreRiseMost = 89.0;
constexpr double kExploreTurn = 0.4;       // degrees for a widget px of an R drag
constexpr double kSetFit = 0.9;            // how much of the canvas the set fills when either view opens
constexpr double kPathPoint = 7.0;         // a key's diamond, from its middle to a corner (hovered or in hand: 1.5 more)
constexpr double kPathGrab = 11.0;         // grab reach about its middle
constexpr double kPlanHigh = 400.0;        // the plan's eye: this many times the picture's width above the models
constexpr double kModelNearest = 0.25;     // metres in front of the base camera: no nearer a model is dragged (4D2)
const QColor kPlanGround(0x26, 0x27, 0x2d);
const QColor kPlanGrid(0x33, 0x35, 0x3d);
const QColor kSetCameraBody(0x1c, 0x1e, 0x25);

// The outline round a few points (a convex one, in order).
QPolygonF hullOf(QVector<QPointF> points)
{
    std::sort(points.begin(), points.end(), [](const QPointF &a, const QPointF &b) {
        return a.x() < b.x() || (a.x() == b.x() && a.y() < b.y());
    });
    if (points.size() < 3)
        return QPolygonF(points);
    auto turns = [](const QPointF &o, const QPointF &a, const QPointF &b) {
        return (a.x() - o.x()) * (b.y() - o.y()) - (a.y() - o.y()) * (b.x() - o.x());
    };
    QVector<QPointF> hull;
    for (int pass = 0; pass < 2; ++pass) {
        const int start = hull.size();
        for (const QPointF &p : std::as_const(points)) {
            while (hull.size() >= start + 2 && turns(hull.at(hull.size() - 2), hull.constLast(), p) <= 0.0)
                hull.removeLast();
            hull.append(p);
        }
        hull.removeLast(); // the other pass starts with it
        std::reverse(points.begin(), points.end());
    }
    return QPolygonF(hull);
}

QPolygonF diamondAt(const QPointF &c, double r)
{
    return QPolygonF({c + QPointF(0, -r), c + QPointF(r, 0), c + QPointF(0, r), c + QPointF(-r, 0)});
}

// A card on the plan as it is drawn: never shorter than 4 px, so that a narrow drawing is to be seen and taken.
QLineF barOnScreen(const QPointF &a, const QPointF &b)
{
    const QLineF bar(a, b);
    return bar.length() >= 4.0 ? bar : QLineF(bar.center() - QPointF(2.0, 0.0), bar.center() + QPointF(2.0, 0.0));
}

// The oblong round a bar, `by` px from its middle line and past its ends.
QPolygonF roundBar(const QLineF &bar, double by)
{
    const double len = qMax(1e-9, bar.length());
    const QPointF u((bar.x2() - bar.x1()) / len * by, (bar.y2() - bar.y1()) / len * by), n(-u.y(), u.x());
    return QPolygonF({bar.p1() - u - n, bar.p2() + u - n, bar.p2() + u + n, bar.p1() - u + n});
}

// A convex outline `by` px further in, each edge kept parallel to its own (round 4E1b: a selected 3D model's white line
// on the plan, inside the pointer's purple one). Empty when the outline is too small to go that far in.
QPolygonF insetConvex(const QPolygonF &outline, double by)
{
    const int n = outline.size();
    if (n < 3)
        return QPolygonF();
    auto area = [](const QPolygonF &p) {
        double twice = 0.0;
        for (int i = 0; i < p.size(); ++i) {
            const QPointF a = p.at(i), b = p.at((i + 1) % p.size());
            twice += a.x() * b.y() - a.y() * b.x();
        }
        return twice / 2.0;
    };
    const double whole = area(outline);
    if (std::abs(whole) < 1e-6)
        return QPolygonF();
    const double inwards = whole > 0.0 ? 1.0 : -1.0;
    QVector<QLineF> edges;
    for (int i = 0; i < n; ++i) {
        const QPointF a = outline.at(i), b = outline.at((i + 1) % n);
        const double len = QLineF(a, b).length();
        if (len < 1e-6)
            continue;
        const QPointF in(-(b.y() - a.y()) / len * by * inwards, (b.x() - a.x()) / len * by * inwards);
        edges << QLineF(a + in, b + in);
    }
    if (edges.size() < 3)
        return QPolygonF();
    QPolygonF moved;
    for (int i = 0; i < edges.size(); ++i) {
        const QLineF &before = edges.at((i + edges.size() - 1) % edges.size()), &after = edges.at(i);
        QPointF corner;
        if (before.intersects(after, &corner) == QLineF::NoIntersection)
            corner = after.p1(); // (two edges in one line)
        if (!outline.containsPoint(corner, Qt::OddEvenFill))
            return QPolygonF(); // gone through the middle: too small
        moved << corner;
    }
    const double left = area(moved);
    return left * whole > 0.0 && std::abs(left) < std::abs(whole) ? moved : QPolygonF();
}

// The drawing's main colour for its bar; one too dark for the plan's dark ground is made lighter, its hue kept.
QColor barColour(QRgb main)
{
    constexpr float kLeastLight = 0.45f;
    const QColor c = QColor::fromRgb(main);
    float h = 0.0f, s = 0.0f, l = 0.0f;
    c.getHslF(&h, &s, &l);
    return l >= kLeastLight ? c : QColor::fromHslF(h, s, kLeastLight);
}

double awayFromLine(const QPointF &p, const QPointF &a, const QPointF &b)
{
    const QPointF d = b - a;
    const double len2 = QPointF::dotProduct(d, d);
    const double along = len2 > 0.0 ? qBound(0.0, QPointF::dotProduct(p - a, d) / len2, 1.0) : 0.0;
    return QLineF(p, a + d * along).length();
}

// A camera key as a point of its path: in the camera keys' colour, the one at the playhead white, as on the CAMERA row -
// over a thin dark edge, so that it shows on a bright model too.
void paintPathPoint(QPainter &painter, const QPointF &c, bool atPlayhead, bool lit)
{
    const double r = kPathPoint + (lit ? 1.5 : 0.0);
    painter.setPen(QPen(QColor(0, 0, 0, 115), 2.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawPolygon(diamondAt(c, r));
    painter.setPen(Qt::NoPen);
    painter.setBrush(atPlayhead ? QColor(Qt::white) : SankoKeyColors::key(SankoKeyColors::Row::Camera));
    painter.drawPolygon(diamondAt(c, r));
}

// The path: dotted, in the camera keys' colour.
QPen pathPen()
{
    QPen pen(SankoKeyColors::key(SankoKeyColors::Row::Camera), 2.0, Qt::CustomDashLine, Qt::FlatCap, Qt::RoundJoin);
    pen.setDashPattern({2.0, 2.0});
    return pen;
}

// The corners of a camera's frame `ahead` metres in front of it, in the set, from the top left round.
QVector<shotcam::Vec3> frameCorners(const shotcam::CameraState3D &camera, const shotcam::World &world, double ahead)
{
    const shotcam::Turn looks = shotcam::cameraTurn(camera);
    const double w = ahead * shotcam::kFrameWidth3DMm / qMax(1.0, camera.lens) / 2.0;
    const double h = world.frame.width() > 0.0 ? w * world.frame.height() / world.frame.width() : w;
    QVector<shotcam::Vec3> corners;
    for (const QPointF &p : {QPointF(-w, h), QPointF(w, h), QPointF(w, -h), QPointF(-w, -h)})
        corners.append(camera.place + looks.map(shotcam::Vec3(p.x(), p.y(), -ahead)));
    return corners;
}
} // namespace

void DrawingCanvas::setCameraPathProvider(std::function<CameraPathView(int, const shotcam::Vec3 &)> provider)
{
    m_pathProvider = std::move(provider);
}

DrawingCanvas::SetView DrawingCanvas::setViewNow(const ShotCameraView &v) const
{
    return m_setView != SetView::Camera && m_panel && shotCamera3D(v) ? m_setView : SetView::Camera;
}

DrawingCanvas::CameraPathView DrawingCanvas::cameraPathView() const
{
    if (!m_pathProvider)
        return CameraPathView();
    return m_camDrag == kCamPathKey ? m_pathProvider(m_pathKey, m_pathLive) : m_pathProvider(-1, shotcam::Vec3());
}

void DrawingCanvas::setSetView(SetView view)
{
    if (view == m_setView || (view != SetView::Camera && (!m_panel || !shotCamera3D(shotCameraView()))))
        return;
    if (m_camDrag >= 0)
        shotCameraFinishDrag(); // a drag lands, as when another tool is taken
    if (m_camPicking) { // Look At's press is on the camera's own picture
        setShotCameraPicking(false);
        emit shotCameraPickingStopped();
    }
    if (m_pickArmed)
        armColorPick(false); // (a colour is picked from the drawing)
    m_panning = m_rotating = false;
    const shotcam::Stage st = stage();
    const bool measured = m_panel && !st.canvas.isEmpty() && width() > 0 && height() > 0;
    auto fitOf = [&] { return qMin(width() / double(st.canvas.width()), height() / double(st.canvas.height())); };
    if (m_setView == SetView::Camera) { // the canvas's own view, to put back
        m_viewKept.zoom = m_zoom;
        m_viewKept.pan = m_panOffset;
        m_viewKept.rotation = m_viewRotation;
        m_viewKept.size = size();
        m_viewKept.canvas = st.canvas;
        m_viewKept.origin = st.origin;
        m_viewKept.at = measured ? viewTransformExact().map(st.frameCentre()) : QPointF();
        m_viewKept.scale = measured ? m_zoom * fitOf() : 1.0;
    }
    m_setView = view;
    m_camHover = -1;
    m_pathHover = -1;
    if (view == SetView::Camera) {
        m_zoom = m_viewKept.zoom;
        m_panOffset = m_viewKept.pan;
        m_viewRotation = m_viewKept.rotation;
        // Another panel since, with another stage margin: the frame where it was, as large as it was (viewHoldEnd's way).
        if (measured && (st.canvas != m_viewKept.canvas || st.origin != m_viewKept.origin)) {
            m_zoom = qBound(0.25, m_viewKept.scale / fitOf(), 4.0);
            const QPointF grown((width() - m_viewKept.size.width()) / 2.0, (height() - m_viewKept.size.height()) / 2.0);
            m_panOffset += m_viewKept.at + grown - viewTransformExact().map(st.frameCentre());
        }
    } else {
        m_viewRotation = 0.0;
        m_exploreRise = kExploreRise;
        fitSetView();
    }
    emit viewZoomChanged(m_zoom);
    emit viewRotationChanged(m_viewRotation);
    queueNoteBarSync();
    update();
    if (m_tool == Camera)
        shotCameraUpdateCursor(shotCameraHitTest(m_pointerPos));
    emit setViewChanged();
}

void DrawingCanvas::fitSetView()
{
    const ShotCameraView v = shotCameraView();
    if (setViewNow(v) == SetView::Camera || width() <= 0 || height() <= 0)
        return;
    const CameraPathView way = cameraPathView();
    const MotionView motion = motionView();
    shotcam::Vec3 least, most;
    shotcam::setBounds(*m_panel, motion.valid ? motion.at : 0.0, v.state.view3D->world, way.path,
                       way.valid ? way.now : v.state.view3D->camera, &least, &most);
    const shotcam::Vec3 middle = (least + most) * 0.5, across = most - least;
    m_zoom = 1.0;
    m_panOffset = QPointF(0, 0);
    if (m_setView == SetView::Explore) {
        m_exploreMiddle = middle;
        QRectF over;
        exploreEye(&over);
        const double lens = over.width() * kExploreLens / shotcam::kFrameWidth3DMm;
        const double round = qMax(1.0, across.length() / 2.0); // the ball round it all, in metres
        m_exploreAway = qMax(round * 1.2, round * lens / (kSetFit * qMin(width(), height()) / 2.0));
    } else {
        m_planMiddle = middle;
        m_panOffset = QPointF(width() / 2.0, height() / 2.0) - viewTransform().map(stage().frameCentre());
        const double shown = std::sqrt(std::abs(viewTransform().determinant()));
        m_planScale = kSetFit * qMin(width() / qMax(2.0, across.x), height() / qMax(2.0, across.z)) / qMax(1e-9, shown);
    }
}

shotcam::CameraState3D DrawingCanvas::exploreEye(QRectF *over) const
{
    const QSizeF frame(stage().frame);
    const double k = frame.isEmpty() ? 1.0 : qMax(width() / frame.width(), height() / frame.height());
    const QSizeF covering = frame * k;
    const QRectF area(QPointF((width() - covering.width()) / 2.0, (height() - covering.height()) / 2.0), covering);
    if (over)
        *over = area;
    // The canvas's zoom goes nearer, so that what is in the middle keeps under the pointer as a drawing does; its pan
    // slides the eye and what it looks at across; its turn goes round (setViewRotation), the other way for a mirrored
    // view's pan.
    const double away = m_exploreAway / m_zoom;
    const double round = kExploreRound + m_viewRotation;
    const double px = qMax(1e-9, area.width() * kExploreLens / shotcam::kFrameWidth3DMm / away); // for a metre at the middle
    shotcam::CameraState3D eye = shotcam::eyeRound(m_exploreMiddle, round, m_exploreRise, away);
    const shotcam::Turn looks = shotcam::cameraTurn(eye);
    const shotcam::Vec3 aside = looks.map(shotcam::Vec3(-(m_viewFlipH ? -1.0 : 1.0) * m_panOffset.x() / px,
                                                        m_panOffset.y() / px, 0.0));
    eye.place = eye.place + aside;
    eye.lens = kExploreLens;
    return eye;
}

void DrawingCanvas::exploreRecentre()
{
    if (m_panOffset.isNull())
        return;
    const shotcam::CameraState3D eye = exploreEye(nullptr);
    m_exploreMiddle = eye.place
        + shotcam::cameraTurn(eye).map(shotcam::Vec3(0.0, 0.0, -1.0)) * (m_exploreAway / m_zoom);
    m_panOffset = QPointF(0, 0);
}

QPointF DrawingCanvas::planPoint(const shotcam::Vec3 &p) const
{
    return stage().frameCentre() + QPointF(p.x - m_planMiddle.x, p.z - m_planMiddle.z) * m_planScale;
}

shotcam::Vec3 DrawingCanvas::planPlace(const QPointF &widgetPos) const
{
    const QPointF p = (toCanvasF(widgetPos) - stage().frameCentre()) / m_planScale;
    return shotcam::Vec3(m_planMiddle.x + p.x(), 0.0, m_planMiddle.z + p.y());
}

int DrawingCanvas::pathKeyAt(const QPointF &widgetPos, const CameraPathView &way) const
{
    const QTransform t = viewTransform();
    int found = -1;
    double best = kPathGrab;
    auto awayFrom = [&](int i) { return QLineF(t.map(planPoint(way.path.places.at(i))), widgetPos).length(); };
    for (int i = 0; i < way.path.places.size(); ++i)
        if (const double d = awayFrom(i); d <= kPathGrab && (found < 0 || d < best)) {
            found = i;
            best = d;
        }
    // Keys at one place (a camera that only turns there): the one at the playhead, the white one.
    if (found >= 0 && way.atPlayhead >= 0 && way.atPlayhead < way.path.places.size()
        && awayFrom(way.atPlayhead) <= best + 0.5)
        found = way.atPlayhead;
    return found;
}

// --- What Top View drags (round 4D2, 2026-12-17; Figma C4-5 sections 1 to 3, approved that day) ---------------------
// The shot camera, a key's point, a card or a 3D model, across the floor: sideways, nearer or farther, never up or down.
// The canvas works out where the pen has taken it and says so (setDragMoved); the page shows it and, when the pen lifts,
// keeps it as one undo step.

QPolygonF DrawingCanvas::cameraOnPlan(const shotcam::CameraState3D &camera, double wider) const
{
    const QTransform t = viewTransform();
    auto onPlan = [&](const shotcam::Vec3 &p) { return t.map(planPoint(p)); };
    const shotcam::Turn looks = shotcam::cameraTurn(camera);
    shotcam::Vec3 way = looks.map(shotcam::Vec3(0.0, 0.0, -1.0));
    if (std::hypot(way.x, way.z) < 1e-3) // straight down or up: the way the picture's top points
        way = looks.map(shotcam::Vec3(0.0, way.y < 0.0 ? 1.0 : -1.0, 0.0));
    const QPointF c = onPlan(camera.place), tip = onPlan(camera.place + way) - c;
    const double len = std::hypot(tip.x(), tip.y());
    const QPointF u = len > 1e-9 ? tip / len : QPointF(0.0, -1.0), n(-u.y(), u.x());
    const double side = 7.0 + wider, front = 3.0 + wider, back = 13.0 + wider;
    return QPolygonF({c + n * side + u * front, c - n * side + u * front, c - n * side - u * back, c + n * side - u * back});
}

QVector<DrawingCanvas::PlanThing> DrawingCanvas::planThings(const shotcam::World &world, double at) const
{
    QVector<PlanThing> things;
    if (!m_panel)
        return things;
    const QTransform t = viewTransform();
    auto onPlan = [&](const shotcam::Vec3 &p) { return t.map(planPoint(p)); };
    for (int i = 0; i < m_panel->layers.size(); ++i) {
        const Layer &layer = m_panel->layers.at(i);
        if (!m_panel->layerDrawn(layer)) // (hidden layers are not on the plan)
            continue;
        const Layer *folder = m_panel->groupOf(layer);
        PlanThing thing;
        thing.layer = i;
        thing.locked = layer.locked || (folder && folder->locked);
        shotcam::Vec3 corners[8], left, right;
        if (shotcam::modelBox(*m_panel, layer, at, world, corners)
            && shotcam::layerPlace(*m_panel, layer, at, world, true, shotcam::Vec3(), &thing.place)) {
            thing.model = true;
            QVector<QPointF> feet;
            for (const shotcam::Vec3 &p : corners)
                feet << onPlan(p);
            thing.shape = hullOf(feet);
        } else if (shotcam::cardEnds(*m_panel, layer, at, world, &left, &right)) {
            thing.shape = QPolygonF({onPlan(left), onPlan(right)});
            thing.place = (left + right) * 0.5;
        } else {
            continue;
        }
        things << thing;
    }
    return things;
}

// WHAT IS UNDER A POINT, the first of: a key's point ("where the camera stands on a point, the point is what you grab"),
// the camera, a card, a 3D model. Cards at one place: the active layer's, then an unlocked one, then the topmost. A model
// is as large on the plan as it is, and a room has the rest standing in it: the one with the least ground.
DrawingCanvas::PlanHit DrawingCanvas::planHitAt(const QPointF &widgetPos, const ShotCameraView &v, const CameraPathView &way) const
{
    constexpr double kCameraReach = 4.0, kCardReach = 8.0; // px past the camera's body; from a bar's middle line
    PlanHit hit;
    hit.point = pathKeyAt(widgetPos, way);
    if (hit.point >= 0) {
        hit.kind = kCamPathKey;
        hit.place = way.path.places.at(hit.point);
        return hit;
    }
    if (!m_panel || !v.state.view3D)
        return hit;
    const shotcam::CameraState3D now = way.valid ? way.now : v.state.view3D->camera;
    if (cameraOnPlan(now, kCameraReach).containsPoint(widgetPos, Qt::OddEvenFill)) {
        hit.kind = kCamSelf;
        hit.place = now.place;
        hit.refused = !v.editable || way.locked;
        return hit;
    }
    const MotionView motion = motionView();
    const QVector<PlanThing> things = planThings(v.state.view3D->world, motion.valid ? motion.at : 0.0);
    auto take = [&](const PlanThing &thing) {
        hit.kind = thing.model ? kCamModel : kCamCard;
        hit.layer = thing.layer;
        hit.place = thing.place;
        hit.refused = thing.locked;
    };
    auto awayFrom = [&](const PlanThing &thing) {
        const QLineF bar = barOnScreen(thing.shape.at(0), thing.shape.at(1));
        return awayFromLine(widgetPos, bar.p1(), bar.p2());
    };
    double nearest = kCardReach;
    for (const PlanThing &thing : things)
        if (!thing.model)
            nearest = qMin(nearest, awayFrom(thing));
    int best = -1;
    for (const PlanThing &thing : things) {
        if (thing.model || awayFrom(thing) > qMin(kCardReach, nearest + 2.0))
            continue;
        const int worth = (thing.layer == m_panel->activeLayerIndex ? 2 : 0) + (thing.locked ? 0 : 1);
        if (worth >= best) { // (the layers go from the lowest up)
            best = worth;
            take(thing);
        }
    }
    if (hit.kind >= 0)
        return hit;
    double least = 0.0;
    for (const PlanThing &thing : things) {
        if (!thing.model)
            continue;
        double ground = 0.0; // twice its area
        for (int i = 0; i < thing.shape.size(); ++i) {
            const QPointF a = thing.shape.at(i), b = thing.shape.at((i + 1) % thing.shape.size());
            ground += a.x() * b.y() - a.y() * b.x();
        }
        ground = std::abs(ground);
        const QRectF round = thing.shape.boundingRect();
        const bool tiny = round.width() < 10.0 && round.height() < 10.0;
        if (!(tiny ? QLineF(round.center(), widgetPos).length() <= kCardReach
                   : thing.shape.containsPoint(widgetPos, Qt::OddEvenFill))
            || (hit.kind >= 0 && ground > least))
            continue;
        least = ground;
        take(thing);
    }
    return hit;
}

shotcam::Vec3 DrawingCanvas::planSlide(const QPointF &widgetPos, bool shift) const
{
    if (widgetPos == m_camPressWidget)
        return shotcam::Vec3();
    const shotcam::Vec3 gone = planPlace(widgetPos) - m_setPress;
    shotcam::Vec3 d(gone.x, 0.0, gone.z);
    if (shift) { // one direction, whichever it has gone more
        if (std::abs(d.x) >= std::abs(d.z))
            d.z = 0.0;
        else
            d.x = 0.0;
    }
    return d;
}

void DrawingCanvas::setDragTo(const QPointF &widgetPos)
{
    if (!m_camStart.view3D || !m_panel)
        return;
    const shotcam::World &world = m_camStart.view3D->world;
    const shotcam::Vec3 d = planSlide(widgetPos, m_camShift);
    const bool still = d == shotcam::Vec3();
    const MotionView motion = motionView();
    const double at = motion.valid ? motion.at : 0.0;
    if (m_camDrag == kCamPathKey) {
        m_pathLive = m_setMove.place = m_pathFrom + d;
    } else if (m_camDrag == kCamSelf) {
        m_camLive = shotCameraDragState(widgetPos, m_camShift, &m_camStoppedBy);
        m_setMove.camera = m_camLive;
    } else if (m_camDrag == kCamCard && m_setLayer) {
        // ITS DEPTH in whole percents; as it was while the pen has not left that percent. Then so far aside that the place
        // of it under the pen stays there: a card keeps its size and its height as the base camera sees them (answer 1).
        const double from = shotcam::metresAtDepth(m_setDepth, world);
        double a = shotcam::depthAtMetres(from - d.z, world);
        if (d.z == 0.0 || a == shotcam::depthAtMetres(from, world))
            a = m_setDepth;
        const double px = still ? 0.0 : shotcam::cardSlide(m_setPress.x, m_setDepth, m_setPress.x + d.x, a, world);
        // Before its folder's motion: the folder may have turned or sized it.
        const QTransform f = m_panel->folderMotionAt(*m_setLayer, at, true);
        bool back = false;
        const QTransform inverse = QTransform(f.m11(), f.m12(), f.m21(), f.m22(), 0.0, 0.0).inverted(&back);
        QPointF slide = back ? inverse.map(QPointF(px, 0.0)) : QPointF(px, 0.0);
        if (!m_setLayer->animate) // it is the drawing itself that moves: whole pixels
            slide = QPointF(std::round(slide.x()), std::round(slide.y()));
        m_setMove.slide = slide;
        m_setMove.away = a != m_setDepth;
        m_setMove.depth = a;
    } else if (m_camDrag == kCamModel && m_setLayer) {
        double x = 0.0, y = 0.0, distance = 0.0;
        shotcam::Vec3 to = m_setPlace + d;
        to.z = qMin(to.z, -kModelNearest); // (as modelInHandAt)
        m_setMove.away = !still && shotcam::modelMovedTo(*m_panel, *m_setLayer, at, to, world, &x, &y, &distance);
        m_setMove.x = x;
        m_setMove.y = y;
        m_setMove.depth = distance;
    }
    update();
    queueNoteBarSync(); // it says where the thing is
    emit setDragMoved(m_setMove);
}

void DrawingCanvas::setDragOver()
{
    m_camDrag = -1;
    m_pathKey = -1;
    m_setMove = SetMove();
    m_setLayer.reset();
    m_setWas.clear();
    m_setWay = CameraPathView();
    queueNoteBarSync();
    update();
    emit setDragEnded();
}

bool DrawingCanvas::cancelSetDrag()
{
    if (!setDragUnderWay())
        return false;
    shotCameraCancelDrag();
    return true;
}

void DrawingCanvas::setSetMoveShower(std::function<void(const std::function<void()> &)> shower)
{
    m_setMoveShower = std::move(shower);
}

namespace {
const QString kDragWords = QStringLiteral(": drag it sideways, nearer or farther");
} // namespace

void DrawingCanvas::setHoverAt(const QPointF &widgetPos)
{
    const ShotCameraView v = shotCameraView();
    const CameraPathView way = cameraPathView();
    PlanHit hit = planHitAt(widgetPos, v, way);
    if (hit.refused && hit.kind != kCamPathKey) // (a press says why)
        hit = PlanHit();
    const QString dot = QStringLiteral("  ") + QChar(0x00B7) + QStringLiteral("  ");
    QString words, layer;
    if (hit.layer >= 0)
        layer = m_panel->layers.at(hit.layer).id;
    if (hit.kind == kCamPathKey)
        words = QStringLiteral("Key %1").arg(QString::number(hit.point + 1)) + dot + QStringLiteral("the camera at ")
            + onFloorText(hit.place) + kDragWords;
    else if (hit.kind == kCamSelf)
        words = QStringLiteral("The camera") + dot + QStringLiteral("at ") + onFloorText(hit.place) + kDragWords;
    else if (hit.kind == kCamCard)
        words = quotedName(m_panel->layers.at(hit.layer).name) + dot + QStringLiteral("a card at ")
            + metresText(-hit.place.z) + kDragWords;
    else if (hit.kind == kCamModel)
        words = quotedName(m_panel->layers.at(hit.layer).name) + dot + QStringLiteral("a 3D model at ")
            + onFloorText(hit.place) + kDragWords;
    const int point = hit.kind == kCamPathKey ? hit.point : -1;
    if (hit.kind != m_camHover || point != m_pathHover || layer != m_setHover) {
        m_camHover = hit.kind;
        m_pathHover = point;
        m_setHover = layer;
        update();
    }
    if (words != m_setHoverWords) {
        m_setHoverWords = words;
        queueNoteBarSync();
    }
    shotCameraUpdateCursor(hit.kind);
}

QString DrawingCanvas::setThingWords() const
{
    if (m_camDrag < kCamPathKey)
        return m_camDrag < 0 && m_camHover >= kCamPathKey ? m_setHoverWords : QString();
    const QString dot = QStringLiteral("  ") + QChar(0x00B7) + QStringLiteral("  ");
    if (!m_camLive.view3D)
        return QString();
    const shotcam::World &world = m_camLive.view3D->world;
    switch (m_camDrag) {
    case kCamPathKey:
        return QStringLiteral("Key %1").arg(QString::number(m_setWay.path.keys.indexOf(m_pathKey) + 1)) + dot
            + QStringLiteral("the camera at ") + onFloorText(m_pathLive) + kDragWords;
    case kCamSelf: {
        const shotcam::Vec3 place = m_camLive.view3D->camera.place;
        const shotcam::Vec3 asked = m_camStart.view3D->camera.place + planSlide(m_camPointer, m_camShift);
        return QStringLiteral("The camera") + dot + QStringLiteral("at ") + onFloorText(place)
            + ((place - asked).length() > 1e-3 ? dot + QStringLiteral("held by Stay inside artwork") : kDragWords);
    }
    case kCamCard:
        return quotedName(m_setName) + dot + QStringLiteral("a card at ")
            + metresText(shotcam::metresAtDepth(m_setMove.depth, world)) + kDragWords;
    default:
        return quotedName(m_setName) + dot + QStringLiteral("a 3D model at ") + onFloorText(modelInHandAt()) + kDragWords;
    }
}

shotcam::Vec3 DrawingCanvas::modelInHandAt() const
{
    shotcam::Vec3 to = m_setPlace + planSlide(m_camPointer, m_camShift);
    to.z = qMin(to.z, -kModelNearest);
    return to;
}

QPointF DrawingCanvas::setThingForTest(const QString &layerId) const
{
    const ShotCameraView v = shotCameraView();
    if (setViewNow(v) != SetView::Top)
        return QPointF();
    const MotionView motion = motionView();
    for (const PlanThing &thing : planThings(v.state.view3D->world, motion.valid ? motion.at : 0.0))
        if (m_panel->layers.at(thing.layer).id == layerId)
            return viewTransform().map(planPoint(thing.place));
    return QPointF();
}

QPointF DrawingCanvas::pathKeyForTest(int at) const
{
    const CameraPathView way = cameraPathView();
    return at >= 0 && at < way.path.places.size() ? setPointForTest(way.path.places.at(at)) : QPointF();
}

QPointF DrawingCanvas::setPointForTest(const shotcam::Vec3 &point) const
{
    const ShotCameraView v = shotCameraView();
    if (setViewNow(v) == SetView::Top)
        return viewTransform().map(planPoint(point));
    if (setViewNow(v) != SetView::Explore)
        return QPointF();
    QRectF over;
    const shotcam::CameraState3D eye = exploreEye(&over);
    const QPointF p = shotcam::projectPoint(eye, v.state.view3D->world, point, over);
    return m_viewFlipH ? QPointF(width() - p.x(), p.y()) : p;
}

void DrawingCanvas::paintSetView(QPainter &painter, const ShotCameraView &v, double at)
{
    const bool top = setViewNow(v) == SetView::Top;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (top && setDragUnderWay() && m_setMoveShower) // the set as it would be with the thing where the pen is (4D2)
        m_setMoveShower([&] { paintTopView(painter, shotCameraView(), cameraPathView(), at); });
    else if (top)
        paintTopView(painter, v, cameraPathView(), at);
    else
        paintExploreView(painter, v, cameraPathView(), at);
    painter.restore();
    m_setViewPainted = top ? QStringLiteral("top") : QStringLiteral("explore");
    if (top && (m_rotateHeld || m_rotating)) // the plan is turned as a drawing is
        paintRotationIndicator(painter, rotationIndicatorCentre(), m_viewRotation, true, true, QString(), 1);
}

void DrawingCanvas::paintExploreView(QPainter &painter, const ShotCameraView &v, const CameraPathView &way, double at)
{
    const shotcam::World world = v.state.view3D->world;
    const shotcam::CameraState3D now = way.valid ? way.now : v.state.view3D->camera;
    QRectF over;
    const shotcam::CameraState3D eye = exploreEye(&over);
    if (m_viewFlipH) {
        painter.translate(width(), 0.0);
        painter.scale(-1.0, 1.0);
    }
    painter.fillRect(rect(), QColor::fromRgb(shotcam::kExploreGround));
    auto seen = std::make_shared<shotcam::View3D>();
    seen->camera = eye;
    seen->world = world;
    seen->picture = shotcam::SetPicture::Explore;
    shotcam::CameraState s = v.state;
    s.view3D = seen;
    double scale = devicePixelRatioF();
    if (m_panning || m_rotating) // half size while it moves, as the camera's own drags
        scale /= 2.0;
    QSizeF px = over.size() * scale;
    if (const double most = 4096.0; px.width() > most || px.height() > most)
        px *= most / qMax(px.width(), px.height());
    const QImage picture = shotcam::viewThrough3D(*m_panel, stage(), s, 1.0,
                                                  QSize(qMax(2, qRound(px.width())), qMax(2, qRound(px.height()))), at);
    if (!picture.isNull())
        painter.drawImage(over, picture);

    // THE SHOT CAMERA, its path and its keys, over it. What is nearer than `nearest` to the eye, or behind it, is cut.
    const shotcam::Turn back = shotcam::cameraTurn(eye).conjugated();
    const double lens = shotcam::lensPixels(eye, world, over), nearest = qMax(0.05, 0.02 * m_exploreAway / m_zoom);
    auto flat = [&](const shotcam::Vec3 &e) { return over.center() + QPointF(lens * e.x, -lens * e.y) / -e.z; };
    auto line = [&](const QVector<shotcam::Vec3> &points) { // in pieces, where it is in front
        QPolygonF piece;
        for (int i = 0; i < points.size(); ++i) {
            const shotcam::Vec3 e = back.map(points.at(i) - eye.place);
            if (i > 0) {
                const shotcam::Vec3 d = back.map(points.at(i - 1) - eye.place);
                if ((-e.z >= nearest) != (-d.z >= nearest))
                    piece << flat(d + (e - d) * ((-nearest - d.z) / (e.z - d.z)));
            }
            if (-e.z >= nearest) {
                piece << flat(e);
            } else if (piece.size() > 1) {
                painter.drawPolyline(piece);
                piece.clear();
            } else {
                piece.clear();
            }
        }
        if (piece.size() > 1)
            painter.drawPolyline(piece);
    };
    painter.setBrush(Qt::NoBrush);
    painter.setPen(pathPen());
    for (const shotcam::CameraPath::Move &move : way.path.moves)
        if (!move.holds)
            line(move.points);
    // The small camera: its body behind its place, and its purple frame a little in front (about a fourteenth of the view).
    const double ahead = qBound(0.1, 0.07 * m_exploreAway, qMax(0.1, shotcam::planeDistance(now, world)));
    const shotcam::Turn looks = shotcam::cameraTurn(now);
    QVector<QPointF> body;
    for (int i = 0; i < 8; ++i) {
        const shotcam::Vec3 e = back.map(now.place + looks.map(shotcam::Vec3((i & 1 ? 0.13 : -0.13) * ahead,
                                                                             (i & 2 ? 0.11 : -0.11) * ahead,
                                                                             i & 4 ? 0.26 * ahead : 0.0)) - eye.place);
        if (-e.z >= nearest)
            body << flat(e);
    }
    if (body.size() == 8) {
        painter.setPen(QPen(QColor(0xe5, 0xe5, 0xed), 1.2, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        painter.setBrush(kSetCameraBody);
        painter.drawPolygon(hullOf(body));
    }
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(kCamAccent, 1.5, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
    const QVector<shotcam::Vec3> corners = frameCorners(now, world, ahead);
    line({corners.at(0), corners.at(1), corners.at(2), corners.at(3), corners.at(0)});
    for (const shotcam::Vec3 &corner : corners)
        line({now.place, corner});
    for (int i = 0; i < way.path.places.size(); ++i) {
        const shotcam::Vec3 e = back.map(way.path.places.at(i) - eye.place);
        if (-e.z >= nearest && i != way.atPlayhead)
            paintPathPoint(painter, flat(e), false, false);
    }
    if (way.atPlayhead >= 0 && way.atPlayhead < way.path.places.size()) // the white one over the others at its place
        if (const shotcam::Vec3 e = back.map(way.path.places.at(way.atPlayhead) - eye.place); -e.z >= nearest)
            paintPathPoint(painter, flat(e), true, false);
    if (now.hasTarget)
        if (const shotcam::Vec3 e = back.map(now.target - eye.place); -e.z >= nearest)
            paintCamera3DTarget(painter, flat(e));
}

void DrawingCanvas::paintTopView(QPainter &painter, const ShotCameraView &v, const CameraPathView &way, double at)
{
    const shotcam::World world = v.state.view3D->world;
    const shotcam::CameraState3D now = way.valid ? way.now : v.state.view3D->camera;
    const QTransform t = viewTransform();
    const double metre = std::sqrt(std::abs(t.determinant())) * m_planScale; // in widget px
    auto onPlan = [&](const shotcam::Vec3 &p) { return t.map(planPoint(p)); };
    painter.fillRect(rect(), kPlanGround);
    // THE FLOOR'S GRID, a square a metre (wider apart when the plan is small).
    double step = 1.0;
    for (double wider : {5.0, 10.0, 50.0, 100.0, 500.0, 1000.0})
        if (step * metre < 8.0)
            step = wider;
    if (step * metre >= 4.0) {
        double left = 0.0, right = 0.0, back = 0.0, front = 0.0;
        for (int i = 0; i < 4; ++i) {
            const shotcam::Vec3 p = planPlace(QPointF(i & 1 ? width() : 0, i & 2 ? height() : 0));
            left = i ? qMin(left, p.x) : p.x;
            right = i ? qMax(right, p.x) : p.x;
            back = i ? qMin(back, p.z) : p.z;
            front = i ? qMax(front, p.z) : p.z;
        }
        painter.setRenderHint(QPainter::Antialiasing, m_viewRotation != 0.0);
        painter.setPen(QPen(kPlanGrid, 1.0));
        for (double x = std::floor(left / step) * step; x <= right; x += step)
            painter.drawLine(onPlan(shotcam::Vec3(x, 0.0, back)), onPlan(shotcam::Vec3(x, 0.0, front)));
        for (double z = std::floor(back / step) * step; z <= front; z += step)
            painter.drawLine(onPlan(shotcam::Vec3(left, 0.0, z)), onPlan(shotcam::Vec3(right, 0.0, z)));
        painter.setRenderHint(QPainter::Antialiasing, true);
    }
    // THE 3D MODELS FROM ABOVE: one picture of them all, from so high that it is a plan; a model with no picture (no
    // OpenGL 3.3) is the ground its box stands on.
    QRectF ground;
    double highest = 0.0;
    QVector<QPolygonF> grounds;
    for (const Layer &layer : m_panel->layers) {
        shotcam::Vec3 corners[8];
        if (!m_panel->layerDrawn(layer) || !shotcam::modelBox(*m_panel, layer, at, world, corners))
            continue;
        QVector<QPointF> feet;
        for (const shotcam::Vec3 &p : corners) {
            feet << QPointF(p.x, p.z);
            highest = ground.isNull() && feet.size() == 1 ? p.y : qMax(highest, p.y);
        }
        const QPolygonF stands = hullOf(feet);
        ground = ground.isNull() ? stands.boundingRect() : ground.united(stands.boundingRect());
        grounds << stands;
    }
    if (!grounds.isEmpty()) {
        const double shape = world.frame.height() > 0.0 ? world.frame.width() / world.frame.height() : 1.0;
        const double across = qMax(0.01, 1.02 * qMax(ground.width(), ground.height() * shape));
        auto seen = std::make_shared<shotcam::View3D>();
        seen->world = world;
        seen->picture = shotcam::SetPicture::ModelsAlone;
        seen->camera.place = shotcam::Vec3(ground.center().x(), highest + kPlanHigh * across, ground.center().y());
        seen->camera.tilt = -90.0;
        seen->camera.lens = shotcam::kFrameWidth3DMm * kPlanHigh;
        shotcam::CameraState s = v.state;
        s.view3D = seen;
        const double wide = qBound(64.0, across * metre * devicePixelRatioF(), 2048.0);
        const QImage picture = shotcam::viewThrough3D(*m_panel, stage(), s, 1.0,
                                                      QSize(qRound(wide), qMax(2, qRound(wide / shape))), at);
        bool drawn = false;
        for (int y = 0; y < 64 && !drawn && !picture.isNull(); ++y)
            for (int x = 0; x < 64 && !drawn; ++x)
                drawn = qAlpha(picture.pixel(x * (picture.width() - 1) / 63, y * (picture.height() - 1) / 63)) > 0;
        if (drawn) {
            const QSizeF size(across * m_planScale, across / shape * m_planScale);
            const QPointF c = planPoint(shotcam::Vec3(ground.center().x(), 0.0, ground.center().y()));
            painter.save();
            painter.setWorldTransform(t, true);
            painter.drawImage(QRectF(c - QPointF(size.width(), size.height()) / 2.0, size), picture);
            painter.restore();
        } else {
            painter.setPen(QPen(QColor(0x8a, 0x8a, 0x90), 1.0));
            painter.setBrush(QColor(0x8a, 0x8a, 0x90, 70));
            for (const QPolygonF &stands : std::as_const(grounds)) {
                QPolygonF shown;
                for (const QPointF &p : stands)
                    shown << onPlan(shotcam::Vec3(p.x(), 0.0, p.y()));
                painter.drawPolygon(shown);
            }
        }
    }
    const QVector<PlanThing> things = planThings(world, at);
    // WHERE IT WAS, while a thing is in hand (round 4D2, Figma C4-5 section 1): faint and dashed, until the pen lifts.
    if (!m_setWas.isEmpty() && (m_camDrag == kCamCard || m_camDrag == kCamModel)) {
        QPolygonF was;
        if (m_camDrag == kCamCard) {
            const QLineF bar = barOnScreen(onPlan(m_setWas.constFirst()), onPlan(m_setWas.constLast()));
            was = roundBar(bar, 2.5);
        } else {
            QVector<QPointF> feet;
            for (const shotcam::Vec3 &p : std::as_const(m_setWas))
                feet << onPlan(p);
            was = hullOf(feet);
        }
        painter.setPen(QPen(QColor(0xa4, 0xa7, 0xae, 190), 1.0, Qt::DashLine, Qt::FlatCap));
        painter.setBrush(QColor(0xa4, 0xa7, 0xae, 40));
        painter.drawPolygon(was);
    }
    // THE WAY A CARD OR A MODEL WALKS between its keys in this panel (round 4D2, section 3 as drawn): dotted, in the layer
    // keys' colour, and a faint mark of it at each key - a card's bar, a model's middle.
    for (const PlanThing &thing : things) {
        const Layer &layer = m_panel->layers.at(thing.layer);
        QVector<double> ats;
        if (layer.moves())
            for (const shotcam::LayerKey &k : layer.keys)
                ats << k.at;
        if (const Layer *folder = thing.model ? nullptr : m_panel->movingFolderOf(layer))
            for (const shotcam::LayerKey &k : folder->keys)
                ats << k.at;
        std::sort(ats.begin(), ats.end());
        ats.erase(std::unique(ats.begin(), ats.end()), ats.end());
        if (ats.size() < 2)
            continue;
        auto standsAt = [&](double when, shotcam::Vec3 *left, shotcam::Vec3 *right) {
            if (!thing.model)
                return shotcam::cardEnds(*m_panel, layer, when, world, left, right);
            const bool there = shotcam::layerPlace(*m_panel, layer, when, world, true, shotcam::Vec3(), left);
            *right = *left;
            return there;
        };
        QPolygonF walk;
        QVector<QLineF> stops;
        double longest = 0.0;
        for (int i = 0; i < ats.size(); ++i) {
            constexpr int kSteps = 8; // (a straight line; with its folder walking too, a curve)
            for (int s = 0; s < (i + 1 < ats.size() ? kSteps : 1); ++s) {
                shotcam::Vec3 left, right;
                const double when = s == 0 ? ats.at(i) : ats.at(i) + (ats.at(i + 1) - ats.at(i)) * s / kSteps;
                if (!standsAt(when, &left, &right))
                    continue;
                const QLineF bar(onPlan(left), onPlan(right));
                walk << bar.center();
                longest = qMax(longest, QLineF(walk.constFirst(), walk.constLast()).length());
                if (s == 0)
                    stops << bar;
            }
        }
        if (longest < 2.0) // it only turns, sizes or fades there
            continue;
        QColor ink = SankoKeyColors::key(SankoKeyColors::Row::Layer);
        QPen dotted(ink, 1.5, Qt::CustomDashLine, Qt::FlatCap, Qt::RoundJoin);
        dotted.setDashPattern({2.0, 2.0});
        painter.setPen(dotted);
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(walk);
        ink.setAlpha(110);
        for (const QLineF &stop : std::as_const(stops)) {
            if (thing.model) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(ink);
                painter.drawEllipse(stop.p1(), 3.0, 3.0);
            } else {
                painter.setPen(QPen(ink, 3.0, Qt::SolidLine, Qt::FlatCap));
                painter.drawLine(barOnScreen(stop.p1(), stop.p2()));
            }
        }
    }
    // THE DRAWINGS, each a bar where its card stands, as wide as its art, in the drawing's main colour (round 4D2; until
    // then they were all one grey) - a dark one lighter, so that it shows on the plan's ground.
    for (const PlanThing &thing : things)
        if (!thing.model) {
            painter.setPen(QPen(barColour(shotcam::mainColour(m_panel->layers.at(thing.layer))), 4.0, Qt::SolidLine, Qt::FlatCap));
            painter.drawLine(barOnScreen(thing.shape.at(0), thing.shape.at(1)));
        }
    // SELECTED IN THE LAYERS PANEL (round 4E1b; Figma C4-7, the user's answer 1 of 2026-12-19): a white line 2 px wide
    // round the thing's shape, as the FRAMES lane's selection - the layers selected, and a selected folder's own. It lies
    // just inside where the pointer's purple outline goes (that one as before), so a selected thing under the pointer
    // shows both: a card's oblong 1.75 to 3.75 px from its middle line, a model's outline 0.75 to 2.75 px in. Found here,
    // drawn after what the camera sees: under that faint purple it was lavender, not white (the slice's first run).
    m_planOutlined.clear();
    QVector<QPolygonF> selectedLines;
    for (const PlanThing &thing : things) {
        const Layer &layer = m_panel->layers.at(thing.layer);
        if (!m_selectedLayerIds.contains(layer.id) && (layer.groupId.isEmpty() || !m_selectedLayerIds.contains(layer.groupId)))
            continue;
        QPolygonF line;
        if (thing.model) {
            line = insetConvex(thing.shape, 1.75);
            if (line.isEmpty())
                line = thing.shape; // too small to go in: on its edge
        } else {
            line = roundBar(barOnScreen(thing.shape.at(0), thing.shape.at(1)), 2.75);
        }
        selectedLines << line;
        m_planOutlined << layer.id;
    }
    // IN HAND, OR UNDER THE POINTER: the purple outline.
    {
        const bool inHand = m_camDrag == kCamCard || m_camDrag == kCamModel;
        const QString lit = inHand ? m_setMove.layer
            : m_camDrag < 0 && (m_camHover == kCamCard || m_camHover == kCamModel) ? m_setHover : QString();
        for (const PlanThing &thing : things)
            if (!lit.isEmpty() && m_panel->layers.at(thing.layer).id == lit) {
                painter.setPen(QPen(kCamAccent, 1.5, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
                painter.setBrush(Qt::NoBrush);
                painter.drawPolygon(thing.model ? thing.shape
                                                : roundBar(barOnScreen(thing.shape.at(0), thing.shape.at(1)), 4.5));
            }
    }
    // WHAT THE CAMERA SEES, as far as a little beyond what it looks at (or the picture plane).
    QVector<QPointF> sight{onPlan(now.place)};
    for (const shotcam::Vec3 &corner : frameCorners(now, world, 1.25 * shotcam::planeDistance(now, world)))
        sight << onPlan(corner);
    painter.setPen(QPen(QColor(kCamAccent.red(), kCamAccent.green(), kCamAccent.blue(), 150), 1.0));
    painter.setBrush(QColor(kCamAccent.red(), kCamAccent.green(), kCamAccent.blue(), 40));
    painter.drawPolygon(hullOf(sight));
    // The selected ones' white lines (above), over what the camera sees.
    painter.setPen(QPen(Qt::white, 2.0, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    for (const QPolygonF &line : std::as_const(selectedLines))
        painter.drawPolygon(line);
    // THE PATH, the camera, its keys, what it looks at.
    auto pathLines = [&](const shotcam::CameraPath &path) {
        for (const shotcam::CameraPath::Move &move : path.moves) {
            QPolygonF line;
            for (const shotcam::Vec3 &p : move.points)
                line << onPlan(p);
            if (!move.holds)
                painter.drawPolyline(line);
        }
    };
    painter.setBrush(Qt::NoBrush);
    if (m_camDrag == kCamSelf && m_setWay.valid) { // where the camera in hand was, and its path (round 4D2)
        QPen faint = pathPen();
        QColor ink = faint.color();
        ink.setAlpha(90);
        faint.setColor(ink);
        painter.setPen(faint);
        pathLines(m_setWay.path);
        painter.setPen(QPen(QColor(0xa4, 0xa7, 0xae, 190), 1.0, Qt::DashLine, Qt::FlatCap));
        painter.setBrush(QColor(0xa4, 0xa7, 0xae, 40));
        painter.drawPolygon(cameraOnPlan(m_setWay.now));
        painter.setBrush(Qt::NoBrush);
    }
    painter.setPen(pathPen());
    pathLines(way.path);
    painter.setPen(QPen(QColor(0xe5, 0xe5, 0xed), 1.2, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
    painter.setBrush(kSetCameraBody);
    painter.drawPolygon(cameraOnPlan(now));
    if (m_camDrag == kCamSelf || (m_camDrag < 0 && m_camHover == kCamSelf)) {
        painter.setPen(QPen(kCamAccent, 1.5, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(cameraOnPlan(now, 3.0));
    }
    const bool held = m_camDrag == kCamPathKey;
    if (held) { // where the key's point was
        QPen dotted(SankoKeyColors::key(SankoKeyColors::Row::Camera), 1.2, Qt::CustomDashLine, Qt::FlatCap);
        dotted.setDashPattern({1.5, 1.5});
        painter.setPen(dotted);
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(diamondAt(onPlan(m_pathFrom), kPathPoint));
    }
    auto point = [&](int i) {
        const bool lit = held ? way.path.keys.at(i) == m_pathKey : i == m_pathHover;
        paintPathPoint(painter, onPlan(way.path.places.at(i)), i == way.atPlayhead, lit);
    };
    for (int i = 0; i < way.path.places.size(); ++i)
        if (i != way.atPlayhead)
            point(i);
    if (way.atPlayhead >= 0 && way.atPlayhead < way.path.places.size()) // the white one over the others at its place
        point(way.atPlayhead);
    if (now.hasTarget)
        paintCamera3DTarget(painter, onPlan(now.target));
    // THE READOUT at the pointer: where the thing in hand is - metres right of the base camera, and in front of it; a
    // card's Depth (round 4D2).
    if (m_camDrag >= kCamPathKey) {
        painter.setFont(camChipFont(font()));
        const QString text = shotCamera3DReadout();
        const double w = qCeil(QFontMetricsF(painter.font()).horizontalAdvance(text) + 20.0);
        QRectF r(m_camPointer + QPointF(14, 10), QSizeF(w, 24));
        r.moveLeft(qBound(4.0, r.left(), width() - w - 4.0));
        r.moveTop(qBound(4.0, r.top(), height() - 28.0));
        paintCamChip(painter, r, text, QColor(0x16, 0x16, 0x16), QColor(0x2a, 0x2a, 0x2a), QColor(0xdd, 0xdd, 0xdd), false);
    }
}

// --- Look At and the 3D Quick Moves on the canvas (round 4C, 2026-12-16; Figma C4-1 section 3) --------------------

void DrawingCanvas::setShotCameraPicking(bool on)
{
    if (on == m_camPicking)
        return;
    m_camPicking = on;
    if (!on)
        m_camPickPrompt.clear(); // (round 4E: the next pick is Look At's unless told otherwise)
    if (on && m_camDrag < 0)
        m_camHover = -1;
    queueNoteBarSync();
    update();
    if (m_tool == Camera && m_camDrag < 0)
        shotCameraUpdateCursor(on ? -1 : shotCameraHitTest(m_pointerPos));
}

void DrawingCanvas::setShotCameraPickPrompt(const QString &prompt)
{
    m_camPickPrompt = prompt;
    queueNoteBarSync();
}

QPointF DrawingCanvas::fromFrameCentre(const QPointF &widgetPos) const
{
    return toCanvasF(widgetPos) - stage().frameCentre(); // the held frame's pixels are the stage's
}

QPolygonF DrawingCanvas::shotCameraPreviewQuad(const ShotCameraView &v, const shotcam::CameraState &s, QPointF *centre,
                                               bool *centreSeen) const
{
    const shotcam::CameraState eye = shotCameraShownState(v);
    if (!shotCamera3D(v) || !s.view3D || !eye.view3D) {
        const QPolygonF quad = shotCameraWidgetQuad(s);
        if (centre && quad.size() == 4)
            *centre = (quad.at(0) + quad.at(2)) / 2.0;
        if (centreSeen)
            *centreSeen = quad.size() == 4;
        return quad;
    }
    const shotcam::Stage st = stage();
    const QSizeF size(st.frame);
    const QRectF frame(st.frameCentre() - QPointF(size.width() / 2.0, size.height() / 2.0), size);
    QPointF middle;
    bool seen = false;
    const QPolygonF quad = shotcam::frameSeenFrom(eye.view3D->camera, s.view3D->camera, eye.view3D->world, frame, &middle,
                                                  &seen);
    const QTransform t = viewTransform();
    if (centre)
        *centre = t.map(middle);
    if (centreSeen)
        *centreSeen = seen;
    return t.map(quad);
}

bool DrawingCanvas::shotCameraTargetAt(const ShotCameraView &v, QPointF *at) const
{
    if (!shotCamera3D(v))
        return false;
    if (m_camDrag == kCamTarget) { // in hand: where the pointer is
        *at = m_camPointer;
        return true;
    }
    const shotcam::CameraState s = shotCameraShownState(v);
    if (!s.view3D || !s.view3D->camera.hasTarget)
        return false;
    const shotcam::Stage st = stage();
    const QSizeF size(st.frame);
    const QRectF frame(st.frameCentre() - QPointF(size.width() / 2.0, size.height() / 2.0), size);
    double ahead = 0.0;
    const QPointF p = shotcam::projectPoint(s.view3D->camera, s.view3D->world, s.view3D->camera.target, frame, false, &ahead);
    if (!(ahead > 0.0))
        return false;
    *at = viewTransform().map(p);
    return true;
}

void DrawingCanvas::paintCamera3DTarget(QPainter &painter, const QPointF &at) const
{
    // "The target shows as a small purple ring at its place: a handle, nothing written over the canvas" (C4-1, the
    // target on the canvas): 18 px across, 2 px, with a cross of 8.
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(kCamAccent, 2.0));
    painter.drawEllipse(at, kCamTargetRing, kCamTargetRing);
    painter.setPen(QPen(kCamAccent, 1.4, Qt::SolidLine, Qt::FlatCap));
    painter.drawLine(at - QPointF(4.0, 0.0), at + QPointF(4.0, 0.0));
    painter.drawLine(at - QPointF(0.0, 4.0), at + QPointF(0.0, 4.0));
    painter.restore();
}

QPointF DrawingCanvas::shotCameraTargetForTest() const
{
    QPointF at;
    return shotCameraTargetAt(shotCameraView(), &at) ? at : QPointF();
}

bool DrawingCanvas::shotCamera3DForTest() const
{
    return shotCamera3D(shotCameraView());
}

QPointF DrawingCanvas::camera3DCentreForTest() const
{
    const ShotCameraView v = shotCameraView();
    return shotCamera3D(v) ? modelGizmoPoint(camera3DRingsAs(shotCameraShownState(v)), 0.0, 0.0) : QPointF();
}

QPointF DrawingCanvas::camera3DRingPointForTest(int ring, double along) const
{
    const ShotCameraView v = shotCameraView();
    if (!shotCamera3D(v))
        return QPointF();
    const Layer::Model3D m = camera3DRingsAs(shotCameraShownState(v));
    const double tilt = qDegreesToRadians(m.tilt), roll = qDegreesToRadians(m.roll);
    const double cr = std::cos(roll), sr = std::sin(roll);
    auto at = [&](double x, double y) { return modelGizmoPoint(m, x * cr - y * sr, x * sr + y * cr); };
    if (ring == kCamPan) {
        const double a = qDegreesToRadians(along);
        return at(std::cos(a), -std::sin(a) * std::sin(tilt));
    }
    if (ring == kCamTilt)
        return at(0.0, along);
    const double a = qDegreesToRadians(along);
    return modelGizmoPoint(m, std::cos(a), std::sin(a));
}

QString DrawingCanvas::shotCameraReadoutForTest() const
{
    if (m_camDrag < 0)
        return QString();
    if (m_camLive.view3D && shotcam::hasDraw3D())
        return shotCamera3DReadout();
    if (m_camDrag == 0)
        return QString();
    return m_camDrag <= 4 ? QString::number(m_camLive.zoom, 'f', 2) + QChar(0x00D7)
                          : QString::number(m_camLive.rotation, 'f', 1) + QChar(0x00B0);
}

bool DrawingCanvas::shotCameraDrawingViewChip() const
{
    // View > Drawing Overlays > Depth Note (2026-11-21): on by default.
    if (m_tool == Camera || !m_panel || !m_drawingOverlays[OverlayDepthNote])
        return false;
    if (poseMode()) // the Move tool on an animated layer shows the motion (batch I-1)
        return false;
    const ShotCameraView v = shotCameraView();
    return (v.valid && shotcam::layeredShot(*m_panel, shotCameraShownState(v), stage()))
        || (m_panel->hasMotion() && motionView().valid);
}

QString DrawingCanvas::drawingViewChipForTest() const
{
    return shotCameraDrawingViewChip() ? drawingViewChipText() : QString();
}

bool DrawingCanvas::shotCameraDepthViewForTest() const
{
    const ShotCameraView v = m_tool == Camera ? shotCameraView() : ShotCameraView();
    return v.valid && m_panel
        && shotcam::layeredShot(*m_panel, shotCameraShownState(v), stage());
}

QPolygonF DrawingCanvas::shotCameraPreviewStartForTest() const
{
    const ShotCameraView v = shotCameraView();
    return v.valid && v.previewValid ? shotCameraPreviewQuad(v, v.previewStart) : QPolygonF();
}

QPolygonF DrawingCanvas::shotCameraPreviewEndForTest() const
{
    const ShotCameraView v = shotCameraView();
    return v.valid && v.previewValid ? shotCameraPreviewQuad(v, v.previewEnd) : QPolygonF();
}

QPolygonF DrawingCanvas::shotCameraQuadForTest() const
{
    const ShotCameraView v = shotCameraView();
    if (!v.valid || (m_tool != Camera && !v.sceneHasKeys && !stage().hasMargin()))
        return QPolygonF();
    return shotCameraWidgetQuad(shotCameraShownState(v));
}

int DrawingCanvas::shotCameraHitForTest(const QPointF &widgetPos, Qt::KeyboardModifiers mods) const
{
    return shotCameraHitTest(widgetPos, mods);
}

QVector<QPointF> DrawingCanvas::shotCameraHandlesForTest() const
{
    const ShotCameraView v = shotCameraView();
    if (!v.valid || m_tool != Camera)
        return {};
    return shotCameraHandles(shotCameraWidgetQuad(shotCameraShownState(v)));
}

QString DrawingCanvas::shotCameraChipForTest() const
{
    const ShotCameraView v = shotCameraView();
    if (!v.valid || m_tool != Camera)
        return QString();
    return shotCameraChipText(v, shotCameraShownState(v));
}

// The active layer, but only when it can legally take strokes: locked layers
// ignore input entirely (no cursor change), hidden layers can't be drawn on
// (the stroke would be invisible), and a panel with no layers draws nowhere.
Layer *DrawingCanvas::editableActiveLayer() const
{
    // A 3D LAYER'S PIXELS ARE ITS MODEL'S PICTURE (Camera Phase 3, round 3B): never painted on,
    // erased, filled, cut or moved as pixels. Every tool that asks here is refused, and
    // layerRefusal says why.
    Layer *layer = usableActiveLayer();
    return layer && !layer->is3D() ? layer : nullptr;
}

// The active layer when it may be worked on at all - what editableActiveLayer was before a layer
// could be a 3D model: the Move box of an animated layer asks here, since a 3D layer's keys move its
// picture as they move a drawing (Figma C3-1 section 5).
Layer *DrawingCanvas::usableActiveLayer() const
{
    if (!m_panel)
        return nullptr;
    Layer *layer = m_panel->activeLayer();
    // Group folders are organisation rows, never paint targets; a member of
    // a hidden folder is as un-drawable as a hidden layer.
    if (!layer || layer->locked || isGroupLayer(*layer)
        || !m_panel->layerEffectivelyVisible(*layer))
        return nullptr;
    return layer;
}

bool DrawingCanvas::importImage(const QString &filePath)
{
    if (!m_panel)
        return false;

    QImage loaded(filePath);
    if (loaded.isNull()) {
        QMessageBox::warning(this, QStringLiteral("Import Image"),
                             QStringLiteral("Could not load the selected image."));
        return false;
    }

    // The import becomes a NEW image-type layer above the active one — the
    // existing drawing is never overwritten (delete the layer to discard it).
    // Both the padding buffer AND the fit target come from the panel's own
    // size (they used to come from two different oracles).
    QImage content = makeLayerImage(canvasSize());
    {
        QPainter painter(&content);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        QSize target = loaded.size();
        target.scale(canvasSize(), Qt::KeepAspectRatio);
        QRect r(QPoint(0, 0), target);
        r.moveCenter(content.rect().center());
        painter.drawImage(r, loaded);
    }

    Layer layer =
        makeRasterLayer(QFileInfo(filePath).completeBaseName(), canvasSize());
    layer.type = QStringLiteral("image");
    layer.image = content;

    const int insertAt = qBound(0, m_panel->activeLayerIndex + 1, m_panel->layers.size());
    m_panel->layers.insert(insertAt, layer);
    m_panel->activeLayerIndex = insertAt;

    invalidateComposite();
    update();
    emit layersChanged();  // Layer panel rebuilds its rows
    emit contentChanged(); // refreshes the panel thumbnail
    return true;
}

// Tight bounding rect of the non-transparent pixels (empty if the image is
// fully transparent). Used to auto-frame the Move tool's transform box.
static QRect opaquePixelBounds(const QImage &image)
{
    const QImage img = image.format() == QImage::Format_ARGB32_Premultiplied
        ? image
        : image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    int minX = img.width(), minY = img.height(), maxX = -1, maxY = -1;
    for (int y = 0; y < img.height(); ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            if (qAlpha(line[x]) == 0)
                continue;
            minX = qMin(minX, x);
            maxX = qMax(maxX, x);
            minY = qMin(minY, y);
            maxY = y; // rows scan top-to-bottom
        }
    }
    if (maxX < 0)
        return QRect();
    return QRect(QPoint(minX, minY), QPoint(maxX, maxY));
}

// KEPT ART (batch B1, 2026-11-11; Figma B-1; the user's notes 1.2 and 1.9). Until now a
// move, scale, rotate, warp or paste that landed past the stage was cut there: the
// layer's full image is the stage, nothing more (in the reproduction, 67,938 px of the
// waves moved 250 px past the edge were gone, and moving them back did not bring them
// back). Batch 6c already keeps art outside the stage, in the layer's tiles, when a
// stage shrinks; a landing now writes there too. The full image stays the stage, so
// every tool works as it did; the Move tool lifts the kept part with the rest.
static constexpr int kKeptArtMax = 8192;      // across and down: the canvas's own cap
static constexpr qreal kKeptArtShown = 0.35;  // kept art with the Move tool (Q-B2)

bool DrawingCanvas::keepsArt(const Layer &layer) const
{
    return m_panel && !isGroupLayer(layer) && layer.type != QLatin1String("background");
}

QRect DrawingCanvas::layerArtBounds(const Layer &layer) const
{
    QRect art = opaquePixelBounds(layer.image);
    if (keepsArt(layer) && layer.tiles) {
        const QPoint at = m_panel->frameAt(); // canvas px = frame px + at
        const QRect hidden = layertiles::hiddenBounds(*layer.tiles, QRect(-at, layer.image.size()));
        if (!hidden.isEmpty())
            art = art.isEmpty() ? hidden.translated(at) : art.united(hidden.translated(at));
    }
    return art;
}

QImage DrawingCanvas::layerArtImage(const Layer &layer, const QRect &rect) const
{
    QImage out;
    if (keepsArt(layer) && layer.tiles)
        out = layertiles::unfold(*layer.tiles, rect.translated(-m_panel->frameAt()));
    if (out.isNull() || out.size() != rect.size() || out.format() != QImage::Format_ARGB32_Premultiplied) {
        out = QImage(rect.size(), QImage::Format_ARGB32_Premultiplied);
        out.fill(Qt::transparent);
    }
    // The stage from the full image: the tiles' part of it may be older.
    const QRect inStage = rect.intersected(QRect(QPoint(0, 0), layer.image.size()));
    if (!inStage.isEmpty()) {
        QPainter p(&out);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(inStage.topLeft() - rect.topLeft(), layer.image, inStage);
    }
    return out;
}

// What of `wanted` a layer may hold: at most kKeptArtMax px across and down, the
// stage always inside it, and on each axis placed toward the side the art goes
// further past the stage.
QRect DrawingCanvas::keptArtWindow(const QRect &wanted) const
{
    const QRect stage(QPoint(0, 0), canvasSize());
    const QRect all = wanted.united(stage);
    auto axis = [](int s0, int s1, int a0, int a1, int *w0, int *w1) {
        if (a1 - a0 + 1 <= kKeptArtMax) {
            *w0 = a0;
            *w1 = a1;
            return;
        }
        const int minStart = s1 - kKeptArtMax + 1, maxStart = s0; // the stage stays inside
        const int start = (s0 - a0) >= (a1 - s1) ? qMax(minStart, a0)
                                                 : qMin(maxStart, a1 - kKeptArtMax + 1);
        *w0 = start;
        *w1 = start + kKeptArtMax - 1;
    };
    int x0, x1, y0, y1;
    axis(stage.left(), stage.right(), all.left(), all.right(), &x0, &x1);
    axis(stage.top(), stage.bottom(), all.top(), all.bottom(), &y0, &y1);
    return QRect(QPoint(x0, y0), QPoint(x1, y1)).intersected(all);
}

DrawingCanvas::KeptLanding DrawingCanvas::landKeptArt(const Layer &layer, const QRect &reach,
                                                      const std::function<void(QPainter &)> &paint,
                                                      const QRect &lifted) const
{
    KeptLanding out;
    const QRect stage(QPoint(0, 0), layer.image.size());
    const QRect wanted = reach.united(stage);
    const QRect window = keptArtWindow(wanted);
    out.limited = !window.contains(wanted);
    QImage big = layerArtImage(layer, window);
    {
        QPainter p(&big);
        p.translate(-window.topLeft()); // `paint` draws in canvas px
        paint(p);
    }
    out.image = big.copy(stage.translated(-window.topLeft()));
    // The whole window into the tiles; what they hold outside it stays as it was.
    out.tiles = layertiles::fold(big, m_panel->frameAt() - window.topLeft(), 0u, layer.tiles,
                                 out.image.cacheKey());
    // A lift far on one side landed far on the other: the window holds the landing,
    // and what was lifted from outside it is emptied here (a lift past the stage is
    // the whole rectangle - beginTransform).
    if (!lifted.isEmpty() && !window.contains(lifted)) {
        const QRegion behind = QRegion(lifted).subtracted(QRegion(window));
        for (const QRect &part : behind) {
            QImage blank(part.size(), QImage::Format_ARGB32_Premultiplied);
            blank.fill(Qt::transparent);
            out.tiles = layertiles::fold(blank, m_panel->frameAt() - part.topLeft(), 0u, out.tiles,
                                         out.image.cacheKey());
        }
    }
    return out;
}

void DrawingCanvas::shiftLayerArt(Layer *layer, const QPoint &by)
{
    if (!layer || !m_panel || by.isNull() || isGroupLayer(*layer) || !keepsArt(*layer))
        return;
    const QPoint at = m_panel->frameAt(); // canvas px = frame px + at; the tiles are in frame px
    bool limited = false;
    layer->forEachPixels([&](LayerPixels &px) {
        if (!px.hasPixels())
            return;
        const QRect stage(-at, px.pixelSize());
        layertiles::TilesPtr tiles = px.tiles;
        if (!px.image.isNull() && !px.tilesCurrent()) // drawn on since: the stage from the image, the kept art as it was
            tiles = layertiles::fold(px.image, at, 0u, px.tiles, px.image.cacheKey());
        if (!tiles)
            return;
        tiles = layertiles::shifted(*tiles, by);
        const QRect art = layertiles::hiddenBounds(*tiles, QRect()); // (all of it)
        if (!art.isEmpty()) {
            const QRect window = keptArtWindow(art.translated(at)).translated(-at);
            if (!window.contains(art)) {
                tiles = layertiles::trimmed(*tiles, window);
                limited = true;
            }
        }
        if (!px.image.isNull()) {
            px.image = layertiles::unfold(*tiles, stage);
            px.tilesOf = px.image.cacheKey();
        }
        px.tiles = tiles;
        px.stageRect = stage;
    });
    invalidateComposite();
    update();
    if (limited)
        emit keptArtLimitReached();
}

// Where a lifted buffer lands with the box (or the warp) as it is now, canvas px,
// padded for the antialiased rim.
QRect DrawingCanvas::landedBounds(const QImage &buffer) const
{
    if (!m_warpDirty || !m_tpsValid)
        return boxTransform().mapRect(QRectF(buffer.rect())).toAlignedRect().adjusted(-2, -2, 2, 2);
    QRectF bounds;
    const int n = 16;
    for (int j = 0; j <= n; ++j)
        for (int i = 0; i <= n; ++i) {
            const QPointF p = warpMap(QPointF(m_moveSrcRect.width() * i / qreal(n),
                                              m_moveSrcRect.height() * j / qreal(n)));
            bounds = bounds.isNull() ? QRectF(p, QSizeF(0.01, 0.01)) : bounds.united(QRectF(p, QSizeF(0.01, 0.01)));
        }
    return bounds.toAlignedRect().adjusted(-8, -8, 8, 8);
}

void DrawingCanvas::paintStageAndKept(QPainter &painter, const QRectF &bounds,
                                      const std::function<void()> &draw) const
{
    const QRectF stage(QPointF(0, 0), QSizeF(canvasSize()));
    if (stage.contains(bounds)) {
        draw(); // the common case, exactly as before
        return;
    }
    painter.save();
    painter.setClipRect(stage, Qt::IntersectClip);
    draw();
    painter.restore();
    painter.save();
    QPainterPath outside;
    outside.addRect(bounds.united(stage).adjusted(-4, -4, 4, 4));
    outside.addRect(stage); // odd-even: the ring around the stage
    painter.setClipPath(outside, Qt::IntersectClip);
    painter.setOpacity(painter.opacity() * kKeptArtShown);
    draw();
    painter.restore();
}

void DrawingCanvas::setTool(Tool tool)
{
    clearPenUiLatch(); // a latched pen tap does not survive a tool change
    m_poseDrag = PoseNone; // ...nor the Move box's drag on an animated layer (batch I-1)
    modelRelease(true);    // ...nor a 3D layer's, which goes back where it began (round 3C)
    m_modelHover = ModelNone;
    releaseHeldNotes();    // ...nor a stroke's hold on the notes (batch I-1b)
    queueNoteBarSync();    // the status bar's note follows the tool, painted or not

    // A pick waiting or under way ends with a tool change, taking nothing (batch D).
    if (tool != m_tool) {
        if (m_picking) {
            m_picking = false;
            update();
        }
        if (m_pickArmed) {
            m_pickArmed = false;
            emit colorPickArmedChanged(false);
        }
    }

    const Tool previous = m_tool;
    if (tool != Move)
        letGoKeyGhosts(); // the Move tool left: a 3D model's key ghost pictures go (round 4G, part c)
    commitQuickShape(); // a pending QuickShape bakes before the tool changes
    commitFloating(); // an un-committed paste lands before the tool changes
    if (m_xformActive && tool != Move)
        commitTransform(false); // leaving Move finalises the box — no re-lift
    if (m_tool == SelectPoly && !m_lassoPts.isEmpty()) {
        m_lassoPts.clear(); // an un-closed polygon selection never survives
        setMouseTracking(false);
    }
    m_tool = tool;
    // Leaving the Camera tool mid-drag lands the drag (one request).
    if (m_camDrag >= 0 && tool != Camera)
        shotCameraFinishDrag();
    if (m_camPicking && tool != Camera) { // Look At's picking is the Camera tool's (round 4C)
        setShotCameraPicking(false);
        emit shotCameraPickingStopped();
    }
    if (m_setView != SetView::Camera && tool != Camera) // ...and so are Explore view and Top View (round 4D)
        setSetView(SetView::Camera);
    // One canvas mode at a time: another tool ends Stage mode, and cancels it.
    if (m_stageMode && tool != Camera)
        emit stageModeAbandoned();
    // Perspective hover feedback (handles grow under the cursor) needs
    // buttonless move events, as does the Camera tool's (the body tints,
    // the cursor names the handle); SelectPoly manages its own tracking.
    // (...and the Move tool's, round 3C: a 3D layer's ring under the pen - toolTracksHover.)
    if (tool == Perspective || tool == Camera || tool == Move)
        setMouseTracking(true);
    else if (tool != SelectPoly)
        setMouseTracking(false);
    m_perspHover = -1;
    m_camHover = -1;
    cancelShape(); // an in-progress shape never survives a tool switch
    // Activating Move shows the transform box at once (like Photoshop).
    if (tool == Move)
        liftDefaultTransformBox();
    if (!m_panning)
        setCursor(m_spaceHeld ? QCursor(Qt::OpenHandCursor) : toolCursor());
    m_pickCursorOn = false; // the tool's own pointer and tracking were just set above
    if (m_pickArmed || (m_altHeld && m_tool == Brush)) // the same tool again with a pick
        refreshPickCursor(); // waiting, or Alt still held: the dropper
    update(); // the selection itself DOES survive (Select -> Move flow)
    refreshToolCursor(); // the new tool's cursor and circle where the pointer already is
    if (m_tool != previous)
        emit toolChanged(m_tool); // per-tool Size CTL sliders re-sync
}

// ===== CONTEXTUAL CURSORS (batch G; Figma G-1 645:702, approved 2026-11-19) =================

QString DrawingCanvas::layerRefusal() const
{
    const Layer *layer = m_panel ? m_panel->activeLayer() : nullptr;
    if (!layer || isGroupLayer(*layer))
        return QString(); // a folder, or none: not a lock or an eye - as before
    const QString name = layer->name.isEmpty() ? QStringLiteral("The layer") : layer->name;
    if (layer->locked && !layer->visible)
        return name + QStringLiteral(" is locked and hidden");
    if (layer->locked)
        return name + QStringLiteral(" is locked");
    if (!layer->visible)
        return name + QStringLiteral(" is hidden");
    if (!m_panel->layerEffectivelyVisible(*layer))
        return name + QStringLiteral(" is in a hidden folder");
    // A 3D LAYER (round 3B; Figma C3-1 section 2: "It cannot be painted on: the Brush on it says in
    // amber 'Room is a 3D layer: draw on a layer above it'"). The Move tool is never refused on it
    // (round 3C, the user's answer 1 to hand test 3B: it "moves and scales a 3D layer directly, as on
    // a drawing, with no need for its Animate diamond" - 3B's note about the diamond is gone).
    if (layer->is3D()) {
        if (m_tool == Move)
            return QString();
        return name + QStringLiteral(" is a 3D layer: draw on a layer above it");
    }
    return QString();
}

// Exactly where mousePressEvent's editable-layer gate would stop a press: not the Camera or
// Perspective tool (theirs come first), not with the Move box or a paste floating (theirs
// too); Fill, Shapes and Move only over the paper (off it a press of theirs does nothing
// anyway); the Brush, the Eraser and the selection tools anywhere - they may start off it.
bool DrawingCanvas::pressRefusedAt(const QPointF &widgetPos) const
{
    if (!m_panel || m_tool == Camera || m_tool == Perspective || m_qsEditing
        || (m_xformActive && m_tool == Move) || (m_floatActive && m_floatFromPaste)
        || layerRefusal().isEmpty())
        return false;
    switch (m_tool) {
    case Brush:
    case Eraser:
    case SelectRect:
    case SelectEllipse:
    case Lasso:
    case SelectPoly:
        return true;
    case Fill:
    case Shapes:
    case Move:
        return onPaper(widgetPos);
    default:
        return false;
    }
}

bool DrawingCanvas::toolCursorInCharge() const
{
    return !m_pickCursorOn && !m_picking && !m_spaceHeld && !m_panning && !m_rotateHeld
        && !m_rotating && !m_xformActive && !m_qsEditing && m_tool != Camera
        && m_tool != Perspective;
}

double DrawingCanvas::pointerOutlineDiameter() const
{
    const bool eraser = m_tool == Eraser;
    const int shown = eraser ? m_shownEraserSize : m_shownBrushSize;
    const int engine = eraser ? m_eraserSize : m_brushToolSize;
    // The view's own scale, as the mark is drawn through it - not scale(), whose display
    // rect is whole pixels (0.2297 for 0.23 at 1920 px wide: the circle 0.1 % small).
    const QTransform T = viewTransform();
    const double viewScale = QLineF(T.map(QPointF(0, 0)), T.map(QPointF(1, 0))).length();
    return (shown > 0 ? shown : engine) * viewScale;
}

bool DrawingCanvas::pointerOutlineWanted() const
{
    return (m_tool == Brush || m_tool == Eraser) && m_panel && m_pointerIn && isVisible()
        && toolCursorInCharge() && !pressRefusedAt(m_pointerPos)
        && !(m_symmetryDrag || symmetryGripAt(m_pointerPos)) // the grip's own arrow (batch H)
        && pointerOutlineDiameter() >= kOutlineMinPx;
}

// Away from the canvas itself (over a child, or not known to be over it) a tool shows what it
// showed before batch G - the crosshair, Move's arrows - so nothing on the canvas inherits a
// circle's empty pointer, a bucket or a "not allowed".
QString DrawingCanvas::toolCursorKind() const
{
    // A DRAG THAT SIZES A 3D LAYER FROM A CORNER (the user's A, 2026-12-03): the corner's straight
    // diagonal arrow, taken at the press, all through the drag - wherever the pen goes, on the canvas or
    // off it - until it lifts. First, so nothing under the pen on the way can change it.
    // An animated drawing's keys' box too since round UT2 (the user's answer 3).
    // Since hand test UT2 it may be any of Windows' four two-headed arrows (a corner of a turned box).
    if (m_tool == Move && m_cornerShapeHeld != Qt::ArrowCursor
        && (m_modelDrag == ModelScale || m_poseDrag == PoseScale) && !cornerKindOf(m_cornerShapeHeld).isEmpty())
        return cornerKindOf(m_cornerShapeHeld);
    // A DRAG THAT TURNS AN ANIMATED DRAWING'S KEYS' BOX (hand test UT2): the curved arrow of the corner it took at the
    // press, bent round where that corner sits now - it follows the corner round as the box turns.
    if (m_tool == Move && m_poseDrag == PoseRotate && m_poseTurnCorner >= 0)
        return QStringLiteral("turn:%1").arg(qRound(poseCornerOutDeg(m_poseTurnCorner)));
    if (!m_pointerIn)
        return m_tool == Move ? QStringLiteral("move") : QStringLiteral("cross");
    // Over the Symmetry axis's grip, or dragging it (batch H): the left-right arrow, before
    // "not allowed" - the axis moves whatever the layer is.
    if (m_symmetryDrag || symmetryGripAt(m_pointerPos))
        return QStringLiteral("axis");
    if (pressRefusedAt(m_pointerPos))
        return QStringLiteral("forbidden");
    switch (m_tool) {
    case Move: {
        // Over a corner handle of a 3D layer's Move box, no button down: the same arrow (the user's A); of
        // an animated drawing's keys' box too (round UT2, the user's answer 3).
        const bool still = m_modelDrag == ModelNone && m_poseDrag == PoseNone;
        // Over the pivot's handle, Pivot Point on (round GA-b; Figma GA-2 section 2): the move pointer - before a
        // corner's arrow or a turn's, as the handle takes the press before them.
        if (still && posePivotHandleAt(m_pointerPos))
            return QStringLiteral("move");
        const Qt::CursorShape corner = still ? boxCornerCursorAt(m_pointerPos) : Qt::ArrowCursor;
        if (!cornerKindOf(corner).isEmpty())
            return cornerKindOf(corner);
        // Just outside the keys' box, where a press turns it: the curved arrow of the nearest corner, bent round
        // where it sits on screen (hand test UT2; until then the four arrows).
        const int turnCorner = still ? poseTurnCornerAt(m_pointerPos) : -1;
        if (turnCorner >= 0)
            return QStringLiteral("turn:%1").arg(qRound(poseCornerOutDeg(turnCorner)));
        return QStringLiteral("move");
    }
    case Brush:
    case Eraser:
        return pointerOutlineWanted() ? QStringLiteral("outline") : QStringLiteral("cross");
    case Fill:
        return QStringLiteral("bucket");
    case SelectRect:
    case SelectEllipse:
    case Lasso:
    case SelectPoly:
        if (m_selOutlineMove && !m_selectionPath.isEmpty())
            return QStringLiteral("move"); // a drag moves the outline (Selection's Move)
        if (m_selOp == SelAdd)
            return QStringLiteral("add");
        if (m_selOp == SelSubtract)
            return QStringLiteral("remove");
        return QStringLiteral("cross");
    default:
        return QStringLiteral("cross");
    }
}

QCursor DrawingCanvas::toolCursor() const
{
    const QString kind = toolCursorKind();
    if (kind == QLatin1String("move"))
        return QCursor(Qt::SizeAllCursor);
    if (kind == QLatin1String("corner-fdiag"))
        return QCursor(Qt::SizeFDiagCursor);
    if (kind == QLatin1String("corner-bdiag"))
        return QCursor(Qt::SizeBDiagCursor);
    if (kind == QLatin1String("corner-hor"))
        return QCursor(Qt::SizeHorCursor);
    if (kind == QLatin1String("corner-ver"))
        return QCursor(Qt::SizeVerCursor);
    if (kind.startsWith(QLatin1String("turn:")))
        return turnCursorTowards(kind.mid(5).toDouble());
    if (kind == QLatin1String("axis"))
        return QCursor(Qt::SizeHorCursor);
    if (kind == QLatin1String("outline"))
        return QCursor(Qt::BlankCursor); // the circle is the pointer
    if (kind == QLatin1String("forbidden"))
        return QCursor(Qt::ForbiddenCursor);
    if (kind == QLatin1String("bucket"))
        return bucketCursor(devicePixelRatioF());
    if (kind == QLatin1String("add") || kind == QLatin1String("remove"))
        return selectionCursor(kind == QLatin1String("add"), devicePixelRatioF());
    return QCursor(Qt::CrossCursor);
}

namespace {
bool sameCursor(const QCursor &a, const QCursor &b)
{
    return a.shape() == b.shape()
        && (a.shape() != Qt::BitmapCursor || a.pixmap().cacheKey() == b.pixmap().cacheKey());
}
} // namespace

void DrawingCanvas::refreshToolCursor()
{
    syncPointerOutline();
    if (!toolCursorInCharge())
        return;
    const QCursor want = toolCursor();
    if (sameCursor(cursor(), want))
        return;
    setCursor(want);
}

// THE WINDOW'S POINTER IS THE CANVAS'S WHILE THE PEN IS OVER IT (the hand test of batch G,
// 2026-11-20: the timeline's resize cursor stayed on the canvas, inside the circle once).
// Windows has one pointer per window; Qt sets it to a widget's cursor when the MOUSE enters
// that widget, and a widget's own setCursor only reaches the window for the widget the mouse
// last entered. With the Brush or the Eraser the canvas keeps the pen's events, so Qt makes no
// mouse of them: no Enter, ever - and a pen that came up over the timeline's splitter handle
// (or a dock's edge) left the window the handle's double arrow, which every cursor the canvas
// set after it could not replace. So while the pen is over the canvas itself the canvas puts
// its own cursor on the window, whoever set it (the tool, Space's hand, the dropper, the Move
// box). Off the canvas, Qt's mouse made of the pen gives every other widget its own again
// (checked: the splitter handle, a dock's edge). The mouse never needed this - its moves make
// the Enters; doing it for the mouse too changes nothing.
void DrawingCanvas::syncWindowCursor()
{
    if (!m_pointerIn)
        return;
    QWindow *handle = window()->windowHandle();
    if (!handle)
        return;
    const QCursor want = cursor();
    if (!sameCursor(handle->cursor(), want))
        handle->setCursor(want);
}

void DrawingCanvas::syncPointerOutline()
{
    const bool want = pointerOutlineWanted();
    if (!want && !m_pointerOutline)
        return;
    if (!m_pointerOutline) {
        if (!parentWidget())
            return; // a canvas on its own (the lock tests): no circle
        auto *outline = new PointerOutline(parentWidget());
        outline->setGeometry(geometry());
        outline->setVisible(isVisible());
        outline->raise();
        m_pointerOutline = outline;
    }
    auto *outline = static_cast<PointerOutline *>(m_pointerOutline.data());
    // SYMMETRY (batch H): the second, lighter circle - the pointer's reflection across the
    // axis, through the view. Set before the circle itself: a circle that hides or changes
    // size repaints the mirror's band with its own (setOutline).
    const bool mirror = want && symmetryLive();
    QPointF mirrorCentre;
    if (mirror) {
        const QTransform view = viewTransform();
        QPointF onCanvas = view.inverted().map(m_pointerPos);
        onCanvas.setX(2.0 * symmetryAxisOnCanvas() - onCanvas.x());
        mirrorCentre = view.map(onCanvas);
    }
    outline->setMirror(mirror, mirrorCentre);
    outline->setOutline(want, m_pointerPos, pointerOutlineDiameter());
}

bool DrawingCanvas::pointerMirrorShownForTest() const
{
    const auto *outline = static_cast<const PointerOutline *>(m_pointerOutline.data());
    return outline && outline->isVisible() && outline->mirrorShown();
}

QPointF DrawingCanvas::pointerMirrorCentreForTest() const
{
    const auto *outline = static_cast<const PointerOutline *>(m_pointerOutline.data());
    return outline ? outline->mirrorCentre() : QPointF();
}

// The events that say where the pointer is: a real pen's or mouse's (spontaneous, from the
// window system - never one a program sends), and the Leave of the pointer going off to
// another program. In the gate, with the machine's own pointer ignored, only the test's
// device's, sent at the window-system level as a real one is.
bool DrawingCanvas::pointerEventCounts(const QEvent *event) const
{
    switch (event->type()) {
    case QEvent::Leave:
        return !m_realPointerIgnoredForTest;
    case QEvent::MouseMove:
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::TabletMove:
    case QEvent::TabletPress:
    case QEvent::TabletRelease: {
        if (!event->spontaneous())
            return false;
        if (!m_realPointerIgnoredForTest)
            return true;
        const QPointingDevice *device = static_cast<const QPointerEvent *>(event)->pointingDevice();
        return m_pointerDeviceForTest >= 0 && device
            && device->uniqueId().numericId() == m_pointerDeviceForTest;
    }
    default:
        return false;
    }
}

// Over the canvas itself, or over something on it (a chip, a button): then not.
void DrawingCanvas::notePointerAt(const QPointF &widgetPos)
{
    const QPoint at = widgetPos.toPoint();
    m_pointerPos = widgetPos;
    m_pointerIn = rect().contains(at) && !childAt(at);
    refreshToolCursor();
    syncWindowCursor();
}

void DrawingCanvas::notePointerAway()
{
    if (!m_pointerIn)
        return;
    m_pointerIn = false;
    refreshToolCursor();
}

void DrawingCanvas::notePointerEvent(QObject *receiver, QEvent *event)
{
    if (!receiver->isWidgetType() || !pointerEventCounts(event))
        return;
    auto *widget = static_cast<QWidget *>(receiver);
    if (widget == this || isAncestorOf(widget))
        notePointerAt(mapFromGlobal(static_cast<const QSinglePointEvent *>(event)->globalPosition()));
    else
        notePointerAway(); // (its own pointer: Qt's, from the mouse it makes of the pen there)
}

void DrawingCanvas::sayEditRefused(const QPointF &widgetPos)
{
    const QString why = layerRefusal();
    if (!why.isEmpty())
        emit editRefused(why, mapToGlobal(widgetPos));
}

void DrawingCanvas::setShownToolSize(bool eraser, int px)
{
    (eraser ? m_shownEraserSize : m_shownBrushSize) = qMax(0, px);
    refreshToolCursor();
}

QWidget *DrawingCanvas::pointerOutlineForTest() const
{
    return m_pointerOutline;
}

bool DrawingCanvas::pointerOutlineShownForTest() const
{
    const auto *outline = static_cast<const PointerOutline *>(m_pointerOutline.data());
    return outline && outline->isVisible() && outline->outlineShown();
}

QPointF DrawingCanvas::pointerOutlineCentreForTest() const
{
    const auto *outline = static_cast<const PointerOutline *>(m_pointerOutline.data());
    return outline ? outline->centre() : QPointF();
}

double DrawingCanvas::pointerOutlineDiameterForTest() const
{
    const auto *outline = static_cast<const PointerOutline *>(m_pointerOutline.data());
    return outline ? outline->diameter() : 0.0;
}

void DrawingCanvas::setRealPointerIgnoredForTest(bool ignored)
{
    m_realPointerIgnoredForTest = ignored;
    m_pointerIn = false;
    refreshToolCursor();
}

void DrawingCanvas::setPointerDeviceForTest(qint64 uniqueId)
{
    m_pointerDeviceForTest = uniqueId;
    m_pointerIn = false;
    refreshToolCursor();
}

void DrawingCanvas::refreshTransformBox()
{
    if (m_tool != Move)
        return;
    commitTransform(false); // running session lands in ITS layers (by ID)
    liftDefaultTransformBox(); // fresh box around the new target
    update();
}

// After an outside model change (merge, etc.) the session's pristine buffers
// no longer match the layers — committing them would paste PRE-change pixels
// back. Drop the session instead, then lift fresh around the current target.
void DrawingCanvas::resetTransformBox()
{
    if (m_tool != Move)
        return;
    cancelTransform(false);
    liftDefaultTransformBox();
    update();
}

// Move tool activation / panel-switch persistence: show the transform box —
// a live selection lifts the selected pixels; with NO selection the box wraps
// the layer's whole artwork (synthesized rect selection, dropped on cancel).
// An empty layer shows no box.
void DrawingCanvas::setScrubbing(bool on)
{
    if (m_scrubbing == on)
        return;
    m_scrubbing = on;
    if (!on && m_liftAfterScrub) {
        m_liftAfterScrub = false;
        if (m_tool == Move)
            liftDefaultTransformBox(); // the drag is over: the box, around the panel it ended on
    }
}

void DrawingCanvas::liftDefaultTransformBox()
{
    if (m_xformActive)
        return;
    // A scrub drag under way (batch I-1b): the lift waits for its end (setScrubbing).
    if (m_scrubbing) {
        m_liftAfterScrub = true;
        update();
        return;
    }
    // A layer whose Animate is on (batch I-1): its box is its pose, not its pixels - none
    // are lifted. (Animate off: the Move tool changes the drawing, as it always has.)
    if (poseMode()) {
        update();
        return;
    }
    // A selected GROUP folder gets one box around all of its members.
    if (m_panel) {
        Layer *active = m_panel->activeLayer();
        if (active && isGroupLayer(*active)) {
            beginGroupTransform(active);
            return;
        }
        // MULTIPLE selected rows (no marquee): lift them ALL behind one box
        // — the same transform lands on every one, in place, stacking order
        // untouched. A marquee selection keeps the classic single-layer lift.
        if (m_selectionPath.isEmpty() && m_selectedLayerIds.size() > 1) {
            beginLayersTransform(m_selectedLayerIds);
            if (m_xformActive)
                return; // multi-lift succeeded
        }
    }
    if (m_selectionPath.isEmpty()) {
        if (Layer *layer = editableActiveLayer()) {
            // The layer's whole art, the part kept past the stage included (batch B1).
            const QRect art = layerArtBounds(*layer);
            if (!art.isEmpty()) {
                QPainterPath path;
                path.addRect(QRectF(art)); // QRect(P,P) width already spans maxX+1
                m_selectionPath = path;
                m_xformAutoSel = true;
            }
        }
    }
    if (!m_selectionPath.isEmpty())
        beginTransform();
}

void DrawingCanvas::setShapeKind(ShapeKind kind)
{
    if (m_shapeKind != kind)
        cancelShape();
    m_shapeKind = kind;
}

void DrawingCanvas::setShapeStrokeWidth(int px)
{
    m_shapeStroke = qBound(1, px, 100);
    update(); // a live preview follows the new width
}

void DrawingCanvas::setShapeFill(bool on)
{
    m_shapeFill = on;
    update();
}

void DrawingCanvas::setColor(const QColor &color)
{
    m_color = color;
    // Explicit pick WINS AND PERSISTS (identity-colour design (b)): if an
    // identity preset had adopted, the user's deliberate choice replaces
    // both the adopted colour and the remembered pre-adoption one.
    m_identityColorActive = false;
    m_paintEngine.brush().setColor(color);
}

void DrawingCanvas::setBrushSize(int size)
{
    m_brushSize = qBound(1, size, 20);
}

void DrawingCanvas::setBrushToolSize(int px)
{
    m_brushToolSize = qBound(1, px, 5000);
    ::Brush &b = m_paintEngine.brush();
    b.setSize(m_brushToolSize);
    // E6: the secondary follows at the preset's ratio (see the header).
    if (b.dualBrushEnabled() && m_dualPresetPrimarySize > 0
        && m_dualPresetSecondarySize > 0)
        b.secondaryBrush().setSize(qBound(
            1,
            qRound(double(m_dualPresetSecondarySize) * m_brushToolSize
                   / m_dualPresetPrimarySize),
            5000));
    emit paintBrushEdited();
    refreshToolCursor(); // the circle's size (batch G)
}

void DrawingCanvas::setBrushOpacity(int percent)
{
    m_brushToolOpacity = qBound(0, percent, 100) / 100.0;
    m_paintEngine.brush().setOpacity(m_brushBaseOpacity
                                     * m_brushToolOpacity);
    emit paintBrushEdited();
}

void DrawingCanvas::setBrushHardness(int percent)
{
    m_brushHardness = qBound(0, percent, 100) / 100.0;
    m_paintEngine.brush().setHardness(m_brushHardness);
    emit paintBrushEdited();
}

void DrawingCanvas::setEraserSize(int px)
{
    m_eraserSize = qBound(1, px, 5000);
    m_eraserBrush.setSize(m_eraserSize);
    refreshToolCursor(); // the circle's size (batch G)
}

void DrawingCanvas::setEraserOpacity(int percent)
{
    m_eraserOpacity = qBound(0, percent, 100) / 100.0;
    m_eraserBrush.setOpacity(m_eraserBaseOpacity * m_eraserOpacity);
}

void DrawingCanvas::setPressureToSize(bool on)
{
    // The toggle writes its curve straight into the working brush. This
    // deliberately OVERRIDES a preset's richer multi-point curve — the user
    // flipped an explicit switch; re-selecting the preset restores it.
    m_pressureToSize = on;
    m_paintEngine.brush().sizePressureCurve().setControlPoints(
        on ? QVector<QPointF>{{0.0, 0.0}, {1.0, 1.0}}
           : QVector<QPointF>{{0.0, 1.0}, {1.0, 1.0}});
    emit paintBrushEdited();
}

void DrawingCanvas::setPressureToOpacity(bool on)
{
    m_pressureToOpacity = on;
    m_paintEngine.brush().opacityPressureCurve().setControlPoints(
        on ? QVector<QPointF>{{0.0, 0.0}, {1.0, 1.0}}
           : QVector<QPointF>{{0.0, 1.0}, {1.0, 1.0}});
    emit paintBrushEdited();
}

QString DrawingCanvas::paintLayerKey(Panel *panel, const QString &layerId) const
{
    return QString::number(quintptr(panel), 16) + QLatin1Char(':') + layerId;
}

void DrawingCanvas::syncPaintBrushSettings()
{
    // WORKING-BRUSH MODEL (Brush Library phase 3): the engine brush IS the
    // canvas's brush state. Selecting a library preset copies the preset in
    // wholesale (setPaintBrush); the sliders and pressure toggles edit
    // FIELDS of that working copy as they move. Nothing is rebuilt at
    // stroke start any more — historically this function reassembled
    // colour, size, spacing and all three curves from four slider values,
    // which would have clobbered every other parameter a preset carries.
    // Colour is the one live-bound property: it belongs to the app's colour
    // panel, not to brush identity, so it is re-asserted here.
    m_paintEngine.brush().setColor(m_color);
}

void DrawingCanvas::setStrokeStabilization(double amount)
{
    m_strokeStabilization = qBound(0.0, amount, 1.0);
}

QPointF DrawingCanvas::stabilizeStrokePoint(const QPointF &raw,
                                            bool strokeBegin)
{
    // OFF is a full bypass, not a zero-strength filter: with the studio's
    // Smoothing slider at 0 the live input path is byte-identical to the
    // pre-studio application.
    if (m_strokeStabilization <= 0.0)
        return raw;
    if (strokeBegin) {
        m_stabPoint = raw; // anchor: the stroke starts where the pen touched
        return raw;
    }
    // Position EMA. Runs BEFORE QuickShape and the engine's own fixed
    // smoothing see the point, so recognition, the rough stroke, and the
    // stamps all agree on the same filtered path.
    const qreal alpha = 1.0 - 0.92 * m_strokeStabilization;
    m_stabPoint += (raw - m_stabPoint) * alpha;
    return m_stabPoint;
}

void DrawingCanvas::setEraserPreset(const ::Brush &brush)
{
    m_eraserBrush = brush;
    m_eraserBrush.setEraseMode(true); // identity, not a knob
    m_eraserSize = qBound(1, m_eraserBrush.size(), 5000);
    // MULTIPLIER semantics: the preset's opacity is the BASE; the
    // user's bar multiplier survives the selection and scales it.
    m_eraserBaseOpacity = qBound(0.0, m_eraserBrush.opacity(), 1.0);
    m_eraserBrush.setOpacity(m_eraserBaseOpacity * m_eraserOpacity);
    emit eraserBrushChanged();
}

void DrawingCanvas::setPaintBrush(const ::Brush &brush)
{
    // Library selection: the preset's FULL parameter set becomes the working
    // brush (a copy — edits never write back into the preset). The slider
    // mirrors resync so the Brush Options panel reflects the selection, and
    // the pressure toggles mirror whether the preset's curves respond to
    // pressure at all.
    m_paintEngine.setBrush(brush);
    m_brushToolSize = brush.size();
    // E6: remember the preset's primary:secondary size ratio for the slider.
    m_dualPresetPrimarySize = brush.size();
    m_dualPresetSecondarySize =
        brush.dualBrushEnabled() ? brush.secondaryBrush().size() : 0;
    // MULTIPLIER semantics: capture the preset's opacity as the BASE
    // and apply the user's surviving bar multiplier on top. At
    // multiplier 1.0 the product is the preset, byte for byte.
    m_brushBaseOpacity = qBound(0.0, brush.opacity(), 1.0);
    m_paintEngine.brush().setOpacity(m_brushBaseOpacity
                                     * m_brushToolOpacity);
    m_brushHardness = brush.hardness();
    // IDENTITY COLOUR, design (b) (2026-08-30): a preset with a non-black
    // stored colour (Blue Pencil, Sanguine, Sepia, and any coloured
    // user/ABR preset) applies its colour WHILE ACTIVE; switching to a
    // black-ink preset RESTORES the pre-adoption colour. The old
    // behaviour adopted permanently into the shared app colour, so every
    // pencil after Blue Pencil painted blue (the reported bug - general
    // to every identity preset; Chalk was the sneakiest, near-white ink
    // without noticing, until its white was removed on 2026-09-05: it
    // drew invisibly on white paper, and it is now an ordinary
    // black-ink preset on the RESTORE side). The capture happens only on the
    // user -> identity transition, so Blue -> Sepia -> 2B restores the
    // ORIGINAL user colour; an explicit setColor() while adopted clears
    // the restore state (deliberate intent persists).
    if (brush.color() != QColor(Qt::black)) {
        if (!m_identityColorActive) {
            m_colorBeforeIdentity = m_color;
            m_identityColorActive = true;
        }
        m_color = brush.color();
    } else if (m_identityColorActive) {
        m_color = m_colorBeforeIdentity;
        m_identityColorActive = false;
    }
    m_paintEngine.brush().setColor(m_color);
    const auto respondsToPressure = [](const PressureCurve &curve) {
        return curve.valueAt(0.0) < 0.99; // flat-at-1 = no pressure response
    };
    m_pressureToSize = respondsToPressure(brush.sizePressureCurve());
    m_pressureToOpacity = respondsToPressure(brush.opacityPressureCurve());
    emit paintBrushChanged();
}

void DrawingCanvas::pushPaintStroke(
    const SankoPaintHostAdapter::StrokeResult &result, Panel *panel,
    const QString &layerId, const QString &undoText)
{
    if (!m_undoStack || !panel || !result.succeeded)
        return;
    auto *command = new SankoPaintStrokeCommand(this, panel, layerId, result);
    command->setText(undoText);
    m_undoStack->push(command);
    enforcePaintUndoPolicy();
}

void DrawingCanvas::enforcePaintUndoPolicy()
{
    if (!m_undoStack)
        return;
    QVector<SankoPaintStrokeCommand *> strokes;
    qsizetype retainedAfter = 0;
    for (int index = 0; index < m_undoStack->count(); ++index) {
        auto *command = const_cast<SankoPaintStrokeCommand *>(
            dynamic_cast<const SankoPaintStrokeCommand *>(m_undoStack->command(index)));
        if (!command)
            continue; // host commands are deliberately invisible to this policy
        strokes.append(command);
        retainedAfter += command->afterBytes();
    }
    constexpr int keepAfterCount = 20;
    constexpr qsizetype budget = qsizetype(256) * 1024 * 1024;
    const int firstRetained = qMax(0, strokes.size() - keepAfterCount);
    for (int i = 0; i < firstRetained; ++i) {
        retainedAfter -= strokes.at(i)->afterBytes();
        strokes.at(i)->dropAfterPixels();
    }
    for (SankoPaintStrokeCommand *command : strokes) {
        if (retainedAfter <= budget)
            break;
        if (!command->hasAfterPixels())
            continue;
        retainedAfter -= command->afterBytes();
        command->dropAfterPixels();
    }
}

// The letterbox fit is the zoom=1.0 baseline; m_zoom scales it and m_panOffset
// shifts it. Because toCanvas()/scale() derive from this rect, EVERY mouse
// press/move/release converts screen -> image coordinates through the same
// zoom+pan mapping, so strokes land under the cursor at any zoom level.
QRect DrawingCanvas::displayRect() const
{
    if (!m_panel)
        return QRect(); // no document: nothing to letterbox
    const QSize cs = canvasSize();
    const double fit = qMin(width() / double(cs.width()), height() / double(cs.height()));
    const double s = fit * m_zoom;
    const int w = int(cs.width() * s);
    const int h = int(cs.height() * s);
    return QRect(qRound((width() - w) / 2.0 + m_panOffset.x()),
                 qRound((height() - h) / 2.0 + m_panOffset.y()), w, h);
}

// Is this widget point on the paper as it is SHOWN? displayRect() is the paper before
// the view's rotation, and the press gate asked it whatever the rotation: under a
// turned view a press on the paper's corner was refused and one beside it accepted.
// Unturned, this is the same test as before, to the pixel; turned, the point is asked
// in the paper's own pixels.
bool DrawingCanvas::onPaper(const QPointF &widgetPos) const
{
    if (!m_panel)
        return false;
    if (qFuzzyIsNull(m_viewRotation))
        return displayRect().contains(widgetPos.toPoint());
    return QRectF(QPointF(0, 0), QSizeF(canvasSize())).contains(toCanvasF(widgetPos));
}

void DrawingCanvas::setZoom(double zoom, const QPointF &anchorScreen)
{
    zoom = qBound(0.25, zoom, 4.0);
    if (!m_panel) { // no document: remember the zoom, skip the anchor math
        m_zoom = zoom;
        return;
    }
    if (qFuzzyCompare(zoom, m_zoom)) {
        return;
    }

    const QSize cs = canvasSize();
    const double fit = qMin(width() / double(cs.width()), height() / double(cs.height()));

    // Canvas-space point currently under the anchor (floating, unclamped).
    const QRect before = displayRect();
    const double sOld = fit * m_zoom;
    const QPointF canvasPt((anchorScreen.x() - before.x()) / sOld,
                           (anchorScreen.y() - before.y()) / sOld);

    m_zoom = zoom;

    // Solve the pan offset so that canvasPt stays exactly under the anchor.
    const double sNew = fit * m_zoom;
    const double w = cs.width() * sNew;
    const double h = cs.height() * sNew;
    m_panOffset = QPointF(anchorScreen.x() - canvasPt.x() * sNew - (width() - w) / 2.0,
                          anchorScreen.y() - canvasPt.y() * sNew - (height() - h) / 2.0);

    emit viewZoomChanged(m_zoom);
    update();
}

void DrawingCanvas::resetViewForNewProject()
{
    if (m_setView != SetView::Camera) { // another project opens on the camera's own view (round 4D), nothing put back
        m_setView = SetView::Camera;
        emit viewRotationChanged(0.0);
        emit setViewChanged();
    }
    m_zoom = kStartupZoom; // exactly what a freshly launched app shows
    m_panOffset = QPointF(0, 0);
    m_viewRotation = 0.0;
    m_viewFlipH = false;
    // (The onion skin and the light table were turned off here until OS-1, 2026-11-27: their
    // switches are settings of SankoTV on this computer now, remembered after a restart and
    // never in a project - the user's answer C - so another project keeps them as they are.)
    emit viewZoomChanged(m_zoom);
    update();
}

void DrawingCanvas::resetView()
{
    m_zoom = 1.0;
    m_panOffset = QPointF(0, 0);
    m_viewRotation = 0.0;
    m_viewFlipH = false;
    emit viewZoomChanged(m_zoom);
    update();
}

// Fit Screen: ALWAYS centre the canvas and fit it fully in the viewport,
// regardless of the current zoom or pan. Zoom 1.0 is the letterbox fit
// (displayRect() centres when the pan offset is zero); a small margin keeps
// the canvas edges breathing. setViewZoom(1.0) could not do this — it
// early-returns at zoom 1.0 and never clears the pan.
void DrawingCanvas::fitToScreen()
{
    if (setViewNow(shotCameraView()) != SetView::Camera) { // Explore view, Top View: the whole set in sight (round 4D)
        fitSetView();
        emit viewZoomChanged(m_zoom);
        update();
        return;
    }
    constexpr double kFitMargin = 0.96; // 4% breathing room around the canvas
    // With a stage margin the SHOT fills the view: m_zoom is relative to the
    // canvas's own fit, so the frame's fit is that fit times how much
    // smaller the frame is. A frame centred on the canvas keeps the pan at
    // zero; one off centre (a panel's own margins, batch 6c) is brought there.
    const shotcam::Stage st = stage();
    double zoom = kFitMargin;
    if (st.hasMargin() && width() > 0 && height() > 0) {
        const double canvasFit = qMin(width() / double(st.canvas.width()),
                                      height() / double(st.canvas.height()));
        const double frameFit = qMin(width() / double(st.frame.width()),
                                     height() / double(st.frame.height()));
        zoom = qBound(0.25, kFitMargin * frameFit / canvasFit, 4.0);
    }
    m_zoom = zoom;
    m_panOffset = QPointF(0, 0);
    if (m_panel && st.frameCentre() != QPointF(st.canvas.width() / 2.0, st.canvas.height() / 2.0))
        m_panOffset = QPointF(width() / 2.0, height() / 2.0) - viewTransform().map(st.frameCentre());
    emit viewZoomChanged(m_zoom);
    update();
}

void DrawingCanvas::fitStageToScreen()
{
    if (setViewNow(shotCameraView()) != SetView::Camera) {
        fitToScreen();
        return;
    }
    constexpr double kFitMargin = 0.96; // as Fit Screen, for the whole canvas
    m_zoom = kFitMargin;
    m_panOffset = QPointF(0, 0);
    emit viewZoomChanged(m_zoom);
    update();
}

void DrawingCanvas::setStageMargin(const QSize &margin)
{
    if (m_stageMargin == margin)
        return;
    m_stageMargin = margin;
    update();
}

shotcam::Stage DrawingCanvas::stage() const
{
    return m_panel ? shotcam::panelStage(*m_panel, m_stageMargin) : shotcam::Stage();
}

void DrawingCanvas::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    updateQuickShapeUi();
}

// --- Canvas View Controls (display-only view transforms) --------------------

void DrawingCanvas::setViewZoom(double zoom)
{
    setZoom(zoom, QPointF(width() / 2.0, height() / 2.0)); // centred on the view
    // Zoom changed while the pen is down (repair stage 9): re-derive the
    // document-space dwell tolerances so the hold keeps its ~8 screen px
    // feel at the new zoom instead of the stroke-start conversion.
    if (m_quickShapeEnabled && m_qsHeld)
        applyQuickShapeTiming();
}

void DrawingCanvas::setViewRotation(double degrees)
{
    if (m_setView == SetView::Explore)
        exploreRecentre(); // round the middle of what is seen (round 4D)
    m_viewRotation = qBound(-180.0, degrees, 180.0);
    update();
    refreshBoxCursorAfterViewChange(); // a box's handle under a resting pen: its arrow as it now sits (hand test UT2)
}

void DrawingCanvas::toggleFlipH()
{
    m_viewFlipH = !m_viewFlipH;
    update();
    refreshBoxCursorAfterViewChange();
}

void DrawingCanvas::resetViewRotation()
{
    if (m_setView == SetView::Explore) { // back to where it opened, round and above (round 4D)
        exploreRecentre();
        m_exploreRise = kExploreRise;
    }
    m_viewRotation = 0.0; // does not touch zoom or flip
    update();
    refreshBoxCursorAfterViewChange();
    emit viewRotationChanged(0.0); // the zoom bar's dial too (batch C: Shift+R)
}

// (The canvas's old View Controls bar - grip, Zoom and Rotate QSliders, Flip, reset - was never built:
// buildViewToolbar() had no caller since the Zoom Toolbar took its place. Taken out in the UI tidy-up round,
// 2026-12-03: the sankotv-ui skill's rule-breaks.md, section 1.)

double DrawingCanvas::scale() const
{
    const int w = displayRect().width();
    return w > 0 ? w / double(canvasSize().width()) : 1.0;
}

// PERMANENT test surface (SankoCanvasEdgeLock). Places canvasPt at widgetPt at
// an exact on-screen scale. The pan is solved through a MEASURED 2x2 Jacobian
// of viewTransform() in m_panOffset rather than a hand-derived matrix: the
// mapping is affine in the pan but composed with rotation/flip about the view
// centre, and a hand-derived version once landed visibly wrong at DPR 2 while
// still passing at DPR 1 — exactly the near-miss a boundary test cannot afford.
void DrawingCanvas::placeViewForTest(double onScreenScale, const QPointF &canvasPt,
                                     const QPointF &widgetPt)
{
    SANKO_REQUIRE_PANEL();
    const QSize cs = canvasSize();
    const double fit = qMin(width() / double(cs.width()),
                            height() / double(cs.height()));
    if (fit <= 0.0)
        return;
    m_zoom = onScreenScale / fit;
    const double w = cs.width() * onScreenScale, h = cs.height() * onScreenScale;
    m_panOffset = QPointF(widgetPt.x() - canvasPt.x() * onScreenScale - (width() - w) / 2.0,
                          widgetPt.y() - canvasPt.y() * onScreenScale - (height() - h) / 2.0);
    const QPointF base = m_panOffset;
    const QPointF p0 = viewTransform().map(canvasPt);
    m_panOffset = base + QPointF(1, 0);
    const QPointF dx = viewTransform().map(canvasPt) - p0;
    m_panOffset = base + QPointF(0, 1);
    const QPointF dy = viewTransform().map(canvasPt) - p0;
    m_panOffset = base;
    const qreal det = dx.x() * dy.y() - dy.x() * dx.y();
    if (!qFuzzyIsNull(det)) {
        const QPointF err = widgetPt - p0;
        m_panOffset += QPointF((err.x() * dy.y() - dy.x() * err.y()) / det,
                               (dx.x() * err.y() - err.x() * dx.y()) / det);
    }
    update();
}

// PERMANENT test surface (SankoCanvasEdgeLock). Same members the grid menu
// sets, WITHOUT saveGridSettings(): a test must never write the user's real
// workspace preferences.
void DrawingCanvas::setWorkspaceForTest(const QColor &gutter, bool gridVisible,
                                        GridStyle style, const QColor &gridColor)
{
    m_gutterColor = gutter;
    m_gridVisible = gridVisible;
    m_gridStyle = style;
    m_gridColor = gridColor;
    m_gridTileDirty = true;
    update();
}

// The full canvas->widget mapping: zoom+pan (displayRect) then rotation and
// horizontal flip about the view centre. Every draw and every mouse mapping
// goes through this (or its inverse), so strokes land under the cursor at any
// zoom / rotation / flip. Display only — layer pixels never change.
// The same mapping before the display rect is rounded to whole px: what the view
// hold measures with, so a run of panel switches cannot walk the frame across the
// screen a rounding at a time (2 px over 25 switches in the hand test of 2026-11-08).
QTransform DrawingCanvas::viewTransformExact() const
{
    const QSize cs = canvasSize();
    if (cs.isEmpty() || width() <= 0 || height() <= 0)
        return viewTransform();
    const double s = qMin(width() / double(cs.width()), height() / double(cs.height())) * m_zoom;
    const double w = cs.width() * s, h = cs.height() * s;
    const QRectF d((width() - w) / 2.0 + m_panOffset.x(), (height() - h) / 2.0 + m_panOffset.y(), w, h);
    const QPointF c = d.center();
    QTransform base;
    base.translate(d.left(), d.top());
    base.scale(s, s);
    QTransform rf;
    rf.translate(c.x(), c.y());
    rf.rotate(m_viewRotation);
    if (m_viewFlipH)
        rf.scale(-1.0, 1.0);
    rf.translate(-c.x(), -c.y());
    return base * rf;
}

QTransform DrawingCanvas::viewTransform() const
{
    const QRect d = displayRect();
    const double s = scale();
    const QPointF c = QRectF(d).center();

    QTransform base; // canvas -> axis-aligned zoom+pan rect (widget space)
    base.translate(d.left(), d.top());
    base.scale(s, s);

    QTransform rf; // rotate + flip about the view centre, in widget space
    rf.translate(c.x(), c.y());
    rf.rotate(m_viewRotation);
    if (m_viewFlipH)
        rf.scale(-1.0, 1.0);
    rf.translate(-c.x(), -c.y());

    return base * rf; // canvas -> d -> rotated/flipped widget
}

QPoint DrawingCanvas::toCanvas(const QPoint &widgetPoint) const
{
    SANKO_REQUIRE_PANEL(QPoint());
    const QSize cs = canvasSize();
    const QPointF p = viewTransform().inverted().map(QPointF(widgetPoint));
    return QPoint(qBound(0, int(p.x()), cs.width() - 1),
                  qBound(0, int(p.y()), cs.height() - 1));
}

int DrawingCanvas::penWidth() const
{
    // The Eraser carries its own full-range width in CANVAS pixels (same
    // semantics as the brush-size slider, zoom-independent); other classic
    // strokes keep the screen-mapped width.
    if (m_tool == Eraser)
        return qMax(1, m_eraserSize);
    return qMax(1, qRound(m_brushSize / scale()));
}

// Float variant for the brush engine: sub-pixel dab placement, no clamping
// (dabs partially outside the image are clipped by QPainter automatically).
QPointF DrawingCanvas::toCanvasF(const QPointF &widgetPoint) const
{
    return viewTransform().inverted().map(widgetPoint); // inverse zoom+pan+rotate+flip
}

// --- App-wide undo plumbing --------------------------------------------------
// beginLayerEdit() snapshots the ACTIVE layer before a mutating operation;
// finalizeLayerEdit() diffs that snapshot against the layer and pushes ONE
// region-limited DrawingCommand (before/after sub-images of just the changed
// rect, keyed by layer id) onto the shared stack. No-op edits push nothing.
void DrawingCanvas::beginLayerEdit()
{
    m_editPanel = nullptr;
    if (!m_panel)
        return;
    Layer *layer = m_panel->activeLayer();
    if (!layer)
        return;
    m_editPanel = m_panel;
    m_editLayerId = layer->id;
    m_editBefore = layer->image.copy();
}

void DrawingCanvas::finalizeLayerEdit(const QString &text, const QImage &beforeOverride)
{
    Panel *panel = m_editPanel;
    m_editPanel = nullptr;
    if (!panel || !m_undoStack)
        return;
    Layer *target = nullptr;
    for (Layer &layer : panel->layers)
        if (layer.id == m_editLayerId)
            target = &layer;
    const QImage before = beforeOverride.isNull() ? m_editBefore : beforeOverride;
    m_editBefore = QImage();
    if (!target)
        return;
    const QRect region = diffRegion(before, target->image);
    if (region.isEmpty())
        return;
    m_undoStack->push(new DrawingCommand(this, panel, m_editLayerId, region,
                                         before.copy(region),
                                         target->image.copy(region), text));
}

// Command callback: write back one region of one layer (Source mode replaces
// pixels exactly, alpha included), then refresh.
void DrawingCanvas::applyLayerRegionForUndo(Panel *panel, const QString &layerId,
                                            const QRect &region, const QImage &pixels,
                                            const layertiles::TilesPtr *tiles)
{
    if (!panel)
        return;
    for (Layer &layer : panel->layers) {
        if (layer.id != layerId)
            continue;
        layer.unfoldNow(); // an undo can reach a panel at rest (batch 6b-V)
        if (!pixels.isNull()) {
            QPainter p(&layer.image);
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.drawImage(region.topLeft(), pixels);
            p.end();
        }
        if (tiles) {
            // The kept art as it was then (batch B1). The stage's part of these
            // tiles may be older than the image: marked so, they are folded from
            // the image (and keep only their art outside the stage) when next read.
            layer.tiles = *tiles;
            layer.tilesOf = 0;
            layer.stageRect = QRect(-panel->frameAt(), layer.image.size());
        }
        break;
    }
    invalidateComposite(); // undo/redo can rewrite a non-active layer
    update();
    emit contentChanged();
    emit panelEdited(panel); // the command's OWN panel refreshes its thumbnail
}

void DrawingCanvas::applyBrushCommitForUndo(Panel *panel, const QString &layerId,
                                            const BrushStrokeCommit &commit,
                                            bool after)
{
    if (!panel)
        return;
    for (Layer &layer : panel->layers) {
        if (layer.id != layerId)
            continue;
        layer.unfoldNow(); // an undo can reach a panel at rest (batch 6b-V)
        const QString key = QString::number(quintptr(panel), 16)
            + QLatin1Char(':') + layerId;
        if (!m_paintEngine.applyCommit(key, commit, after, layer.image,
                                      BrushCoherenceTrigger::UndoRedo))
            return;
        break;
    }
    const Layer *active = panel == m_panel ? panel->activeLayer() : nullptr;
    if (active && active->id == layerId)
        invalidateCompositeRegion(commit.affectedRect);
    else
        invalidateComposite();
    update();
    emit contentChanged();
    emit panelEdited(panel);
}

bool DrawingCanvas::flushPaintCommit(int timeoutMs)
{
    if (!m_paintCommitPending)
        return true;
    QElapsedTimer timer;
    timer.start();
    while (m_paintCommitPending && timer.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 10);
        QThread::msleep(1);
    }
    return !m_paintCommitPending;
}

void DrawingCanvas::ensurePanelCpuCoherent(Panel *panel,
                                           BrushCoherenceTrigger trigger)
{
    if (!panel)
        return;
    if (trigger == BrushCoherenceTrigger::Save
        || trigger == BrushCoherenceTrigger::Thumbnail
        || trigger == BrushCoherenceTrigger::ExplicitDemand)
        flushPaintCommit();
    for (Layer &layer : panel->layers) {
        if (isGroupLayer(layer) || layer.image.isNull())
            continue;
        // Authority-checked: a host image the classic tools edited since the
        // last engine sync re-seeds the mirror instead of being overwritten,
        // so Erase/Move/Fill/Shapes/paste/undo edits always survive.
        m_paintEngine.refreshCoherentImage(paintLayerKey(panel, layer.id),
                                           layer.image, trigger);
    }
}

#ifdef SANKOTV_DEV_RECORDER
// TEMP dev-recorder camera probe: read-only snapshot of the live view
// transform, so a recording can distinguish "paper moved off-screen" from
// "paper not drawn". Removed with the recorder (option SANKOTV_DEV_RECORDER).
QVariantMap DrawingCanvas::devCameraState() const
{
    const QTransform t = viewTransform();
    const QRect vis =
        t.inverted().mapRect(QRectF(rect())).toAlignedRect();
    // No document: honest zeros in the recorder stream (hasPanel already
    // says so), never an invalid -1x-1 rect's numbers.
    const QRect canvasR(QPoint(), m_panel ? canvasSize() : QSize(0, 0));
    const QRect disp = displayRect();
    QVariantMap m;
    m.insert(QStringLiteral("zoom"), m_zoom);
    m.insert(QStringLiteral("rotation"), m_viewRotation);
    m.insert(QStringLiteral("flipH"), m_viewFlipH);
    m.insert(QStringLiteral("panX"), m_panOffset.x());
    m.insert(QStringLiteral("panY"), m_panOffset.y());
    m.insert(QStringLiteral("scalePx"), scale());
    m.insert(QStringLiteral("dispX"), disp.x());
    m.insert(QStringLiteral("dispY"), disp.y());
    m.insert(QStringLiteral("dispW"), disp.width());
    m.insert(QStringLiteral("dispH"), disp.height());
    m.insert(QStringLiteral("visX"), vis.x());
    m.insert(QStringLiteral("visY"), vis.y());
    m.insert(QStringLiteral("visW"), vis.width());
    m.insert(QStringLiteral("visH"), vis.height());
    m.insert(QStringLiteral("canvasW"), canvasR.width());
    m.insert(QStringLiteral("canvasH"), canvasR.height());
    m.insert(QStringLiteral("hasPanel"), m_panel != nullptr);
    m.insert(QStringLiteral("paperOnScreen"),
             disp.intersects(rect()) && m_panel != nullptr);
    return m;
}
#endif

// Command callback: restore a selection path (display state only).
void DrawingCanvas::applyPerspectiveForUndo(const QJsonObject &state)
{
    m_perspective.fromJson(state);
    m_perspective.translateAll(QPointF(m_perspShift)); // a step holds the keys' space
    emit perspectiveEdited(); // the Modifier bar re-syncs its sliders
    update();
}

// THE VANISHING POINTS AND A PANEL'S OWN STAGE (batch 6c). They belong to the
// project, as the camera's keys do, in the same one space; the tool holds them in
// the stage px of the panel on the canvas, so a stroke snaps where the pen is. The
// undo steps and the file take the one space.
QJsonObject DrawingCanvas::perspectiveInKeySpace() const
{
    if (m_perspShift.isNull())
        return m_perspective.toJson();
    PerspectiveTool moved = m_perspective;
    moved.translateAll(-QPointF(m_perspShift));
    return moved.toJson();
}

void DrawingCanvas::perspectiveFollowPanel()
{
    const QPoint shift = m_panel ? m_panel->keyShift : QPoint();
    if (shift == m_perspShift)
        return;
    m_perspective.translateAll(QPointF(shift - m_perspShift));
    m_perspShift = shift;
    update();
}

void DrawingCanvas::perspectiveLoaded()
{
    m_perspShift = QPoint();
    perspectiveFollowPanel();
}

// --- A ROOM'S PERSPECTIVE GUIDES (round PG, 2026-12-02; Figma PG-1 798:757 with the user's nine answers) ----

int DrawingCanvas::guidesLayerIndex(const Panel &panel)
{
    for (int i = panel.layers.size() - 1; i >= 0; --i) // the topmost: a copy may bring a second one
        if (panel.layers.at(i).is3D() && panel.layers.at(i).model.guides)
            return i;
    return -1;
}

PerspectiveTool::Room DrawingCanvas::roomGuides() const
{
    return m_panel ? roomGuidesOf(guidesLayerIndex(*m_panel)) : PerspectiveTool::Room();
}

PerspectiveTool::Room DrawingCanvas::roomGuidesOf(int index) const
{
    PerspectiveTool::Room room;
    if (!m_panel || index < 0 || index >= m_panel->layers.size() || !m_panel->layers.at(index).is3D())
        return room;
    const Layer &layer = m_panel->layers.at(index);
    const shotcam::Stage st = stage();
    if (st.frame.isEmpty())
        return room;
    // Live while the Move tool turns or moves it; else as it is kept - as the view shows it (round 4F: turned by its keys
    // at the playhead in a 3D scene's Move tool view; until then `: layer.model`).
    const Layer::Model3D m = modelLayer() == &layer ? modelNow() : modelShownAt(layer);
    sanko3d::View view;
    view.orbitDeg = float(m.orbit);
    view.tiltDeg = float(m.tilt);
    view.rollDeg = float(m.roll);
    view.lensMm = float(m.lens);
    const sanko3d::Vanishing v = sanko3d::vanishingOf(view, st.frame);
    // The plain picture's pixels to the canvas's: enlarged about the picture's centre and moved, as the
    // model is placed (sanko3d::placedPoint), from the frame's place on the stage; then posed as its keys
    // pose it at the playhead (live while the Move tool drags it), as the canvas draws it.
    const double s = m.scale > 0.0 ? m.scale : 1.0;
    const QPointF centre = st.frameCentre() + QPointF(m.x, m.y);
    QTransform place;
    place.translate(centre.x(), centre.y());
    place.scale(s, s);
    place.translate(-st.frame.width() * 0.5, -st.frame.height() * 0.5);
    QTransform pose;
    const Layer *posed = poseLayer();
    if (posed == &layer)
        pose = poseMotion(); // in a moving group, the group's pose after its own (round GA-a)
    else if (posed && isGroupLayer(*posed) && layer.groupId == posed->id) // its group's box (round GA-a)
        pose = m_panel->ownMotionAt(layer, motionView().at, motionView().inSet) * layerPoseTransform(posePivot(), poseNow());
    else if (motionView().valid)
        pose = m_panel->motionAt(layer, motionView().at, motionView().inSet);
    const QTransform t = place * pose;
    const QPointF middle = t.map(QPointF(st.frame.width() * 0.5, st.frame.height() * 0.5));
    const double farthest = kGuidesFarthest * st.frame.width();
    auto counts = [&](const QPointF &at) { return QLineF(middle, at).length() <= farthest; };
    auto way = [&](const QPointF &from, const QPointF &dir) { // a direction carried through the placing
        const QPointF d = t.map(from + dir) - t.map(from);
        const double len = std::hypot(d.x(), d.y());
        return len > 1e-12 ? d / len : QPointF(1.0, 0.0);
    };
    room.on = true;
    room.name = layer.name;
    room.middle = middle;
    room.reach = farthest;
    if (v.hasHorizon) {
        const QPointF a = t.map(v.horizonAt);
        room.horizon = QLineF(a, a + way(v.horizonAt, v.horizonDir));
    }
    // VP1 and VP2: the floor's two directions (the model's X and Z), left then right along the horizon.
    QVector<QPointF> floor;
    for (int i = 0; i < 2; ++i)
        if (v.has[i] && counts(t.map(v.at[i])))
            floor.append(t.map(v.at[i]));
    if (floor.size() == 2) {
        QPointF along = room.horizon.isNull() ? QPointF(1.0, 0.0) : QPointF(room.horizon.dx(), room.horizon.dy());
        if (along.x() < 0.0 || (qFuzzyIsNull(along.x()) && along.y() < 0.0)) // as the paper is seen, rolled or not
            along = -along;
        if (QPointF::dotProduct(floor.at(1) - floor.at(0), along) < 0.0)
            std::swap(floor[0], floor[1]);
    }
    room.floor = floor;
    if (v.has[2] && counts(t.map(v.at[2]))) {
        room.hasUpright = true;
        room.upright = t.map(v.at[2]);
    }
    // The uprights' way down the paper (with a roll they lean), for Support Drawing when they do not meet.
    QPointF down = way(QPointF(st.frame.width() * 0.5, st.frame.height() * 0.5), v.dir[2]);
    if (down.y() < 0.0 || (qFuzzyIsNull(down.y()) && down.x() < 0.0))
        down = -down;
    room.uprightDir = down;
    return room;
}

QString DrawingCanvas::roomGuidesWords(const PerspectiveTool::Room &room)
{
    QStringList parts;
    if (room.floor.size() >= 2)
        parts << QStringLiteral("VP1 and VP2 on its horizon");
    else if (room.floor.size() == 1)
        parts << QStringLiteral("VP1 on its horizon");
    if (room.hasUpright) {
        QString where;
        if (!room.horizon.isNull()) {
            QPointF d(room.horizon.dx(), room.horizon.dy());
            if (d.x() < 0.0) // as the paper is seen: left to right
                d = -d;
            const QPointF rel = room.upright - room.horizon.p1();
            // Below the horizon on the paper (y down), or above it.
            const double side = d.x() * rel.y() - d.y() * rel.x();
            where = side > 0.0 ? QStringLiteral(" below it") : QStringLiteral(" above it");
        }
        parts << QStringLiteral("VP3") + where;
    }
    return parts.isEmpty() ? QStringLiteral("no vanishing point") : parts.join(QStringLiteral(" and "));
}

QString DrawingCanvas::roomGuidesRefusal(const QString &layerName)
{
    return QStringLiteral("These guides follow %1's angle: turn the room with the Move tool, or choose Copy as "
                          "Ordinary Guides in its layer menu to place them by hand")
        .arg(layerName);
}

void DrawingCanvas::syncRoomGuides()
{
    m_perspective.setRoom(roomGuides());
}

QString DrawingCanvas::copyRoomAsOrdinary(int layerIndex, int *had)
{
    const PerspectiveTool::Room room = roomGuidesOf(layerIndex);
    if (!room.on || room.horizon.isNull())
        return QString();
    QPointF d(room.horizon.dx(), room.horizon.dy());
    const double len = std::hypot(d.x(), d.y());
    if (len < 1e-12)
        return QString();
    d /= len;
    if (d.x() < 0.0 || (qFuzzyIsNull(d.x()) && d.y() < 0.0)) // left to right as the paper is seen
        d = -d;
    // The hand-placed horizon runs through VP1 and VP2, so both are wanted where the room's horizon is: a
    // floor vanishing point the room has not (farther than kGuidesFarthest widths, or its lines parallel
    // to the paper) is put on the horizon that far along from the point of it nearest the picture's centre.
    const QPointF foot = room.horizon.p1() + d * QPointF::dotProduct(room.middle - room.horizon.p1(), d);
    QVector<QPointF> floor = room.floor; // left then right already (roomGuidesOf)
    QStringList placed;
    if (floor.isEmpty()) {
        floor = {foot - d * room.reach, foot + d * room.reach};
        placed << QStringLiteral("VP1") << QStringLiteral("VP2");
    } else if (floor.size() == 1) {
        if (QPointF::dotProduct(floor.at(0) - foot, d) >= 0.0) {
            floor.prepend(foot - d * room.reach);
            placed << QStringLiteral("VP1");
        } else {
            floor.append(foot + d * room.reach);
            placed << QStringLiteral("VP2");
        }
    }
    if (had)
        *had = m_perspective.count();
    const QColor colours[3] = {m_perspective.roomColor(0), m_perspective.roomColor(1), m_perspective.roomColor(2)};
    beginPerspectiveEdit();
    m_perspective.setRoom(PerspectiveTool::Room()); // the hand-placed ones are what is edited now
    while (m_perspective.count() > 0)
        m_perspective.removeVanishingPoint(m_perspective.count() - 1);
    QStringList made;
    for (int i = 0; i < 2; ++i)
        if (const int at = m_perspective.addVanishingPoint(floor.at(i)); at >= 0) {
            m_perspective.setSelected(at);
            m_perspective.setSelectedColor(colours[i]);
            made << QStringLiteral("VP%1").arg(i + 1);
        }
    if (room.hasUpright)
        if (const int at = m_perspective.addVanishingPoint(room.upright); at >= 0) {
            m_perspective.setSelected(at);
            m_perspective.setSelectedColor(colours[2]);
            made << QStringLiteral("VP3");
        }
    m_perspective.setSelected(-1);
    m_perspective.setGuidesVisible(true);
    endPerspectiveEdit(QStringLiteral("Copy as Ordinary Guides"));
    syncRoomGuides(); // the room's own, until the page switches its Guides off in the same step
    emit perspectiveEdited();
    update();
    QString words = made.size() > 1 ? made.mid(0, made.size() - 1).join(QStringLiteral(", ")) + QStringLiteral(" and ")
                                          + made.constLast()
                                    : made.join(QString());
    if (!placed.isEmpty())
        words += QStringLiteral(" (%1 put on its horizon %2 frame widths out: the room's is farther)")
                     .arg(placed.join(QStringLiteral(" and ")))
                     .arg(kGuidesFarthest, 0, 'f', 0);
    return words;
}

// --- The frame in its place on screen (batch 6c) ---------------------------------

void DrawingCanvas::viewHoldBegin()
{
    // (Explore view has no drawing in a place on screen: its eye stays where it is, round 4D.)
    m_viewHold = m_panel && width() > 0 && height() > 0 && !canvasSize().isEmpty() && m_setView != SetView::Explore;
    if (!m_viewHold)
        return;
    m_viewHoldStage = stage();
    m_viewHoldAt = viewTransformExact().map(m_viewHoldStage.frameCentre());
    // Exact, not scale(): that reads the display's whole-px width, and every switch
    // shrank the view by its rounding (the user's hand test, 2026-11-08: 474.7 to
    // 467.9 px of frame over 20 switches).
    m_viewHoldScale = m_zoom
        * qMin(width() / double(m_viewHoldStage.canvas.width()),
               height() / double(m_viewHoldStage.canvas.height()));
}

void DrawingCanvas::viewHoldEnd()
{
    if (!m_viewHold)
        return;
    m_viewHold = false;
    if (!m_panel || canvasSize().isEmpty())
        return;
    const shotcam::Stage now = stage();
    if (now.canvas == m_viewHoldStage.canvas && now.origin == m_viewHoldStage.origin)
        return;
    const double fit = qMin(width() / double(now.canvas.width()), height() / double(now.canvas.height()));
    m_zoom = qBound(0.25, m_viewHoldScale / fit, 4.0);
    m_panOffset += m_viewHoldAt - viewTransformExact().map(now.frameCentre());
    emit viewZoomChanged(m_zoom);
}

void DrawingCanvas::stageChanged()
{
    viewHoldEnd();
    perspectiveFollowPanel();
    clearSelection(); // a selection drawn on the old stage's px means nothing now
    invalidateComposite();
    update();
}

// --- Stage mode (batch 6c, Figma MARGIN-1) ---------------------------------------
// Purple is the camera, white and grey the stage, amber a warning. The art and the
// camera keep their place throughout; only this panel's rectangle is proposed.

namespace {
const QColor kStageAmber(0xf5, 0xa6, 0x23);
constexpr double kStageHandleOut = 1.5;  // the stroke's centre, outside the edge
constexpr double kStageHandleArm = 13.5;
constexpr double kStageHandleBar = 11.0; // half a side's bar
constexpr double kStageHandleGrab = 9.0;

double segmentDistance(const QPointF &p, const QPointF &a, const QPointF &b)
{
    const QPointF ab = b - a;
    const double len = QPointF::dotProduct(ab, ab);
    const double t = len <= 0.0 ? 0.0 : qBound(0.0, QPointF::dotProduct(p - a, ab) / len, 1.0);
    const QPointF d = p - (a + ab * t);
    return std::hypot(d.x(), d.y());
}
} // namespace

void DrawingCanvas::enterStageMode(const QMargins &margins)
{
    if (!m_panel)
        return;
    setSetView(SetView::Camera); // the stage's edges are on the drawing (round 4D)
    m_stageMode = true;
    m_stageLive = margins;
    m_stageDrag = -1;
    m_stageHover = -1;
    // Where the art is, hidden or not, once: nothing can be drawn until this ends.
    m_stageArt.clear();
    const QPoint frameAt = stage().origin;
    for (const Layer &layer : m_panel->layers) {
        if (isGroupLayer(layer) || !m_panel->layerEffectivelyVisible(layer))
            continue;
        layertiles::TilesPtr tiles = layer.tiles;
        if (!layer.image.isNull() && !layer.tilesCurrent()) {
            const QImage image = layertiles::foldable(layer.image)
                ? layer.image
                : layer.image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
            const quint32 fill = layer.type == QLatin1String("background")
                ? layertiles::paperFill(image, layer.tiles)
                : 0u;
            tiles = layertiles::fold(image, frameAt, fill, layer.tiles, layer.image.cacheKey());
        }
        m_stageArt.append(tiles ? layertiles::artCells(*tiles) : layertiles::ArtCells());
    }
    m_stageArtOutline = layertiles::artOutline(m_stageArt);
    setMouseTracking(true);
    update();
}

void DrawingCanvas::leaveStageMode()
{
    m_stageMode = false;
    m_stageDrag = -1;
    m_stageHover = -1;
    m_stageArt.clear();
    m_stageArtOutline = QPainterPath();
    if (!m_panning)
        setCursor(Qt::ArrowCursor);
    update();
}

void DrawingCanvas::setStageModeMargins(const QMargins &margins)
{
    m_stageLive = margins;
    update();
}

QRect DrawingCanvas::stageLiveRect() const
{
    const shotcam::Stage st = stage();
    return QRect(st.origin.x() - m_stageLive.left(), st.origin.y() - m_stageLive.top(),
                 st.frame.width() + m_stageLive.left() + m_stageLive.right(),
                 st.frame.height() + m_stageLive.top() + m_stageLive.bottom());
}

QVector<QPolygonF> DrawingCanvas::stageHandles() const
{
    const QTransform t = viewTransform();
    const QRectF r(stageLiveRect());
    const QPointF tl = t.map(r.topLeft()), tr = t.map(r.topRight());
    const QPointF br = t.map(r.bottomRight()), bl = t.map(r.bottomLeft());
    const auto unit = [](const QPointF &v) {
        const double len = std::hypot(v.x(), v.y());
        return len > 1e-9 ? v / len : QPointF(1.0, 0.0);
    };
    const QPointF ex = unit(tr - tl), ey = unit(bl - tl);
    const QPointF ox = ex * kStageHandleOut, oy = ey * kStageHandleOut;
    const QPointF ax = ex * kStageHandleArm, ay = ey * kStageHandleArm;
    const QPointF bx = ex * kStageHandleBar, by = ey * kStageHandleBar;
    const QPointF cTL = tl - ox - oy, cTR = tr + ox - oy, cBR = br + ox + oy, cBL = bl - ox + oy;
    const QPointF mT = (tl + tr) / 2.0 - oy, mR = (tr + br) / 2.0 + ox;
    const QPointF mB = (bl + br) / 2.0 + oy, mL = (tl + bl) / 2.0 - ox;
    return {QPolygonF({cTL + ay, cTL, cTL + ax}),
            QPolygonF({mT - bx, mT + bx}),
            QPolygonF({cTR - ax, cTR, cTR + ay}),
            QPolygonF({mR - by, mR + by}),
            QPolygonF({cBR - ay, cBR, cBR - ax}),
            QPolygonF({mB - bx, mB + bx}),
            QPolygonF({cBL + ax, cBL, cBL - ay}),
            QPolygonF({mL - by, mL + by})};
}

int DrawingCanvas::stageHandleAt(const QPointF &widgetPos) const
{
    if (!m_stageMode || !m_panel)
        return -1;
    const QVector<QPolygonF> handles = stageHandles();
    // A corner before a side, where the stage is small on screen.
    for (int pass = 0; pass < 2; ++pass)
        for (int i = pass; i < handles.size(); i += 2) {
            const QPolygonF &h = handles.at(i);
            for (int s = 0; s + 1 < h.size(); ++s)
                if (segmentDistance(widgetPos, h.at(s), h.at(s + 1)) <= kStageHandleGrab)
                    return i;
        }
    return -1;
}

void DrawingCanvas::stageUpdateCursor(int handle)
{
    if (m_panning)
        return;
    if (handle < 0) {
        setCursor(Qt::ArrowCursor);
        return;
    }
    // The handle's way out on screen, whatever the view's turn.
    const QVector<QPolygonF> handles = stageHandles();
    const QPointF c = viewTransform().map(QRectF(stageLiveRect()).center());
    const QRectF box = handles.at(handle).boundingRect();
    const double angle = qRadiansToDegrees(std::atan2(box.center().y() - c.y(), box.center().x() - c.x()));
    const int step = qRound((handle % 2 == 0
                                 ? angle
                                 : qRound(angle / 90.0) * 90.0)
                            / 45.0);
    switch (((step % 4) + 4) % 4) {
    case 0: setCursor(Qt::SizeHorCursor); break;
    case 1: setCursor(Qt::SizeFDiagCursor); break;
    case 2: setCursor(Qt::SizeVerCursor); break;
    default: setCursor(Qt::SizeBDiagCursor); break;
    }
}

void DrawingCanvas::stagePress(const QPointF &widgetPos)
{
    const int hit = stageHandleAt(widgetPos);
    if (hit < 0)
        return;
    m_stageDrag = hit;
    m_stageDragStart = m_stageLive;
    m_stagePressCanvas = toCanvasF(widgetPos);
    m_stagePointer = widgetPos;
    m_stageAlt = false;
    m_stageShift = false;
    update();
}

void DrawingCanvas::stageMove(const QPointF &widgetPos, Qt::MouseButtons buttons,
                              Qt::KeyboardModifiers modifiers)
{
    if (m_stageDrag < 0 || !(buttons & Qt::LeftButton)) {
        const int hover = stageHandleAt(widgetPos);
        if (hover != m_stageHover) {
            m_stageHover = hover;
            update();
        }
        stageUpdateCursor(hover);
        return;
    }
    m_stagePointer = widgetPos;
    m_stageAlt = modifiers & Qt::AltModifier;
    m_stageShift = modifiers & Qt::ShiftModifier;
    const QPointF d = toCanvasF(widgetPos) - m_stagePressCanvas;
    const shotcam::Stage st = stage();
    const double fw = st.frame.width(), fh = st.frame.height();
    const int h = m_stageDrag;
    const bool left = h == 0 || h == 6 || h == 7, right = h == 2 || h == 3 || h == 4;
    const bool top = h == 0 || h == 1 || h == 2, bottom = h == 4 || h == 5 || h == 6;
    // What each axis grows by: outward is more margin, inward less.
    double gx = left ? -d.x() : (right ? d.x() : 0.0);
    double gy = top ? -d.y() : (bottom ? d.y() : 0.0);
    const bool corner = h % 2 == 0;
    if (m_stageLinked) {
        // Every side the same share of the frame, by the axis moved most.
        const double share = qAbs(gx / fw) >= qAbs(gy / fh) ? gx / fw : gy / fh;
        gx = share * fw;
        gy = share * fh;
    } else if (m_stageShift && corner) {
        // Both axes by the same share of the frame.
        const double share = qAbs(gx / fw) >= qAbs(gy / fh) ? gx / fw : gy / fh;
        gx = share * fw;
        gy = share * fh;
    }
    const bool bothX = m_stageLinked || m_stageAlt, bothY = bothX;
    const int dx = qRound(gx), dy = qRound(gy);
    int l = m_stageDragStart.left(), r = m_stageDragStart.right();
    int t = m_stageDragStart.top(), b = m_stageDragStart.bottom();
    if (left || bothX && right || m_stageLinked)
        l += dx;
    if (right || bothX && left || m_stageLinked)
        r += dx;
    if (top || bothY && bottom || m_stageLinked)
        t += dy;
    if (bottom || bothY && top || m_stageLinked)
        b += dy;
    // Whole px, never inside the frame, and the stage at most the canvas's cap.
    l = qMax(0, l);
    r = qMax(0, r);
    t = qMax(0, t);
    b = qMax(0, b);
    const int roomX = qMax(0, stagemargin::kMaxSide - st.frame.width());
    const int roomY = qMax(0, stagemargin::kMaxSide - st.frame.height());
    if (l + r > roomX) {
        const int over = l + r - roomX;
        if (left && right) {
            l -= over / 2;
            r -= over - over / 2;
        } else if (left) {
            l -= over;
        } else {
            r -= over;
        }
    }
    if (t + b > roomY) {
        const int over = t + b - roomY;
        if (top && bottom) {
            t -= over / 2;
            b -= over - over / 2;
        } else if (top) {
            t -= over;
        } else {
            b -= over;
        }
    }
    m_stageLive = QMargins(qMax(0, l), qMax(0, t), qMax(0, r), qMax(0, b));
    // The field outlined: the side the pointer moved most.
    const int side = (corner ? qAbs(gx / fw) >= qAbs(gy / fh) : (left || right))
        ? (left ? 0 : 2)
        : (top ? 1 : 3);
    emit stageModeEdited(m_stageLive, side);
    update();
}

void DrawingCanvas::stageRelease()
{
    m_stageDrag = -1;
    update();
}

void DrawingCanvas::stageModeKey(bool enter)
{
    if (!m_stageMode)
        return;
    if (enter) {
        stageRelease();
        emit stageModeFinished(true);
    } else if (m_stageDrag >= 0) {
        m_stageLive = m_stageDragStart;
        stageRelease();
        emit stageModeEdited(m_stageLive, -1);
    } else {
        emit stageModeFinished(false);
    }
}

int DrawingCanvas::stageLayersHiding() const
{
    if (!m_stageMode || !m_panel)
        return 0;
    const shotcam::Stage st = stage();
    const QRegion going = QRegion(QRect(-st.origin, st.canvas))
                              .subtracted(QRegion(stageLiveRect().translated(-st.origin)));
    if (going.isEmpty())
        return 0;
    int layers = 0;
    for (const layertiles::ArtCells &art : m_stageArt)
        for (const QRect &band : going)
            if (art.anyIn(band)) {
                ++layers;
                break;
            }
    return layers;
}

QString DrawingCanvas::stageChipText(bool *warns) const
{
    if (warns)
        *warns = false;
    if (!m_stageMode || m_stageDrag < 0 || !m_panel)
        return QString();
    const shotcam::Stage st = stage();
    const int dl = m_stageLive.left() - m_stageDragStart.left();
    const int dt = m_stageLive.top() - m_stageDragStart.top();
    const int dr = m_stageLive.right() - m_stageDragStart.right();
    const int db = m_stageLive.bottom() - m_stageDragStart.bottom();
    const QString dot = QStringLiteral(" ") + QChar(0x00B7) + QStringLiteral(" ");
    const auto signedPx = [](int v) {
        return (v > 0 ? QStringLiteral("+") : (v < 0 ? QString(QChar(0x2212)) : QString()))
            + QString::number(qAbs(v)) + QStringLiteral(" px");
    };
    const auto share = [](int v, int of) {
        return QString::number(qRound(100.0 * qAbs(v) / qMax(1, of))) + QStringLiteral(" %");
    };
    QStringList parts;
    if (m_stageAlt && dl == dr && dl != 0) {
        parts << QStringLiteral("Alt") << QStringLiteral("Left and Right %1 each").arg(signedPx(dl));
    } else if (m_stageAlt && dt == db && dt != 0) {
        parts << QStringLiteral("Alt") << QStringLiteral("Top and Bottom %1 each").arg(signedPx(dt));
    } else {
        QStringList moved;
        if (dl != 0)
            moved << QStringLiteral("Left ") + signedPx(dl);
        if (dt != 0)
            moved << QStringLiteral("Top ") + signedPx(dt);
        if (dr != 0)
            moved << QStringLiteral("Right ") + signedPx(dr);
        if (db != 0)
            moved << QStringLiteral("Bottom ") + signedPx(db);
        if (moved.isEmpty())
            moved << QStringLiteral("No change");
        parts += moved;
        if (moved.size() == 1 && (dl != 0 || dr != 0))
            parts << share(dl != 0 ? dl : dr, st.frame.width());
        else if (moved.size() == 1 && (dt != 0 || db != 0))
            parts << share(dt != 0 ? dt : db, st.frame.height());
    }
    const QRect live = stageLiveRect();
    parts << QStringLiteral("stage %1 %2 %3").arg(live.width()).arg(QChar(0x00D7)).arg(live.height());
    // NOTHING IS CUT (Q13): what goes is kept, hidden, and said so.
    const int hiding = stageLayersHiding();
    if (hiding > 0) {
        parts << QStringLiteral("hides art on %1 (kept, not cut)")
                     .arg(hiding == 1 ? QStringLiteral("1 layer") : QStringLiteral("%1 layers").arg(hiding));
        if (warns)
            *warns = true;
    }
    return parts.join(dot);
}

// Room given to the move: this panel's keys that left the stage and now fit.
QString DrawingCanvas::stageKeysChipText(const ShotCameraView &view) const
{
    if (m_stageDrag < 0 || !view.valid)
        return QString();
    const shotcam::Stage st = stage();
    const auto outside = [&](const QMargins &margins) {
        const QRectF room(st.origin.x() - margins.left() - 0.5, st.origin.y() - margins.top() - 0.5,
                          st.frame.width() + margins.left() + margins.right() + 1.0,
                          st.frame.height() + margins.top() + margins.bottom() + 1.0);
        int out = 0;
        for (const shotcam::CameraState &key : view.panelKeys)
            out += room.contains(shotcam::frameQuad(key, st).boundingRect()) ? 0 : 1;
        return out;
    };
    const int before = outside(m_stageDragStart);
    if (before == 0 || outside(m_stageLive) != 0)
        return QString();
    return before == 1 ? QStringLiteral("this panel's key now fits")
                       : QStringLiteral("this panel's keys now fit");
}

void DrawingCanvas::paintStageMode(QPainter &painter, const ShotCameraView &view)
{
    const shotcam::Stage st = stage();
    const QTransform t = viewTransform();
    const QRect live = stageLiveRect();
    const QRect now(QPoint(0, 0), st.canvas);
    const auto mapped = [&t](const QRectF &r) {
        QPainterPath path;
        path.addPolygon(t.map(QPolygonF(r)));
        path.closeSubpath();
        return path;
    };
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    // The stage a little down, so the white handles and the guides read on paper.
    painter.fillPath(mapped(QRectF(now)), QColor(0, 0, 0, 38)); // 15 %
    // A gained band: empty, nothing drawn there yet.
    QPen bandEdge(QColor(255, 255, 255, 46), 1.0);
    for (const QRect &band : QRegion(live).subtracted(QRegion(now))) {
        const QPainterPath path = mapped(QRectF(band));
        painter.fillPath(path, QColor(0x2c, 0x2c, 0x31));
        painter.fillPath(path, QBrush(QColor(255, 255, 255, 46), Qt::BDiagPattern));
        painter.strokePath(path, bandEdge);
    }
    // A band that would go: amber, its art outlined below. Kept and hidden (Q13).
    for (const QRect &band : QRegion(now).subtracted(QRegion(live))) {
        QColor amber = kStageAmber;
        amber.setAlpha(71); // 28 %
        painter.fillPath(mapped(QRectF(band)), amber);
    }
    // THE CAMERA STAYS IN VIEW: the base framing, this panel's key frames, the frame
    // at the playhead.
    if (view.valid) {
        QPen base(QColor(255, 255, 255, 191), 1.0, Qt::CustomDashLine);
        base.setDashPattern({4.0, 3.0});
        painter.setPen(base);
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(shotCameraWidgetQuad(shotcam::neutral(st)));
        // The panel's key frames: the camera keys' colour (Preferences > Keyframes, batch I-1b
        // round 2); the frame at the playhead keeps the accent.
        QColor faint = SankoKeyColors::key(SankoKeyColors::Row::Camera);
        faint.setAlpha(140); // 55 %
        QPen keyPen(faint, 1.2, Qt::CustomDashLine);
        keyPen.setDashPattern({3.0, 2.0});
        painter.setPen(keyPen);
        for (const shotcam::CameraState &key : view.panelKeys)
            painter.drawPolygon(shotCameraWidgetQuad(key));
        QPen frame(kCamAccent, 1.5);
        frame.setJoinStyle(Qt::MiterJoin);
        painter.setPen(frame);
        painter.drawPolygon(shotCameraWidgetQuad(view.state));
    }
    // THE ART OUTSIDE THE PROPOSED STAGE, hidden or about to be (Q13): outlined in
    // amber, wherever it lies.
    if (!m_stageArtOutline.isEmpty()) {
        QPainterPath outside;
        outside.addRect(QRectF(rect()));
        painter.save();
        painter.setClipPath(outside.subtracted(mapped(QRectF(live))));
        painter.setTransform(QTransform::fromTranslate(st.origin.x(), st.origin.y()) * t);
        QPen outline(kStageAmber, 1.5);
        outline.setCosmetic(true);
        painter.setPen(outline);
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(m_stageArtOutline);
        painter.restore();
    }
    // The old edge, once it is no longer the edge; the new one, dashed.
    if (live != now) {
        painter.setPen(QPen(QColor(0x9a, 0x9a, 0xa2), 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(mapped(QRectF(now)));
        QPen dashed(Qt::white, 1.0, Qt::CustomDashLine);
        dashed.setDashPattern({6.0, 4.0});
        painter.setPen(dashed);
        painter.drawPath(mapped(QRectF(live)));
    }
    // EIGHT HANDLES, WHITE, OUTSIDE THE EDGE: L-brackets and bars, never the camera's
    // purple-edged squares, even where the frame touches the stage's edge.
    QPen handlePen(Qt::white, 3.0, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin);
    const QVector<QPolygonF> handles = stageHandles();
    for (int i = 0; i < handles.size(); ++i) {
        // The one under the pointer or held: thickened a touch, as the camera's are.
        handlePen.setWidthF(i == m_stageDrag || i == m_stageHover ? 4.0 : 3.0);
        painter.setPen(handlePen);
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(handles.at(i));
    }
    // The chips at the pointer.
    bool warns = false;
    const QString chip = stageChipText(&warns);
    if (!chip.isEmpty()) {
        const QFontMetricsF fm(camChipFont(font()));
        painter.setFont(camChipFont(font()));
        QPointF at = m_stagePointer + QPointF(14.0, 18.0);
        const auto drawChip = [&](const QString &text, const QColor &fill, const QColor &edge,
                                  const QColor &ink) {
            const double w = qCeil(fm.horizontalAdvance(text)) + 16.0;
            QRectF box(at, QSizeF(w, 20.0));
            box.moveLeft(qBound(4.0, box.left(), qMax(4.0, width() - w - 4.0)));
            box.moveTop(qBound(4.0, box.top(), qMax(4.0, height() - 24.0)));
            painter.setPen(QPen(edge, 1.0));
            painter.setBrush(fill);
            painter.drawRoundedRect(box, 3.0, 3.0);
            painter.setPen(ink);
            painter.drawText(box, Qt::AlignCenter, text);
            at.setY(box.bottom() + 2.0);
        };
        if (warns)
            drawChip(chip, kStageAmber, kStageAmber, QColor(0x1c, 0x1e, 0x25));
        else
            drawChip(chip, QColor(0x16, 0x16, 0x16), QColor(0x2a, 0x2a, 0x2a), QColor(0xdd, 0xdd, 0xdd));
        const QString keys = stageKeysChipText(view);
        if (!keys.isEmpty())
            drawChip(keys, QColor(0x16, 0x16, 0x16), QColor(0x2a, 0x2a, 0x2a), QColor(0xd5, 0xcb, 0xff));
    }
    painter.restore();
}

void DrawingCanvas::pushPerspectiveCommand(const QJsonObject &before,
                                           const QString &text)
{
    if (!m_undoStack)
        return;
    const QJsonObject after = perspectiveInKeySpace();
    if (after == before)
        return; // no-op gesture (e.g. a rejected 4th tap): nothing to undo
    m_undoStack->push(new PerspectiveCommand(this, before, after, text));
}

void DrawingCanvas::beginPerspectiveEdit()
{
    m_perspBefore = perspectiveInKeySpace();
    m_perspGesture = true;
    m_perspGestureText = QStringLiteral("Perspective Settings");
}

void DrawingCanvas::endPerspectiveEdit(const QString &text)
{
    if (!m_perspGesture)
        return;
    m_perspGesture = false;
    pushPerspectiveCommand(m_perspBefore, text);
}

void DrawingCanvas::applySelectionPathForUndo(const QPainterPath &path)
{
    m_selectionPath = path;
    m_selDrag = false;
    m_lassoPts.clear();
    updateAntsTimer();
    update();
}

void DrawingCanvas::drawSegment(const QPoint &from, const QPoint &to, const QColor &color)
{
    Layer *layer = editableActiveLayer();
    if (!layer)
        return;
    QPen pen(color);
    pen.setWidth(penWidth());
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    // Qt skips zero-length lines entirely, so a click without motion would
    // draw nothing: stamp an explicit round dot instead (tap-to-erase).
    const bool dot = from == to;
    const qreal dotR = penWidth() / 2.0;
    // Only the touched segment repaints (large erasers made full-widget
    // repaints per event lag, same as the brush).
    const qreal pad = dotR + 2.0;
    const QRectF segBounds = QRectF(QPointF(from), QPointF(to)).normalized()
                                 .adjusted(-pad, -pad, pad, pad);
    QPainter painter(&layer->image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    if (dot) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawEllipse(QPointF(from), dotR, dotR);
    } else {
        painter.setPen(pen);
        painter.drawLine(from, to);
    }
    painter.end();
    updateBrushRegion(segBounds);
}

// Draw the current in-progress shape in CANVAS coordinates. The preview
// paints through the display transform and the commit paints straight into
// the layer image, so both render identical geometry. closePolygon: a
// committed polygon closes (and may fill); the preview stays an open
// polyline with a rubber segment to the cursor.
void DrawingCanvas::paintShapeGeometry(QPainter &painter, bool closePolygon) const
{
    QPen pen(m_color, qMax(1, m_shapeStroke));
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(m_shapeFill ? QBrush(m_color) : Qt::NoBrush);

    const QRectF box = QRectF(m_shapeStartC, m_shapeCurrentC).normalized();
    switch (m_shapeKind) {
    case ShapeRectangle:
        painter.drawRect(box);
        break;
    case ShapeCircle:
        painter.drawEllipse(box); // drag defines the bounding box
        break;
    case ShapeTriangle: {
        QPolygonF triangle; // isosceles: apex centred on the box's top edge
        triangle << QPointF(box.center().x(), box.top())
                 << QPointF(box.right(), box.bottom())
                 << QPointF(box.left(), box.bottom());
        painter.drawPolygon(triangle);
        break;
    }
    case ShapeLine:
        painter.drawLine(m_shapeStartC, m_shapeCurrentC);
        break;
    case ShapePolygon:
        if (closePolygon) {
            painter.drawPolygon(QPolygonF(m_polygonPts));
        } else if (!m_polygonPts.isEmpty()) {
            painter.setBrush(Qt::NoBrush); // fill applies only once closed
            QPolygonF open(m_polygonPts);
            open << m_shapeCurrentC; // rubber segment to the cursor
            painter.drawPolyline(open);
        }
        break;
    }
}

void DrawingCanvas::commitDragShape()
{
    m_shapeDrag = false;
    Layer *layer = editableActiveLayer();
    if (!layer) {
        update();
        return;
    }
    const QRectF box = QRectF(m_shapeStartC, m_shapeCurrentC).normalized();
    const bool needsArea = (m_shapeKind == ShapeRectangle || m_shapeKind == ShapeCircle
                            || m_shapeKind == ShapeTriangle);
    if (needsArea && box.width() < 1.0 && box.height() < 1.0) {
        update(); // degenerate click: nothing to draw, no undo entry
        return;
    }
    beginLayerEdit();
    QPainter painter(&layer->image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    paintShapeGeometry(painter, true);
    painter.end();
    finalizeLayerEdit(QStringLiteral("Shape"));
    update();
    emit contentChanged();
}

void DrawingCanvas::commitPolygon()
{
    // Drop consecutive duplicate vertices — the closing double-click adds
    // one at the same spot via its own press before this runs.
    QVector<QPointF> pts;
    for (const QPointF &pt : std::as_const(m_polygonPts))
        if (pts.isEmpty() || QLineF(pts.last(), pt).length() >= 1.0)
            pts.append(pt);
    m_polygonPts = pts;

    Layer *layer = editableActiveLayer();
    if (!layer || m_polygonPts.size() < 3) {
        cancelShape(); // not enough vertices for a shape: no artifacts
        return;
    }
    beginLayerEdit();
    QPainter painter(&layer->image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    paintShapeGeometry(painter, true);
    painter.end();
    finalizeLayerEdit(QStringLiteral("Shape"));
    cancelShape();
    emit contentChanged();
}

void DrawingCanvas::cancelShape()
{
    m_shapeDrag = false;
    m_polygonPts.clear();
    // Hover tracking only while a polygon is open - and always with the
    // Camera and Perspective tools, whose hovers tint the frame / grow a
    // vanishing point's handle (setTool turns tracking on, then calls this;
    // the Perspective hover was dead until 2026-10-27 for that reason).
    setMouseTracking(toolTracksHover());
    update();
}

// --- Selection + canvas clipboard (ACTIVE layer only) ------------------------

void DrawingCanvas::clearSelection()
{
    if (m_xformActive)
        cancelTransform(); // deselecting mid-transform discards it (restores backup)
    m_selectionPath = QPainterPath();
    m_selDrag = false;
    m_lassoPts.clear();
    // Drop any in-progress polygon-selection rubber (the Camera and
    // Perspective tools keep their hover tracking).
    setMouseTracking(toolTracksHover());
    updateAntsTimer();
    update();
}

// Close an in-progress polygon selection (double-click / Enter). Needs >= 3
// distinct vertices; the closing click's duplicate vertex is dropped.
void DrawingCanvas::closePolygonSelection()
{
    QVector<QPointF> pts = m_lassoPts;
    if (pts.size() >= 2
        && QLineF(pts.last(), pts.at(pts.size() - 2)).length() < 1.0)
        pts.removeLast(); // the double-click's second press landed on the first
    m_lassoPts.clear();
    setMouseTracking(false);
    if (pts.size() >= 3) {
        QPainterPath path;
        path.addPolygon(QPolygonF(pts));
        path.closeSubpath();
        m_selectionPath = combinedSelection(path); // Replace / Add / Subtract
    } else {
        m_selectionPath = combinedSelection(QPainterPath()); // too few: keep base (Add/Sub)
    }
    m_selBase = QPainterPath();
    recordSelectionChange(m_selGestureBase); // one history entry per polygon
    updateAntsTimer();
    update();
}

// Combine a freshly-drawn selection shape with the pre-drag selection
// (m_selBase) per the active operation.
QPainterPath DrawingCanvas::combinedSelection(const QPainterPath &shape) const
{
    switch (m_selOp) {
    case SelAdd:
        return m_selBase.united(shape);
    case SelSubtract:
        return m_selBase.subtracted(shape);
    default: // SelReplace
        return shape;
    }
}

void DrawingCanvas::setSelectionOp(SelectionOp op)
{
    m_selOp = op;
    refreshToolCursor(); // + for Add, - for Remove (batch G)
}

// --- Selection history (separate from the drawing undo/redo) ---------------

// Record a committed selection-region change: `before` is the selection as it
// was prior to the change now held in m_selectionPath. No-ops (unchanged region)
// are skipped so degenerate clicks never pollute the history.
void DrawingCanvas::recordSelectionChange(const QPainterPath &before)
{
    if (before == m_selectionPath || !m_undoStack)
        return;
    m_undoStack->push(new SelectionCommand(this, before, m_selectionPath));
}

// User-facing deselect (SelMod Deselect button / Esc): clears the selection
// AND records it in the selection history, so it can be selection-undone.
void DrawingCanvas::deselect()
{
    const QPainterPath before = m_selectionPath;
    clearSelection();
    recordSelectionChange(before);
}

// Move Modifier toolbar: switch the transform-box interaction mode. The live
// transform session (lifted buffer, quad, pivot) carries across mode switches;
// only commit (Enter) or cancel (Esc) ends it.
void DrawingCanvas::setXformUiMode(XformUiMode mode)
{
    m_xformUiMode = mode;
    update(); // the pivot marker shows/hides with the mode
}

// Selection Modifier "Move": dragging with a selection tool translates ONLY
// the selection outline. No artwork pixels are lifted, moved, or altered.
void DrawingCanvas::setSelectionOutlineMove(bool on)
{
    m_selOutlineMove = on;
    if (!on && m_selOutlineDrag) { // mode switched off mid-drag: end it cleanly
        m_selOutlineDrag = false;
        m_selOutlineBase = QPainterPath();
    }
    update();
}

// Select the whole active layer (the canvas rect).
void DrawingCanvas::selectAll()
{
    // PRE-EXISTING defect fixed with the resolution epic: no panel gate —
    // selecting all of a document that does not exist created a phantom
    // fixed-size selection.
    if (!m_panel)
        return;
    const QPainterPath before = m_selectionPath;
    QPainterPath path;
    path.addRect(QRectF(QPointF(0, 0), QSizeF(canvasSize())));
    m_selectionPath = path;
    m_selDrag = false;
    m_lassoPts.clear();
    recordSelectionChange(before);
    updateAntsTimer();
    update();
}

// Invert: the canvas rect minus the current selection (an empty selection
// inverts to the whole canvas).
void DrawingCanvas::invertSelection()
{
    if (!m_panel) // PRE-EXISTING gate gap, same as selectAll()
        return;
    const QPainterPath before = m_selectionPath;
    QPainterPath full;
    full.addRect(QRectF(QPointF(0, 0), QSizeF(canvasSize())));
    m_selectionPath = m_selectionPath.isEmpty() ? full : full.subtracted(m_selectionPath);
    m_selDrag = false;
    m_lassoPts.clear();
    recordSelectionChange(before);
    updateAntsTimer();
    update();
}

void DrawingCanvas::updateAntsTimer()
{
    const bool needed = !m_selectionPath.isEmpty() || m_selDrag || m_floatActive
        || (m_tool == SelectPoly && !m_lassoPts.isEmpty()); // building a polygon
    if (needed && !m_antsTimer->isActive())
        m_antsTimer->start();
    else if (!needed && m_antsTimer->isActive())
        m_antsTimer->stop();
}

QRectF DrawingCanvas::floatBounds() const
{
    return QRectF(m_floatPos + m_floatDelta, QSizeF(m_floatImg.size()));
}

// The floating buffer always originated on-canvas, so it always FITS
// on-canvas: clamp its position so no part ever hangs past an edge. Without
// this, the commit's drawImage() clips at the layer bounds and any
// overhanging pixels are permanently destroyed — the "eaten corners" bug.
// Applied to the drag preview AND the commit, so preview == commit.
QPointF DrawingCanvas::clampFloatDelta(const QPointF &delta) const
{
    if (m_floatImg.isNull())
        return delta;
    const QSize cs = canvasSize();
    const QPointF target = m_floatPos + delta;
    const qreal maxX = qMax<qreal>(0.0, cs.width() - m_floatImg.width());
    const qreal maxY = qMax<qreal>(0.0, cs.height() - m_floatImg.height());
    const QPointF clamped(qBound<qreal>(0.0, target.x(), maxX),
                          qBound<qreal>(0.0, target.y(), maxY));
    return clamped - m_floatPos;
}

// The vector selection's raster side: a full-canvas ANTIALIASED grayscale
// coverage mask (white x coverage, premultiplied), rebuilt lazily only when
// m_selectionPath has changed — the cache is self-invalidating by comparing
// against the path it was built from, so every place that edits the path
// (tools, booleans, outline moves, undo/redo) is covered automatically.
// DestinationIn with the mask KEEPS exactly the masked coverage and
// DestinationOut CLEARS exactly the complement — alpha + (1-alpha)
// partitions the pixels with no off-by-one and no double coverage.
const QImage &DrawingCanvas::cachedSelectionMask() const
{
    // Size check added with the resolution epic: a path-only test left a
    // wrong-sized mask alive across any event that changed the canvas size
    // without changing the selection path (the one genuinely stale-able
    // cache in the survey).
    if (m_selMaskCache.isNull() || m_selMaskPath != m_selectionPath
        || m_selMaskCache.size() != canvasSize()) {
        m_selMaskCache = QImage(canvasSize(), QImage::Format_ARGB32_Premultiplied);
        m_selMaskCache.fill(Qt::transparent);
        QPainter painter(&m_selMaskCache);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.fillPath(m_selectionPath, Qt::white);
        painter.end();
        m_selMaskPath = m_selectionPath;
    }
    return m_selMaskCache;
}

// boundingRect-local crop of the cached mask (rect must lie on-canvas, which
// every caller guarantees by intersecting with the layer/canvas rect).
QImage DrawingCanvas::selectionMask(const QRect &boundingRect) const
{
    return cachedSelectionMask().copy(boundingRect);
}

// Copy is not an edit, so it reads the active layer even when locked.
void DrawingCanvas::copySelection()
{
    if (!m_panel || m_selectionPath.isEmpty())
        return;
    const Layer *layer = m_panel->activeLayer();
    if (!layer || layer->image.isNull())
        return;
    const QRect r = m_selectionPath.boundingRect().toAlignedRect().intersected(layer->image.rect());
    if (r.isEmpty())
        return;
    QImage img = layer->image.copy(r);
    QPainter p(&img);
    p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    p.drawImage(0, 0, selectionMask(r)); // only pixels inside the mask survive
    p.end();
    m_clipImg = img;
    // For Paste in Place: by the frame, so it lands on the same spot of the shot
    // on a panel with another stage (batch 6c).
    m_clipPos = QPointF(r.topLeft() - stage().origin);
}

void DrawingCanvas::cutSelection()
{
    Layer *layer = editableActiveLayer(); // locked layers block the edit
    if (!layer || m_selectionPath.isEmpty())
        return;
    copySelection();
    const QRect r = m_selectionPath.boundingRect().toAlignedRect().intersected(layer->image.rect());
    if (r.isEmpty())
        return;
    beginLayerEdit();
    QPainter p(&layer->image);
    p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
    p.drawImage(r.topLeft(), selectionMask(r)); // clears exactly the copied pixels
    p.end();
    finalizeLayerEdit(QStringLiteral("Cut"));
    update();
    emit contentChanged();
}

// Paste creates FLOATING pixels the user can drag with the Move tool;
// click-away or Enter commits them, Esc discards. atOriginalPos = the exact
// coordinates the pixels were copied from; otherwise the view centre.
void DrawingCanvas::pasteClipboard(bool atOriginalPos)
{
    if (m_clipImg.isNull() || !m_panel)
        return;
    if (!editableActiveLayer())
        return; // locked layer: block
    commitFloating(); // any previous floating paste lands first
    m_floatActive = true;
    m_floatFromPaste = true;
    m_floatImg = m_clipImg;
    if (atOriginalPos) {
        m_floatPos = m_clipPos + QPointF(stage().origin); // integral: captured from an aligned rect
    } else {
        const QPointF viewCentre = toCanvasF(QPointF(width() / 2.0, height() / 2.0));
        const QPointF raw = viewCentre - QPointF(m_clipImg.width() / 2.0, m_clipImg.height() / 2.0);
        m_floatPos = QPointF(qRound(raw.x()), qRound(raw.y())); // stay pixel-aligned
    }
    m_floatDelta = clampFloatDelta(QPointF()); // never spawn hanging off-canvas
    m_selectionPath = QPainterPath(); // the floating outline replaces the selection
    m_selDrag = false;
    m_lassoPts.clear();
    updateAntsTimer();
    update();
}

// Save a move-pipeline stage to C:\SankoTv\app\debug\. `checker` composites
// the (alpha) image over a checkerboard so transparent regions and clipped
// edges are visible; otherwise the raw image is saved.
void DrawingCanvas::dumpMoveDebug(const QString &name, const QImage &img, bool checker) const
{
    if (!m_debugMove || img.isNull())
        return;
    const QString dir = QStringLiteral("C:/SankoTv/app/debug");
    QDir().mkpath(dir);
    QImage out = img.convertToFormat(QImage::Format_ARGB32);
    if (checker) {
        QImage bg(out.size(), QImage::Format_ARGB32);
        const int cell = 8;
        for (int y = 0; y < bg.height(); ++y)
            for (int x = 0; x < bg.width(); ++x) {
                const bool dark = ((x / cell) + (y / cell)) & 1;
                bg.setPixel(x, y, dark ? qRgb(0x60, 0x60, 0x60) : qRgb(0xa0, 0xa0, 0xa0));
            }
        QPainter p(&bg);
        p.drawImage(0, 0, out);
        p.end();
        out = bg;
    }
    out.save(dir + QLatin1Char('/') + name);
}

// MOUSE DOWN of a move. Steps 1-4 of the move algorithm:
//   1) build the selection mask,
//   2) copy the masked pixels into the floating buffer (complete, sized to
//      the selection bounding rect, never cropped),
//   3) snapshot the ENTIRE layer into m_layerBackup,
//   4) do NOT modify the layer.
void DrawingCanvas::beginMoveDrag(const QPointF &grabCanvasPt)
{
    Layer *layer = editableActiveLayer();
    if (!layer || m_selectionPath.isEmpty())
        return;
    const QRect r = m_selectionPath.boundingRect().toAlignedRect().intersected(layer->image.rect());
    if (r.isEmpty())
        return;

    m_moveMask = selectionMask(r); // ONE mask for buffer + commit clear
    m_moveSrcRect = r;

    m_floatImg = layer->image.copy(r); // 2) mask-limited copy of the pixels
    {
        QPainter bufferPainter(&m_floatImg);
        bufferPainter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        bufferPainter.drawImage(0, 0, m_moveMask);
    }

    m_layerBackup = layer->image.copy(); // 3) pristine pre-move snapshot

    // Visual debug: the lifted buffer (on a checkerboard so its true extent
    // and any clipping are visible) and the full pre-move layer.
    dumpMoveDebug(QStringLiteral("debug_1_floatBuffer.png"), m_floatImg, true);
    dumpMoveDebug(QStringLiteral("debug_2_layerBackup.png"), m_layerBackup, false);

    // 4) the layer itself stays untouched until mouse up.
    m_moveActive = true;
    m_floatActive = true; // drives the paintEvent preview + marching ants
    m_floatFromPaste = false;
    m_floatDragging = true;
    m_floatPos = r.topLeft();
    m_floatDelta = QPointF();
    m_floatGrabC = grabCanvasPt;
    m_floatGrabDelta = QPointF();
    updateAntsTimer();
    update();
}

// MOUSE UP of a move — the layer is written here, exactly ONCE.
// Steps 7-11 of the move algorithm.
void DrawingCanvas::commitMoveDrag()
{
    m_floatDragging = false;
    if (!m_moveActive)
        return;
    m_moveActive = false;
    m_floatActive = false;

    Layer *layer = editableActiveLayer();
    if (layer && !m_layerBackup.isNull()) {
        // 7) start from the pristine pre-move layer.
        QImage result = m_layerBackup;

        // 8) clear the ORIGINAL selection area (masked pixels only, never
        //    the whole bounding rectangle).
        {
            QPainter clearPainter(&result);
            clearPainter.setCompositionMode(QPainter::CompositionMode_DestinationOut);
            clearPainter.drawImage(m_moveSrcRect.topLeft(), m_moveMask);
        }
        dumpMoveDebug(QStringLiteral("debug_3_afterClear.png"), result, false);

        // 9) paste the buffer at the final dragged position, SourceOver.
        //    The position is CLAMPED so the whole buffer lands inside the
        //    canvas — the layer is exactly canvas-sized, so any overhang
        //    would be clipped and DESTROYED (debug_4). Clamping preserves
        //    every pixel (the stated goal); the art parks flush at the edge.
        //    No selection-rect clip is applied. Starting from the backup with
        //    the source cleared first, moving onto the former area is safe.
        const QPointF target = m_floatPos + clampFloatDelta(m_floatDelta);
        const QPoint aligned(qRound(target.x()), qRound(target.y()));
        {
            QPainter pastePainter(&result);
            pastePainter.drawImage(aligned, m_floatImg);
        }
        dumpMoveDebug(QStringLiteral("debug_4_final.png"), result, false);

        // 11) ONE undo entry for the whole move: the layer still holds the
        //     pre-move image right now, so this snapshot IS the original.
        beginLayerEdit();

        // 10) assign the rebuilt image back and refresh.
        layer->image = result;
        finalizeLayerEdit(QStringLiteral("Move"));
        if (!m_selectionPath.isEmpty())
            m_selectionPath.translate(QPointF(aligned) - m_floatPos); // ants follow
        emit contentChanged();
    }

    m_layerBackup = QImage();
    m_moveMask = QImage();
    m_floatImg = QImage();
    m_floatDelta = QPointF();
    updateAntsTimer();
    update();
}

void DrawingCanvas::settleForLayerChange()
{
    flushPaintCommit();
    commitQuickShape();
    commitFloating();
    if (m_xformActive)
        commitTransform(false);
}

// EDIT > PASTE (batch D; the user's rules of 2026-11-14): the copied drawing PLACED at once
// on the active layer - the new layer Edit > Paste has just made for it - with no floating
// stage: where a paste used to start floating (the view's centre, never hanging off the stage
// when it fits; Paste in Place exactly where it was copied from), a part past the stage kept
// as any landing keeps it (batch B1). No history: the page's one "Paste" step holds the layer
// and the drawing together.
bool DrawingCanvas::placeClipboardOnActiveLayer(bool atOriginalPos)
{
    if (m_clipImg.isNull() || !m_panel)
        return false;
    Layer *layer = editableActiveLayer();
    if (!layer)
        return false;
    QPointF pos;
    if (atOriginalPos) {
        pos = m_clipPos + QPointF(stage().origin); // integral: captured from an aligned rect
    } else {
        const QPointF viewCentre = toCanvasF(QPointF(width() / 2.0, height() / 2.0));
        const QPointF raw = viewCentre - QPointF(m_clipImg.width() / 2.0, m_clipImg.height() / 2.0);
        const QSize cs = canvasSize();
        const qreal maxX = qMax<qreal>(0.0, cs.width() - m_clipImg.width());
        const qreal maxY = qMax<qreal>(0.0, cs.height() - m_clipImg.height());
        pos = QPointF(qBound<qreal>(0.0, qRound(raw.x()), maxX), qBound<qreal>(0.0, qRound(raw.y()), maxY));
    }
    const QPoint aligned(qRound(pos.x()), qRound(pos.y()));
    const QRect landing(aligned, m_clipImg.size());
    if (keepsArt(*layer) && !layer->image.rect().contains(landing)) {
        const KeptLanding landed = landKeptArt(*layer, landing, [&](QPainter &p) {
            p.drawImage(aligned, m_clipImg);
        });
        layer->image = landed.image;
        layer->tiles = landed.tiles;
        layer->tilesOf = landed.image.cacheKey();
        layer->stageRect = QRect(-m_panel->frameAt(), landed.image.size()); // as commitTransform
        if (landed.limited)
            emit keptArtLimitReached();
    } else {
        QPainter p(&layer->image);
        p.drawImage(aligned, m_clipImg); // limited only by the canvas bounds
    }
    // The selection goes, as a floating paste's outline replaced it: the Move tool's box then
    // wraps the layer's whole drawing - the paste.
    m_selectionPath = QPainterPath();
    m_selDrag = false;
    m_lassoPts.clear();
    updateAntsTimer();
    invalidateComposite();
    update();
    emit contentChanged();
    return true;
}

// --- The eyedropper (batch D; the user's D-2, approved 2026-11-14) -----------------------
namespace {
// THE DROPPER (the user's D-3, approved 2026-11-14): always their black dropper
// (icons/eyedropper_dark.svg, exported from their Figma as it is), never switching to white,
// with a very thin white outline so it reads on dark artwork as on white paper. The outline
// is the same drawing with its paths filled and stroked white, 2 px wide - 1 px round the
// shape - drawn under it, as D-3 draws it; the black drawing over it is exactly theirs.
QPixmap outlinedDropper(qreal dpr)
{
    static QHash<int, QPixmap> made; // by the screen's scale
    const int key = qRound(dpr * 100);
    if (made.contains(key))
        return made.value(key);
    QFile file(QStringLiteral(":/icons/eyedropper_dark.svg"));
    const QByteArray dark = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    QByteArray outline = dark;
    const QByteArray white("fill=\"white\" stroke=\"white\" stroke-width=\"2\" stroke-linejoin=\"round\"");
    outline.replace("fill=\"black\"", white);
    outline.replace("fill=\"#D9D9D9\"", white);
    QPixmap pm(QSize(qCeil(21 * dpr), qCeil(21 * dpr)));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QSvgRenderer(outline).render(&p, QRectF(0, 0, 21, 21));
    QSvgRenderer(dark).render(&p, QRectF(0, 0, 21, 21));
    p.end();
    made.insert(key, pm);
    return pm;
}

// The pointer: its tip - (3, 17) in its 21 x 21 - on the hot spot.
QCursor dropperCursor(qreal dpr)
{
    return QCursor(outlinedDropper(dpr), 3, 17);
}
} // namespace

bool DrawingCanvas::colorSeenAt(const QPointF &widgetPos, QColor *out)
{
    if (!m_panel)
        return false;
    const QPointF c = toCanvasF(widgetPos);
    const QPoint cp(qFloor(c.x()), qFloor(c.y()));
    if (!QRect(QPoint(0, 0), canvasSize()).contains(cp))
        return false;
    ensurePanelCpuCoherent(m_panel, BrushCoherenceTrigger::ExplicitDemand);
    // As ensureComposite stacks them: the paper, then every layer bottom to top at its
    // effective (group-aware) opacity, SourceOver - the pixels only, no overlay.
    double r = 1.0, g = 1.0, b = 1.0;
    for (const Layer &layer : m_panel->layers) {
        if (isGroupLayer(layer))
            continue;
        const double opacity = m_panel->layerEffectiveOpacity(layer);
        if (!m_panel->layerEffectivelyVisible(layer) || layer.image.isNull() || opacity <= 0.0
            || !layer.image.rect().contains(cp))
            continue;
        const QColor px = layer.image.pixelColor(cp); // unpremultiplied
        const double a = px.alphaF() * opacity;
        r = r * (1.0 - a) + px.redF() * a;
        g = g * (1.0 - a) + px.greenF() * a;
        b = b * (1.0 - a) + px.blueF() * a;
    }
    if (out)
        *out = QColor::fromRgbF(float(r), float(g), float(b));
    return true;
}

void DrawingCanvas::armColorPick(bool on)
{
    if (m_pickArmed == on)
        return;
    m_pickArmed = on;
    if (!on && m_picking) {
        m_picking = false; // a pick under way goes with it, taking nothing
        update();
    }
    refreshPickCursor();
    emit colorPickArmedChanged(on);
}

void DrawingCanvas::setAltHeld(bool held)
{
    if (m_altHeld == held)
        return;
    m_altHeld = held;
    refreshPickCursor();
}

void DrawingCanvas::refreshPickCursor()
{
    if (m_picking)
        return; // the ring's dropper is the pointer while it shows
    const bool want = m_pickArmed || (m_altHeld && m_tool == Brush);
    if (!want) {
        if (m_pickCursorOn) {
            m_pickCursorOn = false;
            if (!m_pickTrackingWas && !toolTracksHover() && !m_xformActive && m_lassoPts.isEmpty())
                setMouseTracking(false);
            setCursor(m_spaceHeld ? QCursor(Qt::OpenHandCursor) : toolCursor());
            syncPointerOutline(); // the Brush's circle again (batch G)
        }
        return;
    }
    if (!m_pickCursorOn) {
        m_pickCursorOn = true;
        m_pickTrackingWas = hasMouseTracking();
        setMouseTracking(true); // a hover without Alt reaches the canvas and takes it down
    }
    // THE DROPPER IS PUT UP ONCE, NOT AT EVERY MOVE (hand test H, 2026-11-22: during a pick the
    // dropper kept flickering into the timeline's or the Layers panel's double arrow, and into
    // the plain arrow). Every hover - the pen's and the mouse's - comes through here while a pick
    // waits, and each used to set the cursor again. A widget's setCursor reaches the window as
    // the cursor of the widget Qt last ENTERED; with the Brush that could be the splitter handle
    // or a dock's edge the pen had crossed (see syncWindowCursor), so every move gave the window
    // that widget's pointer and then, a moment later, the dropper back: two pointers a move.
    // The dropper's picture is one per screen scale (outlinedDropper), so "already up" is told
    // by its picture. (What is left: the ONE time the dropper is put up - I, the panel's button,
    // Alt - still passes the window that other widget's pointer first, inside the same call.
    // Taking that away too means letting Qt enter the canvas with the pen - the pen's first
    // hover left to Qt's mouse - which was tried and taken out again: it changes what (ta1)
    // rests on, a pen that arrives with no Enter. See HANDOFF, 2026-11-22.)
    const QCursor dropper = dropperCursor(devicePixelRatioF()); // always the black one (D-3)
    if (!sameCursor(cursor(), dropper))
        setCursor(dropper);
    syncPointerOutline(); // the dropper, not the circle (batch G)
}

void DrawingCanvas::beginColorPick(const QPointF &widgetPos)
{
    // A pick with no dropper up yet - Alt held before the window had the keyboard (Alt+Tab):
    // up now, still up after the release while Alt is held, and taken down by a hover without
    // Alt (a hover reaches the canvas only with tracking on); the end of it puts the tool's own
    // pointer back.
    if (!m_pickCursorOn) {
        m_pickCursorOn = true;
        m_pickTrackingWas = hasMouseTracking();
        setMouseTracking(true);
    }
    m_picking = true;
    m_pickBefore = m_color;
    moveColorPick(widgetPos);
    setCursor(Qt::BlankCursor); // the ring's dropper is the pointer while it shows
}

void DrawingCanvas::moveColorPick(const QPointF &widgetPos)
{
    m_pickPos = widgetPos;
    QColor under;
    m_pickOnStage = colorSeenAt(widgetPos, &under);
    m_pickColor = m_pickOnStage ? under : m_pickBefore; // off the stage: nothing to take
    update();
}

void DrawingCanvas::endColorPick()
{
    m_picking = false;
    update();
    const bool took = m_pickOnStage;
    const QColor color = m_pickColor;
    // ONE pick: armed, it is over once a colour is taken - the tool you had never changed.
    // Let go off the stage, nothing was taken and the pick still waits.
    if (took && m_pickArmed) {
        m_pickArmed = false;
        emit colorPickArmedChanged(false);
    }
    refreshPickCursor();
    if (took)
        emit colorPicked(color);
}

void DrawingCanvas::paintSamplingRing(QPainter &p) const
{
    p.save();
    p.resetTransform();
    p.setOpacity(1.0);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QPointF c = m_pickPos;
    const qreal outer = 54.0, mid = 46.0, inner = 33.1; // D-2's ring, logical px
    // The neutral grey ring round both halves (as Photoshop's), with a thin dark edge:
    // the ring reads on white paper, a mid tone and dark artwork alike.
    QPainterPath grey;
    grey.addEllipse(c, outer, outer);
    grey.addEllipse(c, mid, mid); // odd-even: the band between
    p.fillPath(grey, QColor(0x8a, 0x8a, 0x8a));
    // The two halves: above, the colour under the pointer; below, the colour you had.
    const QRectF midBox(c.x() - mid, c.y() - mid, 2 * mid, 2 * mid);
    const QRectF innerBox(c.x() - inner, c.y() - inner, 2 * inner, 2 * inner);
    auto half = [&](qreal start) {
        QPainterPath path;
        path.arcMoveTo(midBox, start);
        path.arcTo(midBox, start, 180.0);
        path.arcTo(innerBox, start + 180.0, -180.0);
        path.closeSubpath();
        return path;
    };
    p.fillPath(half(0.0), m_pickColor);
    p.fillPath(half(180.0), m_pickBefore);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(0, 0, 0, 115), 1.0));
    p.drawEllipse(c, outer, outer);
    p.setPen(QPen(QColor(0, 0, 0, 77), 1.0));
    p.drawEllipse(c, mid, mid);
    p.drawEllipse(c, inner, inner);
    // The user's dropper at the centre, its tip on the point: always the black one with its
    // thin white outline, as the pointer (D-3, 2026-11-14).
    p.drawPixmap(QPointF(c.x() - 3.0, c.y() - 17.0), outlinedDropper(devicePixelRatioF()));
    p.restore();
}

// Commit of a floating PASTE (click-away / Enter / tool switch).
void DrawingCanvas::commitFloating()
{
    if (!m_floatActive || !m_floatFromPaste)
        return;
    m_floatActive = false;
    m_floatDragging = false;
    Layer *layer = editableActiveLayer();
    const QPointF target = m_floatPos + m_floatDelta;
    const QPoint aligned(qRound(target.x()), qRound(target.y()));
    const QRect landing(aligned, m_floatImg.size());
    if (layer && keepsArt(*layer) && m_undoStack && !layer->image.rect().contains(landing)) {
        // A paste is no longer stopped at the stage's edge (batch B1): what lands
        // past it is kept, as a move's is.
        const QImage before = layer->image;
        const KeptLanding landed = landKeptArt(*layer, landing, [&](QPainter &p) {
            p.drawImage(aligned, m_floatImg);
        });
        const QRect region = diffRegion(before, landed.image);
        const layertiles::TilesPtr tilesBefore = layer->tiles;
        layer->image = landed.image;
        layer->tiles = landed.tiles;
        layer->tilesOf = landed.image.cacheKey();
        layer->stageRect = QRect(-m_panel->frameAt(), landed.image.size()); // as commitTransform
        auto *command = new DrawingCommand(this, m_panel, layer->id, region,
                                           region.isEmpty() ? QImage() : before.copy(region),
                                           region.isEmpty() ? QImage() : landed.image.copy(region),
                                           QStringLiteral("Paste"));
        command->setTiles(tilesBefore, landed.tiles);
        m_undoStack->push(command);
        invalidateComposite();
        emit contentChanged();
        if (landed.limited)
            emit keptArtLimitReached();
    } else if (layer) {
        beginLayerEdit();
        QPainter p(&layer->image);
        p.drawImage(aligned, m_floatImg); // limited only by the canvas bounds
        p.end();
        finalizeLayerEdit(QStringLiteral("Paste"));
        emit contentChanged();
    }
    m_floatDelta = QPointF();
    m_floatImg = QImage();
    updateAntsTimer();
    update();
}

void DrawingCanvas::cancelFloatingPaste()
{
    if (!m_floatActive || !m_floatFromPaste)
        return;
    m_floatActive = false; // display-only: discarding leaves no artifacts
    m_floatDragging = false;
    m_floatDelta = QPointF();
    m_floatImg = QImage();
    updateAntsTimer();
    update();
}

// --- Non-destructive transform box (Move tool) ------------------------------

namespace {
// Rotate a vector by `deg` degrees (no translation).
inline QPointF rotVec(qreal deg, const QPointF &v)
{
    return QTransform().rotate(deg).map(v);
}
constexpr qreal kMinBox = 4.0; // smallest box extent, canvas px (avoids collapse)
} // namespace

// ACTIVATING Move with a selection: lift the masked pixels into the pristine
// transform buffer, snapshot the whole layer, clear the source once so the
// preview shows the art lifted out, and initialise an axis-aligned box.
// --- Thin-plate-spline warp ---------------------------------------------
// Fit f(src) = affine(src) + sum wi * phi(|src - srci|), phi(r) = r^2 ln r,
// interpolating every control point's destination. The TPS is the smoothest
// (minimum bending energy) interpolant, so warped line art stays smooth and
// continuous — no per-triangle faceting. One (N+3)x(N+3) solve per mesh
// change (N is small), Gaussian elimination with partial pivoting.
void DrawingCanvas::solveWarpTps()
{
    const int n = m_warp.size();
    m_tpsValid = false;
    if (n < 3)
        return;
    const int m = n + 3;
    auto phi = [](qreal r2) { return r2 > 1e-12 ? 0.5 * r2 * std::log(r2) : 0.0; };
    // Augmented matrix [A | bx by], A = [K+lambda*I, P; P^T, 0].
    QVector<qreal> M(m * (m + 2), 0.0);
    auto at = [&](int r, int c) -> qreal & { return M[r * (m + 2) + c]; };
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            const QPointF d = m_warp.at(i).src - m_warp.at(j).src;
            at(i, j) = phi(d.x() * d.x() + d.y() * d.y());
        }
        at(i, i) += 1e-4; // tiny regularisation for numerical safety
        at(i, n) = 1.0;
        at(i, n + 1) = m_warp.at(i).src.x();
        at(i, n + 2) = m_warp.at(i).src.y();
        at(n, i) = 1.0;
        at(n + 1, i) = m_warp.at(i).src.x();
        at(n + 2, i) = m_warp.at(i).src.y();
        at(i, m) = m_warp.at(i).dst.x();
        at(i, m + 1) = m_warp.at(i).dst.y();
    }
    // Gaussian elimination, partial pivoting, two RHS columns at once.
    for (int col = 0; col < m; ++col) {
        int piv = col;
        for (int r = col + 1; r < m; ++r)
            if (qAbs(at(r, col)) > qAbs(at(piv, col)))
                piv = r;
        if (qAbs(at(piv, col)) < 1e-12)
            return; // singular (duplicate sources): keep the last valid fit
        if (piv != col)
            for (int c = 0; c < m + 2; ++c)
                std::swap(at(piv, c), at(col, c));
        for (int r = 0; r < m; ++r) {
            if (r == col)
                continue;
            const qreal f = at(r, col) / at(col, col);
            if (f == 0.0)
                continue;
            for (int c = col; c < m + 2; ++c)
                at(r, c) -= f * at(col, c);
        }
    }
    m_tpsX.resize(m);
    m_tpsY.resize(m);
    for (int r = 0; r < m; ++r) {
        m_tpsX[r] = at(r, m) / at(r, r);
        m_tpsY[r] = at(r, m + 1) / at(r, r);
    }
    m_tpsValid = true;
}

// Evaluate the spline: buffer coords -> canvas coords.
QPointF DrawingCanvas::warpMap(const QPointF &src) const
{
    const int n = m_warp.size();
    if (!m_tpsValid || m_tpsX.size() != n + 3)
        return boxTransform().map(src);
    qreal x = m_tpsX.at(n) + m_tpsX.at(n + 1) * src.x() + m_tpsX.at(n + 2) * src.y();
    qreal y = m_tpsY.at(n) + m_tpsY.at(n + 1) * src.x() + m_tpsY.at(n + 2) * src.y();
    for (int i = 0; i < n; ++i) {
        const QPointF d = src - m_warp.at(i).src;
        const qreal r2 = d.x() * d.x() + d.y() * d.y();
        const qreal k = r2 > 1e-12 ? 0.5 * r2 * std::log(r2) : 0.0;
        x += m_tpsX.at(i) * k;
        y += m_tpsY.at(i) * k;
    }
    return QPointF(x, y);
}

// The warp control point under the widget-space cursor, or -1.
int DrawingCanvas::warpPointAt(const QPointF &widgetPos) const
{
    const QTransform toWidget = viewTransform();
    for (int i = 0; i < m_warp.size(); ++i)
        if (QLineF(toWidget.map(m_warp.at(i).dst), widgetPos).length() <= 9.0)
            return i;
    return -1;
}

// Ctrl+click on the mesh: add a control point where clicked. Its SOURCE
// position is found by inverting the warp at the click point (damped
// fixed-point iteration seeded with the inverse quad map), so the new point
// pins the deformed surface exactly where it was clicked.
void DrawingCanvas::addWarpPointAt(const QPointF &widgetPos)
{
    const QPointF c = toCanvasF(widgetPos);
    if (warpPointAt(widgetPos) >= 0)
        return; // over an existing point: that's a remove, not an add
    const QRectF srcRect(0, 0, m_moveSrcRect.width(), m_moveSrcRect.height());
    const QTransform quadInv = boxTransform().inverted();
    QPointF src = quadInv.map(c); // good initial guess (exact when untouched)
    if (m_warpDirty && m_tpsValid) {
        // Newton-lite: step by the residual mapped back through the quad's
        // linear part. Converges fast for the mild-to-moderate warps a mesh
        // like this produces; bail out if it diverges.
        for (int it = 0; it < 12; ++it) {
            const QPointF res = c - warpMap(src);
            if (std::hypot(res.x(), res.y()) < 0.05)
                break;
            const QPointF step = quadInv.map(res + boxTransform().map(QPointF(0, 0)));
            src += 0.7 * step;
            if (!srcRect.adjusted(-200, -200, 200, 200).contains(src))
                break; // diverged: fall back to whatever we have
        }
    }
    src.setX(qBound(0.0, src.x(), srcRect.width()));
    src.setY(qBound(0.0, src.y(), srcRect.height()));
    // Refuse near-duplicates: coincident sources make the TPS singular.
    for (const WarpPt &w : std::as_const(m_warp))
        if (QLineF(w.src, src).length() < 3.0)
            return;
    m_warp.append({src, c});
    m_warpSel = {int(m_warp.size()) - 1}; // the fresh point becomes the selection
    m_warpDirty = true; // it pins the surface at the click: honour it exactly
    solveWarpTps();
    update();
}

// Ctrl+click on a control point (or Delete on a selection): remove it. The
// four SOURCE-corner anchors are protected — they keep the deformation
// anchored over the whole buffer.
void DrawingCanvas::removeWarpPoint(int index)
{
    if (index < 0 || index >= m_warp.size() || m_warp.size() <= 4)
        return;
    const qreal srcW = m_moveSrcRect.width(), srcH = m_moveSrcRect.height();
    const QPointF corners[4] = {{0, 0}, {srcW, 0}, {srcW, srcH}, {0, srcH}};
    for (const QPointF &corner : corners)
        if (QLineF(m_warp.at(index).src, corner).length() < 0.5)
            return; // corner anchor: not removable
    m_warp.removeAt(index);
    // Selection indices shift down past the removed one.
    QSet<int> sel;
    for (int i : std::as_const(m_warpSel))
        if (i != index)
            sel.insert(i > index ? i - 1 : i);
    m_warpSel = sel;
    solveWarpTps();
    update();
}

void DrawingCanvas::beginTransform()
{
    Layer *layer = editableActiveLayer();
    if (!layer || m_selectionPath.isEmpty())
        return;
    // The box around the layer's whole art (no selection made) may reach past the
    // stage, where its kept art is (batch B1); a selection the artist made is the
    // stage's, as before.
    const QRect selected = m_selectionPath.boundingRect().toAlignedRect();
    const QRect r = m_xformAutoSel && keepsArt(*layer)
        ? selected.intersected(layerArtBounds(*layer))
        : selected.intersected(layer->image.rect());
    if (r.isEmpty())
        return;
    const bool pastStage = !layer->image.rect().contains(r);

    // Antialiased mask (from the cache): the lift carries a soft coverage
    // falloff, so the committed result has smooth edges, never jagged stairs.
    // (The cache is the stage's: a lift past it is the whole rectangle, which is
    // what the synthesized selection's mask holds inside the stage too.)
    if (pastStage) {
        m_moveMask = QImage(r.size(), QImage::Format_ARGB32_Premultiplied);
        m_moveMask.fill(QColor(255, 255, 255, 255));
    } else {
        m_moveMask = selectionMask(r);
    }
    m_moveSrcRect = r;

    // PRISTINE lifted pixels (never re-transformed)
    m_transformBuf = pastStage ? layerArtImage(*layer, r) : layer->image.copy(r);
    {
        QPainter p(&m_transformBuf);
        p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        p.drawImage(0, 0, m_moveMask);
    }
    m_xformLayerIds = QStringList{layer->id}; // commit resolves by ID
    m_xformBufs = QVector<QImage>{m_transformBuf};
    // Source-subtracted view of the layer, built ONCE for the whole session
    // (layer pixels never change mid-session) — not per repaint.
    QImage hole = layer->image;
    {
        QPainter hp(&hole);
        hp.setCompositionMode(QPainter::CompositionMode_DestinationOut);
        hp.drawImage(r.topLeft(), m_moveMask);
    }
    m_xformHoles = QVector<QImage>{hole};
    // SINGLE SOURCE OF TRUTH: the panel's layer image is NOT touched during
    // the session — thumbnails, saves, and panel switches always read the
    // committed state. The VIEW subtracts the lifted source region and shows
    // the transformed buffer instead (see paintEvent); commit rewrites the
    // layer once; cancel simply drops the session buffers.

    const QRectF rf(r);
    m_quad = QPolygonF({rf.topLeft(), rf.topRight(), rf.bottomRight(), rf.bottomLeft()});
    m_pivot = rf.center();
    m_pivotCustom = false;
    // Warp mesh: seeded as an even lattice over the lifted rect. src is
    // buffer-local; dst is the same lattice in canvas coords (identity warp).
    m_warp.clear();
    for (int j = 0; j < kWarpGrid; ++j)
        for (int i = 0; i < kWarpGrid; ++i) {
            const qreal fx = qreal(i) / (kWarpGrid - 1);
            const qreal fy = qreal(j) / (kWarpGrid - 1);
            m_warp.append({QPointF(rf.width() * fx, rf.height() * fy),
                           QPointF(rf.left() + rf.width() * fx,
                                   rf.top() + rf.height() * fy)});
        }
    solveWarpTps();
    m_warpSel.clear();
    m_warpDirty = false;
    m_xformFlipH = m_xformFlipV = false; // a fresh box is not flipped (batch D)
    m_warpIdx = -1;
    m_warpHoverIdx = -1;
    m_warpMarquee = false;
    m_xformActive = true;
    m_xformMode = XNone;
    setMouseTracking(true); // hover updates the scale/rotate cursor
    updateAntsTimer();
    update();
}

void DrawingCanvas::beginGroupTransform(Layer *group)
{
    if (m_xformActive || !m_panel || !group || !isGroupLayer(*group))
        return;
    QStringList memberIds;
    for (const Layer &member : m_panel->layers)
        if (member.groupId == group->id)
            memberIds.append(member.id);
    beginLayersTransform(memberIds);
}

// Shared lift core: group members or multi-selected rows. Each candidate
// that is visible, unlocked and has artwork lifts into its own pristine
// buffer; ONE box drives them all, and both preview and commit keep every
// layer at its own z-position.
void DrawingCanvas::beginLayersTransform(const QStringList &candidateIds)
{
    if (m_xformActive || !m_panel || candidateIds.isEmpty())
        return;

    // Collect the transformable candidates and the union of their artwork
    // bounds — the ONE box everyone shares.
    QRect r;
    QStringList ids;
    for (const Layer &member : m_panel->layers) {
        if (!candidateIds.contains(member.id) || member.locked
            || isGroupLayer(member)
            || member.type == QLatin1String("background")
            || member.is3D() // its picture is never moved as pixels (round 3B)
            || !m_panel->layerEffectivelyVisible(member))
            continue;
        const QRect art = layerArtBounds(member); // kept art included (batch B1)
        if (art.isEmpty())
            continue;
        r = r.isNull() ? art : r.united(art);
        ids.append(member.id);
    }
    if (ids.isEmpty() || r.isEmpty())
        return;

    // One pristine buffer per member (preview and commit both transform each
    // in place, at its layer's z-position). The composite is kept only as
    // the session's non-null sentinel.
    m_xformLayerIds = ids;
    m_xformBufs.clear();
    QImage composite(r.size(), QImage::Format_ARGB32_Premultiplied);
    composite.fill(Qt::transparent);
    {
        QPainter p(&composite);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        for (const QString &id : ids)
            for (const Layer &member : m_panel->layers)
                if (member.id == id) {
                    const QImage buf = member.image.rect().contains(r) ? member.image.copy(r)
                                                                       : layerArtImage(member, r);
                    m_xformBufs.append(buf);
                    p.setOpacity(qBound(0.0, member.opacity, 1.0));
                    p.drawImage(0, 0, buf);
                }
    }
    m_moveSrcRect = r;
    m_moveMask = QImage(r.size(), QImage::Format_ARGB32_Premultiplied);
    m_moveMask.fill(QColor(255, 255, 255, 255)); // full-rect lift per member
    // Source-subtracted view of every member, built ONCE per session (see
    // beginTransform) — parallel to m_xformBufs.
    m_xformHoles.clear();
    for (const QString &id : ids)
        for (const Layer &member : m_panel->layers)
            if (member.id == id) {
                QImage hole = member.image;
                QPainter hp(&hole);
                hp.setCompositionMode(QPainter::CompositionMode_DestinationOut);
                hp.drawImage(r.topLeft(), m_moveMask);
                hp.end();
                m_xformHoles.append(hole);
            }
    m_transformBuf = composite;
    m_xformAutoSel = false; // no synthesized selection: the box IS the lift

    // Seed the box/pivot/warp exactly like beginTransform().
    const QRectF rf(r);
    m_quad = QPolygonF({rf.topLeft(), rf.topRight(), rf.bottomRight(),
                        rf.bottomLeft()});
    m_pivot = rf.center();
    m_pivotCustom = false;
    m_warp.clear();
    for (int j = 0; j < kWarpGrid; ++j)
        for (int i = 0; i < kWarpGrid; ++i) {
            const qreal fx = qreal(i) / (kWarpGrid - 1);
            const qreal fy = qreal(j) / (kWarpGrid - 1);
            m_warp.append({QPointF(rf.width() * fx, rf.height() * fy),
                           QPointF(rf.left() + rf.width() * fx,
                                   rf.top() + rf.height() * fy)});
        }
    solveWarpTps();
    m_warpSel.clear();
    m_warpDirty = false;
    m_xformFlipH = m_xformFlipV = false; // a fresh box is not flipped (batch D)
    m_warpIdx = -1;
    m_warpHoverIdx = -1;
    m_warpMarquee = false;
    m_xformActive = true;
    m_xformMode = XNone;
    setMouseTracking(true);
    update();
}

// Render the thin-plate-spline warp at professional quality.
//
// Pipeline (identical for the live preview AND the commit, always from the
// PRISTINE buffer):
//   1. The smooth TPS is evaluated on a fine source grid (cellPx source px);
//      each micro-cell is split into two triangles whose mapping is inverted
//      EXACTLY (barycentric), so the deformation is continuous across every
//      shared edge -- no seams, and at this density no visible faceting.
//   2. Every destination pixel is BACKWARD-mapped to source coordinates and
//      the buffer is sampled with premultiplied-alpha BILINEAR interpolation
//      (never point sampling): edges fade cleanly, colours never fringe.
//   3. The whole result is rendered SUPERSAMPLED (kSS x) and downscaled with
//      Qt::SmoothTransformation -- deformed edges come out antialiased with
//      no stair-stepping even under strong deformation.
// The composed image is then drawn ONCE through the painter's transform
// (view transform for the preview, identity for the commit).
void DrawingCanvas::paintWarpedBuffer(QPainter &p, qreal cellPx,
                                      const QImage &overrideBuf) const
{
    const QImage &pristine =
        overrideBuf.isNull() ? m_transformBuf : overrideBuf;
    const qreal srcW = m_moveSrcRect.width();
    const qreal srcH = m_moveSrcRect.height();
    if (srcW <= 0.0 || srcH <= 0.0 || !m_tpsValid || pristine.isNull())
        return;
    // Supersample factor (both preview and commit). 3x, not 2x: where the
    // warp locally COMPRESSES the artwork, a hard source edge's bilinear ramp
    // shrinks below one output pixel, and 2x point sampling can step right
    // over it (aliased binary edges); 3x subsample spacing stays inside the
    // ramp for the compressions a mesh warp produces.
    constexpr int kSS = 3;

    const QImage src =
        pristine.format() == QImage::Format_ARGB32_Premultiplied
            ? pristine
            : pristine.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const int sw = src.width(), sh = src.height();

    // 1. Forward-map the fine source grid through the spline. The domain
    // extends ONE pixel beyond the buffer on every side: the bilinear fade at
    // the artwork boundary needs the outer half of its ramp (source coords
    // just outside the buffer, sampling toward transparent) rasterised too,
    // otherwise edges lose their soft half and read harder than they should.
    const qreal gx0 = -1.0, gy0 = -1.0;
    const qreal gw = srcW + 2.0, gh = srcH + 2.0;
    const int nx = qBound(2, qCeil(gw / cellPx), 256);
    const int ny = qBound(2, qCeil(gh / cellPx), 256);
    QVector<QPointF> node((nx + 1) * (ny + 1));
    QVector<QPointF> snode((nx + 1) * (ny + 1));
    for (int j = 0; j <= ny; ++j)
        for (int i = 0; i <= nx; ++i) {
            const QPointF sp(gx0 + gw * i / nx, gy0 + gh * j / ny);
            snode[j * (nx + 1) + i] = sp;
            node[j * (nx + 1) + i] = warpMap(sp);
        }

    // Occupancy: skip cells whose source region (plus a 1px bilinear margin)
    // is fully transparent. Exact -- built from every buffer pixel.
    QVector<quint8> occupied(nx * ny, 0);
    const qreal cw = gw / nx, ch = gh / ny;
    for (int y = 0; y < sh; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(src.constScanLine(y));
        for (int x = 0; x < sw; ++x) {
            if (qAlpha(line[x]) == 0)
                continue;
            const int ci0 = qBound(0, int((x - 1 - gx0) / cw), nx - 1);
            const int ci1 = qBound(0, int((x + 1 - gx0) / cw), nx - 1);
            const int cj0 = qBound(0, int((y - 1 - gy0) / ch), ny - 1);
            const int cj1 = qBound(0, int((y + 1 - gy0) / ch), ny - 1);
            for (int cj = cj0; cj <= cj1; ++cj)
                for (int ci = ci0; ci <= ci1; ++ci)
                    occupied[cj * nx + ci] = 1;
        }
    }

    // Destination bounds (canvas coords), padded for the AA rim and capped so
    // a wildly-dragged point cannot allocate an absurd buffer.
    // (Manual min/max: QRectF's union operator IGNORES empty rects, and a
    // zero-size QRectF around a point is empty — uniting those collapses the
    // bounds to a single node.)
    qreal minX = node.first().x(), maxX = minX;
    qreal minY = node.first().y(), maxY = minY;
    for (const QPointF &d : node) {
        minX = qMin(minX, d.x());
        maxX = qMax(maxX, d.x());
        minY = qMin(minY, d.y());
        maxY = qMax(maxY, d.y());
    }
    QRectF bboxF(QPointF(minX, minY), QPointF(maxX, maxY));
    bboxF.adjust(-2, -2, 2, 2);
    // (4096 px around the stage, was 256: a warp may land past the stage now, where
    // its art is kept - batch B1. The size check below still refuses a blow-up.)
    bboxF = bboxF.intersected(QRectF(-4096, -4096, canvasSize().width() + 8192,
                                     canvasSize().height() + 8192));
    const QRect bbox = bboxF.toAlignedRect();
    if (bbox.isEmpty())
        return;
    const int W = bbox.width() * kSS, H = bbox.height() * kSS;
    if (qint64(W) * H > qint64(24) * 1024 * 1024)
        return; // degenerate spline blow-up: refuse rather than stall

    QImage out(W, H, QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    QRgb *outBits = reinterpret_cast<QRgb *>(out.bits());
    const int outStride = out.bytesPerLine() / 4;

    // Premultiplied bilinear tap; transparent outside the buffer, so the
    // artwork boundary fades over one source pixel (clean AA, no fringing).
    auto sample = [&](qreal sx, qreal sy) -> QRgb {
        const int x0 = qFloor(sx), y0 = qFloor(sy);
        const qreal fx = sx - x0, fy = sy - y0;
        auto tap = [&](int tx, int ty) -> QRgb {
            if (tx < 0 || ty < 0 || tx >= sw || ty >= sh)
                return 0;
            return reinterpret_cast<const QRgb *>(src.constScanLine(ty))[tx];
        };
        const QRgb c00 = tap(x0, y0), c10 = tap(x0 + 1, y0);
        const QRgb c01 = tap(x0, y0 + 1), c11 = tap(x0 + 1, y0 + 1);
        auto lerpC = [&](int shift) {
            const qreal t0 = ((c00 >> shift) & 0xff) * (1 - fx)
                           + ((c10 >> shift) & 0xff) * fx;
            const qreal t1 = ((c01 >> shift) & 0xff) * (1 - fx)
                           + ((c11 >> shift) & 0xff) * fx;
            return uint(qBound(0.0, t0 * (1 - fy) + t1 * fy + 0.5, 255.0));
        };
        return (lerpC(24) << 24) | (lerpC(16) << 16) | (lerpC(8) << 8) | lerpC(0);
    };

    // 2. Rasterise each micro-triangle: destination pixels are backward-
    // mapped with the exact barycentric inverse and bilinearly sampled.
    auto rasterTri = [&](const QPointF &sa, const QPointF &sb, const QPointF &sc,
                         QPointF da, QPointF db, QPointF dc) {
        // Into supersampled offscreen pixel coords.
        auto toSS = [&](QPointF d) {
            return QPointF((d.x() - bbox.left()) * kSS, (d.y() - bbox.top()) * kSS);
        };
        da = toSS(da); db = toSS(db); dc = toSS(dc);
        const qreal det = (db.x() - da.x()) * (dc.y() - da.y())
                        - (db.y() - da.y()) * (dc.x() - da.x());
        if (qAbs(det) < 1e-12)
            return;
        const qreal inv = 1.0 / det;
        const int minX = qBound(0, qFloor(qMin(da.x(), qMin(db.x(), dc.x()))), W - 1);
        const int maxX = qBound(0, qCeil(qMax(da.x(), qMax(db.x(), dc.x()))), W - 1);
        const int minY = qBound(0, qFloor(qMin(da.y(), qMin(db.y(), dc.y()))), H - 1);
        const int maxY = qBound(0, qCeil(qMax(da.y(), qMax(db.y(), dc.y()))), H - 1);
        for (int y = minY; y <= maxY; ++y) {
            QRgb *row = outBits + y * outStride;
            const qreal py = y + 0.5;
            for (int x = minX; x <= maxX; ++x) {
                const qreal px = x + 0.5;
                const qreal w1 = ((px - da.x()) * (dc.y() - da.y())
                                - (py - da.y()) * (dc.x() - da.x())) * inv;
                if (w1 < -1e-6 || w1 > 1.0 + 1e-6)
                    continue;
                const qreal w2 = ((db.x() - da.x()) * (py - da.y())
                                - (db.y() - da.y()) * (px - da.x())) * inv;
                if (w2 < -1e-6 || w1 + w2 > 1.0 + 1e-6)
                    continue;
                const qreal sx = sa.x() + w1 * (sb.x() - sa.x()) + w2 * (sc.x() - sa.x());
                const qreal sy = sa.y() + w1 * (sb.y() - sa.y()) + w2 * (sc.y() - sa.y());
                // Sample at the SUPERSAMPLED position: src coords are in
                // buffer space already (grid is in source pixels).
                const QRgb v = sample(sx - 0.5, sy - 0.5);
                if (v != 0)
                    row[x] = v; // shared-edge overlap rewrites identical values
            }
        }
    };

    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            if (!occupied.at(j * nx + i))
                continue;
            const int i00 = j * (nx + 1) + i, i10 = i00 + 1;
            const int i01 = i00 + (nx + 1), i11 = i01 + 1;
            rasterTri(snode.at(i00), snode.at(i10), snode.at(i11),
                      node.at(i00), node.at(i10), node.at(i11));
            rasterTri(snode.at(i00), snode.at(i11), snode.at(i01),
                      node.at(i00), node.at(i11), node.at(i01));
        }

    // 3. Smooth downscale (premultiplied-correct), then ONE draw through
    // the painter's transform with high-quality hints.
    const QImage finalImg = out.scaled(bbox.width(), bbox.height(),
                                       Qt::IgnoreAspectRatio,
                                       Qt::SmoothTransformation);
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.drawImage(bbox.topLeft(), finalImg);
    p.restore();
}

// Average luminance (0..255) of what the user SEES behind a canvas point:
// white paper + the visible layers + the live transform preview. Drives the
// pivot marker's adaptive colour (white over dark art, black over light).
qreal DrawingCanvas::luminanceBehind(const QPointF &canvasPt) const
{
    constexpr int R = 7; // half-extent of the sampled square, canvas px
    QImage img(2 * R, 2 * R, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white); // the paper
    QPainter p(&img);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.translate(R - canvasPt.x(), R - canvasPt.y());
    if (m_panel) {
        for (const Layer &layer : m_panel->layers) {
            if (!layer.visible || layer.image.isNull() || layer.opacity <= 0.0)
                continue;
            p.setOpacity(qBound(0.0, layer.opacity, 1.0));
            if (m_xformActive && !m_transformBuf.isNull()
                && &layer == m_panel->activeLayer()) {
                QImage temp = layer.image; // hide the lifted region, as the view does
                QPainter tp(&temp);
                tp.setCompositionMode(QPainter::CompositionMode_DestinationOut);
                tp.drawImage(m_moveSrcRect.topLeft(), m_moveMask);
                tp.end();
                p.drawImage(0, 0, temp);
                continue;
            }
            p.drawImage(0, 0, layer.image);
        }
    }
    p.setOpacity(1.0);
    if (m_xformActive && !m_transformBuf.isNull()) {
        if (m_warpDirty) {
            paintWarpedBuffer(p, 4.0);
        } else {
            p.save();
            p.setTransform(boxTransform(), true);
            p.drawImage(0, 0, m_transformBuf);
            p.restore();
        }
    }
    p.end();
    qreal sum = 0.0;
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x) {
            const QRgb px = img.pixel(x, y);
            sum += 0.299 * qRed(px) + 0.587 * qGreen(px) + 0.114 * qBlue(px);
        }
    return sum / (img.width() * img.height());
}

// The rotate/scale origin: the user-placed pivot (Pivot Point mode), or the
// quad centre until one is set.
QPointF DrawingCanvas::pivotPoint() const
{
    if (m_pivotCustom)
        return m_pivot;
    return (m_quad.value(0) + m_quad.value(1) + m_quad.value(2) + m_quad.value(3)) / 4.0;
}

// Maps the pristine buffer (0..srcW, 0..srcH) onto the current quad in CANVAS
// coordinates — always from the ORIGINAL buffer. quadToQuad yields an affine
// transform for move/scale/rotate/skew quads and a projective one for
// distort/perspective; QPainter renders both (TxProject) with smooth filtering.
QTransform DrawingCanvas::boxTransform() const
{
    const qreal srcW = m_moveSrcRect.width();
    const qreal srcH = m_moveSrcRect.height();
    const QPolygonF src({QPointF(0, 0), QPointF(srcW, 0),
                         QPointF(srcW, srcH), QPointF(0, srcH)});
    QTransform t;
    if (m_quad.size() == 4 && srcW > 0.0 && srcH > 0.0
        && QTransform::quadToQuad(src, m_quad, t))
        return t;
    return QTransform(); // degenerate quad: identity (drags reject these)
}

// The 8 handle points (4 corners + 4 edge midpoints) in canvas coordinates,
// ordered TL, TR, BR, BL, T, R, B, L.
QVector<QPointF> DrawingCanvas::boxHandlesCanvas() const
{
    const QPointF tl = m_quad.value(0), tr = m_quad.value(1);
    const QPointF br = m_quad.value(2), bl = m_quad.value(3);
    return {tl, tr, br, bl,
            (tl + tr) / 2.0, (tr + br) / 2.0, (br + bl) / 2.0, (bl + tl) / 2.0};
}

// Which part of the box the widget-space point is over. Handles/rotation zones
// use constant SCREEN tolerances so they stay grabbable at any zoom.
DrawingCanvas::XformMode DrawingCanvas::hitTestBox(const QPointF &widgetPos) const
{
    if (!m_xformActive)
        return XNone;
    const QTransform toWidget = viewTransform(); // canvas -> widget (rotate/flip aware)

    // Warp mode: only the mesh control points are live handles (no
    // scale/rotate; empty-area presses start a marquee — see mousePress).
    if (m_xformUiMode == XformWarp) {
        const int hit = warpPointAt(widgetPos);
        if (hit >= 0) {
            m_warpIdx = hit;
            return XWarpPt;
        }
        return XNone;
    }

    // Pivot marker first (Pivot Point mode): it sits inside the body, so it
    // must win over the move hit.
    if (m_xformUiMode == XformPivot
        && QLineF(toWidget.map(pivotPoint()), widgetPos).length() <= 10.0)
        return XPivot;

    const QVector<QPointF> handles = boxHandlesCanvas();
    const XformMode order[8] = {XScaleTL, XScaleTR, XScaleBR, XScaleBL,
                                XScaleT, XScaleR, XScaleB, XScaleL};
    const qreal handleTol = 8.0;  // px
    const qreal rotateTol = 22.0; // px, just outside the corners

    // Handles first (corners take priority over edges via ordering).
    for (int i = 0; i < 8; ++i) {
        const QPointF w = toWidget.map(handles.at(i));
        if (QLineF(w, widgetPos).length() <= handleTol)
            return order[i];
    }
    // Inside the box body -> move.
    QPolygonF poly;
    for (int i = 0; i < 4; ++i)
        poly << toWidget.map(handles.at(i));
    if (poly.containsPoint(widgetPos, Qt::OddEvenFill))
        return XMove;
    // Just outside a corner -> rotate. Remember WHICH corner so the cursor
    // can bend around it (handles 0..3 are TL, TR, BR, BL).
    for (int i = 0; i < 4; ++i) {
        const QPointF w = toWidget.map(handles.at(i));
        if (QLineF(w, widgetPos).length() <= rotateTol) {
            m_rotateCorner = i;
            return XRotate;
        }
    }
    return XNone;
}

// Recompute the quad from the press-time snapshot (never from the running
// result) for the active handle, honouring the Move Modifier mode. Matches
// the familiar Photoshop/Krita free-transform interactions:
//   Default      corner/edge scale, body move, outside-corner rotate
//   Pivot Point  rotate/scale about the user-placed pivot marker
//   Skew         side handles shear along their edge; corners still scale
//   Distort      corners drag freely; side handles carry their whole edge
//   Perspective  corner drags converge symmetrically (projective trapezoid)
// proportional (Shift) keeps the aspect ratio while corner-scaling.
void DrawingCanvas::applyXformDrag(const QPointF &canvasPos, bool proportional)
{
    const QPointF delta = canvasPos - m_dragStartCanvas;
    // Warp-point drags never touch the quad, so they must not depend on the
    // quad snapshot guard below (a warp drag can be the FIRST interaction).
    if (m_xformMode == XWarpPt) {
        if (m_warp0.size() == m_warp.size()) {
            for (int idx : std::as_const(m_warpSel))
                if (idx >= 0 && idx < m_warp.size())
                    m_warp[idx].dst = m_warp0.at(idx).dst + delta;
            m_warpDirty = true;
            solveWarpTps();
        }
        update();
        return;
    }
    if (m_quad0.size() != 4)
        return;

    // Local frame of the press-time quad: x along its top edge, y along its
    // left edge (unit vectors). Falls back to the world axes when degenerate.
    QPointF ux = m_quad0.at(1) - m_quad0.at(0);
    QPointF uy = m_quad0.at(3) - m_quad0.at(0);
    const qreal lx = std::hypot(ux.x(), ux.y());
    const qreal ly = std::hypot(uy.x(), uy.y());
    ux = lx > 1e-6 ? ux / lx : QPointF(1, 0);
    uy = ly > 1e-6 ? uy / ly : QPointF(0, 1);
    const QTransform B(ux.x(), ux.y(), uy.x(), uy.y(), 0.0, 0.0); // local -> canvas
    const QTransform Binv = B.inverted();

    // Handle description: index of the dragged corner (-1 = edge), the two
    // corners of a dragged edge, and the axis freedoms for scaling.
    int corner = -1, e0 = -1, e1 = -1;
    qreal hx = 0, hy = 0; // scale freedoms (sign = which side of the anchor)
    switch (m_xformMode) {
    case XScaleTL: corner = 0; hx = -1; hy = -1; break;
    case XScaleTR: corner = 1; hx = 1;  hy = -1; break;
    case XScaleBR: corner = 2; hx = 1;  hy = 1;  break;
    case XScaleBL: corner = 3; hx = -1; hy = 1;  break;
    case XScaleT:  e0 = 0; e1 = 1; hy = -1; break;
    case XScaleR:  e0 = 1; e1 = 2; hx = 1;  break;
    case XScaleB:  e0 = 2; e1 = 3; hy = 1;  break;
    case XScaleL:  e0 = 3; e1 = 0; hx = -1; break;
    default: break;
    }

    QPolygonF quad = m_quad0;
    switch (m_xformMode) {
    case XMove:
        quad.translate(delta);
        if (m_pivotCustom)
            m_pivot = m_pivot0 + delta; // the pivot rides with the box
        break;
    case XPivot:
        m_pivot = m_pivot0 + delta;
        m_pivotCustom = true;
        update();
        return; // pivot only — the quad is untouched
    case XRotate: {
        const qreal now = std::atan2(canvasPos.y() - m_pivot0.y(),
                                     canvasPos.x() - m_pivot0.x());
        const qreal deltaDeg = (now - m_rotStart0) * 180.0 / M_PI;
        for (int i = 0; i < 4; ++i)
            quad[i] = m_pivot0 + rotVec(deltaDeg, m_quad0.at(i) - m_pivot0);
        break;
    }
    default: {
        if (m_xformUiMode == XformDistort) {
            // Free quad: the corner (or the whole edge) follows the cursor.
            if (corner >= 0) {
                quad[corner] = m_quad0.at(corner) + delta;
            } else {
                quad[e0] = m_quad0.at(e0) + delta;
                quad[e1] = m_quad0.at(e1) + delta;
            }
            break;
        }
        if (m_xformUiMode == XformSkew && corner < 0) {
            // Shear: the edge slides along its own direction only (the
            // perpendicular component is discarded), opposite edge fixed.
            const QPointF d = Binv.map(delta);
            const QPointF slide = (e0 == 0 || e0 == 2) // T/B edges slide on x
                ? B.map(QPointF(d.x(), 0))
                : B.map(QPointF(0, d.y()));            // L/R edges slide on y
            quad[e0] = m_quad0.at(e0) + slide;
            quad[e1] = m_quad0.at(e1) + slide;
            break;
        }
        if (m_xformUiMode == XformPerspective && corner >= 0) {
            // Projective convergence: the dragged corner follows the cursor;
            // the neighbour on the same horizontal edge mirrors the x motion,
            // the neighbour on the same vertical edge mirrors the y motion
            // (classic Photoshop trapezoid / vanishing-point behaviour).
            static const int hNbr[4] = {1, 0, 3, 2}; // TL<->TR, BR<->BL
            static const int vNbr[4] = {3, 2, 1, 0}; // TL<->BL, TR<->BR
            const QPointF d = Binv.map(delta);
            quad[corner] = m_quad0.at(corner) + delta;
            quad[hNbr[corner]] = m_quad0.at(hNbr[corner]) - B.map(QPointF(d.x(), 0));
            quad[vNbr[corner]] = m_quad0.at(vNbr[corner]) - B.map(QPointF(0, d.y()));
            break;
        }
        // Scale (Default/Pivot modes; also Skew corners and Perspective
        // edges). Anchor = the user pivot when placed, else the opposite
        // handle. Factors are measured in the local frame; no flips (matches
        // the old box), floor keeps the box from collapsing.
        const QVector<QPointF> h0s = [this] {
            const QPointF tl = m_quad0.at(0), tr = m_quad0.at(1);
            const QPointF br = m_quad0.at(2), bl = m_quad0.at(3);
            return QVector<QPointF>{tl, tr, br, bl, (tl + tr) / 2.0,
                                    (tr + br) / 2.0, (br + bl) / 2.0, (bl + tl) / 2.0};
        }();
        int hIdx;
        switch (m_xformMode) {
        case XScaleTL: hIdx = 0; break;
        case XScaleTR: hIdx = 1; break;
        case XScaleBR: hIdx = 2; break;
        case XScaleBL: hIdx = 3; break;
        case XScaleT:  hIdx = 4; break;
        case XScaleR:  hIdx = 5; break;
        case XScaleB:  hIdx = 6; break;
        case XScaleL:  hIdx = 7; break;
        default: return;
        }
        // Opposite corner for a corner handle, opposite edge-mid for an edge.
        const QPointF anchorPt = m_pivotCustom
            ? m_pivot0
            : (hIdx < 4 ? h0s.at((hIdx + 2) % 4) : h0s.at(4 + ((hIdx - 4) + 2) % 4));
        const QPointF hLocal = Binv.map(h0s.at(hIdx) - anchorPt);
        const QPointF cLocal = Binv.map(canvasPos - anchorPt);
        qreal sx = 1.0, sy = 1.0;
        if (hx != 0.0 && qAbs(hLocal.x()) > 1e-6)
            sx = qMax(kMinBox / qMax(lx, kMinBox), qAbs(cLocal.x()) / qAbs(hLocal.x()));
        if (hy != 0.0 && qAbs(hLocal.y()) > 1e-6)
            sy = qMax(kMinBox / qMax(ly, kMinBox), qAbs(cLocal.y()) / qAbs(hLocal.y()));
        if (proportional && hx != 0.0 && hy != 0.0)
            sx = sy = qMax(sx, sy);
        for (int i = 0; i < 4; ++i) {
            const QPointF l = Binv.map(m_quad0.at(i) - anchorPt);
            quad[i] = anchorPt + B.map(QPointF(l.x() * sx, l.y() * sy));
        }
        break;
    }
    }

    // Accept only sane quads: convex, consistent winding, and above the
    // minimum area — quadToQuad needs this, and it stops the box from being
    // dragged inside-out (Photoshop rejects those states the same way).
    auto cross = [](const QPointF &o, const QPointF &a, const QPointF &b) {
        return (a.x() - o.x()) * (b.y() - o.y()) - (a.y() - o.y()) * (b.x() - o.x());
    };
    qreal area2 = 0.0;
    bool convex = true;
    int sign = 0;
    for (int i = 0; i < 4; ++i) {
        const qreal c = cross(quad.at(i), quad.at((i + 1) % 4), quad.at((i + 2) % 4));
        if (c != 0.0) {
            const int s = c > 0.0 ? 1 : -1;
            if (sign == 0)
                sign = s;
            else if (s != sign)
                convex = false;
        }
        area2 += quad.at(i).x() * quad.at((i + 1) % 4).y()
               - quad.at((i + 1) % 4).x() * quad.at(i).y();
    }
    if (convex && qAbs(area2) / 2.0 >= kMinBox * kMinBox) {
        // Carry the warp mesh along with the quad edit: every control point's
        // DESTINATION rides through the same incremental transform, so a warp
        // survives later moves/scales/rotations (and vice versa). Source
        // positions never change, so the triangulation stays valid.
        QTransform inc;
        if (m_warp0.size() == m_warp.size()
            && QTransform::quadToQuad(m_quad0, quad, inc)) {
            for (int i = 0; i < m_warp.size(); ++i)
                m_warp[i].dst = inc.map(m_warp0.at(i).dst);
        }
        m_quad = quad;
        solveWarpTps(); // the spline follows the frame
    }
    update();
}

void DrawingCanvas::updateXformCursor(XformMode mode)
{
    switch (mode) {
    case XMove:    setCursor(Qt::SizeAllCursor); break;
    case XPivot:   setCursor(Qt::SizeAllCursor); break; // draggable pivot marker
    case XWarpPt:  setCursor(Qt::SizeAllCursor); break; // draggable mesh point
    // Just outside a corner: the curved arrow bent round where that corner sits on screen (hand test UT2).
    case XRotate:  setCursor(xformTurnCursor(m_rotateCorner & 3)); break;
    // A corner: its two-headed arrow along its diagonal as it sits on screen (round UT2, the user's answer 3;
    // hand test UT2: Windows' nearest of its four, so a corner of a box turned 45 degrees has the up-and-down
    // or the across arrow).
    case XScaleTL: setCursor(xformCornerCursor(0)); break;
    case XScaleTR: setCursor(xformCornerCursor(1)); break;
    case XScaleBR: setCursor(xformCornerCursor(2)); break;
    case XScaleBL: setCursor(xformCornerCursor(3)); break;
    // A side: the arrow across it as it sits on screen; Skew slides it along itself, the arrow along it (hand test
    // UT2; until then by its name).
    case XScaleT:  setCursor(xformSideCursor(0)); break;
    case XScaleR:  setCursor(xformSideCursor(1)); break;
    case XScaleB:  setCursor(xformSideCursor(2)); break;
    case XScaleL:  setCursor(xformSideCursor(3)); break;
    default:       setCursor(toolCursor()); break;
    }
}

// Bake the transformed buffer into the layer ONCE (start from the pristine
// backup, clear the source, paste the transformed buffer — or the warped
// mesh — clipped only by the canvas). Exactly one undo entry = the pristine
// pre-transform layer. relift: while the Move tool remains active the box
// does not vanish — it resets to a fresh default axis-aligned box around the
// committed artwork (Photoshop behaviour).
// FLIP H / V (batch D; the user's D-2): part of the open box - the PRISTINE lifted pixels
// (m_transformBuf, and each member's own in m_xformBufs) are mirrored inside the box, so its
// outline, handles, warp mesh and pivot stay where they are and the view shows it at once.
// Enter lands it with the rest (commitTransform reads the buffers); Esc takes it back with the
// rest (cancel drops them; the layers were never touched).
bool DrawingCanvas::flipTransform(bool horizontal)
{
    if (!canFlipTransform())
        return false;
    const Qt::Orientations way = horizontal ? Qt::Horizontal : Qt::Vertical;
    m_transformBuf = m_transformBuf.flipped(way);
    for (QImage &buffer : m_xformBufs)
        buffer = buffer.flipped(way);
    if (horizontal)
        m_xformFlipH = !m_xformFlipH;
    else
        m_xformFlipV = !m_xformFlipV;
    update();
    return true;
}

void DrawingCanvas::commitTransform(bool relift)
{
    if (!m_xformActive)
        return;
    const QRectF lifted(m_moveSrcRect);
    const bool untouched = !m_warpDirty && !m_xformFlipH && !m_xformFlipV
        && m_quad == QPolygonF({lifted.topLeft(), lifted.topRight(), lifted.bottomRight(), lifted.bottomLeft()});
    m_xformActive = false;
    m_xformMode = XNone;
    setMouseTracking(false);

    // Commit resolves each lifted layer BY ID (captured at lift time): a
    // selection/stack change mid-session can never paste the result into a
    // different layer — the classic "scale created a duplicate" bug. Group
    // sessions transform every member buffer with the same box and write
    // each back into its own layer; the whole commit is ONE undo entry
    // (a macro when several members took part).
    if (!m_xformLayerIds.isEmpty() && !m_transformBuf.isNull() && m_panel
        && m_undoStack) {
        // Bake every member FIRST, keeping only the layers whose pixels
        // actually changed. The macro opens ONLY when something real gets
        // pushed: an untouched session (e.g. the identity box a relift
        // leaves up) must contribute ZERO history entries — an empty macro
        // (or an AA-rounding micro-diff) on the stack made Ctrl+Z after an
        // Enter commit "undo" nothing instead of the transform itself.
        struct Baked
        {
            Layer *layer;
            QImage before;
            QImage result;
            QRect region;
            bool withTiles = false; // kept art past the stage (batch B1)
            layertiles::TilesPtr tilesBefore, tilesAfter;
        };
        QVector<Baked> baked;
        bool limited = false;
        for (int k = 0; k < m_xformLayerIds.size(); ++k) {
            Layer *layer = nullptr;
            for (Layer &candidate : m_panel->layers)
                if (candidate.id == m_xformLayerIds.at(k)) {
                    layer = &candidate;
                    break;
                }
            if (!layer || layer->locked || k >= m_xformBufs.size())
                continue; // deleted/locked mid-session: skip safely

            const QImage before = layer->image;
            // KEPT ART (batch B1): a lift or a landing past the stage keeps what is
            // past it, in the layer's tiles. An untouched box changes nothing.
            const QRect lands = landedBounds(m_xformBufs.at(k));
            if (keepsArt(*layer) && !layer->image.rect().contains(m_moveSrcRect.united(lands))) {
                if (untouched)
                    continue;
                const QImage &buffer = m_xformBufs.at(k);
                const KeptLanding landed = landKeptArt(*layer, lands, [&](QPainter &p) {
                    p.save();
                    p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
                    p.drawImage(m_moveSrcRect.topLeft(), m_moveMask); // clear source
                    p.restore();
                    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
                    p.setRenderHint(QPainter::Antialiasing, true);
                    if (m_warpDirty) {
                        paintWarpedBuffer(p, 4.0, buffer);
                    } else {
                        p.setTransform(boxTransform(), true); // buffer -> canvas
                        p.drawImage(0, 0, buffer);
                    }
                }, m_moveSrcRect);
                limited = limited || landed.limited;
                Baked b{layer, before, landed.image, diffRegion(before, landed.image)};
                b.withTiles = true;
                b.tilesBefore = layer->tiles;
                b.tilesAfter = landed.tiles;
                baked.append(b);
                continue;
            }
            QImage result = layer->image;
            {
                QPainter c(&result);
                c.setCompositionMode(QPainter::CompositionMode_DestinationOut);
                c.drawImage(m_moveSrcRect.topLeft(), m_moveMask); // clear source
            }
            {
                QPainter p(&result); // paste the transformed buffer
                p.setRenderHint(QPainter::SmoothPixmapTransform, true);
                p.setRenderHint(QPainter::Antialiasing, true);
                if (m_warpDirty) {
                    // This member's own pristine buffer through the mesh —
                    // same path+params as the preview.
                    paintWarpedBuffer(p, 4.0, m_xformBufs.at(k));
                } else {
                    p.setTransform(boxTransform()); // buffer -> canvas
                    p.drawImage(0, 0, m_xformBufs.at(k));
                }
            }
            const QRect region = diffRegion(before, result);
            if (region.isEmpty())
                continue; // unchanged: keep the EXACT pixels, no command
            baked.append({layer, before, result, region});
        }
        // One Enter commit = exactly ONE undo entry covering every affected
        // layer: a single command alone, several under one macro. Only
        // pixels are rewritten — visibility, opacity, lock, and stacking
        // order are untouched by a transform, so undo restores each layer
        // exactly as it was.
        const bool macro = baked.size() > 1;
        if (macro)
            m_undoStack->beginMacro(QStringLiteral("Transform Group"));
        for (const Baked &b : baked) {
            b.layer->image = b.result; // IN PLACE: no new layer, no merging
            if (!b.withTiles) {
                m_undoStack->push(new DrawingCommand(
                    this, m_panel, b.layer->id, b.region, b.before.copy(b.region),
                    b.result.copy(b.region), QStringLiteral("Transform")));
                continue;
            }
            b.layer->tiles = b.tilesAfter; // they say what the image says, and more
            b.layer->tilesOf = b.result.cacheKey();
            // Where the tiles' stage lies, set with them: a layer made in this
            // session has none until a fold, and at rest it is read there.
            b.layer->stageRect = QRect(-m_panel->frameAt(), b.result.size());
            auto *command = new DrawingCommand(
                this, m_panel, b.layer->id, b.region,
                b.region.isEmpty() ? QImage() : b.before.copy(b.region),
                b.region.isEmpty() ? QImage() : b.result.copy(b.region), QStringLiteral("Transform"));
            command->setTiles(b.tilesBefore, b.tilesAfter);
            m_undoStack->push(command);
        }
        if (macro)
            m_undoStack->endMacro();
        if (!baked.isEmpty()) {
            invalidateComposite(); // non-active members may sit in the caches
            emit contentChanged();
        }
        if (limited)
            emit keptArtLimitReached();
    }

    m_transformBuf = QImage();
    m_xformLayerIds.clear();
    m_xformBufs.clear();
    m_xformHoles.clear();
    m_layerBackup = QImage();
    m_moveMask = QImage();
    m_warpDirty = false;
    m_xformFlipH = m_xformFlipV = false;
    m_warpSel.clear();
    m_warpMarquee = false;
    m_warpHoverIdx = -1;
    m_tpsValid = false;
    m_xformAutoSel = false;
    clearSelection(); // the committed pixels are no longer "selected"
    setCursor(toolCursor());

    // Committing a Warp returns to the DEFAULT move/scale/rotate box (the
    // other modes already read as the default box after commit since they
    // share its handles); the Move Modifier toolbar unchecks via the signal.
    if (m_xformUiMode == XformWarp) {
        m_xformUiMode = XformDefault;
        emit xformUiModeReset();
    }

    // Photoshop-style persistence: the box resets to a fresh axis-aligned
    // default around the committed artwork (or the whole group) and stays up
    // while Move is active.
    if (relift && m_tool == Move)
        liftDefaultTransformBox();
}

void DrawingCanvas::cancelTransform(bool relift)
{
    if (!m_xformActive)
        return;
    m_xformActive = false;
    m_xformMode = XNone;
    setMouseTracking(false);

    // The model was never altered during the session: cancelling only drops
    // the session buffers, and the intact committed layer shows again.
    m_transformBuf = QImage();
    m_xformLayerIds.clear();
    m_xformBufs.clear();
    m_xformHoles.clear();
    m_moveMask = QImage();
    m_warpDirty = false;
    m_xformFlipH = m_xformFlipV = false;
    m_warpSel.clear();
    m_warpMarquee = false;
    m_warpHoverIdx = -1;
    m_tpsValid = false;
    if (m_xformAutoSel) { // synthesized whole-artwork selection: drop it too
        m_xformAutoSel = false;
        m_selectionPath = QPainterPath();
    }
    setCursor(toolCursor());

    // Esc while the Move tool stays active: the box resets to the default
    // around the restored artwork instead of disappearing.
    if (relift && m_tool == Move) {
        if (Layer *l = editableActiveLayer()) {
            if (m_selectionPath.isEmpty()) {
                const QRect art = layerArtBounds(*l); // kept art included (batch B1)
                if (!art.isEmpty()) {
                    QPainterPath path;
                    path.addRect(QRectF(art));
                    m_selectionPath = path;
                    m_xformAutoSel = true;
                }
            }
            if (!m_selectionPath.isEmpty())
                beginTransform();
        }
    }

    updateAntsTimer(); // a USER selection outline remains
    update();
    emit contentChanged();
}

void DrawingCanvas::floodFill(const QPoint &seed)
{
    Layer *layerPtr = editableActiveLayer();
    if (!layerPtr)
        return;

    QImage image = layerPtr->image.convertToFormat(QImage::Format_ARGB32);
    if (!image.rect().contains(seed))
        return;
    // With an active selection the fill is confined to the mask: a seed
    // outside it is a no-op, and the result is written back clipped below.
    if (!m_selectionPath.isEmpty() && !m_selectionPath.contains(QPointF(seed)))
        return;

    const QRgb target = image.pixel(seed);
    const QRgb replacement = m_color.rgb() | 0xff000000;
    if (target == replacement)
        return;

    const int w = image.width();
    const int h = image.height();
    QStack<QPoint> stack;
    stack.push(seed);

    while (!stack.isEmpty()) {
        const QPoint p = stack.pop();
        if (image.pixel(p) != target)
            continue;

        int left = p.x();
        while (left > 0 && image.pixel(left - 1, p.y()) == target)
            --left;
        int right = p.x();
        while (right < w - 1 && image.pixel(right + 1, p.y()) == target)
            ++right;

        for (int x = left; x <= right; ++x) {
            image.setPixel(x, p.y(), replacement);
            if (p.y() > 0 && image.pixel(x, p.y() - 1) == target)
                stack.push(QPoint(x, p.y() - 1));
            if (p.y() < h - 1 && image.pixel(x, p.y() + 1) == target)
                stack.push(QPoint(x, p.y() + 1));
        }
    }

    if (m_selectionPath.isEmpty()) {
        layerPtr->image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    } else {
        // Selection active: composite the fill through an ANTIALIASED selection
        // mask so the filled region has smooth edges. (A hard clip path — or a
        // binary mask — leaves jagged 1px stair-stepping at the boundary.)
        const QRect r = m_selectionPath.boundingRect().toAlignedRect().intersected(image.rect());
        if (!r.isEmpty()) {
            // Soft mask from the CACHE: antialiased coverage with a 1px
            // falloff at the selection boundary, rasterised only when the
            // path last changed.
            const QImage mask = selectionMask(r);
            // The flood-filled pixels within the selection bbox, clipped to the
            // soft mask (alpha = mask coverage).
            QImage fill = image.copy(r).convertToFormat(QImage::Format_ARGB32_Premultiplied);
            QPainter fp(&fill);
            fp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            fp.drawImage(0, 0, mask);
            fp.end();
            // Blend it over the layer with smooth (antialiased) edges.
            QPainter p(&layerPtr->image);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            p.drawImage(r.topLeft(), fill);
            p.end();
        }
    }
    update();
}

// --- Brush engine (stamp-based, pressure-aware) -----------------------------

// Repaint only the widget region the stroke actually touched (padded for AA
// and sub-pixel filtering) instead of the whole widget — with a large brush
// the full-widget repaint per input event was a major part of the lag.
void DrawingCanvas::updateBrushRegion(const QRectF &canvasBounds)
{
    if (canvasBounds.isNull())
        return;
    if (m_throughStroke || m_throughHold) { // (through the camera the stroke shows where the card is seen: round 4E2)
        update();
        return;
    }
    const QRectF padded = canvasBounds.adjusted(-2, -2, 2, 2);
    update(viewTransform().mapRect(padded).toAlignedRect()
               .adjusted(-3, -3, 3, 3));
}

void DrawingCanvas::beginBrushStroke(const QPointF &canvasPt, qreal pressure,
                                     qreal tiltX, qreal tiltY, qreal rotation,
                                     quint64 timestamp, quint64 seed,
                                     bool rasterizePreview)
{
    syncRoomGuides(); // (round PG: a room's guides are snapped to while they are shown)
    m_perspective.beginStroke(canvasPt); // snap assist anchors at stroke start
    Layer *layer = editableActiveLayer();
    if (!layer || !m_panel)
        return;
    if (m_tool == Eraser) {
        // Swap-restore, the captured-state-wins pattern: the engine has ONE
        // brush slot and the studio/library own its usual occupant. The
        // eraser Brush goes in for exactly this stroke;
        // restorePaintBrushAfterStroke() puts the brush-tool Brush back the
        // moment the stroke's inputs are captured. (A studio edit landing
        // mid-eraser-stroke is overwritten by the restore - same class as
        // the QS bake's swap, accepted and documented there.)
        m_savedPaintBrush = m_paintEngine.brush();
        m_eraserStrokeSwap = true;
        m_paintEngine.setBrush(m_eraserBrush);
    } else {
        syncPaintBrushSettings();
    }
    StrokePoint point;
    point.position = canvasPt;
    point.pressure = qBound<qreal>(0.0, pressure, 1.0);
    point.tiltX = tiltX;
    point.tiltY = tiltY;
    point.rotation = rotation;
    point.viewportRotation = m_viewRotation;
    point.timestamp = timestamp ? timestamp
                                : quint64(QDateTime::currentMSecsSinceEpoch());
    // SYMMETRY (batch H): this stroke's mirror, fixed here for the whole stroke - the axis
    // as it is now with the Brush or the Eraser, or the one a held shape began with when
    // this stroke is that shape's bake (replayQuickShape).
    m_strokeMirrorAxis = m_qsBaking ? m_qsMirrorAxis : (symmetryLive() ? symmetryAxisOnCanvas() : -1);
    if (m_strokeMirrorAxis >= 0)
        m_paintEngine.setMirrorAxis(m_strokeMirrorAxis);
    else
        m_paintEngine.clearMirrorAxis();
    m_paintEngine.beginStroke(paintLayerKey(m_panel, layer->id), layer->image,
                              point, seed, rasterizePreview);
    m_lastBrushPt = canvasPt;
    m_lastBrushPressure = pressure;
    if (const TiledImage *preview = m_paintEngine.previewTiles();
        preview && preview->allocatedTileCount() > 0) {
        const QRectF first(canvasPt - QPointF(m_brushToolSize / 2.0, m_brushToolSize / 2.0),
                           QSizeF(m_brushToolSize, m_brushToolSize));
        updateBrushRegion(first);
        if (m_strokeMirrorAxis >= 0)
            updateBrushRegion(QRectF(mirroredRect(first.toAlignedRect(), m_strokeMirrorAxis)));
    }
}

void DrawingCanvas::moveBrushStroke(const QPointF &canvasPt, qreal pressure,
                                    qreal tiltX, qreal tiltY, qreal rotation,
                                    quint64 timestamp)
{
    // The engine is the only stroke rasterizer. (The legacy 5%-spacing dab
    // stamper that used to live here served only the pre-engine QuickShape
    // preview; the preview now runs through the engine too.)
    if (m_paintEngine.strokeActive()) {
        StrokePoint point;
        point.position = canvasPt;
        point.pressure = qBound<qreal>(0.0, pressure, 1.0);
        point.tiltX = tiltX;
        point.tiltY = tiltY;
        point.rotation = rotation;
        point.viewportRotation = m_viewRotation;
        point.timestamp = timestamp ? timestamp
                                    : quint64(QDateTime::currentMSecsSinceEpoch());
        const QRect dirty = m_paintEngine.appendPoint(point);
        updateBrushRegion(dirty);
        if (m_strokeMirrorAxis >= 0 && !dirty.isEmpty()) // the mirror image, live (batch H)
            updateBrushRegion(QRectF(mirroredRect(dirty, m_strokeMirrorAxis)));
    }
    // No engine stroke (e.g. the press landed on a locked/hidden layer):
    // nothing rasterizes, only the pointer bookkeeping advances.
    m_lastBrushPt = canvasPt;
    m_lastBrushPressure = pressure;
}

// Undo the eraser-stroke brush swap the moment the stroke's inputs are
// captured (finishStrokeWork) or discarded (cancelStroke). No-op when no
// swap is outstanding.
void DrawingCanvas::restorePaintBrushAfterStroke()
{
    if (!m_eraserStrokeSwap)
        return;
    m_eraserStrokeSwap = false;
    m_paintEngine.setBrush(m_savedPaintBrush);
}

int DrawingCanvas::previewInkPixelsForTest() const
{
    const TiledImage *preview = m_paintEngine.previewTiles();
    if (!preview)
        return 0;
    int inked = 0;
    for (auto it = preview->allocatedTiles().cbegin();
         it != preview->allocatedTiles().cend(); ++it) {
        const QImage &tile = it.value();
        for (int y = 0; y < tile.height(); ++y) {
            const QRgb *row = reinterpret_cast<const QRgb *>(tile.constScanLine(y));
            for (int x = 0; x < tile.width(); ++x)
                inked += qAlpha(row[x]) > 0 ? 1 : 0;
        }
    }
    return inked;
}

void DrawingCanvas::endBrushStroke(const QString &undoText)
{
    m_brushStroke = false;
    m_throughStroke = false; // (round 4E2: the picture stays held until the stroke is published - m_throughHold)
    if (m_paintEngine.strokeActive()) {
        Panel *panel = m_panel;
        Layer *layer = editableActiveLayer();
        const QString layerId = layer ? layer->id : QString();
        // Freeze the live preview into ONE canvas-space image before
        // finishStrokeWork() drops the tiles: paintEvent keeps showing it
        // until the async publish lands, so the stroke never vanishes for
        // the render's flight time. The selection mask is applied now —
        // the same mask the commit itself will apply.
        m_pendingPreview = QImage();
        m_pendingPreviewRect = QRect();
        // Captured BEFORE finishStrokeWork resets the builders, while the
        // eraser Brush is still swapped in: the frozen image for an erase
        // stroke is COVERAGE, and paintEvent carves with it instead of
        // drawing it over.
        m_pendingPreviewErase = m_paintEngine.brush().eraseMode();
        if (const TiledImage *preview = m_paintEngine.previewTiles();
            preview && preview->allocatedTileCount() > 0) {
            // A decimated preview (k > 1) holds tiles in PREVIEW space;
            // the frozen bridge image must be canvas-space like everything
            // paintEvent draws, so compose small, then upscale.
            const int k = m_paintEngine.previewScale();
            QRect boundsP;
            for (auto it = preview->allocatedTiles().cbegin();
                 it != preview->allocatedTiles().cend(); ++it)
                boundsP = boundsP.united(TiledImage::tileLayerRect(it.key()));
            QRect bounds = k == 1
                ? boundsP
                : QRect(boundsP.x() * k, boundsP.y() * k,
                        boundsP.width() * k, boundsP.height() * k);
            bounds = bounds.intersected(QRect(QPoint(), canvasSize()));
            if (!bounds.isEmpty()) {
                QImage small(boundsP.size(),
                             QImage::Format_ARGB32_Premultiplied);
                small.fill(Qt::transparent);
                {
                    QPainter fp(&small);
                    for (auto it = preview->allocatedTiles().cbegin();
                         it != preview->allocatedTiles().cend(); ++it) {
                        const QRect tileRect =
                            TiledImage::tileLayerRect(it.key());
                        const QRect isect = tileRect.intersected(boundsP);
                        if (isect.isEmpty())
                            continue;
                        fp.drawImage(isect.topLeft() - boundsP.topLeft(),
                                     it.value(),
                                     isect.translated(-tileRect.topLeft()));
                    }
                }
                QImage frozen(bounds.size(),
                              QImage::Format_ARGB32_Premultiplied);
                frozen.fill(Qt::transparent);
                QPainter fp(&frozen);
                if (k == 1) {
                    fp.drawImage(QPoint(), small,
                                 bounds.translated(-boundsP.topLeft()));
                } else {
                    fp.setRenderHint(QPainter::SmoothPixmapTransform, true);
                    fp.drawImage(QRectF(QPointF(boundsP.topLeft()) * k
                                            - QPointF(bounds.topLeft()),
                                        QSizeF(boundsP.size()) * k),
                                 small);
                }
                // SYMMETRY (batch H): the frozen bridge holds the stroke's mirror image as
                // well - the stroke's preview flipped across the axis and laid over it, as
                // the commit lays the mirror image over the stroke (an erase stroke's
                // coverage the same way: either side's). One image over both; the
                // selection's mask is then applied to the two together, each at its own
                // place.
                const QRect reflected = m_strokeMirrorAxis >= 0
                    ? mirroredRect(bounds, m_strokeMirrorAxis).intersected(QRect(QPoint(), canvasSize()))
                    : QRect();
                if (!reflected.isEmpty()) {
                    fp.end();
                    const QRect whole = bounds.united(reflected);
                    QImage both(whole.size(), QImage::Format_ARGB32_Premultiplied);
                    both.fill(Qt::transparent);
                    QPainter bp(&both);
                    bp.drawImage(bounds.topLeft() - whole.topLeft(), frozen);
                    bp.drawImage(mirroredRect(bounds, m_strokeMirrorAxis).topLeft() - whole.topLeft(),
                                 frozen.flipped(Qt::Horizontal));
                    if (!m_selectionPath.isEmpty()) {
                        bp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
                        bp.drawImage(QPoint(), cachedSelectionMask(), whole);
                    }
                    bp.end();
                    frozen = both;
                    bounds = whole;
                } else {
                    if (!m_selectionPath.isEmpty()) {
                        fp.setCompositionMode(
                            QPainter::CompositionMode_DestinationIn);
                        fp.drawImage(QPoint(), cachedSelectionMask(), bounds);
                    }
                    fp.end();
                }
                m_pendingPreview = frozen;
                m_pendingPreviewRect = bounds;
            }
        }
        auto work = m_paintEngine.finishStrokeWork(true);
        restorePaintBrushAfterStroke();
        const QImage selectionMask = m_selectionPath.isEmpty()
            ? QImage() : cachedSelectionMask();
        work.selectionMask = selectionMask;
        m_paintCommitPending = true;
        auto *watcher = new QFutureWatcher<SankoPaintHostAdapter::StrokeResult>(this);
        connect(watcher,
                &QFutureWatcher<SankoPaintHostAdapter::StrokeResult>::finished,
                this, [this, watcher, panel, layerId, undoText] {
            auto result = watcher->result();
            watcher->deleteLater();
            completePaintStroke(std::move(result), panel, layerId, undoText);
        });
        watcher->setFuture(QtConcurrent::run(
            m_paintGpuPool.get(), [work = std::move(work)] {
                return SankoPaintHostAdapter::render(work);
            }));
        m_editPanel = nullptr; // the engine command owns this stroke's history
        m_editBefore = QImage();
        update();
        return;
    }
    if (m_strokeMask == StrokeMaskPaint) {
        // ONE mask application for the whole stroke: multiply the stroke's
        // alpha by the cached antialiased coverage and composite.
        if (Layer *layer = editableActiveLayer()) {
            QImage masked = m_strokeBuf;
            QPainter mp(&masked);
            mp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            mp.drawImage(0, 0, cachedSelectionMask());
            mp.end();
            QPainter p(&layer->image);
            p.drawImage(0, 0, masked);
        }
        m_strokeMask = StrokeMaskNone;
        m_strokeBuf = QImage();
    }
    finalizeLayerEdit(undoText);
    update();
}

void DrawingCanvas::completePaintStroke(
    SankoPaintHostAdapter::StrokeResult result, Panel *panel,
    const QString &layerId, const QString &undoText)
{
    m_paintCommitPending = false;
    // The published pixels (or, on failure, the truth that nothing landed)
    // take over from the frozen preview; repaint its area either way.
    const QRect pendingRect = m_pendingPreviewRect;
    m_pendingPreview = QImage();
    m_pendingPreviewRect = QRect();
    m_pendingPreviewErase = false;
    if (!pendingRect.isEmpty())
        updateBrushRegion(pendingRect);
    if (m_throughHold) { // (round 4E2: the stroke is on the card's paper now - the set is drawn anew with it)
        m_throughHold = false;
        update();
    }
    m_lastPaintRenderer = result.renderer;
    bool published = false;
    Layer *layer = nullptr;
    if (panel) {
        for (Layer &candidate : panel->layers)
            if (candidate.id == layerId) {
                layer = &candidate;
                break;
            }
    }
    if (result.succeeded && layer && panel) {
            if (m_paintEngine.publish(result, layer->image)) {
                published = true;
                pushPaintStroke(result, panel, layerId, undoText);
                invalidateCompositeRegion(result.affectedRect);
                emit contentChanged();
                emit panelEdited(panel);
            }
    }
    if (!published)
        update();
}

// --- Phase 1 CPU brush engine integration -----------------------------------
// The engine paints in CANVAS coordinates onto its own stroke buffer; the
// commit bakes that buffer onto the active layer ONCE and pushes a single
// region-diffed DrawingCommand through the shared undo path — identical
// undo/redo semantics to every other layer edit.
// Convert the screen-space QuickShape tuning into document units at the
// CURRENT view scale and push it into the session — called once per stroke,
// so hold feel, dwell tolerance, and the velocity gate are zoom-independent.
// --- Dwell chrome: ONE state, ONE position ----------------------------------

DrawingCanvas::QsOverlay DrawingCanvas::quickShapeOverlay() const
{
    if (!m_qsHeld || !m_quickShapeEnabled)
        return QsOverlay::None;
    if (m_quickShape.hasActiveShape())
        return QsOverlay::Hint; // recognised: the ring is gone by definition
    // Still collecting: the ring is SILENT until the reveal point, so an
    // ordinary pause shows nothing at all and there is no flicker to
    // reset. holdProgress() is 0 whenever the hold timer is not running
    // (between strokes, mid-morph), which keeps this None on those paths.
    return m_quickShape.holdProgress() >= kQuickShapeTuning.ringRevealFraction
        ? QsOverlay::Dwell
        : QsOverlay::None;
}

QPointF DrawingCanvas::quickShapeOverlayCentre() const
{
    // Below the slot where Edit Shape | Done appear (fixed top-centre at
    // kQsChromeY), so neither element can collide with them. Widget space.
    const int chromeBottom = kQsChromeY
        + (m_qsDoneButton ? m_qsDoneButton->sizeHint().height() : 30);
    return QPointF(width() / 2.0,
                   chromeBottom + kQsRingGap + kQsRingBackR);
}

double DrawingCanvas::quickShapeDwellSweep() const
{
    // The visible window REMAPPED to a full 0..1 sweep, not the absolute
    // 75-100% slice. A quarter-arc creeping through a quarter-turn in
    // ~225 ms reads as "stuck"; a ring that starts empty and closes
    // completely reads as "filling up, about to fire" — and it means the
    // same thing every time it is seen, because the visible window always
    // spans exactly empty-to-full.
    const double reveal =
        qBound(0.0, double(kQuickShapeTuning.ringRevealFraction), 0.99);
    const double p = m_quickShape.holdProgress();
    return qBound(0.0, (p - reveal) / (1.0 - reveal), 1.0);
}

void DrawingCanvas::applyQuickShapeTiming()
{
    const QTransform T = viewTransform();
    const qreal scale = qMax(0.05, std::hypot(T.m11(), T.m12()));
    quickshape::QuickShapeTiming timing = m_quickShape.timing();
    timing.holdDurationMs = kQuickShapeTuning.holdDurationMs;
    timing.morphDurationMs = kQuickShapeTuning.morphDurationMs;
    timing.dwellRadius = kQuickShapeTuning.dwellRadiusScreenPx / scale;
    timing.maxDwellVelocity =
        kQuickShapeTuning.maxDwellVelocityScreenPxPerSec / scale;
    m_quickShape.setTiming(timing);
}

// A shape was recognized mid-stroke: the rough freehand pixels become a
// corrected vector instead. Roll the active layer back to the pre-stroke
// beginLayerEdit() snapshot (or drop the selection scratch, which never
// touched the layer), and abandon the pending edit — nothing is pushed to
// the undo stack until the corrected path is committed.
void DrawingCanvas::discardRoughStroke()
{
    if (!m_brushStroke)
        return;
    m_brushStroke = false;
    m_paintEngine.cancelStroke(); // rough engine preview was never published
    restorePaintBrushAfterStroke();
    if (m_strokeMask == StrokeMaskPaint) {
        m_strokeMask = StrokeMaskNone;
        m_strokeBuf = QImage();
    } else if (m_editPanel && !m_editBefore.isNull()) {
        for (Layer &layer : m_editPanel->layers) {
            if (layer.id != m_editLayerId)
                continue;
            QPainter p(&layer.image);
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.drawImage(0, 0, m_editBefore);
            break;
        }
    }
    m_editPanel = nullptr;
    m_editBefore = QImage();
    update();
}

void DrawingCanvas::captureQuickShapeBrush()
{
    m_qsBrush.color = m_color;
    m_qsBrush.size = m_brushToolSize;
    m_qsBrush.opacity = m_brushToolOpacity;
    m_qsBrush.hardness = m_brushHardness;
    m_qsBrush.pressureToSize = m_pressureToSize;
    m_qsBrush.pressureToOpacity = m_pressureToOpacity;
    // The FULL engine brush: the commit renders from this copy, so a
    // preset/slider change while the shape is being edited can no longer
    // change what Done produces (only colour ever reached the bake before —
    // the engine brush is live canvas state).
    m_qsFullBrush = m_paintEngine.brush();
    m_qsFullBrush.setColor(m_color); // colour is app state, asserted per stroke
    // One nonzero seed pins scatter/jitter/colour dynamics: every render of
    // this shape replays the SAME randomness.
    do
        m_qsSeed = QRandomGenerator::global()->generate64();
    while (!m_qsSeed);
    m_qsViewRotation = m_viewRotation;
    // Symmetry too (batch H): the shape held out of this stroke is mirrored as the stroke
    // would have been - in its preview and in its bake - whatever is switched meanwhile.
    m_qsMirrorAxis = symmetryLive() ? symmetryAxisOnCanvas() : -1;
}

// PERMANENT test surface: the geometry-lock test intercepts the exact
// replay stream instead of trusting raster equality (the stage-6 defect
// proved pixels can agree while the geometry is wrong).
QVector<StrokePoint> DrawingCanvas::quickShapeReplayStreamForTest() const
{
    if (!m_quickShape.hasActiveShape())
        return {};
    return quickShapePointStream(m_quickShape.currentCommit());
}

// One point stream, used verbatim by EVERY render of the commit. Timestamps
// are synthetic (1..n) — the engine only uses them for dedup and
// interpolation, and the corrected path has no meaningful wall-clock — and
// the viewport rotation is the captured one, so renders see byte-identical
// inputs regardless of when they run. Stylus tilt/rotation ride along when
// the session recorded them (tablet); mouse strokes carry zeros.
QVector<StrokePoint> DrawingCanvas::quickShapePointStream(
    const quickshape::QuickShapeCommit &commit) const
{
    const int n = int(commit.points.size());
    QVector<qreal> pressures;
    pressures.reserve(n);
    for (int i = 0; i < n; ++i)
        pressures.append(
            qBound<qreal>(0.0, commit.pressures.value(i, 1.0), 1.0));

    // Closed-shape seam correction (policy + constants: kQuickShapeSeamPolicy
    // above). Open shapes keep their natural start/end taper untouched.
    if (commit.isClosed() && n >= 8) {
        const auto &seam = kQuickShapeSeamPolicy;
        const int w = qBound(2, int(std::lround(n * seam.blendFraction)),
                             n / 3);
        // Join target: the average of the pressures just OUTSIDE the two
        // blend windows — the seam fades into what surrounds it.
        const qreal joinTarget = (pressures.at(w) + pressures.at(n - 1 - w))
                                 / 2.0;
        // Conservative floor: never above the stroke's median, so a
        // deliberately light stroke stays uniformly light.
        QVector<qreal> sorted = pressures;
        std::sort(sorted.begin(), sorted.end());
        const qreal floorP =
            qMin(seam.minSeamPressure, sorted.at(sorted.size() / 2));
        for (int i = 0; i < w; ++i) {
            const qreal t = qreal(i) / w;          // 0 at the seam
            const qreal s = t * t * (3.0 - 2.0 * t); // smoothstep, C1 joins
            auto correct = [&](qreal p) {
                return qMax(joinTarget * (1.0 - s) + p * s, floorP);
            };
            pressures[i] = correct(pressures.at(i));
            pressures[n - 1 - i] = correct(pressures.at(n - 1 - i));
        }
    }

    QVector<StrokePoint> stream;
    stream.reserve(n + 1);
    quint64 t = 0;
    auto append = [&](int i) {
        StrokePoint point;
        point.position = commit.points.at(i);
        point.pressure = pressures.at(i);
        point.tiltX = commit.tiltXs.value(i, 0.0);
        point.tiltY = commit.tiltYs.value(i, 0.0);
        point.rotation = commit.rotations.value(i, 0.0);
        point.viewportRotation = m_qsViewRotation;
        point.timestamp = ++t;
        stream.append(point);
    };
    for (int i = 0; i < n; ++i)
        append(i);
    if (commit.isClosed()) // close the loop so e.g. circles have no gap
        append(0);         // (repeats the CORRECTED start pressure — no bump)
    return stream;
}

// Bake the corrected vector by replaying it through the NORMAL brush engine
// — under the COMPLETE state captured at stroke start (full engine brush,
// colour, stroke seed, viewport rotation, and the shared pressure/tilt point
// stream), so nothing that changes mid-edit — preset, sliders, palette,
// camera — can alter the committed pixels. Selection masking follows the
// standard stroke rules, and the whole replay is bracketed by ONE
// beginLayerEdit/endBrushStroke — exactly one undo entry.
void DrawingCanvas::replayQuickShape(const quickshape::QuickShapeCommit &commit)
{
    m_quickShapeOverlay = QPainterPath(); // the vector is being baked
    // PERFORMANCE (bake follow-up): the already-rendered QS preview becomes
    // the flight placeholder, letting the replay below skip the engine's
    // per-move preview tiles — measured as 97% of the bake's synchronous
    // cost at 4K (372 of 388 ms at brush 149 on a ~2960 px shape) for
    // pixels that were shown only until the async publish landed. The
    // placeholder is display-only and is replaced by the published layer
    // pixels; the work object, render, publish, undo patches, and hashes
    // are the identical pipeline either way. When NO preview exists (Done
    // inside the 16 ms coalesce window or the render's flight, a failed
    // render, lifecycle commits that raced the first render), the replay
    // keeps the OLD rasterizing behaviour so the shape never vanishes —
    // a brief visual gap would be worse than the speed is good.
    const QImage bakePlaceholder = m_qsPreview;
    m_qsPreview = QImage();
    ++m_qsPreviewGen; // any in-flight preview render is now stale
    m_qsPreviewShownGen = m_qsPreviewGen; // and can never resurrect
    if (m_qsPreviewTimer)
        m_qsPreviewTimer->stop();
    if (commit.points.size() < 2 || !m_panel || !editableActiveLayer()) {
        update();
        return;
    }
    // The bake renders from the CAPTURED state — full engine brush, stroke
    // seed, viewport rotation, and the shared point stream — never from live
    // canvas state (captured-state-wins; see captureQuickShapeBrush).
    const QsBrushState live{m_color, m_brushToolSize, m_brushToolOpacity,
                            m_brushHardness, m_pressureToSize,
                            m_pressureToOpacity};
    const ::Brush liveBrush = m_paintEngine.brush();
    const qreal liveRotation = m_viewRotation;
    m_color = m_qsBrush.color;
    m_brushToolSize = m_qsBrush.size;
    m_brushToolOpacity = m_qsBrush.opacity;
    m_brushHardness = m_qsBrush.hardness;
    m_pressureToSize = m_qsBrush.pressureToSize;
    m_pressureToOpacity = m_qsBrush.pressureToOpacity;
    m_paintEngine.setBrush(m_qsFullBrush);
    m_viewRotation = m_qsViewRotation; // pins StrokePoint.viewportRotation;
                                       // restored before any repaint runs

    const QVector<StrokePoint> stream = quickShapePointStream(commit);
    beginLayerEdit();
    m_brushStroke = true; // normal stroke path (selection scratch included)
    m_qsBaking = true; // the stroke takes the shape's captured mirror (batch H)
    beginBrushStroke(stream.first().position, stream.first().pressure,
                     stream.first().tiltX, stream.first().tiltY,
                     stream.first().rotation, stream.first().timestamp,
                     m_qsSeed, /*rasterizePreview=*/bakePlaceholder.isNull());
    m_qsBaking = false;
    for (qsizetype i = 1; i < stream.size(); ++i)
        moveBrushStroke(stream.at(i).position, stream.at(i).pressure,
                        stream.at(i).tiltX, stream.at(i).tiltY,
                        stream.at(i).rotation, stream.at(i).timestamp);
    endBrushStroke(QStringLiteral("QuickShape"));
    // Fast path only: with no engine preview tiles, endBrushStroke had no
    // frozen preview to install, so hand it the QS preview instead. The
    // pending-preview mechanism (paint + clear in completePaintStroke) is
    // unchanged; installing after the watcher is armed keeps this a pure
    // display decision. A stale placeholder (the shape edited within the
    // last render's flight) shows the previous geometry for the ~70 ms
    // flight and is then replaced by the CORRECT published pixels.
    if (!bakePlaceholder.isNull() && m_paintCommitPending
        && m_pendingPreview.isNull()) {
        m_pendingPreview = bakePlaceholder;
        m_pendingPreviewRect = QRect(QPoint(), canvasSize());
        update();
    }

    m_viewRotation = liveRotation;
    m_paintEngine.setBrush(liveBrush);
    m_color = live.color;
    m_brushToolSize = live.size;
    m_brushToolOpacity = live.opacity;
    m_brushHardness = live.hardness;
    m_pressureToSize = live.pressureToSize;
    m_pressureToOpacity = live.pressureToOpacity;
    emit contentChanged();
}

void DrawingCanvas::scheduleQuickShapePreview()
{
    if (!m_quickShape.hasActiveShape()) {
        m_qsPreview = QImage();
        return;
    }
    if (m_qsPreviewTimer && !m_qsPreviewTimer->isActive())
        m_qsPreviewTimer->start(); // coalesces bursts of overlay changes
}

// Render the corrected path through the REAL brush engine — the SAME
// beginStroke/appendPoint/finishStrokeWork/render pipeline the Done bake
// uses, consuming the SAME Stage-2 capture (full brush, seed, viewport
// rotation, pressure/tilt point stream) — against a dedicated preview layer
// key and a transparent canvas-sized host. The layer, its engine mirror,
// the composite caches and the undo stack are never touched; the GPU render
// runs async on the stroke pool and a generation counter drops results that
// arrive after the shape changed again. Every render REPLACES the previous
// preview whole. What the artist sees IS what Done bakes (for brushes that
// read the canvas beneath — dual-brush non-normal blends, wet mixing — the
// preview composites over transparency instead of the artwork, the same
// bounded approximation the live freehand stroke preview has always shown).
void DrawingCanvas::renderQuickShapePreview()
{
    if (!m_quickShape.hasActiveShape()) {
        m_qsPreview = QImage();
        m_qsPreviewShownGen = m_qsPreviewGen; // a clear is never resurrected
        update();
        return;
    }
    if (m_qsPreviewInFlight) {
        // The shape changed under an in-flight render: mark it stale (the
        // callback drops it instead of showing an outdated shape) and
        // re-render as soon as it lands.
        ++m_qsPreviewGen;
        m_qsPreviewDirty = true;
        return;
    }
    if (m_paintEngine.strokeActive())
        return; // never interleave with a live stroke's builder state
    const quickshape::QuickShapeCommit commit = m_quickShape.currentCommit();
    if (commit.points.size() < 2) {
        m_qsPreview = QImage();
        m_qsPreviewShownGen = m_qsPreviewGen; // a clear is never resurrected
        update();
        return;
    }

    // PERFORMANCE (stroke-path pass): the engine replay used to run HERE,
    // synchronously — 33 MB host alloc + the appendPoint loop measured up
    // to 37 ms at 4K and 12-24 ms at 960x540, landing a GUI stall on EVERY
    // shape manipulation (recognition, rotate/scale, conversion, vertex
    // drag). The whole build now runs inside the pooled job on a PRIVATE
    // adapter, so the GUI-side cost is only capturing the inputs.
    // Captured-state-wins survives the flight the same way the bake keeps
    // it synchronously: everything the replay needs travels BY VALUE in
    // the job — stream, brush, seed, canvas size, selection mask — and the
    // job never touches live members. The shared m_paintEngine is no
    // longer involved at all (no brush swap, no preview layer key, no
    // forgetLayer bookkeeping), so a live stroke can no longer share any
    // builder state with a preview render; the strokeActive() guard above
    // is kept anyway for behavioural parity — previews still never start
    // mid-stroke. The generation/in-flight/dirty protocol is byte-for-byte
    // the one the stale-race lock already pins, so staleness behaviour is
    // unchanged. Off-thread engine building has precedent: the brush
    // library renders whole preview categories off the UI thread.
    const QVector<StrokePoint> stream = quickShapePointStream(commit);
    const QImage selectionMask = m_selectionPath.isEmpty()
        ? QImage() : cachedSelectionMask(); // bake parity, captured on GUI side
    const ::Brush brush = m_qsFullBrush;
    const quint64 seed = m_qsSeed;
    const QSize size = canvasSize();
    const int mirrorAxis = m_qsMirrorAxis; // Symmetry as the stroke began with it (batch H)

    m_qsPreviewInFlight = true;
    const quint64 gen = ++m_qsPreviewGen;
    auto *watcher = new QFutureWatcher<QImage>(this);
    connect(watcher, &QFutureWatcher<QImage>::finished, this,
            [this, watcher, gen] {
        const QImage rendered = watcher->result();
        watcher->deleteLater();
        m_qsPreviewInFlight = false;
        // MONOTONIC PROGRESSIVE DISPLAY (drag-blanking fix). The old rule
        // displayed a result only if NO further change had happened while
        // it rendered — under a continuous rotate/scale drag at 4K every
        // ~105 ms flight overlapped another change, so every frame was
        // dropped and the shape vanished for the whole drag (the
        // synchronous pre-fix build had merely masked this latent race by
        // starving the event queue). New rule: display any landed frame
        // NEWER than the one on screen while the shape is alive. Landings
        // are serialized by the in-flight guard, so what the artist sees
        // only ever moves forward — an older result can never replace a
        // newer one — and the dirty chain below still guarantees the final
        // settled frame is the LATEST geometry (the stale-race lock pins
        // exactly that).
        if (m_quickShape.hasActiveShape() && !rendered.isNull()
            && gen > m_qsPreviewShownGen) {
            m_qsPreviewShownGen = gen;
            m_qsPreview = rendered;
            update();
        }
        if (m_qsPreviewDirty) {
            m_qsPreviewDirty = false;
            scheduleQuickShapePreview();
        }
    });
    watcher->setFuture(QtConcurrent::run(
        m_paintGpuPool.get(),
        [stream, brush, seed, size, selectionMask, mirrorAxis]() -> QImage {
            QImage host(size, QImage::Format_ARGB32_Premultiplied);
            host.fill(Qt::transparent);
            SankoPaintHostAdapter adapter; // private: shares nothing live
            adapter.setBrush(brush);
            if (mirrorAxis >= 0)
                adapter.setMirrorAxis(mirrorAxis); // the preview shows both sides, as the bake will
            adapter.beginStroke(QStringLiteral("quickshape:preview"), host,
                                stream.first(), seed,
                                /*rasterizePreview=*/false);
            for (qsizetype i = 1; i < stream.size(); ++i)
                adapter.appendPoint(stream.at(i));
            auto work = adapter.finishStrokeWork(true);
            work.selectionMask = selectionMask;
            auto result = SankoPaintHostAdapter::render(work);
            if (!result.succeeded || !adapter.publish(result, host))
                return QImage();
            return host;
        }));
}

// --- QuickShape Edit Shape mode ---------------------------------------------

void DrawingCanvas::updateQuickShapeUi()
{
    // Repaint the overlay whenever the dwell-chrome state may have moved:
    // every site that clears m_qsHeld calls this immediately after, so this
    // is the single choke point that guarantees a Dwell/Hint overlay never
    // outlives its state as stale pixels (the recorded defect: the hint
    // survived release because nothing invalidated its region). The hold
    // tick's final frame covers the same ground — deliberate redundancy,
    // since the stale hint shipped precisely because the disappearance
    // depended on one incidental signal.
    update();
    const bool ready = m_quickShape.hasActiveShape() && !m_qsHeld;
    const int gap = 8;
    QWidget *left = nullptr; // Edit Shape (ready) or the type bar (editing)
    if (m_qsEditButton) {
        const bool showButton = ready && !m_qsEditing;
        m_qsEditButton->setVisible(showButton);
        if (showButton) {
            m_qsEditButton->adjustSize();
            left = m_qsEditButton;
        }
    }
    if (m_qsTypeBar) {
        const bool showBar = ready && m_qsEditing;
        m_qsTypeBar->setVisible(showBar);
        if (showBar) {
            m_qsTypeBar->adjustSize();
            left = m_qsTypeBar;
        }
    }
    if (m_qsDoneButton) {
        m_qsDoneButton->setVisible(ready);
        if (ready)
            m_qsDoneButton->adjustSize();
    }
    // Centre the [controls][Done] pair at the top of the canvas.
    if (ready && left && m_qsDoneButton) {
        const int total = left->width() + gap + m_qsDoneButton->width();
        const int x = (width() - total) / 2;
        left->move(x, 10);
        left->raise();
        m_qsDoneButton->move(x + left->width() + gap, 10);
        m_qsDoneButton->raise();
    } else if (ready && m_qsDoneButton) {
        m_qsDoneButton->move((width() - m_qsDoneButton->width()) / 2, 10);
        m_qsDoneButton->raise();
    }
}

void DrawingCanvas::enterQuickShapeEdit()
{
    if (!m_quickShape.hasActiveShape())
        return;
    // ONE canonical geometry (stage-6 geometry-lock fix): after an explicit
    // conversion the canvas geometry is authoritative — re-deriving corner
    // nodes from the dense session samples (structuralVerticesOf) miscounts
    // regular polygons (pentagon -> 6, hexagon -> 8). Derive from the
    // session only when the canvas holds nothing for this shape (fresh
    // recognition); shape dismissal invalidates the held geometry below.
    if (!m_qsGeometry.isValid()
        || m_qsGeometry.name != m_quickShape.currentCommit().name)
        m_qsGeometry = m_quickShape.currentGeometry();
    if (!m_qsGeometry.isValid())
        return;
    m_qsEditing = true;
    m_qsNode = -1;
    m_qsHover = -1;
    rebuildQuickShapeTypeBar();
    updateQuickShapeUi();
    update();
}

void DrawingCanvas::applyQuickShapeGeometry()
{
    m_quickShape.setEditedGeometry(m_qsGeometry); // overlay refresh via signal
}

// The compact type selector offers only alternatives that keep the shape's
// open/closed character; the active entry is highlighted.
void DrawingCanvas::rebuildQuickShapeTypeBar()
{
    if (!m_qsTypeBar)
        return;
    QLayout *layout = m_qsTypeBar->layout();
    while (QLayoutItem *item = layout->takeAt(0)) {
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }
    const bool closed = m_qsGeometry.isClosed();
    const QStringList names = closed
        ? QStringList{QStringLiteral("Circle"), QStringLiteral("Ellipse"),
                      QStringLiteral("Triangle"), QStringLiteral("Rectangle"),
                      QStringLiteral("Polygon")}
        : QStringList{QStringLiteral("Line"), QStringLiteral("Polyline"),
                      QStringLiteral("Arc")};
    const QString &current = m_qsGeometry.name;
    for (const QString &name : names) {
        const bool active = name == current
            || (name == QLatin1String("Polygon")
                && (current == QLatin1String("Quadrilateral")
                    || current == QLatin1String("Pentagon")
                    || current == QLatin1String("Hexagon")))
            || (name == QLatin1String("Arc")
                && current == QLatin1String("Elliptical Arc"))
            || (name == QLatin1String("Polyline")
                && (current == QLatin1String("Angled line")
                    || current == QLatin1String("Zigzag")));
        auto *button = new QPushButton(name, m_qsTypeBar);
        button->setFocusPolicy(Qt::NoFocus);
        button->setCursor(Qt::PointingHandCursor);
        button->setStyleSheet(active
            ? SankoTheme::themed("QPushButton { background:%PURPLE%; color:#ffffff; border:none;"
                  " border-radius:4px; padding:4px 10px; font-size:11px; }")
            : QStringLiteral(
                  "QPushButton { background:#161616; color:#aaaaaa; border:none;"
                  " border-radius:4px; padding:4px 10px; font-size:11px; }"
                  "QPushButton:hover { color:#ffffff; }"));
        connect(button, &QPushButton::clicked,
                this, [this, name] { convertQuickShapeTo(name); });
        layout->addWidget(button);
        button->show();
    }

    // Polygon vertex-count selector (repair stage 6): visible whenever the
    // Polygon family is active, the CURRENT count highlighted — the explicit
    // replacement for the old ambiguous Polygon tap (which kept vertices
    // from one family and built a hexagon from the other with no indication
    // of either). Counts rebuild from the shared frame, so centre, scale and
    // rotation are preserved.
    const bool polygonFamily = current == QLatin1String("Polygon")
        || current == QLatin1String("Quadrilateral")
        || current == QLatin1String("Pentagon")
        || current == QLatin1String("Hexagon");
    if (closed && polygonFamily) {
        const int currentCount = int(m_qsGeometry.nodes.size());
        for (int sides : {3, 4, 5, 6, 8}) {
            auto *count = new QPushButton(QString::number(sides), m_qsTypeBar);
            count->setFocusPolicy(Qt::NoFocus);
            count->setCursor(Qt::PointingHandCursor);
            const bool active = sides == currentCount;
            count->setStyleSheet(active
                ? SankoTheme::themed("QPushButton { background:%PURPLE%; color:#ffffff;"
                      " border:none; border-radius:4px; padding:4px 7px;"
                      " font-size:11px; }")
                : QStringLiteral(
                      "QPushButton { background:#161616; color:#aaaaaa;"
                      " border:none; border-radius:4px; padding:4px 7px;"
                      " font-size:11px; }"
                      "QPushButton:hover { color:#ffffff; }"));
            connect(count, &QPushButton::clicked, this,
                    [this, sides] { convertQuickShapeToPolygon(sides); });
            layout->addWidget(count);
            count->show();
        }
    }
    m_qsTypeBar->adjustSize();
    updateQuickShapeUi();
}

// Shared frame of the CURRENT closed geometry (repair stage 6): centre,
// rotation, and half-extents measured IN the rotated frame. Every closed-
// family conversion rebuilds its target from these few parameters instead
// of transforming the previous type's points — orientation survives (a
// rotated ellipse becomes a ROTATED rectangle) and repeated conversions
// cannot accumulate error, because nothing is ever re-transformed. Vertex
// shapes carry their orientation in QuickShapeGeometry::rotationRad (the
// field is unused by the vertex sampler), written by every conversion below;
// fresh recognizer output is axis-aligned, so its 0 is correct.
namespace {
struct QsFrame
{
    QPointF centre;
    qreal rot = 0.0;
    qreal rx = 8.0;
    qreal ry = 8.0;
};

QsFrame qsFrameOf(const quickshape::QuickShapeGeometry &g)
{
    using G = quickshape::QuickShapeGeometry;
    QsFrame f;
    if (g.kind == G::Ellipse) {
        f.centre = g.center;
        f.rot = g.rotationRad;
        f.rx = qMax(4.0, g.radiusX);
        f.ry = qMax(4.0, g.radiusY);
        return f;
    }
    // Vertex shapes CARRY their frame (centre/radiusX/radiusY written by
    // every conversion below): an inscribed N-gon does not touch the frame
    // corners, so re-deriving extents from its nodes would shrink the frame
    // on every count change. A hand-edited shape clears the carried frame
    // (see quickShapeEditMove) and falls back to node-derived extents.
    if (g.radiusX > 0.0 && g.radiusY > 0.0) {
        f.centre = g.center;
        f.rot = g.rotationRad;
        f.rx = qMax(4.0, g.radiusX);
        f.ry = qMax(4.0, g.radiusY);
        return f;
    }
    if (g.nodes.isEmpty())
        return f;
    QPointF c(0, 0);
    for (const QPointF &pt : g.nodes)
        c += pt;
    c /= qreal(g.nodes.size());
    f.centre = c;
    f.rot = g.rotationRad;
    const qreal cs = std::cos(f.rot), sn = std::sin(f.rot);
    qreal rx = 4.0, ry = 4.0;
    for (const QPointF &pt : g.nodes) {
        const QPointF d = pt - c; // rotate by -rot into the local frame
        rx = qMax(rx, qAbs(d.x() * cs + d.y() * sn));
        ry = qMax(ry, qAbs(-d.x() * sn + d.y() * cs));
    }
    f.rx = rx;
    f.ry = ry;
    return f;
}

QPointF qsFramePoint(const QsFrame &f, qreal lx, qreal ly)
{
    const qreal cs = std::cos(f.rot), sn = std::sin(f.rot);
    return f.centre + QPointF(lx * cs - ly * sn, lx * sn + ly * cs);
}

// Regular N-gon inscribed in the frame (elliptical when rx != ry), apex up
// in the LOCAL frame — the world rotation comes from the frame itself.
QVector<QPointF> qsFramePolygon(const QsFrame &f, int sides)
{
    QVector<QPointF> nodes;
    nodes.reserve(sides);
    for (int i = 0; i < sides; ++i) {
        const qreal a = 2.0 * M_PI * i / sides - M_PI / 2.0;
        nodes.append(qsFramePoint(f, std::cos(a) * f.rx, std::sin(a) * f.ry));
    }
    return nodes;
}
} // namespace

// Explicit polygon vertex count (repair stage 6): the Polygon type's count
// selector calls this directly; the geometry rebuilds from the shared frame,
// so centre, scale, and rotation are preserved and repeated count changes
// do not drift.
void DrawingCanvas::convertQuickShapeToPolygon(int sides)
{
    using G = quickshape::QuickShapeGeometry;
    const QsFrame f = qsFrameOf(m_qsGeometry);
    G out;
    out.name = QStringLiteral("Polygon");
    out.kind = G::Polygon;
    out.nodes = qsFramePolygon(f, qBound(3, sides, 12));
    out.rotationRad = f.rot;
    out.center = f.centre; // carried frame (see qsFrameOf)
    out.radiusX = f.rx;
    out.radiusY = f.ry;
    if (!out.isValid())
        return;
    m_qsGeometry = out;
    applyQuickShapeGeometry();
    rebuildQuickShapeTypeBar();
    update();
}

// Convert the temporary vector to another type — overlay only, never
// rasterized here. Conversions derive from the current geometry (endpoints,
// vertices, or the overlay's bounding box), preserving open vs closed.
void DrawingCanvas::convertQuickShapeTo(const QString &typeName)
{
    using G = quickshape::QuickShapeGeometry;
    const G g = m_qsGeometry;
    const QRectF box = m_quickShape.overlayPath().boundingRect();
    auto endpoints = [&]() -> QPair<QPointF, QPointF> {
        if (g.kind == G::Ellipse)
            return {g.ellipsePointAt(g.startAngleRad),
                    g.ellipsePointAt(g.startAngleRad + g.spanAngleRad)};
        return {g.nodes.first(), g.nodes.last()};
    };

    G out;
    out.name = typeName;
    if (typeName == QLatin1String("Line")) {
        const auto ends = endpoints();
        out.kind = G::Polyline;
        out.nodes = {ends.first, ends.second};
    } else if (typeName == QLatin1String("Polyline")) {
        out.kind = G::Polyline;
        if (g.kind == G::Ellipse) {
            for (int i = 0; i <= 6; ++i)
                out.nodes.append(g.ellipsePointAt(
                    g.startAngleRad + g.spanAngleRad * i / 6.0));
        } else {
            out.nodes = g.nodes;
        }
    } else if (typeName == QLatin1String("Arc")) {
        out.kind = G::Ellipse;
        if (g.kind == G::Ellipse) {
            out = g;
            out.name = typeName;
        } else {
            const auto ends = endpoints();
            QPointF mid = g.nodes.size() >= 3 ? g.nodes.at(g.nodes.size() / 2)
                                              : QPointF();
            if (g.nodes.size() < 3) { // a straight line: bow it gently
                const QPointF d = ends.second - ends.first;
                mid = (ends.first + ends.second) / 2.0
                      + QPointF(-d.y(), d.x()) * 0.25;
            }
            QPointF center;
            qreal radius = 0.0;
            if (!circumcircle(ends.first, mid, ends.second, &center, &radius)) {
                center = box.center();
                radius = qMax(8.0, (box.width() + box.height()) / 4.0);
            }
            out.center = center;
            out.radiusX = out.radiusY = qMax(4.0, radius);
            out.rotationRad = 0.0;
            const qreal a0 = out.ellipseAngleOf(ends.first);
            const qreal am = out.ellipseAngleOf(mid);
            const qreal a1 = out.ellipseAngleOf(ends.second);
            auto positive = [](qreal a) {
                while (a < 0.0)
                    a += 2.0 * M_PI;
                return std::fmod(a, 2.0 * M_PI);
            };
            const qreal ccwSpan = positive(a1 - a0);
            const bool midOnCcw = positive(am - a0) <= ccwSpan + 1e-6;
            out.startAngleRad = a0;
            out.spanAngleRad = midOnCcw ? ccwSpan : ccwSpan - 2.0 * M_PI;
        }
    } else if (typeName == QLatin1String("Circle")) {
        const QsFrame f = qsFrameOf(g);
        out.kind = G::Ellipse;
        out.center = f.centre;
        out.radiusX = out.radiusY = qMax(4.0, (f.rx + f.ry) / 2.0);
        out.startAngleRad = -M_PI / 2.0;
    } else if (typeName == QLatin1String("Ellipse")) {
        const QsFrame f = qsFrameOf(g);
        out.kind = G::Ellipse;
        out.center = f.centre;
        out.radiusX = f.rx;
        out.radiusY = f.ry;
        out.rotationRad = f.rot; // a rotated frame stays rotated
        out.startAngleRad = -M_PI / 2.0;
    } else if (typeName == QLatin1String("Triangle")) {
        const QsFrame f = qsFrameOf(g);
        out.kind = G::Polygon;
        out.nodes = {qsFramePoint(f, 0.0, -f.ry), qsFramePoint(f, f.rx, f.ry),
                     qsFramePoint(f, -f.rx, f.ry)};
        out.rotationRad = f.rot;
        out.center = f.centre; // carried frame (see qsFrameOf)
        out.radiusX = f.rx;
        out.radiusY = f.ry;
    } else if (typeName == QLatin1String("Rectangle")) {
        const QsFrame f = qsFrameOf(g);
        out.kind = G::Polygon;
        out.nodes = {qsFramePoint(f, -f.rx, -f.ry),
                     qsFramePoint(f, f.rx, -f.ry),
                     qsFramePoint(f, f.rx, f.ry),
                     qsFramePoint(f, -f.rx, f.ry)};
        out.rotationRad = f.rot; // rotated ellipse -> ROTATED rectangle
        out.center = f.centre;   // carried frame (see qsFrameOf)
        out.radiusX = f.rx;
        out.radiusY = f.ry;
    } else if (typeName == QLatin1String("Polygon")) {
        out.kind = G::Polygon;
        if (g.kind != G::Ellipse && g.nodes.size() >= 3) {
            // Keep the fitted vertices (intentional irregularity survives);
            // the count selector this activation reveals is the explicit way
            // to a regular N-gon. Nothing is transformed, so nothing drifts.
            out.nodes = g.nodes;
            out.rotationRad = g.rotationRad;
            out.center = g.center; // keep whatever frame g carried
            out.radiusX = g.radiusX;
            out.radiusY = g.radiusY;
        } else {
            const QsFrame f = qsFrameOf(g);
            out.nodes = qsFramePolygon(f, 6);
            out.rotationRad = f.rot;
            out.center = f.centre; // carried frame (see qsFrameOf)
            out.radiusX = f.rx;
            out.radiusY = f.ry;
        }
    } else {
        return;
    }
    if (!out.isValid())
        return;
    m_qsGeometry = out;
    applyQuickShapeGeometry();
    rebuildQuickShapeTypeBar();
    update();
}

// Editable nodes in CANVAS coordinates. Ellipse family: centre + the two
// axis handles (+ arc endpoints when the shape is open, so the deliberate
// gap stays directly editable). Vertex shapes: one node per vertex.
QVector<QPointF> DrawingCanvas::quickShapeNodes() const
{
    using G = quickshape::QuickShapeGeometry;
    if (m_qsGeometry.kind != G::Ellipse)
        return m_qsGeometry.nodes;
    QVector<QPointF> nodes;
    const qreal rot = m_qsGeometry.rotationRad;
    nodes << m_qsGeometry.center;
    nodes << m_qsGeometry.center
                 + QPointF(qCos(rot) * m_qsGeometry.radiusX,
                           qSin(rot) * m_qsGeometry.radiusX);
    nodes << m_qsGeometry.center
                 + QPointF(-qSin(rot) * m_qsGeometry.radiusY,
                           qCos(rot) * m_qsGeometry.radiusY);
    if (qAbs(m_qsGeometry.spanAngleRad) < 2.0 * M_PI - 0.02) {
        nodes << m_qsGeometry.ellipsePointAt(m_qsGeometry.startAngleRad);
        nodes << m_qsGeometry.ellipsePointAt(m_qsGeometry.startAngleRad
                                             + m_qsGeometry.spanAngleRad);
    }
    return nodes;
}

int DrawingCanvas::quickShapeNodeAt(const QPointF &widgetPos) const
{
    const QTransform T = viewTransform();
    const QVector<QPointF> nodes = quickShapeNodes();
    for (int i = 0; i < nodes.size(); ++i)
        if (QLineF(T.map(nodes.at(i)), widgetPos).length() <= 12.0)
            return i;
    return -1;
}

bool DrawingCanvas::quickShapeEditPress(const QPointF &widgetPos)
{
    const int hit = quickShapeNodeAt(widgetPos);
    if (hit >= 0) {
        m_qsNode = hit;
        update();
        return true;
    }
    // Tapping clearly outside the shape commits it and leaves edit mode
    // (activeShapeChanged(false) resets the editing state).
    const QRectF bounds = m_quickShape.overlayPath().boundingRect().adjusted(
        -m_brushToolSize - 24.0, -m_brushToolSize - 24.0,
        m_brushToolSize + 24.0, m_brushToolSize + 24.0);
    if (!bounds.contains(toCanvasF(widgetPos))) {
        m_quickShape.requestCommit();
        return true;
    }
    return true; // inside the shape but off-node: swallow, never draw
}

void DrawingCanvas::quickShapeEditMove(const QPointF &widgetPos)
{
    using G = quickshape::QuickShapeGeometry;
    if (m_qsNode < 0) { // idle hover feedback
        const int hover = quickShapeNodeAt(widgetPos);
        if (hover != m_qsHover) {
            m_qsHover = hover;
            update();
        }
        return;
    }
    const QPointF p = toCanvasF(widgetPos);
    auto wrapSpan = [](qreal span, qreal sign) {
        const qreal twoPi = 2.0 * M_PI;
        span = std::fmod(span, twoPi);
        if (sign >= 0.0 && span <= 0.0)
            span += twoPi;
        if (sign < 0.0 && span >= 0.0)
            span -= twoPi;
        return span;
    };
    if (m_qsGeometry.kind == G::Ellipse) {
        switch (m_qsNode) {
        case 0:
            m_qsGeometry.center = p;
            break;
        case 1: { // major-axis handle: radius + orientation
            const QPointF d = p - m_qsGeometry.center;
            m_qsGeometry.radiusX = qMax(2.0, QLineF(QPointF(), d).length());
            m_qsGeometry.rotationRad = qAtan2(d.y(), d.x());
            break;
        }
        case 2: { // minor-axis handle
            const QPointF d = p - m_qsGeometry.center;
            m_qsGeometry.radiusY = qMax(2.0, QLineF(QPointF(), d).length());
            m_qsGeometry.rotationRad = qAtan2(d.y(), d.x()) - M_PI / 2.0;
            break;
        }
        case 3: { // arc start: keep the far end fixed, gap follows
            const qreal end =
                m_qsGeometry.startAngleRad + m_qsGeometry.spanAngleRad;
            const qreal ns = m_qsGeometry.ellipseAngleOf(p);
            const qreal span = wrapSpan(end - ns, m_qsGeometry.spanAngleRad);
            if (qAbs(span) > 0.1) {
                m_qsGeometry.startAngleRad = ns;
                m_qsGeometry.spanAngleRad = span;
            }
            break;
        }
        case 4: { // arc end
            const qreal span =
                wrapSpan(m_qsGeometry.ellipseAngleOf(p)
                             - m_qsGeometry.startAngleRad,
                         m_qsGeometry.spanAngleRad);
            if (qAbs(span) > 0.1)
                m_qsGeometry.spanAngleRad = span;
            break;
        }
        default:
            break;
        }
    } else if (m_qsNode < m_qsGeometry.nodes.size()) {
        m_qsGeometry.nodes[m_qsNode] = p;
        // Hand-edited: the carried frame no longer describes the nodes —
        // clear it so conversions re-derive extents from the real shape.
        m_qsGeometry.radiusX = 0.0;
        m_qsGeometry.radiusY = 0.0;
    }
    applyQuickShapeGeometry();
}

void DrawingCanvas::quickShapeEditRelease()
{
    m_qsNode = -1;
    update();
}

// Double-click: on a node deletes it (respecting the minimum count); on a
// segment inserts a node at the projection. Ellipse-family shapes have
// parametric handles only. Always swallowed — never a brush stroke.
bool DrawingCanvas::quickShapeEditDoubleClick(const QPointF &widgetPos)
{
    using G = quickshape::QuickShapeGeometry;
    if (m_qsGeometry.kind == G::Ellipse)
        return true;
    const int minNodes = m_qsGeometry.kind == G::Polygon ? 3 : 2;
    const int hit = quickShapeNodeAt(widgetPos);
    if (hit >= 0) {
        if (m_qsGeometry.nodes.size() > minNodes) {
            m_qsGeometry.nodes.remove(hit);
            m_qsGeometry.name = m_qsGeometry.kind == G::Polygon
                ? QStringLiteral("Polygon")
                : (m_qsGeometry.nodes.size() == 2 ? QStringLiteral("Line")
                                                  : QStringLiteral("Polyline"));
            m_qsNode = -1;
            m_qsHover = -1;
            applyQuickShapeGeometry();
            rebuildQuickShapeTypeBar();
            update();
        }
        return true;
    }
    // Insert on the nearest segment within reach.
    const QPointF p = toCanvasF(widgetPos);
    const int nodeCount = m_qsGeometry.nodes.size();
    const int segments = m_qsGeometry.kind == G::Polygon ? nodeCount
                                                          : nodeCount - 1;
    int bestSegment = -1;
    qreal bestDist = m_brushToolSize / 2.0 + 10.0;
    QPointF bestPoint;
    for (int i = 0; i < segments; ++i) {
        const QPointF a = m_qsGeometry.nodes.at(i);
        const QPointF b = m_qsGeometry.nodes.at((i + 1) % nodeCount);
        const QPointF ab = b - a;
        const qreal len2 = QPointF::dotProduct(ab, ab);
        if (len2 < 1e-9)
            continue;
        const qreal t =
            qBound(0.0, QPointF::dotProduct(p - a, ab) / len2, 1.0);
        const QPointF proj = a + ab * t;
        const qreal dist = QLineF(proj, p).length();
        if (dist < bestDist) {
            bestDist = dist;
            bestSegment = i;
            bestPoint = proj;
        }
    }
    if (bestSegment >= 0) {
        m_qsGeometry.nodes.insert(bestSegment + 1, bestPoint);
        m_qsGeometry.name = m_qsGeometry.kind == G::Polygon
            ? QStringLiteral("Polygon") : QStringLiteral("Polyline");
        applyQuickShapeGeometry();
        rebuildQuickShapeTypeBar();
        update();
    }
    return true;
}

void DrawingCanvas::setQuickShapeEnabled(bool enabled)
{
    if (m_quickShapeEnabled == enabled)
        return;
    commitQuickShape(); // never strand a pending vector behind a toggle
    m_quickShapeEnabled = enabled;
}

// Lifecycle resolution (tool/layer/panel change, save, load, focus loss):
// bake a pending temporary shape through the brush engine; a stroke still
// being collected just detaches from recognition and finishes as ordinary
// freehand through the normal release path.
void DrawingCanvas::commitQuickShape()
{
    if (m_quickShape.hasActiveShape()) {
        // Writability pre-flight (repair stage 8). Mid-lifecycle (panel,
        // tool, or layer change already in motion) the shape cannot be kept
        // pending — but it is never discarded SILENTLY: the user is told
        // what was lost and why, per the no-silent-work-loss rule.
        if (!editableActiveLayer()) {
            m_quickShape.cancelActiveShape();
            update();
            QMessageBox::warning(this, QStringLiteral("QuickShape"),
                QStringLiteral("A pending QuickShape was discarded: its "
                               "target layer is locked or hidden, so it "
                               "could not be baked before this change."));
            return;
        }
        m_quickShape.requestCommit(); // synchronously replays + clears
    } else {
        m_quickShape.reset(); // never leave a stuck pointer/collect state
    }
}

void DrawingCanvas::cancelQuickShape()
{
    m_quickShape.cancelActiveShape();
}

void DrawingCanvas::undo()
{
    if (!m_undoStack)
        return;
    // A pending QuickShape is NOT yet document history (repair stage 7):
    // the first Undo cancels the temporary vector — it neither commits it
    // nor rewinds an older document command in the same action, and since
    // the vector never reached the stack, Redo cannot resurrect it. The
    // next Undo operates on real history normally. Both the toolbar button
    // and Ctrl+Z route through here, so the policy is single-sourced.
    if (m_quickShape.hasActiveShape()) {
        cancelQuickShape();
        return;
    }
    // Resolve any live interactive session first so history stays coherent:
    // a floating paste lands (as its own command) and a live transform
    // gesture COMMITS, becoming the top history entry — this undo then
    // reverses exactly that gesture. (Cancelling here used to discard the
    // gesture AND still rewind the PREVIOUS entry, silently un-toggling
    // visibility or collapsing layer-stack state the user never asked to
    // undo. An untouched box commits nothing, so plain undo is unaffected.)
    commitFloating();
    if (m_xformActive)
        commitTransform(false);
    m_undoStack->undo();
    // Move stays live: a fresh box around the RESTORED artwork, targeting
    // the full current row selection (multi-layer lifts included) — never a
    // stale or partial target.
    resetTransformBox();
}

// Re-apply the exact command that the last undo reversed.
void DrawingCanvas::redo()
{
    if (!m_undoStack)
        return;
    commitFloating();
    if (m_xformActive)
        commitTransform(false); // a live gesture clears the redo branch anyway
    m_undoStack->redo();
    resetTransformBox(); // fresh box around the re-applied artwork
}

void DrawingCanvas::clearCanvas()
{
    Layer *layer = editableActiveLayer();
    if (!layer)
        return;
    beginLayerEdit();
    if (!m_selectionPath.isEmpty()) {
        // An active selection scopes the clear: erase through the cached
        // antialiased mask (soft edge), leaving everything else untouched.
        const QRect r = m_selectionPath.boundingRect().toAlignedRect()
                            .intersected(layer->image.rect());
        if (!r.isEmpty()) {
            QPainter p(&layer->image);
            p.setCompositionMode(QPainter::CompositionMode_DestinationOut);
            p.drawImage(r.topLeft(), selectionMask(r));
            p.end();
        }
    } else {
        layer->image.fill(Qt::transparent); // clears the ACTIVE layer only
    }
    finalizeLayerEdit(QStringLiteral("Clear"));
    update();
    emit contentChanged();
}

// (It dragged the old View Controls bar by its grip; the bar is gone - the UI tidy-up round.)
bool DrawingCanvas::eventFilter(QObject *object, QEvent *event)
{
    return QWidget::eventFilter(object, event);
}

// Rebuild the below/above composite caches when the panel, active index, or
// stack size changed, or after invalidateComposite(). Accumulation matches
// the direct loop step for step (paper first, per-layer group-aware
// effective opacity, SourceOver) so the cached and direct paths render the
// same stack identically.
void DrawingCanvas::ensureComposite(const QHash<int, QRegion> *hidden)
{
    SANKO_REQUIRE_PANEL(); // only paintEvent calls this, after its own gate
    const int active = m_panel ? m_panel->activeLayerIndex : -1;
    const int count = m_panel ? m_panel->layers.size() : 0;
    // (Round 4E1b: and the hidden parts they leave out - none outside a Depth-Tested scene.)
    const QVector<quint64> hiddenKey = hidden ? m_hiddenParts.key : QVector<quint64>();
    if (m_compValid && m_compPanel == m_panel && m_compActive == active
        && m_compCount == count && m_compHiddenKey == hiddenKey)
        return;
    ++m_compBuilds; // (round 4E2: the front-on view's set is drawn anew with it)
    ensurePanelCpuCoherent(m_panel, BrushCoherenceTrigger::CompositeCache);
    const QSize cs = canvasSize();
    if (m_compBelow.size() != cs) { // allocate once, reuse across rebuilds
        m_compBelow = QImage(cs, QImage::Format_ARGB32_Premultiplied);
        m_compAbove = QImage(cs, QImage::Format_ARGB32_Premultiplied);
    }
    m_compBelow.fill(Qt::white); // the paper
    m_compAbove.fill(Qt::transparent);
    if (m_panel) {
        QPainter below(&m_compBelow);
        QPainter above(&m_compAbove);
        below.setRenderHint(QPainter::SmoothPixmapTransform, true);
        above.setRenderHint(QPainter::SmoothPixmapTransform, true);
        // THE STAGE BACKGROUND (batch E): over the paper and the Background layer, before the
        // first drawing layer - in this cache unless the Background layer itself is the
        // live one (paintEvent tints after it).
        bool paperDone = !m_panel->layers.isEmpty() && active == 0
            && m_panel->layers.at(0).type == QLatin1String("background");
        for (int i = 0; i < m_panel->layers.size(); ++i) {
            if (!paperDone && m_panel->layers.at(i).type != QLatin1String("background")) {
                tintPaper(below, QRectF(QPointF(0, 0), QSizeF(cs)));
                paperDone = true;
            }
            if (i == active)
                continue; // the live layer is drawn between the caches
            const Layer &layer = m_panel->layers.at(i);
            if (isGroupLayer(layer))
                continue;
            const double effOpacity = m_panel->layerEffectiveOpacity(layer);
            if (!m_panel->layerEffectivelyVisible(layer)
                || layer.image.isNull() || effOpacity <= 0.0)
                continue;
            QPainter &p = i < active ? below : above;
            p.setOpacity(effOpacity);
            // A DEPTH-TESTED SCENE (round 4E1b, the user's answer 5 to Figma C4-6): a drawing that hides, without
            // its part a nearer 3D model covers at the base framing.
            const auto h = hidden ? hidden->constFind(i) : QHash<int, QRegion>::const_iterator();
            if (hidden && h != hidden->cend()) {
                p.save();
                p.setClipRegion(QRegion(QRect(QPoint(0, 0), cs)) - *h);
                p.drawImage(0, 0, layer.image);
                p.restore();
            } else {
                p.drawImage(0, 0, layer.image);
            }
        }
        if (!paperDone) // only the Background layer: the paper over it all the same
            tintPaper(below, QRectF(QPointF(0, 0), QSizeF(cs)));
    }
    m_compValid = true;
    m_compPanel = m_panel;
    m_compActive = active;
    m_compCount = count;
    m_compHiddenKey = hiddenKey;
}

const QHash<int, QRegion> *DrawingCanvas::drawingViewHidden()
{
    // Only a scene with the 3D camera, its drawings Depth-Tested, and a 3D model in the panel (the cheap test first).
    if (!m_panel || !m_depthTestedScene || !shotcam::panelHasModels(*m_panel))
        return nullptr;
    const DepthTestedScene scene = m_depthTestedScene();
    if (!scene.on)
        return nullptr;
    const shotcam::Stage st = stage();
    const QSize cs = canvasSize();
    if (st.frame.isEmpty() || cs.isEmpty())
        return nullptr;
    const shotcam::World &world = scene.world;
    // Everything the hidden parts depend on - the set, each drawing's Depth, way and choice, the stage - and nothing of
    // the drawings' pixels, so that a stroke never works them out again.
    auto bits = [](double d) {
        quint64 b = 0;
        memcpy(&b, &d, sizeof(b));
        return b;
    };
    QVector<quint64> key;
    key << m_panel->uid.value() << quint64(cs.width()) << quint64(cs.height()) << quint64(st.frame.width())
        << quint64(st.frame.height()) << quint64(st.origin.x()) << quint64(st.origin.y()) << bits(world.plane)
        << bits(world.lens) << quint64(world.frame.width()) << quint64(world.frame.height()) << bits(world.centre.x())
        << bits(world.centre.y());
    for (const Layer &layer : m_panel->layers) {
        key << quint64(qHash(layer.id)) << quint64(m_panel->layerDrawn(layer) ? 1 : 0) << quint64(layer.is3D() ? 1 : 0)
            << bits(m_panel->effectiveParallax(layer)) << quint64(shotcam::hides3DOf(*m_panel, layer) + 2)
            << quint64(shotcam::cardWayOf(*m_panel, layer)) << quint64(qHash(layer.groupId));
        if (const Layer *folder = m_panel->groupOf(layer)) { // a folder's card sits where the folder's does
            key << quint64(folder->floorOnModel ? 1 : 0) << bits(folder->cardFloor);
            for (double s : folder->surface)
                key << bits(s);
            key << quint64(qHash(folder->surfaceModel)); // and the model it rides (round 4F)
            for (double s : folder->surfaceOnModel)
                key << bits(s);
        }
        key << quint64(layer.floorOnModel ? 1 : 0) << bits(layer.cardFloor);
        for (double s : layer.surface)
            key << bits(s);
        key << quint64(qHash(layer.surfaceModel)); // the model it rides (round 4F)
        for (double s : layer.surfaceOnModel)
            key << bits(s);
        if (shotcam::cardWayOf(*m_panel, layer) != shotcam::CardWay::Stands) { // and where its way was chosen (4E2b)
            const QRectF place = shotcam::wayPlaceOf(*m_panel, layer);
            key << bits(place.x()) << bits(place.y()) << bits(place.width()) << bits(place.height());
        }
        if (layer.is3D()) {
            const Layer::Model3D &m = layer.model;
            key << quint64(qHash(m.file)) << bits(m.orbit) << bits(m.tilt) << bits(m.roll) << bits(m.lens)
                << bits(m.distance) << bits(m.x) << bits(m.y) << bits(m.scale);
        }
    }
    if (key != m_hiddenParts.key) {
        m_hiddenParts = HiddenParts();
        m_hiddenParts.key = key;
        ++m_hiddenBuilds;
        // The panel as drawn: nothing walks, nothing moves (the Drawing view draws every layer where it was drawn).
        Panel still = *m_panel;
        for (Layer &layer : still.layers)
            layer.animate = false;
        // The base framing: the camera that sees the stage's frame front-on, the frame where the canvas has it.
        shotcam::View3D base;
        base.world = world;
        base.camera = shotcam::from2D(shotcam::toCameraSpace(still, shotcam::neutral(st)), world);
        base.depthTested = true;
        const QPointF c = st.frameCentre();
        const QRectF frame(c.x() - st.frame.width() / 2.0, c.y() - st.frame.height() / 2.0, st.frame.width(),
                           st.frame.height());
        const QHash<int, QImage> masks = shotcam::hidden3D(still, st, base, cs, frame);
        for (auto it = masks.cbegin(); it != masks.cend(); ++it) {
            // 255 where hidden (Format_Grayscale8): to a region - the half way the line between - row by row, each run
            // of hidden pixels one rectangle a pixel high (y-x sorted, none touching: as QRegion::setRects asks).
            // (Not through QBitmap::fromImage: a createMaskFromColor mask has the colour table black, white, which
            // fromImage turns inside out - the 4E1b slice's first run drew the cards only behind the statue.)
            const QImage mono = it.value().convertToFormat(QImage::Format_Grayscale8);
            QVector<QRect> runs;
            for (int y = 0; y < mono.height(); ++y) {
                const uchar *row = mono.constScanLine(y);
                for (int x = 0; x < mono.width();) {
                    if (row[x] < 128) {
                        ++x;
                        continue;
                    }
                    const int from = x;
                    while (x < mono.width() && row[x] >= 128)
                        ++x;
                    runs.append(QRect(from, y, x - from, 1));
                }
            }
            QRegion region;
            region.setRects(runs.constData(), int(runs.size()));
            if (!region.isEmpty()) {
                m_hiddenParts.regions.insert(it.key(), region);
                m_hiddenParts.any = true;
            }
        }
    }
    return m_hiddenParts.any ? &m_hiddenParts.regions : nullptr;
}

// --- Workspace grid (gutter-only, screen-space) ----------------------------
// Pure view state: the setters repaint but touch no layer pixels, no undo,
// no save/load, no thumbnails, and do NOT invalidate the composite caches
// (m_compValid is deliberately left alone — the caches hold canvas-space
// pixels the grid never enters).

void DrawingCanvas::loadGridSettings()
{
    const QSettings s = sankoSettings();
    const QString k = QStringLiteral("canvas/grid/v1/");
    m_gridVisible = s.value(k + QStringLiteral("visible"), false).toBool();
    const int style = s.value(k + QStringLiteral("style"), 0).toInt();
    m_gridStyle = (style >= 0 && style <= 3) ? GridStyle(style)
                                             : GridStyle::Square;
    QColor gc(s.value(k + QStringLiteral("gridColor"),
                      QStringLiteral("#2a2a2a")).toString());
    if (gc.isValid())
        m_gridColor = gc;
    QColor bg(s.value(k + QStringLiteral("gutterColor"),
                      QStringLiteral("#0a0a0a")).toString());
    if (bg.isValid())
        m_gutterColor = bg;
    // The stage background on the canvas (batch E): white until chosen.
    const QColor paper(s.value(QStringLiteral("canvas/stage/v1/paperColor"), QStringLiteral("#ffffff")).toString());
    m_paperColor = paper.isValid() ? paper : QColor(Qt::white);
    m_gridTileDirty = true;
}

void DrawingCanvas::saveGridSettings() const
{
    QSettings s = sankoSettings();
    const QString k = QStringLiteral("canvas/grid/v1/");
    s.setValue(k + QStringLiteral("visible"), m_gridVisible);
    s.setValue(k + QStringLiteral("style"), int(m_gridStyle));
    s.setValue(k + QStringLiteral("gridColor"), m_gridColor.name());
    s.setValue(k + QStringLiteral("gutterColor"), m_gutterColor.name());
}

void DrawingCanvas::setGridVisible(bool on)
{
    if (m_gridVisible == on)
        return;
    m_gridVisible = on;
    saveGridSettings();
    update();
}

void DrawingCanvas::setGridStyle(GridStyle style)
{
    if (m_gridStyle == style)
        return;
    m_gridStyle = style;
    m_gridTileDirty = true;
    saveGridSettings();
    update();
}

void DrawingCanvas::setGridColor(const QColor &color)
{
    if (!color.isValid() || m_gridColor == color)
        return;
    m_gridColor = color;
    m_gridTileDirty = true;
    saveGridSettings();
    update();
}

void DrawingCanvas::setGutterColor(const QColor &color)
{
    if (!color.isValid() || m_gutterColor == color)
        return;
    m_gutterColor = color;
    saveGridSettings();
    update();
}

// --- The stage background (batch E, Figma E-1; option A, on screen only) ---------------
// The paper's colour on the canvas alone: multiplied over the white Background layer (and
// the white under it) where the canvas draws them - the composite cache, the direct loop,
// the live Background layer - so white becomes the colour and no layer changes. Thumbnails,
// the strip, the film and every export are drawn elsewhere, on white, as before. The Camera
// tool's depth view shows it too (2026-11-17: batch E's hand test chose Dark Grey there and
// the canvas stayed white): shotcam::drawStage takes the colour from the canvas alone. The
// Eyedropper stays on white: it reads the artwork's own colours.
void DrawingCanvas::setPaperColor(const QColor &color)
{
    if (!color.isValid() || m_paperColor == color)
        return;
    m_paperColor = color;
    sankoSettings().setValue(QStringLiteral("canvas/stage/v1/paperColor"), color.name());
    m_compValid = false; // the cache holds the paper
    update();
}

void DrawingCanvas::tintPaper(QPainter &p, const QRectF &rect) const
{
    if (!m_paperColor.isValid() || m_paperColor == QColor(Qt::white))
        return;
    p.save();
    p.setOpacity(1.0);
    p.setCompositionMode(QPainter::CompositionMode_Multiply);
    p.fillRect(rect, m_paperColor);
    p.restore();
}

void DrawingCanvas::addStageBackgroundMenu(QMenu *parent)
{
    QMenu *menu = parent->addMenu(tr("Stage Background"));
    menu->setObjectName(QStringLiteral("stageBackgroundMenu"));
    // Filled as it opens: ticked as chosen now, wherever it was chosen.
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        const struct { const char *name; const char *hex; } presets[] = {
            {"White (default)", "#ffffff"}, {"Warm White", "#f4efe6"}, {"Light Grey", "#d6d6d6"},
            {"Mid Grey", "#9a9a9a"},        {"Dark Grey", "#4a4a4a"},  {"Charcoal", "#262626"},
        };
        bool preset = false;
        for (const auto &def : presets) {
            const QColor c(def.hex);
            QPixmap chip(12, 12);
            chip.fill(c);
            {
                QPainter cp(&chip);
                cp.setPen(QColor(0x3a, 0x3a, 0x45));
                cp.drawRect(0, 0, 11, 11);
            }
            QAction *a = menu->addAction(QIcon(chip), tr(def.name));
            a->setObjectName(QStringLiteral("stageBackgroundPreset"));
            a->setCheckable(true);
            a->setChecked(m_paperColor == c);
            preset = preset || m_paperColor == c;
            connect(a, &QAction::triggered, this, [this, c] { setPaperColor(c); });
        }
        menu->addSeparator();
        QAction *custom = menu->addAction(tr("Custom..."));
        custom->setObjectName(QStringLiteral("stageBackgroundCustom"));
        custom->setCheckable(true);
        custom->setChecked(!preset);
        connect(custom, &QAction::triggered, this, [this] {
            const QColor c = m_paperPickForTest ? m_paperPickForTest(m_paperColor)
                                                : pickColor(m_paperColor, tr("Stage Background"));
            if (c.isValid())
                setPaperColor(c);
        });
    });
}

void DrawingCanvas::ensureGridTile()
{
    // One kGridSpacing^2 tile, rebuilt only when style or colour changes;
    // paintEvent blits it with drawTiledPixmap over just the update region,
    // so the per-repaint cost is a clipped pattern fill.
    if (!m_gridTileDirty && !m_gridTile.isNull())
        return;
    m_gridTileDirty = false;
    const int s = kGridSpacing;
    m_gridTile = QPixmap(s, s);
    m_gridTile.fill(Qt::transparent);
    QPainter p(&m_gridTile);
    const QVector<QPoint> corners{QPoint(0, 0), QPoint(s, 0), QPoint(0, s),
                                  QPoint(s, s)};
    switch (m_gridStyle) {
    case GridStyle::Square:
        // Full 1px lines along the tile's top and left edges; tiling
        // completes them into continuous rules every 25px.
        p.setPen(QPen(m_gridColor, 1));
        p.drawLine(0, 0, s - 1, 0);
        p.drawLine(0, 0, 0, s - 1);
        break;
    case GridStyle::Dashed: {
        // Same rules, dashed. 3-on/2-off = period 5, which divides the 25px
        // tile exactly, so the pattern tiles without a seam or phase jump.
        QPen pen(m_gridColor, 1);
        pen.setDashPattern({3.0, 2.0});
        p.setPen(pen);
        p.drawLine(0, 0, s - 1, 0);
        p.drawLine(0, 0, 0, s - 1);
        break;
    }
    case GridStyle::Cross:
        // A 7px + at every intersection, nothing between them. Drawn at all
        // four tile corners (clipped); tiling reassembles whole crosses.
        p.setPen(QPen(m_gridColor, 1));
        for (const QPoint &c : corners) {
            p.drawLine(c.x() - 3, c.y(), c.x() + 3, c.y());
            p.drawLine(c.x(), c.y() - 3, c.x(), c.y() + 3);
        }
        break;
    case GridStyle::Dot:
        // A 3px antialiased dot at every intersection.
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(m_gridColor);
        for (const QPoint &c : corners)
            p.drawEllipse(QPointF(c), 1.5, 1.5);
        break;
    }
}

bool DrawingCanvas::viewInteractionActive() const
{
    // Every pointer state machine that must not be interrupted by a popup:
    // live strokes (engine brush and classic tools), panning, selection
    // drags (marquee/lasso/polygon), any transform-box drag, and Edit Shape
    // mode.
    return m_brushStroke || m_strokeMask != StrokeMaskNone
        || m_panning || m_selDrag || m_selOutlineDrag
        || !m_polygonPts.isEmpty() || m_xformMode != XNone || m_qsEditing
        || m_camDrag >= 0;
}

QMenu *DrawingCanvas::buildGridMenu()
{
    auto *menu = new QMenu(this);

    QAction *show = menu->addAction(tr("Show Grid"));
    show->setCheckable(true);
    show->setChecked(m_gridVisible);
    show->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Apostrophe));
    connect(show, &QAction::toggled, this,
            [this](bool on) { setGridVisible(on); });

    menu->addSeparator();
    auto *styleGroup = new QActionGroup(menu);
    const struct { const char *name; GridStyle style; } styles[] = {
        {"Square", GridStyle::Square},
        {"Cross", GridStyle::Cross},
        {"Dot", GridStyle::Dot},
        {"Dashed", GridStyle::Dashed},
    };
    for (const auto &def : styles) {
        QAction *a = menu->addAction(tr(def.name));
        a->setCheckable(true);
        a->setChecked(m_gridStyle == def.style);
        a->setActionGroup(styleGroup);
        const GridStyle st = def.style;
        connect(a, &QAction::triggered, this, [this, st] {
            setGridStyle(st);
            setGridVisible(true); // picking a style implies wanting to see it
        });
    }

    menu->addSeparator();
    QMenu *colorMenu = menu->addMenu(tr("Grid Colour"));
    colorMenu->setObjectName(QStringLiteral("gridColourMenu"));
    const struct { const char *name; const char *hex; } gridColors[] = {
        {"Dim Grey (default)", "#2a2a2a"}, {"Grey", "#4d4d4d"},
        {"Light Grey", "#9a9a9a"},         {"White", "#ffffff"},
        {"Sanko Accent", "#7c6ef6"},
    };
    for (const auto &def : gridColors) {
        QAction *a = colorMenu->addAction(tr(def.name));
        a->setCheckable(true);
        a->setChecked(m_gridColor == QColor(def.hex));
        const QColor c(def.hex);
        connect(a, &QAction::triggered, this, [this, c] { setGridColor(c); });
    }
    QAction *custom = colorMenu->addAction(tr("Custom..."));
    connect(custom, &QAction::triggered, this, [this] {
        const QColor c = pickColor(m_gridColor, tr("Grid Colour"));
        if (c.isValid())
            setGridColor(c);
    });

    QMenu *bgMenu = menu->addMenu(tr("Gutter Background"));
    bgMenu->setObjectName(QStringLiteral("gutterBackgroundMenu"));
    const struct { const char *name; const char *hex; } gutterColors[] = {
        {"Dark (default)", "#0a0a0a"}, {"Charcoal", "#1f1f1f"},
        {"Dark Grey", "#2b2b2b"},      {"Mid Grey", "#4d4d4d"},
        {"Silver", "#b3b3b3"},         {"Light", "#e8e8e8"},
    };
    bool gutterPreset = false;
    for (const auto &def : gutterColors) {
        QAction *a = bgMenu->addAction(tr(def.name));
        a->setCheckable(true);
        a->setChecked(m_gutterColor == QColor(def.hex));
        gutterPreset = gutterPreset || m_gutterColor == QColor(def.hex);
        const QColor c(def.hex);
        connect(a, &QAction::triggered, this, [this, c] { setGutterColor(c); });
    }
    // Custom... (COLOUR-1, the user's word 2026-11-18: Gutter Background gets one too), ticked
    // when the gutter is none of the presets - as Stage Background's.
    bgMenu->addSeparator();
    QAction *gutterCustom = bgMenu->addAction(tr("Custom..."));
    gutterCustom->setObjectName(QStringLiteral("gutterBackgroundCustom"));
    gutterCustom->setCheckable(true);
    gutterCustom->setChecked(!gutterPreset);
    connect(gutterCustom, &QAction::triggered, this, [this] {
        const QColor c = pickColor(m_gutterColor, tr("Gutter Background"));
        if (c.isValid())
            setGutterColor(c);
    });
    addStageBackgroundMenu(menu); // beside it (batch E): the stage's own colour
    return menu;
}

void DrawingCanvas::contextMenuEvent(QContextMenuEvent *event)
{
    // The grid menu opens anywhere over the canvas widget — gutter OR paper:
    // at high zoom the paper can fill the viewport, and right-click has no
    // other job here. Never mid-interaction: a popup would orphan the
    // pointer state machine's release event.
    if (viewInteractionActive()) {
        event->ignore();
        return;
    }
    QMenu *menu = buildGridMenu();
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->popup(event->globalPos());
    event->accept();
}

void DrawingCanvas::paintEvent(QPaintEvent *event)
{
    // Batch G: anything that repaints the canvas - a zoom, a resize, the selection, R, the
    // Quick Shape modes - may change the circle's size or the cursor: both follow here.
    refreshToolCursor();
    // ...and the status bar's note (batch I-1b round 1): whatever repainted may change the
    // tool's own note, as it changed the chips the canvas used to draw.
    queueNoteBarSync();
    QPainter painter(this);
    // Gutter background + optional workspace grid, both SCREEN-SPACE: painted
    // before the world transform so they are fixed to the viewport — they
    // never pan, zoom, or rotate with the artwork, and the constant 25px
    // spacing means there is no low-zoom moire to subdivide away. The paper
    // is composited OPAQUE on top (both the composite caches and the direct
    // path start from a solid white fill covering the full canvas rect), so
    // the grid can never show through the document, whatever the layer
    // stack's visibility or alpha — no clipping geometry needed.
    painter.fillRect(rect(), m_gutterColor);
    if (m_gridVisible) {
        ensureGridTile();
        const QRect er = event->rect(); // draw only the update region; the
        // pattern phase keeps the tile anchored to the widget origin.
        painter.drawTiledPixmap(er, m_gridTile,
                                QPointF(er.x() % kGridSpacing,
                                        er.y() % kGridSpacing));
    }

    if (!m_panel) {
        painter.setPen(QColor("#555555"));
        painter.drawText(rect(), Qt::AlignCenter,
                         QStringLiteral("Select a panel to start drawing"));
        return;
    }

    // EXPLORE VIEW and TOP VIEW (round 4D): the whole canvas is the set, not the panel - none of what follows.
    m_setViewPainted.clear();
    m_planOutlined.clear(); // (round 4E1b: only Top View's paint outlines)
    if (m_setView != SetView::Camera) {
        if (const ShotCameraView v = shotCameraView(); setViewNow(v) != SetView::Camera) {
            m_cam3DViewPainted = false;
            m_cam3DRingsPainted = false;
            const MotionView motion = motionView();
            paintSetView(painter, v, motion.valid ? motion.at : 0.0);
            return;
        }
    }

    const QSize cs = canvasSize();
    const QRectF canvasR(0, 0, cs.width(), cs.height());
    const QRect canvasRi(0, 0, cs.width(), cs.height());
    const QTransform T = viewTransform(); // canvas -> widget (zoom+pan+rotate+flip)
    // The update region in CANVAS space (from the paint event — the painter's
    // clipBoundingRect() reports only user clips, so it is empty in normal
    // backing-store paints as well as grab()/render() passes). The live
    // stroke previews compose only this region; the dirty-region updates
    // keep it a small rect per input event during large-brush strokes.
    const QRect strokeClipC = T.inverted()
                                  .mapRect(QRectF(event->rect()))
                                  .toAlignedRect()
                                  .adjusted(-2, -2, 2, 2)
                                  .intersected(canvasRi);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setRenderHint(QPainter::Antialiasing, true);

    // Everything canvas-anchored is drawn in CANVAS coordinates through T, so
    // it zooms/rotates/flips together with the artwork.
    painter.save();
    painter.setWorldTransform(T);
    // The document is ONE surface, but its stack is drawn as several
    // full-canvas quads (paper/compBelow, the active layer, compAbove) sharing
    // identical geometry. Antialiased, each quad carries its own partial edge
    // coverage a, so the stack composites in SCREEN space and the paper leaks
    // through the layers above it at weight a(1-a) — up to 25% white along the
    // outermost row/column. That is the border gap: with a (20,20,20) stroke on
    // a boundary landing at device y=349.69 the edge pixel measured 61,61,61,
    // matching 255*a(1-a) exactly. It only appears when the boundary falls on a
    // FRACTIONAL device coordinate, which is why integer 100%/400% tests missed
    // it while the 0.85 startup zoom and any rotation show it.
    //
    // Aliasing the content quads makes every layer cover exactly the same
    // device pixels, so the stack composites as the single surface it is and no
    // leak is possible at any zoom, pan or angle. Interior quality is untouched
    // — SmoothPixmapTransform still does the bilinear filtering; this hint only
    // governs the quad's own outline. The tradeoff is that a ROTATED document
    // edge is now hard rather than feathered; the antialiased frame outline
    // drawn just outside it carries the smooth boundary instead.
    painter.setRenderHint(QPainter::Antialiasing, false);

    // White paper, then every VISIBLE layer bottom-to-top with its opacity.
    // Light-table ghosts are drawn ONCE on the paper, just after the
    // background/paper layer and before the drawing layers.
    // ONE layer's pixels (transform session in-place preview, live stroke
    // previews, or the plain image) — shared by the cached and direct paths
    // below so both render identically.
    auto paintLayerContent = [&](const Layer &layer, double effOpacity) {
        painter.setOpacity(effOpacity);
        if (m_xformActive && !m_xformBufs.isEmpty()
            && m_xformLayerIds.contains(layer.id)) {
            // Live transform session: the MODEL keeps the committed pixels
            // (single source of truth); the view shows the precomputed
            // source-subtracted layer (built once at lift, not per frame)
            // and draws THIS layer's transformed buffer right here, at the
            // layer's real z-position — the Move tool never brings the
            // edited layer to the front, not even temporarily. A layer
            // hidden or deleted mid-session simply stops painting.
            const int bi = m_xformLayerIds.indexOf(layer.id);
            if (bi >= 0 && bi < m_xformHoles.size())
                painter.drawImage(0, 0, m_xformHoles.at(bi));
            if (bi >= 0 && bi < m_xformBufs.size()) {
                // Past the stage, faint: the layer's kept art, or where this move
                // would keep it (batch B1, Q-B2).
                const QImage &buffer = m_xformBufs.at(bi);
                paintStageAndKept(painter, QRectF(landedBounds(buffer)), [&] {
                    painter.save();
                    if (m_warpDirty) {
                        paintWarpedBuffer(painter, 4.0, buffer);
                    } else {
                        painter.setWorldTransform(boxTransform(), true);
                        painter.drawImage(0, 0, buffer);
                    }
                    painter.restore();
                });
            }
            return;
        }
        const bool liveStroke = m_strokeMask != StrokeMaskNone
            && &layer == m_panel->activeLayer();
        {
            // ERASE-AWARE layer draw. An in-flight (or pending-publish)
            // ERASE stroke must show REMOVAL: the layer's contribution is
            // the carved image, so the carve region is clipped OUT of the
            // plain draw here and the carved pixels are drawn in the
            // preview blocks below. Paint strokes and idle frames take the
            // exact previous path. (This was the quiet hazard of the
            // eraser-to-engine move: the engine preview holds the stroke
            // as pixels drawn OVER, the opposite of what erasing shows.)
            const bool activeHere = &layer == m_panel->activeLayer();
            const TiledImage *preview =
                activeHere ? m_paintEngine.previewTiles() : nullptr;
            const bool livePreview =
                preview && preview->allocatedTileCount() > 0;
            const bool eraseLive = livePreview
                && m_paintEngine.brush().eraseMode() && !strokeClipC.isEmpty();
            const bool erasePending = activeHere && !livePreview
                && m_pendingPreviewErase && !m_pendingPreview.isNull()
                && m_pendingPreviewRect.intersects(strokeClipC);
            const QRect carveRect = eraseLive
                ? strokeClipC
                : (erasePending ? m_pendingPreviewRect : QRect());
            if (carveRect.isEmpty()) {
                painter.drawImage(0, 0, layer.image);
            } else {
                painter.save();
                painter.setClipRegion(
                    QRegion(0, 0, layer.image.width(), layer.image.height())
                        - QRegion(carveRect),
                    Qt::IntersectClip);
                painter.drawImage(0, 0, layer.image);
                painter.restore();
            }
            if (activeHere) {
                // Live stroke preview: the tiles are composed into ONE
                // region image and drawn with a single drawImage. Drawing
                // each 256px tile as its own quad under the scaled/rotated
                // view transform made every tile edge a filtering seam, and
                // a tile skipped by one partial repaint but blended by the
                // next made those seams clip-dependent — a flickering grid.
                // One quad has no interior boundaries, and strokeClipC's 2px
                // margin past the update rect keeps the composite's own edge
                // fringe outside the repainted area.
                if (livePreview && !strokeClipC.isEmpty()) {
                    // Brushes over 256 px rasterize their preview at 1/k
                    // scale (see SankoPaintHostAdapter::beginStroke): the
                    // tiles are then in PREVIEW space and are scaled back
                    // up here. k == 1 is the exact previous path.
                    const int k = m_paintEngine.previewScale();
                    // The preview's tiles under a canvas rect, as one canvas-space image
                    // of that rect (null when no tile lies under it). A function since
                    // batch H: Symmetry composes a second rect, the clip's reflection.
                    auto composePreview = [&](const QRect &clipC) {
                        const QRect clipP = k == 1
                            ? clipC
                            : QRect(clipC.x() / k - 1,
                                    clipC.y() / k - 1,
                                    clipC.width() / k + 3,
                                    clipC.height() / k + 3);
                        QImage comp;
                        for (auto it = preview->allocatedTiles().cbegin();
                             it != preview->allocatedTiles().cend(); ++it) {
                            const QRect tileRect =
                                TiledImage::tileLayerRect(it.key());
                            const QRect isect = tileRect.intersected(clipP);
                            if (isect.isEmpty())
                                continue;
                            if (comp.isNull()) {
                                comp = QImage(clipP.size(),
                                              QImage::Format_ARGB32_Premultiplied);
                                comp.fill(Qt::transparent);
                            }
                            QPainter cp(&comp);
                            cp.drawImage(isect.topLeft() - clipP.topLeft(),
                                         it.value(),
                                         isect.translated(-tileRect.topLeft()));
                        }
                        if (!comp.isNull() && k > 1) {
                            // Bilinear upscale to canvas space, then cut to the
                            // clip so the mask and draw below see exactly what
                            // the k == 1 path would hand them.
                            QImage up(clipC.size(),
                                      QImage::Format_ARGB32_Premultiplied);
                            up.fill(Qt::transparent);
                            QPainter upPainter(&up);
                            upPainter.setRenderHint(
                                QPainter::SmoothPixmapTransform, true);
                            upPainter.drawImage(
                                QRectF(QPointF(clipP.topLeft()) * k
                                           - QPointF(clipC.topLeft()),
                                       QSizeF(clipP.size()) * k),
                                comp);
                            upPainter.end();
                            comp = up;
                        }
                        return comp;
                    };
                    QImage comp = composePreview(strokeClipC);
                    if (m_strokeMirrorAxis >= 0) {
                        // SYMMETRY (batch H): THE MIRROR IMAGE, LIVE. What the preview
                        // holds under this clip's reflection, flipped left-right, lands
                        // exactly on the clip - laid over the stroke's own preview, as
                        // the commit lays the mirror image over the stroke (an erase
                        // stroke's coverage the same way: either side's carves). The
                        // preview has tiles on the canvas only, so nothing is mirrored
                        // from off the paper or onto it from there - the commit's rule.
                        const QImage other =
                            composePreview(mirroredRect(strokeClipC, m_strokeMirrorAxis));
                        if (!other.isNull()) {
                            const QImage flipped = other.flipped(Qt::Horizontal);
                            if (comp.isNull()) {
                                comp = flipped;
                            } else {
                                QPainter mp(&comp);
                                mp.drawImage(0, 0, flipped);
                            }
                        }
                    }
                    if (!comp.isNull()) {
                        if (!m_selectionPath.isEmpty()) {
                            QPainter maskPainter(&comp);
                            maskPainter.setCompositionMode(
                                QPainter::CompositionMode_DestinationIn);
                            maskPainter.drawImage(QPoint(),
                                                  cachedSelectionMask(),
                                                  strokeClipC);
                        }
                        if (eraseLive) {
                            // The carved region: layer pixels minus the
                            // stroke's coverage (comp's alpha), the same
                            // "layer minus capped stroke" the classic
                            // eraser previewed and the publish will bake.
                            QImage temp = layer.image.copy(strokeClipC);
                            QPainter tp(&temp);
                            tp.setCompositionMode(
                                QPainter::CompositionMode_DestinationOut);
                            tp.drawImage(0, 0, comp);
                            tp.end();
                            painter.drawImage(strokeClipC.topLeft(), temp);
                        } else {
                            painter.drawImage(strokeClipC.topLeft(), comp);
                        }
                    }
                } else if (!livePreview && !m_pendingPreview.isNull()
                           && m_pendingPreviewRect.intersects(strokeClipC)) {
                    // Commit in flight: the frozen preview bridges the gap
                    // between finishStrokeWork() dropping the live tiles
                    // and the async publish landing in layer.image, so the
                    // stroke never vanishes after release. For an ERASE
                    // stroke the frozen image is the COVERAGE, and the
                    // bridge shows the carved layer, never the coverage.
                    if (m_pendingPreviewErase) {
                        QImage temp = layer.image.copy(m_pendingPreviewRect);
                        QPainter tp(&temp);
                        tp.setCompositionMode(
                            QPainter::CompositionMode_DestinationOut);
                        tp.drawImage(0, 0, m_pendingPreview);
                        tp.end();
                        painter.drawImage(m_pendingPreviewRect.topLeft(),
                                          temp);
                    } else {
                        painter.drawImage(m_pendingPreviewRect.topLeft(),
                                          m_pendingPreview);
                    }
                }
            }
            if (liveStroke && m_strokeMask == StrokeMaskPaint) {
                // Live paint preview: the mask-capped stroke over the layer,
                // update-region-bounded like the erase preview above.
                const QRect region = strokeClipC;
                if (!region.isEmpty()) {
                    QImage s = m_strokeBuf.copy(region);
                    QPainter sp(&s);
                    sp.setCompositionMode(
                        QPainter::CompositionMode_DestinationIn);
                    sp.drawImage(QPoint(0, 0), cachedSelectionMask(), region);
                    sp.end();
                    painter.drawImage(region.topLeft(), s);
                }
            }
        }
    };

    // FAST PATH (the common case): paper + everything below the active layer
    // and everything above it come from the two composite caches, so a
    // repaint touches at most three images however deep the stack is. Any
    // state the caches cannot represent (transform session lifting arbitrary
    // layers, light-table interleaving) falls back to the direct loop —
    // identical output either way, since both call paintLayerContent().
    // DEPTH (Phase 2B, Figma 2B-3): with the Camera tool, on a panel with
    // depth and the camera off its base framing, the stage AS THE CAMERA AT
    // THE PLAYHEAD SEES IT - each layer placed for its depth by the one
    // placement (shotcam::layerToStage), live through a drag. Inside the
    // frame that is the shot. Every other tool draws the layers as drawn,
    // below, so a stroke lands where the pen is.
    // (Round 4E2: and a drawing tool drawing through the camera, which shows the Camera tool's picture of the set.)
    const bool through = drawsThroughCamera();
    const ShotCameraView depthCam =
        (m_tool == Camera || through) && !m_stageMode ? shotCameraView() : ShotCameraView();
    // LAYER MOTION (batch I-1): the Camera tool shows a panel's moving layers at the
    // playhead with the shot (the layered paint, posed first); the Move tool on a layer
    // whose Animate is on shows the panel's motion at the playhead on the stage itself,
    // its layer at the box's pose while the box is dragged.
    const MotionView motionNow = motionView();
    const double motionAt = motionNow.valid ? motionNow.at : 0.0;
    const bool depthView = depthCam.valid
        && shotcam::layeredPaint(*m_panel, shotCameraShownState(depthCam), stage());
    const bool poseView = !depthView && poseMode();
    if (!poseView && !m_keyGhostLayer.isEmpty())
        letGoKeyGhosts(); // the Move tool's view left: a 3D model's key ghost pictures go (round 4G, part c)
    const int activeIdx = m_panel->activeLayerIndex;
    // THE CAMERA TOOL IN A 3D SCENE (Camera Phase 4, round 4B; Figma C4-1 section 2, the user's answer 1): the canvas
    // looks through the camera - the frame holds still at the base framing and the set moves under it; round the frame,
    // what a wider lens shows, under the frame's 40 % dim (paintShotCamera). Without the 3D drawing (the lock targets),
    // the stage as below.
    // A DEPTH-TESTED SCENE'S DRAWING VIEW (round 4E1b; Figma C4-6 section 3, the user's answer 5 of 2026-12-19): a drawing
    // that hides behind 3D objects is drawn without the part a nearer model covers at the base framing (`hidden`,
    // drawingViewHidden), and the one under the pen with that part at 30 %, so the artist still sees what they draw
    // there. Without hidden parts, as before.
    auto paintLayerHiding = [&](const Layer &layer, int index, double effOpacity, const QHash<int, QRegion> *hidden) {
        constexpr double kHiddenUnderPen = 0.3;
        const auto h = hidden ? hidden->constFind(index) : QHash<int, QRegion>::const_iterator();
        if (!hidden || h == hidden->cend()) {
            paintLayerContent(layer, effOpacity);
            return;
        }
        painter.save();
        painter.setClipRegion(QRegion(canvasRi) - *h, Qt::IntersectClip);
        paintLayerContent(layer, effOpacity);
        painter.restore();
        if (index != activeIdx)
            return;
        painter.save();
        painter.setClipRegion(*h, Qt::IntersectClip);
        paintLayerContent(layer, effOpacity * kHiddenUnderPen);
        painter.restore();
    };
    m_cam3DViewPainted = false;
    m_throughPainted = false;
    m_frontOnPainted = false;
    m_onionPainted.clear();
    if ((shotCamera3D(depthCam) || through) && paintCamera3DView(painter, depthCam, motionAt)) {
        // (drawn; through the camera, the onion skin and the stroke under way on the card over it - round 4E2: the
        // ghosts of a run's drawings before and after, each through the card's place at the playhead, so that new
        // frames are drawn through the camera with them; over whatever is nearer, as C4-8's question 2 recommends.)
        if (through) {
            m_throughPainted = true;
            const shotcam::CameraState cs = shotCameraShownState(depthCam);
            const shotcam::Stage st = stage();
            const QRectF frameRect(st.frameCentre() - QPointF(st.frame.width(), st.frame.height()) / 2.0,
                                   QSizeF(st.frame));
            QTransform paper;
            // (Round 4E2b, the user's answer 2 to C4-8: over the part of the card a nearer 3D object hides, the ghosts and
            // the stroke at 30 %; elsewhere whole. Until then both were drawn whole over everything - C4-8's question 2
            // as I had built it.)
            const bool hiding = !m_throughHidden.isEmpty();
            QPainterPath shown;
            if (hiding) {
                shown.setFillRule(Qt::OddEvenFill);
                shown.addRect(m_throughHidden.boundingRect().united(m_throughArea).adjusted(-1, -1, 1, 1));
                shown.addPath(m_throughHidden);
            }
            auto inTwo = [&](const std::function<void(double)> &draw) {
                if (!hiding) {
                    draw(1.0);
                    return;
                }
                painter.save();
                painter.setClipPath(shown, Qt::IntersectClip);
                draw(1.0);
                painter.restore();
                painter.save();
                painter.setClipPath(m_throughHidden, Qt::IntersectClip);
                draw(0.3);
                painter.restore();
            };
            if (m_onionSkin && !m_drawingGhosts.isEmpty() && cs.view3D && m_panel->activeLayer()
                && shotcam::cardPaperToTarget(*m_panel, *m_panel->activeLayer(), motionAt, cs.view3D->camera,
                                              cs.view3D->world, frameRect, &paper)) {
                inTwo([&](double times) {
                    painter.save();
                    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
                    painter.setWorldTransform(paper * painter.worldTransform());
                    for (const OnionGhost &ghost : std::as_const(m_drawingGhosts)) {
                        if (ghost.pixmap.isNull())
                            continue;
                        painter.setOpacity(ghost.opacity * times);
                        painter.drawPixmap(canvasRi, ghost.pixmap);
                    }
                    painter.restore();
                });
                m_onionPainted = QStringLiteral("through");
            }
            inTwo([&](double times) { paintThroughPreview(painter, times); });
        }
    } else if (!depthView && !poseView && !m_xformActive && !m_lightTable && activeIdx >= 0
               && activeIdx < m_panel->layers.size() && paintFrontOnSet(painter, motionAt)) {
        // FRONT-ON (round 4E2): the set seen from the card's side, then the card as drawn - with its stroke - over it.
        const Layer &active = m_panel->layers.at(activeIdx);
        const double effOpacity = m_panel->layerEffectiveOpacity(active);
        if (m_panel->layerEffectivelyVisible(active) && !active.image.isNull() && effOpacity > 0.0)
            paintLayerContent(active, effOpacity);
    } else if (depthView || poseView) {
        painter.save();
        painter.setClipRect(canvasR);
        shotcam::PoseOverride override;
        // (The cross dragged - round GA-b, reworked: no override, the art is drawn exactly as at rest.)
        if (poseView && m_poseDrag != PoseNone && m_poseDrag != PosePivot) {
            override.layerIndex = activeIdx;
            override.pose = m_poseLive;
            override.pivot = posePivot();
        }
        // The stage background too (2026-11-17, batch E's hand test: Dark Grey left this view
        // white), after the Background layer as below; drawStage takes it from the canvas alone.
        // (In a 3D scene, where a layer's keys say how far it stands, the others are where they have walked to: 4D2.)
        std::optional<Panel> walked;
        if (poseView && motionNow.inSet) {
            walked.emplace(m_panel->standingInSet(motionAt, true));
            showTurnedModels(*walked, motionAt); // (round 4F: each 3D model at the orbit and tilt its keys give it here)
        }
        shotcam::drawStage(painter, walked ? *walked : *m_panel,
                           depthView ? shotCameraShownState(depthCam) : shotcam::neutral(stage()), stage(),
                           T.inverted().mapRect(QRectF(event->rect())) & canvasR, m_paperColor, motionAt,
                           override);
        // THE ONION SKIN WHERE THE LAYER STANDS (round 4E1b; Figma C4-6 section 2, the user's answer 1 of 2026-12-19):
        // in the Move tool's view of an animated layer and in the Camera tool's view, each ghost goes through the
        // layer's own place at the playhead - its keys' motion, the box's pose while it is dragged, its depth for the
        // camera - the one transform its drawing was just drawn through, so that it lines up with the drawing under
        // the pen. Until 4E1b the Move tool's view had none and the Camera tool's drew them where they were drawn
        // (real-world feedback item 2). The Drawing view, below, still draws them as drawn.
        if (m_onionSkin && !m_drawingGhosts.isEmpty()
            && paintPosedOnion(painter, walked ? *walked : *m_panel,
                               depthView ? shotCameraShownState(depthCam) : shotcam::neutral(stage()), motionAt,
                               override))
            m_onionPainted = QStringLiteral("posed");
        if (poseView)
            paintPoseGhosts(painter);
        // DRAWING THROUGH THE CAMERA IN A 2D SCENE (round 4E2b, answer 1): this is the Camera tool's view, and the stroke
        // under way is drawn on the layer where it stands at the playhead.
        if (through && depthView) {
            m_throughPainted = true;
            paintThroughPreview(painter);
        }
        painter.restore();
    } else if (!m_xformActive && !m_lightTable && activeIdx >= 0
        && activeIdx < m_panel->layers.size()) {
        const QHash<int, QRegion> *hidden = drawingViewHidden(); // (round 4E1b: a Depth-Tested scene's)
        ensureComposite(hidden);
        painter.drawImage(0, 0, m_compBelow); // white paper + layers below
        const Layer &active = m_panel->layers.at(activeIdx);
        const double effOpacity = m_panel->layerEffectiveOpacity(active);
        if (!isGroupLayer(active) && m_panel->layerEffectivelyVisible(active)
            && !active.image.isNull() && effOpacity > 0.0)
            paintLayerHiding(active, activeIdx, effOpacity, hidden);
        if (active.type == QLatin1String("background")) // the live Background layer (batch E)
            tintPaper(painter, canvasR);
        painter.setOpacity(1.0);
        painter.drawImage(0, 0, m_compAbove); // layers above
    } else {
        painter.fillRect(canvasR, Qt::white);
        bool lightTableDrawn = false;
        bool paperDone = false; // the stage background (batch E), after the Background layer
        const QHash<int, QRegion> *hidden = drawingViewHidden(); // (round 4E1b: a Depth-Tested scene's)
        for (const Layer &layer : m_panel->layers) {
            if (!paperDone && layer.type != QLatin1String("background")) {
                tintPaper(painter, canvasR);
                paperDone = true;
            }
            if (m_lightTable && !lightTableDrawn
                && layer.type != QLatin1String("background")) {
                drawLightTable(painter, canvasRi);
                lightTableDrawn = true;
            }
            // Group folders paint nothing; members inherit folder visibility
            // and multiply by folder opacity (matches flattenedPixmap).
            if (isGroupLayer(layer))
                continue;
            const double effOpacity = m_panel->layerEffectiveOpacity(layer);
            if (!m_panel->layerEffectivelyVisible(layer) || layer.image.isNull()
                || effOpacity <= 0.0)
                continue;
            paintLayerHiding(layer, int(&layer - m_panel->layers.constData()), effOpacity, hidden);
        }
        if (!paperDone)
            tintPaper(painter, canvasR);
        if (m_lightTable && !lightTableDrawn) { // only a background layer
            painter.setOpacity(1.0);
            drawLightTable(painter, canvasRi);
        }
    }
    painter.setOpacity(1.0);

    // The onion skin: on a layer with a run of drawings, its drawings before and after the one
    // under the playhead (batch I-2), in the order the page gave them. (The previous panel's
    // ghost that was painted here first went with OS-1, 2026-11-27: the Light Table's now.)
    // (Not over the set seen through a 3D camera, round 4B: the ghosts are the stage's, not the camera's.)
    // (Round 4E1b: the Move tool's posed view and the Camera tool's view have drawn them where the layer stands,
    // above; here only the views that draw the layers as drawn. Until then: `&& !poseMode()`, which left the Camera
    // tool's view drawing them here, unposed.)
    if (m_onionSkin && !m_drawingGhosts.isEmpty() && !poseView && !depthView && !m_cam3DViewPainted) {
        m_onionPainted = QStringLiteral("drawn");
        painter.save();
        painter.setClipRect(canvasRi, Qt::IntersectClip);
        for (const OnionGhost &ghost : std::as_const(m_drawingGhosts)) {
            if (ghost.pixmap.isNull())
                continue;
            painter.setOpacity(ghost.opacity);
            painter.drawPixmap(canvasRi, ghost.pixmap);
        }
        painter.setOpacity(1.0);
        painter.restore();
    }

    // Document content is done; overlays below are outlines and guides, which
    // do want antialiasing.
    painter.setRenderHint(QPainter::Antialiasing, true);

    // Cosmetic pens: 1px on screen regardless of zoom/rotation.
    auto cosmetic = [](const QColor &c, qreal w = 0.0) {
        QPen p(c, w);
        p.setCosmetic(true);
        return p;
    };
    // The canvas draws NO permanent outline. A cosmetic frame here — even
    // pushed geometrically outside canvasR — always composites a constant
    // pale screen pixel between the artwork and the gutter (blatant at 400%),
    // because a 1px antialiased line straddles device pixels at almost every
    // zoom. The white paper edge itself is the document/workspace separator.
    // Any boundary line must come from an optional overlay (camera frame).

    // Alignment grid (View > Grid): thin white lines every 40 canvas px.
    if (m_grid && 40.0 * scale() >= 4.0) {
        painter.setPen(cosmetic(QColor(255, 255, 255, 20)));
        for (double x = 40.0; x < cs.width(); x += 40.0)
            painter.drawLine(QPointF(x, 0), QPointF(x, cs.height()));
        for (double y = 40.0; y < cs.height(); y += 40.0)
            painter.drawLine(QPointF(0, y), QPointF(cs.width(), y));
    }

    // Camera-frame outline (the 16:9 shot). The dim OUTSIDE it is drawn in
    // widget space below, since it spans the rotated frame's complement.
    if (m_cameraFrame) {
        // Outset half a screen pixel (canvas units) so the cosmetic outline
        // sits wholly in the gutter and never blends into the outermost
        // artwork row/column — the same defect the removed permanent frame
        // had. This is an OPTIONAL overlay; the normal canvas has no border.
        const qreal frameOutset = 0.5 / scale();
        const QRectF frameR = canvasR.adjusted(-frameOutset, -frameOutset,
                                               frameOutset, frameOutset);
        painter.setPen(cosmetic(QColor("#cccccc")));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(frameR);
    }

    // The safe-area guides follow the SHOT CAMERA when it is not neutral
    // (Phase 1B): inset from its frame at the playhead. Neutral (or no
    // camera at all) keeps the canvas guides below, byte for byte.
    // With a stage margin (Phase 2A) the guides are ALWAYS inset from the
    // frame: the base framing when the camera is neutral or absent.
    const ShotCameraView guideCam = (m_safeArea || m_titleSafe)
        ? shotCameraView() : ShotCameraView();
    const shotcam::Stage guideStage = stage();
    // (A 3D scene with the Camera tool, round 4B: inset from the held frame, the base framing.)
    const shotcam::CameraState guideState = guideCam.valid && !shotCamera3D(guideCam)
        ? shotCameraShownState(guideCam) : shotcam::neutral(guideStage);
    const bool guidesFromCamera = (guideCam.valid && !shotcam::isNeutral(guideState, guideStage))
        || ((m_safeArea || m_titleSafe) && guideStage.hasMargin());
    if (guidesFromCamera)
        paintShotCameraGuides(painter, guideStage, guideState);

    // Action-safe: 5% inset, amber.
    if (m_safeArea && !guidesFromCamera) {
        const QRectF r = canvasR.adjusted(cs.width() * 0.05, cs.height() * 0.05,
                                          -cs.width() * 0.05, -cs.height() * 0.05);
        // (The line as thick as Preferences > Camera says, 1 px unless set; the label as ever.)
        painter.setPen(cosmetic(QColor(0xf5, 0xa6, 0x23, m_actionSafeMaskPct * 255 / 100),
                                m_actionSafeLinePx <= 1 ? 0.0 : qreal(m_actionSafeLinePx)));
        painter.drawRect(r);
        painter.setPen(cosmetic(QColor(0xf5, 0xa6, 0x23, m_actionSafeMaskPct * 255 / 100)));
        QFont f = font();
        f.setPointSize(7);
        painter.setFont(f);
        painter.drawText(r.adjusted(4, 2, -4, -2), Qt::AlignTop | Qt::AlignLeft,
                         QStringLiteral("ACTION SAFE"));
    }

    // Title-safe: 10% inset, blue.
    if (m_titleSafe && !guidesFromCamera) {
        const QRectF r = canvasR.adjusted(cs.width() * 0.10, cs.height() * 0.10,
                                          -cs.width() * 0.10, -cs.height() * 0.10);
        painter.setPen(cosmetic(QColor(0x4d, 0x9f, 0xff, m_titleSafeMaskPct * 255 / 100),
                                m_titleSafeLinePx <= 1 ? 0.0 : qreal(m_titleSafeLinePx)));
        painter.drawRect(r);
        painter.setPen(cosmetic(QColor(0x4d, 0x9f, 0xff, m_titleSafeMaskPct * 255 / 100)));
        QFont f = font();
        f.setPointSize(7);
        painter.setFont(f);
        painter.drawText(r.adjusted(4, 2, -4, -2), Qt::AlignTop | Qt::AlignLeft,
                         QStringLiteral("TITLE SAFE"));
    }

    // Perspective guides: DISPLAY-ONLY overlay — never written into a layer,
    // never in flattenedPixmap() or exports. Canvas space through T, clipped
    // to the canvas so the "infinite" rays stop at its edges. Round PG: a
    // room's, worked out now, when the panel has a 3D layer with Guides on.
    syncRoomGuides();
    if (m_perspective.isVisible()) {
        painter.save();
        painter.setClipRect(canvasR);
        m_perspective.paintGuides(painter, canvasR);
        painter.restore();
    }

    // Off-canvas VP beacons: ALWAYS visible (whenever guides are shown) for
    // EVERY VP outside the canvas, whichever tool is active — clipped
    // strictly OUTSIDE the canvas rect, so the artwork is never painted
    // over. On-canvas VPs draw nothing.
    if (m_perspective.isVisible()) {
        painter.save();
        QPainterPath outside;
        outside.addPolygon(painter.worldTransform().inverted().map(
            QPolygonF(QRectF(rect()))));
        outside.closeSubpath();
        QPainterPath canvasPath;
        canvasPath.addRect(canvasR);
        painter.setClipPath(outside.subtracted(canvasPath));
        for (int v = 0; v < m_perspective.shownCount(); ++v)
            m_perspective.paintEdgeIndicator(painter, canvasR, v);
        painter.restore();
    }

    // QuickShape: the corrected shape rendered by the SAME engine pipeline
    // the Done bake runs (captured full brush, seed, and point stream) into
    // a scratch image — the preview IS what Done will bake. In edit mode a
    // thin cosmetic outline is drawn on top as a UI-only editing guide; it
    // never represents brush thickness and is never committed.
    if (!m_qsPreview.isNull() && m_quickShape.hasActiveShape()) {
        painter.save();
        painter.setClipRect(canvasR);
        painter.drawImage(0, 0, m_qsPreview);
        painter.restore();
    }
    // Hold feedback (repair stage 9), cosmetic overlay only — never part
    // of any layer, flattenedPixmap, or export.
    //
    // ONE state, drawn by ONE switch: the dwell ring and the
    // post-recognition hint are values of QsOverlay, so they cannot both
    // appear. They also share quickShapeOverlayCentre(), so recognition
    // is a straight swap in place — ring out, hint in, same pixel, no gap
    // and no crossfade (a fade would leave a dissolving ring on screen
    // after the thing it measured has already happened).
    //
    // The ring stays hidden for the first ringRevealFraction of the hold
    // and sweeps the remainder. Resets are therefore invisible before the
    // reveal — nothing was drawn — and INSTANT after it: the state simply
    // reads None again on the next paint, which is what "reset" should
    // look like. Any interruption (focus loss, tool/layer change, hide)
    // clears m_qsHeld or the session's hold timer, so both values fall
    // back to None without a separate teardown path.
    const QsOverlay overlay = quickShapeOverlay();
    if (overlay != QsOverlay::None) {
        painter.save();
        // WIDGET space, explicitly: when the canvas is zoomed, the painter
        // reaches this block still carrying the view transform, which threw
        // the old pen-anchored ring (and the post-recognition hint) clean
        // off-widget at any zoom != 1. Chrome never lives in document space.
        painter.resetTransform();
        painter.setRenderHint(QPainter::Antialiasing, true);
        // OPAQUE backings on BOTH, deliberately: this is chrome over the
        // user's ARTWORK, which can be white paper or solid ink, so a
        // contrast ratio against any assumed background is fiction (the
        // panel-number lesson — that defect was a semi-transparent chip,
        // and the hint below carried the same alpha-200 bug until now).
        // Every legibility-bearing pixel sits on its backing.
        const QPointF c = quickShapeOverlayCentre();
        switch (overlay) {
        case QsOverlay::Dwell: {
            painter.setPen(QPen(QColor(0x2a, 0x2a, 0x2a), 1.0));
            painter.setBrush(QColor(0x16, 0x16, 0x16)); // OPAQUE
            painter.drawEllipse(c, kQsRingBackR, kQsRingBackR);
            const QRectF ring(c.x() - kQsRingR, c.y() - kQsRingR,
                              kQsRingR * 2.0, kQsRingR * 2.0);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(0x6e, 0x6e, 0x6e), 3.0)); // track
            painter.drawEllipse(ring);
            QPen arc(SankoTheme::kAccentLight, 3.0);
            arc.setCapStyle(Qt::RoundCap);
            painter.setPen(arc);
            painter.drawArc(ring, 90 * 16,
                            int(-quickShapeDwellSweep() * 360.0 * 16));
            break;
        }
        case QsOverlay::Hint: {
            const QString hint = QStringLiteral("Drag: Rotate | Scale");
            QFont f = painter.font();
            f.setPixelSize(10);
            painter.setFont(f);
            // Centred on the same point the ring used, so the swap happens
            // where the eye already is.
            QRectF text(QRectF(painter.fontMetrics().boundingRect(hint))
                            .adjusted(-6, -3, 6, 3));
            text.moveCenter(c);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(0x16, 0x16, 0x16)); // OPAQUE
            painter.drawRoundedRect(text, 4, 4);
            painter.setPen(QColor(0xcc, 0xcc, 0xcc));
            painter.drawText(text, Qt::AlignCenter, hint);
            break;
        }
        case QsOverlay::None:
            break; // unreachable: guarded above
        }
        painter.restore();
    }
    if (m_qsEditing && !m_quickShapeOverlay.isEmpty()) {
        painter.save();
        painter.setClipRect(canvasR);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QPen guidePen(QColor(0x7c, 0x6e, 0xf6, 190), 1.0);
        guidePen.setCosmetic(true);
        guidePen.setStyle(Qt::DashLine);
        painter.setPen(guidePen);
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(m_quickShapeOverlay);
        painter.restore();
    }

    // In-progress shape preview (canvas coords, through T).
    if (m_shapeDrag || (m_tool == Shapes && !m_polygonPts.isEmpty()))
        paintShapeGeometry(painter, false);

    // Floating pixels (mid-move or un-committed paste); past the stage, faint, as kept
    // art shows (batch B1).
    if (m_floatActive && !m_floatImg.isNull())
        paintStageAndKept(painter, QRectF(m_floatPos + m_floatDelta, QSizeF(m_floatImg.size())),
                          [&] { painter.drawImage(m_floatPos + m_floatDelta, m_floatImg); });

    // (The live transform preview is drawn INSIDE the layer loop above, at
    // each lifted layer's own z-position and effective opacity — stacking
    // order never changes during a Move session.)

    // Depth while moving (batch B2, Q-B3): the box, dashed, where the shot puts it.
    QPolygonF depthQuad;
    double depthA = 1.0;
    QString depthName;
    m_depthOutlinePainted = depthOutline(&depthQuad, &depthA, &depthName);
    if (m_depthOutlinePainted) {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        QPen dashed(QColor(0x7c, 0x6e, 0xf6), 1.5);
        dashed.setCosmetic(true);
        dashed.setDashPattern({5.0, 4.0});
        painter.setPen(dashed);
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(depthQuad);
        painter.restore();
    }

    painter.restore(); // leave canvas space; overlays below are widget space

    if (m_depthOutlinePainted) { // its label, in screen px above its top-left
        // Figma B-1's light purple, on a dark backing as the canvas's chips: the outline
        // can lie on the paper as well as on the surround.
        const QPolygonF onScreen = T.map(depthQuad);
        const QPointF at = onScreen.boundingRect().topLeft();
        painter.save();
        QFont labelFont = font();
        labelFont.setPointSizeF(7.5);
        labelFont.setWeight(QFont::Medium);
        painter.setFont(labelFont);
        const QString label = QStringLiteral("in the shot (depth %1 %)").arg(qRound(depthA * 100.0));
        const QFontMetricsF fm(labelFont);
        QRectF back(at.x(), at.y() - fm.height() - 6.0, fm.horizontalAdvance(label) + 8.0, fm.height() + 2.0);
        back.moveLeft(qBound(2.0, back.left(), qMax(2.0, width() - back.width() - 2.0)));
        back.moveTop(qBound(2.0, back.top(), qMax(2.0, height() - back.height() - 2.0)));
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0x16, 0x16, 0x16, 217));
        painter.drawRoundedRect(back, 3, 3);
        painter.setPen(QColor(0xb9, 0xb0, 0xff));
        painter.drawText(back.adjusted(4, 0, -4, 0), Qt::AlignVCenter | Qt::AlignLeft, label);
        painter.restore();
    }

    // Camera-frame dim: the whole widget minus the rotated 16:9 quad.
    if (m_cameraFrame) {
        QPolygonF quad;
        quad << T.map(QPointF(0, 0)) << T.map(QPointF(cs.width(), 0))
             << T.map(QPointF(cs.width(), cs.height())) << T.map(QPointF(0, cs.height()));
        QPainterPath outside;
        outside.addRect(rect());
        QPainterPath inside;
        inside.addPolygon(quad);
        painter.fillPath(outside.subtracted(inside), QColor(0, 0, 0, 102));
    }

    // The shot camera's frame (Phase 1B): with the Camera tool, the frame,
    // handles, dim and chips; otherwise the outline when the scene has keys.
    paintShotCamera(painter);

    // The Symmetry axis and its grip (batch H), over the stage's veil and border: with the
    // Brush or the Eraser while Symmetry is on. Here only - never in a thumbnail, the
    // preview, an export or the camera's shot.
    paintSymmetry(painter);

    // Perspective tool with no VPs yet: centred prompt chip over the canvas
    // (display-only, Sanko dark chip in the Modifier-bar language).
    // THE USER'S DELIBERATE EXCEPTION to "no notes over the canvas" (2026-11-25, after hand
    // test I1b-2): this prompt stays HERE, at the canvas's centre, as it was before batch I-1b
    // round 1 - never in the status bar. Do not move it again.
    if (const QRectF chip = perspectivePromptRect(); !chip.isNull()) {
        const QString msg = perspectivePromptText();
        painter.setFont(perspectivePromptFont());
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0x21, 0x21, 0x21, 166));
        painter.drawRoundedRect(chip, 8, 8);
        painter.setPen(QColor(0xcc, 0xcc, 0xcc));
        painter.drawText(chip, Qt::AlignCenter, msg);
    }

    // Perspective editing handles (Perspective tool): WIDGET space and NOT
    // clipped to the canvas — vanishing points may sit outside its bounds.
    if (m_tool == Perspective && m_panel)
        m_perspective.paintHandles(painter, T, m_perspHover);

    // QuickShape edit nodes: WIDGET space (constant screen size) so they stay
    // grabbable at any zoom; the hovered/dragged node grows for feedback.
    if (m_qsEditing && m_quickShape.hasActiveShape()) {
        const QVector<QPointF> nodes = quickShapeNodes();
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing, true);
        for (int i = 0; i < nodes.size(); ++i) {
            const QPointF w = T.map(nodes.at(i));
            const qreal r =
                (i == m_qsHover || i == m_qsNode) ? 7.0 : 5.0;
            painter.setPen(QPen(QColor(0, 0, 0, 150), 3.0));
            painter.setBrush(SankoTheme::kPurple);
            painter.drawEllipse(w, r, r);
            painter.setPen(QPen(Qt::white, 1.6));
            painter.drawEllipse(w, r, r);
        }
        painter.restore();
    }

    // Transform box outline + handles: WIDGET space (constant screen size),
    // corners mapped through T so the box tracks the rotated/flipped preview.
    // Photoshop-style: OUTLINE ONLY in the Sanko accent #7C6EF6, no fill.
    if (m_xformActive && !m_transformBuf.isNull()) {
        painter.save();
        const QColor accent(0x7c, 0x6e, 0xf6);
        painter.setBrush(Qt::NoBrush);

        if (m_xformUiMode == XformWarp) {
            // Warp: the mesh replaces the box. DISPLAY-ONLY overlay — never
            // composited into the layer. A CLEAN deformed grid (no
            // triangulation diagonals): the source-space lattice lines are
            // sampled densely and mapped through the smooth spline, so the
            // guides curve with the artwork without cluttering it.
            painter.setPen(QPen(QColor(accent.red(), accent.green(),
                                       accent.blue(), 170), 1));
            const qreal srcW = m_moveSrcRect.width();
            const qreal srcH = m_moveSrcRect.height();
            constexpr int kGuideSamples = 28;
            for (int axis = 0; axis < 2; ++axis) {
                for (int g = 0; g < kWarpGrid; ++g) {
                    const qreal f = qreal(g) / (kWarpGrid - 1);
                    QPolygonF line;
                    for (int st = 0; st <= kGuideSamples; ++st) {
                        const qreal t = qreal(st) / kGuideSamples;
                        const QPointF sp = axis == 0
                            ? QPointF(srcW * t, srcH * f)   // row
                            : QPointF(srcW * f, srcH * t);  // column
                        line << T.map(m_warpDirty && m_tpsValid
                                          ? warpMap(sp)
                                          : boxTransform().map(sp));
                    }
                    painter.drawPolyline(line);
                }
            }
            for (int i = 0; i < m_warp.size(); ++i) { // control points
                const QPointF p = T.map(m_warp.at(i).dst);
                // Hovered points grow slightly for grab feedback.
                const qreal r = i == m_warpHoverIdx ? 5.5 : 4.0;
                painter.setBrush(m_warpSel.contains(i) ? QBrush(accent)
                                                       : QBrush(Qt::white));
                painter.setPen(QPen(m_warpSel.contains(i) ? QColor(Qt::white)
                                                          : accent, 1.5));
                painter.drawEllipse(p, r, r);
            }
            if (m_warpMarquee) { // rubber-band selection box, widget space
                QPen dash(accent, 1);
                dash.setStyle(Qt::DashLine);
                painter.setPen(dash);
                painter.setBrush(QColor(accent.red(), accent.green(),
                                        accent.blue(), 30));
                painter.drawRect(QRectF(m_marqueeStartW, m_marqueeEndW).normalized());
            }
        } else {
            const QVector<QPointF> h = boxHandlesCanvas();
            QVector<QPointF> hw;
            for (const QPointF &c : h)
                hw.append(T.map(c));
            QPolygonF outline;
            outline << hw.at(0) << hw.at(1) << hw.at(2) << hw.at(3); // corners
            painter.setPen(QPen(accent, 1.5)); // accent outline, no fill
            painter.drawPolygon(outline);
            for (const QPointF &p : hw) { // 8 handles: white with accent ring
                const QRectF sq(p.x() - 4, p.y() - 4, 8, 8);
                painter.setBrush(Qt::white);
                painter.setPen(QPen(accent, 1.5));
                painter.drawRect(sq);
            }
        }
        // Pivot marker (Photoshop-style reference point): a ringed crosshair
        // at the rotate/scale origin. Shown while Pivot Point mode is active,
        // and kept visible in other modes once the user has placed it. The
        // marker colour ADAPTS to what is behind it — white over dark
        // artwork, black over light — re-sampled every repaint, so it stays
        // visible as it is dragged across different areas.
        if (m_xformUiMode == XformPivot || m_pivotCustom) {
            const QPointF pv = pivotPoint();
            const QPointF pw = T.map(pv);
            const QColor mark = luminanceBehind(pv) < 128.0 ? Qt::white : Qt::black;
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(mark, 1.4));
            painter.drawEllipse(pw, 5.5, 5.5);
            painter.drawLine(QPointF(pw.x() - 9, pw.y()), QPointF(pw.x() - 3, pw.y()));
            painter.drawLine(QPointF(pw.x() + 3, pw.y()), QPointF(pw.x() + 9, pw.y()));
            painter.drawLine(QPointF(pw.x(), pw.y() - 9), QPointF(pw.x(), pw.y() - 3));
            painter.drawLine(QPointF(pw.x(), pw.y() + 3), QPointF(pw.x(), pw.y() + 9));
        }
        painter.restore();
    }

    // LAYER MOTION (batch I-1): the Move box on an animated layer, its pivot, the dotted path
    // through its keys and the chip naming the key (widget space).
    if (poseMode())
        paintPoseBox(painter);
    // A 3D LAYER WITH THE MOVE TOOL (round 3C): its box, its three rings, and while it is turned the
    // ground's grid, the horizon and the readout at the pointer (widget space).
    paintModelGizmo(painter);

    // Marching ants: selection outline / in-progress drag / floating bounds,
    // drawn in canvas space through T (rotate/flip with the view). Cosmetic
    // pens keep them 1px on screen.
    const bool polyInProgress = m_tool == SelectPoly && !m_lassoPts.isEmpty();
    if (!m_xformActive
        && (!m_selectionPath.isEmpty() || m_selDrag || m_floatActive || polyInProgress)) {
        painter.save();
        painter.setWorldTransform(T);

        QPainterPath ants;
        if (m_selDrag) {
            const QRectF box = QRectF(m_selStartC, m_selCurrentC).normalized();
            if (m_tool == SelectRect) {
                ants.addRect(box);
            } else if (m_tool == SelectEllipse) {
                ants.addEllipse(box);
            } else if (m_lassoPts.size() >= 2) {
                ants.addPolygon(QPolygonF(m_lassoPts));
            }
        } else if (polyInProgress) {
            // Open polyline through the dropped vertices + a rubber segment to
            // the cursor (not closed until double-click/Enter).
            QPolygonF open(m_lassoPts);
            open.append(m_selCurrentC);
            ants.addPolygon(open);
        } else if (m_floatActive) {
            if (m_floatFromPaste)
                ants.addRect(floatBounds());
            else
                ants = m_selectionPath.translated(m_floatDelta);
        } else {
            ants = m_selectionPath;
        }
        // Add/Remove mode: the committed selection (m_selBase) stays visible
        // the whole time a new shape is being drawn on top of it, so the user
        // sees exactly what they are adding to / subtracting from.
        if ((m_selDrag || polyInProgress) && !m_selBase.isEmpty())
            ants.addPath(m_selBase);

        painter.setBrush(Qt::NoBrush);
        QPen underlay(Qt::white, 0);
        underlay.setCosmetic(true);
        painter.setPen(underlay);
        painter.drawPath(ants);
        QPen dashes(Qt::black, 0);
        dashes.setCosmetic(true);
        dashes.setDashPattern({4.0, 4.0});
        dashes.setDashOffset(m_antsPhase);
        painter.setPen(dashes);
        painter.drawPath(ants);
        painter.restore();
    }

    // THE EYEDROPPER'S SAMPLING RING while a pick is under way (batch D; D-2).
    if (m_picking)
        paintSamplingRing(painter);

    // THE ROTATION INDICATOR while R is held (batch C; the user's design, Tile 3, Figma
    // 608:702), over everything.
    if (m_rotateHeld || m_rotating)
        paintRotationIndicator(painter, rotationIndicatorCentre(), m_viewRotation, true, true, QString(), 1);
}

// --- The rotation indicator (batch C) ---------------------------------------------------
// The user's design "Arcs and Percentage Rotation Tile 3" (Figma 608:702; the user's answers
// of 2026-11-15): its four arcs are its own vectors, their path data and placement as in the
// frame, in icons/view/rotation_arcs_tile3.svg (the fills, #A3A7D9 top and bottom, #D2D4EC
// the sides) and rotation_arcs_tile3_outline.svg (the same paths stroked white, 3 wide). The
// numbers below are the frame's, in its 332 x 339 units: the arcs' centre (the middle of
// their bounds: x 11.364 to 320.781, y 12.111 to 325.459) and the angle's text box (Arial
// Bold 64, #F7F7FF, centred, top-aligned). On screen at half that, as before: 166 x 170 px.
// The arcs turn with the canvas, their fills at 70 % and a white 1.5 outline INSIDE each at
// 70 % (the top arc's 80 % in the frame was a slip - the user); the number never turns, at
// 100 %. The Figma preview on white, mid-grey and black: 615:702.
namespace {
constexpr double kRotTileW = 332.0, kRotTileH = 339.0;
constexpr double kRotScale = 0.5;
constexpr double kRotArcsCx = 166.07275390625, kRotArcsCy = 168.78494262695312;
constexpr double kRotTextX = 131.0, kRotTextY = 135.0, kRotTextW = 102.0, kRotTextH = 56.0;
constexpr int kRotTextPx = 64;
constexpr double kRotArcsOpacity = 0.7, kRotOutlineOpacity = 0.7, kRotTextOpacity = 1.0;
} // namespace

QString DrawingCanvas::rotationIndicatorText(double degrees)
{
    return QString::number(qRound(degrees)) + QChar(0x00B0);
}

// Where it sits: on the point the view turns about (the drawing's centre on screen), kept
// whole inside the canvas when that point is near or past an edge.
QPointF DrawingCanvas::rotationIndicatorCentre() const
{
    const QPointF pivot = QRectF(displayRect()).center();
    const double hw = kRotTileW * kRotScale / 2.0, hh = kRotTileH * kRotScale / 2.0;
    return QPointF(qBound(hw, pivot.x(), qMax(hw, width() - hw)),
                   qBound(hh, pivot.y(), qMax(hh, height() - hh)));
}

// THE SOFT SHADOW (the user's fix after the hand test, 2026-11-13; Figma 581:696): black at
// 50 %, a 4 px blur on screen. Since Tile 3 (2026-11-15) it lies under THE NUMBER ONLY - the
// arcs have their white outline instead. Figma's blur is a CSS-style radius, twice the
// Gaussian's sigma: sigma 2 px. The shadow is the number's own coverage blurred.
namespace {
constexpr double kRotShadowAlpha = 0.5;
constexpr double kRotShadowSigma = 2.0; // screen px

QImage rotationSoftShadow(const QImage &layer, qreal dpr)
{
    const int w = layer.width(), h = layer.height();
    const double sigma = kRotShadowSigma * dpr;
    const int r = int(std::ceil(3.0 * sigma));
    QVector<double> k(2 * r + 1);
    double sum = 0.0;
    for (int i = -r; i <= r; ++i)
        sum += (k[i + r] = std::exp(-(i * i) / (2.0 * sigma * sigma)));
    for (double &v : k)
        v /= sum;
    QVector<float> a(w * h), t(w * h);
    for (int y = 0; y < h; ++y) {
        const QRgb *line = reinterpret_cast<const QRgb *>(layer.constScanLine(y));
        for (int x = 0; x < w; ++x)
            a[y * w + x] = qAlpha(line[x]) / 255.0f;
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double s = 0.0;
            for (int i = -r; i <= r; ++i)
                s += k[i + r] * a[y * w + qBound(0, x + i, w - 1)];
            t[y * w + x] = float(s);
        }
    QImage out(w, h, QImage::Format_ARGB32_Premultiplied);
    out.setDevicePixelRatio(dpr);
    for (int y = 0; y < h; ++y) {
        QRgb *line = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < w; ++x) {
            double s = 0.0;
            for (int i = -r; i <= r; ++i)
                s += k[i + r] * t[qBound(0, y + i, h - 1) * w + x];
            line[x] = qRgba(0, 0, 0, qBound(0, qRound(s * kRotShadowAlpha * 255.0), 255)); // black: premultiplied as is
        }
    }
    return out;
}
} // namespace

namespace {
constexpr int kRotSide = 300; // logical px: the tile turned any way, with the number's blur

QImage rotationBlankLayer(qreal dpr)
{
    QImage img(QSize(qRound(kRotSide * dpr), qRound(kRotSide * dpr)), QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(dpr);
    img.fill(Qt::transparent);
    return img;
}
} // namespace

// The indicator: the arcs on a layer of their own, no shadow; the number on another, its soft
// shadow under it. `shadow`: 1 the indicator as shown, 0 without the number's shadow, 2 that
// shadow alone (the last two for the gate).
void DrawingCanvas::paintRotationIndicator(QPainter &p, const QPointF &centre, double degrees, bool arcs,
                                           bool number, const QString &text, int shadow) const
{
    const qreal dpr = (p.device() && p.device()->devicePixelRatioF() > 0) ? p.device()->devicePixelRatioF() : 1.0;
    QPointF topLeft = centre - QPointF(kRotSide / 2.0, kRotSide / 2.0);
    topLeft = QPointF(std::round(topLeft.x() * dpr) / dpr, std::round(topLeft.y() * dpr) / dpr); // whole pixels
    QImage arcsLayer = rotationBlankLayer(dpr), numberLayer = rotationBlankLayer(dpr);
    if (arcs && shadow != 2)
        paintRotationArcs(arcsLayer, centre - topLeft, degrees, 0);
    if (number) {
        QPainter lp(&numberLayer);
        paintRotationNumber(lp, centre - topLeft, degrees, text);
    }
    p.save();
    // In widget space, unclipped, whatever the canvas's paint before it left set.
    p.resetTransform();
    p.setClipping(false);
    p.setOpacity(1.0);
    if (shadow != 2)
        p.drawImage(topLeft, arcsLayer);
    if (number && shadow != 0)
        p.drawImage(topLeft, rotationSoftShadow(numberLayer, dpr));
    if (shadow != 2)
        p.drawImage(topLeft, numberLayer);
    p.restore();
}

// Tile 3's arcs on `layer` (a blank square), turned by `degrees` about `centre`: the fills at
// 70 %, and over them the white outline at 70 % - Figma's 1.5 INSIDE stroke, drawn the way
// Figma draws one: the path stroked twice as wide (3) and kept only where its own fill
// covers. Done on images, so the kept half's inner edge stays smooth (a clip path would be
// stepped). The fills' cover drawn at 70 % is the fills at 70 %: the arcs never overlap.
// `part` (for the gate): 0 as drawn, 1 the fills' cover alone (100 %), 2 the whole 3-unit
// stroke (100 %), 3 the outline as drawn (the inside half, 70 %).
void DrawingCanvas::paintRotationArcs(QImage &layer, const QPointF &centre, double degrees, int part) const
{
    auto *self = const_cast<DrawingCanvas *>(this);
    if (!m_rotationArcs)
        m_rotationArcs = new QSvgRenderer(QStringLiteral(":/icons/view/rotation_arcs_tile3.svg"), self);
    if (!m_rotationArcsOutline)
        m_rotationArcsOutline = new QSvgRenderer(QStringLiteral(":/icons/view/rotation_arcs_tile3_outline.svg"), self);
    if (!m_rotationArcs->isValid() || !m_rotationArcsOutline->isValid())
        return;
    const qreal dpr = layer.devicePixelRatio();
    auto drawn = [&](QSvgRenderer *svg) {
        QImage img = rotationBlankLayer(dpr);
        QPainter q(&img);
        q.setRenderHint(QPainter::Antialiasing, true);
        q.setRenderHint(QPainter::SmoothPixmapTransform, true);
        q.translate(centre);
        q.rotate(degrees); // the arcs turn with the canvas (as viewTransform turns it)
        q.scale(kRotScale, kRotScale);
        q.translate(-kRotArcsCx, -kRotArcsCy);
        svg->render(&q, QRectF(0, 0, kRotTileW, kRotTileH));
        return img;
    };
    const QImage cover = drawn(m_rotationArcs);
    QImage outline = drawn(m_rotationArcsOutline);
    if (part != 2) { // the inside half: the stroke where the fills cover
        QPainter q(&outline);
        q.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        q.drawImage(QPointF(0, 0), cover);
    }
    QPainter lp(&layer);
    if (part == 0 || part == 1) {
        lp.setOpacity(part == 1 ? 1.0 : kRotArcsOpacity);
        lp.drawImage(QPointF(0, 0), cover);
    }
    if (part == 0 || part == 2 || part == 3) {
        lp.setOpacity(part == 2 ? 1.0 : kRotOutlineOpacity);
        lp.drawImage(QPointF(0, 0), outline);
    }
}

// The number's font and where its line starts, in the tile's units, as Figma lays out the
// frame's text: the line centred in the design box (131, 135, 102 wide) by its advance; its
// baseline where a top-aligned line of AUTO height puts it - half the font's line gap and its
// ascent below the box's top. Figma's AUTO line is ascent + descent + the hhea line gap; Qt
// reports no leading for Arial (0, measured 2026-11-15: the number sat 1.05 units high), so the
// gap is read from the font's own hhea table. Unhinted, as Figma measures it.
namespace {
QFont rotationNumberFont()
{
    QFont font(QStringLiteral("Arial"));
    font.setBold(true);
    font.setPixelSize(kRotTextPx);
    font.setHintingPreference(QFont::PreferNoHinting);
    return font;
}

double rotationNumberLineGap()
{
    static const double gap = [] {
        const QFont font = rotationNumberFont();
        const QRawFont raw = QRawFont::fromFont(font);
        const QByteArray hhea = raw.fontTable("hhea"), head = raw.fontTable("head");
        if (hhea.size() >= 10 && head.size() >= 20) {
            const qint16 units = qFromBigEndian<qint16>(hhea.constData() + 8); // hhea.lineGap
            const quint16 perEm = qFromBigEndian<quint16>(head.constData() + 18); // head.unitsPerEm
            if (perEm > 0)
                return units * double(kRotTextPx) / perEm;
        }
        return QFontMetricsF(font).leading();
    }();
    return gap;
}

QPointF rotationNumberOrigin(const QString &shown)
{
    const QFontMetricsF fm(rotationNumberFont());
    return QPointF(kRotTextX + (kRotTextW - fm.horizontalAdvance(shown)) / 2.0,
                   kRotTextY + rotationNumberLineGap() / 2.0 + fm.ascent());
}
} // namespace

// The number, upright about `centre` in the painter's space: Arial Bold 64, #F7F7FF, at 100 %.
void DrawingCanvas::paintRotationNumber(QPainter &p, const QPointF &centre, double degrees,
                                        const QString &text) const
{
    const QString shown = text.isNull() ? rotationIndicatorText(degrees) : text;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    p.setOpacity(kRotTextOpacity);
    p.translate(centre); // never turned: the number stays upright
    p.scale(kRotScale, kRotScale);
    p.translate(-kRotArcsCx, -kRotArcsCy);
    p.setFont(rotationNumberFont());
    p.setPen(QColor(0xf7, 0xf7, 0xff));
    p.drawText(rotationNumberOrigin(shown), shown);
    p.restore();
}

// The indicator alone at an angle, on a transparent square with its centre in the middle:
// the arcs, the number, or both - what the gate reads (upright, turning, opacities, size,
// the shadow). `text` (when given) is shown in place of the angle's own, so the gate can
// draw "45°" at 0 degrees and at 45 and compare; `shadow` as paintRotationIndicator's.
QImage DrawingCanvas::rotationIndicatorImageForTest(double degrees, bool arcs, bool number,
                                                    const QString &text, int shadow) const
{
    QImage img(300, 300, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    paintRotationIndicator(p, QPointF(150, 150), degrees, arcs, number, text, shadow);
    p.end();
    return img;
}

double DrawingCanvas::rotationIndicatorScaleForTest()
{
    return kRotScale;
}

QImage DrawingCanvas::rotationArcsPartForTest(double degrees, int part) const
{
    QImage img = rotationBlankLayer(1.0);
    paintRotationArcs(img, QPointF(150, 150), degrees, part);
    return img;
}

QRectF DrawingCanvas::rotationNumberBoxForTest()
{
    return QRectF(150.0 + (kRotTextX - kRotArcsCx) * kRotScale, 150.0 + (kRotTextY - kRotArcsCy) * kRotScale,
                  kRotTextW * kRotScale, kRotTextH * kRotScale);
}

QRectF DrawingCanvas::rotationNumberInkForTest(const QString &text)
{
    return QFontMetricsF(rotationNumberFont()).tightBoundingRect(text).translated(rotationNumberOrigin(text));
}

void DrawingCanvas::wheelEvent(QWheelEvent *event)
{
    // PRE-EXISTING defect fixed with the resolution epic: this handler had
    // no panel gate, so Ctrl+wheel over the empty workspace ran the
    // anchor-preserving zoom math against a document that did not exist.
    if (!m_panel) {
        event->ignore();
        return;
    }
    // Ctrl + wheel zooms, centred on the cursor position.
    if (event->modifiers() & Qt::ControlModifier) {
        const double steps = event->angleDelta().y() / 120.0;
        setZoom(m_zoom * std::pow(1.25, steps), event->position());
        event->accept();
        return;
    }
    event->ignore();
}

void DrawingCanvas::keyPressEvent(QKeyEvent *event)
{
    // A pending QuickShape: Escape discards the temporary vector, Enter
    // bakes it through the brush engine.
    if (m_quickShape.hasActiveShape()) {
        if (event->key() == Qt::Key_Escape) {
            m_quickShape.cancelActiveShape();
            return;
        }
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            m_quickShape.requestCommit();
            return;
        }
    }
    // Esc: a 3D layer's drag - its box's or a ring's - puts the model back as it was (round 3C).
    if (event->key() == Qt::Key_Escape && m_modelDrag != ModelNone) {
        modelRelease(true);
        return;
    }
    // Esc: Look At stops picking, nothing changed (round 4C; Figma C4-1 section 3).
    if (event->key() == Qt::Key_Escape && m_camPicking) {
        setShotCameraPicking(false);
        emit shotCameraPickingStopped();
        return;
    }
    // Esc: a 3D scene's camera drag puts the camera back (round 4B; Figma C4-1 section 2).
    if (event->key() == Qt::Key_Escape && m_camDrag >= 0 && m_camStart.view3D) {
        shotCameraCancelDrag();
        return;
    }
    // Esc: Explore view or Top View goes back to the camera's own (round 4D; Figma C4-1 section 4).
    if (event->key() == Qt::Key_Escape && m_setView != SetView::Camera) {
        setSetView(SetView::Camera);
        return;
    }
    // Esc: the Move box's drag on an animated layer goes back where it was (batch I-1).
    if (event->key() == Qt::Key_Escape && m_poseDrag != PoseNone) {
        m_poseDrag = PoseNone;
        m_cornerShapeHeld = Qt::ArrowCursor;
        m_poseTurnCorner = -1;
        update();
        refreshToolCursor();
        syncWindowCursor();
        return;
    }
    // Esc with Pivot Point on and nothing dragged (round GA-b; Figma GA-2 section 2): Pivot Point goes off - the
    // Move bar hears it as it hears a Warp's commit.
    if (event->key() == Qt::Key_Escape && posePivotOn()) {
        setXformUiMode(XformDefault);
        emit xformUiModeReset();
        return;
    }
    // Esc: a pick waiting or under way goes, taking nothing (batch D).
    if (event->key() == Qt::Key_Escape && (m_pickArmed || m_picking)) {
        const bool wasPicking = m_picking;
        m_picking = false;
        if (m_pickArmed) {
            armColorPick(false);
        } else if (wasPicking) {
            update();
            refreshPickCursor();
        }
        return;
    }

    // Transform box: Enter commits (bakes once), Esc cancels (restores). In
    // both cases the box RESETS to a fresh default around the artwork while
    // the Move tool stays active (Photoshop behaviour). In Warp mode, Delete
    // removes the selected control points (corner anchors refuse).
    if (m_xformActive) {
        if ((event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace)
            && m_xformUiMode == XformWarp && !m_warpSel.isEmpty()) {
            QList<int> sel = m_warpSel.values();
            std::sort(sel.begin(), sel.end(), std::greater<int>());
            for (int i : sel) // descending: removals don't shift what's left
                removeWarpPoint(i);
            update();
            return;
        }
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            commitTransform();
            return;
        }
        if (event->key() == Qt::Key_Escape) {
            cancelTransform(true);
            return;
        }
    }
    // Shapes: Enter closes the in-progress polygon, Esc cancels any
    // in-progress shape without leaving artifacts.
    if (m_tool == Shapes) {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
            && !m_polygonPts.isEmpty()) {
            commitPolygon();
            return;
        }
        if (event->key() == Qt::Key_Escape && (m_shapeDrag || !m_polygonPts.isEmpty())) {
            cancelShape();
            return;
        }
    }
    // Polygon selection: Enter closes the vertices into a selection, Esc
    // cancels the in-progress polygon (before it becomes a committed mask).
    if (m_tool == SelectPoly && !m_lassoPts.isEmpty()) {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            closePolygonSelection();
            return;
        }
        if (event->key() == Qt::Key_Escape) {
            m_lassoPts.clear();
            setMouseTracking(false);
            updateAntsTimer();
            update();
            return;
        }
    }
    // Stage mode (batch 6c): Enter or Apply commits, Esc leaves and cancels. Esc in
    // a drag puts that drag back first.
    if (m_stageMode && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter
                        || event->key() == Qt::Key_Escape)) {
        stageModeKey(event->key() != Qt::Key_Escape);
        return;
    }
    // Floating paste: Enter commits, Esc discards. A plain selection: Esc
    // clears it.
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
        && m_floatActive && m_floatFromPaste) {
        commitFloating();
        return;
    }
    if (event->key() == Qt::Key_Escape) {
        if (m_floatActive && m_floatFromPaste) {
            cancelFloatingPaste();
            return;
        }
        if (!m_selectionPath.isEmpty() || m_selDrag) {
            deselect(); // recorded in the selection history
            return;
        }
    }
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        // A TAP OR A HOLD (round PM-b, the user's answer 1; see forgetSpaceTap): it can be a tap
        // only when nothing is pressed as it goes down - no pan, turn or stroke under way, the
        // pen off the tablet, no mouse button down.
        if (!m_spaceHeld)
            m_spaceTap = !m_panning && !m_rotating && !m_brushStroke && !m_penContact
                && QGuiApplication::mouseButtons() == Qt::NoButton;
        m_spaceHeld = true;
        if (!m_panning)
            setCursor(Qt::OpenHandCursor);
        syncPointerOutline(); // the hand, not the circle (batch G)
        return;
    }
    // R HELD TURNS THE VIEW (batch C, Photoshop's rotate-view key held): while R is down a
    // drag turns the view around the drawing's centre; let go of R and the tool is back.
    if (event->key() == Qt::Key_R
        && !(event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
        if (!event->isAutoRepeat()) {
            m_rotateHeld = true;
            // The rotation indicator says what R does (paintRotationIndicator, the user's
            // design); the pointer is a plain arrow meanwhile (the corner-arrow cursor it
            // replaces was the transform box's).
            if (!m_panning && !m_rotating)
                setCursor(Qt::ArrowCursor);
            update();
        }
        return;
    }
    QWidget::keyPressEvent(event);
}

void DrawingCanvas::keyReleaseEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        // Let go with no press while it was held: a tap - the page plays the film (round PM-b).
        // After a pan (a press, moved or not) it is only the pan's end, as always.
        const bool tap = m_spaceHeld && m_spaceTap && !m_panning;
        m_spaceHeld = false;
        m_spaceTap = false;
        if (!m_panning)
            setCursor(toolCursor());
        syncPointerOutline(); // the circle again (batch G)
        if (tap)
            emit spaceTapped();
        return;
    }
    if (event->key() == Qt::Key_R && !event->isAutoRepeat() && m_rotateHeld) {
        dropRotateHold();
        return;
    }
    QWidget::keyReleaseEvent(event);
}

void DrawingCanvas::dropRotateHold()
{
    if (!m_rotateHeld)
        return;
    m_rotateHeld = false;
    if (!m_panning && !m_rotating) {
        setCursor(toolCursor());
        refreshBoxCursorAfterViewChange(); // the Move box's handle under the pen (hand test UT2)
    }
    update(); // the indicator goes
}

// The angle of a widget point around the drawing's centre on screen - the point the view
// turns about (viewTransform) - in degrees, clockwise on screen.
double DrawingCanvas::viewAngleAt(const QPointF &widgetPos) const
{
    const QPointF c = QRectF(displayRect()).center();
    return qRadiansToDegrees(std::atan2(widgetPos.y() - c.y(), widgetPos.x() - c.x()));
}

void DrawingCanvas::zoomStepBy(double factor)
{
    setViewZoom(m_zoom * factor);
}

// One drawing pixel to one screen pixel (Photoshop's 100 %): m_zoom is relative to the
// fit, so the zoom that cancels it. Bounded by the view's own limits (0.25 to 4 times the
// fit) - a small drawing in a big view cannot be shown that large.
double DrawingCanvas::actualPixelsZoom() const
{
    const QSize cs = canvasSize();
    if (cs.isEmpty() || width() <= 0 || height() <= 0)
        return m_zoom;
    const double fit = qMin(width() / double(cs.width()), height() / double(cs.height()));
    const double dpr = devicePixelRatioF() > 0.0 ? devicePixelRatioF() : 1.0;
    return qBound(0.25, 1.0 / (fit * dpr), 4.0);
}

void DrawingCanvas::zoomToActualPixels()
{
    setViewZoom(actualPixelsZoom());
}

void DrawingCanvas::setCameraMoveArrowsShown(bool shown)
{
    if (m_moveArrowsShown == shown)
        return;
    m_moveArrowsShown = shown;
    update();
}

// A key the page hands over because the pointer is over the canvas (see the header).
// The same handlers as a key that came by focus. A held Space's repeats are the
// canvas's too: left to the widget with the keyboard, a focused button would take
// them as its own press.
bool DrawingCanvas::routedKey(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Space && event->isAutoRepeat())
        return m_spaceHeld;
    if (event->key() == Qt::Key_R && event->isAutoRepeat())
        return m_rotateHeld;
    event->accept();
    if (event->type() == QEvent::KeyRelease)
        keyReleaseEvent(event);
    else
        keyPressEvent(event);
    return event->isAccepted();
}

void DrawingCanvas::dropSpaceHold()
{
    m_spaceTap = false; // never a tap: its release did not come here
    if (!m_spaceHeld)
        return;
    m_spaceHeld = false;
    if (!m_panning)
        setCursor(toolCursor());
}

bool DrawingCanvas::transformUntouched() const
{
    if (!m_xformActive || m_warpDirty || m_xformMode != XNone)
        return false;
    const QRectF rf(m_moveSrcRect);
    return m_quad == QPolygonF({rf.topLeft(), rf.topRight(), rf.bottomRight(), rf.bottomLeft()});
}

// A broken mouse grab (another widget grabbing, popup, system steal) ends
// the stroke exactly like focus loss: commit, never orphan.
bool DrawingCanvas::event(QEvent *event)
{
    // (The mode chip's "Passed 3 layers" named them on a hover over the chip; since batch
    // I-1b round 1 the status bar's note does, as its tooltip - syncNoteBar.)
    if (event->type() == QEvent::UngrabMouse) {
        finishInterruptedStroke();
        if (m_camDrag >= 0)
            shotCameraFinishDrag(); // a camera drag lands, like a stroke
    }
    // A PRESS WHILE SPACE IS HELD makes its release a pan's end, not a tap (round PM-b, the
    // user's answer 1): the pen's touch or any mouse button here, moved or not.
    switch (event->type()) {
    case QEvent::TabletPress:
        m_penContact = true;
        m_spaceTap = false;
        break;
    case QEvent::TabletRelease:
        m_penContact = false;
        break;
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
        m_spaceTap = false;
        break;
    default:
        break;
    }
    // WHERE THE POINTER IS (batch G): its moves say it (PointerWatch); its leaving the window
    // altogether - for another program - only the Leave does.
    switch (event->type()) {
    case QEvent::Leave:
        if (pointerEventCounts(event))
            notePointerAway();
        // No ring of a 3D layer is under a pointer that has left (round 3C).
        if (m_modelHover != ModelNone) {
            m_modelHover = ModelNone;
            update();
            queueNoteBarSync();
        }
        break;
    // Whoever changed the canvas's cursor, the window shows it while the pen is over the
    // canvas (syncWindowCursor).
    case QEvent::CursorChange:
        syncWindowCursor();
        break;
    // The circle's widget keeps the canvas's place and size, and shows with it.
    case QEvent::Move:
    case QEvent::Resize:
        if (m_pointerOutline)
            m_pointerOutline->setGeometry(geometry());
        break;
    case QEvent::Show:
        if (m_pointerOutline) {
            m_pointerOutline->setGeometry(geometry());
            m_pointerOutline->show();
            m_pointerOutline->raise();
        }
        break;
    case QEvent::Hide:
        m_pointerIn = false;
        if (m_pointerOutline)
            m_pointerOutline->hide();
        break;
    case QEvent::ParentChange:
        delete m_pointerOutline.data(); // made again beside the canvas where it now is
        break;
    default:
        break;
    }
    return QWidget::event(event);
}

void DrawingCanvas::focusOutEvent(QFocusEvent *event)
{
    clearPenUiLatch(); // never leave a control stuck pressed on focus loss
    finishInterruptedStroke(); // a live stroke commits, never orphans
    if (m_camDrag >= 0)
        shotCameraFinishDrag(); // ...and so does a camera drag
    if (m_qsHeld) {    // pen focus torn away mid-hold: drop the held flag so
        m_qsHeld = false; // the UI never sticks in the held state
        updateQuickShapeUi();
    }

    // Focus moving elsewhere bakes a READY temporary shape (a stroke still
    // being drawn is left to the normal release path) — through the stage-8
    // pre-flight, so a locked/hidden layer makes this an ANNOUNCED discard,
    // never a silent one.
    if (m_quickShape.hasActiveShape())
        commitQuickShape();
    // Losing focus mid-hold would otherwise leave the pan modifier stuck on.
    m_spaceHeld = false;
    m_spaceTap = false;
    if (!m_panning)
        setCursor(toolCursor());
    QWidget::focusOutEvent(event);
}

void DrawingCanvas::mousePressEvent(QMouseEvent *event)
{
    // A press here means no playhead drag is under way (batch I-1b): one that never had its
    // release (a window took the mouse) does not keep the Move box waiting.
    setScrubbing(false);
    // Edit Shape mode swallows every canvas press: nodes drag, taps outside
    // commit — nothing here may start a brush stroke.
    if (m_qsEditing && event->button() == Qt::LeftButton) {
        quickShapeEditPress(event->position());
        return;
    }

    // Pan: middle-button drag, or spacebar held + left drag.
    if (event->button() == Qt::MiddleButton
        || (m_spaceHeld && event->button() == Qt::LeftButton)) {
        m_panning = true;
        m_panStartScreen = event->pos();
        m_panStartOffset = m_panOffset;
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    // Turn: R held + left drag (batch C). The angle the press makes with the drawing's
    // centre is held under the pointer as it goes round.
    // IN EXPLORE VIEW a plain drag does the same (round 4D2; Figma C4-5 section 4, the user's answer 4): nothing else uses
    // it there - Explore view never moves the camera, a card or a model, and never writes a key.
    if ((m_rotateHeld || (m_setView == SetView::Explore && setViewNow(shotCameraView()) == SetView::Explore))
        && event->button() == Qt::LeftButton) {
        m_rotating = true;
        if (m_setView == SetView::Explore) { // round the middle of what is seen, left and right; up and down above it (4D)
            exploreRecentre();
            m_exploreGrab = event->position();
            m_exploreRiseStart = m_exploreRise;
        }
        m_viewRotStartAngle = viewAngleAt(event->position());
        m_viewRotStartView = m_viewRotation;
        return;
    }

    if (!m_panel || event->button() != Qt::LeftButton)
        return;

    // EXPLORE VIEW and TOP VIEW (round 4D): the drawing is not what is shown - no pick, no axis.
    if (setViewNow(shotCameraView()) != SetView::Camera) {
        shotCameraPress(event->position(), event->modifiers());
        return;
    }

    // THE EYEDROPPER (batch D) before every tool - after the view's Space and R: a pick never
    // draws, never moves a box or the camera. Armed (the Colors panel's button, I), or Alt
    // held with the Brush.
    if (pickWanted(event->modifiers())) {
        m_altHeld = event->modifiers() & Qt::AltModifier;
        beginColorPick(event->position());
        return;
    }

    // THE SYMMETRY AXIS'S GRIP (batch H): a press on it takes the axis and never draws -
    // whatever the layer is (the axis is not the layer's). The pen's press comes here too
    // (tabletEvent leaves the grip to Qt's mouse, as it leaves a pan and a pick).
    if (symmetryGripAt(event->position())) {
        m_symmetryDrag = true;
        m_symmetryDragFrom = symmetryAxis();
        m_symmetryDragWasSet = m_symmetryAxisSet;
        refreshToolCursor();
        return;
    }

    // The shot camera's tool takes every left press (after the pan above:
    // Space and the middle button are the view's, never the camera's).
    if (m_tool == Camera) {
        if (m_stageMode)
            stagePress(event->position());
        else
            shotCameraPress(event->position(), event->modifiers()); // (Alt: a 3D scene's free turn)
        return;
    }

    // Ctrl + Left click: Photoshop-style auto-select — pick the topmost
    // VISIBLE layer with opaque pixels under the cursor, whatever layer it
    // lives on; the Layers panel highlights that row. Warp mode keeps Ctrl
    // for its mesh-topology editing.
    if ((event->modifiers() & Qt::ControlModifier)
        && !(m_xformActive && m_xformUiMode == XformWarp)) {
        const QPoint cp = toCanvas(event->pos());
        if (QRect(QPoint(0, 0), canvasSize()).contains(cp)) {
            for (int i = m_panel->layers.size() - 1; i >= 0; --i) {
                const Layer &layer = m_panel->layers.at(i);
                if (isGroupLayer(layer)
                    || layer.type == QLatin1String("background")
                    || !m_panel->layerEffectivelyVisible(layer)
                    || layer.image.isNull())
                    continue;
                if (qAlpha(layer.image.pixel(cp)) > 25) {
                    emit layerPickRequested(layer.id);
                    break;
                }
            }
        }
        return; // the pick click never draws and never starts a box drag
    }

    // A 3D LAYER WITH THE MOVE TOOL (round 3C; Figma C3-2 section 4): a corner handle sizes the model,
    // a ring turns it, anywhere else in its box or inside the rings' circle moves it (no dead spots on
    // the gizmo, the user's answer after hand test 3C); nothing anywhere else. No Animate diamond is
    // needed. With the diamond on the box is the keys' own, below - only the rings are taken here.
    if (event->button() == Qt::LeftButton && modelMode()) {
        int corner = -1;
        bool backHalf = false;
        double grabAt = 0.0;
        const ModelPart hit = modelHit(event->position(), event->modifiers(), &corner, &backHalf, &grabAt);
        if (hit >= ModelOrbit || !poseMode()) {
            if (hit == ModelScale)
                m_cornerShapeHeld = modelCornerCursorAt(event->position());
            modelPress(event->position(), hit, corner, backHalf, grabAt);
            return;
        }
    }

    // LAYER MOTION (batch I-1): the Move box on an animated layer - a press inside moves it,
    // on a corner sizes it, just outside turns it; nothing anywhere else.
    if (event->button() == Qt::LeftButton && poseMode()) {
        // THE POSING PIVOT BY HAND (round GA-b, reworked 2026-12-05): with Pivot Point on, the cross is a handle - it
        // wins over the box under it, as the drawing's Pivot Point marker does (hitTestBox).
        if (posePivotHandleAt(event->position())) {
            m_pivotStart = posingPivot();
            m_pivotLive = m_pivotStart;
            m_pivotPressW = event->position();
            m_pivotMoved = false;
            // The art stays still while the cross is dragged (decision d), so the map from the art as drawn to the
            // screen is fixed for the drag: the layer's pose at the playhead, its group's, the view. Always a turn
            // and a size above 0, so always undone: the cross follows the pen at every frame, keys or no keys there.
            // (Before, the pivot moved the in-betweens and the cross's map went singular where the keys' turns
            // cancelled - hand test GA-b's 9302 px key.)
            const QTransform toWidget = layerPoseTransform(posePivot(), poseNow()) * poseParent() * viewTransform();
            m_pivotCrossW = toWidget.map(m_pivotStart);
            m_pivotFromWidget = toWidget.inverted();
            m_cornerShapeHeld = Qt::ArrowCursor;
            m_poseTurnCorner = -1;
            m_poseDrag = PosePivot;
            update();
            return;
        }
        PoseDrag hit = poseHit(event->position());
        // An animated 3D layer: inside the rings' circle, where the keys' box does not reach, a drag
        // moves it as a drag inside the box does - no dead spots on the gizmo (the user's answer after
        // hand test 3C). The rings themselves were taken above.
        if (hit == PoseNone && modelMode() && modelHit(event->position(), event->modifiers()) == ModelMove)
            hit = PoseMove;
        if (hit != PoseNone) {
            // A corner (the user's A; a drawing's too since round UT2): its arrow is held through the drag.
            m_cornerShapeHeld = hit == PoseScale ? boxCornerCursorAt(event->position()) : Qt::ArrowCursor;
            // A turn: the corner whose curved arrow follows it round (hand test UT2).
            m_poseTurnCorner = hit == PoseRotate ? poseTurnCornerAt(event->position()) : -1;
            m_poseStart = poseNow(); // the keys' pose at the playhead: read before the drag begins
            m_poseLive = m_poseStart;
            m_poseDrag = hit;
            // In a moving group the layer's own pose is under the group's (round GA-a): the drag is read
            // back through the group's pose at the playhead, so the art follows the pen.
            m_posePressC = poseParent().inverted().map(toCanvasF(event->position()));
            // A turn and a size go about the CROSS - the posing pivot as posed now (round GA-b, reworked: decision b);
            // the motion centre's place until the cross is moved, as before.
            m_posePivotC = crossFor(m_poseStart);
            update();
        }
        return;
    }

    // Transform box intercepts every left-click while Move is active, so its
    // handles/rotation zones work even where they fall outside the canvas
    // rect. A press on empty space (XNone) is swallowed but keeps the box.
    if (m_xformActive && m_tool == Move) {
        // Warp mode has its own modifier-aware interactions.
        if (m_xformUiMode == XformWarp) {
            const int hit = warpPointAt(event->position());
            if (event->modifiers() & Qt::ControlModifier) {
                // Ctrl+click: edit the mesh topology — remove the point under
                // the cursor, or add one where the mesh was clicked.
                if (hit >= 0)
                    removeWarpPoint(hit);
                else
                    addWarpPointAt(event->position());
                return;
            }
            if (event->modifiers() & Qt::ShiftModifier) {
                // Shift+click: toggle the point in/out of the selection.
                if (hit >= 0) {
                    if (m_warpSel.contains(hit))
                        m_warpSel.remove(hit);
                    else
                        m_warpSel.insert(hit);
                    update();
                }
                return;
            }
            if (hit >= 0) {
                // Plain press on a point: drag it — together with the rest of
                // the selection if it belongs to one, alone otherwise.
                if (!m_warpSel.contains(hit))
                    m_warpSel = {hit};
                m_warpIdx = hit;
                m_xformMode = XWarpPt;
                m_dragStartCanvas = toCanvasF(event->position());
                m_warp0 = m_warp;
                m_quad0 = m_quad; // applyXformDrag's sanity guard reads it
                update();
                return;
            }
            // Empty area: rubber-band marquee to select multiple points.
            m_warpMarquee = true;
            m_marqueeStartW = m_marqueeEndW = event->position();
            m_xformMode = XWarpBox;
            update();
            return;
        }

        m_xformMode = hitTestBox(event->position());
        // A PRESS ANYWHERE ELSE MOVES THE LAYER (Q-B1, the user's decision of
        // 2026-11-11), as Photoshop's Move tool does: in the trial, three presses
        // below the paper moved nothing before one on it did. The handles and the
        // rotate zones just outside the corners keep theirs (hitTestBox, first).
        if (m_xformMode == XNone)
            m_xformMode = XMove;
        if (m_xformMode != XNone) {
            m_dragStartCanvas = toCanvasF(event->position());
            m_quad0 = m_quad;
            m_warp0 = m_warp;
            m_pivot0 = m_xformMode == XPivot ? m_pivot : pivotPoint();
            if (m_xformMode == XPivot && !m_pivotCustom)
                m_pivot0 = pivotPoint(); // start from the tracked centre
            if (m_xformMode == XRotate)
                m_rotStart0 = std::atan2(m_dragStartCanvas.y() - m_pivot0.y(),
                                         m_dragStartCanvas.x() - m_pivot0.x());
        }
        return;
    }

    // Floating paste intercepts every left-click: inside it (Move tool)
    // starts dragging it, anywhere else commits it and swallows the click.
    if (m_floatActive && m_floatFromPaste) {
        const QPointF cpt = toCanvasF(event->position());
        if (m_tool == Move && floatBounds().contains(cpt)) {
            m_floatDragging = true;
            m_floatGrabC = cpt;
            m_floatGrabDelta = m_floatDelta;
        } else {
            commitFloating(); // click-away commits
        }
        return;
    }

    // Perspective tool: press on a VP handle grabs it (select + drag);
    // pressing empty space TAP-CREATES the next VP anywhere in the workspace,
    // inside OR outside the canvas (VP1 starts the horizon, VP2 tilts it, a
    // tap clearly off the horizon adds VP3). Runs BEFORE the on-canvas and
    // editable-layer gates — guide editing never touches pixels.
    if (m_tool == Perspective) {
        // A ROOM'S GUIDES (round PG; the user's answer 5): its vanishing points are worked out from its
        // view - a press on one selects it (the bar's colour is then its own), and nothing is added,
        // moved or removed by hand: a tap elsewhere, and a drag (mouseMoveEvent), are refused with the
        // note that says how they are changed.
        syncRoomGuides();
        if (m_perspective.linked()) {
            m_perspRefused = false;
            m_perspGesture = false;
            m_perspHandle = m_perspective.hitTest(event->position(), viewTransform());
            if (m_perspHandle >= 0) {
                m_perspective.setSelected(m_perspHandle);
                emit perspectiveEdited();
                update();
            } else {
                m_perspRefused = true;
                showNote(roomGuidesRefusal(m_perspective.room().name), kNoteMs, true);
            }
            return;
        }
        // Snapshot BEFORE the gesture mutates anything; the matching command
        // is pushed on release (create+place or move = one undo entry).
        m_perspBefore = perspectiveInKeySpace();
        m_perspHandle = m_perspective.hitTest(event->position(), viewTransform());
        if (m_perspHandle >= 0) {
            m_perspGesture = true;
            m_perspGestureText = QStringLiteral("Move Vanishing Point");
            m_perspective.setSelected(m_perspHandle);
            emit perspectiveEdited();
            update();
        } else {
            m_perspHandle =
                m_perspective.addVanishingPoint(toCanvasF(event->position()));
            if (m_perspHandle >= 0) { // keep dragging to fine-place the new VP
                m_perspGesture = true;
                m_perspGestureText = QStringLiteral("Create Vanishing Point");
                emit perspectiveEdited();
                update();
            }
        }
        return;
    }

    // A click anywhere (canvas or letterbox) bakes a pending QuickShape
    // before anything else happens — the classic tap-away commit.
    if (m_quickShape.hasActiveShape() && event->button() == Qt::LeftButton)
        m_quickShape.requestCommit();

    // Widget-wide press acceptance for the PAINTING tools (canvas-edge fix):
    // a Brush or Eraser stroke may begin in the gutter — out-of-paper points
    // flow to the engine, which clips PIXELS to the document while keeping
    // the path for smoothing/spacing/scatter. Document-anchored tools
    // (shapes, fill, move) keep the paper gate.
    // A SELECTION MAY START OFF THE PAPER TOO (the user's note 1.10, 2026-11-10): a
    // drag begun on the paper could always run off it, and what a selection takes is
    // trimmed to the layer when it is used, so the gate only stopped a marquee being
    // started from outside the art's corner.
    const bool selecting = m_tool == SelectRect || m_tool == SelectEllipse || m_tool == Lasso
        || m_tool == SelectPoly;
    if (!onPaper(event->position()) && m_tool != Brush && m_tool != Eraser && !selecting
        && !(m_tool == Fill && drawsThroughCamera())) // (through the camera the card is where it is seen: round 4E2)
        return;
    if (!editableActiveLayer()) {
        // Locked / hidden / missing layer: the press changes nothing. Batch G: the cursor
        // already said "not allowed" here; a lock or an eye says why, by the pointer.
        sayEditRefused(event->position());
        return;
    }

    // Selection Modifier "Move" mode: with a live selection, dragging any
    // selection tool translates the OUTLINE only (never pixels).
    if (m_selOutlineMove && !m_selectionPath.isEmpty()
        && (m_tool == SelectRect || m_tool == SelectEllipse || m_tool == Lasso
            || m_tool == SelectPoly)) {
        m_selOutlineDrag = true;
        m_selOutlineStartC = toCanvasF(event->position());
        m_selOutlineBase = m_selectionPath;
        return;
    }

    switch (m_tool) {
    case Eraser: {
        // The Eraser is an engine brush (the erase composite pass): same
        // stroke pipeline as the Brush - stamps, pressure, the decimated
        // preview, the commit-based undo - with the eraseMode Brush swapped
        // in for the stroke. The old QPainter round-pen path (hard-edged,
        // pressure-blind, snapshot undo) is retired. No QuickShape for the
        // eraser: hold-to-shape stays a Brush gesture.
        if (m_paintCommitPending)
            break; // UI remains responsive while the previous stroke publishes
        // Through the camera (round 4E2): where the press lands on the card - or its refusal, and no stroke.
        m_throughStroke = drawsThroughCamera();
        if (m_throughStroke && !throughCameraPress(event->position(), nullptr)) {
            m_throughStroke = false;
            break;
        }
        holdNotesForStroke(); // batch I-1b, note 6: the notes go until the release
        beginLayerEdit();
        m_brushStroke = true;
        emit liveBrushStrokeStarted(); // live input only (see the signal)
        beginBrushStroke(
            stabilizeStrokePoint(strokeCanvasF(event->position()), true), 1.0);
        break;
    }
    case Brush: {
        if (m_paintCommitPending)
            break; // UI remains responsive while the previous stroke publishes
        // Through the camera (round 4E2): where the press lands on the card - or its refusal, and no stroke. (No
        // QuickShape through the camera: its shape is drawn on the paper as it is held.)
        m_throughStroke = drawsThroughCamera();
        if (m_throughStroke && !throughCameraPress(event->position(), nullptr)) {
            m_throughStroke = false;
            break;
        }
        holdNotesForStroke(); // batch I-1b, note 6
        // Mouse strokes carry no pressure: fixed 1.0 (tablets use tabletEvent).
        beginLayerEdit();
        m_brushStroke = true;
        emit liveBrushStrokeStarted(); // live input only (see the signal)
        const QPointF pt =
            stabilizeStrokePoint(strokeCanvasF(event->position()), true);
        if (m_quickShapeEnabled && !m_throughStroke) {
            applyQuickShapeTiming();
            captureQuickShapeBrush();
            m_quickShape.pointerPress(pt, 1.0);
            m_qsHeld = true;
            m_qsHoldTick->start(); // hold-progress feedback (stage 9)
            updateQuickShapeUi();
        }
        beginBrushStroke(pt, 1.0);
        break;
    }
    case Shapes:
        holdNotesForStroke(); // batch I-1b, note 6
        if (m_shapeKind == ShapePolygon) {
            m_shapeCurrentC = toCanvasF(event->position());
            m_polygonPts.append(m_shapeCurrentC);
            setMouseTracking(true); // rubber segment follows the hover
        } else {
            m_shapeDrag = true;
            m_shapeStartC = m_shapeCurrentC = toCanvasF(event->position());
        }
        update();
        break;
    case Fill: {
        // Through the camera (round 4E2): the click carried onto the card's paper, the region there filled.
        QPointF onCard;
        const bool fillThrough = drawsThroughCamera();
        if (fillThrough && !throughCameraPress(event->position(), &onCard))
            break;
        const QPoint at = fillThrough ? QPoint(qFloor(onCard.x()), qFloor(onCard.y())) : toCanvas(event->pos());
        if (fillThrough && !QRect(QPoint(0, 0), canvasSize()).contains(at))
            break; // (beside the card's paper)
        holdNotesForStroke(); // batch I-1b, note 6
        beginLayerEdit();
        floodFill(at);
        finalizeLayerEdit(QStringLiteral("Fill"));
        emit contentChanged();
        if (fillThrough) { // the set drawn anew with the fill (no stroke to hold the picture for)
            m_throughHold = false;
            update();
        }
        break;
    }
    case SelectRect:
    case SelectEllipse:
        // Add/Subtract combine the new shape with the pre-drag selection;
        // Replace starts fresh. (A bare click = degenerate drag: Replace clears,
        // Add/Subtract leave the existing selection untouched.)
        m_selGestureBase = m_selectionPath; // selection-history "before" snapshot
        m_selBase = m_selOp == SelReplace ? QPainterPath() : m_selectionPath;
        clearSelection();
        m_selDrag = true;
        m_selStartC = m_selCurrentC = toCanvasF(event->position());
        updateAntsTimer();
        update();
        break;
    case Lasso:
        m_selGestureBase = m_selectionPath;
        m_selBase = m_selOp == SelReplace ? QPainterPath() : m_selectionPath;
        clearSelection();
        m_selDrag = true;
        m_lassoPts.clear();
        m_lassoPts.append(toCanvasF(event->position()));
        m_selCurrentC = m_lassoPts.first();
        updateAntsTimer();
        update();
        break;
    case SelectPoly:
        // Polygon selection: each click drops a vertex (no drag). The first
        // vertex captures the pre-drag selection (for Add/Subtract) and clears
        // the live one; a rubber segment follows the cursor until close.
        if (m_lassoPts.isEmpty()) {
            m_selGestureBase = m_selectionPath;
            m_selBase = m_selOp == SelReplace ? QPainterPath() : m_selectionPath;
            clearSelection();
        }
        m_lassoPts.append(toCanvasF(event->position()));
        m_selCurrentC = m_lassoPts.last();
        setMouseTracking(true); // rubber segment tracks the hover
        updateAntsTimer();
        update();
        break;
    case Move:
        // With a selection, the transform box is active (handled by the
        // intercept above). Without one, Move does nothing.
        break;
    case Camera:
    case Perspective: // handled by the intercept above; nothing draws here
        break; // non-drawing tools: their panels drive the overlays
    }
}

void DrawingCanvas::mouseMoveEvent(QMouseEvent *event)
{
    if (m_qsEditing) {
        quickShapeEditMove(event->position());
        return;
    }
    if (m_panning) {
        m_panOffset = m_panStartOffset + QPointF(event->pos() - m_panStartScreen);
        update();
        return;
    }
    if (m_rotating && m_setView == SetView::Explore) {
        // Explore view (round 4D): the set turns under the pointer - dragged to the right the eye goes round to the left,
        // dragged down it climbs.
        const QPointF d = event->position() - m_exploreGrab;
        m_exploreRise = qBound(-kExploreRiseMost, m_exploreRiseStart + d.y() * kExploreTurn, kExploreRiseMost);
        setViewRotation(std::remainder(m_viewRotStartView - (m_viewFlipH ? -1.0 : 1.0) * d.x() * kExploreTurn, 360.0));
        emit viewRotationChanged(m_viewRotation);
        return;
    }
    if (m_rotating) {
        const double turned = m_viewRotStartView + viewAngleAt(event->position()) - m_viewRotStartAngle;
        setViewRotation(std::remainder(turned, 360.0)); // -180 .. 180, as the zoom bar's dial
        emit viewRotationChanged(m_viewRotation);
        return;
    }
    if (m_picking) { // the eyedropper's ring follows, sampling (batch D)
        moveColorPick(event->position());
        return;
    }
    if (m_symmetryDrag) {
        // The grip drags the axis left or right (batch H): to the pointer's place on the
        // paper, a whole pixel column, never off the paper.
        if (m_panel) {
            const shotcam::Stage s = stage();
            const int onCanvas = qBound(0, qRound(toCanvasF(event->position()).x()), s.canvas.width());
            setSymmetryAxis(onCanvas - s.origin.x());
        }
        return;
    }
    if (!(event->buttons() & Qt::LeftButton)) {
        // Hover: Alt with the Brush, or a pick waiting, shows the dropper (always the black one,
        // D-3); nothing else follows the hover meanwhile.
        const bool alt = event->modifiers() & Qt::AltModifier;
        if (alt != m_altHeld || m_pickCursorOn || m_pickArmed) {
            m_altHeld = alt;
            refreshPickCursor();
            if (m_pickCursorOn)
                return;
        }
    }
    if (m_tool == Camera) {
        if (m_stageMode)
            stageMove(event->position(), event->buttons(), event->modifiers());
        else
            shotCameraMove(event->position(), event->buttons(), event->modifiers());
        return;
    }
    if (m_tool == Perspective) {
        syncRoomGuides(); // (round PG: a room's guides are what is hit)
        if (m_perspective.linked() && (event->buttons() & Qt::LeftButton) && m_perspHandle >= 0) {
            // A room's vanishing point is never dragged by hand (answer 5): said once, nothing moves.
            const QPointF held = viewTransform().map(m_perspective.shownPoint(m_perspHandle));
            if (!m_perspRefused && QLineF(held, event->position()).length() > 4.0) {
                m_perspRefused = true;
                showNote(roomGuidesRefusal(m_perspective.room().name), kNoteMs, true);
            }
        } else if (m_perspective.linked() && (event->buttons() & Qt::LeftButton)) {
            // (a press that missed every handle: refused at the press)
        } else if ((event->buttons() & Qt::LeftButton) && m_perspHandle >= 0) {
            m_perspective.moveVanishingPoint(m_perspHandle,
                                             toCanvasF(event->position()));
            update();
        } else if (!(event->buttons() & Qt::LeftButton)) {
            // Idle hover: the handle under the cursor grows slightly.
            const int hover =
                m_perspective.hitTest(event->position(), viewTransform());
            if (hover != m_perspHover) {
                m_perspHover = hover;
                update();
            }
        }
        return;
    }
    // A 3D LAYER WITH THE MOVE TOOL (round 3C): its drag, live; and with no button down, the ring
    // under the pen - brighter, the others fainter, the status bar saying what it does.
    if (m_modelDrag != ModelNone) {
        modelMove(event->position(), event->modifiers());
        return;
    }
    if (!(event->buttons() & Qt::LeftButton) && m_tool == Move) {
        ModelPart under = modelMode() ? modelHit(event->position(), event->modifiers()) : ModelNone;
        if (under < ModelOrbit || under == ModelFree)
            under = ModelNone; // only a ring lights up
        if (under != m_modelHover) {
            m_modelHover = under;
            update();
            queueNoteBarSync();
        }
    }
    // THE POSING PIVOT BY HAND (round GA-b, reworked 2026-12-05: decision d): the cross follows the pen and lands on the
    // art as shown at the playhead. Nothing else moves - not the art, the faint copies, the dotted path or a key.
    if (m_poseDrag == PosePivot) {
        if (!poseLayer()) {
            m_poseDrag = PoseNone;
            update();
            return;
        }
        const QPointF d = event->position() - m_pivotPressW;
        if (!m_pivotMoved && QLineF(QPointF(), d).length() < 3.0)
            return; // not yet a drag: a double-click's two presses wobble (the answer 4's double-click)
        m_pivotMoved = true;
        m_pivotLive = m_pivotFromWidget.map(m_pivotCrossW + d);
        update();
        return;
    }
    // LAYER MOTION (batch I-1): the Move box's drag on an animated layer, live.
    if (m_poseDrag != PoseNone) {
        const QPointF p = poseParent().inverted().map(toCanvasF(event->position())); // through its group (GA-a)
        shotcam::LayerPose live = m_poseStart;
        if (m_poseDrag == PoseMove) {
            live.dx = m_poseStart.dx + (p.x() - m_posePressC.x());
            live.dy = m_poseStart.dy + (p.y() - m_posePressC.y());
        } else if (m_poseDrag == PoseScale) {
            const double r0 = QLineF(m_posePivotC, m_posePressC).length();
            const double r1 = QLineF(m_posePivotC, p).length();
            if (r0 > 1e-3)
                live.scale = qBound(0.01, m_poseStart.scale * r1 / r0, 100.0);
        } else if (m_poseDrag == PoseRotate) {
            const QPointF a = m_posePressC - m_posePivotC, b = p - m_posePivotC;
            double turn = qRadiansToDegrees(std::atan2(b.y(), b.x()) - std::atan2(a.y(), a.x()));
            turn = shotcam::normalisedAngle(turn);
            if (event->modifiers() & Qt::ShiftModifier)
                turn = std::round(turn / 15.0) * 15.0;
            live.rotation = m_poseStart.rotation + turn;
        }
        // About a MOVED cross (round GA-b, reworked: decision b): the key's move takes what keeps the cross's point of
        // the art where it is - the art turns and sizes about the cross. At the motion centre nothing to take: the
        // turn and the size about it leave the move as it was, as always.
        if (m_poseDrag != PoseMove && posingPivot() != posePivot()) {
            const QPointF slip = m_posePivotC - crossFor(live);
            live.dx += slip.x();
            live.dy += slip.y();
        }
        m_poseLive = live;
        update();
        if (m_poseDrag == PoseRotate) { // the curved arrow follows its corner round, this move (hand test UT2)
            refreshToolCursor();
            syncWindowCursor();
        }
        return;
    }
    if (m_xformActive && m_tool == Move) {
        if ((event->buttons() & Qt::LeftButton) && m_xformMode == XWarpBox) {
            m_marqueeEndW = event->position(); // rubber band follows
            update();
            return;
        }
        if ((event->buttons() & Qt::LeftButton) && m_xformMode != XNone) {
            applyXformDrag(toCanvasF(event->position()),
                           event->modifiers() & Qt::ShiftModifier);
            // A TURNING DRAG: the curved arrow follows the corner it took round as the box turns (hand test UT2).
            // A corner's or a side's arrow stays as it was at the press.
            if (m_xformMode == XRotate)
                setCursor(xformTurnCursor(m_rotateCorner & 3));
        } else if (m_xformMode != XNone) {
            // A MOVE WITH NO BUTTON WHILE A DRAG IS OPEN (gate UT2R, 2026-12-04, (ut2r-m9)): Windows sends the window
            // under its own pointer a move when windows change round it, with the buttons as Windows knows them - and a
            // pen is not Windows' mouse, so that move can come with no button between a drag's press and its release.
            // It is not a hover: the drag's arrow stays until the release (as a 3D layer's and the keys' box's do,
            // toolCursorKind). Before, the box took it for one - the four arrows, and a corner's or a side's arrow did
            // not come back for the rest of the drag.
        } else {
            // Hover feedback; anywhere off the box is a move too (Q-B1).
            const XformMode hover = hitTestBox(event->position());
            updateXformCursor(hover == XNone && m_xformUiMode != XformWarp ? XMove : hover);
            if (m_xformUiMode == XformWarp) { // enlarge the hovered point
                const int h = warpPointAt(event->position());
                if (h != m_warpHoverIdx) {
                    m_warpHoverIdx = h;
                    update();
                }
            }
        }
        return;
    }
    if (m_floatDragging) {
        // Whole-pixel deltas, CLAMPED so the buffer stays fully on-canvas.
        // The layer is exactly canvas-sized: pixels released past an edge
        // cannot be stored and drawImage() would destroy them at commit (the
        // "eaten corner" — proven by debug_4). Clamping keeps the moved art
        // flush against the edge instead, so it survives a round trip. The
        // preview uses the SAME clamp, so preview == commit.
        const QPointF raw = m_floatGrabDelta + (toCanvasF(event->position()) - m_floatGrabC);
        const QPointF whole(qRound(raw.x()), qRound(raw.y()));
        // A layer that keeps art past the stage takes a paste anywhere (batch B1);
        // a Background still keeps its paste on the stage.
        const Layer *target = m_panel ? m_panel->activeLayer() : nullptr;
        m_floatDelta = m_floatFromPaste && target && keepsArt(*target) ? whole : clampFloatDelta(whole);
        update(); // display-only: the layer is untouched until commit
        return;
    }
    if (m_selOutlineDrag) {
        // Outline-only move: whole-pixel deltas keep the region snapped to the
        // pixel grid, so a later lift/cut covers exactly what the ants show.
        const QPointF raw = toCanvasF(event->position()) - m_selOutlineStartC;
        m_selectionPath = m_selOutlineBase.translated(qRound(raw.x()), qRound(raw.y()));
        update(); // display only — no layer writes
        return;
    }
    if (m_selDrag) {
        m_selCurrentC = toCanvasF(event->position());
        if (m_tool == Lasso
            && (m_lassoPts.isEmpty()
                || QLineF(m_lassoPts.last(), m_selCurrentC).length() >= 1.0))
            m_lassoPts.append(m_selCurrentC);
        update(); // in-progress selection outline
        return;
    }
    if (m_tool == SelectPoly && !m_lassoPts.isEmpty()) {
        m_selCurrentC = toCanvasF(event->position()); // rubber segment endpoint
        update();
        return;
    }
    if (m_shapeDrag || (m_tool == Shapes && !m_polygonPts.isEmpty())) {
        m_shapeCurrentC = toCanvasF(event->position());
        if (m_shapeDrag && m_shapeKind == ShapeLine) // snap the line to a VP ray
            m_shapeCurrentC = m_perspective.snapToRay(m_shapeStartC, m_shapeCurrentC);
        update(); // live preview
        return;
    }
    if (m_quickShape.hasActiveShape() && (event->buttons() & Qt::LeftButton)) {
        // Recognized: the held pointer rotates/scales the corrected vector.
        m_quickShape.pointerMove(toCanvasF(event->position()), 1.0);
        return;
    }
    if (m_brushStroke) {
        // Stabilize BEFORE the perspective snap so a snapped stroke stays
        // exactly on its ray; QuickShape and the engine receive the same
        // filtered point (mouse: fixed pressure).
        // (Through the camera - round 4E2 - a point that misses the card is left out, and nothing snaps.)
        bool lands = true;
        const QPointF raw = strokeCanvasF(event->position(), &lands);
        if (!lands)
            return;
        const QPointF stable = stabilizeStrokePoint(raw, false);
        const QPointF pt = m_throughStroke ? stable : m_perspective.snapPoint(stable);
        if (m_quickShapeEnabled && m_tool == Brush && !m_throughStroke)
            m_quickShape.pointerMove(pt, 1.0);
        moveBrushStroke(pt, 1.0);
        return;
    }
}

void DrawingCanvas::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton)
        releaseHeldNotes(); // batch I-1b, note 6: a drawing tool's stroke is over
    if (m_qsEditing && event->button() == Qt::LeftButton) {
        quickShapeEditRelease();
        return;
    }
    if (m_panning
        && (event->button() == Qt::MiddleButton || event->button() == Qt::LeftButton)) {
        m_panning = false;
        setCursor(m_spaceHeld ? QCursor(Qt::OpenHandCursor) : toolCursor());
        return;
    }
    if (m_rotating && event->button() == Qt::LeftButton) {
        m_rotating = false;
        if (m_rotateHeld) {
            setCursor(Qt::ArrowCursor);
        } else {
            setCursor(toolCursor());
            refreshBoxCursorAfterViewChange(); // the Move box's handle under the pen (hand test UT2)
        }
        update(); // R let go during the drag: the indicator goes with it
        return;
    }
    if (m_picking && event->button() == Qt::LeftButton) { // the eyedropper lands (batch D)
        m_altHeld = event->modifiers() & Qt::AltModifier;
        endColorPick();
        return;
    }
    if (m_symmetryDrag && event->button() == Qt::LeftButton) {
        // The grip let go (batch H): the axis is where it was put - said once, if it moved.
        m_symmetryDrag = false;
        const bool moved = symmetryAxis() != m_symmetryDragFrom;
        if (!moved && !m_symmetryDragWasSet)
            resetSymmetryAxis(); // a press without a move leaves "the middle" the middle
        refreshToolCursor();
        if (moved)
            emit symmetryAxisEdited();
        return;
    }
    if (m_tool == Camera && event->button() == Qt::LeftButton) {
        if (m_stageMode) {
            stageRelease();
            stageUpdateCursor(stageHandleAt(event->position()));
            return;
        }
        if (m_camDrag >= 0) {
            const bool onPlan = setDragUnderWay();
            if (onPlan) // Top View's point (round 4D), or the rest of 4D2: where it is let go
                shotCameraMove(event->position(), Qt::LeftButton, event->modifiers());
            m_camShift = event->modifiers() & Qt::ShiftModifier;
            m_camPointer = event->position();
            m_camLive = shotCameraDragState(event->position(), m_camShift);
            shotCameraFinishDrag();
            if (onPlan && setViewNow(shotCameraView()) == SetView::Top) { // the outline and its words, where it is now
                setHoverAt(event->position());
                return;
            }
        }
        shotCameraUpdateCursor(shotCameraHitTest(event->position()));
        return;
    }
    if (m_tool == Perspective && event->button() == Qt::LeftButton) {
        if (m_perspGesture) {
            m_perspGesture = false;
            pushPerspectiveCommand(m_perspBefore, m_perspGestureText);
        }
        m_perspHandle = -1;
        return;
    }
    // A 3D LAYER WITH THE MOVE TOOL (round 3C): the pen lifted - what the drag made of the model is
    // the page's to keep, as one undo step.
    if (m_modelDrag != ModelNone && event->button() == Qt::LeftButton) {
        modelRelease(false);
        return;
    }
    // THE POSING PIVOT BY HAND (round GA-b, reworked): let go somewhere new - the page keeps it, one undo step, no
    // key changed. Where it was: nothing.
    if (m_poseDrag == PosePivot && event->button() == Qt::LeftButton) {
        m_poseDrag = PoseNone;
        const QPointF made = m_pivotLive;
        const int layerIndex = m_panel ? m_panel->activeLayerIndex : -1;
        if (made != m_pivotStart && layerIndex >= 0 && poseLayer())
            emit layerPivotEdited(layerIndex, made, false);
        update();
        refreshToolCursor();
        syncWindowCursor();
        return;
    }
    // LAYER MOTION (batch I-1): the Move box let go - the pose it made is the key at the
    // playhead, which the page writes (one undo step). Unchanged: nothing.
    if (m_poseDrag != PoseNone && event->button() == Qt::LeftButton) {
        m_poseDrag = PoseNone;
        m_cornerShapeHeld = Qt::ArrowCursor;
        m_poseTurnCorner = -1;
        const shotcam::LayerPose made = m_poseLive;
        const QPointF pivot = posePivot();
        const int layerIndex = m_panel ? m_panel->activeLayerIndex : -1;
        if (made != m_poseStart && layerIndex >= 0)
            emit layerPoseEdited(layerIndex, made, pivot);
        update();
        refreshToolCursor(); // a corner's held arrow gives way to what is under the pen now
        syncWindowCursor();
        return;
    }
    if (m_quickShape.hasActiveShape() && event->button() == Qt::LeftButton
        && !m_brushStroke) {
        // The corrected vector stays as a temporary overlay after release.
        m_quickShape.pointerRelease(toCanvasF(event->position()), 1.0);
        m_qsHeld = false;
        updateQuickShapeUi();
        return;
    }
    if (m_brushStroke && event->button() == Qt::LeftButton) {
        if (m_quickShapeEnabled && m_tool == Brush)
            m_quickShape.pointerRelease(toCanvasF(event->position()), 1.0);
        m_qsHeld = false;
        endBrushStroke(m_tool == Eraser ? QStringLiteral("Eraser Stroke")
                                        : QStringLiteral("Brush Stroke"));
        updateQuickShapeUi();
        return;
    }
    if (m_xformActive && m_tool == Move && event->button() == Qt::LeftButton) {
        if (m_warpMarquee) { // marquee done: points inside become the selection
            m_warpMarquee = false;
            const QRectF r = QRectF(m_marqueeStartW, m_marqueeEndW).normalized();
            const QTransform toWidget = viewTransform();
            QSet<int> sel;
            for (int i = 0; i < m_warp.size(); ++i)
                if (r.contains(toWidget.map(m_warp.at(i).dst)))
                    sel.insert(i);
            m_warpSel = sel;
            update();
        }
        m_xformMode = XNone; // end this handle drag; the box stays for more edits
        // The held arrow gives way to what is under the pen now (hand test UT2; as the keys' box's lift does).
        const XformMode hover = hitTestBox(event->position());
        updateXformCursor(hover == XNone && m_xformUiMode != XformWarp ? XMove : hover);
        return;
    }
    if (m_floatDragging && event->button() == Qt::LeftButton) {
        m_floatDragging = false;
        if (m_moveActive)
            commitMoveDrag(); // the ONLY write of the whole move
        return;               // a paste keeps floating until click-away/Enter
    }
    if (m_selOutlineDrag && event->button() == Qt::LeftButton) {
        m_selOutlineDrag = false; // the translated outline IS the selection now
        recordSelectionChange(m_selOutlineBase); // outline moves are undoable too
        m_selOutlineBase = QPainterPath();
        return;
    }
    if (m_selDrag && event->button() == Qt::LeftButton) {
        m_selDrag = false;
        m_selCurrentC = toCanvasF(event->position());
        QPainterPath path;
        // Snap rect/ellipse bounds to the pixel grid: the ants outline, the
        // mask, and the lifted pixels then agree EXACTLY (a fractional
        // outline shaves up to 1px of boundary art off the lift).
        const QRectF raw = QRectF(m_selStartC, m_selCurrentC).normalized();
        const QRectF box(QPointF(qRound(raw.left()), qRound(raw.top())),
                         QPointF(qRound(raw.right()), qRound(raw.bottom())));
        if (m_tool == SelectRect && (box.width() >= 2.0 || box.height() >= 2.0)) {
            path.addRect(box);
        } else if (m_tool == SelectEllipse && (box.width() >= 2.0 || box.height() >= 2.0)) {
            path.addEllipse(box);
        } else if (m_tool == Lasso && m_lassoPts.size() >= 3) {
            path.addPolygon(QPolygonF(m_lassoPts)); // closes on release
            path.closeSubpath();
        }
        // Replace: the new shape (degenerate = cleared). Add/Subtract combine
        // it with the pre-drag selection (degenerate = base unchanged).
        m_selectionPath = combinedSelection(path);
        m_selBase = QPainterPath();
        m_lassoPts.clear();
        recordSelectionChange(m_selGestureBase); // one history entry per gesture
        updateAntsTimer();
        update();
        return;
    }
    if (m_shapeDrag && event->button() == Qt::LeftButton) {
        m_shapeCurrentC = toCanvasF(event->position());
        if (m_shapeKind == ShapeLine) // the commit matches the snapped preview
            m_shapeCurrentC = m_perspective.snapToRay(m_shapeStartC, m_shapeCurrentC);
        commitDragShape();
        return;
    }
}

// Delivery ended without a release — focus torn away or the mouse grab
// broken mid-stroke. The partial stroke COMMITS (work is preserved, never
// silently dropped — the QuickShape lifecycle policy, approved for strokes
// too). A stroke that deposited nothing pushes no undo entry, so a
// gutter-only interruption leaves history untouched. Nothing stays stuck:
// no open engine stroke, no held flags, no erase scratch.
void DrawingCanvas::finishInterruptedStroke()
{
    if (m_brushStroke) {
        if (m_quickShapeEnabled)
            m_quickShape.pointerRelease(m_lastBrushPt, 0.0);
        m_qsHeld = false;
        endBrushStroke(m_tool == Eraser ? QStringLiteral("Eraser Stroke")
                                        : QStringLiteral("Brush Stroke"));
        updateQuickShapeUi();
    }
    // ...and the status bar's words are free again: an interrupted stroke is over as surely as
    // a released one (batch I-1b round 1).
    releaseHeldNotes();
}

void DrawingCanvas::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (m_qsEditing && event->button() == Qt::LeftButton) {
        quickShapeEditDoubleClick(event->position());
        return; // an editing double-click never begins a brush stroke
    }

    // THE POSING PIVOT BY HAND (round GA-b; the user's answer 4 to GA-2 and decision e): a double-click on the cross,
    // Pivot Point on, puts it back at the centre of the art at the playhead (a group's: its layers' art, each through
    // its own pose there) - the page keeps it, one step, no frame changed.
    if (event->button() == Qt::LeftButton && m_poseDrag != PosePivot && posePivotHandleAt(event->position())) {
        const Layer *layer = poseLayer();
        const int layerIndex = m_panel ? m_panel->activeLayerIndex : -1;
        if (layer && layerIndex >= 0)
            emit layerPivotEdited(layerIndex, artCentreOf(*layer), true);
        update();
        return;
    }

    // The Symmetry axis's grip (batch H): a double-click puts the axis back in the middle of
    // the frame. Never a stroke.
    if (event->button() == Qt::LeftButton && symmetryGripAt(event->position())) {
        const bool moved = m_symmetryAxisSet && m_symmetryAxis != stage().frame.width() / 2;
        m_symmetryDrag = false;
        resetSymmetryAxis();
        if (moved)
            emit symmetryAxisEdited();
        return;
    }

    // Perspective: double-clicking a VP handle removes that vanishing point
    // (the horizon and guide fans re-derive from the survivors).
    if (m_tool == Perspective && event->button() == Qt::LeftButton) {
        syncRoomGuides();
        if (m_perspective.linked()) { // a room's vanishing point is not removed by hand (round PG, answer 5)
            if (m_perspective.hitTest(event->position(), viewTransform()) >= 0)
                showNote(roomGuidesRefusal(m_perspective.room().name), kNoteMs, true);
            return;
        }
        const int hit = m_perspective.hitTest(event->position(), viewTransform());
        if (hit >= 0) {
            const QJsonObject before = m_perspective.toJson();
            m_perspective.removeVanishingPoint(hit);
            m_perspHandle = -1;
            m_perspHover = -1;
            emit perspectiveEdited();
            update();
            pushPerspectiveCommand(before, QStringLiteral("Delete Vanishing Point"));
        }
        return;
    }

    // Warp: double-clicking a control point resets ONLY that point to its
    // original (un-warped, quad-mapped) position; every other point keeps its
    // deformation. The spline re-solves around the restored point.
    if (m_xformActive && m_tool == Move && m_xformUiMode == XformWarp
        && event->button() == Qt::LeftButton) {
        const int hit = warpPointAt(event->position());
        if (hit >= 0) {
            m_warp[hit].dst = boxTransform().map(m_warp.at(hit).src);
            m_warpDirty = false; // still dirty only if ANY point stays moved
            for (const WarpPt &w : std::as_const(m_warp))
                if (QLineF(w.dst, boxTransform().map(w.src)).length() > 0.1) {
                    m_warpDirty = true;
                    break;
                }
            solveWarpTps();
            m_xformMode = XNone; // cancel the drag the first press started
            update();
        }
        return;
    }

    // Double-click closes the in-progress polygon. (Its own press already
    // appended a vertex at this spot; commitPolygon() dedupes it.)
    if (m_tool == Shapes && m_shapeKind == ShapePolygon && !m_polygonPts.isEmpty()
        && event->button() == Qt::LeftButton) {
        commitPolygon();
        return;
    }
    // Double-click closes an in-progress polygon SELECTION.
    if (m_tool == SelectPoly && event->button() == Qt::LeftButton) {
        closePolygonSelection();
        return;
    }
    QWidget::mouseDoubleClickEvent(event);
}

// Stylus input: real pressure for the Brush tool. Other tools ignore() so Qt
// synthesizes ordinary mouse events for them (Shapes/Fill/Erase unchanged);
// for Brush we accept() so the same stroke is NOT also delivered as a mouse
// event (which would double-draw).
// Recursive pen hit test: childAt() returns the DEEPEST descendant (which
// can be a label or icon inside a button); walk up until the owning
// QAbstractButton — or the canvas — is found.
QAbstractButton *DrawingCanvas::penUiButtonAt(const QPointF &widgetPos) const
{
    QWidget *w = childAt(widgetPos.toPoint());
    while (w && w != this) {
        if (auto *button = qobject_cast<QAbstractButton *>(w))
            return button;
        w = w->parentWidget();
    }
    return nullptr;
}

// Every cancellation path funnels here: tablet release, focus loss,
// QuickShape teardown, tool change. (Widget destruction needs nothing —
// QPointer nulls itself.) After a clear, the next canvas stroke begins
// normally.
void DrawingCanvas::clearPenUiLatch()
{
    if (m_penUiTarget)
        m_penUiTarget->setDown(false);
    m_penUiTarget.clear();
    m_penUiDeadZone = false;
}

void DrawingCanvas::tabletEvent(QTabletEvent *event)
{
    if (event->type() == QEvent::TabletPress)
        setScrubbing(false); // no playhead drag is under way (batch I-1b; as mousePressEvent)
    // (Where the pen is - hovering above the Cintiq or drawing - PointerWatch has noted
    // already, before this: batch G.)
    // THE PEN'S SIDE BUTTONS DO NOTHING ON THE CANVAS (the user, 2026-11-11). Windows
    // reports a press made with a side button held as Qt's right (or middle) button, and
    // with the Brush or the Eraser every press below started a stroke whatever its button:
    // the batch A hand test painted with the lower side button. With the other tools Qt
    // made a right click of it, and a right click opens the grid menu. Now a side button
    // starts nothing and ends nothing, and pressed with the tip up the pen does nothing
    // until its last button is up. Every event of it is accepted, so Qt makes no mouse
    // click of it either; the mouse's own right click still opens the grid menu. (It
    // could become an option later: an eyedropper, or a pan.)
    if (m_penSideButtonHeld) {
        if (event->buttons() != Qt::NoButton || event->type() == QEvent::TabletRelease) {
            if (event->type() == QEvent::TabletRelease && event->buttons() == Qt::NoButton)
                m_penSideButtonHeld = false;
            event->accept();
            return;
        }
        m_penSideButtonHeld = false; // nothing is held: its release was lost
    }
    if ((event->type() == QEvent::TabletPress || event->type() == QEvent::TabletRelease)
        && event->button() != Qt::NoButton && event->button() != Qt::LeftButton) {
        if (event->type() == QEvent::TabletPress && !(event->buttons() & Qt::LeftButton))
            m_penSideButtonHeld = true;
        event->accept(); // with the tip down: the stroke under way goes on as it was
        return;
    }

    if (m_tool != Brush && m_tool != Eraser) {
        // The Eraser passes: it is an engine brush now, and the pressure
        // curves it gained are exactly why (a pressure-blind eraser on a
        // pen display was a defect lived with unknowingly for months).
        event->ignore();
        return;
    }

    // Tablet -> UI router (repair stage 5; ownership rule 1). A latched
    // interaction consumes every tablet event until release: Move updates
    // only the latched control's pressed look — activation NEVER transfers
    // to a different button — and Release activates only if the pen is
    // still over the same valid target. Accepting the events means Qt never
    // synthesizes the fallback mouse sequence, so one tap is exactly one
    // action and rapid taps can no longer coalesce into mouseDblClick.
    if (m_penUiTarget || m_penUiDeadZone) {
        if (event->type() == QEvent::TabletRelease) {
            QAbstractButton *target = m_penUiTarget; // QPointer -> may be null
            const bool activate = target
                && penUiButtonAt(event->position()) == target
                && target->isVisible() && target->isEnabled()
                && isAncestorOf(target);
            clearPenUiLatch();
            if (activate)
                target->click(); // full Qt press/release/clicked sequence, once
        } else if (event->type() == QEvent::TabletMove && m_penUiTarget) {
            m_penUiTarget->setDown(
                penUiButtonAt(event->position()) == m_penUiTarget);
        }
        event->accept();
        return;
    }
    // An in-progress stroke / hold / node drag keeps canvas ownership, so
    // dragging across a button mid-stroke does not tear the pointer away.
    const bool midCanvasInteraction =
        m_brushStroke || m_qsHeld || (m_qsEditing && m_qsNode >= 0);
    if (!midCanvasInteraction && event->type() == QEvent::TabletPress) {
        if (QAbstractButton *button = penUiButtonAt(event->position())) {
            if (button->isEnabled()) {
                m_penUiTarget = button;
                button->setDown(true);
            } else {
                m_penUiDeadZone = true; // disabled control: accepted dead zone
            }
            event->accept();
            return;
        }
    }
    // Non-button child widgets (none today) keep the pre-router fallback:
    // ignore, so Qt synthesizes mouse events for them and nothing draws.
    if (!midCanvasInteraction) {
        QWidget *child = childAt(event->position().toPoint());
        if (child && child != this) {
            event->ignore();
            return;
        }
    }

    // NAVIGATION BEFORE THE TOOL (the trial of 2026-11-09): with Space held, the pen
    // pans, as the mouse does. Until now a pen press with the Brush or the Eraser
    // started a stroke without looking at Space - twice in the trial a stroke was
    // painted where a pan was meant. The press, the moves and the release are left to
    // Qt's mouse synthesis, so there is one pan path (mousePressEvent) and the tool
    // never sees them. A stroke already under way keeps the pen.
    if (!midCanvasInteraction && (m_spaceHeld || m_panning || m_rotateHeld || m_rotating)) {
        event->ignore(); // R held turns the view with the pen too (batch C), the same way
        return;
    }
    // THE EYEDROPPER (batch D): a pick with the pen is made by the mouse path - its press,
    // moves and release are left to Qt's mouse synthesis, as a pan's are, so there is one
    // pick path (mousePressEvent) and the Brush never sees them.
    if (m_picking
        || (!midCanvasInteraction && event->type() == QEvent::TabletPress && pickWanted(event->modifiers()))) {
        event->ignore();
        return;
    }
    // THE SYMMETRY AXIS'S GRIP (batch H): the pen's drag of it is made by the mouse path as
    // well - press, moves and release left to Qt's mouse synthesis - so the Brush never sees
    // them and there is one drag path (mousePressEvent).
    if (m_symmetryDrag
        || (!midCanvasInteraction && event->type() == QEvent::TabletPress && symmetryGripAt(event->position()))) {
        event->ignore();
        return;
    }
    if (event->type() == QEvent::TabletMove && event->buttons() == Qt::NoButton) {
        const bool alt = event->modifiers() & Qt::AltModifier; // the pen hovering with Alt
        if (alt != m_altHeld || m_pickCursorOn) {
            m_altHeld = alt;
            refreshPickCursor();
        }
    }

    // Edit Shape mode: the pen edits nodes — accept() consumes the event so
    // Qt never synthesizes a duplicate mouse action, and nothing draws. A
    // quick second pen-tap on the same node counts as the delete gesture.
    if (m_qsEditing) {
        switch (event->type()) {
        case QEvent::TabletPress: {
            const int node = quickShapeNodeAt(event->position());
            const qint64 now = m_qsTabletClock.elapsed();
            if (node >= 0 && node == m_qsLastTabletNode
                && now - m_qsLastTabletPressMs < 350) {
                quickShapeEditDoubleClick(event->position());
            } else {
                quickShapeEditPress(event->position());
            }
            m_qsLastTabletNode = node;
            m_qsLastTabletPressMs = now;
            break;
        }
        case QEvent::TabletMove:
            quickShapeEditMove(event->position());
            break;
        case QEvent::TabletRelease:
            quickShapeEditRelease();
            break;
        default:
            break;
        }
        event->accept();
        return;
    }

    switch (event->type()) {
    case QEvent::TabletPress:
        // A pen tap anywhere resolves a pending QuickShape (tap-away bake)
        // BEFORE the new stroke snapshots the layer.
        if (m_quickShape.hasActiveShape())
            m_quickShape.requestCommit();
        // Widget-wide press acceptance (canvas-edge fix): a pen stroke may
        // begin in the gutter; the engine clips pixels, not the path. The
        // stage-5 router and edit-mode handlers already ran above, so a
        // press over a canvas-child control can never reach this branch.
        // (Through the camera - round 4E2 - where the press lands on the card, or its refusal and no stroke.)
        m_throughStroke = m_panel && editableActiveLayer() && !m_paintCommitPending && drawsThroughCamera();
        if (m_throughStroke && !throughCameraPress(event->position(), nullptr)) {
            m_throughStroke = false;
        } else if (m_panel && editableActiveLayer() && !m_paintCommitPending) {
            holdNotesForStroke(); // batch I-1b, note 6: the notes go until the pen lifts
            beginLayerEdit();
            m_brushStroke = true;
            emit liveBrushStrokeStarted(); // live input only (see the signal)
            const QPointF pt =
                stabilizeStrokePoint(strokeCanvasF(event->position()), true);
            if (m_quickShapeEnabled && m_tool == Brush && !m_throughStroke) {
                applyQuickShapeTiming();
                captureQuickShapeBrush();
                m_quickShape.pointerPress(pt, event->pressure(),
                                          event->xTilt(), event->yTilt(),
                                          event->rotation());
                m_qsHeld = true;
                m_qsHoldTick->start(); // hold-progress feedback (stage 9)
                updateQuickShapeUi();
            }
            beginBrushStroke(pt, event->pressure(), event->xTilt(), event->yTilt(),
                             event->rotation(), event->timestamp());
        } else if (m_panel && !editableActiveLayer()) {
            sayEditRefused(event->position()); // batch G: a lock or an eye says why
        }
        break;
    case QEvent::TabletMove:
        if (m_quickShape.hasActiveShape()) {
            // Recognized: the held pen rotates/scales the corrected vector.
            m_quickShape.pointerMove(toCanvasF(event->position()),
                                     event->pressure());
        } else if (m_brushStroke) {
            // Stabilize before the snap (same order as the mouse path). (Through the camera - round 4E2 - a point
            // that misses the card is left out, and nothing snaps.)
            bool lands = true;
            const QPointF raw = strokeCanvasF(event->position(), &lands);
            if (!lands)
                break;
            const QPointF stable = stabilizeStrokePoint(raw, false);
            const QPointF pt = m_throughStroke ? stable : m_perspective.snapPoint(stable);
            if (m_quickShapeEnabled && m_tool == Brush && !m_throughStroke)
                m_quickShape.pointerMove(pt, event->pressure(),
                                         event->xTilt(), event->yTilt(),
                                         event->rotation());
            moveBrushStroke(pt, event->pressure(), event->xTilt(), event->yTilt(),
                            event->rotation(), event->timestamp());
        }
        break;
    case QEvent::TabletRelease:
        if (m_quickShape.hasActiveShape()) {
            // Keep the corrected vector as a temporary overlay until a
            // tap-away / lifecycle event bakes it.
            m_quickShape.pointerRelease(toCanvasF(event->position()),
                                        event->pressure());
        } else if (m_brushStroke) {
            if (m_quickShapeEnabled && m_tool == Brush)
                m_quickShape.pointerRelease(toCanvasF(event->position()),
                                            event->pressure(),
                                            event->xTilt(), event->yTilt(),
                                            event->rotation());
            endBrushStroke(m_tool == Eraser
                               ? QStringLiteral("Eraser Stroke")
                               : QStringLiteral("Brush Stroke"));
        }
        m_qsHeld = false;
        updateQuickShapeUi();
        releaseHeldNotes(); // batch I-1b, note 6: the stroke is over
        break;
    default:
        break;
    }
    event->accept();
}

// The local files of a drop that are 3D models by their names' endings (.glb, .gltf, .obj) - round 3D.
QStringList DrawingCanvas::droppedModelFiles(const QMimeData *mime)
{
    QStringList models;
    if (!mime || !mime->hasUrls())
        return models;
    const QList<QUrl> urls = mime->urls();
    for (const QUrl &url : urls)
        if (url.isLocalFile() && layer3d::isModelFileName(url.toLocalFile()))
            models << url.toLocalFile();
    return models;
}

void DrawingCanvas::dragEnterEvent(QDragEnterEvent *event)
{
    if (m_panel && (firstImageUrl(event->mimeData(), nullptr) || !droppedModelFiles(event->mimeData()).isEmpty()))
        event->acceptProposedAction();
}

void DrawingCanvas::dropEvent(QDropEvent *event)
{
    // A 3D MODEL DROPPED (round 3D, the user's word: "dropping a .glb, .gltf or .obj file on the window
    // imports it, as Import 3D Model... does"): the page imports it. Said once the drop is over - the
    // import may show its copy's progress or a box, and the program the file was dragged from waits for
    // this drop to return.
    const QStringList models = droppedModelFiles(event->mimeData());
    if (m_panel && !models.isEmpty()) {
        event->acceptProposedAction();
        QMetaObject::invokeMethod(this, [this, models] { emit modelFilesDropped(models); }, Qt::QueuedConnection);
        return;
    }
    QString path;
    if (m_panel && firstImageUrl(event->mimeData(), &path) && importImage(path))
        event->acceptProposedAction();
}

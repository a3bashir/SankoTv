#include "StoryboardPage.h"
#include "SankoSettings.h"
#include "SankoTheme.h"

#include "AnimaticPage.h"
#include "AnimaticTimeline.h"
#include "ColorPanel.h"
#include "SankoColorPicker.h" // every Custom... colour (COLOUR-1)
#include "SankoIcons.h"
#include "SankoKeyColors.h" // the keys' colours, Preferences > Keyframes (batch I-1b round 2)
#include "SankoNoteStyle.h" // sankoGreyWithReason
#include "SankoOnionSkin.h" // the onion skin's counts, colours and opacities (batch I-2)
#include "SankoLightTable.h" // the Light Table's colours, opacities, switch and icon (OS-1)
#include "SankoScrollBarStyle.h"
#include "SankoTip.h"       // the Brush bar's tip look, shared by every tooltip
#include "SankoTimelineTheme.h"
#include "SankoToggleControls.h"

#include "DrawingCanvas.h"
#include "FloatingToolWindow.h"
#include "StageClear.h"
#include "SankoStandardSlider.h" // every slider of the page but the vertical Brush ones (the UI tidy-up round)
#include "SankoPopoverPlace.h"   // where a box or a menu opened from a bar goes (round 3D)
#include "SankoPopoverUndo.h"    // Ctrl+Z / Ctrl+Y with a popover open (the UI tidy-up round)
#include "ZoomToolbar.h"
#include "brushlib/BrushLibraryModel.h"
#include "brushlib/BrushLibraryPanel.h"
#include "brushlib/BrushPresetCodec.h"
#include "brushlib/BrushSettingsStudio.h"
#include "brushlib/BrushWidthRatio.h"
#include "StoryboardModel.h"
#include "SceneColors.h" // the scenes' colours: their menu and cards (batch E)
#include "LayerDepthPopover.h"
#include "LayerFolder.h"
#include "Layer3D.h"           // a 3D model as a layer (Camera Phase 3, round 3B)
#include "MediaCopyProgress.h" // its files copied into the project
#include "ProjectMedia.h"
#include "camera/ShotCamera.h"
#include "ProjectResize.h"
#include "StageMarginDialog.h"

#include "docking/DockController.h"

#include <QDockWidget>
#include <QMainWindow>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QContextMenuEvent>
#include <QDrag>
#include <QDropEvent>
#include <QMimeData>

#include <cmath>
#include <memory>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHideEvent>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QCoreApplication>
#include <QEvent>
#include <QFileDialog>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QPainterPath>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QLabel>
#include <QBoxLayout>
#include <QIntValidator>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QWidgetAction>
#include <QMenuBar>
#include <QMessageBox>
#include <QEnterEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QSvgRenderer>
#include <QPlainTextEdit>
#include <QKeySequence>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSlider>
#include <QSplitter>
#include <QStyle>
#include <QTabletEvent>
#include <QPointingDevice>
#include <QPropertyAnimation>
#include <QAbstractButton>
#include <QScrollBar>
#include <QScreen>
#include <QGuiApplication>
#include <QWindow>
#include <QTimer>
#include <QUndoCommand>
#include <QUndoStack>
#include <QToolButton>
#include <QCursor>
#include <QToolTip>
#include <QVBoxLayout>
#include <Qt>
#include <QThread>
#include <QThreadPool>

#include <atomic>
#include <vector>

namespace {

// Dark theme for the native docking chrome (custom title bars, tab bar,
// splitters) to match the app. Applied on the embedded dock host; the
// reusable docking classes carry no styling of their own beyond the accent.
const char *kDockDarkStyle =
    "QMainWindow#storyboardDockHost { background: #0a0a0a; }"
    "QMainWindow#storyboardDockHost::separator { background: #1f1f1f;"
    " width: 3px; height: 3px; }"
    "QDockWidget { background: #111111; }"
    "#dockTitleBar { background: #161616; border-bottom: 1px solid #2a2a2a; }"
    // Figma 7-70 TitleBar: plain text on the bar — no box behind the title.
    "#dockTitleText { color: #cccccc; font-size: 11px; font-weight: 600;"
    " background: transparent; border: none; }"
    "#dockTitleClose { background: transparent; color: #999999; border: none;"
    " border-radius: 4px; font-size: 13px; }"
    "#dockTitleClose:hover { background: #262626; color: %ACCENT_LIGHT%; }"
    "QMainWindow#storyboardDockHost QTabBar::tab { background: #161616;"
    " color: #cccccc; border: 1px solid #2a2a2a; padding: 3px 8px;"
    " font-size: 11px; }"
    "QMainWindow#storyboardDockHost QTabBar::tab:selected {"
    " background: #1a1a1a; color: %ACCENT_LIGHT%; }";

// (Strip thumbnails are now sized dynamically — see m_thumbW/m_thumbH, which
// default to the classic 160x90 and scale with the Panel Strip's height.)

// (makePanel() grew a size parameter with the resolution epic: new panels
// are created at the PROJECT's canvas size, supplied by MainWindow through
// setProjectCanvasSize(). The page-level helper lives on StoryboardPage so
// it can reach that member — see StoryboardPage::makeProjectPanel().)

QPushButton *toolButton(const QString &text, const QString &tip)
{
    QPushButton *button = new QPushButton(text);
    button->setToolTip(tip);
    button->setCheckable(true);
    button->setCursor(Qt::PointingHandCursor);
    button->setFixedHeight(30); // compact: leaves room for the size slider
    button->setStyleSheet(SankoTheme::themed("QPushButton {"
        "  background-color: #1c1c1c; color: #cccccc; border: 1px solid #2a2a2a;"
        "  border-radius: 4px; font-size: 11px;"
        "}"
        "QPushButton:hover { background-color: #262626; }"
        "QPushButton:checked { background-color: %ACCENT%; color: #0a0a0a; border: none; font-weight: 600; }"));
    return button;
}

// Line icons for the floating pill toolbar, painted at 2x for crisp HiDPI.
// All drawn on a 20x20 logical grid with a 1.7px round-capped stroke.
QPixmap toolIconPixmap(const char *kind, const QColor &color)
{
    constexpr qreal dpr = 2.0;
    QPixmap pm(QSize(40, 40));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(color, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);

    const QLatin1String k(kind);
    if (k == QLatin1String("brush")) {
        p.drawLine(QPointF(4, 16), QPointF(10.5, 9.5)); // handle
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(13.2, 6.8), 3.4, 3.4);     // head
    } else if (k == QLatin1String("erase")) {
        p.save();
        p.translate(10, 10);
        p.rotate(-45);
        p.drawRoundedRect(QRectF(-6.5, -4, 13, 8), 2, 2);
        p.drawLine(QPointF(-1.5, -4), QPointF(-1.5, 4)); // wedge split
        p.restore();
    } else if (k == QLatin1String("shapes")) {
        p.drawRect(QRectF(4, 4, 8.5, 8.5));           // square behind...
        p.drawEllipse(QPointF(13.2, 13.2), 4.3, 4.3); // ...overlapping circle
    } else if (k == QLatin1String("fill")) {
        p.save();
        p.translate(9, 9.5);
        p.rotate(45);
        p.drawRoundedRect(QRectF(-4.2, -4.2, 8.4, 8.4), 1.5, 1.5); // tipped bucket
        p.restore();
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(16, 15), 1.9, 1.9); // drip
    } else if (k == QLatin1String("camera")) {
        p.drawRoundedRect(QRectF(3, 6.5, 14, 9.5), 2, 2);
        p.drawEllipse(QPointF(10, 11.2), 2.8, 2.8);
        p.drawLine(QPointF(7, 6.5), QPointF(8.2, 4));   // viewfinder bump
        p.drawLine(QPointF(8.2, 4), QPointF(11.8, 4));
        p.drawLine(QPointF(11.8, 4), QPointF(13, 6.5));
    } else if (k == QLatin1String("onion")) {
        p.drawEllipse(QPointF(7.6, 10), 4.6, 4.6);      // two ghost frames
        p.drawEllipse(QPointF(12.4, 10), 4.6, 4.6);
    } else if (k == QLatin1String("selrect")) {
        QPen dashed = p.pen();
        dashed.setDashPattern({2.0, 1.6});
        p.setPen(dashed);
        p.drawRect(QRectF(4, 5, 12, 10));
    } else if (k == QLatin1String("selellipse")) {
        QPen dashed = p.pen();
        dashed.setDashPattern({2.0, 1.6});
        p.setPen(dashed);
        p.drawEllipse(QRectF(3.5, 5, 13, 10));
    } else if (k == QLatin1String("lasso")) {
        QPen dashed = p.pen();
        dashed.setDashPattern({2.0, 1.6});
        p.setPen(dashed);
        QPainterPath loop(QPointF(10, 4)); // irregular closed loop + tail
        loop.cubicTo(QPointF(16.5, 4.5), QPointF(17, 10), QPointF(13, 12.5));
        loop.cubicTo(QPointF(10, 14.5), QPointF(4, 14), QPointF(4, 9.5));
        loop.cubicTo(QPointF(4, 5.5), QPointF(7, 3.7), QPointF(10, 4));
        p.drawPath(loop);
        p.setPen(QPen(color, 1.7, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(12, 12.8), QPointF(15, 16.5)); // rope tail
    } else if (k == QLatin1String("move")) {
        p.drawLine(QPointF(10, 3.5), QPointF(10, 16.5));  // 4-way arrows
        p.drawLine(QPointF(3.5, 10), QPointF(16.5, 10));
        p.drawLine(QPointF(8, 5.5), QPointF(10, 3.5));  p.drawLine(QPointF(12, 5.5), QPointF(10, 3.5));
        p.drawLine(QPointF(8, 14.5), QPointF(10, 16.5)); p.drawLine(QPointF(12, 14.5), QPointF(10, 16.5));
        p.drawLine(QPointF(5.5, 8), QPointF(3.5, 10));  p.drawLine(QPointF(5.5, 12), QPointF(3.5, 10));
        p.drawLine(QPointF(14.5, 8), QPointF(16.5, 10)); p.drawLine(QPointF(14.5, 12), QPointF(16.5, 10));
    } else if (k == QLatin1String("undo")) {
        // tabler arrow-back-up: left arrowhead, run right, hook down.
        p.drawLine(QPointF(8.5, 4.5), QPointF(4, 9));
        p.drawLine(QPointF(4, 9), QPointF(8.5, 13.5));
        QPainterPath path(QPointF(4, 9));
        path.lineTo(12, 9);
        path.arcTo(QRectF(8.5, 9, 7, 7), 90, -180);
        path.lineTo(10, 16);
        p.drawPath(path);
    } else if (k == QLatin1String("redo")) {
        // tabler arrow-forward-up: mirrored undo.
        p.drawLine(QPointF(11.5, 4.5), QPointF(16, 9));
        p.drawLine(QPointF(16, 9), QPointF(11.5, 13.5));
        QPainterPath path(QPointF(16, 9));
        path.lineTo(8, 9);
        path.arcTo(QRectF(4.5, 9, 7, 7), 90, 180);
        path.lineTo(10, 16);
        p.drawPath(path);
    }
    return pm;
}

// The tool icons ALWAYS render in this colour, in every state (the button
// background carries the state, never the icon).
const QColor kIconColor(0xcc, 0xcc, 0xcc); // #CCCCCC

// Menu-item icon: a single #cccccc glyph (icons never recolor).
QIcon toolIcon(const char *kind)
{
    return QIcon(toolIconPixmap(kind, kIconColor));
}

// --- Exact Figma tool icons (Floating Toolbar Brush, node 33:110) ----------
// Render the ORIGINAL Figma SVG (its vector art, unmodified) into a 30x30 box
// at the exact Figma icon size, centred, then recolour to #cccccc. Antialiased.
QPixmap figIconPixmap(const QString &svgPath, QSizeF iconSize, bool mirror = false)
{
    constexpr qreal dpr = 2.0;
    constexpr qreal box = 30.0;
    QPixmap pm(QSize(int(box * dpr), int(box * dpr)));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.save();
    if (mirror) { // horizontal flip about the box centre (redo = undo mirrored)
        p.translate(box, 0);
        p.scale(-1, 1);
    }
    QSvgRenderer r(svgPath);
    r.render(&p, QRectF((box - iconSize.width()) / 2.0, (box - iconSize.height()) / 2.0,
                        iconSize.width(), iconSize.height()));
    p.restore();
    p.setCompositionMode(QPainter::CompositionMode_SourceIn);
    p.fillRect(QRectF(0, 0, box, box), kIconColor);
    p.end();
    return pm;
}

// An icon of the user's own, AS EXPORTED - its own colours, never the bar's #cccccc tint
// (figIconPixmap) - at its size, centred in the tools bar's 30 x 30 box. Batch H: the
// Symmetry icon, white as drawn in their frame 659:817 ("keeping its proportions and
// colours").
QPixmap exportedIconPixmap(const QString &svgPath, QSizeF iconSize)
{
    constexpr qreal dpr = 2.0;
    constexpr qreal box = 30.0;
    QPixmap pm(QSize(int(box * dpr), int(box * dpr)));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    QSvgRenderer r(svgPath);
    r.render(&p, QRectF((box - iconSize.width()) / 2.0, (box - iconSize.height()) / 2.0,
                        iconSize.width(), iconSize.height()));
    p.end();
    return pm;
}

// Plain dashed marquee: a 17x17 rounded-4 dashed rect (1.2px #cccccc) centred
// in the 30x30 box, no cursor arrow (the Selection Shapes popup's Rectangle
// button, Figma node 125:326). Antialiased.
QPixmap selectRectGlyphPixmap()
{
    constexpr qreal dpr = 2.0;
    QPixmap pm(QSize(60, 60)); // 30x30 @ 2x
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(kIconColor, 1.2, Qt::CustomDashLine, Qt::FlatCap, Qt::MiterJoin);
    pen.setDashPattern({2.6, 2.0});
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(6.5, 6.5, 17.0, 17.0), 4, 4);
    return pm;
}

// Selection Modifier icon (Figma 146:67, updated): render the ORIGINAL SVG at
// its exact node placement inside the 36x36 button — the 24x24 icon frame sits
// at (6,6) and every asset bleeds 0.5px past it (stroke on the 0.5-inset
// marquee), so the SVG's top-left lands at (5.5, 5.5). No recolour: the assets
// carry their literal colours (#cccccc strokes; Inverse also fills #616161).
QPixmap selModIconPixmap(const QString &svgPath, QSizeF svgSize)
{
    constexpr qreal dpr = 2.0, box = 36.0;
    QPixmap pm(QSize(int(box * dpr), int(box * dpr)));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    QSvgRenderer r(svgPath);
    r.render(&p, QRectF(5.5, 5.5, svgSize.width(), svgSize.height()));
    return pm;
}

// Move Modifier icon (Figma 161:39): the asset is the full 36x36 button frame
// with its background stripped (ToolButton paints the state background), so it
// renders 1:1 into the 36 box. Colours are literal (#cccccc strokes).
// inner: where in the 36 x 36 button the SVG goes - all of it for the Figma "Move" icons, the
// middle 24 x 24 for the user's Flip H / V (batch D; their 24 x 24 Flip icon sits at 6, 6).
QPixmap moveModIconPixmap(const QString &svgPath, const QRectF &inner = QRectF(0, 0, 36, 36))
{
    constexpr qreal dpr = 2.0, box = 36.0;
    QPixmap pm(QSize(int(box * dpr), int(box * dpr)));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    QSvgRenderer r(svgPath);
    r.render(&p, inner);
    return pm;
}

// Selection Modifier "Select All" glyph (Figma 156:43): a 24x24 dashed marquee
// (1px #cccccc, border INSIDE the box like CSS border-box) with a 3x3 grid of
// 4px #d9d9d9 squares at FRAME offsets {4, 10, 16} — the squares are siblings
// of the border in the 24x24 icon frame (grid spans 4..20, perfectly centred),
// NOT children of its padding box. Placed at (6,6) in the 36x36 button box.
QPixmap selectAllGlyphPixmap()
{
    constexpr qreal dpr = 2.0, box = 36.0, ox = 6.0, oy = 6.0;
    constexpr qreal bw = 1.0; // border width, inside the 24 box
    QPixmap pm(QSize(int(box * dpr), int(box * dpr)));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(kIconColor, bw, Qt::CustomDashLine, Qt::FlatCap, Qt::MiterJoin);
    pen.setDashPattern({3.0, 3.0});
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(ox + bw / 2, oy + bw / 2, 24.0 - bw, 24.0 - bw));
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0xd9, 0xd9, 0xd9));
    const double grid[] = {4.0, 10.0, 16.0}; // frame offsets (Figma), centred
    for (double gy : grid)
        for (double gx : grid)
            p.drawRect(QRectF(ox + gx, oy + gy, 4.0, 4.0));
    return pm;
}

// The Figma "select" glyph (node 107:168): a 17x17 rounded-4 dashed marquee
// (1.2px #cccccc) with the cursor arrow (Figma "Polygon 1", #808080) added at
// the bottom-right, rotated 135 deg. Drawn directly (paint code, no icon file),
// centred/positioned in the 30x30 box. Antialiased.
QPixmap selectGlyphPixmap()
{
    constexpr qreal dpr = 2.0;
    QPixmap pm(QSize(60, 60)); // 30x30 @ 2x
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    // Dashed marquee rect @ (6.5, 6.5), 17x17, radius 4.
    QPen pen(kIconColor, 1.2, Qt::CustomDashLine, Qt::FlatCap, Qt::MiterJoin);
    pen.setDashPattern({2.6, 2.0});
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(QRectF(6.5, 6.5, 17.0, 17.0), 4, 4);
    // Cursor arrow: the exact Figma polygon rendered with its 135-deg rotation.
    static const char kArrowSvg[] =
        "<svg viewBox=\"0 0 21.4155 7.71296\" xmlns=\"http://www.w3.org/2000/svg\">"
        "<path d=\"M10.7078 0L21.4155 7.71296H0L10.7078 0Z\" fill=\"#808080\"/></svg>";
    p.save();
    p.translate(25.379, 28.379); // Figma container centre
    p.rotate(135);
    QSvgRenderer arrow(QByteArray::fromRawData(kArrowSvg, int(sizeof(kArrowSvg) - 1)));
    arrow.render(&p, QRectF(-10.707, -5.142, 21.4155, 7.71296));
    p.restore();
    return pm;
}

QIcon selectGlyphIcon() { return QIcon(selectGlyphPixmap()); }

// Tool button (Figma 33:110 component): 30x30, radius 6, custom-painted so the
// corners are smooth (antialiased) and the background carries the state:
//   Default #212121 · Hover #4C4C4C · Pressed #7C6EF6 · Active(checked) #7C6EF6
// The icon (always #cccccc) is drawn centred on top and never recolours.
class ToolButton : public QPushButton
{
public:
    explicit ToolButton(const QPixmap &icon, QWidget *parent = nullptr)
        : QPushButton(parent), m_icon(icon)
    {
        setFixedSize(30, 30);
        setCursor(Qt::PointingHandCursor);
        setMouseTracking(true); // hover fires without a button held
    }
    void setIconPixmap(const QPixmap &pm)
    {
        m_icon = pm;
        update();
    }
    // An icon of its own for the checked state (batch H, the Symmetry switch: grey like its
    // neighbours when off, white on the purple when on). None set: the one icon in every state.
    void setCheckedIconPixmap(const QPixmap &pm)
    {
        m_checkedIcon = pm;
        update();
    }
    // Override the hover / pressed background colours (default: toolbar values;
    // the Selection Shapes popup uses hover #4C4C4C, pressed #737373).
    void setStateColors(const QColor &hover, const QColor &pressed)
    {
        m_hoverBg = hover;
        m_pressedBg = pressed;
        update();
    }
    // ON IN THE UI SKILL'S LOOK (section 3: the purple border, 1.5 px, and the accent at 28 % as its ground,
    // nothing added to the icon) instead of the solid purple - the Move bar's Pivot Point on an animated layer
    // or group (round GA-b; Figma GA-2 section 2). Off: the solid fill, as the tools bar's.
    void setSkillOnLook(bool on)
    {
        if (on != m_skillOnLook) {
            m_skillOnLook = on;
            update();
        }
    }
    bool skillOnLook() const { return m_skillOnLook; }

protected:
    void enterEvent(QEnterEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }
    void mousePressEvent(QMouseEvent *e) override
    {
        QPushButton::mousePressEvent(e);
        update();
    }
    void mouseReleaseEvent(QMouseEvent *e) override
    {
        QPushButton::mouseReleaseEvent(e);
        update();
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        QColor bg(0x21, 0x21, 0x21); // Default
        const bool skillOn = m_skillOnLook && isChecked() && !isDown();
        if (isDown())
            bg = m_pressedBg; // Pressed
        else if (skillOn) {
            bg = SankoTheme::kPurple; // the UI skill's "on": the accent at 28 %
            bg.setAlpha(71);
        } else if (isChecked())
            bg = SankoTheme::kPurple; // Active tool
        else if (isEnabled() && underMouse())
            bg = m_hoverBg; // Hover
        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawRoundedRect(QRectF(0, 0, width(), height()), 6, 6);
        if (skillOn) { // ...and its purple border, 1.5 px, inside the button
            p.setPen(QPen(SankoTheme::kPurple, 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(QRectF(0.75, 0.75, width() - 1.5, height() - 1.5), 5.25, 5.25);
        }
        // Icon centred (by its own logical size); dimmed only when disabled.
        p.setOpacity(isEnabled() ? 1.0 : 0.4);
        const QPixmap &icon = isChecked() && !m_checkedIcon.isNull() ? m_checkedIcon : m_icon;
        const qreal dpr = icon.devicePixelRatio();
        const QSizeF sz(icon.width() / dpr, icon.height() / dpr);
        p.drawPixmap(QPointF((width() - sz.width()) / 2.0, (height() - sz.height()) / 2.0),
                     icon);
    }

private:
    QPixmap m_icon;
    QPixmap m_checkedIcon;                // its own icon when checked, if one is set
    QColor m_hoverBg{0x4c, 0x4c, 0x4c};   // #4C4C4C
    QColor m_pressedBg{0x7c, 0x6e, 0xf6}; // #7C6EF6
    bool m_skillOnLook = false;           // on: the UI skill's look (setSkillOnLook)
};

// Frameless flyout popup (Figma "Select shapes" 128:374): a Qt::Popup window
// (auto-closes on outside click, grabs input) painting an antialiased rounded-4
// #212121 body. Icon-only buttons are laid out by the caller.
class RoundedPopupFrame : public QWidget
{
public:
    explicit RoundedPopupFrame(QWidget *parent = nullptr)
        // NoDropShadowWindowHint disables the OS drop shadow that Windows adds
        // to popup windows — that native shadow is what left the white/grey
        // artifact at the bottom-right corner of the translucent popup.
        : QWidget(parent,
                  Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_NoSystemBackground); // no opaque base behind us
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        // Clear the whole surface to transparent FIRST so the rounded corners
        // (and the bottom-right) never keep a stale/opaque base pixel.
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(), Qt::transparent);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x21, 0x21, 0x21)); // #212121, radius 4
        p.drawRoundedRect(QRectF(0, 0, width(), height()), 4, 4);
    }
};

// Selection Modifier toolbar body (Figma "Add Select" 146:67): a
// FloatingToolWindow (so the canvas never clips it) painting a translucent
// rgba(33,33,33,0.65) radius-8 body with NO border and NO shadow. NOT
// draggable — it sets no grip widget, so gripRect() is empty and the base
// ignores drags.
class SelModBar : public FloatingToolWindow
{
public:
    SelModBar(QWidget *anchor, QWidget *parent)
        : FloatingToolWindow(anchor, QString(), parent)
    {
        setWindowFlags(windowFlags() | Qt::NoDropShadowWindowHint);
    }
    // SOLID body (the Camera bar while the preview covers the canvas, the
    // user's rule 2026-10-26): its dimmed controls stay readable over a
    // bright picture. Off: the usual translucent body.
    void setSolid(bool solid)
    {
        if (solid != m_solid) {
            m_solid = solid;
            update();
        }
    }
    bool isSolid() const { return m_solid; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(), Qt::transparent); // clear -> clean corners, no artifact
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.setPen(Qt::NoPen);
        p.setBrush(m_solid ? QColor(0x21, 0x21, 0x21)            // solid #212121
                           : QColor(0x21, 0x21, 0x21, 166)); // rgba(33,33,33,0.65), r8
        p.drawRoundedRect(QRectF(0, 0, width(), height()), 8, 8);
    }

private:
    bool m_solid = false;
};

// The Camera bar's window: it fits itself to the canvas whenever it is placed.
class CameraBarWindow : public SelModBar
{
public:
    using SelModBar::SelModBar;
    std::function<void()> onFit;
    void reposition() override
    {
        if (onFit)
            onFit();
        SelModBar::reposition();
    }
};

// Like SelModBar, but with a SOLID #212121 body — the Perspective Modifier
// container (Figma 180:121) is full-opacity. Same radius-8, not movable.
class PerspModBar : public FloatingToolWindow
{
public:
    PerspModBar(QWidget *anchor, QWidget *parent)
        : FloatingToolWindow(anchor, QString(), parent)
    {
        setWindowFlags(windowFlags() | Qt::NoDropShadowWindowHint);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(), Qt::transparent); // clear -> clean corners
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x21, 0x21, 0x21)); // 100% opacity
        p.drawRoundedRect(QRectF(0, 0, width(), height()), 8, 8);
    }
};

// Floating bar body: a FloatingToolWindow (top-level tool window — drag,
// clamp, main-window follow, and persistence come from the base) painting its
// #212121 body + 1px #1a1a1a border with antialiased 12px corners.
class RoundedBar : public FloatingToolWindow
{
public:
    RoundedBar(QWidget *anchor, const QString &settingsKey, QWidget *parent)
        : FloatingToolWindow(anchor, settingsKey, parent)
    {
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::SmoothPixmapTransform, true);
        // The rounded body fills the whole window: with the grab pill gone
        // (2026-07), the layout rect and the visual rect are the SAME rect.
        const qreal bw = 1.0; // 1px border
        const QRectF r(bw / 2.0, bw / 2.0, width() - bw, height() - bw);
        p.setPen(QPen(QColor(0x1a, 0x1a, 0x1a), bw));
        p.setBrush(QColor(0x21, 0x21, 0x21));
        p.drawRoundedRect(r, 12, 12);
    }
};

// THE COLORS PANEL'S WINDOW (batch D; the user's D-3, approved 2026-11-14): the Brush
// Library's container - a #1E1E20 ground, a 1 px #2D2D35 border, 10 px rounded corners -
// painted as the Library paints its own (BrushLibraryPanel::paintEvent): antialiased corners,
// nothing outside them on the translucent window. No saved spot (it is anchored every time).
class ColorsPanelWindow : public FloatingToolWindow
{
public:
    ColorsPanelWindow(QWidget *anchor, QWidget *parent) : FloatingToolWindow(anchor, QString(), parent) {}

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(), Qt::transparent);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.setPen(QPen(QColor(0x2d, 0x2d, 0x35), 1));
        p.setBrush(QColor(0x1e, 0x1e, 0x20));
        p.drawRoundedRect(QRectF(0.5, 0.5, width() - 1, height() - 1), 10, 10);
    }
};

// Colour control (Figma node 33:87): a 30x30 rounded-6 box with a 1.5px
// #808080 border and a 24x25 rounded-4 swatch of the current colour, drawn
// INSET so it never bleeds over the border. Custom-painted (antialiased) and
// clipped so the corners stay crisp.
class ColorSwatchButton : public QPushButton
{
public:
    explicit ColorSwatchButton(QWidget *parent = nullptr) : QPushButton(parent)
    {
        setFixedSize(30, 30);
        setCursor(Qt::PointingHandCursor);
    }
    void setSwatchColor(const QColor &c)
    {
        m_color = c;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        // Border frame (radius 6), inset by half the pen so it sits inside.
        const qreal bw = 1.5;
        const QRectF frame(bw / 2.0, bw / 2.0, width() - bw, height() - bw);
        p.setPen(QPen(underMouse() ? QColor(0xa0, 0xa0, 0xa0) : QColor(0x80, 0x80, 0x80), bw));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(frame, 6, 6);
        // Inset swatch (24x25 @ (3, 2.5)), fully inside the frame, rounded 4.
        QPainterPath sw;
        sw.addRoundedRect(QRectF(3.0, 2.5, 24.0, 25.0), 4, 4);
        p.fillPath(sw, m_color);
    }

private:
    QColor m_color{Qt::black};
};

// (The six-dot drag grips are gone: the floating toolbars now use the shared
// Figma grab_CTL pill from FloatingToolWindow's managed placement.)

// Perspective Modifier slider (Figma 180:121): Inter Semi-Bold 9px label
// top-left, 8px value top-right, a 10px-high #333 radius-2 track at y14 with
// a #4B4397->#7C6EF6 gradient fill (white fade on top) reaching the 20x10
// #b3b3b3 radius-1 dragger. The Hue variant paints the full hue spectrum
// across the track (per-VP guide colour) and shows no value text. Plain
// QWidget with an std::function callback — the bar wires it with lambdas.
class PerspSlider : public QWidget
{
public:
    enum Kind { Value, Hue };
    PerspSlider(const QString &label, int min, int max, Kind kind,
                QWidget *parent)
        : QWidget(parent), m_label(label), m_min(min), m_max(max), m_kind(kind)
    {
        setCursor(Qt::PointingHandCursor);
        // Directly on the bar body: no implicit background panel (Figma shows
        // only the track/fill/thumb/label/value on the #212121 toolbar).
        setAttribute(Qt::WA_TranslucentBackground);
        setAutoFillBackground(false);
    }

    std::function<void(int)> onChanged;
    std::function<void()> onBegin; // gesture start (undo snapshot)
    std::function<void()> onEnd;   // gesture end (undo push)

    int value() const { return m_value; }
    void setValue(int v)
    {
        v = qBound(m_min, v, m_max);
        if (v == m_value)
            return;
        m_value = v;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        QFont f(QStringLiteral("Segoe UI"));
        f.setWeight(QFont::DemiBold);
        f.setPixelSize(9);
        p.setFont(f);
        p.setPen(QColor(0xcc, 0xcc, 0xcc));
        if (m_kind == Value) { // the Hue variant is track-only: no label/value
            p.drawText(QRectF(0, 0, width(), 15),
                       Qt::AlignLeft | Qt::AlignVCenter, m_label);
            f.setPixelSize(8);
            p.setFont(f);
            p.drawText(QRectF(width() - 22, 2, 22, 15),
                       Qt::AlignRight | Qt::AlignVCenter,
                       QString::number(m_value));
        }

        const QRectF track(0, m_kind == Hue ? 1 : 14, width(), 10);
        QPainterPath tp;
        tp.addRoundedRect(track, 2, 2);
        p.setPen(Qt::NoPen);
        if (m_kind == Hue) {
            QLinearGradient spectrum(track.topLeft(), track.topRight());
            for (int i = 0; i <= 12; ++i)
                spectrum.setColorAt(i / 12.0,
                                    QColor::fromHsvF(qMin(i / 12.0, 0.999), 1.0, 1.0));
            p.fillPath(tp, spectrum);
        } else {
            p.fillPath(tp, QColor(0x33, 0x33, 0x33));
            const qreal cx = centerForValue();
            if (cx > 1.0) {
                const QRectF fill(0, 14, cx, 10);
                QPainterPath fp;
                fp.addRoundedRect(fill, 1, 1);
                QLinearGradient g(fill.topLeft(), fill.topRight());
                g.setColorAt(0.0, QColor(0x4b, 0x43, 0x97));
                g.setColorAt(1.0, SankoTheme::kPurple);
                p.fillPath(fp, g);
                QLinearGradient sheen(fill.topLeft(), fill.bottomLeft());
                sheen.setColorAt(0.0, QColor(255, 255, 255, 26));
                sheen.setColorAt(1.0, QColor(255, 255, 255, 0));
                p.fillPath(fp, sheen);
            }
        }
        QRectF dragger(centerForValue() - 10.0, track.top(), 20, 10);
        dragger.moveLeft(qBound(0.0, dragger.left(), width() - 20.0));
        QPainterPath dp;
        dp.addRoundedRect(dragger, 1, 1);
        p.fillPath(dp, QColor(0xb3, 0xb3, 0xb3));
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (onBegin)
            onBegin(); // snapshot BEFORE the first change of the gesture
        setFromX(e->position().x());
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton)
            setFromX(e->position().x());
    }
    void mouseReleaseEvent(QMouseEvent *) override
    {
        if (onEnd)
            onEnd();
    }

private:
    qreal centerForValue() const
    {
        return (m_value - m_min) * width() / qreal(qMax(1, m_max - m_min));
    }
    void setFromX(qreal x)
    {
        const int v = m_min
            + qRound((m_max - m_min) * qBound(0.0, x / qMax(1, width()), 1.0));
        if (v == m_value)
            return;
        m_value = v;
        update();
        if (onChanged)
            onChanged(m_value);
    }

    QString m_label;
    int m_min = 0;
    int m_max = 100;
    int m_value = 0;
    Kind m_kind = Value;
};

// Support Drawing switch (Figma 180:196/197): a 28x10 radius-5 pill — accent
// #7C6EF6 with the 14x10 #b3b3b3 knob at the right when ON, #4d4d4d with the
// knob at the left when OFF.
class PerspToggle : public QWidget
{
public:
    explicit PerspToggle(QWidget *parent) : QWidget(parent)
    {
        setFixedSize(28, 10);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_TranslucentBackground); // no background panel
        setAutoFillBackground(false);
    }

    std::function<void(bool)> onToggled;

    bool isOn() const { return m_on; }
    void setOn(bool on)
    {
        if (on == m_on)
            return;
        m_on = on;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        QPainterPath pill;
        pill.addRoundedRect(QRectF(0, 0, 28, 10), 5, 5);
        p.fillPath(pill, m_on ? SankoTheme::kPurple : QColor(0x4d, 0x4d, 0x4d));
        QPainterPath knob;
        knob.addRoundedRect(QRectF(m_on ? 14.0 : 0.0, 0, 14, 10), 5, 5);
        p.fillPath(knob, QColor(0xb3, 0xb3, 0xb3));
    }
    void mousePressEvent(QMouseEvent *) override
    {
        m_on = !m_on;
        update();
        if (onToggled)
            onToggled(m_on);
    }

private:
    bool m_on = false;
};

// Vertical slider from the Floating Size CTL (Figma 209:42): a 25x220 #333
// radius-4 track whose gradient fill (#4B4397 -> #7C6EF6 with a white sheen
// across the width) grows from the BOTTOM, capped by the 31px #999 radius-4
// dragger riding at the top of the fill.
class SizeCtlSlider : public QWidget
{
public:
    SizeCtlSlider(int min, int max, int value, QWidget *parent)
        : QWidget(parent), m_min(min), m_max(max), m_value(value)
    {
        setFixedSize(25, 220);
        setCursor(Qt::PointingHandCursor);
    }

    std::function<void(int)> onChanged;   // value changed by the user
    std::function<void()> onAdjustBegin;  // press: user started adjusting
    std::function<void()> onAdjustEnd;    // release: user stopped adjusting
    // The number the bar shows, whoever set it - the user, a tool switch, a preset, [ or ]
    // (batch G: the Brush's and the Eraser's circle is this number's size).
    std::function<void(int)> onShown;

    int minimum() const { return m_min; }
    int maximum() const { return m_max; }
    int value() const { return m_value; }
    void setValue(int v) // programmatic sync: no onChanged
    {
        v = qBound(m_min, v, m_max);
        if (onShown)
            onShown(v); // said even when unchanged: the tool it is for may have changed
        if (v == m_value)
            return;
        m_value = v;
        update();
    }
    // Per-tool range: the Brush runs 1..5000, the Eraser keeps 1..200.
    // Clamps the current value and repaints; presets are per-tool and are
    // re-set by the tool switch right after, so they are not touched here.
    void setRange(int min, int max)
    {
        m_min = min;
        m_max = qMax(min + 1, max);
        m_value = qBound(m_min, m_value, m_max);
        update();
        if (onShown)
            onShown(m_value);
    }
    // Logarithmic track mapping (Brush size): every track pixel is the
    // same RELATIVE step (~+3.9%/px at 1..5000 over 189px of travel), so
    // 1..20 keeps single-integer precision while 5000 stays reachable.
    // Chosen over piecewise-linear (kinks, arbitrary knees) and power
    // curves (fail 1px-per-integer at v=20 for any reasonable exponent).
    // Requires m_min >= 1; the Eraser stays linear.
    void setLogarithmic(bool log)
    {
        m_log = log && m_min >= 1;
        update();
    }

    // Saved preset ticks (Procreate-style). Kept sorted + unique.
    const QVector<int> &presets() const { return m_presets; }
    void setPresets(QVector<int> presets)
    {
        for (int &v : presets)
            v = qBound(m_min, v, m_max);
        std::sort(presets.begin(), presets.end());
        presets.erase(std::unique(presets.begin(), presets.end()),
                      presets.end());
        m_presets = presets;
        update();
    }
    bool hasPreset(int v) const { return m_presets.contains(v); }
    void addPreset(int v)
    {
        v = qBound(m_min, v, m_max);
        if (!m_presets.contains(v)) {
            m_presets.append(v);
            std::sort(m_presets.begin(), m_presets.end());
            update();
        }
    }
    void removePreset(int v)
    {
        if (m_presets.removeAll(v) > 0)
            update();
    }

    // Top edge (y) of the 31px handle for value v. The handle travels the
    // FULL track: at min it sits hard against the bottom end, at max against
    // the top, proportional in between — the handle and the value can never
    // desynchronise (no dead zone at either extreme).
    // value <-> track fraction: THE mapping, used by the handle, the fill,
    // the preset markers and the drag alike, so log and linear tracks stay
    // internally consistent everywhere.
    qreal fracForValue(int v) const
    {
        if (m_log)
            return std::log(v / qreal(m_min))
                / std::log(m_max / qreal(m_min));
        return (v - m_min) / qreal(qMax(1, m_max - m_min));
    }
    int valueForFrac(qreal frac) const
    {
        frac = qBound(0.0, frac, 1.0);
        if (m_log)
            return qBound(m_min,
                          qRound(m_min * std::pow(m_max / qreal(m_min), frac)),
                          m_max);
        return m_min + qRound(frac * (m_max - m_min));
    }
    qreal yForValue(int v) const
    {
        return (1.0 - fracForValue(v)) * qMax(1, height() - 31);
    }
    // Visual y of the preset marker for value v: the centre of the handle
    // when the slider sits exactly on v, so a snapped marker shows perfectly
    // centred inside the handle. Always within the track (15.5..height-15.5).
    qreal markerY(int v) const
    {
        return yForValue(v) + 15.5;
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        QPainterPath track;
        track.addRoundedRect(rect(), 4, 4);
        p.fillPath(track, QColor(0x33, 0x33, 0x33));

        // Fill from the handle's top edge down to the track bottom; the
        // handle spans the full track (yForValue maps min -> bottom end,
        // max -> top end), so fill height is at least the 31px handle.
        const qreal top = yForValue(m_value);
        const QRectF fill(0, top, width(), height() - top);
        QPainterPath fillPath;
        fillPath.addRoundedRect(fill, 4, 4);
        QLinearGradient g(fill.bottomLeft(), fill.topLeft());
        g.setColorAt(0.0, QColor(0x4b, 0x43, 0x97));
        g.setColorAt(1.0, SankoTheme::kPurple);
        p.fillPath(fillPath, g);
        QLinearGradient sheen(fill.topLeft(), fill.topRight());
        sheen.setColorAt(0.0, QColor(255, 255, 255, 26));
        sheen.setColorAt(1.0, QColor(255, 255, 255, 0));
        p.fillPath(fillPath, sheen);

        QPainterPath dragger;
        dragger.addRoundedRect(QRectF(0, fill.top(), width(), 31), 4, 4);
        p.fillPath(dragger, QColor(0x99, 0x99, 0x99));

        // Saved preset markers (snap points): horizontal bars centred on the
        // track, Sanko accent with a 1px white outline so they read against
        // the track, the gradient fill AND the light dragger. Drawn last so a
        // snapped marker shows centred inside the handle.
        p.setPen(QPen(Qt::white, 1));
        p.setBrush(SankoTheme::kPurple);
        for (int v : m_presets)
            p.drawRoundedRect(QRectF(4.5, markerY(v) - 2.0, width() - 9, 4),
                              2, 2);
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (onAdjustBegin)
            onAdjustBegin();
        // Tapping on (or very near) a saved tick snaps to its exact value.
        const int snapV = presetNearY(e->position().y());
        if (snapV >= 0)
            setToValue(snapV);
        else
            setFromY(e->position().y());
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton)
            setFromY(e->position().y());
    }
    void mouseReleaseEvent(QMouseEvent *) override
    {
        if (onAdjustEnd)
            onAdjustEnd();
    }

private:
    void setToValue(int v)
    {
        v = qBound(m_min, v, m_max);
        if (v == m_value)
            return;
        m_value = v;
        update();
        if (onShown)
            onShown(m_value);
        if (onChanged)
            onChanged(m_value);
    }
    void setFromY(qreal y)
    {
        // Handle-CENTRE mapping over the handle's travel range: the cursor
        // drags the middle of the 31px handle, min lands the handle on the
        // exact bottom end, max on the exact top — every track position maps
        // to a value and vice versa, no dead zone.
        const qreal travel = qMax(1, height() - 31);
        const qreal frac = 1.0 - qBound(0.0, (y - 15.5) / travel, 1.0);
        const int raw = valueForFrac(frac);
        // Magnet: every saved preset is a snap point. When the handle centre
        // comes within kSnapPx of a marker the value snaps to that preset,
        // landing the marker exactly centred inside the handle (both sit
        // 15.5px below yForValue, so the comparison stays in track space).
        int v = raw;
        qreal bestD = kSnapPx;
        for (int pv : m_presets) {
            const qreal d = qAbs(yForValue(raw) - yForValue(pv));
            if (d <= bestD) {
                bestD = d;
                v = pv;
            }
        }
        setToValue(v);
    }
    // The saved preset whose visible marker is within 6px of y, or -1.
    int presetNearY(qreal y) const
    {
        int best = -1;
        qreal bestD = kSnapPx;
        for (int v : m_presets) {
            const qreal d = qAbs(markerY(v) - y);
            if (d <= bestD) {
                bestD = d;
                best = v;
            }
        }
        return best;
    }

    static constexpr qreal kSnapPx = 6.0; // magnet radius, in track pixels

    int m_min = 0;
    int m_max = 100;
    int m_value = 0;
    bool m_log = false;
    QVector<int> m_presets;
};

// Floating Size CTL window (Figma 209:42 + grab 209:53): the 46x574 #212121
// radius-12 bar plus the 8x50 grab pill, separated by a 4px transparent gap
// inside one top-level FloatingToolWindow. The grab appears only while the
// cursor hovers the toolbar and is the only drag region; on release the bar
// snaps to the nearest canvas side (left-handed / right-handed layouts) and
// the grab flips to the INNER side. Side + vertical position persist in
// QSettings and are re-derived on every reposition, so the snap tracks
// window resizes (the base's user-placed offset persistence is bypassed).
class SizeCtlBar : public FloatingToolWindow
{
public:
    static constexpr int kBarW = 46;
    static constexpr int kBarH = 574; // the Figma height: used whenever it fits
    // The shared window margin, so this unmanaged bar keeps the same distance
    // from the canvas edges as the managed toolbars.
    static constexpr int kEdgeMargin = FloatingToolWindow::kMargin;

    // THE BAR FITS THE CANVAS. It was a fixed 574 px, and unlike the managed
    // toolbars it neither moved nor hid when the canvas was shorter than
    // that: it simply hung out below it, over whatever sat underneath. At the
    // 1280x720 minimum window that was already ~108 px over the bottom bar;
    // with a timeline under the canvas it would be the normal case on a
    // 1080p screen. The Figma column - 25 px, slider 220, 31, Flip 30, 31,
    // slider 220, 17 - is kept exactly whenever the canvas can hold it.
    // Shorter than that, the two sliders give up height equally (down to
    // kMinSliderH); shorter still, the four gaps close up (down to kMinGap
    // each). Below kMinBarH nothing more can give and the bar overhangs
    // again, which no window the app allows reaches with the timeline
    // collapsed.
    struct Column
    {
        int barH = kBarH;
        int sliderH = 220;
        int sizeY = 25;
        int flipY = 276;
        int opacityY = 337;
    };
    static constexpr int kFlipH = 30;
    static constexpr int kMinSliderH = 60;
    static constexpr int kMinGap = 6;
    static constexpr int kMinBarH = kFlipH + 2 * kMinSliderH + 4 * kMinGap;

    static Column columnFor(int available)
    {
        Column c; // the Figma column
        if (available >= kBarH)
            return c;
        c.barH = qMax(available, kMinBarH);
        const int gaps[4] = {25, 31, 31, 17}; // top, above Flip, below, bottom
        int g[4] = {gaps[0], gaps[1], gaps[2], gaps[3]};
        const int figmaGaps = gaps[0] + gaps[1] + gaps[2] + gaps[3];
        c.sliderH = (c.barH - kFlipH - figmaGaps) / 2;
        if (c.sliderH < kMinSliderH) {
            // The sliders are at their floor: the gaps share what is left,
            // in the Figma proportions, the remainder going to the top.
            c.sliderH = kMinSliderH;
            const int room = c.barH - kFlipH - 2 * kMinSliderH;
            int used = 0;
            for (int i = 0; i < 4; ++i) {
                g[i] = qMax(kMinGap, room * gaps[i] / figmaGaps);
                used += g[i];
            }
            g[0] = qMax(kMinGap, g[0] + (room - used));
        } else {
            // An odd pixel goes to the bottom gap.
            g[3] += c.barH - kFlipH - figmaGaps - 2 * c.sliderH;
        }
        c.sizeY = g[0];
        c.flipY = c.sizeY + c.sliderH + g[1];
        c.opacityY = c.flipY + kFlipH + g[2];
        return c;
    }
    const Column &column() const { return m_column; }

    SizeCtlBar(QWidget *anchor, QWidget *parent)
        : FloatingToolWindow(anchor, QString(), parent)
    {
        // 2026-07: the pill grab was removed for consistency with the
        // other floating toolbars - the bar is exactly its body width now.
        setFixedSize(kBarW, kBarH);
        setMouseTracking(true); // live move-cursor without a button held
        const QSettings settings = sankoSettings();
        m_side = settings.value(QStringLiteral("storyboard/sizeCtlSide/v2"), 0)
                         .toInt() == 1 ? 1 : 0;
        m_sideY = settings.value(QStringLiteral("storyboard/sizeCtlY/v2"), -1)
                          .toInt();
        // Every reposition (the anchor moved or changed size) re-fits the
        // bar FIRST, so the offset below is derived from the height the bar
        // is about to have, not the one it had.
        setDefaultOffsetProvider([this] {
            fitToAnchor();
            return snappedOffset();
        });
    }

    // Relayout the child controls: the side flipped, or the bar's height
    // changed (read the new column from column()).
    std::function<void()> onSideChanged;

    int side() const { return m_side; }
    int barX() const { return 0; } // no grab strip: the body fills the window
    // Draggable background = inside, and not over an interactive child.
    // Children always win the press; live query, never a latched flag.
    bool isBackgroundAt(const QPoint &p) const
    {
        return rect().contains(p) && !childAt(p);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(), Qt::transparent); // clean gap + corners
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        // 1px #1a1a1a border, matching the other three floating toolbars
        // (their Figma nodes specify it; 209:42 does not — deliberate
        // divergence for consistency, see HANDOFF.md). Inset by half the pen
        // width so the stroke stays entirely inside the layout rect.
        const qreal bw = 1.0;
        p.setPen(QPen(QColor(0x1a, 0x1a, 0x1a), bw));
        p.setBrush(QColor(0x21, 0x21, 0x21));
        p.drawRoundedRect(QRectF(bw / 2.0, bw / 2.0, kBarW - bw, height() - bw),
                          12, 12);
    }

    void leaveEvent(QEvent *) override
    {
        if (!m_dragActive) // never leave a stale move cursor behind
            unsetCursor();
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton
            && isBackgroundAt(event->position().toPoint())) {
            m_pressed = true;   // candidate: still a click until it moves
            m_dragActive = false;
            m_dragStartGlobal = event->globalPosition().toPoint();
            m_dragStartPos = pos();
            return;
        }
        QWidget::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_pressed && (event->buttons() & Qt::LeftButton)) {
            const QPoint g = event->globalPosition().toPoint();
            if (!m_dragActive) {
                // Click-vs-drag threshold: a micro-move stays a click.
                if ((g - m_dragStartGlobal).manhattanLength()
                    < QApplication::startDragDistance())
                    return;
                m_dragActive = true;
            }
            move(clampToAnchor(m_dragStartPos + (g - m_dragStartGlobal)));
            return;
        }
        // Live affordance, re-derived from the CURRENT hit test.
        if (isBackgroundAt(event->position().toPoint()))
            setCursor(Qt::SizeAllCursor);
        else
            unsetCursor();
        QWidget::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_pressed) {
            const bool moved = m_dragActive;
            m_pressed = false;
            m_dragActive = false;
            if (moved)
                snapToNearestSide(); // sub-threshold press = a click
            if (isBackgroundAt(event->position().toPoint()))
                setCursor(Qt::SizeAllCursor);
            else
                unsetCursor();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

private:
    void fitToAnchor()
    {
        QWidget *anchor = anchorWidget();
        if (!anchor)
            return;
        const Column c = columnFor(anchor->height() - 2 * kEdgeMargin);
        if (c.barH == m_column.barH && c.sliderH == m_column.sliderH
            && c.sizeY == m_column.sizeY)
            return;
        m_column = c;
        setFixedSize(kBarW, c.barH);
        if (onSideChanged)
            onSideChanged(); // the sliders take their new height and place
        update();
    }
    QPoint snappedOffset() const
    {
        QWidget *anchor = anchorWidget();
        if (!anchor)
            return {};
        const int x = m_side == 0
            ? kEdgeMargin
            : qMax(kEdgeMargin, anchor->width() - width() - kEdgeMargin);
        int y = m_sideY >= 0
            ? m_sideY
            : qMax(kEdgeMargin, (anchor->height() - height()) / 2);
        // The margin bounds the vertical side-run too: never flush top/bottom.
        y = qBound(kEdgeMargin, y,
                   qMax(kEdgeMargin,
                        anchor->height() - height() - kEdgeMargin));
        return QPoint(x, y);
    }
    // Live drag clamp: defers to the shared margined clamp so a bar being
    // dragged obeys the same window margin as a snapped or default-placed one.
    QPoint clampToAnchor(const QPoint &globalPos) const
    {
        return clampedPos(globalPos);
    }
    void snapToNearestSide()
    {
        QWidget *anchor = anchorWidget();
        if (!anchor)
            return;
        const QPoint rel = pos() - anchor->mapToGlobal(QPoint(0, 0));
        const int newSide =
            rel.x() + width() / 2 <= anchor->width() / 2 ? 0 : 1;
        m_sideY = qBound(kEdgeMargin, rel.y(),
                         qMax(kEdgeMargin,
                              anchor->height() - height() - kEdgeMargin));
        if (newSide != m_side) {
            m_side = newSide;
            if (onSideChanged)
                onSideChanged(); // the grab flips to the inner side
            update();
        }
        QSettings settings = sankoSettings();
        settings.setValue(QStringLiteral("storyboard/sizeCtlSide/v2"), m_side);
        settings.setValue(QStringLiteral("storyboard/sizeCtlY/v2"), m_sideY);
        reposition(); // never user-placed: always lands on snappedOffset()
        // The bar just jumped away from the cursor: re-derive the cursor
        // from the LIVE position (a Leave can lag a programmatic move).
        if (!isBackgroundAt(mapFromGlobal(QCursor::pos())))
            unsetCursor();
    }

    Column m_column;  // the layout the bar currently has (Figma by default)
    int m_side = 0;   // 0 = left canvas edge, 1 = right
    int m_sideY = -1; // canvas-relative y (-1: centre until first drag)
    bool m_pressed = false;    // background press (click until it moves)
    bool m_dragActive = false; // threshold crossed
    QPoint m_dragStartGlobal;
    QPoint m_dragStartPos;
};

// Numeric value + preset pill (Figma 213:94 / 213:99): a 64x27 translucent
// #212121 @ 50% rounded pill that floats next to the slider being adjusted.
// It shows the live value and a preset button that is "+" (save the current
// value as a tick) or "-" (the current value already has a tick: remove it).
// A top-level tool window so it is never clipped by the narrow Size CTL bar;
// WA_ShowWithoutActivating keeps focus (and any active brush stroke) intact.
class PresetPill : public QWidget
{
public:
    explicit PresetPill(QWidget *parent)
        : QWidget(parent, Qt::Tool | Qt::FramelessWindowHint
                              | Qt::WindowStaysOnTopHint
                              | Qt::WindowDoesNotAcceptFocus)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setFixedSize(64, 27);

        m_value = new QLabel(this);
        m_value->setGeometry(9, 0, 28, 27);
        m_value->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
        m_value->setStyleSheet(QStringLiteral(
            "color:#ffffff; font-size:12px; font-weight:600;"
            " background:transparent; border:none;"));

        m_button = new QToolButton(this);
        m_button->setGeometry(38, 3, 21, 21);
        m_button->setCursor(Qt::PointingHandCursor);
        m_button->setFocusPolicy(Qt::NoFocus);
        // The font in POINTS (11.25pt = 15px at 96 dpi): on every hover the
        // Windows 11 style sizes a tool button's menu area - menu or not -
        // from the font's point size, and a pixel font has none (-1) - the
        // QFont::setPointSize warning (clean-up batch 2, 2026-10-30).
        m_button->setStyleSheet(SankoTheme::themed("QToolButton { color:#ffffff; font-size:11.25pt; font-weight:600;"
            " background:#3a3a3a; border:none; border-radius:5px;"
            " padding-bottom:2px; }"
            "QToolButton:hover { background:%PURPLE%; }"));
        connect(m_button, &QToolButton::clicked, this, [this] {
            if (onPresetToggle)
                onPresetToggle();
        });
    }

    std::function<void()> onPresetToggle;
    std::function<void(bool)> onHoverChange;

    SizeCtlSlider *active = nullptr; // the slider currently being adjusted

    void setValue(int v) { m_value->setText(QString::number(v)); }
    // "-" when the current value already sits on a saved tick, else "+".
    void setHasPreset(bool has)
    {
        m_button->setText(has ? QString::fromUtf8("\xE2\x88\x92")   // U+2212
                              : QStringLiteral("+"));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0x21, 0x21, 0x21, 128)); // #212121 @ 50%
        p.drawRoundedRect(rect(), 6, 6);
    }
    void enterEvent(QEnterEvent *) override
    {
        if (onHoverChange)
            onHoverChange(true);
    }
    void leaveEvent(QEvent *) override
    {
        if (onHoverChange)
            onHoverChange(false);
    }

private:
    QLabel *m_value = nullptr;
    QToolButton *m_button = nullptr;
};

// Per-tool (Brush / Eraser) Size CTL state: each tool keeps its own size,
// opacity and saved preset ticks. The sliders show and edit whichever tool
// is active; everything persists per tool in QSettings.
struct SizeCtlTool
{
    // DISPLAY-SIZE LAYER (2026-09-29): `size` is the ENGINE size - it is
    // what is persisted and what the canvas is given, so nothing the user
    // had stored draws differently. The bar SHOWS the visible width
    // (BrushWidthRatio::displaySize) and the ticks are display numbers.
    int size = 25;      // 1..5000 ENGINE px (the tip frame's diameter)
    // The active preset's own engine size, captured when it is selected:
    // asking the bar for that preset's label gives the engine exactly this
    // back, so an approved brush's default is always reachable.
    int presetEngineSize = 0;
    int opacity = 100;  // 5..100 % MULTIPLIER on the preset's own opacity
                        // (2026-08-29 semantics; persisted as opacityMult)
    // Hardness has NO bar slider (the three-slider layout was reverted to
    // the Figma two-slider design); the field and its ticks stay so the
    // per-tool hardness PERSISTS across launches (restored at startup,
    // mirrored on every preset selection) and any future quick control can
    // pick the state up under the same toolCtl/brush/hardness key.
    int hardness = 80;  // 0..100 % (Brush only; the eraser has none)
    QVector<int> sizeTicks;
    QVector<int> opacityTicks;
    QVector<int> hardnessTicks; // dormant until hardness has a home again
};
struct SizeCtlToolState
{
    SizeCtlTool brush, eraser;
    bool eraserMode = false; // sliders currently showing the Eraser's state
    SizeCtlTool &active() { return eraserMode ? eraser : brush; }
};


// --- Layers panel widgets (Figma 7-70) ---------------------------------------

// Mime type carried by layer-row drags: comma-separated ascending model
// indices of the dragged (selected) layers.
const char *kLayersMime = "application/x-sankotv-layers";

// Renders one of the layer-panel SVG icons at its native proportions into a
// pixmap of the given LOGICAL size (2x device pixels), optionally tinted
// (SourceIn) and faded — the panel's states (hidden eye, unlocked padlock)
// are all one icon at different tint/opacity.
QPixmap layerIconPm(const QString &svgPath, QSizeF size,
                    const QColor &tint = QColor(), qreal opacity = 1.0)
{
    constexpr qreal dpr = 2.0;
    QPixmap pm(QSize(int(size.width() * dpr), int(size.height() * dpr)));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QSvgRenderer renderer(svgPath);
    renderer.render(&p, QRectF(0, 0, size.width(), size.height()));
    if (tint.isValid()) {
        p.setCompositionMode(QPainter::CompositionMode_SourceIn);
        p.fillRect(QRectF(0, 0, size.width(), size.height()), tint);
    }
    p.end();
    if (opacity >= 1.0)
        return pm;
    QPixmap faded(pm.size());
    faded.setDevicePixelRatio(dpr);
    faded.fill(Qt::transparent);
    QPainter fp(&faded);
    fp.setOpacity(opacity);
    fp.drawPixmap(0, 0, pm);
    fp.end();
    return faded;
}

// A layer row's thumbnail: the Figma 40 px, and the narrowest it may get
// when a row must fit a very narrow panel (StoryboardPage::fitLayerRows).
constexpr int kLayerThumbWidth = 40;
constexpr int kLayerThumbFloor = 22;

// A layer row's NAME, which gives way (2026-11-01, the 2B hand test): a
// depth badge made the row wider than a narrow Layers panel, and the rows
// share one width, so every lock was cut off. The name now shortens with
// "..." as far as it must, its full text in its hover; text() stays the
// full name. Its minimum is the ellipsis alone.
class LayerNameLabel : public QLabel
{
public:
    explicit LayerNameLabel(const QString &text) : QLabel(text) {}
    QSize minimumSizeHint() const override
    {
        return QSize(fontMetrics().horizontalAdvance(QChar(0x2026)) + 2,
                     QLabel::minimumSizeHint().height());
    }
    bool elided() const
    {
        return fontMetrics().horizontalAdvance(text()) > contentsRect().width();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QRect r = contentsRect();
        style()->drawItemText(&p, r, int(alignment()), palette(), isEnabled(),
                              fontMetrics().elidedText(text(), Qt::ElideRight, r.width()),
                              foregroundRole());
    }
    void resizeEvent(QResizeEvent *event) override
    {
        QLabel::resizeEvent(event);
        setToolTip(elided() ? text() : QString());
    }
};

// THE DRAWINGS MARK (batch I-2, Figma I-2 section 3): two sheets, one behind the other, and
// how many drawings the layer's run has.
class LayerDrawingsMark : public QWidget
{
public:
    explicit LayerDrawingsMark(int count) : m_text(QString::number(count))
    {
        QFont f(QStringLiteral("Segoe UI"));
        f.setPixelSize(10);
        setFont(f);
        setFixedSize(18 + QFontMetrics(f).horizontalAdvance(m_text), 14);
        // ("frame" everywhere, the user's word 2026-11-27; "1 drawing" / "24 drawings" until then.)
        setToolTip(count == 1 ? QStringLiteral("1 frame") : QStringLiteral("%1 frames").arg(count));
    }
    QString text() const { return m_text; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, false);
        const QColor ink(0xb1, 0xb2, 0xbf);
        p.setPen(QPen(ink, 1.0));
        p.setBrush(Qt::NoBrush);
        p.drawRect(QRectF(0.5, 0.5, 8, 10));  // the sheet behind
        p.setBrush(QColor(0x1f, 0x20, 0x30)); // the row's ground, so the front sheet covers it
        p.drawRect(QRectF(3.5, 3.5, 8, 10));  // the sheet in front
        p.setPen(ink);
        p.drawText(QRect(16, 0, width() - 16, height()), Qt::AlignVCenter | Qt::AlignLeft, m_text);
    }

private:
    QString m_text;
};

// THE ANIMATE DIAMOND (batch I-1, Figma I-1 693:755; the user's answers 4 and d): on each
// layer's row between the eye and the thumbnail. Grey outline: Animate off (its keys, if
// any, kept and unused). Purple outline: on. Solid purple: on, with a key at the playhead.
// A click switches it - an undo step. A folder or the paper has none: a blank of its size
// keeps the thumbnails in line.
class LayerAnimateDiamond : public QAbstractButton
{
public:
    explicit LayerAnimateDiamond(QWidget *parent = nullptr) : QAbstractButton(parent)
    {
        setObjectName(QStringLiteral("layerAnimate"));
        setFixedSize(12, 22); // tight against the eye: the row grows by its 12 px alone
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
    }
    void setState(bool animate, bool keyHere, bool hasKeys)
    {
        m_animate = animate;
        m_keyHere = keyHere;
        m_hasKeys = hasKeys;
        setProperty("animate", animate);
        setProperty("keyHere", animate && keyHere);
        setProperty("hasKeys", hasKeys);
        // Its name only, in every state (the sankotv-ui skill, section 4; until the UI tidy-up
        // round each state had a sentence): what it is set to shows in its drawing.
        setToolTip(QStringLiteral("Animate"));
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QPointF c(width() / 2.0, height() / 2.0);
        const qreal h = 5.0;
        QPolygonF d;
        d << c + QPointF(0, -h) << c + QPointF(h, 0) << c + QPointF(0, h) << c + QPointF(-h, 0);
        // The layer keys' colour, in full (Preferences > Keyframes, batch I-1b round 2; purple the
        // default).
        const QColor accent = SankoKeyColors::key(SankoKeyColors::Row::Layer);
        const QColor grey(0x6f, 0x6f, 0x80);
        p.setPen(QPen(m_animate ? accent : grey, 1.3, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        p.setBrush(m_animate && m_keyHere ? QBrush(accent) : Qt::NoBrush);
        if (underMouse() && !(m_animate && m_keyHere))
            p.setBrush(QColor(accent.red(), accent.green(), accent.blue(), 50));
        p.drawPolygon(d);
    }
    void enterEvent(QEnterEvent *e) override
    {
        QAbstractButton::enterEvent(e);
        update();
    }
    void leaveEvent(QEvent *e) override
    {
        QAbstractButton::leaveEvent(e);
        update();
    }

private:
    bool m_animate = false, m_keyHere = false, m_hasKeys = false;
};

// One layer row: Photoshop-style selection on PRESS (immediately for a fresh
// row or with modifiers; deferred for a press inside the current selection,
// so a drag keeps the multi-selection and a plain release collapses to the
// single pressed row), drag-out past QApplication::startDragDistance(),
// double-click = inline rename, right-click = context menu.
class LayerRowFrame : public QFrame
{
public:
    LayerRowFrame(int index, QWidget *parent) : QFrame(parent), m_index(index)
    {
        setObjectName(QStringLiteral("layerRow"));
        setFixedHeight(32);
        setCursor(Qt::PointingHandCursor);
    }

    std::function<void(int, Qt::KeyboardModifiers)> onPressed;
    std::function<void(int)> onCollapseToSingle;
    std::function<void(int)> onDoubleClicked;
    std::function<void(int, const QPoint &)> onContext;
    std::function<void(int)> onDragOut;
    bool selected = false; // set at rebuild; press consults it

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            m_press = event->globalPosition().toPoint();
            m_pressActive = true;
            m_deferCollapse = selected && event->modifiers() == Qt::NoModifier;
            if (!m_deferCollapse && onPressed)
                onPressed(m_index, event->modifiers());
            event->accept();
            return;
        }
        QFrame::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_pressActive && (event->buttons() & Qt::LeftButton)
            && (event->globalPosition().toPoint() - m_press).manhattanLength()
                   >= QApplication::startDragDistance()) {
            m_pressActive = false;
            if (onDragOut)
                onDragOut(m_index); // blocking QDrag::exec inside
            return;
        }
        QFrame::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && m_pressActive) {
            m_pressActive = false;
            if (m_deferCollapse && onCollapseToSingle)
                onCollapseToSingle(m_index);
        }
        QFrame::mouseReleaseEvent(event);
    }
    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && onDoubleClicked) {
            m_pressActive = false;
            onDoubleClicked(m_index);
            event->accept();
            return;
        }
        QFrame::mouseDoubleClickEvent(event);
    }
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        if (onContext)
            onContext(m_index, event->globalPos());
        event->accept();
    }

private:
    int m_index;
    QPoint m_press;
    bool m_pressActive = false;
    bool m_deferCollapse = false;
};

// The layer-list container: accepts row drags and paints a thin accent
// insertion line in the gap the drop would land in. Gaps are derived from
// the child rows' live geometry (0 = above the top row).
class LayerListHost : public QWidget
{
public:
    explicit LayerListHost(QWidget *parent = nullptr) : QWidget(parent)
    {
        setAcceptDrops(true);
    }
    std::function<void(int)> onDropAtGap; // VISUAL gap index

protected:
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (event->mimeData()->hasFormat(QString::fromLatin1(kLayersMime))) {
            m_gap = gapAt(event->position().toPoint());
            update();
            event->acceptProposedAction();
        }
    }
    void dragMoveEvent(QDragMoveEvent *event) override
    {
        m_gap = gapAt(event->position().toPoint());
        update();
        event->acceptProposedAction();
    }
    void dragLeaveEvent(QDragLeaveEvent *) override
    {
        m_gap = -1;
        update();
    }
    void dropEvent(QDropEvent *event) override
    {
        const int gap = m_gap;
        m_gap = -1;
        update();
        if (gap >= 0 && onDropAtGap)
            onDropAtGap(gap);
        event->acceptProposedAction();
    }
    void paintEvent(QPaintEvent *event) override
    {
        QWidget::paintEvent(event);
        if (m_gap < 0)
            return;
        const QVector<QWidget *> r = rows();
        if (r.isEmpty())
            return;
        int y = 0;
        if (m_gap <= 0)
            y = qMax(1, r.first()->y() - 2);
        else if (m_gap >= r.size())
            y = r.last()->geometry().bottom() + 3;
        else
            y = (r.at(m_gap - 1)->geometry().bottom() + r.at(m_gap)->y()) / 2;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(SankoTheme::kPurple, 2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(4, y, width() - 4, y);
    }

private:
    QVector<QWidget *> rows() const
    {
        // Direct children in visual (top -> bottom) order.
        QVector<QWidget *> out;
        for (QObject *child : children())
            if (auto *w = qobject_cast<QFrame *>(child))
                if (w->objectName() == QLatin1String("layerRow") && w->isVisible())
                    out.append(w);
        std::sort(out.begin(), out.end(),
                  [](QWidget *a, QWidget *b) { return a->y() < b->y(); });
        return out;
    }
    int gapAt(const QPoint &pos) const
    {
        const QVector<QWidget *> r = rows();
        for (int i = 0; i < r.size(); ++i)
            if (pos.y() < r.at(i)->geometry().center().y())
                return i;
        return r.size();
    }
    int m_gap = -1;
};

// Footer icon button (Figma Layers Footer Toolbar). Delete and Duplicate
// double as DROP TARGETS for layer-row drags.
class LayerToolButton : public QPushButton
{
public:
    LayerToolButton(const QString &svgPath, QSizeF iconSize,
                    const QString &tip, QWidget *parent)
        : QPushButton(parent)
    {
        setFixedSize(22, 18); // Figma footer button frame
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setToolTip(tip);
        // Disabled state (e.g. Background layer selected): the glyph fades
        // to gray — the flat button has no frame to gray. Fading (not a
        // solid tint) keeps the glyph silhouette readable.
        QIcon icon(layerIconPm(svgPath, iconSize));
        icon.addPixmap(layerIconPm(svgPath, iconSize, QColor(), 0.35),
                       QIcon::Disabled);
        setIcon(icon);
        setIconSize(iconSize.toSize());
        // Figma shows only the default (flat) footer button; hover/pressed
        // are not defined there, so a minimal rounded highlight is used.
        setStyleSheet(QStringLiteral(
            "QPushButton { background: transparent; border: none;"
            " border-radius: 4px; padding: 0; }"
            "QPushButton:hover { background: #262626; }"
            "QPushButton:pressed { background: #2e2e2e; }"
            "QPushButton:disabled { background: transparent; }"));
    }

    std::function<void()> onDropLayers; // set -> becomes a drop target
    void enableLayerDrops() { setAcceptDrops(true); }

protected:
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (onDropLayers
            && event->mimeData()->hasFormat(QString::fromLatin1(kLayersMime))) {
            setDown(true);
            event->acceptProposedAction();
        }
    }
    void dragLeaveEvent(QDragLeaveEvent *) override { setDown(false); }
    void dropEvent(QDropEvent *event) override
    {
        setDown(false);
        if (onDropLayers)
            onDropLayers();
        event->acceptProposedAction();
    }
};

// (LayerOpacitySlider, Figma 7:92's Opacity track, went in the UI tidy-up round: the Layers
// panel's Opacity is the standard slider now, createLayerPanel.)

// One layer-STACK edit (add / delete / duplicate / merge / group / reorder /
// rename / colour / visibility / lock / opacity): before/after snapshots of
// the whole vector + active index. QImage's implicit sharing makes the
// snapshots cheap; pixel edits still go through DrawingCommand, so stroke
// data is never forked. The first redo() is skipped because the edit has
// already been applied interactively when the command is pushed.
class LayerStackCommand : public QUndoCommand
{
public:
    // `parent`: one step over several panels (Phase 2C's "Layer Depth (N
    // panels)") - the parent's push redoes its children, each skipping its
    // first redo as alone.
    LayerStackCommand(StoryboardPage *page, Panel *panel,
                      QVector<Layer> before, int beforeActive,
                      QVector<Layer> after, int afterActive,
                      const QString &text, QUndoCommand *parent = nullptr)
        : QUndoCommand(text, parent), m_page(page), m_panel(panel),
          m_before(std::move(before)), m_beforeActive(beforeActive),
          m_after(std::move(after)), m_afterActive(afterActive)
    {
    }
    void redo() override
    {
        if (m_skipFirstRedo) {
            m_skipFirstRedo = false;
            return;
        }
        m_page->applyLayerStackForUndo(m_panel, m_after, m_afterActive);
    }
    void undo() override
    {
        m_page->applyLayerStackForUndo(m_panel, m_before, m_beforeActive);
    }

private:
    StoryboardPage *m_page;
    Panel *m_panel;
    QVector<Layer> m_before;
    int m_beforeActive;
    QVector<Layer> m_after;
    int m_afterActive;
    bool m_skipFirstRedo = true;
};

// --- App-wide undo commands for the panel list --------------------------------
// Insert covers Add / Duplicate / Paste; ownership of the DETACHED Panel
// follows the undo state, so a truncated history never leaks or double-frees.
class InsertPanelCommand : public QUndoCommand
{
public:
    InsertPanelCommand(StoryboardPage *page, Scene *scene, int index,
                       Panel *panel, const QString &text)
        : QUndoCommand(text), m_page(page), m_scene(scene), m_index(index),
          m_panel(panel)
    {
    }
    ~InsertPanelCommand() override
    {
        if (m_owns)
            delete m_panel;
    }
    // IN A LOCKED SCENE (batch F1): the panel whose time the new one takes - its length
    // before and after, frames at a rate - and the scene's camera before and after (its
    // keys kept on their frames). Both put back by undo, in the same step.
    void setDonor(Panel *donor, int framesBefore, int rateBefore, int framesAfter, int rateAfter)
    {
        m_donor = donor;
        m_donorBefore = {framesBefore, rateBefore};
        m_donorAfter = {framesAfter, rateAfter};
    }
    void setCamera(const shotcam::SceneCamera &before, const shotcam::SceneCamera &after)
    {
        m_hasCamera = true;
        m_cameraBefore = before;
        m_cameraAfter = after;
    }
    void redo() override
    {
        if (m_donor)
            m_page->applyPanelDurationForUndo(m_donor, m_donorAfter.first, m_donorAfter.second);
        m_page->applyPanelInsertForUndo(m_scene, m_index, m_panel);
        m_owns = false;
        if (m_hasCamera)
            m_page->applyCameraForUndo(m_scene, m_cameraAfter);
    }
    void undo() override
    {
        m_page->applyPanelRemoveForUndo(m_scene, m_index);
        m_owns = true;
        if (m_donor)
            m_page->applyPanelDurationForUndo(m_donor, m_donorBefore.first, m_donorBefore.second);
        if (m_hasCamera)
            m_page->applyCameraForUndo(m_scene, m_cameraBefore);
    }
    QString panelId() const { return m_panel ? m_panel->id : QString(); } // Clean Up keeps its files

private:
    StoryboardPage *m_page;
    Scene *m_scene;
    int m_index;
    Panel *m_panel;
    bool m_owns = true;
    Panel *m_donor = nullptr;
    QPair<int, int> m_donorBefore, m_donorAfter;
    bool m_hasCamera = false;
    shotcam::SceneCamera m_cameraBefore, m_cameraAfter;
};

// Delete / Cut a panel. The command captures the panel and owns it while it
// is detached from the scene.
class RemovePanelCommand : public QUndoCommand
{
public:
    RemovePanelCommand(StoryboardPage *page, Scene *scene, int index,
                       const QString &text)
        : QUndoCommand(text), m_page(page), m_scene(scene), m_index(index),
          m_panel(scene->panels.at(index))
    {
    }
    ~RemovePanelCommand() override
    {
        if (m_owns)
            delete m_panel;
    }
    // IN A LOCKED SCENE (batch F1): the panel that takes the removed one's time - its
    // length before and after - and the scene's camera before and after (its keys kept
    // on their frames, those on the removed panel included).
    void setReceiver(Panel *receiver, int framesBefore, int rateBefore, int framesAfter, int rateAfter)
    {
        m_receiver = receiver;
        m_receiverBefore = {framesBefore, rateBefore};
        m_receiverAfter = {framesAfter, rateAfter};
    }
    void setCamera(const shotcam::SceneCamera &before, const shotcam::SceneCamera &after)
    {
        m_hasCamera = true;
        m_cameraBefore = before;
        m_cameraAfter = after;
    }
    void redo() override
    {
        m_page->applyPanelRemoveForUndo(m_scene, m_index);
        m_owns = true;
        if (m_receiver)
            m_page->applyPanelDurationForUndo(m_receiver, m_receiverAfter.first, m_receiverAfter.second);
        if (m_hasCamera)
            m_page->applyCameraForUndo(m_scene, m_cameraAfter);
    }
    void undo() override
    {
        if (m_receiver)
            m_page->applyPanelDurationForUndo(m_receiver, m_receiverBefore.first, m_receiverBefore.second);
        m_page->applyPanelInsertForUndo(m_scene, m_index, m_panel);
        m_owns = false;
        if (m_hasCamera)
            m_page->applyCameraForUndo(m_scene, m_cameraBefore);
    }
    QString panelId() const { return m_panel ? m_panel->id : QString(); } // Clean Up keeps its files

private:
    StoryboardPage *m_page;
    Scene *m_scene;
    int m_index;
    Panel *m_panel;
    bool m_owns = false;
    Panel *m_receiver = nullptr;
    QPair<int, int> m_receiverBefore, m_receiverAfter;
    bool m_hasCamera = false;
    shotcam::SceneCamera m_cameraBefore, m_cameraAfter;
};

// LOCK ALL / UNLOCK ALL SCENE LENGTHS (batch F2, the user's decision 5: menus only): one
// step for every scene whose lock it changes, and its undo puts back each one's own.
class ScenesLengthLockCommand : public QUndoCommand
{
public:
    ScenesLengthLockCommand(StoryboardPage *page, const QVector<Scene *> &scenes, bool lock)
        : QUndoCommand(lock ? QStringLiteral("Lock All Scene Lengths") : QStringLiteral("Unlock All Scene Lengths")),
          m_page(page), m_scenes(scenes), m_lock(lock)
    {
    }
    void redo() override
    {
        for (Scene *scene : m_scenes)
            m_page->applySceneLengthLockForUndo(scene, m_lock);
    }
    void undo() override
    {
        for (Scene *scene : m_scenes)
            m_page->applySceneLengthLockForUndo(scene, !m_lock);
    }

private:
    StoryboardPage *m_page;
    QVector<Scene *> m_scenes; // only those it changes
    bool m_lock;
};

// THE SCENE LENGTH LOCK (batch F1, 2026-11-12; Figma F-1): locking and unlocking a
// scene's length are undo steps, so Ctrl+Z walks back through a lock before it reaches
// any length change made before it, and the history needs no refusal of its own.
class SceneLengthLockCommand : public QUndoCommand
{
public:
    SceneLengthLockCommand(StoryboardPage *page, Scene *scene, bool lock)
        : QUndoCommand(lock ? QStringLiteral("Lock Scene Length") : QStringLiteral("Unlock Scene Length")),
          m_page(page), m_scene(scene), m_lock(lock)
    {
    }
    void redo() override { m_page->applySceneLengthLockForUndo(m_scene, m_lock); }
    void undo() override { m_page->applySceneLengthLockForUndo(m_scene, !m_lock); }

private:
    StoryboardPage *m_page;
    Scene *m_scene;
    bool m_lock;
};

// THE SCENE'S COLOUR (batch E, Figma E-1): one undo step, "Change Scene Color", either way
// (a colour chosen, Auto again).
class SceneColorCommand : public QUndoCommand
{
public:
    SceneColorCommand(StoryboardPage *page, Scene *scene, const QString &before, const QString &after)
        : QUndoCommand(QStringLiteral("Change Scene Color")), m_page(page), m_scene(scene), m_before(before),
          m_after(after)
    {
    }
    void redo() override { m_page->applySceneColorForUndo(m_scene, m_after); }
    void undo() override { m_page->applySceneColorForUndo(m_scene, m_before); }

private:
    StoryboardPage *m_page;
    Scene *m_scene;
    QString m_before, m_after;
};

// Reorder a panel within its scene (both indices are FINAL positions).
class MovePanelCommand : public QUndoCommand
{
public:
    MovePanelCommand(StoryboardPage *page, Scene *scene, int from, int to,
                     const QString &suffix = QString())
        : QUndoCommand(QStringLiteral("Reorder Panel") + suffix), m_page(page),
          m_scene(scene), m_from(from), m_to(to)
    {
    }
    void redo() override { m_page->applyPanelMoveForUndo(m_scene, m_from, m_to); }
    void undo() override { m_page->applyPanelMoveForUndo(m_scene, m_to, m_from); }

private:
    StoryboardPage *m_page;
    Scene *m_scene;
    int m_from;
    int m_to;
};

// A panel's on-screen duration, changed by dragging its clip's edge on the
// timeline: ONE command per drag (the timeline reports on release). It holds
// the Panel the way a drawing command does - history order guarantees the
// panel is alive whenever this runs, because a command that removed it sits
// later in the same stack and is undone first.
class PanelDurationCommand : public QUndoCommand
{
public:
    // `suffix`: the pinned keys the new timing strands or brings back
    // (Phase 2E, spec 5.3), already worded. A length is FRAMES AT A RATE
    // (2026-11-06): both ends are kept whole, so an undo after a frame-rate
    // change puts back the same time, not a frame count at the wrong rate.
    struct Length
    {
        int frames = 1;
        int rate = 24;
    };
    PanelDurationCommand(StoryboardPage *page, Panel *panel, Length before, Length after,
                         const QString &suffix = QString())
        : QUndoCommand(QStringLiteral("Change Panel Duration") + suffix), m_page(page),
          m_panel(panel), m_before(before), m_after(after)
    {
    }
    void redo() override { m_page->applyPanelDurationForUndo(m_panel, m_after.frames, m_after.rate); }
    void undo() override { m_page->applyPanelDurationForUndo(m_panel, m_before.frames, m_before.rate); }

private:
    StoryboardPage *m_page;
    Panel *m_panel;
    Length m_before;
    Length m_after;
};

// A ROLL (2026-11-06, Figma DUR-1, Q4): an Alt-drag on the cut between two
// clips changes both lengths and nothing after them moves - one step.
class PanelRollCommand : public QUndoCommand
{
public:
    using Length = PanelDurationCommand::Length;
    PanelRollCommand(StoryboardPage *page, Panel *a, Length beforeA, Length afterA, Panel *b,
                     Length beforeB, Length afterB, const QString &suffix = QString())
        : QUndoCommand(QStringLiteral("Roll Panel Cut") + suffix), m_page(page), m_a(a), m_b(b),
          m_beforeA(beforeA), m_afterA(afterA), m_beforeB(beforeB), m_afterB(afterB)
    {
    }
    // IN A LOCKED SCENE (batch F1): the scene's camera before and after, its keys kept
    // on their frames.
    void setCamera(Scene *scene, const shotcam::SceneCamera &before, const shotcam::SceneCamera &after)
    {
        m_scene = scene;
        m_cameraBefore = before;
        m_cameraAfter = after;
    }
    void redo() override
    {
        m_page->applyPanelDurationForUndo(m_a, m_afterA.frames, m_afterA.rate);
        m_page->applyPanelDurationForUndo(m_b, m_afterB.frames, m_afterB.rate);
        if (m_scene)
            m_page->applyCameraForUndo(m_scene, m_cameraAfter);
    }
    void undo() override
    {
        m_page->applyPanelDurationForUndo(m_b, m_beforeB.frames, m_beforeB.rate);
        m_page->applyPanelDurationForUndo(m_a, m_beforeA.frames, m_beforeA.rate);
        if (m_scene)
            m_page->applyCameraForUndo(m_scene, m_cameraBefore);
    }

private:
    StoryboardPage *m_page;
    Panel *m_a, *m_b;
    Length m_beforeA, m_afterA, m_beforeB, m_afterB;
    Scene *m_scene = nullptr;
    shotcam::SceneCamera m_cameraBefore, m_cameraAfter;
};

// The scratch audio track, imported or removed. The document holds only
// WHICH FILE the track is and whether it is LINKED (an old project's file
// outside the project) or the project's own, so that is all a command
// needs: the two before and the two after (an empty path = no track).
// Undoing an import that replaced a track restores the earlier one.
//
// UNDO NEVER DELETES THE FILE AN IMPORT COPIED INTO THE PROJECT. Redo has
// to bring back a track that plays, and the file it was copied from may be
// gone - which is the whole reason it was copied. The copy stays in the
// project's folder, named by nothing, until the artist removes it; that is
// the rule for every file there (HANDOFF: "Orphaned ... files are the
// user's to remove, never the app's"). Importing the same file again
// reuses it rather than making another.
class AudioTrackCommand : public QUndoCommand
{
public:
    AudioTrackCommand(StoryboardPage *page, const QString &before,
                      bool beforeLinked, const QString &after, bool afterLinked,
                      const QString &text)
        : QUndoCommand(text), m_page(page), m_before(before), m_after(after),
          m_beforeLinked(beforeLinked), m_afterLinked(afterLinked)
    {
    }
    void redo() override { m_page->applyAudioPathForUndo(m_after, m_afterLinked); }
    void undo() override { m_page->applyAudioPathForUndo(m_before, m_beforeLinked); }

private:
    StoryboardPage *m_page;
    QString m_before;
    QString m_after;
    bool m_beforeLinked;
    bool m_afterLinked;
};

// A scene's shot camera, edited (Phase 1B): a canvas drag, Add / Delete
// Key, or the ease. The whole key list before and after - a few dozen
// numbers - so undo is exact whatever the edit was (keys are anchored by
// panel uid, so the lists stay right through any panel edit around them).
// It holds the Scene the way the panel commands do: history order
// guarantees the scene is alive whenever this runs.
class CameraEditCommand : public QUndoCommand
{
public:
    CameraEditCommand(StoryboardPage *page, Scene *scene,
                      shotcam::SceneCamera before, shotcam::SceneCamera after,
                      const QString &text)
        : QUndoCommand(text), m_page(page), m_scene(scene),
          m_before(std::move(before)), m_after(std::move(after))
    {
    }
    void redo() override { m_page->applyCameraForUndo(m_scene, m_after); }
    void undo() override { m_page->applyCameraForUndo(m_scene, m_before); }

private:
    StoryboardPage *m_page;
    Scene *m_scene;
    shotcam::SceneCamera m_before;
    shotcam::SceneCamera m_after;
};

// ONE PANEL'S STAGE MARGIN, one undo step (batch 6c, Q7). Holds no pixel: its art and
// the camera's keys keep their place, and only the rectangle changes. Held by the
// panel the way the panel commands hold theirs: history order keeps it alive.
class PanelStageCommand : public QUndoCommand
{
public:
    PanelStageCommand(StoryboardPage *page, Panel *panel, const QMargins &before,
                      const QMargins &after, const QString &text)
        : QUndoCommand(text), m_page(page), m_panel(panel), m_before(before), m_after(after)
    {
    }
    void redo() override { m_page->applyPanelMargin(m_panel, m_after); }
    void undo() override { m_page->applyPanelMargin(m_panel, m_before); }

private:
    StoryboardPage *m_page;
    Panel *m_panel;
    QMargins m_before, m_after;
};

// --- The Camera bar's controls (Phase 1B, Figma 1B-4) ---------------------------
// Drawn in the Perspective Modifier's language: 12 px #cccccc labels, the
// purple switch, flat buttons that take a #333 fill on hover.

QFont cameraBarFont()
{
    QFont f = QApplication::font();
    f.setPixelSize(12);
    return f;
}

// The 26 x 14 switch: accent with the white knob at the right when on,
// #4d4d4d with it at the left when off.
class CamSwitch : public QWidget
{
public:
    explicit CamSwitch(QWidget *parent) : QWidget(parent)
    {
        setFixedSize(26, 14);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_TranslucentBackground);
    }
    std::function<void(bool)> onToggled;
    bool isOn() const { return m_on; }
    void setOn(bool on)
    {
        if (on != m_on) {
            m_on = on;
            update();
        }
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        if (!isEnabled())
            p.setOpacity(0.4); // disabled: dimmed like the bar's buttons
        p.setPen(Qt::NoPen);
        p.setBrush(m_on ? SankoTheme::kPurple : QColor(0x4d, 0x4d, 0x4d));
        p.drawRoundedRect(QRectF(0, 0, 26, 14), 7, 7);
        p.setBrush(Qt::white);
        p.drawEllipse(QRectF(m_on ? 14.0 : 2.0, 2.0, 10.0, 10.0));
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton)
            return;
        m_on = !m_on;
        update();
        if (onToggled)
            onToggled(m_on);
    }

private:
    bool m_on = false;
};

// A flat bar button with a drawn glyph: the key diamond, the delete cross,
// or the previous / next key arrows (an arrowhead beside a small diamond).
class CamBarButton : public QAbstractButton
{
public:
    enum Glyph { Diamond, Cross, PrevKey, NextKey, Pin };
    CamBarButton(Glyph glyph, const QString &text, QWidget *parent)
        : QAbstractButton(parent), m_glyph(glyph)
    {
        setText(text);
        setFont(cameraBarFont());
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        const int textW = text.isEmpty()
            ? 0 : QFontMetrics(font()).horizontalAdvance(text) + 8;
        setFixedSize((text.isEmpty() ? 28 : 34) + textW, 30);
    }
    QSize sizeHint() const override { return size(); }
    // ON (Phase 2E, the Pin toggle): glyph and text in the accent (the
    // user's correction after the 2E hand test: the bar's on-state is the
    // app's purple; the pinned keys on the CAMERA row keep the AUDIO blue).
    // Set by the bar's sync, never by the click itself, so a refused click
    // (the lock) leaves it showing what the key is.
    void setOn(bool on)
    {
        if (on != m_on) {
            m_on = on;
            update();
        }
    }
    bool isOn() const { return m_on; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        if (isEnabled() && underMouse()) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0x33, 0x33, 0x33));
            p.drawRoundedRect(QRectF(rect()), 6, 6);
        }
        const QColor ink = !isEnabled() ? QColor(0x66, 0x66, 0x66)
            : m_on                      ? SankoTheme::kPurple
                                        : QColor(0xdd, 0xdd, 0xdd);
        const double cy = height() / 2.0;
        auto diamond = [&](QPointF c, double r) {
            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            p.drawPolygon(QPolygonF({c + QPointF(0, -r), c + QPointF(r, 0),
                                     c + QPointF(0, r), c + QPointF(-r, 0)}));
        };
        QPen pen(ink, 1.6);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        double textX = 30;
        switch (m_glyph) {
        case Diamond:
            diamond(QPointF(15, cy), 4.5);
            break;
        case Cross:
            p.setPen(pen);
            p.drawLine(QPointF(11, cy - 4), QPointF(19, cy + 4));
            p.drawLine(QPointF(19, cy - 4), QPointF(11, cy + 4));
            break;
        case PrevKey:
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawPolyline(QPolygonF({QPointF(11, cy - 5), QPointF(7, cy),
                                      QPointF(11, cy + 5)}));
            diamond(QPointF(18, cy), 2.5);
            break;
        case NextKey:
            diamond(QPointF(10, cy), 2.5);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawPolyline(QPolygonF({QPointF(17, cy - 5), QPointF(21, cy),
                                      QPointF(17, cy + 5)}));
            break;
        case Pin: {
            // Figma 2E-3's pin glyph, the design's own SVG (icons/camera/
            // pin.svg, 13 x 15), tinted the ink and centred where the other
            // glyphs sit (x 15); the user's correction after the 2E hand
            // test replaced a drawn diamond-and-stem.
            const QSize box(13, 15);
            const QPixmap glyph = SankoIcons::renderSvg(
                QStringLiteral(":/icons/camera/pin.svg"), box, devicePixelRatioF(), ink);
            p.drawPixmap(QPoint(15 - box.width() / 2, int(cy) - box.height() / 2), glyph);
            break;
        }
        }
        if (!text().isEmpty()) {
            p.setPen(ink);
            p.setFont(font());
            p.drawText(QRectF(textX, 0, width() - textX, height()),
                       Qt::AlignVCenter | Qt::AlignLeft, text());
        }
    }

private:
    Glyph m_glyph;
    bool m_on = false;
};

// The ease dropdown: a 128 x 26 #333 field with the ease's name and a
// chevron; a click opens the menu (Linear .. Hold, the current one checked
// in the accent). Empty text: no segment to choose for ("—", disabled).
class CamEaseField : public QAbstractButton
{
public:
    explicit CamEaseField(QWidget *parent) : QAbstractButton(parent)
    {
        setFixedSize(128, 26);
        setFont(cameraBarFont());
        setCursor(Qt::PointingHandCursor);
    }
    bool menuOpen = false;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(menuOpen ? QPen(SankoTheme::kPurple, 1.0) : QPen(Qt::NoPen));
        p.setBrush(QColor(0x33, 0x33, 0x33));
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
        const QColor ink = isEnabled() ? QColor(0xdd, 0xdd, 0xdd)
                                       : QColor(0x66, 0x66, 0x66);
        p.setPen(ink);
        p.drawText(QRectF(10, 0, width() - 34, height()),
                   Qt::AlignVCenter | Qt::AlignLeft,
                   text().isEmpty() ? QString(QChar(0x2014)) : text());
        QPen pen(ink, 1.4);
        pen.setCapStyle(Qt::RoundCap);
        p.setPen(pen);
        const double cx = width() - 16, cy = height() / 2.0;
        p.drawPolyline(QPolygonF({QPointF(cx - 4, cy - 2), QPointF(cx, cy + 2),
                                  QPointF(cx + 4, cy - 2)}));
    }
};

// --- The Quick Move popover (Phase 1D, Figma 1D-1) -------------------------------

// The eight moves: their icon, their name in object names, in the grid's order.
struct QuickMoveInfo
{
    shotcam::QuickMove move;
    const char *icon;
    const char *name;
};
const QuickMoveInfo kQuickMoves[] = {
    {shotcam::QuickMove::PushIn, "quick_push_in", "PushIn"},
    {shotcam::QuickMove::PullOut, "quick_pull_out", "PullOut"},
    {shotcam::QuickMove::PanLeft, "quick_pan_left", "PanLeft"},
    {shotcam::QuickMove::PanRight, "quick_pan_right", "PanRight"},
    {shotcam::QuickMove::TiltUp, "quick_tilt_up", "TiltUp"},
    {shotcam::QuickMove::TiltDown, "quick_tilt_down", "TiltDown"},
    {shotcam::QuickMove::RotateLeft, "quick_rotate_left", "RotateLeft"},
    {shotcam::QuickMove::RotateRight, "quick_rotate_right", "RotateRight"},
};

QIcon quickMoveIcon(const QuickMoveInfo &info, int size, const QColor &tint)
{
    return SankoIcons::icon(QStringLiteral(":/icons/camera/%1.svg").arg(QLatin1String(info.icon)),
                            QSize(size, size), tint);
}

// "1.25x", "0.8x", "25 %", "10 deg": what a move does at these amounts.
QString quickAmountText(shotcam::QuickMove move, const shotcam::QuickAmounts &a)
{
    switch (move) {
    case shotcam::QuickMove::PushIn:
        return QString::number(a.zoom, 'g', 3) + QChar(0x00D7);
    case shotcam::QuickMove::PullOut:
        return QString::number(1.0 / a.zoom, 'g', 3) + QChar(0x00D7);
    case shotcam::QuickMove::PanLeft:
    case shotcam::QuickMove::PanRight:
    case shotcam::QuickMove::TiltUp:
    case shotcam::QuickMove::TiltDown:
        return QStringLiteral("%1 %").arg(qRound(a.move * 100.0));
    case shotcam::QuickMove::RotateLeft:
    case shotcam::QuickMove::RotateRight:
        return QString::number(a.turn, 'g', 3) + QChar(0x00B0);
    }
    return QString();
}

// A move's tile: the hover is the preview, the click applies it.
class QuickTile : public QToolButton
{
public:
    using QToolButton::QToolButton;
    std::function<void()> onEnter, onLeave;

protected:
    void enterEvent(QEnterEvent *e) override
    {
        QToolButton::enterEvent(e);
        if (onEnter)
            onEnter();
    }
    void leaveEvent(QEvent *e) override
    {
        QToolButton::leaveEvent(e);
        if (onLeave)
            onLeave();
    }
};

// The popover itself: a popup that says when it closes (the preview ends).
class QuickPopover : public QFrame
{
public:
    explicit QuickPopover(QWidget *parent) : QFrame(parent, Qt::Popup) {}
    std::function<void()> onHidden;

protected:
    void hideEvent(QHideEvent *e) override
    {
        QFrame::hideEvent(e);
        if (onHidden)
            onHidden();
    }
};

// The popover's amounts take the mouse wheel only once clicked: a wheel
// passing over a field stepped it, and the step is remembered between
// launches (the 1D hand test opened on Zoom 1.05x, the field's minimum).
// A press on the field (its arrows or its text) arms it; losing focus or
// the popover closing disarms it.
class WheelAfterClick : public QObject
{
public:
    using QObject::QObject;
    void guard(QAbstractSpinBox *box)
    {
        box->setFocusPolicy(Qt::StrongFocus); // a wheel no longer takes focus
        box->installEventFilter(this);
        if (auto *edit = box->findChild<QLineEdit *>())
            edit->installEventFilter(this);
    }
    static void disarm(QAbstractSpinBox *box) { box->setProperty("wheelArmed", false); }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        auto *box = qobject_cast<QAbstractSpinBox *>(object);
        if (!box)
            box = qobject_cast<QAbstractSpinBox *>(object->parent());
        if (!box)
            return false;
        switch (event->type()) {
        case QEvent::MouseButtonPress:
            box->setProperty("wheelArmed", true);
            break;
        case QEvent::FocusOut:
            if (object == box)
                disarm(box);
            break;
        case QEvent::Wheel:
            // The text's wheel reaches the box too: refuse it there.
            if (object == box && !box->property("wheelArmed").toBool()) {
                event->ignore();
                return true;
            }
            break;
        default:
            break;
        }
        return false;
    }
};

} // namespace

// ONE reusable tooltip for the Floating Brush Toolbar. Every tooltip appears
// BELOW its button with a constant 4px gap to the toolbar's bottom edge —
// always OUTSIDE the bar, matching the Color/Undo/Redo placement — and never
// covers a button. A short hover delay plus a fade-in keeps the appearance
// smooth; when the pointer chains from one button to the next, the SAME
// widget just moves and re-texts (no hide/show cycle, so no flicker).
// Its look - and the delay, the fade and the grace - are SankoTipFrame's, the
// one every other tooltip is drawn with too (batch C, SankoTip.h).
class SankoTipPopup : public SankoTipFrame
{
public:
    explicit SankoTipPopup(QWidget *parent = nullptr)
        : SankoTipFrame(parent)
    {
        setObjectName(QStringLiteral("sankoToolbarTip"));
        m_showTimer.setSingleShot(true);
        m_showTimer.setInterval(kShowDelayMs); // brief, stable hover delay
        connect(&m_showTimer, &QTimer::timeout, this, [this] { reveal(); });
        m_hideTimer.setSingleShot(true);
        m_hideTimer.setInterval(kHideDelayMs); // survives the gap between buttons
        connect(&m_hideTimer, &QTimer::timeout, this, [this] { hide(); });
    }

    // Pointer entered `button` (a child of `bar`).
    void scheduleShow(QWidget *button, QWidget *bar)
    {
        m_button = button;
        m_bar = bar;
        m_hideTimer.stop();
        if (isVisible())
            reveal(); // chain-hover: retarget instantly, stay fully opaque
        else if (!m_showTimer.isActive())
            m_showTimer.start();
    }
    // Pointer left a button; cancelled if another button is entered promptly.
    void scheduleHide()
    {
        m_showTimer.stop();
        if (isVisible())
            m_hideTimer.start();
    }
    void hideNow()
    {
        m_showTimer.stop();
        m_hideTimer.stop();
        hide();
    }

private:
    void reveal()
    {
        if (!m_button || !m_bar || !m_bar->isVisible())
            return;
        setTipText(m_button->toolTip(), Qt::RichText); // sized to it
        // Below the TOOLBAR with a constant 4px gap (frame bottom edge is
        // inclusive, hence the +1), centred on the button, kept on-screen.
        const QRect barRect(m_bar->mapToGlobal(QPoint(0, 0)), m_bar->size());
        const int centreX =
            m_button->mapToGlobal(QPoint(m_button->width() / 2, 0)).x();
        int x = centreX - width() / 2;
        if (const QScreen *screen = m_bar->screen()) {
            const QRect avail = screen->availableGeometry();
            x = qBound(avail.left() + 4, x, avail.right() - width() - 3);
        }
        move(x, barRect.bottom() + 1 + 4);
        showFaded(); // fades in; already up, it stays opaque while retargeting
    }

    QTimer m_showTimer;
    QTimer m_hideTimer;
    QWidget *m_button = nullptr;
    QWidget *m_bar = nullptr;
};


StoryboardPage::StoryboardPage(QWidget *parent)
    : QWidget(parent)
{
    m_layerFolder = new LayerFolder(this);
    m_layerFolder->setScenes(&m_scenes);
    setAttribute(Qt::WA_StyledBackground, true);
    // SCOPED to this widget. A bare background-color declaration cascades
    // into every descendant; the Brush Library's scroll area inherited it
    // and painted #0a0a0a over the panel's own chrome — squaring the
    // frame's bottom-right corner and darkening the list background. Any
    // child with its OWN stylesheet or custom paint was immune, which is
    // why the defect hid in exactly the one unstyled child.
    setObjectName(QStringLiteral("storyboardPage"));
    setStyleSheet(QStringLiteral(
        "QWidget#storyboardPage { background-color: #0a0a0a; }"));

    QVBoxLayout *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Build the panel widgets in the original order (their signal wiring is
    // established here and must survive the re-parenting into docks below).
    // The animatic section exists before the columns are built: the bottom
    // bar places its not-yet-moved buttons, and the canvas takes its
    // preview (setupAnimaticSection, below, once the canvas exists).
    m_animatic = new AnimaticPage;
    QWidget *scenesPanel = createLeftColumn();
    QWidget *centerColumn = createCenterColumn();
    QWidget *layersPanel = createLayerPanel();
    QWidget *shotInfoPanel = createRightColumn();
    QWidget *bottomBar = createBottomBar();
    m_bottomBar = bottomBar; // the SelMod toolbar keeps a 10px gap above it

    // Native docking host (replaces the ADS manager): an embedded
    // child-widget QMainWindow provides the stock QDockWidget engine; the
    // reusable DockController layers on custom title bars, the animated
    // accent drop preview, tab/split drops, collapse, and persistence. The
    // host fills the page edge to edge (root margins are 0).
    m_dockHost = new QMainWindow;
    m_dockHost->setObjectName(QStringLiteral("storyboardDockHost"));
    m_dockHost->setWindowFlags(Qt::Widget); // child widget, never a window
    m_dockHost->setStyleSheet(SankoTheme::themed(kDockDarkStyle));
    root->addWidget(m_dockHost, 1);

    // Central workspace: the canvas area exactly as before (tool column,
    // brush settings, panel strip, canvas), the animatic timeline under it,
    // then the bottom toolbar — the host's central widget, never a dock,
    // never closable.
    QWidget *central = new QWidget;
    QVBoxLayout *centralLayout = new QVBoxLayout(central);
    centralLayout->setContentsMargins(0, 0, 0, 0);
    centralLayout->setSpacing(0);
    setupAnimaticSection(centerColumn, bottomBar, centralLayout);
    m_dockHost->setCentralWidget(central);

    // The controller persists through sankoSettings() — same store, same
    // keys as before for the user (org SankoTV), but the scratch redirect
    // now governs it: the old explicit ("SankoTV","SankoTV") arguments
    // reconstructed the raw two-argument QSettings form and every gate run
    // wrote dock layout into the REAL store (caught 2026-08-29). The old
    // ADS blob (storyboard/dockState) is a different format and is
    // deliberately never read or overwritten.
    m_dockController = new DockController(
        m_dockHost, QStringLiteral("storyboard/nativeDock"), this);

    // Dock widgets wrap the EXISTING panel instances (never recreated, so
    // all constructor-time connections keep firing). saveState() keys saved
    // layouts on the objectName, which must be unique and stable.
    m_layersDock = m_dockController->addPanel(
        layersPanel, QStringLiteral("Layers"), QStringLiteral("dockLayers"));
    m_scenesDock = m_dockController->addPanel(
        scenesPanel, QStringLiteral("Scenes"), QStringLiteral("dockScenes"));
    m_shotInfoDock = m_dockController->addPanel(
        shotInfoPanel, QStringLiteral("Shot Info"),
        QStringLiteral("dockShotInfo"));

    // Default layout: Layers docked right; Scenes + Shot Info tabbed below
    // it, Scenes tab in front. Registered with the controller so Reset
    // Layout / failed restores reproduce it exactly.
    m_dockController->setDefaultLayout([this] {
        m_dockHost->addDockWidget(Qt::RightDockWidgetArea, m_layersDock);
        m_dockHost->addDockWidget(Qt::RightDockWidgetArea, m_scenesDock);
        m_dockHost->splitDockWidget(m_layersDock, m_scenesDock, Qt::Vertical);
        m_dockHost->tabifyDockWidget(m_scenesDock, m_shotInfoDock);
        m_scenesDock->raise();
        // Layers over the tabbed pair; canvas keeps the remaining width.
        m_dockHost->resizeDocks({m_layersDock, m_scenesDock}, {300, 380},
                                Qt::Vertical);
        m_dockHost->resizeDocks({m_layersDock}, {260}, Qt::Horizontal);
    });

    // Panel Strip dock exists BEFORE the layout restore so saveState blobs
    // that include it restore naturally; restorePanelStripState() then
    // re-applies the strip's own versioned keys as the authority.
    setupPanelStripDock();

    // Establish the default, then let a valid saved layout replace it. A
    // failed restore (nothing saved yet, or a rejected/corrupt blob — the
    // controller checks restoreState()'s return) keeps the default.
    m_dockController->resetLayout();
    m_dockController->restoreLayout();
    restorePanelStripState();
    restoreTimelineState();
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
            this, [this] { saveDockState(); });

    // The app's menu bar exists only after this page lands in MainWindow's
    // stack, so hook the View menu once the event loop starts.
    QTimer::singleShot(0, this, [this] { installDockViewActions(); });

    // Watch the TOP-LEVEL window for modal blocking (see eventFilter). It is
    // only reachable once this page has been parented into the window, so
    // the install is deferred exactly like the dock actions above.
    QTimer::singleShot(0, this, [this] {
        if (QWidget *top = window()) {
            m_modalWatchWindow = top;
            top->installEventFilter(this);
        }
    });

    // 'O' toggles the onion skin - the selected layer's frames (OS-1: and the LAYER row's
    // button, and View > Onion Skin). SHIFT+L the Light Table - the panels before and after
    // (OS-1, the user's answer 2; L alone is the Lasso). A key in a text field types.
    QShortcut *onionShortcut = new QShortcut(QKeySequence(Qt::Key_O), this);
    connect(onionShortcut, &QShortcut::activated, this, [this] {
        setOnionSkinOn(!m_canvas->isOnionSkinEnabled());
    });
    QShortcut *lightTableShortcut = new QShortcut(QKeySequence(Qt::SHIFT | Qt::Key_L), this);
    lightTableShortcut->setAutoRepeat(false);
    connect(lightTableShortcut, &QShortcut::activated, this, [this] { setLightTableOn(!isLightTableOn()); });

    // THE TOOL AND SIZE KEYS (batch C, Photoshop's; the user's choice of 2026-11-10):
    // B E G V L, and [ ] for the size. M is made with the timeline's keys (it also marks
    // a camera key while the film plays). A text field with the keyboard keeps its
    // letters (it takes them before any shortcut); R and Tab go through the key router.
    auto pageKey = [this](const QKeySequence &key, std::function<void()> act) {
        auto *shortcut = new QShortcut(key, this);
        shortcut->setContext(Qt::WindowShortcut);
        shortcut->setAutoRepeat(false);
        connect(shortcut, &QShortcut::activated, this, std::move(act));
    };
    // NEW DRAWING and NEW LAYER (batch I-2; the user's answer 2 of 2026-11-26: "Key: N for New
    // Drawing. Also Ctrl+Shift+N for New Layer, as in Photoshop." Both were free: no shortcut,
    // menu entry or key handler of SankoTV had either). Not while the film is up.
    pageKey(QKeySequence(Qt::Key_N), [this] { newDrawing(false); });
    pageKey(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_N), [this] {
        if (currentPanel() && (!m_animatic || !m_animatic->previewVisible()))
            layerAdd();
    });
    pageKey(QKeySequence(Qt::Key_B), [this] { toolKey(DrawingCanvas::Brush); });
    pageKey(QKeySequence(Qt::Key_E), [this] { toolKey(DrawingCanvas::Eraser); });
    pageKey(QKeySequence(Qt::Key_G), [this] { toolKey(DrawingCanvas::Fill); });
    pageKey(QKeySequence(Qt::Key_V), [this] { toolKey(DrawingCanvas::Move); });
    pageKey(QKeySequence(Qt::Key_L), [this] { toolKey(DrawingCanvas::Lasso); });
    // I: the Colors panel's Eyedropper button (batch D) - one pick, then back to your tool.
    pageKey(QKeySequence(Qt::Key_I), [this] { toggleColorPick(); });
    // Shift+S: Symmetry on and off (batch H; the user's choice of 2026-11-22). Free before:
    // no shortcut, action or key handler of the app had it (Ctrl+S saves; plain S is
    // nothing; searched 2026-11-22). A text field with the keyboard keeps its capital S.
    pageKey(QKeySequence(Qt::SHIFT | Qt::Key_S), [this] { symmetryKey(); });
    for (const auto &[key, direction] : {std::pair{Qt::Key_BracketLeft, -1}, std::pair{Qt::Key_BracketRight, 1}}) {
        auto *shortcut = new QShortcut(QKeySequence(key), this);
        shortcut->setContext(Qt::WindowShortcut); // held, it repeats: the size runs on
        // In Gizmo Resize mode - the Move tool on a 3D layer, Insert - they size the 3D gizmo
        // (round 3C, the user's answer 5); everywhere else, what they did: the Brush's and the
        // Eraser's size, nothing with any other tool.
        connect(shortcut, &QShortcut::activated, this, [this, direction = direction] {
            if (!gizmoSizeKey(direction))
                stepToolSize(direction);
        });
    }
    // INSERT: Gizmo Resize mode, entered and left - only with the Move tool on a 3D layer (the
    // user's answer 5, "as in Maya"). Free before: no shortcut, action or key handler of SankoTV
    // had Insert (searched 2026-12-01); anywhere else it still does nothing.
    pageKey(QKeySequence(Qt::Key_Insert), [this] { gizmoResizeKey(); });

    // Ctrl+Left / Ctrl+Right move the current panel within its scene.
    QShortcut *movePanelLeft =
        new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Left), this);
    connect(movePanelLeft, &QShortcut::activated, this, [this] { movePanelBy(-1); });
    QShortcut *movePanelRight =
        new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Right), this);
    connect(movePanelRight, &QShortcut::activated, this, [this] { movePanelBy(1); });

    // Ctrl+D DESELECTS (clears the marching-ants selection mask).
    QShortcut *deselectShortcut =
        new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_D), this);
    connect(deselectShortcut, &QShortcut::activated, this, [this] {
        if (m_canvas)
            m_canvas->clearSelection();
    });

    // Ctrl+Shift+D duplicates the current panel (moved off Ctrl+D; the
    // Duplicate button in the panel-control column is unchanged).
    QShortcut *duplicateShortcut =
        new QShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_D), this);
    connect(duplicateShortcut, &QShortcut::activated, this, [this] { duplicatePanel(); });

    // Ctrl+I imports an image onto the current panel.
    QShortcut *importShortcut =
        new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_I), this);
    connect(importShortcut, &QShortcut::activated, this, [this] { importImageToPanel(); });

    // (Ctrl+Z / Ctrl+Y live on the Edit menu's Undo/Redo actions in MainWindow,
    // routed here via editUndo()/editRedo() — a page-level QShortcut would make
    // the sequence ambiguous and silently break both.)

    updateDuplicateButton(); // panel-action buttons disabled until a panel is selected
    restoreGhostSwitches();  // the Onion Skin and the Light Table as last left on this computer (OS-1)
}

// Layout is persisted ONLY here and on app close (aboutToQuit) — never on
// intermediate dock events, so a mid-session glitch can't be baked in.
StoryboardPage::~StoryboardPage()
{
    saveDockState();
    delete m_panelClipboard; // owned deep copy, independent of any scene
}

// --- Dock plumbing ----------------------------------------------------------

// Reapplies the pristine default layout (Layers right, Scenes + Shot Info
// tabbed below it). Used by View -> Reset Layout and as the fallback when a
// saved state is rejected.
void StoryboardPage::applyDefaultDockLayout()
{
    if (m_dockController)
        m_dockController->resetLayout();
}

// Extend the application's View menu (on the top-level MainWindow) with the
// three dock toggles. toggleViewAction() gives a checkable action that both
// tracks and controls the dock's visibility.
void StoryboardPage::installDockViewActions()
{
    QMainWindow *top = qobject_cast<QMainWindow *>(window());
    if (!top || !m_layersDock)
        return;

    QMenuBar *bar = top->menuBar();
    QMenu *viewMenu = nullptr;
    const QList<QAction *> menus = bar->actions();
    for (QAction *action : menus) {
        QString title = action->text();
        title.remove(QLatin1Char('&'));
        if (action->menu() && title == QLatin1String("View")) {
            viewMenu = action->menu();
            break;
        }
    }
    if (!viewMenu)
        viewMenu = bar->addMenu(QStringLiteral("View"));

    viewMenu->addSeparator();
    // THE VIEW'S KEYS (batch C, Photoshop's; Figma C-2): Ctrl+= and Ctrl+- zoom, Ctrl+0
    // is Fit Stage, Ctrl+1 one drawing pixel a screen pixel, Shift+R resets the turn.
    // With the pointer over the timeline the zoom keys are the timeline's: its - and +,
    // its Fit, its 100 %. On only while the page shows (showEvent), so the keys stay
    // free on the other pages.
    AnimaticTimeline *timeline = m_animatic ? m_animatic->timeline() : nullptr;
    auto overTimeline = [this, timeline] { return timeline && m_pointerOverTimeline; };
    auto canvasAct = [this, viewMenu](const QString &text, const QString &name,
                                      const QList<QKeySequence> &keys, std::function<void()> act) {
        QAction *a = viewMenu->addAction(text);
        a->setObjectName(name);
        a->setShortcuts(keys);
        connect(a, &QAction::triggered, this, std::move(act));
        m_canvasViewActs.append(a);
        return a;
    };
    canvasAct(QStringLiteral("Zoom In"), QStringLiteral("viewZoomIn"),
              {QKeySequence(Qt::CTRL | Qt::Key_Equal), QKeySequence(Qt::CTRL | Qt::Key_Plus)},
              [this, timeline, overTimeline] {
                  if (overTimeline())
                      timeline->stepZoom(1);
                  else if (m_canvas)
                      m_canvas->zoomStepBy(1.25);
              });
    canvasAct(QStringLiteral("Zoom Out"), QStringLiteral("viewZoomOut"),
              {QKeySequence(Qt::CTRL | Qt::Key_Minus)}, [this, timeline, overTimeline] {
                  if (overTimeline())
                      timeline->stepZoom(-1);
                  else if (m_canvas)
                      m_canvas->zoomStepBy(1.0 / 1.25);
              });
    // FIT (Phase 2A, the user's word): Fit Shot is the zoom bar's Fit Screen
    // - the shot fills the view, the whole canvas without a stage margin -
    // and Fit Stage shows the whole stage, margin included.
    QAction *fitShot = viewMenu->addAction(QStringLiteral("Fit Shot"));
    fitShot->setObjectName(QStringLiteral("viewFitShot"));
    connect(fitShot, &QAction::triggered, this, [this] {
        if (!m_canvas)
            return;
        m_canvas->fitToScreen();
        m_canvas->resetViewRotation();
        if (m_zoomToolbar)
            m_zoomToolbar->setRotation(0.0);
    });
    canvasAct(QStringLiteral("Fit Stage"), QStringLiteral("viewFitStage"),
              {QKeySequence(Qt::CTRL | Qt::Key_0)}, [this, timeline, overTimeline] {
                  if (overTimeline()) {
                      timeline->fitZoomToView();
                      return;
                  }
                  if (!m_canvas)
                      return;
                  m_canvas->fitStageToScreen();
                  m_canvas->resetViewRotation();
                  if (m_zoomToolbar)
                      m_zoomToolbar->setRotation(0.0);
              });
    canvasAct(QStringLiteral("Actual Pixels"), QStringLiteral("viewActualPixels"),
              {QKeySequence(Qt::CTRL | Qt::Key_1)}, [this, timeline, overTimeline] {
                  if (overTimeline())
                      timeline->zoomToActual();
                  else if (m_canvas)
                      m_canvas->zoomToActualPixels();
              });
    canvasAct(QStringLiteral("Reset Rotation"), QStringLiteral("viewResetRotation"),
              {QKeySequence(Qt::SHIFT | Qt::Key_R)}, [this] {
                  if (m_canvas)
                      m_canvas->resetViewRotation(); // the zoom bar's dial follows (viewRotationChanged)
              });
    for (QAction *a : std::as_const(m_canvasViewActs))
        a->setEnabled(isVisible());
    viewMenu->addSeparator();

    // TOOLBARS (batch C; Figma C-2): a tick for each floating toolbar, remembered, and
    // Hide All / Show All, which is Tab.
    QMenu *toolbarsMenu = viewMenu->addMenu(QStringLiteral("Toolbars"));
    toolbarsMenu->menuAction()->setObjectName(QStringLiteral("viewToolbars"));
    const struct { Toolbar bar; const char *text; const char *name; } entries[] = {
        {Toolbar::Tools, "Tools", "viewToolbarTools"},
        {Toolbar::Layers, "Layers", "viewToolbarLayers"},
        {Toolbar::Zoom, "Zoom", "viewToolbarZoom"},
        {Toolbar::SizeSliders, "Size Sliders", "viewToolbarSizeSliders"},
    };
    for (const auto &entry : entries) {
        QAction *a = toolbarsMenu->addAction(QString::fromLatin1(entry.text));
        a->setObjectName(QString::fromLatin1(entry.name));
        a->setCheckable(true);
        a->setChecked(toolbarShown(entry.bar));
        const Toolbar bar = entry.bar;
        connect(a, &QAction::triggered, this, [this, bar](bool on) { setToolbarShown(bar, on); });
        m_toolbarActs[int(entry.bar)] = a;
    }
    toolbarsMenu->addSeparator();
    // Tab is shown, not bound: it is the router's (routeToolbarsKey), which keeps a text
    // field's Tab and never lets it walk the focus.
    m_hideAllToolbarsAct = toolbarsMenu->addAction(QStringLiteral("Hide All Toolbars\tTab"));
    m_hideAllToolbarsAct->setObjectName(QStringLiteral("viewHideAllToolbars"));
    connect(m_hideAllToolbarsAct, &QAction::triggered, this,
            [this] { setToolbarsHiddenByTab(!m_toolbarsTabHidden); });

    // CAMERA MOVE ARROWS (batch C, the user's choice): off by default, remembered.
    m_cameraArrowsAct = viewMenu->addAction(QStringLiteral("Camera Move Arrows"));
    m_cameraArrowsAct->setObjectName(QStringLiteral("viewCameraMoveArrows"));
    m_cameraArrowsAct->setCheckable(true);
    m_cameraArrowsAct->setChecked(m_canvas && m_canvas->cameraMoveArrowsShown());
    connect(m_cameraArrowsAct, &QAction::triggered, this, [this](bool on) {
        if (m_canvas)
            m_canvas->setCameraMoveArrowsShown(on);
        sankoSettings().setValue(kCameraMoveArrowsKey, on);
    });
    // DRAWING OVERLAYS (the user's point 3, 2026-11-21): what a drawing tool shows of the
    // camera and the stage, an entry each - Depth Outline and Camera Frame off until ticked,
    // Margin Veil, Stage Border and Depth Note on. The ticks are the app's: remembered, the
    // same for every project. The Camera tool always shows its own frame.
    QMenu *overlaysMenu = viewMenu->addMenu(QStringLiteral("Drawing Overlays"));
    overlaysMenu->setObjectName(QStringLiteral("viewDrawingOverlays"));
    for (int i = 0; i < DrawingCanvas::DrawingOverlayCount; ++i) {
        const auto which = DrawingCanvas::DrawingOverlay(i);
        QAction *a = overlaysMenu->addAction(drawingOverlayText(which));
        a->setObjectName(drawingOverlayActionName(which));
        a->setCheckable(true);
        a->setChecked(m_canvas ? m_canvas->drawingOverlayShown(which) : DrawingCanvas::drawingOverlayDefault(which));
        connect(a, &QAction::triggered, this, [this, which](bool on) {
            if (m_canvas)
                m_canvas->setDrawingOverlayShown(which, on);
            sankoSettings().setValue(drawingOverlayKey(which), on);
        });
    }
    // THE STAGE BACKGROUND (batch E, Figma E-1; the user's answer A): the paper's colour on
    // the canvas only - the same submenu as on the canvas's right-click.
    if (m_canvas)
        m_canvas->addStageBackgroundMenu(viewMenu);
    // THE PANEL STRIP'S BACKGROUND (STRIP-1), under it - also on the strip's own right-click.
    addPanelStripBackgroundMenu(viewMenu);
    // Floating toolbars: restore the Figma default corners (Brush top-right,
    // Layers top-left, Zoom bottom-left) and clear their saved placement.
    QAction *resetToolbars =
        viewMenu->addAction(QStringLiteral("Reset Toolbar Positions"));
    connect(resetToolbars, &QAction::triggered, this,
            [] { FloatingToolWindow::resetAllManagedPlacements(); });

    // Panel Strip: the toggle both tracks and controls the dock's
    // visibility, so a closed strip is always recoverable from here.
    if (m_panelStripDock) {
        QAction *stripToggle = m_panelStripDock->toggleViewAction();
        stripToggle->setText(QStringLiteral("Panel Strip"));
        viewMenu->addAction(stripToggle);
    }
    // Library: ONE entry for the one panel; it opens at the active tool's
    // scope (the toolChanged wiring keeps the scope current anyway).
    m_brushLibViewAction = viewMenu->addAction(QStringLiteral("Library"));
    m_brushLibViewAction->setCheckable(true);
    // The tick follows the panel's visibility, both ways - wired HERE, where the action is
    // made. It used to be wired where the panel is made (createCenterColumn), which runs
    // before this queued call: the action did not exist yet, so the tick never moved
    // (batch D). The panel may already be open (restored from the last session).
    if (m_brushLibPanel) {
        m_brushLibViewAction->setChecked(m_brushLibPanel->isVisible());
        connect(m_brushLibPanel, &brushlib::BrushLibraryPanel::visibilityChanged,
                m_brushLibViewAction, &QAction::setChecked);
    }
    // Colors (batch D; D-1): the Colors panel with the Library's rules. The entry opens and
    // closes it (remembered, as the swatch); its tick follows the panel (eventFilter).
    m_colorsViewAction = viewMenu->addAction(QStringLiteral("Colors"));
    m_colorsViewAction->setObjectName(QStringLiteral("viewColors"));
    m_colorsViewAction->setCheckable(true);
    m_colorsViewAction->setChecked(m_colorsPanel && m_colorsPanel->isVisible());
    connect(m_colorsViewAction, &QAction::triggered, this, [this](bool on) { setColorsPanelShown(on); });
    connect(m_brushLibViewAction, &QAction::triggered, this, [this](bool on) {
        if (!m_brushLibPanel)
            return;
        if (on)
            m_brushLibPanel->openAtDefault();
        else
            m_brushLibPanel->setVisible(false);
    });

    // Panels submenu: per-dock toggles (reopen closed panels) plus
    // Show All / Hide All, provided by the docking controller.
    QMenu *panelsMenu = viewMenu->addMenu(QStringLiteral("Panels"));
    m_dockController->populatePanelsMenu(panelsMenu);

    // Canvas alignment grid (display-only overlay), default OFF.
    QAction *gridAction = viewMenu->addAction(QStringLiteral("Grid"));
    gridAction->setCheckable(true);
    gridAction->setChecked(false);
    connect(gridAction, &QAction::toggled, this, [this](bool on) {
        if (m_canvas)
            m_canvas->setGridEnabled(on);
    });

    // THE TWO SWITCHES (OS-1, Figma 745:757 section 3): ticked while on, each with its key
    // beside it - the page's own shortcuts, shown here and not made twice - so each can be
    // found without knowing its key or its button.
    QAction *lightTableAct = viewMenu->addAction(QStringLiteral("Light Table\tShift+L"));
    lightTableAct->setObjectName(QStringLiteral("viewLightTable"));
    lightTableAct->setCheckable(true);
    lightTableAct->setChecked(isLightTableOn());
    connect(lightTableAct, &QAction::triggered, this, [this](bool on) { setLightTableOn(on); });
    connect(this, &StoryboardPage::lightTableSwitched, lightTableAct, [lightTableAct](bool on) {
        const QSignalBlocker quiet(lightTableAct);
        lightTableAct->setChecked(on);
    });
    QAction *onionAct = viewMenu->addAction(QStringLiteral("Onion Skin\tO"));
    onionAct->setObjectName(QStringLiteral("viewOnionSkin"));
    onionAct->setCheckable(true);
    onionAct->setChecked(m_canvas && m_canvas->isOnionSkinEnabled());
    connect(onionAct, &QAction::triggered, this, [this](bool on) { setOnionSkinOn(on); });
    connect(this, &StoryboardPage::onionSkinSwitched, onionAct, [onionAct](bool on) {
        const QSignalBlocker quiet(onionAct);
        onionAct->setChecked(on);
    });

    // Layout commands: explicit save/restore plus the escape hatch that
    // wipes the persisted layout and goes back to the default. (The layout
    // also auto-saves on application close.)
    viewMenu->addSeparator();
    QAction *saveLayout = viewMenu->addAction(QStringLiteral("Save Layout"));
    connect(saveLayout, &QAction::triggered, this,
            [this] { saveDockState(); });
    QAction *restoreLayout =
        viewMenu->addAction(QStringLiteral("Restore Layout"));
    connect(restoreLayout, &QAction::triggered, this, [this] {
        if (!restoreDockState())
            applyDefaultDockLayout(); // nothing saved / rejected blob
    });
    QAction *resetLayout = viewMenu->addAction(QStringLiteral("Reset Layout"));
    connect(resetLayout, &QAction::triggered, this, [this] {
        m_dockController->clearSavedLayout();
        applyDefaultDockLayout();
        // The Panel Strip keeps its own keys and is not one of the
        // controller's panels, so the two lines above never reached it.
        resetPanelStripToDefault();
        resetTimelineToDefault(); // likewise: its own keys, not a dock
    });
    // (The old Help > "About Qt Advanced Docking System" entry left with the
    // ADS library: the docking layer is now first-party code.)
}

// Thin wrappers over the docking controller (kept so call sites and the
// save-on-exit hooks read the same as before the ADS migration). The
// controller version-checks restoreState() and reads/writes ONLY the new
// storyboard/nativeDock/* keys — the old ADS blob is never touched.
bool StoryboardPage::restoreDockState()
{
    return m_dockController && m_dockController->restoreLayout();
}

void StoryboardPage::saveDockState()
{
    if (m_dockController)
        m_dockController->saveLayout();
    savePanelStripState();
    saveTimelineState();
}

// --- Left column ----------------------------------------------------------

QWidget *StoryboardPage::createLeftColumn()
{
    QWidget *column = new QWidget;
    column->setAttribute(Qt::WA_StyledBackground, true);
    column->setMinimumWidth(160); // dock-resizable (was fixed 200)
    column->setStyleSheet(QStringLiteral("background-color: #111111;"));

    QVBoxLayout *layout = new QVBoxLayout(column);
    layout->setContentsMargins(12, 14, 12, 12);
    layout->setSpacing(10);

    // (No inner heading: the ADS dock tab already names the panel.)

    QScrollArea *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; border: none; }"));

    QWidget *container = new QWidget;
    container->setStyleSheet(QStringLiteral("background: transparent;"));
    m_sceneListLayout = new QVBoxLayout(container);
    m_sceneListLayout->setContentsMargins(0, 0, 0, 0);
    m_sceneListLayout->setSpacing(8);
    m_sceneListLayout->addStretch(1);

    scroll->setWidget(container);
    layout->addWidget(scroll, 1);

    return column;
}

void StoryboardPage::rebuildSceneList()
{
    m_sceneCards.clear();
    // Remove everything (including the trailing stretch) and rebuild.
    while (QLayoutItem *item = m_sceneListLayout->takeAt(0)) {
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }

    for (int i = 0; i < m_scenes.size(); ++i) {
        Scene *scene = m_scenes.at(i);

        QFrame *card = new QFrame;
        card->setObjectName(QStringLiteral("sceneCard"));
        card->setProperty("sceneIndex", i);
        card->setCursor(Qt::PointingHandCursor);
        card->installEventFilter(this);

        QVBoxLayout *cardLayout = new QVBoxLayout(card);
        cardLayout->setContentsMargins(10, 8, 10, 8);
        cardLayout->setSpacing(6);

        // The scene's colour (batch E, Figma E-1): a 10 x 10 swatch before "SCENE N".
        auto *head = new QHBoxLayout;
        head->setContentsMargins(0, 0, 0, 0);
        head->setSpacing(6);
        QFrame *swatch = new QFrame;
        swatch->setObjectName(QStringLiteral("sceneCardSwatch"));
        swatch->setFixedSize(10, 10);
        swatch->setStyleSheet(QStringLiteral("QFrame#sceneCardSwatch { background: %1; border: none; border-radius: 2px; }")
                                  .arg(scenecolor::colorOf(*scene, i).name()));
        head->addWidget(swatch, 0, Qt::AlignVCenter);
        QLabel *number = new QLabel(QStringLiteral("SCENE %1").arg(scene->number));
        number->setStyleSheet(SankoTheme::themed("color: %ACCENT%; font-size: 11px; font-weight: 700; border: none; background: transparent;"));
        head->addWidget(number, 1);
        cardLayout->addLayout(head);

        QLabel *location = new QLabel(scene->location);
        location->setWordWrap(true);
        location->setStyleSheet(QStringLiteral(
            "color: #ffffff; font-size: 12px; border: none; background: transparent;"));
        cardLayout->addWidget(location);
        // (Add Panel moved to the fixed control column on the panel strip.)

        m_sceneListLayout->addWidget(card);
        m_sceneCards.append(card);
    }

    m_sceneListLayout->addStretch(1);
    updateSceneCardStyles();
}

void StoryboardPage::updateSceneCardStyles()
{
    for (int i = 0; i < m_sceneCards.size(); ++i) {
        const bool selected = (i == m_currentScene);
        m_sceneCards.at(i)->setStyleSheet(
            selected
                ? SankoTheme::themed("QFrame#sceneCard { background-color: #1b1b1b;"
                                 " border: 1px solid #2a2a2a; border-left: 3px solid %ACCENT%;"
                                 " border-radius: 6px; }")
                : QStringLiteral("QFrame#sceneCard { background-color: #161616;"
                                 " border: 1px solid #2a2a2a; border-radius: 6px; }"));
    }
}

// --- Center column --------------------------------------------------------

QWidget *StoryboardPage::createCenterColumn()
{
    QWidget *column = new QWidget;
    column->setAttribute(Qt::WA_StyledBackground, true);
    // Scoped for the same reason as the page-level sheet above.
    column->setObjectName(QStringLiteral("storyboardCenterColumn"));
    column->setStyleSheet(QStringLiteral(
        "QWidget#storyboardCenterColumn { background-color: #0a0a0a; }"));

    QVBoxLayout *layout = new QVBoxLayout(column);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // Panel strip row: a FIXED control column (never scrolls), a thin divider,
    // then the horizontally-scrolling thumbnail area — the column sits OUTSIDE
    // the QScrollArea so it stays pinned at the left edge.
    // Panel Strip (Figma tokens): default height 159, #1a1a1a, horizontal,
    // 10px gap, 12 top/bottom + 10 left/right padding, items centered. The
    // strip now lives in a top/bottom QDockWidget (setupPanelStripDock) and
    // is HEIGHT-RESIZABLE: min 159 keeps thumbnails legible and the control
    // column unclipped; max 320 stops it swallowing the canvas.
    QWidget *stripBar = new QWidget;
    m_panelStripBar = stripBar;
    stripBar->setAttribute(Qt::WA_StyledBackground, true);
    stripBar->setMinimumHeight(159);
    stripBar->setMaximumHeight(320);
    // Its ground: the app's Panel Strip Background (STRIP-1), Dark #1A1A1A unless chosen.
    {
        const QColor kept(sankoSettings().value(kPanelStripBackgroundKey, QStringLiteral("#1a1a1a")).toString());
        if (kept.isValid())
            m_stripGround = kept;
    }
    stripBar->setStyleSheet(QStringLiteral("background-color: %1;").arg(m_stripGround.name()));
    QHBoxLayout *stripBarLayout = new QHBoxLayout(stripBar);
    m_stripBarLayout = stripBarLayout; // margins/spacing scale with the strip
    stripBarLayout->setContentsMargins(10, 12, 10, 12);
    stripBarLayout->setSpacing(10);

    stripBarLayout->addWidget(createPanelControls(), 0, Qt::AlignVCenter); // pinned, non-scrolling

    QScrollArea *strip = new QScrollArea;
    strip->setWidgetResizable(true);
    strip->setFrameShape(QFrame::NoFrame);
    strip->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    strip->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    strip->setStyleSheet(QStringLiteral("QScrollArea { background-color: %1; border: none; }").arg(m_stripGround.name()));

    QWidget *stripContainer = new QWidget;
    m_stripContainer = stripContainer; // background drag hit target
    stripContainer->setStyleSheet(QStringLiteral("background: transparent;"));
    m_panelStripLayout = new QHBoxLayout(stripContainer);
    m_panelStripLayout->setContentsMargins(0, 0, 0, 0);
    m_panelStripLayout->setSpacing(10);
    m_panelStripLayout->addStretch(1);

    strip->setWidget(stripContainer);
    m_panelScroll = strip; // kept so we can scroll a new panel into view
    stripBarLayout->addWidget(strip, 1); // only the thumbnails scroll

    // (The strip bar is NOT added here: setupPanelStripDock() wraps it in a
    // top/bottom QDockWidget on the storyboard dock host.)

    // Drawing area (settings panels + canvas; the tools live in a floating
    // pill toolbar layered over the canvas).
    QWidget *drawRow = new QWidget;
    QHBoxLayout *drawLayout = new QHBoxLayout(drawRow);
    drawLayout->setContentsMargins(0, 0, 0, 0);
    drawLayout->setSpacing(0);

    m_canvas = new DrawingCanvas;
    // Its menus' Custom... (Stage Background, Grid Colour, Gutter Background) open the SankoTV
    // picker (COLOUR-1).
    m_canvas->setColorPicker([this](const QColor &initial, const QString &title) {
        return SankoColorPicker::getColor(initial, this, title);
    });
    // View > Camera Move Arrows, as last chosen (batch C: off until ticked).
    m_canvas->setCameraMoveArrowsShown(sankoSettings().value(kCameraMoveArrowsKey, false).toBool());
    // View > Drawing Overlays, as last ticked (2026-11-21; each entry's own default until then).
    for (int i = 0; i < DrawingCanvas::DrawingOverlayCount; ++i) {
        const auto which = DrawingCanvas::DrawingOverlay(i);
        m_canvas->setDrawingOverlayShown(
            which, sankoSettings().value(drawingOverlayKey(which), DrawingCanvas::drawingOverlayDefault(which)).toBool());
    }
    connect(m_canvas, &DrawingCanvas::contentChanged, this, [this] {
        refreshCurrentThumb(); // debounced; also refreshes the row preview
    });
    // Undo/redo may rewrite a panel that is NOT current; refresh ITS thumb.
    connect(m_canvas, &DrawingCanvas::panelEdited, this, [this](Panel *panel) {
        if (m_animatic)
            m_animatic->refreshThumbnails(); // its clip may be in any scene
        Scene *scene = currentScene();
        if (!scene)
            return;
        const int idx = scene->panels.indexOf(panel);
        if (idx < 0 || idx >= m_panelThumbImages.size())
            return;
        m_panelThumbImages.at(idx)->setPixmap(stripThumbPixmap(panel));
    });
    connect(m_canvas, &DrawingCanvas::layersChanged, this, &StoryboardPage::rebuildLayerPanel);
    // Ctrl+click canvas pick -> select/highlight that layer's row
    // (Photoshop-style auto-select).
    connect(m_canvas, &DrawingCanvas::layerPickRequested, this,
            [this](const QString &layerId) {
                Panel *panel = currentPanel();
                if (!panel)
                    return;
                for (int i = 0; i < panel->layers.size(); ++i)
                    if (panel->layers.at(i).id == layerId) {
                        layerRowClicked(i, Qt::NoModifier);
                        return;
                    }
            });

    drawLayout->addWidget(m_canvas, 1);

    createFloatingToolbar(); // FloatingToolWindows anchored to the canvas
    createCameraPanel();     // floating over the canvas, shown with the Camera tool
    createStagePanel();      // in its place during Stage mode (batch 6c)
    createModel3DBar();      // in the Move bar's place while a 3D layer is the active one (round 3C)
    createPerspectiveModifier(); // shown with the Perspective tool
    createShapesPanel();     // floating over the canvas, shown with the Shapes tool

    // Custom-painted Canvas View Controls toolbar (zoom / flip / rotate),
    // floating over the canvas and wired to the canvas view transforms.
    // FloatingToolWindow: anchored to the canvas, owned by the page.
    m_zoomToolbar = new ZoomToolbar(m_canvas, this);
    m_zoomToolbar->setZoom(m_canvas->viewZoom());
    m_zoomToolbar->setRotation(m_canvas->viewRotation());
    connect(m_zoomToolbar, &ZoomToolbar::zoomChanged, m_canvas, &DrawingCanvas::setViewZoom);
    connect(m_zoomToolbar, &ZoomToolbar::rotationChanged, m_canvas, &DrawingCanvas::setViewRotation);
    // Fit Screen: ALWAYS centre the canvas and fit it fully (small margin),
    // clearing pan and rotation whatever the current view state is. The
    // zoom dragger syncs through viewZoomChanged below.
    connect(m_zoomToolbar, &ZoomToolbar::fitRequested, this, [this] {
        m_canvas->fitToScreen();
        m_canvas->resetViewRotation();
        m_zoomToolbar->setRotation(0.0);
    });
    // Wheel/pan zoom on the canvas syncs the zoom dragger back.
    connect(m_canvas, &DrawingCanvas::viewZoomChanged, m_zoomToolbar, &ZoomToolbar::setZoom);
    // Records intent; effective when the canvas shows. Ticked in View > Toolbars unless
    // the user took it off (batch C).
    m_zoomToolbar->setVisible(toolbarShown(Toolbar::Zoom));
    // The dial follows a turn made on the canvas: R held + drag, Shift+R (batch C).
    connect(m_canvas, &DrawingCanvas::viewRotationChanged, m_zoomToolbar, &ZoomToolbar::setRotation);

    // ---- Brush Library (Figma 245:23) --------------------------------
    // Unmanaged floating panel over the canvas; selecting a brush applies
    // its FULL parameter set as the canvas's working brush (a copy — canvas
    // edits never write back into the preset).
    m_brushLibModel = new brushlib::BrushLibraryModel(this);
    m_brushLibPanel =
        new brushlib::BrushLibraryPanel(m_brushLibModel, m_canvas, this);
    connect(m_brushLibPanel, &brushlib::BrushLibraryPanel::brushActivated,
            this, [this](const QString &id) {
                if (const brushlib::BrushPreset *p =
                        m_brushLibModel->preset(id)) {
                    // THE MIRROR: one definition, two doors. The SCOPE
                    // chooses the door (a legacy eraseMode preset forces
                    // the eraser door regardless - it cannot paint);
                    // setEraserPreset applies eraseMode to ITS COPY, so
                    // the stored preset is never mutated. Never touches
                    // the tool.
                    const bool eraseDoor =
                        (m_brushLibPanel
                         && m_brushLibPanel->toolScope()
                             == brushlib::BrushLibraryPanel::ToolScope::
                                 Eraser)
                        || p->brush().eraseMode();
                    if (eraseDoor) {
                        m_activeEraserPresetId = id;
                        m_canvas->setEraserPreset(p->brush());
                    } else {
                        m_activeBrushPresetId = id;
                        m_canvas->setPaintBrush(p->brush());
                        refreshBrushDirtyState();
                    }
                }
            });
    // The eraser preset drives the Size CTL the way paintBrushChanged
    // drives it for the brush: mirror size/opacity into the eraser's
    // per-tool state and, when the eraser is the active tool, the sliders.
    connect(m_canvas, &DrawingCanvas::eraserBrushChanged, this, [this] {
        if (m_syncEraserCtl)
            m_syncEraserCtl();
    });
    // ONE panel, scoped to the active tool: Brush -> the Brush Library,
    // Eraser -> the Eraser Library, live while the panel is open. Other
    // tools leave the scope where it was.
    connect(m_canvas, &DrawingCanvas::toolChanged, this, [this](int tool) {
        if (!m_brushLibPanel)
            return;
        if (tool == DrawingCanvas::Brush)
            m_brushLibPanel->setToolScope(
                brushlib::BrushLibraryPanel::ToolScope::Brush);
        else if (tool == DrawingCanvas::Eraser)
            m_brushLibPanel->setToolScope(
                brushlib::BrushLibraryPanel::ToolScope::Eraser);
    });

    // ---- Brush Settings studio (Figma 274:23) ------------------------
    // Double-clicking a library row opens the full-parameter editor.
    m_brushStudio = new brushlib::BrushSettingsStudio(m_brushLibModel,
                                                      m_canvas, this);
    connect(m_brushLibPanel,
            &brushlib::BrushLibraryPanel::brushSettingsRequested,
            m_brushStudio, &brushlib::BrushSettingsStudio::openForPreset);
    // Modal-style surface: while the studio is open every floating window
    // hides — the Brush Library INCLUDED — and comes back on close. The
    // suppress/restore wiring that used to live here moved INTO
    // FloatingToolWindow (the modal-surface role, declared in the studio's
    // constructor): driving it from visibilityChanged re-entered the
    // capture stack when the generic modal filter hid the studio itself —
    // the 2026-08-29 lost-bars regression. The machinery keys holder
    // actions on the transition's CAUSE, which this signal cannot know.
    // Everything the old comment promised still holds — in-memory intent
    // only (D1), the Library's persisting setVisible bypassed in both
    // directions, and the page-switch/minimize transient restore-and-
    // recapture round trip (pinned by Lifecycle (q)). Only the raise
    // stays here: stacking is page furniture, not suppression.
    connect(m_brushStudio, &brushlib::BrushSettingsStudio::visibilityChanged,
            this, [this](bool visible) {
                if (visible)
                    m_brushStudio->raise();
            });
    // Done on the preset the canvas is currently using: the canvas adopts
    // the committed version (the working copy would otherwise show stale
    // parameters under the preset's name).
    connect(m_brushStudio, &brushlib::BrushSettingsStudio::presetCommitted,
            this, [this](const QString &id) {
                if (id != m_activeBrushPresetId)
                    return;
                if (const brushlib::BrushPreset *p =
                        m_brushLibModel->preset(id)) {
                    m_canvas->setPaintBrush(p->brush());
                    refreshBrushDirtyState();
                }
            });
    // App-level stabilization (Smoothing section) applies live; the canvas
    // loads the persisted value itself at startup.
    connect(m_brushStudio,
            &brushlib::BrushSettingsStudio::stabilizationChanged, m_canvas,
            &DrawingCanvas::setStrokeStabilization);
    // Dirty-state affordance: slider/toggle edits to the working brush mark
    // the active preset's row (white dot + Reset chip). Colour never
    // counts — it is app-global, normalized out of the comparison.
    connect(m_canvas, &DrawingCanvas::paintBrushEdited, this,
            [this] { refreshBrushDirtyState(); });
    // …and the PRESET can change beneath the working copy too (phase 5
    // defect D2): Restore Default Brushes, a studio Done, an override
    // deletion, or deleting the preset all move the comparison's other
    // side. Recompute on every model change; refreshBrushDirtyState()
    // already clears the mark when the active preset no longer exists.
    connect(m_brushLibModel, &brushlib::BrushLibraryModel::changed, this,
            [this] { refreshBrushDirtyState(); });
    // Anchor: the panel derives its position from the Brush BUTTON and the
    // toolbar's rect (below a top-half toolbar, above a bottom-half one).
    m_brushLibPanel->setAnchorProvider([this]() -> QPair<QRect, QRect> {
        // The panel hangs off the button of the tool it is scoped to.
        QPushButton *anchorButton =
            m_brushLibPanel->toolScope()
                    == brushlib::BrushLibraryPanel::ToolScope::Eraser
                ? m_eraserToolButton
                : m_brushToolButton;
        if (!anchorButton || !m_floatToolbar
            || !m_floatToolbar->isVisible())
            return {QRect(), QRect()};
        const QRect button(anchorButton->mapToGlobal(QPoint(0, 0)),
                           anchorButton->size());
        return {button, m_floatToolbar->frameGeometry()};
    });
    // (Draw-to-dismiss - the first live stroke hid the Library - is the click-away rule's now:
    // any click outside the panel closes it, a stroke's press among them. See notePanelClick.)
    // (View > Library's tick follows the panel: wired in installDockViewActions, where the
    // action is made - it does not exist yet here.)
    // (The Brush Options panel is gone — its Opacity/Hardness quick controls
    // live on the Size CTL bar, which paintBrushChanged already keeps in
    // step; the pressure toggles were removed deliberately, see HANDOFF.md.)
    // Restore last-session visibility (records intent; effective with the
    // canvas, like every floating tool window) - ONE PANEL AT LAUNCH (batch D;
    // the user's answer to D-3, 2026-11-14): the Library and the Colors panel
    // share the spot under the tools bar, so when both were left open only
    // the one opened last reopens (panelToRestoreAtLaunch); each records
    // itself as it shows.
    connect(m_brushLibPanel, &brushlib::BrushLibraryPanel::visibilityChanged, this, [](bool shown) {
        if (shown)
            sankoSettings().setValue(kLastPanelKey, QStringLiteral("library"));
    });
    // One panel at a time (2026-11-20; see createFloatingToolbar): as the Library opens, the
    // Colors panel, at the same place, goes. (Connected here, where the Library exists:
    // createFloatingToolbar runs before it is made.)
    connect(m_brushLibPanel, &brushlib::BrushLibraryPanel::visibilityChanged, this, [this](bool shown) {
        if (shown)
            closeColorsPanel();
    });
    if (panelToRestoreAtLaunch() == QLatin1String("library"))
        m_brushLibPanel->openAtDefault();

    layout->addWidget(drawRow, 1);

    return column;
}

// Floating tool bars layered over the canvas: the horizontal Brush bar and
// the vertical extras bar, both FloatingToolWindows anchored to the canvas.
void StoryboardPage::createFloatingToolbar()
{
    // Shared, exclusive tool group spanning BOTH floating bars (horizontal
    // Brush bar + vertical extras bar): picking any tool unchecks the rest and
    // drives the canvas tool and per-tool options panels.
    QButtonGroup *tools = new QButtonGroup(this);
    tools->setExclusive(true);

    // Custom-painted tool button: the background carries the state (Default
    // #212121 / Hover #4C4C4C / Pressed #7C6EF6 / Active #7C6EF6), the #cccccc
    // icon never recolours. Antialiased corners.
    auto toolButton = [](const QPixmap &icon, const QString &tip, bool checkable) {
        ToolButton *b = new ToolButton(icon);
        b->setCheckable(checkable);
        b->setToolTip(tip);
        return b;
    };
    auto bindTool = [this](QPushButton *button, DrawingCanvas::Tool tool) {
        connect(button, &QPushButton::toggled, this, [this, tool](bool on) {
            if (on && m_canvas)
                m_canvas->setTool(tool);
        });
    };

    // ---- Horizontal Brush bar (Figma node 33:110) ------------------------
    // A RoundedBar FloatingToolWindow anchored to the canvas: grip drag,
    // clamping, main-window follow, and position persistence all come from
    // the base class.
    RoundedBar *brushBar =
        new RoundedBar(m_canvas, QStringLiteral("storyboard/brushBarPos"), this);
    m_floatToolbar = brushBar;
    m_floatToolbar->setObjectName(QStringLiteral("floatToolbar"));
    // Exactly the 46px Figma bar (33:110): the grab_CTL pill strip was
    // removed (2026-07), so layout rect == visual rect.
    m_floatToolbar->setFixedHeight(46);
    brushBar->enableManagedPlacement(QStringLiteral("brush"),
        FloatingToolWindow::DefaultCorner::TopRight);

    QHBoxLayout *bar = new QHBoxLayout(m_floatToolbar);
    bar->setContentsMargins(30, 8, 23,
                            8);
    bar->setSpacing(15);

    // Exact Figma icons (original SVGs) rendered at their Figma sizes; the
    // "select" glyph is the Figma dashed marquee + cursor arrow. A tooltip is the tool's name
    // and its key, nothing else (the sankotv-ui skill, section 4; the descriptions went in the
    // UI tidy-up round). The key (batch C, Figma C-2): with the bar hidden the keys are the way
    // to a tool.
    QPushButton *brushTool = toolButton(
        figIconPixmap(QStringLiteral(":/icons/brush.svg"), QSizeF(24.1, 21.18)),
        QStringLiteral("Brush (B)"), true);
    QPushButton *eraser = toolButton(
        figIconPixmap(QStringLiteral(":/icons/erase.svg"), QSizeF(17.83, 20.03)),
        QStringLiteral("Erase (E)"), true);
    QPushButton *fill = toolButton(
        figIconPixmap(QStringLiteral(":/icons/fill.svg"), QSizeF(18.67, 17.43)),
        QStringLiteral("Fill (G)"), true);
    ToolButton *selection = toolButton(selectGlyphPixmap(),
        QStringLiteral("Select (M, L)"), true);
    QPushButton *move = toolButton(
        figIconPixmap(QStringLiteral(":/icons/move.svg"), QSizeF(20.4, 20.4)),
        QStringLiteral("Move (V)"), true);
    brushTool->setChecked(true); // Brush is the default drawing tool
    brushTool->setObjectName(QStringLiteral("toolBrush"));
    eraser->setObjectName(QStringLiteral("toolEraser")); // the tool keys find them (batch C)
    fill->setObjectName(QStringLiteral("toolFill"));
    selection->setObjectName(QStringLiteral("toolSelect"));
    move->setObjectName(QStringLiteral("toolMove")); // (batch F1's check presses it)

    tools->addButton(brushTool);
    tools->addButton(eraser);
    tools->addButton(fill);
    tools->addButton(selection);
    tools->addButton(move);



    bindTool(brushTool, DrawingCanvas::Brush);
    m_brushToolButton = brushTool; // the Library anchors to THIS button
    // EVERY click of the Brush button opens the Library anchored to it
    // (previously only a re-click of the already-active button toggled it).
    // The one exception: Brush already active AND the panel already open —
    // then the click closes it, so the button reads as an open/close
    // switch. A tool SWITCH onto Brush always opens (closing the panel the
    // instant you pick the tool would be backwards). "Active before the
    // click" is captured on pressed(): by clicked() the exclusive group has
    // already re-checked the button.
    {
        auto wasBrushActive = std::make_shared<bool>(false);
        connect(brushTool, &QPushButton::pressed, this,
                [this, wasBrushActive] {
                    *wasBrushActive = m_canvas
                        && m_canvas->tool() == DrawingCanvas::Brush;
                });
        connect(brushTool, &QPushButton::clicked, this,
                [this, wasBrushActive] {
                    if (!m_brushLibPanel)
                        return;
                    if (*wasBrushActive && m_brushLibPanel->isVisible())
                        m_brushLibPanel->setVisible(false); // user intent
                    else
                        m_brushLibPanel->openAtDefault(); // open / re-anchor
                });
    }
    // The panel follows the toolbar: dragging the bar while the Library is
    // open re-anchors it live (it reads as attached to the Brush button).
    m_floatToolbar->installEventFilter(this);
    bindTool(eraser, DrawingCanvas::Eraser);
    m_eraserToolButton = eraser; // the Eraser Library anchors to THIS button
    {
        // Same press-to-toggle the Brush button has: pressing the Eraser
        // button while the Eraser is already active toggles the (eraser-
        // scoped) library; the scope itself follows toolChanged.
        auto wasEraserActive = std::make_shared<bool>(false);
        connect(eraser, &QPushButton::pressed, this,
                [this, wasEraserActive] {
                    *wasEraserActive = m_canvas
                        && m_canvas->tool() == DrawingCanvas::Eraser;
                });
        connect(eraser, &QPushButton::clicked, this,
                [this, wasEraserActive] {
                    if (!m_brushLibPanel)
                        return;
                    if (*wasEraserActive && m_brushLibPanel->isVisible())
                        m_brushLibPanel->setVisible(false); // user intent
                    else
                        m_brushLibPanel->openAtDefault(); // open / re-anchor
                });
    }
    bindTool(fill, DrawingCanvas::Fill);
    bindTool(move, DrawingCanvas::Move);

    // ONE Selection button, FOUR modes (Figma "Select shapes" 128:374):
    // Rectangle / Ellipse / Freehand / Polygon. A plain click re-activates the
    // last-chosen mode; click-and-hold or right-click opens the Selection
    // Shapes popup, and the button's icon mirrors the choice.
    auto selModeIcon = [](DrawingCanvas::Tool mode) -> QPixmap {
        switch (mode) {
        case DrawingCanvas::SelectEllipse:
            return figIconPixmap(QStringLiteral(":/icons/sel_ellipse.svg"), QSizeF(30, 30));
        case DrawingCanvas::Lasso:
            return figIconPixmap(QStringLiteral(":/icons/sel_freehand.svg"), QSizeF(30, 30));
        case DrawingCanvas::SelectPoly:
            return figIconPixmap(QStringLiteral(":/icons/sel_polygon.svg"), QSizeF(30, 30));
        default: // SelectRect: the marquee + cursor glyph (toolbar identity)
            return selectGlyphPixmap();
        }
    };
    auto pickSelectionMode = [this, selection, selModeIcon](DrawingCanvas::Tool mode) {
        m_selectionMode = mode;
        selection->setIconPixmap(selModeIcon(mode));
        selection->setChecked(true); // the exclusive group unchecks the old tool
        if (m_canvas)
            m_canvas->setTool(mode); // also covers "already checked, mode changed"
    };
    m_pickSelectionMode = pickSelectionMode; // M and L (batch C, toolKey)

    // The popup: an icon-only, 4-button flyout matching the Figma exactly
    // (container #212121 r4, pt3/pr3/pb4/pl6, gap 11; buttons 30x30 r6, hover
    // #4C4C4C, pressed #737373; Rectangle = drawn dashed marquee, the rest are
    // the exact Figma SVGs). Tooltips are the tool name only.
    RoundedPopupFrame *shapesPopup = new RoundedPopupFrame(this);
    QHBoxLayout *popupLayout = new QHBoxLayout(shapesPopup);
    popupLayout->setContentsMargins(6, 3, 3, 4);
    popupLayout->setSpacing(11);
    struct ModeDef { DrawingCanvas::Tool mode; QPixmap icon; const char *name; };
    const ModeDef popupModes[] = {
        {DrawingCanvas::SelectRect, selectRectGlyphPixmap(), "Rectangle"},
        {DrawingCanvas::SelectEllipse,
         figIconPixmap(QStringLiteral(":/icons/sel_ellipse.svg"), QSizeF(30, 30)), "Ellipse"},
        {DrawingCanvas::Lasso,
         figIconPixmap(QStringLiteral(":/icons/sel_freehand.svg"), QSizeF(30, 30)), "Freehand"},
        {DrawingCanvas::SelectPoly,
         figIconPixmap(QStringLiteral(":/icons/sel_polygon.svg"), QSizeF(30, 30)), "Polygon"},
    };
    for (const ModeDef &md : popupModes) {
        ToolButton *b = new ToolButton(md.icon);
        b->setStateColors(QColor(0x4c, 0x4c, 0x4c), QColor(0x73, 0x73, 0x73));
        b->setToolTip(QString::fromLatin1(md.name)); // tool name only, no desc
        const DrawingCanvas::Tool mode = md.mode;
        connect(b, &QPushButton::clicked, this,
                [shapesPopup, pickSelectionMode, mode] {
                    pickSelectionMode(mode);
                    shapesPopup->hide();
                });
        popupLayout->addWidget(b);
    }
    shapesPopup->adjustSize();

    // Automatic placement: keep a 4px gap to the Brush toolbar; prefer above,
    // else below; always fully inside the window and clear of other floats.
    auto showShapesPopup = [this, selection, shapesPopup] {
        shapesPopup->adjustSize();
        const int w = shapesPopup->width(), h = shapesPopup->height();
        const QRect win = window()->frameGeometry();
        const QRect barRect = m_floatToolbar->frameGeometry();
        const QRect selRect(selection->mapToGlobal(QPoint(0, 0)), selection->size());
        int x = qBound(win.left(), selRect.center().x() - w / 2, win.right() - w + 1);
        const int gap = 4;
        // frameGeometry().bottom()/top() are inclusive edges, so "below" needs
        // +1 to leave the SAME 4px empty gap that "above" does.
        const int yAbove = barRect.top() - gap - h;
        const int yBelow = barRect.bottom() + 1 + gap;
        auto clearAt = [&](int y) {
            const QRect r(x, y, w, h);
            if (!win.contains(r))
                return false;
            const QWidget *floats[] = {m_zoomToolbar,
                                       m_cameraPanel, m_stagePanel, m_shapesPanel};
            for (const QWidget *fl : floats)
                if (fl && fl->isVisible() && r.intersects(fl->frameGeometry()))
                    return false;
            // The Panel Strip occupies the band above the canvas; if opening
            // above would overlap it, fall through to "below".
            if (m_panelScroll && m_panelScroll->isVisible()) {
                const QRect strip(m_panelScroll->mapToGlobal(QPoint(0, 0)),
                                  m_panelScroll->size());
                if (r.intersects(strip))
                    return false;
            }
            return true;
        };
        int y = clearAt(yAbove) ? yAbove : (clearAt(yBelow) ? yBelow : yAbove);
        y = qBound(win.top(), y, win.bottom() - h + 1); // stay fully in-window
        shapesPopup->move(x, y);
        shapesPopup->show();
    };
    // Clicking Select opens the Shape Selection popup. `clicked` fires on
    // release — the button's click has fully completed (so it is checked, not
    // left stuck "down") BEFORE the popup grabs the mouse, keeping the active
    // state consistent.
    connect(selection, &QPushButton::clicked, this,
            [showShapesPopup] { showShapesPopup(); });
    // The Select button is active whenever a selection mode is the current
    // tool: becoming checked activates the last-chosen mode; the exclusive tool
    // group unchecks it the moment any non-selection tool is picked.
    connect(selection, &QPushButton::toggled, this, [this](bool on) {
        if (on && m_canvas)
            m_canvas->setTool(m_selectionMode);
    });

    // ---- Selection Modifier toolbar (Figma "Add Select" 146:67) ----------
    // Bottom-centre (above the Brush bar), auto-shown only while a selection
    // tool is active; NOT user-movable. Add/Remove set the combine mode; Move
    // switches to the Move tool; Select All / Inverse / Deselect act at once.
    SelModBar *selBar = new SelModBar(m_canvas, this);
    m_selModToolbar = selBar;
    // Figma 146:67 (updated): a 531x66 rgba(33,33,33,0.65) radius-8 container,
    // px17/py8, holding six 36x36 radius-6 #212121 buttons (24x24 icons) with
    // Inter Semi-Bold 9px #cccccc captions at content y=41. The column x's are
    // the exact node offsets: 0 / 91 / 182 / 276 / 369 / 462.
    selBar->setFixedSize(531, 66);

    auto modButton = [selBar](const QPixmap &icon, const QString &tip, bool checkable,
                              int x) {
        ToolButton *b = new ToolButton(icon, selBar);
        b->setFixedSize(36, 36);
        b->setCheckable(checkable);
        b->setStateColors(QColor(0x4c, 0x4c, 0x4c), QColor(0x73, 0x73, 0x73));
        // Add, Remove and Move on in the UI skill's look (round GA-c; the user's answer 6 to Figma GA-3): the
        // purple border and the accent at 28 %, as the Move bar's modes - not the solid purple they had.
        b->setSkillOnLook(checkable);
        b->setToolTip(tip);  // name only, no description
        b->move(17 + x, 8);  // px17 / py8 offset into the content area
        return b;
    };
    ToolButton *addBtn = modButton(
        selModIconPixmap(QStringLiteral(":/icons/selmod_add.svg"), QSizeF(25, 25)),
        QStringLiteral("Add"), true, 0);
    ToolButton *removeBtn = modButton(
        selModIconPixmap(QStringLiteral(":/icons/selmod_remove.svg"), QSizeF(25, 25)),
        QStringLiteral("Remove"), true, 91);
    ToolButton *moveBtn = modButton(
        selModIconPixmap(QStringLiteral(":/icons/selmod_move.svg"), QSizeF(27.5, 26.5)),
        QStringLiteral("Move"), true, 182);
    ToolButton *selectAllBtn =
        modButton(selectAllGlyphPixmap(), QStringLiteral("Select All"), false, 276);
    ToolButton *inverseBtn = modButton(
        selModIconPixmap(QStringLiteral(":/icons/selmod_inverse.svg"), QSizeF(25, 25)),
        QStringLiteral("Inverse"), false, 369);
    ToolButton *deselectBtn = modButton(
        selModIconPixmap(QStringLiteral(":/icons/selmod_deselect.svg"), QSizeF(25, 25)),
        QStringLiteral("Deselect"), false, 462);

    // Captions centred under each button (Figma: Inter Semi-Bold 9px #CCCCCC,
    // content y=41 -> 8+41 in widget coords, i.e. 5px below the 36px buttons).
    QFont capFont(QStringLiteral("Segoe UI"));
    capFont.setPixelSize(9);
    capFont.setWeight(QFont::DemiBold);
    const struct { ToolButton *btn; QString text; } captions[] = {
        {addBtn, QStringLiteral("Add")},        {removeBtn, QStringLiteral("Remove")},
        {moveBtn, QStringLiteral("Move")},      {selectAllBtn, QStringLiteral("Select All")},
        {inverseBtn, QStringLiteral("Inverse")}, {deselectBtn, QStringLiteral("Deselect")},
    };
    for (const auto &c : captions) {
        QLabel *cap = new QLabel(c.text, selBar);
        cap->setFont(capFont);
        cap->setStyleSheet(QStringLiteral("color:#cccccc;background:transparent;"));
        cap->adjustSize();
        cap->move(c.btn->x() + c.btn->width() / 2 - cap->width() / 2, 8 + 41);
    }
    // Add / Remove / Move: three mutually exclusive modes (Active = #7C6EF6
    // via the checked state; all off = Replace). Add and Remove set how a
    // freshly-drawn shape combines with the selection; Move drags ONLY the
    // selection outline (marching ants) — never the artwork pixels (the
    // Brush-bar Move TOOL is the one that transforms artwork).
    connect(addBtn, &QPushButton::clicked, this, [this, addBtn, removeBtn, moveBtn] {
        removeBtn->setChecked(false);
        moveBtn->setChecked(false);
        m_canvas->setSelectionOutlineMove(false);
        m_canvas->setSelectionOp(addBtn->isChecked() ? DrawingCanvas::SelAdd
                                                      : DrawingCanvas::SelReplace);
    });
    connect(removeBtn, &QPushButton::clicked, this, [this, addBtn, removeBtn, moveBtn] {
        addBtn->setChecked(false);
        moveBtn->setChecked(false);
        m_canvas->setSelectionOutlineMove(false);
        m_canvas->setSelectionOp(removeBtn->isChecked() ? DrawingCanvas::SelSubtract
                                                        : DrawingCanvas::SelReplace);
    });
    connect(moveBtn, &QPushButton::clicked, this, [this, addBtn, removeBtn, moveBtn] {
        addBtn->setChecked(false);
        removeBtn->setChecked(false);
        m_canvas->setSelectionOp(DrawingCanvas::SelReplace);
        m_canvas->setSelectionOutlineMove(moveBtn->isChecked());
    });
    connect(selectAllBtn, &QPushButton::clicked, this, [this] { m_canvas->selectAll(); });
    connect(inverseBtn, &QPushButton::clicked, this, [this] { m_canvas->invertSelection(); });
    connect(deselectBtn, &QPushButton::clicked, this, [this] { m_canvas->deselect(); });
    selBar->setDefaultOffsetProvider([this, selBar] {
        // Bottom-centre, 10px above the status bar (the bottom toolbar). The
        // gap is measured to the bar's real top edge, mapped into canvas
        // coordinates; if it is hidden, the canvas bottom stands in.
        int statusTop = m_canvas->height();
        if (m_bottomBar && m_bottomBar->isVisible())
            statusTop = m_canvas->mapFromGlobal(
                m_bottomBar->mapToGlobal(QPoint(0, 0))).y();
        return QPoint(qMax(6, (m_canvas->width() - selBar->width()) / 2),
                      qMax(6, statusTop - selBar->height() - 10));
    });
    // Visible only while a selection tool is active (the Select button's checked
    // state tracks exactly that). ADD is the default active mode each time the
    // bar appears; leaving the selection tools drops outline-move mode.
    connect(selection, &QPushButton::toggled, this,
            [this, addBtn, removeBtn, moveBtn](bool on) {
        if (on) {
            addBtn->setChecked(true); // Add = default selection mode
            removeBtn->setChecked(false);
            moveBtn->setChecked(false);
            if (m_canvas) {
                m_canvas->setSelectionOp(DrawingCanvas::SelAdd);
                m_canvas->setSelectionOutlineMove(false);
            }
        } else if (m_canvas) {
            m_canvas->setSelectionOutlineMove(false);
        }
        if (m_selModToolbar)
            m_selModToolbar->setVisible(on);
    });

    // ---- Move Modifier toolbar (Figma "Move" 161:39) ----------------------
    // Same behaviour rules as the Selection Modifier bar: bottom-centre, 10px
    // above the status bar, not movable, auto-shown only while the Move TOOL
    // is active (the exclusive tool group guarantees the two bars are never
    // visible together). Buttons switch the transform box's interaction mode:
    // Pivot Point / Skew / Distort / Perspective (see DrawingCanvas).
    SelModBar *moveBar = new SelModBar(m_canvas, this);
    m_moveModToolbar = moveBar;
    // rgba(33,33,33,0.65) r8, px17/py8 content; 668 wide since batch D's Flip H / V (470 with
    // the five modes; the two buttons follow at the bar's own 99 px step).
    moveBar->setFixedSize(668, 66);
    auto moveModButton = [moveBar](const QString &svg, const QString &tip, int x) {
        ToolButton *b = new ToolButton(moveModIconPixmap(svg), moveBar);
        b->setFixedSize(36, 36);
        b->setCheckable(true);
        b->setStateColors(QColor(0x4c, 0x4c, 0x4c), QColor(0x73, 0x73, 0x73));
        // ON IN THE UI SKILL'S LOOK (round GA-c; Figma GA-3 section 6, the user's word of 2026-12-05): the purple
        // border and the accent at 28 %, nothing added to the icon - the five modes on a drawing too, not the solid
        // purple they had. Off, hover and pressed as they were.
        b->setSkillOnLook(true);
        b->setToolTip(tip);  // name only, no description
        b->move(17 + x, 8);  // px17 / py8 offset into the content area
        return b;
    };
    // Exact Figma column x's within the 325-wide content frame.
    ToolButton *pivotBtn = moveModButton(
        QStringLiteral(":/icons/movemod_pivot.svg"), QStringLiteral("Pivot Point"), 7);
    ToolButton *skewBtn = moveModButton(
        QStringLiteral(":/icons/movemod_skew.svg"), QStringLiteral("Skew"), 104);
    ToolButton *distortBtn = moveModButton(
        QStringLiteral(":/icons/movemod_distort.svg"), QStringLiteral("Distort"), 195);
    ToolButton *perspBtn = moveModButton(
        QStringLiteral(":/icons/movemod_perspective.svg"),
        QStringLiteral("Perspective"), 294);
    ToolButton *warpBtn = moveModButton(
        QStringLiteral(":/icons/movemod_warp.svg"), QStringLiteral("Warp"), 393);
    // FLIP H / V (batch D; the user's D-2): their own Flip icon - the Size bar's Flip Page
    // glyph, Flip V turned 90 degrees - as exported, in buttons like the modes beside them (no
    // purple, the same hover and pressed shades). Not modes: a click flips the open box.
    auto moveFlipButton = [moveBar](const QString &svg, const QString &tip, int x) {
        ToolButton *b = new ToolButton(moveModIconPixmap(svg, QRectF(6, 6, 24, 24)), moveBar);
        b->setFixedSize(36, 36);
        b->setStateColors(QColor(0x4c, 0x4c, 0x4c), QColor(0x73, 0x73, 0x73));
        b->setToolTip(tip);
        b->move(17 + x, 8);
        return b;
    };
    ToolButton *flipHBtn = moveFlipButton(QStringLiteral(":/icons/flip_h.svg"), QStringLiteral("Flip Horizontal"), 492);
    flipHBtn->setObjectName(QStringLiteral("moveFlipH"));
    ToolButton *flipVBtn = moveFlipButton(QStringLiteral(":/icons/flip_v.svg"), QStringLiteral("Flip Vertical"), 591);
    flipVBtn->setObjectName(QStringLiteral("moveFlipV"));
    connect(flipHBtn, &QPushButton::clicked, this, [this] { editFlipHorizontal(); });
    connect(flipVBtn, &QPushButton::clicked, this, [this] { editFlipVertical(); });

    // Captions centred under each button (Inter Semi-Bold 9px #CCCCCC, y=41).
    const struct { ToolButton *btn; QString text; } moveCaps[] = {
        {pivotBtn, QStringLiteral("Pivot Point")}, {skewBtn, QStringLiteral("Skew")},
        {distortBtn, QStringLiteral("Distort")},
        {perspBtn, QStringLiteral("Perspective")},
        {warpBtn, QStringLiteral("Warp")},
        {flipHBtn, QStringLiteral("Flip H")},
        {flipVBtn, QStringLiteral("Flip V")},
    };
    QFont moveCapFont(QStringLiteral("Segoe UI"));
    moveCapFont.setPixelSize(9);
    moveCapFont.setWeight(QFont::DemiBold);
    QVector<QWidget *> moveDrawingOnly; // what an animated layer's bar hides (round GA-b): all but Pivot Point
    for (const auto &c : moveCaps) {
        QLabel *cap = new QLabel(c.text, moveBar);
        cap->setFont(moveCapFont);
        cap->setStyleSheet(QStringLiteral("color:#cccccc;background:transparent;"));
        cap->adjustSize();
        cap->move(c.btn->x() + c.btn->width() / 2 - cap->width() / 2, 8 + 41);
        if (c.btn != pivotBtn)
            moveDrawingOnly << c.btn << cap;
    }

    // One mode at a time (Active = #7C6EF6); clicking the active mode again
    // returns to the default move/scale/rotate box. Switching modes keeps the
    // live transform session — only Enter/Esc end it.
    auto wireMoveMode = [this, pivotBtn, skewBtn, distortBtn, perspBtn, warpBtn](
                            ToolButton *btn, DrawingCanvas::XformUiMode mode) {
        connect(btn, &QPushButton::clicked, this,
                [this, btn, mode, pivotBtn, skewBtn, distortBtn, perspBtn, warpBtn] {
            for (ToolButton *other : {pivotBtn, skewBtn, distortBtn, perspBtn, warpBtn})
                if (other != btn)
                    other->setChecked(false);
            m_canvas->setXformUiMode(btn->isChecked() ? mode
                                                      : DrawingCanvas::XformDefault);
        });
    };
    wireMoveMode(pivotBtn, DrawingCanvas::XformPivot);
    wireMoveMode(skewBtn, DrawingCanvas::XformSkew);
    wireMoveMode(distortBtn, DrawingCanvas::XformDistort);
    wireMoveMode(perspBtn, DrawingCanvas::XformPerspective);
    wireMoveMode(warpBtn, DrawingCanvas::XformWarp);
    // Committing a Warp drops the canvas back to the default box; mirror
    // that here so no mode button stays lit.
    connect(m_canvas, &DrawingCanvas::xformUiModeReset, this,
            [pivotBtn, skewBtn, distortBtn, perspBtn, warpBtn] {
        for (ToolButton *b : {pivotBtn, skewBtn, distortBtn, perspBtn, warpBtn})
            b->setChecked(false);
    });

    // THE MOVE BAR ON AN ANIMATED LAYER OR GROUP (round GA-b; Figma GA-2 814:757 with the user's answers 1 and 3;
    // until then the whole bar hid there - batch I-1b's note 3). Pivot Point alone: the same button and caption at
    // the same 24 px from the bar's left (so 24 px either side: 84 wide), its "on" in the UI skill's look (the
    // purple border and ground). A GROUP's bar adds the bar's divider (1 x 24 #4d4d4d, as the Camera bar's) and
    // the standard slider "Group Opacity" (SankoStandardSlider, 160 px): the group's key's opacity at the playhead,
    // live as it is dragged, one undo step per drag ("Set Group Key"), a key made there if there is none, as the
    // box does. It multiplies the folder's own Opacity (the Layers panel's slider), as the key does (GA-1's answer 6).
    m_movePivotButton = pivotBtn;
    auto *groupDivider = new QFrame(moveBar);
    groupDivider->setObjectName(QStringLiteral("moveGroupDivider"));
    groupDivider->setFixedSize(1, 24);
    groupDivider->setStyleSheet(QStringLiteral("background:#4d4d4d;border:none;"));
    groupDivider->hide();
    auto *groupOpacity = new SankoStandardSlider(QStringLiteral("Group Opacity"), SankoStandardSlider::Kind::Value,
                                                 moveBar);
    groupOpacity->setObjectName(QStringLiteral("moveGroupOpacity"));
    groupOpacity->setRange(0, 100);
    groupOpacity->setValueSuffix(QStringLiteral("%"));
    groupOpacity->setFixedWidth(SankoStandardSlider::kStandardWidth);
    groupOpacity->hide();
    m_groupOpacitySlider = groupOpacity;
    m_layoutMoveBar = [moveBar, groupDivider, groupOpacity, moveDrawingOnly](int layout) {
        for (QWidget *w : moveDrawingOnly)
            w->setVisible(layout == 0);
        // (Pivot Point is in the UI skill's look in every layout since round GA-c - moveModButton; until then in
        // layouts 1 and 2 only, the drawing's bar solid purple.)
        groupDivider->setVisible(layout == 2);
        groupOpacity->setVisible(layout == 2);
        if (layout == 0) {
            moveBar->setFixedSize(668, 66);
        } else if (layout == 1) {
            moveBar->setFixedSize(84, 66);
        } else {
            groupDivider->move(75, (66 - 24) / 2);
            groupOpacity->move(86, (66 - SankoStandardSlider::kHeight) / 2);
            moveBar->setFixedSize(86 + SankoStandardSlider::kStandardWidth + 17, 66);
        }
        moveBar->reposition(); // bottom-centre for its new width
    };
    // The group's opacity key, live while dragged; one step per drag.
    connect(groupOpacity, &SankoStandardSlider::valueChanged, this, [this](int v) {
        Panel *panel = currentPanel();
        const Layer *folder = panel ? panel->activeLayer() : nullptr;
        if (!folder || !isGroupLayer(*folder) || !folder->animate)
            return;
        shotcam::LayerPose pose = panel->layerPoseAt(*folder, motionView().at);
        pose.opacity = v / 100.0;
        const QPointF pivot = folder->keys.isEmpty() ? m_canvas->artCentreOf(*folder) : panel->pivotOnStage(*folder);
        writeLayerKeyAtPlayhead(panel, panel->activeLayerIndex, pose, pivot);
        refreshLayerCanvas();
        refreshLayerMotionUi();
    });
    auto groupOpacityBefore = std::make_shared<QVector<Layer>>();
    auto groupOpacityBeforeActive = std::make_shared<int>(0);
    auto groupOpacityStart = std::make_shared<int>(-1);
    connect(groupOpacity, &SankoStandardSlider::dragStarted, this,
            [this, groupOpacityBefore, groupOpacityBeforeActive, groupOpacityStart, groupOpacity] {
        if (Panel *p = currentPanel()) {
            m_canvas->commitQuickShape();
            *groupOpacityBefore = p->layers;
            *groupOpacityBeforeActive = p->activeLayerIndex;
            *groupOpacityStart = groupOpacity->value();
        }
    });
    connect(groupOpacity, &SankoStandardSlider::dragFinished, this,
            [this, groupOpacityBefore, groupOpacityBeforeActive, groupOpacityStart] {
        Panel *p = currentPanel();
        const int start = *groupOpacityStart;
        *groupOpacityStart = -1;
        if (!p || start < 0)
            return;
        // A step when the group's keys changed - a drag that came back to where it began may still have made a
        // key at the playhead, and that is kept as a step too (nothing changes outside the undo stack).
        const int at = p->activeLayerIndex;
        if (at < 0 || at >= p->layers.size() || at >= groupOpacityBefore->size()
            || groupOpacityBefore->at(at).keys == p->layers.at(at).keys)
            return;
        pushLayerCommand(p, *groupOpacityBefore, *groupOpacityBeforeActive, QStringLiteral("Set Group Key"));
        reportLayerMotion(QStringLiteral("Set Group Key"), p, p->activeLayerIndex);
    });
    // The slider shows the group's key's opacity at the playhead (silent: showing it writes nothing).
    m_syncGroupOpacity = [this, groupOpacity] {
        Panel *panel = currentPanel();
        const Layer *folder = panel ? panel->activeLayer() : nullptr;
        if (!folder || !isGroupLayer(*folder) || groupOpacity->isDragging())
            return;
        const int pct = qRound(qBound(0.0, panel->layerPoseAt(*folder, motionView().at).opacity, 1.0) * 100.0);
        const QSignalBlocker quiet(groupOpacity);
        groupOpacity->setValue(pct);
    };

    // (The canvas's drawing-view chip kept clear of both modifier bars - batch F1 - and the
    // I-1b note slot of every floating window. Since batch I-1b round 1 every note is said in
    // the status bar: nothing over the canvas to keep clear.)
    moveBar->setDefaultOffsetProvider([this, moveBar] {
        // Bottom-centre, 10px above the status bar — identical to the
        // Selection Modifier bar's placement rule.
        int statusTop = m_canvas->height();
        if (m_bottomBar && m_bottomBar->isVisible())
            statusTop = m_canvas->mapFromGlobal(
                m_bottomBar->mapToGlobal(QPoint(0, 0))).y();
        return QPoint(qMax(6, (m_canvas->width() - moveBar->width()) / 2),
                      qMax(6, statusTop - moveBar->height() - 10));
    });
    // Visible only while the Move tool is active; each appearance starts in
    // the default transform mode.
    connect(move, &QPushButton::toggled, this,
            [this, pivotBtn, skewBtn, distortBtn, perspBtn, warpBtn](bool on) {
        if (on) {
            for (ToolButton *b : {pivotBtn, skewBtn, distortBtn, perspBtn, warpBtn})
                b->setChecked(false);
            if (m_canvas)
                m_canvas->setXformUiMode(DrawingCanvas::XformDefault);
        }
        m_moveToolOn = on;
        refreshMoveBar(); // ...not on an animated layer with Animate on (batch I-1b)
    });

    bar->addWidget(brushTool, 0, Qt::AlignVCenter);
    bar->addWidget(eraser, 0, Qt::AlignVCenter);
    bar->addWidget(fill, 0, Qt::AlignVCenter);
    bar->addWidget(selection, 0, Qt::AlignVCenter);
    bar->addWidget(move, 0, Qt::AlignVCenter);

    // Color control (Figma node 33:87): custom-painted 30x30 rounded-6 box with
    // a 1.5px #808080 border and an inset 24x25 rounded-4 swatch that never
    // bleeds over the border (antialiased).
    ColorSwatchButton *color = new ColorSwatchButton;
    color->setObjectName(QStringLiteral("colorSwatch"));
    color->setToolTip(QStringLiteral("Color"));
    color->setSwatchColor(Qt::black);
    // Procreate-style Colors panel (ColorPanel body inside the standard
    // floating panel chrome). The swatch toggles it; every live change in the
    // panel drives the brush color and the swatch immediately.
    ColorPanel *colorBody = new ColorPanel;
    colorBody->setColor(Qt::black);
    // The panel's window paints the ground (the Library's #1E1E20, D-3): the colours are drawn
    // on it, their own #212121 ground gone - a square ground would show past the rounded
    // corners. Everything on it is unchanged.
    colorBody->setStyleSheet(QStringLiteral("background-color: transparent;"));
    // THE COLORS PANEL'S RULES (batch D; D-1, as the Library's; no pin, the Library has
    // none): no saved spot - it opens under (or over) the swatch every time, as the Library
    // under the Brush button, and follows the bar while open (anchorColorsPanel). As the
    // Library, it never covers the bar: on a canvas too short for it, it is cut to the room on
    // its side and its colours scroll (fitColorsPanel) - otherwise its frame adds nothing.
    auto *colorScroll = new QScrollArea;
    colorScroll->setObjectName(QStringLiteral("colorsScroll"));
    colorScroll->setFrameShape(QFrame::NoFrame);
    colorScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    colorScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    colorScroll->setStyleSheet(QStringLiteral("QScrollArea#colorsScroll { background: transparent; }"));
    colorScroll->viewport()->setAutoFillBackground(false);
    // The Library's 12 px bottom margin keeps the bar off the rounded corner.
    colorScroll->verticalScrollBar()->setStyleSheet(sankoScrollBarStyle(12));
    colorScroll->setWidget(colorBody);
    colorBody->setAutoFillBackground(false); // setWidget turned it on: the panel's own ground shows
    // THE BRUSH LIBRARY'S CONTAINER AND HEADER (the user's D-3, approved 2026-11-14): the
    // window above; the header 69 px, padding 24 / 20 / 24 / 16, the title alone in Inter
    // Extra Bold 22, white, a 1 px #2D2D35 divider under it - no close button (the swatch,
    // View > Colors and the hide rules open and close it). The header is the drag grip.
    auto *colorsPanel = new ColorsPanelWindow(m_canvas, this);
    colorsPanel->setObjectName(QStringLiteral("colorsPanel"));
    auto *colorsHeader = new QWidget;
    colorsHeader->setObjectName(QStringLiteral("colorsHeader"));
    colorsHeader->setAttribute(Qt::WA_StyledBackground, true);
    colorsHeader->setStyleSheet(QStringLiteral(
        "QWidget#colorsHeader { background: transparent; border-bottom: 1px solid #2d2d35; }"));
    colorsHeader->setFixedHeight(69);
    colorsHeader->setCursor(Qt::OpenHandCursor);
    auto *colorsHeaderRow = new QHBoxLayout(colorsHeader);
    colorsHeaderRow->setContentsMargins(24, 20, 24, 16);
    colorsHeaderRow->setSpacing(8);
    auto *colorsTitle = new QLabel(QStringLiteral("Colors"), colorsHeader);
    colorsTitle->setObjectName(QStringLiteral("colorsTitle"));
    QFont colorsTitleFont(QStringLiteral("Segoe UI"));
    colorsTitleFont.setPixelSize(22);
    colorsTitleFont.setWeight(QFont::ExtraBold);
    colorsTitle->setFont(colorsTitleFont);
    colorsTitle->setStyleSheet(QStringLiteral("color: white; background: transparent;"));
    colorsHeaderRow->addWidget(colorsTitle);
    colorsHeaderRow->addStretch(1);
    auto *colorsLayout = new QVBoxLayout(colorsPanel);
    colorsLayout->setContentsMargins(1, 1, 1, 1); // inside the 1 px painted border
    colorsLayout->setSpacing(0);
    colorsLayout->addWidget(colorsHeader);
    colorsLayout->addWidget(colorScroll);
    colorsPanel->setGripWidget(colorsHeader);
    colorsPanel->hide();
    m_colorsPanel = colorsPanel;
    m_colorPanelBody = colorBody;
    m_colorsScroll = colorScroll;
    m_colorSwatch = color;
    colorsPanel->setDefaultOffsetProvider([this] {
        // Under the swatch while the tools bar sits in the canvas's top half, over it in the
        // bottom half; its left edge on the swatch's (the window's clamp keeps it inside).
        const QPoint origin = m_canvas->mapToGlobal(QPoint(0, 0));
        if (!m_colorSwatch || !m_floatToolbar || !m_floatToolbar->isVisible() || !m_colorsPanel)
            return QPoint(84, 12);
        const QRect swatch(m_colorSwatch->mapToGlobal(QPoint(0, 0)), m_colorSwatch->size());
        const QRect toolbar = m_floatToolbar->frameGeometry();
        const bool toolbarOnTop = toolbar.center().y() < origin.y() + m_canvas->height() / 2;
        const int y = toolbarOnTop ? toolbar.bottom() + 1 + FloatingToolWindow::kMargin
                                   : toolbar.top() - FloatingToolWindow::kMargin - m_colorsPanel->height();
        return QPoint(swatch.left(), y) - origin;
    });
    // THE EYEDROPPER BUTTON (the user's D-3, approved 2026-11-14): beside the Color Wheel - the
    // corner right of the ring, its top-left at 194, 196 in the wheel's 228 x 228, as their
    // image places it - the user's own dropper (icons/eyedropper.svg, as exported). A child of
    // the wheel, so it shows with the Wheel (in Classic that corner is the hue strip). Three
    // states as SankoTV's other buttons - no ground, #2A2A33 on hover, #3A3A45 while pressed -
    // and the active look, SankoTV's active-tool purple, only while a pick waits (pickArmed,
    // set from colorPickArmedChanged). One pick, then back to the tool you had
    // (toggleColorPick; the I key too).
    if (QWidget *wheel = colorBody->findChild<QWidget *>(QStringLiteral("colorWheel"))) {
        auto *pick = new QToolButton(wheel);
        pick->setObjectName(QStringLiteral("colorEyedropper"));
        pick->setIcon(QIcon(QStringLiteral(":/icons/eyedropper.svg")));
        pick->setIconSize(QSize(21, 21));
        pick->setFixedSize(32, 32);
        pick->move(194, 196);
        pick->setCursor(Qt::PointingHandCursor);
        pick->setToolTip(QStringLiteral("Eyedropper (I)"));
        pick->setProperty("pickArmed", false);
        pick->setStyleSheet(QStringLiteral(
            "QToolButton#colorEyedropper { background: transparent; border: none; border-radius: 6px; padding: 0px; }"
            "QToolButton#colorEyedropper:hover { background: #2a2a33; }"
            "QToolButton#colorEyedropper:pressed { background: #3a3a45; }"
            "QToolButton#colorEyedropper[pickArmed=\"true\"] { background: #7c6ef6; }"
            "QToolButton#colorEyedropper[pickArmed=\"true\"]:pressed { background: #3a3a45; }"));
        pick->raise();
        pick->show();
        connect(pick, &QToolButton::clicked, this, [this] { toggleColorPick(); });
        connect(m_canvas, &DrawingCanvas::colorPickArmedChanged, pick, [pick](bool armed) {
            pick->setProperty("pickArmed", armed);
            pick->style()->unpolish(pick); // the property's rule takes effect
            pick->style()->polish(pick);
            pick->update();
        });
        m_colorPickButton = pick;
    }
    fitColorsPanel(); // its full size until the bar is placed; its height places it over the bar
    colorsPanel->installEventFilter(this); // View > Colors' tick follows it (eventFilter)
    connect(colorBody, &ColorPanel::colorChanged, this,
            [this, color](const QColor &chosen) {
        m_canvas->setColor(chosen);
        color->setSwatchColor(chosen);
    });
    // A pick (the eyedropper, batch D) is the brush's colour, the swatch's and the panel's -
    // and never hides the panel.
    connect(m_canvas, &DrawingCanvas::colorPicked, this, [this, color, colorBody](const QColor &picked) {
        m_canvas->setColor(picked);
        color->setSwatchColor(picked);
        colorBody->setColor(picked);
    });
    connect(color, &QPushButton::clicked, this, [this] { setColorsPanelShown(!m_colorsPanel->isVisible()); });
    bar->addWidget(color, 0, Qt::AlignVCenter);

    // SYMMETRY (batch H, 2026-11-22; Figma H-1 657:735, the user's answers of that day): a
    // switch on the tools bar, BEFORE the colour (after hand test H: "The Symmetry button sits
    // BEFORE the colour on the tools bar, not after it" - it was built after it first). Their
    // own button, "Symmetry (new)" 659:817: their icon exactly as exported (icons/symmetry.svg,
    // 34 x 28 at the design's 1.4x - the bar's buttons are 42 px there, 30 here - so 24.29 x 20
    // in the button). Switched on: the bar's active purple under it (#7C6EF6, the checked look
    // every tool has) and the icon IN ITS OWN COLOUR, white as they drew it
    // (exportedIconPixmap). Switched off: the plain ground of its neighbours, with their hover
    // and pressed looks, and the icon in their icons' light grey, #cccccc (figIconPixmap) -
    // after hand test H: "light grey when off, the same grey as its neighbours' icons, and
    // white on the purple ground when on" (it was white in both states first). Not one of the
    // tools: it stays as it is whichever tool is picked (the axis shows with the Brush and the
    // Eraser only). Shift+S switches it too (symmetryKey).
    // ITS LINES' WEIGHT (after hand test H2, 2026-11-23: "the Symmetry icon's outline is much
    // thinner than the other toolbar icons ... give the Symmetry icon the same stroke weight,
    // keeping its shape, proportions and colours"): drawn at 1.2 in the design, the icon showed
    // at 0.86 px here (its dashed axis, drawn at 1.0, at 0.71 px). The file is now the same
    // drawing with every line 1.68 in the design - 1.2 px here, the weight of Move beside it
    // and of Select, Undo and Redo (Brush, Eraser and Fill are 1.0 px) - made in Figma beside
    // their frame (670:735; theirs untouched) and exported from it. The wings' paths are theirs
    // to the digit; the size and the two colours are as before.
    ToolButton *symmetry = toolButton(
        figIconPixmap(QStringLiteral(":/icons/symmetry.svg"), QSizeF(34.0 / 1.4, 28.0 / 1.4)),
        QStringLiteral("Symmetry (Shift+S)"), true);
    symmetry->setCheckedIconPixmap(
        exportedIconPixmap(QStringLiteral(":/icons/symmetry.svg"), QSizeF(34.0 / 1.4, 28.0 / 1.4)));
    symmetry->setObjectName(QStringLiteral("toolSymmetry"));
    symmetry->setChecked(m_canvas->symmetry());
    m_symmetryButton = symmetry;
    connect(symmetry, &QPushButton::clicked, this, [this](bool on) { setSymmetryByUser(on); });
    connect(m_canvas, &DrawingCanvas::symmetryChanged, symmetry, &QPushButton::setChecked);
    // The axis moved by its grip: where it is is saved with the project, so the project has
    // a change to save (as a track's lock or mute is).
    connect(m_canvas, &DrawingCanvas::symmetryAxisEdited, this, [this] { emit documentChanged(); });
    bar->insertWidget(bar->indexOf(color), symmetry, 0, Qt::AlignVCenter); // before the colour

    // Divider.
    QLabel *divider = new QLabel;
    divider->setFixedSize(1, 20);
    divider->setStyleSheet(QStringLiteral("background-color: #4d4d4d;"));
    bar->addWidget(divider, 0, Qt::AlignVCenter);

    // Undo / redo (exact Figma SVG; redo is the undo arrow mirrored).
    QPushButton *undo = toolButton(
        figIconPixmap(QStringLiteral(":/icons/undo.svg"), QSizeF(19.2, 15.2)),
        QStringLiteral("Undo (Ctrl+Z)"), false);
    undo->setObjectName(QStringLiteral("toolbarUndo"));
    // Through the same door as Edit > Undo (undoDocument): this button used
    // to call the canvas directly, so it skipped whatever that door does
    // first - today, leaving the animatic preview.
    connect(undo, &QPushButton::clicked, this, [this] { undoDocument(); });
    bar->addWidget(undo, 0, Qt::AlignVCenter);

    QPushButton *redo = toolButton(
        figIconPixmap(QStringLiteral(":/icons/undo.svg"), QSizeF(19.2, 15.2), /*mirror*/ true),
        QStringLiteral("Redo (Ctrl+Y)"), false);
    redo->setObjectName(QStringLiteral("toolbarRedo"));
    connect(redo, &QPushButton::clicked, this, [this] { redoDocument(); });
    bar->addWidget(redo, 0, Qt::AlignVCenter);

    m_floatToolbar->adjustSize(); // fixed content -> final bar width
    // Default spot: bottom-centred, stacked just above the zoom toolbar
    // (46px tall + its 12px margin), re-derived as the canvas resizes.
    // ONE reused tooltip for the whole bar: every tooltip-bearing child
    // (tools, grip, Color, Undo, Redo) routes through eventFilter(), which
    // drives the shared SankoTipPopup — consistent below-the-bar placement.
    if (!m_toolbarTip)
        m_toolbarTip = new SankoTipPopup(this);
    const auto tipChildren = m_floatToolbar->findChildren<QWidget *>();
    for (QWidget *w : tipChildren)
        if (!w->toolTip().isEmpty())
            w->installEventFilter(this);

    brushBar->setDefaultOffsetProvider([this, brushBar] {
        return QPoint(qMax(6, (m_canvas->width() - brushBar->width()) / 2),
                      qMax(6, m_canvas->height() - brushBar->height() - 46 - 12 - 12));
    });
    brushBar->setVisible(toolbarShown(Toolbar::Tools)); // intent; effective when the canvas shows


    // ---- Floating Toolbar Layers (Figma node 173:36) ----------------------
    // 381x46 bar: grab dots, Layers / Perspective / Scenes / Camera /
    // Image Reference / Shot Info buttons (30x30, 15px gaps), a 1x20 #4d4d4d
    // divider, then Settings. Exact Figma layout: margins 20/8/18/8, gap 15.
    RoundedBar *layersBar =
        new RoundedBar(m_canvas, QStringLiteral("storyboard/layersBarPos"), this);
    m_layersToolbar = layersBar;
    m_layersToolbar->setObjectName(QStringLiteral("layersToolbar"));
    // Exactly the 46px Figma bar (173:36): the grab_CTL pill strip was
    // removed (2026-07), so layout rect == visual rect.
    m_layersToolbar->setFixedHeight(46);
    layersBar->enableManagedPlacement(QStringLiteral("layers"),
        FloatingToolWindow::DefaultCorner::TopLeft);

    QHBoxLayout *lay = new QHBoxLayout(m_layersToolbar);
    lay->setContentsMargins(29, 8, 24,
                            8);
    lay->setSpacing(15);

    // Dock toggles: checkable buttons mirroring the ADS dock visibility (the
    // docks are wired after construction — see the singleShot below).
    ToolButton *layersBtn = toolButton(
        figIconPixmap(QStringLiteral(":/icons/fig_layers.svg"), QSizeF(26, 17)),
        QStringLiteral("Layers"), true);
    ToolButton *perspective = toolButton(
        figIconPixmap(QStringLiteral(":/icons/fig_perspective.svg"), QSizeF(26, 17)),
        QStringLiteral("Perspective"), true);
    ToolButton *scenesBtn = toolButton(
        figIconPixmap(QStringLiteral(":/icons/fig_scenes.svg"), QSizeF(24, 24)),
        QStringLiteral("Scenes"), true);
    ToolButton *cameraBtn = toolButton(
        figIconPixmap(QStringLiteral(":/icons/fig_camera.svg"), QSizeF(23, 20)),
        QStringLiteral("Camera"), true);
    ToolButton *imageRefBtn = toolButton(
        figIconPixmap(QStringLiteral(":/icons/fig_imageref.svg"), QSizeF(24, 15)),
        QStringLiteral("Image Reference"),
        false);
    ToolButton *shotInfoBtn = toolButton(
        figIconPixmap(QStringLiteral(":/icons/fig_shotinfo.svg"), QSizeF(12, 20)),
        QStringLiteral("Shot Info"), true);

    lay->addWidget(layersBtn, 0, Qt::AlignVCenter);
    lay->addWidget(perspective, 0, Qt::AlignVCenter);
    lay->addWidget(scenesBtn, 0, Qt::AlignVCenter);
    lay->addWidget(cameraBtn, 0, Qt::AlignVCenter);
    lay->addWidget(imageRefBtn, 0, Qt::AlignVCenter);
    lay->addWidget(shotInfoBtn, 0, Qt::AlignVCenter);

    // Divider (1x20, #4d4d4d), then Settings.
    QFrame *layDivider = new QFrame;
    layDivider->setFixedSize(1, 20);
    layDivider->setStyleSheet(QStringLiteral("background:#4d4d4d; border:none;"));
    lay->addWidget(layDivider, 0, Qt::AlignVCenter);

    ToolButton *settingBtn = toolButton(
        figIconPixmap(QStringLiteral(":/icons/fig_setting.svg"), QSizeF(24, 24)),
        QStringLiteral("Settings"), false);
    connect(settingBtn, &QPushButton::clicked, this,
            [this] { emit settingsRequested(); });
    lay->addWidget(settingBtn, 0, Qt::AlignVCenter);

    // Perspective tool: exclusive with the other tools; shows its panel.
    tools->addButton(perspective);
    bindTool(perspective, DrawingCanvas::Perspective);
    connect(perspective, &QPushButton::toggled, this, [this](bool on) {
        if (m_perspModToolbar)
            m_perspModToolbar->setVisible(on);
        if (on && m_syncPerspective)
            m_syncPerspective();
        if (m_canvas)
            m_canvas->update(); // first-tap prompt appears/disappears
    });

    // Camera: this button OWNS the tool (the old extras bar is gone) —
    // exclusive with the other tools and driving the Camera panel.
    cameraBtn->setObjectName(QStringLiteral("toolCamera"));
    tools->addButton(cameraBtn);
    bindTool(cameraBtn, DrawingCanvas::Camera);
    connect(cameraBtn, &QPushButton::toggled, this, [this](bool on) {
        if (m_cameraPanel)
            m_cameraPanel->setVisible(on && !m_stageModeOn);
        if (on && m_syncCameraBar)
            m_syncCameraBar();
        if (m_canvas)
            m_canvas->update(); // the frame, its handles and the dim
    });

    // Dock toggles wire up once the docks exist (they are created after the
    // canvas column that hosts this bar). toggleViewAction() is the "is the
    // panel open" truth: it stays checked while a dock is open even when it
    // sits tabbed behind another panel, exactly like ADS's isClosed().
    connect(layersBtn, &QPushButton::toggled, this, [this](bool on) {
        if (m_layersDock
            && m_layersDock->toggleViewAction()->isChecked() != on)
            m_layersDock->toggleViewAction()->trigger();
    });
    connect(scenesBtn, &QPushButton::toggled, this, [this](bool on) {
        if (m_scenesDock
            && m_scenesDock->toggleViewAction()->isChecked() != on)
            m_scenesDock->toggleViewAction()->trigger();
    });
    connect(shotInfoBtn, &QPushButton::toggled, this, [this](bool on) {
        if (m_shotInfoDock
            && m_shotInfoDock->toggleViewAction()->isChecked() != on)
            m_shotInfoDock->toggleViewAction()->trigger();
    });

    // ---- The Brush Library and the Colors panel CLOSE AT A CLICK OUTSIDE THEM ----------------
    // (the user's rules, 2026-11-21; their words after hand test G - "they close as soon as I
    // click anywhere outside them in SankoTV" - were the wish, first read as a complaint).
    //  - ANY CLICK OUTSIDE the panel in SankoTV closes it: the canvas, the Layers panel, the
    //    timeline, a toolbar, any other part of the window (notePanelClick). The click still
    //    does its own job - a stroke, a layer, the timeline: nothing is taken.
    //  - THE MENU BAR (2026-11-21): a click on it closes nothing by itself; choosing View >
    //    Library or View > Colors toggles that panel, with the mouse as with the keys; choosing
    //    any other entry closes it.
    //  - INSIDE, and so never closing it: the panel itself; a menu or a dialog it opened (Import's
    //    file dialog, Rename, its menus - all made with the panel as their parent); the Studio,
    //    opened from the Library (the Library lies hidden under it meanwhile); and its OWN
    //    buttons - Brush and Eraser for the Library, the swatch for the Colors panel - which
    //    open and close it as ever, once (no close-and-reopen).
    //  - A PICK with the Eyedropper (the panel's button, I, Alt with the Brush) never closes the
    //    Colors panel.
    //  - A press on a button outside closes at the button's CLICK: let go off it, the press
    //    closes nothing (kept from 2026-11-20).
    //  - ONE PANEL AT A TIME (kept): they open at the same place by the bar, so as one opens
    //    the other goes (the Library's side where it is made, createCenterColumn; the Colors
    //    panel's in eventFilter, on its Show).
    // Before 2026-11-21 (batch D's rule) they closed on another tool from any origin, a PRESS on
    // any other button of the two bars, and the first stroke. The click-away rule holds the
    // last two. ANOTHER TOOL FROM ANY ORIGIN stays as it was, for the tool keys (B, E, V, L, G:
    // no click): any tool closes the Colors panel, and a tool that is not the Library's own
    // closes the Library. The Eraser is the Library's own (its button re-scopes the open
    // Library, no blink), so its toggle no longer closes it here; the E key still does, as
    // before (toolKey).
    // CLOSED IS CLOSED (2026-11-21; see closeColorsPanel): every one of these closes is
    // remembered as closed - the panel does not reopen at the next launch. (Until then they
    // were autoHide(): "not the user choosing hidden", and it reopened.)
    connect(tools, &QButtonGroup::buttonToggled, this, [this](QAbstractButton *b, bool checked) {
        if (!checked)
            return;
        if (b != m_brushToolButton && b != m_eraserToolButton)
            closeBrushLibrary();
        closeColorsPanel();
    });
    // Open at the last launch's end: open now (effective with the canvas, as every floating
    // window), at its anchor - unless the Library, opened after it, reopens instead (one panel
    // at launch: panelToRestoreAtLaunch).
    if (panelToRestoreAtLaunch() == QLatin1String("colors")) {
        fitColorsPanel();
        m_colorsPanel->placeAtDefault();
        m_colorsPanel->setVisible(true);
    }
    QTimer::singleShot(0, this, [this, layersBtn, scenesBtn, shotInfoBtn] {
        struct Pair { QDockWidget *dock; ToolButton *btn; };
        const Pair pairs[] = {{m_layersDock, layersBtn},
                              {m_scenesDock, scenesBtn},
                              {m_shotInfoDock, shotInfoBtn}};
        for (const Pair &pr : pairs) {
            if (!pr.dock)
                continue;
            pr.btn->setChecked(pr.dock->toggleViewAction()->isChecked());
            connect(pr.dock->toggleViewAction(), &QAction::toggled,
                    pr.btn, &QPushButton::setChecked);
        }
    });


    m_layersToolbar->adjustSize();
    // Default spot: top edge, horizontally centred over the canvas.
    layersBar->setDefaultOffsetProvider([this, layersBar] {
        return QPoint(qMax(6, (m_canvas->width() - layersBar->width()) / 2), 12);
    });
    layersBar->setVisible(toolbarShown(Toolbar::Layers)); // intent; effective when the canvas shows

    // ---- Floating Size CTL (Figma 209:42 + grab 209:53) -------------------
    // Replaces the old extras-bar brush-size slider: Brush Size, Fit Screen,
    // and Brush Opacity in one edge-snapping floating toolbar.
    SizeCtlBar *sizeBar = new SizeCtlBar(m_canvas, this);
    m_sizeCtlBar = sizeBar;
    m_sizeCtlBar->setObjectName(QStringLiteral("sizeCtlBar"));

    // Brush range 1..5000 on a LOG track (constant relative precision:
    // 1..20 keeps >=1px per integer, the top end moves ~3.9%/px). The
    // Eraser stays 1..200 linear - the tool switch below swaps both.
    auto *sizeSlider = new SizeCtlSlider(1, 5000, 25, sizeBar);
    sizeSlider->setLogarithmic(true);
    sizeSlider->setToolTip(QStringLiteral("Brush size"));
    m_sizeCtlSizeForTest = [sizeSlider] { return sizeSlider->value(); };
    m_sizeCtlUserSetSizeForTest = [sizeSlider](int v) {
        sizeSlider->setValue(v);
        if (sizeSlider->onChanged)
            sizeSlider->onChanged(v);
    };
    auto *flipButton = new QPushButton(sizeBar);
    flipButton->setFocusPolicy(Qt::NoFocus);
    flipButton->setCursor(Qt::PointingHandCursor);
    // Exact Figma 209:42 / 213:75: 30x30 button, radius 6, 21.6x17.55 vector.
    flipButton->setFixedSize(30, 30);
    flipButton->setCheckable(true); // Flip is a toggle with an active state
    flipButton->setChecked(m_canvas->viewFlipH());
    // The icon fills the button with a 2px margin: 26px-wide art (aspect
    // 21.6:17.55 kept -> 26x21.13) centred in figIconPixmap's 30x30 box,
    // and the box drawn 1:1 (iconSize 30) so nothing rescales the glyph.
    flipButton->setIcon(QIcon(figIconPixmap(
        QStringLiteral(":/icons/flip.svg"), QSizeF(26.0, 21.13))));
    flipButton->setIconSize(QSize(30, 30));
    flipButton->setToolTip(QStringLiteral("Flip"));
    flipButton->setStyleSheet(SankoTheme::themed("QPushButton { background:transparent; border:none; border-radius:6px; }"
        "QPushButton:hover { background:#2e2e2e; }"
        "QPushButton:checked { background:%PURPLE%; }"));
    auto *opacitySlider = new SizeCtlSlider(5, 100, 100, sizeBar);
    opacitySlider->setToolTip(QStringLiteral("Brush opacity"));
    m_sizeCtlOpacityForTest = [opacitySlider] {
        return opacitySlider->value();
    };
    m_sizeCtlUserSetOpacityForTest = [opacitySlider](int v) {
        opacitySlider->setValue(v);
        if (opacitySlider->onChanged)
            opacitySlider->onChanged(v);
    };

    // Exact Figma column (209:42 metadata, rotated-frame origins decoded):
    // size slider at (10.5, 25), Flip 30x30 at (8, 276), opacity slider at
    // (10.5, 337); shifted by the bar's x when the grab sits on the left
    // (right-edge layout). (A third Hardness slider briefly lived here with
    // all three compressed to 150px; reverted — it read as two size sliders
    // and broke the design. Hardness is edited in the Studio; its per-tool
    // PERSISTENCE below is deliberately kept.)
    // The y positions and the slider height come from the bar's CURRENT
    // column: the Figma numbers above whenever the canvas can hold the full
    // 574 px, a shortened column when it cannot (SizeCtlBar::columnFor).
    auto placeSizeCtl = [sizeBar, sizeSlider, flipButton, opacitySlider] {
        const int bx = sizeBar->barX();
        const SizeCtlBar::Column &c = sizeBar->column();
        sizeSlider->setFixedSize(25, c.sliderH);
        opacitySlider->setFixedSize(25, c.sliderH);
        sizeSlider->move(bx + 10, c.sizeY);
        flipButton->move(bx + 8, c.flipY);
        opacitySlider->move(bx + 10, c.opacityY);
    };
    placeSizeCtl();
    sizeBar->onSideChanged = placeSizeCtl;

    // Numeric value + preset pill (Figma 213:94 / 213:99). One shared pill
    // floats next to whichever Size CTL slider is being adjusted; it auto-
    // hides 1s after the last change (kept alive while the cursor is over it
    // so the +/- button stays clickable).
    PresetPill *pill = new PresetPill(this);
    pill->setObjectName(QStringLiteral("sizeCtlPresetPill"));
    QTimer *pillHide = new QTimer(pill);
    pillHide->setSingleShot(true);
    pillHide->setInterval(1000);
    connect(pillHide, &QTimer::timeout, pill, &QWidget::hide);

    // Per-tool state: Brush and Eraser each keep their own size, opacity and
    // preset ticks — all persisted per tool and restored on launch. The
    // sliders display/edit whichever of the two is active.
    auto *tc = new SizeCtlToolState;
    connect(pill, &QObject::destroyed, [tc] { delete tc; });
    auto parseTicks = [](const QString &raw) {
        QVector<int> vals;
        const QStringList parts =
            raw.split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (const QString &part : parts) {
            bool ok = false;
            const int v = part.trimmed().toInt(&ok);
            if (ok)
                vals.append(v);
        }
        return vals;
    };
    {
        const QSettings st = sankoSettings();
        auto load = [&](SizeCtlTool &t, const QString &base, int maxSize) {
            t.size = qBound(1, st.value(base + QStringLiteral("size"),
                                        t.size).toInt(), maxSize);
            // MULTIPLIER migration (2026-08-29): the old "opacity" key
            // stored an ABSOLUTE percent that overwrote the preset; the
            // bar now stores a multiplier under a NEW key, defaulting to
            // 100 ("full preset strength"). Old absolute values cannot be
            // faithfully converted (they never recorded which preset they
            // overwrote), so they are reset - the only honest reading of
            // the old intent under the new meaning. Low-risk BY
            // CONSTRUCTION: at 100 the product is the preset byte for
            // byte. The stale key is removed below, next to the retired
            // eraser hardness, so no future reader resurrects it.
            t.opacity = qBound(
                5, st.value(base + QStringLiteral("opacityMult"), 100)
                       .toInt(), 100);
            t.sizeTicks = parseTicks(
                st.value(base + QStringLiteral("sizeTicks")).toString());
            t.opacityTicks = parseTicks(
                st.value(base + QStringLiteral("opacityTicks")).toString());
            t.hardness = qBound(0, st.value(base + QStringLiteral("hardness"),
                                            t.hardness).toInt(), 100);
            t.hardnessTicks = parseTicks(
                st.value(base + QStringLiteral("hardnessTicks")).toString());
        };
        load(tc->brush, QStringLiteral("storyboard/toolCtl/brush/"), 5000);
        load(tc->eraser, QStringLiteral("storyboard/toolCtl/eraser/"), 5000);
        // RETIRED, not migrated: the eraser's per-tool hardness persisted
        // for months and was applied by NOTHING (the classic eraser had no
        // hardness). Now that the engine eraser HAS hardness (from its
        // preset, default 1.0), honouring the stale stored knob would
        // soften erasing based on a value the user never saw act. The keys
        // are actively removed so no future reader resurrects them.
        {
            QSettings st = sankoSettings();
            st.remove(QStringLiteral("storyboard/toolCtl/eraser/hardness"));
            st.remove(
                QStringLiteral("storyboard/toolCtl/eraser/hardnessTicks"));
            // The pre-multiplier ABSOLUTE opacity keys (see the migration
            // note in load above).
            st.remove(QStringLiteral("storyboard/toolCtl/brush/opacity"));
            st.remove(QStringLiteral("storyboard/toolCtl/eraser/opacity"));
        }
    }
    auto saveToolCtl = [tc] {
        QSettings st = sankoSettings();
        auto join = [](const QVector<int> &ticks) {
            QStringList parts;
            for (int v : ticks)
                parts << QString::number(v);
            return parts.join(QLatin1Char(','));
        };
        auto save = [&](const SizeCtlTool &t, const QString &base) {
            st.setValue(base + QStringLiteral("size"), t.size);
            st.setValue(base + QStringLiteral("opacityMult"), t.opacity);
            st.setValue(base + QStringLiteral("sizeTicks"),
                        join(t.sizeTicks));
            st.setValue(base + QStringLiteral("opacityTicks"),
                        join(t.opacityTicks));
            st.setValue(base + QStringLiteral("hardness"), t.hardness);
            st.setValue(base + QStringLiteral("hardnessTicks"),
                        join(t.hardnessTicks));
        };
        save(tc->brush, QStringLiteral("storyboard/toolCtl/brush/"));
        save(tc->eraser, QStringLiteral("storyboard/toolCtl/eraser/"));
    };
    // DISPLAY-SIZE LAYER: the brush whose width ratio labels a tool. It is
    // the tool's working brush with the bar's opacity MULTIPLIER divided
    // back out, so the label does not move when the opacity slider does
    // (the ratio is measured at the preset's own opacity).
    auto ratioBrush = [this, tc](bool eraser) {
        ::Brush b = eraser ? m_canvas->eraserBrush() : m_canvas->paintBrush();
        const int mult = eraser ? tc->eraser.opacity : tc->brush.opacity;
        // The division leaves float noise, which would be a DIFFERENT key
        // from the one the library row's worker already measured (a second
        // measurement, on this thread). Rounding to 1e-9 returns the short
        // decimal a recipe was written with; and when the result is the
        // active preset's own opacity, that value is used exactly.
        if (mult > 0 && mult < 100)
            b.setOpacity(qBound(
                0.0, qRound64(b.opacity() * 100.0 / mult * 1e9) / 1e9, 1.0));
        if (m_brushLibModel) {
            if (const brushlib::BrushPreset *p = m_brushLibModel->preset(
                    eraser ? m_activeEraserPresetId : m_activeBrushPresetId))
                if (qAbs(p->brush().opacity() - b.opacity()) < 1e-6)
                    b.setOpacity(p->brush().opacity());
        }
        return b;
    };
    auto displayedSize = [tc, ratioBrush](bool eraser) {
        return brushlib::BrushWidthRatio::displaySize(
            ratioBrush(eraser), eraser ? tc->eraser.size : tc->brush.size);
    };
    // Restore: canvas gets BOTH tools' stored values (its brush and eraser
    // state are independent members); the sliders start on the Brush.
    // The stored sizes are ENGINE sizes (unchanged key, unchanged meaning):
    // what the user had set draws exactly as before; only the number shown
    // for it is now the visible width.
    m_canvas->setBrushToolSize(tc->brush.size);
    m_canvas->setBrushSize(tc->brush.size);
    m_canvas->setBrushOpacity(tc->brush.opacity);
    m_canvas->setBrushHardness(tc->brush.hardness); // persisted hardness
    m_canvas->setEraserSize(tc->eraser.size);       // restores with no bar
    m_canvas->setEraserOpacity(tc->eraser.opacity); // slider (Studio edits)
    // CONTEXTUAL CURSORS (batch G): the Brush's and the Eraser's circle is the size of the
    // number this bar shows - the visible width - for the tool it shows it for.
    sizeSlider->onShown = [this, tc](int v) { m_canvas->setShownToolSize(tc->eraserMode, v); };
    sizeSlider->setValue(displayedSize(false));
    opacitySlider->setValue(tc->brush.opacity);
    sizeSlider->setPresets(tc->brush.sizeTicks);
    opacitySlider->setPresets(tc->brush.opacityTicks);

    // Park the pill on the canvas-facing side of the bar, centred on the
    // slider handle for the current value.
    auto positionPill = [sizeBar, pill](SizeCtlSlider *s) {
        const int handleY = int(s->yForValue(s->value()));
        const int gy = s->mapToGlobal(QPoint(0, handleY)).y();
        const int barLeft = sizeBar->mapToGlobal(QPoint(0, 0)).x();
        const int bx = sizeBar->barX();
        const int px = sizeBar->side() == 0
            ? barLeft + bx + SizeCtlBar::kBarW + 6      // left edge: pill right
            : barLeft + bx - pill->width() - 6;         // right edge: pill left
        pill->move(px, gy - pill->height() / 2);
    };
    auto showPillFor = [pill, pillHide, positionPill](SizeCtlSlider *s) {
        pill->active = s;
        pill->setValue(s->value());
        pill->setHasPreset(s->hasPreset(s->value()));
        positionPill(s);
        pillHide->stop();
        pill->show();
        pill->raise();
    };
    auto refreshPill = [pill, positionPill](SizeCtlSlider *s, int v) {
        if (pill->active != s || !pill->isVisible())
            return;
        pill->setValue(v);
        pill->setHasPreset(s->hasPreset(v));
        positionPill(s);
    };

    sizeSlider->onAdjustBegin = [showPillFor, sizeSlider] {
        showPillFor(sizeSlider);
    };
    // Persist on release (not per move: no per-drag settings churn).
    sizeSlider->onAdjustEnd = [pillHide, saveToolCtl] {
        pillHide->start();
        saveToolCtl();
    };
    // Size drives whichever of Brush / Eraser is active, into that tool's
    // own stored state.
    // `v` is the DISPLAY number (the visible width, and what a tick
    // stores); the engine gets v / ratio. The pill shows v.
    sizeSlider->onChanged =
        [this, tc, refreshPill, sizeSlider, ratioBrush](int v) {
        const int engine = brushlib::BrushWidthRatio::engineSize(
            ratioBrush(tc->eraserMode), v, tc->active().presetEngineSize);
        if (tc->eraserMode) {
            m_canvas->setEraserSize(engine);
        } else {
            m_canvas->setBrushToolSize(engine);
            // The classic Line width follows too (clamped to 1-20 inside);
            // a line has no tip, so its width IS the number shown.
            m_canvas->setBrushSize(v);
        }
        tc->active().size = engine;
        refreshPill(sizeSlider, v);
    };
    // [ AND ] (batch C): a Photoshop step along the same path a drag of the slider takes -
    // the engine size, the pill showing the number (beside the bar while the bar shows),
    // the size remembered as at a release.
    m_stepToolSize = [this, sizeBar, sizeSlider, showPillFor, pillHide, saveToolCtl](int direction) {
        if (!m_canvas
            || (m_canvas->tool() != DrawingCanvas::Brush && m_canvas->tool() != DrawingCanvas::Eraser))
            return false;
        const int v = qBound(sizeSlider->minimum(), bracketSizeStep(sizeSlider->value(), direction),
                             sizeSlider->maximum());
        if (v == sizeSlider->value())
            return false;
        if (sizeBar->isVisible())
            showPillFor(sizeSlider);
        sizeSlider->setValue(v);
        if (sizeSlider->onChanged)
            sizeSlider->onChanged(v);
        pillHide->start();
        saveToolCtl();
        return true;
    };

    opacitySlider->onAdjustBegin = [showPillFor, opacitySlider] {
        showPillFor(opacitySlider);
    };
    opacitySlider->onAdjustEnd = [pillHide, saveToolCtl] {
        pillHide->start();
        saveToolCtl();
    };
    // Opacity drives the active tool's engine live.
    opacitySlider->onChanged =
        [this, tc, refreshPill, opacitySlider](int v) {
        if (tc->eraserMode)
            m_canvas->setEraserOpacity(v);
        else
            m_canvas->setBrushOpacity(v);
        tc->active().opacity = v;
        refreshPill(opacitySlider, v);
    };

    // Preset button: "+" saves the current value as a tick, "-" removes the
    // tick the current value sits on. Ticks belong to the ACTIVE tool and
    // persist per tool per slider.
    pill->onPresetToggle = [pill, pillHide, tc, sizeSlider, saveToolCtl] {
        SizeCtlSlider *s = pill->active;
        if (!s)
            return;
        const int v = s->value();
        if (s->hasPreset(v))
            s->removePreset(v);
        else
            s->addPreset(v);
        pill->setHasPreset(s->hasPreset(v));
        (s == sizeSlider ? tc->active().sizeTicks
                         : tc->active().opacityTicks) = s->presets();
        saveToolCtl();
        pillHide->start(); // linger briefly after the tap
    };
    // Hovering the pill keeps it open so the button is reachable.
    pill->onHoverChange = [pillHide](bool over) {
        if (over)
            pillHide->stop();
        else
            pillHide->start();
    };

    connect(flipButton, &QPushButton::toggled, this,
            [this] { m_canvas->toggleFlipH(); });
    // Switching between Brush and Eraser swaps the sliders to that tool's
    // stored size/opacity and preset ticks (the canvas keeps both tools'
    // engine values in independent members — nothing to push back). Other
    // tools leave the sliders idle on the last brush-like state.
    // A library preset updates the Brush slot's SIZE and hardness in the
    // per-tool cache and the visible size slider (silently — no engine
    // writeback loop). Opacity stays put: the bar is a multiplier now.
    connect(m_canvas, &DrawingCanvas::paintBrushChanged, this,
            [this, tc, sizeSlider, opacitySlider, displayedSize] {
        const ::Brush &b = m_canvas->paintBrush();
        // PRE-EXISTING display lie, fixed with the 5000 cap: this clamp was
        // 200 while the studio could already set 2048, so the bar showed
        // 200 whenever a large library brush was active. The mirror now
        // spans the engine's whole range.
        tc->brush.size = qBound(1, b.size(), 5000);
        tc->brush.presetEngineSize = tc->brush.size;
        // MULTIPLIER semantics (2026-08-29): the bar's opacity is "how
        // much of the preset's own ceiling", so a preset selection does
        // NOT rewrite it - the user's multiplier survives and the canvas
        // applies base x multiplier. Selecting HB Pencil (base 0.55)
        // reads 100% here while the engine holds 0.55; dragging to 50%
        // paints at 0.275 - deliberately COMPOUNDING, see HANDOFF.
        // Hardness has no bar slider (see placeSizeCtl); the mirror still
        // updates so the persisted per-tool hardness follows selections.
        tc->brush.hardness = qBound(0, qRound(b.hardness() * 100.0), 100);
        // The ENGINE keeps the preset's own size (silent mirror, as ever);
        // the bar shows that size's visible width.
        if (!tc->eraserMode)
            sizeSlider->setValue(displayedSize(false));
    });
    connect(m_canvas, &DrawingCanvas::toolChanged, this,
            [tc, sizeSlider, opacitySlider, pill, pillHide,
             displayedSize](int tool) {
        if (tool != DrawingCanvas::Brush && tool != DrawingCanvas::Eraser)
            return;
        tc->eraserMode = tool == DrawingCanvas::Eraser;
        const SizeCtlTool &t = tc->active();
        // Both tools run 1..5000 on the log track since the erase
        // composite pass made the Eraser an engine brush - erasing across
        // a 4K canvas at 200 px was the same misery painting at 200 was.
        sizeSlider->setRange(1, 5000);
        sizeSlider->setLogarithmic(true);
        // silent: no engine writeback
        sizeSlider->setValue(displayedSize(tc->eraserMode));
        opacitySlider->setValue(t.opacity);
        sizeSlider->setPresets(t.sizeTicks);
        opacitySlider->setPresets(t.opacityTicks);
        sizeSlider->setToolTip(tc->eraserMode
            ? QStringLiteral("Eraser size") : QStringLiteral("Brush size"));
        opacitySlider->setToolTip(tc->eraserMode
            ? QStringLiteral("Eraser opacity")
            : QStringLiteral("Brush opacity"));
        pillHide->stop();
        pill->hide(); // a stale pill must never show the old tool's value
    });


    // Size CTL <- ERASER preset mirror: the library's eraser selection
    // lands in the per-tool state and, when the Eraser is active, on the
    // sliders - the same shape as the paintBrushChanged mirror above.
    m_syncEraserCtl = [this, tc, sizeSlider, displayedSize] {
        const ::Brush &e = m_canvas->eraserBrush();
        tc->eraser.size = qBound(1, e.size(), 5000);
        tc->eraser.presetEngineSize = tc->eraser.size;
        // Opacity deliberately NOT mirrored: the bar holds the user's
        // multiplier under the 2026-08-29 semantics (see the brush mirror
        // above); the eraser preset's opacity is the BASE the canvas
        // multiplies underneath.
        if (tc->eraserMode)
            sizeSlider->setValue(displayedSize(true));
    };

    sizeBar->setVisible(toolbarShown(Toolbar::SizeSliders)); // intent; effective when the canvas shows
}

// Floating overlay panel over the canvas, styled after the dock headers:
// dark title bar with ONLY a Close button, draggable by that title bar.
QWidget *StoryboardPage::createFloatingPanel(const QString &title, QWidget *body)
{
    // FloatingToolWindow anchored to the canvas: header drag, clamping,
    // main-window follow, and position persistence come from the base class.
    // (The old QGraphicsDropShadowEffect is gone: a top-level window has no
    // room outside its rect, so the shadow would be clipped invisible.)
    FloatingToolWindow *panel = new FloatingToolWindow(
        m_canvas, QStringLiteral("storyboard/panelPos/") + title, this);
    panel->setObjectName(QStringLiteral("floatPanel"));
    panel->setAttribute(Qt::WA_StyledBackground, true);
    panel->setStyleSheet(QStringLiteral(
        "QWidget#floatPanel { background-color: #111111; border: 1px solid #2a2a2a; }"));

    QVBoxLayout *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(1, 1, 1, 1); // inside the 1px border
    layout->setSpacing(0);

    QWidget *header = new QWidget;
    header->setObjectName(QStringLiteral("floatPanelHeader"));
    header->setAttribute(Qt::WA_StyledBackground, true);
    header->setFixedHeight(26);
    header->setCursor(Qt::OpenHandCursor);
    header->setStyleSheet(QStringLiteral(
        "QWidget#floatPanelHeader { background-color: #161616; border-bottom: 1px solid #2a2a2a; }"));
    QHBoxLayout *headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(8, 0, 4, 0);
    headerLayout->setSpacing(4);
    QLabel *titleLabel = new QLabel(title);
    titleLabel->setStyleSheet(QStringLiteral(
        "color: #cccccc; font-size: 11px; border: none; background: transparent;"));
    headerLayout->addWidget(titleLabel);
    headerLayout->addStretch(1);
    QToolButton *closeButton = new QToolButton;
    closeButton->setText(QString::fromUtf8("\xE2\x9C\x95")); // ✕
    closeButton->setCursor(Qt::PointingHandCursor);
    closeButton->setToolTip(QStringLiteral("Close"));
    // 8.25pt = 11px at 96 dpi: a tool button's font in points (the Windows 11
    // style's hover sizing reads the point size - see PresetPill).
    closeButton->setStyleSheet(SankoTheme::themed("QToolButton { background: transparent; color: #999999; border: none;"
        " font-size: 8.25pt; padding: 2px 6px; }"
        "QToolButton:hover { background: #262626; color: %ACCENT%; }"));
    connect(closeButton, &QToolButton::clicked, panel, &QWidget::hide);
    headerLayout->addWidget(closeButton);

    layout->addWidget(header);
    layout->addWidget(body);

    // Drag by the header: its unhandled mouse events (title label included)
    // propagate to the panel, whose gripRect() covers the header; the Close
    // button consumes its own clicks first. Default spot: right of the pill.
    panel->setGripWidget(header);
    panel->setDefaultOffsetProvider([] { return QPoint(84, 12); });
    return panel;
}

// Narrow settings column between the toolbar and the canvas; visible only
// while the Brush tool is active. Initial values mirror DrawingCanvas's
// brush defaults (size 25, opacity 100%, hardness 80%, P->size on).
// Floating overlay shown only while the Camera tool is active. Hosts the
// display-only viewport overlay toggles.
// Perspective Modifier toolbar (Figma 180:121): a 578x92 rgba(33,33,33,0.65)
// radius-8 bar holding the Density / Opacity / Thickness sliders (exact node
// offsets, 1x23 #4d4d4d dividers), the full-width Hue Colors spectrum slider,
// and the Support Drawing snap toggle. Opacity and Hue edit the SELECTED
// vanishing point (each VP keeps independent colour/opacity); Density and
// Thickness are shared. Bottom-centre, 10px above the status bar, like the
// Selection / Move Modifier bars.
QWidget *StoryboardPage::createPerspectiveModifier()
{
    PerspectiveTool *persp = m_canvas->perspective();
    PerspModBar *bar = new PerspModBar(m_canvas, this); // solid #212121 body
    m_perspModToolbar = bar;
    bar->setFixedSize(578, 92);

    PerspSlider *density = new PerspSlider(QStringLiteral("Density"), 2, 40,
                                           PerspSlider::Value, bar);
    density->setFixedSize(160, 25);
    density->move(10, 29);
    PerspSlider *opacity = new PerspSlider(QStringLiteral("Opacity"), 5, 100,
                                           PerspSlider::Value, bar);
    opacity->setFixedSize(160, 25);
    opacity->move(209, 29);
    PerspSlider *thickness = new PerspSlider(QStringLiteral("Thickness"), 1, 6,
                                             PerspSlider::Value, bar);
    thickness->setFixedSize(160, 25);
    thickness->move(408, 29);
    PerspSlider *hue = new PerspSlider(QString(), 0, 359, // track-only
                                       PerspSlider::Hue, bar);
    hue->setFixedSize(558, 12);
    hue->move(10, 67);

    for (int x : {189, 388}) {
        QFrame *divider = new QFrame(bar);
        divider->setStyleSheet(QStringLiteral("background:#4d4d4d;border:none;"));
        divider->setFixedSize(1, 23);
        divider->move(x, 30);
    }

    QFont toggleFont(QStringLiteral("Segoe UI"));
    toggleFont.setPixelSize(8);
    toggleFont.setWeight(QFont::DemiBold);
    QLabel *guidesLabel = new QLabel(QStringLiteral("Show Guides"), bar);
    guidesLabel->setFont(toggleFont);
    guidesLabel->setStyleSheet(
        QStringLiteral("color:#cccccc;background:transparent;"));
    guidesLabel->setFixedSize(54, 11);
    guidesLabel->move(332, 10);
    PerspToggle *guides = new PerspToggle(bar);
    guides->move(392, 11);

    QLabel *supportLabel = new QLabel(QStringLiteral("Support Drawing"), bar);
    supportLabel->setFont(toggleFont);
    supportLabel->setStyleSheet(
        QStringLiteral("color:#cccccc;background:transparent;"));
    supportLabel->setFixedSize(67, 11);
    supportLabel->move(468, 10);
    PerspToggle *support = new PerspToggle(bar);
    support->move(540, 11);

    // Undo/redo: every slider drag or toggle click is ONE command on the
    // shared app stack (snapshot at gesture start, push at gesture end).
    auto wireUndo = [this](PerspSlider *slider, const QString &text) {
        slider->onBegin = [this] { m_canvas->beginPerspectiveEdit(); };
        slider->onEnd = [this, text] { m_canvas->endPerspectiveEdit(text); };
    };
    wireUndo(density, QStringLiteral("Guide Density"));
    wireUndo(opacity, QStringLiteral("Guide Opacity"));
    wireUndo(thickness, QStringLiteral("Guide Thickness"));
    wireUndo(hue, QStringLiteral("Guide Color"));

    density->onChanged = [this, persp](int v) {
        persp->setDensity(v);
        m_canvas->update();
    };
    opacity->onChanged = [this, persp](int v) {
        persp->setOpacityAll(v / 100.0); // shared across every VP
        m_canvas->update();
    };
    thickness->onChanged = [this, persp](int v) {
        persp->setThickness(v);
        m_canvas->update();
    };
    hue->onChanged = [this, persp](int v) {
        persp->setSelectedColor(QColor::fromHsv(v, 255, 255)); // per-VP
        m_canvas->update();
    };
    support->onToggled = [this, persp](bool on) {
        m_canvas->beginPerspectiveEdit();
        persp->setSnapEnabled(on);
        m_canvas->endPerspectiveEdit(QStringLiteral("Support Drawing"));
    };
    guides->onToggled = [this, persp](bool on) {
        m_canvas->beginPerspectiveEdit();
        persp->setGuidesVisible(on);
        m_canvas->endPerspectiveEdit(QStringLiteral("Show Guides"));
        m_canvas->update();
    };

    // Toolbar <- model refresh: tool activation, VP create/select (canvas
    // signal), and project load all re-sync the sliders to the selected VP.
    m_syncPerspective = [persp, density, opacity, thickness, hue, support,
                         guides] {
        density->setValue(persp->density());
        opacity->setValue(qRound(persp->selectedOpacity() * 100.0));
        thickness->setValue(qRound(persp->thickness()));
        const int h = persp->selectedColor().hsvHue();
        hue->setValue(h < 0 ? 0 : h);
        support->setOn(persp->snapEnabled());
        guides->setOn(persp->guidesVisible());
    };
    m_syncPerspective();
    connect(m_canvas, &DrawingCanvas::perspectiveEdited, this, [this] {
        if (m_syncPerspective)
            m_syncPerspective();
    });

    bar->setDefaultOffsetProvider([this, bar] {
        int statusTop = m_canvas->height();
        if (m_bottomBar && m_bottomBar->isVisible())
            statusTop = m_canvas->mapFromGlobal(
                m_bottomBar->mapToGlobal(QPoint(0, 0))).y();
        return QPoint(qMax(6, (m_canvas->width() - bar->width()) / 2),
                      qMax(6, statusTop - bar->height() - 10));
    });







    bar->setVisible(false); // shown while the Perspective tool is active
    return bar;
}

// THE CAMERA BAR (Phase 1B; the approved Figma 1B-4). It replaces the old
// floating Camera panel and its three toggles: the frame IS the tool now,
// so the old "Camera Frame" overlay toggle is gone (the canvas keeps its
// API, off). A Modifier bar in the Selection bar's translucent body,
// bottom-centre 10 px above the status bar, shown only with the Camera
// tool. Every button is one undoable command; the switches are not.
QWidget *StoryboardPage::createCameraPanel()
{
    auto *bar = new CameraBarWindow(m_canvas, this);
    bar->setObjectName(QStringLiteral("cameraBar"));
    m_cameraPanel = bar;

    auto *row = new QHBoxLayout(bar);
    row->setContentsMargins(14, 11, 14, 11);
    row->setSpacing(10);
    auto label = [bar](const QString &text, bool dim = false) {
        auto *l = new QLabel(text, bar);
        l->setFont(cameraBarFont());
        l->setStyleSheet(dim ? QStringLiteral("color:#999999;background:transparent;")
                             : QStringLiteral("color:#cccccc;background:transparent;"));
        return l;
    };
    auto divider = [bar, row] {
        auto *d = new QFrame(bar);
        d->setFixedSize(1, 24);
        d->setStyleSheet(QStringLiteral("background:#4d4d4d;border:none;"));
        row->addWidget(d, 0, Qt::AlignVCenter);
    };
    auto addSwitch = [bar, row, &label](const QString &text, const QString &name) {
        row->addWidget(label(text), 0, Qt::AlignVCenter);
        auto *s = new CamSwitch(bar);
        s->setObjectName(name);
        row->addWidget(s, 0, Qt::AlignVCenter);
        return s;
    };

    CamSwitch *animate = addSwitch(QStringLiteral("Animate"), QStringLiteral("camAnimate"));
    divider();
    auto *prev = new CamBarButton(CamBarButton::PrevKey, QString(), bar);
    prev->setObjectName(QStringLiteral("camPrevKey"));
    prev->setToolTip(QStringLiteral("Previous Key"));
    auto *addKey = new CamBarButton(CamBarButton::Diamond, QStringLiteral("Add Key"), bar);
    addKey->setObjectName(QStringLiteral("camAddKey"));
    addKey->setToolTip(QStringLiteral("Add Key"));
    auto *delKey = new CamBarButton(CamBarButton::Cross, QStringLiteral("Delete Key"), bar);
    delKey->setObjectName(QStringLiteral("camDeleteKey"));
    delKey->setToolTip(QStringLiteral("Delete Key"));
    // PIN (Phase 2E, Figma 2E-3; the user's Q2: after Delete Key): the key at
    // the playhead pinned to the sound, or unpinned; blue while it is pinned.
    auto *pinKey = new CamBarButton(CamBarButton::Pin, QStringLiteral("Pin"), bar);
    pinKey->setObjectName(QStringLiteral("camPinKey"));
    pinKey->setToolTip(QStringLiteral("Pin"));
    auto *next = new CamBarButton(CamBarButton::NextKey, QString(), bar);
    next->setObjectName(QStringLiteral("camNextKey"));
    next->setToolTip(QStringLiteral("Next Key"));
    row->addWidget(prev, 0, Qt::AlignVCenter);
    row->addWidget(addKey, 0, Qt::AlignVCenter);
    row->addWidget(delKey, 0, Qt::AlignVCenter);
    row->addWidget(pinKey, 0, Qt::AlignVCenter);
    row->addWidget(next, 0, Qt::AlignVCenter);
    divider();
    // QUICK MOVE (Phase 1D, Figma 1D-1): opens the popover above it.
    auto *quick = new QToolButton(bar);
    quick->setObjectName(QStringLiteral("camQuickMove"));
    quick->setText(QStringLiteral("Quick Move"));
    quick->setIcon(quickMoveIcon(kQuickMoves[0], 20, QColor(0xdd, 0xdd, 0xdd)));
    quick->setIconSize(QSize(20, 20));
    quick->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    {
        // In POINTS (9pt = 12px at 96 dpi): a tool button's font must have a
        // point size - see PresetPill.
        QFont f = cameraBarFont();
        f.setPointSizeF(9.0);
        quick->setFont(f);
    }
    quick->setCursor(Qt::PointingHandCursor);
    quick->setFixedHeight(30);
    quick->setToolTip(QStringLiteral("Quick Move"));
    quick->setStyleSheet(QStringLiteral(
        "QToolButton{color:#dddddd;background:transparent;border:none;border-radius:6px;"
        "padding:0 8px;}"
        "QToolButton:hover{background:rgba(124,110,246,0.14);color:#7c6ef6;}"
        "QToolButton:pressed{background:rgba(124,110,246,0.26);color:#7c6ef6;}"
        "QToolButton:disabled{color:#666666;}"));
    row->addWidget(quick, 0, Qt::AlignVCenter);
    // STAGE (batch 6c, Figma MARGIN-1): this panel's margin, on the canvas.
    auto *stageMode = new QToolButton(bar);
    stageMode->setObjectName(QStringLiteral("camStage"));
    stageMode->setText(QStringLiteral("Stage"));
    stageMode->setFont(quick->font());
    stageMode->setCursor(Qt::PointingHandCursor);
    stageMode->setFixedHeight(30);
    stageMode->setToolTip(QStringLiteral("Stage"));
    stageMode->setStyleSheet(quick->styleSheet());
    row->addWidget(stageMode, 0, Qt::AlignVCenter);
    connect(stageMode, &QToolButton::clicked, this, [this] { enterStageMode(); });
    divider();
    QLabel *easeLabelW = label(QStringLiteral("Ease"), true);
    row->addWidget(easeLabelW, 0, Qt::AlignVCenter);
    auto *ease = new CamEaseField(bar);
    ease->setObjectName(QStringLiteral("camEase"));
    row->addWidget(ease, 0, Qt::AlignVCenter);
    divider();
    CamSwitch *inside = addSwitch(QStringLiteral("Stay inside artwork"),
                                  QStringLiteral("camStayInside"));
    divider();
    CamSwitch *safe = addSwitch(QStringLiteral("Safe Area"), QStringLiteral("camSafeArea"));
    CamSwitch *title = addSwitch(QStringLiteral("Title Safe"), QStringLiteral("camTitleSafe"));
    // ITS WIDTH (batch 6c): Figma's spacing when the canvas has the room; tighter when
    // not, so the bar with its Stage button still fits the narrowest window (pf).
    bar->onFit = [this, bar, row] {
        int w = 0;
        for (const QPoint &step : {QPoint(14, 10), QPoint(10, 7), QPoint(8, 5)}) { // edge, spacing
            row->setContentsMargins(step.x(), 11, step.x(), 11);
            row->setSpacing(step.y());
            w = row->sizeHint().width();
            if (w <= m_canvas->width() - 12)
                break;
        }
        m_cameraBarNaturalW = w;
        bar->setFixedSize(w + m_cameraBarExtraW, 52);
    };
    bar->onFit();

    // The ease menu: the five eases, the current one checked in the accent.
    auto *menu = new QMenu(bar);
    menu->setObjectName(QStringLiteral("camEaseMenu"));
    menu->setStyleSheet(QStringLiteral(
        "QMenu{background:#212121;border:1px solid #2a2a2a;border-radius:6px;"
        "padding:4px;color:#dddddd;}"
        "QMenu::item{padding:6px 18px 6px 26px;border-radius:4px;}"
        "QMenu::item:selected{background:#333333;}"
        "QMenu::item:disabled{color:#5c5c62;}" // a switched-off entry is grey (sankotv-ui, "Menus")
        "QMenu::item:disabled:selected{background:transparent;color:#5c5c62;}"
        "QMenu::indicator{width:12px;height:12px;left:8px;}"
        "QMenu::indicator:checked{image:none;background:transparent;}"));
    menu->setFont(cameraBarFont());
    QActionGroup *group = new QActionGroup(menu);
    for (shotcam::Ease e : {shotcam::Ease::Linear, shotcam::Ease::EaseIn,
                            shotcam::Ease::EaseOut, shotcam::Ease::EaseInOut,
                            shotcam::Ease::Hold}) {
        QAction *a = menu->addAction(shotcam::easeLabel(e));
        a->setCheckable(true);
        a->setData(int(e));
        group->addAction(a);
        connect(a, &QAction::triggered, this, [this, e] { cameraSetEase(e); });
    }
    connect(ease, &QAbstractButton::clicked, this, [this, bar, ease, menu] {
        for (QAction *a : menu->actions()) {
            // The checked ease in the accent: a drawn tick as the icon.
            QPixmap tick(12, 12);
            tick.fill(Qt::transparent);
            if (a->isChecked()) {
                QPainter p(&tick);
                p.setRenderHint(QPainter::Antialiasing, true);
                QPen pen(SankoTheme::kPurple, 1.6);
                pen.setCapStyle(Qt::RoundCap);
                p.setPen(pen);
                p.drawPolyline(QPolygonF({QPointF(2, 6.5), QPointF(5, 9.5),
                                          QPointF(10, 3)}));
            }
            a->setIcon(QIcon(tick));
        }
        ease->menuOpen = true;
        ease->update();
        // ABOVE THE BAR, never over the timeline (the user's answer 3, 2026-12-01; the UI tidy-up round): it
        // opened under the button, over the timeline's playback controls when the bar stands above them.
        menu->exec(aboveBar(bar, ease, menu->sizeHint()));
        ease->menuOpen = false;
        ease->update();
    });

    animate->onToggled = [this](bool on) { setCameraAnimate(on); };
    inside->onToggled = [this](bool on) { setCameraStayInside(on); };
    safe->onToggled = [this, title](bool on) { setCameraGuides(on, title->isOn()); };
    title->onToggled = [this, safe](bool on) { setCameraGuides(safe->isOn(), on); };
    connect(addKey, &QAbstractButton::clicked, this, [this] { cameraAddKey(); });
    connect(delKey, &QAbstractButton::clicked, this, [this] { cameraDeleteKey(); });
    connect(pinKey, &QAbstractButton::clicked, this, [this] { cameraTogglePin(); });
    connect(prev, &QAbstractButton::clicked, this, [this] { cameraStepKey(-1); });
    connect(next, &QAbstractButton::clicked, this, [this] { cameraStepKey(+1); });

    // The Quick Move popover: the eight moves, the three remembered amounts,
    // the span and the ease (Figma 1D-1). Hovering a move previews it; a
    // click applies it and closes the popover; closing ends the preview.
    {
        const shotcam::QuickAmounts loaded = [] {
            shotcam::QuickAmounts a;
            a.zoom = qBound(1.05, sankoSettings().value(kCameraQuickKey + QStringLiteral("Zoom"), 1.25).toDouble(), 4.0);
            a.move = qBound(0.05, sankoSettings().value(kCameraQuickKey + QStringLiteral("Move"), 0.25).toDouble(), 0.9);
            a.turn = qBound(1.0, sankoSettings().value(kCameraQuickKey + QStringLiteral("Turn"), 10.0).toDouble(), 90.0);
            return a;
        }();
        m_quickAmounts = loaded;
    }
    auto *pop = new QuickPopover(this);
    m_quickPopover = pop;
    pop->setObjectName(QStringLiteral("camQuickPopover"));
    pop->setStyleSheet(QStringLiteral(
        "QFrame#camQuickPopover{background:#161616;border:1px solid #2a2a2a;border-radius:8px;}"
        "QLabel{color:#9a9aa2;background:transparent;font-size:11px;}"
        "QLabel#camQuickTitle{color:#e5e5ed;font-size:12px;}"
        "QLabel#camQuickSpanText,QLabel[note=\"true\"]{color:#6f6f76;font-size:10px;}"
        "QToolButton{background:#1f1f22;border:1px solid #2a2a2a;border-radius:6px;"
        "color:#cccccc;font-size:8.25pt;padding:4px 0 2px 0;}" // points: see PresetPill
        "QToolButton:hover{background:rgba(124,110,246,0.14);border-color:#7c6ef6;color:#ffffff;}"
        "QToolButton:disabled{color:#555555;}"
        // Points here too (the trial batch, 2026-11-10): the "Over" drop-down logged
        // "QFont::setPointSize: Point size <= 0 (-1)" as its list opened - the same
        // cause as the tool buttons', which (pz5) had not looked for on a drop-down.
        "QDoubleSpinBox,QSpinBox,QComboBox{background:#333333;color:#e5e5ed;border:none;"
        "border-radius:5px;padding:3px 6px;font-size:8.25pt;min-height:18px;}"
        "QComboBox QAbstractItemView{background:#161616;color:#cccccc;"
        "selection-background-color:#262626;border:1px solid #2a2a2a;}"));
    auto *pv = new QVBoxLayout(pop);
    pv->setContentsMargins(16, 12, 16, 14);
    pv->setSpacing(10);
    auto *head = new QHBoxLayout;
    auto *titleL = new QLabel(QStringLiteral("Quick Move"), pop);
    titleL->setObjectName(QStringLiteral("camQuickTitle"));
    auto *spanL = new QLabel(pop);
    spanL->setObjectName(QStringLiteral("camQuickSpanText"));
    head->addWidget(titleL);
    head->addSpacing(8);
    head->addWidget(spanL, 1);
    pv->addLayout(head);
    auto *grid = new QGridLayout;
    grid->setSpacing(8);
    for (int i = 0; i < 8; ++i) {
        const QuickMoveInfo &info = kQuickMoves[i];
        auto *tile = new QuickTile(pop);
        tile->setObjectName(QStringLiteral("camQuick") + QLatin1String(info.name));
        tile->setText(shotcam::quickMoveLabel(info.move)); // its name, shown: no tooltip (the
                                                           // Rotates' sentences went, UI tidy-up)
        tile->setIcon(quickMoveIcon(info, 20, QColor(0xe5, 0xe5, 0xed)));
        tile->setIconSize(QSize(20, 20));
        tile->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        tile->setFixedSize(74, 58);
        tile->setCursor(Qt::PointingHandCursor);
        const shotcam::QuickMove move = info.move;
        tile->onEnter = [this, move] { showQuickPreview(move); };
        tile->onLeave = [this] { clearQuickPreview(); };
        connect(tile, &QToolButton::clicked, this, [this, move, pop] {
            pop->hide();
            cameraQuickMove(move);
        });
        grid->addWidget(tile, i / 4, i % 4);
    }
    pv->addLayout(grid);
    auto *form = new QGridLayout;
    form->setHorizontalSpacing(10);
    form->setVerticalSpacing(8);
    auto addRow = [pop, form](int r, const QString &text, QWidget *field, const QString &note) {
        form->addWidget(new QLabel(text, pop), r, 0);
        field->setFixedWidth(120);
        form->addWidget(field, r, 1);
        auto *n = new QLabel(note, pop);
        n->setProperty("note", true);
        form->addWidget(n, r, 2);
    };
    auto *zoomS = new QDoubleSpinBox(pop);
    zoomS->setObjectName(QStringLiteral("camQuickZoom"));
    zoomS->setRange(1.05, 4.0);
    zoomS->setSingleStep(0.05);
    zoomS->setDecimals(2);
    zoomS->setSuffix(QString(QChar(0x00D7)));
    auto *moveS = new QSpinBox(pop);
    moveS->setObjectName(QStringLiteral("camQuickMoveAmount"));
    moveS->setRange(5, 90);
    moveS->setSingleStep(5);
    moveS->setSuffix(QStringLiteral(" %"));
    auto *turnS = new QSpinBox(pop);
    turnS->setObjectName(QStringLiteral("camQuickTurn"));
    turnS->setRange(1, 90);
    turnS->setSuffix(QString(QChar(0x00B0)));
    auto *overC = new QComboBox(pop);
    overC->setObjectName(QStringLiteral("camQuickOver"));
    overC->addItems({QStringLiteral("This panel"), QStringLiteral("To the scene's end"),
                     QStringLiteral("The loop region")});
    auto *easeC = new QComboBox(pop);
    easeC->setObjectName(QStringLiteral("camQuickEase"));
    for (shotcam::Ease e : {shotcam::Ease::Linear, shotcam::Ease::EaseIn, shotcam::Ease::EaseOut,
                            shotcam::Ease::EaseInOut, shotcam::Ease::Hold})
        easeC->addItem(shotcam::easeLabel(e), int(e));
    addRow(0, QStringLiteral("Zoom"), zoomS, QStringLiteral("Push In; Pull Out uses its inverse"));
    addRow(1, QStringLiteral("Move"), moveS, QStringLiteral("Pan, Tilt (of the frame)"));
    addRow(2, QStringLiteral("Turn"), turnS, QStringLiteral("Rotate"));
    addRow(3, QStringLiteral("Over"), overC, QString());
    addRow(4, QStringLiteral("Ease"), easeC, QString());
    // Over and Ease as wide as their longest entry, with a little air before
    // the arrow: at the fields' 120 px "To the scene's end" read "To the
    // scene's enc" (the 1D hand test).
    overC->ensurePolished();
    easeC->ensurePolished();
    const int comboW = qMax(120, qMax(overC->sizeHint().width(), easeC->sizeHint().width()) + 8);
    overC->setFixedWidth(comboW);
    easeC->setFixedWidth(comboW);
    pv->addLayout(form);
    auto *wheelGuard = new WheelAfterClick(pop);
    wheelGuard->guard(zoomS);
    wheelGuard->guard(moveS);
    wheelGuard->guard(turnS);
    // Ctrl+Z / Ctrl+Y: it closes and the page undoes or redoes (the amounts are settings, not steps).
    sankopop::UndoKeys::watch(pop, [this](bool redo) { redo ? editRedo() : editUndo(); });
    auto syncPopover = [this, zoomS, moveS, turnS, overC, easeC, spanL] {
        const QSignalBlocker b1(zoomS), b2(moveS), b3(turnS), b4(overC), b5(easeC);
        zoomS->setValue(m_quickAmounts.zoom);
        moveS->setValue(qRound(m_quickAmounts.move * 100.0));
        turnS->setValue(qRound(m_quickAmounts.turn));
        overC->setCurrentIndex(int(m_quickSpan));
        easeC->setCurrentIndex(easeC->findData(int(m_quickEase)));
        // The loop region is offered only when it lies inside one scene.
        int a = -1, b = -1, sa = -1, sb = -1, pa = -1, pb = -1;
        const bool loopOk = m_animatic && m_animatic->loopRegion(&a, &b)
            && flatToScenePanel(a, &sa, &pa) && flatToScenePanel(b, &sb, &pb) && sa == sb;
        if (auto *model = qobject_cast<QStandardItemModel *>(overC->model()))
            if (QStandardItem *item = model->item(int(QuickSpan::LoopRegion)))
                item->setEnabled(loopOk);
        spanL->setText(quickSpanText(m_currentScene, m_currentPanel));
    };
    auto amountsChanged = [this, zoomS, moveS, turnS, spanL] {
        shotcam::QuickAmounts a;
        a.zoom = zoomS->value();
        a.move = moveS->value() / 100.0;
        a.turn = turnS->value();
        setQuickAmounts(a);
        spanL->setText(quickSpanText(m_currentScene, m_currentPanel));
    };
    connect(zoomS, &QDoubleSpinBox::valueChanged, this, amountsChanged);
    connect(moveS, &QSpinBox::valueChanged, this, amountsChanged);
    connect(turnS, &QSpinBox::valueChanged, this, amountsChanged);
    connect(overC, &QComboBox::currentIndexChanged, this, [this, spanL](int i) {
        m_quickSpan = QuickSpan(qBound(0, i, 2));
        spanL->setText(quickSpanText(m_currentScene, m_currentPanel));
    });
    connect(easeC, &QComboBox::currentIndexChanged, this, [this, easeC](int) {
        m_quickEase = shotcam::Ease(easeC->currentData().toInt());
    });
    pop->onHidden = [this, zoomS, moveS, turnS] {
        clearQuickPreview();
        WheelAfterClick::disarm(zoomS);
        WheelAfterClick::disarm(moveS);
        WheelAfterClick::disarm(turnS);
    };
    connect(quick, &QToolButton::clicked, this, [this, quick, pop, syncPopover] {
        syncPopover();
        pop->adjustSize();
        const QPoint at = quick->mapToGlobal(QPoint(quick->width() / 2 - pop->width() / 2,
                                                    -pop->height() - 8));
        pop->move(at);
        pop->show();
    });

    // The hover notes: each control's own tooltip is kept in "camTip" so a
    // note can stand in for it and the original come back.
    const QList<QWidget *> controls{animate, prev, addKey, delKey, pinKey, next, quick, stageMode, ease,
                                    inside, safe, title};
    for (QWidget *w : controls)
        w->setProperty("camTip", w->toolTip());

    // Bar <- the scene, the playhead and the preview.
    m_syncCameraBar = [this, bar, animate, inside, safe, title, prev, addKey, delKey, pinKey,
                       next, quick, ease, easeLabelW, menu, controls] {
        animate->setOn(m_cameraAnimate);
        inside->setOn(m_cameraStayInside);
        safe->setOn(m_canvas->isSafeAreaEnabled());
        title->setOn(m_canvas->isTitleSafeEnabled());
        Scene *scene = nullptr;
        int pi = 0, frame = 0;
        const bool valid = cameraTarget(&scene, &pi, &frame);
        const int fps = cameraFps();
        const double at = valid ? cameraSceneFrame(scene, pi, frame) : 0.0;
        const QVector<double> frames =
            valid ? shotcam::liveKeyFrames(*scene, fps, filmStartOf(scene)) : QVector<double>();
        const int keyHere = valid ? shotcam::keyIndexAtFrame(*scene, at, fps, filmStartOf(scene)) : -1;
        const int segment = valid ? shotcam::segmentKeyIndex(*scene, at, fps, filmStartOf(scene)) : -1;
        bool before = false, after = false;
        for (double f : frames) {
            before = before || f < at - 0.5;
            after = after || f > at + 0.5;
        }
        // THE SCENE'S LAST KEY (the user's rule, 2026-10-25): the ease of a
        // key with no key after it moves nothing, so the field is disabled
        // there - on the last key or past it - and says why.
        const bool lastKey = segment >= 0 && !frames.isEmpty()
            && qAbs(shotcam::keyFrame(*scene, scene->camera.keys.at(segment), fps, filmStartOf(scene))
                    - frames.last()) < 0.5;
        // THE PREVIEW OVER THE CANVAS (the user's rule, 2026-10-25): nothing
        // in the bar edits a camera the artist cannot see. Every control is
        // disabled and says so on hover; all come back with the canvas.
        const bool covered = m_animatic && m_animatic->previewVisible();
        bar->setSolid(covered); // readable over a bright preview
        for (QWidget *w : controls)
            w->setToolTip(covered ? cameraPreviewNote()
                                  : w->property("camTip").toString());
        animate->setEnabled(!covered);
        inside->setEnabled(!covered);
        safe->setEnabled(!covered);
        title->setEnabled(!covered);
        prev->setEnabled(!covered && before);
        next->setEnabled(!covered && after);
        addKey->setEnabled(!covered && valid);
        addKey->setText(keyHere >= 0 ? QStringLiteral("Key set")
                                     : QStringLiteral("Add Key"));
        delKey->setEnabled(!covered && keyHere >= 0);
        // Pin (Phase 2E): only with a key at the playhead; blue on a pinned
        // one; each state names what a click would do (Figma 2E-3) - by its name only since the
        // UI tidy-up round; greyed, why it is off.
        const bool keyPinned = keyHere >= 0 && scene->camera.keys.at(keyHere).pinned;
        pinKey->setEnabled(!covered && keyHere >= 0);
        pinKey->setOn(keyPinned);
        if (!covered)
            pinKey->setToolTip(
                keyHere < 0 ? QStringLiteral("Put the playhead on a key to pin it")
                : keyPinned ? QStringLiteral("Unpin")
                            : QStringLiteral("Pin"));
        quick->setEnabled(!covered && valid);
        ease->setEnabled(!covered && segment >= 0 && !lastKey);
        easeLabelW->setEnabled(!covered && segment >= 0 && !lastKey);
        if (!covered && lastKey)
            ease->setToolTip(cameraLastKeyNote());
        const shotcam::Ease current = segment >= 0
            ? scene->camera.keys.at(segment).ease : shotcam::Ease::EaseInOut;
        ease->setText(segment >= 0 ? shotcam::easeLabel(current) : QString());
        for (QAction *a : menu->actions())
            a->setChecked(segment >= 0 && a->data().toInt() == int(current));
        prev->update();
        addKey->update();
        delKey->update();
        pinKey->update();
        next->update();
        ease->update();
    };

    bar->setDefaultOffsetProvider([this, bar] {
        int statusTop = m_canvas->height();
        if (m_bottomBar && m_bottomBar->isVisible())
            statusTop = m_canvas->mapFromGlobal(
                m_bottomBar->mapToGlobal(QPoint(0, 0))).y();
        return QPoint(qMax(6, (m_canvas->width() - bar->width()) / 2),
                      qMax(6, statusTop - bar->height() - 10));
    });

    // The canvas asks for the camera through the provider; its drags and
    // refusals come back here.
    m_canvas->setShotCameraProvider([this] { return shotCameraView(); });
    // LAYER MOTION (batch I-1): where the playhead is in the panel; the Move box's key.
    m_canvas->setMotionProvider([this] { return motionView(); });
    connect(m_canvas, &DrawingCanvas::layerPoseEdited, this,
            [this](int layerIndex, const shotcam::LayerPose &pose, const QPointF &pivot) {
                // An animated folder's box: the group's key (round GA-a).
                const Panel *p = currentPanel();
                const bool folder = p && layerIndex >= 0 && layerIndex < p->layers.size()
                    && isGroupLayer(p->layers.at(layerIndex));
                setLayerKeyAtPlayhead(layerIndex, pose, pivot,
                                      folder ? QStringLiteral("Set Group Key") : QStringLiteral("Set Layer Key"));
            });
    // The pivot moved by hand, or put back by a double-click (round GA-b).
    connect(m_canvas, &DrawingCanvas::layerPivotEdited, this, &StoryboardPage::setLayerPivot);
    connect(m_canvas, &DrawingCanvas::shotCameraEditRequested, this,
            &StoryboardPage::onShotCameraEdit);
    connect(m_canvas, &DrawingCanvas::shotCameraEditRefused, this, [this] {
        if (refuseCameraEdit()) // the CAMERA lock (Phase 1C) is the reason first
            return;
        sayWarning(QStringLiteral("Turn on Animate to change the camera at this point."));
    });
    // Kept art (batch B1, Figma B-1): a landing past what a layer may hold.
    connect(m_canvas, &DrawingCanvas::keptArtLimitReached, this, [this] {
        sayWarning(QStringLiteral("The layer reaches the 8,192 px limit: art past it is not kept. "
                                  "Undo brings it back."));
    });
    // A press on a locked or hidden layer (batch G): why, by the pointer.
    connect(m_canvas, &DrawingCanvas::editRefused, this,
            [this](const QString &why, const QPointF &globalPos) {
        sayEditRefused(why, globalPos.toPoint());
    });

    loadCameraGuides();
    m_syncCameraBar();
    bar->setVisible(false); // shown while the Camera tool is active
    return bar;
}

// --- Clear the stage while the film plays ---------------------------------------

const QString StoryboardPage::kClearStageKey = QStringLiteral("storyboard/clearStageOnPlay");

void StoryboardPage::setClearStageOnPlay(bool on)
{
    sankoSettings().setValue(kClearStageKey, on);
    if (m_stageClear)
        m_stageClear->setEnabled(on);
}

bool StoryboardPage::clearStageOnPlay() const
{
    return m_stageClear ? m_stageClear->isEnabled()
                        : sankoSettings().value(kClearStageKey, true).toBool();
}

// --- The floating toolbars shown or hidden; the camera's arrows (batch C) ------------

const QString StoryboardPage::kCameraMoveArrowsKey = QStringLiteral("storyboard/view/cameraMoveArrows");

// View > Drawing Overlays (the user's point 3, 2026-11-21), in the submenu's order.
namespace {
struct DrawingOverlayEntry
{
    const char *text; // the entry
    const char *name; // the setting's last part, and the action's after "viewOverlay"
};
const DrawingOverlayEntry kDrawingOverlays[DrawingCanvas::DrawingOverlayCount] = {
    {"Depth Outline", "DepthOutline"}, {"Camera Frame", "CameraFrame"}, {"Margin Veil", "MarginVeil"},
    {"Stage Border", "StageBorder"},   {"Depth Note", "DepthNote"},
};
} // namespace

QString StoryboardPage::drawingOverlayText(DrawingCanvas::DrawingOverlay which)
{
    return QString::fromLatin1(kDrawingOverlays[which].text);
}

QString StoryboardPage::drawingOverlayActionName(DrawingCanvas::DrawingOverlay which)
{
    return QStringLiteral("viewOverlay") + QString::fromLatin1(kDrawingOverlays[which].name);
}

QString StoryboardPage::drawingOverlayKey(DrawingCanvas::DrawingOverlay which)
{
    QString name = QString::fromLatin1(kDrawingOverlays[which].name);
    name[0] = name.at(0).toLower();
    return QStringLiteral("storyboard/view/drawingOverlays/") + name;
}

QString StoryboardPage::toolbarKey(Toolbar bar)
{
    static const char *const names[] = {"tools", "layers", "zoom", "sizeSliders"};
    return QStringLiteral("storyboard/toolbars/v1/") + QLatin1String(names[int(bar)]);
}

QWidget *StoryboardPage::toolbarWindow(Toolbar bar) const
{
    switch (bar) {
    case Toolbar::Tools: return m_floatToolbar;
    case Toolbar::Layers: return m_layersToolbar;
    case Toolbar::Zoom: return m_zoomToolbar;
    case Toolbar::SizeSliders: return m_sizeCtlBar;
    }
    return nullptr;
}

bool StoryboardPage::toolbarShown(Toolbar bar) const
{
    return sankoSettings().value(toolbarKey(bar), true).toBool();
}

void StoryboardPage::setToolbarShown(Toolbar bar, bool shown)
{
    sankoSettings().setValue(toolbarKey(bar), shown);
    if (m_toolbarActs[int(bar)])
        m_toolbarActs[int(bar)]->setChecked(shown);
    // A tick while Tab has them hidden brings them back: the entry acts at once.
    if (m_toolbarsTabHidden)
        setToolbarsHiddenByTab(false);
    else
        applyToolbarVisibility();
}

void StoryboardPage::setToolbarsHiddenByTab(bool hidden)
{
    m_toolbarsTabHidden = hidden;
    if (m_hideAllToolbarsAct)
        m_hideAllToolbarsAct->setText(hidden ? QStringLiteral("Show All Toolbars\tTab")
                                             : QStringLiteral("Hide All Toolbars\tTab"));
    applyToolbarVisibility();
    if (hidden)
        sayNote(QStringLiteral("Toolbars hidden: Tab shows them."));
}

// Each bar shows when ticked and Tab has not hidden them - the user's choice, made
// through setUserVisible so that a holder (the Brush Settings studio, a dialog) keeps the
// bars down until it lets go and then restores this choice, not its own capture.
void StoryboardPage::applyToolbarVisibility()
{
    for (Toolbar bar : {Toolbar::Tools, Toolbar::Layers, Toolbar::Zoom, Toolbar::SizeSliders})
        if (auto *w = dynamic_cast<FloatingToolWindow *>(toolbarWindow(bar)))
            w->setUserVisible(toolbarShown(bar) && !m_toolbarsTabHidden);
}

void StoryboardPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    for (QAction *a : std::as_const(m_canvasViewActs))
        a->setEnabled(true);
}

void StoryboardPage::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    for (QAction *a : std::as_const(m_canvasViewActs))
        a->setEnabled(false);
}

bool StoryboardPage::stageClearedForTest() const
{
    return m_stageClear && m_stageClear->cleared();
}

QVector<QWidget *> StoryboardPage::stageHiddenBarsForTest() const
{
    return m_stageClear ? m_stageClear->hiddenBars() : QVector<QWidget *>();
}

void StoryboardPage::applyCompact(bool on)
{
    if (on == m_compactActive || !m_animatic || !m_workSplitter)
        return;
    m_compactActive = on;
    if (on) {
        // The height to come back to: the expanded one is remembered as a
        // collapse remembers it; collapsed, the section is its header.
        if (!m_animatic->isCollapsed() && !m_timelineHeightPending
            && m_animatic->height() > AnimaticPage::kHeaderHeight)
            m_timelineHeight = m_animatic->height();
        m_animatic->setCompact(true);
        m_animatic->setFixedHeight(AnimaticPage::kCompactHeight);
        if (QSplitterHandle *handle = m_workSplitter->handle(1))
            handle->setEnabled(false);
        stripStepAside(true);
    } else {
        stripStepAside(false);
        m_animatic->setCompact(false);
        if (m_animatic->isCollapsed()) {
            m_animatic->setFixedHeight(AnimaticPage::kHeaderHeight);
        } else {
            m_animatic->setMinimumHeight(m_animatic->minimumExpandedHeight());
            m_animatic->setMaximumHeight(QWIDGETSIZE_MAX);
        }
        if (QSplitterHandle *handle = m_workSplitter->handle(1))
            handle->setEnabled(!m_animatic->isCollapsed());
    }
    m_timelineHeightPending = true;
    applyTimelineHeight();
}

// The ids of every panel the undo history still holds (a deleted panel's,
// an insert's undone): Clean Up Project Folder (2026-11-04) keeps their
// files, because Undo can bring the panel back.
QSet<QString> StoryboardPage::panelIdsHeldByHistory() const
{
    QSet<QString> ids;
    if (!m_undoStack)
        return ids;
    for (int i = 0; i < m_undoStack->count(); ++i) {
        const QUndoCommand *command = m_undoStack->command(i);
        if (auto *remove = dynamic_cast<const RemovePanelCommand *>(command))
            ids.insert(remove->panelId());
        else if (auto *insert = dynamic_cast<const InsertPanelCommand *>(command))
            ids.insert(insert->panelId());
    }
    ids.remove(QString());
    return ids;
}

// The panel strip steps aside while the film plays (Figma PB-3): its bar's
// children hidden and the bar held at 8 px, so the dock host gives the
// canvas the height; back exactly afterwards. A strip the user hid, or
// floated, is left alone.
void StoryboardPage::stripStepAside(bool on)
{
    if (!m_panelStripDock || !m_panelStripBar)
        return;
    if (on) {
        if (m_stripSteppedAside || !m_panelStripDock->isVisible() || m_panelStripDock->isFloating())
            return;
        m_stripSteppedAside = true;
        m_stripMinH = m_panelStripBar->minimumHeight();
        m_stripMaxH = m_panelStripBar->maximumHeight();
        m_stripSavedDockH = m_panelStripDock->height();
        m_stripHidden.clear();
        for (QObject *child : m_panelStripBar->children())
            if (auto *w = qobject_cast<QWidget *>(child))
                if (w->isVisible() && !w->isWindow()) {
                    m_stripHidden.append(w);
                    w->hide();
                }
        m_panelStripBar->setFixedHeight(8);
    } else {
        if (!m_stripSteppedAside)
            return;
        m_stripSteppedAside = false;
        m_panelStripBar->setMinimumHeight(m_stripMinH);
        m_panelStripBar->setMaximumHeight(m_stripMaxH);
        for (const QPointer<QWidget> &w : m_stripHidden)
            if (w)
                w->show();
        m_stripHidden.clear();
        // The dock host is TOLD the height, as every other strip sizing
        // is: left to the constraints alone it came back a pixel short
        // (158 for 159, measured 2026-11-03), which moved every bar
        // snapped to the canvas by that pixel.
        if (m_dockHost && m_stripSavedDockH > 0)
            m_dockHost->resizeDocks({m_panelStripDock}, {m_stripSavedDockH}, Qt::Vertical);
    }
}

void StoryboardPage::setCameraBarExtraWidthForTest(int px)
{
    if (!m_cameraPanel)
        return;
    m_cameraBarExtraW = qMax(0, px);
    static_cast<FloatingToolWindow *>(m_cameraPanel)->reposition();
}

// --- The shot camera's edits (Phase 1B) -------------------------------------------

const QString StoryboardPage::kCameraGuidesKey =
    QStringLiteral("storyboard/cameraGuides");

QString StoryboardPage::cameraPreviewNote()
{
    return QStringLiteral("Close the preview to edit the camera");
}

QString StoryboardPage::cameraLastKeyNote()
{
    return QStringLiteral("No move after this key");
}

int StoryboardPage::cameraFps() const
{
    return m_animatic ? m_animatic->projectFps() : 24;
}

bool StoryboardPage::cameraTarget(Scene **scene, int *panelIndex,
                                  int *frameInPanel) const
{
    Scene *s = currentScene();
    Panel *panel = currentPanel();
    if (!s || !panel || m_currentPanel < 0)
        return false;
    *scene = s;
    *panelIndex = m_currentPanel;
    *frameInPanel = (m_animatic && m_animatic->playheadPanel() == panel)
        ? m_animatic->playheadFrameInPanel() : 0;
    return true;
}

double StoryboardPage::cameraSceneFrame(const Scene *scene, int panelIndex,
                                        int frameInPanel) const
{
    return shotcam::panelStartFrame(*scene, panelIndex, cameraFps()) + frameInPanel;
}

DrawingCanvas::ShotCameraView StoryboardPage::shotCameraView() const
{
    DrawingCanvas::ShotCameraView v;
    Scene *scene = nullptr;
    int pi = 0, frame = 0;
    if (!cameraTarget(&scene, &pi, &frame))
        return v;
    const int fps = cameraFps();
    const Panel *panel = scene->panels.at(pi);
    const double at = cameraSceneFrame(scene, pi, frame);
    const int live = shotcam::liveKeyCount(*scene, fps, filmStartOf(scene));
    v.valid = true;
    v.state = shotcam::evaluateAtPanel(*scene, pi, frame, fps, filmStartOf(scene));
    v.sceneHasKeys = live > 0;
    v.animate = m_cameraAnimate;
    v.keyAtPlayhead = shotcam::keyIndexAtFrame(*scene, at, fps, filmStartOf(scene)) >= 0;
    // A locked CAMERA track (Phase 1C): the frame cannot be dragged at all;
    // a press says why (shotCameraEditRefused).
    v.editable = !cameraLocked() && (m_cameraAnimate || live <= 1);
    v.stayInside = m_cameraStayInside;
    v.sharpLimit = shotcam::sharpLimit(stageFor(panel));
    // The segment's move, for the frame's glyphs (2026-11-06, Figma CAM-2).
    v.motion = shotcam::segmentMotion(*scene, at, fps, stageFor(panel), filmStartOf(scene));
    // Stage mode (batch 6c): this panel's key frames stay in view.
    if (m_stageModeOn) {
        const double from = shotcam::panelStartFrame(*scene, pi, fps);
        const double to = from + shotcam::panelFrames(*panel, fps);
        for (const shotcam::CameraKey &key : scene->camera.keys) {
            const double f = shotcam::keyFrame(*scene, key, fps, filmStartOf(scene));
            if (f >= from && f <= to)
                v.panelKeys.append(shotcam::toPanelSpace(*panel, key.state));
        }
    }
    // The film frame: every panel before this one, in every scene.
    int film = 0;
    for (const Scene *s : m_scenes) {
        if (s == scene)
            break;
        for (const Panel *p : s->panels)
            film += shotcam::panelFrames(*p, fps);
    }
    v.timecode = shotcam::timecodeText(film + int(at), fps);
    // A Quick Move under the pointer, on this scene (Phase 1D).
    if (m_quickPreviewValid && m_quickPreviewScene >= 0 && m_quickPreviewScene < m_scenes.size()
        && m_scenes.at(m_quickPreviewScene) == scene) {
        v.previewValid = true;
        // Held in the keys' space: the panel under the preview may have its own stage.
        v.previewStart = shotcam::toPanelSpace(*panel, m_quickPreviewStart);
        v.previewEnd = shotcam::toPanelSpace(*panel, m_quickPreviewEnd);
    }
    return v;
}

// --- Stage mode (batch 6c, Figma MARGIN-1) ---------------------------------------

namespace {
// The Stage bar: solid, as Figma has it. Its fields take the keyboard - WHEN ONE OF THEM IS PRESSED,
// and only then, as the 3D bar's (round UT2, the user's answer 5 of 2026-12-03; until then every press
// on the bar, a button's too, made it the active window and took the keyboard from the canvas).
// A press let go on the bar itself gives the keyboard back (onPlainPress), as the 3D bar's does.
class StageBar : public SelModBar
{
public:
    StageBar(QWidget *anchor, QWidget *parent) : SelModBar(anchor, parent)
    {
        setTakesKeyboardForFields(true);
    }
    std::function<void()> onPlainPress; // a press let go on the bar itself: not on a field, not on a button

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        SelModBar::mouseReleaseEvent(event);
        if (onPlainPress)
            onPlainPress();
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.fillRect(rect(), Qt::transparent);
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.setPen(QPen(QColor(0x2a, 0x2a, 0x2a), 1.0));
        p.setBrush(QColor(0x16, 0x16, 0x16));
        p.drawRoundedRect(QRectF(0.5, 0.5, width() - 1.0, height() - 1.0), 8, 8);
    }
};

// A side's number. Enter applies it, or commits when there is nothing to apply; Esc
// puts it back, or cancels when there is nothing to put back; Tab moves on.
class StageField : public QLineEdit
{
public:
    using QLineEdit::QLineEdit;
    std::function<void()> onEnter, onEscape, onFocus;
    // Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z while the field has the keyboard (the user's rule, 2026-12-01:
    // "Ctrl+Z still works around them"): the owner leaves the field and undoes or redoes, as
    // everywhere else. The Stage bar's fields have it too since round UT2 (the user's answer 5).
    std::function<void(bool redo)> onUndoRedo;
    // A PRESS SELECTS THE WHOLE NUMBER, unless one is being typed (the 3D bar's fields). Selecting it on
    // getting the keyboard alone is not enough: the first press on a bar that did not have the keyboard
    // makes the bar's window the active one first, Qt then puts the keys in the window's first field by
    // itself - Orbit - and the press that follows clears the selection that made: what was typed next
    // went in beside the old number ("045°": the (l3k-a) check's first run, 2026-12-01).
    bool selectsOnPress = false;

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        QLineEdit::mouseReleaseEvent(event);
        if (selectsOnPress && !isModified() && !hasSelectedText())
            selectAll();
    }
    void keyPressEvent(QKeyEvent *event) override
    {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && onEnter) {
            onEnter();
            return;
        }
        if (event->key() == Qt::Key_Escape && onEscape) {
            onEscape();
            return;
        }
        if (onUndoRedo) {
            // SankoTV's own keys (MainWindow's Edit menu): Ctrl+Z; Ctrl+Y or Ctrl+Shift+Z.
            const Qt::KeyboardModifiers held = event->modifiers()
                & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
            const bool undo = event->key() == Qt::Key_Z && held == Qt::ControlModifier;
            const bool redo = (event->key() == Qt::Key_Y && held == Qt::ControlModifier)
                || (event->key() == Qt::Key_Z && held == (Qt::ControlModifier | Qt::ShiftModifier));
            if (undo || redo) {
                const auto leave = onUndoRedo; // the owner may close what holds this field
                leave(redo);
                return;
            }
        }
        QLineEdit::keyPressEvent(event);
    }
    void focusInEvent(QFocusEvent *event) override
    {
        QLineEdit::focusInEvent(event);
        if (onFocus)
            onFocus();
    }
};

int sideOf(const QMargins &m, int side)
{
    return side == 0 ? m.left() : side == 1 ? m.top() : side == 2 ? m.right() : m.bottom();
}

QMargins withSide(QMargins m, int side, int value)
{
    if (side == 0)
        m.setLeft(value);
    else if (side == 1)
        m.setTop(value);
    else if (side == 2)
        m.setRight(value);
    else
        m.setBottom(value);
    return m;
}
} // namespace

QWidget *StoryboardPage::createStagePanel()
{
    auto *bar = new StageBar(m_canvas, this);
    bar->setObjectName(QStringLiteral("stageBar"));
    m_stagePanel = bar;
    auto *outer = new QBoxLayout(QBoxLayout::LeftToRight, bar);
    outer->setContentsMargins(14, 8, 14, 8);
    outer->setSpacing(10);
    auto *rowA = new QHBoxLayout;
    rowA->setSpacing(6);
    auto *rowB = new QHBoxLayout;
    rowB->setSpacing(8);
    outer->addLayout(rowA);
    outer->addLayout(rowB);
    auto label = [bar](const QString &text, const char *colour) {
        auto *l = new QLabel(text, bar);
        l->setFont(cameraBarFont());
        l->setStyleSheet(QStringLiteral("color:%1;background:transparent;").arg(QLatin1String(colour)));
        return l;
    };
    auto *title = label(QStringLiteral("STAGE"), "#e8e8e8");
    {
        QFont f = title->font();
        f.setWeight(QFont::DemiBold);
        title->setFont(f);
    }
    auto *panelLabel = label(QString(), "#9a9aa2");
    panelLabel->setObjectName(QStringLiteral("stagePanelLabel"));
    rowA->addWidget(title, 0, Qt::AlignVCenter);
    rowA->addWidget(panelLabel, 0, Qt::AlignVCenter);
    rowA->addSpacing(6);

    const QStringList names{QStringLiteral("Left"), QStringLiteral("Top"), QStringLiteral("Right"),
                            QStringLiteral("Bottom")};
    QVector<StageField *> fields;
    QVector<QLabel *> shares;
    // The keyboard goes back to the main window, and with it Enter and Esc: after Enter or Esc in a
    // field, after Ctrl+Z / Ctrl+Y in one, and after a press on a button, the switch or the bar itself
    // (round UT2: the bar takes the keyboard when a field is pressed, and keeps it only while a number is
    // typed - as the 3D bar).
    auto backToCanvas = [this] {
        if (m_canvas) {
            m_canvas->window()->activateWindow();
            m_canvas->setFocus();
        }
    };
    bar->onPlainPress = backToCanvas;
    for (int side = 0; side < 4; ++side) {
        rowA->addWidget(label(names.at(side), "#cccccc"), 0, Qt::AlignVCenter);
        auto *field = new StageField(bar);
        field->setObjectName(QStringLiteral("stage") + names.at(side));
        field->setFont(cameraBarFont());
        field->setFixedSize(46, 24);
        field->setAlignment(Qt::AlignCenter);
        field->setValidator(new QIntValidator(0, stagemargin::kMaxSide, field));
        field->setToolTip(QStringLiteral("%1 Margin").arg(names.at(side)));
        field->selectsOnPress = true; // a press selects the number, so what is typed replaces it (round UT2, as the 3D bar's)
        rowA->addWidget(field, 0, Qt::AlignVCenter);
        auto *share = label(QString(), "#8a8a90");
        share->setFixedWidth(QFontMetrics(cameraBarFont()).horizontalAdvance(QStringLiteral("100 %")) + 2);
        rowA->addWidget(share, 0, Qt::AlignVCenter);
        rowA->addSpacing(4);
        fields.append(field);
        shares.append(share);
        // Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z while a number is typed (round UT2, the user's answer 5): what was
        // typed is dropped, the keyboard goes back, and the page undoes or redoes - as from the canvas, where
        // a step taken back ends the session unchanged (enterStageMode's watch on the history).
        field->onUndoRedo = [this, field, side, backToCanvas](bool redo) {
            field->setText(QString::number(sideOf(m_stageLive, side)));
            field->setModified(false);
            backToCanvas();
            if (redo)
                editRedo();
            else
                editUndo();
        };
        field->onFocus = [this, side] {
            m_stageSide = side;
            if (m_syncStageBar)
                m_syncStageBar();
        };
        field->onEnter = [this, field, side, backToCanvas] {
            if (field->text().toInt() != sideOf(m_stageLive, side)) {
                applyStageField(side, field->text().toInt());
                backToCanvas();
            } else {
                backToCanvas();
                leaveStageMode(true);
            }
        };
        field->onEscape = [this, field, side, backToCanvas] {
            if (field->text().toInt() != sideOf(m_stageLive, side)) {
                field->setText(QString::number(sideOf(m_stageLive, side)));
                backToCanvas();
            } else {
                backToCanvas();
                leaveStageMode(false);
            }
        };
        connect(field, &QLineEdit::editingFinished, this, [this, field, side] {
            if (m_stageModeOn && field->text().toInt() != sideOf(m_stageLive, side))
                applyStageField(side, field->text().toInt());
        });
    }
    QWidget::setTabOrder(fields.at(0), fields.at(1));
    QWidget::setTabOrder(fields.at(1), fields.at(2));
    QWidget::setTabOrder(fields.at(2), fields.at(3));

    rowA->addWidget(label(QStringLiteral("Same on all sides"), "#cccccc"), 0, Qt::AlignVCenter);
    auto *link = new CamSwitch(bar);
    link->setObjectName(QStringLiteral("stageLink"));
    link->setToolTip(QStringLiteral("Same on All Sides"));
    rowA->addWidget(link, 0, Qt::AlignVCenter);
    link->onToggled = [this, backToCanvas](bool on) {
        backToCanvas(); // a switch keeps no keyboard (round UT2)
        m_stageLinked = on;
        m_canvas->setStageModeLinked(on);
        // The side in hand sets the share for them all.
        if (on) {
            const int side = m_stageSide >= 0 ? m_stageSide : 0;
            applyStageField(side, sideOf(m_stageLive, side));
        } else if (m_syncStageBar) {
            m_syncStageBar();
        }
    };
    rowA->addSpacing(6);

    const QString buttonStyle = QStringLiteral(
        "QToolButton{color:#ffffff;background:%1;border:none;border-radius:4px;padding:0 10px;}"
        "QToolButton:hover{background:%2;}"
        "QToolButton:disabled{color:#666666;background:#222226;}");
    auto button = [bar, &buttonStyle](const QString &text, const QString &name, const char *fill,
                                      const char *hover) {
        auto *b = new QToolButton(bar);
        b->setObjectName(name);
        b->setText(text);
        QFont f = cameraBarFont();
        f.setPointSizeF(9.0); // in points: a tool button's font must have a point size
        b->setFont(f);
        b->setFixedHeight(26);
        b->setCursor(Qt::PointingHandCursor);
        b->setFocusPolicy(Qt::NoFocus);
        b->setStyleSheet(buttonStyle.arg(QLatin1String(fill), QLatin1String(hover)));
        return b;
    };
    auto *presets = button(QStringLiteral("Presets"), QStringLiteral("stagePresets"), "#2a2a2e", "#37373c");
    presets->setToolTip(QStringLiteral("Presets"));
    rowA->addWidget(presets, 0, Qt::AlignVCenter);
    auto *presetMenu = new QMenu(bar);
    presetMenu->setObjectName(QStringLiteral("stagePresetMenu"));
    presetMenu->setStyleSheet(QStringLiteral(
        "QMenu{background:#212121;border:1px solid #2a2a2a;border-radius:6px;padding:4px;color:#dddddd;}"
        "QMenu::item{padding:6px 18px;border-radius:4px;}"
        "QMenu::item:selected{background:#333333;}"
        "QMenu::item:disabled{color:#5c5c62;}" // a switched-off entry is grey (sankotv-ui, "Menus")
        "QMenu::item:disabled:selected{background:transparent;color:#5c5c62;}"));
    presetMenu->setFont(cameraBarFont());
    for (int i = 0; i < stagemargin::kCustom; ++i) {
        QAction *a = presetMenu->addAction(stagemargin::presetLabel(i));
        connect(a, &QAction::triggered, this, [this, i] {
            const QSize frame = stageFor(currentPanel()).frame;
            const QSize m = stagemargin::presetMargin(i, frame);
            setStageLive(QMargins(m.width(), m.height(), m.width(), m.height()), -1);
        });
    }
    connect(presets, &QToolButton::clicked, this, [this, bar, presets, presetMenu] {
        // ABOVE THE BAR, never over the timeline (the user's answer 3, 2026-12-01; the UI tidy-up round).
        // With the main window active (round UT2: a button keeps no keyboard). Pressed while a number is
        // typed - the bar holding the keyboard - the menu waits for the keyboard to be back: Qt does not
        // hear of a new active window while a menu is up (the 3D bar's Look menu opens the same way).
        auto open = [this, bar, presets, presetMenu] {
            presetMenu->exec(aboveBar(bar, presets, presetMenu->sizeHint()));
        };
        if (QApplication::activeWindow() == bar)
            afterKeyboardBack(open);
        else
            open();
    });

    auto *info = label(QString(), "#8a8a90");
    info->setObjectName(QStringLiteral("stageInfo"));
    // Room for its largest, so the bar keeps still while the numbers change.
    info->setMinimumWidth(QFontMetrics(cameraBarFont()).horizontalAdvance(
        QStringLiteral("8192 %1 8192 %2 268.4 MB a layer %2 project 99.99 GB").arg(QChar(0x00D7)).arg(QChar(0x00B7))));
    // A readout, not a control: no tooltip (until the UI tidy-up round it explained what a
    // margin costs in several lines).
    rowB->addWidget(info, 1, Qt::AlignVCenter);
    auto *reset = button(QStringLiteral("Reset"), QStringLiteral("stageReset"), "#2a2a2e", "#37373c");
    reset->setToolTip(QStringLiteral("Reset"));
    auto *cancel = button(QStringLiteral("Cancel"), QStringLiteral("stageCancel"), "#2a2a2e", "#37373c");
    cancel->setToolTip(QStringLiteral("Cancel (Esc)"));
    auto *apply = button(QStringLiteral("Apply"), QStringLiteral("stageApply"), "#7c6ef6", "#8b7ef8");
    apply->setToolTip(QStringLiteral("Apply (Enter)"));
    rowB->addWidget(reset, 0, Qt::AlignVCenter);
    rowB->addWidget(cancel, 0, Qt::AlignVCenter);
    rowB->addWidget(apply, 0, Qt::AlignVCenter);
    connect(reset, &QToolButton::clicked, this, [this, backToCanvas] {
        backToCanvas(); // a button keeps no keyboard (round UT2)
        setStageLive(QMargins(m_stageMargin.width(), m_stageMargin.height(), m_stageMargin.width(),
                              m_stageMargin.height()),
                     -1);
    });
    connect(cancel, &QToolButton::clicked, this, [this, backToCanvas] {
        backToCanvas();
        leaveStageMode(false);
    });
    connect(apply, &QToolButton::clicked, this, [this, backToCanvas] {
        backToCanvas();
        leaveStageMode(true);
    });

    m_syncStageBar = [this, bar, outer, panelLabel, fields, shares, link, info, apply] {
        Panel *panel = currentPanel();
        if (!panel)
            return;
        const shotcam::Stage stage = stageFor(panel);
        panelLabel->setText(QStringLiteral("Panel %1").arg(m_currentPanel + 1));
        for (int side = 0; side < 4; ++side) {
            StageField *field = fields.at(side);
            const int value = sideOf(m_stageLive, side);
            if (!field->hasFocus() || field->text().toInt() != value)
                field->setText(QString::number(value));
            const int of = side % 2 == 0 ? stage.frame.width() : stage.frame.height();
            shares.at(side)->setText(QStringLiteral("%1 %").arg(qRound(100.0 * value / qMax(1, of))));
            field->setStyleSheet(QStringLiteral("QLineEdit{color:#dddddd;background:#111111;"
                                                "border:1px solid %1;border-radius:3px;}")
                                     .arg(side == m_stageSide ? QStringLiteral("#7c6ef6")
                                                              : QStringLiteral("#2a2a2a")));
        }
        link->setOn(m_stageLinked);
        // THE COST, AS V HAS IT: the panel on the canvas holds its whole stage; every
        // other panel holds what is drawn.
        const QSize size(stage.frame.width() + m_stageLive.left() + m_stageLive.right(),
                         stage.frame.height() + m_stageLive.top() + m_stageLive.bottom());
        int layers = 0;
        for (const Layer &layer : panel->layers)
            layers += isGroupLayer(layer) ? 0 : 1;
        const qint64 oneLayer = qint64(size.width()) * size.height() * 4;
        info->setText(QStringLiteral("%1 %2 %3 %4 %5 MB a layer %4 project %6")
                          .arg(size.width())
                          .arg(QChar(0x00D7))
                          .arg(size.height())
                          .arg(QChar(0x00B7))
                          .arg(stagemargin::layerMegabytes(size), 0, 'f', 1)
                          .arg(ProjectResize::formatBytes(m_stageRestBytes + layers * oneLayer)));
        apply->setEnabled(true);
        // One row when the canvas has the room, as Figma draws it; two when not.
        outer->setDirection(QBoxLayout::LeftToRight);
        if (outer->sizeHint().width() > m_canvas->width() - 12)
            outer->setDirection(QBoxLayout::TopToBottom);
        bar->setFixedSize(outer->sizeHint());
        static_cast<FloatingToolWindow *>(bar)->reposition();
    };

    bar->setDefaultOffsetProvider([this, bar] {
        int statusTop = m_canvas->height();
        if (m_bottomBar && m_bottomBar->isVisible())
            statusTop = m_canvas->mapFromGlobal(m_bottomBar->mapToGlobal(QPoint(0, 0))).y();
        return QPoint(qMax(6, (m_canvas->width() - bar->width()) / 2),
                      qMax(6, statusTop - bar->height() - 10));
    });

    connect(m_canvas, &DrawingCanvas::stageModeEdited, this,
            [this](const QMargins &margins, int side) {
                m_stageLive = margins;
                if (side >= 0)
                    m_stageSide = side;
                if (m_syncStageBar)
                    m_syncStageBar();
            });
    connect(m_canvas, &DrawingCanvas::stageModeFinished, this, [this](bool apply) { leaveStageMode(apply); });
    connect(m_canvas, &DrawingCanvas::stageModeAbandoned, this, [this] { leaveStageMode(false); });
    // Enter and Esc wherever the main window's focus is: nothing else there has them
    // during the session. In the fields they are the field's (another window).
    for (const QKeySequence &key : {QKeySequence(Qt::Key_Return), QKeySequence(Qt::Key_Enter),
                                    QKeySequence(Qt::Key_Escape)}) {
        auto *shortcut = new QShortcut(key, this);
        shortcut->setContext(Qt::WindowShortcut);
        shortcut->setAutoRepeat(false);
        shortcut->setEnabled(false);
        const bool enter = key != QKeySequence(Qt::Key_Escape);
        connect(shortcut, &QShortcut::activated, this, [this, enter] {
            // A field with the keyboard has them first: a side's number, or another
            // field in the main window (a dock's), whose Enter only finishes its edit.
            QWidget *focus = QApplication::focusWidget();
            if (auto *field = dynamic_cast<StageField *>(focus)) {
                if (enter)
                    field->onEnter();
                else
                    field->onEscape();
                return;
            }
            if (qobject_cast<QLineEdit *>(focus) || qobject_cast<QPlainTextEdit *>(focus)
                || qobject_cast<QTextEdit *>(focus)) {
                focus->clearFocus();
                m_canvas->setFocus();
                return;
            }
            m_canvas->stageModeKey(enter);
        });
        m_stageKeys.append(shortcut);
    }
    bar->setVisible(false);
    return bar;
}

QMargins StoryboardPage::panelMargins(const Panel *panel) const
{
    if (!panel)
        return QMargins();
    const shotcam::Stage stage = stageFor(panel);
    return QMargins(stage.origin.x(), stage.origin.y(),
                    stage.canvas.width() - stage.frame.width() - stage.origin.x(),
                    stage.canvas.height() - stage.frame.height() - stage.origin.y());
}

void StoryboardPage::enterStageMode()
{
    Panel *panel = currentPanel();
    if (m_stageModeOn || !panel || !m_canvas || cameraCovered()
        || m_canvas->tool() != DrawingCanvas::Camera)
        return;
    if (refuseShotsEdit()) // Q8: the SHOTS lock refuses margin changes
        return;
    QString active;
    if (hasActiveEdit(&active)) {
        sayWarning(QStringLiteral("Finish %1 before changing the stage.").arg(active));
        return;
    }
    m_stageModeOn = true;
    m_stageStart = panelMargins(panel);
    m_stageLive = m_stageStart;
    m_stageSide = -1;
    m_canvas->setStageModeLinked(m_stageLinked);
    m_canvas->enterStageMode(m_stageStart);
    // Every other panel, as it rests: the bar's project figure.
    m_stageRestBytes = 0;
    for (const Scene *scene : std::as_const(m_scenes))
        for (const Panel *other : scene->panels) {
            if (other == panel)
                continue;
            for (const Layer &layer : other->layers) {
                if (isGroupLayer(layer))
                    continue;
                m_stageRestBytes += layer.atRest() && layer.tiles ? layer.tiles->bytes()
                                                                  : qint64(layer.image.sizeInBytes());
            }
        }
    if (m_cameraPanel)
        m_cameraPanel->setVisible(false);
    m_stagePanel->setVisible(true);
    if (m_syncStageBar)
        m_syncStageBar();
    updateTimelineKeys(); // Enter and Esc are the session's now
    // Anything in the history moving under the session ends it, unchanged: the
    // proposed rectangle was drawn on a panel that may no longer be as it was.
    if (m_undoStack)
        m_stageUndoWatch = connect(m_undoStack, &QUndoStack::indexChanged, this,
                                   [this] { leaveStageMode(false); });
    m_canvas->setFocus();
    QVariantMap ev{{QStringLiteral("what"), QStringLiteral("Stage mode on")}};
    emit shotCameraEdited(ev);
}

void StoryboardPage::leaveStageMode(bool apply)
{
    if (!m_stageModeOn)
        return;
    disconnect(m_stageUndoWatch);
    m_stageModeOn = false;
    Panel *panel = currentPanel();
    const QMargins after = m_canvas->stageModeMargins();
    const int panelNumber = m_currentPanel + 1;
    m_canvas->leaveStageMode();
    m_stagePanel->setVisible(false);
    if (m_cameraPanel)
        m_cameraPanel->setVisible(m_canvas->tool() == DrawingCanvas::Camera);
    if (m_syncCameraBar)
        m_syncCameraBar();
    updateTimelineKeys();
    QVariantMap ev{{QStringLiteral("what"),
                    apply ? QStringLiteral("Stage mode: apply") : QStringLiteral("Stage mode: cancel")}};
    if (apply && panel && after != m_stageStart && m_undoStack && !refuseShotsEdit()) {
        const QString text = QStringLiteral("Stage Margin (Panel %1)").arg(panelNumber);
        m_undoStack->push(new PanelStageCommand(this, panel, m_stageStart, after, text));
        ev.insert(QStringLiteral("what"), text);
    }
    ev.insert(QStringLiteral("left"), panelMargins(panel).left());
    ev.insert(QStringLiteral("top"), panelMargins(panel).top());
    ev.insert(QStringLiteral("right"), panelMargins(panel).right());
    ev.insert(QStringLiteral("bottom"), panelMargins(panel).bottom());
    emit shotCameraEdited(ev);
    m_canvas->setFocus();
}

void StoryboardPage::setStageLive(const QMargins &margins, int activeSide)
{
    const shotcam::Stage stage = stageFor(currentPanel());
    // Whole px, never inside the frame, the stage at most the canvas's cap.
    const int roomX = qMax(0, stagemargin::kMaxSide - stage.frame.width());
    const int roomY = qMax(0, stagemargin::kMaxSide - stage.frame.height());
    QMargins m(qMax(0, margins.left()), qMax(0, margins.top()), qMax(0, margins.right()),
               qMax(0, margins.bottom()));
    if (m.left() + m.right() > roomX) {
        if (activeSide == 0) {
            m.setLeft(roomX - m.right());
        } else if (activeSide == 2) {
            m.setRight(roomX - m.left());
        } else {
            m.setLeft(roomX / 2);
            m.setRight(roomX - roomX / 2);
        }
    }
    if (m.top() + m.bottom() > roomY) {
        if (activeSide == 1) {
            m.setTop(roomY - m.bottom());
        } else if (activeSide == 3) {
            m.setBottom(roomY - m.top());
        } else {
            m.setTop(roomY / 2);
            m.setBottom(roomY - roomY / 2);
        }
    }
    m_stageLive = QMargins(qMax(0, m.left()), qMax(0, m.top()), qMax(0, m.right()), qMax(0, m.bottom()));
    if (activeSide >= 0)
        m_stageSide = activeSide;
    m_canvas->setStageModeMargins(m_stageLive);
    if (m_syncStageBar)
        m_syncStageBar();
}

void StoryboardPage::applyStageField(int side, int value)
{
    if (!m_stageLinked) {
        setStageLive(withSide(m_stageLive, side, value), side);
        return;
    }
    // The same share of the frame on every side.
    const QSize frame = stageFor(currentPanel()).frame;
    const double share = value / double(qMax(1, side % 2 == 0 ? frame.width() : frame.height()));
    const int across = qRound(share * frame.width()), down = qRound(share * frame.height());
    setStageLive(QMargins(across, down, across, down), side);
}

// The undo step's work: this panel's rectangle, and everything drawn from it.
void StoryboardPage::applyPanelMargin(Panel *panel, const QMargins &margin)
{
    if (!panel)
        return;
    const bool onCanvas = panel == currentPanel();
    if (onCanvas && m_canvas)
        m_canvas->stageWillChange();
    // A fixture's panel, at the project's stage by its pixels, says so first; a real
    // panel already holds this.
    const QMargins before = panelMargins(panel);
    if (!panel->ownMargin)
        panel->margin = before;
    const QSize frame = stageFor(panel).frame;
    panel->marginTo(margin, QSize(frame.width() + margin.left() + margin.right(),
                                  frame.height() + margin.top() + margin.bottom()));
    panel->settleMargin(m_stageMargin);
    // Its 3D layers' pictures are their models drawn FOR A STAGE (round 3B): drawn again for this one.
    redraw3DLayers(panel);
    if (onCanvas) {
        reopenCurrentPanel(); // its full images, at the new stage
        if (m_canvas)
            m_canvas->stageChanged();
    }
    if (m_animatic) { // Playback Mode kept, its picture shown again (round PM-b, the user's answer 4)
        m_animatic->stopForEdit();
        m_animatic->refreshThumbnails();
        m_animatic->refreshPreviewPicture();
    }
    updateOnionGhost();
    updateLightTable();
    Scene *scene = nullptr;
    for (Scene *s : std::as_const(m_scenes))
        if (s->panels.contains(panel))
            scene = s;
    refreshCameraViews(scene);
    refreshCurrentThumbNow();
}

// --- Grow to fit this move (batch 6d, Q9, Figma MARGIN-2) ---------------------------
// The camera plays as keyed; where its shot leaves a panel's art, the band each
// side needs is worked out from the frames over that panel and its layers' depths,
// and given in one undo step, the Stage Margin step.

QString StoryboardPage::growToFitText(int sceneIndex, int panelIndex, QMargins *grow) const
{
    const Scene *scene = m_scenes.value(sceneIndex);
    const Panel *panel = scene ? scene->panels.value(panelIndex) : nullptr;
    if (!panel)
        return QString();
    const shotcam::ArtExit exit =
        shotcam::artExit(*scene, panelIndex, cameraFps(), sceneFilmStart(sceneIndex), stageFor(panel));
    if (!exit.leaves() || exit.grow.isNull())
        return QString();
    if (grow)
        *grow = exit.grow;
    QStringList sides;
    const QStringList names{QStringLiteral("left"), QStringLiteral("top"), QStringLiteral("right"),
                            QStringLiteral("bottom")};
    const int px[4] = {exit.grow.left(), exit.grow.top(), exit.grow.right(), exit.grow.bottom()};
    QVector<int> which;
    for (int i = 0; i < 4; ++i)
        if (px[i] > 0)
            which.append(i);
    const QString panelName = QStringLiteral("Panel %1").arg(panelIndex + 1);
    if (which.size() == 1)
        return QStringLiteral("Grow %1's %2 margin by %3 px to fit this move")
            .arg(panelName, names.at(which.first()))
            .arg(px[which.first()]);
    for (int i : which)
        sides << QStringLiteral("%1 %2 px").arg(names.at(i)).arg(px[i]);
    return QStringLiteral("Grow %1's margins to fit this move (%2)").arg(panelName, sides.join(QStringLiteral(", ")));
}

void StoryboardPage::growPanelToFit(int sceneIndex, int panelIndex)
{
    Scene *scene = m_scenes.value(sceneIndex);
    Panel *panel = scene ? scene->panels.value(panelIndex) : nullptr;
    QMargins grow;
    if (!panel || !m_undoStack || growToFitText(sceneIndex, panelIndex, &grow).isEmpty())
        return;
    if (refuseShotsEdit()) // Q8: a margin is the SHOTS track's
        return;
    // The Move tool keeps its box up all the time, and a box is "an edit": at 2:21 of
    // the trial Grow to fit was refused for a box nobody had touched, the note was up
    // 1.5 s, and the Ctrl+Z that followed undid a layer depth instead. A box that has
    // not been changed holds nothing (the user's decision, 2026-11-10): it is dropped,
    // the stage grows, and the box is lifted again below. One that HAS been changed
    // is still refused: growing would drop the transform.
    bool reliftBox = false;
    if (panel == currentPanel()) {
        QString active;
        if (hasActiveEdit(&active)) {
            if (!m_canvas || !m_canvas->transformUntouched()) {
                sayWarning(QStringLiteral("Finish %1 before changing the stage.").arg(active));
                return;
            }
            reliftBox = true;
        }
        leaveStageMode(false);
    }
    const QMargins before = panelMargins(panel);
    const QMargins after = grownMargins(panel, grow);
    if (after == before)
        return;
    const QString text = QStringLiteral("Stage Margin (Panel %1)").arg(panelIndex + 1);
    m_undoStack->push(new PanelStageCommand(this, panel, before, after, text));
    if (reliftBox) // the stage's change dropped the untouched box: around the art again
        m_canvas->resetTransformBox();
    QVariantMap ev{{QStringLiteral("what"), QStringLiteral("Grow to Fit: ") + text},
                   {QStringLiteral("left"), after.left()},
                   {QStringLiteral("top"), after.top()},
                   {QStringLiteral("right"), after.right()},
                   {QStringLiteral("bottom"), after.bottom()}};
    emit shotCameraEdited(ev);
}

// A panel's margins grown by `grow`, the stage at most the canvas's cap, as Stage mode
// keeps it.
QMargins StoryboardPage::grownMargins(const Panel *panel, const QMargins &grow) const
{
    const QMargins before = panelMargins(panel);
    const QSize frame = stageFor(panel).frame;
    QMargins after = before + grow;
    const int roomX = qMax(0, stagemargin::kMaxSide - frame.width());
    const int roomY = qMax(0, stagemargin::kMaxSide - frame.height());
    if (after.left() + after.right() > roomX)
        after.setRight(qMax(0, roomX - after.left()));
    if (after.top() + after.bottom() > roomY)
        after.setBottom(qMax(0, roomY - after.top()));
    return after;
}

// --- Grow all / start the move here (batch E, Figma E-1; the trial's "a framing held over
// panels with no margin has to be grown one panel at a time") ----------------------------

bool StoryboardPage::moveExitsAt(int sceneIndex, int panelIndex, MoveExits *out) const
{
    const Scene *scene = m_scenes.value(sceneIndex);
    if (!scene || panelIndex < 0 || panelIndex >= scene->panels.size())
        return false;
    const int fps = cameraFps();
    const int film = sceneFilmStart(sceneIndex);
    const shotcam::ArtExit exit = shotcam::artExit(*scene, panelIndex, fps, film, stageFor(scene->panels.at(panelIndex)));
    if (!exit.leaves())
        return false;
    // The live keys by their frames; the span around the panel's first frame off the art.
    QVector<QPair<double, int>> keys;
    for (int k = 0; k < scene->camera.keys.size(); ++k) {
        const double f = shotcam::keyFrame(*scene, scene->camera.keys.at(k), fps, film);
        if (f >= 0)
            keys.append({f, k});
    }
    std::sort(keys.begin(), keys.end());
    const double at = shotcam::panelStartFrame(*scene, panelIndex, fps) + exit.first;
    MoveExits m;
    m.fromFrame = 0;
    m.toFrame = shotcam::sceneFrameCount(*scene, fps);
    for (const auto &k : keys) {
        if (k.first <= at + 0.5) {
            m.fromKey = k.second;
            m.fromFrame = k.first;
        } else {
            m.toKey = k.second;
            m.toFrame = k.first;
            break;
        }
    }
    for (int j = 0; j < scene->panels.size(); ++j) {
        const shotcam::ArtExit e = shotcam::artExit(*scene, j, fps, film, stageFor(scene->panels.at(j)));
        if (!e.leaves() || e.grow.isNull())
            continue;
        const int start = shotcam::panelStartFrame(*scene, j, fps);
        if (start + e.last >= m.fromFrame - 0.5 && start + e.first <= m.toFrame + 0.5)
            m.panels.append(j);
    }
    if (m.panels.isEmpty())
        return false;
    *out = m;
    return true;
}

QString StoryboardPage::growAllToFitText(int sceneIndex, int panelIndex) const
{
    MoveExits m;
    if (!moveExitsAt(sceneIndex, panelIndex, &m) || m.panels.size() < 2)
        return QString();
    return QStringLiteral("Grow all %1 panels to fit this move").arg(m.panels.size());
}

// Offered when the move has panels after the last one it leaves, before its end: there a
// key holding the move's first framing starts it, and the panels before keep that framing.
QString StoryboardPage::startMoveHereText(int sceneIndex, int panelIndex, int *startPanel) const
{
    MoveExits m;
    if (!moveExitsAt(sceneIndex, panelIndex, &m) || m.fromKey < 0 || m.toKey < 0)
        return QString();
    const Scene *scene = m_scenes.at(sceneIndex);
    const int fps = cameraFps();
    const int n = m.panels.last() + 1;
    if (n >= scene->panels.size())
        return QString();
    const int nStart = shotcam::panelStartFrame(*scene, n, fps);
    if (nStart <= m.fromFrame + 0.5 || nStart >= m.toFrame - 0.5)
        return QString();
    int first = 0; // the panel the move starts on
    for (int j = 0; j < scene->panels.size(); ++j)
        if (shotcam::panelStartFrame(*scene, j, fps) <= m.fromFrame + 0.5)
            first = j;
    if (startPanel)
        *startPanel = n;
    const QString keep = first == n - 1
        ? QStringLiteral("Panel %1 keeps the base framing").arg(first + 1)
        : QStringLiteral("Panels %1 to %2 keep the base framing").arg(first + 1).arg(n);
    return QStringLiteral("Start the move at Panel %1 (%2)").arg(n + 1).arg(keep);
}

void StoryboardPage::growAllToFit(int sceneIndex, int panelIndex)
{
    MoveExits m;
    if (!m_undoStack || growAllToFitText(sceneIndex, panelIndex).isEmpty()
        || !moveExitsAt(sceneIndex, panelIndex, &m))
        return;
    if (refuseShotsEdit()) // Q8: a margin is the SHOTS track's
        return;
    Scene *scene = m_scenes.at(sceneIndex);
    // The current panel among them: its box as for Grow (an untouched box is dropped and
    // lifted again; a changed one refuses).
    bool reliftBox = false;
    for (int j : std::as_const(m.panels))
        if (scene->panels.at(j) == currentPanel()) {
            QString active;
            if (hasActiveEdit(&active)) {
                if (!m_canvas || !m_canvas->transformUntouched()) {
                    sayWarning(QStringLiteral("Finish %1 before changing the stage.").arg(active));
                    return;
                }
                reliftBox = true;
            }
            leaveStageMode(false);
        }
    QVector<QPair<Panel *, QPair<QMargins, QMargins>>> steps;
    for (int j : std::as_const(m.panels)) {
        QMargins grow;
        if (growToFitText(sceneIndex, j, &grow).isEmpty())
            continue;
        Panel *panel = scene->panels.at(j);
        const QMargins before = panelMargins(panel), after = grownMargins(panel, grow);
        if (after != before)
            steps.append({panel, {before, after}});
    }
    if (steps.isEmpty())
        return;
    const QString text = QStringLiteral("Stage Margin (%1 panels)").arg(steps.size());
    m_undoStack->beginMacro(text);
    for (const auto &s : std::as_const(steps))
        m_undoStack->push(new PanelStageCommand(this, s.first, s.second.first, s.second.second,
                                                QStringLiteral("Stage Margin (Panel %1)")
                                                    .arg(scene->panels.indexOf(s.first) + 1)));
    m_undoStack->endMacro();
    if (reliftBox)
        m_canvas->resetTransformBox();
    emit shotCameraEdited(QVariantMap{{QStringLiteral("what"), QStringLiteral("Grow All to Fit: ") + text}});
}

void StoryboardPage::startMoveHere(int sceneIndex, int panelIndex)
{
    int n = -1;
    MoveExits m;
    if (!m_undoStack || startMoveHereText(sceneIndex, panelIndex, &n).isEmpty()
        || !moveExitsAt(sceneIndex, panelIndex, &m) || refuseCameraEdit())
        return;
    Scene *scene = m_scenes.at(sceneIndex);
    const shotcam::CameraKey &from = scene->camera.keys.at(m.fromKey);
    shotcam::SceneCamera after = scene->camera;
    after.keys.append(shotcam::makeKey(*scene, n, 0, cameraFps(), from.state, from.ease));
    pushCameraEdit(scene, scene->camera, after, QStringLiteral("Start Move at Panel %1").arg(n + 1));
}

void StoryboardPage::addMoveFitEntries(QMenu *menu, int sceneIndex, int panelIndex)
{
    const QString growAll = growAllToFitText(sceneIndex, panelIndex);
    const QString start = startMoveHereText(sceneIndex, panelIndex);
    if (!growAll.isEmpty()) {
        QAction *a = menu->addAction(growAll);
        a->setObjectName(QStringLiteral("cameraGrowAllToFit"));
        connect(a, &QAction::triggered, this, [this, sceneIndex, panelIndex] { growAllToFit(sceneIndex, panelIndex); });
        if (shotsLocked())
            sankoGreyWithReason(menu, a, QStringLiteral("The SHOTS track is locked."));
    }
    if (!start.isEmpty()) {
        menu->addSeparator();
        QAction *a = menu->addAction(start);
        a->setObjectName(QStringLiteral("cameraStartMoveHere"));
        connect(a, &QAction::triggered, this, [this, sceneIndex, panelIndex] { startMoveHere(sceneIndex, panelIndex); });
        if (cameraLocked())
            sankoGreyWithReason(menu, a, QStringLiteral("The CAMERA track is locked."));
    }
}

QVariantMap StoryboardPage::stageBarStateForTest() const
{
    QVariantMap m;
    m.insert(QStringLiteral("on"), m_stageModeOn);
    m.insert(QStringLiteral("visible"), m_stagePanel && m_stagePanel->isVisible());
    m.insert(QStringLiteral("cameraBarVisible"), m_cameraPanel && m_cameraPanel->isVisible());
    m.insert(QStringLiteral("left"), m_stageLive.left());
    m.insert(QStringLiteral("top"), m_stageLive.top());
    m.insert(QStringLiteral("right"), m_stageLive.right());
    m.insert(QStringLiteral("bottom"), m_stageLive.bottom());
    m.insert(QStringLiteral("side"), m_stageSide);
    m.insert(QStringLiteral("linked"), m_stageLinked);
    if (m_stagePanel) {
        for (QLabel *l : m_stagePanel->findChildren<QLabel *>())
            if (!l->objectName().isEmpty())
                m.insert(l->objectName(), l->text());
        for (QLineEdit *e : m_stagePanel->findChildren<QLineEdit *>())
            m.insert(e->objectName(), e->text());
        m.insert(QStringLiteral("width"), m_stagePanel->width());
        m.insert(QStringLiteral("height"), m_stagePanel->height());
    }
    return m;
}

void StoryboardPage::projectMarginMoved(const QSize &newSize, const QPoint &offset)
{
    m_projectCanvasSize = newSize;
    // The keys' space moved with it, and every panel's own shift the other way: on
    // the canvas nothing is anywhere else.
    if (m_panelClipboard)
        m_panelClipboard->settleMargin(m_stageMargin);
    if (m_canvas) {
        m_canvas->perspective()->translateAll(QPointF(offset));
        m_canvas->perspectiveFollowPanel();
        m_canvas->update();
    }
    refreshCameraViews(currentScene());
}

void StoryboardPage::onShotCameraEdit(const shotcam::CameraState &state, int kind)
{
    Scene *scene = nullptr;
    int pi = 0, frame = 0;
    if (!cameraTarget(&scene, &pi, &frame) || !m_undoStack || refuseCameraEdit())
        return;
    const int fps = cameraFps();
    const int live = shotcam::liveKeyCount(*scene, cameraFps(), filmStartOf(scene));
    const shotcam::SceneCamera before = scene->camera;
    shotcam::SceneCamera after = before;
    // Dragged on this panel's stage; the keys are in their one space (batch 6c).
    const shotcam::CameraState keyState = shotcam::toCameraSpace(*scene->panels.at(pi), state);
    if (!m_cameraAnimate) {
        if (live >= 2) { // the canvas refuses first; this is the backstop
            sayWarning(QStringLiteral("Turn on Animate to change the camera at this point."));
            return;
        }
        // THE SCENE'S SINGLE FRAMING: one key, on its first frame. Inert keys
        // (a deleted panel's, its delete still in the history) are kept.
        shotcam::Ease ease = shotcam::Ease::EaseInOut;
        after.keys.clear();
        for (const shotcam::CameraKey &key : before.keys) {
            if (shotcam::keyFrame(*scene, key, fps, filmStartOf(scene)) < 0.0)
                after.keys.append(key);
            else
                ease = key.ease;
        }
        after.keys.append(shotcam::makeKey(*scene, 0, 0, fps, keyState, ease));
    } else {
        const int at = shotcam::keyIndexAtFrame(
            *scene, cameraSceneFrame(scene, pi, frame), fps, filmStartOf(scene));
        if (at >= 0)
            after.keys[at].state = keyState;
        else
            after.keys.append(shotcam::makeKey(*scene, pi, frame, fps, keyState));
    }
    const QString text = kind == DrawingCanvas::ShotCameraZoom
        ? QStringLiteral("Zoom Camera")
        : (kind == DrawingCanvas::ShotCameraRotate ? QStringLiteral("Rotate Camera")
                                                   : QStringLiteral("Move Camera"));
    pushCameraEdit(scene, before, after, text);
}

void StoryboardPage::pushCameraEdit(Scene *scene, const shotcam::SceneCamera &before,
                                    const shotcam::SceneCamera &after,
                                    const QString &text)
{
    if (!m_undoStack || !scene)
        return;
    // Counted BEFORE the push: callers may pass scene->camera itself as
    // `before`, and the push's redo rewrites it (the hand test's Add Key
    // logged 2 -> 2 for keys that went 1 -> 2).
    int liveBefore = 0;
    for (const shotcam::CameraKey &key : before.keys)
        liveBefore += shotcam::keyFrame(*scene, key, cameraFps(), filmStartOf(scene)) >= 0.0 ? 1 : 0;
    m_undoStack->push(new CameraEditCommand(this, scene, before, after, text));
    // The Dev Recorder's shotCamEdit (MainWindow connects it when built in).
    Scene *s = nullptr;
    int pi = 0, frame = 0;
    QVariantMap ev{{QStringLiteral("what"), text},
                   {QStringLiteral("animate"), m_cameraAnimate}};
    if (cameraTarget(&s, &pi, &frame) && s == scene) {
        const shotcam::CameraState now =
            shotcam::evaluateAtPanel(*scene, pi, frame, cameraFps(), filmStartOf(scene));
        ev.insert(QStringLiteral("frame"), cameraSceneFrame(scene, pi, frame));
        ev.insert(QStringLiteral("x"), now.cx);
        ev.insert(QStringLiteral("y"), now.cy);
        ev.insert(QStringLiteral("zoom"), now.zoom);
        ev.insert(QStringLiteral("rotation"), now.rotation);
        // Phase 2E: whether the key at this frame (if one) is pinned.
        const int at = shotcam::keyIndexAtFrame(*scene, cameraSceneFrame(scene, pi, frame),
                                                cameraFps(), filmStartOf(scene));
        ev.insert(QStringLiteral("pinned"), at >= 0 && scene->camera.keys.at(at).pinned);
    }
    ev.insert(QStringLiteral("keysBefore"), liveBefore);
    ev.insert(QStringLiteral("keysAfter"), shotcam::liveKeyCount(*scene, cameraFps(), filmStartOf(scene)));
    // Phase 2E: the pinned keys among the live ones, and the stranded ones.
    int pinnedLive = 0;
    for (const shotcam::CameraKey &key : scene->camera.keys)
        if (key.pinned && shotcam::keyFrame(*scene, key, cameraFps(), filmStartOf(scene)) >= 0.0)
            ++pinnedLive;
    ev.insert(QStringLiteral("pinnedKeys"), pinnedLive);
    ev.insert(QStringLiteral("strandedKeys"),
              shotcam::strandedCount(*scene, cameraFps(), filmStartOf(scene)));
    emit shotCameraEdited(ev);
}

void StoryboardPage::applyCameraForUndo(Scene *scene, const shotcam::SceneCamera &camera)
{
    if (!scene)
        return;
    scene->camera = camera;
    refreshCameraViews(scene);
}

void StoryboardPage::refreshCameraViews(Scene *scene)
{
    if (m_canvas)
        m_canvas->refreshShotCamera();
    if (m_animatic)
        m_animatic->refreshCamera();
    if (scene && scene == currentScene()) // the strip's frame outlines
        for (int i = 0; i < scene->panels.size() && i < m_panelThumbImages.size(); ++i)
            m_panelThumbImages.at(i)->setPixmap(stripThumbPixmap(scene->panels.at(i)));
    if (m_syncCameraBar)
        m_syncCameraBar();
}

void StoryboardPage::setCameraAnimate(bool on)
{
    m_cameraAnimate = on;
    if (m_syncCameraBar)
        m_syncCameraBar();
    if (m_canvas)
        m_canvas->refreshShotCamera();
    if (m_animatic) // the CAMERA row's Animate: the same switch (Phase 1C)
        m_animatic->setCameraAnimate(on);
}

void StoryboardPage::setCameraStayInside(bool on)
{
    m_cameraStayInside = on;
    if (m_syncCameraBar)
        m_syncCameraBar();
}

void StoryboardPage::setCameraGuides(bool safeArea, bool titleSafe)
{
    m_canvas->setSafeAreaEnabled(safeArea);
    m_canvas->setTitleSafeEnabled(titleSafe);
    sankoSettings().setValue(kCameraGuidesKey,
                             (safeArea ? 1 : 0) | (titleSafe ? 2 : 0));
    if (m_syncCameraBar)
        m_syncCameraBar();
}

void StoryboardPage::loadCameraGuides()
{
    const int bits = sankoSettings().value(kCameraGuidesKey, 0).toInt();
    m_canvas->setSafeAreaEnabled(bits & 1);
    m_canvas->setTitleSafeEnabled(bits & 2);
}

bool StoryboardPage::cameraCovered() const
{
    return m_animatic && m_animatic->previewVisible();
}

void StoryboardPage::cameraAddKey()
{
    Scene *scene = nullptr;
    int pi = 0, frame = 0;
    if (cameraCovered() || !cameraTarget(&scene, &pi, &frame) || !m_undoStack
        || refuseCameraEdit())
        return;
    const int fps = cameraFps();
    if (shotcam::keyIndexAtFrame(*scene, cameraSceneFrame(scene, pi, frame), fps, filmStartOf(scene)) >= 0)
        return; // "Key set": the key is there
    shotcam::SceneCamera after = scene->camera;
    // The camera as it is at this frame: adding a key never moves the shot.
    after.keys.append(shotcam::makeKey(
        *scene, pi, frame, fps,
        shotcam::toCameraSpace(*scene->panels.at(pi),
                               shotcam::evaluateAtPanel(*scene, pi, frame, fps, filmStartOf(scene)))));
    pushCameraEdit(scene, scene->camera, after, QStringLiteral("Add Camera Key"));
}

void StoryboardPage::cameraDeleteKey()
{
    Scene *scene = nullptr;
    int pi = 0, frame = 0;
    if (cameraCovered() || !cameraTarget(&scene, &pi, &frame) || !m_undoStack)
        return;
    const int at = shotcam::keyIndexAtFrame(
        *scene, cameraSceneFrame(scene, pi, frame), cameraFps(), filmStartOf(scene));
    if (at < 0 || refuseCameraEdit())
        return;
    shotcam::SceneCamera after = scene->camera;
    after.keys.removeAt(at);
    pushCameraEdit(scene, scene->camera, after, QStringLiteral("Delete Camera Key"));
}

void StoryboardPage::cameraSetEase(shotcam::Ease ease)
{
    Scene *scene = nullptr;
    int pi = 0, frame = 0;
    if (cameraCovered() || !cameraTarget(&scene, &pi, &frame) || !m_undoStack)
        return;
    const int fps = cameraFps();
    const int at = shotcam::segmentKeyIndex(
        *scene, cameraSceneFrame(scene, pi, frame), fps, filmStartOf(scene));
    if (at < 0 || scene->camera.keys.at(at).ease == ease || refuseCameraEdit())
        return;
    // The scene's last key starts no move: its ease changes nothing.
    const QVector<double> frames = shotcam::liveKeyFrames(*scene, fps, filmStartOf(scene));
    if (qAbs(shotcam::keyFrame(*scene, scene->camera.keys.at(at), fps, filmStartOf(scene))
             - frames.last()) < 0.5)
        return;
    shotcam::SceneCamera after = scene->camera;
    after.keys[at].ease = ease;
    pushCameraEdit(scene, scene->camera, after, QStringLiteral("Camera Ease"));
}

void StoryboardPage::cameraStepKey(int direction)
{
    Scene *scene = nullptr;
    int pi = 0, frame = 0;
    if (cameraCovered() || !cameraTarget(&scene, &pi, &frame) || !m_animatic)
        return;
    const int fps = cameraFps();
    const double at = cameraSceneFrame(scene, pi, frame);
    double target = -1.0;
    for (double f : shotcam::liveKeyFrames(*scene, fps, filmStartOf(scene))) {
        if (direction < 0 && f < at - 0.5)
            target = f; // the last one before
        if (direction > 0 && f > at + 0.5) {
            target = f; // the first one after
            break;
        }
    }
    if (target < 0.0)
        return;
    cameraPlayheadTo(m_currentScene, target);
}

// The panel a scene frame falls in is selected, and the playhead put on the
// frame inside it (the Camera bar's previous / next key, and a key pressed
// on the CAMERA row).
void StoryboardPage::cameraPlayheadTo(int sceneIndex, double target)
{
    if (!m_animatic || sceneIndex < 0 || sceneIndex >= m_scenes.size())
        return;
    const Scene *scene = m_scenes.at(sceneIndex);
    if (scene->panels.isEmpty())
        return;
    const int fps = cameraFps();
    // The panel the frame falls in, and the frame inside it.
    int panelIndex = scene->panels.size() - 1;
    for (int i = 0; i < scene->panels.size(); ++i) {
        const int start = shotcam::panelStartFrame(*scene, i, fps);
        if (target < start + shotcam::panelFrames(*scene->panels.at(i), fps)) {
            panelIndex = i;
            break;
        }
    }
    const int inPanel = qMax(0, int(std::lround(
        target - shotcam::panelStartFrame(*scene, panelIndex, fps))));
    int flat = panelIndex;
    for (int s = 0; s < sceneIndex; ++s)
        flat += m_scenes.at(s)->panels.size();
    if (flat != currentFlatIndex())
        selectFlatPanel(flat);
    m_animatic->setPlayheadFrameInPanel(flat, inPanel);
}

// --- The CAMERA row (Phase 1C) ----------------------------------------------------

bool StoryboardPage::cameraLocked() const
{
    return m_animatic && m_animatic->tracks().cameraLocked;
}

bool StoryboardPage::refuseCameraEdit()
{
    if (!cameraLocked())
        return false;
    sayLocked(QStringLiteral("CAMERA track is locked"), false);
    return true;
}

bool StoryboardPage::cameraKeyLive(int sceneIndex, int keyIndex) const
{
    if (sceneIndex < 0 || sceneIndex >= m_scenes.size())
        return false;
    const Scene *scene = m_scenes.at(sceneIndex);
    return keyIndex >= 0 && keyIndex < scene->camera.keys.size()
        && shotcam::keyFrame(*scene, scene->camera.keys.at(keyIndex), cameraFps(),
                             filmStartOf(scene)) >= 0.0;
}

void StoryboardPage::cameraGoToKey(int sceneIndex, int keyIndex)
{
    if (!cameraKeyLive(sceneIndex, keyIndex))
        return;
    const Scene *scene = m_scenes.at(sceneIndex);
    cameraPlayheadTo(sceneIndex,
                     shotcam::keyFrame(*scene, scene->camera.keys.at(keyIndex), cameraFps(),
                                       filmStartOf(scene)));
}

// A key dragged to `sceneFrame` (from the scene's first frame): re-anchored
// to the panel it landed in, at the frame inside it - the scene's very end
// is its last panel's end. Its framing and ease go with it. Never onto
// another key: two keys on one frame would be one move with no length.
void StoryboardPage::cameraMoveKey(int sceneIndex, int keyIndex, int sceneFrame)
{
    if (!cameraKeyLive(sceneIndex, keyIndex) || !m_undoStack || refuseCameraEdit())
        return;
    Scene *scene = m_scenes.at(sceneIndex);
    const int fps = cameraFps();
    int panelIndex = scene->panels.size() - 1;
    for (int i = 0; i < scene->panels.size(); ++i) {
        const int start = shotcam::panelStartFrame(*scene, i, fps);
        if (sceneFrame < start + shotcam::panelFrames(*scene->panels.at(i), fps)) {
            panelIndex = i;
            break;
        }
    }
    const int inPanel = sceneFrame - shotcam::panelStartFrame(*scene, panelIndex, fps);
    for (int j = 0; j < scene->camera.keys.size(); ++j) {
        const double f = shotcam::keyFrame(*scene, scene->camera.keys.at(j), fps, filmStartOf(scene));
        if (j != keyIndex && f >= 0.0 && qAbs(f - sceneFrame) < 0.5) {
            sayWarning(QStringLiteral("Another camera key is at this frame."));
            return;
        }
    }
    const shotcam::CameraKey &key = scene->camera.keys.at(keyIndex);
    shotcam::SceneCamera after = scene->camera;
    if (key.pinned) {
        // A PINNED key dragged (Phase 2E, spec 5.1.5): its TIME moves, and
        // it stays pinned. The timeline keeps the drag inside the scene.
        shotcam::CameraKey moved = key;
        moved.time = double(filmStartOf(scene) + sceneFrame) / fps;
        if (qAbs(shotcam::keyFilmFrame(moved, fps) - shotcam::keyFilmFrame(key, fps)) < 0.5)
            return;
        after.keys[keyIndex] = moved;
        pushCameraEdit(scene, scene->camera, after, QStringLiteral("Move Camera Key"));
        cameraGoToKey(sceneIndex, keyIndex);
        return;
    }
    const shotcam::CameraKey moved =
        shotcam::makeKey(*scene, panelIndex, inPanel, fps, key.state, key.ease);
    if (moved.panelUid == key.panelUid && moved.at == key.at)
        return;
    after.keys[keyIndex] = moved;
    pushCameraEdit(scene, scene->camera, after, QStringLiteral("Move Camera Key"));
    cameraGoToKey(sceneIndex, keyIndex); // the playhead stays on the key
}

void StoryboardPage::cameraSetKeyEase(int sceneIndex, int keyIndex, shotcam::Ease ease)
{
    if (!cameraKeyLive(sceneIndex, keyIndex) || !m_undoStack || refuseCameraEdit())
        return;
    Scene *scene = m_scenes.at(sceneIndex);
    const int fps = cameraFps();
    if (scene->camera.keys.at(keyIndex).ease == ease)
        return;
    // The scene's last key starts no move: its ease changes nothing.
    const QVector<double> frames = shotcam::liveKeyFrames(*scene, fps, filmStartOf(scene));
    if (qAbs(shotcam::keyFrame(*scene, scene->camera.keys.at(keyIndex), fps, filmStartOf(scene))
             - frames.last())
        < 0.5)
        return;
    shotcam::SceneCamera after = scene->camera;
    after.keys[keyIndex].ease = ease;
    pushCameraEdit(scene, scene->camera, after, QStringLiteral("Camera Ease"));
}

void StoryboardPage::cameraDeleteKeyAt(int sceneIndex, int keyIndex)
{
    if (!cameraKeyLive(sceneIndex, keyIndex) || !m_undoStack || refuseCameraEdit())
        return;
    Scene *scene = m_scenes.at(sceneIndex);
    shotcam::SceneCamera after = scene->camera;
    after.keys.removeAt(keyIndex);
    if (m_animatic)
        m_animatic->setSelectedCameraKey(-1, -1); // its index is gone
    pushCameraEdit(scene, scene->camera, after, QStringLiteral("Delete Camera Key"));
}

// Copy Framing is not an edit (no command): the key's centre, zoom and
// rotation, for Paste Framing on another key or at the playhead.
void StoryboardPage::cameraCopyFraming(int sceneIndex, int keyIndex)
{
    if (!cameraKeyLive(sceneIndex, keyIndex))
        return;
    bool last = false;
    m_cameraFraming = m_scenes.at(sceneIndex)->camera.keys.at(keyIndex).state;
    m_hasCameraFraming = true;
    const QString header = cameraKeyHeader(sceneIndex, keyIndex, &last);
    m_cameraFramingSource = header.section(QString::fromUtf8(" \xC2\xB7 "), 0, 0).toLower();
}

void StoryboardPage::cameraPasteFraming(int sceneIndex, int keyIndex)
{
    if (!m_hasCameraFraming || !cameraKeyLive(sceneIndex, keyIndex) || !m_undoStack
        || refuseCameraEdit())
        return;
    Scene *scene = m_scenes.at(sceneIndex);
    if (scene->camera.keys.at(keyIndex).state == m_cameraFraming)
        return;
    shotcam::SceneCamera after = scene->camera;
    after.keys[keyIndex].state = m_cameraFraming;
    pushCameraEdit(scene, scene->camera, after, QStringLiteral("Paste Camera Framing"));
}

// The row's menu, off any key: a key at the PLAYHEAD (wherever the canvas
// is) - the camera as it is there (Add), or the copied framing (Paste; on
// the key already there, if there is one).
void StoryboardPage::cameraAddKeyAtPlayhead(bool paste)
{
    if (!m_animatic || !m_undoStack || (paste && !m_hasCameraFraming) || refuseCameraEdit())
        return;
    const Panel *panel = m_animatic->playheadPanel();
    for (int si = 0; si < m_scenes.size(); ++si) {
        Scene *scene = m_scenes.at(si);
        const int pi = scene->panels.indexOf(const_cast<Panel *>(panel));
        if (pi < 0)
            continue;
        const int fps = cameraFps();
        const int frame = m_animatic->playheadFrameInPanel();
        const int at = shotcam::keyIndexAtFrame(
            *scene, shotcam::panelStartFrame(*scene, pi, fps) + frame, fps, filmStartOf(scene));
        shotcam::SceneCamera after = scene->camera;
        if (at >= 0) {
            if (!paste || after.keys.at(at).state == m_cameraFraming)
                return; // Add: the key is already there
            after.keys[at].state = m_cameraFraming;
        } else {
            after.keys.append(shotcam::makeKey(
                *scene, pi, frame, fps,
                paste ? m_cameraFraming
                      : shotcam::toCameraSpace(*scene->panels.at(pi),
                                               shotcam::evaluateAtPanel(*scene, pi, frame, fps,
                                                                        filmStartOf(scene)))));
        }
        pushCameraEdit(scene, scene->camera, after,
                       paste ? QStringLiteral("Paste Camera Framing")
                             : QStringLiteral("Add Camera Key"));
        return;
    }
}

// --- The Quick Moves and the scene framing (Phase 1D) -------------------------------

const QString StoryboardPage::kCameraQuickKey = QStringLiteral("storyboard/cameraQuick");

void StoryboardPage::setQuickAmounts(const shotcam::QuickAmounts &amounts)
{
    m_quickAmounts = amounts;
    sankoSettings().setValue(kCameraQuickKey + QStringLiteral("Zoom"), amounts.zoom);
    sankoSettings().setValue(kCameraQuickKey + QStringLiteral("Move"), amounts.move);
    sankoSettings().setValue(kCameraQuickKey + QStringLiteral("Turn"), amounts.turn);
}

int StoryboardPage::sceneFilmStart(int sceneIndex) const
{
    const int fps = cameraFps();
    int film = 0;
    for (int s = 0; s < sceneIndex && s < m_scenes.size(); ++s)
        for (const Panel *p : m_scenes.at(s)->panels)
            film += shotcam::panelFrames(*p, fps);
    return film;
}

// Every evaluation passes its scene's film start (Phase 2E: a pinned key's
// frame is its film time less this).
int StoryboardPage::filmStartOf(const Scene *scene) const
{
    for (int s = 0; s < m_scenes.size(); ++s)
        if (m_scenes.at(s) == scene)
            return sceneFilmStart(s);
    return 0;
}

bool StoryboardPage::quickMovePlan(shotcam::QuickMove move, int sceneIndex, int panelIndex,
                                   QuickSpan span, QuickPlan *plan, QString *why) const
{
    const int fps = cameraFps();
    int si = sceneIndex, sp = panelIndex, ep = panelIndex;
    if (span == QuickSpan::LoopRegion) {
        int a = -1, b = -1, sa = -1, pa = -1, sb = -1, pb = -1;
        if (!m_animatic || !m_animatic->loopRegion(&a, &b) || !flatToScenePanel(a, &sa, &pa)
            || !flatToScenePanel(b, &sb, &pb) || sa != sb) {
            *why = QStringLiteral("Set a loop region inside one scene first.");
            return false;
        }
        si = sa;
        sp = pa;
        ep = pb;
    }
    if (si < 0 || si >= m_scenes.size())
        return false;
    const Scene *scene = m_scenes.at(si);
    if (sp < 0 || sp >= scene->panels.size() || ep < sp || ep >= scene->panels.size())
        return false;
    if (span == QuickSpan::ToSceneEnd)
        ep = scene->panels.size() - 1;
    plan->sceneIndex = si;
    plan->startPanel = sp;
    plan->endPanel = ep;
    plan->startFrame = shotcam::panelStartFrame(*scene, sp, fps);
    const int endFrames = shotcam::panelFrames(*scene->panels.at(ep), fps);
    plan->endFrame = shotcam::panelStartFrame(*scene, ep, fps) + endFrames;
    // START: the camera as it already is at the span's first frame.
    const shotcam::CameraState start = shotcam::evaluateAtPanel(*scene, sp, 0, fps, sceneFilmStart(si));
    // Stay inside with depth (Phase 2C): the START panel's layers that reach
    // an edge hold the frame in, as they do on the canvas.
    const shotcam::Stage stage = stageFor(scene->panels.at(sp));
    plan->frames = shotcam::quickMove(move, start, m_quickAmounts, stage, m_cameraStayInside,
                                      m_cameraStayInside
                                          ? shotcam::depthEdges(*scene->panels.at(sp))
                                          : QVector<shotcam::DepthEdge>());
    if (!plan->frames.moves) {
        *why = QStringLiteral("No room for this move: the zoom is at its limit.");
        return false;
    }
    plan->note = quickGiveWayNote(move, plan->frames, stage);
    // THE END GIVES WAY ON ITS OWN PANEL (batch 6d, MARGIN-0): over a span it lands on
    // another panel, whose stage, and whose layers' depths, may hold less. With Stay
    // inside it is held inside them, and the note says so, naming the panel.
    if (ep != sp && m_cameraStayInside) {
        const Panel &from = *scene->panels.at(sp);
        const Panel &endPanel = *scene->panels.at(ep);
        const shotcam::CameraState onEnd =
            shotcam::toPanelSpace(endPanel, shotcam::toCameraSpace(from, plan->frames.end));
        int stoppedBy = -1;
        const QVector<shotcam::DepthEdge> endEdges = shotcam::depthEdges(endPanel);
        const shotcam::CameraState held =
            shotcam::clampInside(onEnd, stageFor(&endPanel), endEdges, &stoppedBy);
        if (std::hypot(held.cx - onEnd.cx, held.cy - onEnd.cy) >= 0.5
            || held.zoom > onEnd.zoom * (1.0 + 1e-6)) {
            plan->frames.end = shotcam::toPanelSpace(from, shotcam::toCameraSpace(endPanel, held));
            const QString what = stoppedBy >= 0 && stoppedBy < endEdges.size()
                ? QChar(0x2018) + endEdges.at(stoppedBy).name + QChar(0x2019)
                    + QStringLiteral(" (%1 %) reaches its edge")
                          .arg(qRound(endEdges.at(stoppedBy).parallax * 100))
                : QStringLiteral("its stage ends there");
            plan->note += (plan->note.isEmpty() ? QString() : QStringLiteral(" "))
                + QStringLiteral("The end gave way on Panel %1: %2.").arg(ep + 1).arg(what);
        }
    }
    // The END key keeps the ease the move through its frame had.
    shotcam::Ease endEase = shotcam::Ease::EaseInOut;
    const int through = shotcam::segmentKeyIndex(*scene, plan->endFrame, fps, sceneFilmStart(si));
    if (through >= 0)
        endEase = scene->camera.keys.at(through).ease;
    // Keys inside the span, or on its ends, give way; the rest stay.
    plan->after.keys.clear();
    plan->replaced.clear();
    for (int k = 0; k < scene->camera.keys.size(); ++k) {
        const double f = shotcam::keyFrame(*scene, scene->camera.keys.at(k), fps, sceneFilmStart(si));
        if (f >= 0.0 && f > plan->startFrame - 0.5 && f < plan->endFrame + 0.5)
            plan->replaced.append(k);
        else
            plan->after.keys.append(scene->camera.keys.at(k));
    }
    // Worked out on the START panel's stage; the keys are in their one space (batch 6c).
    const Panel &startPanel = *scene->panels.at(sp);
    plan->after.keys.append(shotcam::makeKey(*scene, sp, 0, fps,
                                             shotcam::toCameraSpace(startPanel, plan->frames.start),
                                             m_quickEase));
    plan->after.keys.append(shotcam::makeKey(*scene, ep, endFrames, fps,
                                             shotcam::toCameraSpace(startPanel, plan->frames.end),
                                             endEase));
    // Any panel the move would still leave the art of (Stay inside off, or a panel in
    // the middle of the span): said, and where the offer to grow it is (batch 6d).
    const QString leaves = quickLeavesText(*plan);
    if (!leaves.isEmpty())
        plan->note += (plan->note.isEmpty() ? QString() : QStringLiteral(" "))
            + QStringLiteral("The move%1: Grow to fit is on the clip.").arg(leaves.mid(2)); // " leaves the art of ..."
    return true;
}

// THE GIVE-WAY NOTE (Phase 2C, the user's Q7; Figma 2C-4): when Stay inside
// made a Quick Move's START give way - slid back, or pushed in - it says by
// how much, and what made it: a depth layer by name, or the stage. Empty
// when the START is where it was (1D's moves that fit say nothing).
QString StoryboardPage::quickGiveWayNote(shotcam::QuickMove move,
                                         const shotcam::QuickFrames &f,
                                         const shotcam::Stage &stage) const
{
    using shotcam::QuickMove;
    const double moved =
        std::hypot(f.start.cx - f.placedStart.cx, f.start.cy - f.placedStart.cy);
    const bool pushed = f.start.zoom > f.placedStart.zoom * (1.0 + 1e-6);
    if (!f.moves || (moved < 0.5 && !pushed))
        return QString();
    const bool pan = move == QuickMove::PanLeft || move == QuickMove::PanRight;
    const bool tilt = move == QuickMove::TiltUp || move == QuickMove::TiltDown;
    const bool turn = move == QuickMove::RotateLeft || move == QuickMove::RotateRight;
    const QString dot = QStringLiteral(" ") + QChar(0x00B7) + QStringLiteral(" ");
    QString head = shotcam::quickMoveLabel(move);
    if (pan || tilt)
        head += dot + QStringLiteral("%1 px").arg(qRound(
            m_quickAmounts.move * (pan ? stage.frame.width() : stage.frame.height())
            / f.placedStart.zoom));
    QString how;
    const QString zoomText = QString::number(f.start.zoom, 'f', 2) + QChar(0x00D7);
    if (moved >= 0.5 && pushed)
        how = QStringLiteral("The start moved back %1 px and in to %2").arg(qRound(moved)).arg(zoomText);
    else if (moved >= 0.5)
        how = ((pan || tilt) ? QStringLiteral("The start moved back %1 px")
                             : QStringLiteral("The start moved %1 px"))
                  .arg(qRound(moved));
    else
        how = QStringLiteral("The start was pushed in to %1").arg(zoomText);
    const QString what = pan ? QStringLiteral("the whole pan")
        : tilt ? QStringLiteral("the whole tilt")
        : turn ? QStringLiteral("the turned frame")
        : move == QuickMove::PullOut ? QStringLiteral("the pull-out")
                                     : QStringLiteral("the move");
    const QString why = f.stoppedBy.isEmpty()
        ? QStringLiteral(" fits on the stage.")
        : QStringLiteral(" fits: ") + QChar(0x2018) + f.stoppedBy + QChar(0x2019)
            + QStringLiteral(" (%1 %) reaches the stage's edge.").arg(qRound(f.stoppedByDepth * 100));
    return head + QStringLiteral(". ") + how + QStringLiteral(" so ") + what + why;
}

void StoryboardPage::applyQuickPlan(const QuickPlan &plan)
{
    Scene *scene = m_scenes.value(plan.sceneIndex);
    if (!scene)
        return;
    pushCameraEdit(scene, scene->camera, plan.after,
                   QStringLiteral("Quick Camera Move")
                       + pinnedReplacedText(pinnedAmong(scene, plan.replaced))); // D20
}

void StoryboardPage::cameraQuickMove(shotcam::QuickMove move)
{
    clearQuickPreview();
    Scene *scene = nullptr;
    int pi = 0, frame = 0;
    if (!cameraTarget(&scene, &pi, &frame) || !m_undoStack || refuseCameraEdit())
        return;
    QuickPlan plan;
    QString why;
    if (quickMovePlan(move, m_currentScene, pi, m_quickSpan, &plan, &why)) {
        applyQuickPlan(plan);
        if (!plan.note.isEmpty())
            sayWarning(plan.note); // the move gave way, or leaves the art: otherwise than asked
    } else if (!why.isEmpty()) {
        sayWarning(why);
    }
}

// The menus' entry: "Quick Move on Panel N" moves over panel N only, whatever
// the popover's Over says (the 1D hand test: Over left at "To the scene's
// end" made the row menu's Panel 2 move run to panel 11).
void StoryboardPage::cameraQuickMoveOnPanel(shotcam::QuickMove move, int flatPanel)
{
    int si = -1, pi = -1;
    if (!flatToScenePanel(flatPanel, &si, &pi) || !m_undoStack || refuseCameraEdit())
        return;
    QuickPlan plan;
    QString why;
    if (quickMovePlan(move, si, pi, QuickSpan::ThisPanel, &plan, &why)) {
        applyQuickPlan(plan);
        if (!plan.note.isEmpty())
            sayWarning(plan.note); // the move gave way, or leaves the art: otherwise than asked
    } else if (!why.isEmpty()) {
        sayWarning(why);
    }
}

void StoryboardPage::showQuickPreview(shotcam::QuickMove move)
{
    Scene *scene = nullptr;
    int pi = 0, frame = 0;
    QuickPlan plan;
    QString why;
    if (!cameraTarget(&scene, &pi, &frame)
        || !quickMovePlan(move, m_currentScene, pi, m_quickSpan, &plan, &why)) {
        clearQuickPreview();
        return;
    }
    // The span line names the panels this move would leave the art of (batch 6d).
    if (auto *spanL = findChild<QLabel *>(QStringLiteral("camQuickSpanText")))
        spanL->setText(quickSpanText(m_currentScene, pi) + quickLeavesText(plan));
    m_quickPreviewValid = true;
    m_quickPreviewScene = plan.sceneIndex;
    const Panel &startPanel = *m_scenes.at(plan.sceneIndex)->panels.at(plan.startPanel);
    m_quickPreviewStart = shotcam::toCameraSpace(startPanel, plan.frames.start);
    m_quickPreviewEnd = shotcam::toCameraSpace(startPanel, plan.frames.end);
    if (m_canvas)
        m_canvas->refreshShotCamera();
    if (m_animatic) {
        const int film = sceneFilmStart(plan.sceneIndex);
        m_animatic->setCameraPreview(plan.sceneIndex, film + plan.startFrame,
                                     film + plan.endFrame, plan.replaced);
    }
}

void StoryboardPage::clearQuickPreview()
{
    if (m_quickPreviewValid)
        if (auto *spanL = findChild<QLabel *>(QStringLiteral("camQuickSpanText")))
            spanL->setText(quickSpanText(m_currentScene, m_currentPanel));
    m_quickPreviewValid = false;
    if (m_canvas)
        m_canvas->refreshShotCamera();
    if (m_animatic)
        m_animatic->clearCameraPreview();
}

// "over panel 3 · 00:00:06:00 – 00:00:09:00" (or "panels 2–4"): the span the
// popover's moves would cover, or why there is none.
QString StoryboardPage::quickSpanText(int sceneIndex, int panelIndex) const
{
    QuickPlan plan;
    QString why;
    if (!quickMovePlan(shotcam::QuickMove::PushIn, sceneIndex, panelIndex, m_quickSpan, &plan, &why)
        && plan.sceneIndex < 0)
        return why;
    const int fps = cameraFps();
    const int film = sceneFilmStart(plan.sceneIndex);
    int first = plan.startPanel + 1;
    for (int s = 0; s < plan.sceneIndex; ++s)
        first += m_scenes.at(s)->panels.size();
    const int last = first + (plan.endPanel - plan.startPanel);
    const QString panels = first == last ? QStringLiteral("over panel %1").arg(first)
                                         : QStringLiteral("over panels %1–%2").arg(first).arg(last);
    return QString::fromUtf8("%1 \xC2\xB7 %2 \xE2\x80\x93 %3")
               .arg(panels, shotcam::timecodeText(film + int(plan.startFrame), fps),
                    shotcam::timecodeText(film + int(plan.endFrame), fps))
        + pinnedReplacedText(pinnedAmong(m_scenes.value(plan.sceneIndex), plan.replaced)); // D20
}

// EVERY PANEL A SPAN CROSSES, CHECKED (batch 6d, MARGIN-0): the move as it would be,
// played over each of them; those whose art it would leave are named.
QString StoryboardPage::quickLeavesText(const QuickPlan &plan) const
{
    const Scene *scene = m_scenes.value(plan.sceneIndex);
    if (!scene || plan.after.keys.isEmpty())
        return QString();
    Scene trial = *scene; // the panels shared, the camera the plan's
    trial.camera = plan.after;
    const int fps = cameraFps();
    const int film = sceneFilmStart(plan.sceneIndex);
    QStringList leaving;
    for (int p = plan.startPanel; p <= plan.endPanel && p < trial.panels.size(); ++p)
        if (shotcam::artExit(trial, p, fps, film, stageFor(trial.panels.at(p))).leaves())
            leaving << QString::number(p + 1);
    trial.panels.clear(); // not the trial's to free
    if (leaving.isEmpty())
        return QString();
    return QString::fromUtf8(" \xC2\xB7 leaves the art of %1 %2")
        .arg(leaving.size() == 1 ? QStringLiteral("Panel") : QStringLiteral("Panels"),
             leaving.join(QStringLiteral(", ")));
}

void StoryboardPage::addQuickMoveEntries(QMenu *menu, const QString &title, int flatPanel)
{
    QMenu *sub = menu->addMenu(title);
    sub->setObjectName(QStringLiteral("cameraQuickMenu"));
    sub->setStyleSheet(menu->styleSheet());
    // An entry is its name (the two Rotates' sentences went in the UI tidy-up round).
    for (const QuickMoveInfo &info : kQuickMoves) {
        QAction *a = sub->addAction(quickMoveIcon(info, 16, QColor(0xcc, 0xcc, 0xcc)),
                                    shotcam::quickMoveLabel(info.move) + QLatin1Char('\t')
                                        + quickAmountText(info.move, m_quickAmounts));
        a->setObjectName(QStringLiteral("quick") + QLatin1String(info.name));
        const shotcam::QuickMove move = info.move;
        connect(a, &QAction::triggered, this,
                [this, move, flatPanel] { cameraQuickMoveOnPanel(move, flatPanel); });
    }
    sub->menuAction()->setEnabled(!cameraLocked() && flatPanel >= 0);
}

// The previous scene's camera at its last frame - or the whole canvas when it
// has no keys (*whole).
shotcam::CameraState StoryboardPage::lastFramingOf(int sceneIndex, bool *whole) const
{
    const Scene *scene = m_scenes.value(sceneIndex);
    *whole = true;
    if (!scene || scene->panels.isEmpty())
        return shotcam::CameraState();
    const int last = scene->panels.size() - 1;
    const int fps = cameraFps();
    if (shotcam::liveKeyCount(*scene, fps, sceneFilmStart(sceneIndex)) == 0)
        return shotcam::neutral(scene->panels.at(last)->cameraCanvas());
    *whole = false;
    // A framing to copy onto keys: in their one space (batch 6c).
    return shotcam::toCameraSpace(
        *scene->panels.at(last),
        shotcam::evaluateAtPanel(*scene, last, shotcam::panelFrames(*scene->panels.at(last), fps) - 1,
                                 fps, sceneFilmStart(sceneIndex)));
}

void StoryboardPage::cameraUseLastFraming(int sceneIndex)
{
    if (sceneIndex <= 0 || sceneIndex >= m_scenes.size() || !m_undoStack || refuseCameraEdit())
        return;
    Scene *scene = m_scenes.at(sceneIndex);
    bool whole = true;
    shotcam::CameraState framing = lastFramingOf(sceneIndex - 1, &whole);
    QString heldNote;
    if (!whole)
        framing = heldOnFirstPanel(sceneIndex, framing, &heldNote);
    const int fps = cameraFps();
    shotcam::SceneCamera after;
    for (const shotcam::CameraKey &key : scene->camera.keys)
        if (shotcam::keyFrame(*scene, key, fps, filmStartOf(scene)) < 0.0)
            after.keys.append(key); // inert keys stay, as with the single framing
    if (!whole) {
        const shotcam::CameraKey key = shotcam::makeKey(*scene, 0, 0, fps, framing);
        after.keys.append(key);
        // Already holds it - its one live key is that very key: no Undo step
        // that changes nothing (the clean-up hand test ran it three times).
        if (shotcam::liveKeyCount(*scene, fps, filmStartOf(scene)) == 1) {
            for (const shotcam::CameraKey &k : scene->camera.keys)
                if (shotcam::keyFrame(*scene, k, fps, filmStartOf(scene)) >= 0.0
                    && k.panelUid == key.panelUid
                    && k.at == key.at && k.state == key.state && k.ease == key.ease) {
                    sayWarning(QStringLiteral("Scene %1 already holds Scene %2's last framing.")
                                .arg(scene->number).arg(m_scenes.at(sceneIndex - 1)->number));
                    return;
                }
        }
    }
    if (whole && shotcam::liveKeyCount(*scene, fps, filmStartOf(scene)) == 0) {
        // The whole canvas already: nothing to change, and the artist is
        // told so rather than left with an entry that did nothing.
        sayWarning(QStringLiteral("Scene %1 already shows the whole canvas.").arg(scene->number));
        return;
    }
    int pinned = 0; // D20: the pinned keys it replaces, named in the undo text
    for (const shotcam::CameraKey &key : scene->camera.keys)
        if (key.pinned && shotcam::keyFrame(*scene, key, fps, filmStartOf(scene)) >= 0.0)
            ++pinned;
    pushCameraEdit(scene, scene->camera, after,
                   QStringLiteral("Use Last Framing") + pinnedReplacedText(pinned));
    if (!heldNote.isEmpty())
        sayWarning(heldNote); // the framing was held inside: otherwise than asked
}

void StoryboardPage::cameraContinue(int sceneIndex)
{
    if (sceneIndex <= 0 || sceneIndex >= m_scenes.size() || !m_undoStack || refuseCameraEdit())
        return;
    Scene *scene = m_scenes.at(sceneIndex);
    bool whole = true;
    QString heldNote;
    const shotcam::CameraState framing =
        heldOnFirstPanel(sceneIndex, lastFramingOf(sceneIndex - 1, &whole), &heldNote);
    const int fps = cameraFps();
    shotcam::SceneCamera after = scene->camera;
    const int first = shotcam::keyIndexAtFrame(*scene, 0, fps, filmStartOf(scene));
    if (first >= 0) {
        if (after.keys.at(first).state == framing) {
            // Already starts there (the round-2 hand test's silent no-op).
            sayWarning(QStringLiteral("Scene %1 already starts on Scene %2's last framing.")
                        .arg(scene->number).arg(m_scenes.at(sceneIndex - 1)->number));
            return;
        }
        after.keys[first].state = framing;
    } else {
        after.keys.append(shotcam::makeKey(*scene, 0, 0, fps, framing));
    }
    pushCameraEdit(scene, scene->camera, after, QStringLiteral("Continue Camera"));
    if (!heldNote.isEmpty())
        sayWarning(heldNote); // the framing was held inside: otherwise than asked
}

// A FRAMING COPIED ONTO A PANEL WITH LESS MARGIN (batch 6d, MARGIN-0): Use Last Framing
// and Continue Camera copy it in the keys' one space, exactly. When it stays on the art
// of the panel it came from and would leave the art of the scene's first panel, Stay
// inside holds it in, and the note says so. Anything else is the framing as it was.
shotcam::CameraState StoryboardPage::heldOnFirstPanel(int sceneIndex, const shotcam::CameraState &framing,
                                                      QString *note) const
{
    const Scene *scene = m_scenes.value(sceneIndex);
    const Scene *before = m_scenes.value(sceneIndex - 1);
    if (!m_cameraStayInside || !scene || !before || scene->panels.isEmpty() || before->panels.isEmpty())
        return framing;
    const Panel &from = *before->panels.last();
    const Panel &to = *scene->panels.first();
    const shotcam::Stage fromStage = stageFor(&from), toStage = stageFor(&to);
    const shotcam::CameraState onFrom = shotcam::toPanelSpace(from, framing);
    const shotcam::CameraState onTo = shotcam::toPanelSpace(to, framing);
    auto same = [](const shotcam::CameraState &a, const shotcam::CameraState &b) {
        return std::hypot(a.cx - b.cx, a.cy - b.cy) < 0.5 && qAbs(a.zoom - b.zoom) < 1e-6;
    };
    if (!same(shotcam::clampInside(onFrom, fromStage, shotcam::depthEdges(from)), onFrom))
        return framing; // it was off the art where it came from: kept as it is
    const shotcam::CameraState held = shotcam::clampInside(onTo, toStage, shotcam::depthEdges(to));
    if (same(held, onTo))
        return framing;
    if (note)
        *note = QStringLiteral("The framing was held inside Panel 1 of Scene %1: its stage has less margin. "
                               "Grow its margin to keep the framing as it was.")
                    .arg(scene->number);
    return shotcam::toCameraSpace(to, held);
}

// "Use Last Framing of Scene 1 (replaces 2 keys)" / "Continue Camera from
// Scene 1" (Figma 1D-4): disabled on the first scene and on a locked track.
void StoryboardPage::addSceneCameraEntries(QMenu *menu, int sceneIndex)
{
    const Scene *scene = m_scenes.value(sceneIndex);
    if (!scene)
        return;
    QAction *use = nullptr;
    QAction *cont = nullptr;
    if (sceneIndex == 0) { // short labels, greyed; why is their tooltip (2026-11-13)
        use = menu->addAction(QStringLiteral("Use Last Framing"));
        cont = menu->addAction(QStringLiteral("Continue Camera"));
        sankoGreyWithReason(menu, use, QStringLiteral("No scene before this one."));
        sankoGreyWithReason(menu, cont, QStringLiteral("No scene before this one."));
    } else {
        const int prev = m_scenes.at(sceneIndex - 1)->number;
        bool whole = true;
        lastFramingOf(sceneIndex - 1, &whole);
        const int live = shotcam::liveKeyCount(*scene, cameraFps(), filmStartOf(scene));
        int pinned = 0; // D20: the pinned keys among them, named
        for (const shotcam::CameraKey &key : scene->camera.keys)
            if (key.pinned && shotcam::keyFrame(*scene, key, cameraFps(), filmStartOf(scene)) >= 0.0)
                ++pinned;
        QString useText = QStringLiteral("Use Last Framing of Scene %1").arg(prev);
        if (whole)
            useText += QStringLiteral(" (the whole canvas)");
        else if (live > 0 && pinned == live)
            useText += pinnedReplacedText(pinned);
        else if (live > 0)
            useText += (live == 1 ? QStringLiteral(" (replaces 1 key")
                                  : QStringLiteral(" (replaces %1 keys").arg(live))
                + (pinned > 0 ? QStringLiteral(", %1 pinned)").arg(pinned) : QStringLiteral(")"));
        QString contText = QStringLiteral("Continue Camera from Scene %1").arg(prev);
        if (whole)
            contText += QStringLiteral(" (the whole canvas)");
        use = menu->addAction(useText);
        cont = menu->addAction(contText);
        use->setEnabled(!cameraLocked());
        cont->setEnabled(!cameraLocked());
        connect(use, &QAction::triggered, this, [this, sceneIndex] { cameraUseLastFraming(sceneIndex); });
        connect(cont, &QAction::triggered, this, [this, sceneIndex] { cameraContinue(sceneIndex); });
    }
    use->setObjectName(QStringLiteral("cameraUseLastFraming"));
    cont->setObjectName(QStringLiteral("cameraContinue"));
}

namespace {
// THE SCENE COLOUR MENU'S ROWS (2026-11-18, the user's Figma 619:851, drawn at 1.5x): the
// tick in its own column at the left, as on every timeline menu; each swatch, 12 px, where
// "Auto (...)" starts; its name 7 px after it; "Custom..." lined up with the swatches. Qt
// draws an action's icon in the tick's column - where the swatches sat, against the
// border - so these rows carry no icon: the menu draws each one's swatch and name itself,
// from the action's "sceneSwatch" colour, over the row Qt drew (its ground, highlight and
// tick kept). The colours are kSpeedMenuSheet's, which the menu wears.
class SceneColourMenu : public QMenu
{
public:
    using QMenu::QMenu;
    // Where every row's text starts in the item: kSpeedMenuSheet's padding-left 24 and its
    // 12 px indicator (the tick's column), which Qt keeps for a menu with checkable rows.
    static constexpr int kTextX = 24 + 12;
    static constexpr int kSwatch = 12; // 18 / 1.5
    static constexpr int kNameGap = 7; // (64 - 54) / 1.5, the swatch to its name
    // The width a row of this name needs (Qt sizes it by the name alone).
    static int rowWidth(const QFontMetrics &fm, const QString &name)
    {
        return kTextX + kSwatch + kNameGap + fm.horizontalAdvance(name) + 18; // padding-right 18
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QMenu::paintEvent(event);
        QPainter p(this);
        QFont f = font();
        f.setPixelSize(11); // QMenu::item's font-size
        p.setFont(f);
        for (QAction *a : actions()) {
            const QColor swatch = a->property("sceneSwatch").value<QColor>();
            if (!swatch.isValid())
                continue;
            const QRect r = actionGeometry(a);
            if (!r.intersects(event->rect()))
                continue;
            const bool hot = activeAction() == a && a->isEnabled();
            // Qt's text, at kTextX, under the row's own ground; its tick (left of it) kept.
            const int from = r.left() + kTextX - 2;
            p.fillRect(QRect(from, r.top(), r.right() - from + 1, r.height()),
                       hot ? QColor(0x26, 0x26, 0x26) : QColor(0x16, 0x16, 0x16));
            const QRect sw(r.left() + kTextX, r.top() + (r.height() - kSwatch) / 2, kSwatch, kSwatch);
            p.fillRect(sw, swatch);
            p.setPen(!a->isEnabled() ? QColor(0x5c, 0x5c, 0x62)
                     : a->isChecked() ? QColor(0x7c, 0x6e, 0xf6)
                     : hot            ? QColor(Qt::white)
                                      : QColor(0xcc, 0xcc, 0xcc));
            const int nameX = sw.left() + kSwatch + kNameGap;
            p.drawText(QRect(nameX, r.top(), qMax(0, r.right() - nameX), r.height()),
                       Qt::AlignVCenter | Qt::AlignLeft, a->text());
        }
    }
};
} // namespace

void StoryboardPage::onSceneMenu(int sceneIndex, const QPoint &globalPos)
{
    const Scene *scene = m_scenes.value(sceneIndex);
    if (!scene)
        return;
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("sceneMenu"));
    menu.setStyleSheet(SankoTimelineTheme::kSpeedMenuSheet
                       + QStringLiteral("QMenu::item:disabled { color: #5c5c62; }"
                                        "QMenu::separator { height: 1px; background: #2a2a2a; "
                                        "margin: 4px 0; }"));
    QAction *title = menu.addAction(
        cameraLocked() ? QStringLiteral("The CAMERA track is locked")
                       : (scene->location.isEmpty()
                              ? QStringLiteral("Scene %1").arg(scene->number)
                              : QString::fromUtf8("Scene %1 \xC2\xB7 %2").arg(scene->number).arg(scene->location)));
    title->setObjectName(QStringLiteral("sceneMenuHeader"));
    title->setEnabled(false);
    menu.addSeparator();
    { // THE SCENE LENGTH LOCK (batch F1, Figma F-1): one undo step, either way
        const int fps = cameraFps();
        const int frames = shotcam::sceneFrameCount(*scene, fps);
        QAction *lock = menu.addAction(
            (scene->lengthLocked ? QStringLiteral("Unlock Scene Length (%1 %2 %3 f)")
                                 : QStringLiteral("Lock Scene Length (%1 %2 %3 f)"))
                .arg(shotcam::lengthText(frames, fps)).arg(QChar(0x00B7)).arg(frames));
        lock->setObjectName(QStringLiteral("sceneLengthLock"));
        connect(lock, &QAction::triggered, this, [this, sceneIndex] { toggleSceneLengthLock(sceneIndex); });
        // LOCK ALL / UNLOCK ALL (batch F2, decision 5: here and in the Edit menu only).
        QAction *lockAll = menu.addAction(QStringLiteral("Lock All Scene Lengths"));
        lockAll->setObjectName(QStringLiteral("sceneLockAll"));
        lockAll->setEnabled(anySceneLengthLocked(false));
        connect(lockAll, &QAction::triggered, this, [this] { setAllSceneLengthsLocked(true); });
        QAction *unlockAll = menu.addAction(QStringLiteral("Unlock All Scene Lengths"));
        unlockAll->setObjectName(QStringLiteral("sceneUnlockAll"));
        unlockAll->setEnabled(anySceneLengthLocked(true));
        connect(unlockAll, &QAction::triggered, this, [this] { setAllSceneLengthsLocked(false); });
        // END SCENE AT PLAYHEAD (batch F2): with the time it would end at; when it cannot,
        // just its name, greyed, and why as its tooltip (the user's rule, 2026-11-13).
        const QString blocker = shotsLocked() ? QStringLiteral("The SHOTS track is locked.")
                                              : endSceneAtPlayheadBlocker(sceneIndex);
        const int playhead = playheadFilmFrame();
        QAction *endAt = menu.addAction(
            blocker.isEmpty() ? QStringLiteral("End Scene at Playhead (%1)").arg(shotcam::timecodeText(playhead, fps))
                              : QStringLiteral("End Scene at Playhead"));
        endAt->setObjectName(QStringLiteral("sceneEndAtPlayhead"));
        sankoGreyWithReason(&menu, endAt, blocker, !blocker.isEmpty());
        connect(endAt, &QAction::triggered, this, [this, sceneIndex] { endSceneAtPlayhead(sceneIndex); });
        menu.addSeparator();
    }
    { // THE SCENE'S COLOUR (batch E, Figma E-1): Auto (the set's colour at its place), the
      // eight swatches, Custom... - as a layer's Change Layer Color; the choice ticked.
        // Its rows laid out as the user's Figma 619:851 (SceneColourMenu, above).
        auto *colors = new SceneColourMenu(QStringLiteral("Scene Colour"), &menu);
        menu.addMenu(colors);
        colors->setObjectName(QStringLiteral("sceneColorMenu"));
        colors->setStyleSheet(menu.styleSheet());
        QFont itemFont = colors->font();
        itemFont.setPixelSize(11);
        const QFontMetrics itemMetrics(itemFont);
        int widest = 0;
        QAction *autoAct = colors->addAction(
            QStringLiteral("Auto (%1)").arg(QString::fromLatin1(scenecolor::autoSwatch(sceneIndex).name)));
        autoAct->setObjectName(QStringLiteral("sceneColorAuto"));
        autoAct->setCheckable(true);
        autoAct->setChecked(scene->colorTag.isEmpty());
        connect(autoAct, &QAction::triggered, this, [this, sceneIndex] { setSceneColor(sceneIndex, QString()); });
        for (const scenecolor::Swatch &s : scenecolor::kSet) {
            const QString tag = scenecolor::tagOf(QColor(s.rgb));
            QAction *a = colors->addAction(QString::fromLatin1(s.name));
            a->setProperty("sceneSwatch", QColor(s.rgb)); // drawn by SceneColourMenu, not as an icon
            widest = qMax(widest, SceneColourMenu::rowWidth(itemMetrics, a->text()));
            a->setObjectName(QStringLiteral("sceneColorSwatch"));
            a->setCheckable(true);
            a->setChecked(scene->colorTag.compare(tag, Qt::CaseInsensitive) == 0);
            connect(a, &QAction::triggered, this, [this, sceneIndex, tag] { setSceneColor(sceneIndex, tag); });
        }
        colors->addSeparator();
        // Qt sizes each row by its text alone: the swatch rows need their swatch's room too.
        colors->setMinimumWidth(widest + 2); // + the menu's 1 px border each side
        QAction *custom = colors->addAction(QStringLiteral("Custom..."));
        custom->setObjectName(QStringLiteral("sceneColorCustom"));
        connect(custom, &QAction::triggered, this, [this, sceneIndex] {
            const Scene *s = m_scenes.value(sceneIndex);
            if (!s)
                return;
            const QColor start = scenecolor::colorOf(*s, sceneIndex);
            const QColor c = m_sceneColorPickForTest
                ? m_sceneColorPickForTest(start)
                : SankoColorPicker::getColor(start, this, QStringLiteral("Scene Colour"));
            if (c.isValid())
                setSceneColor(sceneIndex, scenecolor::tagOf(c));
        });
        menu.addSeparator();
    }
    addSceneCameraEntries(&menu, sceneIndex);
    if (m_clipMenuHookForTest) {
        m_clipMenuHookForTest(&menu);
        return;
    }
    menu.exec(globalPos);
}

// --- Pinned keys (Phase 2E) ------------------------------------------------------

namespace {
// The panel a scene frame falls in (the scene's very end: its last panel).
int panelAtSceneFrame(const Scene &scene, double sceneFrame, int fps)
{
    for (int i = 0; i < scene.panels.size(); ++i)
        if (sceneFrame < shotcam::panelStartFrame(scene, i, fps)
                + shotcam::panelFrames(*scene.panels.at(i), fps))
            return i;
    return int(scene.panels.size()) - 1;
}
} // namespace

// The bar's Pin toggle: the key at the playhead, pinned or unpinned.
void StoryboardPage::cameraTogglePin()
{
    Scene *scene = nullptr;
    int pi = 0, frame = 0;
    if (cameraCovered() || !cameraTarget(&scene, &pi, &frame) || !m_undoStack)
        return;
    const int at = shotcam::keyIndexAtFrame(*scene, cameraSceneFrame(scene, pi, frame),
                                            cameraFps(), filmStartOf(scene));
    if (at < 0)
        return;
    cameraPinKey(int(m_scenes.indexOf(scene)), at, !scene->camera.keys.at(at).pinned);
}

// Pin: the key holds the film time of the frame it is on, so its framing
// shows from the same frame (pk4), and a retime slides the drawings under
// it. Unpin: anchored to the panel under it NOW, at the frame inside it -
// after a retime that is the new panel (pk4's control), which is the point
// of unpinning there. The framing and ease go with it either way.
void StoryboardPage::cameraPinKey(int sceneIndex, int keyIndex, bool pin)
{
    if (!cameraKeyLive(sceneIndex, keyIndex) || !m_undoStack || refuseCameraEdit())
        return;
    Scene *scene = m_scenes.at(sceneIndex);
    const int fps = cameraFps();
    const shotcam::CameraKey key = scene->camera.keys.at(keyIndex);
    if (key.pinned == pin)
        return;
    const int f = int(std::lround(shotcam::keyFrame(*scene, key, fps, filmStartOf(scene))));
    // Two keys on one frame meet only through a retime (spec 5.2); pinning
    // or unpinning one of such a pair would make two of one kind there - a
    // move with no length - so it is refused as the drag onto a key is.
    for (int j = 0; j < scene->camera.keys.size(); ++j) {
        const double g = shotcam::keyFrame(*scene, scene->camera.keys.at(j), fps, filmStartOf(scene));
        if (j != keyIndex && g >= 0.0 && qAbs(g - f) < 0.5) {
            sayWarning(QStringLiteral("Another camera key is at this frame."));
            return;
        }
    }
    shotcam::CameraKey changed;
    if (pin) {
        changed = shotcam::makePinnedKey(filmStartOf(scene) + f, fps, key.state, key.ease);
    } else {
        const int panelIndex = panelAtSceneFrame(*scene, f, fps);
        changed = shotcam::makeKey(*scene, panelIndex,
                                   f - shotcam::panelStartFrame(*scene, panelIndex, fps), fps,
                                   key.state, key.ease);
    }
    shotcam::SceneCamera after = scene->camera;
    after.keys[keyIndex] = changed;
    pushCameraEdit(scene, scene->camera, after,
                   pin ? QStringLiteral("Pin Camera Key") : QStringLiteral("Unpin Camera Key"));
}

// M while the film plays (D19, the user's Q1): one pinned key at the
// PLAYING frame, holding the camera as it is there - the beats tapped in;
// paused, nothing. A frame that has a key already takes no second one. The
// lock refuses it, as every key edit. The note at the pointer is the mark's
// receipt: the preview covers the canvas while the film plays.
void StoryboardPage::cameraMarkKey()
{
    if (!m_animatic || !m_animatic->isPlaying() || !m_undoStack || refuseCameraEdit())
        return;
    const Panel *panel = m_animatic->playheadPanel();
    const int frame = m_animatic->playheadFrameInPanel(); // read once: the frame the press lands on
    for (int si = 0; si < m_scenes.size(); ++si) {
        Scene *scene = m_scenes.at(si);
        const int pi = int(scene->panels.indexOf(const_cast<Panel *>(panel)));
        if (pi < 0)
            continue;
        const int fps = cameraFps();
        const int filmStart = sceneFilmStart(si);
        const double sceneFrame = shotcam::panelStartFrame(*scene, pi, fps) + frame;
        if (shotcam::keyIndexAtFrame(*scene, sceneFrame, fps, filmStart) >= 0)
            return;
        shotcam::SceneCamera after = scene->camera;
        after.keys.append(shotcam::makePinnedKey(
            filmStart + sceneFrame, fps,
            shotcam::toCameraSpace(*scene->panels.at(pi),
                                   shotcam::evaluateAtPanel(*scene, pi, frame, fps, filmStart))));
        pushCameraEdit(scene, scene->camera, after, QStringLiteral("Mark Camera Key"));
        sayNote(QStringLiteral("Camera key marked at %1")
                    .arg(shotcam::timecodeText(filmStart + int(sceneFrame), fps)));
        return;
    }
}

bool StoryboardPage::cameraKeyStranded(int sceneIndex, int keyIndex) const
{
    if (sceneIndex < 0 || sceneIndex >= m_scenes.size())
        return false;
    const Scene *scene = m_scenes.at(sceneIndex);
    return keyIndex >= 0 && keyIndex < scene->camera.keys.size()
        && shotcam::isStranded(*scene, scene->camera.keys.at(keyIndex), cameraFps(),
                               filmStartOf(scene));
}

// A stranded key's menu (Figma 2E-2): where it is, Unpin to the scene's
// edge nearest its time (the last panel's last frame, or the first panel's
// first), Delete. Locked: the lock's header, both disabled.
void StoryboardPage::onStrandedKeyMenu(int sceneIndex, int keyIndex, const QPoint &globalPos)
{
    const Scene *scene = m_scenes.at(sceneIndex);
    const bool locked = cameraLocked();
    const bool before = shotcam::keyFilmFrame(scene->camera.keys.at(keyIndex), cameraFps())
        < filmStartOf(scene);
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("cameraStrandedMenu"));
    menu.setStyleSheet(SankoTimelineTheme::kSpeedMenuSheet
                       + QStringLiteral("QMenu::item:disabled { color: #5c5c62; }"
                                        "QMenu::separator { height: 1px; background: #2a2a2a; "
                                        "margin: 4px 0; }"));
    QAction *title = menu.addAction(
        locked ? QStringLiteral("The CAMERA track is locked")
               : QString::fromUtf8("Pinned key of scene %1 \xC2\xB7 outside the scene")
                     .arg(scene->number));
    title->setObjectName(QStringLiteral("cameraStrandedHeader"));
    title->setEnabled(false);
    menu.addSeparator();
    QAction *unpin = menu.addAction(before
                                        ? QStringLiteral("Unpin (to the scene's first panel)")
                                        : QStringLiteral("Unpin (to the scene's last panel)"));
    unpin->setObjectName(QStringLiteral("cameraUnpinStranded"));
    unpin->setEnabled(!locked);
    connect(unpin, &QAction::triggered, this,
            [this, sceneIndex, keyIndex] { cameraUnpinStranded(sceneIndex, keyIndex); });
    QAction *remove = menu.addAction(QStringLiteral("Delete Key"));
    remove->setObjectName(QStringLiteral("cameraDeleteStranded"));
    remove->setEnabled(!locked);
    connect(remove, &QAction::triggered, this,
            [this, sceneIndex, keyIndex] { cameraDeleteStranded(sceneIndex, keyIndex); });
    if (m_clipMenuHookForTest) {
        m_clipMenuHookForTest(&menu);
        return;
    }
    menu.exec(globalPos);
}

void StoryboardPage::cameraUnpinStranded(int sceneIndex, int keyIndex)
{
    if (!cameraKeyStranded(sceneIndex, keyIndex) || !m_undoStack || refuseCameraEdit())
        return;
    Scene *scene = m_scenes.at(sceneIndex);
    if (scene->panels.isEmpty())
        return;
    const int fps = cameraFps();
    const shotcam::CameraKey key = scene->camera.keys.at(keyIndex);
    const bool before = shotcam::keyFilmFrame(key, fps) < filmStartOf(scene);
    const int last = int(scene->panels.size()) - 1;
    const int panelIndex = before ? 0 : last;
    const int inPanel = before ? 0 : shotcam::panelFrames(*scene->panels.at(last), fps) - 1;
    const double sceneFrame = shotcam::panelStartFrame(*scene, panelIndex, fps) + inPanel;
    if (shotcam::keyIndexAtFrame(*scene, sceneFrame, fps, filmStartOf(scene)) >= 0) {
        sayWarning(QStringLiteral("Another camera key is at this frame."));
        return;
    }
    shotcam::SceneCamera after = scene->camera;
    after.keys[keyIndex] = shotcam::makeKey(*scene, panelIndex, inPanel, fps, key.state, key.ease);
    pushCameraEdit(scene, scene->camera, after, QStringLiteral("Unpin Camera Key"));
}

void StoryboardPage::cameraDeleteStranded(int sceneIndex, int keyIndex)
{
    if (!cameraKeyStranded(sceneIndex, keyIndex) || !m_undoStack || refuseCameraEdit())
        return;
    Scene *scene = m_scenes.at(sceneIndex);
    shotcam::SceneCamera after = scene->camera;
    after.keys.removeAt(keyIndex);
    pushCameraEdit(scene, scene->camera, after, QStringLiteral("Delete Camera Key"));
}

int StoryboardPage::pinnedAmong(const Scene *scene, const QVector<int> &keys) const
{
    int n = 0;
    for (int k : keys)
        if (scene && k >= 0 && k < scene->camera.keys.size() && scene->camera.keys.at(k).pinned)
            ++n;
    return n;
}

// D20: a Quick Move or Use Last Framing over pinned keys replaces them, and
// says so - in the span text and the undo text.
QString StoryboardPage::pinnedReplacedText(int pinned)
{
    if (pinned <= 0)
        return QString();
    return pinned == 1 ? QStringLiteral(" (replaces 1 pinned key)")
                       : QStringLiteral(" (replaces %1 pinned keys)").arg(pinned);
}

// THE FILM'S LAYOUT: frames per panel, per scene - all a pinned key's
// stranding depends on (its time against its scene's start and length). A
// structural command's text is decided from the layout its redo will make,
// BEFORE anything changes (strandingSuffix), so a stranding is never silent
// (spec 5.3), and the model is not touched to find out.
QVector<QVector<int>> StoryboardPage::filmLayout() const
{
    const int fps = cameraFps();
    QVector<QVector<int>> layout;
    for (const Scene *scene : m_scenes) {
        QVector<int> frames;
        for (const Panel *panel : scene->panels)
            frames.append(shotcam::panelFrames(*panel, fps));
        layout.append(frames);
    }
    return layout;
}

int StoryboardPage::strandedIn(const QVector<QVector<int>> &layout, int sceneIndex) const
{
    const int fps = cameraFps();
    int filmStart = 0;
    for (int s = 0; s < sceneIndex && s < layout.size(); ++s)
        for (int frames : layout.at(s))
            filmStart += frames;
    int count = 0;
    if (sceneIndex < layout.size())
        for (int frames : layout.at(sceneIndex))
            count += frames;
    int stranded = 0;
    for (const shotcam::CameraKey &key : m_scenes.at(sceneIndex)->camera.keys)
        if (key.pinned && shotcam::pinnedOutside(key, fps, filmStart, count))
            ++stranded;
    return stranded;
}

// " (1 pinned camera key now outside scene 2)", scene by scene, for the
// film `after` against the film as it is; *note gets the artist's sentence
// (empty when nothing strands or returns).
QString StoryboardPage::strandingSuffix(const QVector<QVector<int>> &after, QString *note) const
{
    const QVector<QVector<int>> now = filmLayout();
    QString text;
    QStringList notes;
    for (int s = 0; s < m_scenes.size(); ++s) {
        const int b = strandedIn(now, s), a = strandedIn(after, s);
        const QString t = shotcam::strandingText(b, a, m_scenes.at(s)->number);
        if (t.isEmpty())
            continue;
        text += t;
        const int n = qAbs(a - b);
        const int number = m_scenes.at(s)->number;
        if (a > b)
            notes << (n == 1
                          ? QStringLiteral("1 pinned camera key is now outside scene %1: the scene "
                                           "no longer reaches its time. Lengthen the scene or "
                                           "move the key; Undo brings it back.").arg(number)
                          : QStringLiteral("%1 pinned camera keys are now outside scene %2: the "
                                           "scene no longer reaches their times. Lengthen the "
                                           "scene or move the keys; Undo brings them back.")
                                .arg(n).arg(number));
        else
            notes << (n == 1
                          ? QStringLiteral("1 pinned camera key is back inside scene %1.").arg(number)
                          : QStringLiteral("%1 pinned camera keys are back inside scene %2.")
                                .arg(n).arg(number));
    }
    if (note)
        *note = notes.join(QLatin1Char(' '));
    return text;
}

// Every panel insert (Add, Duplicate, Paste) and reorder goes through
// these: the command's text names the pinned keys the new layout strands or
// brings back, and the note says it.
bool StoryboardPage::pushInsertPanel(Scene *scene, int index, Panel *panel, const QString &text,
                                     InsertKind kind)
{
    if (scene && panel && scene->lengthLocked && !scene->panels.isEmpty() && m_undoStack) {
        // THE SCENE LENGTH LOCK (batch F1, Figma F-1; the user's decisions 1, 3 and 4):
        // the new panel takes its time from the panel before its place (the one after,
        // when it goes first) - from the playhead when the playhead is inside that panel,
        // else half, the earlier half keeping the odd frame - so no other cut moves, and
        // the scene's camera keys stay on their frames. A 1-frame panel has none to give:
        // the insert is refused, with a note.
        const int fps = cameraFps();
        const int number = scene->number;
        index = qBound(0, index, int(scene->panels.size()));
        const bool donorFirst = index > 0; // the donor comes before the new panel
        const int donorIndex = donorFirst ? index - 1 : index;
        Panel *donor = scene->panels.at(donorIndex);
        const int n = shotcam::panelFrames(*donor, fps);
        if (n <= 1) {
            sayWarning(QStringLiteral("Panel %1 is 1 frame long, so it has no time to give a new panel: "
                                   "scene %2's length is locked. Lengthen panel %1 first, or unlock the scene.")
                        .arg(donorIndex + 1).arg(number));
            delete panel;
            if (m_animatic)
                m_animatic->refreshTiming();
            return false;
        }
        const int inDonor = (m_animatic && m_animatic->playheadPanel() == donor)
            ? m_animatic->playheadFrameInPanel() : 0;
        const bool atPlayhead = inDonor > 0 && inDonor < n;
        const int earlier = atPlayhead ? inDonor : (n + 1) / 2;
        const int newFrames = donorFirst ? n - earlier : earlier;
        const int donorFrames = n - newFrames;
        const int ownFrames = shotcam::panelFrames(*panel, fps);
        panel->setLength(newFrames, fps);
        QVector<shotcam::PanelSpan> after;
        for (const Panel *p : scene->panels)
            after.append({p->uid.value(), p == donor ? donorFrames : shotcam::panelFrames(*p, fps)});
        after.insert(index, {panel->uid.value(), newFrames});
        auto *command = new InsertPanelCommand(this, scene, index, panel, text);
        command->setDonor(donor, donor->frames, donor->rate, donorFrames, fps);
        command->setCamera(scene->camera, lockedSceneCamera(scene, after));
        m_undoStack->push(command);
        const int donorNumber = donorFirst ? donorIndex + 1 : index + 2;
        const QString given = shotcam::lengthText(newFrames, fps);
        const QString locked = QStringLiteral("scene %1's length is locked.").arg(number);
        // Not its own length - otherwise than asked: a warning (amber). A new panel taking its
        // time from a neighbour is how a locked scene adds one: a note (grey).
        if (kind == InsertKind::Duplicate)
            sayWarning(QStringLiteral("The copy takes %1 from panel %2, not its own %3: %4")
                           .arg(given).arg(donorNumber).arg(shotcam::lengthText(ownFrames, fps), locked));
        else if (kind == InsertKind::Paste)
            sayWarning(QStringLiteral("The pasted panel takes %1 from panel %2, not its own %3: %4")
                           .arg(given).arg(donorNumber).arg(shotcam::lengthText(ownFrames, fps), locked));
        else if (atPlayhead)
            sayNote(QStringLiteral("Panel %1 %2 at the playhead and takes %3 from panel %4: %5")
                        .arg(index + 1)
                        .arg(donorFirst ? QStringLiteral("starts") : QStringLiteral("ends"), given)
                        .arg(donorNumber).arg(locked));
        else
            sayNote(QStringLiteral("Panel %1 takes half of panel %2 (%3): %4")
                        .arg(index + 1).arg(donorNumber).arg(given, locked));
        return true;
    }
    const int si = int(m_scenes.indexOf(scene));
    QVector<QVector<int>> after = filmLayout();
    if (si >= 0)
        after[si].insert(qBound(0, index, int(after.at(si).size())),
                         shotcam::panelFrames(*panel, cameraFps()));
    QString note;
    const QString suffix = strandingSuffix(after, &note);
    m_undoStack->push(new InsertPanelCommand(this, scene, index, panel, text + suffix));
    if (!note.isEmpty())
        sayWarning(note); // pinned camera keys outside their scene, or back
    return true;
}

shotcam::SceneCamera StoryboardPage::lockedSceneCamera(const Scene *scene,
                                                       const QVector<shotcam::PanelSpan> &after) const
{
    shotcam::SceneCamera camera;
    if (scene)
        camera.keys = shotcam::keysKeepingFrames(*scene, cameraFps(), after);
    return camera;
}

void StoryboardPage::pushMovePanel(Scene *scene, int from, int to)
{
    const int si = int(m_scenes.indexOf(scene));
    QVector<QVector<int>> after = filmLayout();
    if (si >= 0 && from >= 0 && from < after.at(si).size() && to >= 0 && to < after.at(si).size())
        after[si].move(from, to);
    QString note;
    const QString suffix = strandingSuffix(after, &note);
    m_undoStack->push(new MovePanelCommand(this, scene, from, to, suffix));
    if (!note.isEmpty())
        sayWarning(note); // pinned camera keys outside their scene, or back
}

bool StoryboardPage::cameraKeyAtPlayhead() const
{
    if (!m_animatic)
        return false;
    const Panel *panel = m_animatic->playheadPanel();
    for (const Scene *scene : m_scenes) {
        const int pi = scene->panels.indexOf(const_cast<Panel *>(panel));
        if (pi < 0)
            continue;
        const int fps = cameraFps();
        return shotcam::keyIndexAtFrame(
                   *scene,
                   shotcam::panelStartFrame(*scene, pi, fps) + m_animatic->playheadFrameInPanel(),
                   fps, filmStartOf(scene))
            >= 0;
    }
    return false;
}

bool StoryboardPage::deleteSelectedCameraKey()
{
    int si = -1, ki = -1;
    if (!m_animatic || !m_animatic->selectedCameraKey(&si, &ki))
        return false;
    cameraDeleteKeyAt(si, ki); // refused (and said) when locked
    return true;
}

// Delete over the timeline: while the LAYER row is the last thing pressed, its selected key -
// one step - and never the panel (batch I-1b round 2, the user's answer after hand test I1b-1:
// Del after tapping a layer key offered "Delete this panel?"); else the selected camera key
// first, else the panel.
void StoryboardPage::timelineDelete()
{
    if (m_layerKeyFocus.row) {
        // Frames of the FRAMES lane are the selected thing (batch I-2; several since round FC-a):
        // Del deletes them - one step, no box - and the row stays chosen, in its lane.
        if (!m_layerKeyFocus.drawingIds.isEmpty()) {
            int li = -1;
            bool repeats = false;
            const QVector<int> sel = usableFrameSelection(nullptr, &li, &repeats);
            if (repeats) { // (round FC-b) a repeat is no frame of its own: refused, the selection kept
                sayWarning(repeatsAreNoFramesNote());
                return;
            }
            if (!sel.isEmpty())
                deleteFrames(li, sel);
            const int flat = m_layerKeyFocus.flat, layer = m_layerKeyFocus.layer;
            setFrameSelection(flat, layer, {}, -1);
            return;
        }
        Panel *panel = nullptr;
        int flat = -1, li = -1, ki = -1;
        if (focusedLayerKey(&panel, &flat, &li, &ki)) {
            layerDeleteKey(flat, li, ki);
            setLayerKeyFocus(true); // the row stays chosen; its key is gone
        }
        return;
    }
    if (!deleteSelectedCameraKey())
        deleteSelectedPanel();
}

// "Key 3 · 00:00:10:00 · panel 4" (+ " · last key"): its place among the
// scene's keys, its film timecode, the clip it sits on.
QString StoryboardPage::cameraKeyHeader(int sceneIndex, int keyIndex, bool *last) const
{
    if (!cameraKeyLive(sceneIndex, keyIndex))
        return QString();
    const Scene *scene = m_scenes.at(sceneIndex);
    const int fps = cameraFps();
    const double f = shotcam::keyFrame(*scene, scene->camera.keys.at(keyIndex), fps, filmStartOf(scene));
    const QVector<double> frames = shotcam::liveKeyFrames(*scene, fps, filmStartOf(scene));
    int number = 1;
    for (double g : frames)
        if (g < f - 0.5)
            ++number;
    *last = qAbs(f - frames.last()) < 0.5;
    int film = 0, clip = 0;
    for (int s = 0; s < sceneIndex; ++s)
        for (const Panel *p : m_scenes.at(s)->panels) {
            film += shotcam::panelFrames(*p, fps);
            ++clip;
        }
    const int keyFilmFrame = film + int(std::lround(f));
    // A pinned key (Phase 2E) names its time, not a clip: it follows none.
    if (scene->camera.keys.at(keyIndex).pinned)
        return QString::fromUtf8("Key %1 \xC2\xB7 pinned to %2%3")
            .arg(number)
            .arg(shotcam::timecodeText(keyFilmFrame, fps))
            .arg(*last ? QString::fromUtf8(" \xC2\xB7 last key") : QString());
    // The clip the key sits on (a key on a cut is the next clip's first frame).
    for (int i = 0; i < scene->panels.size(); ++i) {
        if (f < shotcam::panelStartFrame(*scene, i, fps)
                + shotcam::panelFrames(*scene->panels.at(i), fps)
            || i == scene->panels.size() - 1) {
            clip += i + 1;
            break;
        }
    }
    return QString::fromUtf8("Key %1 \xC2\xB7 %2 \xC2\xB7 panel %3%4")
        .arg(number)
        .arg(shotcam::timecodeText(keyFilmFrame, fps))
        .arg(clip)
        .arg(*last ? QString::fromUtf8(" \xC2\xB7 last key") : QString());
}

namespace {

// THE FIVE EASES IN A ROW (batch E, Figma E-1): the popover a tap on a move's mark opens, and
// the key's menu in place of its Ease submenu. One button per ease, its curve drawn as the
// row's mark draws it; the move's own ease marked as a selected clip is (#302A48, a #9787FF
// edge, the curve white). One tap applies and closes the menus. `outlined` (the menu): each
// button keeps a faint edge, as the menu's own controls.
class EaseChoiceButton : public QAbstractButton
{
public:
    EaseChoiceButton(shotcam::Ease ease, bool outlined, const QSize &size, QWidget *parent)
        : QAbstractButton(parent), m_ease(ease), m_outlined(outlined)
    {
        setObjectName(QStringLiteral("easeChoice"));
        setProperty("ease", int(ease));
        setText(shotcam::easeLabel(ease));
        setCheckable(true);
        setFixedSize(size);
        setAttribute(Qt::WA_Hover, true);
        setCursor(Qt::PointingHandCursor);
    }
    shotcam::Ease ease() const { return m_ease; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        if (!isEnabled())
            p.setOpacity(0.4);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (isChecked()) {
            p.setPen(QPen(SankoTimelineTheme::kClipSelectedBorder, 1.0));
            p.setBrush(QColor(0x30, 0x2a, 0x48));
            p.drawRoundedRect(r, 4, 4);
        } else if (underMouse() && isEnabled()) {
            p.setPen(m_outlined ? QPen(QColor(0x2a, 0x2a, 0x2a), 1.0) : QPen(Qt::NoPen));
            p.setBrush(QColor(0x26, 0x26, 0x26));
            p.drawRoundedRect(r, 4, 4);
        } else if (m_outlined) {
            p.setPen(QPen(QColor(0x2a, 0x2a, 0x2a), 1.0));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(r, 4, 4);
        }
        const QRectF glyph(width() / 2.0 - 9.0, height() / 2.0 - 6.0, 18.0, 12.0);
        AnimaticTimeline::paintEaseCurve(p, glyph, int(m_ease),
                                         isChecked() ? QColor(Qt::white) : SankoTimelineTheme::kCameraGlyph, 1.2);
    }

private:
    shotcam::Ease m_ease;
    bool m_outlined;
};

class EaseChoiceRow : public QWidget
{
public:
    // `title`: the line above the buttons; `named`: the hovered (else the move's own) ease's
    // name under them (the popover's).
    EaseChoiceRow(shotcam::Ease current, const QString &title, bool outlined, bool named, const QSize &button,
                  int gap, const QMargins &margins, std::function<void(shotcam::Ease)> pick, QWidget *parent = nullptr)
        : QWidget(parent), m_current(current), m_pick(std::move(pick))
    {
        setObjectName(QStringLiteral("easeChoiceRow"));
        auto *v = new QVBoxLayout(this);
        v->setContentsMargins(margins);
        v->setSpacing(4);
        m_title = new QLabel(title, this);
        m_title->setObjectName(QStringLiteral("easeRowTitle"));
        m_title->setStyleSheet(QStringLiteral("QLabel { color: #8a8a95; font-size: 10px; background: transparent; }"
                                              "QLabel:disabled { color: #5c5c62; }"));
        v->addWidget(m_title);
        auto *h = new QHBoxLayout;
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(gap);
        for (shotcam::Ease e : {shotcam::Ease::Linear, shotcam::Ease::EaseIn, shotcam::Ease::EaseOut,
                                shotcam::Ease::EaseInOut, shotcam::Ease::Hold}) {
            auto *b = new EaseChoiceButton(e, outlined, button, this);
            b->setChecked(e == current);
            b->installEventFilter(this);
            connect(b, &QAbstractButton::clicked, this, [this, b](bool) {
                b->setChecked(b->ease() == m_current); // the move's own stays marked until it changes
                while (QWidget *popup = QApplication::activePopupWidget())
                    popup->close();
                // ...and its own popup (the popover, the menu) even when Qt has none active.
                if (QWidget *own = window(); own != this && (own->windowFlags() & Qt::Popup) == Qt::Popup)
                    own->close();
                if (m_pick)
                    m_pick(b->ease());
            });
            m_buttons.append(b);
            h->addWidget(b);
        }
        h->addStretch(1);
        v->addLayout(h);
        if (named) {
            m_name = new QLabel(shotcam::easeLabel(current), this);
            m_name->setObjectName(QStringLiteral("easeRowName"));
            m_name->setAlignment(Qt::AlignHCenter);
            m_name->setStyleSheet(QStringLiteral("QLabel { color: #cccccc; font-size: 10px; background: transparent; }"));
            v->addWidget(m_name);
        }
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (m_name && (event->type() == QEvent::Enter || event->type() == QEvent::Leave)) {
            auto *b = static_cast<EaseChoiceButton *>(watched);
            m_name->setText(shotcam::easeLabel(event->type() == QEvent::Enter ? b->ease() : m_current));
        }
        return QWidget::eventFilter(watched, event);
    }

private:
    shotcam::Ease m_current;
    std::function<void(shotcam::Ease)> m_pick;
    QLabel *m_title = nullptr;
    QLabel *m_name = nullptr;
    QVector<EaseChoiceButton *> m_buttons;
};

// The popover itself: a rounded #161616 card with a #2A2A2A edge (the timeline's menus'
// colours), closing on Esc, on a tap elsewhere (a popup's own rule) and after a pick.
class EasePopover : public QWidget
{
public:
    explicit EasePopover(QWidget *parent) : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint)
    {
        setObjectName(QStringLiteral("easePopover"));
        setAttribute(Qt::WA_TranslucentBackground, true);
        setAttribute(Qt::WA_DeleteOnClose, true);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(QColor(0x2a, 0x2a, 0x2a), 1.0));
        p.setBrush(QColor(0x16, 0x16, 0x16));
        // 8 px corners, as every popover's (the UI rules, section 7; the UI tidy-up round - they were 6).
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        if (e->key() == Qt::Key_Escape) {
            close();
            return;
        }
        QWidget::keyPressEvent(e);
    }
};

} // namespace

void StoryboardPage::onCameraEaseMark(int sceneIndex, int keyIndex, const QRect &globalMarkRect)
{
    if (!cameraKeyLive(sceneIndex, keyIndex))
        return;
    if (m_easePopover)
        m_easePopover->close();
    bool last = false;
    const QString header = cameraKeyHeader(sceneIndex, keyIndex, &last);
    if (last) // a mark is drawn only on a move; a last key starts none
        return;
    const bool locked = cameraLocked();
    const QString key = header.left(header.indexOf(QString::fromUtf8(" \xC2\xB7")));
    auto *popover = new EasePopover(this);
    auto *v = new QVBoxLayout(popover);
    v->setContentsMargins(0, 0, 0, 0);
    auto *row = new EaseChoiceRow(m_scenes.at(sceneIndex)->camera.keys.at(keyIndex).ease,
                                  locked ? QStringLiteral("The CAMERA track is locked.")
                                         : QStringLiteral("The move after %1").arg(key),
                                  false, true, QSize(36, 28), 4, QMargins(6, 6, 6, 6),
                                  [this, sceneIndex, keyIndex](shotcam::Ease e) {
                                      cameraSetKeyEase(sceneIndex, keyIndex, e);
                                  },
                                  popover);
    v->addWidget(row);
    for (QAbstractButton *b : row->findChildren<QAbstractButton *>())
        b->setEnabled(!locked);
    sankopop::UndoKeys::watch(popover, [this](bool redo) { redo ? editRedo() : editUndo(); });
    popover->adjustSize();
    // Above the mark, centred on it; below it when the screen's top is too near.
    const QRect area = (QGuiApplication::screenAt(globalMarkRect.center())
                            ? QGuiApplication::screenAt(globalMarkRect.center())
                            : QGuiApplication::primaryScreen())->availableGeometry();
    QPoint at(globalMarkRect.center().x() - popover->width() / 2, globalMarkRect.top() - popover->height() - 4);
    if (at.y() < area.top())
        at.setY(globalMarkRect.bottom() + 5);
    at.setX(qBound(area.left(), at.x(), qMax(area.left(), area.right() - popover->width())));
    popover->move(at);
    m_easePopover = popover;
    popover->show();
}

void StoryboardPage::onCameraKeyMenu(int sceneIndex, int keyIndex, const QPoint &globalPos)
{
    if (!cameraKeyLive(sceneIndex, keyIndex)) {
        if (cameraKeyStranded(sceneIndex, keyIndex)) // Phase 2E: its own menu
            onStrandedKeyMenu(sceneIndex, keyIndex, globalPos);
        return;
    }
    const Scene *scene = m_scenes.at(sceneIndex);
    const bool locked = cameraLocked();
    bool last = false;
    const QString header = cameraKeyHeader(sceneIndex, keyIndex, &last);
    // The timeline's own menu style (kSpeedMenuSheet: the accent tick).
    const QString sheet = SankoTimelineTheme::kSpeedMenuSheet
        + QStringLiteral("QMenu::item:disabled { color: #5c5c62; }"
                         "QMenu::separator { height: 1px; background: #2a2a2a; margin: 4px 0; }");
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("cameraKeyMenu"));
    menu.setStyleSheet(sheet);
    QAction *title = menu.addAction(locked ? QStringLiteral("The CAMERA track is locked") : header);
    title->setObjectName(QStringLiteral("cameraKeyHeader"));
    title->setEnabled(false);
    menu.addSeparator();
    // THE MOVE AFTER THIS KEY (batch E, Figma E-1): the five eases in a row, in place of the
    // Ease submenu - one tap applies and closes. Off on the last key or a locked track:
    // greyed, and why as its tooltip (the user's rule, 2026-11-13).
    auto *easeRow = new QWidgetAction(&menu);
    easeRow->setObjectName(QStringLiteral("cameraKeyEase"));
    easeRow->setText(QStringLiteral("The move after this key"));
    easeRow->setDefaultWidget(new EaseChoiceRow(scene->camera.keys.at(keyIndex).ease,
                                                QStringLiteral("The move after this key"), true, false,
                                                QSize(35, 24), 4, QMargins(24, 4, 12, 6),
                                                [this, sceneIndex, keyIndex](shotcam::Ease e) {
                                                    cameraSetKeyEase(sceneIndex, keyIndex, e);
                                                }));
    menu.addAction(easeRow);
    const QString easeOff = last ? QStringLiteral("No move after this key.") : QStringLiteral("The CAMERA track is locked.");
    sankoGreyWithReason(&menu, easeRow, easeOff, last || locked);
    // Over a row of buttons the menu hands the hover to the row: the reason is its tooltip too.
    easeRow->defaultWidget()->setToolTip(last || locked ? easeOff : QString());
    menu.addSeparator();
    QAction *copy = menu.addAction(QStringLiteral("Copy Framing"));
    copy->setObjectName(QStringLiteral("cameraCopyFraming"));
    connect(copy, &QAction::triggered, this,
            [this, sceneIndex, keyIndex] { cameraCopyFraming(sceneIndex, keyIndex); });
    QAction *paste = menu.addAction(m_hasCameraFraming
                                        ? QStringLiteral("Paste Framing (from %1)").arg(m_cameraFramingSource)
                                        : QStringLiteral("Paste Framing"));
    paste->setObjectName(QStringLiteral("cameraPasteFraming"));
    paste->setEnabled(m_hasCameraFraming && !locked);
    connect(paste, &QAction::triggered, this,
            [this, sceneIndex, keyIndex] { cameraPasteFraming(sceneIndex, keyIndex); });
    // PIN TO SOUND / UNPIN (Phase 2E, Figma 2E-2): the key's film time, or
    // the clip it would follow again.
    {
        const shotcam::CameraKey &key = scene->camera.keys.at(keyIndex);
        const int fps = cameraFps();
        const int f = int(std::lround(shotcam::keyFrame(*scene, key, fps, filmStartOf(scene))));
        int clip = panelAtSceneFrame(*scene, f, fps) + 1;
        for (int s = 0; s < sceneIndex; ++s)
            clip += int(m_scenes.at(s)->panels.size());
        menu.addSeparator();
        QAction *pin = menu.addAction(
            key.pinned ? QStringLiteral("Unpin (follow panel %1)").arg(clip)
                       : QStringLiteral("Pin to Sound (%1)")
                             .arg(shotcam::timecodeText(filmStartOf(scene) + f, fps)));
        pin->setObjectName(key.pinned ? QStringLiteral("cameraUnpinKey")
                                      : QStringLiteral("cameraPinKey"));
        pin->setEnabled(!locked);
        const bool pinned = key.pinned;
        connect(pin, &QAction::triggered, this,
                [this, sceneIndex, keyIndex, pinned] { cameraPinKey(sceneIndex, keyIndex, !pinned); });
    }
    menu.addSeparator();
    QAction *remove = menu.addAction(QStringLiteral("Delete Key\tDel"));
    remove->setObjectName(QStringLiteral("cameraDeleteKey"));
    remove->setEnabled(!locked);
    connect(remove, &QAction::triggered, this,
            [this, sceneIndex, keyIndex] { cameraDeleteKeyAt(sceneIndex, keyIndex); });
    if (m_clipMenuHookForTest) {
        m_clipMenuHookForTest(&menu);
        return;
    }
    menu.exec(globalPos);
}

void StoryboardPage::onCameraRowMenu(int flatPanel, const QPoint &globalPos)
{
    const bool locked = cameraLocked();
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("cameraRowMenu"));
    menu.setStyleSheet(SankoTimelineTheme::kSpeedMenuSheet
                       + QStringLiteral("QMenu::item:disabled { color: #5c5c62; }"
                                        "QMenu::separator { height: 1px; background: #2a2a2a; "
                                        "margin: 4px 0; }"));
    if (locked) {
        QAction *title = menu.addAction(QStringLiteral("The CAMERA track is locked"));
        title->setEnabled(false);
        menu.addSeparator();
    }
    // A key already at the playhead: the entry says so and is disabled, as
    // the Camera bar's Add Key reads "Key set" (the 1C hand test: an enabled
    // entry that did nothing, twice).
    const bool keySet = cameraKeyAtPlayhead();
    QAction *add = menu.addAction(keySet ? QStringLiteral("Key Set at Playhead")
                                         : QStringLiteral("Add Key at Playhead"));
    add->setObjectName(QStringLiteral("cameraAddKeyAtPlayhead"));
    add->setEnabled(!locked && !keySet && m_animatic && m_animatic->playheadPanel());
    connect(add, &QAction::triggered, this, [this] { cameraAddKeyAtPlayhead(false); });
    QAction *paste = menu.addAction(QStringLiteral("Paste Framing at Playhead"));
    paste->setObjectName(QStringLiteral("cameraPasteFramingAtPlayhead"));
    paste->setEnabled(!locked && m_hasCameraFraming && m_animatic && m_animatic->playheadPanel());
    connect(paste, &QAction::triggered, this, [this] { cameraAddKeyAtPlayhead(true); });
    // Phase 1D: a Quick Move on the panel under the click, and the scene's
    // framing entries (Figma 1D-3).
    int si = -1, pi = -1;
    if (flatToScenePanel(flatPanel, &si, &pi)) {
        // The move leaves this panel's art (batch 6d, Figma MARGIN-2): grow it to fit.
        const QString grow = growToFitText(si, pi);
        if (!grow.isEmpty()) {
            menu.addSeparator();
            QAction *g = menu.addAction(grow);
            g->setObjectName(QStringLiteral("cameraGrowToFit"));
            connect(g, &QAction::triggered, this, [this, si, pi] { growPanelToFit(si, pi); });
            addMoveFitEntries(&menu, si, pi); // batch E: Grow all, Start the move here
        }
        menu.addSeparator();
        addQuickMoveEntries(&menu, QStringLiteral("Quick Move on Panel %1").arg(flatPanel + 1),
                            flatPanel);
        menu.addSeparator();
        addSceneCameraEntries(&menu, si);
    }
    if (m_clipMenuHookForTest) {
        m_clipMenuHookForTest(&menu);
        return;
    }
    menu.exec(globalPos);
}

QVariantMap StoryboardPage::cameraBarStateForTest() const
{
    QVariantMap m;
    if (!m_cameraPanel)
        return m;
    for (QAbstractButton *b : m_cameraPanel->findChildren<QAbstractButton *>()) {
        m.insert(b->objectName() + QStringLiteral(".enabled"), b->isEnabled());
        m.insert(b->objectName() + QStringLiteral(".text"), b->text());
        m.insert(b->objectName() + QStringLiteral(".tip"), b->toolTip());
        if (auto *cb = dynamic_cast<CamBarButton *>(b)) // the Pin toggle's blue (Phase 2E)
            m.insert(b->objectName() + QStringLiteral(".on"), cb->isOn());
    }
    for (QWidget *w : m_cameraPanel->findChildren<QWidget *>())
        if (auto *s = dynamic_cast<CamSwitch *>(w))
            m.insert(s->objectName() + QStringLiteral(".on"), s->isOn());
    m.insert(QStringLiteral("visible"), m_cameraPanel->isVisible());
    return m;
}

QVariantMap StoryboardPage::shotCamToolDevrecState() const
{
    // Stage mode (batch 6c): the panel's margins as they are, and what is proposed.
    const Panel *stagePanel = currentPanel();
    const QMargins held = panelMargins(stagePanel);
    const QMargins proposed = m_stageModeOn ? m_stageLive : held;
    return {{QStringLiteral("stage.modeOn"), m_stageModeOn},
            {QStringLiteral("stage.ownMargin"), stagePanel && stagePanel->ownMargin},
            {QStringLiteral("stage.margins"),
             QStringLiteral("%1,%2,%3,%4").arg(held.left()).arg(held.top()).arg(held.right()).arg(held.bottom())},
            {QStringLiteral("stage.proposed"),
             QStringLiteral("%1,%2,%3,%4").arg(proposed.left()).arg(proposed.top()).arg(proposed.right()).arg(proposed.bottom())},
            {QStringLiteral("stage.projectMargin"),
             QStringLiteral("%1,%2").arg(m_stageMargin.width()).arg(m_stageMargin.height())},
            {QStringLiteral("shotCam.animate"), m_cameraAnimate},
            {QStringLiteral("shotCam.toolActive"),
             m_canvas && m_canvas->tool() == DrawingCanvas::Camera},
            // The stage cleared while the film plays (StageClear); the
            // compact bar and the canvas area's size (2026-11-03).
            {QStringLiteral("preview.stageClear"), m_stageClear && m_stageClear->cleared()},
            {QStringLiteral("preview.compactBar"), m_animatic && m_animatic->isCompact()},
            {QStringLiteral("preview.areaW"), m_canvas ? m_canvas->width() : 0},
            {QStringLiteral("preview.areaH"), m_canvas ? m_canvas->height() : 0}};
}

// Floating overlay shown only while the Shapes tool is active: shape
// selector, stroke width, and the fill toggle.
QWidget *StoryboardPage::createShapesPanel()
{
    QWidget *body = new QWidget;
    body->setStyleSheet(QStringLiteral("background: transparent;"));

    QVBoxLayout *layout = new QVBoxLayout(body);
    layout->setContentsMargins(10, 8, 10, 10);
    layout->setSpacing(6);

    // Shape selector (exclusive), Rectangle default.
    QButtonGroup *kinds = new QButtonGroup(this);
    kinds->setExclusive(true);
    auto addKind = [&](const QString &text, const QString &tip,
                       DrawingCanvas::ShapeKind kind, bool checked) {
        QPushButton *button = toolButton(text, tip);
        button->setChecked(checked);
        kinds->addButton(button);
        connect(button, &QPushButton::toggled, this, [this, kind](bool on) {
            if (on && m_canvas)
                m_canvas->setShapeKind(kind);
        });
        layout->addWidget(button);
    };
    // A tip is the shape's name (the sankotv-ui skill, section 4; until the UI tidy-up round
    // each said how to draw it).
    addKind(QStringLiteral("Rectangle"), QStringLiteral("Rectangle"),
            DrawingCanvas::ShapeRectangle, true);
    addKind(QStringLiteral("Triangle"), QStringLiteral("Triangle"),
            DrawingCanvas::ShapeTriangle, false);
    addKind(QStringLiteral("Circle"), QStringLiteral("Circle"),
            DrawingCanvas::ShapeCircle, false);
    addKind(QStringLiteral("Line"), QStringLiteral("Line"),
            DrawingCanvas::ShapeLine, false);
    addKind(QStringLiteral("Polygon"), QStringLiteral("Polygon"),
            DrawingCanvas::ShapePolygon, false);

    // STROKE: the standard slider, its label in it (the UI tidy-up round; it was the older
    // SankoSlider under a "Stroke" caption). 160 px wide: the panel grew from 170 to 180.
    auto *stroke = new SankoStandardSlider(QStringLiteral("Stroke"));
    stroke->setObjectName(QStringLiteral("shapesStroke"));
    stroke->setRange(1, 100);
    stroke->setValueSuffix(QStringLiteral(" px"));
    stroke->setValue(4); // mirrors the canvas default
    connect(stroke, &SankoStandardSlider::valueChanged, this, [this](int v) {
        if (m_canvas)
            m_canvas->setShapeStrokeWidth(v);
    });
    layout->addWidget(stroke);

    QCheckBox *fillCheck = new QCheckBox(QStringLiteral("Fill"));
    fillCheck->setStyleSheet(SankoTheme::themed("QCheckBox { color: #cccccc; font-size: 11px; border: none; }"
        "QCheckBox::indicator { width: 12px; height: 12px; border: 1px solid #2a2a2a;"
        " border-radius: 2px; background: #1c1c1c; }"
        "QCheckBox::indicator:checked { background: %ACCENT%; border-color: %ACCENT%; }"));
    fillCheck->setChecked(false); // default OFF = outline only
    connect(fillCheck, &QCheckBox::toggled, this, [this](bool on) {
        if (m_canvas)
            m_canvas->setShapeFill(on);
    });
    layout->addWidget(fillCheck);

    m_shapesPanel = createFloatingPanel(QStringLiteral("Shapes"), body);
    m_shapesPanel->setFixedWidth(180); // 10 + the standard slider's 160 + 10
    m_shapesPanel->adjustSize();
    m_shapesPanel->setVisible(false); // Brush is the default tool
    return m_shapesPanel;
}

void StoryboardPage::setActionSafeMaskOpacity(int percent)
{
    if (m_canvas)
        m_canvas->setActionSafeMaskOpacity(percent);
}

void StoryboardPage::setTitleSafeMaskOpacity(int percent)
{
    if (m_canvas)
        m_canvas->setTitleSafeMaskOpacity(percent);
}

void StoryboardPage::setActionSafeLineWidth(int px)
{
    if (m_canvas)
        m_canvas->setActionSafeLineWidth(px);
}

void StoryboardPage::setTitleSafeLineWidth(int px)
{
    if (m_canvas)
        m_canvas->setTitleSafeLineWidth(px);
}

void StoryboardPage::rebuildPanelStrip()
{
    m_panelThumbs.clear();
    m_panelThumbImages.clear();
    while (QLayoutItem *item = m_panelStripLayout->takeAt(0)) {
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }

    Scene *scene = currentScene();
    if (scene) {
        warmStripThumbs(scene->panels); // the expensive part, in parallel
        for (int i = 0; i < scene->panels.size(); ++i) {
            Panel *panel = scene->panels.at(i);

            QLabel *thumb = new QLabel;
            thumb->setObjectName(QStringLiteral("panelThumb"));
            thumb->setProperty("panelIndex", i);
            thumb->setFixedSize(m_thumbW, m_thumbH); // scales with strip height
            thumb->setCursor(Qt::PointingHandCursor);
            thumb->setScaledContents(true);
            thumb->setPixmap(stripThumbPixmap(panel)); // DPR-aware render
            thumb->installEventFilter(this);

            // Panel number overlay, bottom-left — styled and positioned at
            // the strip's current scale (tracks resizes).
            QLabel *num = new QLabel(QStringLiteral("P%1").arg(i + 1), thumb);
            num->setObjectName(QStringLiteral("panelNum"));
            applyPanelNumStyle(num);

            m_panelStripLayout->addWidget(thumb, 0, Qt::AlignVCenter);
            m_panelThumbs.append(thumb);
            m_panelThumbImages.append(thumb);
        }
    }

    // (Add Panel now lives ONLY in the fixed control column at the left of the strip.)
    m_panelStripLayout->addStretch(1);
    updatePanelThumbStyles();
}

// THE STRIP IN PARALLEL (2026-10-31; a 4K scene's strip took 185 ms of the
// open, one full composite per panel): every panel whose cached thumbnail
// is stale gets its composite and scale on a worker thread - images only,
// the pixmap is made on this thread by adoptThumb - so the loop that builds
// the strip finds each one cached. Bounded like the save's encoders.
namespace {
std::atomic<int> g_stripThumbsOffUi{0};
}

int StoryboardPage::stripThumbsBuiltOffUiForTest()
{
    return g_stripThumbsOffUi.load();
}

void StoryboardPage::resetStripThumbCountForTest()
{
    g_stripThumbsOffUi = 0;
}

void StoryboardPage::warmStripThumbs(const QVector<Panel *> &panels)
{
    QVector<Panel *> stale;
    for (Panel *panel : panels)
        if (panel && !panel->thumbFresh())
            stale.append(panel);
    if (stale.size() < 2)
        return; // one panel gains nothing: flattenedThumb builds it in place
    std::vector<QImage> images(size_t(stale.size()));
    std::vector<QVector<quint64>> keys(size_t(stale.size()));
    {
        QThreadPool pool;
        pool.setMaxThreadCount(qBound(1, QThread::idealThreadCount(), 8));
        QThread *ui = thread();
        for (int i = 0; i < stale.size(); ++i)
            pool.start([&images, &keys, &stale, ui, i] {
                images[size_t(i)] = stale.at(i)->flattenedThumbImage(&keys[size_t(i)]);
                if (QThread::currentThread() != ui)
                    g_stripThumbsOffUi.fetch_add(1);
            });
        pool.waitForDone();
    }
    for (int i = 0; i < stale.size(); ++i)
        stale.at(i)->adoptThumb(images[size_t(i)], keys[size_t(i)]);
}

void StoryboardPage::updatePanelThumbStyles()
{
    // The cells' ground is the strip's (STRIP-1); an unselected cell's edge stays #2A2A2A on a
    // dark ground and is a shade darker than a light one; the selection's accent never changes.
    const QString ground = m_stripGround.name();
    const QString edge = stripCellEdge().name();
    for (int i = 0; i < m_panelThumbs.size(); ++i) {
        const bool selected = (i == m_currentPanel);
        m_panelThumbs.at(i)->setStyleSheet(
            selected
                ? SankoTheme::themed("QLabel#panelThumb { border: 3px solid %ACCENT%; border-radius: 4px;"
                                     " background-color: %1; }").arg(ground)
                : QStringLiteral("QLabel#panelThumb { border: 1px solid %1; border-radius: 4px;"
                                 " background-color: %2; }").arg(edge, ground));
    }
}

// --- The Panel Strip's background (STRIP-1, Figma 635:702, approved 2026-11-18) -------------

const QString StoryboardPage::kPanelStripBackgroundKey = QStringLiteral("storyboard/panelStrip/v1/background");

QColor StoryboardPage::stripCellEdge() const
{
    // Light grounds (Light Grey, Light, a light Custom...): the ground a shade darker -
    // #E8E8E8 gives #C4C4C4. Dark ones keep today's #2A2A2A.
    return m_stripGround.lightness() >= 128 ? m_stripGround.darker(118) : QColor(0x2a, 0x2a, 0x2a);
}

void StoryboardPage::setPanelStripBackground(const QColor &color)
{
    if (!color.isValid() || color.toRgb() == m_stripGround)
        return;
    m_stripGround = color.toRgb();
    sankoSettings().setValue(kPanelStripBackgroundKey, color.name());
    applyPanelStripBackground();
}

void StoryboardPage::applyPanelStripBackground()
{
    const QString ground = m_stripGround.name();
    if (m_panelStripBar)
        m_panelStripBar->setStyleSheet(QStringLiteral("background-color: %1;").arg(ground));
    if (m_panelScroll)
        m_panelScroll->setStyleSheet(QStringLiteral("QScrollArea { background-color: %1; border: none; }").arg(ground));
    updatePanelThumbStyles();
    // The letterbox beside a picture is the cell's ground: the thumbnails again (not through
    // regenerateStripThumbs, whose count the dock's checks read as resizes).
    if (Scene *scene = currentScene()) {
        const int n = qMin(m_panelThumbImages.size(), scene->panels.size());
        for (int i = 0; i < n; ++i)
            m_panelThumbImages.at(i)->setPixmap(stripThumbPixmap(scene->panels.at(i)));
    }
}

void StoryboardPage::addPanelStripBackgroundMenu(QMenu *parent)
{
    QMenu *menu = parent->addMenu(QStringLiteral("Panel Strip Background"));
    menu->setObjectName(QStringLiteral("panelStripBackgroundMenu"));
    // Filled as it opens, as Stage Background's: ticked as chosen now, wherever it was chosen.
    connect(menu, &QMenu::aboutToShow, this, [this, menu] {
        menu->clear();
        const struct { const char *name; const char *hex; } presets[] = {
            {"Dark (default)", "#1a1a1a"}, {"Charcoal", "#242424"},   {"Dark Grey", "#333333"},
            {"Mid Grey", "#4d4d4d"},       {"Light Grey", "#b3b3b3"}, {"Light", "#e8e8e8"},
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
            QAction *a = menu->addAction(QIcon(chip), QString::fromLatin1(def.name));
            a->setObjectName(QStringLiteral("panelStripBackgroundPreset"));
            a->setCheckable(true);
            a->setChecked(m_stripGround == c);
            preset = preset || m_stripGround == c;
            connect(a, &QAction::triggered, this, [this, c] { setPanelStripBackground(c); });
        }
        menu->addSeparator();
        QAction *custom = menu->addAction(QStringLiteral("Custom..."));
        custom->setObjectName(QStringLiteral("panelStripBackgroundCustom"));
        custom->setCheckable(true);
        custom->setChecked(!preset);
        connect(custom, &QAction::triggered, this, [this] {
            const QColor c = SankoColorPicker::getColor(m_stripGround, this, QStringLiteral("Panel Strip Background"));
            if (c.isValid())
                setPanelStripBackground(c);
        });
    });
}

// --- Panel Strip dock --------------------------------------------------------

namespace {
// Versioned settings prefix: bump the version if the stored schema ever
// changes, so an old blob can never restore a broken layout.
const QString kStripSettings = QStringLiteral("storyboard/panelStrip/v1/");
} // namespace

// One strip thumbnail: the panel's flattened composite at the CURRENT thumb
// size, rendered at the strip's devicePixelRatio so it stays crisp on any
// monitor (dprOverride > 0 forces a DPR — the HiDPI tests use it).
QPixmap StoryboardPage::stripThumbPixmap(Panel *panel, qreal dprOverride) const
{
    qreal dpr = dprOverride;
    if (dpr <= 0.0)
        dpr = m_panelStripBar ? m_panelStripBar->devicePixelRatioF() : 1.0;
    // KeepAspectRatio, letterboxed into the fixed thumb well (the well is
    // the strip's 16:9 grid; the ARTWORK inside it must never stretch).
    // IgnoreAspectRatio was a correctness bug the moment projects stopped
    // being uniformly 16:9 — a 777x1013 panel rendered visibly squashed.
    // The label uses setScaledContents, so the letterboxing must be baked
    // into the pixmap itself or the label would re-stretch the fit.
    const QSize well(qRound(m_thumbW * dpr), qRound(m_thumbH * dpr));
    QPixmap out(well);
    out.fill(m_stripGround); // strip background = letterbox bars (the Panel Strip Background, STRIP-1)
    // The cached 512px mip: a 50-panel rebuild paid 50 full flattens on the
    // GUI thread (834 ms of an 849 ms freeze at 4K, measured). The mip's
    // 512px long edge covers the well's ~480 device px at DPR 2 without
    // upscaling, and it self-validates against layer edits.
    const QPixmap art = panel->flattenedThumb();
    const QSize cs = panel->canvasSize();
    const shotcam::Stage stage = stageFor(panel);
    const Scene *scene = nullptr;
    for (const Scene *sc : m_scenes)
        if (sc && sc->panels.contains(panel)) {
            scene = sc;
            break;
        }
    // FRAME-ANCHORED (batch 6d, Q11, Figma MARGIN-2) once a panel of the strip's scene
    // has its own margin: the frame the same size and place in every well - 80 % of
    // it each way, centred - and each panel's stage around it as far as the well
    // allows, so a glance shows which panels carry a margin, and on which side. While
    // every panel has the project's stage, every well already has the frame in the
    // same size and place, and the thumbnail is the bytes it always was (the pins).
    bool anchored = false;
    if (scene && !cs.isEmpty() && !stage.frame.isEmpty())
        for (const Panel *other : scene->panels)
            anchored = anchored || (other && other->ownMargin);
    if (!art.isNull()) {
        QPainter p(&out); // DEVICE pixels: the DPR tag comes after painting
        QRectF stageOnWell; // where the panel's whole stage is painted
        double sx = 1.0, sy = 1.0;
        if (anchored) {
            constexpr double kFrameShare = 0.80;
            const QSizeF box = QSizeF(stage.frame).scaled(QSizeF(well) * kFrameShare, Qt::KeepAspectRatio);
            sx = sy = box.width() / stage.frame.width();
            const QPointF frameAt((well.width() - box.width()) / 2.0, (well.height() - box.height()) / 2.0);
            stageOnWell = QRectF(frameAt - QPointF(stage.origin) * sx, QSizeF(cs) * sx);
            p.setClipRect(QRect(QPoint(0, 0), well));
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            p.drawPixmap(stageOnWell, art, QRectF(art.rect()));
        } else {
            const QPixmap fitted = art.scaled(well, Qt::KeepAspectRatio,
                                              Qt::SmoothTransformation);
            const QPoint atWell((well.width() - fitted.width()) / 2,
                                (well.height() - fitted.height()) / 2);
            p.drawPixmap(atWell, fitted);
            stageOnWell = QRectF(QRect(atWell, fitted.size()));
            if (!cs.isEmpty()) {
                sx = double(fitted.width()) / cs.width();
                sy = double(fitted.height()) / cs.height();
            }
        }
        const QPointF at = stageOnWell.topLeft();
        const QSize fit = stageOnWell.size().toSize();
        // THE SHOT CAMERA'S FRAME (the user's decision 2, Phase 1B): the
        // whole artwork stays, with the camera at the panel's first frame
        // outlined over it - accent, amber past the sharp limit. Only in a
        // scene with live keys: without them the thumbnail is the bytes it
        // always was. With a STAGE MARGIN (Phase 2A, the user's decision
        // D6) the whole artwork is the stage and the shot is never all of
        // it: the frame is always outlined and the margin under it veiled
        // 20 %, as on the canvas.
        if (scene && (shotcam::liveKeyCount(*scene, cameraFps(), filmStartOf(scene)) > 0
                      || stage.hasMargin())
            && !cs.isEmpty()) {
            const int fps = cameraFps();
            const shotcam::CameraState state = shotcam::evaluateAtPanel(
                *scene, int(scene->panels.indexOf(panel)), 0, fps, filmStartOf(scene));
            QTransform t;
            t.translate(at.x(), at.y());
            t.scale(sx, sy);
            const bool soft = state.zoom > shotcam::sharpLimit(stage) + 1e-9;
            QPen pen(soft ? QColor(0xf5, 0xa6, 0x23) : SankoTheme::kPurple,
                     1.5 * dpr);
            pen.setJoinStyle(Qt::MiterJoin);
            p.setRenderHint(QPainter::Antialiasing, true);
            const QRectF shown = stageOnWell.intersected(QRectF(QPoint(0, 0), well));
            if (anchored)
                p.setClipRect(shown);
            else
                p.setClipRect(QRect(at.toPoint(), fit)); // as it always was
            // DEPTH (Phase 2B, Figma 2B-4): the whole stage as the camera
            // at the panel's first frame sees it - each layer placed for
            // its depth - in place of the drawing as drawn.
            if (shotcam::layeredShot(*panel, state, stage)) {
                if (anchored)
                    p.drawImage(stageOnWell, shotcam::stageThumb(*panel, state, stage, fit));
                else
                    p.drawImage(at.toPoint(), shotcam::stageThumb(*panel, state, stage, fit));
            }
            const QPolygonF quad = t.map(shotcam::frameQuad(state, stage));
            if (stage.hasMargin()) {
                // The margin veiled, as far as the well shows it.
                QPainterPath outside;
                outside.addRect(shown);
                QPainterPath inside;
                inside.addPolygon(quad);
                inside.closeSubpath();
                p.fillPath(outside.subtracted(inside), shotcam::kStageVeil);
            }
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(quad);
        }
    }
    out.setDevicePixelRatio(dpr);
    return out;
}

// Wrap the strip bar in a QDockWidget on the storyboard's own dock host
// (docks on the app-level MainWindow would span every page of its stacked
// widget, so the host QMainWindow the storyboard already owns is the right
// shell). TOP and BOTTOM only; the internal layout is identical in both.
void StoryboardPage::setupPanelStripDock()
{
    m_panelStripDock = new QDockWidget(QStringLiteral("Panel Strip"), m_dockHost);
    m_panelStripDock->setObjectName(QStringLiteral("dockPanelStrip")); // saveState key
    m_panelStripDock->setAllowedAreas(Qt::TopDockWidgetArea
                                      | Qt::BottomDockWidgetArea);
    m_panelStripDock->setFeatures(QDockWidget::DockWidgetMovable
                                  | QDockWidget::DockWidgetFloatable
                                  | QDockWidget::DockWidgetClosable);
    m_panelStripDock->setWidget(m_panelStripBar);
    // NO title bar (empty title-bar widget): the strip shows only its own
    // content docked AND floating. Qt then draws the floating dock as a
    // frameless Qt-managed window (no OS title bar on Windows). This also
    // removes the built-in drag handle and close button — a background
    // press-drag on the strip replaces the drag (stripBackgroundEvent), and
    // View > Panel Strip is the ONLY way to reopen a hidden strip.
    m_panelStripDock->setTitleBarWidget(new QWidget(m_panelStripDock));
    m_dockHost->addDockWidget(Qt::TopDockWidgetArea, m_panelStripDock);

    // Record USER intent only: triggered() fires for a real View-menu click,
    // never for the programmatic setChecked()/ancestor-hide sync that made
    // the persisted "visible" flag lie (quitting from another page saved the
    // strip as hidden although the user never closed it).
    connect(m_panelStripDock->toggleViewAction(), &QAction::triggered, this,
            [this](bool checked) { m_stripUserVisible = checked; });

    // Belt-and-braces beside setAllowedAreas: even a programmatic add can
    // never leave the strip in a side area (it has no vertical layout).
    connect(m_panelStripDock, &QDockWidget::dockLocationChanged, this,
            [this](Qt::DockWidgetArea area) {
                if (area == Qt::LeftDockWidgetArea
                    || area == Qt::RightDockWidgetArea)
                    m_dockHost->addDockWidget(m_stripLastArea,
                                              m_panelStripDock);
                else if (area == Qt::TopDockWidgetArea
                         || area == Qt::BottomDockWidgetArea)
                    m_stripLastArea = area;
            });

    // ONE debounced regeneration pass per settled resize drag / DPR change —
    // during the drag the labels rescale their existing pixmaps for free
    // (setScaledContents), so nothing thrashes.
    m_stripRegenTimer = new QTimer(this);
    m_stripRegenTimer->setSingleShot(true);
    m_stripRegenTimer->setInterval(150);
    connect(m_stripRegenTimer, &QTimer::timeout, this,
            [this] { regenerateStripThumbs(); });
    // Resize + DPR-change events, plus background press-drag (the strip's
    // whole background is now the drag handle). The container and the
    // scroll viewport are the deepest widgets under background presses, so
    // they are filtered too.
    m_panelStripBar->installEventFilter(this);
    if (m_stripContainer)
        m_stripContainer->installEventFilter(this);
    if (m_panelScroll && m_panelScroll->viewport())
        m_panelScroll->viewport()->installEventFilter(this);
}

// Strip height -> ONE scale factor -> every metric. Base metrics are the
// Figma 159px strip (thumb 160x90, buttons 44x30, spacing 10/6, margins
// 10/12, number font 11px); the scale is height/159 clamped to [1.0, 2.0]
// (min keeps buttons clickable and text legible, max stops a tall strip
// producing absurd controls).
void StoryboardPage::onPanelStripResized()
{
    if (!m_panelStripBar)
        return;
    const double s = qBound(1.0, m_panelStripBar->height() / 159.0, 2.0);
    const int newH = qRound(90 * s);
    const int newW = qRound(160 * s);
    if (newW == m_thumbW && newH == m_thumbH
        && qAbs(s - m_stripScale) < 0.004)
        return;
    m_stripScale = s;
    m_thumbW = newW;
    m_thumbH = newH;
    applyStripScale(); // buttons/icons/fonts/spacing track the same factor
    // LIVE: resize the labels — setScaledContents stretches the existing
    // pixmaps immediately; the crisp re-render happens once, debounced.
    for (QWidget *thumb : m_panelThumbs) {
        thumb->setFixedSize(m_thumbW, m_thumbH);
        if (QLabel *num =
                thumb->findChild<QLabel *>(QStringLiteral("panelNum")))
            applyPanelNumStyle(num);
    }
    if (m_stripRegenTimer)
        m_stripRegenTimer->start();
}

// Apply m_stripScale to every non-thumbnail element: control column width,
// button+icon sizes (icons re-rendered from SVG, bucketed + cached), layout
// spacing and margins. Cheap enough to run per resize event.
void StoryboardPage::applyStripScale()
{
    const double s = m_stripScale;
    if (m_stripBarLayout) {
        m_stripBarLayout->setContentsMargins(qRound(10 * s), qRound(12 * s),
                                             qRound(10 * s), qRound(12 * s));
        m_stripBarLayout->setSpacing(qRound(10 * s));
    }
    if (m_panelStripLayout)
        m_panelStripLayout->setSpacing(qRound(10 * s));
    if (m_stripCtlColumn)
        m_stripCtlColumn->setFixedWidth(qRound(44 * s));
    if (m_stripCtlLayout)
        m_stripCtlLayout->setSpacing(qRound(6 * s));
    for (const StripCtl &ctl : m_stripCtls) {
        if (!ctl.button)
            continue;
        ctl.button->setFixedSize(qRound(ctl.baseButton.width() * s),
                                 qRound(ctl.baseButton.height() * s));
        const QSize icon(qRound(ctl.baseIcon.width() * s),
                         qRound(ctl.baseIcon.height() * s));
        ctl.button->setIcon(QIcon(stripIconPixmap(ctl.svg, icon)));
        ctl.button->setIconSize(icon);
    }
}

// Panel-number chip styled at the current scale (font, padding, position).
void StoryboardPage::applyPanelNumStyle(QLabel *num) const
{
    // The chip is OPAQUE, and that is the load-bearing part. It used to be
    // rgba(0,0,0,140) over the panel's own artwork — which is mostly white
    // paper — so the number's real background was about rgb(115,115,115),
    // not black. Amber survived that at 2.34:1 because it is a light
    // colour; the accent switch dropped it to 1.22:1 and the numbers
    // vanished. A colour change alone could not fix it (the tint reaches
    // only 1.82:1 over white paper): the background has to stop depending
    // on the drawing. With a solid #111111 chip and the legibility tint the
    // number reads at 7.23:1 over ANY artwork, in every state — the
    // selection border, hover and drag do not touch the chip.
    const double s = m_stripScale;
    num->setStyleSheet(
        SankoTheme::themed("color: %ACCENT_LIGHT%; font-size: %1px;"
            " font-weight: 700;"
            " background: #111111; padding: %2px %3px;"
            " border-radius: %4px;")
            .arg(qRound(11 * s))
            .arg(qMax(1, qRound(1 * s)))
            .arg(qRound(4 * s))
            .arg(qRound(3 * s)));
    num->adjustSize();
    num->move(qRound(5 * s), m_thumbH - qRound(20 * s));
}

// SVG -> pixmap at the requested LOGICAL size, rendered at the strip's
// devicePixelRatio (crisp on any monitor). Sizes are bucketed to 2px steps
// and cached, so a slow resize drag rasterizes a handful of sizes — never
// one per pixel of movement.
QPixmap StoryboardPage::stripIconPixmap(const QString &svg,
                                        const QSize &logical,
                                        qreal dprOverride)
{
    const int bw = qMax(2, (logical.width() / 2) * 2);
    const int bh = qMax(2, (logical.height() / 2) * 2);
    qreal dpr = dprOverride;
    if (dpr <= 0.0)
        dpr = m_panelStripBar ? m_panelStripBar->devicePixelRatioF() : 1.0;
    const QString key = svg + QLatin1Char('|') + QString::number(bw)
        + QLatin1Char('x') + QString::number(bh) + QLatin1Char('@')
        + QString::number(dpr);
    const auto it = m_stripIconCache.constFind(key);
    if (it != m_stripIconCache.constEnd())
        return *it;
    ++m_iconRasterCount; // seam metric: one rasterization per new bucket
    QPixmap pm(qRound(bw * dpr), qRound(bh * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QSvgRenderer renderer;
    if (svg == SankoLightTable::kIconPath) {
        // The Light Table's bulb in Duplicate's and Delete's grey and line (the user's word after
        // hand test OS1; white in OS-1), its proportions kept in the box (it was stretched to it).
        renderer.load(SankoLightTable::bulbSvg(SankoLightTable::kStripColor, SankoLightTable::kStripLine));
        renderer.setAspectRatioMode(Qt::KeepAspectRatio);
    } else {
        renderer.load(svg);
    }
    renderer.render(&p, QRectF(0, 0, bw, bh));
    p.end();
    m_stripIconCache.insert(key, pm);
    return pm;
}

// --- Title-bar-less strip drag ----------------------------------------------

// True when the press landed on an interactive child (thumbnail, button,
// scrollbar): those keep their own behaviour and never start a window drag.
bool StoryboardPage::stripHitIsInteractive(const QPoint &globalPos) const
{
    QWidget *hit = m_panelStripBar;
    QPoint p = m_panelStripBar->mapFromGlobal(globalPos);
    while (QWidget *child = hit->childAt(p)) {
        p = child->mapFromParent(p);
        hit = child;
    }
    for (QWidget *k = hit; k; k = k->parentWidget()) {
        if (k == m_panelStripBar)
            break;
        if (qobject_cast<QAbstractButton *>(k)
            || qobject_cast<QScrollBar *>(k)
            || k->property("panelIndex").isValid())
            return true;
    }
    return false;
}

// The strip's whole background is the drag handle now that the title bar is
// gone: press-drag past the threshold undocks and drags; near the host's
// top/bottom edge previews docking there (left/right never); release docks
// or leaves it floating; a sub-threshold press is a plain click; a
// double-click toggles docked/floating.
bool StoryboardPage::stripBackgroundEvent(QObject *object, QEvent *event)
{
    Q_UNUSED(object);
    if (!m_panelStripDock || !m_panelStripBar)
        return false;
    auto *me = static_cast<QMouseEvent *>(event);
    const QPoint global = me->globalPosition().toPoint();
    switch (event->type()) {
    case QEvent::MouseButtonPress:
        if (me->button() != Qt::LeftButton || stripHitIsInteractive(global))
            return false;
        m_stripDragCandidate = true;
        m_stripDragging = false;
        m_stripPressGlobal = global;
        return true; // background press is ours (click or drag)
    case QEvent::MouseMove: {
        if (!m_stripDragCandidate || !(me->buttons() & Qt::LeftButton))
            return false;
        if (!m_stripDragging) {
            if ((global - m_stripPressGlobal).manhattanLength()
                < QApplication::startDragDistance())
                return true; // below the threshold: still just a click
            beginStripWindowDrag(global);
        }
        updateStripWindowDrag(global);
        return true;
    }
    case QEvent::MouseButtonRelease: {
        if (me->button() != Qt::LeftButton)
            return false;
        const bool wasDragging = m_stripDragging;
        const bool wasCandidate = m_stripDragCandidate;
        m_stripDragCandidate = false;
        m_stripDragging = false;
        if (wasDragging) {
            finishStripWindowDrag(global);
            return true;
        }
        return wasCandidate; // plain background click: consumed, no detach
    }
    case QEvent::MouseButtonDblClick:
        if (me->button() != Qt::LeftButton || stripHitIsInteractive(global))
            return false;
        m_stripDragCandidate = false;
        m_stripDragging = false;
        m_panelStripDock->setFloating(!m_panelStripDock->isFloating());
        return true;
    default:
        return false;
    }
}

void StoryboardPage::beginStripWindowDrag(const QPoint &globalPos)
{
    m_stripDragging = true;
    if (!m_panelStripDock->isFloating()) {
        const QSize keep = m_panelStripBar->size(); // pop out at same size
        m_panelStripDock->setFloating(true);
        m_panelStripDock->resize(keep);
    }
    m_stripDragOffset =
        globalPos - m_panelStripDock->frameGeometry().topLeft();
    if (m_stripDragOffset.x() < 0
        || m_stripDragOffset.x() > m_panelStripDock->width()
        || m_stripDragOffset.y() < 0
        || m_stripDragOffset.y() > m_panelStripDock->height())
        m_stripDragOffset = QPoint(m_panelStripDock->width() / 2, 20);
}

void StoryboardPage::updateStripWindowDrag(const QPoint &globalPos)
{
    m_panelStripDock->move(globalPos - m_stripDragOffset);
    const Qt::DockWidgetArea zone = stripDropZone(globalPos);
    if (zone == Qt::NoDockWidgetArea) {
        if (m_stripPreview)
            m_stripPreview->hide();
        return;
    }
    if (!m_stripPreview) {
        // NOT a QRubberBand. QRubberBand is a stock widget that paints
        // itself through QStyle from the SYSTEM palette's Highlight brush,
        // so on Windows it wore the user's OS accent colour — red/orange on
        // this machine — and no amount of theming in our sources could
        // reach it. That is also why the hex-literal audit never saw it:
        // there was no colour literal to find. A plain styled widget puts
        // the drop preview back under SankoTheme, matching the DockOverlay
        // drop target it appears alongside.
        m_stripPreview = new QWidget(m_dockHost);
        m_stripPreview->setAttribute(Qt::WA_TransparentForMouseEvents, true);
        m_stripPreview->setAttribute(Qt::WA_StyledBackground, true);
        m_stripPreview->setStyleSheet(SankoTheme::themed(
            "background-color: rgba(%ACCENT_RGB%, 60);"
            " border: 2px solid %ACCENT%; border-radius: 4px;"));
    }
    const QRect hostRect = m_dockHost->rect();
    const int previewH =
        qMin(m_panelStripBar->height() + 8, hostRect.height() / 3);
    m_stripPreview->setGeometry(
        zone == Qt::TopDockWidgetArea
            ? QRect(0, 0, hostRect.width(), previewH)
            : QRect(0, hostRect.height() - previewH, hostRect.width(),
                    previewH));
    m_stripPreview->show();
    m_stripPreview->raise();
}

// Live dock-target zones: a band along the host's top or bottom edge (the
// strip's only legal areas). Anywhere else — including the left and right
// edges — the drop floats.
Qt::DockWidgetArea StoryboardPage::stripDropZone(const QPoint &globalPos) const
{
    const QPoint host = m_dockHost->mapFromGlobal(globalPos);
    constexpr int kZone = 72;   // reach of the top/bottom dock bands
    constexpr int kSlack = 40;  // a little outside the host still counts
    if (host.x() < -kSlack || host.x() > m_dockHost->width() + kSlack)
        return Qt::NoDockWidgetArea;
    if (host.y() >= -kSlack && host.y() < kZone)
        return Qt::TopDockWidgetArea;
    if (host.y() > m_dockHost->height() - kZone
        && host.y() <= m_dockHost->height() + kSlack)
        return Qt::BottomDockWidgetArea;
    return Qt::NoDockWidgetArea;
}

void StoryboardPage::finishStripWindowDrag(const QPoint &globalPos)
{
    if (m_stripPreview)
        m_stripPreview->hide();
    const Qt::DockWidgetArea zone = stripDropZone(globalPos);
    if (zone == Qt::TopDockWidgetArea || zone == Qt::BottomDockWidgetArea) {
        m_panelStripDock->setFloating(false);
        m_dockHost->addDockWidget(zone, m_panelStripDock);
    } // anywhere else: the strip stays floating where it was dropped
}

void StoryboardPage::regenerateStripThumbs(qreal dprOverride)
{
    ++m_stripRegenCount; // 1 per settled drag (verified by the dock seam)
    Scene *scene = currentScene();
    if (!scene)
        return;
    const int n = qMin(m_panelThumbImages.size(), scene->panels.size());
    for (int i = 0; i < n; ++i)
        m_panelThumbImages.at(i)->setPixmap(
            stripThumbPixmap(scene->panels.at(i), dprOverride));
}

void StoryboardPage::savePanelStripState()
{
    if (!m_panelStripDock || !m_panelStripBar)
        return;
    QSettings s = sankoSettings();
    s.setValue(kStripSettings + QStringLiteral("area"), int(m_stripLastArea));
    s.setValue(kStripSettings + QStringLiteral("height"),
               m_panelStripBar->height());
    s.setValue(kStripSettings + QStringLiteral("floating"),
               m_panelStripDock->isFloating());
    s.setValue(kStripSettings + QStringLiteral("floatGeo"),
               m_panelStripDock->geometry());
    // Persist USER intent, never the action's live checked state: Qt syncs
    // toggleViewAction to raw widget visibility, and an ancestor hide (the
    // Storyboard page not being the current stack page at quit) unchecks it
    // — saving that persisted "hidden" although the user never closed the
    // strip. m_stripUserVisible changes only on a real View-menu toggle.
    s.setValue(kStripSettings + QStringLiteral("visible"),
               m_stripUserVisible);
    if (m_panelStripDock->isFloating() && m_panelStripDock->windowHandle()
        && m_panelStripDock->windowHandle()->screen())
        s.setValue(kStripSettings + QStringLiteral("screen"),
                   m_panelStripDock->windowHandle()->screen()->name());
}

void StoryboardPage::restorePanelStripState()
{
    if (!m_panelStripDock)
        return;
    QSettings s = sankoSettings();
    if (!s.contains(kStripSettings + QStringLiteral("area"))) {
        // First run (no strip keys yet): QMainWindow::restoreState() from a
        // layout blob that PRE-DATES this dock restores it as hidden — the
        // strip must still show, docked TOP at its default height.
        m_stripUserVisible = true;
        m_panelStripDock->setVisible(true);
        return;
    }

    const int areaValue =
        s.value(kStripSettings + QStringLiteral("area")).toInt();
    const Qt::DockWidgetArea area = areaValue == int(Qt::BottomDockWidgetArea)
        ? Qt::BottomDockWidgetArea
        : Qt::TopDockWidgetArea; // anything else falls back to TOP
    m_stripLastArea = area;
    m_panelStripDock->setFloating(false);
    m_dockHost->addDockWidget(area, m_panelStripDock);

    const int height =
        qBound(159, s.value(kStripSettings + QStringLiteral("height"), 159)
                        .toInt(), 320);
    const bool floating =
        s.value(kStripSettings + QStringLiteral("floating"), false).toBool();
    QRect geo = s.value(kStripSettings + QStringLiteral("floatGeo")).toRect();
    const bool visible =
        s.value(kStripSettings + QStringLiteral("visible"), true).toBool();

    if (floating && geo.isValid()) {
        m_panelStripDock->setFloating(true);
        // Screen-no-longer-exists: a rect outside EVERY connected screen
        // (monitor unplugged, resolution changed) is recentred on the
        // primary screen — a strip restored off-screen is unrecoverable.
        bool onScreen = false;
        for (QScreen *screen : QGuiApplication::screens())
            if (screen->availableGeometry().intersects(geo)) {
                onScreen = true;
                break;
            }
        if (!onScreen) {
            const QRect avail =
                QGuiApplication::primaryScreen()->availableGeometry();
            geo.setSize(QSize(qMin(geo.width(), avail.width()),
                              qMin(geo.height(), avail.height())));
            geo.moveCenter(avail.center());
        }
        m_panelStripDock->setGeometry(geo);
    }
    m_stripUserVisible = visible;
    m_panelStripDock->toggleViewAction()->setChecked(visible);
    m_panelStripDock->setVisible(visible);

    // Dock sizes only settle once the host has a real layout; re-assert the
    // saved height after the first event-loop pass.
    if (!floating)
        QTimer::singleShot(0, this, [this, height] {
            if (m_panelStripDock && !m_panelStripDock->isFloating())
                m_dockHost->resizeDocks({m_panelStripDock}, {height},
                                        Qt::Vertical);
        });
}

// RESET LAYOUT USED TO SKIP THE STRIP. The menu entry cleared the dock
// controller's saved layout and re-applied its default - but the strip is
// not a controller panel (it docks top/bottom, which the controller's panels
// may not) and persists under its own keys, so a strip that had been moved
// to the bottom, floated onto another monitor, stretched or hidden stayed
// exactly there after "Reset Layout", and came back there on the next
// launch. The default is the one restorePanelStripState() falls back to on a
// first run: docked at the top, visible, at the 159 px base height.
void StoryboardPage::resetPanelStripToDefault()
{
    if (!m_panelStripDock || !m_dockHost)
        return;
    {
        QSettings s = sankoSettings();
        s.remove(kStripSettings.chopped(1)); // the whole v1 group
    }
    m_panelStripDock->setFloating(false);
    m_stripLastArea = Qt::TopDockWidgetArea;
    m_dockHost->addDockWidget(Qt::TopDockWidgetArea, m_panelStripDock);
    m_stripUserVisible = true;
    m_panelStripDock->toggleViewAction()->setChecked(true);
    m_panelStripDock->setVisible(true);
    m_dockHost->resizeDocks({m_panelStripDock}, {159}, Qt::Vertical);
    // Dock sizes settle in a deferred layout pass after a re-dock (the same
    // reason restorePanelStripState re-asserts its height one turn later).
    QTimer::singleShot(0, this, [this] {
        if (m_panelStripDock && !m_panelStripDock->isFloating())
            m_dockHost->resizeDocks({m_panelStripDock}, {159}, Qt::Vertical);
    });
}

// --- The animatic section (timeline under the canvas) ------------------------

namespace {
// Versioned, like the strip's: bump it if the stored meaning ever changes.
const QString kTimelineSettings = QStringLiteral("storyboard/timeline/v1/");

// Every key press and release in the application passes here first: the page
// decides whether it is the canvas's (routeCanvasKey). So does every pen and mouse
// move and press, which says where the pointer is (notePointerAt); those are never
// taken.
class CanvasKeyRouter : public QObject
{
public:
    explicit CanvasKeyRouter(StoryboardPage *page) : QObject(page), m_page(page) {}

protected:
    bool eventFilter(QObject *receiver, QEvent *event) override
    {
        // A click outside the Brush Library or the Colors panel closes it (2026-11-21): every
        // press and release says where it is. Never taken either.
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseButtonRelease:
        case QEvent::TabletPress:
        case QEvent::TabletRelease:
        case QEvent::NonClientAreaMouseButtonPress: // the window's title bar and frame
        case QEvent::NonClientAreaMouseButtonRelease:
            m_page->notePanelClick(receiver, static_cast<QSinglePointEvent *>(event));
            break;
        default:
            break;
        }
        // A press anywhere but the LAYER row (or a menu) hands the edit keys back (batch I-1b
        // round 2).
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick
            || event->type() == QEvent::TabletPress)
            m_page->noteLayerRowPress(receiver, event);
        if (event->type() == QEvent::MouseMove || event->type() == QEvent::TabletMove
            || event->type() == QEvent::MouseButtonPress || event->type() == QEvent::TabletPress) {
            m_page->notePointerAt(receiver, static_cast<QPointerEvent *>(event));
            return false;
        }
        // An arrow whose widget keeps it (a slider or a drop-down list under the pointer, with
        // the keyboard): taken here, at its ShortcutOverride, so the workspace's arrow shortcut
        // never fires and the key goes on to the widget.
        if (event->type() == QEvent::ShortcutOverride)
            return m_page->arrowKeyStaysWith(receiver, static_cast<QKeyEvent *>(event));
        if (event->type() != QEvent::KeyPress && event->type() != QEvent::KeyRelease)
            return false;
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Alt && !key->isAutoRepeat()) // never taken: the menu bar's too
            m_page->noteAltKey(receiver, event->type() == QEvent::KeyPress);
        m_page->noteSpaceDown(key); // never taken: where Space went down (round PM-b)
        // ...then, what no one else took: Esc for the frames selected, and Space - never a
        // button's press (round FC-a, the user's word after hand test LT).
        return m_page->routeToolbarsKey(receiver, key) || m_page->routeCanvasKey(receiver, key)
            || m_page->routeFramesEsc(receiver, key) || m_page->keepSpaceFromButton(receiver, key);
    }

private:
    StoryboardPage *m_page;
};
} // namespace

// The canvas column and the animatic share a vertical splitter; the bottom
// bar stays below both. NOT a dock: the timeline has one place (under the
// canvas), a dock would have had to share the bottom dock area with a Panel
// Strip the user is allowed to dock there, the dock controller pulls its own
// panels out of top/bottom on restore, and a saved layout that pre-dates a
// new dock restores it hidden. A splitter pane has none of those states.
void StoryboardPage::setupAnimaticSection(QWidget *centerColumn,
                                          QWidget *bottomBar,
                                          QVBoxLayout *centralLayout)
{
    m_workSplitter = new QSplitter(Qt::Vertical);
    m_workSplitter->setObjectName(QStringLiteral("workspaceSplitter"));
    m_workSplitter->setChildrenCollapsible(false); // collapse is the header's button
    m_workSplitter->setHandleWidth(5);
    m_workSplitter->setStyleSheet(SankoTheme::themed(
        "QSplitter#workspaceSplitter::handle { background: #1a1a1a; }"
        "QSplitter#workspaceSplitter::handle:hover { background: %ACCENT%; }"));
    m_workSplitter->addWidget(centerColumn);
    m_workSplitter->addWidget(m_animatic);
    // A window resize goes to the canvas; the timeline keeps the height the
    // user gave it.
    m_workSplitter->setStretchFactor(0, 1);
    m_workSplitter->setStretchFactor(1, 0);
    centralLayout->addWidget(m_workSplitter, 1);
    centralLayout->addWidget(bottomBar);

    m_animatic->setMinimumHeight(m_animatic->minimumExpandedHeight());
    m_animatic->attachPreview(m_canvas);

    // Requests from the timeline and the transport. Every one of them ends
    // in a function the strip already uses, so there is one implementation
    // of select / add / duplicate / delete / reorder, one undo history, and
    // one delete prompt - whichever view the request came from.
    connect(m_animatic, &AnimaticPage::panelSelectRequested, this,
            &StoryboardPage::selectFlatPanel);
    // The shot camera follows the playhead (Phase 1B): the canvas's frame
    // and the Camera bar's keys are "at the playhead".
    connect(m_animatic, &AnimaticPage::playheadMoved, this, [this] {
        if (m_syncCameraBar)
            m_syncCameraBar();
        if (m_canvas && !m_animatic->previewVisible())
            m_canvas->refreshShotCamera();
        // Layer motion (batch I-1): the diamonds' key at the playhead, the slider, the row.
        if (!m_animatic->previewVisible())
            refreshLayerMotionUi();
        else if (m_canvas)
            m_canvas->refreshNoteBar(); // the film's frame note follows it (previewRunNoteText)
    });
    // The Camera bar is disabled while the preview covers the canvas.
    connect(m_animatic, &AnimaticPage::previewShownChanged, this, [this] {
        // PLAYBACK MODE HOLDS THE STAGE (round PM): coming up, the bars go before anything
        // here can show one (StageClear; its own connection below lets them go, last).
        if (m_stageClear && m_animatic->previewVisible()) {
            m_stageClear->setPreviewShown(true);
            // The size pill still showing a [ or ] of a moment ago is no bar of the canvas's (a window
            // of its own, gone a second after the key): it goes with them, at once.
            if (m_stageClear->cleared())
                if (QWidget *pill = findChild<QWidget *>(QStringLiteral("sizeCtlPresetPill")))
                    pill->hide();
        }
        if (m_syncCameraBar)
            m_syncCameraBar();
        // Back in the workspace (batch I-2): the canvas shows the drawing where the film stopped.
        if (!m_animatic->previewVisible())
            refreshLayerMotionUi();
        if (m_canvas)
            m_canvas->refreshNoteBar(); // the film's frame note, or the canvas's again
    });
    // An undo or redo of a stroke on a drawing the layer does not show (batch I-2): the
    // playhead goes to that drawing, so the step lands where it is seen.
    connect(m_canvas, &DrawingCanvas::drawingNeededForUndo, this,
            [this](Panel *panel, const QString &layerId, const QString &drawingId) {
                if (!panel || panel != currentPanel())
                    return;
                for (int i = 0; i < panel->layers.size(); ++i)
                    if (panel->layers.at(i).id == layerId) {
                        const int d = panel->layers.at(i).drawingIndexOf(drawingId);
                        if (d >= 0)
                            goToDrawing(i, d);
                        return;
                    }
            });
    // DRAWING ON A REPEAT (round FC-b, Figma FC-1 section 4) draws on the frame it repeats - and so
    // on every repeat of it: the bar says so, in grey, as the stroke begins.
    connect(m_canvas, &DrawingCanvas::liveBrushStrokeStarted, this, [this] { noteStrokeOnRepeat(); });
    // The timeline's and the transport's notes are said in the same place (batch I-1b, answer
    // 1: the status bar since round 1) - a lock's refusal in amber.
    m_animatic->setNoteSink([this](const QString &text, bool warning) {
        if (m_canvas)
            m_canvas->showNote(text, DrawingCanvas::kNoteMs, warning);
    });
    // PLAYBACK MODE CLEARS THE STAGE (round PM, the user's word of 2026-12-05; StageClear.h):
    // while the preview is up every bar over the canvas is hidden - at once, no fade - and
    // each comes back as it was when it goes. The setting is remembered; off, the bars stay.
    m_stageClear = new StageClear(m_canvas, this);
    m_stageClear->setEnabled(sankoSettings().value(kClearStageKey, true).toBool());
    // Before the bars come back: the layout the film's end changed (the timeline back from
    // its compact bar, the strip back) is applied now, so each bar is placed once, in the
    // canvas as it will be - not for a frame in the larger one the film had.
    m_stageClear->beforeRelease = [] { QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest); };
    connect(m_animatic, &AnimaticPage::playingChanged, this,
            [this](bool playing) { m_stageClear->setPlaying(playing); });
    connect(m_animatic, &AnimaticPage::previewShownChanged, this,
            [this](bool shown) { m_stageClear->setPreviewShown(shown); });
    // Playback Mode's note names the panel the preview shows, while the film plays too.
    connect(m_animatic, &AnimaticPage::previewPanelShown, this, [this] {
        if (m_canvas)
            m_canvas->refreshNoteBar();
    });
    // THE COMPACT BAR and THE STRIP STEPPING ASIDE (2026-11-03): with the
    // stage playing, the timeline section is its compact bar and the strip
    // an 8 px handle; the chevron opens the timeline until the film stops.
    connect(m_stageClear, &StageClear::stageActiveChanged, this, [this](bool active) {
        if (!active)
            m_compactSuppressed = false;
        applyCompact(active && !m_compactSuppressed);
    });
    connect(m_animatic, &AnimaticPage::compactExpandRequested, this, [this] {
        m_compactSuppressed = true;
        applyCompact(false);
    });
    // A RULER SCRUB STAYS IN THE WORKSPACE, WHATEVER THE TOOL (batch I-1b, the user's note 1;
    // until then the Camera tool's alone): the panel under the playhead is selected and the
    // canvas shows it at the playhead's frame - the Move and Camera tools with the motion
    // there, the drawing tools with the layers as drawn. Only Play opens the preview.
    m_animatic->setScrubShowsCanvas(true);
    // While the playhead is dragged the Move tool's box waits for the drag's end: lifting a
    // 4K layer at each panel crossed was what made a crossing slower than a frame (answer 6).
    connect(m_animatic, &AnimaticPage::scrubDragStarted, this, [this] {
        if (m_canvas)
            m_canvas->setScrubbing(true);
    });
    connect(m_animatic, &AnimaticPage::scrubDragEnded, this, [this] {
        if (m_canvas)
            m_canvas->setScrubbing(false);
    });
    connect(m_animatic, &AnimaticPage::durationChangeRequested, this,
            &StoryboardPage::onDurationChangeRequested);
    connect(m_animatic, &AnimaticPage::panelRollRequested, this,
            &StoryboardPage::onRollRequested);
    connect(m_animatic, &AnimaticPage::panelMoveRequested, this,
            &StoryboardPage::onTimelineMoveRequested);
    connect(m_animatic, &AnimaticPage::clipContextMenuRequested, this,
            &StoryboardPage::onClipContextMenu);
    connect(m_animatic, &AnimaticPage::collapsedChanged, this,
            &StoryboardPage::applyTimelineCollapsed);
    // A lock toggled: the strip's buttons follow it (the window marks the
    // project unsaved from the same signal).
    connect(m_animatic, &AnimaticPage::tracksChanged, this,
            &StoryboardPage::updateDuplicateButton);
    // THE CAMERA ROW (Phase 1C): its requests are camera edits made here,
    // and its Animate is the Camera bar's. A CAMERA lock toggled: the canvas
    // frame becomes (un)draggable and the bar follows.
    connect(m_animatic, &AnimaticPage::cameraKeyActivated, this,
            &StoryboardPage::cameraGoToKey);
    connect(m_animatic, &AnimaticPage::cameraKeyMoveRequested, this,
            &StoryboardPage::cameraMoveKey);
    connect(m_animatic, &AnimaticPage::cameraKeyContextMenuRequested, this,
            &StoryboardPage::onCameraKeyMenu);
    connect(m_animatic, &AnimaticPage::cameraRowContextMenuRequested, this,
            &StoryboardPage::onCameraRowMenu);
    connect(m_animatic, &AnimaticPage::cameraEaseMarkClicked, this,
            &StoryboardPage::onCameraEaseMark); // batch E: the five eases on a move's mark
    // THE LAYER ROW (batch I-1): its requests are layer edits made here.
    connect(m_animatic, &AnimaticPage::layerKeyActivated, this, &StoryboardPage::layerGoToKey);
    connect(m_animatic, &AnimaticPage::layerKeyMoveRequested, this, &StoryboardPage::layerMoveKey);
    connect(m_animatic, &AnimaticPage::layerKeyContextMenuRequested, this, &StoryboardPage::onLayerKeyMenu);
    connect(m_animatic, &AnimaticPage::layerEaseMarkClicked, this, &StoryboardPage::onLayerEaseMark);
    // ...and it takes the edit keys while it is the last thing pressed (batch I-1b round 2).
    connect(m_animatic, &AnimaticPage::layerRowPressed, this,
            [this](int flat, int layer, int key) { setLayerKeyFocus(true, flat, layer, key); });
    connect(m_animatic, &AnimaticPage::layerRowContextMenuRequested, this, &StoryboardPage::onLayerRowMenu);
    // THE DRAWINGS LANE (batch I-2): the +; a block tapped - the playhead to its first frame,
    // and it is the selected thing on the row (Del deletes it) until a press anywhere else; a
    // cut dragged; the lane's menu. Each edit is made here, as the keys' are.
    connect(m_animatic, &AnimaticPage::newDrawingRequested, this, [this] { newDrawing(false); });
    // THE ONION SKIN'S BUTTON on the LAYER row (OS-1): a click switches it, a right-click opens
    // Preferences > Onion Skin.
    if (AnimaticTimeline *timeline = m_animatic->timeline()) {
        connect(timeline, &AnimaticTimeline::onionSkinButtonClicked, this, [this](bool on) { setOnionSkinOn(on); });
        connect(timeline, &AnimaticTimeline::onionSkinPageRequested, this,
                [this] { emit preferencesPageRequested(QStringLiteral("Onion Skin")); });
    }
    // A press on the lane: a frame (a click, Shift+click, Ctrl+click - round FC-a) or, -1, the
    // lane off a frame.
    connect(m_animatic, &AnimaticPage::drawingBlockPressed, this, &StoryboardPage::framesLanePressed);
    connect(m_animatic, &AnimaticPage::drawingCutMoveRequested, this,
            [this](int layer, int drawing, int startFrame, bool alone) {
                moveDrawingCut(layer, drawing, startFrame, alone);
            });
    // A cycle's end handle, or the cut after its last drawn frame, let go (round FC-b).
    connect(m_animatic, &AnimaticPage::cycleHandleMoveRequested, this,
            [this](int layer, int cycle, int what, int frame) { moveCycleHandle(layer, cycle, what, frame); });
    connect(m_animatic, &AnimaticPage::drawingsLaneContextMenuRequested, this,
            &StoryboardPage::onDrawingsLaneMenu);
    // A clip's amber chip (batch 6d): the one thing to do about it.
    connect(m_animatic, &AnimaticPage::artExitChipClicked, this, [this](int flat, const QPoint &at) {
        int si = -1, pi = -1;
        if (!flatToScenePanel(flat, &si, &pi))
            return;
        const QString grow = growToFitText(si, pi);
        if (grow.isEmpty())
            return;
        QMenu menu(this);
        menu.setObjectName(QStringLiteral("artExitMenu"));
        menu.setStyleSheet(SankoTimelineTheme::kSpeedMenuSheet);
        QAction *g = menu.addAction(grow);
        g->setObjectName(QStringLiteral("cameraGrowToFit"));
        connect(g, &QAction::triggered, this, [this, si, pi] { growPanelToFit(si, pi); });
        addMoveFitEntries(&menu, si, pi); // batch E: Grow all, Start the move here
        if (m_clipMenuHookForTest) {
            m_clipMenuHookForTest(&menu);
            return;
        }
        menu.exec(at);
    });
    connect(m_animatic, &AnimaticPage::cameraAnimateToggled, this,
            &StoryboardPage::setCameraAnimate);
    connect(m_animatic, &AnimaticPage::sceneContextMenuRequested, this,
            &StoryboardPage::onSceneMenu);
    connect(m_animatic, &AnimaticPage::sceneLengthLockToggleRequested, this,
            &StoryboardPage::toggleSceneLengthLock); // the lock on the SCENES row (batch F1)
    connect(m_animatic, &AnimaticPage::tracksChanged, this, [this] {
        if (m_canvas)
            m_canvas->refreshShotCamera();
        if (m_syncCameraBar)
            m_syncCameraBar();
    });
    m_animatic->setCameraAnimate(m_cameraAnimate);
    // The film over the canvas ends Stage mode (batch 6c): nothing edits what it hides.
    connect(m_animatic, &AnimaticPage::previewShownChanged, this, [this](bool shown) {
        if (shown)
            leaveStageMode(false);
    });
    connect(m_animatic, &AnimaticPage::audioChangeRequested, this,
            &StoryboardPage::onAudioChangeRequested);
    connect(m_workSplitter, &QSplitter::splitterMoved, this, [this] {
        if (m_animatic && !m_animatic->isCollapsed())
            m_timelineHeight = m_animatic->height();
    });
    // THE TIMELINE'S ROWS NEED ANOTHER LEAST HEIGHT (2026-11-26, the user's note 5: every row
    // inside its bounds): a LAYER row came or went, or its drawings lane. The section gets the
    // height the artist gave it (m_timelineHeight - their last drag of the splitter, which this
    // never changes), or the rows' least when that is more; so the room a lane took comes back
    // when it goes.
    connect(m_animatic, &AnimaticPage::rowsMinimumChanged, this, [this] {
        if (!m_workSplitter || !m_animatic || m_animatic->isCollapsed() || m_animatic->isCompact())
            return; // (a fixed height holds the section then; its least is asked again as it opens)
        // The section's own least height is set, not asked of its layout - see where the
        // splitter is built - so it is set again here: without this the splitter could still
        // drag the section shorter than its rows.
        const int minimum = m_animatic->minimumExpandedHeight();
        m_animatic->setMinimumHeight(minimum);
        if (m_timelineHeightPending || !m_workSplitter->isVisible())
            return; // not laid out yet: applyTimelineHeight sizes it, within the same least
        const int total = m_workSplitter->height();
        const int handle = m_workSplitter->handleWidth();
        const int wanted = m_timelineHeight > 0 ? m_timelineHeight : m_animatic->defaultExpandedHeight();
        const int canvasMin = qMax(120, m_workSplitter->widget(0)->minimumSizeHint().height());
        const int height = qBound(minimum, wanted, qMax(minimum, total - handle - canvasMin));
        if (height != m_animatic->height())
            m_workSplitter->setSizes({total - handle - height, height});
    });

    // Where the pointer is decides whose keys these are (see eventFilter).
    m_animatic->installEventFilter(this);
    if (QWidget *preview = m_animatic->previewSurface())
        preview->installEventFilter(this);
    m_workSplitter->installEventFilter(this);

    // THE POINTER DECIDES - the rule Ctrl+Z already follows over the Brush
    // Settings studio. Space on the canvas is the pan modifier, and the
    // canvas needs keyboard focus for it; a timeline that took focus on a
    // click would leave Space toggling playback until the artist clicked
    // the canvas again, which puts a mark on the drawing. So the timeline
    // never takes focus. These shortcuts are DISABLED - they do not exist as
    // far as Qt's key routing is concerned - except while the pointer is
    // over the timeline section, or over the preview it is playing.
    auto addKey = [this](const QKeySequence &sequence, bool overPreviewToo,
                         std::function<void()> action, bool filmKey = false) {
        QShortcut *shortcut = new QShortcut(sequence, this);
        shortcut->setContext(Qt::WindowShortcut);
        shortcut->setAutoRepeat(false); // a held Space is not twenty toggles
        shortcut->setEnabled(false);
        connect(shortcut, &QShortcut::activated, this, std::move(action));
        m_timelineKeys.append({shortcut, overPreviewToo, filmKey});
    };
    // SPACE AND ESC ARE THE FILM'S WHILE IT IS UP (the user's answer after hand test I1b-3,
    // 2026-11-26, where an Esc pressed with the mouse resting on the bottom bar did nothing):
    // playing, or paused in the preview, Space pauses and plays on and Esc goes back to the
    // workspace wherever the pointer is in the window - the preview, the timeline, the bottom
    // bar, a panel, or the pen lifted away - except while a text field is being typed in
    // (updateTimelineKeys). With no film up, the pointer decides as before.
    addKey(QKeySequence(Qt::Key_Space), true,
           [this] { m_animatic->togglePlay(); }, true);
    // SPACE OVER THE CANVAS: A TAP PLAYS, A HOLD PANS (round PM-b, the user's answer 1 of
    // 2026-12-06; until then Space over the canvas only panned). Pressed and let go over the
    // canvas with no drag while it was held, it starts Playback Mode and plays, as the
    // timeline's Space does; held with a drag it pans as always, and its release after a pan
    // never plays (DrawingCanvas::spaceTapped). Decided by whether a drag happened, never by
    // the clock. Let go over the canvas too - not after the pointer has gone elsewhere.
    connect(m_canvas, &DrawingCanvas::spaceTapped, this, [this] {
        if (!m_animatic || m_animatic->previewVisible() || m_animatic->isPlaying())
            return;
        if (!m_spaceDownOverCanvas || !m_pointerOverCanvas || !m_canvas->isVisible() || typingInTextField())
            return; // pressed elsewhere (noteSpaceDown), or let go elsewhere
        m_animatic->togglePlay();
    });
    addKey(QKeySequence(Qt::Key_Home), true, [this] { m_animatic->goFirst(); });
    addKey(QKeySequence(Qt::Key_End), true, [this] { m_animatic->goLast(); });
    addKey(QKeySequence(Qt::Key_Escape), true, [this] {
        if (m_stageModeOn) // Stage mode's (batch 6c), wherever the pointer rests
            m_canvas->stageModeKey(false);
        else if (!m_animatic->previewVisible() && clearFrameSelection())
            return; // the frames selected on the FRAMES lane, in the workspace (round FC-a)
        else
            m_animatic->leavePreview();
    }, true);
    // The film coming up or going, playing or pausing, and the keyboard moving into or out of
    // a text field all change whose Space and Esc are, with no move of the pointer.
    connect(m_animatic, &AnimaticPage::previewShownChanged, this, [this] { updateTimelineKeys(); });
    connect(m_animatic, &AnimaticPage::playingChanged, this, [this] { updateTimelineKeys(); });
    connect(qApp, &QApplication::focusChanged, this, [this] { updateTimelineKeys(); });
    // Delete only over the timeline itself: over the preview it would be
    // deleting a panel the artist is not looking at. A selected camera key
    // (Phase 1C) is what it deletes first.
    addKey(QKeySequence(Qt::Key_Delete), false,
           [this] { timelineDelete(); });
    // M (Phase 2E, D19; the user's Q1): a pinned camera key at the PLAYING
    // frame. Not one of the pointer-gated keys above: the artist taps the
    // beats in while watching the preview, wherever the pointer rests. While
    // the film is paused it is Photoshop's M, the rectangle selection (batch C,
    // the user's choice of 2026-11-10; it did nothing paused before). A text
    // field with the focus keeps its own M.
    QShortcut *mark = new QShortcut(QKeySequence(Qt::Key_M), this);
    mark->setContext(Qt::WindowShortcut);
    mark->setAutoRepeat(false);
    connect(mark, &QShortcut::activated, this, [this] {
        if (m_animatic && m_animatic->isPlaying())
            cameraMarkKey();
        else
            toolKey(DrawingCanvas::SelectRect);
    });

    // THE ARROWS (the user's answers after hand test OS1, 2026-11-27; Left / Right were the
    // panel before and after, and only with the pointer over the timeline or the preview -
    // in hand test I2-2 they "did nothing"): wherever the pointer is in the workspace,
    // never while a text field is typed in (updateTimelineKeys disarms them then). Left /
    // Right and Shift+Left / Shift+Right step frames and run on while held; Up / Down step
    // panels, one a press, as Left / Right did. A slider or a drop-down list that has the
    // keyboard keeps its arrows while the pointer is over it (arrowKeyStaysWith). Home, End
    // and Ctrl+Left / Ctrl+Right are as they were.
    auto arrowKey = [this](const QKeySequence &sequence, bool held, std::function<void()> action) {
        QShortcut *shortcut = new QShortcut(sequence, this);
        shortcut->setContext(Qt::WindowShortcut);
        shortcut->setAutoRepeat(held);
        connect(shortcut, &QShortcut::activated, this, std::move(action));
        m_arrowKeys.append(shortcut);
    };
    arrowKey(QKeySequence(Qt::Key_Left), true, [this] { stepFrame(-1); });
    arrowKey(QKeySequence(Qt::Key_Right), true, [this] { stepFrame(1); });
    arrowKey(QKeySequence(Qt::SHIFT | Qt::Key_Left), true, [this] { stepLayerFrame(-1); });
    arrowKey(QKeySequence(Qt::SHIFT | Qt::Key_Right), true, [this] { stepLayerFrame(1); });
    // Up / Down with the pointer over the Layers list select the layer above or below there
    // (layerListArrow, the user's word after hand test LR); anywhere else they are the panels.
    arrowKey(QKeySequence(Qt::Key_Up), false, [this] {
        if (!layerListArrow(true) && m_animatic)
            m_animatic->goPrev();
    });
    arrowKey(QKeySequence(Qt::Key_Down), false, [this] {
        if (!layerListArrow(false) && m_animatic)
            m_animatic->goNext();
    });

    // ...and the canvas's keys go to the canvas while the pointer is over IT
    // (routeCanvasKey, below).
    m_canvas->installEventFilter(this);
    qApp->installEventFilter(new CanvasKeyRouter(this));
}

// THE CANVAS'S KEYS FOLLOW THE POINTER TOO (the trial of 2026-11-09). Space on the
// canvas is the pan modifier, Enter lands a transform or a paste, Esc cancels one -
// and all three went to whichever widget held the keyboard. A tap in the Layers list
// gives that list the keyboard, and a pen stroke on the canvas never takes it back
// (a tablet press is not a mouse click), so twice in the trial a held Space went to
// the Layers list and the pen painted where a pan was meant; an Enter went the same
// way. So: a Space, Enter or Esc pressed while the pointer is over the canvas is
// handed to the canvas first, whatever has the keyboard. A field being typed in
// keeps its keys; so does a dialog, a menu or a popover (another window's); a
// shortcut on the key (the timeline's Space, Stage mode's Enter) has already been
// taken by then. What the canvas does not use goes on to where it was going. One
// exception (2026-11-15): Enter with the Move tool's box open is the canvas's wherever
// the pointer is - the same keyboard owners keep it.
bool StoryboardPage::routeCanvasKey(QObject *receiver, QKeyEvent *event)
{
    const int key = event->key();
    const bool space = key == Qt::Key_Space;
    // R held turns the view (batch C): a Space-like hold, with no Shift (Shift+R resets).
    const bool turn = key == Qt::Key_R && !(event->modifiers() & Qt::ShiftModifier);
    if (space && event->type() == QEvent::KeyRelease && !event->isAutoRepeat())
        m_spaceDownAway = false; // the Space is up, wherever its release went
    if (!m_canvas || receiver == m_canvas || !receiver->isWidgetType())
        return false;
    if (!space && !turn && key != Qt::Key_Return && key != Qt::Key_Enter && key != Qt::Key_Escape)
        return false;
    // Alt still down with Enter is Enter for an open Move box (the Enter hand test of
    // 2026-11-15: Alt+Enter twenty-odd times, the box never landed) - the menu bar is walked
    // only once Alt is let go, and then it has the keyboard and keeps its Enter (below). Ctrl
    // and Meta stay the shortcuts'; every other key with Alt too.
    const bool enterForBox = (key == Qt::Key_Return || key == Qt::Key_Enter) && m_canvas->moveBoxOpen();
    const Qt::KeyboardModifiers shortcutMods = enterForBox ? (Qt::ControlModifier | Qt::MetaModifier)
                                                           : (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    if (event->modifiers() & shortcutMods)
        return false;
    auto *widget = static_cast<QWidget *>(receiver);
    // Only where the key was SENT - the widget with its window's keyboard - never where
    // an unused key is passed on to afterwards. A line edit lets Enter go on to its
    // parents once it has taken it (and Esc always): handed on from there, an Enter
    // typed into a field would also have landed a paste on the canvas.
    const QWidget *focus = widget->window()->focusWidget();
    if (focus ? focus != widget : widget != widget->window())
        return false;
    const bool ours = widget->window() == m_canvas->window();
    const bool release = event->type() == QEvent::KeyRelease;
    // The release of a Space the canvas holds is the canvas's wherever it lands -
    // another window's widget included - so the pan modifier can never stay on.
    if (space && release && !event->isAutoRepeat() && m_canvas->spaceHeld()) {
        m_canvas->routedKey(event);
        return ours;
    }
    if (turn && release && !event->isAutoRepeat() && m_canvas->rotateHeld()) {
        m_canvas->routedKey(event); // ...and so is R's (batch C)
        return ours;
    }
    if (!ours)
        return false; // a dialog's, a menu's, a popover's own key
    for (const char *typing : {"QLineEdit", "QTextEdit", "QPlainTextEdit", "QAbstractSpinBox", "QComboBox",
                               "QAbstractItemView", "QMenuBar"})
        if (widget->inherits(typing))
            return false; // a field being typed in keeps its keys (a list or the menu bar being walked, too)
    // While the canvas holds Space its repeats are the canvas's too, wherever the
    // pointer has gone by then (a pan drag runs off the canvas).
    if (space && m_canvas->spaceHeld())
        return m_canvas->routedKey(event);
    if (turn && m_canvas->rotateHeld())
        return m_canvas->routedKey(event);
    if (release)
        return false;
    // ENTER LANDS AN OPEN MOVE BOX WHEREVER THE POINTER IS (the user's answer of 2026-11-15, as
    // Photoshop): with the pen on the Move bar, over a panel or out of range, not only over the
    // canvas. The keyboard owners above keep their Enter - a text or number field, a combo, a
    // list, the menu bar being walked - and a dialog's, a menu's or a popover's is another
    // window's. Nothing else changes: Space, R and Esc still follow the pointer.
    if ((key == Qt::Key_Return || key == Qt::Key_Enter) && m_canvas->isVisible() && m_canvas->moveBoxOpen())
        return m_canvas->routedKey(event);
    const bool overPreview = m_pointerOverPreview && m_animatic && m_animatic->previewVisible();
    if (!m_pointerOverCanvas || overPreview || !m_canvas->isVisible()) {
        // A SPACE PRESSED ON THE WAY (the batch A hand test, at 108 s: Space went down while
        // the pen was crossing a floating toolbar towards the canvas, 22 ms before it got
        // there, and the pen touched down 240 ms after). Still down when the pointer comes
        // over the canvas, it is the canvas's from then (pointerArrivedOverCanvas). (Until round
        // FC-a not when a button had the keyboard: a button took Space as its own press. No
        // button takes it now - keepSpaceFromButton - so the Space is the pan's there too.)
        if (space && !event->isAutoRepeat() && !overPreview && m_canvas->isVisible())
            m_spaceDownAway = true;
        return false;
    }
    return m_canvas->routedKey(event);
}

// ESC CLEARS THE FRAMES SELECTED (round FC-a, answer 2): see the header. Over the timeline its Esc
// shortcut does it (the film's first, when it is up); elsewhere in the workspace this does, for an
// Esc no one used - only where the key was sent, in this page's window, never a field's, a
// list's, a combo's or the menu bar's, and after the canvas's own (a move or a paste cancelled).
bool StoryboardPage::routeFramesEsc(QObject *receiver, QKeyEvent *event)
{
    if (event->key() != Qt::Key_Escape || event->type() != QEvent::KeyPress || !receiver->isWidgetType()
        || !isVisible() || m_layerKeyFocus.drawingIds.isEmpty())
        return false;
    if (event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier | Qt::ShiftModifier))
        return false;
    auto *widget = static_cast<QWidget *>(receiver);
    const QWidget *focus = widget->window()->focusWidget();
    if (focus ? focus != widget : widget != widget->window())
        return false;
    if (widget->window() != window())
        return false; // a dialog's, a menu's, a popover's own Esc
    for (const char *typing : {"QLineEdit", "QTextEdit", "QPlainTextEdit", "QAbstractSpinBox", "QComboBox",
                               "QAbstractItemView", "QMenuBar"})
        if (widget->inherits(typing))
            return false;
    return clearFrameSelection();
}

// SPACE NEVER PRESSES A BUTTON (the user's word after hand test LT, 2026-11-28: "Space over the
// bottom bar pressed the panel strip's focused "+" and added panels. Space must never press a
// focused button, anywhere. Keep Space's own uses"). Space's own uses have had it by now - the
// film's and the timeline's Space are shortcuts (taken before any widget sees the key), the
// canvas's pan was routed just before (routeCanvasKey) - so a Space still going to a button, or
// to a drop-down list (whose Space opens its list, as a press would), is no one's: it is taken
// here and does nothing. Its release too, so that no button is left half-pressed. In every
// window: a dialog's buttons as well (Enter still presses a dialog's default one). Only where the
// key was sent - the widget with its window's keyboard. A text field keeps its Space.
bool StoryboardPage::keepSpaceFromButton(QObject *receiver, QKeyEvent *event)
{
    if (event->key() != Qt::Key_Space || !receiver->isWidgetType())
        return false;
    auto *widget = static_cast<QWidget *>(receiver);
    const QWidget *focus = widget->window()->focusWidget();
    if (focus != widget)
        return false;
    const auto *combo = qobject_cast<const QComboBox *>(widget);
    if (!qobject_cast<const QAbstractButton *>(widget) && !(combo && !combo->isEditable()))
        return false;
    event->accept();
    if (event->type() == QEvent::KeyPress && !event->isAutoRepeat())
        ++m_spaceKeptFromButtons; // (one a press: its release and repeats are taken, not counted)
    return true;
}

// PLAYBACK MODE'S NOTE (round PM, the user's word: "The status-bar note says 'Esc or click to return
// to drawing' in place of 'click to return to drawing'"): what the preview shows and how to leave
// it - the words of the chip that was painted over the picture until then, now in the status bar
// (the UI rule: nothing is written over the canvas) - and after them THE PREVIEW'S FRAME NOTE (the
// user's word after hand test LT): the panel under the playhead - the one the preview shows, the
// canvas's own too (its drawings stay where the workspace left them while the film is up) - its
// selected layer and that layer's frame at the playhead, worked out as the canvas works out its own
// (DrawingCanvas::runNoteFor). "PREVIEW · Scene 1 — Panel 3 · Esc or click to return to drawing ·
// Gull · frame 2 of 3 · held 6 frames". A null string with no film up: the canvas's own note.
QString StoryboardPage::previewRunNoteText() const
{
    if (!m_animatic || !m_animatic->previewVisible())
        return QString();
    const QString dot = QStringLiteral("  ") + QChar(0x00B7) + QStringLiteral("  ");
    const QString caption = m_animatic->previewCaption();
    const QString mode = QStringLiteral("PREVIEW") + (caption.isEmpty() ? QString() : dot + caption) + dot
        + QStringLiteral("Esc or click to return to drawing");
    const Panel *panel = m_animatic->playheadPanel();
    const Layer *layer = panel ? panel->activeLayer() : nullptr;
    if (!layer || !panel->layerHasRun(*layer))
        return mode; // nothing of a run to name: no frame note (not the canvas's)
    const int fps = cameraFps();
    const int frames = qMax(1, shotcam::panelFrames(*panel, fps));
    const double at = shotcam::panelAt(qBound(0, m_animatic->playheadFrameInPanel(), frames - 1), frames);
    if (layer->hasCycles()) // (round FC-b: on a repeat, which time through)
        return mode + dot
            + DrawingCanvas::runNoteAt(*layer, panel->runFrameAtPlace(*layer, at),
                                       qMax(1, int(std::lround(double(frames) * qMax(1, layer->runRate) / fps))), fps);
    return mode + dot + DrawingCanvas::runNoteFor(*layer, panel->drawingAtPlace(*layer, at), fps);
}

// TAB (batch C): see the header. Only where the key was sent (the widget with its window's
// keyboard), only in this page's window and while the page shows; a text being typed in
// keeps its Tab. Everything else in the window - a button, the Layers list, the canvas -
// gives Tab to the toolbars, as Photoshop's panels do.
bool StoryboardPage::routeToolbarsKey(QObject *receiver, QKeyEvent *event)
{
    if (event->key() != Qt::Key_Tab || !receiver->isWidgetType() || !isVisible())
        return false;
    if (event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
        return false;
    auto *widget = static_cast<QWidget *>(receiver);
    const QWidget *focus = widget->window()->focusWidget();
    if (focus ? focus != widget : widget != widget->window())
        return false;
    if (widget->window() != window())
        return false; // a dialog's, a menu's, a popover's own Tab
    for (const char *typing : {"QLineEdit", "QTextEdit", "QPlainTextEdit", "QAbstractSpinBox"})
        if (widget->inherits(typing))
            return false;
    if (event->type() == QEvent::KeyPress && !event->isAutoRepeat())
        setToolbarsHiddenByTab(!m_toolbarsTabHidden);
    return true;
}

// THE TOOL KEYS (batch C): see the header. Not in Stage mode (it has its own tool) nor
// while the Brush Settings studio holds the bars down - a press on the bar could not
// reach the tool there either.
void StoryboardPage::toolKey(DrawingCanvas::Tool tool)
{
    if (!m_canvas || !m_floatToolbar || m_stageModeOn || (m_brushStudio && m_brushStudio->isVisible()))
        return;
    if (tool == DrawingCanvas::SelectRect || tool == DrawingCanvas::Lasso) {
        if (m_pickSelectionMode)
            m_pickSelectionMode(tool); // the Select button, in that mode
        return;
    }
    const char *name = tool == DrawingCanvas::Brush    ? "toolBrush"
                       : tool == DrawingCanvas::Eraser ? "toolEraser"
                       : tool == DrawingCanvas::Fill   ? "toolFill"
                                                       : "toolMove";
    // Checked as a press checks it - the exclusive group unchecks the old tool and the
    // button's toggled() sets the canvas's tool - but no click: a click on Brush or
    // Eraser also opens the Library.
    const bool ontoEraser = tool == DrawingCanvas::Eraser && m_canvas->tool() != DrawingCanvas::Eraser;
    if (auto *button = m_floatToolbar->findChild<QPushButton *>(QLatin1String(name)))
        button->setChecked(true);
    // The E key closes the Library as every tool key but B always has. (Until 2026-11-21 any
    // toggle onto the Eraser did; the Eraser BUTTON's click no longer does - it is the
    // Library's own button and re-scopes it without a close-and-reopen.)
    if (ontoEraser)
        closeBrushLibrary();
}

// THE EYEDROPPER (batch D): see the header. Not in Stage mode (its tool is the camera's) nor
// while the Brush Settings studio holds the bars down - as the tool keys.
void StoryboardPage::toggleColorPick()
{
    if (!m_canvas || m_stageModeOn || (m_brushStudio && m_brushStudio->isVisible()))
        return;
    m_canvas->armColorPick(!m_canvas->colorPickArmed());
}

void StoryboardPage::noteAltKey(QObject *receiver, bool down)
{
    if (!m_canvas)
        return;
    if (!down) { // let go anywhere: never left held
        m_canvas->setAltHeld(false);
        return;
    }
    if (receiver->isWidgetType() && static_cast<QWidget *>(receiver)->window() == m_canvas->window())
        m_canvas->setAltHeld(true);
}

void StoryboardPage::editFlipHorizontal()
{
    if (m_canvas)
        m_canvas->flipTransform(true);
}

void StoryboardPage::editFlipVertical()
{
    if (m_canvas)
        m_canvas->flipTransform(false);
}

bool StoryboardPage::canFlipTransform() const
{
    return m_canvas && m_canvas->canFlipTransform();
}

const QString StoryboardPage::kColorsPanelKey = QStringLiteral("storyboard/colorsPanel/v1/visible");
const QString StoryboardPage::kLastPanelKey = QStringLiteral("storyboard/floatPanels/v1/lastOpened");

// ONE PANEL AT LAUNCH (batch D; the user's answer to D-3, 2026-11-14): of the Library and the
// Colors panel, which reopens - the one left open, or, both left open, the one opened last
// (they share the spot under the tools bar and never reopen on top of each other).
QString StoryboardPage::panelToRestoreAtLaunch()
{
    const QSettings s = sankoSettings();
    const bool library = s.value(QStringLiteral("storyboard/brushLibrary/v1/visible"), false).toBool();
    const bool colors = s.value(kColorsPanelKey, false).toBool();
    if (library && colors)
        return s.value(kLastPanelKey).toString() == QLatin1String("colors") ? QStringLiteral("colors")
                                                                            : QStringLiteral("library");
    return library ? QStringLiteral("library") : colors ? QStringLiteral("colors") : QString();
}

QWidget *StoryboardPage::colorsPanelForTest() const
{
    return m_colorsPanel;
}

void StoryboardPage::setColorsPanelShown(bool shown)
{
    if (!m_colorsPanel)
        return;
    sankoSettings().setValue(kColorsPanelKey, shown);
    if (shown) {
        fitColorsPanel();
        m_colorsPanel->placeAtDefault();
        m_colorsPanel->setVisible(true);
        m_colorsPanel->raise();
        m_colorsPanel->placeAtDefault(); // shown: its real height places it over the bar
    } else {
        m_colorsPanel->setVisible(false);
    }
}

// CLOSED IS CLOSED (the user, 2026-11-21: "a panel closed by a click outside counts as closed,
// so it doesn't reopen at the next launch"). Until then a rule closing a panel - a stroke,
// another tool - was "not the user choosing hidden", and it reopened at the next launch. Now
// every close is remembered as closed, whatever closed it: a click outside, a menu entry, a
// tool key, the other panel opening over it. (The Studio's and a minimised window's hiding
// are not closes: FloatingToolWindow's own, and they come back.) Only an open one is closed:
// a panel that is not showing keeps what is remembered of it (the launch's one-panel rule).
void StoryboardPage::closeColorsPanel()
{
    if (m_colorsPanel && m_colorsPanel->isVisible())
        setColorsPanelShown(false);
}

void StoryboardPage::closeBrushLibrary()
{
    if (m_brushLibPanel && m_brushLibPanel->isVisible() && !(m_brushStudio && m_brushStudio->isVisible()))
        m_brushLibPanel->setVisible(false); // (under the Studio the Library stays put)
}

void StoryboardPage::anchorColorsPanel()
{
    if (m_colorsPanel && m_colorsPanel->isVisible()) {
        fitColorsPanel();
        m_colorsPanel->placeAtDefault();
    }
}

// As the Library (BrushLibraryPanel::reanchor): the panel never covers the tools bar, so its
// height is cut to the room on the side it opens (floored at a few rows - below that the
// window's clamp takes over, as everywhere else); cut short, its colours scroll, the bar
// beside them. With room, the body's own size and no bar: as it always was.
void StoryboardPage::fitColorsPanel()
{
    if (!m_colorsPanel || !m_colorsScroll || !m_colorPanelBody)
        return;
    const QSize body = m_colorPanelBody->sizeHint();
    int room = body.height();
    if (m_canvas && m_floatToolbar && m_floatToolbar->isVisible()) {
        const int k = FloatingToolWindow::kMargin;
        const QPoint origin = m_canvas->mapToGlobal(QPoint(0, 0));
        const QRect margin = QRect(origin, m_canvas->size()).adjusted(k, k, -k, -k);
        const QRect toolbar = m_floatToolbar->frameGeometry();
        const bool toolbarOnTop = toolbar.center().y() < origin.y() + m_canvas->height() / 2; // as the anchor's
        const int available = toolbarOnTop ? margin.bottom() - (toolbar.bottom() + 1 + k) + 1
                                           : (toolbar.top() - k) - margin.top();
        // Less the title bar and the 1 px border round it.
        const QWidget *header = m_colorsPanel->findChild<QWidget *>(QStringLiteral("colorsHeader"));
        const QMargins edge = m_colorsPanel->layout() ? m_colorsPanel->layout()->contentsMargins() : QMargins();
        room = available - (header ? header->height() : 0) - edge.top() - edge.bottom();
    }
    const int h = qBound(qMin(160, body.height()), room, body.height());
    const bool cut = h < body.height();
    m_colorsScroll->setVerticalScrollBarPolicy(cut ? Qt::ScrollBarAlwaysOn : Qt::ScrollBarAlwaysOff);
    const int bar = cut ? m_colorsScroll->verticalScrollBar()->sizeHint().width() : 0;
    m_colorsScroll->setFixedSize(body.width() + bar, h);
    m_colorsPanel->adjustSize();
}

// A CLICK OUTSIDE THE BRUSH LIBRARY OR THE COLORS PANEL CLOSES IT (the user's rules,
// 2026-11-21; the list is in createFloatingToolbar). Every press and release in the
// application passes here on its way to the widget it is for (CanvasKeyRouter), and is never
// taken: the click still does its own job.
//  - A press ANYWHERE BUT A BUTTON decides at once: outside a panel, that panel closes.
//  - A press ON A BUTTON waits for the button's click - its release over the same button:
//    let go off it, the press closes nothing.
//  - THE MENU BAR AND ITS MENUS (the user, 2026-11-21): a click on the menu bar closes nothing
//    by itself, nor does a press in one of its menus; CHOOSING an entry there does - a release
//    over it - except the panel's own entry, View > Library or View > Colors, which toggles
//    it. (Chosen with the keyboard, or by its shortcut, an entry closes nothing: keys never
//    did, but the tool keys.)
//  - A click that only DISMISSES a popup - Qt hands it to the popup, wherever it falls - is a
//    click where it falls.
// One look per press: Qt hands a press on to the parents of a widget that leaves it, and
// makes a mouse press of a pen's - each a copy with the press's own time and place.
namespace {
// The menu of the menu bar this widget is, or is in - a menu, or a menu's submenu; null for
// anything else. (Every menu of the bar is made with addMenu(title), on the bar or on a menu
// of it, so its parents lead to the bar; a context menu's do not.)
QMenu *menuBarMenuOf(QWidget *at)
{
    QMenu *menu = nullptr;
    for (QWidget *w = at; w; w = w->parentWidget()) {
        if (!menu)
            menu = qobject_cast<QMenu *>(w);
        if (qobject_cast<QMenuBar *>(w))
            return menu;
    }
    return nullptr;
}

bool inMenuBar(QWidget *at)
{
    for (QWidget *w = at; w; w = w->parentWidget()) {
        if (qobject_cast<QMenuBar *>(w))
            return true;
        if (w->isWindow())
            break;
    }
    return false;
}
} // namespace

void StoryboardPage::notePanelClick(QObject *receiver, QSinglePointEvent *event)
{
    if (!receiver->isWidgetType())
        return; // the window's own copy: its widget's comes next
    auto *at = static_cast<QWidget *>(receiver);
    const QEvent::Type type = event->type();
    const QPoint global = event->globalPosition().toPoint();
    if (type == QEvent::MouseButtonRelease || type == QEvent::TabletRelease
        || type == QEvent::NonClientAreaMouseButtonRelease) {
        m_panelPressSeen = false;
        const QPointer<QWidget> button = m_panelPressButton;
        m_panelPressButton.clear();
        if (button && button->rect().contains(button->mapFromGlobal(global))) {
            closePanelsClickedOutside(button, event);
            return;
        }
        // An entry of the menu bar's menus CHOSEN: let go over it - pressed there, or dragged
        // down to it from the bar. (A release's copies come here again: closing twice closes
        // once, and the panel's own entry is left alone each time.)
        if (QMenu *menu = menuBarMenuOf(at)) {
            QAction *chosen = menu->actionAt(menu->mapFromGlobal(global));
            if (chosen && chosen->isEnabled() && !chosen->isSeparator() && !chosen->menu()
                && !(m_brushStudio && m_brushStudio->isVisible())) {
                if (chosen != m_brushLibViewAction)
                    closeBrushLibrary();
                if (chosen != m_colorsViewAction)
                    closeColorsPanel();
            }
        }
        return;
    }
    if (m_panelPressSeen && m_panelPressTime == event->timestamp() && m_panelPressAt == event->globalPosition())
        return;
    m_panelPressSeen = true;
    m_panelPressTime = event->timestamp();
    m_panelPressAt = event->globalPosition();
    m_panelPressButton.clear();
    // A press that dismisses a popup falls where it falls - outside SankoTV, nowhere.
    if (QWidget *popup = at->window(); popup->windowType() == Qt::Popup
        && !popup->rect().contains(popup->mapFromGlobal(global))) {
        at = QApplication::widgetAt(global);
        if (!at)
            return;
    }
    if (inMenuBar(at) || menuBarMenuOf(at))
        return; // the bar, or a press in one of its menus: the choosing is at the release
    m_panelPressButton = qobject_cast<QAbstractButton *>(at);
    if (!m_panelPressButton)
        closePanelsClickedOutside(at, event);
}

// Closes each open panel the click at `at` is outside of. INSIDE a panel: the panel itself, a
// menu or a dialog it opened (their parents lead to it), its own buttons, and - the Colors
// panel's alone - a press on the canvas that picks a colour. While the Studio is up (opened
// from the Library, which lies hidden under it) nothing closes.
void StoryboardPage::closePanelsClickedOutside(QWidget *at, const QSinglePointEvent *event)
{
    if (m_brushStudio && m_brushStudio->isVisible())
        return;
    const auto within = [at](const QWidget *panel) {
        for (const QWidget *w = at; w; w = w->parentWidget())
            if (w == panel)
                return true;
        return false;
    };
    if (m_brushLibPanel && !within(m_brushLibPanel) && at != m_brushToolButton && at != m_eraserToolButton)
        closeBrushLibrary();
    const bool pick = at == m_canvas && event->button() == Qt::LeftButton
        && m_canvas->pressWouldPickColor(event->modifiers());
    if (m_colorsPanel && !within(m_colorsPanel) && at != m_colorSwatch && !pick)
        closeColorsPanel();
}

// Photoshop's [ and ] (CS6 on): the step is 1 under 10, 10 under 100, 25 under 200, 50
// under 300, 100 under 1000 and 250 above, and a size between steps goes to the step's
// next multiple (15 -> 20 up, -> 10 down). Down takes the step of the range below, so
// 100 goes to 90 and 10 to 9. Never under 1.
int StoryboardPage::bracketSizeStep(int size, int direction)
{
    auto stepAt = [](int s) {
        return s < 10 ? 1 : s < 100 ? 10 : s < 200 ? 25 : s < 300 ? 50 : s < 1000 ? 100 : 250;
    };
    if (direction > 0) {
        const int step = stepAt(size);
        return (size / step + 1) * step;
    }
    if (size <= 1)
        return 1;
    const int step = stepAt(size - 1);
    return qMax(1, ((size - 1) / step) * step);
}

bool StoryboardPage::stepToolSize(int direction)
{
    return m_stepToolSize && m_stepToolSize(direction);
}

// WHERE THE POINTER IS, FROM ITS MOVES (the batch A hand test, 2026-11-10). The canvas's
// Enter and Leave said it, and a pen does not send them reliably: with the Brush or the
// Eraser the canvas takes the pen's moves itself, so Qt makes no mouse move of them and
// no Enter - a pen coming from the Layers dock or the Panel Strip arrived with none, and
// one coming from a floating toolbar got its Enter and a Leave in the same instant. So
// twelve times out of thirteen the canvas was "left" while the pen was over it, a Space
// went to the list, and the pen painted. Every pen and mouse move and press now says it
// too: the widget a real one is sent to first is the one under the pointer (Qt passes it
// on to the parents as a copy that is not spontaneous, so those are skipped). The canvas
// or anything on it: over the canvas; anything else, in any window: not. A drag's moves go
// to the widget it began on, wherever the pointer is, so during one the answer is that
// widget's. Enter and Leave still count too; the latest word wins. A press is seen here
// before the widget gets it, so a Space handed over on arrival is there for that press.
void StoryboardPage::notePointerAt(QObject *receiver, QPointerEvent *event)
{
    if (!m_canvas || !event->spontaneous() || !receiver->isWidgetType())
        return;
    if (m_ignoreRealPointerForTest) { // the gate: only the test's own pen speaks
        const QPointingDevice *device = event->pointingDevice();
        if (m_testPointerDevice < 0 || !device
            || device->uniqueId().numericId() != m_testPointerDevice)
            return;
    }
    const auto *widget = static_cast<const QWidget *>(receiver);
    if (!event->points().isEmpty()) { // for the arrows: is it over a slider that has the keyboard?
        m_pointerGlobal = event->points().first().globalPosition();
        m_pointerKnown = true;
    }
    const bool over = widget == m_canvas || m_canvas->isAncestorOf(widget);
    const bool arrived = over && !m_pointerOverCanvas;
    m_pointerOverCanvas = over;
    if (arrived)
        pointerArrivedOverCanvas();
}

// WHERE SPACE WENT DOWN (round PM-b, the user's answer 1; see the header). Every Space pressed
// in the application passes here first, before any widget has it; a repeat is the same press.
void StoryboardPage::noteSpaceDown(const QKeyEvent *event)
{
    if (event->key() != Qt::Key_Space || event->type() != QEvent::KeyPress || event->isAutoRepeat())
        return;
    const bool overPreview = m_pointerOverPreview && m_animatic && m_animatic->previewVisible();
    m_spaceDownOverCanvas = m_canvas && m_pointerOverCanvas && !overPreview && m_canvas->isVisible();
}

// The pointer has come over the canvas: a Space pressed on the way and still down is
// the canvas's from here, as if it had been pressed now.
void StoryboardPage::pointerArrivedOverCanvas()
{
    if (!m_spaceDownAway || !m_canvas)
        return;
    m_spaceDownAway = false;
    if (m_canvas->spaceHeld() || !m_canvas->isVisible()
        || (m_pointerOverPreview && m_animatic && m_animatic->previewVisible()))
        return;
    QKeyEvent press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
    m_canvas->routedKey(&press);
    m_canvas->forgetSpaceTap(); // pressed on the way, not over the canvas: a hold for a pan, never a tap (round PM-b)
}

void StoryboardPage::setPointerDeviceForTest(qint64 uniqueId)
{
    m_testPointerDevice = uniqueId;
    m_pointerOverCanvas = false;
    m_spaceDownAway = false;
    if (m_canvas)
        m_canvas->setPointerDeviceForTest(uniqueId); // the circle hears this pen too (batch G)
}

// THE GATE'S POINTER. Whose keys these are depends on Enter / Leave, and the
// real mouse sends those too: with the pointer resting where a test window
// opens, the real events arrived between the test's own and section (ag)
// failed six checks on code that had not changed (2026-10-03 - it had passed
// five times the day before, with the pointer parked elsewhere). A check
// that depends on where somebody left their mouse is not a gate. With this
// on, the page hears only the pointer events delivered through
// sendPointerEventForTest - which go through the same event filter, by the
// same sendEvent, as real ones - and does not read the cursor position.
void StoryboardPage::setRealPointerIgnoredForTest(bool ignored)
{
    m_ignoreRealPointerForTest = ignored;
    // (A real move over the preview or a bar woke a clear stage until round PM, which wakes
    // nothing: the preview and StageClear no longer hear the pointer.)
    if (m_canvas) // the Brush's circle and the cursor follow the test's pointer only (batch G)
        m_canvas->setRealPointerIgnoredForTest(ignored);
    m_pointerOverTimeline = false;
    m_pointerOverPreview = false;
    m_pointerOverCanvas = false;
    m_pointerLeftWindow = false;
    updateTimelineKeys();
}

void StoryboardPage::sendPointerEventForTest(QWidget *target, QEvent *event)
{
    m_inTestPointerEvent = true;
    QCoreApplication::sendEvent(target, event);
    m_inTestPointerEvent = false;
}

void StoryboardPage::updateTimelineKeys()
{
    // Over the preview - or, while it is up, out of the window altogether (a pen lifted away
    // after Play: hand test I1b-1's 27 unanswered Esc; the user's answer, batch I-1b round 2).
    const bool overPreview = (m_pointerOverPreview || m_pointerLeftWindow) && m_animatic
        && m_animatic->previewVisible();
    m_timelineKeysArmed = m_pointerOverTimeline || overPreview;
    // THE FILM'S OWN KEYS (the user's answer after hand test I1b-3): while the film is up -
    // playing, or paused in the preview - Space and Esc are armed wherever the pointer is,
    // and not at all while a text field is being typed in (the field keeps its Space and its
    // Esc). With no film up they follow the pointer, like the other keys.
    const bool filmUp = m_animatic && (m_animatic->previewVisible() || m_animatic->isPlaying());
    m_filmKeysArmed = filmUp && !typingInTextField();
    bool escArmed = false;
    for (const TimelineKey &key : std::as_const(m_timelineKeys)) {
        bool armed = m_pointerOverTimeline || (overPreview && key.overPreviewToo);
        if (key.filmKey && filmUp)
            armed = m_filmKeysArmed;
        key.shortcut->setEnabled(armed);
        if (key.shortcut->key() == QKeySequence(Qt::Key_Escape))
            escArmed = armed;
    }
    // The arrows are the workspace's wherever the pointer is, but never a text field's
    // (Up and Down too: a field does not claim them, so they would leak past it).
    const bool arrowsArmed = !typingInTextField();
    for (QShortcut *key : std::as_const(m_arrowKeys))
        key->setEnabled(arrowsArmed);
    // Stage mode's Esc is on the timeline's, while that one is armed: two enabled
    // shortcuts on one key would fire neither.
    for (QShortcut *key : std::as_const(m_stageKeys))
        key->setEnabled(m_stageModeOn
                        && !(key->key() == QKeySequence(Qt::Key_Escape) && escArmed));
}

// A text or number field has the keyboard: what is typed there is the field's, Space and Esc
// too. The application's focus widget, so a field in a floating bar counts; with the window
// not the active one (the gate on a machine in use), this window's own.
bool StoryboardPage::typingInTextField() const
{
    const QWidget *focus = QApplication::focusWidget();
    if (!focus)
        focus = window() ? window()->focusWidget() : nullptr;
    if (!focus)
        return false;
    if (const auto *line = qobject_cast<const QLineEdit *>(focus))
        return !line->isReadOnly();
    if (const auto *text = qobject_cast<const QTextEdit *>(focus))
        return !text->isReadOnly();
    if (const auto *plain = qobject_cast<const QPlainTextEdit *>(focus))
        return !plain->isReadOnly();
    return focus->inherits("QAbstractSpinBox");
}

int StoryboardPage::currentFlatIndex() const
{
    if (m_currentScene < 0 || m_currentScene >= m_scenes.size()
        || m_currentPanel < 0)
        return -1;
    int flat = 0;
    for (int i = 0; i < m_currentScene; ++i)
        flat += m_scenes.at(i)->panels.size();
    return flat + m_currentPanel;
}

bool StoryboardPage::flatToScenePanel(int flat, int *sceneIndex,
                                      int *panelIndex) const
{
    if (flat < 0)
        return false;
    for (int i = 0; i < m_scenes.size(); ++i) {
        const int count = m_scenes.at(i)->panels.size();
        if (flat < count) {
            *sceneIndex = i;
            *panelIndex = flat;
            return true;
        }
        flat -= count;
    }
    return false;
}

// A timeline click or a transport button asks for a panel by its position
// over ALL scenes; the strip only ever shows one scene, so this may change
// scene as well.
void StoryboardPage::selectFlatPanel(int flat)
{
    int scene = -1, panel = -1;
    if (!flatToScenePanel(flat, &scene, &panel))
        return;
    if (scene != m_currentScene) {
        selectScene(scene, panel); // one canvas switch, straight to that panel
    } else if (panel != m_currentPanel) {
        selectPanel(panel);
    } else if (m_animatic) {
        // Already the selected panel: nothing to select, but the request
        // still means "put the playhead here" (and leave a paused preview).
        m_animatic->setSelectedPanel(flat);
    }
    if (m_panelScroll && m_currentPanel >= 0
        && m_currentPanel < m_panelThumbs.size())
        m_panelScroll->ensureWidgetVisible(m_panelThumbs.at(m_currentPanel));
}

void StoryboardPage::onDurationChangeRequested(int sceneIndex, int panelIndex,
                                               int frames)
{
    if (sceneIndex < 0 || sceneIndex >= m_scenes.size())
        return;
    Scene *scene = m_scenes.at(sceneIndex);
    if (panelIndex < 0 || panelIndex >= scene->panels.size())
        return;
    Panel *panel = scene->panels.at(panelIndex);
    // FRAMES at the project's rate (2026-11-06, batch 5): at least 1, no
    // maximum (it was whole seconds, 1 to 30).
    const int fps = cameraFps();
    const int bounded = qMax(1, frames);
    if (refuseShotsEdit()) {
        // The timeline refuses the drag itself; should a request still
        // arrive, the clip snaps back to the duration it has.
        if (m_animatic)
            m_animatic->refreshTiming();
        return;
    }
    if (shotcam::panelFrames(*panel, fps) == bounded) {
        if (m_animatic)
            m_animatic->refreshTiming();
        loadShotInfo(); // the Duration row shows the length it has
        return;
    }
    if (scene->lengthLocked && m_undoStack) { // batch F1: from its neighbour, as far as it can give
        lockedDurationChange(sceneIndex, panelIndex, bounded);
        return;
    }
    if (!m_undoStack) {
        // No history to put it in (never the case inside the app): apply it
        // and say so the old way, rather than lose the edit.
        applyPanelDurationForUndo(panel, bounded, fps);
        emit documentChanged();
        return;
    }
    // Phase 2E: the pinned keys the new timing strands or brings back, in
    // the command's text and a note - in this scene and every later one.
    QVector<QVector<int>> after = filmLayout();
    after[sceneIndex][panelIndex] = bounded;
    QString note;
    const QString suffix = strandingSuffix(after, &note);
    m_undoStack->push(new PanelDurationCommand(this, panel, {panel->frames, panel->rate},
                                               {bounded, fps}, suffix));
    if (!note.isEmpty())
        sayWarning(note); // pinned camera keys outside their scene, or back
}

// THE ROLL (2026-11-06, Q4): two neighbouring panels, one step. Refused by
// the SHOTS lock like any length edit.
void StoryboardPage::onRollRequested(int sceneA, int panelA, int framesA, int sceneB, int panelB,
                                     int framesB)
{
    if (sceneA < 0 || sceneA >= m_scenes.size() || sceneB < 0 || sceneB >= m_scenes.size())
        return;
    Scene *sa = m_scenes.at(sceneA), *sb = m_scenes.at(sceneB);
    if (panelA < 0 || panelA >= sa->panels.size() || panelB < 0 || panelB >= sb->panels.size())
        return;
    Panel *a = sa->panels.at(panelA), *b = sb->panels.at(panelB);
    const int fps = cameraFps();
    const int fa = qMax(1, framesA), fb = qMax(1, framesB);
    if (refuseShotsEdit() || !m_undoStack) {
        if (m_animatic)
            m_animatic->refreshTiming();
        return;
    }
    if (shotcam::panelFrames(*a, fps) == fa && shotcam::panelFrames(*b, fps) == fb) {
        if (m_animatic)
            m_animatic->refreshTiming();
        return;
    }
    // THE SCENE LENGTH LOCK (batch F1): a roll across the cut to a locked scene is
    // refused - the timeline refuses it at the press; this is the backstop.
    if (sceneA != sceneB && (sa->lengthLocked || sb->lengthLocked)) {
        sayWarning(QStringLiteral("Scene %1's length is locked: the cut between scenes %2 and %3 stays.")
                    .arg((sa->lengthLocked ? sa : sb)->number).arg(sa->number).arg(sb->number));
        if (m_animatic)
            m_animatic->refreshTiming();
        return;
    }
    QVector<QVector<int>> after = filmLayout();
    after[sceneA][panelA] = fa;
    after[sceneB][panelB] = fb;
    QString note;
    const QString suffix = strandingSuffix(after, &note);
    auto *command = new PanelRollCommand(this, a, {a->frames, a->rate}, {fa, fps}, b,
                                         {b->frames, b->rate}, {fb, fps}, suffix);
    if (sa->lengthLocked && sceneA == sceneB) { // its camera keys keep their frames (decision 4)
        QVector<shotcam::PanelSpan> spans;
        for (const Panel *p : sa->panels)
            spans.append({p->uid.value(), p == a ? fa : p == b ? fb : shotcam::panelFrames(*p, fps)});
        command->setCamera(sa, sa->camera, lockedSceneCamera(sa, spans));
    }
    m_undoStack->push(command);
    if (!note.isEmpty())
        sayWarning(note); // pinned camera keys outside their scene, or back
}

void StoryboardPage::lockedDurationChange(int sceneIndex, int panelIndex, int frames)
{
    Scene *scene = m_scenes.value(sceneIndex);
    if (!scene || panelIndex < 0 || panelIndex >= scene->panels.size() || !m_undoStack)
        return;
    // THE SCENE LENGTH LOCK (batch F1, Figma F-1; decisions 4 and 6): a typed length takes
    // from the next panel (the previous one, for the last), which keeps 1 frame; asked for
    // more, it stops there and says so - it never reaches the panels beyond. Shorter, the
    // neighbour takes the frames. One step; the camera keys stay on their frames.
    const int fps = cameraFps();
    const int number = scene->number;
    Panel *panel = scene->panels.at(panelIndex);
    const auto snapBack = [this] {
        if (m_animatic)
            m_animatic->refreshTiming();
        loadShotInfo();
    };
    if (scene->panels.size() < 2) {
        sayWarning(QStringLiteral("Scene %1's length is locked, and panel %2 is its only panel: its length "
                               "cannot change.").arg(number).arg(panelIndex + 1));
        snapBack();
        return;
    }
    const int nbIndex = panelIndex + 1 < scene->panels.size() ? panelIndex + 1 : panelIndex - 1;
    Panel *nb = scene->panels.at(nbIndex);
    const int cur = shotcam::panelFrames(*panel, fps), nbFrames = shotcam::panelFrames(*nb, fps);
    const int wanted = qMax(1, frames);
    const int got = qMin(wanted, cur + nbFrames - 1);
    const int give = got - cur; // what the neighbour gives (negative: what it takes)
    const QString limit = QStringLiteral("Panel %1 could give only %2: panel %3 is %4, not %5 (scene %6's "
                                         "length is locked).")
                              .arg(nbIndex + 1).arg(shotcam::lengthText(nbFrames - 1, fps)).arg(panelIndex + 1)
                              .arg(shotcam::lengthText(got, fps), shotcam::lengthText(wanted, fps)).arg(number);
    if (give == 0) { // a 1-frame neighbour has nothing to give
        sayWarning(limit);
        snapBack();
        return;
    }
    QVector<shotcam::PanelSpan> spans;
    for (const Panel *p : scene->panels)
        spans.append({p->uid.value(), p == panel ? got : p == nb ? nbFrames - give : shotcam::panelFrames(*p, fps)});
    auto *command = new PanelRollCommand(this, panel, {panel->frames, panel->rate}, {got, fps}, nb,
                                         {nb->frames, nb->rate}, {nbFrames - give, fps});
    command->setText(QStringLiteral("Change Panel Duration"));
    command->setCamera(scene, scene->camera, lockedSceneCamera(scene, spans));
    m_undoStack->push(command);
    if (got != wanted)
        sayWarning(limit);
    else if (give > 0)
        sayNote(QStringLiteral("Panel %1 gave %2 to panel %3: scene %4's length is locked.")
                    .arg(nbIndex + 1).arg(shotcam::lengthText(give, fps)).arg(panelIndex + 1).arg(number));
    else
        sayNote(QStringLiteral("Panel %1 took the %2: scene %3's length is locked.")
                    .arg(nbIndex + 1).arg(shotcam::lengthText(-give, fps)).arg(number));
    loadShotInfo();
}

void StoryboardPage::toggleSceneLengthLock(int sceneIndex)
{
    Scene *scene = m_scenes.value(sceneIndex);
    if (!scene || !m_undoStack)
        return;
    const bool lock = !scene->lengthLocked;
    m_undoStack->push(new SceneLengthLockCommand(this, scene, lock));
    const int fps = cameraFps();
    const int frames = shotcam::sceneFrameCount(*scene, fps);
    sayNote(lock ? QStringLiteral("Scene %1's length is locked at %2 (%3 f).")
                       .arg(scene->number).arg(shotcam::lengthText(frames, fps)).arg(frames)
                 : QStringLiteral("Scene %1's length is unlocked.").arg(scene->number));
}

void StoryboardPage::applySceneLengthLockForUndo(Scene *scene, bool locked)
{
    if (!scene || !m_scenes.contains(scene))
        return;
    scene->lengthLocked = locked;
    if (m_animatic)
        m_animatic->refreshTiming();
}

void StoryboardPage::applySceneColorForUndo(Scene *scene, const QString &tag)
{
    if (!scene || !m_scenes.contains(scene))
        return;
    scene->colorTag = tag; // unsaved through the history's clean state, as every step
    if (m_animatic)
        m_animatic->refreshTiming(); // the SCENES row and the clips redrawn
    rebuildSceneList();              // the card's swatch
}

void StoryboardPage::setSceneColor(int sceneIndex, const QString &tag)
{
    Scene *scene = m_scenes.value(sceneIndex);
    if (!scene || !m_undoStack || scene->colorTag == tag)
        return;
    m_undoStack->push(new SceneColorCommand(this, scene, scene->colorTag, tag));
}

void StoryboardPage::setAllSceneLengthsLocked(bool lock)
{
    // LOCK ALL (batch F2, decision 5): with every scene locked, nothing in the film can
    // move against the sound. One step for the scenes it changes.
    if (!m_undoStack || m_scenes.isEmpty())
        return;
    QVector<Scene *> changing;
    for (Scene *scene : std::as_const(m_scenes))
        if (scene && scene->lengthLocked != lock)
            changing.append(scene);
    if (changing.isEmpty()) {
        sayWarning(lock ? QStringLiteral("Every scene's length is already locked.")
                     : QStringLiteral("No scene's length is locked."));
        return;
    }
    m_undoStack->push(new ScenesLengthLockCommand(this, changing, lock));
    const int n = int(m_scenes.size());
    if (lock)
        sayNote(n == 1 ? QStringLiteral("Scene %1's length is locked: nothing in the film can move against the "
                                        "sound.").arg(m_scenes.first()->number)
                       : QStringLiteral("All %1 scenes' lengths are locked: nothing in the film can move against "
                                        "the sound.").arg(n));
    else
        sayNote(n == 1 ? QStringLiteral("Scene %1's length is unlocked.").arg(m_scenes.first()->number)
                       : QStringLiteral("All %1 scenes' lengths are unlocked.").arg(n));
}

bool StoryboardPage::anySceneLengthLocked(bool locked) const
{
    for (const Scene *scene : m_scenes)
        if (scene && scene->lengthLocked == locked)
            return true;
    return false;
}

int StoryboardPage::playheadFilmFrame() const
{
    const Panel *panel = m_animatic ? m_animatic->playheadPanel() : nullptr;
    if (!panel)
        return -1;
    const int fps = cameraFps();
    for (int si = 0; si < m_scenes.size(); ++si) {
        const int pi = int(m_scenes.at(si)->panels.indexOf(const_cast<Panel *>(panel)));
        if (pi >= 0)
            return sceneFilmStart(si) + shotcam::panelStartFrame(*m_scenes.at(si), pi, fps)
                + m_animatic->playheadFrameInPanel();
    }
    return -1;
}

QString StoryboardPage::endSceneAtPlayheadBlocker(int sceneIndex, int *lastFrames) const
{
    // END SCENE AT PLAYHEAD (batch F2): the scene's last panel trimmed or lengthened so
    // the scene ends where the playhead is - its next scene starting on the playhead's
    // frame. Empty: it can; else why not, as the menu entry says it.
    const Scene *scene = m_scenes.value(sceneIndex);
    if (!scene || scene->panels.isEmpty())
        return QStringLiteral("No scene.");
    if (scene->lengthLocked)
        return QStringLiteral("The scene's length is locked.");
    const int fps = cameraFps();
    const int playhead = playheadFilmFrame();
    const int last = int(scene->panels.size()) - 1;
    const int lastStart = sceneFilmStart(sceneIndex) + shotcam::panelStartFrame(*scene, last, fps);
    const int frames = playhead - lastStart;
    if (playhead < 0 || frames < 1)
        return QStringLiteral("The playhead is before its last panel.");
    if (frames == shotcam::panelFrames(*scene->panels.at(last), fps))
        return QStringLiteral("The scene already ends at the playhead.");
    if (lastFrames)
        *lastFrames = frames;
    return QString();
}

void StoryboardPage::endSceneAtPlayhead(int sceneIndex)
{
    Scene *scene = m_scenes.value(sceneIndex);
    if (!scene || scene->panels.isEmpty() || !m_undoStack)
        return;
    if (refuseShotsEdit()) // it retimes a panel
        return;
    int frames = 0;
    const QString blocker = endSceneAtPlayheadBlocker(sceneIndex, &frames);
    if (!blocker.isEmpty()) {
        if (scene->lengthLocked)
            sayWarning(QStringLiteral("Scene %1's length is locked: unlock it to end it at the playhead.")
                        .arg(scene->number));
        return;
    }
    const int fps = cameraFps();
    const int last = int(scene->panels.size()) - 1;
    Panel *panel = scene->panels.at(last);
    const int was = shotcam::panelFrames(*panel, fps);
    // As a drag of the last panel's right edge to the playhead: one step, the scenes
    // after it moving with it, and the pinned keys it strands named.
    QVector<QVector<int>> after = filmLayout();
    after[sceneIndex][last] = frames;
    QString strandNote;
    const QString suffix = strandingSuffix(after, &strandNote);
    auto *command = new PanelDurationCommand(this, panel, {panel->frames, panel->rate}, {frames, fps}, suffix);
    command->setText(QStringLiteral("End Scene at Playhead") + suffix);
    m_undoStack->push(command);
    QString note = QStringLiteral("Scene %1 now ends at the playhead, %2: panel %3 is %4 (was %5).")
                       .arg(scene->number)
                       .arg(shotcam::timecodeText(sceneFilmStart(sceneIndex) + shotcam::sceneFrameCount(*scene, fps), fps))
                       .arg(last + 1)
                       .arg(shotcam::lengthText(frames, fps), shotcam::lengthText(was, fps));
    if (!strandNote.isEmpty())
        note += QStringLiteral(" ") + strandNote;
    if (strandNote.isEmpty())
        sayNote(note); // what it did, as asked
    else
        sayWarning(note); // ...and pinned camera keys outside their scene, or back
}

// Import Audio and Remove Audio, from the Edit menu or the audio track's own
// menu. On the SAME history as drawing: Ctrl+Z right after importing audio
// takes back the import, not the stroke before it. The undo-stack backstop
// marks the project unsaved, as it does for every other command.
void StoryboardPage::onAudioChangeRequested(const QString &newPath, bool linked,
                                            const QString &commandText)
{
    if (!m_animatic)
        return;
    const QString before = m_animatic->audioPath();
    const bool beforeLinked = m_animatic->audioLinked();
    if (before == newPath && beforeLinked == linked)
        return;
    if (!m_undoStack) {
        // No history to put it in (never the case inside the app): apply it
        // and say so the old way, rather than lose the edit.
        m_animatic->applyAudioPath(newPath, linked);
        emit documentChanged();
        return;
    }
    m_undoStack->push(new AudioTrackCommand(this, before, beforeLinked, newPath,
                                            linked, commandText));
}

void StoryboardPage::applyAudioPathForUndo(const QString &path, bool linked)
{
    if (m_animatic)
        m_animatic->applyAudioPath(path, linked); // pauses playback first
}

// A clip was dragged to a gap in its own scene. The press that started the
// drag already selected it, so "the current panel" is the one being moved
// and the strip's own reorder does the rest (same command, same no-op rule
// for a drop right beside itself).
void StoryboardPage::onTimelineMoveRequested(int flat, int flatGap)
{
    int scene = -1, panel = -1;
    if (!flatToScenePanel(flat, &scene, &panel))
        return;
    if (scene != m_currentScene || panel != m_currentPanel)
        selectFlatPanel(flat);
    const int sceneFirstFlat = flat - panel;
    movePanel(panel, flatGap - sceneFirstFlat); // an insertion index, 0..N
}

void StoryboardPage::onClipContextMenu(int flat, const QPoint &globalPos)
{
    Q_UNUSED(flat); // the timeline requested it as the selection first
    Scene *scene = currentScene();
    if (!scene || !currentPanel())
        return;
    QMenu menu(this);
    menu.setStyleSheet(QStringLiteral(
        "QMenu { background: #161616; color: #cccccc; border: 1px solid #2a2a2a; }"
        "QMenu::item { padding: 4px 18px; font-size: 11px; }"
        "QMenu::item:selected { background: #262626; color: #ffffff; }"
        "QMenu::item:disabled { color: #5c5c62; }")); // every menu's off grey (the UI tidy-up round; was #555555)
    QAction *add = menu.addAction(QStringLiteral("Add Panel After"));
    connect(add, &QAction::triggered, this,
            [this] { addPanelAfterSelected(); });
    QAction *duplicate = menu.addAction(QStringLiteral("Duplicate Panel"));
    connect(duplicate, &QAction::triggered, this, [this] { duplicatePanel(); });
    // The typing field for this clip's length (2026-11-06, Figma DUR-1).
    QAction *setDuration = menu.addAction(QStringLiteral("Set Duration..."));
    connect(setDuration, &QAction::triggered, this, [this] {
        if (m_animatic)
            m_animatic->openDurationField(currentFlatIndex());
    });
    menu.addSeparator();
    QAction *remove = menu.addAction(QStringLiteral("Delete Panel"));
    remove->setEnabled(scene->panels.size() > 1); // a scene keeps one panel
    connect(remove, &QAction::triggered, this,
            [this] { deleteSelectedPanel(); });
    // A move that leaves this clip's art (GROW-1, Figma 552:696): Grow to fit here too,
    // a right-click on the clip itself at any zoom, as the chip's and the CAMERA row's
    // menus offer it.
    QAction *grow = nullptr;
    int growScene = -1, growPanel = -1;
    if (flatToScenePanel(currentFlatIndex(), &growScene, &growPanel)) {
        const QString growText = growToFitText(growScene, growPanel);
        if (!growText.isEmpty()) {
            menu.addSeparator();
            grow = menu.addAction(growText);
            grow->setObjectName(QStringLiteral("cameraGrowToFit"));
            connect(grow, &QAction::triggered, this,
                    [this, growScene, growPanel] { growPanelToFit(growScene, growPanel); });
            addMoveFitEntries(&menu, growScene, growPanel); // batch E: Grow all, Start the move here
        }
    }
    // A LOCKED SHOTS track (Part B): the entries stay, greyed, so the lock is seen
    // where the edit was tried - their names alone, and why as their tooltip (the
    // user's rule, 2026-11-13; they said " (locked)" before). A margin is the SHOTS
    // track's (Q8), so Grow to fit with them.
    if (shotsLocked()) {
        for (QAction *a : {add, duplicate, setDuration, remove, grow})
            sankoGreyWithReason(&menu, a, QStringLiteral("The SHOTS track is locked."));
    }
    // Phase 1D: a Quick Move on this clip (Figma 1D-3).
    menu.addSeparator();
    addQuickMoveEntries(&menu, QStringLiteral("Quick Camera Move"), currentFlatIndex());
    if (m_clipMenuHookForTest) {
        m_clipMenuHookForTest(&menu);
        return;
    }
    menu.exec(globalPos);
}

void StoryboardPage::applyTimelineCollapsed(bool collapsed)
{
    if (!m_workSplitter || !m_animatic)
        return;
    if (collapsed) {
        // Still the expanded height at this point: the section announces
        // the collapse before any layout has run.
        if (!m_timelineHeightPending
            && m_animatic->height() > AnimaticPage::kHeaderHeight)
            m_timelineHeight = m_animatic->height();
        m_animatic->setFixedHeight(AnimaticPage::kHeaderHeight);
    } else {
        m_animatic->setMinimumHeight(m_animatic->minimumExpandedHeight());
        m_animatic->setMaximumHeight(QWIDGETSIZE_MAX);
    }
    // Either way the splitter is TOLD the new sizes. Left to itself it
    // clamps the pane to its new limits and keeps the canvas at the size it
    // had - a collapsed timeline with a band of nothing above it (measured:
    // the canvas stayed 408 px tall).
    m_timelineHeightPending = true;
    applyTimelineHeight();
    // Collapsed, there is nothing to drag: the header is the whole section.
    if (QSplitterHandle *handle = m_workSplitter->handle(1))
        handle->setEnabled(!collapsed);
}

// Give the expanded timeline its remembered (or default) height. A splitter
// can only be told sizes once it HAS one, and this page is built long before
// it is first shown, so the request is kept pending and retried when the
// splitter is resized or shown (eventFilter).
void StoryboardPage::applyTimelineHeight()
{
    if (!m_timelineHeightPending || !m_workSplitter || !m_animatic)
        return;
    const int total = m_workSplitter->height();
    if (!m_workSplitter->isVisible() || total <= 0)
        return;
    const int handle = m_workSplitter->handleWidth();
    if (m_animatic->isCompact()) {
        // The compact bar (the film playing), and everything else to the canvas.
        m_workSplitter->setSizes({total - handle - AnimaticPage::kCompactHeight,
                                  AnimaticPage::kCompactHeight});
        m_timelineHeightPending = false;
        return;
    }
    if (m_animatic->isCollapsed()) {
        // The header row, and everything else to the canvas.
        m_workSplitter->setSizes({total - handle - AnimaticPage::kHeaderHeight,
                                  AnimaticPage::kHeaderHeight});
        m_timelineHeightPending = false;
        return;
    }
    const int minimum = m_animatic->minimumExpandedHeight();
    const int wanted = m_timelineHeight > 0
        ? m_timelineHeight
        : m_animatic->defaultExpandedHeight();
    // The canvas column keeps at least its own minimum; the splitter would
    // enforce that anyway, this just asks for something it can grant.
    const int canvasMin =
        qMax(120, m_workSplitter->widget(0)->minimumSizeHint().height());
    const int height =
        qBound(minimum, wanted, qMax(minimum, total - handle - canvasMin));
    m_workSplitter->setSizes({total - handle - height, height});
    m_timelineHeight = height;
    m_timelineHeightPending = false;
}

void StoryboardPage::saveTimelineState()
{
    if (!m_animatic)
        return;
    QSettings s = sankoSettings();
    s.setValue(kTimelineSettings + QStringLiteral("collapsed"),
               m_animatic->isCollapsed());
    // The EXPANDED height: the live one when it is open and laid out, the
    // remembered one when it is collapsed or was never shown this session.
    const int height = (m_animatic->isCollapsed() || m_timelineHeightPending)
        ? m_timelineHeight
        : m_animatic->height();
    if (height > 0)
        s.setValue(kTimelineSettings + QStringLiteral("height"), height);
}

void StoryboardPage::restoreTimelineState()
{
    if (!m_animatic)
        return;
    const QSettings s = sankoSettings();
    // First run (no keys): OPEN, at the default height - a collapsed
    // timeline on first launch is a feature nobody finds.
    const bool collapsed =
        s.value(kTimelineSettings + QStringLiteral("collapsed"), false).toBool();
    m_timelineHeight =
        s.value(kTimelineSettings + QStringLiteral("height"), 0).toInt();
    m_timelineHeightPending = true;
    if (collapsed)
        m_animatic->setCollapsed(true); // -> applyTimelineCollapsed
    else
        applyTimelineHeight(); // retried once the splitter has a size
}

void StoryboardPage::resetTimelineToDefault()
{
    if (!m_animatic)
        return;
    {
        QSettings s = sankoSettings();
        s.remove(kTimelineSettings.chopped(1));
    }
    m_timelineHeight = 0; // = the default
    m_timelineHeightPending = true;
    if (m_animatic->isCollapsed())
        m_animatic->setCollapsed(false); // -> applyTimelineCollapsed(false)
    else
        applyTimelineHeight();
}

// --- Right column ---------------------------------------------------------

QWidget *StoryboardPage::createRightColumn()
{
    QWidget *column = new QWidget;
    column->setAttribute(Qt::WA_StyledBackground, true);
    column->setMinimumWidth(180); // dock-resizable (was fixed 220)
    column->setStyleSheet(QStringLiteral("background-color: #111111;"));

    QVBoxLayout *layout = new QVBoxLayout(column);
    layout->setContentsMargins(14, 14, 14, 14);
    layout->setSpacing(10);

    // (No inner heading: the ADS dock tab already names the panel.)

    const QString labelStyle = QStringLiteral("color: #888888; font-size: 11px;");
    // 9pt, not 12px: a drop-down with a pixel font logs a Qt warning as its list
    // opens (see the Quick Move popover's sheet). The same size at 96 dpi.
    const QString fieldStyle = SankoTheme::themed("QComboBox, QLineEdit, QPlainTextEdit {"
        "  background-color: #1a1a1a; color: #ffffff; border: 1px solid #2a2a2a;"
        "  border-radius: 4px; padding: 5px; font-size: 9pt;"
        "}"
        "QComboBox::drop-down { border: none; }"
        "QComboBox QAbstractItemView { background-color: #1a1a1a; color: #ffffff;"
        "  selection-background-color: %ACCENT%; selection-color: #0a0a0a; }");

    auto addLabel = [&](const QString &text) {
        QLabel *l = new QLabel(text);
        l->setStyleSheet(labelStyle);
        layout->addWidget(l);
    };

    addLabel(QStringLiteral("Shot type"));
    m_shotType = new QComboBox;
    m_shotType->addItems({QStringLiteral("Close-up"), QStringLiteral("Medium"),
                          QStringLiteral("Wide"), QStringLiteral("Extreme Close-up"),
                          QStringLiteral("Extreme Wide"), QStringLiteral("Over-the-shoulder")});
    m_shotType->setStyleSheet(fieldStyle);
    layout->addWidget(m_shotType);

    addLabel(QStringLiteral("Camera angle"));
    m_camera = new QComboBox;
    m_camera->addItems({QStringLiteral("Eye level"), QStringLiteral("Low angle"),
                        QStringLiteral("High angle"), QStringLiteral("Bird's eye"),
                        QStringLiteral("Dutch angle")});
    m_camera->setStyleSheet(fieldStyle);
    layout->addWidget(m_camera);

    addLabel(QStringLiteral("Lens"));
    m_lens = new QComboBox;
    m_lens->addItems({QStringLiteral("Wide (16-24mm)"), QStringLiteral("Normal (35-50mm)"),
                      QStringLiteral("Telephoto (85mm+)")});
    m_lens->setStyleSheet(fieldStyle);
    layout->addWidget(m_lens);

    // DURATION, in frames (2026-11-06, Figma DUR-1): the number, and its
    // time beside it. Enter or leaving the field applies it, as the
    // timeline's typing field does (one "Change Panel Duration" step; the
    // SHOTS lock refuses it); a number that is not a length puts back the
    // panel's own.
    addLabel(QStringLiteral("Duration"));
    {
        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        m_shotFrames = new QLineEdit;
        m_shotFrames->setObjectName(QStringLiteral("shotInfoFrames"));
        m_shotFrames->setStyleSheet(fieldStyle);
        m_shotFrames->setFixedWidth(72);
        row->addWidget(m_shotFrames);
        auto *unit = new QLabel(QStringLiteral("frames"));
        unit->setStyleSheet(labelStyle);
        row->addWidget(unit);
        m_shotFramesEquals = new QLabel;
        m_shotFramesEquals->setStyleSheet(labelStyle);
        row->addWidget(m_shotFramesEquals, 1);
        layout->addLayout(row);
        connect(m_shotFrames, &QLineEdit::editingFinished, this, [this] { applyShotInfoFrames(); });
    }

    addLabel(QStringLiteral("Mood"));
    m_mood = new QLineEdit;
    m_mood->setPlaceholderText(QStringLiteral("e.g. tense, calm, mysterious"));
    m_mood->setStyleSheet(fieldStyle);
    layout->addWidget(m_mood);

    addLabel(QStringLiteral("Notes"));
    m_notes = new QPlainTextEdit;
    m_notes->setPlaceholderText(QStringLiteral("Director notes for this panel..."));
    m_notes->setStyleSheet(fieldStyle);
    m_notes->setFixedHeight(90);
    layout->addWidget(m_notes);

    // Parent scene action.
    QLabel *actionTitle = new QLabel(QStringLiteral("Action"));
    actionTitle->setStyleSheet(labelStyle);
    layout->addWidget(actionTitle);

    m_actionLabel = new QLabel;
    m_actionLabel->setWordWrap(true);
    m_actionLabel->setStyleSheet(QStringLiteral(
        "color: #777777; font-size: 12px; font-style: italic;"));
    layout->addWidget(m_actionLabel);

    layout->addStretch(1);

    // Auto-save on any change.
    connect(m_shotType, &QComboBox::currentTextChanged, this, [this] { saveShotInfo(); });
    connect(m_camera, &QComboBox::currentTextChanged, this, [this] { saveShotInfo(); });
    connect(m_lens, &QComboBox::currentTextChanged, this, [this] { saveShotInfo(); });
    connect(m_mood, &QLineEdit::textChanged, this, [this] { saveShotInfo(); });
    connect(m_notes, &QPlainTextEdit::textChanged, this, [this] { saveShotInfo(); });

    return column;
}

// --- The note in the status bar (batch I-1b round 1, 2026-11-25) -------------------------
// The user's change after hand test I1b-1: "Move every note to the bottom status bar ... Plain
// text in the bar's own font and grey, with vertical separators around each note". The grey is
// the bar's own words' (#999999, "Script Editor" and "Saving..."), at "Recovery copy saved"'s
// 12 px; the separators are the bar's lines, a shade lighter (#3a3a3a) to read on #111111. A
// refusal or a warning is in the canvas's warning amber (#f5a623, kCamSoft / kStageAmber).

StatusNoteBar::StatusNoteBar(QWidget *parent) : QWidget(parent)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
}

QFont StatusNoteBar::noteFont() const
{
    QFont f = font();
    f.setPixelSize(12);
    return f;
}

QSize StatusNoteBar::sizeHint() const
{
    return QSize(200, 24);
}

QSize StatusNoteBar::minimumSizeHint() const
{
    return QSize(0, 24);
}

void StatusNoteBar::setNote(const QString &text, bool warning, const QString &tip, int amberFrom)
{
    if (amberFrom < 0 || amberFrom >= text.size() || warning)
        amberFrom = -1;
    if (text == m_text && warning == m_warning && tip == m_tip && amberFrom == m_amberFrom)
        return;
    m_text = text;
    m_warning = warning;
    m_tip = tip;
    m_amberFrom = amberFrom;
    refreshTip();
    update();
}

// The amber end of a grey note, as painted: from m_amberFrom up to the end of what is shown -
// the "..." too when the space cut the warning short; nothing when it cut it off.
QString StatusNoteBar::amberShownText() const
{
    if (m_amberFrom < 0)
        return QString();
    const QString shown = shownText();
    const int whole = shown == m_text ? shown.size() : shown.size() - 1; // less the "..."
    return m_amberFrom < whole ? shown.mid(m_amberFrom) : QString();
}

QColor StatusNoteBar::textColor() const
{
    return m_warning ? QColor(0xf5, 0xa6, 0x23) : QColor(0x99, 0x99, 0x99);
}

QString StatusNoteBar::shownText() const
{
    if (m_text.isEmpty())
        return QString();
    const QFontMetrics fm(noteFont());
    const int room = qMax(0, width() - 2 * (1 + kSeparatorGap));
    return fm.elidedText(m_text, Qt::ElideRight, room);
}

QRect StatusNoteBar::textRect() const
{
    if (m_text.isEmpty())
        return QRect();
    const QFontMetrics fm(noteFont());
    const int w = fm.horizontalAdvance(shownText());
    const int total = w + 2 * (1 + kSeparatorGap);
    return QRect((width() - total) / 2 + 1 + kSeparatorGap, 0, w, height());
}

QRect StatusNoteBar::separatorRect(int side) const
{
    const QRect t = textRect();
    if (t.isNull())
        return QRect();
    const int x = side == 0 ? t.left() - kSeparatorGap - 1 : t.left() + t.width() + kSeparatorGap;
    return QRect(x, (height() - kSeparatorHeight) / 2, 1, kSeparatorHeight);
}

// Whole as a tooltip when the space cuts it short; with the tip's extra (the passed layers)
// always.
void StatusNoteBar::refreshTip()
{
    const bool cut = !m_text.isEmpty() && shownText() != m_text;
    QString tip;
    if (cut || (!m_text.isEmpty() && !m_tip.isEmpty()))
        tip = m_tip.isEmpty() ? m_text : m_text + QLatin1Char('\n') + m_tip;
    if (tip != toolTip())
        setToolTip(tip);
}

void StatusNoteBar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    refreshTip();
}

void StatusNoteBar::paintEvent(QPaintEvent *)
{
    if (m_text.isEmpty())
        return;
    QPainter p(this);
    p.setFont(noteFont());
    p.setPen(textColor());
    const int flags = Qt::AlignVCenter | Qt::AlignLeft | Qt::TextSingleLine | Qt::TextDontClip;
    const QString shown = shownText();
    const QString amber = amberShownText();
    if (amber.isEmpty()) {
        p.drawText(textRect(), flags, shown);
    } else {
        // Grey up to the warning, the warning amber (the Camera tool's "Soft 1.43x").
        const QString head = shown.left(shown.size() - amber.size());
        const QRect r = textRect();
        p.drawText(r, flags, head);
        p.setPen(QColor(0xf5, 0xa6, 0x23));
        p.drawText(r.adjusted(QFontMetrics(noteFont()).horizontalAdvance(head), 0, 0, 0), flags, amber);
    }
    for (int side = 0; side < 2; ++side)
        p.fillRect(separatorRect(side), QColor(0x3a, 0x3a, 0x3a));
}

QWidget *StoryboardPage::recoveryStatusLabelForTest() const
{
    return m_recoveryStatus;
}

QWidget *StoryboardPage::importButtonForTest() const
{
    return m_importButton;
}

QWidget *StoryboardPage::import3DButtonForTest() const
{
    return m_import3DButton;
}

// --- Bottom bar -----------------------------------------------------------

QWidget *StoryboardPage::createBottomBar()
{
    QWidget *bar = new QWidget;
    bar->setAttribute(Qt::WA_StyledBackground, true);
    bar->setFixedHeight(56);
    bar->setStyleSheet(QStringLiteral(
        "background-color: #111111; border-top: 1px solid #2a2a2a;"));

    QHBoxLayout *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(16, 0, 16, 0);

    QPushButton *back = new QPushButton(QString::fromUtf8("\xE2\x86\x90  Script Editor"));
    back->setCursor(Qt::PointingHandCursor);
    back->setStyleSheet(QStringLiteral(
        "QPushButton { background: transparent; color: #999999; border: none; font-size: 14px;"
        " padding: 8px 6px; } QPushButton:hover { color: #ffffff; }"));
    connect(back, &QPushButton::clicked, this, &StoryboardPage::backRequested);
    layout->addWidget(back);

    QPushButton *consistency = new QPushButton(QStringLiteral("Consistency Board"));
    consistency->setCursor(Qt::PointingHandCursor);
    consistency->setStyleSheet(SankoTheme::themed("QPushButton { background: transparent; color: #cccccc; border: 1px solid #2a2a2a;"
        " border-radius: 6px; padding: 7px 14px; font-size: 13px; }"
        "QPushButton:hover { color: %ACCENT%; border-color: %ACCENT%; }"));
    connect(consistency, &QPushButton::clicked, this, &StoryboardPage::consistencyBoardRequested);
    layout->addWidget(consistency);

    // (Duplicate Panel moved to the fixed control column on the panel strip.)

    m_importButton = new QPushButton(QStringLiteral("Import Image"));
    m_importButton->setCursor(Qt::PointingHandCursor);
    m_importButton->setToolTip(QStringLiteral("Import Image (Ctrl+I)"));
    m_importButton->setStyleSheet(SankoTheme::themed("QPushButton { background: transparent; color: #cccccc; border: 1px solid #2a2a2a;"
        " border-radius: 6px; padding: 7px 14px; font-size: 13px; }"
        "QPushButton:hover { color: %ACCENT%; border-color: %ACCENT%; }"
        "QPushButton:disabled { color: #555555; border-color: #1f1f1f; }"));
    connect(m_importButton, &QPushButton::clicked, this, &StoryboardPage::importImageToPanel);
    layout->addWidget(m_importButton);

    // IMPORT 3D MODEL... (Camera Phase 3, round 3B; Figma C3-1 section 2: "a button beside Import
    // Image at the bottom of the window, and in the Edit menu beside Import Audio..."). Its
    // neighbour's look.
    m_import3DButton = new QPushButton(QStringLiteral("Import 3D Model..."));
    m_import3DButton->setObjectName(QStringLiteral("import3DButton"));
    m_import3DButton->setCursor(Qt::PointingHandCursor);
    m_import3DButton->setToolTip(QStringLiteral("Import 3D Model"));
    m_import3DButton->setStyleSheet(m_importButton->styleSheet());
    connect(m_import3DButton, &QPushButton::clicked, this, &StoryboardPage::importModelToPanel);
    layout->addWidget(m_import3DButton);

    // THE NOTE (batch I-1b round 1): every note SankoTV says, in the space up to the
    // recovery copy's word - the canvas works out what it says (DrawingCanvas::noteBarText).
    m_noteBar = new StatusNoteBar;
    m_noteBar->setObjectName(QStringLiteral("statusNote"));
    layout->addWidget(m_noteBar, 1);
    if (m_canvas) {
        auto follow = [this] {
            if (m_noteBar && m_canvas)
                m_noteBar->setNote(m_canvas->noteBarText(),
                                   m_canvas->noteBarKind() == DrawingCanvas::NoteKind::Warning,
                                   m_canvas->noteBarTip(), m_canvas->noteBarAmberFrom());
        };
        connect(m_canvas, &DrawingCanvas::noteBarChanged, this, follow);
        // While the film is up its frame note is the previewed panel's (round FC-a).
        m_canvas->setPreviewNoteProvider([this] { return previewRunNoteText(); });
        follow();
    }

    // The recovery copy's word (2026-11-04), dimmed, at the right: "Recovery
    // copy saved 19:42"; empty until one is written, cleared by a Save.
    m_recoveryStatus = new QLabel;
    m_recoveryStatus->setObjectName(QStringLiteral("recoveryStatus"));
    m_recoveryStatus->setStyleSheet(
        QStringLiteral("color: #666666; font-size: 12px; border: none; background: transparent;"));
    layout->addWidget(m_recoveryStatus);

    // "Continue to Animatic" stood here. The animatic is the timeline under
    // the canvas now - there is nowhere to continue to. (For three passes
    // the old Animatic screen's buttons stood in its place while they moved
    // to the menus one by one; the last, Export MP4, is File > Export.)

    return bar;
}

// --- The recovery copy (2026-11-04) ----------------------------------------------

bool StoryboardPage::actionInProgress() const
{
    if (m_canvas && m_canvas->inputHeld())
        return true;
    if (m_stripDragging || m_panelDragging)
        return true;
    if (m_animatic) {
        if (m_animatic->isPlaying())
            return true;
        if (AnimaticTimeline *timeline = m_animatic->timelineForTest())
            if (timeline->dragInProgress())
                return true;
    }
    return false;
}

void StoryboardPage::setRecoveryStatus(const QString &text, bool lit, bool failed)
{
    m_recoveryStatusWords = text;
    if (!m_recoveryStatus)
        return;
    if (text.isEmpty() || (!lit && !failed)) {
        // The dimmed words alone, as they always were: "Recovery copy saved 19:42",
        // "Saved 14:32".
        m_recoveryStatus->setTextFormat(Qt::PlainText);
        m_recoveryStatus->setText(text);
        return;
    }
    // THE SAVE'S WORD (saving step 2, 2026-11-23; Figma S-1): a dot before it - the
    // accent's for "Saving...", red with red words for "NOT saved".
    const QString dot = failed ? QStringLiteral("#e86464") : SankoTheme::themed("%ACCENT%");
    const QString words = failed ? QStringLiteral("#e86464") : QStringLiteral("#999999");
    m_recoveryStatus->setTextFormat(Qt::RichText);
    m_recoveryStatus->setText(
        QString::fromUtf8("<span style=\"color:%1;\">\xE2\x97\x8F</span>&nbsp;&nbsp;<span style=\"color:%2;\">%3</span>")
            .arg(dot, words, text.toHtmlEscaped()));
}

QString StoryboardPage::recoveryStatusForTest() const
{
    return m_recoveryStatusWords;
}

// --- Data / selection -----------------------------------------------------

// The owner is about to DESTROY the scenes and their panels: drop every
// non-owning pointer into them first.
//
// loadScenes({}) is NOT a detach and must not be used as one. With an empty
// list it stops at rebuildPanelStrip() and never reaches setActivePanel, so
// the canvas keeps pointing at a panel that is about to be deleted — which
// is exactly how File > New after opening a project left a dangling
// m_panel behind. Detaching through setActivePanel(nullptr) also runs the
// canvas's own leave-handling (commit an in-flight quick shape, floating
// paste or transform) while the outgoing panel is still ALIVE, which is the
// only moment that work can safely happen.
void StoryboardPage::clearPanelClipboard()
{
    if (!m_panelClipboard)
        return;
    delete m_panelClipboard;
    m_panelClipboard = nullptr;
    m_clipboardSceneIndex = -1;
    m_clipboardPanelIndex = -1;
    emit panelClipboardChanged(false); // the Paste actions disable with it
}

void StoryboardPage::detachScenes()
{
    // The animatic's rows point at these panels too, and it is no longer a
    // screen that gets reloaded on arrival: it is on screen now, with a
    // timer that may be running. Empty it first (this stops playback and
    // drops the preview's picture).
    if (m_animatic)
        m_animatic->loadScenes({});
    if (m_canvas)
        m_canvas->setActivePanel(nullptr);
    m_layerFolder->forget(); // nothing on its way lands on a panel about to go
    m_layerSelPanel = nullptr; // compared by pointer; a recycled address
                               // would otherwise read as "same panel"
    m_scenes.clear();
    m_currentScene = -1;
    m_currentPanel = -1;
    rebuildSceneList();
    rebuildPanelStrip();
}

void StoryboardPage::loadScenes(const QVector<Scene *> &scenes)
{
    if (m_undoStack)
        m_undoStack->clear(); // a fresh document starts with a fresh history
    m_scenes = scenes; // non-owning; MainWindow owns the Scene/Panel objects
    m_currentScene = -1;
    m_currentPanel = -1;
    // Every panel's thumbnail, in parallel (2026-10-31): the strip below
    // and the timeline's clips both draw the cached one - built here once,
    // on worker threads, instead of one by one at their first paint.
    {
        QVector<Panel *> all;
        for (Scene *scene : m_scenes)
            if (scene)
                all += scene->panels;
        warmStripThumbs(all);
    }

    // WHATEVER FEEDS THE STRIP FEEDS THE TIMELINE. The animatic used to be
    // handed the scenes only when the user walked to its screen; it has no
    // screen to be walked to now, so it is loaded here, by the one function
    // every way into a project comes through (Open, and Continue from the
    // Script Editor) - and BEFORE the first selection below, which is
    // pushed to it as an index into these rows.
    if (m_animatic)
        m_animatic->loadScenes(m_scenes);

    rebuildSceneList();
    if (!m_scenes.isEmpty())
        selectScene(0);
    else
        rebuildPanelStrip();
}

void StoryboardPage::selectScene(int index, int panelIndex)
{
    if (index < 0 || index >= m_scenes.size())
        return;
    m_currentScene = index;
    updateSceneCardStyles();

    Scene *scene = m_scenes.at(index);
    m_actionLabel->setText(scene->action);

    rebuildPanelStrip();
    if (!scene->panels.isEmpty())
        selectPanel(qBound(0, panelIndex, int(scene->panels.size()) - 1));
    else {
        m_currentPanel = -1;
        m_layerFolder->open(nullptr);
        m_canvas->setActivePanel(nullptr);
        m_layerFolder->sweep();
        updateDuplicateButton();
        if (m_animatic)
            m_animatic->setSelectedPanel(-1);
    }
}

// THE one place a panel becomes the selected one - from a strip click, a
// timeline click, a transport button, an undo landing on it. Both views are
// told from here and neither is asked: the strip restyles its thumbnails,
// the animatic is handed the index (AnimaticPage::setSelectedPanel emits
// nothing). So a selection made in either view cannot come back round as a
// second selection from the other.
void StoryboardPage::selectPanel(int index)
{
    Scene *scene = currentScene();
    if (!scene || index < 0 || index >= scene->panels.size())
        return;
    ++m_selectPanelCalls;
    flushThumbRefresh(); // finalize the OLD panel's debounced thumbnail
    m_currentPanel = index;
    // A run of drawings (batch I-2): each layer shows the drawing under the playhead before
    // its images are unfolded, so only that one is.
    settleDrawingsAtPlayhead(scene->panels.at(index));
    // THE PANELS AT REST (batch 6b-V): the panel entered gets its full images,
    // its layers unfolded in parallel; the panel left is folded on workers.
    m_layerFolder->open(scene->panels.at(index));
    m_canvas->setActivePanel(scene->panels.at(index));
    updatePanelThumbStyles();
    loadShotInfo();
    updateOnionGhost();
    updateLightTable();
    updateDuplicateButton();
    rebuildLayerPanel();
    if (m_animatic)
        m_animatic->setSelectedPanel(currentFlatIndex());
    m_layerFolder->sweep();
}

void StoryboardPage::reopenCurrentPanel()
{
    m_layerFolder->open(currentPanel());
}

// Where a neighbour's picture lies on this panel's stage, by the frame (batch 6c).
// Empty when neither has its own margin: the whole stage, as ever.
QRect StoryboardPage::neighbourOnStage(const Panel *here, const Panel *neighbour) const
{
    if (!here || !neighbour || (!here->ownMargin && !neighbour->ownMargin))
        return QRect();
    const shotcam::Stage other = stageFor(neighbour);
    return QRect(stageFor(here).origin - other.origin, other.canvas);
}

void StoryboardPage::updateOnionGhost()
{
    if (!m_canvas)
        return;
    // ONLY THE SELECTED LAYER'S FRAMES (OS-1, 2026-11-27; the user's word: "Light Table for
    // panels, Onion Skin for animation frames, each with its own switch"): the frames before
    // and after on its run (updateDrawingGhosts) - on a run's first frame nothing before it, on
    // a layer with one frame nothing at all. The previous panel's ghost that showed there
    // since before I-2 is the Light Table's now (updateLightTable), as it ends.
    updateDrawingGhosts();
    if (m_animatic) // the LAYER row's blocks take the onion skin's colours while it is on, its button lit
        m_animatic->setOnionSkinShown(m_canvas->isOnionSkinEnabled());
}

// --- THE TWO SWITCHES (OS-1, 2026-11-27) ------------------------------------------------------
// The user's answers after hand test SL: the Light Table shows both sides (the panel before as
// it ends, in red; the panel after as it begins, in green); Shift+L switches it and O stays the
// Onion Skin's; a right-click on either button opens its page of Preferences; both switches
// are remembered after a restart, on this computer, never in the project; neither turns the
// other off; O on a layer with one frame says so in the bar, in grey.
void StoryboardPage::setOnionSkinOn(bool on)
{
    if (!m_canvas)
        return;
    const bool changed = m_canvas->isOnionSkinEnabled() != on;
    m_canvas->setOnionSkinEnabled(on);
    updateOnionGhost();
    sankoSettings().setValue(SankoOnionSkin::switchKey(), on);
    emit onionSkinSwitched(on);
    if (changed)
        sayOnionSkinSwitched(on);
}

bool StoryboardPage::isLightTableOn() const
{
    return m_canvas && m_canvas->isLightTableEnabled();
}

void StoryboardPage::setLightTableOn(bool on)
{
    if (!m_canvas)
        return;
    const bool changed = m_canvas->isLightTableEnabled() != on;
    m_canvas->setLightTableEnabled(on);
    if (m_lightTableButton && m_lightTableButton->isChecked() != on) {
        const QSignalBlocker quiet(m_lightTableButton);
        m_lightTableButton->setChecked(on);
    }
    updateLightTable();
    sankoSettings().setValue(SankoLightTable::switchKey(), on);
    emit lightTableSwitched(on);
    if (changed)
        sayLightTableSwitched(on);
}

void StoryboardPage::sayOnionSkinSwitched(bool on)
{
    if (!on) {
        sayNote(QStringLiteral("Onion Skin off"));
        return;
    }
    const Panel *panel = currentPanel();
    const Layer *layer = panel ? panel->activeLayer() : nullptr;
    if (!layer || isGroupLayer(*layer)) {
        sayNote(QStringLiteral("Onion Skin on: choose a layer with frames to see its frames before and after"));
        return;
    }
    // (answer 4) "O on a layer with one frame: a grey note in the bar, such as 'Bird has one
    // frame: nothing for the onion skin'".
    if (!panel->layerHasRun(*layer)) {
        sayNote(QStringLiteral("Onion Skin on. %1 has one frame: nothing for the onion skin").arg(layer->name));
        return;
    }
    sayNote(QStringLiteral("Onion Skin on: %1's frames before and after").arg(layer->name));
}

void StoryboardPage::sayLightTableSwitched(bool on)
{
    sayNote(on ? QStringLiteral("Light Table on: the panels before and after") : QStringLiteral("Light Table off"));
}

void StoryboardPage::restoreGhostSwitches()
{
    if (!m_canvas)
        return;
    const bool onion = sankoSettings().value(SankoOnionSkin::switchKey(), false).toBool();
    const bool light = sankoSettings().value(SankoLightTable::switchKey(), false).toBool();
    m_canvas->setOnionSkinEnabled(onion);
    m_canvas->setLightTableEnabled(light);
    if (m_lightTableButton) {
        const QSignalBlocker quiet(m_lightTableButton);
        m_lightTableButton->setChecked(light);
    }
    updateOnionGhost();
    updateLightTable();
    emit onionSkinSwitched(onion);
    emit lightTableSwitched(light);
}

void StoryboardPage::lightTableSettingsChanged(LightTableChange what)
{
    if (!m_canvas)
        return;
    if (what == LightTableChange::Opacity) {
        m_canvas->update(); // the ghosts read their opacities when painted
        return;
    }
    m_canvas->recolourLightTable(); // a colour, or the defaults: coloured again where they lie
}

// --- App-wide undo plumbing ---------------------------------------------------

void StoryboardPage::setUndoStack(QUndoStack *stack)
{
    m_undoStack = stack;
    if (m_canvas)
        m_canvas->setUndoStack(stack);
    // Any edit can move a key's frame (a duration, an insert, a removal):
    // the Camera bar and the canvas's frame re-read after every step.
    if (stack)
        connect(stack, &QUndoStack::indexChanged, this, [this] {
            m_layerFolder->sweep(); // a step can leave full images on a panel at rest
            if (m_syncCameraBar)
                m_syncCameraBar();
            if (m_canvas && (m_canvas->tool() == DrawingCanvas::Camera
                             || (currentScene() && !currentScene()->camera.isEmpty())))
                m_canvas->refreshShotCamera();
            // PLAYBACK MODE STAYS through an edit (round PM-b, the user's answer 4): every step -
            // done, undone or redone - is shown in the preview as the panel now is (nothing while
            // it is not up).
            if (m_animatic)
                m_animatic->refreshPreviewPicture();
        });
}

void StoryboardPage::ensureBrushPixelsForSave()
{
    if (!m_canvas)
        return;
    m_canvas->flushPaintCommit();
    for (Scene *scene : m_scenes)
        if (scene)
            for (Panel *panel : scene->panels)
                m_canvas->ensurePanelCpuCoherent(panel,
                                                 BrushCoherenceTrigger::Save);
}

// Command callbacks: mutate the scene's panel list and refresh, jumping to
// the affected scene first so undo lands where the user can see it.
void StoryboardPage::applyPanelInsertForUndo(Scene *scene, int index, Panel *panel)
{
    const int sceneIdx = m_scenes.indexOf(scene);
    if (sceneIdx < 0 || !panel)
        return;
    if (sceneIdx != m_currentScene)
        selectScene(sceneIdx);
    index = qBound(0, index, int(scene->panels.size()));
    scene->panels.insert(index, panel);
    rebuildPanelStrip();
    // The timeline is the same panels: it re-reads them now, before the
    // selection below is pushed to it as an index into the new list.
    if (m_animatic)
        m_animatic->refreshStructure();
    selectPanel(index);
    updateDuplicateButton();
    if (m_panelScroll && index < m_panelThumbs.size())
        m_panelScroll->ensureWidgetVisible(m_panelThumbs.at(index));
}

Panel *StoryboardPage::applyPanelRemoveForUndo(Scene *scene, int index)
{
    const int sceneIdx = m_scenes.indexOf(scene);
    if (sceneIdx < 0 || index < 0 || index >= scene->panels.size())
        return nullptr;
    if (sceneIdx != m_currentScene)
        selectScene(sceneIdx);
    if (m_canvas)
        m_canvas->flushPaintCommit();
    Panel *panel = scene->panels.takeAt(index);
    rebuildPanelStrip();
    // The removed panel now belongs to the undo command, which may delete
    // it: the animatic must not keep a row pointing at it.
    if (m_animatic)
        m_animatic->refreshStructure();
    if (!scene->panels.isEmpty())
        selectPanel(qBound(0, index, int(scene->panels.size()) - 1));
    else if (m_animatic)
        m_animatic->setSelectedPanel(-1);
    updateDuplicateButton();
    return panel;
}

void StoryboardPage::applyPanelMoveForUndo(Scene *scene, int from, int to)
{
    const int sceneIdx = m_scenes.indexOf(scene);
    if (sceneIdx < 0 || from < 0 || from >= scene->panels.size() || to < 0
        || to >= scene->panels.size())
        return;
    if (sceneIdx != m_currentScene)
        selectScene(sceneIdx);
    scene->panels.move(from, to);
    rebuildPanelStrip();
    if (m_animatic)
        m_animatic->refreshStructure();
    selectPanel(to);
}

// A duration is the one timeline edit that has no strip counterpart, and it
// used to be the one edit there that could not be undone: the timeline wrote
// the panel directly. It is a command now (PanelDurationCommand), so Ctrl+Z
// after a timing drag takes back the timing - not the last stroke - in the
// same chronological history as everything else. The command's two ends
// both land here.
void StoryboardPage::applyPanelDurationForUndo(Panel *panel, int frames, int rate)
{
    if (!panel)
        return;
    panel->setLength(frames, rate);
    if (m_animatic)
        m_animatic->refreshTiming();
    if (panel == currentPanel())
        loadShotInfo(); // the Duration row follows the edit, its undo and its redo
    // A camera move across panels is re-timed with them: the strip's frame
    // outlines (the camera at each panel's first frame) are redrawn. A
    // pinned key (Phase 2E) in the scene on the canvas moves against its
    // drawings whenever ANY earlier panel's timing changes, so that scene's
    // views are redrawn too.
    Scene *scene = currentScene();
    bool pinnedHere = false;
    if (scene)
        for (const shotcam::CameraKey &key : scene->camera.keys)
            pinnedHere = pinnedHere || key.pinned;
    if (scene && ((scene->panels.contains(panel) && !scene->camera.isEmpty()) || pinnedHere))
        refreshCameraViews(scene);
    // The Light Table's panel before is that panel's LAST frame (2026-11-26 the onion skin's,
    // OS-1 the Light Table's): a new length exposes another drawing there, a run's drawings
    // keeping their frames.
    if (scene && m_canvas && m_canvas->isLightTableEnabled() && m_currentPanel > 0
        && m_currentPanel < scene->panels.size() && scene->panels.at(m_currentPanel - 1) == panel
        && panel->changesOverTime())
        updateLightTable();
}

void StoryboardPage::addPanelToScene(int sceneIndex)
{
    if (sceneIndex < 0 || sceneIndex >= m_scenes.size())
        return;
    if (sceneIndex != m_currentScene)
        selectScene(sceneIndex);

    Scene *scene = m_scenes.at(sceneIndex);
    if (!m_undoStack)
        return;
    Panel *panel = makeProjectPanel();
    if (!panel)
        return;
    // The scene's last panel's 3D layers come along, the hidden ones too, at their angle (round 3E; C3-1
    // section 6; the user's change a).
    const QStringList carried = carry3DLayers(scene->panels.isEmpty() ? nullptr : scene->panels.last(), panel);
    pushInsertPanel(scene, int(scene->panels.size()), panel, QStringLiteral("Add Panel"));
    if (!carried.isEmpty())
        sayNote(QStringLiteral("The new panel has %1 at the same angle").arg(carried.join(QStringLiteral(", "))));
}

// New panels are created at the PROJECT's canvas size. No size, no panel:
// a missing authority is a wiring defect (MainWindow sets the size at every
// create/load before this page can add panels), and refusing beats creating
// pixels at a size the document is not.
Panel *StoryboardPage::makeProjectPanel() const
{
    if (!m_projectCanvasSize.isValid()) {
        Q_ASSERT_X(false, "makeProjectPanel",
                   "project canvas size not set: cannot create a panel");
        qCritical("SankoTV: makeProjectPanel with no project canvas size; "
                  "panel creation refused");
        return nullptr;
    }
    Panel *panel = makeBlankPanel(m_projectCanvasSize);
    // A NEW PANEL LASTS 1 SECOND at the project's rate (2026-11-06, batch
    // 5; it was 3 s). Duplicate and Paste keep their source's length.
    const int fps = cameraFps();
    panel->setLength(fps, fps);
    // ...and has the project's stage (batch 6a): its margin, each side.
    const shotcam::Stage stage = shotcam::stageWithMargin(m_projectCanvasSize, m_stageMargin);
    if (stage.hasMargin())
        panel->margin = QMargins(stage.margin().width(), stage.margin().height(),
                                 stage.margin().width(), stage.margin().height());
    return panel;
}

// --- Shot info ------------------------------------------------------------

void StoryboardPage::loadShotInfo()
{
    Panel *panel = currentPanel();
    if (!panel)
        return;
    m_loadingShotInfo = true;
    m_shotType->setCurrentText(panel->shotType);
    m_camera->setCurrentText(panel->cameraAngle);
    m_lens->setCurrentText(panel->lens);
    m_mood->setText(panel->mood);
    m_notes->setPlainText(panel->notes);
    if (m_shotFrames) {
        const int fps = cameraFps(), frames = shotcam::panelFrames(*panel, fps);
        m_shotFrames->setText(QString::number(frames));
        m_shotFramesEquals->setText(
            QStringLiteral("= %1 at %2 fps").arg(shotcam::lengthText(frames, fps)).arg(fps));
    }
    m_loadingShotInfo = false;
}

void StoryboardPage::applyShotInfoFrames()
{
    if (m_loadingShotInfo || !m_shotFrames)
        return;
    const int flat = currentFlatIndex();
    int sceneIndex = -1, panelIndex = -1;
    bool ok = false;
    const int frames = m_shotFrames->text().trimmed().toInt(&ok);
    if (ok && frames >= 1 && flatToScenePanel(flat, &sceneIndex, &panelIndex))
        onDurationChangeRequested(sceneIndex, panelIndex, frames);
    loadShotInfo(); // what the panel now has: the new length, or its own
}

QString StoryboardPage::shotInfoFramesEqualsForTest() const
{
    return m_shotFramesEquals ? m_shotFramesEquals->text() : QString();
}

QString StoryboardPage::frameRateNote(int oldFps, int newFps) const
{
    if (oldFps == newFps || oldFps < 1 || newFps < 1)
        return QString();
    QStringList rounded;
    int count = 0;
    for (const Scene *scene : m_scenes) {
        for (int i = 0; i < scene->panels.size(); ++i) {
            const Panel *p = scene->panels.at(i);
            const int at = shotcam::panelFrames(*p, newFps);
            // Exact when the new count is the same time: at / new == frames / rate.
            if (qint64(at) * p->rate == qint64(p->frames) * newFps)
                continue;
            ++count;
            if (rounded.size() < 6)
                rounded << QStringLiteral("scene %1 panel %2 (%3)")
                               .arg(scene->number).arg(i + 1).arg(shotcam::lengthText(at, newFps));
        }
    }
    if (count == 0)
        return QString();
    QString text = QStringLiteral("%1 fps: every panel keeps its time. Rounded to the nearest frame: %2")
                       .arg(newFps).arg(rounded.join(QStringLiteral(", ")));
    if (count > rounded.size())
        text += QStringLiteral(" and %1 more").arg(count - rounded.size());
    return text + QLatin1Char('.');
}

void StoryboardPage::sayFrameRateNote(int oldFps, int newFps)
{
    const QString note = frameRateNote(oldFps, newFps);
    if (!note.isEmpty())
        sayNote(note);
    loadShotInfo(); // its "= ... at N fps"
}

void StoryboardPage::saveShotInfo()
{
    if (m_loadingShotInfo)
        return;
    Panel *panel = currentPanel();
    if (!panel)
        return;
    panel->shotType = m_shotType->currentText();
    panel->cameraAngle = m_camera->currentText();
    panel->lens = m_lens->currentText();
    panel->mood = m_mood->text();
    panel->notes = m_notes->toPlainText();
    // Not undoable, so the window's undo-stack watcher cannot see it: say so
    // explicitly. (The m_loadingShotInfo guard above means populating the
    // fields from a panel does not count as an edit.)
    emit documentChanged();
}

// Debounced: every stroke commit / opacity tick used to re-flatten the WHOLE
// stack and smooth-scale it — with many layers that alone made drawing lag.
// The pixel-perfect refresh now runs once, shortly after changes settle.
void StoryboardPage::refreshCurrentThumb()
{
    if (!m_thumbTimer) {
        m_thumbTimer = new QTimer(this);
        m_thumbTimer->setSingleShot(true);
        m_thumbTimer->setInterval(120);
        connect(m_thumbTimer, &QTimer::timeout, this, [this] {
            refreshCurrentThumbNow();
            updateActiveLayerThumb(); // the changed layer's row preview
        });
    }
    m_thumbTimer->start(); // restarts while edits keep coming
}

// A pending debounced refresh must land on the panel it was queued for —
// run it NOW before the current panel changes.
void StoryboardPage::flushThumbRefresh()
{
    if (m_thumbTimer && m_thumbTimer->isActive()) {
        m_thumbTimer->stop();
        refreshCurrentThumbNow();
        updateActiveLayerThumb();
    }
}

void StoryboardPage::refreshCurrentThumbNow()
{
    Panel *panel = currentPanel();
    if (!panel || m_currentPanel < 0 || m_currentPanel >= m_panelThumbImages.size())
        return;
    if (m_canvas)
        m_canvas->ensurePanelCpuCoherent(panel, BrushCoherenceTrigger::Thumbnail);
    m_panelThumbImages.at(m_currentPanel)
        ->setPixmap(stripThumbPixmap(panel));
    // The timeline's clip reads the SAME cached mip the line above just
    // rebuilt, so repainting it here costs a repaint and no second flatten
    // (measured: a timeline that repaints first pays the 17 ms rebuild at 4K
    // instead - and may pay it on pixels the engine has not published yet).
    if (m_animatic)
        m_animatic->refreshThumbnails();
}

// --- Helpers --------------------------------------------------------------

Scene *StoryboardPage::currentScene() const
{
    if (m_currentScene < 0 || m_currentScene >= m_scenes.size())
        return nullptr;
    return m_scenes.at(m_currentScene);
}

Panel *StoryboardPage::currentPanel() const
{
    Scene *scene = currentScene();
    if (!scene || m_currentPanel < 0 || m_currentPanel >= scene->panels.size())
        return nullptr;
    return scene->panels.at(m_currentPanel);
}

bool StoryboardPage::eventFilter(QObject *object, QEvent *event)
{
    // The Layers list's viewport changed width: the rows fit it again.
    if (event->type() == QEvent::Resize && m_layerListHost
        && object == m_layerListHost->parentWidget())
        fitLayerRows();
    // A MODAL DIALOG is open over this window: hide the floating tool
    // windows for its lifetime. They are Qt::Tool top-levels owned by the
    // main window, so nothing keeps them behind a modal surface — captured
    // proof: the brush bar and the Brush Library painted straight ACROSS
    // the Project Settings dialog, leaving parts of it unreadable while the
    // rest showed normally. Qt::WindowBlocked/Unblocked is the generic
    // signal (every modal, including ones that do not exist yet, and
    // message boxes), and it is delivered to the top-level window, which is
    // why the filter is installed there. This reuses the SAME suppression
    // the Brush Settings studio uses — captures are intent-only and nest,
    // so a modal over the studio unwinds correctly.
    if (object == m_modalWatchWindow && m_canvas) {
        if (event->type() == QEvent::WindowBlocked)
            FloatingToolWindow::suppressFloatingBars(m_canvas);
        else if (event->type() == QEvent::WindowUnblocked)
            FloatingToolWindow::restoreFloatingBars(m_canvas);
        else if (event->type() == QEvent::WindowDeactivate
                 && !m_ignoreRealPointerForTest
                 && (m_pointerOverTimeline || m_pointerOverPreview)) {
            // No Leave arrives when the window merely loses activation;
            // the keys go back to the canvas until the pointer says
            // otherwise again.
            m_pointerOverTimeline = false;
            m_pointerOverPreview = false;
            updateTimelineKeys();
        }
        // THE POINTER LEAVES THE WINDOW, or comes back to it (batch I-1b round 2): with the
        // preview up, out of the window counts as over the preview (updateTimelineKeys). A pen
        // lifted out of reach leaves it too - Qt sends Leave up to the window.
        if ((event->type() == QEvent::Leave || event->type() == QEvent::Enter)
            && (!m_ignoreRealPointerForTest || m_inTestPointerEvent)) {
            m_pointerLeftWindow = event->type() == QEvent::Leave;
            updateTimelineKeys();
        }
        // A Space the canvas was handed and holds: its release will not come to a
        // window that is no longer the active one.
        if (event->type() == QEvent::WindowDeactivate && !m_ignoreRealPointerForTest) {
            m_canvas->dropSpaceHold();
            m_canvas->dropRotateHold(); // ...nor R's (batch C)
            m_spaceDownAway = false; // ...nor a Space's still on its way
        }
    }

    // WHOSE KEYS: the timeline's while the pointer is over the animatic
    // section, or over the preview it is playing (see setupAnimaticSection).
    // `pointerSpeaks` is always true in the app. Under the gate it is true
    // only for the Enter / Leave the test itself delivers (see
    // setRealPointerIgnoredForTest): the mouse of whoever is sitting at the
    // machine sends real ones, and they are not part of the test.
    const bool pointerSpeaks =
        !m_ignoreRealPointerForTest || m_inTestPointerEvent;
    // ...and the canvas's while it is over the canvas (routeCanvasKey). Nothing below
    // is about the canvas, and every pen move it gets passes here: no further.
    if (m_canvas && object == m_canvas) {
        if (event->type() == QEvent::Enter && pointerSpeaks) {
            const bool arrived = !m_pointerOverCanvas;
            m_pointerOverCanvas = true;
            if (arrived)
                pointerArrivedOverCanvas();
        } else if ((event->type() == QEvent::Leave && pointerSpeaks) || event->type() == QEvent::Hide)
            m_pointerOverCanvas = false;
        return QWidget::eventFilter(object, event);
    }
    if (m_animatic && object == m_animatic) {
        if (event->type() == QEvent::Enter && pointerSpeaks) {
            m_pointerOverTimeline = true;
            updateTimelineKeys();
        } else if ((event->type() == QEvent::Leave && pointerSpeaks)
                   || event->type() == QEvent::Hide) {
            m_pointerOverTimeline = false;
            updateTimelineKeys();
        }
    } else if (m_animatic && object == m_animatic->previewSurface()) {
        if (event->type() == QEvent::Enter && pointerSpeaks) {
            m_pointerOverPreview = true;
            updateTimelineKeys();
        } else if ((event->type() == QEvent::Leave && pointerSpeaks)
                   || event->type() == QEvent::Hide) {
            m_pointerOverPreview = false;
            updateTimelineKeys();
        } else if (event->type() == QEvent::Show
                   && !m_ignoreRealPointerForTest) {
            // It appeared UNDER a pointer that has not moved: no Enter is
            // coming until it does.
            auto *preview = static_cast<QWidget *>(object);
            m_pointerOverPreview = preview->rect().contains(
                preview->mapFromGlobal(QCursor::pos()));
            // Deferred: previewVisible() turns true around this event.
            QTimer::singleShot(0, this, [this] { updateTimelineKeys(); });
        }
    } else if (object == m_workSplitter && m_timelineHeightPending
               && (event->type() == QEvent::Resize
                   || event->type() == QEvent::Show)) {
        // Queued, so the splitter has finished the resize being announced.
        QTimer::singleShot(0, this, [this] { applyTimelineHeight(); });
    }
    // Floating toolbars/panels manage themselves now: FloatingToolWindow's
    // shared manager watches the canvas and the main window, handling drag,
    // clamping, follow, and show/hide for every registered instance.

    // The Brush Library follows its anchor: when the brush toolbar moves or
    // resizes while the panel is open, re-derive the anchored position so
    // the panel keeps reading as attached to the Brush button.
    if (object == m_floatToolbar
        && (event->type() == QEvent::Move
            || event->type() == QEvent::Resize)
        && m_brushLibPanel && m_brushLibPanel->isVisible()) {
        m_brushLibPanel->reanchor();
    }
    // ...and so does the Colors panel its swatch (batch D).
    if (object == m_floatToolbar && (event->type() == QEvent::Move || event->type() == QEvent::Resize))
        anchorColorsPanel();
    // View > Colors ticks with the panel, both ways (batch D; as View > Library's).
    if (object == m_colorsPanel && m_colorsViewAction
        && (event->type() == QEvent::Show || event->type() == QEvent::Hide))
        m_colorsViewAction->setChecked(event->type() == QEvent::Show);
    // ...and the one panel to reopen at launch is the one shown last (panelToRestoreAtLaunch).
    // One panel at a time (2026-11-20, see the Library's twin above): as it opens, the Library,
    // at the same place, goes - closed, and remembered so (2026-11-21).
    if (object == m_colorsPanel && event->type() == QEvent::Show) {
        sankoSettings().setValue(kLastPanelKey, QStringLiteral("colors"));
        closeBrushLibrary();
    }

    // Floating Brush bar tooltips: one reused popup BELOW the bar (4px gap,
    // never covering a button), driven by Enter/Leave so chain-hovering
    // retargets the same widget without any hide/show flicker.
    if (QWidget *w = qobject_cast<QWidget *>(object);
        w && m_floatToolbar && m_toolbarTip && w->window() == m_floatToolbar
        && !w->toolTip().isEmpty()) {
        switch (event->type()) {
        case QEvent::ToolTip:
            return true; // the popup pipeline replaces Qt's at-cursor tip
        case QEvent::Enter:
            m_toolbarTip->scheduleShow(w, m_floatToolbar);
            break;
        case QEvent::Leave:
            m_toolbarTip->scheduleHide();
            break;
        case QEvent::MouseButtonPress:
            m_toolbarTip->hideNow(); // a click dismisses the tip
            break;
        default:
            break;
        }
    }

    // Panel Strip: background press-drag (the strip IS the drag handle now
    // that the title bar is gone), live rescale on height changes, and a
    // debounced crisp re-render when the strip lands on a screen with a
    // different devicePixelRatio (floating window moved between monitors).
    if (object == m_panelStripBar || object == m_stripContainer
        || (m_panelScroll && object == m_panelScroll->viewport())) {
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseMove:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick:
            if (stripBackgroundEvent(object, event))
                return true;
            break;
        case QEvent::ContextMenu: {
            // THE STRIP'S EMPTY GROUND (STRIP-1): its own menu, Panel Strip Background. Not over
            // a panel's thumbnail, a button or the scroll bar - their right-click passes up here
            // and is left alone.
            auto *ce = static_cast<QContextMenuEvent *>(event);
            auto *host = static_cast<QWidget *>(object);
            for (QWidget *w = host->childAt(ce->pos()); w && w != host; w = w->parentWidget())
                if (w->property("panelIndex").isValid() || qobject_cast<QAbstractButton *>(w)
                    || qobject_cast<QScrollBar *>(w))
                    return false;
            QMenu menu(this);
            menu.setObjectName(QStringLiteral("panelStripMenu"));
            addPanelStripBackgroundMenu(&menu);
            if (m_clipMenuHookForTest) {
                m_clipMenuHookForTest(&menu);
                return true;
            }
            menu.exec(ce->globalPos());
            return true;
        }
        case QEvent::Resize:
            if (object == m_panelStripBar)
                onPanelStripResized();
            break;
        case QEvent::DevicePixelRatioChange:
            if (object == m_panelStripBar) {
                applyStripScale(); // icons re-render crisply at the new DPR
                if (m_stripRegenTimer)
                    m_stripRegenTimer->start();
            }
            break;
        default:
            break;
        }
        return false;
    }

    // Panel thumbnails: select on click, drag to reorder.
    const QVariant panelIdx = object->property("panelIndex");
    if (panelIdx.isValid()) {
        switch (event->type()) {
        case QEvent::MouseButtonPress: {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton) {
                selectPanel(panelIdx.toInt());
                m_dragSourceIndex = panelIdx.toInt();
                m_dragStartGlobal = me->globalPosition().toPoint();
                m_panelPressActive = true;
                m_panelDragging = false;
            }
            return false; // let the label keep the implicit mouse grab
        }
        case QEvent::MouseMove: {
            auto *me = static_cast<QMouseEvent *>(event);
            if (!m_panelPressActive || !(me->buttons() & Qt::LeftButton))
                return false;
            const QPoint g = me->globalPosition().toPoint();
            if (!m_panelDragging
                && (g - m_dragStartGlobal).manhattanLength() >= 8) {
                beginPanelDrag();
            }
            if (m_panelDragging) {
                updatePanelDrag(g);
                return true;
            }
            return false;
        }
        case QEvent::MouseButtonRelease: {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() == Qt::LeftButton && m_panelDragging) {
                finishPanelDrag();
                return true;
            }
            m_panelPressActive = false;
            return false;
        }
        default:
            break;
        }
    }

    // Scene cards: the scene's camera menu, the SCENES row's own (Use Last
    // Framing / Continue Camera) - the 1D hand test looked for it here.
    if (event->type() == QEvent::ContextMenu) {
        const QVariant sceneIdx = object->property("sceneIndex");
        if (sceneIdx.isValid()) {
            onSceneMenu(sceneIdx.toInt(), static_cast<QContextMenuEvent *>(event)->globalPos());
            return true;
        }
    }
    // Scene cards: select on click.
    if (event->type() == QEvent::MouseButtonPress
        && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        const QVariant sceneIdx = object->property("sceneIndex");
        if (sceneIdx.isValid()) {
            selectScene(sceneIdx.toInt());
            return false;
        }
    }
    return QWidget::eventFilter(object, event);
}

// --- Panel reordering -----------------------------------------------------

void StoryboardPage::beginPanelDrag()
{
    Scene *scene = currentScene();
    if (!scene || m_dragSourceIndex < 0 || m_dragSourceIndex >= m_panelThumbImages.size())
        return;
    m_panelDragging = true;

    // Semi-transparent ghost that follows the cursor.
    m_dragGhost = new QLabel(nullptr, Qt::FramelessWindowHint | Qt::Tool
                                          | Qt::WindowStaysOnTopHint
                                          | Qt::WindowTransparentForInput);
    m_dragGhost->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_dragGhost->setAttribute(Qt::WA_TranslucentBackground, true);
    m_dragGhost->setWindowOpacity(0.6);
    m_dragGhost->setFixedSize(m_thumbW, m_thumbH);
    m_dragGhost->setScaledContents(true);
    m_dragGhost->setPixmap(m_panelThumbImages.at(m_dragSourceIndex)->pixmap());
    m_dragGhost->show();

    // Amber drop-position indicator, drawn inside the strip container.
    QWidget *container = m_panelStripLayout->parentWidget();
    m_dropIndicator = new QWidget(container);
    m_dropIndicator->setStyleSheet(SankoTheme::themed("background-color: %ACCENT%;"));
    m_dropIndicator->hide();
}

void StoryboardPage::updatePanelDrag(const QPoint &globalPos)
{
    if (m_dragGhost)
        m_dragGhost->move(globalPos.x() - m_thumbW / 2,
                          globalPos.y() - m_thumbH / 2);

    m_dropTarget = dropTargetForX(globalPos);

    if (m_dropIndicator && !m_panelThumbs.isEmpty()) {
        const QRect first = m_panelThumbs.first()->geometry();
        int x;
        if (m_dropTarget < m_panelThumbs.size())
            x = m_panelThumbs.at(m_dropTarget)->geometry().left() - 7;
        else
            x = m_panelThumbs.last()->geometry().right() + 5;
        m_dropIndicator->setGeometry(x, first.top(), 2, first.height());
        m_dropIndicator->raise();
        m_dropIndicator->show();
    }
}

int StoryboardPage::dropTargetForX(const QPoint &globalPos) const
{
    QWidget *container = m_panelStripLayout->parentWidget();
    if (!container)
        return 0;
    const int cx = container->mapFromGlobal(globalPos).x();
    int target = 0;
    for (int i = 0; i < m_panelThumbs.size(); ++i) {
        if (cx > m_panelThumbs.at(i)->geometry().center().x())
            target = i + 1;
        else
            break;
    }
    return target;
}

void StoryboardPage::finishPanelDrag()
{
    const int src = m_dragSourceIndex;
    const int target = m_dropTarget;
    cancelPanelDrag(); // tears down ghost/indicator, resets flags
    if (src >= 0)
        movePanel(src, target);
}

void StoryboardPage::cancelPanelDrag()
{
    if (m_dragGhost) {
        m_dragGhost->deleteLater();
        m_dragGhost = nullptr;
    }
    if (m_dropIndicator) {
        m_dropIndicator->deleteLater();
        m_dropIndicator = nullptr;
    }
    m_panelDragging = false;
    m_panelPressActive = false;
    m_dragSourceIndex = -1;
    m_dropTarget = -1;
}

void StoryboardPage::movePanel(int from, int target)
{
    Scene *scene = currentScene();
    if (!scene || from < 0 || from >= scene->panels.size())
        return;
    if (refuseShotsEdit())
        return;
    // Dropping right before or right after itself is a no-op.
    if (target == from || target == from + 1)
        return;
    target = qBound(0, target, scene->panels.size());

    const int dest = (target > from) ? target - 1 : target;
    if (dest == from || !m_undoStack)
        return;
    pushMovePanel(scene, from, dest);
}

void StoryboardPage::movePanelBy(int delta)
{
    Scene *scene = currentScene();
    if (!scene || m_currentPanel < 0)
        return;
    if (refuseShotsEdit())
        return;
    const int dst = m_currentPanel + delta;
    if (dst < 0 || dst >= scene->panels.size())
        return; // clamp at boundaries, no wrap-around
    if (!m_undoStack)
        return;
    pushMovePanel(scene, m_currentPanel, dst);
}

// Deep copy shared by Duplicate and the Edit-menu panel clipboard: layers
// (QImage is copy-on-write: painting detaches, so assignment is a safe deep
// copy) with fresh UUIDs so undo/UI never cross panels - folder members
// renamed with their folder - plus shot metadata
// and duration. Undo history and generation state start fresh.
Panel *StoryboardPage::clonePanel(const Panel *source)
{
    Panel *copy = new Panel;
    copy->layers = source->layers;
    // A folder's members name it by id, so they follow it to its new one -
    // left on the source's id they fell out of the copy's folder, and its
    // eye and opacity stopped reaching them (2026-10-31).
    QHash<QString, QString> newIds;
    for (Layer &layer : copy->layers) {
        const QString fresh = QUuid::createUuid().toString(QUuid::WithoutBraces);
        newIds.insert(layer.id, fresh);
        layer.id = fresh;
    }
    for (Layer &layer : copy->layers)
        if (!layer.groupId.isEmpty())
            layer.groupId = newIds.value(layer.groupId, layer.groupId);
    copy->activeLayerIndex = source->activeLayerIndex;
    copy->frames = source->frames; // the source's length, at its own rate
    copy->rate = source->rate;
    copy->margin = source->margin; // its stage, with its pixels (batch 6a)
    copy->ownMargin = source->ownMargin; // Q10: Duplicate and Paste keep the source's (batch 6c)
    copy->keyShift = source->keyShift;
    copy->shotType = source->shotType;
    copy->cameraAngle = source->cameraAngle;
    copy->lens = source->lens;
    copy->mood = source->mood;
    copy->notes = source->notes;
    return copy;
}

// Insert a clone of `panel` into the CURRENT scene at `insertAt`, then
// select it and scroll it into view. Shared by paste and duplicate.
void StoryboardPage::insertPanelClone(const Panel *panel, int insertAt,
                                      const QString &text)
{
    Scene *scene = currentScene();
    if (!scene || !panel || !m_undoStack)
        return;
    if (refuseShotsEdit()) // Duplicate, Paste, Paste in Place
        return;
    insertAt = qBound(0, insertAt, int(scene->panels.size()));
    // A locked scene's note names a copy as Duplicate's or Paste's (batch F1).
    pushInsertPanel(scene, insertAt, clonePanel(panel), text,
                    text == QLatin1String("Duplicate Panel") ? InsertKind::Duplicate : InsertKind::Paste);
}

void StoryboardPage::duplicatePanel()
{
    Panel *source = currentPanel();
    if (!source || m_currentPanel < 0)
        return;
    insertPanelClone(source, m_currentPanel + 1, QStringLiteral("Duplicate Panel"));
}

// --- Perspective persistence (project save/load) --------------------------------

void StoryboardPage::commitQuickShape()
{
    if (m_canvas)
        m_canvas->commitQuickShape();
}

QJsonObject StoryboardPage::perspectiveToJson() const
{
    return m_canvas->perspectiveInKeySpace();
}

void StoryboardPage::perspectiveFromJson(const QJsonObject &object)
{
    // The canvas size feeds the legacy branch's proportional defaults; the
    // active panel is set before perspectiveFromJson runs on every load.
    m_canvas->perspective()->fromJson(object, m_canvas->canvasSize());
    m_canvas->perspectiveLoaded(); // on the stage of the panel on the canvas (batch 6c)
    if (m_syncPerspective)
        m_syncPerspective();
    m_canvas->update();
}

// SYMMETRY WITH THE PROJECT (batch H; the user's answer 2 of 2026-11-22: "the axis stays
// where I put it, for every panel, saved with the project"). The manifest's "symmetry":
// "on" when the switch is on, "axis" - whole px from the frame's left edge - when the axis
// was moved off the frame's middle. An empty object is "off, in the middle" and is not
// written at all (ProjectIO), so a project that never used Symmetry saves the manifest it
// always did; a build before batch H ignores the key.
QJsonObject StoryboardPage::symmetryToJson() const
{
    QJsonObject object;
    if (!m_canvas)
        return object;
    if (m_canvas->symmetry())
        object[QStringLiteral("on")] = true;
    if (m_canvas->symmetryAxisMoved())
        object[QStringLiteral("axis")] = m_canvas->symmetryAxis();
    return object;
}

// A project opened, or a new one (an empty object): its own switch and axis - never the
// project's before it. Not a change of the project's.
void StoryboardPage::symmetryFromJson(const QJsonObject &object)
{
    if (!m_canvas)
        return;
    const QJsonValue axis = object.value(QStringLiteral("axis"));
    if (axis.isDouble())
        m_canvas->setSymmetryAxis(axis.toInt());
    else
        m_canvas->resetSymmetryAxis();
    m_canvas->setSymmetry(object.value(QStringLiteral("on")).toBool(false));
}

// The switch as the artist sets it - the tools bar's button, Shift+S: the canvas's, and a
// change of the project's to save (it is saved with the project, as a track's lock is).
void StoryboardPage::setSymmetryByUser(bool on)
{
    if (!m_canvas || m_canvas->symmetry() == on)
        return;
    m_canvas->setSymmetry(on);
    emit documentChanged();
}

// Shift+S. Not in Stage mode nor while the Brush Settings studio holds the bars down - as
// the tool keys.
void StoryboardPage::symmetryKey()
{
    if (!m_canvas || !m_floatToolbar || m_stageModeOn || (m_brushStudio && m_brushStudio->isVisible()))
        return;
    setSymmetryByUser(!m_canvas->symmetry());
}

// --- Edit-menu undo/redo routing -----------------------------------------------

// Undo/Redo drive the DRAWING history (same as the Brush-bar buttons);
// Undo/Redo Selection drive the canvas's separate SELECTION history.

// Studio undo routing: while the cursor is over the open Brush Settings
// studio, Ctrl+Z/Ctrl+Y drive the STUDIO's local stack (per-field brush
// edits) — undo where you point. Everywhere else the app-wide document
// history behaves exactly as before; the two stacks never mix.
bool StoryboardPage::brushStudioUnderCursor() const
{
    return m_brushStudio && m_brushStudio->isVisible()
        && m_brushStudio->geometry().contains(QCursor::pos());
}

// Dirty = the canvas's working brush no longer matches the active preset,
// COLOUR EXCLUDED: colour is app-global (Phase 3), so painting in a new
// colour must never flag "no longer stock Studio Pen". Both brushes are
// colour-normalized before the byte comparison.
void StoryboardPage::refreshBrushDirtyState()
{
    if (!m_brushLibPanel || !m_canvas)
        return;
    const brushlib::BrushPreset *p =
        m_activeBrushPresetId.isEmpty()
        ? nullptr
        : m_brushLibModel->preset(m_activeBrushPresetId);
    if (!p) {
        m_brushLibPanel->setActiveDirty(QString(), false);
        return;
    }
    ::Brush working = m_canvas->paintBrush();
    ::Brush stock = p->brush();
    working.setColor(Qt::black);
    stock.setColor(Qt::black);
    const bool dirty = brushlib::BrushPresetCodec::saveBrush(working)
        != brushlib::BrushPresetCodec::saveBrush(stock);
    m_brushLibPanel->setActiveDirty(m_activeBrushPresetId, dirty);
}

void StoryboardPage::editUndo()
{
    if (brushStudioUnderCursor()) {
        m_brushStudio->undoStack()->undo();
        return;
    }
    undoDocument();
}

void StoryboardPage::editRedo()
{
    if (brushStudioUnderCursor()) {
        m_brushStudio->undoStack()->redo();
        return;
    }
    redoDocument();
}

// What Edit > Undo / Redo is ABOUT to do, in the history's own words, by the
// same routing as editUndo / editRedo: the Brush Studio's history under the
// pointer, a pending QuickShape (the first Undo cancels it), else the
// document's. For the Dev Recorder's action records (2026-10-27).
QString StoryboardPage::undoStepText() const
{
    if (brushStudioUnderCursor() && m_brushStudio) {
        const QString t = m_brushStudio->undoStack()->undoText();
        return QStringLiteral("Undo %1 (Brush Studio)").arg(t).simplified();
    }
    if (m_canvas && m_canvas->quickShape()->hasActiveShape())
        return QStringLiteral("Undo QuickShape (cancels the pending shape)");
    if (!m_undoStack || !m_undoStack->canUndo())
        return QStringLiteral("Undo (nothing to undo)");
    return QStringLiteral("Undo ") + m_undoStack->undoText();
}

QString StoryboardPage::redoStepText() const
{
    if (brushStudioUnderCursor() && m_brushStudio) {
        const QString t = m_brushStudio->undoStack()->redoText();
        return QStringLiteral("Redo %1 (Brush Studio)").arg(t).simplified();
    }
    if (!m_undoStack || !m_undoStack->canRedo())
        return QStringLiteral("Redo (nothing to redo)");
    return QStringLiteral("Redo ") + m_undoStack->redoText();
}

// THE ONE DOOR to the document history, for the Edit menu and the floating
// toolbar's buttons alike. The combined workspace gave Undo a first step -
// the preview dealt with, because undo changes the document and should
// not do so behind a picture of something else - and that step was added to
// the Edit menu's path only. The toolbar's buttons called the canvas
// directly and skipped it: with the preview up (the toolbars stay visible
// over it with the stage setting off) a click on Undo changed a drawing the
// artist could not see. Two call sites that must agree are one function.
// PLAYBACK MODE STAYS (round PM-b, the user's answer 4 of 2026-12-06: only Esc, or a tap or
// click on the picture, leaves it; until then Undo and Redo went back to drawing first): the
// film pauses on the panel the workspace has selected (stopForEdit), the step is undone or
// redone, and the preview shows the panel as it now is (setUndoStack's indexChanged) - so the
// change is still seen, in Playback Mode; an undo landing on another panel selects it, and the
// preview shows that one.
void StoryboardPage::undoDocument()
{
    if (m_animatic)
        m_animatic->stopForEdit();
    // A pending QuickShape is cancelled by the first Undo, as always
    // (DrawingCanvas::undo): drawing is never locked, so that comes BEFORE
    // the lock looks at the history (the user's rule, 2026-10-18).
    if (m_canvas && m_canvas->quickShape()->hasActiveShape()) {
        m_canvas->undo();
        return;
    }
    // A locked track's command is not undone (Part B): the stack is left
    // exactly as it is and the message says why - a silent no-op here
    // would read as a broken Undo.
    if (m_undoStack && m_undoStack->index() > 0
        && refuseLockedHistory(m_undoStack->command(m_undoStack->index() - 1)))
        return;
    if (m_canvas)
        m_canvas->undo();
}

void StoryboardPage::redoDocument()
{
    if (m_animatic)
        m_animatic->stopForEdit();
    if (m_undoStack && m_undoStack->index() < m_undoStack->count()
        && refuseLockedHistory(m_undoStack->command(m_undoStack->index())))
        return;
    if (m_canvas)
        m_canvas->redo();
}

// --- The locks (Part B) -------------------------------------------------------

bool StoryboardPage::shotsLocked() const
{
    return m_animatic && m_animatic->tracks().shotsLocked;
}

// What the user sees when an edit is refused: a tooltip at the pointer
// ("SHOTS track is locked"), the same for a key, a button, a menu and for
// Undo / Redo (the user's rule, 2026-10-18: one non-modal message, not a
// box; asBox is kept for a caller that needs one). Under the gate the
// pointer is the real one, wherever its owner left it, so the tooltip is
// not shown there (the refusal itself is what the gate reads).
void StoryboardPage::sayLocked(const QString &message, bool asBox)
{
    m_lastLockRefusal = message;
    if (m_lockMessageHookForTest) {
        m_lockMessageHookForTest(message);
        return;
    }
    if (asBox) {
        QMessageBox::information(this, QStringLiteral("Locked track"), message);
        return;
    }
    if (m_canvas)
        m_canvas->showNote(message, DrawingCanvas::kNoteMs, true); // the status bar, in amber
}

// ONE PLACE FOR EVERY NOTE (batch I-1b, 2026-11-25; the user's notes 2 and 6 and answer 1).
// A note is said in the status bar's note (round 1, the user's change after hand test I1b-1:
// at the top centre of the canvas it still distracted) wherever it was made: the canvas, the
// timeline, a panel, a menu. (Until I-1b it was a tooltip at the pointer, which after a
// popover's or a menu's close had to wait for the pointer's Enter not to be taken away -
// GROW-1; the bar is no tooltip and no window, so nothing a pointer does takes it away.) It
// takes the tool's own note's place for its time, and a later note replaces it. sayNote is
// a note that tells (grey); sayWarning a refusal or a warning (amber): something did not
// happen, or happened otherwise than asked.
void StoryboardPage::sayNote(const QString &message)
{
    m_lastNote = message;
    if (m_canvas)
        m_canvas->showNote(message);
}

void StoryboardPage::sayWarning(const QString &message)
{
    m_lastNote = message;
    if (m_canvas)
        m_canvas->showNote(message, DrawingCanvas::kNoteMs, true);
}

// WHY A PRESS DID NOTHING (batch G; Figma G-1, the user's answer 3). The cursor already said
// "not allowed"; the press says why - "Layer 2 is locked", "... is hidden" - for 2.5 s, and
// another press starts its time again. Since batch I-1b in the one place for notes (the status
// bar since round 1, in amber; it was just below and to the right of the press, a window of
// its own). The press changes nothing - and it draws nothing, so the note shows at once (a
// drawing tool's stroke holds the bar's words, a refused press is no stroke).
void StoryboardPage::sayEditRefused(const QString &why, const QPoint &globalPos)
{
    Q_UNUSED(globalPos);
    m_lastNote = why;
    if (m_canvas)
        m_canvas->showNote(why, kRefusalNoteMs, true);
}

void StoryboardPage::removeSelectedPanel(const QString &baseText)
{
    Scene *scene = currentScene();
    Panel *panel = currentPanel();
    if (!scene || !panel || m_currentPanel < 0 || !m_undoStack)
        return;
    if (scene->lengthLocked && scene->panels.size() > 1) {
        removeSelectedPanelLocked(baseText);
        return;
    }
    const int keys = shotcam::liveKeysOnPanel(*scene, panel);
    QString text = baseText;
    if (keys > 0) {
        const QString keysText = keys == 1
            ? QStringLiteral("1 Camera Key")
            : QStringLiteral("%1 Camera Keys").arg(keys);
        text = QStringLiteral("%1 and %2").arg(baseText, keysText);
    }
    // Phase 2E: the pinned keys the shorter film strands (this scene's, or
    // a later scene's), named in the text and the note.
    QVector<QVector<int>> after = filmLayout();
    after[m_currentScene].removeAt(m_currentPanel);
    QString strandNote;
    text += strandingSuffix(after, &strandNote);
    m_undoStack->push(new RemovePanelCommand(this, scene, m_currentPanel, text));
    QString note;
    if (keys > 0)
        note = QStringLiteral("The panel held %1 of this scene's camera; "
                              "its camera move has changed. Undo brings %2 back.")
                   .arg(keys == 1 ? QStringLiteral("a key")
                                  : QStringLiteral("%1 keys").arg(keys),
                        keys == 1 ? QStringLiteral("it") : QStringLiteral("them"));
    if (!strandNote.isEmpty())
        note += (note.isEmpty() ? QString() : QStringLiteral(" ")) + strandNote;
    if (!note.isEmpty())
        sayWarning(note); // the camera move changed, keys stranded: a deletion is never silent
}

void StoryboardPage::removeSelectedPanelLocked(const QString &baseText)
{
    Scene *scene = currentScene();
    Panel *panel = currentPanel();
    if (!scene || !panel || m_currentPanel < 0 || !m_undoStack || scene->panels.size() < 2)
        return;
    // THE SCENE LENGTH LOCK (batch F1, Figma F-1; decisions 2 and 4): the time goes to
    // the panel before (to the next, when it is the first), so no other cut moves and Add
    // then Delete is where it began; the keys on it stay on their frames, now that one's.
    const int fps = cameraFps();
    const int index = m_currentPanel;
    const int receiverIndex = index > 0 ? index - 1 : index + 1;
    Panel *receiver = scene->panels.at(receiverIndex);
    const int frames = shotcam::panelFrames(*panel, fps);
    const int receiverFrames = shotcam::panelFrames(*receiver, fps) + frames;
    const int keys = shotcam::liveKeysOnPanel(*scene, panel);
    QVector<shotcam::PanelSpan> after;
    for (const Panel *p : scene->panels)
        if (p != panel)
            after.append({p->uid.value(), p == receiver ? receiverFrames : shotcam::panelFrames(*p, fps)});
    auto *command = new RemovePanelCommand(this, scene, index, baseText);
    command->setReceiver(receiver, receiver->frames, receiver->rate, receiverFrames, fps);
    command->setCamera(scene->camera, lockedSceneCamera(scene, after));
    m_undoStack->push(command);
    const int number = scene->number;
    const QString given = shotcam::lengthText(frames, fps);
    const int receiverNumber = index > 0 ? receiverIndex + 1 : 1; // the next one is panel 1 now
    QString note = index > 0
        ? QStringLiteral("Panel %1's %2 went to panel %3: scene %4's length is locked.")
              .arg(index + 1).arg(given).arg(receiverNumber).arg(number)
        : QStringLiteral("Panel 1's %1 went to the next panel, now panel 1: scene %2's length is locked.")
              .arg(given).arg(number);
    if (keys == 1)
        note += QStringLiteral(" Its camera key stays on its frame, now on panel %1.").arg(receiverNumber);
    else if (keys > 1)
        note += QStringLiteral(" Its %1 camera keys stay on their frames, now on panel %2.")
                    .arg(keys).arg(receiverNumber);
    sayNote(note);
}

void StoryboardPage::deleteSelectedPanelConfirmedForTest()
{
    Scene *scene = currentScene();
    if (!scene || !currentPanel() || m_currentPanel < 0 || refuseShotsEdit()
        || scene->panels.size() <= 1)
        return;
    removeSelectedPanel(QStringLiteral("Delete Panel"));
}

bool StoryboardPage::refuseShotsEdit()
{
    if (!shotsLocked())
        return false;
    sayLocked(QStringLiteral("SHOTS track is locked"), false);
    return true;
}

// The command the history door is about to undo or redo: a panel command
// (insert, remove, move, duration, and the roll of a cut - left out until the trial
// batch of 2026-11-10, so a locked track let a roll be undone) is the SHOTS track's, the audio command
// the AUDIO track's, a camera edit the CAMERA track's (Phase 1C); drawing
// and the rest are never refused.
bool StoryboardPage::refuseLockedHistory(const QUndoCommand *command)
{
    if (!command || !m_animatic)
        return false;
    const TimelineTracks &t = m_animatic->tracks();
    const bool shots = dynamic_cast<const InsertPanelCommand *>(command)
        || dynamic_cast<const RemovePanelCommand *>(command)
        || dynamic_cast<const MovePanelCommand *>(command)
        || dynamic_cast<const PanelDurationCommand *>(command)
        || dynamic_cast<const PanelRollCommand *>(command) // two lengths, the same track
        || dynamic_cast<const PanelStageCommand *>(command) // Q8 (batch 6c)
        || (dynamic_cast<const ShotsTrackStep *>(command)
            && dynamic_cast<const ShotsTrackStep *>(command)->changesPanels());
    const bool audio = dynamic_cast<const AudioTrackCommand *>(command) != nullptr;
    const bool camera = dynamic_cast<const CameraEditCommand *>(command) != nullptr;
    if (shots && t.shotsLocked) {
        sayLocked(QStringLiteral("SHOTS track is locked"), false);
        return true;
    }
    if (camera && t.cameraLocked) {
        sayLocked(QStringLiteral("CAMERA track is locked"), false);
        return true;
    }
    if (audio && t.audioLocked) {
        sayLocked(QStringLiteral("AUDIO track is locked"), false);
        return true;
    }
    return false;
}

// --- Edit-menu clipboard routing ----------------------------------------------

// Canvas selection first, panel-level clipboard as the fallback. Paste goes
// wherever the most recent copy/cut came from. While the LAYER row is the last thing pressed
// (batch I-1b round 2), all three are its: a layer key's (copyLayerKey).

void StoryboardPage::editCopy()
{
    if (m_layerKeyFocus.row) {
        // Frames selected on the FRAMES lane are copied (round FC-a); else the selected key - and
        // with neither, the lane last pressed says what to tap.
        if (!m_layerKeyFocus.drawingIds.isEmpty() || (m_layerKeyFocus.lane && m_layerKeyFocus.key < 0))
            copyFrames();
        else
            copyLayerKey();
        return;
    }
    if (m_canvas && m_canvas->hasSelection()) {
        m_canvas->copySelection();
        m_lastClipSource = ClipSource::Canvas;
        emit panelClipboardChanged(true); // enables the paste actions
        return;
    }
    if (currentPanel()) {
        copySelectedPanel();
        m_lastClipSource = ClipSource::PanelLevel;
    }
}

void StoryboardPage::editCut()
{
    if (m_layerKeyFocus.row) {
        if (!m_layerKeyFocus.drawingIds.isEmpty() || (m_layerKeyFocus.lane && m_layerKeyFocus.key < 0))
            cutFrames();
        else
            cutLayerKey();
        return;
    }
    if (m_canvas && m_canvas->hasSelection()) {
        m_canvas->cutSelection();
        if (m_canvas->hasCanvasClipboard()) { // locked layers block the cut
            m_lastClipSource = ClipSource::Canvas;
            emit panelClipboardChanged(true);
        }
        return;
    }
    if (currentPanel()) {
        cutSelectedPanel();
        if (hasPanelClipboard())
            m_lastClipSource = ClipSource::PanelLevel;
    }
}

void StoryboardPage::editPaste()
{
    if (m_layerKeyFocus.row) {
        // What was copied last on the row: frames (round FC-a) or a key. With nothing copied, the
        // lane last pressed says which is missing.
        const bool frames = m_rowClipLast == RowClip::Frames
            || (m_rowClipLast == RowClip::None && m_layerKeyFocus.lane);
        if (frames)
            pasteFrames(false);
        else
            pasteLayerKey();
        return;
    }
    if (m_lastClipSource == ClipSource::Canvas && m_canvas)
        pasteCanvasOnNewLayer(false); // a new layer, the drawing in the view's centre
    else if (m_lastClipSource == ClipSource::PanelLevel)
        pastePanelAfterSelected();
    else if (rowClipboardHeld())
        sayWarning(rowPasteWhereNote()); // round PN: never a Ctrl+V that does nothing and says nothing
}

// CTRL+V WITH THE LAYER ROW NOT CHOSEN (round PN; the user's word of 2026-11-29 - hand test FC-a's
// sixteen silent Ctrl+V after a click in the Layers list): frames and keys paste only on the timeline,
// once its LAYER row (or the FRAMES lane in it) is the last thing pressed. With nothing else to paste, the
// bar says in amber where to click, for what was copied last.
QString StoryboardPage::rowPasteWhereNote() const
{
    const bool frames = m_frameClip.has && !(m_rowClipLast == RowClip::Key && m_layerKeyClip.has);
    return frames ? QStringLiteral("To paste the copied frames, click the FRAMES lane or the LAYER row first, then Ctrl+V")
                  : QStringLiteral("To paste the copied key, click the LAYER row first, then Ctrl+V");
}

void StoryboardPage::editPasteInPlace()
{
    if (m_lastClipSource == ClipSource::Canvas && m_canvas)
        pasteCanvasOnNewLayer(true); // a new layer, the drawing where it was copied
    else if (m_lastClipSource == ClipSource::PanelLevel)
        pastePanelInPlace();
}

// PASTE ALWAYS MAKES A NEW LAYER, READY TO MOVE (batch D; the trial report's 7.3 and the
// user's rules of 2026-11-14): a new "Layer N" right above the current layer with the copied
// drawing already on it - in the middle of the view, or (Paste in Place) exactly where it was
// copied from - as ONE "Paste" step; then the Move tool, its box around the pasted drawing,
// ready to move, scale or rotate. What follows is the Move tool's own, as on any layer: a move
// or transform is a step of its own (Ctrl+Z undoes it first, the next Ctrl+Z the paste and its
// layer together), and Esc cancels only a move or transform in progress. It works when the
// current layer is locked: the new one is not.
void StoryboardPage::pasteCanvasOnNewLayer(bool atOriginalPos)
{
    Panel *panel = currentPanel();
    if (!panel || !m_canvas || !m_canvas->hasCanvasClipboard())
        return;
    // Whatever is live lands first, so the step below starts from the layers as they are.
    m_canvas->settleForLayerChange();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    const QSet<int> beforeSelection = m_layerSelection;
    const int beforeAnchor = m_layerAnchor;
    insertLayerAboveActive(panel);
    if (!m_canvas->placeClipboardOnActiveLayer(atOriginalPos)) {
        // Refused - the new layer joined a hidden folder, as the row it went above: nothing
        // changes.
        panel->layers = before;
        panel->activeLayerIndex = beforeActive;
        m_layerSelection = beforeSelection;
        m_layerAnchor = beforeAnchor;
        refreshLayerCanvas();
        return;
    }
    // The step ends with the layers as they are now - the drawing on its new layer - recorded
    // before the Move tool's box is lifted below.
    pushLayerCommand(panel, before, beforeActive, QStringLiteral("Paste"));
    refreshLayerCanvas();
    rebuildLayerPanel(); // the canvas's chosen rows: the new layer alone, for the box
    // The Move tool switched on as the V key does it, its box lifted round the new layer's
    // drawing; already on, its box is lifted again round the new layer.
    if (m_canvas->tool() == DrawingCanvas::Move)
        m_canvas->resetTransformBox();
    else
        toolKey(DrawingCanvas::Move);
}

// --- Panel-level clipboard ----------------------------------------------------

void StoryboardPage::copySelectedPanel()
{
    Panel *source = currentPanel();
    if (!source)
        return;
    delete m_panelClipboard;
    m_panelClipboard = clonePanel(source);
    m_clipboardSceneIndex = m_currentScene; // source position, for Paste in Place
    m_clipboardPanelIndex = m_currentPanel;
    emit panelClipboardChanged(true);
}

void StoryboardPage::cutSelectedPanel()
{
    Scene *scene = currentScene();
    Panel *source = currentPanel();
    if (!scene || !source || m_currentPanel < 0)
        return;
    if (refuseShotsEdit()) // Cut changes the track; Copy never does
        return;
    if (scene->panels.size() <= 1) { // same rule as Delete
        QMessageBox::information(this, QStringLiteral("Cut Panel"),
                                 QStringLiteral("A scene must keep at least one panel."));
        return;
    }
    copySelectedPanel();
    // No confirmation (unlike Delete): the clipboard copy AND undo are the nets.
    removeSelectedPanel(QStringLiteral("Cut Panel"));
}

// A panel copied from a project of a DIFFERENT size would leave this one
// holding panels of two sizes — the state that used to load silently at
// whichever size came first. Refuse it and say why. Every alternative
// alters the drawing: scaling and resampling change the pixels, and
// centring crops whenever the target is smaller, so refusing is better
// than quietly changing someone's artwork. Same-size pastes from another
// project remain legitimate, which is exactly why the clipboard is NOT
// cleared when a project loads. Deliberately NOT in insertPanelClone:
// duplicating an already-odd panel inside an existing mixed project
// introduces no new size and should not be punished.
// The DECISION, with no UI attached, so it can be asserted in a test
// without a modal dialog blocking the run.
bool StoryboardPage::pasteWouldMixSizes() const
{
    return ::pasteWouldMixSizes(m_panelClipboard, m_projectCanvasSize);
}

bool StoryboardPage::hasActiveEdit(QString *what) const
{
    return m_canvas && m_canvas->hasActiveEdit(what);
}

// Canvas-space state after a resize. Split by whether it can heal itself:
// the composite caches, flattened thumbnails (fingerprint-validated) and
// the engine mirror all key off size or panel identity and rebuild on next
// use, but they are invalidated explicitly anyway rather than trusted. The
// rest cannot heal, because it holds OLD-canvas coordinates or pixels.
void StoryboardPage::setStageMargin(const QSize &margin)
{
    m_stageMargin = margin;
    if (m_canvas)
        m_canvas->setStageMargin(margin);
    if (m_animatic)
        m_animatic->setStageMargin(margin);
    regenerateStripThumbs();
}

shotcam::Stage StoryboardPage::stageFor(const Panel *panel) const
{
    return panel ? shotcam::panelStage(*panel, m_stageMargin) : shotcam::Stage();
}

void StoryboardPage::applyProjectResize(const QSize &newSize,
                                        const QPoint &offset)
{
    m_projectCanvasSize = newSize;

    // The panel clipboard holds panels at the OLD size. Left alone, the
    // paste guard would refuse them — telling the user their own project's
    // panel cannot be pasted into it. Drop it instead.
    if (m_panelClipboard) {
        delete m_panelClipboard;
        m_panelClipboard = nullptr;
        m_clipboardSceneIndex = -1;
        m_clipboardPanelIndex = -1;
        emit panelClipboardChanged(false);
    }

    if (m_canvas) {
        // Canvas-space geometry: a selection path drawn around the old
        // canvas means nothing now.
        m_canvas->clearSelection();
        // Vanishing points DO survive: canvas coordinates shifted by the
        // exact centre offset. Translating keeps the user's construction
        // where they drew it relative to the artwork.
        m_canvas->perspective()->translateAll(QPointF(offset));
        m_canvas->perspectiveFollowPanel(); // a panel at its own margin (batch 6c)
        m_canvas->invalidateComposite();
        m_canvas->resetViewAfterResize(); // re-fit and re-centre
        m_canvas->update();
    }

    // Strip labels and panel thumbnails are rebuilt explicitly: they are
    // rendered at panel size and nothing else would trigger them.
    rebuildPanelStrip();
    refreshCurrentThumbNow();
    // The preview, if it was up, is showing a picture at the old size: shown again at the new
    // one, Playback Mode kept (round PM-b, the user's answer 4; until then it was left).
    if (m_animatic) {
        m_animatic->stopForEdit();
        m_animatic->refreshThumbnails();
        m_animatic->refreshPreviewPicture();
    }
    // A new frame re-made every panel's full images: all but this one go to rest.
    m_layerFolder->sweep();
}

bool StoryboardPage::refuseMismatchedPaste()
{
    if (!m_panelClipboard)
        return true;
    if (!pasteWouldMixSizes())
        return false;
    const QSize source = m_panelClipboard->canvasSize();
    const QSize project = m_projectCanvasSize;
    QMessageBox::information(
        this, QStringLiteral("Paste Panel"),
        QStringLiteral(
            "This panel was copied from a %1 \xC3\x97 %2 project. This "
            "project is %3 \xC3\x97 %4.\n\nPasting it would leave the "
            "project with panels of two different sizes, so it was not "
            "pasted and nothing was changed.\n\nThe panel is still on the "
            "clipboard and can be pasted into a %1 \xC3\x97 %2 project.")
            .arg(source.width())
            .arg(source.height())
            .arg(project.width())
            .arg(project.height()));
    return true;
}

void StoryboardPage::pastePanelAfterSelected()
{
    Scene *scene = currentScene();
    if (!scene || !m_panelClipboard)
        return;
    if (refuseMismatchedPaste())
        return;
    const int insertAt = (m_currentPanel >= 0 && m_currentPanel < scene->panels.size())
        ? m_currentPanel + 1
        : scene->panels.size();
    insertPanelClone(m_panelClipboard, insertAt, QStringLiteral("Paste Panel"));
}

void StoryboardPage::pastePanelInPlace()
{
    if (!m_panelClipboard)
        return;
    if (refuseMismatchedPaste())
        return;
    // Back into the scene/position the copy was taken from (clamped if the
    // scene shrank); no repositioning afterwards. No-op if that scene is gone.
    if (m_clipboardSceneIndex < 0 || m_clipboardSceneIndex >= m_scenes.size())
        return;
    if (m_clipboardSceneIndex != m_currentScene)
        selectScene(m_clipboardSceneIndex);
    insertPanelClone(m_panelClipboard, m_clipboardPanelIndex,
                     QStringLiteral("Paste Panel"));
}

void StoryboardPage::importImageToPanel()
{
    if (!currentPanel() || !m_canvas)
        return;
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Import Image"), QString(),
        QStringLiteral("Images (*.png *.jpg *.jpeg *.webp)"));
    if (path.isEmpty())
        return;
    m_canvas->importImage(path); // handles blank check, warning, undo, refresh
}

// --- Fixed panel-control column ------------------------------------------

namespace {

enum class CtrlIcon { Add, Duplicate, Clear, Delete, LightTable };

// Crisp painted glyphs (no font/emoji dependency). knockout = the colour drawn
// behind the front square of the Duplicate icon so the two squares read as
// stacked rather than as overlapping outlines.
QIcon paintCtrlIcon(CtrlIcon kind, const QColor &color, const QColor &knockout)
{
    QPixmap pm(40, 40);          // 2x for a crisp downscale to the icon size
    pm.setDevicePixelRatio(2.0); // logical 20x20 drawing grid, as before
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(color);
    pen.setWidthF(1.8);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    p.setPen(pen);

    if (kind == CtrlIcon::Add) {
        p.drawLine(QPointF(10, 4), QPointF(10, 16));
        p.drawLine(QPointF(4, 10), QPointF(16, 10));
    } else if (kind == CtrlIcon::Duplicate) {
        p.drawRoundedRect(QRectF(7.5, 3.5, 9, 9), 1.5, 1.5);       // back square
        p.setBrush(knockout);                                     // hide the overlap
        p.drawRoundedRect(QRectF(3.5, 7.5, 9, 9), 1.5, 1.5);      // front square
        p.setBrush(Qt::NoBrush);
    } else if (kind == CtrlIcon::Clear) {
        // Panel frame with an X through the drawing area.
        p.drawRoundedRect(QRectF(3.5, 4.5, 13, 11), 1.5, 1.5);
        p.drawLine(QPointF(7, 7.5), QPointF(13, 12.5));
        p.drawLine(QPointF(13, 7.5), QPointF(7, 12.5));
    } else if (kind == CtrlIcon::LightTable) {
        // Three stacked/offset panel frames (neighbours behind the current).
        p.drawRoundedRect(QRectF(3, 6, 9, 7), 1.2, 1.2);   // back-left (prev)
        p.setBrush(knockout);
        p.drawRoundedRect(QRectF(8, 6, 9, 7), 1.2, 1.2);   // back-right (next)
        p.drawRoundedRect(QRectF(5.5, 8.5, 9, 7), 1.2, 1.2); // front (current)
        p.setBrush(Qt::NoBrush);
    } else { // Delete: trash can
        p.drawLine(QPointF(4, 6), QPointF(16, 6));                 // lid
        p.drawLine(QPointF(8, 6), QPointF(8.6, 4)); p.drawLine(QPointF(12, 6), QPointF(11.4, 4)); // handle
        p.drawLine(QPointF(6, 6.5), QPointF(6.9, 16.5));          // body left
        p.drawLine(QPointF(14, 6.5), QPointF(13.1, 16.5));       // body right
        p.drawLine(QPointF(6.9, 16.5), QPointF(13.1, 16.5));     // body bottom
        p.drawLine(QPointF(10, 8.5), QPointF(10, 14.5));         // centre rib
    }
    p.end();
    return QIcon(pm);
}

QPushButton *makeCtrlButton(CtrlIcon kind, const QColor &iconColor,
                            const QString &tooltipHtml, const QString &styleSheet)
{
    QPushButton *button = new QPushButton;
    button->setCursor(Qt::PointingHandCursor);
    button->setFixedSize(28, 28);       // 30% down from the original 40x40
    button->setIcon(paintCtrlIcon(kind, iconColor, QColor(0x31, 0x31, 0x31))); // knockout = column bg
    button->setIconSize(QSize(12, 12)); // glyph +20%; box stays 28x28
    button->setToolTip(tooltipHtml); // Qt renders HTML tooltips automatically
    button->setStyleSheet(styleSheet);
    return button;
}

} // namespace

QWidget *StoryboardPage::createPanelControls()
{
    // Controls column (Figma tokens): 44px wide, vertical, 6px gap. Four
    // 44x30 buttons (radius 4, 1.5px #2a2a2a border), SVG icons from :/icons.
    // Order: Add, Duplicate, Light Table, Delete.
    QWidget *column = new QWidget;
    m_stripCtlColumn = column; // width scales with the strip
    column->setAttribute(Qt::WA_StyledBackground, true);
    column->setFixedWidth(44);
    column->setStyleSheet(QStringLiteral("background: transparent;"));

    QVBoxLayout *layout = new QVBoxLayout(column);
    m_stripCtlLayout = layout;
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    // Base style: 44x30, radius 4, 1.5px #2a2a2a border; `bg` fills the face.
    // `extra` appends per-button rules (hover / checked).
    auto ctrlButton = [](const QString &iconPath, const QSize &iconSize,
                         const QString &bg, const QString &tip, const QString &extra) {
        QPushButton *b = new QPushButton;
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedSize(44, 30);
        b->setIcon(QIcon(iconPath));
        b->setIconSize(iconSize);
        b->setToolTip(tip);
        b->setStyleSheet(QStringLiteral(
            "QPushButton { background-color: %1; border: 1.5px solid #2a2a2a; border-radius: 4px; }"
            "QPushButton:disabled { border-color: #242424; }%2").arg(bg, extra));
        return b;
    };

    m_addPanelButton = ctrlButton(
        QStringLiteral(":/icons/add.svg"), QSize(13, 13), SankoTheme::kPurpleHex,
        QStringLiteral("Add Panel"),
        QStringLiteral("QPushButton:hover { background-color: #8f82f8; }"));
    m_addPanelButton->setObjectName(QStringLiteral("stripAddPanel")); // (round 3E: the checks press it)
    connect(m_addPanelButton, &QPushButton::clicked, this, [this] { addPanelAfterSelected(); });
    layout->addWidget(m_addPanelButton);

    m_dupPanelButton = ctrlButton(
        QStringLiteral(":/icons/duplicate.svg"), QSize(17, 17), QStringLiteral("#111111"),
        QStringLiteral("Duplicate Panel (Ctrl+Shift+D)"),
        QStringLiteral("QPushButton:hover { border-color: #3a3a3a; }"));
    m_dupPanelButton->setObjectName(QStringLiteral("stripDuplicatePanel"));
    connect(m_dupPanelButton, &QPushButton::clicked, this, [this] { duplicatePanel(); });
    layout->addWidget(m_dupPanelButton);

    // Light Table — checkable toggle. ON (OS-1, 2026-11-27, the user's word after hand test SL
    // and their Figma 749:892): the purple border and the purple background (the accent at
    // 28 %), as the LAYER row's Onion Skin button; nothing added to the icon - in Duplicate's
    // and Delete's grey and line since the user's word after hand test OS1 (stripIconPixmap).
    // Its tip is its name and its key, nothing else (the user's word after hand test LR,
    // 2026-11-28; until then it also said what it shows, its right-click and the Onion Skin's).
    m_lightTableButton = ctrlButton(
        SankoLightTable::kIconPath, QSize(14, 21), QStringLiteral("#111111"),
        QStringLiteral("Light Table (Shift+L)"),
        SankoTheme::themed("QPushButton:hover { border-color: #3a3a3a; }"
                       "QPushButton:checked { border: 1.5px solid %ACCENT%;"
                       " background-color: rgba(124, 110, 246, 71); }"));
    m_lightTableButton->setObjectName(QStringLiteral("stripLightTable"));
    m_lightTableButton->setIcon(QIcon(stripIconPixmap(SankoLightTable::kIconPath, QSize(14, 21))));
    m_lightTableButton->setCheckable(true);
    connect(m_lightTableButton, &QPushButton::toggled, this, [this](bool on) { setLightTableOn(on); });
    // (answer 3 B) A right-click opens its page of Preferences.
    m_lightTableButton->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_lightTableButton, &QWidget::customContextMenuRequested, this,
            [this] { emit preferencesPageRequested(QStringLiteral("Light Table")); });
    layout->addWidget(m_lightTableButton);

    m_deletePanelButton = ctrlButton(
        QStringLiteral(":/icons/delete.svg"), QSize(14, 15), QStringLiteral("#111111"),
        QStringLiteral("Delete Panel"),
        QStringLiteral("QPushButton:hover { border-color: #3a3a3a; }"));
    connect(m_deletePanelButton, &QPushButton::clicked, this, [this] { deleteSelectedPanel(); });
    layout->addWidget(m_deletePanelButton);

    // Register every control with its BASE metrics (the Figma 159px strip)
    // so applyStripScale() can drive them all from one scale factor.
    m_stripCtls = {
        {m_addPanelButton, QSize(44, 30), QSize(13, 13),
         QStringLiteral(":/icons/add.svg")},
        {m_dupPanelButton, QSize(44, 30), QSize(17, 17),
         QStringLiteral(":/icons/duplicate.svg")},
        {m_lightTableButton, QSize(44, 30), QSize(14, 21), SankoLightTable::kIconPath}, // the bulb (stripIconPixmap)
        {m_deletePanelButton, QSize(44, 30), QSize(14, 15),
         QStringLiteral(":/icons/delete.svg")},
    };

    return column;
}

// Feed the current panel's neighbour pixmaps (within the same scene) to the canvas, which
// tints them in Preferences > Light Table's colours (red before, green after unless set
// otherwise). Display-only; recomputed whenever the panel changes or panels are
// added/removed/reordered - never while a slider of the Light Table's page is dragged.
// BOTH SIDES OF BOTH CUTS (OS-1, the user's answer 1): the panel before AS IT ENDS - its last
// frame, each run's last exposed drawing and each moving layer where its keys leave it (what
// the onion skin showed there from 2026-11-26 until OS-1) - and the panel after AS IT
// BEGINS, its first frame.
void StoryboardPage::updateLightTable()
{
    if (!m_canvas)
        return;
    Scene *scene = currentScene();
    const bool on = m_canvas->isLightTableEnabled();
    QPixmap prev, next;
    QRect prevRect, nextRect; // by the frame (batch 6c)
    if (on && scene && m_currentPanel >= 0 && m_currentPanel < scene->panels.size()) {
        const Panel *here = scene->panels.at(m_currentPanel);
        if (m_currentPanel > 0) {
            const Panel *previous = scene->panels.at(m_currentPanel - 1);
            ++m_lightTableFlattens;
            prev = previous->flattenedPixmap(lastPlaceOf(previous));
            prevRect = neighbourOnStage(here, previous);
        }
        if (m_currentPanel + 1 < scene->panels.size()) {
            ++m_lightTableFlattens;
            next = scene->panels.at(m_currentPanel + 1)->flattenedPixmap();
            nextRect = neighbourOnStage(here, scene->panels.at(m_currentPanel + 1));
        }
    }
    m_canvas->setLightTablePixmaps(prev, next, prevRect, nextRect); // null pixmaps clear a side
}

void StoryboardPage::addPanelAfterSelected()
{
    Scene *scene = currentScene();
    if (!scene)
        return;
    if (refuseShotsEdit())
        return;
    // Insert immediately AFTER the selected panel (or append when the scene is empty).
    const int insertAt = (m_currentPanel >= 0 && m_currentPanel < scene->panels.size())
        ? m_currentPanel + 1
        : scene->panels.size();
    if (!m_undoStack)
        return;
    Panel *panel = makeProjectPanel();
    if (!panel)
        return;
    // THE SET COMES ALONG (round 3E; C3-1 section 6): the selected panel's 3D layers, the hidden ones too
    // (the user's change a), at their angle.
    const QStringList carried = carry3DLayers(insertAt > 0 ? scene->panels.at(insertAt - 1) : nullptr, panel);
    pushInsertPanel(scene, insertAt, panel, QStringLiteral("Add Panel"));
    if (!carried.isEmpty())
        sayNote(QStringLiteral("The new panel has %1 at the same angle").arg(carried.join(QStringLiteral(", "))));
}

void StoryboardPage::deleteSelectedPanel()
{
    Scene *scene = currentScene();
    Panel *panel = currentPanel();
    if (!scene || !panel || m_currentPanel < 0)
        return;
    if (refuseShotsEdit()) // before any question: a locked track asks nothing
        return;

    if (scene->panels.size() <= 1) {
        QMessageBox::information(this, QStringLiteral("Delete Panel"),
                                 QStringLiteral("A scene must keep at least one panel."));
        return;
    }

    const auto answer = QMessageBox::question(
        this, QStringLiteral("Delete this panel?"),
        QStringLiteral("Delete the selected panel? (Undo restores it.)"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    removeSelectedPanel(QStringLiteral("Delete Panel"));
}

void StoryboardPage::updateDuplicateButton()
{
    Scene *scene = currentScene();
    const bool hasScene = (scene != nullptr);
    const bool hasPanel = (currentPanel() != nullptr);
    // A locked SHOTS track (Part B) takes Add, Duplicate and Delete away;
    // Clear is drawing, not structure, and Import Image stays (the user's
    // decision d).
    const bool unlocked = !shotsLocked();
    if (m_addPanelButton)
        m_addPanelButton->setEnabled(hasScene && unlocked);     // needs a scene to add into
    if (m_dupPanelButton)
        m_dupPanelButton->setEnabled(hasPanel && unlocked);
    if (m_clearPanelButton)
        m_clearPanelButton->setEnabled(hasPanel);
    if (m_deletePanelButton)                                     // blocked on the last remaining panel
        m_deletePanelButton->setEnabled(hasPanel && unlocked && scene && scene->panels.size() > 1);
    if (m_importButton)
        m_importButton->setEnabled(hasPanel);
    if (m_import3DButton)
        m_import3DButton->setEnabled(hasPanel); // as Import Image: a layer, not the SHOTS track's
}

// --- Layer panel ------------------------------------------------------------

namespace {

QPushButton *layerActionButton(const QString &text, const QString &tip)
{
    QPushButton *button = new QPushButton(text);
    button->setToolTip(tip);
    button->setCursor(Qt::PointingHandCursor);
    button->setFixedHeight(26);
    button->setStyleSheet(QStringLiteral(
        "QPushButton { background-color: #1c1c1c; color: #cccccc; border: 1px solid #2a2a2a;"
        " border-radius: 4px; font-size: 10px; }"
        "QPushButton:hover { background-color: #262626; }"
        "QPushButton:disabled { color: #555555; }"));
    return button;
}

// Row chrome for one layer entry — shared by the full rebuild and the
// in-place selection restyle so both render identically.
// Figma layerRow: default bg #161616 / border #232323; selected bg #1b1b1b /
// Sanko accent border #7C6EF6. Radius 4. The layer's colour tag shows as a
// thicker left edge stripe.
QString layerRowStyle(const Layer &layer, bool selected)
{
    QString style = selected
        ? SankoTheme::themed("QFrame#layerRow { background-color: #1b1b1b;"
                         " border: 1px solid %PURPLE%; border-radius: 4px; }")
        : QStringLiteral("QFrame#layerRow { background-color: #161616;"
                         " border: 1px solid #232323; border-radius: 4px; }");
    if (!layer.colorTag.isEmpty())
        style += QStringLiteral(
            "QFrame#layerRow { border-left: 3px solid %1; }")
            .arg(layer.colorTag);
    return style;
}

// 40x22 layer thumbnail over a Photoshop-style transparency checkerboard:
// transparent areas show the checker, painted pixels (pure black included)
// draw clearly on top, an empty layer shows only the checker.
// A 3D LAYER'S MARK (Camera Phase 3, round 3B; Figma C3-1 section 2: "with a cube where a drawing's
// picture would be"): a cube seen from above its corner, drawn here - no icon file - in the row's
// text grey, or in amber when the model's file is not where the project says.
QPixmap layer3DThumb(bool missing)
{
    constexpr int kW = 40, kH = 22, kScale = 4; // drawn four times the size, then made small: smooth lines
    QImage big(kW * kScale, kH * kScale, QImage::Format_ARGB32_Premultiplied);
    big.fill(QColor(0x1a, 0x1a, 0x1a));
    {
        QPainter painter(&big);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.scale(kScale, kScale);
        const QColor line = missing ? QColor(0xf5, 0xa6, 0x23) : QColor(0xcc, 0xcc, 0xcc); // the notes' amber
        // The cube's six outer corners and its near corner, around the thumbnail's middle (20, 11).
        const QPointF top(20, 2.5), upRight(27.4, 6.75), downRight(27.4, 15.25), bottom(20, 19.5),
            downLeft(12.6, 15.25), upLeft(12.6, 6.75), nearCorner(20, 11);
        QPainterPath topFace;
        topFace.addPolygon(QPolygonF({top, upRight, nearCorner, upLeft}));
        topFace.closeSubpath();
        QColor fill = line;
        fill.setAlpha(60);
        painter.fillPath(topFace, fill); // its top a little lighter: it reads as a solid, not a hexagon
        painter.setPen(QPen(line, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawPolygon(QPolygonF({top, upRight, downRight, bottom, downLeft, upLeft}));
        painter.drawLine(nearCorner, upRight);
        painter.drawLine(nearCorner, upLeft);
        painter.drawLine(nearCorner, bottom);
    }
    return QPixmap::fromImage(big.scaled(kW, kH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
}

// Whether a 3D layer's model file is where the project says (the disk is asked).
bool layerModelFileMissing(const Layer &layer)
{
    return layer.is3D() && (layer.model.file.isEmpty() || !QFileInfo::exists(layer.model.file));
}

QPixmap layerThumb(const Layer &layer)
{
    if (layer.is3D())
        return layer3DThumb(layerModelFileMissing(layer));
    constexpr int kW = 40, kH = 22, kCell = 4; // subtle small squares
    QImage out(kW, kH, QImage::Format_ARGB32_Premultiplied);
    const QColor light(0x3a, 0x3a, 0x3a), dark(0x2a, 0x2a, 0x2a);
    for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kW; ++x)
            out.setPixelColor(x, y,
                              ((x / kCell + y / kCell) & 1) ? dark : light);
    QPainter painter(&out);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (layer.hasPixels())
        painter.drawImage(QRect(0, 0, kW, kH), layer.pixels());
    painter.end();
    return QPixmap::fromImage(out);
}

// The files Import 3D Model... and Locate 3D Model File... offer.
QString modelFileFilter()
{
    return QStringLiteral("3D models (*.glb *.gltf *.obj)");
}

// Two spellings of one file (Windows compares names without case).
bool sameModelFile(const QString &a, const QString &b)
{
    return !a.isEmpty() && QDir::cleanPath(a).compare(QDir::cleanPath(b), Qt::CaseInsensitive) == 0;
}

} // namespace

// ---- A 3D MODEL AS A LAYER (Camera Phase 3, round 3B, 2026-11-29; Figma C3-1 section 2) ----------
// The layer is a Layer of type "model3d" whose pixels are its model's picture (StoryboardModel.h,
// Layer::model); layer3d::Host reads the model and draws the picture (Layer3D.h). Here: the import,
// the missing file asked for, and the picture drawn again when the stage under it changes.

void StoryboardPage::importModelToPanel()
{
    if (!currentPanel() || !m_canvas)
        return;
    if (m_animatic)
        m_animatic->stopForEdit(); // a dialog is about to open over the film: it pauses (Playback Mode kept, round PM-b)
    const QString path = m_modelPickerForTest
        ? m_modelPickerForTest()
        : QFileDialog::getOpenFileName(this, QStringLiteral("Import 3D Model"), QString(), modelFileFilter());
    if (path.isEmpty())
        return; // cancelled: nothing changes, nothing joins the history
    importModelFile(path);
}

bool StoryboardPage::importModelFile(const QString &path)
{
    Panel *panel = currentPanel();
    if (!panel || !m_canvas || !m_undoStack)
        return false;
    layer3d::Host &host = layer3d::Host::instance();
    // CAN IT BE READ AT ALL? Asked before anything is copied or changed; the reader's own words say
    // why not ("... its meshes are compressed with Draco, which SankoTV does not read ...").
    const layer3d::ModelFacts facts = host.read(path);
    if (!facts.ok) {
        sayWarning(facts.error.isEmpty()
                       ? QStringLiteral("%1 could not be read as a 3D model: nothing was imported").arg(QFileInfo(path).fileName())
                       : facts.error);
        host.rest();
        return false;
    }
    if (m_animatic)
        m_animatic->stopForEdit(); // the new layer is the selected panel's: shown there (Playback Mode kept, round PM-b)
    m_canvas->commitQuickShape();
    // THE LAYER, named by its file, and ITS PICTURE: the model drawn once for this panel's stage,
    // fitted to the frame (round 3C turns it). Drawn BEFORE anything is copied: a computer that
    // cannot draw it (no OpenGL 3.3) says so and the project's folder is left as it was.
    Layer layer = makeRasterLayer(facts.name.isEmpty() ? QStringLiteral("3D model") : facts.name, panel->canvasSize());
    layer.type = layer3d::typeName();
    layer.model.file = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    QString why;
    if (!host.draw(&layer, *panel, &why)) {
        sayWarning(QStringLiteral("%1 was not imported: %2").arg(QFileInfo(path).fileName(), why));
        host.rest();
        return false;
    }
    // INTO THE PROJECT, as Import Audio does: what the layer will name is the project's own copy, so
    // the file picked can be moved, renamed or unplugged a moment later. (A project with no file yet
    // has nowhere to copy to: the layer names the file where it is, and the first save brings it in.)
    QStringList leftOutside;
    const QString projectFile = m_animatic ? m_animatic->projectFile() : QString();
    if (!projectFile.isEmpty()) {
        ProjectMedia::Adoption copy;
        {
            MediaCopyProgress progress(
                this, QStringLiteral("Copying %1 into the project...").arg(QFileInfo(path).fileName()));
            copy = ProjectMedia::adoptModel(layer.model.file, facts.files, projectFile, progress.callback(), &leftOutside);
        }
        if (!copy.ok()) {
            if (copy.outcome == ProjectMedia::Adoption::Failed)
                QMessageBox::warning(this, QStringLiteral("Import 3D Model"),
                                     QStringLiteral("The 3D model was NOT copied into the project, and nothing has "
                                                    "been imported.\n\n%1\n\n%2")
                                         .arg(copy.failedFile, copy.reason));
            host.rest();
            return false; // failed (and said so) or cancelled: nothing changes
        }
        host.knownAlsoAt(layer.model.file, copy.file);
        layer.model.file = copy.file;
    }
    // A new layer above the active one - in its folder, when it is in one (as Add Layer) - made the
    // active layer and the only row selected. One undo step.
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    const int insertAt = qBound(0, panel->activeLayerIndex + 1, panel->layers.size());
    if (panel->activeLayerIndex >= 0 && panel->activeLayerIndex < panel->layers.size()) {
        const Layer &active = panel->layers.at(panel->activeLayerIndex);
        if (!active.groupId.isEmpty())
            layer.groupId = active.groupId;
    }
    panel->layers.insert(insertAt, layer);
    panel->activeLayerIndex = insertAt;
    m_layerSelection.clear();
    m_layerSelection.insert(insertAt);
    m_layerAnchor = insertAt;
    pushLayerCommand(panel, before, beforeActive, QStringLiteral("Import 3D Model"));
    refreshLayerCanvas();
    rebuildLayerPanel();
    refreshLayerMotionUi();
    if (m_animatic)
        m_animatic->refreshThumbnails();
    host.rest(); // the model and the drawing surfaces are let go: the layer keeps its picture
    // The grey note: what was imported, and - the user's answer B - when a picture was larger than
    // 2K and is kept at 2K.
    QString note = layer3d::importedNote(layer.name, facts);
    if (leftOutside.size() == 1)
        note += QStringLiteral("; 1 of its files lies outside its folder and stays where it is");
    else if (leftOutside.size() > 1)
        note += QStringLiteral("; %1 of its files lie outside its folder and stay where they are").arg(leftOutside.size());
    sayNote(note);
    return true;
}

bool StoryboardPage::layerModelMissing(int index) const
{
    const Panel *panel = currentPanel();
    return panel && index >= 0 && index < panel->layers.size() && layerModelFileMissing(panel->layers.at(index));
}

bool StoryboardPage::activeLayerModelMissing() const
{
    const Panel *panel = currentPanel();
    return panel && layerModelMissing(panel->activeLayerIndex);
}

bool StoryboardPage::canImportModel() const
{
    return currentPanel() != nullptr;
}

void StoryboardPage::locateActiveModelFile()
{
    if (const Panel *panel = currentPanel())
        locateModelFile(panel->activeLayerIndex);
}

QStringList StoryboardPage::missingModelLayers() const
{
    QStringList names;
    for (const Scene *scene : m_scenes)
        for (const Panel *panel : scene ? scene->panels : QVector<Panel *>())
            for (const Layer &layer : panel ? panel->layers : QVector<Layer>())
                if (layerModelFileMissing(layer))
                    names << layer.name;
    return names;
}

void StoryboardPage::sayMissingModels()
{
    const QStringList names = missingModelLayers();
    if (names.isEmpty())
        return;
    const QStringList distinct = QSet<QString>(names.begin(), names.end()).values();
    sayWarning(distinct.size() == 1
                   ? QStringLiteral("%1's 3D model file was not found: it shows the picture it had. Right-click the "
                                    "layer and choose Locate 3D Model File...")
                         .arg(distinct.first())
                   : QStringLiteral("%1 3D layers' model files were not found: they show the pictures they had. "
                                    "Right-click each and choose Locate 3D Model File...")
                         .arg(names.size()));
}

void StoryboardPage::locateModelFile(int index)
{
    Panel *panel = currentPanel();
    if (!panel || index < 0 || index >= panel->layers.size() || !panel->layers.at(index).is3D())
        return;
    if (m_animatic)
        m_animatic->stopForEdit(); // a dialog is about to open: the film pauses (Playback Mode kept, round PM-b)
    // Where it was, when that folder is still there; else beside the project.
    const QFileInfo stored(panel->layers.at(index).model.file);
    const QString projectFile = m_animatic ? m_animatic->projectFile() : QString();
    const QString folder = QDir(stored.absolutePath()).exists() ? stored.absolutePath()
                                                                : QFileInfo(projectFile).absolutePath();
    const QString suggestion = folder.isEmpty() ? stored.fileName() : folder + QLatin1Char('/') + stored.fileName();
    const QString path = m_modelPickerForTest
        ? m_modelPickerForTest()
        : QFileDialog::getOpenFileName(this, QStringLiteral("Locate 3D Model File"), suggestion, modelFileFilter());
    if (path.isEmpty())
        return;
    locateModelFileAt(index, path);
}

bool StoryboardPage::locateModelFileAt(int index, const QString &path)
{
    Panel *current = currentPanel();
    if (!current || !m_canvas || !m_undoStack || index < 0 || index >= current->layers.size()
        || !current->layers.at(index).is3D())
        return false;
    layer3d::Host &host = layer3d::Host::instance();
    const QString layerName = current->layers.at(index).name;
    const QString was = current->layers.at(index).model.file;
    const layer3d::ModelFacts facts = host.read(path);
    if (!facts.ok) {
        sayWarning(facts.error.isEmpty()
                       ? QStringLiteral("%1 could not be read as a 3D model: nothing was changed").arg(QFileInfo(path).fileName())
                       : facts.error);
        host.rest();
        return false;
    }
    // INTO THE PROJECT, like an import. For the project's own model the copy usually lands under the
    // very name the project already says - the folder was missing, so its name is free.
    QString file = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    const QString projectFile = m_animatic ? m_animatic->projectFile() : QString();
    if (!projectFile.isEmpty()) {
        ProjectMedia::Adoption copy;
        {
            MediaCopyProgress progress(
                this, QStringLiteral("Copying %1 into the project...").arg(QFileInfo(path).fileName()));
            copy = ProjectMedia::adoptModel(file, facts.files, projectFile, progress.callback());
        }
        if (!copy.ok()) {
            if (copy.outcome == ProjectMedia::Adoption::Failed)
                QMessageBox::warning(this, QStringLiteral("Locate 3D Model File"),
                                     QStringLiteral("The 3D model was NOT copied into the project, and the layer "
                                                    "has not been changed.\n\n%1\n\n%2")
                                         .arg(copy.failedFile, copy.reason));
            host.rest();
            return false;
        }
        host.knownAlsoAt(file, copy.file);
        file = copy.file;
    }
    if (m_animatic)
        m_animatic->stopForEdit(); // Playback Mode kept (round PM-b)
    m_canvas->commitQuickShape();
    // EVERY LAYER OF THE PROJECT THAT NAMED THE MISSING FILE names the one found, and its picture is
    // drawn from it at its own angle, for its own panel's stage. One undo step for them all - and
    // none when nothing changed (the same model, put back where the project says).
    struct Changed
    {
        Panel *panel;
        QVector<Layer> before;
        int beforeActive;
    };
    QVector<Changed> changed;
    int layers = 0, notDrawn = 0;
    QString whyNot;
    for (Scene *scene : std::as_const(m_scenes)) {
        for (Panel *panel : scene ? scene->panels : QVector<Panel *>()) {
            if (!panel)
                continue;
            const QVector<Layer> before = panel->layers;
            bool touched = false;
            for (Layer &layer : panel->layers) {
                if (!layer.is3D() || !sameModelFile(layer.model.file, was))
                    continue;
                ++layers;
                Layer drawn = layer;
                drawn.model.file = file;
                QString why;
                if (!host.draw(&drawn, *panel, &why)) {
                    ++notDrawn;
                    whyNot = why;
                    drawn = layer;
                    drawn.model.file = file; // it names the file found all the same
                }
                const bool same = sameModelFile(layer.model.file, drawn.model.file) && layer.pixels() == drawn.pixels();
                if (!same) {
                    if (sameModelFile(layer.model.file, drawn.model.file))
                        drawn.model.file = layer.model.file; // (its spelling kept)
                    layer = drawn;
                    touched = true;
                }
            }
            if (touched)
                changed.append(Changed{panel, before, panel->activeLayerIndex});
        }
    }
    if (!changed.isEmpty()) {
        m_undoStack->beginMacro(QStringLiteral("Locate 3D Model File"));
        for (const Changed &c : std::as_const(changed))
            pushLayerCommand(c.panel, c.before, c.beforeActive, QStringLiteral("Locate 3D Model File"));
        m_undoStack->endMacro();
    }
    host.rest();
    refreshLayerCanvas();
    rebuildLayerPanel();
    if (m_layerFolder)
        m_layerFolder->sweep(); // the other panels' pictures fold at rest
    regenerateStripThumbs();
    if (m_animatic)
        m_animatic->refreshThumbnails();
    if (notDrawn > 0)
        sayWarning(QStringLiteral("%1's model file is found, but its picture could not be drawn again: %2")
                       .arg(layerName, whyNot));
    else
        sayNote(layers == 1 ? QStringLiteral("%1 shows its 3D model again").arg(layerName)
                            : QStringLiteral("%1 3D layers show their model again").arg(layers));
    return true;
}

int StoryboardPage::redraw3DLayers(const QVector<Panel *> &panels)
{
    layer3d::Host &host = layer3d::Host::instance();
    int drawn = 0, failed = 0;
    bool atRest = false;
    QString whyNot, name;
    for (Panel *panel : panels) {
        if (!panel)
            continue;
        for (Layer &layer : panel->layers) {
            if (!layer.is3D())
                continue;
            QString why;
            if (host.draw(&layer, *panel, &why)) {
                ++drawn;
                atRest = atRest || panel != currentPanel();
            } else {
                ++failed;
                whyNot = why;
                name = layer.name;
            }
        }
    }
    if (drawn + failed == 0)
        return 0; // no 3D layer among them: nothing was read, OpenGL was not asked for
    host.rest(); // one model read once for however many panels show it, then let go
    if (atRest && m_layerFolder)
        m_layerFolder->sweep(); // a panel at rest: its new picture folds
    if (failed > 0)
        sayWarning(failed == 1
                       ? QStringLiteral("%1's picture could not be drawn again for the new stage: %2").arg(name, whyNot)
                       : QStringLiteral("%1 3D layers' pictures could not be drawn again for the new stage: %2")
                             .arg(failed)
                             .arg(whyNot));
    return failed;
}

int StoryboardPage::redraw3DLayers(Panel *panel)
{
    return redraw3DLayers(QVector<Panel *>{panel});
}

int StoryboardPage::redrawAll3DLayers()
{
    QVector<Panel *> all;
    for (Scene *scene : std::as_const(m_scenes))
        for (Panel *panel : scene ? scene->panels : QVector<Panel *>())
            all.append(panel);
    return redraw3DLayers(all);
}

// --- ROUND 3D (2026-12-01): the sharp picture of a layer its keys make larger, what a project's 3D
// layers need when it opens, and model files dropped on the window ---------------------------------

bool StoryboardPage::refreshModelSharp(Panel *panel)
{
    if (!panel)
        return false;
    layer3d::Host &host = layer3d::Host::instance();
    const int drawnBefore = host.sharpPicturesDrawnForTest();
    bool changed = false;
    for (Layer &layer : panel->layers)
        if (layer.is3D())
            changed = host.refreshSharp(&layer, *panel) || changed;
    if (host.sharpPicturesDrawnForTest() != drawnBefore && !m_modelLiveOpen)
        host.rest(); // a model was read and drawn for it: let go again (a drag in hand lets go itself)
    return changed;
}

bool StoryboardPage::redrawModelPicturesAtOpen(const QVector<QPair<Panel *, QString>> &missing)
{
    layer3d::Host &host = layer3d::Host::instance();
    int drawn = 0, blank = 0;
    QString drawnName, blankName, whyNot;
    bool blankNoModel = false;
    for (const auto &entry : missing) {
        Panel *panel = entry.first;
        if (!panel)
            continue;
        for (Layer &layer : panel->layers) {
            if (layer.id != entry.second || !layer.is3D())
                continue;
            QString why;
            if (host.draw(&layer, *panel, &why)) {
                ++drawn;
                drawnName = layer.name;
            } else {
                ++blank;
                blankName = layer.name;
                whyNot = why;
                blankNoModel = layerModelFileMissing(layer);
            }
        }
    }
    // The sharp pictures - never saved - of the layers whose keys make them larger.
    const int sharpBefore = host.sharpPicturesDrawnForTest();
    for (Scene *scene : std::as_const(m_scenes)) {
        for (Panel *panel : scene ? scene->panels : QVector<Panel *>()) {
            if (!panel)
                continue;
            for (Layer &layer : panel->layers)
                if (layer.is3D())
                    host.refreshSharp(&layer, *panel);
        }
    }
    const bool sharpDrawn = host.sharpPicturesDrawnForTest() != sharpBefore;
    if (drawn + blank > 0 || sharpDrawn) {
        host.rest(); // each model read once for however many layers show it, then let go
        refreshLayerCanvas();
        if (m_layerFolder)
            m_layerFolder->sweep(); // the panels at rest: their new pictures fold
        regenerateStripThumbs();
        if (m_animatic)
            m_animatic->refreshThumbnails();
    }
    if (blank > 0) {
        // Still blank: its model's file is missing too, or the model could not be drawn. Amber.
        if (blank == 1 && blankNoModel)
            sayWarning(QStringLiteral("%1's saved picture and its 3D model file were both not found: it opens blank. "
                                      "Right-click the layer and choose Locate 3D Model File...").arg(blankName));
        else if (blank == 1)
            sayWarning(QStringLiteral("%1's saved picture was not found, and it could not be drawn again from its 3D "
                                      "model: %2").arg(blankName, whyNot));
        else
            sayWarning(QStringLiteral("%1 3D layers' saved pictures were not found and could not be drawn again from "
                                      "their models: they open blank. Right-click each and choose Locate 3D Model "
                                      "File...").arg(blank));
    } else if (drawn > 0 && missingModelLayers().isEmpty()) {
        // (With another layer's model file missing, that amber note stays: it asks for something.)
        sayNote(drawn == 1
                    ? QStringLiteral("%1's saved picture was not found: it has been drawn again from its 3D model. "
                                     "Save the project to keep it").arg(drawnName)
                    : QStringLiteral("%1 3D layers' saved pictures were not found: they have been drawn again from "
                                     "their 3D models. Save the project to keep them").arg(drawn));
    }
    return drawn > 0;
}

bool StoryboardPage::isModelFile(const QString &path)
{
    return layer3d::isModelFileName(path);
}

int StoryboardPage::importDroppedModels(const QStringList &paths)
{
    QStringList models;
    for (const QString &path : paths)
        if (isModelFile(path) && QFileInfo(path).isFile())
            models << path;
    if (models.isEmpty())
        return 0;
    if (!currentPanel() || !m_canvas) {
        sayWarning(QStringLiteral("A 3D model is imported onto the panel on the canvas: open a panel, then drop it again"));
        return 0;
    }
    // Each as Import 3D Model... imports it: its own layer, its own undo step, its own note (grey when
    // it is in, amber with the reason when it is not - the last one said stays).
    int imported = 0;
    for (const QString &path : std::as_const(models))
        if (importModelFile(path))
            ++imported;
    if (models.size() > 1 && imported == models.size())
        sayNote(QStringLiteral("%1 3D models imported, each as a 3D layer").arg(imported));
    return imported;
}

// --- A 3D LAYER'S VIEW: ITS DRAGS, ITS NUMBERS, THE 3D BAR (Camera Phase 3, round 3C, 2026-12-01;
// Figma C3-2 784:757 with the user's seven answers) ---------------------------------------------
// See setModelNumber in the header. The canvas works a drag out and says where it has taken the
// model; here the picture is drawn for each move - the full one while the computer keeps up, a
// half-size one when it does not (the user's answer C, layer3d::Host::drawLive) - and the whole
// drag, or a slider's, becomes one undo step when the pen lifts. Esc puts everything back.

namespace {
// "30°", "-7.5°".
QString model3DDegrees(double degrees)
{
    double v = std::round(degrees * 10.0) / 10.0;
    if (v == 0.0)
        v = 0.0;
    return (v == std::round(v) ? QString::number(qRound(v)) : QString::number(v, 'f', 1)) + QChar(0x00B0);
}

// A number as typed into the 3D bar: "45", "45°", "-7,5", "35 mm", "120 %". False when it is none.
bool model3DNumberOf(const QString &typed, double *value)
{
    QString t = typed.trimmed();
    for (const QString &unit : {QString(QChar(0x00B0)), QStringLiteral("mm"), QStringLiteral("%"), QStringLiteral("px")})
        if (t.endsWith(unit, Qt::CaseInsensitive))
            t.chop(unit.size());
    t = t.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).replace(QChar(0x2212), QLatin1Char('-'));
    bool ok = false;
    const double v = t.toDouble(&ok);
    if (!ok || !std::isfinite(v))
        return false;
    *value = v;
    return true;
}

// THE 3D BAR'S WINDOW (the user's word after hand test 3C, 2026-12-01: "the 3D bar takes the keyboard as
// the Stage bar does"). A floating bar refuses the keyboard, and a field in one shows a click's selection
// and never gets a key: in hand test 3C a number typed into Orbit, Tilt or Roll did nothing. As the Stage
// bar, this one accepts it - when one of its FIELDS is pressed, and only then (FloatingToolWindow::
// setTakesKeyboardForFields: a press on Lens, Ground or the bar itself leaves the keyboard at the canvas).
// It keeps it only while a number is typed: Enter, Esc, and a press on a button or on the bar itself
// while it has it, all give the keyboard back to the canvas's window (createModel3DBar).
class Model3DBar : public SelModBar
{
public:
    Model3DBar(QWidget *anchor, QWidget *parent) : SelModBar(anchor, parent)
    {
        setTakesKeyboardForFields(true);
    }
    std::function<void()> onPlainPress; // a press let go on the bar itself: not on a field, not on a button

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        SelModBar::mouseReleaseEvent(event);
        if (onPlainPress)
            onPlainPress();
    }
};

// The small box under Lens or Distance: THE STANDARD SANKO SLIDER (SankoStandardSlider, the Zoom Toolbar's
// - its name and its value are on it) and the number to type, in the look of the Camera popover (#161616,
// a 1 px #2a2a2a edge, 8 px corners). Until the fix after hand test 3C it held the older SankoSlider with
// the round knob, against the user's rule that every slider is the standard one.
// THE KEYBOARD IS IN ITS FIELD FROM THE MOMENT IT OPENS (the user's word after hand test 3C: "typing 100
// and Enter gives Distance fitted" - there, Enter in an open box went to the box's frame and did nothing).
// Ctrl+Z, Ctrl+Y and Ctrl+Shift+Z close it and undo or redo, as everywhere else (the user's answer 3).
class Model3DSlideBox : public QFrame
{
public:
    Model3DSlideBox(const QString &title, int least, int most, const QString &suffix, QWidget *parent)
        : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint)
    {
        setObjectName(QStringLiteral("model3DSlideBox"));
        setStyleSheet(QStringLiteral(
            "QFrame#model3DSlideBox { background: #161616; border: 1px solid #2a2a2a; border-radius: 8px; }"));
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(12, 8, 12, 9);
        row->setSpacing(10);
        slider = new SankoStandardSlider(title, SankoStandardSlider::Kind::Value, this);
        slider->setObjectName(QStringLiteral("model3DSlider"));
        slider->setRange(least, most);
        slider->setValueSuffix(suffix);
        slider->setFixedWidth(kSliderWidth);
        row->addWidget(slider, 0, Qt::AlignVCenter);
        field = new StageField(this);
        field->setObjectName(QStringLiteral("model3DSlideField"));
        field->setFixedSize(54, 22);
        field->setAlignment(Qt::AlignCenter);
        field->setFont(cameraBarFont());
        field->setStyleSheet(QStringLiteral("QLineEdit{color:#dddddd;background:#111111;border:1px solid #2a2a2a;"
                                            "border-radius:3px;}"));
        row->addWidget(field, 0, Qt::AlignVCenter);
        connect(slider, &SankoStandardSlider::valueChanged, this, [this](int v) {
            if (!quiet && onSlide)
                onSlide(v);
        });
        // The slider is taken: the field follows it again, whatever had been typed and not entered.
        connect(slider, &SankoStandardSlider::dragStarted, this, [this] { field->setModified(false); });
        // The pen lifts from the slider: one undo step (queued: the slider's own release ends first).
        connect(slider, &SankoStandardSlider::dragFinished, this, [this] {
            QMetaObject::invokeMethod(this, [this] {
                if (onLetGo)
                    onLetGo();
            }, Qt::QueuedConnection);
        });
        field->onEnter = [this] {
            if (onTyped)
                onTyped(field->text());
        };
        field->onEscape = [this] { closeNow(); };
        field->onFocus = [this] { QTimer::singleShot(0, field, &QLineEdit::selectAll); };
        field->onUndoRedo = [this](bool redo) { leaveAndUndo(redo); };
        adjustSize();
    }
    static constexpr int kSliderWidth = 240; // wider than the toolbar's 160: Distance runs 20 to 400 %
    // The keyboard into the field, its number selected: what is typed next replaces it.
    void takeKeyboard()
    {
        field->setFocus(Qt::PopupFocusReason);
        field->selectAll();
    }
    // CLOSED BY A KEY OR BY THE PAGE, NOT BY A PRESS: Qt marks "a press to replay" whenever a popup closes
    // while its idea of the pointer is outside it, and keeps the mark until the next mouse event with a
    // popup up - so the click that closed the NEXT menu would land on the canvas under it (the (ct) check
    // failed that way in round 3C's first quick check, as it had with the ease popover in batch I-1).
    // A popup that says "no replay" as it closes leaves no such mark.
    void closeNow()
    {
        setAttribute(Qt::WA_NoMouseReplay, true);
        close();
    }
    std::function<void(int)> onSlide;        // the slider moved: show it
    std::function<void()> onLetGo;           // the pen left the slider: one undo step
    std::function<void(const QString &)> onTyped;
    std::function<void()> onClosed;
    std::function<void(bool redo)> onUndoRedo; // after the box has closed: the page's undo or redo
    SankoStandardSlider *slider = nullptr;
    StageField *field = nullptr;
    bool quiet = false; // the slider is being set to what the layer has: not a change

    // The slider and the field say what the layer has. The field keeps the keyboard all the time the box
    // is open, so "has the keyboard" cannot mean "leave it alone": only a number being typed (changed by
    // hand and not yet entered) is left as it is.
    void showValue(int value, const QString &text)
    {
        quiet = true;
        slider->setValue(value);
        quiet = false;
        if (!field->isModified() && field->text() != text) {
            field->setText(text);
            if (field->hasFocus())
                field->selectAll();
        }
    }
    // Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z: the box closes (a slide not yet kept becomes its step first, as
    // on any close), then the page undoes or redoes.
    void leaveAndUndo(bool redo)
    {
        const auto after = onUndoRedo; // the box deletes itself once closed
        closeNow();
        if (after)
            after(redo);
    }

protected:
    void keyPressEvent(QKeyEvent *event) override
    {
        // A key the field did not take (it has the keyboard; this is for a box whose field lost it).
        const Qt::KeyboardModifiers held = event->modifiers()
            & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
        if (event->key() == Qt::Key_Escape) {
            closeNow();
            return;
        }
        if (event->key() == Qt::Key_Z && held == Qt::ControlModifier) {
            leaveAndUndo(false);
            return;
        }
        if ((event->key() == Qt::Key_Y && held == Qt::ControlModifier)
            || (event->key() == Qt::Key_Z && held == (Qt::ControlModifier | Qt::ShiftModifier))) {
            leaveAndUndo(true);
            return;
        }
        QFrame::keyPressEvent(event);
    }
    void hideEvent(QHideEvent *event) override
    {
        QFrame::hideEvent(event);
        if (onClosed)
            onClosed();
    }
};
} // namespace

namespace {
// Why a 3D layer's picture was not drawn, for the status bar (amber): its model's file is not there -
// what to do about it - or the engine's own words.
QString model3DNotDrawn(const Layer &layer, const QString &why)
{
    if (!layer.model.file.isEmpty() && !QFileInfo::exists(layer.model.file))
        return QStringLiteral("%1's 3D model file was not found: it cannot be turned, moved or sized until it is "
                              "located. Right-click the layer and choose Locate 3D Model File...").arg(layer.name);
    return QStringLiteral("%1's picture could not be drawn: %2").arg(layer.name, why);
}
} // namespace

// The active layer when it is a 3D layer that may be worked on: not locked, not hidden (itself or by its
// folder) - what the canvas's Move tool asks too. Null otherwise: the 3D bar changes nothing then.
Layer *StoryboardPage::activeModelLayer() const
{
    Panel *panel = currentPanel();
    Layer *layer = panel ? panel->activeLayer() : nullptr;
    if (!layer || !layer->is3D() || layer->locked || !panel->layerEffectivelyVisible(*layer))
        return nullptr;
    return layer;
}

void StoryboardPage::reportModelEdit(const QString &what)
{
    const Panel *panel = currentPanel();
    const Layer *layer = activeModelLayer();
    if (!panel || !layer)
        return;
    const Layer::Model3D &m = layer->model;
    QString numbers = QStringLiteral("orbit %1 tilt %2 roll %3 lens %4 distance %5 x %6 y %7 scale %8 ground %9")
                          .arg(m.orbit).arg(m.tilt).arg(m.roll).arg(m.lens).arg(m.distance)
                          .arg(m.x, 0, 'f', 1).arg(m.y, 0, 'f', 1).arg(m.scale, 0, 'f', 3).arg(m.ground);
    // Round 3D: its look, its sun and its line - each only when it is not the plain one, so a Shaded
    // layer under the plain sun is reported as round 3C reported it.
    if (m.look != 0)
        numbers += QStringLiteral(" look ") + layer3d::lookName(m.look);
    if (m.sun >= 0.0)
        numbers += QStringLiteral(" sun ") + QString::number(m.sun);
    if (m.lines && m.look != 3) // round 3E: the lines over the look, and their width
        numbers += QStringLiteral(" lines");
    if (m.look == 3 || m.lines)
        numbers += QStringLiteral(" line ") + QString::number(m.line);
    emit layerMotionEdited({{QStringLiteral("what"), what},
                            {QStringLiteral("layer"), layer->name},
                            {QStringLiteral("panel"), m_currentPanel},
                            {QStringLiteral("animate"), layer->animate},
                            {QStringLiteral("model"), numbers},
                            {QStringLiteral("gizmo"), m_canvas ? m_canvas->gizmoSize() : 0}});
}

void StoryboardPage::beginModelLive()
{
    Panel *panel = currentPanel();
    Layer *layer = activeModelLayer();
    if (!panel || !layer || m_modelLiveOpen)
        return;
    if (m_canvas)
        m_canvas->commitQuickShape();
    m_modelBefore = panel->layers;
    m_modelBeforeActive = panel->activeLayerIndex;
    m_modelShown = layer->model;
    m_modelLiveOpen = true;
    m_modelLiveFailed = false;
    layer3d::Host::instance().beginLive(layer->model); // read now: reading is no part of a picture's time
}

void StoryboardPage::showModelLive(const Layer::Model3D &live, bool sight, bool sightNow)
{
    Panel *panel = currentPanel();
    Layer *layer = activeModelLayer();
    if (!panel || !layer || !m_modelLiveOpen || !m_canvas)
        return;
    layer3d::Host &host = layer3d::Host::instance();
    const Layer::Model3D was = layer->model;
    layer->model = live;
    QString why;
    if (!host.drawLive(layer, *panel, &why)) {
        layer->model = was;
        if (!m_modelLiveFailed) // said once for a drag, not for each move of the pen
            sayWarning(model3DNotDrawn(*layer, why));
        m_modelLiveFailed = true;
        return;
    }
    m_modelShown = live;
    if (sight) {
        // The ground's grid and the horizon, in the stage's pixels (the host's are the frame's).
        const layer3d::Sight seen = host.sight(live, panel->stage().frame);
        const QPointF at(panel->frameAt());
        QVector<QLineF> grid;
        grid.reserve(seen.grid.size());
        for (const QLineF &line : seen.grid)
            grid.append(line.translated(at));
        m_canvas->setModelSight(grid, seen.horizon.isNull() ? QLineF() : seen.horizon.translated(at), sightNow);
    }
    m_canvas->invalidateComposite();
    m_canvas->update();
    if (m_syncModel3DBar)
        m_syncModel3DBar();
}

void StoryboardPage::endModelLive(const Layer::Model3D &start, const Layer::Model3D &made, const QString &undoText,
                                  bool cancelled)
{
    Panel *panel = currentPanel();
    if (!m_modelLiveOpen)
        return;
    m_modelLiveOpen = false;
    layer3d::Host &host = layer3d::Host::instance();
    Layer *layer = activeModelLayer();
    bool keep = panel && layer && !cancelled && made != start && !m_modelLiveFailed;
    if (keep) {
        // The full picture of what was made - when the last one shown was a half-size one, or of
        // an earlier move of the pen.
        layer->model = made;
        QString why;
        if ((host.liveHalf() || m_modelShown != made) && !host.draw(layer, *panel, &why)) {
            sayWarning(model3DNotDrawn(*layer, why));
            keep = false;
        }
    }
    if (panel && !keep && !m_modelBefore.isEmpty()) {
        // Put back: the layers as they were before the pen went down, their pictures too.
        panel->layers = m_modelBefore;
        panel->activeLayerIndex = m_modelBeforeActive;
    } else if (keep) {
        pushLayerCommand(panel, m_modelBefore, m_modelBeforeActive, undoText);
        reportModelEdit(undoText);
    }
    host.rest(); // the model and the drawing surfaces are let go: the layer keeps its picture
    m_modelBefore.clear();
    m_modelLiveFailed = false;
    if (m_canvas)
        m_canvas->setModelSight({}, QLineF());
    refreshLayerCanvas();
    if (keep && m_animatic)
        m_animatic->refreshThumbnails();
    if (m_syncModel3DBar)
        m_syncModel3DBar();
    if (m_canvas)
        m_canvas->refreshNoteBar();
}

bool StoryboardPage::applyModel(const Layer::Model3D &model, const QString &undoText)
{
    Panel *panel = currentPanel();
    const Layer *now = activeModelLayer();
    if (!panel || !now || !m_undoStack || m_modelLiveOpen || model == now->model)
        return false;
    if (m_canvas)
        m_canvas->commitQuickShape();
    layer3d::Host &host = layer3d::Host::instance();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    // THE LAYER IS ASKED FOR AGAIN, AFTER THE COPY: a pointer taken before it points into the list the
    // copy still shares, and writing through it would change "before" as well - the undo step would
    // then put back what it had just made (the (l3c-l) and (l3c-m) checks' red run, 2026-12-01).
    Layer *layer = activeModelLayer();
    if (!layer)
        return false;
    const Layer::Model3D was = layer->model;
    layer->model = model;
    QString why;
    if (!host.draw(layer, *panel, &why)) {
        layer->model = was;
        host.rest();
        sayWarning(model3DNotDrawn(*layer, why));
        return false;
    }
    host.rest();
    pushLayerCommand(panel, before, beforeActive, undoText);
    reportModelEdit(undoText);
    refreshLayerCanvas();
    if (m_animatic)
        m_animatic->refreshThumbnails();
    if (m_syncModel3DBar)
        m_syncModel3DBar();
    if (m_canvas)
        m_canvas->refreshNoteBar();
    return true;
}

double StoryboardPage::modelDistancePercent(const Layer::Model3D &model) const
{
    if (model.distance <= 0.0)
        return 100.0; // fitted
    const Panel *panel = currentPanel();
    const double fitted = panel ? layer3d::Host::instance().fittedDistance(model, panel->stage().frame) : 0.0;
    return fitted > 0.0 ? model.distance / fitted * 100.0 : 100.0;
}

Layer::Model3D StoryboardPage::modelWith(Layer::Model3D model, ModelNumber which, double value) const
{
    auto tenth = [](double v) { return std::round(v * 10.0) / 10.0; };
    switch (which) {
    case ModelNumber::Orbit:
        model.orbit = layer3d::wrappedAngle(tenth(value));
        break;
    case ModelNumber::Tilt:
        model.tilt = layer3d::boundedTilt(tenth(value));
        break;
    case ModelNumber::Roll:
        model.roll = layer3d::wrappedAngle(tenth(value));
        break;
    case ModelNumber::Lens: {
        // THE EYE MOVES WITH THE LENS (the user's answer after hand test 3C, 2026-12-01): "Distance keeps
        // its per cent when the lens changes: the eye moves, so the model stays about its size and the
        // lens changes the look, as a real lens swap does". A fitted distance (0) follows the lens by
        // itself; a set one is kept at its share of "fitted". Until then the eye stayed where it was,
        // and Distance read 643 %, then 791 %, as the lens went from 135 to 40 to 32 mm.
        const Panel *panel = currentPanel();
        layer3d::Host &host = layer3d::Host::instance();
        const double fittedWas = model.distance > 0.0 && panel ? host.fittedDistance(model, panel->stage().frame) : 0.0;
        const double share = fittedWas > 0.0 ? model.distance / fittedWas : 0.0;
        model.lens = qBound(layer3d::kLensLeast, tenth(value), layer3d::kLensMost);
        if (share > 0.0) {
            const double fittedNow = host.fittedDistance(model, panel->stage().frame);
            if (fittedNow > 0.0)
                model.distance = fittedNow * share;
        }
        break;
    }
    case ModelNumber::Distance: {
        // Per cent of the fitted distance; 100 is "fitted" itself, which follows the lens.
        const double percent = qBound(5.0, std::round(value), 2000.0);
        const Panel *panel = currentPanel();
        const double fitted = panel ? layer3d::Host::instance().fittedDistance(model, panel->stage().frame) : 0.0;
        model.distance = qAbs(percent - 100.0) < 0.5 || fitted <= 0.0 ? 0.0 : fitted * percent / 100.0;
        break;
    }
    case ModelNumber::Sun: {
        // Whole degrees round the model, 0 up to 359 (360 is 0 again; -90 is 270).
        double degrees = std::fmod(std::round(value), 360.0);
        if (degrees < 0.0)
            degrees += 360.0;
        // The plain sun stays the plain sun when the number entered is the one it is shown as (318):
        // looking into the box and pressing Enter changes nothing.
        if (model.sun < 0.0 && degrees == layer3d::sunShown(model))
            break;
        model.sun = degrees == 0.0 ? 0.0 : degrees; // never "-0"
        break;
    }
    case ModelNumber::Line:
        model.line = qBound(layer3d::kLineLeast, tenth(value), layer3d::kLineMost);
        break;
    }
    return model;
}

double StoryboardPage::modelNumber(ModelNumber which) const
{
    const Layer *layer = activeModelLayer();
    if (!layer)
        return 0.0;
    switch (which) {
    case ModelNumber::Orbit:
        return layer->model.orbit;
    case ModelNumber::Tilt:
        return layer->model.tilt;
    case ModelNumber::Roll:
        return layer->model.roll;
    case ModelNumber::Lens:
        return layer->model.lens;
    case ModelNumber::Distance:
        return modelDistancePercent(layer->model);
    case ModelNumber::Sun:
        return layer3d::sunShown(layer->model);
    case ModelNumber::Line:
        return layer->model.line;
    }
    return 0.0;
}

namespace {
// The undo step a 3D number's change is.
QString model3DStepText(StoryboardPage::ModelNumber which)
{
    static const char *const texts[] = {"Turn 3D Model", "Turn 3D Model", "Turn 3D Model", "3D Model Lens",
                                        "3D Model Distance", "3D Model Sun", "3D Model Line"};
    return QLatin1String(texts[qBound(0, int(which), 6)]);
}
} // namespace

bool StoryboardPage::setModelNumber(ModelNumber which, double value)
{
    const Layer *layer = activeModelLayer();
    if (!layer || !std::isfinite(value))
        return false;
    const bool done = applyModel(modelWith(layer->model, which, value), model3DStepText(which));
    layer3d::Host::instance().rest(); // the fitted distance may have read the model
    return done;
}

int StoryboardPage::modelLook() const
{
    const Layer *layer = activeModelLayer();
    return layer ? qBound(0, layer->model.look, layer3d::kLooks - 1) : 0;
}

bool StoryboardPage::setModelLook(int look)
{
    const Layer *layer = activeModelLayer();
    if (!layer || look < 0 || look >= layer3d::kLooks)
        return false;
    const QString name = layer->name;
    if (layer->model.look == look) {
        sayNote(QStringLiteral("%1 is in the %2 look already").arg(name, layer3d::lookName(look)));
        return false;
    }
    Layer::Model3D model = layer->model;
    model.look = look;
    if (!applyModel(model, QStringLiteral("3D Model Look")))
        return false;
    static const char *const what[] = {
        "its colours, lit by the sun", "all grey, lit by the sun", "its colours with no light", "black lines on white"};
    sayNote(QStringLiteral("%1 is in the %2 look: %3").arg(name, layer3d::lookName(look), QLatin1String(what[look])));
    return true;
}

bool StoryboardPage::setModelLines(bool on)
{
    const Layer *layer = activeModelLayer();
    if (!layer)
        return false;
    const QString name = layer->name;
    const int look = qBound(0, layer->model.look, layer3d::kLooks - 1);
    if (look == 3) { // (the switch is greyed there: this is for a key or a check)
        sayNote(QStringLiteral("%1 is in the Outline look, which is its lines").arg(name));
        return false;
    }
    if (layer->model.lines == on)
        return false;
    Layer::Model3D model = layer->model;
    model.lines = on;
    if (!applyModel(model, QStringLiteral("3D Model Lines")))
        return false;
    sayNote(on ? QStringLiteral("%1's lines are drawn over its %2 look").arg(name, layer3d::lookName(look))
               : QStringLiteral("%1's lines are off").arg(name));
    return true;
}

// ---- ROUND PG: A ROOM'S PERSPECTIVE GUIDES (2026-12-02; Figma PG-1 798:757 with the user's nine answers) -------
// The guides themselves are the canvas's (DrawingCanvas::roomGuides); here are the switch and the copy.

bool StoryboardPage::setModelGuides(bool on)
{
    Panel *panel = currentPanel();
    const Layer *now = activeModelLayer();
    if (!panel || !now || !m_undoStack || !m_canvas || m_modelLiveOpen)
        return false;
    const int index = panel->activeLayerIndex;
    const QString name = now->name;
    // On: this layer's alone - another's on this panel go off (answer 9: one at a time, the last switched on
    // wins). Off: this layer's.
    QVector<bool> wanted;
    bool change = false;
    for (int i = 0; i < panel->layers.size(); ++i) {
        const Layer &l = panel->layers.at(i);
        const bool want = l.is3D() && (i == index ? on : (!on && l.model.guides));
        wanted.append(want);
        change = change || (l.is3D() && want != l.model.guides);
    }
    QString other; // whose guides these replace
    if (const int was = DrawingCanvas::guidesLayerIndex(*panel); on && was >= 0 && was != index)
        other = panel->layers.at(was).name;
    PerspectiveTool *persp = m_canvas->perspective();
    // Switching them on shows them: Show Guides is turned on with it, in the same step (PG-1 section 2).
    const bool showToo = on && !persp->guidesVisible();
    if (!change && !showToo)
        return false;
    m_canvas->commitQuickShape();
    m_undoStack->beginMacro(QStringLiteral("3D Model Guides"));
    if (change) {
        const QVector<Layer> before = panel->layers;
        const int beforeActive = panel->activeLayerIndex;
        // Written through the list itself, after the copy (it parts from "before" here: the 3C undo slip).
        for (int i = 0; i < panel->layers.size(); ++i)
            if (panel->layers.at(i).is3D() && panel->layers.at(i).model.guides != wanted.at(i))
                panel->layers[i].model.guides = wanted.at(i);
        pushLayerCommand(panel, before, beforeActive, QStringLiteral("3D Model Guides"));
    }
    if (showToo) {
        m_canvas->beginPerspectiveEdit();
        persp->setGuidesVisible(true);
        m_canvas->endPerspectiveEdit(QStringLiteral("Show Guides"));
    }
    m_undoStack->endMacro();
    m_canvas->syncRoomGuides();
    m_canvas->update();
    if (m_syncPerspective)
        m_syncPerspective();
    if (m_syncModel3DBar)
        m_syncModel3DBar();
    m_canvas->refreshNoteBar();
    if (on) {
        QString note = QStringLiteral("Perspective guides from %1: %2. They follow its angle")
                           .arg(name, DrawingCanvas::roomGuidesWords(m_canvas->roomGuides()));
        if (!other.isEmpty())
            note += QStringLiteral(" (%1's are off)").arg(other);
        sayNote(note);
    } else {
        sayNote(QStringLiteral("%1's perspective guides are off: the project's own guides are shown").arg(name));
    }
    return true;
}

QString StoryboardPage::copyGuidesRefusal(int index) const
{
    const Panel *panel = currentPanel();
    if (!panel || !m_canvas || index < 0 || index >= panel->layers.size() || !panel->layers.at(index).is3D())
        return QStringLiteral("Not a 3D layer");
    const Layer &layer = panel->layers.at(index);
    if (layer.locked)
        return QStringLiteral("%1 is locked").arg(layer.name);
    if (m_canvas->roomGuidesOf(index).horizon.isNull())
        return QStringLiteral("%1 is seen from straight above or below: it has no horizon").arg(layer.name);
    return QString();
}

bool StoryboardPage::copyRoomGuides(int index)
{
    const QString why = copyGuidesRefusal(index);
    if (!why.isEmpty()) { // (the entry is greyed then: this is for a check)
        sayWarning(why);
        return false;
    }
    Panel *panel = currentPanel();
    if (!panel || !m_undoStack)
        return false;
    m_canvas->commitQuickShape();
    const QString name = panel->layers.at(index).name;
    const bool linked = panel->layers.at(index).model.guides;
    // ASKED FIRST WHEN THERE ARE HAND-PLACED ONES (the user's decision 2, changed after hand test PG,
    // 2026-12-03): they are one set for every panel without a room's guides, so replacing them is asked in
    // SankoTV's question box, as Delete Panel asks. With none placed it copies at once, as before. Either
    // way Ctrl+Z undoes it.
    if (const int placed = m_canvas->perspective()->count(); placed > 0) {
        const auto answer = QMessageBox::question(
            this, QStringLiteral("Replace the vanishing points?"),
            QStringLiteral("Replace the %1 placed by hand with %2's guides? They are shared by every panel "
                           "without a room's guides. (Undo restores them.)")
                .arg(placed == 1 ? QStringLiteral("vanishing point") : QStringLiteral("%1 vanishing points").arg(placed),
                     name),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer != QMessageBox::Yes)
            return false;
    }
    // ONE STEP: the project's own vanishing points become the room's as shown, and - when this layer's guides
    // were the ones shown - its Guides switch goes off, so the copies are what is seen and moved by hand.
    m_undoStack->beginMacro(QStringLiteral("Copy as Ordinary Guides"));
    int had = 0;
    const QString words = m_canvas->copyRoomAsOrdinary(index, &had);
    if (linked && !words.isEmpty()) {
        const QVector<Layer> before = panel->layers;
        const int beforeActive = panel->activeLayerIndex;
        panel->layers[index].model.guides = false;
        pushLayerCommand(panel, before, beforeActive, QStringLiteral("3D Model Guides"));
    }
    m_undoStack->endMacro();
    if (words.isEmpty())
        return false;
    m_canvas->syncRoomGuides();
    m_canvas->update();
    if (m_syncPerspective)
        m_syncPerspective();
    if (m_syncModel3DBar)
        m_syncModel3DBar();
    m_canvas->refreshNoteBar();
    QString note = QStringLiteral("%1's guides are the project's own now: %2").arg(name, words);
    if (had > 0)
        note += QStringLiteral(", replacing the %1 placed by hand").arg(had);
    note += linked ? QStringLiteral(". Its Guides switch is off; move them with the Perspective tool")
                   : QStringLiteral(". Move them with the Perspective tool");
    sayNote(note);
    return true;
}

// ---- ROUND 3E: EACH PANEL ITS OWN ANGLE, AND THE 3D LAYER'S MENU (2026-12-01; Figma C3-1 770:757 sections 2
// and 6; the user's word after hand test 3D) ------------------------------------------------------------------

namespace {
// The film's panel just before `panel` - the scene's previous one, or the last of the scene before - or none.
const Panel *panelBeforeIn(const QVector<Scene *> &scenes, const Panel *panel)
{
    const Panel *before = nullptr;
    for (const Scene *scene : scenes)
        for (const Panel *p : scene ? scene->panels : QVector<Panel *>()) {
            if (p == panel)
                return before;
            before = p;
        }
    return nullptr;
}

// The 3D layer of `before` whose angle "Same Angle as Previous Panel" takes for `layer`: one showing the same
// model's file - of several, the one of the same name, else the lowest.
const Layer *sameAngleSourceIn(const Panel &before, const Layer &layer)
{
    const Layer *found = nullptr;
    for (const Layer &other : before.layers) {
        if (!other.is3D() || !sameModelFile(other.model.file, layer.model.file))
            continue;
        if (other.name == layer.name)
            return &other;
        if (!found)
            found = &other;
    }
    return found;
}
} // namespace

QString StoryboardPage::sameAngleRefusal(int index) const
{
    const Panel *panel = currentPanel();
    if (!panel || index < 0 || index >= panel->layers.size() || !panel->layers.at(index).is3D())
        return QStringLiteral("Not a 3D layer");
    const Layer &layer = panel->layers.at(index);
    if (layer.locked)
        return QStringLiteral("%1 is locked").arg(layer.name);
    if (!panel->layerEffectivelyVisible(layer))
        return QStringLiteral("%1 is hidden").arg(layer.name);
    const Panel *before = panelBeforeIn(m_scenes, panel);
    if (!before)
        return QStringLiteral("This is the film's first panel: none comes before it");
    if (!sameAngleSourceIn(*before, layer))
        return QStringLiteral("The panel before has no 3D layer of %1's model").arg(layer.name);
    return QString();
}

bool StoryboardPage::sameAngleAsPrevious(int index)
{
    const QString why = sameAngleRefusal(index);
    if (!why.isEmpty()) {
        sayWarning(QStringLiteral("Same Angle as Previous Panel: ") + why);
        return false;
    }
    Panel *panel = currentPanel();
    const Layer *source = sameAngleSourceIn(*panelBeforeIn(m_scenes, panel), panel->layers.at(index));
    // THE ANGLE: where it is seen from - orbit, tilt, roll - and the eye's lens and distance. Its place and
    // size in the picture, its ground and its look are this panel's own and stay.
    Layer::Model3D model = panel->layers.at(index).model;
    model.orbit = source->model.orbit;
    model.tilt = source->model.tilt;
    model.roll = source->model.roll;
    model.lens = source->model.lens;
    model.distance = source->model.distance;
    const QString name = panel->layers.at(index).name;
    if (model == panel->layers.at(index).model) {
        sayNote(QStringLiteral("%1 has the panel before's angle already").arg(name));
        return false;
    }
    if (panel->activeLayerIndex != index)
        setActiveLayer(index);
    if (!applyModel(model, QStringLiteral("Same Angle as Previous Panel")))
        return false;
    sayNote(QStringLiteral("%1 has the panel before's angle: orbit %2, tilt %3, roll %4, lens %5 mm")
                .arg(name, model3DDegrees(model.orbit), model3DDegrees(model.tilt), model3DDegrees(model.roll))
                .arg(qRound(model.lens)));
    return true;
}

void StoryboardPage::replaceModel(int index)
{
    const Panel *panel = currentPanel();
    if (!panel || index < 0 || index >= panel->layers.size() || !panel->layers.at(index).is3D())
        return;
    if (m_animatic)
        m_animatic->stopForEdit(); // a dialog is about to open over the film: it pauses (Playback Mode kept, round PM-b)
    const QString path = m_modelPickerForTest
        ? m_modelPickerForTest()
        : QFileDialog::getOpenFileName(this, QStringLiteral("Replace Model"), QString(), modelFileFilter());
    if (path.isEmpty())
        return; // cancelled: nothing changes, nothing joins the history
    replaceModelFile(index, path);
}

bool StoryboardPage::replaceModelFile(int index, const QString &path)
{
    Panel *panel = currentPanel();
    if (!panel || !m_canvas || !m_undoStack || index < 0 || index >= panel->layers.size()
        || !panel->layers.at(index).is3D())
        return false;
    const Layer now = panel->layers.at(index); // a copy: nothing here writes into the panel before the step
    if (now.locked) {
        sayWarning(QStringLiteral("Replace Model: %1 is locked").arg(now.name));
        return false;
    }
    const QString file = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    if (sameModelFile(file, now.model.file)) {
        sayNote(QStringLiteral("%1 shows %2 already: nothing was replaced").arg(now.name, QFileInfo(path).fileName()));
        return false;
    }
    layer3d::Host &host = layer3d::Host::instance();
    const layer3d::ModelFacts facts = host.read(file);
    if (!facts.ok) {
        sayWarning(facts.error.isEmpty()
                       ? QStringLiteral("%1 could not be read as a 3D model: nothing was replaced").arg(QFileInfo(path).fileName())
                       : facts.error);
        host.rest();
        return false;
    }
    if (m_animatic)
        m_animatic->stopForEdit(); // Playback Mode kept (round PM-b)
    m_canvas->commitQuickShape();
    // THE MODEL IT WILL SHOW: the new file seen from the same angle, at the same place and size, in the same
    // look. The distance, when one was set, keeps its share of "fitted" (what the bar shows, as the Lens keeps
    // it): a number in the old model's own units means nothing to another. The ground is the new model's own.
    Layer made = now;
    made.model.file = file;
    made.model.ground = 0.0;
    if (now.model.distance > 0.0) {
        const QSize frame = panel->stage().frame;
        const double fittedWas = host.fittedDistance(now.model, frame);
        const double fittedNow = host.fittedDistance(made.model, frame);
        made.model.distance = fittedWas > 0.0 && fittedNow > 0.0 ? fittedNow * (now.model.distance / fittedWas) : 0.0;
    }
    QString why;
    if (!host.draw(&made, *panel, &why)) {
        sayWarning(QStringLiteral("%1 was not put in %2: %3").arg(QFileInfo(path).fileName(), now.name, why));
        host.rest();
        return false;
    }
    // INTO THE PROJECT, as Import 3D Model... copies a model in.
    QStringList leftOutside;
    const QString projectFile = m_animatic ? m_animatic->projectFile() : QString();
    if (!projectFile.isEmpty()) {
        ProjectMedia::Adoption copy;
        {
            MediaCopyProgress progress(
                this, QStringLiteral("Copying %1 into the project...").arg(QFileInfo(path).fileName()));
            copy = ProjectMedia::adoptModel(file, facts.files, projectFile, progress.callback(), &leftOutside);
        }
        if (!copy.ok()) {
            if (copy.outcome == ProjectMedia::Adoption::Failed)
                QMessageBox::warning(this, QStringLiteral("Replace Model"),
                                     QStringLiteral("The 3D model was NOT copied into the project, and nothing has "
                                                    "been replaced.\n\n%1\n\n%2")
                                         .arg(copy.failedFile, copy.reason));
            host.rest();
            return false;
        }
        host.knownAlsoAt(file, copy.file);
        made.model.file = copy.file;
        // The very model the layer shows, picked from where it was imported from: its project copy is reused.
        if (sameModelFile(made.model.file, now.model.file)) {
            sayNote(QStringLiteral("%1 shows %2 already: nothing was replaced").arg(now.name, QFileInfo(path).fileName()));
            host.rest();
            return false;
        }
    }
    // Its name: the new file's, when it had its old file's own name; one the artist gave it stays.
    if (!facts.name.isEmpty() && now.name == QFileInfo(now.model.file).completeBaseName())
        made.name = facts.name;
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    panel->layers[index] = made;
    pushLayerCommand(panel, before, beforeActive, QStringLiteral("Replace 3D Model"));
    refreshLayerCanvas();
    rebuildLayerPanel();
    refreshLayerMotionUi();
    if (m_animatic)
        m_animatic->refreshThumbnails();
    if (m_syncModel3DBar)
        m_syncModel3DBar();
    host.rest();
    QString note = QStringLiteral("%1 shows %2 now: its angle, place, size and look are kept")
                       .arg(now.name, QFileInfo(path).fileName());
    if (leftOutside.size() == 1)
        note += QStringLiteral("; 1 of its files lies outside its folder and stays where it is");
    else if (leftOutside.size() > 1)
        note += QStringLiteral("; %1 of its files lie outside its folder and stay where they are").arg(leftOutside.size());
    sayNote(note);
    return true;
}

bool StoryboardPage::makeIntoDrawing(int index)
{
    Panel *panel = currentPanel();
    if (!panel || !m_undoStack || index < 0 || index >= panel->layers.size() || !panel->layers.at(index).is3D())
        return false;
    const QString name = panel->layers.at(index).name;
    if (panel->layers.at(index).locked) {
        sayWarning(QStringLiteral("Make into Drawing: %1 is locked").arg(name));
        return false;
    }
    if (m_canvas)
        m_canvas->commitQuickShape();
    // ITS PICTURE AS IT IS, an ordinary drawing layer: its pixels are its model's picture already - only what
    // it is changes. Its name, opacity, depth, folder and keys stay. (Its model's file stays in the project's
    // folder, as an imported model left unused does.)
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    Layer &layer = panel->layers[index]; // after the copy: writing here leaves `before` as it was
    layer.type = QStringLiteral("raster");
    layer.model = Layer::Model3D();
    layer.modelSharp = QImage();
    layer.modelSharpBy = 1.0;
    pushLayerCommand(panel, before, beforeActive, QStringLiteral("Make into Drawing"));
    refreshLayerCanvas();
    rebuildLayerPanel();
    refreshLayerMotionUi();
    refreshMoveBar();
    if (m_animatic)
        m_animatic->refreshThumbnails();
    if (m_canvas)
        m_canvas->refreshNoteBar();
    sayNote(QStringLiteral("%1 is a drawing layer now: its picture as it was, to paint on").arg(name));
    return true;
}

QStringList StoryboardPage::carry3DLayers(const Panel *from, Panel *to)
{
    QStringList names;
    if (!from || !to)
        return names;
    QVector<Layer> set;
    for (const Layer &layer : from->layers) {
        // EVERY 3D LAYER, THE HIDDEN ONES TOO (the user's change a, 2026-12-02: "Add Panel brings ALL the 3D
        // layers of the panel before, hidden ones too, each keeping its visibility (its eye) as it was").
        if (!layer.is3D())
            continue;
        Layer copy = layer; // its pixels shared until one is painted (QImage), as clonePanel's
        copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        copy.parallax = from->effectiveParallax(layer); // out of any folder: its depth as it was shown
        copy.groupId.clear();
        // Its eye as it was. Out of its folder, it comes hidden when its folder hid it: shown on the new panel
        // only if it was shown on the panel before.
        copy.visible = from->layerEffectivelyVisible(layer);
        copy.animate = false; // the angle comes, not the move: a new panel starts still
        copy.keys.clear();
        copy.pivot = QPointF();
        copy.posingPivot = QPointF(); // (round GA-b: no keys, no cross)
        copy.posingPivotSet = false;
        copy.modelSharp = QImage();
        copy.modelSharpBy = 1.0;
        set.append(copy);
        names << (copy.visible ? copy.name : QStringLiteral("%1 (hidden)").arg(copy.name));
    }
    if (set.isEmpty())
        return names;
    // ON ANOTHER STAGE (the panel before has its own margin): drawn again for this one, as Duplicate to
    // Another Panel does. When it cannot be (its model's file missing), it keeps the picture it had.
    const bool otherStage = to->canvasSize() != from->canvasSize() || to->frameAt() != from->frameAt();
    if (otherStage) {
        for (Layer &copy : set)
            layer3d::Host::instance().draw(&copy, *to);
        layer3d::Host::instance().rest();
    }
    // Over its paper, under its first drawing layer, in the order they had.
    int at = 0;
    while (at < to->layers.size() && to->layers.at(at).type == QLatin1String("background"))
        ++at;
    for (int i = 0; i < set.size(); ++i)
        to->layers.insert(at + i, set.at(i));
    if (to->activeLayerIndex >= at)
        to->activeLayerIndex += int(set.size());
    return names;
}

bool StoryboardPage::groundModel()
{
    Layer *layer = activeModelLayer();
    if (!layer)
        return false;
    layer3d::Host &host = layer3d::Host::instance();
    layer3d::ModelFacts facts = host.known(layer->model.file);
    if (!facts.ok)
        facts = host.read(layer->model.file);
    host.rest();
    if (!facts.ok) {
        sayWarning(facts.error.isEmpty() ? QStringLiteral("%1's model file could not be read").arg(layer->name) : facts.error);
        return false;
    }
    const QString name = layer->name;
    if (qAbs(layer->model.ground - double(facts.lowest)) < 1e-9) {
        sayNote(QStringLiteral("%1 already stands on the ground").arg(name));
        return false;
    }
    Layer::Model3D model = layer->model;
    model.ground = double(facts.lowest);
    if (!applyModel(model, QStringLiteral("Ground 3D Model")))
        return false;
    sayNote(QStringLiteral("%1 stands on the ground: the grid lies under its lowest point").arg(name));
    return true;
}

bool StoryboardPage::resetModelView()
{
    Layer *layer = activeModelLayer();
    if (!layer)
        return false;
    const QString name = layer->name;
    Layer::Model3D model; // the view, the place and the size it was imported with
    model.file = layer->model.file;
    model.ground = layer->model.ground; // its ground is not its view
    model.look = layer->model.look;     // nor are its look, its sun and its line (round 3D)
    model.sun = layer->model.sun;
    model.line = layer->model.line;
    model.lines = layer->model.lines;   // ...and its Lines switch (round 3E)
    if (model == layer->model) {
        sayNote(QStringLiteral("%1 is as it was imported: seen from the front, fitted, 35 mm").arg(name));
        return false;
    }
    if (!applyModel(model, QStringLiteral("Reset 3D View")))
        return false;
    sayNote(QStringLiteral("%1 is seen from the front again, fitted, 35 mm").arg(name));
    return true;
}

bool StoryboardPage::gizmoResizeKey()
{
    if (!m_canvas || (m_animatic && m_animatic->previewVisible()))
        return false;
    return m_canvas->toggleGizmoResize();
}

bool StoryboardPage::gizmoSizeKey(int direction)
{
    if (!m_canvas || (m_animatic && m_animatic->previewVisible()))
        return false;
    return m_canvas->stepGizmoSize(direction);
}

QString StoryboardPage::model3DTextForTest(ModelNumber which) const
{
    return m_model3DText ? m_model3DText(which) : QString();
}

// `then`, once the canvas's window is the active one - at once when it is; when a floating bar has the
// keyboard (a number being typed into the 3D bar), the keyboard is given back first and `then` waits for
// Qt to have heard of it, looked at again every 10 ms as FloatingToolWindow::handBackActivation does
// (and done anyway after a second: a box that opens late is better than one that never opens).
void StoryboardPage::afterKeyboardBack(const std::function<void()> &then, int tries)
{
    QWidget *win = m_canvas ? m_canvas->window() : nullptr;
    if (!win || QApplication::activeWindow() == win || tries > 100) {
        then();
        return;
    }
    if (tries == 0) {
        win->activateWindow();
        m_canvas->setFocus();
    }
    QTimer::singleShot(tries == 0 ? 0 : 10, this, [this, then, tries] { afterKeyboardBack(then, tries + 1); });
}

// Round 3D wrote this for the 3D bar's boxes and its Look menu; the UI tidy-up round (2026-12-03) gives it
// to the Camera bar's Ease menu and the Stage bar's Presets menu too, which opened under their buttons -
// over the timeline when the bar stands just above it.
QPoint StoryboardPage::aboveBar(const QWidget *bar, const QWidget *anchor, const QSize &size) const
{
    const QRect barRect(bar->mapToGlobal(QPoint(0, 0)), bar->size());
    const QPoint anchorAt = anchor->mapToGlobal(QPoint(0, 0));
    const QScreen *screen = QGuiApplication::screenAt(anchor->mapToGlobal(anchor->rect().center()));
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    const QRect area = screen ? screen->availableGeometry() : barRect.adjusted(-4000, -4000, 4000, 4000);
    const QRect timeline = m_animatic && m_animatic->isVisible()
        ? QRect(m_animatic->mapToGlobal(QPoint(0, 0)), m_animatic->size())
        : QRect();
    return sankopop::fromBar(barRect, anchorAt.x(), size, area, timeline).at;
}

bool StoryboardPage::typeModelNumberForTest(ModelNumber which, const QString &text)
{
    return m_typeModelNumber && m_typeModelNumber(which, text);
}

bool StoryboardPage::slideModelNumberForTest(ModelNumber which, int value, bool letGo)
{
    return m_slideModelNumber && m_slideModelNumber(which, value, letGo);
}

void StoryboardPage::createModel3DBar()
{
    auto *bar = new Model3DBar(m_canvas, this); // it takes the keyboard, as the Stage bar does
    bar->setObjectName(QStringLiteral("model3DBar"));
    m_model3DBar = bar;
    auto *row = new QHBoxLayout(bar);
    row->setContentsMargins(14, 11, 14, 11);
    row->setSpacing(8);
    auto label = [bar](const QString &text) {
        auto *l = new QLabel(text, bar);
        l->setFont(cameraBarFont());
        l->setStyleSheet(QStringLiteral("color:#cccccc;background:transparent;"));
        return l;
    };
    auto divider = [bar, row] {
        auto *d = new QFrame(bar);
        d->setFixedSize(1, 24);
        d->setStyleSheet(QStringLiteral("background:#4d4d4d;border:none;"));
        row->addWidget(d, 0, Qt::AlignVCenter);
    };
    const QString fieldStyle = QStringLiteral("QLineEdit{color:#dddddd;background:#111111;border:1px solid #2a2a2a;"
                                              "border-radius:3px;}");
    // ORBIT, TILT, ROLL: each with its ring's colour, its number to type. A tip is the name alone (the
    // user's rule: "the name and its key only, one line"; until the fix after hand test 3C each also
    // said what it does and its range).
    const struct
    {
        ModelNumber which;
        const char *name, *colour, *object;
    } angles[] = {
        {ModelNumber::Orbit, "Orbit", "#5fcf6f", "model3DOrbit"},
        {ModelNumber::Tilt, "Tilt", "#ef5350", "model3DTilt"},
        {ModelNumber::Roll, "Roll", "#4aa3ff", "model3DRoll"},
    };
    auto fields = std::make_shared<QHash<int, StageField *>>();
    // The keyboard goes back to the main window, and with it every key (as the Stage bar's fields do):
    // after Enter, after Esc, and after a press on a button or on the bar itself - the bar's window
    // takes the keyboard when it is pressed, and only a number being typed is to keep it.
    auto backToCanvas = [this] {
        if (m_canvas) {
            m_canvas->window()->activateWindow();
            m_canvas->setFocus();
        }
    };
    bar->onPlainPress = backToCanvas;
    for (const auto &a : angles) {
        auto *dot = new QFrame(bar);
        dot->setFixedSize(8, 8);
        dot->setStyleSheet(QStringLiteral("background:%1;border:none;border-radius:4px;").arg(QLatin1String(a.colour)));
        row->addWidget(dot, 0, Qt::AlignVCenter);
        row->addWidget(label(QLatin1String(a.name)), 0, Qt::AlignVCenter);
        auto *field = new StageField(bar);
        field->setObjectName(QLatin1String(a.object));
        field->setFixedSize(54, 22);
        field->setAlignment(Qt::AlignCenter);
        field->setFont(cameraBarFont());
        field->setStyleSheet(fieldStyle);
        field->setToolTip(QLatin1String(a.name));
        row->addWidget(field, 0, Qt::AlignVCenter);
        fields->insert(int(a.which), field);
        const ModelNumber which = a.which;
        // Its number selected once it has the keyboard - and ONLY while it still has it: the bar's window,
        // made active by a press on ANOTHER field, first gives the keyboard to the field that had it
        // last; a select-all queued for that one ran after the press had moved the keyboard on, and its
        // number stayed lit for good (seen in the retest of hand test 3C, 2026-12-01: fixed in round 3D).
        field->onFocus = [field] {
            QTimer::singleShot(0, field, [field] {
                if (field->hasFocus())
                    field->selectAll();
            });
        };
        field->selectsOnPress = true; // the first press on the bar too: see StageField
        // Ctrl+Z / Ctrl+Y / Ctrl+Shift+Z while a number is typed: what was typed is dropped, the
        // keyboard goes back, and the page undoes or redoes - as everywhere else.
        field->onUndoRedo = [this, field, which, backToCanvas](bool redo) {
            field->setText(model3DDegrees(modelNumber(which)));
            backToCanvas();
            if (redo)
                editRedo();
            else
                editUndo();
            field->setText(model3DDegrees(modelNumber(which)));
        };
        field->onEnter = [this, field, which, backToCanvas] {
            double value = 0.0;
            if (model3DNumberOf(field->text(), &value))
                setModelNumber(which, value);
            else
                sayWarning(QStringLiteral("\"%1\" is not a number of degrees").arg(field->text().trimmed()));
            field->setText(model3DDegrees(modelNumber(which)));
            backToCanvas();
        };
        field->onEscape = [this, field, which, backToCanvas] {
            field->setText(model3DDegrees(modelNumber(which)));
            backToCanvas();
        };
        connect(field, &QLineEdit::editingFinished, this, [this, field, which] {
            // Left by a click elsewhere: what was typed is not kept (Enter keeps it).
            if (!field->hasFocus())
                field->setText(model3DDegrees(modelNumber(which)));
        });
    }
    divider();
    // LENS and DISTANCE: a button each, its slider in a small box under it.
    const QString buttonStyle = QStringLiteral(
        "QToolButton{color:#dddddd;background:transparent;border:none;border-radius:6px;padding:0 8px;}"
        "QToolButton:hover{background:rgba(124,110,246,0.14);color:#7c6ef6;}"
        "QToolButton:pressed{background:rgba(124,110,246,0.26);color:#7c6ef6;}"
        "QToolButton:disabled{color:#666666;}");
    auto button = [bar, row, buttonStyle](const QString &text, const char *object, const QString &tip, int width) {
        auto *b = new QToolButton(bar);
        b->setObjectName(QLatin1String(object));
        b->setText(text);
        QFont f = cameraBarFont();
        f.setPointSizeF(9.0); // a tool button's font must have a point size (see PresetPill)
        b->setFont(f);
        b->setCursor(Qt::PointingHandCursor);
        b->setFixedHeight(30);
        if (width > 0)
            b->setFixedWidth(width);
        b->setToolTip(tip);
        b->setStyleSheet(buttonStyle);
        row->addWidget(b, 0, Qt::AlignVCenter);
        return b;
    };
    QToolButton *lens = button(QStringLiteral("Lens 35 mm"), "model3DLens", QStringLiteral("Lens"), 96);
    QToolButton *distance = button(QStringLiteral("Distance fitted"), "model3DDistance", QStringLiteral("Distance"), 122);
    divider();
    // ITS LOOK AND ITS LIGHT (round 3D, 2026-12-01; the user's word: "the looks, chosen in the 3D bar:
    // Shaded, Clay, Flat and Outline ... with a line-thickness setting on a standard slider. The sun's
    // direction on a standard slider (0 to 359 degrees), not a new dial"). LOOK opens a menu of the four,
    // above the bar. The button beside it is SUN - its box as Lens's, the standard slider and a number to
    // type; greyed where the look has no light. (Round 3D's LINE shared Sun's button in Outline; from
    // round 3E it is its own, after the Lines switch below.) Nothing here is a control SankoTV did not have.
    QToolButton *lookButton = button(QStringLiteral("Look Shaded"), "model3DLook", QStringLiteral("Look"), 104);
    QToolButton *light = button(QStringLiteral("Sun 318") + QChar(0x00B0), "model3DLight", QStringLiteral("Sun"), 88);
    divider();
    // THE LINES SWITCH (round 3E, 2026-12-01; the user's answer 2 after hand test 3D: "A 'Lines' switch in
    // the 3D bar that draws the Outline's black lines on top of Shaded, Clay or Flat"): the Camera bar's
    // switch with its label, as its Animate and Safe Area (createCameraBar's addSwitch) - and beside it
    // LINE, their width, the box Line had in round 3D. Sun and Line were one button in round 3D (Line in
    // Outline, Sun otherwise); with lines over a lit look both are wanted at once, so they are two now.
    // Outline is lines already: there the switch shows on, greyed. Nothing here is a control SankoTV did
    // not have.
    auto *linesLabel = new QLabel(QStringLiteral("Lines"), bar);
    linesLabel->setObjectName(QStringLiteral("model3DLinesLabel"));
    linesLabel->setFont(cameraBarFont());
    linesLabel->setStyleSheet(
        QStringLiteral("QLabel{color:#cccccc;background:transparent;}QLabel:disabled{color:#666666;}"));
    row->addWidget(linesLabel, 0, Qt::AlignVCenter);
    auto *linesSwitch = new CamSwitch(bar);
    linesSwitch->setObjectName(QStringLiteral("model3DLines"));
    linesSwitch->setToolTip(QStringLiteral("Lines"));
    row->addWidget(linesSwitch, 0, Qt::AlignVCenter);
    QToolButton *line = button(QStringLiteral("Line 2 px"), "model3DLine", QStringLiteral("Line"), 80);
    divider();
    // THE GUIDES SWITCH (round PG, 2026-12-02; Figma PG-1 798:757 section 2 and the user's answer 2: "The
    // Guides switch in the 3D bar only, after Line"): the same label and CamSwitch as Lines. On: this 3D
    // layer gives its panel's perspective guides, worked out from its angle and lens (DrawingCanvas::
    // roomGuides); off: the project's own guides again. Nothing here is a control SankoTV did not have.
    auto *guidesLabel = new QLabel(QStringLiteral("Guides"), bar);
    guidesLabel->setObjectName(QStringLiteral("model3DGuidesLabel"));
    guidesLabel->setFont(cameraBarFont());
    guidesLabel->setStyleSheet(
        QStringLiteral("QLabel{color:#cccccc;background:transparent;}QLabel:disabled{color:#666666;}"));
    row->addWidget(guidesLabel, 0, Qt::AlignVCenter);
    auto *guidesSwitch = new CamSwitch(bar);
    guidesSwitch->setObjectName(QStringLiteral("model3DGuides"));
    guidesSwitch->setToolTip(QStringLiteral("Guides"));
    row->addWidget(guidesSwitch, 0, Qt::AlignVCenter);
    divider();
    QToolButton *ground =button(QStringLiteral("Ground"), "model3DGround", QStringLiteral("Ground"), 0);
    QToolButton *reset = button(QStringLiteral("Reset"), "model3DReset", QStringLiteral("Reset"), 0);
    connect(ground, &QToolButton::clicked, this, [this, backToCanvas] {
        backToCanvas();
        groundModel();
    });
    connect(reset, &QToolButton::clicked, this, [this, backToCanvas] {
        backToCanvas();
        resetModelView();
    });

    // The words of a button and of a slide box's field.
    auto wordsOf = [this](ModelNumber which, bool withName) {
        const Layer *layer = activeModelLayer();
        if (which == ModelNumber::Sun) {
            const QString n = QString::number(qRound(layer ? layer3d::sunShown(layer->model) : 318.0)) + QChar(0x00B0);
            return withName ? QStringLiteral("Sun ") + n : n;
        }
        if (which == ModelNumber::Line) {
            const double px = layer ? layer->model.line : 2.0;
            const QString n = (px == std::round(px) ? QString::number(qRound(px)) : QString::number(px, 'f', 1))
                + QStringLiteral(" px");
            return withName ? QStringLiteral("Line ") + n : n;
        }
        if (which == ModelNumber::Lens) {
            const double mm = layer ? layer->model.lens : 35.0;
            const QString n = (mm == std::round(mm) ? QString::number(qRound(mm)) : QString::number(mm, 'f', 1))
                + QStringLiteral(" mm");
            return withName ? QStringLiteral("Lens ") + n : n;
        }
        const bool fitted = !layer || layer->model.distance <= 0.0;
        const QString n = fitted ? QStringLiteral("fitted")
                                 : QStringLiteral("%1 %").arg(qRound(modelDistancePercent(layer->model)));
        return withName ? QStringLiteral("Distance ") + n : (fitted ? QStringLiteral("100 %") : n);
    };

    // THE SLIDE BOX of Lens or Distance. Open: the layers as they are, kept for the undo step. The
    // slider moves: the picture follows, the grid and the horizon show. The pen leaves the slider,
    // a number is entered, or the box closes: one undo step for what changed since.
    auto box = std::make_shared<QPointer<Model3DSlideBox>>();
    auto boxWhich = std::make_shared<ModelNumber>(ModelNumber::Lens);
    auto slideStart = std::make_shared<Layer::Model3D>();
    auto letGo = [this, slideStart, boxWhich] {
        const Layer *layer = activeModelLayer();
        if (!m_modelLiveOpen || !layer)
            return;
        const Layer::Model3D made = layer->model;
        endModelLive(*slideStart, made, model3DStepText(*boxWhich), false);
    };
    auto valueOf = [this](ModelNumber which) {
        return qRound(modelNumber(which)); // mm, per cent of fitted, degrees, or px
    };
    // Where a box or a menu of `size` opened from `anchor`, one of the bar's buttons, goes: above the bar,
    // clear of the timeline and its playback controls (the animatic's pane under the canvas).
    auto placeOver = [this, bar](QWidget *anchor, const QSize &size) {
        sankopop::Place place;
        place.at = aboveBar(bar, anchor, size);
        return place;
    };
    auto openBox = [this, box, boxWhich, slideStart, letGo, wordsOf, valueOf, lens, distance, light, line,
                    placeOver](ModelNumber which) {
        const Layer *layer = activeModelLayer();
        if (!layer)
            return;
        if (*box)
            (*box)->closeNow();
        *boxWhich = which;
        auto *b = which == ModelNumber::Lens
            ? new Model3DSlideBox(QStringLiteral("Lens"), int(layer3d::kLensLeast), int(layer3d::kLensMost),
                                  QStringLiteral(" mm"), this)
            : which == ModelNumber::Sun
                ? new Model3DSlideBox(QStringLiteral("Sun"), 0, 359, QString(QChar(0x00B0)), this)
                : which == ModelNumber::Line
                    ? new Model3DSlideBox(QStringLiteral("Line"), 1, 10, QStringLiteral(" px"), this)
                    : new Model3DSlideBox(QStringLiteral("Distance"), 20, 400, QStringLiteral("%"), this);
        b->setAttribute(Qt::WA_DeleteOnClose, true);
        *box = b;
        b->showValue(valueOf(which), wordsOf(which, false));
        auto begin = [this, slideStart] {
            const Layer *l = activeModelLayer();
            if (!l || m_modelLiveOpen)
                return;
            *slideStart = l->model;
            beginModelLive();
        };
        b->onSlide = [this, begin, which](int v) {
            const Layer *l = activeModelLayer();
            if (!l)
                return;
            begin();
            // (The ground's grid and the horizon show while the eye moves: Lens and Distance. The sun
            // and an outline's lines move nothing.)
            const bool eyeMoves = which == ModelNumber::Lens || which == ModelNumber::Distance;
            showModelLive(modelWith(l->model, which, v), eyeMoves, eyeMoves);
        };
        b->onLetGo = letGo;
        b->onTyped = [this, b, which, letGo, wordsOf, valueOf](const QString &typed) {
            letGo(); // a slide not yet kept is kept first
            double value = 0.0;
            if (model3DNumberOf(typed, &value))
                setModelNumber(which, value);
            else
                sayWarning(QStringLiteral("\"%1\" is not a number").arg(typed.trimmed()));
            b->field->setText(wordsOf(which, false)); // entered: no longer "being typed"
            b->showValue(valueOf(which), wordsOf(which, false));
            b->field->selectAll(); // the next number typed replaces it
        };
        b->onClosed = [letGo] { letGo(); };
        b->onUndoRedo = [this](bool redo) {
            if (redo)
                editRedo();
            else
                editUndo();
        };
        // ABOVE THE BAR, its left edge at its button's (the user's rule of 2026-12-01: "a popover opened
        // from a bar opens above the bar - below it only when there is no room above - and never covers
        // the timeline or its playback controls"; SankoPopoverPlace.h). Until round 3D it opened under
        // its button, over the timeline's playback buttons.
        QToolButton *anchor = which == ModelNumber::Lens ? lens
            : which == ModelNumber::Distance            ? distance
            : which == ModelNumber::Line                ? line
                                                        : light;
        b->move(placeOver(anchor, b->size()).at);
        b->show();
        b->takeKeyboard(); // typing starts at once: "100", Enter
    };
    // A BOX OPENS WITH THE KEYBOARD AT THE CANVAS'S WINDOW. Usually it is there already: a press on a
    // button does not give the bar the keyboard. But pressed while a number is being typed into Orbit,
    // Tilt or Roll, the bar has it - and a box opened then would hand the keys back to that field as it
    // closed (Qt does not hear of a new active window while a popup is up: the (l3k-e) check's first
    // runs, 2026-12-01). So the keyboard goes back first, and the box opens once it is there.
    connect(lens, &QToolButton::clicked, this, [this, openBox] {
        afterKeyboardBack([openBox] { openBox(ModelNumber::Lens); });
    });
    connect(distance, &QToolButton::clicked, this, [this, openBox] {
        afterKeyboardBack([openBox] { openBox(ModelNumber::Distance); });
    });
    // SUN and LINE (two buttons from round 3E), the same box as Lens's.
    connect(light, &QToolButton::clicked, this, [this, openBox] {
        afterKeyboardBack([openBox] { openBox(ModelNumber::Sun); });
    });
    connect(line, &QToolButton::clicked, this, [this, openBox] {
        afterKeyboardBack([openBox] { openBox(ModelNumber::Line); });
    });
    // LINES: one undo step; the bar is synced after it (a refusal puts the switch back as it was).
    linesSwitch->onToggled = [this, backToCanvas](bool on) {
        backToCanvas();
        setModelLines(on);
        if (m_syncModel3DBar)
            m_syncModel3DBar();
    };
    // GUIDES: one undo step (with Show Guides, when it was off); the bar is synced after it.
    guidesSwitch->onToggled = [this, backToCanvas](bool on) {
        backToCanvas();
        setModelGuides(on);
        if (m_syncModel3DBar)
            m_syncModel3DBar();
    };
    // LOOK: a menu of the four, the one the layer has ticked, standing above the bar. Not exec(): the
    // menu is left to itself, and a pick is one undo step (setModelLook).
    connect(lookButton, &QToolButton::clicked, this, [this, lookButton, placeOver] {
        afterKeyboardBack([this, lookButton, placeOver] {
            if (!activeModelLayer())
                return;
            // THE CAMERA BAR'S EASE MENU'S LOOK, to the number (createCameraBar: its ground, its edge, its
            // corners, its font, and the entry in use ticked in the accent - a drawn tick as its icon).
            auto *menu = new QMenu(this);
            menu->setObjectName(QStringLiteral("model3DLookMenu"));
            menu->setAttribute(Qt::WA_DeleteOnClose, true);
            menu->setStyleSheet(QStringLiteral(
                "QMenu{background:#212121;border:1px solid #2a2a2a;border-radius:6px;"
                "padding:4px;color:#dddddd;}"
                "QMenu::item{padding:6px 18px 6px 26px;border-radius:4px;}"
                "QMenu::item:selected{background:#333333;}"
                "QMenu::item:disabled{color:#5c5c62;}" // a switched-off entry is grey (sankotv-ui, "Menus")
                "QMenu::item:disabled:selected{background:transparent;color:#5c5c62;}"
                "QMenu::indicator{width:12px;height:12px;left:8px;}"
                "QMenu::indicator:checked{image:none;background:transparent;}"));
            menu->setFont(cameraBarFont());
            auto *group = new QActionGroup(menu);
            group->setExclusive(true);
            const int now = modelLook();
            for (int look = 0; look < layer3d::kLooks; ++look) {
                QAction *entry = menu->addAction(layer3d::lookName(look));
                entry->setCheckable(true);
                entry->setChecked(look == now);
                entry->setData(look);
                group->addAction(entry);
                QPixmap tick(12, 12);
                tick.fill(Qt::transparent);
                if (look == now) {
                    QPainter p(&tick);
                    p.setRenderHint(QPainter::Antialiasing, true);
                    QPen pen(SankoTheme::kPurple, 1.6);
                    pen.setCapStyle(Qt::RoundCap);
                    p.setPen(pen);
                    p.drawPolyline(QPolygonF({QPointF(2, 6.5), QPointF(5, 9.5), QPointF(10, 3)}));
                }
                entry->setIcon(QIcon(tick));
            }
            connect(menu, &QMenu::triggered, this, [this](QAction *picked) {
                if (picked)
                    setModelLook(picked->data().toInt());
            });
            menu->popup(placeOver(lookButton, menu->sizeHint()).at);
        });
    });

    m_syncModel3DBar = [this, fields, lens, distance, lookButton, light, linesLabel, linesSwitch, line, guidesLabel,
                        guidesSwitch, ground, reset, wordsOf, valueOf, box, boxWhich] {
        const Layer *layer = activeModelLayer();
        for (auto it = fields->constBegin(); it != fields->constEnd(); ++it) {
            StageField *field = it.value();
            field->setEnabled(layer != nullptr);
            // Not while a number is being typed into it (it has the keyboard and its text was changed).
            if (!field->hasFocus() || !field->isModified()) {
                const QString text = layer ? model3DDegrees(modelNumber(ModelNumber(it.key()))) : QString();
                if (field->text() != text) {
                    field->setText(text);
                    if (field->hasFocus())
                        field->selectAll();
                }
            }
        }
        lens->setText(wordsOf(ModelNumber::Lens, true));
        distance->setText(wordsOf(ModelNumber::Distance, true));
        // Its look's name on the Look button; beside it Sun - greyed where the look has no light (Flat,
        // Outline) - then the Lines switch - on and greyed in Outline, which is its lines - and Line, their
        // width, greyed while there are none. The tips are the names alone, as every tip.
        const int look = layer ? qBound(0, layer->model.look, layer3d::kLooks - 1) : 0;
        lookButton->setText(QStringLiteral("Look ") + layer3d::lookName(look));
        const bool outline = look == 3;
        const bool lines = layer && (outline || layer->model.lines);
        light->setText(wordsOf(ModelNumber::Sun, true));
        line->setText(wordsOf(ModelNumber::Line, true));
        for (QToolButton *b : {lens, distance, lookButton, ground, reset})
            b->setEnabled(layer != nullptr);
        light->setEnabled(layer != nullptr && layer3d::lookIsLit(look));
        linesSwitch->setOn(lines);
        linesSwitch->setEnabled(layer != nullptr && !outline);
        linesLabel->setEnabled(layer != nullptr && !outline);
        line->setEnabled(lines);
        // Guides: on only for the layer whose guides the panel shows (answer 9: one at a time).
        const Panel *panel = currentPanel();
        guidesSwitch->setOn(layer && panel && DrawingCanvas::guidesLayerIndex(*panel) == panel->activeLayerIndex);
        guidesSwitch->setEnabled(layer != nullptr);
        guidesLabel->setEnabled(layer != nullptr);
        if (*box && layer)
            (*box)->showValue(valueOf(*boxWhich), wordsOf(*boxWhich, false));
    };
    m_model3DText = [fields, lens, distance, light, line](ModelNumber which) {
        if (which == ModelNumber::Lens)
            return lens->text();
        if (which == ModelNumber::Distance)
            return distance->text();
        if (which == ModelNumber::Sun)
            return light->text();
        if (which == ModelNumber::Line)
            return line->text(); // (its own button from round 3E; round 3D's Line shared Sun's)
        return fields->value(int(which)) ? fields->value(int(which))->text() : QString();
    };
    m_typeModelNumber = [this, fields, openBox, box](ModelNumber which, const QString &text) {
        if (int(which) >= int(ModelNumber::Lens)) { // a button's number: Lens, Distance, Sun, Line
            openBox(which);
            if (!*box)
                return false;
            (*box)->field->setText(text);
            if ((*box)->field->onEnter)
                (*box)->field->onEnter();
            if (*box)
                (*box)->closeNow();
            return true;
        }
        StageField *field = fields->value(int(which));
        if (!field || !field->isEnabled())
            return false;
        field->setText(text);
        if (field->onEnter)
            field->onEnter();
        return true;
    };
    m_slideModelNumber = [this, openBox, box, boxWhich](ModelNumber which, int value, bool letGoToo) {
        if (!activeModelLayer())
            return false;
        if (!*box || *boxWhich != which)
            openBox(which);
        if (!*box)
            return false;
        (*box)->slider->setValue(value); // as the pen moves it: valueChanged
        if (letGoToo) {
            if ((*box)->onLetGo)
                (*box)->onLetGo();
            (*box)->closeNow();
        }
        return true;
    };

    bar->setFixedSize(bar->sizeHint());
    bar->setDefaultOffsetProvider([this, bar] {
        // Bottom-centre, 10 px above the status bar: where the Move tool's own bar stands.
        int statusTop = m_canvas->height();
        if (m_bottomBar && m_bottomBar->isVisible())
            statusTop = m_canvas->mapFromGlobal(m_bottomBar->mapToGlobal(QPoint(0, 0))).y();
        return QPoint(qMax(6, (m_canvas->width() - bar->width()) / 2), qMax(6, statusTop - bar->height() - 10));
    });

    // Model files dropped on the canvas (round 3D): imported as Import 3D Model... imports them.
    connect(m_canvas, &DrawingCanvas::modelFilesDropped, this, [this](const QStringList &paths) {
        importDroppedModels(paths);
    });
    // The canvas's drags of a 3D layer: its box's and its rings'.
    connect(m_canvas, &DrawingCanvas::modelDragBegan, this, [this](int, int part) {
        m_modelDragPart = part;
        beginModelLive();
    });
    connect(m_canvas, &DrawingCanvas::modelDragged, this, [this](int, const Layer::Model3D &live) {
        showModelLive(live, m_modelDragPart >= int(DrawingCanvas::ModelOrbit));
    });
    connect(m_canvas, &DrawingCanvas::modelDragEnded, this,
            [this](int, const Layer::Model3D &start, const Layer::Model3D &made, int part, bool cancelled) {
        const QString text = part == int(DrawingCanvas::ModelMove) ? QStringLiteral("Move 3D Model")
            : part == int(DrawingCanvas::ModelScale) ? QStringLiteral("Size 3D Model") : QStringLiteral("Turn 3D Model");
        endModelLive(start, made, text, cancelled);
    });

    m_syncModel3DBar();
    bar->setVisible(false); // shown with the Move tool on a 3D layer (refreshMoveBar)
}

QHash<QString, QStringList> StoryboardPage::modelSetsForSave(const QString &projectFile) const
{
    QHash<QString, QStringList> sets;
    for (const Scene *scene : m_scenes)
        for (const Panel *panel : scene ? scene->panels : QVector<Panel *>())
            for (const Layer &layer : panel ? panel->layers : QVector<Layer>()) {
                const QString file = layer.model.file;
                if (!layer.is3D() || file.isEmpty() || sets.contains(file)
                    || ProjectMedia::isInModels(file, projectFile) || !QFileInfo::exists(file))
                    continue;
                sets.insert(file, layer3d::Host::instance().filesOf(file));
            }
    if (!sets.isEmpty())
        layer3d::Host::instance().rest(); // (a model read only to list its files is let go again)
    return sets;
}

void StoryboardPage::modelsMovedBySave(const QHash<QString, QString> &moved)
{
    if (moved.isEmpty())
        return;
    auto rename = [&](Panel *panel) {
        if (!panel)
            return;
        for (Layer &layer : panel->layers) {
            if (!layer.is3D())
                continue;
            const auto to = moved.constFind(layer.model.file);
            if (to != moved.constEnd()) {
                layer3d::Host::instance().knownAlsoAt(layer.model.file, to.value());
                layer.model.file = to.value();
            }
        }
    };
    for (Scene *scene : std::as_const(m_scenes))
        for (Panel *panel : scene ? scene->panels : QVector<Panel *>())
            rename(panel);
    rename(m_panelClipboard);
    rebuildLayerPanel(); // a row's tip names the file
}

QWidget *StoryboardPage::createLayerPanel()
{
    QWidget *column = new QWidget;
    column->setAttribute(Qt::WA_StyledBackground, true);
    column->setMinimumWidth(170); // dock-resizable (Figma is a fixed 280)
    column->setStyleSheet(QStringLiteral("background-color: #111111;"));

    // Figma 7-70: LayerList (opacity row + rows, p8 gap6) over the footer
    // toolbar strip. The dock's own title bar plays the Figma TitleBar.
    QVBoxLayout *layout = new QVBoxLayout(column);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    QWidget *body = new QWidget;
    body->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    QVBoxLayout *bodyLayout = new QVBoxLayout(body);
    bodyLayout->setContentsMargins(8, 8, 8, 8); // Figma LayerList padding 8
    bodyLayout->setSpacing(6);                   // Figma LayerList gap 6
    layout->addWidget(body, 1);

    // OPACITY: the standard slider (the UI tidy-up round; the sankotv-ui skill, section 1), its
    // label and its value in it, across the row. Until then Figma 7:92's row: a "Opacity" label,
    // the older LayerOpacitySlider's 6 px track and a separate "NN%" label.
    auto *slider = new SankoStandardSlider(QStringLiteral("Opacity"));
    slider->setObjectName(QStringLiteral("layerOpacitySlider")); // batch I-1's checks press it
    slider->setRange(0, 100);
    slider->setValueSuffix(QStringLiteral("%"));
    {
        const QSignalBlocker quiet(slider);
        slider->setValue(100);
    }
    bodyLayout->addWidget(slider);

    connect(slider, &SankoStandardSlider::valueChanged, this, [this](int v) {
        if (m_updatingLayerUi)
            return;
        Panel *panel = currentPanel();
        Layer *layer = panel ? panel->activeLayer() : nullptr;
        if (!layer)
            return;
        if (layer->animate && !isGroupLayer(*layer) && layer->type != QLatin1String("background")) {
            // LAYER MOTION (batch I-1): Animate on - the opacity is the key's at the playhead,
            // set or changed there (the undo step is the drag's, below).
            shotcam::LayerPose pose = panel->layerPoseAt(*layer, motionView().at);
            pose.opacity = v / 100.0;
            const QPointF pivot = layer->keys.isEmpty() ? m_canvas->artCentreOf(*layer) : panel->pivotOnStage(*layer);
            writeLayerKeyAtPlayhead(panel, panel->activeLayerIndex, pose, pivot);
            refreshLayerCanvas();
            refreshLayerMotionUi();
            return;
        }
        layer->opacity = v / 100.0;
        refreshLayerCanvas(); // live: canvas composite + panel thumbnail
    });
    // One undo entry per opacity DRAG (snapshot at press, push at release).
    auto opacityBefore = std::make_shared<QVector<Layer>>();
    auto opacityBeforeActive = std::make_shared<int>(0);
    auto opacityStartValue = std::make_shared<int>(-1);
    connect(slider, &SankoStandardSlider::dragStarted, this, [this, opacityBefore, opacityBeforeActive,
                                                              opacityStartValue, slider] {
        if (Panel *p = currentPanel()) {
            *opacityBefore = p->layers;
            *opacityBeforeActive = p->activeLayerIndex;
            *opacityStartValue = slider->value();
        }
    });
    connect(slider, &SankoStandardSlider::dragFinished, this, [this, opacityBefore, opacityBeforeActive,
                                                               opacityStartValue, slider] {
        Panel *p = currentPanel();
        if (!p || *opacityStartValue < 0
            || slider->value() == *opacityStartValue)
            return;
        const Layer *active = p->activeLayer();
        const bool keyed = active && active->animate && !isGroupLayer(*active); // a folder: its Opacity (GA-a)
        pushLayerCommand(p, *opacityBefore, *opacityBeforeActive,
                         keyed ? QStringLiteral("Layer Key Opacity") : QStringLiteral("Layer Opacity"));
        if (keyed)
            reportLayerMotion(QStringLiteral("Layer Key Opacity"), p, p->activeLayerIndex);
        *opacityStartValue = -1;
    });

    // rebuildLayerPanel() syncs the active layer's opacity through here
    // (pct < 0 => no active layer => disabled). Silent: showing the layer's value writes nothing.
    m_syncLayerOpacity = [slider](int pct) {
        const bool enabled = pct >= 0;
        const int shown = enabled ? pct : 100;
        slider->setEnabled(enabled);
        const QSignalBlocker quiet(slider);
        slider->setValue(shown);
    };

    // Layer rows (top = frontmost), scrollable; the host accepts row drags
    // and paints the accent insertion line at the drop gap.
    QScrollArea *scroll = new QScrollArea;
    scroll->setObjectName(QStringLiteral("layerList"));
    m_layerListScroll = scroll; // Up / Down over it select layers (layerListArrow)
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; border: none; }"));
    LayerListHost *listHost = new LayerListHost;
    m_layerListHost = listHost;
    listHost->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    m_layerListLayout = new QVBoxLayout(listHost);
    m_layerListLayout->setContentsMargins(0, 0, 0, 0);
    m_layerListLayout->setSpacing(6); // Figma LayerList gap
    m_layerListLayout->addStretch(1);
    listHost->onDropAtGap = [this](int visualGap) {
        Panel *panel = currentPanel();
        if (!panel)
            return;
        // Visual gap 0 = above the top (frontmost) row -> model gap = size.
        layerMoveTo(selectedLayers(), panel->layers.size() - visualGap);
    };
    scroll->setWidget(listHost);
    bodyLayout->addWidget(scroll, 1);

    // THE NARROWEST THE PANEL DOCKS (2026-11-01, the 2B hand test): 170 px
    // cut every lock off once a row had a depth badge, and the name giving
    // way is not enough on its own - a folder member's row (or a folder's,
    // whose chevron is as wide as the indent) with the widest badge, its
    // name down to "..." and its thumbnail at its floor, must fit beside
    // the scrollbar. Worked out from the row's own pieces: margins 5 + 6,
    // the indent 14, the eye 20, the thumbnail's floor, the name's ellipsis,
    // the badge, the lock 20, five gaps of 6, and 2 for the row's border.
    // (The thumbnail narrows only down here: a minimum with the full 40 px
    // would push the window past BEFORE SELLING 13's 1366 px, Lifecycle aw.)
    scroll->viewport()->installEventFilter(this);
    {
        QFont nameFont(QStringLiteral("Segoe UI"));
        nameFont.setPixelSize(11);
        QFont badgeFont(QStringLiteral("Segoe UI"));
        badgeFont.setPixelSize(9);
        badgeFont.setWeight(QFont::DemiBold);
        const int nameMin = QFontMetrics(nameFont).horizontalAdvance(QChar(0x2026)) + 2;
        const int badgeMax =
            QFontMetrics(badgeFont).horizontalAdvance(layerdepth::percentText(kMaxParallax)) + 14;
        // ...and the Animate diamond, 12, against the eye with no gap of its own (batch I-1).
        const int rowMin = 2 + 5 + 6 + 14 + SankoToggleControls::kButtonSize + 12 + kLayerThumbFloor
            + nameMin + badgeMax + SankoToggleControls::kButtonSize + 5 * 6;
        const int scrollBar = qMax(10, scroll->verticalScrollBar()->sizeHint().width());
        column->setMinimumWidth(qMax(170, rowMin + 8 + 8 + scrollBar));
    }

    // Footer toolbar (Figma "Layers Footer Toolbar"), left to right: Delete,
    // Clear, Merge, Group, Duplicate, Import Image, New Layer.
    QWidget *footer = new QWidget;
    footer->setAttribute(Qt::WA_StyledBackground, true);
    footer->setFixedHeight(27);
    footer->setStyleSheet(QStringLiteral(
        "background-color: #161616; border: none; border-top: 1px solid #2a2a2a;"));
    QHBoxLayout *footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(12, 0, 12, 0); // Figma px 12
    footerLayout->setSpacing(4);                     // Figma gap 4
    footerLayout->addStretch(1);                     // Figma justify-end

    // A tip is the button's name and its key (the sankotv-ui skill, section 4; until the UI tidy-up
    // round they described what each does - Delete and Duplicate also take layers dragged onto them).
    const QSizeF iconSize(22, 18);
    LayerToolButton *deleteButton = new LayerToolButton(
        QStringLiteral(":/icons/layer_delete.svg"), iconSize,
        QStringLiteral("Delete Layer"),
        footer);
    connect(deleteButton, &QPushButton::clicked, this,
            [this] { layerDeleteSelected(); });
    deleteButton->onDropLayers = [this] { layerDeleteSelected(); };
    deleteButton->enableLayerDrops();
    m_layerDeleteButton = deleteButton;
    footerLayout->addWidget(deleteButton);

    LayerToolButton *clearButton = new LayerToolButton(
        QStringLiteral(":/icons/layer_clear.svg"), iconSize,
        QStringLiteral("Clear Layer"), footer);
    connect(clearButton, &QPushButton::clicked, this,
            [this] { layerClearSelected(); });
    footerLayout->addWidget(clearButton);

    LayerToolButton *mergeButton = new LayerToolButton(
        QStringLiteral(":/icons/layer_merge.svg"), iconSize,
        QStringLiteral("Merge Layers"),
        footer);
    connect(mergeButton, &QPushButton::clicked, this,
            [this] { layerMergeSelected(); });
    m_layerMergeButton = mergeButton;
    footerLayout->addWidget(mergeButton);

    LayerToolButton *groupButton = new LayerToolButton(
        QStringLiteral(":/icons/layer_group.svg"), iconSize,
        QStringLiteral("Group Layers"), footer);
    connect(groupButton, &QPushButton::clicked, this,
            [this] { layerGroupSelected(); });
    footerLayout->addWidget(groupButton);

    LayerToolButton *duplicateButton = new LayerToolButton(
        QStringLiteral(":/icons/layer_duplicate.svg"), iconSize,
        QStringLiteral("Duplicate Layer"),
        footer);
    connect(duplicateButton, &QPushButton::clicked, this,
            [this] { layerDuplicateSelected(); });
    duplicateButton->onDropLayers = [this] { layerDuplicateSelected(); };
    duplicateButton->enableLayerDrops();
    footerLayout->addWidget(duplicateButton);

    LayerToolButton *importButton = new LayerToolButton(
        QStringLiteral(":/icons/layer_import.svg"), QSizeF(16, 16),
        QStringLiteral("Import Image as Layer"), footer);
    connect(importButton, &QPushButton::clicked, this,
            [this] { layerAddImage(); });
    footerLayout->addWidget(importButton);

    LayerToolButton *newButton = new LayerToolButton(
        QStringLiteral(":/icons/layer_newlayer.svg"), iconSize,
        QStringLiteral("New Layer (Ctrl+Shift+N)"), footer);
    connect(newButton, &QPushButton::clicked, this, [this] { layerAdd(); });
    footerLayout->addWidget(newButton);

    layout->addWidget(footer);
    return column;
}

void StoryboardPage::rebuildLayerPanel()
{
    refreshMoveBar(); // another panel, another stack: animated or not (batch I-1b)
    if (!m_layerListLayout)
        return;
    if (m_canvas) {
        m_canvas->invalidateComposite(); // stack structure/state changed
        // Batch G: a lock, an eye or another active layer - the canvas's cursor ("not
        // allowed" or the tool's own) follows at once, the pen where it was.
        m_canvas->refreshToolCursor();
    }

    m_layerRows.clear();
    while (QLayoutItem *item = m_layerListLayout->takeAt(0)) {
        if (QWidget *w = item->widget())
            w->deleteLater();
        delete item;
    }

    Panel *panel = currentPanel();
    const bool hasPanel = (panel != nullptr) && !panel->layers.isEmpty();

    // Selection follows the panel: a different panel resets it to the active
    // layer; indices left stale by stack changes are dropped.
    if (panel != m_layerSelPanel) {
        m_layerSelPanel = panel;
        m_layerSelection.clear();
        m_layerAnchor = hasPanel ? panel->activeLayerIndex : -1;
    }
    if (hasPanel) {
        for (auto it = m_layerSelection.begin(); it != m_layerSelection.end();) {
            if (*it < 0 || *it >= panel->layers.size())
                it = m_layerSelection.erase(it);
            else
                ++it;
        }
        if (m_layerSelection.isEmpty())
            m_layerSelection.insert(
                qBound(0, panel->activeLayerIndex, panel->layers.size() - 1));
    } else {
        m_layerSelection.clear();
    }

    // Sync the opacity slider to the active layer (guarded — no feedback loop). An animated
    // layer's is its keyed opacity at the playhead (batch I-1).
    m_updatingLayerUi = true;
    const Layer *active = hasPanel ? panel->activeLayer() : nullptr;
    const int pct = active ? activeLayerOpacityPercent(panel) : 100;
    if (m_syncLayerOpacity)
        m_syncLayerOpacity(active ? pct : -1); // <0 => disabled
    m_updatingLayerUi = false;
    syncFrameSelection(); // frames of another layer or panel are no longer selected (round FC-a)
    if (m_animatic)
        m_animatic->refreshLayerRow(); // the LAYER row: shown or not, the selected layer (batch I-1)

    const QVector<int> sel = selectedLayers();
    if (m_layerDeleteButton)
        m_layerDeleteButton->setEnabled(!sel.isEmpty());
    if (m_layerMergeButton)
        m_layerMergeButton->setEnabled(!sel.isEmpty());

    // Mirror the row multi-selection into the canvas: with several rows
    // selected the Move tool lifts them ALL behind one box.
    if (m_canvas) {
        QStringList selIds;
        for (int i : sel)
            selIds.append(panel->layers.at(i).id);
        m_canvas->setSelectedLayerIds(selIds);
    }

    if (!hasPanel) {
        m_layerListLayout->addStretch(1);
        return;
    }

    // Collapsed folders hide their member rows.
    QSet<QString> collapsed;
    for (const Layer &layer : panel->layers)
        if (isGroupLayer(layer) && !layer.groupExpanded)
            collapsed.insert(layer.id);

    // Top row = frontmost layer = highest vector index (Figma layerRow).
    for (int i = panel->layers.size() - 1; i >= 0; --i) {
        const Layer &layer = panel->layers.at(i);
        if (!layer.groupId.isEmpty() && collapsed.contains(layer.groupId))
            continue; // inside a collapsed folder
        const bool isGroup = isGroupLayer(layer);
        const bool isSelected = m_layerSelection.contains(i);

        LayerRowFrame *row = new LayerRowFrame(i, nullptr);
        row->selected = isSelected;
        row->setProperty("layerIndex", i); // live-thumb + drag-ghost lookup
        row->setStyleSheet(layerRowStyle(layer, isSelected));

        QHBoxLayout *rowLayout = new QHBoxLayout(row);
        // Figma pl 6 / pr 7, but the row's own 1px border sits inside the
        // frame, so the layout margins are reduced by 1px each side to land
        // the children at the exact Figma x-offsets (eye 6, thumb 25, ...).
        rowLayout->setContentsMargins(5, 0, 6, 0);
        rowLayout->setSpacing(6); // Figma gap 6

        // Folder members indent beneath their folder row.
        if (!layer.groupId.isEmpty())
            rowLayout->addSpacing(14);


        // Visibility (eye) toggle - the Timeline's eye in the Timeline's
        // button (one lock and one eye across SankoTV, 2026-10-30): checked =
        // hidden, the eye at 35 %. Still an Undo step.
        // The eye and the Animate diamond (batch I-1) side by side, no gap between them: the
        // diamond adds its own 12 px to the row and nothing more.
        auto *eyeAndDiamond = new QHBoxLayout;
        eyeAndDiamond->setContentsMargins(0, 0, 0, 0);
        eyeAndDiamond->setSpacing(0);
        QToolButton *eye = SankoToggleControls::makeToggle(
            nullptr, QStringLiteral("layerEye"), SankoToggleControls::eyeIcon());
        // Its name for what a click does now, as the timeline's track eye (the UI tidy-up round): the row is
        // built again after every change, so the name follows the layer.
        eye->setToolTip(layer.visible ? QStringLiteral("Hide Layer") : QStringLiteral("Show Layer"));
        eye->setChecked(!layer.visible);
        connect(eye, &QToolButton::clicked, this, [this, i] {
            Panel *p = currentPanel();
            if (!p || i < 0 || i >= p->layers.size())
                return;
            const QVector<Layer> before = p->layers;
            const int beforeActive = p->activeLayerIndex;
            p->layers[i].visible = !p->layers[i].visible;
            pushLayerCommand(p, before, beforeActive,
                             QStringLiteral("Toggle Layer Visibility"));
            refreshLayerCanvas();
            rebuildLayerPanel();
            // A Move box lifted over now-hidden layers (or a hidden group's
            // members) is stale — drop and re-lift around what IS visible.
            m_canvas->resetTransformBox();
        });
        eyeAndDiamond->addWidget(eye, 0, Qt::AlignVCenter);

        // THE ANIMATE DIAMOND (batch I-1): between the eye and the thumbnail; the paper keeps a blank of
        // its width. A FOLDER HAS ONE TOO since group animation's round GA-a (Figma GA-1 section 1, the
        // user's word of 2026-12-04): right after the eye, in the column of its layers' diamonds - the
        // group's keys move every layer in it. (Its tooltip is the name alone, the sankotv-ui skill's
        // section 4, not GA-1's sentence.)
        if (layer.type != QLatin1String("background")) {
            auto *animate = new LayerAnimateDiamond;
            animate->setProperty("layerIndex", i);
            animate->setState(layer.animate, layer.animate && layerKeyAtPlayhead(*panel, layer) >= 0,
                              !layer.keys.isEmpty());
            connect(animate, &QAbstractButton::clicked, this, [this, i] { layerToggleAnimate(i); });
            eyeAndDiamond->addWidget(animate, 0, Qt::AlignVCenter);
        } else {
            eyeAndDiamond->addSpacing(12);
        }
        rowLayout->addLayout(eyeAndDiamond);

        // Folder rows: expand/collapse chevron AFTER the eye (eye first),
        // ~10% larger for visibility.
        if (isGroup) {
            QPushButton *chevron =
                new QPushButton(layer.groupExpanded
                                    ? QString::fromUtf8("\xE2\x96\xBE")   // U+25BE
                                    : QString::fromUtf8("\xE2\x96\xB8")); // U+25B8
            chevron->setToolTip(layer.groupExpanded ? QStringLiteral("Collapse Group") : QStringLiteral("Expand Group"));
            chevron->setCursor(Qt::PointingHandCursor);
            chevron->setFocusPolicy(Qt::NoFocus);
            chevron->setFixedSize(14, 14);
            chevron->setStyleSheet(QStringLiteral(
                "QPushButton { background: transparent; border: none;"
                " color: #999999; font-size: 10px; padding: 0; }"));
            connect(chevron, &QPushButton::clicked, this, [this, i] {
                Panel *p = currentPanel();
                if (!p || i < 0 || i >= p->layers.size())
                    return;
                p->layers[i].groupExpanded = !p->layers[i].groupExpanded;
                rebuildLayerPanel(); // pure UI state: not an undo entry
            });
            rowLayout->addWidget(chevron, 0, Qt::AlignVCenter);
        }

        // Layer thumbnail (Figma th 40x22, bg #1A1A1A / border #2A2A2A / r2).
        // Group rows drop the thumbnail box entirely and show ONLY the folder
        // icon (no square behind it), sized up to Photoshop-folder proportions.
        QLabel *thumb = new QLabel;
        thumb->setObjectName(QStringLiteral("layerThumb")); // live updates
        thumb->setFixedSize(40, 22);
        thumb->setAlignment(Qt::AlignCenter);
        if (isGroup) {
            thumb->setStyleSheet(
                QStringLiteral("background: transparent; border: none;"));
            thumb->setPixmap(layerIconPm(
                QStringLiteral(":/icons/layer_group.svg"), QSizeF(22, 18)));
        } else {
            thumb->setStyleSheet(QStringLiteral(
                "background-color: #1a1a1a; border: 1px solid #2a2a2a;"
                " border-radius: 2px;"));
            thumb->setPixmap(layerThumb(layer));
        }
        rowLayout->addWidget(thumb, 0, Qt::AlignVCenter);

        // Name (Figma 7:77, Inter Regular 11px #CCC). Double-click to rename.
        // It takes the row's free width (the Figma 'sp' spacer) and gives
        // way when there is none, so the badge and the lock always fit.
        QLabel *name = new LayerNameLabel(layer.name);
        name->setObjectName(QStringLiteral("layerName"));
        name->setStyleSheet(QStringLiteral(
            "color: %1; font-family: 'Segoe UI'; font-size: 11px; border: none;"
            " background: transparent;")
            .arg(layer.visible ? QStringLiteral("#cccccc") : QStringLiteral("#666666")));
        rowLayout->addWidget(name, 1, Qt::AlignVCenter);

        // THE DRAWINGS MARK (batch I-2, Figma I-2 section 3): a layer with a run of drawings
        // carries a small mark with their number, after its name. No layer without a run has
        // one, so no other row changes.
        if (panel->layerHasRun(layer)) {
            auto *mark = new LayerDrawingsMark(layer.drawingCount());
            mark->setObjectName(QStringLiteral("layerDrawingsMark"));
            rowLayout->addWidget(mark, 0, Qt::AlignVCenter);
        }

        // THE 3D MARK (Camera Phase 3, round 3B; Figma C3-1 section 2): a 3D layer says "3D" after
        // its name. Its tip names the model's file and what of it SankoTV does not show. WHEN THE
        // FILE IS NOT WHERE THE PROJECT SAYS the mark is amber and says so, with what to do - the
        // layer goes on showing the picture it had.
        if (layer.is3D()) {
            const bool missing = layerModelFileMissing(layer);
            auto *mark = new QLabel(QStringLiteral("3D"));
            mark->setObjectName(QStringLiteral("layer3DBadge"));
            mark->setProperty("modelMissing", missing);
            mark->setAlignment(Qt::AlignCenter);
            mark->setFixedHeight(16);
            QFont mf(QStringLiteral("Segoe UI"));
            mf.setPixelSize(9);
            mf.setWeight(QFont::DemiBold);
            mark->setFont(mf);
            mark->setFixedWidth(QFontMetrics(mf).horizontalAdvance(mark->text()) + 12);
            mark->setStyleSheet(missing
                                    ? QStringLiteral("QLabel { background: #3a2a10; border: 1px solid #f5a623;"
                                                     " border-radius: 8px; color: #f5a623; padding: 0; }")
                                    : QStringLiteral("QLabel { background: #20202a; border: 1px solid #44445a;"
                                                     " border-radius: 8px; color: #b8b8cc; padding: 0; }"));
            const QString native = QDir::toNativeSeparators(layer.model.file);
            QString tip;
            if (missing) {
                tip = QStringLiteral("This 3D layer's model file was not found at:\n%1\n\nIt still shows the picture "
                                     "it had. Right-click the layer, or use Edit > Locate 3D Model File..., to "
                                     "point to the file.")
                          .arg(native);
            } else {
                tip = QStringLiteral("A 3D model:\n%1").arg(native);
                const layer3d::ModelFacts facts = layer3d::Host::instance().known(layer.model.file);
                if (facts.ok && !facts.notes.isEmpty())
                    tip += QStringLiteral("\n\n") + facts.notes.join(QStringLiteral(".\n")) + QStringLiteral(".");
            }
            mark->setToolTip(tip);
            // A data tip (the model's file; Figma C3-1), not a name: left as round 3B built it, marked for the
            // gate's tooltip walk (the UI tidy-up round put it to the user).
            mark->setProperty("sankoDataTip", true);
            rowLayout->addWidget(mark, 0, Qt::AlignVCenter);
        }

        // THE DEPTH BADGE (Phase 2B, Figma 2B-1, Q1): before the lock, only
        // on a layer off the picture plane. A folder's member shows its
        // folder's value dimmed and cannot change it alone (Q6); the paper
        // never has one. Clicking it opens the Depth popover.
        const double depth = panel->effectiveParallax(layer);
        if (layer.type != QLatin1String("background") && depth != 1.0) {
            const Layer *folder = panel->groupOf(layer);
            QPushButton *badge = new QPushButton(layerdepth::percentText(depth));
            badge->setObjectName(QStringLiteral("layerDepthBadge"));
            badge->setProperty("layerIndex", i);
            badge->setFocusPolicy(Qt::NoFocus);
            badge->setFixedHeight(16);
            QFont bf(QStringLiteral("Segoe UI"));
            bf.setPixelSize(9);
            bf.setWeight(QFont::DemiBold);
            badge->setFont(bf);
            badge->setFixedWidth(QFontMetrics(bf).horizontalAdvance(badge->text()) + 14);
            if (folder) {
                // Not clickable, but enabled so its hover says why.
                badge->setProperty("depthMember", true);
                badge->setToolTip(layerdepth::memberTooltip(folder->name));
                badge->setStyleSheet(QStringLiteral(
                    "QPushButton { background: #20202a; border: 1px solid #33333d;"
                    " border-radius: 8px; color: #6f6f80; padding: 0; }"));
            } else {
                badge->setCursor(Qt::PointingHandCursor);
                badge->setToolTip(QStringLiteral("Depth")); // its name (the UI tidy-up round); its text is the value
                badge->setStyleSheet(QStringLiteral(
                    "QPushButton { background: #2a2456; border: 1px solid #7c6ef6;"
                    " border-radius: 8px; color: #d9d4ff; padding: 0; }"
                    "QPushButton:hover { background: #352d6e; }"));
                connect(badge, &QPushButton::clicked, this, [this, i, row] {
                    layerOpenDepth(i, row->mapToGlobal(QPoint(0, row->height() + 4)));
                });
            }
            rowLayout->addWidget(badge, 0, Qt::AlignVCenter);
        }

        // Lock toggle - the Timeline's padlock in the Timeline's button:
        // open and grey unlocked, closed and the accent locked. Still an
        // Undo step.
        QToolButton *lock = SankoToggleControls::makeToggle(
            nullptr, QStringLiteral("layerLock"), SankoToggleControls::lockIcon());
        lock->setToolTip(layer.locked ? QStringLiteral("Unlock Layer") : QStringLiteral("Lock Layer"));
        lock->setChecked(layer.locked);
        connect(lock, &QToolButton::clicked, this, [this, i] {
            Panel *p = currentPanel();
            if (!p || i < 0 || i >= p->layers.size())
                return;
            const QVector<Layer> before = p->layers;
            const int beforeActive = p->activeLayerIndex;
            p->layers[i].locked = !p->layers[i].locked;
            pushLayerCommand(p, before, beforeActive,
                             QStringLiteral("Toggle Layer Lock"));
            rebuildLayerPanel();
        });
        rowLayout->addWidget(lock, 0, Qt::AlignVCenter);

        row->onPressed = [this](int idx, Qt::KeyboardModifiers mods) {
            layerRowClicked(idx, mods);
        };
        row->onCollapseToSingle = [this](int idx) {
            layerRowClicked(idx, Qt::NoModifier);
        };
        row->onDoubleClicked = [this](int idx) { layerBeginRename(idx); };
        row->onContext = [this](int idx, const QPoint &globalPos) {
            layerContextMenu(idx, globalPos);
        };
        row->onDragOut = [this](int idx) { startLayerDrag(idx); };

        m_layerListLayout->addWidget(row);
        m_layerRows.append(row);
    }
    m_layerListLayout->addStretch(1);
    fitLayerRows();
}

// THE ROWS FIT THE PANEL (2026-11-01, the 2B hand test). Each row's name
// gives way first (LayerNameLabel); a row still wider than the list -
// only at the narrowest panel widths, a folder's or a member's row with a
// depth badge - then narrows its thumbnail, down to kLayerThumbFloor, so
// its badge and lock stay in view. At any ordinary width every thumbnail
// keeps the Figma 40 px.
void StoryboardPage::fitLayerRows()
{
    if (!m_layerListHost || !m_layerListHost->parentWidget())
        return;
    const int avail = m_layerListHost->parentWidget()->width();
    for (QWidget *row : m_layerRows) {
        auto *thumb = row->findChild<QLabel *>(QStringLiteral("layerThumb"));
        if (!thumb || !row->layout())
            continue;
        thumb->setFixedWidth(kLayerThumbWidth);
        row->layout()->invalidate();
        const int over = row->layout()->minimumSize().width() - avail;
        if (over > 0)
            thumb->setFixedWidth(qMax(kLayerThumbFloor, kLayerThumbWidth - over));
    }
}

// Selection-only refresh: the stack structure is unchanged, so restyle the
// EXISTING rows and re-sync the slider/buttons/canvas mirror — with many
// layers the old full rebuild (teardown + N re-scaled thumbnails) on every
// click made the panel flicker and lag.
void StoryboardPage::updateLayerSelectionUi()
{
    refreshMoveBar(); // the active layer may be another: animated or not (batch I-1b)
    Panel *panel = currentPanel();
    if (!panel || panel->layers.isEmpty() || panel != m_layerSelPanel
        || m_layerRows.isEmpty()) {
        rebuildLayerPanel(); // panel/structure changed: full rebuild
        return;
    }
    for (auto it = m_layerSelection.begin(); it != m_layerSelection.end();) {
        if (*it < 0 || *it >= panel->layers.size())
            it = m_layerSelection.erase(it);
        else
            ++it;
    }
    if (m_layerSelection.isEmpty())
        m_layerSelection.insert(
            qBound(0, panel->activeLayerIndex, panel->layers.size() - 1));

    // Same side-state as rebuildLayerPanel: opacity slider (guarded),
    // footer button enables, and the canvas's multi-selection mirror.
    m_updatingLayerUi = true;
    const Layer *active = panel->activeLayer();
    const int pct = active ? activeLayerOpacityPercent(panel) : 100; // keyed when animated (batch I-1)
    if (m_syncLayerOpacity)
        m_syncLayerOpacity(active ? pct : -1);
    m_updatingLayerUi = false;
    syncFrameSelection(); // another layer: its frames are not the ones selected (round FC-a)
    if (m_animatic)
        m_animatic->refreshLayerRow(); // the LAYER row shows the selected layer (batch I-1)
    refreshOnionForDrawing(); // the onion skin is the selected layer's (batch I-2)

    const QVector<int> sel = selectedLayers();
    if (m_layerDeleteButton)
        m_layerDeleteButton->setEnabled(!sel.isEmpty());
    if (m_layerMergeButton)
        m_layerMergeButton->setEnabled(!sel.isEmpty());
    if (m_canvas) {
        QStringList selIds;
        for (int i : sel)
            selIds.append(panel->layers.at(i).id);
        m_canvas->setSelectedLayerIds(selIds);
    }

    for (QWidget *row : m_layerRows) {
        const int i = row->property("layerIndex").toInt();
        if (i < 0 || i >= panel->layers.size()) {
            rebuildLayerPanel(); // stale rows: fall back to the full rebuild
            return;
        }
        auto *frame = static_cast<LayerRowFrame *>(row);
        frame->selected = m_layerSelection.contains(i);
        row->setStyleSheet(layerRowStyle(panel->layers.at(i),
                                         frame->selected));
    }
}

void StoryboardPage::setActiveLayer(int index)
{
    Panel *panel = currentPanel();
    if (!panel || index < 0 || index >= panel->layers.size())
        return;
    m_canvas->commitQuickShape(); // bake a pending shape into the OLD layer
    panel->activeLayerIndex = index;
    m_layerSelection.clear();
    m_layerSelection.insert(index);
    m_layerAnchor = index;
    updateLayerSelectionUi(); // highlight + slider follow the new active layer
    m_canvas->refreshTransformBox(); // Move box follows the new target
}

// Photoshop selection rules: plain click = single select + activate, Shift =
// contiguous range from the anchor, Ctrl = toggle in/out. The pressed row
// always becomes the ACTIVE (drawing) layer.
void StoryboardPage::layerRowClicked(int index, Qt::KeyboardModifiers mods)
{
    Panel *panel = currentPanel();
    if (!panel || index < 0 || index >= panel->layers.size())
        return;
    m_canvas->commitQuickShape();

    if (mods & Qt::ControlModifier) {
        if (m_layerSelection.contains(index)) {
            if (m_layerSelection.size() > 1)
                m_layerSelection.remove(index);
        } else {
            m_layerSelection.insert(index);
        }
        m_layerAnchor = index;
    } else if ((mods & Qt::ShiftModifier) && m_layerAnchor >= 0
               && m_layerAnchor < panel->layers.size()) {
        m_layerSelection.clear();
        const int lo = qMin(m_layerAnchor, index);
        const int hi = qMax(m_layerAnchor, index);
        for (int i = lo; i <= hi; ++i)
            m_layerSelection.insert(i);
    } else {
        m_layerSelection.clear();
        m_layerSelection.insert(index);
        m_layerAnchor = index;
    }

    panel->activeLayerIndex = index;
    updateLayerSelectionUi(); // in place: structure unchanged by a click
    m_canvas->refreshTransformBox(); // Move box follows the new target
}

// Ascending, in-range, non-Background selection — what every layer
// operation acts on.
QVector<int> StoryboardPage::selectedLayers() const
{
    const Panel *panel = currentPanel();
    QVector<int> out;
    if (!panel)
        return out;
    for (int i : m_layerSelection) {
        if (i < 0 || i >= panel->layers.size())
            continue;
        if (panel->layers.at(i).type == QLatin1String("background"))
            continue;
        out.append(i);
    }
    std::sort(out.begin(), out.end());
    return out;
}

void StoryboardPage::layerBeginRename(int index)
{
    Panel *panel = currentPanel();
    if (!panel || index < 0 || index >= panel->layers.size())
        return;
    const int visual = panel->layers.size() - 1 - index;
    QWidget *row = m_layerRows.value(visual);
    if (!row)
        return;
    QLabel *name = row->findChild<QLabel *>(QStringLiteral("layerName"));
    if (!name)
        return;

    // Inline editor over the name label (no dialog). Enter/focus-out
    // commits, Escape cancels; the rebuild replaces the row afterwards.
    QLineEdit *edit = new QLineEdit(panel->layers.at(index).name, row);
    edit->setStyleSheet(SankoTheme::themed("QLineEdit { background: #0f0f0f; color: #ffffff; font-size: 11px;"
        " border: 1px solid %PURPLE%; border-radius: 2px; padding: 0 2px; }"));
    edit->setGeometry(name->geometry().adjusted(-2, -3, 40, 3));
    edit->show();
    edit->setFocus();
    edit->selectAll();

    auto cancelled = std::make_shared<bool>(false);
    QShortcut *escape = new QShortcut(QKeySequence(Qt::Key_Escape), edit);
    escape->setContext(Qt::WidgetShortcut);
    connect(escape, &QShortcut::activated, edit, [edit, cancelled] {
        *cancelled = true;
        edit->clearFocus(); // editingFinished fires; commit is skipped
    });
    connect(edit, &QLineEdit::editingFinished, this, [this, edit, index, cancelled] {
        const QString text = edit->text().trimmed();
        edit->deleteLater();
        Panel *p = currentPanel();
        if (!*cancelled && p && index >= 0 && index < p->layers.size()
            && !text.isEmpty() && p->layers.at(index).name != text) {
            const QVector<Layer> before = p->layers;
            const int beforeActive = p->activeLayerIndex;
            p->layers[index].name = text;
            pushLayerCommand(p, before, beforeActive,
                             QStringLiteral("Rename Layer"));
        }
        rebuildLayerPanel();
    });
}

void StoryboardPage::layerContextMenu(int index, const QPoint &globalPos)
{
    Panel *panel = currentPanel();
    if (!panel || index < 0 || index >= panel->layers.size())
        return;
    // Right-clicking outside the selection re-targets it (Photoshop rule).
    if (!m_layerSelection.contains(index))
        layerRowClicked(index, Qt::NoModifier);

    QMenu menu(this);
    // A switched-off entry is drawn grey (the sankotv-ui skill, "Menus"): without the last two rules the
    // menu's own colour drew it like a live one (hand test 3E, step 6).
    menu.setStyleSheet(QStringLiteral(
        "QMenu { background: #161616; color: #cccccc; border: 1px solid #2a2a2a; }"
        "QMenu::item { padding: 4px 18px; font-size: 11px; }"
        "QMenu::item:selected { background: #262626; color: #ffffff; }"
        "QMenu::item:disabled { color: #5c5c62; }"
        "QMenu::item:disabled:selected { background: transparent; color: #5c5c62; }"));

    QAction *rename = menu.addAction(QStringLiteral("Rename Layer"));
    connect(rename, &QAction::triggered, this,
            [this, index] { layerBeginRename(index); });

    QMenu *colorMenu = menu.addMenu(QStringLiteral("Change Layer Color"));
    struct Tag { const char *name; const char *hex; };
    const Tag tags[] = {{"None", ""},          {"Amber", "#f5a623"},
                        {"Violet", "#7c6ef6"}, {"Red", "#e74c3c"},
                        {"Green", "#2ecc71"},  {"Blue", "#3498db"}};
    for (const Tag &tag : tags) {
        QAction *action = colorMenu->addAction(QString::fromLatin1(tag.name));
        const QString hex = QString::fromLatin1(tag.hex);
        if (!hex.isEmpty()) {
            QPixmap chip(12, 12);
            chip.fill(QColor(hex));
            action->setIcon(QIcon(chip));
        }
        connect(action, &QAction::triggered, this, [this, index, hex] {
            Panel *p = currentPanel();
            if (!p || index < 0 || index >= p->layers.size())
                return;
            const QVector<Layer> before = p->layers;
            const int beforeActive = p->activeLayerIndex;
            p->layers[index].colorTag = hex;
            pushLayerCommand(p, before, beforeActive,
                             QStringLiteral("Change Layer Color"));
            rebuildLayerPanel();
        });
    }
    QAction *custom = colorMenu->addAction(QStringLiteral("Custom..."));
    connect(custom, &QAction::triggered, this,
            [this, index] { layerSetColorTag(index); });

    // Depth... (Phase 2B, Figma 2B-1): reaches a layer on the picture plane,
    // which has no badge. The paper and a folder's member cannot take one;
    // the item says why.
    menu.setToolTipsVisible(true);
    QAction *depth = menu.addAction(QStringLiteral("Depth..."));
    depth->setObjectName(QStringLiteral("layerDepthAction"));
    {
        const Layer &layer = panel->layers.at(index);
        const Layer *folder = panel->groupOf(layer);
        if (layer.type == QLatin1String("background")) {
            depth->setEnabled(false);
            depth->setToolTip(layerdepth::paperTooltip());
        } else if (folder) {
            depth->setEnabled(false);
            depth->setToolTip(layerdepth::memberTooltip(folder->name));
        }
    }
    const QPoint depthAt = globalPos + QPoint(0, 8);
    // Opened after the menu's own click has finished (a popup opened from
    // inside a closing menu's triggered() can be closed by it).
    connect(depth, &QAction::triggered, this, [this, index, depthAt] {
        QTimer::singleShot(0, this, [this, index, depthAt] { layerOpenDepth(index, depthAt); });
    });

    // NEW DRAWING, here too (batch I-2): the LAYER row and its + are there only once a layer
    // has motion or a run, so a project's first run can be started with the pointer as well as
    // with N. On this row's layer, at the playhead.
    // (Not on a 3D layer, round 3B: its one picture is its model's - it has no frames to add.)
    if (!isGroupLayer(panel->layers.at(index)) && panel->layers.at(index).type != QLatin1String("background")
        && !panel->layers.at(index).is3D()) {
        auto onThisLayer = [this, index](bool fromThisOne) {
            Panel *p = currentPanel();
            if (!p || index < 0 || index >= p->layers.size())
                return;
            if (p->activeLayerIndex != index)
                setActiveLayer(index);
            newDrawing(fromThisOne);
        };
        // (The entries' names since the user's note 8, 2026-11-26: New Frame, Duplicate Frame.)
        QAction *freshDrawing = menu.addAction(QStringLiteral("New Frame\tN"));
        freshDrawing->setObjectName(QStringLiteral("layerMenuNewDrawing"));
        connect(freshDrawing, &QAction::triggered, this, [onThisLayer] { onThisLayer(false); });
        QAction *copyDrawing = menu.addAction(QStringLiteral("Duplicate Frame"));
        copyDrawing->setObjectName(QStringLiteral("layerMenuNewDrawingFrom"));
        connect(copyDrawing, &QAction::triggered, this, [onThisLayer] { onThisLayer(true); });
        menu.addSeparator();
    }

    QAction *duplicate = menu.addAction(QStringLiteral("Duplicate Layer"));
    connect(duplicate, &QAction::triggered, this,
            [this] { layerDuplicateSelected(); });

    QAction *duplicateTo =
        menu.addAction(QStringLiteral("Duplicate to Another Panel"));
    duplicateTo->setObjectName(QStringLiteral("layerMenuDuplicateTo"));
    // Greyed on the paper, with why as its tip (the UI tidy-up round; the rule: a greyed entry says why).
    sankoGreyWithReason(&menu, duplicateTo, QStringLiteral("Every panel has its own paper"),
                        panel->layers.at(index).type == QLatin1String("background"));
    connect(duplicateTo, &QAction::triggered, this,
            [this, index] { layerDuplicateToPanel(index); });

    if (isGroupLayer(panel->layers.at(index))) {
        menu.addSeparator();
        QAction *ungroup = menu.addAction(QStringLiteral("Ungroup"));
        connect(ungroup, &QAction::triggered, this,
                [this, index] { layerUngroup(index); });
    }

    // THE 3D LAYER'S OWN ENTRIES (round 3E, 2026-12-01; Figma C3-1 770:757 section 2's menu and section 6;
    // the user's word after hand test 3D): Same Angle as Previous Panel, Replace Model..., Make into
    // Drawing. Each greyed, with why as its tip, where it cannot be done.
    if (panel->layers.at(index).is3D()) {
        const Layer &layer = panel->layers.at(index);
        menu.addSeparator();
        QAction *sameAngle = menu.addAction(QStringLiteral("Same Angle as Previous Panel"));
        sameAngle->setObjectName(QStringLiteral("layerMenuSameAngle"));
        const QString angleWhy = sameAngleRefusal(index);
        sankoGreyWithReason(&menu, sameAngle, angleWhy, !angleWhy.isEmpty());
        connect(sameAngle, &QAction::triggered, this, [this, index] { sameAngleAsPrevious(index); });
        // Round PG (answer 1): its perspective guides, copied once into the Perspective tool's own.
        QAction *copyGuides = menu.addAction(QStringLiteral("Copy as Ordinary Guides"));
        copyGuides->setObjectName(QStringLiteral("layerMenuCopyGuides"));
        const QString guidesWhy = copyGuidesRefusal(index);
        sankoGreyWithReason(&menu, copyGuides, guidesWhy, !guidesWhy.isEmpty());
        connect(copyGuides, &QAction::triggered, this, [this, index] { copyRoomGuides(index); });
        QAction *replace = menu.addAction(QStringLiteral("Replace Model..."));
        replace->setObjectName(QStringLiteral("layerMenuReplaceModel"));
        QAction *drawing = menu.addAction(QStringLiteral("Make into Drawing"));
        drawing->setObjectName(QStringLiteral("layerMenuMakeDrawing"));
        const QString lockedWhy = QStringLiteral("%1 is locked").arg(layer.name);
        sankoGreyWithReason(&menu, replace, lockedWhy, layer.locked);
        sankoGreyWithReason(&menu, drawing, lockedWhy, layer.locked);
        // After the menu's own click has finished: a file dialog opens next.
        connect(replace, &QAction::triggered, this,
                [this, index] { QTimer::singleShot(0, this, [this, index] { replaceModel(index); }); });
        connect(drawing, &QAction::triggered, this, [this, index] { makeIntoDrawing(index); });
    }

    // A 3D LAYER WHOSE MODEL'S FILE IS MISSING (round 3B): the way to point to it again, here as
    // the audio track's menu has Locate Audio File... - and only then.
    if (layerModelMissing(index)) {
        menu.addSeparator();
        QAction *locate = menu.addAction(QStringLiteral("Locate 3D Model File..."));
        locate->setObjectName(QStringLiteral("layerMenuLocateModel"));
        // After the menu's own click has finished: a file dialog opens next.
        connect(locate, &QAction::triggered, this,
                [this, index] { QTimer::singleShot(0, this, [this, index] { locateModelFile(index); }); });
    }

    if (m_clipMenuHookForTest) { // the gate reads it, and its Custom... (COLOUR-1)
        m_clipMenuHookForTest(&menu);
        return;
    }
    menu.exec(globalPos);
}

LayerDepthPopover *StoryboardPage::depthPopoverForTest() const
{
    return m_depthPopover;
}

void StoryboardPage::layerOpenDepth(int index, const QPoint &globalAt)
{
    Panel *panel = currentPanel();
    if (!panel || index < 0 || index >= panel->layers.size())
        return;
    const Layer &layer = panel->layers.at(index);
    // The paper stays on the picture plane; a member's depth is its folder's.
    if (layer.type == QLatin1String("background") || panel->groupOf(layer))
        return;
    if (m_depthPopover)
        m_depthPopover->close();
    const QString layerId = layer.id;
    // Each step starts from the stack as it was before it: the first at the
    // open, every later one at the previous step's end.
    auto before = std::make_shared<QVector<Layer>>(panel->layers);
    auto beforeActive = std::make_shared<int>(panel->activeLayerIndex);
    auto target = [this, panel, layerId]() -> Layer * {
        if (currentPanel() != panel)
            return nullptr;
        for (Layer &l : panel->layers)
            if (l.id == layerId)
                return &l;
        return nullptr;
    };
    auto committed = [before, layerId]() {
        for (const Layer &l : *before)
            if (l.id == layerId)
                return l.parallax;
        return 1.0;
    };
    auto *popover = new LayerDepthPopover(layer.name, layer.parallax, this);
    m_depthPopover = popover;
    // THE EVERY-PANEL BOX (Phase 2C, decision D13): the scene's panels with
    // a layer of exactly this name (a folder matches folders, a layer
    // layers; never the paper), and in how many of the others it sits in a
    // folder - there its own depth is set, and the folder's applies (Q5).
    Scene *scene = currentScene();
    const QString layerName = layer.name;
    const bool isFolder = isGroupLayer(layer);
    auto matchesIn = [layerName, isFolder](const Panel *p) {
        QVector<int> at;
        for (int k = 0; k < p->layers.size(); ++k) {
            const Layer &l = p->layers.at(k);
            if (l.name == layerName && isGroupLayer(l) == isFolder
                && l.type != QLatin1String("background"))
                at << k;
        }
        return at;
    };
    if (scene) {
        int withName = 0, inFolders = 0;
        for (const Panel *p : scene->panels) {
            const QVector<int> at = matchesIn(p);
            if (at.isEmpty())
                continue;
            ++withName;
            if (p != panel)
                for (int k : at)
                    if (p->groupOf(p->layers.at(k))) {
                        ++inFolders;
                        break;
                    }
        }
        popover->setEveryPanel(layerName, scene->number, qMax(1, withName), inFolders);
    }
    // A live value not yet let go: only that is put back on a close. (Once
    // a step is made the stack is the undo history's - an undo while this
    // is open must not be overwritten by it.)
    auto pending = std::make_shared<bool>(false);
    popover->onLive = [this, target, pending](double a) {
        if (Layer *l = target()) {
            l->parallax = a;
            *pending = true;
            refreshLayerCanvas(); // the canvas at once; strip, clip and preview debounced
        }
    };
    QPointer<LayerDepthPopover> box(popover);
    popover->onCommit = [this, panel, scene, matchesIn, box, target, committed, before,
                         beforeActive, pending](double a) {
        *pending = false;
        Layer *l = target();
        if (!l)
            return;
        l->parallax = a;
        const double was = committed();
        // Every panel (Phase 2C): the same depth on that name everywhere in
        // the scene, ONE undo step over all of them.
        struct Other
        {
            Panel *panel;
            QVector<Layer> before;
            int active;
        };
        QVector<Other> others;
        const bool every = box && box->everyPanel() && scene && m_scenes.contains(scene);
        if (every)
            for (Panel *p : scene->panels) {
                if (p == panel)
                    continue;
                const QVector<int> at = matchesIn(p);
                if (at.isEmpty())
                    continue;
                Other o{p, p->layers, p->activeLayerIndex};
                bool changed = false;
                for (int k : at)
                    if (p->layers.at(k).parallax != a) {
                        p->layers[k].parallax = a;
                        changed = true;
                    }
                if (changed)
                    others << o;
            }
        if (a == was && others.isEmpty()) { // back where it started: no step
            refreshLayerCanvas();
            return;
        }
        const QString name = l->name;
        if (others.isEmpty()) {
            pushLayerCommand(panel, *before, *beforeActive, QStringLiteral("Layer Depth"));
        } else if (m_undoStack) {
            const QString text =
                QStringLiteral("Layer Depth (%1 panels)").arg(others.size() + 1);
            auto *step = new QUndoCommand(text);
            new LayerStackCommand(this, panel, *before, *beforeActive, panel->layers,
                                  panel->activeLayerIndex, text, step);
            for (const Other &o : others)
                new LayerStackCommand(this, o.panel, o.before, o.active, o.panel->layers,
                                      o.panel->activeLayerIndex, text, step);
            m_undoStack->push(step);
            for (const Other &o : others) { // their strip thumbnails
                const int idx = scene->panels.indexOf(o.panel);
                if (idx >= 0 && idx < m_panelThumbImages.size())
                    m_panelThumbImages.at(idx)->setPixmap(stripThumbPixmap(o.panel));
            }
        }
        *before = panel->layers;
        *beforeActive = panel->activeLayerIndex;
        rebuildLayerPanel(); // the badge
        refreshLayerCanvas();
        emit documentChanged();
        emit layerDepthEdited({{QStringLiteral("layer"), name},
                               {QStringLiteral("from"), was},
                               {QStringLiteral("to"), a},
                               {QStringLiteral("panels"), int(others.size()) + 1},
                               {QStringLiteral("depthLayers"), panel->depthLayerCount()}});
    };
    // Closed with a live value never let go (the panel changed under it):
    // the depth goes back to its last step.
    popover->onClosed = [this, target, committed, pending] {
        if (!*pending)
            return;
        *pending = false;
        if (Layer *l = target())
            if (l->parallax != committed()) {
                l->parallax = committed();
                refreshLayerCanvas();
            }
    };
    // Ctrl+Z / Ctrl+Y (the UI tidy-up round): it closes - a depth not let go goes back, as on any close - and
    // the page undoes or redoes.
    sankopop::UndoKeys::watch(popover, [this](bool redo) { redo ? editRedo() : editUndo(); });
    popover->popupBelow(globalAt);
}

void StoryboardPage::layerSetColorTag(int index)
{
    Panel *panel = currentPanel();
    if (!panel || index < 0 || index >= panel->layers.size())
        return;
    const QColor start = panel->layers.at(index).colorTag.isEmpty()
        ? QColor(0xf5, 0xa6, 0x23)
        : QColor(panel->layers.at(index).colorTag);
    const QColor color =
        SankoColorPicker::getColor(start, this, QStringLiteral("Layer Color"));
    if (!color.isValid())
        return;
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    panel->layers[index].colorTag = color.name();
    pushLayerCommand(panel, before, beforeActive,
                     QStringLiteral("Change Layer Color"));
    rebuildLayerPanel();
}

void StoryboardPage::layerAdd()
{
    Panel *panel = currentPanel();
    if (!panel)
        return;
    m_canvas->commitQuickShape();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    insertLayerAboveActive(panel);
    pushLayerCommand(panel, before, beforeActive, QStringLiteral("Add Layer"));
    refreshLayerCanvas();
    rebuildLayerPanel();
}

// A new empty "Layer N" above the active row, made active and the only row selected (Add
// Layer, Edit > Paste). No history and no refresh: the caller's.
int StoryboardPage::insertLayerAboveActive(Panel *panel)
{
    // Next free "Layer N": one past the highest number in use — Background +
    // "Layer 1" yields "Layer 2" (the plain size+1 skipped numbers).
    int highest = 0;
    for (const Layer &existing : panel->layers)
        if (existing.name.startsWith(QLatin1String("Layer "))) {
            bool numbered = false;
            const int n = existing.name.mid(6).toInt(&numbered);
            if (numbered)
                highest = qMax(highest, n);
        }
    Layer layer = makeRasterLayer(QStringLiteral("Layer %1").arg(highest + 1),
                                  panel->canvasSize());
    int insertAt = qBound(0, panel->activeLayerIndex + 1, panel->layers.size());
    // Inserting from inside a group joins that group (block stays whole).
    if (panel->activeLayerIndex >= 0
        && panel->activeLayerIndex < panel->layers.size()) {
        const Layer &active = panel->layers.at(panel->activeLayerIndex);
        if (!active.groupId.isEmpty())
            layer.groupId = active.groupId;
    }
    panel->layers.insert(insertAt, layer);
    panel->activeLayerIndex = insertAt;
    m_layerSelection.clear();
    m_layerSelection.insert(insertAt);
    m_layerAnchor = insertAt;
    return insertAt;
}

void StoryboardPage::layerAddImage()
{
    Panel *panel = currentPanel();
    if (!panel || !m_canvas)
        return;
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Import Image Layer"), QString(),
        QStringLiteral("Images (*.png *.jpg *.jpeg *.webp)"));
    if (path.isEmpty())
        return;
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    if (m_canvas->importImage(path)) // inserts + emits layersChanged -> rebuild
        pushLayerCommand(panel, before, beforeActive,
                         QStringLiteral("Import Image Layer"));
}

void StoryboardPage::layerDeleteSelected()
{
    Panel *panel = currentPanel();
    // A selected group row deletes its whole folder (members included);
    // ONE coherent operation and ONE undo entry regardless of selection
    // order or direction.
    const QVector<int> sel = expandGroupBlocks(selectedLayers());
    if (!panel || sel.isEmpty())
        return;
    // NO QUESTION (the user's decision, 2026-11-10). It asked "Permanently delete the
    // selected layer?" - seven times in the trial, each answered Delete within a
    // second - and the deletion is one undo step, so "permanently" was not true.
    m_canvas->commitQuickShape();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;

    int removedBelowActive = 0;
    bool activeRemoved = false;
    // Descending removal keeps every remaining index in `sel` valid, so a
    // bottom-up selection deletes exactly what was selected.
    for (int k = sel.size() - 1; k >= 0; --k) {
        const int idx = sel.at(k);
        if (panel->layers.size() <= 1)
            break; // never delete the last remaining layer
        panel->layers.removeAt(idx);
        if (idx < panel->activeLayerIndex)
            ++removedBelowActive;
        else if (idx == panel->activeLayerIndex)
            activeRemoved = true;
    }
    panel->activeLayerIndex -= removedBelowActive;
    panel->activeLayerIndex =
        qBound(0, panel->activeLayerIndex, panel->layers.size() - 1);
    if (activeRemoved && panel->activeLayerIndex == 0 && panel->layers.size() > 1
        && panel->layers.first().type == QLatin1String("background"))
        panel->activeLayerIndex = 1; // land on a drawing layer, not the paper

    m_layerSelection.clear();
    m_layerSelection.insert(panel->activeLayerIndex);
    m_layerAnchor = panel->activeLayerIndex;
    pushLayerCommand(panel, before, beforeActive,
                     sel.size() == 1 ? QStringLiteral("Delete Layer")
                                     : QStringLiteral("Delete Layers"));
    refreshLayerCanvas();
    rebuildLayerPanel();
    // A Move session holding the deleted layer is stale: drop it (never
    // commit it) and re-lift around the new active layer, so the deleted
    // pixels vanish from the canvas at once.
    m_canvas->resetTransformBox();
}

namespace {
// Round GA-c: a moving group's motion into a member's (or a member's copy's) own keys - below, before layerUngroup.
// `art`: the member's drawn art, stage px (its in-betweens kept within 1 px of where they were by it).
void gacBakeFolderMotion(const Panel &panel, const Layer &folder, Layer &member, int frames, const QRectF &art);
QString gacNames(const QStringList &names);

// KEYS SWITCHED OFF ARE NEVER SWITCHED BACK ON BY GA-c (the user's answer 3 of 2026-12-07): a layer whose keys are kept
// with its Animate off. Where GA-c would give it a key or a group's motion in its keys - into or out of a moving group
// where it needs a key, Ungroup of a moving group, a member's copy that carries the group's motion - it is refused in
// amber, naming the layer, and nothing changes.
bool gacKeysSwitchedOff(const Layer &layer)
{
    return !layer.animate && !layer.keys.isEmpty() && !isGroupLayer(layer)
        && layer.type != QLatin1String("background");
}

QString gacKeysOffNote(const QStringList &names)
{
    return names.size() == 1
        ? names.first() + QStringLiteral(" has keys with Animate off: turn Animate on or delete its keys first")
        : gacNames(names) + QStringLiteral(" have keys with Animate off: turn Animate on or delete their keys first");
}
} // namespace

void StoryboardPage::layerDuplicateSelected()
{
    Panel *panel = currentPanel();
    // Group rows duplicate their whole folder (fresh folder id, members
    // remapped into it).
    const QVector<int> sel = expandGroupBlocks(selectedLayers());
    if (!panel || sel.isEmpty())
        return;
    // KEYS SWITCHED OFF (round GA-c, the user's answer 3 of 2026-12-07): in a mixed selection a member's copy lands
    // outside its group, carrying a moving group's motion in its own keys (below) - refused for a member whose keys are
    // switched off, before anything changes.
    {
        bool mixed = false;
        QSet<QString> copiedFolders;
        for (int idx : sel) {
            const Layer &src = panel->layers.at(idx);
            if (isGroupLayer(src)) {
                copiedFolders.insert(src.id);
                mixed = true;
            } else if (src.groupId != panel->layers.at(sel.first()).groupId) {
                mixed = true;
            }
        }
        QStringList off;
        for (int idx : sel) {
            const Layer &src = panel->layers.at(idx);
            if (mixed && !isGroupLayer(src) && !copiedFolders.contains(src.groupId) && panel->movingFolderOf(src)
                && gacKeysSwitchedOff(src))
                off.prepend(src.name); // as the Layers panel lists them, top first
        }
        if (!off.isEmpty()) {
            sayWarning(gacKeysOffNote(off));
            return;
        }
    }
    m_canvas->commitQuickShape();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;

    // Copies (deep image copy, fresh id) land as one block
    // directly above the topmost selected item, keeping relative order.
    // Copies stay inside a parent group only when the whole selection lives
    // in that one group (keeps member blocks contiguous under their folder).
    QString commonGroup =
        panel->layers.at(sel.first()).groupId; // may be empty
    bool sameGroup = true;
    for (int idx : sel) {
        const Layer &src = panel->layers.at(idx);
        if (isGroupLayer(src) || src.groupId != commonGroup) {
            sameGroup = false;
            break;
        }
    }
    int insertAt = sel.last() + 1;
    // A mixed selection's copies land at root (below): when the topmost item is a member of a folder not copied,
    // above that folder's row - not between its members (round GA-c: they landed inside its block, a root layer
    // among another folder's members).
    if (!sameGroup && !isGroupLayer(panel->layers.at(sel.last()))) {
        const QString inside = panel->layers.at(sel.last()).groupId;
        if (!inside.isEmpty())
            for (int i = sel.last() + 1; i < panel->layers.size(); ++i)
                if (panel->layers.at(i).id == inside && isGroupLayer(panel->layers.at(i))) {
                    insertAt = i + 1;
                    break;
                }
    }
    QHash<QString, QString> groupRemap; // old folder id -> new folder id
    QVector<Layer> copies;
    copies.reserve(sel.size());
    for (int idx : sel) {
        Layer copy = panel->layers.at(idx);
        copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!copy.image.isNull())
            copy.image = copy.image.copy();
        copy.name = copy.name + QStringLiteral(" copy");
        if (isGroupLayer(panel->layers.at(idx)))
            groupRemap.insert(panel->layers.at(idx).id, copy.id);
        copies.append(copy);
    }
    const int frames = shotcam::panelFrames(*panel, cameraFps());
    for (int k = 0; k < copies.size(); ++k) {
        Layer &copy = copies[k];
        if (groupRemap.contains(copy.groupId)) {
            copy.groupId = groupRemap.value(copy.groupId); // copied folder
        } else if (!sameGroup) {
            // A MEMBER'S COPY OUTSIDE ITS MOVING GROUP (round GA-c; Figma GA-3 826:757 section 5, the user's answer 4
            // of 2026-12-07): it carries the group's motion in its own keys, so it matches the original in every frame
            // (within 1 px between its keys: the user's answer 1).
            if (const Layer *folder = panel->movingFolderOf(copy))
                gacBakeFolderMotion(*panel, *folder, copy, frames,
                                    QRectF(m_canvas->artBoundsOf(panel->layers.at(sel.at(k)))));
            copy.groupId.clear(); // mixed selection -> copies land at root
        }
    }
    for (int k = 0; k < copies.size(); ++k)
        panel->layers.insert(insertAt + k, copies.at(k));

    m_layerSelection.clear();
    for (int k = 0; k < copies.size(); ++k)
        m_layerSelection.insert(insertAt + k);
    panel->activeLayerIndex = insertAt + copies.size() - 1;
    m_layerAnchor = panel->activeLayerIndex;
    pushLayerCommand(panel, before, beforeActive,
                     QStringLiteral("Duplicate Layer"));
    refreshLayerCanvas();
    rebuildLayerPanel();
}

// Real deep copy into another panel. A group row copies its whole folder —
// members included — as independent layers.
void StoryboardPage::layerDuplicateToPanel(int index)
{
    Panel *panel = currentPanel();
    if (!panel || index < 0 || index >= panel->layers.size())
        return;
    const Layer &source = panel->layers.at(index);
    if (source.type == QLatin1String("background"))
        return;
    // Keys switched off on a member of a moving group (round GA-c, the user's answer 3): refused before the panel is
    // asked for (duplicateLayerToPanelCore says it too).
    if (!isGroupLayer(source) && panel->movingFolderOf(source) && gacKeysSwitchedOff(source)) {
        sayWarning(gacKeysOffNote({source.name}));
        return;
    }

    QStringList labels;
    QVector<Panel *> targets;
    for (Scene *scene : m_scenes)
        for (int p = 0; p < scene->panels.size(); ++p) {
            Panel *target = scene->panels.at(p);
            if (target == panel)
                continue;
            labels << QStringLiteral("Scene %1 — Panel %2")
                          .arg(scene->number)
                          .arg(p + 1);
            targets.append(target);
        }
    if (targets.isEmpty()) {
        QMessageBox::information(
            this, QStringLiteral("Duplicate Layer"),
            QStringLiteral("There is no other panel to duplicate this layer into."));
        return;
    }
    bool ok = false;
    const QString choice = QInputDialog::getItem(
        this, QStringLiteral("Duplicate to Another Panel"),
        QStringLiteral("Copy \"%1\" into:").arg(source.name), labels, 0,
        false, &ok);
    if (!ok)
        return;
    duplicateLayerToPanelCore(index, targets.at(labels.indexOf(choice)));
}

bool StoryboardPage::duplicateLayerToPanelCore(int index, Panel *target)
{
    Panel *panel = currentPanel();
    if (!panel || !target || target == panel || index < 0
        || index >= panel->layers.size())
        return false;
    const Layer &source = panel->layers.at(index);
    if (source.type == QLatin1String("background"))
        return false;
    // KEYS SWITCHED OFF (round GA-c, the user's answer 3 of 2026-12-07): a member's copy carries its moving group's motion
    // in its own keys (below) - refused for a member whose keys are switched off; nothing changes.
    if (!isGroupLayer(source) && panel->movingFolderOf(source) && gacKeysSwitchedOff(source)) {
        sayWarning(gacKeysOffNote({source.name}));
        return false;
    }

    const QVector<Layer> before = target->layers;
    const int beforeActive = target->activeLayerIndex;
    // A 3D LAYER ON ANOTHER STAGE (round 3B): its picture is its model drawn for a stage, so on a
    // panel whose stage is another size or lies otherwise it is drawn again for that one. (When it
    // cannot be - the model's file missing - the copy keeps the picture it had, as a drawing would.)
    const bool otherStage = target->canvasSize() != panel->canvasSize() || target->frameAt() != panel->frameAt();
    bool drew3D = false;
    auto fit3D = [&](Layer &copy) {
        if (copy.is3D() && otherStage) {
            layer3d::Host::instance().draw(&copy, *target);
            drew3D = true;
        }
    };
    if (isGroupLayer(source)) {
        // Whole folder: every member copied (fresh ids, independent pixels)
        // in relative order, remapped under a fresh folder id; the folder row
        // lands directly above its members, frontmost in the target panel.
        Layer folder = source;
        folder.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        for (const Layer &member : panel->layers) {
            if (member.groupId != source.id)
                continue;
            Layer copy = member;
            copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            copy.groupId = folder.id;
            copy.image = copy.image.copy(); // REAL copy, independent pixels
            fit3D(copy);
            target->layers.append(copy);
        }
        target->layers.append(folder);
        pushLayerCommand(target, before, beforeActive,
                         QStringLiteral("Duplicate Group to Panel"));
    } else {
        Layer copy = source;
        copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        // A member of a moving group (round GA-c; Figma GA-3 section 5, the user's answer 4 of 2026-12-07): the copy
        // lands at the target's root, carrying the group's motion in its own keys - the original's look in every frame
        // (within 1 px between its keys: the user's answer 1).
        if (const Layer *folder = panel->movingFolderOf(source))
            gacBakeFolderMotion(*panel, *folder, copy, shotcam::panelFrames(*panel, cameraFps()),
                                QRectF(m_canvas->artBoundsOf(source)));
        copy.groupId.clear();
        copy.image = copy.image.copy(); // REAL copy, independent pixels
        fit3D(copy);
        target->layers.append(copy);    // frontmost in the target panel
        pushLayerCommand(target, before, beforeActive,
                         QStringLiteral("Duplicate Layer to Panel"));
    }
    if (drew3D)
        layer3d::Host::instance().rest();
    if (Scene *scene = currentScene()) {
        const int idx = scene->panels.indexOf(target);
        if (idx >= 0 && idx < m_panelThumbImages.size())
            m_panelThumbImages.at(idx)->setPixmap(stripThumbPixmap(target));
    }
    if (m_animatic)
        m_animatic->refreshThumbnails(); // the target's clip changed too
    return true;
}

// Shared core of Merge and Group: flatten the given ascending indices into
// the LOWEST one (respecting per-layer opacity), optionally renaming it.
void StoryboardPage::mergeLayerIndices(const QVector<int> &rawIndices,
                                       const QString &newName)
{
    Panel *panel = currentPanel();
    // Merging flattens PIXELS: group folder rows can never take part.
    QVector<int> indices;
    for (int idx : rawIndices)
        if (idx >= 0 && idx < (panel ? panel->layers.size() : 0)
            && !isGroupLayer(panel->layers.at(idx)))
            indices.append(idx);
    if (!panel || indices.size() < 2)
        return;
    // LAYER MOTION (batch I-1): a merge flattens pixels as drawn, and a layer's motion is not
    // in them - so a layer with motion (Animate on, or keys kept) is not merged; the note
    // says which, and how. Nothing changes.
    for (int idx : indices) {
        const Layer &layer = panel->layers.at(idx);
        if (layer.hasMotionData() && layer.type != QLatin1String("background")) {
            sayWarning(QStringLiteral("Merge Layers: “%1” has motion, which a merge would lose. "
                                   "Delete its keys and switch its Animate off first, or keep the layers apart.")
                        .arg(layer.name));
            return;
        }
    }
    // A 3D LAYER (round 3B): a merge would paint drawings into its model's picture, or leave a
    // drawing where the model was - so a 3D layer is not merged; the note says which. Nothing
    // changes.
    for (int idx : indices) {
        const Layer &layer = panel->layers.at(idx);
        if (layer.is3D()) {
            sayWarning(QStringLiteral("Merge Layers: “%1” is a 3D layer, and a merge would leave only a flat "
                                   "picture of it. Keep the layers apart.")
                        .arg(layer.name));
            return;
        }
    }
    // A RUN OF DRAWINGS (batch I-2): a merge flattens one picture, and a run is several - so a
    // layer with more than one drawing is not merged; the note says which. Nothing changes.
    for (int idx : indices) {
        const Layer &layer = panel->layers.at(idx);
        if (panel->layerHasRun(layer)) {
            sayWarning(QStringLiteral("Merge Layers: “%1” has %2 frames, and a merge would keep only one. "
                                   "Keep the layers apart.")
                        .arg(layer.name)
                        .arg(layer.drawingCount()));
            return;
        }
    }
    m_canvas->commitQuickShape();
    // An in-flight Move drag lands in the pre-merge layers BEFORE the merge
    // snapshot; the session left lifted here goes stale below and is dropped.
    m_canvas->refreshTransformBox();
    const QVector<Layer> beforeStack = panel->layers;
    const int beforeActive = panel->activeLayerIndex;

    const int targetIdx = indices.first();
    Layer &target = panel->layers[targetIdx];
    target.image.detach(); // never bake into the undo snapshot's shared handle
    QPainter painter(&target.image);
    for (int k = 1; k < indices.size(); ++k) {
        const Layer &top = panel->layers.at(indices.at(k));
        painter.setOpacity(qBound(0.0, top.opacity, 1.0));
        painter.drawImage(0, 0, top.image);
    }
    painter.end();
    if (!newName.isEmpty())
        target.name = newName;

    for (int k = indices.size() - 1; k >= 1; --k)
        panel->layers.removeAt(indices.at(k));

    panel->activeLayerIndex = targetIdx;
    m_layerSelection.clear();
    m_layerSelection.insert(targetIdx);
    m_layerAnchor = targetIdx;
    pushLayerCommand(panel, beforeStack, beforeActive,
                     QStringLiteral("Merge Layers"));
    refreshLayerCanvas();
    rebuildLayerPanel();
    m_canvas->resetTransformBox(); // the box re-wraps the merged layer
}

void StoryboardPage::layerMergeSelected()
{
    Panel *panel = currentPanel();
    const QVector<int> sel = selectedLayers();
    if (!panel || sel.isEmpty())
        return;

    if (sel.size() >= 2) {
        mergeLayerIndices(sel, QString());
        return;
    }

    // Single selection: merge down into the layer directly beneath.
    const int idx = sel.first();
    if (idx <= 0
        || panel->layers.at(idx - 1).type == QLatin1String("background"))
        return; // nothing beneath / don't bake art into the paper
    mergeLayerIndices(QVector<int>{idx - 1, idx}, QString());
}

// Group = FOLDER: the selected layers move into a new expandable group
// entry, each keeping its own pixels/settings. One level deep (a folder
// cannot hold another folder); layers already inside a folder move into the
// new one.
void StoryboardPage::layerGroupSelected()
{
    Panel *panel = currentPanel();
    if (!panel)
        return;
    QVector<int> sel;
    for (int idx : selectedLayers())
        if (!isGroupLayer(panel->layers.at(idx)))
            sel.append(idx);
    if (sel.isEmpty())
        return;
    m_canvas->commitQuickShape();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;

    // Pull the selected layers out (descending keeps indices valid),
    // preserving their relative order.
    QVector<Layer> members;
    for (int k = sel.size() - 1; k >= 0; --k)
        members.prepend(panel->layers.takeAt(sel.at(k)));

    Layer group;
    group.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    group.type = QStringLiteral("group");
    group.image = QImage(); // folders own no pixels
    group.tiles.reset();
    int groupNumber = 1;
    for (const Layer &layer : panel->layers)
        if (isGroupLayer(layer))
            ++groupNumber;
    group.name = QStringLiteral("Group %1").arg(groupNumber);
    for (Layer &member : members)
        member.groupId = group.id;

    // The block reassembles where the topmost selected layer used to be,
    // members first, folder row directly above them.
    const int insertAt =
        qBound(1, sel.last() - int(sel.size()) + 1, panel->layers.size());
    for (int k = 0; k < members.size(); ++k)
        panel->layers.insert(insertAt + k, members.at(k));
    const int groupIdx = insertAt + members.size();
    panel->layers.insert(groupIdx, group);

    panel->activeLayerIndex = groupIdx;
    m_layerSelection.clear();
    m_layerSelection.insert(groupIdx);
    m_layerAnchor = groupIdx;
    pushLayerCommand(panel, before, beforeActive,
                     QStringLiteral("Group Layers"));
    refreshLayerCanvas();
    rebuildLayerPanel();
}

// Dissolve a folder: members stay in place, back at root.
// --- A GROUP'S MOTION KEPT WHEN A LAYER CHANGES GROUP (group animation round GA-c) -----------------------------------
// Figma GA-3 826:757 sections 3 to 5, with the user's answers 2 to 4 of 2026-12-07. Each keeps the picture: what a layer
// looked like through its old group (or none), it looks like through its new one (or none) - by the one chain,
// Panel::motionAt (own, then the group's).
namespace {

// The same place for every point: a pose that changes nothing against the identity (a group at rest), say.
bool gacSameMotion(const QTransform &a, const QTransform &b)
{
    return qAbs(a.m11() - b.m11()) < 1e-9 && qAbs(a.m12() - b.m12()) < 1e-9 && qAbs(a.m21() - b.m21()) < 1e-9
        && qAbs(a.m22() - b.m22()) < 1e-9 && qAbs(a.dx() - b.dx()) < 1e-6 && qAbs(a.dy() - b.dy()) < 1e-6;
}

// The ease of the move that runs on from `at`: the key at or before it (before them all, the first key's).
shotcam::Ease gacEaseFrom(const QVector<shotcam::LayerKey> &keys, double at)
{
    const shotcam::LayerKey *found = nullptr;
    for (const shotcam::LayerKey &k : keys)
        if (k.at <= at && (!found || k.at >= found->at))
            found = &k;
    if (!found)
        for (const shotcam::LayerKey &k : keys)
            if (!found || k.at < found->at)
                found = &k;
    return found ? found->ease : shotcam::Ease::EaseInOut;
}

// THE GROUP'S MOTION INTO A MEMBER'S OWN KEYS (Ungroup, section 4; a member's copy landing outside the group, section
// 5 and the user's answer 4): drawn by its own keys alone, the member is where its own and the group's put it. With no
// keys of its own it takes the group's keys, eases and motion centre (and its cross) - the same in every frame. With
// keys of its own: a key wherever either had one (the user's answer 3 (a)) - exact at every key; between them each
// in-between is on the ease of the motion that changes over it (the group's where both do), about the GROUP's motion
// centre, so that the group's own swing stays exact and only the member's own move, carried round by the group's turn,
// would be drawn on a straight line instead of the arc - so between them a key is added wherever the member would
// otherwise be drawn more than 1 px from where it was, the fewest that do it (the user's answer 1 of 2026-12-07;
// gacKeysWithinPixel). Its cross stays on the same point of its art. Its opacity: its own x the folder's Opacity x the
// group's keyed opacity. `member` may be a copy; `frames`: the panel's; `art`: the member's drawn art, stage px.
//
// The pose that draws the member, by its own keys alone about `pivot` (the group's motion centre, stage px), where its
// own pose and then the group's draw it at `at`.
shotcam::LayerPose gacCompositePose(const Panel &panel, const Layer &member, const Layer &folder, double at,
                                    const QPointF &pivot)
{
    const shotcam::LayerPose own = panel.layerPoseAt(member, at);
    const shotcam::LayerPose group = panel.layerPoseAt(folder, at);
    const QTransform chain = panel.motionOf(member, own) * panel.motionOf(folder, group); // own, then the group's
    shotcam::LayerPose pose;
    pose.rotation = own.rotation + group.rotation;
    pose.scale = own.scale * group.scale;
    const QPointF d = chain.map(pivot) - pivot;
    pose.dx = d.x();
    pose.dy = d.y();
    pose.opacity = qBound(0.0, own.opacity, 1.0) * qBound(0.0, folder.opacity, 1.0) * qBound(0.0, group.opacity, 1.0);
    return pose;
}

// NO FRAME MORE THAN 1 PX FROM WHERE IT WAS (round GA-c, the user's answer 1 of 2026-12-07: "Between its keys, a layer
// gets a key wherever it would otherwise be more than 1 px from where it was before Ungroup, so every frame is within
// 1 px, with the fewest keys that do it"). Between each two of `keys` (the member's keys made at both sets' frames, about
// `pivot`), the fewest keys are added that draw every frame between them within 1 px of where `was` (the member as it
// was: its own pose, then `folder`'s) drew it. How far: the farthest corner of its art (`art`, stage px) - no pixel of
// the art is farther. An added key sits on a frame, exactly where the member was there; each stretch takes whichever of
// the five eases fits (its own first). Found exactly, by the fewest keys to each frame in turn (a shortest path through
// the frames between the two keys), never by trying until a time is up.
// OPACITY GETS THE SAME RULE (round GA-c3, the user's answer 1 of 2026-12-07 23:21: "After Ungroup, and for a copy that
// carries a group's motion, a layer gets extra keys only where its opacity between keys would otherwise differ by more
// than 1 % from before, with the fewest keys that do it"): a stretch fits only when every frame between is also drawn
// with an opacity within 1 % - one point of the Opacity slider, 0.01 - of the opacity it was drawn with (its own x the
// folder's Opacity x the group's keyed opacity, gacCompositePose). The product of two straight lines is not a straight
// line, so a fade in both needs keys between. A layer with no art has no position to keep: its opacity only.
void gacKeysWithinPixel(const Panel &panel, const Layer &was, const Layer &folder, QVector<shotcam::LayerKey> &keys,
                        const QPointF &pivot, int frames, const QRectF &art)
{
    if (keys.size() < 2)
        return;
    frames = qMax(1, frames);
    const QPointF corners[4] = {art.topLeft(), art.topRight(), art.bottomLeft(), art.bottomRight()};
    QVector<QTransform> wasAt(frames);
    QVector<double> wasOpacity(frames);
    for (int f = 0; f < frames; ++f) {
        const double at = shotcam::panelAt(f, frames);
        wasAt[f] = panel.ownMotionAt(was, at) * panel.motionOf(folder, panel.layerPoseAt(folder, at));
        wasOpacity[f] = gacCompositePose(panel, was, folder, at, pivot).opacity;
    }
    auto within = [&](const QTransform &now, int f) {
        if (art.isEmpty())
            return true;
        for (const QPointF &c : corners)
            if (QLineF(now.map(c), wasAt.at(f).map(c)).length() > 1.0)
                return false;
        return true;
    };
    // Every one of `between` (frames) drawn within 1 px, and with an opacity within 1 %, by the stretch from `a` (its
    // ease `e`) to `b` alone.
    auto stretchFits = [&](shotcam::LayerKey a, const shotcam::LayerKey &b, shotcam::Ease e, const QVector<int> &between) {
        a.ease = e;
        const QVector<shotcam::LayerKey> pair{a, b};
        auto fits = [&](int f) {
            const shotcam::LayerPose pose = shotcam::poseFromKeys(pair, shotcam::panelAt(f, frames), 1.0);
            if (qAbs(qBound(0.0, pose.opacity, 1.0) - wasOpacity.at(f)) > 0.01 + 1e-9)
                return false;
            return within(layerPoseTransform(pivot, pose), f);
        };
        if (!between.isEmpty() && !fits(between.at(between.size() / 2)))
            return false; // a stretch too long mostly fails in its middle: asked first
        for (int f : between)
            if (!fits(f))
                return false;
        return true;
    };
    const shotcam::Ease eases[] = {shotcam::Ease::Linear, shotcam::Ease::EaseInOut, shotcam::Ease::EaseIn,
                                   shotcam::Ease::EaseOut, shotcam::Ease::Hold};
    QVector<shotcam::LayerKey> out;
    for (int i = 0; i + 1 < keys.size(); ++i) {
        const shotcam::LayerKey &start = keys.at(i), &end = keys.at(i + 1);
        // The frames between the two keys, each a place for a key exactly where the member was there. Node 0 is `start`,
        // node j (1..m) the j-th frame between, node m + 1 `end`.
        QVector<int> inner;
        for (int f = 0; f < frames; ++f) {
            const double at = shotcam::panelAt(f, frames);
            if (at > start.at && at < end.at)
                inner << f;
        }
        QVector<shotcam::LayerKey> nodes{start};
        for (int f : inner) {
            shotcam::LayerKey k;
            k.at = shotcam::panelAt(f, frames);
            k.pose = gacCompositePose(panel, was, folder, k.at, pivot);
            k.ease = start.ease;
            nodes << k;
        }
        nodes << end;
        const int n = int(nodes.size());
        auto fitWith = [&](int u, int v, shotcam::Ease *ease) {
            const QVector<int> between = inner.mid(u, v - u - 1);
            if (stretchFits(nodes.at(u), nodes.at(v), nodes.at(u).ease, between)) {
                *ease = nodes.at(u).ease;
                return true;
            }
            for (shotcam::Ease e : eases)
                if (e != nodes.at(u).ease && stretchFits(nodes.at(u), nodes.at(v), e, between)) {
                    *ease = e;
                    return true;
                }
            return false;
        };
        // fewest[v]: the fewest stretches from `start` to node v, each within 1 px and 1 %; from[v] the node before it,
        // and easeTo[v] the ease of that stretch. Two neighbouring nodes always fit (no frame between them).
        QVector<int> fewest(n, INT_MAX), from(n, -1);
        QVector<shotcam::Ease> easeTo(n, start.ease);
        fewest[0] = 0;
        for (int v = 1; v < n; ++v)
            for (int u = 0; u < v; ++u) {
                if (fewest.at(u) == INT_MAX || fewest.at(u) + 1 >= fewest.at(v))
                    continue;
                shotcam::Ease e = start.ease;
                if (fitWith(u, v, &e)) {
                    fewest[v] = fewest.at(u) + 1;
                    from[v] = u;
                    easeTo[v] = e;
                }
            }
        QVector<int> path{n - 1};
        while (path.first() > 0 && from.at(path.first()) >= 0)
            path.prepend(from.at(path.first()));
        for (int j = 0; j + 1 < path.size(); ++j) {
            shotcam::LayerKey k = nodes.at(path.at(j));
            k.ease = easeTo.at(path.at(j + 1));
            out << k;
        }
    }
    out << keys.last();
    keys = out;
}

void gacBakeFolderMotion(const Panel &panel, const Layer &folder, Layer &member, int frames, const QRectF &art)
{
    if (!folder.folderMoves() || isGroupLayer(member) || member.type == QLatin1String("background"))
        return;
    const double folderOpacity = qBound(0.0, folder.opacity, 1.0);
    if (!member.moves()) {
        const double own = qBound(0.0, member.opacity, 1.0);
        member.keys = folder.keys;
        for (shotcam::LayerKey &k : member.keys)
            k.pose.opacity = own * folderOpacity * qBound(0.0, k.pose.opacity, 1.0);
        member.pivot = folder.pivot;
        member.posingPivot = folder.posingPivot;
        member.posingPivotSet = folder.posingPivotSet;
        member.animate = true;
        return;
    }
    auto frameOf = [frames](double at) {
        shotcam::LayerKey k;
        k.at = at;
        return layerKeyFrame(k, frames);
    };
    QVector<double> places; // by frame, the group's place first
    auto add = [&](double at) {
        for (double p : places)
            if (frameOf(p) == frameOf(at))
                return;
        places.append(at);
    };
    for (const shotcam::LayerKey &k : folder.keys)
        add(k.at);
    for (const shotcam::LayerKey &k : member.keys)
        add(k.at);
    std::sort(places.begin(), places.end());
    const QPointF pivot = panel.pivotOnStage(folder); // the keys' new motion centre: the group's
    QVector<shotcam::LayerKey> keys;
    keys.reserve(places.size());
    for (int i = 0; i < places.size(); ++i) {
        const double at = places.at(i);
        const shotcam::LayerPose own = panel.layerPoseAt(member, at);
        const shotcam::LayerPose group = panel.layerPoseAt(folder, at);
        shotcam::LayerKey key;
        key.at = at;
        key.pose = gacCompositePose(panel, member, folder, at, pivot);
        key.ease = gacEaseFrom(member.keys, at);
        if (i + 1 < places.size()) {
            const double next = places.at(i + 1);
            const bool groupChanges = panel.layerPoseAt(folder, next) != group;
            const bool ownChanges = panel.layerPoseAt(member, next) != own;
            if (groupChanges || !ownChanges)
                key.ease = gacEaseFrom(folder.keys, at);
        }
        keys.append(key);
    }
    gacKeysWithinPixel(panel, member, folder, keys, pivot, frames, art); // `member` still as it was drawn
    member.keys = keys;
    if (!member.posingPivotSet) { // the cross on the point of the art it was on (frame space)
        member.posingPivot = member.pivot;
        member.posingPivotSet = true;
    }
    member.pivot = folder.pivot;
}

// A LAYER INTO OR OUT OF A MOVING GROUP (section 3; GA-1's answer 3, the user's answer 2 of 2026-12-07): the pose at
// `at`, about `pivot` (stage px), that keeps the layer where it is - its own pose there, then its old group's, undone by
// its new group's. False when the two groups put it in the same place there (the group at rest, or neither moving):
// then it gets no key.
bool gacPoseKeepingPlace(const Panel &panel, const Layer &layer, const Layer *oldFolder, const Layer *newFolder,
                         double at, const QPointF &pivot, shotcam::LayerPose *pose)
{
    const bool oldMoves = oldFolder && oldFolder->folderMoves();
    const bool newMoves = newFolder && newFolder->folderMoves();
    const shotcam::LayerPose gOld = oldMoves ? panel.layerPoseAt(*oldFolder, at) : shotcam::LayerPose();
    const shotcam::LayerPose gNew = newMoves ? panel.layerPoseAt(*newFolder, at) : shotcam::LayerPose();
    const QTransform tOld = oldMoves ? panel.motionOf(*oldFolder, gOld) : QTransform();
    const QTransform tNew = newMoves ? panel.motionOf(*newFolder, gNew) : QTransform();
    if (gacSameMotion(tOld, tNew))
        return false;
    bool invertible = false;
    const QTransform undoNew = tNew.inverted(&invertible);
    if (!invertible || gNew.scale == 0.0)
        return false; // a group sized to nothing there: no place to keep
    shotcam::LayerPose own;
    own.opacity = layer.opacity;
    QTransform ownT;
    if (layer.moves()) {
        own = panel.layerPoseAt(layer, at);
        ownT = panel.motionOf(layer, own);
    }
    const QTransform keep = ownT * tOld * undoNew;
    pose->rotation = own.rotation + gOld.rotation - gNew.rotation;
    pose->scale = own.scale * gOld.scale / gNew.scale;
    pose->opacity = own.opacity;
    const QPointF d = keep.map(pivot) - pivot;
    pose->dx = d.x();
    pose->dy = d.y();
    return true;
}

// "shine", "shine and star", "shine, star and moon".
QString gacNames(const QStringList &names)
{
    if (names.size() <= 1)
        return names.value(0);
    return QStringList(names.mid(0, names.size() - 1)).join(QStringLiteral(", ")) + QStringLiteral(" and ")
        + names.last();
}

} // namespace

void StoryboardPage::layerUngroup(int groupIndex)
{
    Panel *panel = currentPanel();
    if (!panel || groupIndex < 0 || groupIndex >= panel->layers.size()
        || !isGroupLayer(panel->layers.at(groupIndex)))
        return;
    // KEYS SWITCHED OFF (round GA-c, the user's answer 3 of 2026-12-07): a moving group's motion would go into each
    // member's own keys (below) - refused while a member's keys are switched off; nothing changes.
    if (panel->layers.at(groupIndex).folderMoves()) {
        QStringList off;
        for (const Layer &member : panel->layers)
            if (member.groupId == panel->layers.at(groupIndex).id && gacKeysSwitchedOff(member))
                off.prepend(member.name); // as the Layers panel lists them, top first
        if (!off.isEmpty()) {
            sayWarning(gacKeysOffNote(off));
            return;
        }
    }
    m_canvas->commitQuickShape();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;

    const QString groupId = panel->layers.at(groupIndex).id;
    // A MOVING GROUP'S MOTION GOES INTO ITS LAYERS' OWN KEYS (round GA-c; Figma GA-3 826:757 section 4, the user's
    // answer 3 (a) of 2026-12-07): each looks as it did in every frame - the group's keys, eases and motion centre for
    // a layer with no keys of its own, keys at both sets' frames for one with its own; the group's opacity keys and the
    // folder's Opacity in each layer's opacity. Baked from the panel as it was (the folder still there), in this step.
    const Layer folder = panel->layers.at(groupIndex);
    QStringList baked;
    if (folder.folderMoves()) {
        const int frames = shotcam::panelFrames(*panel, cameraFps());
        for (Layer &member : panel->layers) // each read whole before its keys are written; the folder is a copy
            if (member.groupId == groupId && !isGroupLayer(member) && member.type != QLatin1String("background")) {
                gacBakeFolderMotion(*panel, folder, member, frames, QRectF(m_canvas->artBoundsOf(member)));
                baked << member.name;
            }
    }
    panel->layers.removeAt(groupIndex);
    for (Layer &layer : panel->layers)
        if (layer.groupId == groupId)
            layer.groupId.clear();

    panel->activeLayerIndex =
        qBound(0, panel->activeLayerIndex, panel->layers.size() - 1);
    m_layerSelection.clear();
    m_layerSelection.insert(panel->activeLayerIndex);
    m_layerAnchor = panel->activeLayerIndex;
    pushLayerCommand(panel, before, beforeActive, QStringLiteral("Ungroup"));
    if (!baked.isEmpty()) { // GA-3 section 4: the bar says it (grey)
        std::reverse(baked.begin(), baked.end()); // as the Layers panel lists them, top first
        sayNote(QStringLiteral("Ungroup  ") + QChar(0x00B7) + QStringLiteral("  %1's motion is now in the keys of %2")
                                                               .arg(folder.name, gacNames(baked)));
        m_canvas->refreshTransformBox();
    }
    refreshLayerCanvas();
    rebuildLayerPanel();
    if (!baked.isEmpty())
        refreshLayerMotionUi();
}

void StoryboardPage::layerClearSelected()
{
    Panel *panel = currentPanel();
    const QVector<int> sel = selectedLayers();
    if (!panel || sel.isEmpty())
        return;
    m_canvas->commitQuickShape();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    bool cleared = false;
    QString kept3D;
    for (int idx : sel) {
        Layer &layer = panel->layers[idx];
        if (layer.locked || isGroupLayer(layer))
            continue; // locked layers keep their pixels; folders have none
        if (layer.is3D()) { // round 3B: its pixels are its model's picture - Delete removes the layer
            kept3D = layer.name;
            continue;
        }
        // Fresh transparent buffer AT THE PANEL'S SIZE. This used to be the
        // hard-960x540 replacement invisible to a grep for the literal: a
        // Clear in any other-sized project would have swapped the layer for
        // a wrong-sized one.
        layer.image = makeLayerImage(panel->canvasSize());
        cleared = true;
    }
    if (!kept3D.isEmpty())
        sayWarning(QStringLiteral("Clear Layer: %1 is a 3D layer, whose picture is its model's. Delete the layer "
                                  "to take it away.")
                       .arg(kept3D));
    if (!cleared)
        return;
    pushLayerCommand(panel, before, beforeActive,
                     QStringLiteral("Clear Layer"));
    refreshLayerCanvas();
    rebuildLayerPanel();
}

// Drag-reorder: move the ascending source indices as ONE block whose first
// layer lands at `insertAt` (a gap in the PRE-move list, ascending model
// coordinates); relative order inside the block is preserved. The block can
// never land beneath the Background layer.
void StoryboardPage::layerMoveTo(const QVector<int> &rawSources, int insertAt)
{
    Panel *panel = currentPanel();
    // Dragging a folder row moves the whole block (members + folder).
    const QVector<int> sources = expandGroupBlocks(rawSources);
    if (!panel || sources.isEmpty())
        return;
    m_canvas->commitQuickShape();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;

    const QString activeId = panel->activeLayer() ? panel->activeLayer()->id
                                                  : QString();
    bool movingGroupRow = false;
    for (int src : sources)
        if (src >= 0 && src < panel->layers.size()
            && isGroupLayer(panel->layers.at(src)))
            movingGroupRow = true;

    QVector<Layer> moved;
    moved.reserve(sources.size());
    int adjustedInsert = insertAt;
    for (int k = sources.size() - 1; k >= 0; --k) {
        const int src = sources.at(k);
        if (src < 0 || src >= panel->layers.size())
            continue;
        moved.prepend(panel->layers.takeAt(src));
        if (src < insertAt)
            --adjustedInsert;
    }
    if (moved.isEmpty())
        return;
    const bool hasBackground = !panel->layers.isEmpty()
        && panel->layers.first().type == QLatin1String("background");
    adjustedInsert = qBound(hasBackground ? 1 : 0, adjustedInsert,
                            panel->layers.size());

    // Which folder does the landing gap belong to? A gap directly above a
    // member (or between a folder's top member and its folder row) is inside
    // that folder; anywhere else is root. Folders never nest, so a dragged
    // folder row escapes to just above the target folder's row instead.
    QString targetGroup;
    if (adjustedInsert < panel->layers.size()) {
        const Layer &above = panel->layers.at(adjustedInsert);
        if (!above.groupId.isEmpty() && !isGroupLayer(above))
            targetGroup = above.groupId;
        else if (isGroupLayer(above) && adjustedInsert > 0
                 && panel->layers.at(adjustedInsert - 1).groupId == above.id)
            targetGroup = above.id;
    }
    if (movingGroupRow && !targetGroup.isEmpty()) {
        for (int i = 0; i < panel->layers.size(); ++i)
            if (panel->layers.at(i).id == targetGroup) {
                adjustedInsert = i + 1;
                break;
            }
        targetGroup.clear();
    }
    QSet<QString> movedFolderIds;
    for (const Layer &layer : moved)
        if (isGroupLayer(layer))
            movedFolderIds.insert(layer.id);
    QVector<QPair<QString, QString>> changedGroup; // (layer id, its folder before) - round GA-c
    for (Layer &layer : moved) {
        if (isGroupLayer(layer))
            continue; // folder rows always live at root
        if (movedFolderIds.contains(layer.groupId))
            continue; // whole folder moved together: membership unchanged
        if (layer.groupId != targetGroup)
            changedGroup.append({layer.id, layer.groupId});
        layer.groupId = targetGroup; // join/leave the landing folder
    }
    for (int k = 0; k < moved.size(); ++k)
        panel->layers.insert(adjustedInsert + k, moved.at(k));

    // INTO OR OUT OF A MOVING GROUP (round GA-c; Figma GA-3 826:757 section 3, the user's answer 2 of 2026-12-07): a
    // layer that joins or leaves a group whose pose at the playhead moves it stays where it is there, by a key of its
    // own at the playhead (its Animate diamond lit if it was off; its own keys kept) - the same step. At a frame where
    // the group is at rest (its pose there changes nothing), no key: it stays un-animated.
    QStringList keyedNames, keyedIds;
    QStringList phrases;
    const DrawingCanvas::MotionView view = motionView();
    if (view.valid && !changedGroup.isEmpty()) {
        auto folderById = [panel](const QString &id) -> const Layer * {
            if (id.isEmpty())
                return nullptr;
            for (const Layer &l : panel->layers)
                if (l.id == id && isGroupLayer(l))
                    return &l;
            return nullptr;
        };
        // KEYS SWITCHED OFF (round GA-c, the user's answer 3 of 2026-12-07): the key that keeps a layer in place would
        // turn its switched-off keys back on - refused, the move put back before anything is said; nothing changes. A
        // layer that needs no key here (the groups at rest) moves as before, its keys left off.
        QStringList off;
        for (const auto &change : changedGroup)
            for (const Layer &layer : panel->layers)
                if (layer.id == change.first && gacKeysSwitchedOff(layer)) {
                    shotcam::LayerPose unused;
                    if (gacPoseKeepingPlace(*panel, layer, folderById(change.second), folderById(layer.groupId),
                                            view.at, panel->pivotOnStage(layer), &unused))
                        off.prepend(layer.name); // as the Layers panel lists them, top first
                }
        if (!off.isEmpty()) {
            panel->layers = before;
            panel->activeLayerIndex = beforeActive;
            sayWarning(gacKeysOffNote(off));
            return;
        }
        QStringList phraseFolders; // "joined Ball" / "left Ball", in order
        QVector<QStringList> phraseNames;
        for (const auto &change : changedGroup) {
            int idx = -1;
            for (int i = 0; i < panel->layers.size(); ++i)
                if (panel->layers.at(i).id == change.first) {
                    idx = i;
                    break;
                }
            if (idx < 0)
                continue;
            const Layer &layer = panel->layers.at(idx);
            const Layer *oldFolder = folderById(change.second);
            const Layer *newFolder = folderById(layer.groupId);
            const QPointF pivot = layer.keys.isEmpty() ? m_canvas->artCentreOf(layer) : panel->pivotOnStage(layer);
            shotcam::LayerPose pose;
            if (!gacPoseKeepingPlace(*panel, layer, oldFolder, newFolder, view.at, pivot, &pose))
                continue;
            const QString phrase = newFolder && newFolder->folderMoves()
                ? QStringLiteral("joined ") + newFolder->name
                : QStringLiteral("left ") + (oldFolder ? oldFolder->name : QString());
            const QString name = layer.name;
            const QString id = layer.id;
            panel->layers[idx].animate = true;
            if (!writeLayerKeyAtPlayhead(panel, idx, pose, pivot))
                continue;
            keyedNames << name;
            keyedIds << id;
            const int at = phraseFolders.indexOf(phrase);
            if (at < 0) {
                phraseFolders << phrase;
                phraseNames.append(QStringList(name));
            } else {
                phraseNames[at] << name;
            }
        }
        for (int i = 0; i < phraseFolders.size(); ++i)
            phrases << gacNames(phraseNames.at(i)) + QLatin1Char(' ') + phraseFolders.at(i);
    }

    // Selection = the moved block; the active layer keeps its identity.
    m_layerSelection.clear();
    for (int k = 0; k < moved.size(); ++k)
        m_layerSelection.insert(adjustedInsert + k);
    for (int i = 0; i < panel->layers.size(); ++i)
        if (panel->layers.at(i).id == activeId) {
            panel->activeLayerIndex = i;
            break;
        }
    panel->activeLayerIndex =
        qBound(0, panel->activeLayerIndex, panel->layers.size() - 1);
    m_layerAnchor = panel->activeLayerIndex;
    // A key made: the step is "Move Layer" (GA-3 section 3), the key in it.
    pushLayerCommand(panel, before, beforeActive,
                     keyedNames.isEmpty() ? QStringLiteral("Reorder Layers") : QStringLiteral("Move Layer"));
    if (!keyedNames.isEmpty()) // GA-3 section 3: the bar says it (grey)
        sayNote(phrases.join(QStringLiteral("; ")) + QStringLiteral("  ") + QChar(0x00B7)
                + QStringLiteral("  a key at frame %1 keeps %2 in place")
                      .arg(QString::number(view.frame + 1),
                           keyedNames.size() == 1 ? QStringLiteral("it") : QStringLiteral("them")));
    if (!keyedNames.isEmpty())
        m_canvas->refreshTransformBox(); // the Move tool's box: a keyed layer's pose now
    refreshLayerCanvas();
    rebuildLayerPanel();
    if (!keyedNames.isEmpty()) {
        refreshLayerMotionUi();
        for (const QString &id : keyedIds)
            for (int i = 0; i < panel->layers.size(); ++i)
                if (panel->layers.at(i).id == id)
                    reportLayerMotion(QStringLiteral("Move Layer"), panel, i);
    }
}

void StoryboardPage::startLayerDrag(int index)
{
    Panel *panel = currentPanel();
    if (!panel)
        return;
    if (!m_layerSelection.contains(index))
        layerRowClicked(index, Qt::NoModifier);
    const QVector<int> sel = selectedLayers();
    if (sel.isEmpty())
        return;

    QStringList parts;
    for (int idx : sel)
        parts << QString::number(idx);
    QMimeData *mime = new QMimeData;
    mime->setData(QString::fromLatin1(kLayersMime), parts.join(QLatin1Char(',')).toUtf8());

    QDrag *drag = new QDrag(this);
    drag->setMimeData(mime);
    // Semi-transparent ghost so the list underneath stays readable while
    // dragging (rows are looked up by their layerIndex property — collapsed
    // folders make the visual order sparse).
    for (QWidget *row : m_layerRows)
        if (row->property("layerIndex").toInt() == index) {
            const QPixmap grab = row->grab();
            QPixmap ghost(grab.size());
            ghost.setDevicePixelRatio(grab.devicePixelRatio());
            ghost.fill(Qt::transparent);
            QPainter ghostPainter(&ghost);
            ghostPainter.setOpacity(0.55);
            ghostPainter.drawPixmap(0, 0, grab);
            ghostPainter.end();
            drag->setPixmap(ghost);
            drag->setHotSpot(QPoint(grab.width() / 2, grab.height() / 2));
            break;
        }
    drag->exec(Qt::MoveAction); // drops: list gap / Delete / Duplicate
}

void StoryboardPage::refreshLayerCanvas()
{
    if (m_canvas) {
        m_canvas->invalidateComposite(); // layer state changed
        m_canvas->update();
    }
    refreshCurrentThumb();
}

// Refresh only the ACTIVE layer's row thumbnail (called on every stroke
// commit — no full list rebuild, so drawing stays fluid).
void StoryboardPage::updateActiveLayerThumb()
{
    Panel *panel = currentPanel();
    if (!panel)
        return;
    if (m_canvas)
        m_canvas->ensurePanelCpuCoherent(panel, BrushCoherenceTrigger::Thumbnail);
    const int idx = panel->activeLayerIndex;
    if (idx < 0 || idx >= panel->layers.size())
        return;
    if (isGroupLayer(panel->layers.at(idx)))
        return; // folder rows own no pixels — keep their folder icon
    for (QWidget *row : m_layerRows)
        if (row->property("layerIndex").toInt() == idx) {
            if (QLabel *thumb =
                    row->findChild<QLabel *>(QStringLiteral("layerThumb")))
                thumb->setPixmap(layerThumb(panel->layers.at(idx)));
            return;
        }
}

void StoryboardPage::applyLayerStackForUndo(Panel *panel,
                                            const QVector<Layer> &layers,
                                            int activeIndex)
{
    if (!panel)
        return;
    if (m_canvas) {
        m_canvas->flushPaintCommit();
        m_canvas->commitQuickShape();
    }
    // Batch I-1: a step that switches the active layer's Animate changes what the Move box is.
    const Layer *activeBefore = panel->activeLayer();
    const bool animateBefore = activeBefore && activeBefore->animate;
    panel->layers = layers;
    panel->activeLayerIndex =
        qBound(0, activeIndex, qMax(0, panel->layers.size() - 1));
    // A run of drawings (batch I-2): the step's layers show the drawing they showed when it
    // was made; the canvas shows the one under the playhead.
    settleDrawingsAtPlayhead(panel);
    const bool animateChanged =
        panel == currentPanel() && (panel->activeLayer() && panel->activeLayer()->animate) != animateBefore;
    if (panel == currentPanel())
        panel->unfoldNow(); // a snapshot can hold layers at rest (batch 6b-V)
    if (panel == currentPanel()) {
        m_layerSelection.clear();
        m_layerSelection.insert(panel->activeLayerIndex);
        m_layerAnchor = panel->activeLayerIndex;
    }
    if (panel == currentPanel()) {
        refreshLayerCanvas();
        rebuildLayerPanel();
        if (animateChanged && m_canvas)
            m_canvas->resetTransformBox(); // the session's buffers are another stack's now
    } else if (Scene *scene = currentScene()) {
        const int idx = scene->panels.indexOf(panel);
        if (idx >= 0 && idx < m_panelThumbImages.size())
            m_panelThumbImages.at(idx)->setPixmap(stripThumbPixmap(panel));
    }
    if (m_animatic)
        m_animatic->refreshThumbnails(); // whichever panel it was
    refreshLayerMotionUi(); // batch I-1: the keys, the diamonds, the LAYER row
}

void StoryboardPage::pushLayerCommand(Panel *panel,
                                      const QVector<Layer> &before,
                                      int beforeActive, const QString &text)
{
    if (!panel || !m_undoStack)
        return;
    // A 3D LAYER'S SHARP PICTURE FOLLOWS ITS KEYS (round 3D): whatever this edit did to a 3D layer's
    // keys - a size key set, changed, deleted, its Animate switched - the picture its model is drawn
    // larger for is brought up to date HERE, before the step is kept, so the step holds it and undo
    // and redo put it back with the keys. Nothing is read or drawn for a panel with no 3D layer, nor
    // for one whose 3D layers already have the picture their keys ask for.
    refreshModelSharp(panel);
    m_undoStack->push(new LayerStackCommand(this, panel, before, beforeActive,
                                            panel->layers,
                                            panel->activeLayerIndex, text));
}

// --- LAYER MOTION (batch I-1, 2026-11-24; Figma I-1 693:755, approved) ----------------------
// Every edit of a layer's motion is a layer-stack step (LayerStackCommand: the whole stack
// before and after), so undo puts back the keys, the switch and the pivot together.

DrawingCanvas::MotionView StoryboardPage::motionView() const
{
    DrawingCanvas::MotionView v;
    Scene *scene = nullptr;
    int pi = 0, frame = 0;
    if (!cameraTarget(&scene, &pi, &frame))
        return v;
    const Panel *panel = scene->panels.at(pi);
    v.valid = true;
    v.fps = cameraFps();
    v.frames = qMax(1, shotcam::panelFrames(*panel, v.fps));
    v.frame = qBound(0, frame, v.frames - 1);
    v.at = shotcam::panelAt(v.frame, v.frames);
    return v;
}

int StoryboardPage::layerKeyAtPlayhead(const Panel &panel, const Layer &layer) const
{
    if (&panel != currentPanel())
        return -1;
    const DrawingCanvas::MotionView v = motionView();
    if (!v.valid)
        return -1;
    for (int k = 0; k < layer.keys.size(); ++k)
        if (layerKeyFrame(layer.keys.at(k), v.frames) == v.frame)
            return k;
    return -1;
}

int StoryboardPage::activeLayerOpacityPercent(const Panel *panel) const
{
    const Layer *active = panel ? panel->activeLayer() : nullptr;
    if (!active)
        return 100;
    double opacity = active->opacity;
    // (A folder's slider stays the folder's Opacity, animated or not: its keys' opacity multiplies it - round GA-a.)
    if (active->animate && !active->keys.isEmpty() && panel == currentPanel() && !isGroupLayer(*active))
        opacity = panel->layerPoseAt(*active, motionView().at).opacity;
    return qRound(qBound(0.0, opacity, 1.0) * 100.0);
}

bool StoryboardPage::writeLayerKeyAtPlayhead(Panel *panel, int layerIndex, const shotcam::LayerPose &pose,
                                             const QPointF &pivot)
{
    if (!panel || panel != currentPanel() || layerIndex < 0 || layerIndex >= panel->layers.size())
        return false;
    const DrawingCanvas::MotionView v = motionView();
    if (!v.valid)
        return false;
    Layer &layer = panel->layers[layerIndex];
    if (layer.type == QLatin1String("background"))
        return false;
    // The first key gives the layer its pivot: the centre of its art (the user's answer 2),
    // kept in frame space so a margin change leaves it on the art. A FOLDER (round GA-a): the
    // group's key, its pivot the centre of its layers' art (GA-1 section 4).
    if (layer.keys.isEmpty()) {
        layer.pivot = pivot - QPointF(panel->frameAt());
        // A new first key: the cross starts at the new motion centre (round GA-b, reworked) - a posing pivot kept
        // from keys deleted since was a point of the art as it then was.
        layer.posingPivotSet = false;
        layer.posingPivot = QPointF();
    }
    const int k = layerKeyAtPlayhead(*panel, layer);
    if (k >= 0) {
        layer.keys[k].pose = pose;
    } else {
        shotcam::LayerKey key;
        key.at = v.at;
        key.pose = pose;
        layer.keys.append(key);
        std::stable_sort(layer.keys.begin(), layer.keys.end(),
                         [](const shotcam::LayerKey &a, const shotcam::LayerKey &b) { return a.at < b.at; });
    }
    return true;
}

void StoryboardPage::reportLayerMotion(const QString &what, const Panel *panel, int layerIndex)
{
    if (!panel || layerIndex < 0 || layerIndex >= panel->layers.size())
        return;
    const Layer &layer = panel->layers.at(layerIndex);
    int flat = 0;
    for (const Scene *s : m_scenes) {
        const int at = s->panels.indexOf(const_cast<Panel *>(panel));
        if (at >= 0) {
            flat += at;
            break;
        }
        flat += s->panels.size();
    }
    const int frames = shotcam::panelFrames(*panel, cameraFps());
    QStringList keys;
    for (const shotcam::LayerKey &k : layer.keys)
        keys << QStringLiteral("f%1 %2,%3 %4deg x%5 op%6 %7")
                    .arg(layerKeyFrame(k, frames))
                    .arg(k.pose.dx, 0, 'f', 1).arg(k.pose.dy, 0, 'f', 1).arg(k.pose.rotation, 0, 'f', 1)
                    .arg(k.pose.scale, 0, 'f', 3).arg(k.pose.opacity, 0, 'f', 2).arg(shotcam::easeName(k.ease));
    const DrawingCanvas::MotionView v = motionView();
    emit layerMotionEdited({{QStringLiteral("what"), what},
                            {QStringLiteral("layer"), layer.name},
                            {QStringLiteral("panel"), flat},
                            {QStringLiteral("frame"), panel == currentPanel() && v.valid ? v.frame : -1},
                            {QStringLiteral("frames"), frames},
                            {QStringLiteral("animate"), layer.animate},
                            {QStringLiteral("keys"), keys.join(QStringLiteral("; "))},
                            // The motion centre and the posing pivot (round GA-b, reworked), frame space: a hand
                            // test's recording tells a pivot move by these, its keys being the same.
                            {QStringLiteral("pivot"), QStringLiteral("%1,%2").arg(layer.pivot.x(), 0, 'f', 1)
                                                          .arg(layer.pivot.y(), 0, 'f', 1)},
                            {QStringLiteral("posingPivot"),
                             layer.posingPivotSet ? QStringLiteral("%1,%2").arg(layer.posingPivot.x(), 0, 'f', 1)
                                                        .arg(layer.posingPivot.y(), 0, 'f', 1)
                                                  : QStringLiteral("at pivot")}});
}

void StoryboardPage::setLayerKeyAtPlayhead(int layerIndex, const shotcam::LayerPose &pose, const QPointF &pivot,
                                           const QString &text)
{
    Panel *p = currentPanel();
    if (!p)
        return;
    const QVector<Layer> before = p->layers;
    const int beforeActive = p->activeLayerIndex;
    if (!writeLayerKeyAtPlayhead(p, layerIndex, pose, pivot))
        return;
    pushLayerCommand(p, before, beforeActive, text);
    refreshLayerCanvas(); // the canvas and the thumbnails (the first frame may have moved)
    refreshLayerMotionUi();
    reportLayerMotion(text, p, layerIndex);
}

void StoryboardPage::setLayerPivot(int layerIndex, const QPointF &pivotOnStage, bool reset)
{
    Panel *p = currentPanel();
    if (!p || layerIndex < 0 || layerIndex >= p->layers.size())
        return;
    const Layer &layer = p->layers.at(layerIndex);
    if (layer.keys.isEmpty() || layer.type == QLatin1String("background"))
        return;
    const QPointF was = p->posingPivotOnStage(layer);
    if (was == pivotOnStage) // already there (a double-click on a cross at the centre): nothing, no step
        return;
    const bool folder = isGroupLayer(layer);
    const QVector<Layer> before = p->layers;
    const int beforeActive = p->activeLayerIndex;
    Layer &edited = p->layers[layerIndex];
    // THE POSING PIVOT ONLY (round GA-b, reworked 2026-12-05 with the user's decisions a to h): one for all the keys
    // (answer 2), where the Move box turns and sizes a key. No key and not the motion centre (`pivot`): every frame
    // of the panel stays as it was - the in-betweens turn and size about the motion centre (decision c). Frame space,
    // as `pivot` (a margin change leaves it on the art).
    edited.posingPivot = pivotOnStage - QPointF(p->frameAt());
    edited.posingPivotSet = true;
    // THE CROSS AS THE SWING POINT (round GA-c; Figma GA-3 section 1, the user's answer 3 of 2026-12-05): while the
    // keys make no difference in turn or size, the motion centre goes with the cross - every key's move corrected so
    // its picture stays exactly where it was (moveMotionCentreKeepingFrames), so no frame changes - and the dotted
    // path, drawn through the motion centre, runs through the cross. Once they differ, the cross is for posing only.
    const bool swingPoint = !layerKeysTurnOrSize(edited.keys);
    if (swingPoint) {
        moveMotionCentreKeepingFrames(edited.keys, edited.pivot, edited.posingPivot);
        edited.pivot = edited.posingPivot;
    }
    const QString text = reset ? (folder ? QStringLiteral("Reset Group Pivot") : QStringLiteral("Reset Layer Pivot"))
                               : (folder ? QStringLiteral("Move Group Pivot") : QStringLiteral("Move Layer Pivot"));
    pushLayerCommand(p, before, beforeActive, text);
    if (swingPoint)
        refreshLayerCanvas(); // the same pictures from new numbers: what keeps them (thumbnails, clips) asks again
    else if (m_canvas)
        m_canvas->update(); // the cross; no picture changed - no thumbnail, clip or preview to draw again
    refreshLayerMotionUi();
    reportLayerMotion(text, p, layerIndex);
}

void StoryboardPage::layerToggleAnimate(int index)
{
    Panel *p = currentPanel();
    if (!p || index < 0 || index >= p->layers.size())
        return;
    if (p->layers.at(index).type == QLatin1String("background"))
        return;
    m_canvas->commitQuickShape();
    // A PIXEL MOVE UNDER WAY LANDS FIRST, as its own step, before the switch's snapshot (round GA-b: hand test
    // GA-a's finding - it landed after the switch's step, so the first undo took the move back and the second
    // the switch). Its box is lifted again round the same layer, untouched (no step); the second call below
    // drops it or keeps it for the switched layer.
    m_canvas->refreshTransformBox();
    // A FOLDER (round GA-a; GA-1 section 1): the group's Animate, as a layer's - every layer in it moves
    // with the group's keys.
    const bool folder = isGroupLayer(p->layers.at(index));
    const QVector<Layer> before = p->layers;
    const int beforeActive = p->activeLayerIndex;
    Layer &layer = p->layers[index];
    layer.animate = !layer.animate;
    // THE DIAMOND'S CLICK MAKES A KEY (batch I-1b, the user's note 4 and answer 3): switched
    // on with no keys, the layer gets its first key at the playhead at once - the layer as it
    // is there, as drawn (no move, no turn, size 100 %, its own opacity), its pivot the centre
    // of its art (the first key's rule) - so the diamond is solid purple. Keys kept from
    // before (Animate was off) come back as they were, and none is added: a key between them
    // would change the motion. One step: an undo takes the switch and the key back together.
    // A folder's first key: the group as it is (its key's opacity 1, multiplying the folder's Opacity -
    // the user's answer 6), its pivot the centre of its layers' art.
    bool keyMade = false;
    if (layer.animate && layer.keys.isEmpty()) {
        shotcam::LayerPose asDrawn;
        asDrawn.opacity = folder ? 1.0 : layer.opacity;
        keyMade = writeLayerKeyAtPlayhead(p, index, asDrawn, m_canvas->artCentreOf(layer));
    }
    const QString text = folder ? (layer.animate ? QStringLiteral("Animate Group") : QStringLiteral("Stop Animating Group"))
                                : (layer.animate ? QStringLiteral("Animate Layer") : QStringLiteral("Stop Animating Layer"));
    const QString folderName = layer.name;
    pushLayerCommand(p, before, beforeActive, text);
    if (folder && keyMade) // GA-1 section 1: the bar says it (grey)
        sayNote(QStringLiteral("%1 is animated: a key at frame %2")
                    .arg(folderName, QString::number(motionView().frame + 1)));
    // The Move tool's box: the layer's pose when it animates, its pixels when not - a
    // pixel move under way lands first.
    m_canvas->refreshTransformBox();
    refreshLayerCanvas();
    rebuildLayerPanel();
    refreshLayerMotionUi();
    reportLayerMotion(text, p, index);
}

QAbstractButton *StoryboardPage::layerAnimateButtonForTest(int index) const
{
    for (QWidget *row : m_layerRows)
        for (QAbstractButton *b : row->findChildren<QAbstractButton *>(QStringLiteral("layerAnimate")))
            if (b->property("layerIndex").toInt() == index)
                return b;
    return nullptr;
}

// THE MOVE BAR ON AN ANIMATED LAYER (batch I-1b, 2026-11-25; Figma I-1b 701:755, the user's
// note 3 and answer 2). With Animate on, the Move box poses the layer at the playhead - a key
// holds a place, a turn, a size and an opacity - and none of the bar's seven buttons (Pivot
// Point, Skew, Distort, Perspective, Warp, Flip H, Flip V) has a key to make: all seven hide,
// so the whole bar hides, and the note slot says what the Move tool is doing. A normal layer,
// or Animate off: the bar, as before.
void StoryboardPage::refreshMoveBar()
{
    if (!m_moveModToolbar)
        return;
    Panel *panel = currentPanel();
    const Layer *active = panel ? panel->activeLayer() : nullptr;
    // An animated FOLDER too (round GA-a): the Move box poses the group.
    const bool animated = active && active->animate && active->type != QLatin1String("background");
    // A 3D LAYER (round 3C; Figma C3-2 section 7): the Move bar's Pivot Point, Skew, Distort,
    // Perspective, Warp and Flip bend a drawing's pixels - on a 3D layer the 3D bar stands in its
    // place (Orbit, Tilt, Roll, Lens, Distance, Ground, Reset), with its Animate diamond on or off.
    const bool model = active && active->is3D();
    // ROUND GA-b (Figma GA-2 814:757, the user's answers 1 and 3): an animated drawing layer or group - its box
    // poses it, and the bar shows again with Pivot Point alone (a group's with its "Group Opacity" slider). Not
    // while it is locked or hidden: the Move tool has no box for it then.
    const bool posed = animated && !model && !active->locked && active->visible;
    const int layout = !posed ? 0 : (isGroupLayer(*active) ? 2 : 1);
    const QString poseId = posed ? active->id : QString();
    // Another animated layer, or a drawing again, ends Pivot Point (GA-2 section 2: "choose another tool or layer
    // to finish"); so does the bar changing between a drawing's and an animated layer's - the drawing's Pivot
    // Point moves its pixel box's pivot, a different thing.
    if (poseId != m_moveBarPoseId || layout != m_moveBarLayout) {
        const bool wasPose = !m_moveBarPoseId.isEmpty() || m_moveBarLayout != 0;
        if (wasPose || layout != 0) {
            if (m_movePivotButton && m_movePivotButton->isChecked()) {
                m_movePivotButton->setChecked(false);
                if (m_canvas && m_canvas->xformUiMode() == DrawingCanvas::XformPivot)
                    m_canvas->setXformUiMode(DrawingCanvas::XformDefault);
            }
        }
        m_moveBarPoseId = poseId;
        if (layout != m_moveBarLayout) {
            m_moveBarLayout = layout;
            if (m_layoutMoveBar)
                m_layoutMoveBar(layout);
        }
    }
    if (layout == 2 && m_syncGroupOpacity)
        m_syncGroupOpacity();
    m_moveModToolbar->setVisible(m_moveToolOn && (!animated || posed) && !model);
    if (m_model3DBar) {
        if (m_syncModel3DBar)
            m_syncModel3DBar();
        m_model3DBar->setVisible(m_moveToolOn && model);
    }
}

void StoryboardPage::refreshLayerMotionUi()
{
    // The drawing under the playhead onto each layer with a run (batch I-2): the playhead
    // moved, a step was undone, another panel. Nothing where no layer has one.
    if (!m_animatic || !m_animatic->previewVisible())
        showDrawingsAtPlayhead();
    refreshMoveBar(); // Animate switched, a key undone, another panel (batch I-1b)
    Panel *panel = currentPanel();
    for (QWidget *row : m_layerRows)
        for (QAbstractButton *b : row->findChildren<QAbstractButton *>(QStringLiteral("layerAnimate"))) {
            const int i = b->property("layerIndex").toInt();
            if (!panel || i < 0 || i >= panel->layers.size())
                continue;
            const Layer &layer = panel->layers.at(i);
            static_cast<LayerAnimateDiamond *>(b)->setState(layer.animate,
                                                            layer.animate && layerKeyAtPlayhead(*panel, layer) >= 0,
                                                            !layer.keys.isEmpty());
        }
    // The opacity slider follows an animated layer's keyed opacity at the playhead.
    const Layer *active = panel ? panel->activeLayer() : nullptr;
    if (active && active->animate && !isGroupLayer(*active) && m_syncLayerOpacity) {
        m_updatingLayerUi = true;
        m_syncLayerOpacity(activeLayerOpacityPercent(panel));
        m_updatingLayerUi = false;
    }
    if (m_canvas)
        m_canvas->refreshMotion();
    syncFrameSelection(); // a step undone, another panel: the selection as it still stands (round FC-a)
    if (m_animatic)
        m_animatic->refreshLayerRow();
}

void StoryboardPage::layerGoToKey(int flat, int layerIndex, int keyIndex)
{
    int si = -1, pi = -1;
    if (!flatToScenePanel(flat, &si, &pi) || !m_animatic)
        return;
    Panel *panel = m_scenes.at(si)->panels.at(pi);
    if (layerIndex < 0 || layerIndex >= panel->layers.size() || keyIndex < 0
        || keyIndex >= panel->layers.at(layerIndex).keys.size())
        return;
    if (flat != currentFlatIndex())
        selectFlatPanel(flat);
    if (currentPanel() != panel)
        return;
    if (panel->activeLayerIndex != layerIndex)
        setActiveLayer(layerIndex);
    const int frames = shotcam::panelFrames(*panel, cameraFps());
    m_animatic->setPlayheadFrameInPanel(flat, layerKeyFrame(panel->layers.at(layerIndex).keys.at(keyIndex), frames));
    refreshLayerMotionUi();
}

void StoryboardPage::layerMoveKey(int flat, int layerIndex, int keyIndex, int frameInPanel)
{
    int si = -1, pi = -1;
    if (!flatToScenePanel(flat, &si, &pi))
        return;
    Panel *panel = m_scenes.at(si)->panels.at(pi);
    if (layerIndex < 0 || layerIndex >= panel->layers.size() || keyIndex < 0
        || keyIndex >= panel->layers.at(layerIndex).keys.size())
        return;
    const int frames = shotcam::panelFrames(*panel, cameraFps());
    const int frame = qBound(0, frameInPanel, frames - 1);
    const QVector<shotcam::LayerKey> &keys = panel->layers.at(layerIndex).keys;
    for (int k = 0; k < keys.size(); ++k)
        if (k != keyIndex && layerKeyFrame(keys.at(k), frames) == frame)
            return; // never onto another key: two keys on one frame would be a move of no length
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    Layer &layer = panel->layers[layerIndex];
    layer.keys[keyIndex].at = shotcam::panelAt(frame, frames);
    std::stable_sort(layer.keys.begin(), layer.keys.end(),
                     [](const shotcam::LayerKey &a, const shotcam::LayerKey &b) { return a.at < b.at; });
    pushLayerCommand(panel, before, beforeActive, QStringLiteral("Move Layer Key"));
    refreshLayerCanvas();
    refreshLayerMotionUi();
    reportLayerMotion(QStringLiteral("Move Layer Key"), panel, layerIndex);
}

void StoryboardPage::layerDeleteKey(int flat, int layerIndex, int keyIndex, const QString &text)
{
    int si = -1, pi = -1;
    if (!flatToScenePanel(flat, &si, &pi))
        return;
    Panel *panel = m_scenes.at(si)->panels.at(pi);
    if (layerIndex < 0 || layerIndex >= panel->layers.size() || keyIndex < 0
        || keyIndex >= panel->layers.at(layerIndex).keys.size())
        return;
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    panel->layers[layerIndex].keys.removeAt(keyIndex);
    pushLayerCommand(panel, before, beforeActive, text);
    refreshLayerCanvas();
    refreshLayerMotionUi();
    reportLayerMotion(text, panel, layerIndex);
}

void StoryboardPage::layerSetKeyEase(int flat, int layerIndex, int keyIndex, shotcam::Ease ease)
{
    int si = -1, pi = -1;
    if (!flatToScenePanel(flat, &si, &pi))
        return;
    Panel *panel = m_scenes.at(si)->panels.at(pi);
    if (layerIndex < 0 || layerIndex >= panel->layers.size() || keyIndex < 0
        || keyIndex >= panel->layers.at(layerIndex).keys.size()
        || panel->layers.at(layerIndex).keys.at(keyIndex).ease == ease)
        return;
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    panel->layers[layerIndex].keys[keyIndex].ease = ease;
    pushLayerCommand(panel, before, beforeActive, QStringLiteral("Layer Key Ease"));
    refreshLayerCanvas();
    refreshLayerMotionUi();
    reportLayerMotion(QStringLiteral("Layer Key Ease"), panel, layerIndex);
}

// The key's menu (Figma I-1b 701:755 section 4): Copy Key, Cut Key, Paste Key at the Playhead
// (greyed until a key is copied), Delete Key. The key is the selected one (the right-click chose
// it, as a press does), so the three act on it as Ctrl+C, Ctrl+X and Ctrl+V do.
//
// A SWITCHED-OFF ENTRY IS DRAWN GREYED (hand test I1b-3, 2026-11-26: "Paste Key at the Playhead"
// was off before any copy but as bright as the entries around it, and was pressed twenty times).
// The menus' sheet colours every entry alike; a sheet has to say the off colour itself, as the
// scene and clip menus' sheets do. Under the pointer an off entry keeps its grey and gets no
// highlight.
static QString layerKeyMenuSheet()
{
    return SankoTimelineTheme::kSpeedMenuSheet
        + QStringLiteral("QMenu::item:disabled { color: #5c5c62; }"
                         "QMenu::item:disabled:selected { background: transparent; color: #5c5c62; }");
}

void StoryboardPage::onLayerKeyMenu(int flat, int layerIndex, int keyIndex, const QPoint &globalPos)
{
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("layerKeyMenu"));
    menu.setStyleSheet(layerKeyMenuSheet());
    QAction *copy = menu.addAction(QStringLiteral("Copy Key\tCtrl+C"));
    copy->setObjectName(QStringLiteral("layerKeyCopy"));
    connect(copy, &QAction::triggered, this, [this] { copyLayerKey(); });
    QAction *cut = menu.addAction(QStringLiteral("Cut Key\tCtrl+X"));
    cut->setObjectName(QStringLiteral("layerKeyCut"));
    connect(cut, &QAction::triggered, this, [this] { cutLayerKey(); });
    QAction *paste = menu.addAction(QStringLiteral("Paste Key at the Playhead\tCtrl+V"));
    paste->setObjectName(QStringLiteral("layerKeyPaste"));
    paste->setEnabled(m_layerKeyClip.has);
    connect(paste, &QAction::triggered, this, [this] { pasteLayerKey(); });
    QAction *del = menu.addAction(QStringLiteral("Delete Key"));
    del->setObjectName(QStringLiteral("layerKeyDelete"));
    connect(del, &QAction::triggered, this, [this, flat, layerIndex, keyIndex] {
        layerDeleteKey(flat, layerIndex, keyIndex);
        if (m_layerKeyFocus.row)
            setLayerKeyFocus(true); // the row stays chosen; its key is gone
    });
    if (m_clipMenuHookForTest) {
        m_clipMenuHookForTest(&menu);
        return;
    }
    menu.exec(globalPos);
}

// The LAYER row's own menu, off a key: Paste Key at the Playhead alone.
void StoryboardPage::onLayerRowMenu(const QPoint &globalPos)
{
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("layerRowMenu"));
    menu.setStyleSheet(layerKeyMenuSheet());
    QAction *paste = menu.addAction(QStringLiteral("Paste Key at the Playhead\tCtrl+V"));
    paste->setObjectName(QStringLiteral("layerKeyPaste"));
    paste->setEnabled(m_layerKeyClip.has);
    connect(paste, &QAction::triggered, this, [this] { pasteLayerKey(); });
    if (m_clipMenuHookForTest) {
        m_clipMenuHookForTest(&menu);
        return;
    }
    menu.exec(globalPos);
}

void StoryboardPage::setLayerKeyFocus(bool row, int flat, int layer, int key)
{
    const bool wasReady = layerKeyPasteReady();
    const bool hadFrames = m_layerKeyFocus.row && !m_layerKeyFocus.drawingIds.isEmpty();
    m_layerKeyFocus = LayerKeyFocus();
    if (row) {
        m_layerKeyFocus.row = true;
        m_layerKeyFocus.flat = flat;
        m_layerKeyFocus.layer = layer;
        m_layerKeyFocus.key = key;
    }
    if (layerKeyPasteReady() != wasReady)
        emit layerKeyPasteChanged();
    if (hadFrames)
        syncFrameSelection(); // no block is drawn selected any more, and the bar's note goes
}

// THE FRAMES LANE'S SELECTION (round FC-a): the row is chosen, in its lane, with those blocks
// (round FC-b: a cycle's repeats among them, by their keys).
void StoryboardPage::setFrameSelection(int flat, int layer, const QVector<int> &blocks, int anchor)
{
    const bool wasReady = layerKeyPasteReady();
    m_layerKeyFocus = LayerKeyFocus();
    m_layerKeyFocus.row = true;
    m_layerKeyFocus.flat = flat;
    m_layerKeyFocus.layer = layer;
    m_layerKeyFocus.lane = true;
    int si = -1, pi = -1;
    if (flatToScenePanel(flat, &si, &pi)) {
        const Panel *panel = m_scenes.at(si)->panels.at(pi);
        if (layer >= 0 && layer < panel->layers.size() && panel->layerHasRun(panel->layers.at(layer))) {
            const QVector<RunBlock> lane = laneBlocks(panel, layer);
            QVector<int> sorted = blocks;
            std::sort(sorted.begin(), sorted.end());
            sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
            for (int i : std::as_const(sorted))
                if (i >= 0 && i < lane.size())
                    m_layerKeyFocus.drawingIds << lane.at(i).key;
            if (anchor >= 0 && anchor < lane.size() && !m_layerKeyFocus.drawingIds.isEmpty())
                m_layerKeyFocus.anchorId = lane.at(anchor).key;
        }
    }
    if (layerKeyPasteReady() != wasReady)
        emit layerKeyPasteChanged();
    syncFrameSelection();
}

QVector<RunBlock> StoryboardPage::laneBlocks(const Panel *panel, int layerIndex, Layer *countedOut) const
{
    if (!panel || layerIndex < 0 || layerIndex >= panel->layers.size())
        return {};
    const int fps = cameraFps();
    Layer counted = panel->layers.at(layerIndex);
    counted.countRunAt(fps);
    const QVector<RunBlock> blocks = counted.runBlocks(qMax(1, shotcam::panelFrames(*panel, fps)));
    if (countedOut)
        *countedOut = counted;
    return blocks;
}

int StoryboardPage::frameSelectionAnchor() const
{
    if (!m_layerKeyFocus.row || m_layerKeyFocus.anchorId.isEmpty())
        return -1;
    int si = -1, pi = -1;
    if (!flatToScenePanel(m_layerKeyFocus.flat, &si, &pi))
        return -1;
    const Panel *panel = m_scenes.at(si)->panels.at(pi);
    const QVector<RunBlock> lane = laneBlocks(panel, m_layerKeyFocus.layer);
    for (int i = 0; i < lane.size(); ++i)
        if (lane.at(i).key == m_layerKeyFocus.anchorId)
            return i;
    return -1;
}

QVector<int> StoryboardPage::usableFrameSlots(Panel **panelOut, int *layerOut) const
{
    QVector<int> out;
    if (!m_layerKeyFocus.row || m_layerKeyFocus.drawingIds.isEmpty() || m_layerKeyFocus.flat != currentFlatIndex())
        return out;
    Panel *panel = currentPanel();
    const int li = m_layerKeyFocus.layer;
    if (!panel || li < 0 || li >= panel->layers.size() || li != panel->activeLayerIndex
        || !panel->layerHasRun(panel->layers.at(li)))
        return out;
    const QVector<RunBlock> lane = laneBlocks(panel, li);
    for (const QString &key : m_layerKeyFocus.drawingIds) {
        int at = -1;
        for (int i = 0; i < lane.size() && at < 0; ++i)
            if (lane.at(i).key == key)
                at = i;
        if (at < 0)
            return QVector<int>(); // a drawing or a repeat gone (undone, deleted): the selection with it
        out << at;
    }
    std::sort(out.begin(), out.end());
    if (panelOut)
        *panelOut = panel;
    if (layerOut)
        *layerOut = li;
    return out;
}

QVector<int> StoryboardPage::usableFrameSelection(Panel **panelOut, int *layerOut, bool *withRepeats) const
{
    Panel *panel = nullptr;
    int li = -1;
    const QVector<int> picked = usableFrameSlots(&panel, &li);
    QVector<int> out;
    bool repeats = false;
    if (!picked.isEmpty()) {
        const QVector<RunBlock> lane = laneBlocks(panel, li);
        for (int s : picked) {
            if (lane.at(s).repeat())
                repeats = true;
            else if (!out.contains(lane.at(s).drawing))
                out << lane.at(s).drawing;
        }
        std::sort(out.begin(), out.end());
        if (panelOut)
            *panelOut = panel;
        if (layerOut)
            *layerOut = li;
    }
    if (withRepeats)
        *withRepeats = repeats;
    return out;
}

void StoryboardPage::syncFrameSelection()
{
    if (m_layerKeyFocus.row && !m_layerKeyFocus.drawingIds.isEmpty() && usableFrameSlots().isEmpty()) {
        // Another panel or layer, or a drawing of it gone: nothing is selected now; the row stays chosen.
        m_layerKeyFocus.drawingIds.clear();
        m_layerKeyFocus.anchorId.clear();
    }
    if (m_animatic)
        m_animatic->setSelectedDrawings(usableFrameSlots());
    if (m_canvas)
        m_canvas->setFrameSelectionNote(frameSelectionNote());
}

QString StoryboardPage::frameSelectionNote() const
{
    Panel *panel = nullptr;
    int li = -1;
    const QVector<int> sel = usableFrameSlots(&panel, &li);
    if (sel.size() < 2)
        return QString(); // one frame: the run's own note says it ("Bird · frame 2 of 7 · held 2 frames")
    Layer counted;
    const QVector<RunBlock> lane = laneBlocks(panel, li, &counted);
    int length = 0, repeats = 0;
    for (int i : sel) {
        length += lane.at(i).end - lane.at(i).start;
        if (lane.at(i).repeat())
            ++repeats;
    }
    const QString dot = QStringLiteral("  ") + QChar(0x00B7) + QStringLiteral("  ");
    bool run = true;
    for (int k = 1; k < sel.size(); ++k)
        if (sel.at(k) != sel.at(k - 1) + 1)
            run = false;
    QString which;
    if (repeats > 0) {
        // With a cycle's repeats (round FC-b): how many of each, not their numbers.
        const int drawn = int(sel.size()) - repeats;
        which = drawn > 0 ? QStringLiteral("%1 and %2 selected")
                                .arg(drawn == 1 ? QStringLiteral("1 frame") : QStringLiteral("%1 frames").arg(drawn),
                                     repeats == 1 ? QStringLiteral("1 repeat") : QStringLiteral("%1 repeats").arg(repeats))
                          : (repeats == 1 ? QStringLiteral("1 repeat selected")
                                          : QStringLiteral("%1 repeats selected").arg(repeats));
    } else if (run) {
        which = QStringLiteral("frames %1 to %2 selected").arg(lane.at(sel.first()).drawing + 1).arg(lane.at(sel.last()).drawing + 1);
    } else {
        QStringList numbers;
        for (int i : sel)
            numbers << QString::number(lane.at(i).drawing + 1);
        const QString last = numbers.takeLast();
        which = QStringLiteral("frames %1 and %2 selected").arg(numbers.join(QStringLiteral(", ")), last);
    }
    return counted.name + dot + which + dot
        + (length == 1 ? QStringLiteral("1 frame long") : QStringLiteral("%1 frames long").arg(length));
}

// A press on the FRAMES lane (the timeline's drawingBlockPressed): see the header.
void StoryboardPage::framesLanePressed(int layerIndex, int drawingIndex, Qt::KeyboardModifiers mods)
{
    const int flat = currentFlatIndex();
    if (drawingIndex < 0) {
        setFrameSelection(flat, layerIndex, {}, -1); // the lane off a frame: none selected
        return;
    }
    const QVector<int> now = usableFrameSlots();
    const bool same = !now.isEmpty() && m_layerKeyFocus.layer == layerIndex;
    if (mods.testFlag(Qt::ShiftModifier) && same && frameSelectionAnchor() >= 0) {
        // The run from the anchor to this one, whole frames; the anchor stays where the run began.
        const int a = frameSelectionAnchor();
        QVector<int> run;
        for (int i = qMin(a, drawingIndex); i <= qMax(a, drawingIndex); ++i)
            run << i;
        setFrameSelection(flat, layerIndex, run, a);
        return;
    }
    if (mods.testFlag(Qt::ControlModifier) && same) {
        // One frame more, or one less; the anchor is the one clicked (or, taken away, the first left).
        QVector<int> next = now;
        int anchor = drawingIndex;
        if (next.contains(drawingIndex)) {
            next.removeAll(drawingIndex);
            anchor = next.isEmpty() ? -1 : (frameSelectionAnchor() != drawingIndex ? frameSelectionAnchor() : next.first());
        } else {
            next << drawingIndex;
        }
        setFrameSelection(flat, layerIndex, next, anchor);
        return;
    }
    // A click (or the first frame of a Shift / Ctrl selection): that frame alone, the playhead to it
    // - a repeat's, or a cycle's hold's, first frame (round FC-b: `drawingIndex` is the lane's).
    const QVector<RunBlock> lane = laneBlocks(currentPanel(), layerIndex);
    if (drawingIndex < lane.size() && lane.at(drawingIndex).repeat()) {
        Panel *panel = currentPanel();
        if (panel && panel->activeLayerIndex != layerIndex)
            setActiveLayer(layerIndex);
        if (m_animatic)
            m_animatic->setPlayheadFrameInPanel(currentFlatIndex(), lane.at(drawingIndex).start);
        refreshLayerMotionUi();
    } else {
        goToDrawing(layerIndex, drawingIndex < lane.size() ? lane.at(drawingIndex).drawing : drawingIndex);
    }
    setFrameSelection(currentFlatIndex(), layerIndex, {drawingIndex}, drawingIndex);
}

bool StoryboardPage::clearFrameSelection()
{
    if (!m_layerKeyFocus.row || m_layerKeyFocus.drawingIds.isEmpty())
        return false;
    const bool had = !usableFrameSlots().isEmpty();
    setFrameSelection(m_layerKeyFocus.flat, m_layerKeyFocus.layer, {}, -1);
    return had;
}

bool StoryboardPage::focusedLayerKey(Panel **panel, int *flat, int *layer, int *key) const
{
    if (!m_layerKeyFocus.row || m_layerKeyFocus.key < 0)
        return false;
    int si = -1, pi = -1;
    if (!flatToScenePanel(m_layerKeyFocus.flat, &si, &pi))
        return false;
    Panel *p = m_scenes.at(si)->panels.at(pi);
    const int li = m_layerKeyFocus.layer, ki = m_layerKeyFocus.key;
    if (li < 0 || li >= p->layers.size() || ki >= p->layers.at(li).keys.size())
        return false; // gone - undone, or its panel is
    *panel = p;
    *flat = m_layerKeyFocus.flat;
    *layer = li;
    *key = ki;
    return true;
}

void StoryboardPage::noteLayerRowPress(QObject *receiver, QEvent *event)
{
    if (!m_layerKeyFocus.row || !receiver)
        return;
    // ONLY A WIDGET'S PRESS IS JUDGED (hand test I1b-3, 2026-11-26: "Copy Key" chosen from the
    // key's menu seven times copied nothing, each time answered by "No layer key is selected").
    // Qt sends every press to the window first (a QWindow, not a widget) and then to the widget
    // under it. The menu's window has no QMenu above it to be found below, so the press ON THE
    // MENU'S ENTRY counted as a press somewhere else and the selected key was forgotten before
    // the entry acted on its release. The checks had chosen the entries through a hook, with no
    // press at all. The widget's own delivery follows at once and is the one judged.
    if (!receiver->isWidgetType())
        return;
    // A menu - the row's own, or Edit's in the menu bar - is how the keys are used, not a press
    // somewhere else.
    for (QObject *o = receiver; o; o = o->parent())
        if (qobject_cast<QMenu *>(o) || qobject_cast<QMenuBar *>(o))
            return;
    const QPoint global = static_cast<QSinglePointEvent *>(event)->globalPosition().toPoint();
    if (!m_animatic) {
        setLayerKeyFocus(false);
        return;
    }
    if (m_animatic->pressOnLayerRow(receiver, global))
        return; // the row: it says what was chosen (layerRowPressed)
    if (m_animatic->pressPassedOnFromRows(receiver, global))
        return; // a pen's press on the rows, handed on to their parents: judged already
    if (m_animatic->pressOnTimecodeRow(receiver, global)) {
        // MOVING THE PLAYHEAD KEEPS THE KEYS (the user's answer after hand test I1b-3): a tap or a
        // drag on the timecode row is how the place for a paste is chosen, so the LAYER row stays
        // the last thing pressed and Ctrl+V pastes the copied key there. No key is the selected
        // one any more - the playhead has left it, and nothing on the row marks it - so Ctrl+C,
        // Ctrl+X and Del have no key to take until one is tapped again. (A selected block of
        // the drawings lane the same way, batch I-2: Del never takes a drawing the playhead left;
        // the frames selected too, round FC-a. The row stays chosen, in its lane: Ctrl+V pastes there.)
        if (m_layerKeyFocus.key >= 0 || !m_layerKeyFocus.drawingIds.isEmpty()) {
            const bool lane = m_layerKeyFocus.lane;
            setLayerKeyFocus(true);
            m_layerKeyFocus.lane = lane;
        }
        return;
    }
    setLayerKeyFocus(false);
}

void StoryboardPage::copyLayerKey()
{
    Panel *panel = nullptr;
    int flat = -1, li = -1, ki = -1;
    if (!focusedLayerKey(&panel, &flat, &li, &ki)) {
        sayWarning(QStringLiteral("No layer key is selected: tap a key on the LAYER row to copy it."));
        return;
    }
    const Layer &layer = panel->layers.at(li);
    const shotcam::LayerKey &key = layer.keys.at(ki);
    const bool wasReady = layerKeyPasteReady();
    m_layerKeyClip.has = true;
    m_rowClipLast = RowClip::Key; // Ctrl+V on the row pastes the key (round FC-a: or the frames copied last)
    m_layerKeyClip.key = key;
    m_layerKeyClip.place = layer.pivot + QPointF(key.pose.dx, key.pose.dy); // frame space
    m_layerKeyClip.group = isGroupLayer(layer);
    if (layerKeyPasteReady() != wasReady)
        emit layerKeyPasteChanged();
}

void StoryboardPage::cutLayerKey()
{
    Panel *panel = nullptr;
    int flat = -1, li = -1, ki = -1;
    if (!focusedLayerKey(&panel, &flat, &li, &ki)) {
        sayWarning(QStringLiteral("No layer key is selected: tap a key on the LAYER row to cut it."));
        return;
    }
    copyLayerKey();
    layerDeleteKey(flat, li, ki, QStringLiteral("Cut Layer Key"));
    setLayerKeyFocus(true); // the row stays chosen, for a paste; its key is gone
}

void StoryboardPage::pasteLayerKey()
{
    if (!m_layerKeyClip.has) {
        sayWarning(QStringLiteral("No layer key is copied yet."));
        return;
    }
    Panel *panel = currentPanel();
    if (!panel || !m_canvas || !m_animatic || m_animatic->playheadPanel() != panel) {
        sayWarning(QStringLiteral("Put the playhead on the panel to paste the key into."));
        return;
    }
    const DrawingCanvas::MotionView v = motionView();
    const int li = panel->activeLayerIndex;
    if (!v.valid || li < 0 || li >= panel->layers.size())
        return;
    const Layer &target = panel->layers.at(li);
    if (target.type == QLatin1String("background")) {
        sayWarning(QStringLiteral("The paper has no keys: choose a layer in the Layers panel to paste the key on."));
        return;
    }
    // A GROUP'S KEY PASTES ON A GROUP ONLY, a layer's on a layer (round GA-a; the user's answer 4 to GA-1).
    if (m_layerKeyClip.group && !isGroupLayer(target)) {
        sayWarning(QStringLiteral("A group's key pastes on a group: choose a folder in the Layers panel to paste it on."));
        return;
    }
    if (!m_layerKeyClip.group && isGroupLayer(target)) {
        sayWarning(QStringLiteral("A folder takes a group's key: choose a layer in the Layers panel to paste the key on."));
        return;
    }
    if (target.locked) {
        sayEditRefused(QStringLiteral("%1 is locked").arg(target.name), QPoint());
        return;
    }
    m_canvas->commitQuickShape();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    Layer &layer = panel->layers[li];
    // THE PLACE IS KEPT (answer 4): the copied key put the art's centre at `place` on the scene's
    // canvas; here the art's centre is this layer's pivot - its own, or (no keys yet) the centre
    // of its art, as the first key gives it.
    const QPointF pivot2 = layer.keys.isEmpty() ? m_canvas->artCentreOf(layer) - QPointF(panel->frameAt())
                                                : layer.pivot;
    shotcam::LayerPose pose = m_layerKeyClip.key.pose;
    pose.dx = m_layerKeyClip.place.x() - pivot2.x();
    pose.dy = m_layerKeyClip.place.y() - pivot2.y();
    if (!writeLayerKeyAtPlayhead(panel, li, pose, pivot2 + QPointF(panel->frameAt())))
        return;
    const int k = layerKeyAtPlayhead(*panel, layer);
    if (k >= 0)
        layer.keys[k].ease = m_layerKeyClip.key.ease;
    layer.animate = true; // a pasted key is used at once
    pushLayerCommand(panel, before, beforeActive, QStringLiteral("Paste Layer Key"));
    m_canvas->refreshTransformBox();
    refreshLayerCanvas();
    rebuildLayerPanel(); // the diamond
    refreshLayerMotionUi();
    reportLayerMotion(QStringLiteral("Paste Layer Key"), panel, li);
}

void StoryboardPage::keyColorsChanged()
{
    if (m_animatic)
        m_animatic->refreshLayerRow(); // both rows: the timeline's canvas repaints whole
    if (m_canvas)
        m_canvas->update();
    for (QWidget *row : m_layerRows)
        for (QAbstractButton *b : row->findChildren<QAbstractButton *>(QStringLiteral("layerAnimate")))
            b->update();
}

void StoryboardPage::onLayerEaseMark(int flat, int layerIndex, int keyIndex, const QRect &globalMarkRect)
{
    int si = -1, pi = -1;
    if (!flatToScenePanel(flat, &si, &pi))
        return;
    const Panel *panel = m_scenes.at(si)->panels.at(pi);
    if (layerIndex < 0 || layerIndex >= panel->layers.size() || keyIndex < 0
        || keyIndex >= panel->layers.at(layerIndex).keys.size())
        return;
    if (m_easePopover)
        m_easePopover->close();
    auto *popover = new EasePopover(this);
    auto *v = new QVBoxLayout(popover);
    v->setContentsMargins(0, 0, 0, 0);
    auto *row = new EaseChoiceRow(panel->layers.at(layerIndex).keys.at(keyIndex).ease,
                                  QStringLiteral("The move after key %1 of %2").arg(keyIndex + 1)
                                      .arg(panel->layers.at(layerIndex).name),
                                  false, true, QSize(36, 28), 4, QMargins(6, 6, 6, 6),
                                  [this, flat, layerIndex, keyIndex](shotcam::Ease e) {
                                      layerSetKeyEase(flat, layerIndex, keyIndex, e);
                                  },
                                  popover);
    v->addWidget(row);
    // Ctrl+Z / Ctrl+Y close it and undo / redo, as with every popover (the UI tidy-up round).
    sankopop::UndoKeys::watch(popover, [this](bool redo) { redo ? editRedo() : editUndo(); });
    popover->adjustSize();
    const QRect area = (QGuiApplication::screenAt(globalMarkRect.center())
                            ? QGuiApplication::screenAt(globalMarkRect.center())
                            : QGuiApplication::primaryScreen())->availableGeometry();
    QPoint at(globalMarkRect.center().x() - popover->width() / 2, globalMarkRect.top() - popover->height() - 4);
    if (at.y() < area.top())
        at.setY(globalMarkRect.bottom() + 5);
    at.setX(qBound(area.left(), at.x(), qMax(area.left(), area.right() - popover->width())));
    popover->move(at);
    m_easePopover = popover;
    popover->show();
}

// Any selected group row pulls its whole member block into the operation
// (delete / duplicate / move act on blocks). Ascending, deduplicated.
QVector<int> StoryboardPage::expandGroupBlocks(const QVector<int> &indices) const
{
    const Panel *panel = currentPanel();
    if (!panel)
        return indices;
    QSet<int> out;
    for (int idx : indices) {
        if (idx < 0 || idx >= panel->layers.size())
            continue;
        out.insert(idx);
        const Layer &layer = panel->layers.at(idx);
        if (isGroupLayer(layer))
            for (int i = 0; i < panel->layers.size(); ++i)
                if (panel->layers.at(i).groupId == layer.id)
                    out.insert(i);
    }
    QVector<int> sorted(out.begin(), out.end());
    std::sort(sorted.begin(), sorted.end());
    return sorted;
}

// --- FRAME-BY-FRAME DRAWINGS (batch I-2, 2026-11-26; Figma I-2 727:757, approved) -----------
// See StoryboardPage.h. The model is Layer::drawings (StoryboardModel.h): the layer's own
// pixels are the drawing it shows, so the canvas, the tools and the history work on the
// drawing under the playhead with the code that has always worked on a layer.

double StoryboardPage::placeInPanel(const Panel *panel) const
{
    if (!panel || !m_animatic || m_animatic->playheadPanel() != panel)
        return 0.0;
    const int frames = qMax(1, shotcam::panelFrames(*panel, cameraFps()));
    return shotcam::panelAt(qBound(0, m_animatic->playheadFrameInPanel(), frames - 1), frames);
}

bool StoryboardPage::thumbRefreshPendingForTest() const
{
    return m_thumbTimer && m_thumbTimer->isActive();
}

// The place of a panel's last frame (the onion skin's ghost of the panel before).
double StoryboardPage::lastPlaceOf(const Panel *panel) const
{
    if (!panel)
        return 0.0;
    const int frames = qMax(1, shotcam::panelFrames(*panel, cameraFps()));
    return shotcam::panelAt(frames - 1, frames);
}

void StoryboardPage::settleDrawingsAtPlayhead(Panel *panel)
{
    if (panel && panel->hasRuns())
        panel->showDrawingsAtPlace(placeInPanel(panel));
}

bool StoryboardPage::showDrawingsAtPlayhead()
{
    Panel *panel = currentPanel();
    if (!panel || !m_canvas || !panel->hasRuns())
        return false;
    const double at = placeInPanel(panel);
    bool needed = false;
    for (const Layer &layer : std::as_const(panel->layers))
        if (panel->layerHasRun(layer) && panel->drawingAtPlace(layer, at) != layer.shown)
            needed = true;
    if (!needed) {
        // (Round FC-b: from a frame to one of its repeats the drawing stays, its neighbours in time
        // do not - the onion skin's ghosts follow the playhead.)
        const Layer *active = panel->activeLayer();
        if (active && active->hasCycles() && m_canvas->isOnionSkinEnabled())
            updateDrawingGhosts();
        return false;
    }
    // Whatever is live lands first, on the drawing it was made on: a stroke on its way from
    // the engine, a shape, a floating selection, a Move under way.
    m_canvas->settleForLayerChange();
    panel->showDrawingsAtPlace(at);
    panel->unfoldNow();      // the drawings now shown, as full images for the tools
    m_layerFolder->sweep();  // the ones left fold at rest, on workers
    m_canvas->invalidateComposite();
    m_canvas->refreshTransformBox(); // the Move box holds the drawing under the playhead
    m_canvas->update();
    refreshLayerThumbs();
    refreshOnionForDrawing();
    m_canvas->refreshNoteBar(); // "Seagull · drawing 3 of 10 · 2 frames"
    return true;
}

void StoryboardPage::refreshLayerThumbs()
{
    Panel *panel = currentPanel();
    if (!panel)
        return;
    for (QWidget *row : m_layerRows) {
        const int idx = row->property("layerIndex").toInt();
        if (idx < 0 || idx >= panel->layers.size() || !panel->layerHasRun(panel->layers.at(idx)))
            continue;
        if (QLabel *thumb = row->findChild<QLabel *>(QStringLiteral("layerThumb")))
            thumb->setPixmap(layerThumb(panel->layers.at(idx)));
    }
}

void StoryboardPage::refreshOnionForDrawing()
{
    if (!m_canvas)
        return;
    updateDrawingGhosts(); // (OS-1: no panel's ghost comes or goes with the drawing any more)
}

QPixmap StoryboardPage::drawingGhostFor(const LayerPixels &px, const QColor &tint, bool before)
{
    const qint64 key = px.contentKey();
    for (GhostEntry &entry : m_ghostCache)
        if (entry.key == key && entry.tint == tint.rgb()) {
            entry.used = ++m_ghostClock;
            entry.before = before;
            return entry.pixmap;
        }
    GhostEntry made;
    made.key = key;
    made.tint = tint.rgb();
    made.before = before;
    made.pixmap = DrawingCanvas::drawingGhost(px.pixels(), tint);
    ++m_onionBuilds;
    made.used = ++m_ghostClock;
    m_ghostCache.append(made);
    // A few stage-sized pictures at most (a 4K one is 32 MB): what is shown now - up to the two
    // sides' three each - and never fewer than four, so a step back finds the ghosts it just had.
    const int kKept = qMax(4, SankoOnionSkin::choice(SankoOnionSkin::Side::Before).count
                                  + SankoOnionSkin::choice(SankoOnionSkin::Side::After).count);
    while (m_ghostCache.size() > kKept) {
        int oldest = 0;
        for (int i = 1; i < m_ghostCache.size(); ++i)
            if (m_ghostCache.at(i).used < m_ghostCache.at(oldest).used)
                oldest = i;
        m_ghostCache.removeAt(oldest);
    }
    return made.pixmap;
}

// THE DRAWINGS BEFORE AND AFTER (the user's answer 5): on the selected layer's run, as many
// as Preferences > Onion Skin shows on each side, each side in its colour - the nearest at the
// opacity set, each one further at 60 % of the one before it. The farthest first and the
// drawing before last, so the one the artist is working from is on top. On the run's first
// drawing there is none before (until OS-1 the previous panel's ghost stood in; it is the
// Light Table's now); on its last none after. My reading of "first": the drawings AFTER show
// there too.
void StoryboardPage::updateDrawingGhosts()
{
    if (!m_canvas)
        return;
    QVector<DrawingCanvas::OnionGhost> ghosts;
    const Panel *panel = currentPanel();
    const Layer *layer = panel ? panel->activeLayer() : nullptr;
    if (m_canvas->isOnionSkinEnabled() && layer && panel->layerHasRun(*layer) && layer->hasCycles()
        && panel->layerEffectivelyVisible(*layer)) {
        // WITH A CYCLE (round FC-b, Figma FC-1 section 6): the frames before and after as they play -
        // on a repeat, its neighbours in time, the lane's blocks either side of the playhead's.
        using SankoOnionSkin::Side;
        const QVector<RunBlock> lane = laneBlocks(panel, panel->activeLayerIndex);
        const DrawingCanvas::MotionView v = motionView();
        int current = v.valid ? Layer::runBlockAt(lane, v.frame) : -1;
        for (int i = 0; i < lane.size() && current < 0; ++i)
            if (lane.at(i).drawing == layer->shown)
                current = i;
        for (Side side : {Side::After, Side::Before}) {
            const SankoOnionSkin::Choice choice = SankoOnionSkin::choice(side);
            for (int distance = choice.count; distance >= 1 && current >= 0; --distance) {
                const int at = side == Side::Before ? current - distance : current + distance;
                if (at < 0 || at >= lane.size())
                    continue;
                DrawingCanvas::OnionGhost ghost;
                ghost.pixmap = drawingGhostFor(layer->pixelsOf(lane.at(at).drawing), choice.color, side == Side::Before);
                ghost.opacity = SankoOnionSkin::opacityAt(side, distance);
                ghost.drawing = lane.at(at).drawing;
                ghost.before = side == Side::Before;
                ghosts.append(ghost);
            }
        }
    } else if (m_canvas->isOnionSkinEnabled() && layer && panel->layerHasRun(*layer)
        && panel->layerEffectivelyVisible(*layer)) {
        using SankoOnionSkin::Side;
        const int shown = layer->shown, count = int(layer->drawings.size());
        for (Side side : {Side::After, Side::Before}) {
            const SankoOnionSkin::Choice choice = SankoOnionSkin::choice(side);
            for (int distance = choice.count; distance >= 1; --distance) {
                const int index = side == Side::Before ? shown - distance : shown + distance;
                if (index < 0 || index >= count)
                    continue;
                DrawingCanvas::OnionGhost ghost;
                ghost.pixmap = drawingGhostFor(layer->pixelsOf(index), choice.color, side == Side::Before);
                ghost.opacity = SankoOnionSkin::opacityAt(side, distance);
                ghost.drawing = index;
                ghost.before = side == Side::Before;
                ghosts.append(ghost);
            }
        }
    }
    m_canvas->setDrawingGhosts(ghosts);
}

void StoryboardPage::onionSkinSettingsChanged(OnionChange what)
{
    if (what == OnionChange::Opacity) {
        // Nothing is built: the same pictures at their new opacities (the cache answers).
        updateDrawingGhosts();
        if (m_canvas)
            m_canvas->update();
        return;
    }
    if (what == OnionChange::Color) {
        // The ghosts that are up, coloured again where they lie. The canvas lets go of its
        // copies first, so each picture is coloured in place and none is copied to do it.
        if (m_canvas)
            m_canvas->setDrawingGhosts({});
        using SankoOnionSkin::Side;
        for (GhostEntry &entry : m_ghostCache) {
            const QColor now = SankoOnionSkin::choice(entry.before ? Side::Before : Side::After).color;
            if (entry.tint == now.rgb())
                continue;
            DrawingCanvas::recolourGhost(entry.pixmap, now);
            entry.tint = now.rgb();
            ++m_onionRecolours;
        }
        updateDrawingGhosts();
        if (m_animatic) // the LAYER row's blocks carry the two colours while the onion skin is on
            m_animatic->refreshLayerRow();
        return;
    }
    m_ghostCache.clear();
    updateOnionGhost();
}

void StoryboardPage::reportLayerDrawing(const QString &what, const Panel *panel, int layerIndex)
{
    if (!panel || layerIndex < 0 || layerIndex >= panel->layers.size())
        return;
    const Layer &layer = panel->layers.at(layerIndex);
    int flat = 0;
    for (const Scene *s : m_scenes) {
        const int at = s->panels.indexOf(const_cast<Panel *>(panel));
        if (at >= 0) {
            flat += at;
            break;
        }
        flat += s->panels.size();
    }
    QStringList starts;
    for (const LayerDrawing &drawing : layer.drawings)
        starts << QString::number(drawing.start);
    const DrawingCanvas::MotionView v = motionView();
    emit layerDrawingEdited({{QStringLiteral("what"), what},
                             {QStringLiteral("layer"), layer.name},
                             {QStringLiteral("panel"), flat},
                             {QStringLiteral("frame"), panel == currentPanel() && v.valid ? v.frame : -1},
                             {QStringLiteral("frames"), shotcam::panelFrames(*panel, cameraFps())},
                             {QStringLiteral("drawings"), layer.drawingCount()},
                             {QStringLiteral("shown"), layer.hasRun() ? layer.shown + 1 : 1},
                             {QStringLiteral("starts"), starts.join(QStringLiteral(", "))}});
}

bool StoryboardPage::newDrawing(bool fromThisOne)
{
    Panel *panel = currentPanel();
    if (!panel || !m_canvas || !m_undoStack || (m_animatic && m_animatic->previewVisible()))
        return false;
    const int index = panel->activeLayerIndex;
    if (index < 0 || index >= panel->layers.size())
        return false;
    // THE ENTRIES' NAMES (the user's note 8, 2026-11-26): New Frame, Duplicate Frame, Delete Frame -
    // in the menus, the +'s tooltip, the undo step and the notes that begin with the name.
    const QString what = fromThisOne ? QStringLiteral("Duplicate Frame") : QStringLiteral("New Frame");
    {
        const Layer &target = panel->layers.at(index);
        if (isGroupLayer(target)) {
            sayWarning(what + QStringLiteral(": choose a layer, not a folder."));
            return false;
        }
        if (target.type == QLatin1String("background")) {
            sayWarning(what + QStringLiteral(": the Background has one frame. Choose a layer."));
            return false;
        }
        if (target.is3D()) { // round 3B: its one picture is its model's
            sayWarning(what + QStringLiteral(": %1 is a 3D layer, which has no frames. Choose a layer to draw on.")
                                  .arg(target.name));
            return false;
        }
        if (target.locked) {
            sayEditRefused(QStringLiteral("%1 is locked").arg(target.name), QCursor::pos());
            return false;
        }
    }
    const int fps = cameraFps();
    const DrawingCanvas::MotionView v = motionView();
    const int frames = v.valid ? v.frames : qMax(1, shotcam::panelFrames(*panel, fps));
    const int playhead = v.valid ? v.frame : 0;

    // Where it would go, on a copy counted in the project's frames: nothing changes until it fits.
    Layer probe = panel->layers.at(index);
    probe.countRunAt(fps);
    const int count = probe.drawingCount();
    // AMONG A CYCLE'S REPEATS (round FC-b, Figma FC-1 section 4): refused in amber - a frame goes
    // among the frames it repeats (the repeats follow), or the repeats become frames first. (The
    // run's order is worked on as if there were no cycle: plainDrawingAt.)
    int repeatCycle = -1;
    RunBlock repeatBlock;
    const int repeated = probe.hasCycles() ? probe.repeatAt(playhead, frames, &repeatCycle, &repeatBlock) : -1;
    if (repeated >= 0 && !repeatBlock.hold) {
        sayWarning(amongRepeatsNote(playhead, probe, repeatCycle, repeated));
        return false;
    }
    const int cur = probe.hasRun() ? probe.plainDrawingAt(playhead) : 0;
    const int curStart = probe.drawingStart(cur);
    // ON 2S: at the playhead, never sooner than two frames after the drawing under it starts.
    const int start = qMax(playhead, curStart + 2);
    const bool last = cur + 1 >= count;
    // IN THE MIDDLE OF A RUN the drawing under the playhead is split and nothing later moves;
    // with no room left in it, the later drawings move on to make two frames.
    const int shift = !last && start >= probe.drawingStart(cur + 1) ? start + 2 - probe.drawingStart(cur + 1) : 0;
    if (start > frames - 1) {
        sayWarning(what + QStringLiteral(": no frame is left for it before the panel's end. Make the panel longer, "
                                         "or put the playhead earlier."));
        return false;
    }
    if (!last && probe.drawingStart(count - 1) + shift > frames - 1) {
        sayWarning(what + QStringLiteral(": no room here - the later frames would pass the panel's end. Make the "
                                         "panel longer first."));
        return false;
    }
    // IN A CYCLE'S LAST DRAWN FRAME (round FC-b) the new frame is one of the cycle's - where its
    // repeats start stays; when on 2s it would land on its repeats, there is no room for it.
    int joinCycle = -1;
    Layer::CycleSpan joinSpan;
    if (probe.hasCycles()) {
        const int c = probe.cycleOfDrawing(cur);
        if (c >= 0 && probe.cycleSpan(c, &joinSpan) && cur == joinSpan.b && playhead < joinSpan.repeats) {
            if (start >= joinSpan.repeats) {
                const int left = joinSpan.repeats - playhead;
                sayWarning(what + QStringLiteral(": frame %1 ends the cycle and its repeats start %2 later - put the "
                                                 "playhead earlier in it, or Make Repeats into Frames first")
                                      .arg(cur + 1)
                                      .arg(left == 1 ? QStringLiteral("1 frame") : QStringLiteral("%1 frames").arg(left)));
                return false;
            }
            joinCycle = c;
        }
    }

    m_canvas->settleForLayerChange(); // whatever is live lands on the drawing it was made on
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    Layer &layer = panel->layers[index];
    if (!layer.hasRun()) {
        // A layer with one drawing becomes a run: that drawing is its first.
        layer.drawings.clear();
        LayerDrawing first;
        first.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        layer.drawings.append(first);
        layer.shown = 0;
        layer.runRate = fps;
    } else {
        layer.countRunAt(fps);
    }
    if (shift != 0 && cur + 1 < layer.drawings.size())
        layer.shiftDrawingsFrom(cur + 1, shift); // (round FC-b: a cycle after it keeps its length)
    LayerDrawing made;
    made.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    made.start = start;
    if (fromThisOne) {
        // A copy of the drawing under the playhead: its pixels shared until one is drawn on (after a
        // cycle's end, the frame it ended on - round FC-b).
        const int seen = layer.drawingAt(playhead);
        made.px = seen == layer.shown ? static_cast<const LayerPixels &>(layer) : layer.drawings.at(seen).px;
    } else {
        made.px.image = makeLayerImage(panel->canvasSize());
        made.px.stageRect = QRect(-panel->frameAt(), panel->canvasSize());
    }
    layer.drawings.insert(cur + 1, made);
    if (layer.shown > cur)
        ++layer.shown;
    if (joinCycle >= 0 && joinCycle < layer.cycles.size()) {
        // One of the cycle's now, its last: as long as the rest of the frame it split was in it.
        layer.cycles[joinCycle].lastId = made.id;
        layer.cycles[joinCycle].lastLength = joinSpan.repeats - start;
    }
    layer.normalizeCycles();

    // The playhead steps onto it, and it is the drawing on the canvas.
    if (m_animatic && playhead != start)
        m_animatic->setPlayheadFrameInPanel(currentFlatIndex(), start);
    settleDrawingsAtPlayhead(panel);
    panel->unfoldNow();
    pushLayerCommand(panel, before, beforeActive, what);
    m_layerFolder->sweep();
    m_canvas->refreshTransformBox();
    refreshLayerCanvas();
    rebuildLayerPanel();
    refreshLayerMotionUi();
    refreshOnionForDrawing();
    m_canvas->refreshNoteBar();
    reportLayerDrawing(what, panel, index);
    return true;
}

bool StoryboardPage::deleteDrawing(int layerIndex, int drawingIndex)
{
    Panel *panel = currentPanel();
    if (!panel || !m_canvas || !m_undoStack || layerIndex < 0 || layerIndex >= panel->layers.size())
        return false;
    {
        const Layer &target = panel->layers.at(layerIndex);
        if (!panel->layerHasRun(target)) {
            sayWarning(QStringLiteral("Delete Frame: this is the layer's only frame. Clear Layer empties it."));
            return false;
        }
        if (drawingIndex < 0 || drawingIndex >= target.drawings.size())
            return false;
        if (target.locked) {
            sayEditRefused(QStringLiteral("%1 is locked").arg(target.name), QCursor::pos());
            return false;
        }
    }
    m_canvas->settleForLayerChange();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    Layer &layer = panel->layers[layerIndex];
    layer.countRunAt(cameraFps());
    // The one before it holds over its frames; the first one's go to the one after - in a cycle
    // too (round FC-b: its repeats follow; a cycle left with one frame goes).
    if (drawingIndex == layer.shown)
        layer.show(drawingIndex > 0 ? drawingIndex - 1 : 1);
    layer.forgetDrawingInCycles(drawingIndex);
    layer.drawings.removeAt(drawingIndex);
    if (layer.shown > drawingIndex)
        --layer.shown;
    layer.drawings[0].start = 0;
    if (layer.drawings.size() == 1) {
        // One drawing left: a layer as any other, that drawing its own pixels.
        layer.drawings.clear();
        layer.shown = 0;
    }
    layer.normalizeCycles();
    settleDrawingsAtPlayhead(panel);
    panel->unfoldNow();
    pushLayerCommand(panel, before, beforeActive, QStringLiteral("Delete Frame"));
    m_layerFolder->sweep();
    m_canvas->refreshTransformBox();
    refreshLayerCanvas();
    rebuildLayerPanel();
    refreshLayerMotionUi();
    refreshOnionForDrawing();
    m_canvas->refreshNoteBar();
    reportLayerDrawing(QStringLiteral("Delete Frame"), panel, layerIndex);
    return true;
}

bool StoryboardPage::moveDrawingCut(int layerIndex, int drawingIndex, int startFrame, bool alone)
{
    Panel *panel = currentPanel();
    if (!panel || !m_canvas || !m_undoStack || layerIndex < 0 || layerIndex >= panel->layers.size())
        return false;
    const int fps = cameraFps();
    Layer probe = panel->layers.at(layerIndex);
    if (!panel->layerHasRun(probe) || drawingIndex < 1 || drawingIndex >= probe.drawings.size())
        return false; // the first drawing starts the panel: it has no cut to drag
    if (probe.locked) {
        sayEditRefused(QStringLiteral("%1 is locked").arg(probe.name), QCursor::pos());
        return false;
    }
    probe.countRunAt(fps);
    const int frames = qMax(1, shotcam::panelFrames(*panel, fps));
    // Never onto the drawing before it (a drawing is at least one frame). Alone, never onto
    // the one after it either; with the later drawings, the dragged cut stays in the panel -
    // what it pushes past the end is kept, unseen, as a shorter panel keeps it.
    const int least = probe.drawingStart(drawingIndex - 1) + 1;
    const int most = alone && drawingIndex + 1 < probe.drawings.size() ? probe.drawingStart(drawingIndex + 1) - 1
                                                                      : frames - 1;
    const int start = qBound(least, startFrame, qMax(least, most));
    const int delta = start - probe.drawingStart(drawingIndex);
    if (delta == 0)
        return false;
    m_canvas->settleForLayerChange();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    Layer &layer = panel->layers[layerIndex];
    layer.countRunAt(fps);
    // (Round FC-b: Layer::moveCut - the timeline's drag shows the same - keeps each cycle with it:
    // its end moves with the time after the cut; alone, its repeats start where they did.)
    layer.moveCut(drawingIndex, start, alone);
    // ("Move Drawing Cut" / "Change Drawing Length" until 2026-11-27: "frame" everywhere.)
    const QString what = alone ? QStringLiteral("Move Frame Cut") : QStringLiteral("Change Frame Length");
    settleDrawingsAtPlayhead(panel);
    panel->unfoldNow();
    pushLayerCommand(panel, before, beforeActive, what);
    m_layerFolder->sweep();
    m_canvas->refreshTransformBox();
    refreshLayerCanvas();
    refreshLayerThumbs();
    refreshLayerMotionUi();
    refreshOnionForDrawing();
    m_canvas->refreshNoteBar();
    reportLayerDrawing(what, panel, layerIndex);
    return true;
}

void StoryboardPage::goToDrawing(int layerIndex, int drawingIndex)
{
    Panel *panel = currentPanel();
    if (!panel || !m_animatic || layerIndex < 0 || layerIndex >= panel->layers.size())
        return;
    Layer probe = panel->layers.at(layerIndex);
    if (!panel->layerHasRun(probe) || drawingIndex < 0 || drawingIndex >= probe.drawings.size())
        return;
    const int fps = cameraFps();
    probe.countRunAt(fps);
    const int frames = qMax(1, shotcam::panelFrames(*panel, fps));
    if (probe.drawingStart(drawingIndex) > frames - 1) {
        sayNote(QStringLiteral("Frame %1 starts after the panel's end. Make the panel longer to see it.")
                    .arg(drawingIndex + 1));
        return;
    }
    if (panel->activeLayerIndex != layerIndex)
        setActiveLayer(layerIndex);
    m_animatic->setPlayheadFrameInPanel(currentFlatIndex(), probe.drawingStart(drawingIndex));
    refreshLayerMotionUi();
}

// LEFT / RIGHT (see the header): one frame from the playhead. Over a panel's edge the bar says
// where it landed ("OCEAN  ·  panel 2  ·  frame 1"); every other step shows in the run's own
// note. At the film's first or last frame nothing happens.
void StoryboardPage::stepFrame(int delta)
{
    if (!m_animatic)
        return;
    if (m_animatic->isPlaying())
        m_animatic->togglePlay(); // a playing film pauses first, then steps (answer 3)
    int flat = -1, frame = 0;
    if (!m_animatic->frameFromPlayhead(delta, &flat, &frame))
        return;
    const bool crossed = flat != m_animatic->currentFlatIndex();
    // In the workspace a step is a scrub: the panel it lands in is selected and the canvas
    // shows the frame. With the film up it stays in the preview, as a paused film's frame.
    if (!m_animatic->previewVisible() && flat != currentFlatIndex())
        selectFlatPanel(flat);
    m_animatic->setPlayheadFrameInPanel(flat, frame);
    if (!crossed)
        return;
    int scene = -1, panel = -1;
    if (!flatToScenePanel(flat, &scene, &panel))
        return;
    const QString dot = QStringLiteral("  ") + QChar(0x00B7) + QStringLiteral("  ");
    const QString sceneName = m_scenes.at(scene)->location.trimmed().isEmpty()
        ? QStringLiteral("Scene %1").arg(scene + 1)
        : m_scenes.at(scene)->location.trimmed();
    sayNote(sceneName + dot + QStringLiteral("panel %1").arg(panel + 1) + dot
            + QStringLiteral("frame %1").arg(frame + 1));
}

// SHIFT+LEFT / SHIFT+RIGHT (see the header): the selected layer's frame before or after the one
// at the playhead - the start of that block on the FRAMES lane, as a tap on it (goToDrawing).
// A layer with one frame - or a folder, or no layer, or the film paused in another panel than
// the selected one - steps to the panel before or after instead. At the layer's first or last
// frame the bar says so, in grey.
void StoryboardPage::stepLayerFrame(int delta)
{
    if (!m_animatic)
        return;
    if (m_animatic->isPlaying())
        m_animatic->togglePlay();
    Panel *panel = currentPanel();
    const int index = panel ? panel->activeLayerIndex : -1;
    const bool onPanel = panel && m_animatic->currentFlatIndex() == currentFlatIndex();
    if (!onPanel || index < 0 || index >= panel->layers.size() || !panel->layerHasRun(panel->layers.at(index))) {
        if (delta < 0)
            m_animatic->goPrev();
        else
            m_animatic->goNext();
        return;
    }
    Layer counted = panel->layers.at(index); // a copy: the counting is the workspace's (countRunAt)
    counted.countRunAt(cameraFps());
    const int frame = m_animatic->playheadFrameInPanel();
    if (counted.hasCycles()) {
        // WITH A CYCLE (round FC-b): the lane's blocks in time - a repeat is a frame to step to.
        const QVector<RunBlock> lane = laneBlocks(panel, index);
        int current = 0;
        for (int i = 0; i < lane.size(); ++i)
            if (lane.at(i).start <= frame)
                current = i;
        const int target = current + (delta < 0 ? -1 : 1);
        if (target < 0 || target >= lane.size()) {
            sayNote(target < 0 ? QStringLiteral("%1's first frame: nothing before it").arg(counted.name)
                               : QStringLiteral("%1's last frame: nothing after it").arg(counted.name));
            return;
        }
        if (lane.at(target).repeat())
            m_animatic->setPlayheadFrameInPanel(currentFlatIndex(), lane.at(target).start);
        else
            goToDrawing(index, lane.at(target).drawing);
        return;
    }
    int current = 0;
    for (int i = 0; i < counted.drawings.size(); ++i)
        if (counted.drawingStart(i) <= frame)
            current = i;
    const int target = current + (delta < 0 ? -1 : 1);
    if (target < 0 || target >= counted.drawings.size()) {
        sayNote(target < 0 ? QStringLiteral("%1's first frame: nothing before it").arg(counted.name)
                           : QStringLiteral("%1's last frame: nothing after it").arg(counted.name));
        return;
    }
    goToDrawing(index, target);
}

bool StoryboardPage::arrowKeyStaysWith(QObject *receiver, QKeyEvent *event)
{
    const int key = event->key();
    if (key != Qt::Key_Left && key != Qt::Key_Right && key != Qt::Key_Up && key != Qt::Key_Down)
        return false;
    if (event->modifiers() & ~(Qt::ShiftModifier | Qt::KeypadModifier))
        return false; // Ctrl+Left / Ctrl+Right are the panel's move, wherever the keyboard is
    auto *widget = qobject_cast<QWidget *>(receiver);
    if (!widget || !m_pointerKnown || !widget->isVisible())
        return false;
    // The workspace's widgets that use the arrows themselves: a slider (the Stroke size, the
    // Zoom and Rotate sliders, the sound's volume) and a drop-down list. Not a scroll area:
    // its arrows only scroll, and the frames are wanted there.
    if (!widget->inherits("QAbstractSlider") && !widget->inherits("SankoSlider")
        && !widget->inherits("QComboBox") && !widget->inherits("QAbstractItemView"))
        return false;
    if (!widget->rect().contains(widget->mapFromGlobal(m_pointerGlobal).toPoint()))
        return false; // the pointer is elsewhere: the arrows are the frames'
    event->accept(); // the widget's own: no shortcut takes the key
    return true;
}

// UP / DOWN OVER THE LAYERS LIST (the user's word after hand test LR, 2026-11-28): "While the
// pointer is over the Layers list, Up/Down select the layer above or below, as a click on it
// would. Everywhere else Up/Down still change panels, and Left/Right and Shift+Left/Right still
// step frames, over the Layers list too." Nothing in the list used Up / Down before: only Qt's
// own scrolling of a scroll area that has the keyboard, which the arrow shortcuts take first
// since round LR. The rows run top to bottom from the frontmost layer (rebuildLayerPanel: the
// highest index first), and a layer inside a closed folder has no row - so the row above is the
// shown row with the least index over the selected layer's, the row below the one with the
// greatest index under it. At the top or the bottom row the key stays in the list and nothing
// moves. One a press, as Up / Down are.
bool StoryboardPage::layerListArrow(bool up)
{
    if (!m_layerListScroll || !m_layerListScroll->isVisible() || !m_pointerKnown)
        return false;
    const QPoint at = m_layerListScroll->mapFromGlobal(m_pointerGlobal).toPoint();
    if (!m_layerListScroll->rect().contains(at))
        return false; // the pointer is elsewhere: the panels'
    Panel *panel = currentPanel();
    if (!panel || panel->layers.isEmpty())
        return true;
    const int active = panel->activeLayerIndex;
    int target = -1;
    for (QWidget *row : std::as_const(m_layerRows)) {
        const int i = row->property("layerIndex").toInt();
        if (i < 0 || i >= panel->layers.size())
            continue;
        if (up ? (i > active && (target < 0 || i < target)) : (i < active && (target < 0 || i > target)))
            target = i;
    }
    if (target < 0)
        return true; // the top row or the bottom one: nothing above or below it
    layerRowClicked(target, Qt::NoModifier); // as a click on the row would
    for (QWidget *row : std::as_const(m_layerRows)) // (read again: a click may rebuild the rows)
        if (row->property("layerIndex").toInt() == target) {
            m_layerListScroll->ensureWidgetVisible(row, 0, 0);
            break;
        }
    return true;
}

QList<int> StoryboardPage::layerSelectionForTest() const
{
    QList<int> selection = m_layerSelection.values();
    std::sort(selection.begin(), selection.end());
    return selection;
}

bool StoryboardPage::arrowKeysArmedForTest() const
{
    if (m_arrowKeys.isEmpty())
        return false;
    for (QShortcut *key : m_arrowKeys)
        if (!key->isEnabled())
            return false;
    return true;
}

// The drawings lane's menu (Figma I-2 section 2): New Frame, Duplicate Frame - at the playhead,
// on the selected layer - and Delete Frame, the block under the pointer's. (They were "New
// Drawing", "New Drawing from This One", "Delete Drawing" until the user's note 8, 2026-11-26.)
void StoryboardPage::onDrawingsLaneMenu(int layerIndex, int drawingIndex, const QPoint &globalPos)
{
    Panel *panel = currentPanel();
    if (!panel || layerIndex < 0 || layerIndex >= panel->layers.size())
        return;
    QMenu menu(this);
    menu.setObjectName(QStringLiteral("layerDrawingMenu"));
    menu.setStyleSheet(layerKeyMenuSheet());
    // ROUND FC-b: `drawingIndex` is the lane's (a cycle's repeats count). A REPEAT'S MENU (Figma
    // FC-1 section 4): the cycle's own entries, then Copy and Paste at the Playhead.
    Layer counted;
    const QVector<RunBlock> lane = laneBlocks(panel, layerIndex, &counted);
    const RunBlock pressed = drawingIndex >= 0 && drawingIndex < lane.size() ? lane.at(drawingIndex) : RunBlock();
    if (drawingIndex >= 0 && drawingIndex < lane.size() && pressed.repeat()) {
        const int cycle = pressed.cycle;
        QAction *edit = menu.addAction(QStringLiteral("Edit Cycle..."));
        edit->setObjectName(QStringLiteral("layerCycleEdit"));
        connect(edit, &QAction::triggered, this,
                [this, layerIndex, cycle, globalPos] { openCyclePopover(layerIndex, cycle, globalPos); });
        QAction *endHere = menu.addAction(QStringLiteral("End Cycle at the Playhead"));
        endHere->setObjectName(QStringLiteral("layerCycleEndHere"));
        {
            const DrawingCanvas::MotionView v = motionView();
            const int at = v.valid ? Layer::runBlockAt(lane, v.frame) : -1;
            const bool onRepeat = at >= 0 && lane.at(at).cycle == cycle && lane.at(at).pass >= 2;
            sankoGreyWithReason(&menu, endHere, QStringLiteral("Put the playhead on one of the cycle's repeats."),
                                !onRepeat);
        }
        connect(endHere, &QAction::triggered, this, [this, layerIndex, cycle] { endCycleAtPlayhead(layerIndex, cycle); });
        QAction *intoFrames = menu.addAction(QStringLiteral("Make Repeats into Frames"));
        intoFrames->setObjectName(QStringLiteral("layerCycleIntoFrames"));
        connect(intoFrames, &QAction::triggered, this,
                [this, layerIndex, cycle] { makeRepeatsIntoFrames(layerIndex, cycle); });
        QAction *remove = menu.addAction(QStringLiteral("Remove Cycle"));
        remove->setObjectName(QStringLiteral("layerCycleRemove"));
        connect(remove, &QAction::triggered, this, [this, layerIndex, cycle] { removeCycle(layerIndex, cycle); });
        menu.addSeparator();
        const QVector<int> picked = usableFrameSlots();
        const int count = qMax(1, int(picked.size()));
        QAction *copyAct = menu.addAction(
            (count == 1 ? QStringLiteral("Copy Frame") : QStringLiteral("Copy %1 Frames").arg(count))
            + QStringLiteral("\tCtrl+C"));
        copyAct->setObjectName(QStringLiteral("layerFramesCopy"));
        connect(copyAct, &QAction::triggered, this, [this] { copyFrames(); });
        QAction *pasteAct = menu.addAction(QStringLiteral("Paste Frames at the Playhead\tCtrl+V"));
        pasteAct->setObjectName(QStringLiteral("layerFramesPaste"));
        sankoGreyWithReason(&menu, pasteAct, QStringLiteral("No frames are copied yet."), !m_frameClip.has);
        connect(pasteAct, &QAction::triggered, this, [this] { pasteFrames(false); });
        if (m_clipMenuHookForTest) {
            m_clipMenuHookForTest(&menu);
            return;
        }
        menu.exec(globalPos);
        return;
    }
    if (drawingIndex >= 0 && drawingIndex < lane.size())
        drawingIndex = pressed.drawing; // a drawn frame: from here on, its drawing
    QAction *fresh = menu.addAction(QStringLiteral("New Frame\tN"));
    fresh->setObjectName(QStringLiteral("layerDrawingNew"));
    connect(fresh, &QAction::triggered, this, [this] { newDrawing(false); });
    // ROUND FC-a (Figma FC-1 section 2): on a frame or a selection, its Copy, Cut, the two Pastes
    // and Delete, counted ("Copy 3 Frames"); off a frame, New Frame and Paste Frames at the Playhead.
    // The Pastes are greyed until frames are copied, their reason a hover tooltip (the user's rule).
    const QVector<int> sel = drawingIndex >= 0 ? usableFrameSelection() : QVector<int>();
    const int n = qMax(1, int(sel.size()));
    const QString frames = n == 1 ? QStringLiteral("Frame") : QStringLiteral("%1 Frames").arg(n);
    if (drawingIndex >= 0) {
        QAction *copy = menu.addAction(QStringLiteral("Duplicate Frame"));
        copy->setObjectName(QStringLiteral("layerDrawingNewFrom"));
        connect(copy, &QAction::triggered, this, [this] { newDrawing(true); });
        menu.addSeparator();
        QAction *copyFramesAct = menu.addAction(QStringLiteral("Copy %1\tCtrl+C").arg(frames));
        copyFramesAct->setObjectName(QStringLiteral("layerFramesCopy"));
        connect(copyFramesAct, &QAction::triggered, this, [this] { copyFrames(); });
        QAction *cutFramesAct = menu.addAction(QStringLiteral("Cut %1\tCtrl+X").arg(frames));
        cutFramesAct->setObjectName(QStringLiteral("layerFramesCut"));
        connect(cutFramesAct, &QAction::triggered, this, [this] { cutFrames(); });
    }
    QAction *paste = menu.addAction(QStringLiteral("Paste Frames at the Playhead\tCtrl+V"));
    paste->setObjectName(QStringLiteral("layerFramesPaste"));
    sankoGreyWithReason(&menu, paste, QStringLiteral("No frames are copied yet."), !m_frameClip.has);
    connect(paste, &QAction::triggered, this, [this] { pasteFrames(false); });
    if (drawingIndex >= 0) {
        QAction *over = menu.addAction(QStringLiteral("Paste Frames Over the Playhead"));
        over->setObjectName(QStringLiteral("layerFramesPasteOver"));
        sankoGreyWithReason(&menu, over, QStringLiteral("No frames are copied yet."), !m_frameClip.has);
        connect(over, &QAction::triggered, this, [this] { pasteFrames(true); });
        menu.addSeparator();
        // MAKE CYCLE... (round FC-b, Figma FC-1 section 4; the menu only, no key - answer 7): on one
        // run of two or more frames in no cycle; frames picked apart with Ctrl+click are no run.
        QAction *cycleAct = menu.addAction(QStringLiteral("Make Cycle..."));
        cycleAct->setObjectName(QStringLiteral("layerCycleMake"));
        {
            QString why;
            const QVector<int> picked = sel.isEmpty() ? QVector<int>{drawingIndex} : sel;
            bool oneRun = true;
            for (int k = 1; k < picked.size(); ++k)
                if (picked.at(k) != picked.at(k - 1) + 1)
                    oneRun = false;
            int inCycle = -1;
            for (int i : picked)
                if (inCycle < 0)
                    inCycle = counted.cycleOfDrawing(i);
            if (inCycle >= 0) {
                Layer::CycleSpan s;
                counted.cycleSpan(inCycle, &s);
                why = QStringLiteral("Frames %1 to %2 cycle already: right-click a repeat to edit it.")
                          .arg(s.a + 1)
                          .arg(s.b + 1);
            } else if (!oneRun) {
                why = QStringLiteral("A cycle repeats one run of frames: Shift+click to select one.");
            } else if (picked.size() < 2) {
                why = QStringLiteral("Select two frames or more (Shift+click) to cycle them.");
            }
            sankoGreyWithReason(&menu, cycleAct, why, !why.isEmpty());
        }
        connect(cycleAct, &QAction::triggered, this,
                [this, layerIndex, globalPos] { openCyclePopover(layerIndex, -1, globalPos); });
        menu.addSeparator();
        QAction *del = menu.addAction(QStringLiteral("Delete %1\tDel").arg(frames));
        del->setObjectName(QStringLiteral("layerDrawingDelete"));
        del->setEnabled(panel->layerHasRun(panel->layers.at(layerIndex)));
        connect(del, &QAction::triggered, this, [this, layerIndex, drawingIndex] {
            const QVector<int> now = usableFrameSelection();
            deleteFrames(layerIndex, now.isEmpty() ? QVector<int>{drawingIndex} : now);
            setFrameSelection(currentFlatIndex(), layerIndex, {}, -1);
        });
    }
    if (m_clipMenuHookForTest) {
        m_clipMenuHookForTest(&menu);
        return;
    }
    menu.exec(globalPos);
}

// --- COPYING FRAMES (round FC-a): see the header. -------------------------------------------

// A copied drawing's pixels on `panel`: at their place in the camera's frame (frame space), on
// that panel's stage. Shared, nothing copied, when the stage is the one they were on; else folded
// by the frame they were drawn in (tiles are frame space) and read at this stage. Nothing in
// them: a blank picture, as New Frame's.
LayerPixels StoryboardPage::placedOnPanel(const FrameClipEntry &entry, const Panel &panel)
{
    LayerPixels px = entry.px ? *entry.px : LayerPixels();
    const QRect stage(-panel.frameAt(), panel.canvasSize());
    const bool sameStage = entry.frameAt == panel.frameAt() && entry.canvas == panel.canvasSize();
    if (!px.image.isNull() && !px.tilesCurrent() && !sameStage) {
        const QImage image = layertiles::foldable(px.image)
            ? px.image
            : px.image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        px.tiles = layertiles::fold(image, entry.frameAt, 0u, {}, px.image.cacheKey());
        px.image = QImage();
        px.tilesOf = 0;
    } else if (!px.image.isNull() && !sameStage) {
        px.image = QImage(); // its tiles say the same, placed by the frame
        px.tilesOf = 0;
    }
    if (px.tiles)
        px.stageRect = stage;
    if (!px.hasPixels()) {
        px.image = makeLayerImage(panel.canvasSize());
        px.stageRect = stage;
    }
    return px;
}

namespace {
QString framesWord(int n)
{
    return n == 1 ? QStringLiteral("1 frame") : QStringLiteral("%1 frames").arg(n);
}
} // namespace

bool StoryboardPage::copyFrames()
{
    Panel *panel = nullptr;
    int li = -1;
    const QVector<int> sel = usableFrameSlots(&panel, &li);
    if (sel.isEmpty()) {
        sayWarning(QStringLiteral("No frame is selected: tap a frame on the FRAMES lane to copy it."));
        return false;
    }
    if (m_canvas)
        m_canvas->settleForLayerChange(); // a stroke still on its way lands on its drawing first
    const int fps = cameraFps();
    const Layer &layer = panel->layers.at(li);
    Layer counted;
    const QVector<RunBlock> lane = laneBlocks(panel, li, &counted);
    FrameClip clip;
    clip.has = true;
    clip.fps = fps;
    clip.layerName = layer.name;
    // A WHOLE CYCLE (round FC-b, answer 6): every one of its drawn frames and of its repeats
    // selected - it is copied as a cycle; part of one copies as plain frames.
    QSet<int> whole;
    for (int c = 0; c < counted.cycles.size(); ++c) {
        bool all = true, any = false;
        for (int i = 0; i < lane.size(); ++i)
            if (lane.at(i).cycle == c && !lane.at(i).hold) {
                any = true;
                all = all && sel.contains(i);
            }
        if (any && all)
            whole.insert(c);
    }
    QStringList asCycles;
    for (int i : sel) {
        const RunBlock &block = lane.at(i);
        const bool inWhole = block.cycle >= 0 && !block.hold && whole.contains(block.cycle);
        if (inWhole && block.pass >= 2) {
            clip.cycles.last().repeatFrames += block.end - block.start; // its repeats' time, after its frames
            continue;
        }
        FrameClipEntry e;
        e.px = std::make_shared<const LayerPixels>(layer.pixelsOf(block.drawing)); // shared, as Duplicate Frame's
        e.frameAt = panel->frameAt();
        e.canvas = panel->canvasSize();
        e.length = qMax(1, block.end - block.start); // the last one as long as it holds (to the panel's end)
        if (inWhole) {
            Layer::CycleSpan s;
            counted.cycleSpan(block.cycle, &s);
            if (block.drawing == s.a) {
                FrameClipCycle cc;
                cc.first = int(clip.frames.size());
                clip.cycles << cc;
                asCycles << QStringLiteral("frames %1 to %2").arg(s.a + 1).arg(s.b + 1);
            }
            if (block.drawing == s.b)
                clip.cycles.last().last = int(clip.frames.size());
        }
        clip.frames << e;
    }
    const bool wasReady = layerKeyPasteReady();
    m_frameClip = clip;
    m_rowClipLast = RowClip::Frames;
    if (layerKeyPasteReady() != wasReady)
        emit layerKeyPasteChanged();
    QString note = QStringLiteral("Copied %1 of %2 (%3 long)")
                       .arg(framesWord(int(sel.size())), layer.name, framesWord(clip.totalLength()));
    if (!asCycles.isEmpty())
        note += QStringLiteral(": %1 as a cycle").arg(asCycles.join(QStringLiteral(" and ")));
    sayNote(note);
    return true;
}

QString StoryboardPage::repeatsAreNoFramesNote()
{
    return QStringLiteral("A repeat is its frame played again, not a frame of its own: End Cycle at the Playhead or "
                          "Remove Cycle takes repeats away");
}

QString StoryboardPage::amongRepeatsNote(int filmFrame, const Layer &layer, int cycle, int drawing)
{
    Layer::CycleSpan s;
    if (!layer.cycleSpan(cycle, &s))
        return QString();
    return QStringLiteral("Frame %1 is a repeat of frame %2: add frames among frames %3 to %4, or Make Repeats into "
                          "Frames first")
        .arg(filmFrame + 1)
        .arg(drawing + 1)
        .arg(s.a + 1)
        .arg(s.b + 1);
}

bool StoryboardPage::cutFrames()
{
    Panel *panel = nullptr;
    int li = -1;
    bool repeats = false;
    const QVector<int> sel = usableFrameSelection(&panel, &li, &repeats);
    if (repeats) { // round FC-b
        sayWarning(repeatsAreNoFramesNote());
        return false;
    }
    if (sel.isEmpty()) {
        sayWarning(QStringLiteral("No frame is selected: tap a frame on the FRAMES lane to cut it."));
        return false;
    }
    const Layer &layer = panel->layers.at(li);
    if (layer.locked) {
        sayEditRefused(QStringLiteral("%1 is locked").arg(layer.name), QCursor::pos());
        return false;
    }
    if (sel.size() >= layer.drawings.size()) { // a layer keeps at least one frame (answer 3)
        sayWarning(QStringLiteral("%1 keeps at least one frame: copy them instead, or Clear Layer").arg(layer.name));
        return false;
    }
    // What holds over them, for the note - worked out before they go.
    Layer counted = layer;
    counted.countRunAt(cameraFps());
    bool run = true;
    for (int k = 1; k < sel.size(); ++k)
        if (sel.at(k) != sel.at(k - 1) + 1)
            run = false;
    if (!copyFrames())
        return false;
    const int length = m_frameClip.totalLength();
    const QString name = layer.name;
    const QString step = sel.size() == 1 ? QStringLiteral("Cut Frame") : QStringLiteral("Cut Frames");
    if (!takeFrames(panel, li, sel, step))
        return false;
    QString held;
    if (run && sel.first() > 0)
        held = QStringLiteral("frame %1 holds over their %2").arg(sel.first()).arg(framesWord(length));
    else if (run)
        held = QStringLiteral("the frame after them takes their %1").arg(framesWord(length));
    else
        held = QStringLiteral("the frame before each holds over it");
    sayNote(QStringLiteral("Cut %1 of %2: %3").arg(framesWord(int(sel.size())), name, held));
    setFrameSelection(currentFlatIndex(), li, {}, -1); // the row stays chosen, for a paste
    return true;
}

bool StoryboardPage::deleteFrames(int layerIndex, QVector<int> drawings)
{
    std::sort(drawings.begin(), drawings.end());
    drawings.erase(std::unique(drawings.begin(), drawings.end()), drawings.end());
    if (drawings.size() == 1)
        return deleteDrawing(layerIndex, drawings.first()); // one frame: Delete Frame, as it always was
    Panel *panel = currentPanel();
    if (!panel || !m_canvas || !m_undoStack || layerIndex < 0 || layerIndex >= panel->layers.size()
        || drawings.isEmpty())
        return false;
    const Layer &target = panel->layers.at(layerIndex);
    if (!panel->layerHasRun(target) || drawings.first() < 0 || drawings.last() >= target.drawings.size())
        return false;
    if (target.locked) {
        sayEditRefused(QStringLiteral("%1 is locked").arg(target.name), QCursor::pos());
        return false;
    }
    if (drawings.size() >= target.drawings.size()) {
        sayWarning(QStringLiteral("Delete %1 Frames: %2 keeps at least one frame. Clear Layer empties it.")
                       .arg(drawings.size()).arg(target.name));
        return false;
    }
    return takeFrames(panel, layerIndex, drawings, QStringLiteral("Delete Frames"));
}

// The drawings `drawings` (ascending, fewer than the layer has) taken out of the run, each as
// Delete Frame takes one: the one before holds over its frames, the first ones' go to the first
// left. One undo step `step`.
bool StoryboardPage::takeFrames(Panel *panel, int layerIndex, const QVector<int> &drawings, const QString &step)
{
    m_canvas->settleForLayerChange();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    Layer &layer = panel->layers[layerIndex];
    layer.countRunAt(cameraFps());
    // The drawing the layer shows stays one of the run's: if it goes, the nearest kept before it
    // (else after it) is shown first.
    if (drawings.contains(layer.shown)) {
        int keep = -1;
        for (int i = layer.shown - 1; i >= 0 && keep < 0; --i)
            if (!drawings.contains(i))
                keep = i;
        for (int i = layer.shown + 1; i < layer.drawings.size() && keep < 0; ++i)
            if (!drawings.contains(i))
                keep = i;
        layer.show(keep);
    }
    const QString shownId = layer.drawings.at(layer.shown).id;
    // One at a time from the last, so each cycle keeps its time as each goes (round FC-b:
    // Layer::forgetDrawingInCycles - the frame before holds over it, in a cycle as anywhere).
    for (int k = int(drawings.size()) - 1; k >= 0; --k) {
        layer.forgetDrawingInCycles(drawings.at(k));
        layer.drawings.removeAt(drawings.at(k));
    }
    layer.shown = qMax(0, layer.drawingIndexOf(shownId));
    layer.drawings[0].start = 0;
    if (layer.drawings.size() == 1) {
        layer.drawings.clear(); // one drawing left: a layer as any other, that drawing its own pixels
        layer.shown = 0;
    }
    layer.normalizeCycles();
    settleDrawingsAtPlayhead(panel);
    panel->unfoldNow();
    pushLayerCommand(panel, before, beforeActive, step);
    m_layerFolder->sweep();
    m_canvas->refreshTransformBox();
    refreshLayerCanvas();
    rebuildLayerPanel();
    refreshLayerMotionUi();
    refreshOnionForDrawing();
    m_canvas->refreshNoteBar();
    reportLayerDrawing(step, panel, layerIndex);
    return true;
}

bool StoryboardPage::pasteFrames(bool over)
{
    if (!m_frameClip.has || m_frameClip.frames.isEmpty()) {
        sayWarning(QStringLiteral("No frames are copied yet."));
        return false;
    }
    Panel *panel = currentPanel();
    if (!panel || !m_canvas || !m_undoStack || !m_animatic || m_animatic->playheadPanel() != panel) {
        sayWarning(QStringLiteral("Put the playhead on the panel to paste the frames into."));
        return false;
    }
    if (m_animatic->previewVisible())
        return false; // as New Frame: the film's frame is not the workspace's
    const int li = panel->activeLayerIndex;
    if (li < 0 || li >= panel->layers.size())
        return false;
    {
        const Layer &target = panel->layers.at(li);
        if (isGroupLayer(target) || target.type == QLatin1String("background")) {
            sayWarning(isGroupLayer(target)
                           ? QStringLiteral("A folder has no frames: choose a layer in the Layers panel to paste the frames on.")
                           : QStringLiteral("The paper has no frames: choose a layer in the Layers panel to paste the frames on."));
            return false;
        }
        if (target.is3D()) { // round 3B
            sayWarning(QStringLiteral("A 3D layer has no frames: choose a layer in the Layers panel to paste the frames on."));
            return false;
        }
        if (target.locked) {
            sayEditRefused(QStringLiteral("%1 is locked").arg(target.name), QCursor::pos());
            return false;
        }
    }
    const int fps = cameraFps();
    const DrawingCanvas::MotionView v = motionView();
    const int frames = v.valid ? v.frames : qMax(1, shotcam::panelFrames(*panel, fps));
    const int playhead = qBound(0, v.valid ? v.frame : 0, frames - 1);
    // Each copied frame's length at this project's rate (the copy's rate may be another project's).
    QVector<int> lengths;
    int pasted = 0;
    for (const FrameClipEntry &e : std::as_const(m_frameClip.frames)) {
        const int n = qMax(1, int(std::lround(double(e.length) * fps / qMax(1, m_frameClip.fps))));
        lengths << n;
        pasted += n;
    }
    // A WHOLE CYCLE COPIED (round FC-b, answer 6) pastes as a cycle: its repeats' time after its
    // last frame, then the frames that came after it.
    QVector<int> repeatsAfter(lengths.size(), 0);
    for (const FrameClipCycle &cc : std::as_const(m_frameClip.cycles))
        if (cc.last >= 0 && cc.last < repeatsAfter.size()) {
            repeatsAfter[cc.last] = qMax(1, int(std::lround(double(cc.repeatFrames) * fps / qMax(1, m_frameClip.fps))));
            pasted += repeatsAfter.at(cc.last);
        }
    {
        // THE LAYER'S OWN CYCLES (round FC-b): never among the repeats - a frame goes among the frames
        // they repeat (Figma FC-1 section 4's amber note); Paste Over never on a cycle; a cycle never
        // inside another's frames.
        Layer probeCycles = panel->layers.at(li);
        probeCycles.countRunAt(fps);
        int rc = -1;
        RunBlock rb;
        const int repeated = probeCycles.hasCycles() ? probeCycles.repeatAt(playhead, frames, &rc, &rb) : -1;
        if (!over && repeated >= 0 && !rb.hold) {
            sayWarning(amongRepeatsNote(playhead, probeCycles, rc, repeated));
            return false;
        }
        for (int c = 0; c < probeCycles.cycles.size(); ++c) {
            Layer::CycleSpan s;
            if (!probeCycles.cycleSpan(c, &s))
                continue;
            const int spanEnd = s.next == INT_MAX ? frames : s.next;
            if (over && playhead < spanEnd && playhead + pasted > s.from) {
                sayWarning(QStringLiteral("Paste Over would cover %1's cycle of frames %2 to %3: Make Repeats into "
                                          "Frames or Remove Cycle first, or paste at the playhead")
                               .arg(probeCycles.name)
                               .arg(s.a + 1)
                               .arg(s.b + 1));
                return false;
            }
            if (!m_frameClip.cycles.isEmpty() && playhead > s.from && playhead < s.repeats) {
                sayWarning(QStringLiteral("A cycle cannot go inside another: paste it before frame %1 or after the "
                                          "cycle of frames %1 to %2")
                               .arg(s.a + 1)
                               .arg(s.b + 1));
                return false;
            }
        }
    }
    // The run as it will be, worked out on a copy in the project's frames: every drawing as an item
    // (one of the layer's, a copied one, or the rest of a split one) with its start.
    Layer probe = panel->layers.at(li);
    if (!probe.hasRun()) {
        probe.drawings = {LayerDrawing()};
        probe.shown = 0;
        probe.runRate = fps;
    } else {
        probe.countRunAt(fps);
    }
    enum Kind { Own, Copied, Rest };
    struct Item
    {
        Kind kind;
        int index; // the layer's drawing (Own, Rest) or the copy's (Copied)
        int start;
        bool mustShow; // it is seen now (or is new): it may not be pushed past the panel's end
    };
    QVector<Item> items;
    const int count = int(probe.drawings.size());
    auto addCopied = [&](int at) {
        for (int k = 0; k < lengths.size(); ++k) {
            items.append({Copied, k, at, true});
            at += lengths.at(k) + repeatsAfter.at(k);
        }
    };
    const int end = playhead + pasted;
    int split = -1;
    bool after = false;       // frames after the pasted ones that moved later
    bool restDropped = false; // the split frame held to the end: its rest gave way to them
    // (Round FC-b: the run's order as if there were no cycle; the rest of a split frame shows what
    // was seen at the playhead - after a cycle's end, the frame it ended on.)
    const int seenAtPlayhead = probe.drawingAt(playhead);
    int coveredFirst = -1, coveredLast = -1; // Paste Over: the layer's frames it covers (round PN)
    int joinCycle = -1, joinRepeats = 0;
    if (!over) {
        const int cur = probe.plainDrawingAt(playhead);
        for (int i = 0; i < cur; ++i)
            items.append({Own, i, probe.drawingStart(i), probe.drawingStart(i) < frames});
        if (probe.drawingStart(cur) == playhead) {
            addCopied(playhead);
            for (int i = cur; i < count; ++i) {
                items.append({Own, i, probe.drawingStart(i) + pasted, probe.drawingStart(i) < frames});
                after = true;
            }
        } else {
            split = cur; // inside it: its first part, the pasted frames, the rest of it
            items.append({Own, cur, probe.drawingStart(cur), true});
            addCopied(playhead);
            // The rest of the frame that holds to the panel's end is only that hold: it gives it up
            // first - kept while it fits before the end, dropped when it would start past it.
            const bool holdsToEnd = cur + 1 >= count || probe.drawingStart(cur + 1) >= frames;
            if (!holdsToEnd) {
                items.append({Rest, seenAtPlayhead, end, true});
                after = true;
            } else if (end < frames) {
                items.append({Rest, seenAtPlayhead, end, false});
                after = true;
            } else {
                restDropped = true;
            }
            for (int i = cur + 1; i < count; ++i)
                items.append({Own, i, probe.drawingStart(i) + pasted, probe.drawingStart(i) < frames});
        }
        // A paste inside the last drawn frame of a cycle (round FC-b): the rest of that frame is the
        // cycle's last, as long as it was in it (where the repeats start moves with the paste).
        if (split >= 0) {
            const int c = probe.cycleOfDrawing(split);
            Layer::CycleSpan s;
            if (c >= 0 && probe.cycleSpan(c, &s) && s.b == split && playhead < s.repeats) {
                joinCycle = c;
                joinRepeats = s.repeats;
            }
        }
    } else {
        // THE FRAMES IT COVERS, for the bar - by the layer's own numbers, as every other frame note names
        // them, never the film's (round PN; the user's word of 2026-11-29): the one seen at the playhead to
        // the one seen at the last frame they cover.
        coveredFirst = probe.drawingAt(playhead);
        coveredLast = probe.drawingAt(qMin(end, frames) - 1);
        // OVER: what started before the playhead stays; the pasted frames cover their length;
        // what was seen where they end shows from there; nothing later moves.
        for (int i = 0; i < count && probe.drawingStart(i) < playhead; ++i)
            items.append({Own, i, probe.drawingStart(i), probe.drawingStart(i) < frames});
        addCopied(playhead);
        const int a = probe.drawingAt(end);
        if (probe.drawingStart(a) >= playhead)
            items.append({Own, a, end, false}); // it started under them: from where they end
        else if (end < frames)
            items.append({Rest, a, end, false}); // it spans them: its rest, after them
        for (int i = a + 1; i < count; ++i)
            items.append({Own, i, probe.drawingStart(i), probe.drawingStart(i) < frames});
    }
    // NEVER PAST THE PANEL'S END: the frame that holds to the end gives up its hold first; only what
    // would be pushed out of sight refuses the paste.
    int overflow = 0;
    bool copiedOut = false;
    for (const Item &item : std::as_const(items))
        if (item.mustShow && item.start > frames - 1) {
            if (item.start - (frames - 1) > overflow)
                overflow = item.start - (frames - 1);
            copiedOut = copiedOut || item.kind == Copied;
        }
    if (overflow > 0) {
        sayWarning(copiedOut || over
                       ? QStringLiteral("Not enough room: the pasted frames would pass the panel's end by %1 - lengthen "
                                        "the panel, or put the playhead earlier").arg(framesWord(overflow))
                       : QStringLiteral("Not enough room: the frames after the playhead would pass the panel's end by %1 "
                                        "- paste over, or lengthen the panel").arg(framesWord(overflow)));
        return false;
    }

    m_canvas->settleForLayerChange(); // whatever is live lands on the drawing it was made on
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    Layer &layer = panel->layers[li];
    if (!layer.hasRun()) {
        // A layer with one frame becomes a run: that frame is its first.
        LayerDrawing first;
        first.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        layer.drawings = {first};
        layer.shown = 0;
        layer.runRate = fps;
    } else {
        layer.countRunAt(fps);
    }
    // Every drawing's pixels in its own place while the run is made again; the one at the playhead
    // goes back onto the layer at the end.
    layer.drawings[layer.shown].px = static_cast<const LayerPixels &>(layer);
    QVector<LayerDrawing> made;
    QVector<int> pastedAt;
    int restAt = -1;
    for (const Item &item : std::as_const(items)) {
        LayerDrawing d;
        if (item.kind == Own) {
            d = layer.drawings.at(item.index);
        } else {
            d.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            d.px = item.kind == Copied ? placedOnPanel(m_frameClip.frames.at(item.index), *panel)
                                       : layer.drawings.at(item.index).px; // the rest: the same picture
            if (item.kind == Copied)
                pastedAt << int(made.size());
            else
                restAt = int(made.size());
        }
        d.start = item.start;
        made << d;
    }
    made[0].start = 0;
    int shown = 0;
    for (int i = 1; i < made.size() && made.at(i).start <= playhead; ++i)
        shown = i;
    static_cast<LayerPixels &>(layer) = made.at(shown).px;
    made[shown].px = LayerPixels();
    layer.drawings = made;
    layer.shown = shown;
    // THE CYCLES (round FC-b): each keeps its drawings (by id); an end after the playhead moves with
    // the frames a paste moves later; the rest of a cycle's split last frame is its last now; a
    // whole cycle copied is a cycle again, its repeats' time after its frames (answer 6).
    if (!over)
        for (LayerCycle &cy : layer.cycles)
            if (cy.end > playhead)
                cy.end += pasted;
    if (joinCycle >= 0 && joinCycle < layer.cycles.size() && restAt >= 0) {
        layer.cycles[joinCycle].lastId = made.at(restAt).id;
        layer.cycles[joinCycle].lastLength = joinRepeats - playhead;
    }
    for (const FrameClipCycle &cc : std::as_const(m_frameClip.cycles)) {
        if (cc.first < 0 || cc.last <= cc.first || cc.last >= pastedAt.size())
            continue;
        LayerCycle cy;
        cy.firstId = made.at(pastedAt.at(cc.first)).id;
        cy.lastId = made.at(pastedAt.at(cc.last)).id;
        cy.lastLength = lengths.at(cc.last);
        cy.end = made.at(pastedAt.at(cc.last)).start + lengths.at(cc.last) + repeatsAfter.at(cc.last);
        layer.cycles.append(cy);
    }
    if (layer.drawings.size() == 1) {
        layer.drawings.clear();
        layer.shown = 0;
    }
    layer.normalizeCycles();
    settleDrawingsAtPlayhead(panel);
    panel->unfoldNow();
    const QString step = over ? QStringLiteral("Paste Frames Over") : QStringLiteral("Paste Frames");
    pushLayerCommand(panel, before, beforeActive, step);
    m_layerFolder->sweep();
    m_canvas->refreshTransformBox();
    refreshLayerCanvas();
    rebuildLayerPanel();
    refreshLayerMotionUi();
    refreshOnionForDrawing();
    m_canvas->refreshNoteBar();
    reportLayerDrawing(step, panel, li);
    // The pasted frames are the selection now: what was pasted, ready to copy or delete again (with a
    // pasted cycle, its repeats too - round FC-b: the lane's blocks the paste put in).
    QVector<int> pastedBlocks;
    {
        const QVector<RunBlock> lane = laneBlocks(panel, li);
        for (int i = 0; i < lane.size(); ++i)
            if (lane.at(i).start >= playhead && lane.at(i).start < end && !(restAt >= 0 && lane.at(i).drawing == restAt))
                pastedBlocks << i;
    }
    setFrameSelection(currentFlatIndex(), li, pastedBlocks, pastedBlocks.value(0, -1));
    const QString what = framesWord(int(lengths.size()));
    const QString name = panel->layers.at(li).name;
    if (over)
        sayNote(QStringLiteral("Pasted %1 over %2's %3: nothing after %4 moved")
                    .arg(what, name,
                         coveredFirst == coveredLast
                             ? QStringLiteral("frame %1").arg(coveredFirst + 1)
                             : QStringLiteral("frames %1 to %2").arg(coveredFirst + 1).arg(coveredLast + 1),
                         // (round 3A: one pasted frame is "it", as in the inserting notes below)
                         lengths.size() == 1 ? QStringLiteral("it") : QStringLiteral("them")));
    else {
        // WHERE THEY WENT, IN THE LAYER'S OWN FRAMES (round 3A, the user's word of 2026-11-29): "as
        // Hop's frames 2 to 4" - the numbers the lane shows on them now, as Paste Over's note names
        // the frames it covers - where it said "on Hop at frame 3", the film's frame. How far the
        // others moved stays a length. (Every text goes in as one argument list: a layer's name
        // may hold a "%2" of its own.)
        const int pastedFirst = pastedAt.value(0, 0) + 1;
        const int pastedLast = pastedAt.isEmpty() ? pastedFirst : pastedAt.last() + 1;
        const bool one = pastedFirst == pastedLast;
        const QString as = one ? QStringLiteral("%1's frame %2").arg(name, QString::number(pastedFirst))
                               : QStringLiteral("%1's frames %2 to %3")
                                     .arg(name, QString::number(pastedFirst), QString::number(pastedLast));
        const QString splitFrame = QString::number(seenAtPlayhead + 1);
        if (split >= 0 && restDropped)
            sayNote(QStringLiteral("Pasted %1 as %2: its frame %3 holds up to %4, and %5 to the panel's end")
                        .arg(what, as, splitFrame, one ? QStringLiteral("it") : QStringLiteral("them"),
                             one ? QStringLiteral("it") : QStringLiteral("they")));
        else if (split >= 0)
            sayNote(QStringLiteral("Pasted %1 as %2, inside its frame %3: the rest of it and the frames after moved %4 "
                                   "later").arg(what, as, splitFrame, framesWord(pasted)));
        else if (after)
            sayNote(QStringLiteral("Pasted %1 as %2: the frames after %3 moved %4 later")
                        .arg(what, as, one ? QStringLiteral("it") : QStringLiteral("them"), framesWord(pasted)));
        else
            sayNote(QStringLiteral("Pasted %1 as %2").arg(what, as));
    }
    return true;
}

// --- CYCLES (round FC-b): see the header. ----------------------------------------------------

namespace {
// "4 times" / "10 times and 3 frames": a cycle's length in times through, as its tag says it.
QString cycleTimesText(int length, int period)
{
    const int times = length / qMax(1, period), rest = length % qMax(1, period);
    QString text = times == 1 ? QStringLiteral("once") : QStringLiteral("%1 times").arg(times);
    if (rest > 0)
        text += rest == 1 ? QStringLiteral(" and 1 frame") : QStringLiteral(" and %1 frames").arg(rest);
    return text;
}
// "2nd", "3rd", "11th": which time through a cycle (End Cycle's note, round 3A).
QString ordinalText(int n)
{
    const int tens = n % 100, units = n % 10;
    const char *suffix = tens >= 11 && tens <= 13 ? "th" : units == 1 ? "st" : units == 2 ? "nd" : units == 3 ? "rd" : "th";
    return QString::number(n) + QLatin1String(suffix);
}
} // namespace

void StoryboardPage::finishRunEdit(Panel *panel, int layerIndex, const QVector<Layer> &before, int beforeActive,
                                   const QString &step)
{
    settleDrawingsAtPlayhead(panel);
    panel->unfoldNow();
    pushLayerCommand(panel, before, beforeActive, step);
    m_layerFolder->sweep();
    m_canvas->refreshTransformBox();
    refreshLayerCanvas();
    rebuildLayerPanel();
    refreshLayerMotionUi();
    refreshOnionForDrawing();
    m_canvas->refreshNoteBar();
    reportLayerDrawing(step, panel, layerIndex);
    setFrameSelection(currentFlatIndex(), layerIndex, {}, -1); // the row stays chosen, nothing selected
}

QVariantList StoryboardPage::cyclesForTest(int layerIndex) const
{
    QVariantList list;
    const Panel *panel = currentPanel();
    if (!panel || layerIndex < 0 || layerIndex >= panel->layers.size())
        return list;
    Layer counted = panel->layers.at(layerIndex);
    counted.countRunAt(cameraFps());
    for (int c = 0; c < counted.cycles.size(); ++c) {
        Layer::CycleSpan s;
        if (!counted.cycleSpan(c, &s))
            continue;
        list.append(QVariantMap{{QStringLiteral("first"), s.a + 1},
                                {QStringLiteral("last"), s.b + 1},
                                {QStringLiteral("lastLength"), counted.cycles.at(c).lastLength},
                                {QStringLiteral("end"), counted.cycles.at(c).end},
                                {QStringLiteral("from"), s.from},
                                {QStringLiteral("period"), s.period},
                                {QStringLiteral("repeats"), s.repeats},
                                {QStringLiteral("until"), s.until == INT_MAX ? -1 : s.until}});
    }
    return list;
}

// What every cycle edit asks first: the panel on the canvas, the layer with a run, not locked, the
// film not up (as New Frame).
namespace {
bool cycleEditable(Panel *panel, int layerIndex)
{
    return panel && layerIndex >= 0 && layerIndex < panel->layers.size() && panel->layerHasRun(panel->layers.at(layerIndex));
}
} // namespace

bool StoryboardPage::makeCycle(int layerIndex, int first, int last, int total)
{
    Panel *panel = currentPanel();
    if (!cycleEditable(panel, layerIndex) || !m_canvas || !m_undoStack || (m_animatic && m_animatic->previewVisible()))
        return false;
    const Layer &target = panel->layers.at(layerIndex);
    if (target.locked) {
        sayEditRefused(QStringLiteral("%1 is locked").arg(target.name), QCursor::pos());
        return false;
    }
    const int fps = cameraFps();
    const int frames = qMax(1, shotcam::panelFrames(*panel, fps));
    Layer probe = target;
    probe.countRunAt(fps);
    if (first < 0 || last <= first || last >= probe.drawings.size())
        return false;
    for (int i = first; i <= last; ++i)
        if (probe.cycleOfDrawing(i) >= 0) {
            sayWarning(QStringLiteral("Make Cycle: frame %1 is in a cycle already - right-click one of its repeats to "
                                      "edit it").arg(i + 1));
            return false;
        }
    const int nextBefore = last + 1 < probe.drawings.size() ? probe.drawingStart(last + 1) : -1;
    if (!probe.makeCycle(first, last, total)) {
        sayWarning(total < 0 ? QStringLiteral("Make Cycle: no time is left before frame %1 to fill - choose a number of "
                                              "times or frames").arg(last + 2)
                             : QStringLiteral("Make Cycle: that is no longer than frames %1 to %2 - choose more")
                                   .arg(first + 1)
                                   .arg(last + 1));
        return false;
    }
    // NEVER PAST THE PANEL'S END, as a paste: the cycle and the frames it moves later stay in it.
    Layer::CycleSpan s;
    probe.cycleSpan(probe.cycleOfDrawing(first), &s);
    if (total >= 0) {
        const int past = s.b + 1 < probe.drawings.size() ? probe.drawingStart(probe.drawings.size() - 1) - (frames - 1)
                                                         : (s.from + total) - frames;
        if (past > 0) {
            sayWarning(QStringLiteral("Not enough room: the cycle %1 would pass the panel's end by %2 - choose fewer, "
                                      "To the panel's end, or lengthen the panel")
                           .arg(s.b + 1 < probe.drawings.size() ? QStringLiteral("and the frames after it")
                                                                 : QStringLiteral("itself"),
                                past == 1 ? QStringLiteral("1 frame") : QStringLiteral("%1 frames").arg(past)));
            return false;
        }
    }
    m_canvas->settleForLayerChange();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    Layer &layer = panel->layers[layerIndex];
    layer.countRunAt(fps);
    layer.makeCycle(first, last, total);
    finishRunEdit(panel, layerIndex, before, beforeActive, QStringLiteral("Make Cycle"));
    // "Bird: frames 1 to 4 cycle to the panel's end (4 times, 32 frames)" (Figma FC-1 section 5).
    const int until = s.until == INT_MAX ? frames : qMin(s.until, frames);
    const QString where = total >= 0 ? QString()
                                     : (s.next == INT_MAX ? QStringLiteral(" to the panel's end")
                                                          : QStringLiteral(" up to frame %1").arg(last + 2));
    QString note = QStringLiteral("%1: frames %2 to %3 cycle%4 (%5, %6)")
                       .arg(target.name)
                       .arg(first + 1)
                       .arg(last + 1)
                       .arg(where, cycleTimesText(until - s.from, s.period),
                            framesWord(until - s.from));
    const int moved = nextBefore >= 0 ? probe.drawingStart(last + 1) - nextBefore : 0;
    if (moved > 0)
        note += QStringLiteral(": the frames after it moved %1 later").arg(framesWord(moved));
    sayNote(note);
    return true;
}

bool StoryboardPage::editCycle(int layerIndex, int cycle, int total)
{
    Panel *panel = currentPanel();
    if (!cycleEditable(panel, layerIndex) || !m_canvas || !m_undoStack || (m_animatic && m_animatic->previewVisible()))
        return false;
    const Layer &target = panel->layers.at(layerIndex);
    if (target.locked) {
        sayEditRefused(QStringLiteral("%1 is locked").arg(target.name), QCursor::pos());
        return false;
    }
    const int fps = cameraFps();
    const int frames = qMax(1, shotcam::panelFrames(*panel, fps));
    Layer probe = target;
    probe.countRunAt(fps);
    Layer::CycleSpan was;
    if (!probe.cycleSpan(cycle, &was))
        return false;
    if (!probe.setCycleLength(cycle, total, frames)) {
        sayWarning(total < 0 ? QStringLiteral("Edit Cycle: no time is left before frame %1 to fill").arg(was.b + 2)
                             : QStringLiteral("Edit Cycle: that is no longer than frames %1 to %2 - choose more")
                                   .arg(was.a + 1)
                                   .arg(was.b + 1));
        return false;
    }
    Layer::CycleSpan s;
    probe.cycleSpan(cycle, &s);
    // How far the frames after the cycle moved, later (+) or earlier (-): the next frame's start
    // against where it was (`was.next`, before the edit). None after it: nothing moved.
    const int moved = was.b + 1 < probe.drawings.size() && was.next != INT_MAX
        ? probe.drawingStart(was.b + 1) - was.next : 0;
    const int past = s.b + 1 < probe.drawings.size() ? probe.drawingStart(probe.drawings.size() - 1) - (frames - 1)
                                                     : (s.until == INT_MAX ? 0 : s.until - frames);
    if (past > 0) {
        sayWarning(QStringLiteral("Not enough room: the cycle would pass the panel's end by %1 - choose fewer, To the "
                                  "panel's end, or lengthen the panel")
                       .arg(framesWord(past)));
        return false;
    }
    m_canvas->settleForLayerChange();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    Layer &layer = panel->layers[layerIndex];
    layer.countRunAt(fps);
    layer.setCycleLength(cycle, total, frames);
    finishRunEdit(panel, layerIndex, before, beforeActive, QStringLiteral("Edit Cycle"));
    const int until = s.until == INT_MAX ? frames : qMin(s.until, frames);
    QString note = QStringLiteral("%1: frames %2 to %3 cycle %4 (%5)")
                       .arg(target.name)
                       .arg(s.a + 1)
                       .arg(s.b + 1)
                       .arg(cycleTimesText(until - s.from, s.period), framesWord(until - s.from));
    // ...and when the frames after it moved, it says so, as Make Cycle's note does (round 3A, the
    // user's word of 2026-11-29: it said nothing of them).
    if (moved > 0)
        note += QStringLiteral(": the frames after it moved %1 later").arg(framesWord(moved));
    else if (moved < 0)
        note += QStringLiteral(": the frames after it moved %1 earlier").arg(framesWord(-moved));
    sayNote(note);
    return true;
}

bool StoryboardPage::endCycleAtPlayhead(int layerIndex, int cycle)
{
    Panel *panel = currentPanel();
    if (!cycleEditable(panel, layerIndex) || !m_canvas || !m_undoStack || (m_animatic && m_animatic->previewVisible()))
        return false;
    const Layer &target = panel->layers.at(layerIndex);
    if (target.locked) {
        sayEditRefused(QStringLiteral("%1 is locked").arg(target.name), QCursor::pos());
        return false;
    }
    const DrawingCanvas::MotionView v = motionView();
    Layer counted;
    const QVector<RunBlock> lane = laneBlocks(panel, layerIndex, &counted);
    const int at = v.valid ? Layer::runBlockAt(lane, v.frame) : -1;
    if (at < 0 || lane.at(at).cycle != cycle || lane.at(at).pass < 2) {
        sayWarning(QStringLiteral("End Cycle at the Playhead: put the playhead on one of the cycle's repeats."));
        return false;
    }
    // The repeats after the playhead go: the frame under it holds on to the next frame or the
    // panel's end (Figma FC-1 section 4).
    const RunBlock block = lane.at(at);
    m_canvas->settleForLayerChange();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    Layer &layer = panel->layers[layerIndex];
    layer.countRunAt(cameraFps());
    layer.cycles[cycle].end = block.end;
    layer.normalizeCycles();
    finishRunEdit(panel, layerIndex, before, beforeActive, QStringLiteral("End Cycle"));
    Layer::CycleSpan s;
    counted.cycleSpan(cycle, &s);
    // WHERE IT ENDS, IN THE LAYER'S OWN FRAMES (round 3A, the user's word of 2026-11-29): the frame
    // under the playhead and which time through - "ends on frame 2, the 3rd time through" - where it
    // said "ends at frame 20", the film's frame.
    sayNote(QStringLiteral("%1's cycle ends on frame %2, the %3 time through: that frame holds on %4")
                .arg(target.name, QString::number(block.drawing + 1), ordinalText(block.pass),
                     s.next == INT_MAX ? QStringLiteral("to the panel's end")
                                       : QStringLiteral("up to frame %1").arg(s.b + 2)));
    return true;
}

bool StoryboardPage::makeRepeatsIntoFrames(int layerIndex, int cycle)
{
    Panel *panel = currentPanel();
    if (!cycleEditable(panel, layerIndex) || !m_canvas || !m_undoStack || (m_animatic && m_animatic->previewVisible()))
        return false;
    const Layer &target = panel->layers.at(layerIndex);
    if (target.locked) {
        sayEditRefused(QStringLiteral("%1 is locked").arg(target.name), QCursor::pos());
        return false;
    }
    Layer counted;
    const QVector<RunBlock> lane = laneBlocks(panel, layerIndex, &counted);
    Layer::CycleSpan s;
    if (!counted.cycleSpan(cycle, &s))
        return false;
    m_canvas->settleForLayerChange();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    Layer &layer = panel->layers[layerIndex];
    layer.countRunAt(cameraFps());
    // Each repeat (and the frame held after the cycle's end) a drawing of its own: a copy of the
    // frame it showed, its pixels shared until one is drawn on - after the cycle's last drawn frame,
    // in time order. The cycle goes; the frames stay (Figma FC-1 section 4).
    QVector<LayerDrawing> made;
    for (const RunBlock &block : lane)
        if (block.cycle == cycle && block.repeat()) {
            LayerDrawing d;
            d.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            d.start = block.start;
            d.px = layer.pixelsOf(block.drawing);
            made << d;
        }
    layer.cycles.removeAt(cycle);
    const int b = layer.drawingIndexOf(counted.drawings.at(s.b).id);
    for (int k = 0; k < made.size(); ++k)
        layer.drawings.insert(b + 1 + k, made.at(k));
    if (layer.shown > b)
        layer.shown += int(made.size());
    layer.normalizeCycles();
    finishRunEdit(panel, layerIndex, before, beforeActive, QStringLiteral("Make Repeats into Frames"));
    sayNote(made.isEmpty() ? QStringLiteral("%1's cycle had no repeat to make into a frame").arg(target.name)
                           : QStringLiteral("%1: %2 made into frames %3 to %4 - the cycle is gone, the frames stay")
                                 .arg(target.name,
                                      made.size() == 1 ? QStringLiteral("1 repeat")
                                                       : QStringLiteral("%1 repeats").arg(made.size()))
                                 .arg(b + 2)
                                 .arg(b + 1 + made.size()));
    return true;
}

bool StoryboardPage::removeCycle(int layerIndex, int cycle)
{
    Panel *panel = currentPanel();
    if (!cycleEditable(panel, layerIndex) || !m_canvas || !m_undoStack || (m_animatic && m_animatic->previewVisible()))
        return false;
    const Layer &target = panel->layers.at(layerIndex);
    if (target.locked) {
        sayEditRefused(QStringLiteral("%1 is locked").arg(target.name), QCursor::pos());
        return false;
    }
    if (cycle < 0 || cycle >= target.cycles.size())
        return false;
    Layer::CycleSpan s;
    target.cycleSpan(cycle, &s);
    m_canvas->settleForLayerChange();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    Layer &layer = panel->layers[layerIndex];
    layer.cycles.removeAt(cycle);
    finishRunEdit(panel, layerIndex, before, beforeActive, QStringLiteral("Remove Cycle"));
    sayNote(QStringLiteral("%1's cycle removed: frames %2 to %3 stay, frame %3 holding as before")
                .arg(target.name)
                .arg(s.a + 1)
                .arg(s.b + 1));
    return true;
}

bool StoryboardPage::moveCycleHandle(int layerIndex, int cycle, int what, int frame)
{
    Panel *panel = currentPanel();
    if (!cycleEditable(panel, layerIndex) || !m_canvas || !m_undoStack)
        return false;
    const Layer &target = panel->layers.at(layerIndex);
    if (target.locked) {
        sayEditRefused(QStringLiteral("%1 is locked").arg(target.name), QCursor::pos());
        return false;
    }
    const int fps = cameraFps();
    const int frames = qMax(1, shotcam::panelFrames(*panel, fps));
    Layer probe = target;
    probe.countRunAt(fps);
    if (what == 1) {
        if (!probe.setCycleRepeatsAt(cycle, frame))
            return false;
    } else if (!probe.setCycleLength(cycle, probe.cycleTotalForEnd(cycle, frame, frames), frames)) {
        return false;
    }
    const int lastStart = probe.drawingStart(probe.drawingCount() - 1);
    if (lastStart > frames - 1)
        return false; // (the drag never lets it - the timeline bounds it)
    m_canvas->settleForLayerChange();
    const QVector<Layer> before = panel->layers;
    const int beforeActive = panel->activeLayerIndex;
    Layer &layer = panel->layers[layerIndex];
    layer.countRunAt(fps);
    if (what == 1)
        layer.setCycleRepeatsAt(cycle, frame);
    else
        layer.setCycleLength(cycle, layer.cycleTotalForEnd(cycle, frame, frames), frames);
    finishRunEdit(panel, layerIndex, before, beforeActive,
                  what == 1 ? QStringLiteral("Change Frame Length") : QStringLiteral("Change Cycle Length"));
    return true;
}

void StoryboardPage::noteStrokeOnRepeat()
{
    Panel *panel = currentPanel();
    const Layer *layer = panel ? panel->activeLayer() : nullptr;
    if (!layer || !layer->hasCycles())
        return;
    const DrawingCanvas::MotionView v = motionView();
    if (!v.valid)
        return;
    const QVector<RunBlock> lane = laneBlocks(panel, panel->activeLayerIndex);
    const int at = Layer::runBlockAt(lane, v.frame);
    if (at < 0 || !lane.at(at).repeat())
        return;
    int repeats = 0;
    for (const RunBlock &block : lane)
        if (block.cycle == lane.at(at).cycle && block.repeat() && block.drawing == lane.at(at).drawing)
            ++repeats;
    sayNote(QStringLiteral("Drawing on %1's frame %2: its %3 change too")
                .arg(layer->name)
                .arg(lane.at(at).drawing + 1)
                .arg(repeats == 1 ? QStringLiteral("repeat") : QStringLiteral("%1 repeats").arg(repeats)));
}

namespace {
// THE CYCLE POPOVER (round FC-b, Figma FC-1 section 4): in the Ease popover's card - a title, the
// three lengths (to the end / n times / for n frames), Cycle and Cancel.
const char *kCyclePopoverSheet =
    "QLabel#cycleTitle { color: #e6e6e6; font-size: 12px; font-weight: 600; }"
    "QLabel { color: #cccccc; font-size: 11px; }"
    "QRadioButton { color: #cccccc; font-size: 11px; spacing: 8px; }"
    "QRadioButton:disabled { color: #5c5c62; }"
    "QRadioButton::indicator { width: 11px; height: 11px; border-radius: 6px;"
    " border: 1px solid #6a6a70; background: transparent; }"
    "QRadioButton::indicator:checked { border: 1px solid %ACCENT%;"
    " background: qradialgradient(cx:0.5, cy:0.5, radius:0.5, fx:0.5, fy:0.5,"
    " stop:0 %ACCENT%, stop:0.5 %ACCENT%, stop:0.6 transparent, stop:1 transparent); }"
    "QSpinBox { background-color: #1c1c1c; color: #cccccc; border: 1px solid #2a2a2a;"
    " border-radius: 4px; padding: 2px 6px; font-size: 11px; min-width: 44px; }"
    "QPushButton { background-color: #2a2a2a; color: #e6e6e6; border: none; border-radius: 5px;"
    " padding: 5px 16px; font-size: 11px; }"
    "QPushButton:hover { background-color: #3a3a3a; }"
    "QPushButton#cycleApply { background-color: %ACCENT%; color: #ffffff; font-weight: 600; }"
    "QPushButton#cycleApply:hover { background-color: %ACCENT_HOVER%; }";
} // namespace

void StoryboardPage::openCyclePopover(int layerIndex, int cycle, const QPoint &globalPos)
{
    Panel *panel = currentPanel();
    if (!cycleEditable(panel, layerIndex))
        return;
    Layer counted;
    laneBlocks(panel, layerIndex, &counted);
    const int frames = qMax(1, shotcam::panelFrames(*panel, cameraFps()));
    int first = -1, last = -1, period = 1, length = 0;
    QString fill;
    bool filling = false;
    if (cycle < 0) {
        const QVector<int> sel = usableFrameSelection();
        bool oneRun = sel.size() >= 2;
        for (int k = 1; k < sel.size(); ++k)
            if (sel.at(k) != sel.at(k - 1) + 1)
                oneRun = false;
        if (!oneRun) {
            sayWarning(QStringLiteral("Make Cycle: select one run of two frames or more (Shift+click)."));
            return;
        }
        first = sel.first();
        last = sel.last();
        for (int i = first; i <= last; ++i)
            if (counted.cycleOfDrawing(i) >= 0) {
                sayWarning(QStringLiteral("Make Cycle: frame %1 is in a cycle already.").arg(i + 1));
                return;
            }
        // One pass, as Layer::makeCycle will count it: the last frame no longer than the one before.
        const int next = last + 1 < counted.drawings.size() ? counted.drawingStart(last + 1) : INT_MAX;
        const int hold = next == INT_MAX ? INT_MAX : next - counted.drawingStart(last);
        const int lastLength = qMax(1, qMin(hold, counted.drawingStart(last) - counted.drawingStart(last - 1)));
        period = counted.drawingStart(last) - counted.drawingStart(first) + lastLength;
        const int repeats = counted.drawingStart(first) + period;
        if (next == INT_MAX)
            fill = QStringLiteral("To the panel's end (fills frame %1's hold)").arg(last + 1);
        else if (repeats < next)
            fill = QStringLiteral("Up to frame %1").arg(last + 2);
        length = 3 * period;
    } else {
        Layer::CycleSpan s;
        if (!counted.cycleSpan(cycle, &s))
            return;
        first = s.a;
        last = s.b;
        period = s.period;
        fill = s.next == INT_MAX ? QStringLiteral("To the panel's end") : QStringLiteral("Up to frame %1").arg(s.b + 2);
        filling = counted.cycles.at(cycle).end < 0;
        length = (s.until == INT_MAX ? frames : s.until) - s.from;
    }
    const QString title = QStringLiteral("%1  ") .arg(cycle < 0 ? QStringLiteral("Make Cycle") : QStringLiteral("Edit Cycle"))
        + QChar(0x00B7)
        + QStringLiteral("  %1, frames %2 to %3 (%4)").arg(counted.name).arg(first + 1).arg(last + 1).arg(framesWord(period));
    const int times = qMax(2, cycle < 0 ? 3 : length / qMax(1, period));
    auto apply = [this, layerIndex, cycle, first, last](int total) {
        if (cycle < 0)
            makeCycle(layerIndex, first, last, total);
        else
            editCycle(layerIndex, cycle, total);
    };
    if (m_cyclePopoverHookForTest) {
        const int answer = m_cyclePopoverHookForTest(title, fill, times, qMax(period + 1, length));
        if (answer != -2)
            apply(answer);
        return;
    }
    if (m_cyclePopover)
        m_cyclePopover->close();
    auto *popover = new EasePopover(this);
    popover->setObjectName(QStringLiteral("cyclePopover"));
    popover->setStyleSheet(SankoTheme::themed(kCyclePopoverSheet));
    auto *v = new QVBoxLayout(popover);
    v->setContentsMargins(14, 12, 14, 12);
    v->setSpacing(8);
    auto *head = new QLabel(title, popover);
    head->setObjectName(QStringLiteral("cycleTitle"));
    v->addWidget(head);
    auto *toEnd = new QRadioButton(fill.isEmpty() ? QStringLiteral("Up to frame %1").arg(last + 2) : fill, popover);
    toEnd->setObjectName(QStringLiteral("cycleToEnd"));
    toEnd->setEnabled(!fill.isEmpty());
    if (fill.isEmpty())
        toEnd->setToolTip(QStringLiteral("Frame %1 holds no longer than frame %2: there is no time before frame %3 to fill.")
                              .arg(last + 1)
                              .arg(last)
                              .arg(last + 2));
    v->addWidget(toEnd);
    auto *timesRow = new QHBoxLayout;
    auto *byTimes = new QRadioButton(popover);
    byTimes->setObjectName(QStringLiteral("cycleTimes"));
    auto *timesBox = new QSpinBox(popover);
    timesBox->setObjectName(QStringLiteral("cycleTimesValue"));
    timesBox->setRange(2, 999);
    timesBox->setValue(times);
    timesRow->addWidget(byTimes);
    timesRow->addWidget(timesBox);
    timesRow->addWidget(new QLabel(QStringLiteral("times"), popover));
    timesRow->addStretch(1);
    v->addLayout(timesRow);
    auto *framesRow = new QHBoxLayout;
    auto *byFrames = new QRadioButton(QStringLiteral("For"), popover);
    byFrames->setObjectName(QStringLiteral("cycleFrames"));
    auto *framesBox = new QSpinBox(popover);
    framesBox->setObjectName(QStringLiteral("cycleFramesValue"));
    framesBox->setRange(period + 1, 99999);
    framesBox->setValue(qMax(period + 1, length));
    framesRow->addWidget(byFrames);
    framesRow->addWidget(framesBox);
    framesRow->addWidget(new QLabel(QStringLiteral("frames"), popover));
    framesRow->addStretch(1);
    v->addLayout(framesRow);
    auto *group = new QButtonGroup(popover);
    group->addButton(toEnd);
    group->addButton(byTimes);
    group->addButton(byFrames);
    if (!fill.isEmpty() && (cycle < 0 || filling))
        toEnd->setChecked(true);
    else
        byTimes->setChecked(true);
    // A number chosen picks its line.
    connect(timesBox, &QSpinBox::valueChanged, byTimes, [byTimes](int) { byTimes->setChecked(true); });
    connect(framesBox, &QSpinBox::valueChanged, byFrames, [byFrames](int) { byFrames->setChecked(true); });
    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    auto *ok = new QPushButton(cycle < 0 ? QStringLiteral("Cycle") : QStringLiteral("Change"), popover);
    ok->setObjectName(QStringLiteral("cycleApply"));
    ok->setDefault(true);
    auto *cancel = new QPushButton(QStringLiteral("Cancel"), popover);
    cancel->setObjectName(QStringLiteral("cycleCancel"));
    buttons->addWidget(ok);
    buttons->addWidget(cancel);
    v->addLayout(buttons);
    connect(cancel, &QPushButton::clicked, popover, &QWidget::close);
    connect(ok, &QPushButton::clicked, popover, [=] {
        const int total = toEnd->isChecked() ? -1 : (byTimes->isChecked() ? timesBox->value() * period : framesBox->value());
        popover->close();
        apply(total);
    });
    // Ctrl+Z / Ctrl+Y: it closes (a number typed and not applied is dropped) and the page undoes or redoes.
    sankopop::UndoKeys::watch(popover, [this](bool redo) { redo ? editRedo() : editUndo(); });
    popover->adjustSize();
    const QRect area = (QGuiApplication::screenAt(globalPos) ? QGuiApplication::screenAt(globalPos)
                                                             : QGuiApplication::primaryScreen())
                           ->availableGeometry();
    QPoint at(globalPos.x() - popover->width() / 2, globalPos.y() - popover->height() - 8);
    if (at.y() < area.top())
        at.setY(globalPos.y() + 8);
    at.setX(qBound(area.left(), at.x(), qMax(area.left(), area.right() - popover->width())));
    popover->move(at);
    m_cyclePopover = popover;
    popover->show();
    ok->setFocus();
}



#include "ZoomToolbar.h"
#include "SankoTheme.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSvgRenderer>

#include <cmath>

namespace {

// Exact Figma geometry (origin = toolbar 0,0), node 86:32 — the frame has NO
// grab dots: content starts with the Zoom group (outer pad 17 + inner 12 =
// x29). The grab_CTL pill (213:79) lives in the strip below the 46px body.
constexpr int kW = 531, kH = 46, kRadius = 12;

// A control group ("zoom" / "rotate") is 160 wide; the label sits at its top,
// the value readout at +138 (right-aligned to the track end), the track 14px
// below the group top.
constexpr double kGroupTopY = 10.5;
constexpr double kTrackY = kGroupTopY + 14.0; // 24.5
constexpr int kTrackW = 160, kTrackH = 10;
constexpr int kDraggerW = 20;
constexpr int kValueDX = 138, kValueW = 22, kValueH = 15;
constexpr double kValueTopY = 12.5;

constexpr int kZoomGroupX = 29;
constexpr int kRotGroupX = 297;

constexpr double kDivY = 11.5;
constexpr int kDiv1X = 208, kDivH = 23;
constexpr int kDiv2X = 277;

// Fit / Reset are 30x30 button boxes (radius 6, bg #212121 = toolbar body, so
// effectively icon-only); the icon sits centred inside at its Figma size.
constexpr int kFitX = 228, kFitY = 8, kFitS = 30; // Fit Screen button box
constexpr int kResetX = 476, kResetY = 8, kResetS = 30;

// Vertical band that counts as a hit on a track (label row down through track).
constexpr int kTrackHitY0 = 10, kTrackHitY1 = 40;

constexpr double kZoomMin = 0.25, kZoomMax = 4.0;

// Value <-> normalized position along a track (0..1).
double zoomToT(double zoom)
{
    zoom = qBound(kZoomMin, zoom, kZoomMax);
    return std::log(zoom / kZoomMin) / std::log(kZoomMax / kZoomMin);
}
double tToZoom(double t)
{
    return kZoomMin * std::pow(kZoomMax / kZoomMin, qBound(0.0, t, 1.0));
}
double rotToT(double deg) { return qBound(0.0, (deg + 180.0) / 360.0, 1.0); }
double tToRot(double t) { return -180.0 + qBound(0.0, t, 1.0) * 360.0; }

} // namespace

ZoomToolbar::ZoomToolbar(QWidget *anchor, QWidget *parent)
    : FloatingToolWindow(anchor, QStringLiteral("storyboard/zoomBarPos"), parent)
{
    // Exactly the 46px Figma body: the grab_CTL pill strip was removed
    // (2026-07), so the layout rect and the visual rect are the same rect.
    setFixedSize(kW, kH);
    enableManagedPlacement(QStringLiteral("zoom"), DefaultCorner::BottomLeft);
    setMouseTracking(true); // hover feedback on the Fit / Reset buttons
    m_labelFont = QFont(QStringLiteral("Segoe UI")); // the UI font (Inter, named here until the UI tidy-up round, was never bundled)
    m_labelFont.setPixelSize(9);
    m_labelFont.setWeight(QFont::DemiBold); // "Semi Bold"
    m_valueFont = m_labelFont;
    m_valueFont.setPixelSize(8);
}

// Default spot: bottom-centre of the canvas, 12px up.
QPoint ZoomToolbar::defaultOffset() const
{
    const QWidget *a = anchorWidget();
    if (!a)
        return QPoint();
    return QPoint(qMax(6, (a->width() - width()) / 2),
                  qMax(6, a->height() - height() - 12));
}

double ZoomToolbar::zoomT() const { return zoomToT(m_zoom); }
double ZoomToolbar::rotationT() const { return rotToT(m_rotation); }

void ZoomToolbar::setZoom(double zoom)
{
    zoom = qBound(kZoomMin, zoom, kZoomMax);
    if (qFuzzyCompare(zoom, m_zoom))
        return;
    m_zoom = zoom;
    update();
}

void ZoomToolbar::setRotation(double degrees)
{
    degrees = qBound(-180.0, degrees, 180.0);
    if (qFuzzyCompare(degrees, m_rotation))
        return;
    m_rotation = degrees;
    update();
}

void ZoomToolbar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    // Content shifts down by the pill strip when the pill sits ABOVE the
    // bar (bottom-positioned toolbar); the pill itself paints in window
    // coordinates after the restore.
    p.save();

    // Toolbar body: #212121 fill, 1px #1a1a1a border, radius 12.
    QRectF body(0.5, 0.5, kW - 1, kH - 1);
    p.setPen(QPen(QColor("#1a1a1a"), 1));
    p.setBrush(QColor("#212121"));
    p.drawRoundedRect(body, kRadius, kRadius);

    // Labels.
    p.setFont(m_labelFont);
    p.setPen(QColor("#cccccc"));
    const int ascent = QFontMetrics(m_labelFont).ascent();
    p.drawText(QPointF(kZoomGroupX, kGroupTopY + ascent), QStringLiteral("Zoom"));
    p.drawText(QPointF(kRotGroupX, kGroupTopY + ascent), QStringLiteral("Rotate"));

    // Numeric readouts, right-aligned to each track's right edge. The box is
    // widened leftward (right edge pinned at track end) so 4-char values like
    // "200%" / "-180" don't clip.
    p.setFont(m_valueFont);
    const int valueRight = kValueDX + kValueW; // 160 = track right edge
    const int valueBoxW = 44;
    p.drawText(QRectF(kZoomGroupX + valueRight - valueBoxW, kValueTopY, valueBoxW, kValueH),
               Qt::AlignRight | Qt::AlignVCenter,
               QString::number(qRound(m_zoom * 100.0)) + QLatin1Char('%'));
    p.drawText(QRectF(kRotGroupX + valueRight - valueBoxW, kValueTopY, valueBoxW, kValueH),
               Qt::AlignRight | Qt::AlignVCenter,
               QString::number(qRound(m_rotation)) + QChar(0x00B0));

    // A track: #333 base (radius 2), purple-gradient filled "Control" (270deg
    // #4b4397 -> #7c6ef6 with a faint white top sheen, per Figma), #b3b3b3
    // dragger (radius 1).
    auto paintTrack = [&](int trackX, double t) {
        const QRectF track(trackX, kTrackY, kTrackW, kTrackH);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#333333"));
        p.drawRoundedRect(track, 2, 2);

        const double draggerLeft = trackX + t * (kTrackW - kDraggerW);
        const double fillW = draggerLeft + kDraggerW / 2.0 - trackX; // up to dragger centre
        if (fillW > 1.0) {
            const QRectF fillR(trackX, kTrackY, fillW, kTrackH);
            QLinearGradient purple(fillR.left(), 0, fillR.right(), 0); // 270deg: dark left -> light right
            purple.setColorAt(0.0, QColor(75, 67, 151));   // #4b4397
            purple.setColorAt(1.0, SankoTheme::kPurple); // the Sanko tone
            p.setPen(Qt::NoPen);
            p.setBrush(purple);
            p.drawRoundedRect(fillR, 1, 1);
            QLinearGradient sheen(0, fillR.top(), 0, fillR.bottom()); // 10% -> 0% white overlay
            sheen.setColorAt(0.0, QColor(255, 255, 255, 26));
            sheen.setColorAt(1.0, QColor(255, 255, 255, 0));
            p.setBrush(sheen);
            p.drawRoundedRect(fillR, 1, 1);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#b3b3b3"));
        p.drawRoundedRect(QRectF(draggerLeft, kTrackY, kDraggerW, kTrackH), 1, 1);
    };
    paintTrack(kZoomGroupX, zoomT());
    paintTrack(kRotGroupX, rotationT());

    // Dividers.
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#4d4d4d"));
    p.drawRect(QRectF(kDiv1X, kDivY, 1, kDivH));
    p.drawRect(QRectF(kDiv2X, kDivY, 1, kDivH));

    // Flip / Reset buttons (30x30 boxes, radius 6). The Figma default bg is
    // #212121 = the toolbar body (so the default reads as icon-only); hover and
    // pressed lift it to the app's standard #262626 / #303030. Flip also shows
    // a purple accent while toggled on. Icons render at their Figma size,
    // centred.
    auto paintButtonBg = [&](const QRectF &box, Button which, bool active) {
        QColor bg(Qt::transparent);
        if (m_pressed == which)
            bg = QColor("#303030"); // pressed
        else if (m_hover == which)
            bg = QColor("#262626"); // hover
        p.setPen(Qt::NoPen);
        if (bg.alpha() > 0) {
            p.setBrush(bg);
            p.drawRoundedRect(box, 6, 6);
        }
        if (active) { // Flip toggled on: purple accent over any hover/press bg
            p.setBrush(QColor(SankoTheme::kPurple.red(), SankoTheme::kPurple.green(),
                  SankoTheme::kPurple.blue(), 60)); // accent @ ~24%
            p.drawRoundedRect(box, 6, 6);
        }
    };

    const QRectF fitBox(kFitX, kFitY, kFitS, kFitS);
    paintButtonBg(fitBox, BtnFit, false); // plain action button, no state
    QSvgRenderer fitSvg(QStringLiteral(":/icons/fig_fitscreen.svg"));
    {
        const double fw = 19.2, fh = 19.2; // Figma Fit Screen icon size
        fitSvg.render(&p, QRectF(kFitX + (kFitS - fw) / 2.0,
                                 kFitY + (kFitS - fh) / 2.0, fw, fh));
    }

    const QRectF resetBox(kResetX, kResetY, kResetS, kResetS);
    paintButtonBg(resetBox, BtnReset, false);
    QSvgRenderer resetSvg(QStringLiteral(":/icons/resetrotation.svg"));
    {
        const double rw = 21.0, rh = 21.0;
        resetSvg.render(&p, QRectF(kResetX + (kResetS - rw) / 2.0,
                                   kResetY + (kResetS - rh) / 2.0, rw, rh));
    }

    p.restore();      // back to window coords
}

void ZoomToolbar::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;
    // Content coordinates (the body shifts when the pill sits above it).
    const QPoint pos = event->pos();
    const bool inTrackBand = pos.y() >= kTrackHitY0 && pos.y() <= kTrackHitY1;

    // Grip drag: FloatingToolWindow handles it (global coords, clamped).
    if (handleGripPress(event))
        return;
    // Flip / Reset buttons: show the pressed state now; the action fires on
    // release if the cursor is still over the same button.
    const Button btn = buttonAt(pos);
    if (btn != BtnNone) {
        m_pressed = btn;
        m_hover = BtnNone;
        update();
        return;
    }
    // Zoom track.
    if (pos.x() >= kZoomGroupX && pos.x() <= kZoomGroupX + kTrackW && inTrackBand) {
        m_drag = DragZoom;
        m_zoom = tToZoom((pos.x() - kZoomGroupX) / double(kTrackW));
        update();
        emit zoomChanged(m_zoom);
        return;
    }
    // Rotate track.
    if (pos.x() >= kRotGroupX && pos.x() <= kRotGroupX + kTrackW && inTrackBand) {
        m_drag = DragRotate;
        m_rotation = tToRot((pos.x() - kRotGroupX) / double(kTrackW));
        update();
        emit rotationChanged(m_rotation);
        return;
    }
}

void ZoomToolbar::mouseMoveEvent(QMouseEvent *event)
{
    if (handleGripMove(event)) // grip drag in progress (base class)
        return;
    switch (m_drag) {
    case DragZoom:
        m_zoom = tToZoom((event->pos().x() - kZoomGroupX) / double(kTrackW));
        update();
        emit zoomChanged(m_zoom);
        break;
    case DragRotate:
        m_rotation = tToRot((event->pos().x() - kRotGroupX) / double(kTrackW));
        update();
        emit rotationChanged(m_rotation);
        break;
    default: {
        // Not dragging a slider/grip: track hover over the Flip / Reset buttons
        // (skip while a button is held down so the pressed state stays put).
        if (m_pressed != BtnNone)
            break;
        const Button h =
            buttonAt(event->pos());
        if (h != m_hover) {
            m_hover = h;
            setCursor(h == BtnNone ? Qt::ArrowCursor : Qt::PointingHandCursor);
            update();
        }
        break;
    }
    }
}

void ZoomToolbar::mouseReleaseEvent(QMouseEvent *event)
{
    if (handleGripRelease(event)) // ends a grip drag + persists the offset
        return;
    m_drag = DragNone;

    // Fire the button action only if released over the same button.
    if (m_pressed != BtnNone) {
        const QPoint pos =
            event->position().toPoint();
        const Button released = buttonAt(pos);
        if (released == m_pressed) {
            if (m_pressed == BtnFit) {
                emit fitRequested();
            } else if (m_pressed == BtnReset) {
                m_rotation = 0.0;
                emit rotationChanged(0.0);
            }
        }
        m_pressed = BtnNone;
        m_hover = released; // resume hover if still over a button
        setCursor(released == BtnNone ? Qt::ArrowCursor : Qt::PointingHandCursor);
        update();
    }
}

void ZoomToolbar::leaveEvent(QEvent *event)
{
    FloatingToolWindow::leaveEvent(event); // the grab pill hides with hover
    if (m_hover != BtnNone) {
        m_hover = BtnNone;
        setCursor(Qt::ArrowCursor);
        update();
    }
}

// Every painted control of this custom-drawn bar. Presses here operate the
// control; the base class treats only the leftover background as draggable.
bool ZoomToolbar::isInteractiveAt(const QPoint &pos) const
{
    if (buttonAt(pos) != BtnNone)
        return true;
    const bool inTrackBand = pos.y() >= kTrackHitY0 && pos.y() <= kTrackHitY1;
    if (!inTrackBand)
        return false;
    return (pos.x() >= kZoomGroupX && pos.x() <= kZoomGroupX + kTrackW)
        || (pos.x() >= kRotGroupX && pos.x() <= kRotGroupX + kTrackW);
}

ZoomToolbar::Button ZoomToolbar::buttonAt(const QPoint &pos) const
{
    if (QRect(kFitX, kFitY, kFitS, kFitS).contains(pos))
        return BtnFit;
    if (QRect(kResetX, kResetY, kResetS, kResetS).contains(pos))
        return BtnReset;
    return BtnNone;
}

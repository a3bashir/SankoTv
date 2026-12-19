#include "LayerDepthPopover.h"
#include "SankoStandardSlider.h"

#include <QAbstractButton>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QWidget>

#include <cmath>

namespace layerdepth {

namespace {
// The named stops (Figma 2B-2): their %, their label, and whether the label
// sits above the track (alternating, so neighbours never collide).
// The named stops' % (Figma 2B-2; the slider paints their labels).
constexpr int kStops[] = {0, 10, 50, 100, 150};

// "half", "one and a half times", "twice", else "N %".
QString howFar(int percent)
{
    if (percent == 50)
        return QStringLiteral("half");
    if (percent == 150)
        return QStringLiteral("one and a half times");
    if (percent == 200)
        return QStringLiteral("twice");
    return QStringLiteral("%1 %").arg(percent);
}

int percentOf(double parallax)
{
    return int(std::lround(parallax * 100.0));
}
} // namespace

QString percentText(double parallax)
{
    return QStringLiteral("%1 %").arg(percentOf(parallax));
}

QString readout(double parallax)
{
    const int p = percentOf(parallax);
    if (p == 0)
        return QStringLiteral("Fixed to the camera: it does not move or grow when the camera "
                              "does - a sky, a far horizon.");
    if (p == 100)
        return QStringLiteral("On the picture plane: moves with the drawing, exactly as in "
                              "Phase 1. No badge.");
    const QString far = howFar(p);
    if (p < 100)
        return QStringLiteral("Moves %1 as far as the drawing when the camera pans, and grows "
                              "less on a push-in: it reads as far away.").arg(far);
    return QStringLiteral("Moves %1 as far as the drawing, and grows more on a push-in: it "
                          "reads as close to the camera.").arg(far);
}

QString memberTooltip(const QString &folderName)
{
    return QStringLiteral("Set by folder ") + QChar(0x2018) + folderName + QChar(0x2019);
}

QString paperTooltip()
{
    return QStringLiteral("The paper stays on the picture plane");
}

int snapPercent(int percent)
{
    for (int s : kStops)
        if (qAbs(percent - s) <= 3)
            return s;
    return qBound(0, percent, 200);
}

} // namespace layerdepth

// THE SLIDER: THE STANDARD SANKO SLIDER WITH THE FIVE STOPS (round UT2; the user's answer to Figma UT-1,
// 809:757, option A). Until then the popover drew its own slider (Figma 2B-2): a 4 px track, a round knob,
// the names of Sky and Picture plane above the track, "0" and "200 %" at its ends. Now: "Depth" at the top
// left, the value at the top right, the 260 px track, the 20 x 10 dragger; the stops as ticks across the
// track (Picture plane's lighter) and their names under it, Sky on a second row beside Fixed; the stop the
// value is at lilac; a drag within 3 % of a stop takes it, as before (layerdepth::snapPercent's rule).
static QVector<SankoStandardSlider::Stop> depthStops()
{
    return {{0, QStringLiteral("Fixed")},
            {10, QStringLiteral("Sky")},
            {50, QStringLiteral("Far")},
            {100, QStringLiteral("Picture plane")},
            {150, QStringLiteral("Near")}};
}

// THE EVERY-PANEL BOX's button (Figma 2C-1): a 12 px box - the accent with
// a tick when on - and its words, shortened with "..." if they must be.
class LayerDepthCheck : public QAbstractButton
{
public:
    explicit LayerDepthCheck(QWidget *parent) : QAbstractButton(parent)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF box(0.5, 3.5, 11, 11);
        const bool on = isChecked() && isEnabled();
        p.setPen(QPen(!isEnabled() ? QColor(0x33, 0x33, 0x33)
                                   : (on ? QColor(0x7c, 0x6e, 0xf6) : QColor(0x5a, 0x5a, 0x5a)),
                      1.0));
        p.setBrush(on ? QColor(0x7c, 0x6e, 0xf6) : QColor(0x1c, 0x1c, 0x1c));
        p.drawRoundedRect(box, 2, 2);
        if (on) {
            p.setPen(QPen(Qt::white, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(QPolygonF({QPointF(3, 9), QPointF(5.5, 11.5), QPointF(9.5, 6)}));
        }
        QFont f(QStringLiteral("Segoe UI"));
        f.setPixelSize(10);
        p.setFont(f);
        p.setPen(isEnabled() ? QColor(0xdd, 0xdd, 0xdd) : QColor(0x5f, 0x5f, 0x6a));
        const QRect textR(20, 0, width() - 20, height());
        p.drawText(textR, Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(f).elidedText(text(), Qt::ElideRight, textR.width()));
    }
    QSize sizeHint() const override { return QSize(272, 18); }
};

LayerDepthPopover::LayerDepthPopover(const QString &layerName, double parallax, QWidget *parent)
    : QFrame(parent, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
{
    setObjectName(QStringLiteral("layerDepthPopover"));
    setAttribute(Qt::WA_DeleteOnClose, true);
    m_cardName = layerName; // (round 4E1b: a greyed Depth's tooltip names it)
    // 2B's 200, plus 2C's every-panel box (Figma 2C-1); 18 px less since round UT2: the standard slider
    // with its names under it (52 px) is shorter than the old one (70 px), as Figma UT-1 has it.
    setFixedSize(300, 244);
    // The popovers' ground, #161616 (the user's answer to UT-1's question 3; it was #1e1e1e until round UT2).
    setStyleSheet(QStringLiteral(
        "QFrame#layerDepthPopover { background: #161616; border: 1px solid #2a2a2a;"
        " border-radius: 8px; }"
        "QLabel { background: transparent; border: none; font-family: 'Segoe UI'; }"));

    auto *title = new QLabel(QStringLiteral("Depth"), this);
    title->setStyleSheet(QStringLiteral("color: #e5e5ed; font-size: 12px; font-weight: 600;"));
    title->setGeometry(14, 10, 44, 18);
    auto *name = new QLabel(QChar(0x00B7) + QStringLiteral("  ") + layerName, this);
    name->setStyleSheet(QStringLiteral("color: #999999; font-size: 11px;"));
    name->setGeometry(58, 11, 158, 16);

    m_field = new QLineEdit(this);
    m_field->setObjectName(QStringLiteral("layerDepthField"));
    m_field->setGeometry(222, 9, 64, 24);
    m_field->setAlignment(Qt::AlignCenter);
    m_field->setStyleSheet(QStringLiteral(
        // (Its selection colour is the app's, sankoSelectionStyle - set once
        // for every text field since 2026-11-01, no longer here.)
        "QLineEdit { background: #1c1c1c; border: 1px solid #333333; border-radius: 3px;"
        " color: #e5e5ed; font-family: 'Segoe UI'; font-size: 11px; font-weight: 500; }"
        "QLineEdit:focus { border: 1px solid #7c6ef6; }"));
    connect(m_field, &QLineEdit::returnPressed, this, &LayerDepthPopover::applyField);

    // The track where the old one was: x 20 to 280, from y 50 (its label's line) - 52 px with the names.
    m_slider = new SankoStandardSlider(QStringLiteral("Depth"), SankoStandardSlider::Kind::Value, this);
    m_slider->setObjectName(QStringLiteral("layerDepthSlider"));
    m_slider->setRange(0, 200);
    m_slider->setValueSuffix(QStringLiteral(" %"));
    m_slider->setFixedWidth(260);
    m_slider->move(20, 50);
    m_slider->setStops(depthStops(), 3, 100); // within 3 % (snapPercent's rule); Picture plane's tick lighter
    // The pen on the slider: shown at once; let go, one undo step. (setValue from the field or the
    // opening value is not a move of the pen: only a drag reports.)
    connect(m_slider, &SankoStandardSlider::valueChanged, this, [this](int v) {
        if (m_slider->isDragging())
            slid(v);
    });
    connect(m_slider, &SankoStandardSlider::dragFinished, this, [this] {
        if (onCommit)
            onCommit(m_slider->value() / 100.0);
    });

    auto *rule = new QFrame(this);
    rule->setObjectName(QStringLiteral("layerDepthRule")); // (as wide as the popover: the Card row widens it, round 4E)
    rule->setGeometry(12, 110, 276, 1);
    rule->setStyleSheet(QStringLiteral("background: #2a2a2a; border: none;"));

    m_readout = new QLabel(this);
    m_readout->setObjectName(QStringLiteral("layerDepthReadout"));
    m_readout->setWordWrap(true);
    m_readout->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_readout->setStyleSheet(QStringLiteral("color: #b3b3b3; font-size: 10px;"));
    m_readout->setGeometry(14, 118, 272, 34);

    // THE EVERY-PANEL BOX (Phase 2C, decision D13, Figma 2C-1): off by
    // default and off again each time the popover opens (the user's Q4).
    auto *rule2 = new QFrame(this);
    rule2->setObjectName(QStringLiteral("layerDepthRule"));
    rule2->setGeometry(12, 154, 276, 1);
    rule2->setStyleSheet(QStringLiteral("background: #2a2a2a; border: none;"));
    m_everyBox = new LayerDepthCheck(this);
    m_everyBox->setObjectName(QStringLiteral("layerDepthEvery")); // (round 4E's checks press it)
    m_everyBox->setGeometry(14, 162, 272, 18);
    m_everyLine = new QLabel(this);
    m_everyLine->setWordWrap(true);
    m_everyLine->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    m_everyLine->setGeometry(34, 184, 252, 28);
    connect(m_everyBox, &QAbstractButton::toggled, this, [this] { showEveryPanel(); });

    m_foot = new QLabel(this);
    m_foot->setStyleSheet(QStringLiteral("color: #6f6f80; font-size: 9px;"));
    m_foot->setGeometry(14, 220, 272, 14);
    setEveryPanel(layerName, 0, 1, 0);

    const int percent = qBound(0, int(std::lround(parallax * 100.0)), 200);
    m_slider->setValue(percent);
    showValue(percent);
}

void LayerDepthPopover::popupBelow(const QPoint &anchor)
{
    QPoint at = anchor;
    if (QScreen *screen = QGuiApplication::screenAt(anchor)) {
        const QRect avail = screen->availableGeometry();
        at.setX(qBound(avail.left(), at.x(), avail.right() - width()));
        if (at.y() + height() > avail.bottom())
            at.setY(anchor.y() - height() - 40); // above the row instead
    }
    move(at);
    show();
    if (m_field->isEnabled()) {
        m_field->setFocus();
        m_field->selectAll();
    } else {
        setFocus(); // a card on a surface (round 4E1b): its Depth is greyed; Esc still closes the popover
    }
}

void LayerDepthPopover::closeEvent(QCloseEvent *event)
{
    if (onClosed)
        onClosed();
    QFrame::closeEvent(event);
}

void LayerDepthPopover::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        // Closed by a key with the pen elsewhere - on the badge that opened it - Qt would hand the next press that closes a
        // menu on to the canvas under it, and the camera moved (found by (ct) after the 4E1b slice's Esc on the Wall's
        // popover; as the Ease popover's, round 4D; the UI rules, section 7).
        setAttribute(Qt::WA_NoMouseReplay, true);
        close();
        return;
    }
    QFrame::keyPressEvent(event);
}

void LayerDepthPopover::setEveryPanel(const QString &layerName, int sceneNumber,
                                      int panelsWithName, int inFolders)
{
    m_layerName = layerName;
    m_sceneNumber = sceneNumber;
    m_panelsWithName = panelsWithName;
    m_inFolders = inFolders;
    const QChar l(0x2018), r(0x2019);
    m_everyBox->setText(QStringLiteral("Same depth for ") + l + layerName + r
                        + QStringLiteral(" in every panel of scene %1").arg(sceneNumber));
    m_everyBox->setChecked(false); // off each time it opens (Q4)
    m_everyBox->setEnabled(panelsWithName > 1);
    showEveryPanel();
}

bool LayerDepthPopover::everyPanel() const
{
    return m_everyBox->isEnabled() && m_everyBox->isChecked();
}

void LayerDepthPopover::setKeyOnly(const QString &layerName)
{
    const QChar l(0x2018), r(0x2019);
    m_everyBox->setChecked(false);
    m_everyBox->setEnabled(false);
    showEveryPanel();
    m_everyLine->setText(l + layerName + r + QStringLiteral(" walks in this scene: its depth is in its keys"));
    m_foot->setText(QStringLiteral("One undo step when you let go. Only the key at the playhead changes."));
}

void LayerDepthPopover::setCardWay(int way)
{
    if (m_cardButtons.isEmpty()) {
        // C4-1 section 5's mock: the row "Card" and its four buttons, 26 high, 6 apart, their widths the mock's - the
        // popover as wide as the row (its field kept at the right), the row under a rule.
        const int wide = 456;
        setFixedSize(wide, 294);
        m_field->move(wide - 78, m_field->y());
        for (QFrame *line : findChildren<QFrame *>(QStringLiteral("layerDepthRule")))
            line->setFixedWidth(wide - 24);
        auto *rule3 = new QFrame(this);
        rule3->setObjectName(QStringLiteral("layerDepthRule"));
        rule3->setGeometry(12, 244, wide - 24, 1);
        rule3->setStyleSheet(QStringLiteral("background: #2a2a2a; border: none;"));
        rule3->show();
        auto *label = new QLabel(QStringLiteral("Card"), this);
        label->setStyleSheet(QStringLiteral("color: #9a9aa2; font-size: 11px;"));
        label->setGeometry(14, 262, 40, 14);
        label->show();
        // The popovers' buttons (sankotv-ui, section 7), on in the on look (section 3).
        const QString style = QStringLiteral(
            "QPushButton { background: #1f1f22; border: 1px solid #2a2a2a; border-radius: 6px; color: #cccccc;"
            " font-family: 'Segoe UI'; font-size: 11px; padding: 0; }"
            "QPushButton:hover { background: rgba(124,110,246,0.14); border: 1px solid #7c6ef6; }"
            "QPushButton:checked { background-color: rgba(124,110,246,71); border: 1.5px solid #7c6ef6; }");
        struct Way
        {
            int way;
            const char *name;
            int x, w;
        };
        const Way ways[4] = {{0, "Stands", 60, 70}, {1, "Lies Flat", 136, 76}, {3, "On a Surface", 218, 96},
                             {2, "Faces the Camera", 320, 122}};
        m_cardButtons = QList<QAbstractButton *>({nullptr, nullptr, nullptr, nullptr});
        for (const Way &w : ways) {
            auto *b = new QPushButton(QString::fromLatin1(w.name), this);
            b->setObjectName(QStringLiteral("layerCardWay%1").arg(w.way));
            b->setCheckable(true);
            b->setFocusPolicy(Qt::NoFocus); // the keyboard stays in the Depth field
            b->setCursor(Qt::PointingHandCursor);
            b->setToolTip(QString::fromLatin1(w.name));
            b->setStyleSheet(style);
            b->setGeometry(w.x, 256, w.w, 26);
            b->show();
            const int chosen = w.way;
            connect(b, &QPushButton::clicked, this, [this, chosen] {
                setCardWay(chosen); // shown at once; the page's step follows
                if (onCardWay)
                    onCardWay(chosen);
            });
            m_cardButtons[w.way] = b;
        }
    }
    for (int i = 0; i < m_cardButtons.size(); ++i)
        m_cardButtons.at(i)->setChecked(i == way);
    // A CARD THAT SITS ON A SURFACE (round 4E1b; Figma C4-6 section 3, approved 2026-12-19 with the user's answer 3):
    // the face it sits on decides where it is, and a Depth would move nothing - the slider and its field are greyed,
    // their tooltip saying why (sankotv-ui section 4: a control that is off says why). The Depth is kept, unchanged,
    // for when the card stands again. (In 4E the slider stayed live and moved nothing.)
    const bool onSurface = way == 3;
    const QString why = onSurface ? QChar(0x2018) + m_cardName + QChar(0x2019)
            + QStringLiteral(" sits on a surface: its place is the surface's")
                                  : QString();
    if (onSurface && m_field->hasFocus())
        setFocus(); // the keyboard stays in the popover, where Esc closes it
    m_slider->setEnabled(!onSurface);
    m_field->setEnabled(!onSurface);
    m_slider->setToolTip(why);
    m_field->setToolTip(why);
}

QString LayerDepthPopover::cardWayForTest() const
{
    for (QAbstractButton *b : m_cardButtons)
        if (b && b->isChecked())
            return b->text();
    return QString();
}

QAbstractButton *LayerDepthPopover::cardButtonForTest(int way) const
{
    return way >= 0 && way < m_cardButtons.size() ? m_cardButtons.at(way) : nullptr;
}

void LayerDepthPopover::showEveryPanel()
{
    const QChar l(0x2018), r(0x2019);
    const bool on = everyPanel();
    QString line;
    if (m_panelsWithName <= 1) {
        line = QStringLiteral("No other panel in scene %1 has a layer named ").arg(m_sceneNumber) + l
            + m_layerName + r;
    } else {
        line = QStringLiteral("%1 panels have a layer named ").arg(m_panelsWithName) + l + m_layerName
            + r;
        if (m_inFolders > 0)
            line += QStringLiteral("; in %1 it is in a folder, whose depth applies there")
                        .arg(m_inFolders);
        else
            line += QStringLiteral(" (this one and %1 more)").arg(m_panelsWithName - 1);
    }
    m_everyLine->setText(line);
    m_everyLine->setStyleSheet(QStringLiteral("color: %1; font-size: 9px;")
                                   .arg(on ? QStringLiteral("#d9d4ff") : QStringLiteral("#8a8a8a")));
    m_foot->setText(on ? QStringLiteral("One undo step for all %1 panels when you let go.")
                             .arg(m_panelsWithName)
                       : QStringLiteral("One undo step when you let go. Only this panel changes."));
}

QString LayerDepthPopover::everyPanelTextForTest() const
{
    return m_everyBox->text();
}

QString LayerDepthPopover::everyPanelLineForTest() const
{
    return m_everyLine->text();
}

bool LayerDepthPopover::everyPanelEnabledForTest() const
{
    return m_everyBox->isEnabled();
}

void LayerDepthPopover::setEveryPanelForTest(bool on)
{
    m_everyBox->setChecked(on);
}

QString LayerDepthPopover::footForTest() const
{
    return m_foot->text();
}

void LayerDepthPopover::showValue(int percent)
{
    m_field->setText(layerdepth::percentText(percent / 100.0));
    m_readout->setText(layerdepth::readout(percent / 100.0));
}

void LayerDepthPopover::applyField()
{
    QString t = m_field->text();
    t.remove(QLatin1Char('%'));
    bool ok = false;
    const int v = t.trimmed().toInt(&ok);
    if (!ok || v < 0 || v > 200) {
        showValue(m_slider->value()); // not a depth: the field shows the value again
        return;
    }
    m_slider->setValue(v); // typed values are exact, never snapped
    showValue(v);
    if (onLive)
        onLive(v / 100.0);
    if (onCommit)
        onCommit(v / 100.0);
}

int LayerDepthPopover::percentForTest() const
{
    return m_slider->value();
}

QString LayerDepthPopover::fieldTextForTest() const
{
    return m_field->text();
}

QString LayerDepthPopover::readoutForTest() const
{
    return m_readout->text();
}

QString LayerDepthPopover::activeStopForTest() const
{
    return m_slider->stopAt(m_slider->value());
}

SankoStandardSlider *LayerDepthPopover::sliderForTest() const
{
    return m_slider;
}

void LayerDepthPopover::slid(int percent)
{
    showValue(percent);
    if (onLive)
        onLive(percent / 100.0);
}

QColor LayerDepthPopover::fieldSelectionForTest() const
{
    m_field->ensurePolished();
    return m_field->palette().color(QPalette::Active, QPalette::Highlight);
}

// As a drag to `percent` does: the slider's own snap, a report only when the value changes; let go, the
// commit. (The checks of round UT2 press and drag the slider itself, through the window system.)
void LayerDepthPopover::slideForTest(int percent, bool release)
{
    const int v = m_slider->snapped(percent);
    if (v != m_slider->value()) {
        m_slider->setValue(v);
        slid(v);
    }
    if (release && onCommit)
        onCommit(m_slider->value() / 100.0);
}

void LayerDepthPopover::typeForTest(const QString &text)
{
    m_field->setText(text);
    applyField();
}

#include "AnimaticPage.h"
#include "SankoIcons.h"
#include "SankoNoteStyle.h" // sankoGreyWithReason
#include "SankoTheme.h"
#include "SankoTimelineTheme.h"

#include "AnimaticTimeline.h"
#include "AudioPeaks.h"
#include "AudioFileCheck.h"
#include "MediaCopyProgress.h"
#include "ProjectMedia.h"
#include "StoryboardModel.h"
#include "camera/ShotCamera.h"

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QRegion>
#include <QAudioOutput>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QTabletEvent>
#include <QWheelEvent>
#include <cmath> // std::ceil (round 4G, P5)
#include <functional>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QImage>
#include <QLabel>
#include <QMediaDevices>
#include <QMediaPlayer>
#include <QActionGroup>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QCursor>
#include <QSpacerItem>
#include <QUrl>
#include <QVBoxLayout>
#include <Qt>

// THE PREVIEW SURFACE: a letterboxed display of one panel, laid over the
// drawing canvas while the animatic plays or is scrubbed.
//
// Why playback does not simply use the drawing canvas (measured before this
// was built, HANDOFF "Combined workspace"): it could afford to - switching
// the canvas costs 14 ms per cut at 4K - but every switch COMMITS a floating
// paste, a live transform and a pending QuickShape, clears the selection,
// and would play back through the artist's own zoom, rotation, flip, guides
// and onion skin. This widget touches none of that: it is a child of the
// canvas that covers it, so the canvas underneath keeps its panel, its
// selection and its in-flight edit, takes no pointer input while covered,
// and is exactly as it was the moment the preview goes away.
//
// It paints the same Panel::flattenedPixmap() every other consumer reads.
// A cheaper composite straight to preview size was measured (1.7 ms against
// 16 ms at 4K) and NOT used: it would be a second implementation of the
// flatten, which is the kind of duplicate that has drifted here before.
class PanelDisplay : public QWidget
{
public:
    explicit PanelDisplay(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_OpaquePaintEvent, true);
    }

    std::function<void()> onDismissed; // a click anywhere on the preview

    // (Its caption chip - "PREVIEW · Scene 1 — Panel 2 · click to return to drawing", painted
    // over the picture's bottom-right corner - went in round PM: what it said is the status
    // bar's note in Playback Mode, "... · Esc or click to return to drawing", the UI rule that
    // nothing is written over the canvas. The caption stays, for that note.)
    QString caption() const { return m_caption; }

    // `stage` (Phase 2A): the panel's, its frame and its margins.
    void setPixmap(const QPixmap &pixmap, const QString &caption, const shotcam::Stage &stage)
    {
        m_pixmap = pixmap; // implicitly shared — no deep copy
        m_stage = stage;
        // The base framing's picture: the frame cut out once per panel, then
        // painted exactly as a frame-sized panel is.
        m_framePixmap = m_stage.hasMargin() ? pixmap.copy(m_stage.frameRect()) : pixmap;
        m_caption = caption;
        update();
    }

    // DEPTH (Phase 2B): the panel shown, for the layered path - each layer
    // placed for its depth through shotcam::drawShot, live (a depth change
    // repaints, nothing is re-flattened). Dropped by clear(), which every
    // load reaches through leavePreview(); a structure change shows the
    // panel under the playhead again (round PM-b: Playback Mode stays).
    void setPanel(const Panel *panel) { m_panel = panel; }
    // LAYER MOTION (batch I-1): the place in the panel its moving layers are posed at - the
    // playhead's frame, live while the film plays. A panel without one ignores it.
    void setAt(double at)
    {
        if (m_at == at)
            return;
        m_at = at;
        if (m_panel && m_panel->changesOverTime()) // motion, or a run of drawings (batch I-2)
            update();
    }
    double atForTest() const { return m_at; }
    bool movingForTest() const { return !m_pixmap.isNull() && m_panel && m_panel->hasMotion(); }
    // THE COPIES A PLAY WILL NEED, MADE AHEAD (round GA-d2): while the film plays, each paint of a panel that
    // changes over time asks shotcam::warmShot to have its frames' reduced copies made ahead (the panel's length:
    // setFrames, from the playhead). A pause, a stop and clear() end it (shotcam::warmEnds). Nothing drawn changes.
    void setFrames(int frames) { m_frames = frames; }
    void setWarm(bool warm)
    {
        if (m_warm == warm)
            return;
        m_warm = warm;
        if (!warm)
            shotcam::warmEnds();
    }

    void clear()
    {
        if (m_warm) {
            m_warm = false;
            shotcam::warmEnds();
        }
        m_frames = 0;
        m_panel = nullptr;
        m_at = 0.0;
        m_pixmap = QPixmap();
        m_framePixmap = QPixmap();
        m_stage = shotcam::Stage();
        m_caption.clear();
        m_neutral = true;
        update();
    }

    // THE SHOT CAMERA (Phase 1A). Neutral = the paint below exactly as it
    // was before the camera (the neutral pins); otherwise the panel is
    // drawn through shotcam::drawShot, fitted the same way.
    void setCamera(const shotcam::CameraState &camera, bool neutral)
    {
        if (m_neutral == neutral && (neutral || m_camera == camera))
            return;
        m_camera = camera;
        m_neutral = neutral;
        update();
    }

    QString captionForTest() const { return m_caption; }
    bool hasPixmapForTest() const { return !m_pixmap.isNull(); }
    // The share of the widget the picture is fitted to (AnimaticPage::
    // kStagePictureShare while the stage is clear; 1: the whole widget).
    void setFitShare(double share)
    {
        if (qFuzzyCompare(m_fitShare, share))
            return;
        m_fitShare = share;
        update();
    }
    // Where the picture is fitted: the widget, or that share of it, centred.
    QRect pictureArea() const
    {
        if (m_fitShare >= 1.0)
            return rect();
        QRect area(QPoint(0, 0), QSize(qRound(width() * m_fitShare), qRound(height() * m_fitShare)));
        area.moveCenter(rect().center());
        return area;
    }
    // The rect the picture is painted in, as paintEvent places it: the
    // neutral fit (the frame scaled to its area, centred) or the frame's
    // rect the moving shot shows in - the same place to within a pixel.
    QRect pictureRect() const
    {
        if (m_pixmap.isNull())
            return QRect();
        const QRect area = pictureArea();
        if (m_neutral) {
            QSize target = m_framePixmap.size();
            target.scale(area.size(), Qt::KeepAspectRatio);
            QRect r(QPoint(0, 0), target);
            r.moveCenter(area.center());
            return r;
        }
        return shotcam::shotFrameRect(m_stage, area);
    }
    // The paint without its black bars, the old bleed: only so a check can
    // show what they take away, and that they take nothing else.
    void setBarsOpenForTest(bool open)
    {
        m_barsOpenForTest = open;
        update();
    }
    shotcam::CameraState cameraForTest() const { return m_camera; }
    bool neutralForTest() const { return m_neutral; }
    QTransform transformForTest() const
    {
        return m_pixmap.isNull()
            ? QTransform()
            : shotcam::shotTransform(m_camera, m_stage, QRectF(pictureArea()));
    }
    shotcam::Stage stageForTest() const { return m_stage; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), Qt::black);
        const QRect area = pictureArea(); // the widget, or its share while the stage is clear
        // A panel with a layer that moves (batch I-1) is drawn layer by layer at the
        // playhead's frame, whatever the camera does - neutral, at its base framing.
        // A run of drawings (batch I-2) the same way: the drawing exposed at that frame.
        const bool moving = !m_pixmap.isNull() && m_panel && m_panel->changesOverTime();
        if (moving || (!m_pixmap.isNull() && !m_neutral && m_panel
                       && shotcam::layeredShot(*m_panel, m_camera, m_stage))) {
            const shotcam::CameraState state = m_neutral ? shotcam::neutral(m_stage) : m_camera;
            if (moving && m_warm) // before the paint: the plan is what keeps this frame's copies too (round GA-d2)
                shotcam::warmShot(*m_panel, m_stage, state, QRectF(area), m_frames, m_at);
            shotcam::drawShot(painter, *m_panel, m_stage, state, QRectF(area), false, m_at);
        } else if (!m_pixmap.isNull() && !m_neutral) {
            // The flatten is canvas-sized, so its size IS the stage.
            shotcam::drawShot(painter, m_pixmap, m_stage, m_camera,
                              QRectF(area), false);
        } else if (!m_framePixmap.isNull()) {
            painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
            QSize target = m_framePixmap.size();
            target.scale(area.size(), Qt::KeepAspectRatio);
            QRect r(QPoint(0, 0), target);
            r.moveCenter(area.center());
            painter.drawPixmap(r, m_framePixmap);
        }
        // ONLY WHAT THE CAMERA SEES (2026-11-07, the user's hand test). The
        // moving shot is the whole stage through the camera, and a preview
        // of another shape than the frame has bars beside or above it: past
        // the frame, the art outside the shot showed in them, panned or
        // turned. They are black, as the neutral paint's are. Painted over
        // afterwards and not clipped beforehand: a clip changes the scaled
        // paint inside the frame too (127 to 1347 pixels of a 712 x 400
        // picture, Camera pb1-pb3), and this changes none of them.
        if (!m_pixmap.isNull() && (!m_neutral || moving) && !m_barsOpenForTest)
            shotcam::fillOutsideFrame(painter, m_stage, area);
        // Around a fitted share, black too: the moving shot paints past it.
        if (area != rect())
            for (const QRect &band : QRegion(rect()).subtracted(QRegion(area)))
                painter.fillRect(band, Qt::black);
    }
    // Every pointer event is ACCEPTED so none of it reaches the canvas
    // underneath - an ignored tablet event in particular propagates to the
    // parent, and the parent is a drawing canvas. The preview goes away on
    // the RELEASE, so the whole press-move-release is consumed here and the
    // canvas never sees the tail of a gesture it did not see the start of.
    void mousePressEvent(QMouseEvent *event) override
    {
        event->accept();
        m_pressed = event->button() == Qt::LeftButton;
    }
    void mouseMoveEvent(QMouseEvent *event) override { event->accept(); }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        event->accept();
        finishPress();
    }
    void wheelEvent(QWheelEvent *event) override { event->accept(); }
    void tabletEvent(QTabletEvent *event) override
    {
        event->accept();
        if (event->type() == QEvent::TabletPress)
            m_pressed = true;
        else if (event->type() == QEvent::TabletRelease)
            finishPress();
    }

private:
    void finishPress()
    {
        if (!m_pressed)
            return;
        m_pressed = false;
        if (onDismissed)
            onDismissed();
    }

    const Panel *m_panel = nullptr; // depth's layered path (setPanel)
    double m_at = 0.0;              // the playhead's place in the panel (setAt, batch I-1)
    int m_frames = 0;               // the panel's length in frames (setFrames, round GA-d2)
    bool m_warm = false;            // the film plays: copies made ahead (setWarm, round GA-d2)
    QPixmap m_pixmap;      // the whole stage
    QPixmap m_framePixmap; // the base framing's picture (the pixmap without a margin)
    shotcam::Stage m_stage;
    QString m_caption;
    bool m_pressed = false;
    bool m_barsOpenForTest = false;
    double m_fitShare = 1.0; // the share of the widget the picture is fitted to
    shotcam::CameraState m_camera;
    bool m_neutral = true;
};

namespace {

// The loop hint while only one point is set (BEFORE SELLING 13: a note and
// the set button's tooltip, no longer a header label). Either point first.
constexpr char kLoopHint[] = "Set the other loop point to play the loop.";

// The speed dropdown's button: the stylesheet draws the button and its
// text; the chevron (8 x 5, 10 px from the right edge, centred vertically)
// is painted here, grey at rest and the loop buttons' green under the
// pointer, because Qt's stylesheet menu-indicator drew it wrong (see
// kSpeedDropdownSheet).
class SpeedButton : public QToolButton
{
public:
    using QToolButton::QToolButton;

protected:
    void paintEvent(QPaintEvent *e) override
    {
        QToolButton::paintEvent(e);
        const bool hot = underMouse() || isDown();
        const QPixmap chevron = SankoIcons::renderSvg(
            hot ? QStringLiteral(":/icons/timeline/speed_chevron_hover.svg")
                : QStringLiteral(":/icons/timeline/speed_chevron.svg"),
            QSize(8, 5), devicePixelRatioF());
        QPainter p(this);
        p.drawPixmap(width() - 10 - 8, (height() - 5) / 2, chevron);
    }
};

// A transport button of the redesign: 40 x 28, radius 6, the dark gradient
// (the Play button gets the purple one), an SVG glyph in its natural size.
QPushButton *transportButton(const QString &iconFile, const QSize &iconSize,
                             const QString &tip, const QString &objectName)
{
    QPushButton *button = new QPushButton;
    button->setObjectName(objectName);
    button->setToolTip(tip);
    button->setCursor(Qt::PointingHandCursor);
    button->setFixedSize(40, 28);
    button->setIconSize(iconSize);
    button->setIcon(SankoIcons::icon(
        QStringLiteral(":/icons/timeline/%1.svg").arg(iconFile), iconSize));
    button->setStyleSheet(SankoTimelineTheme::kTransportSheet);
    return button;
}


// THE PROGRESS LINE of the compact bar (2026-11-03, Figma PB-1): a 2 px
// track, the played part in the accent, the playhead a dot, the loop
// points two ticks; a press or drag seeks to that fraction of the film.
// The whole 36 px row is its hit area.
class ProgressLine : public QWidget
{
public:
    explicit ProgressLine(QWidget *parent = nullptr) : QWidget(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setMinimumWidth(80);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        setAttribute(Qt::WA_StyledBackground, false);
    }
    std::function<double()> fraction;                  // played, 0..1
    std::function<QPair<double, double>()> loop;       // the loop points, -1 for none
    std::function<void(double)> seek;                  // to a fraction

    QRect lineRect() const { return QRect(0, height() / 2 - 1, width(), 2); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        const QRect line = lineRect();
        p.fillRect(line, QColor(0x3a, 0x3a, 0x40));
        const double f = fraction ? qBound(0.0, fraction(), 1.0) : 0.0;
        const int px = qRound(line.width() * f);
        p.fillRect(QRect(line.left(), line.top(), px, line.height()), SankoTheme::kPurple);
        if (loop) {
            const QPair<double, double> l = loop();
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0x4d, 0xff, 0x91));
            for (double at : {l.first, l.second})
                if (at >= 0.0)
                    p.drawRect(QRect(line.left() + qRound(line.width() * at), line.top() - 4, 1, 10));
        }
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(SankoTimelineTheme::kPlayhead);
        p.drawEllipse(QPointF(line.left() + px, line.top() + 1), 4.0, 4.0);
    }
    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton)
            return;
        seekAt(e->position().x());
        e->accept();
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton)
            seekAt(e->position().x());
        e->accept();
    }

private:
    void seekAt(qreal x)
    {
        if (seek && width() > 0)
            seek(qBound(0.0, double(x) / width(), 1.0));
    }
};

// The header row: a plain widget that tells the page when its width
// changes, so the give-way rule and the pill's place are redone.
class HeaderBar : public QWidget
{
public:
    using QWidget::QWidget;
    std::function<void()> onResize;

protected:
    void resizeEvent(QResizeEvent *e) override
    {
        QWidget::resizeEvent(e);
        if (onResize)
            onResize();
    }
};

} // namespace

AnimaticPage::AnimaticPage(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_StyledBackground, true);
    setStyleSheet(QStringLiteral("background-color: %1;")
                      .arg(SankoTimelineTheme::kPageBg.name()));

    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    // PRECISE: a coarse timer may fire up to 5 % late, 150 ms on a 3 s
    // panel, and the sound does not wait for it.
    m_timer->setTimerType(Qt::PreciseTimer);
    connect(m_timer, &QTimer::timeout, this, &AnimaticPage::advance);

    // Drives the real-time playhead while playing (50ms cadence). It only
    // READS the panel's wall clock (onPlayheadTick); nothing accrues per
    // tick, so a late tick costs nothing.
    m_playheadTimer = new QTimer(this);
    m_playheadTimer->setInterval(50);
    m_playheadTimer->setTimerType(Qt::PreciseTimer);
    connect(m_playheadTimer, &QTimer::timeout, this, &AnimaticPage::onPlayheadTick);

    // The shot camera's tick while playing (see m_cameraTimer).
    // ONE PRECISE TICK AT EACH FRAME'S OWN TIME (round 4G, P5; the user's answer 1 of 2026-12-23: "a precise camera tick
    // for even frame spacing ... pixel-identical"). Until 4G: `m_cameraTimer->setInterval(16);` - a repeating coarse
    // timer, which Windows runs on its 15.6 ms beat, so a new frame (every 41.7 ms at 24 fps) was noticed 0 to 16 ms
    // late and round 4G's measurement saw the preview's paints 31 or 47 ms apart. Now each tick is aimed at the first
    // whole millisecond of the next frame (cameraTickDelayMs), on a precise timer, and aimed again from there. The same
    // frames are shown, each the same picture: only WHEN the preview is told of the next one changes.
    m_cameraTimer = new QTimer(this);
    m_cameraTimer->setSingleShot(true);
    m_cameraTimer->setTimerType(Qt::PreciseTimer);
    connect(m_cameraTimer, &QTimer::timeout, this, &AnimaticPage::onCameraTick);

    // The cap on the film clock's wait for the sound to begin.
    m_audioStartCap = new QTimer(this);
    m_audioStartCap->setSingleShot(true);
    m_audioStartCap->setTimerType(Qt::PreciseTimer);
    connect(m_audioStartCap, &QTimer::timeout, this, [this] {
        if (m_waitingForAudio && m_playing)
            startFilmClock(-1); // the sound did not come: start anyway
    });

    // Scratch audio playback (created up front so the volume slider can bind).
    m_audioOutput = new QAudioOutput(this);
    m_audioOutput->setVolume(1.0); // 100 %: the tracks' default (Part D)
    m_player = new QMediaPlayer(this);
    m_player->setAudioOutput(m_audioOutput);
    // THE SOUND'S PEAKS (Phase 2D): the track is read once, off the UI
    // thread, and the AUDIO row repaints when its peaks are in (or when the
    // decoder could not read it: the row stays the plain bar).
    m_peaks = new AudioPeaks(this);
    connect(m_peaks, &AudioPeaks::ready, this, [this] {
        if (m_timeline)
            m_timeline->updatePlayhead(); // a repaint of the rows
    });
    connect(m_peaks, &AudioPeaks::failed, this, [this] {
        if (m_timeline)
            m_timeline->updatePlayhead();
    });
    // The audio length is only known once the media metadata has loaded; feed
    // it to the timeline so the waveform can scale.
    connect(m_player, &QMediaPlayer::durationChanged, this, [this](qint64 d) {
        // "Loaded" to the timeline means the project NAMES a track, not
        // that it can be played: hasAudio() here told it a missing track
        // was no track, and its bar read "Right-click to import audio".
        if (m_timeline)
            m_timeline->setAudioLoaded(!m_audioPath.isEmpty(), d);
    });
    // THE SEEK THE PLAYER COULD NOT TAKE YET is applied the moment the file
    // has loaded (Qt drops a setPosition made before then - measured:
    // after an import with the playhead on panel 5, the sound started from
    // the beginning of the file).
    connect(m_player, &QMediaPlayer::mediaStatusChanged, this,
            [this](QMediaPlayer::MediaStatus status) {
                if ((status == QMediaPlayer::LoadedMedia
                     || status == QMediaPlayer::BufferedMedia)
                    && m_audioWantedMs >= 0) {
                    const qint64 wanted = m_audioWantedMs;
                    m_audioWantedMs = -1;
                    m_player->setPosition(wanted);
                }
            });
    connect(m_player, &QMediaPlayer::positionChanged, this,
            &AnimaticPage::onAudioPosition);
    // A FILE THE PLAYER CANNOT OPEN. Nothing listened for this: the track
    // showed its name with no bar, for ever, and played nothing. Both
    // signals are needed - the status is how "invalid" arrives, the error
    // is where the reason is.
    connect(m_player, &QMediaPlayer::errorOccurred, this,
            [this](QMediaPlayer::Error, const QString &text) { onPlayerProblem(text); });
    connect(m_player, &QMediaPlayer::mediaStatusChanged, this,
            [this](QMediaPlayer::MediaStatus status) {
                if (status == QMediaPlayer::InvalidMedia)
                    onPlayerProblem(m_player->errorString());
            });
    // THE OUTPUT FOLLOWS THE SYSTEM DEFAULT (see audioOutputName in the
    // header for why). Windows reports a device arriving, leaving or
    // becoming the default through this signal.
    m_mediaDevices = new QMediaDevices(this);
    connect(m_mediaDevices, &QMediaDevices::audioOutputsChanged, this,
            [this] { syncAudioOutput(); });

    QVBoxLayout *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // One header row that stays when the section is collapsed, then the
    // timeline. There is no display here any more: the preview is laid over
    // the drawing canvas (attachPreview).
    m_display = new PanelDisplay;
    m_display->hide();
    m_display->setMouseTracking(true); // the workspace follows the pointer over it (whose keys)
    m_display->onDismissed = [this] { leavePreview(); };
    // It is re-parented out of this widget (onto the canvas), so it may be
    // destroyed before this object is: never keep a pointer to a dead one.
    connect(m_display, &QObject::destroyed, this, [this] { m_display = nullptr; });
    // The body first: the header takes the timeline's zoom and view
    // controls, so the timeline must exist when the header is built.
    QWidget *body = createTimingStrip();
    root->addWidget(createHeader());
    root->addWidget(createCompactBar()); // hidden until the film plays (setCompact)
    root->addWidget(body, 1);
    layoutHeader();

    // NOTHING HERE TAKES KEYBOARD FOCUS. The drawing canvas needs it (the
    // spacebar pan modifier is a key event on the canvas), and a button
    // that took focus on a click would both steal it and start answering
    // Space itself. Which keys the timeline gets is decided by where the
    // POINTER is, in the workspace - never by focus.
    const QList<QWidget *> ours = findChildren<QWidget *>();
    for (QWidget *w : ours)
        if (qobject_cast<QAbstractButton *>(w)
            || qobject_cast<QAbstractSlider *>(w))
            w->setFocusPolicy(Qt::NoFocus);

    syncAudioOutput();
    updateAudioUi(); // the device in use, named in the slider's tooltip
}

AnimaticPage::~AnimaticPage()
{
    // Not necessarily in a layout of ours: the preview belongs to the canvas
    // once attached.
    if (m_display && !m_display->parent())
        delete m_display;
}

// (The old Animatic screen's top-bar buttons stood in the workspace's bottom
// bar between the passes, built by a createLegacyActions() here. The last of
// them, Export MP4, moved to File > Export in Pass 4 - the export itself is
// src/export/ and MainWindow, not this class - and the function went with it.)

// --- The preview, over the canvas -------------------------------------------

void AnimaticPage::attachPreview(QWidget *canvasArea)
{
    if (!m_display || !canvasArea)
        return;
    m_previewHost = canvasArea;
    m_display->setParent(canvasArea);
    m_display->setGeometry(canvasArea->rect());
    m_display->hide();
    canvasArea->installEventFilter(this); // follow its size
}

// The workspace is no longer on screen (another page of the window is, or
// the window is minimised): the film pauses. The old Animatic screen paused in
// its Back button; there is no such button now, and a film left playing behind
// the Consistency Board would keep its audio running with nothing to stop it.
// PLAYBACK MODE STAYS (round PM-b, the user's answer 4 of 2026-12-06: only Esc,
// or a tap or click on the picture, leaves it; hand test GA-b4 saw a minimise
// and restore end it): back on screen it is there, paused where it stopped.
void AnimaticPage::hideEvent(QHideEvent *event)
{
    if (m_playing)
        pause();
    QWidget::hideEvent(event);
}

bool AnimaticPage::eventFilter(QObject *object, QEvent *event)
{
    if (object == m_previewHost && event->type() == QEvent::Resize && m_display
        && m_previewHost)
        m_display->setGeometry(m_previewHost->rect());
    return QWidget::eventFilter(object, event);
}

bool AnimaticPage::previewVisible() const
{
    return m_previewShown;
}

void AnimaticPage::enterPreview()
{
    if (!m_display || !m_previewHost || m_items.isEmpty())
        return;
    if (!m_previewShown) {
        m_previewShown = true;
        m_display->setGeometry(m_previewHost->rect());
        m_display->show();
        m_display->raise(); // above the canvas's own child controls
        showPreviewFrame();
        emit previewShownChanged(true);
        return;
    }
    showPreviewFrame();
}

// Back to drawing. Playback stops, the picture is dropped (a 4K flatten is
// 33 MB - it is not kept behind a hidden widget), and the playhead goes home
// to the SELECTED panel, so the next Play starts from what is on the canvas.
void AnimaticPage::leavePreview()
{
    if (m_playing)
        pause();
    // That playback is over (round PM-b): the next Play is a new one, from where it is then.
    m_pausedIndex = -1;
    m_pausedMs = -1;
    m_atFilmEnd = false;
    m_runStartIndex = -1;
    if (!m_previewShown)
        return;
    m_previewShown = false;
    if (m_display) {
        m_display->hide();
        m_display->clear();
    }
    if (m_selected >= 0 && m_selected < m_items.size() && m_selected != m_current)
        seekTo(m_selected);
    emit previewShownChanged(false);
}

// A change made while Playback Mode is up (round PM-b): the film pauses, and Playback Mode stays.
// The change is made to the panel the workspace has selected: when the film had played on past
// it, the playhead goes back to it (as leaving the preview would), so the change is seen.
void AnimaticPage::stopForEdit()
{
    if (m_playing)
        pause();
    if (m_previewShown && m_selected >= 0 && m_selected < m_items.size() && m_selected != m_current)
        seekTo(m_selected);
}

// ...and the preview shows the panel under the playhead as it now is (nothing while it is not up).
void AnimaticPage::refreshPreviewPicture()
{
    showPreviewFrame();
}

QString AnimaticPage::previewCaption() const
{
    return m_display && m_previewShown ? m_display->caption() : QString();
}

QWidget *AnimaticPage::previewDisplayForTest() const
{
    return m_display;
}

QRect AnimaticPage::previewPictureRectForTest() const
{
    return m_display && m_previewShown ? m_display->pictureRect() : QRect();
}

void AnimaticPage::setPreviewBarsOpenForTest(bool open)
{
    if (m_display)
        m_display->setBarsOpenForTest(open);
}

void AnimaticPage::refreshLayerRow()
{
    if (m_timeline)
        m_timeline->refreshLayerRow();
    if (m_display && m_previewShown)
        m_display->update(); // a key changed under the preview (batch I-1)
}

void AnimaticPage::setSelectedDrawings(const QVector<int> &drawingIndices)
{
    if (m_timeline)
        m_timeline->setSelectedDrawings(drawingIndices);
}

void AnimaticPage::setOnionSkinShown(bool on)
{
    if (m_timeline)
        m_timeline->setOnionSkinShown(on);
}

double AnimaticPage::previewAtForTest() const
{
    return m_display ? m_display->atForTest() : 0.0;
}

bool AnimaticPage::previewMovingForTest() const
{
    return m_display && m_display->movingForTest();
}

QRect AnimaticPage::previewCaptionRectForTest() const
{
    return QRect(); // no chip over the picture since round PM (its words are the status bar's)
}

void AnimaticPage::showPreviewFrame()
{
    if (!m_previewShown || !m_display || m_current < 0
        || m_current >= m_items.size())
        return;
    const Item &it = m_items.at(m_current);
    m_display->setPixmap(it.panel->flattenedPixmap(),
                         QString::fromUtf8("Scene %1 \xE2\x80\x94 Panel %2")
                             .arg(it.sceneNumber)
                             .arg(it.panelInScene),
                         stageFor(it.panel));
    m_display->setPanel(it.panel);
    updatePreviewCamera();
    emit previewPanelShown(); // the status bar's note names it (round PM)
}

void AnimaticPage::setStageMargin(const QSize &margin)
{
    if (m_stageMargin == margin)
        return;
    m_stageMargin = margin;
    if (m_timeline)
        m_timeline->setStageMargin(margin);
    showPreviewFrame();
}

shotcam::Stage AnimaticPage::stageFor(const Panel *panel) const
{
    return panel ? shotcam::panelStage(*panel, m_stageMargin) : shotcam::Stage();
}

// --- The shot camera (Phase 1A) ----------------------------------------------

shotcam::CameraState AnimaticPage::cameraAtPlayhead() const
{
    if (m_current < 0 || m_current >= m_items.size())
        return shotcam::CameraState();
    const Item &it = m_items.at(m_current);
    const int fps = m_timeline ? qMax(1, m_timeline->fps()) : 24;
    const int frames = shotcam::panelFrames(*it.panel, fps);
    const int frame = qBound(
        0, shotcam::frameInPanelFromMs(liveElapsedMsInCurrentPanel(), fps), frames - 1);
    return shotcam::evaluateAtPanel(*it.scene, it.panelInScene - 1, frame, fps,
                                    sceneFilmStart(it.scene));
}

// The frames before a scene's first panel: what a pinned key's film time is
// measured from (Phase 2E). The items are the film in order, so they are the
// panels of every scene before it.
int AnimaticPage::sceneFilmStart(const Scene *scene) const
{
    const int fps = m_timeline ? qMax(1, m_timeline->fps()) : 24;
    int frames = 0;
    for (const Item &item : m_items) {
        if (item.scene == scene)
            return frames;
        frames += shotcam::panelFrames(*item.panel, fps);
    }
    return 0;
}

void AnimaticPage::updatePreviewCamera()
{
    if (!m_display || !m_previewShown || m_current < 0 || m_current >= m_items.size())
        return;
    const Item &it = m_items.at(m_current);
    // LAYER MOTION (batch I-1): the playhead's frame in the panel, for its moving layers.
    {
        const int fps = m_timeline ? qMax(1, m_timeline->fps()) : 24;
        const int frames = shotcam::panelFrames(*it.panel, fps);
        const int frame = qBound(0, shotcam::frameInPanelFromMs(liveElapsedMsInCurrentPanel(), fps), frames - 1);
        m_display->setFrames(frames); // before the place: its repaint plans the Play (round GA-d2)
        m_display->setWarm(m_playing);
        m_display->setAt(shotcam::panelAt(frame, frames));
    }
    // No move in the scene, or the CAMERA track hidden (Phase 1C: the eye
    // turns the camera off everywhere): the old paint, the whole panel.
    if (it.scene->camera.isEmpty() || !m_tracks.cameraVisible) {
        m_display->setCamera(shotcam::CameraState(), true); // the old paint
        return;
    }
    const shotcam::CameraState camera = cameraAtPlayhead();
    m_display->setCamera(camera, shotcam::isNeutral(camera, stageFor(it.panel)));
}

void AnimaticPage::onCameraTick()
{
    updatePreviewCamera();
    if (m_playing && !m_waitingForAudio)
        scheduleCameraTick(); // the next frame's (round 4G, P5)
}

int AnimaticPage::cameraTickDelayMs(qint64 baseMs, qint64 wallMs, int fps, double speed)
{
    // (Round 4G, P5.) The panel's clock as the camera reads it - liveElapsedMsInCurrentPanel's expression: the base
    // plus the wall's milliseconds times the speed, rounded - the frame it is in (frameInPanelFromMs, the camera's own
    // reading), and the wait, in the wall's milliseconds, to the first one at which that reading is the next frame:
    // stepped up to from a wait known to fall short of it. (Not msForFrameInPanel's millisecond itself: it can be one
    // off that reading - at 60 fps frame 63's 1050 ms reads as frame 62 - and the first try of P5, the wall's
    // milliseconds to it rounded up, was found by its check (l4g-p5b) waking 1 ms early there.) At least 1 ms, at most
    // 1000. A speed that is not above 0 never moves the clock: the old 16 ms.
    // (Later in 4G, the user's answer of 2026-12-25, both readings were put in whole numbers and that frame's
    // millisecond reads as its frame; the wait is still stepped up to, since the clock itself is rounded twice.)
    if (!(speed > 0.0))
        return 16;
    const auto clockAt = [&](qint64 wall) { return qMax<qint64>(0, baseMs + qRound(wall * speed)); };
    const qint64 now = clockAt(wallMs);
    const int frame = shotcam::frameInPanelFromMs(now, fps);
    const qint64 next = shotcam::msForFrameInPanel(frame + 1, fps);
    // Short of it: the clock read after a wait d is at most now + d x speed + 1 (two roundings), and the next frame's
    // first millisecond is at least next - 1.
    const double shortOf = std::floor((next - now - 3) / speed);
    int wait = shortOf < 1.0 ? 1 : shortOf > 1000.0 ? 1000 : int(shortOf);
    while (wait < 1000 && shotcam::frameInPanelFromMs(clockAt(wallMs + wait), fps) <= frame)
        ++wait;
    return wait;
}

void AnimaticPage::scheduleCameraTick()
{
    if (!m_cameraTimer)
        return;
    // The clock as liveElapsedMsInCurrentPanel reads it: running from the panel's base, or standing where it is.
    const bool running = m_playing && !m_waitingForAudio && m_panelClock.isValid();
    m_cameraTimer->start(running ? cameraTickDelayMs(m_panelBaseMs, m_panelClock.elapsed(), projectFps(),
                                                     double(m_panelSpeed))
                                 : cameraTickDelayMs(m_elapsedMsInCurrentPanel, 0, projectFps(), double(m_panelSpeed)));
}

Panel *AnimaticPage::playheadPanel() const
{
    if (m_current < 0 || m_current >= m_items.size())
        return nullptr;
    return m_items.at(m_current).panel;
}

int AnimaticPage::playheadFrameInPanel() const
{
    if (m_current < 0 || m_current >= m_items.size())
        return 0;
    const int fps = projectFps();
    const int frames = shotcam::panelFrames(*m_items.at(m_current).panel, fps);
    return qBound(0, shotcam::frameInPanelFromMs(liveElapsedMsInCurrentPanel(), fps),
                  frames - 1);
}

int AnimaticPage::projectFps() const
{
    return m_timeline ? qMax(1, m_timeline->fps()) : 24;
}

QString AnimaticPage::playheadTimecode() const
{
    return m_timecodeLabel ? m_timecodeLabel->text() : QString();
}

void AnimaticPage::setPlayheadFrameInPanel(int flatIndex, int frameInPanel)
{
    if (flatIndex < 0 || flatIndex >= m_items.size())
        return;
    if (m_playing)
        pause();
    if (flatIndex != m_current)
        movePlayheadTo(flatIndex);
    const int fps = projectFps();
    const int frames = shotcam::panelFrames(*m_items.at(flatIndex).panel, fps);
    m_elapsedMsInCurrentPanel =
        shotcam::msForFrameInPanel(qBound(0, frameInPanel, frames - 1), fps);
    updateTimecodeLabel();
    if (m_timeline)
        m_timeline->updatePlayhead();
    updatePreviewCamera();
    emit playheadMoved();
}

void AnimaticPage::refreshCamera()
{
    updatePreviewCamera();
    if (m_timeline)
        m_timeline->refreshThumbnails(); // the SHOTS clips (and the CAMERA row) show the camera
}

void AnimaticPage::setCameraAnimate(bool on)
{
    if (m_timeline)
        m_timeline->setCameraAnimate(on);
}

bool AnimaticPage::selectedCameraKey(int *sceneIndex, int *keyIndex) const
{
    return m_timeline && m_timeline->selectedCameraKey(sceneIndex, keyIndex);
}

bool AnimaticPage::pressOnLayerRow(const QObject *receiver, const QPoint &globalPos) const
{
    return m_timeline && m_timeline->pressOnLayerRow(receiver, globalPos);
}

bool AnimaticPage::pressOnTimecodeRow(const QObject *receiver, const QPoint &globalPos) const
{
    return m_timeline && m_timeline->pressOnTimecodeRow(receiver, globalPos);
}

bool AnimaticPage::pressPassedOnFromRows(const QObject *receiver, const QPoint &globalPos) const
{
    return m_timeline && m_timeline->pressPassedOnFromRows(receiver, globalPos);
}

void AnimaticPage::setSelectedCameraKey(int sceneIndex, int keyIndex)
{
    if (m_timeline)
        m_timeline->setSelectedCameraKey(sceneIndex, keyIndex);
}

void AnimaticPage::setCameraPreview(int sceneIndex, double startFrame, double endFrame,
                                    const QVector<int> &replacedKeys)
{
    if (m_timeline)
        m_timeline->setCameraPreview(sceneIndex, startFrame, endFrame, replacedKeys);
}

void AnimaticPage::clearCameraPreview()
{
    if (m_timeline)
        m_timeline->clearCameraPreview();
}

bool AnimaticPage::loopRegion(int *startFlat, int *endFlat) const
{
    if (m_loopStartIndex < 0 || m_loopEndIndex < m_loopStartIndex)
        return false;
    *startFlat = m_loopStartIndex;
    *endFlat = m_loopEndIndex;
    return true;
}

shotcam::CameraState AnimaticPage::previewCameraForTest() const
{
    return m_display ? m_display->cameraForTest() : shotcam::CameraState();
}

bool AnimaticPage::previewCameraNeutralForTest() const
{
    return !m_display || m_display->neutralForTest();
}

QTransform AnimaticPage::previewTransformForTest() const
{
    return m_display ? m_display->transformForTest() : QTransform();
}

bool AnimaticPage::cameraTimerActiveForTest() const
{
    return m_cameraTimer && m_cameraTimer->isActive();
}

QVariantMap AnimaticPage::shotCamDevrecState() const
{
    QVariantMap m;
    if (m_current < 0 || m_current >= m_items.size()) {
        m.insert(QStringLiteral("shotCam.scene"), -1);
        return m;
    }
    const Item &it = m_items.at(m_current);
    const int fps = m_timeline ? qMax(1, m_timeline->fps()) : 24;
    const int frames = shotcam::panelFrames(*it.panel, fps);
    const int frameIn = qBound(
        0, shotcam::frameInPanelFromMs(liveElapsedMsInCurrentPanel(), fps), frames - 1);
    const int sceneFrame =
        shotcam::panelStartFrame(*it.scene, it.panelInScene - 1, fps) + frameIn;
    const shotcam::CameraState camera = cameraAtPlayhead();
    bool keyAtPlayhead = false, keyPinned = false;
    int pinnedKeys = 0; // Phase 2E: the pinned keys among the live ones
    for (const shotcam::CameraKey &key : it.scene->camera.keys) {
        const double f = shotcam::keyFrame(*it.scene, key, fps, sceneFilmStart(it.scene));
        if (f < 0.0)
            continue;
        if (key.pinned)
            ++pinnedKeys;
        if (qAbs(f - sceneFrame) < 0.5) {
            keyAtPlayhead = true;
            keyPinned = keyPinned || key.pinned;
        }
    }
    m.insert(QStringLiteral("shotCam.scene"), it.sceneNumber);
    m.insert(QStringLiteral("shotCam.keys"),
             shotcam::liveKeyCount(*it.scene, fps, sceneFilmStart(it.scene)));
    m.insert(QStringLiteral("shotCam.pinnedKeys"), pinnedKeys);
    m.insert(QStringLiteral("shotCam.strandedKeys"),
             shotcam::strandedCount(*it.scene, fps, sceneFilmStart(it.scene)));
    m.insert(QStringLiteral("shotCam.keyPinned"), keyPinned);
    m.insert(QStringLiteral("shotCam.frame"), sceneFrame);
    m.insert(QStringLiteral("shotCam.x"), camera.cx);
    m.insert(QStringLiteral("shotCam.y"), camera.cy);
    m.insert(QStringLiteral("shotCam.zoom"), camera.zoom);
    m.insert(QStringLiteral("shotCam.rotation"), camera.rotation);
    m.insert(QStringLiteral("shotCam.keyAtPlayhead"), keyAtPlayhead);
    const shotcam::Stage stage = stageFor(it.panel);
    // (A 3D scene's: from its drawings' own distances to the 3D camera, as the note says it - round 4C2.)
    m.insert(QStringLiteral("shotCam.soft"),
             shotcam::shotSoft(*it.panel, camera, shotcam::panelAt(frameIn, frames), shotcam::sharpLimit(stage)));
    // Phase 2A: the stage and the frame the shot is (the same without a margin).
    m.insert(QStringLiteral("shotCam.stageW"), stage.canvas.width());
    m.insert(QStringLiteral("shotCam.stageH"), stage.canvas.height());
    m.insert(QStringLiteral("shotCam.frameW"), stage.frame.width());
    m.insert(QStringLiteral("shotCam.frameH"), stage.frame.height());
    // Phase 2B: the layers off the picture plane in the playhead's panel.
    m.insert(QStringLiteral("shotCam.depthLayers"), it.panel->depthLayerCount());
    // Drawn layers the camera has reached (not drawn): a 3D scene's 3D camera, since round 4C2.
    m.insert(QStringLiteral("shotCam.passedLayers"),
             int(shotcam::passedShown(*it.panel, camera, shotcam::panelAt(frameIn, frames)).size()));
    return m;
}

QString AnimaticPage::previewCaptionForTest() const
{
    return m_display ? m_display->captionForTest() : QString();
}

bool AnimaticPage::previewHasPictureForTest() const
{
    return m_display && m_display->hasPixmapForTest();
}

QString AnimaticPage::timecodeTextForTest() const
{
    return m_timecodeLabel ? m_timecodeLabel->text() : QString();
}

qint64 AnimaticPage::audioPositionForTest() const
{
    return m_player ? m_player->position() : -1;
}

bool AnimaticPage::audioPlayingForTest() const
{
    return m_player && m_player->playbackState() == QMediaPlayer::PlayingState;
}

void AnimaticPage::setPlayheadForTest(int flatIndex, int elapsedMs)
{
    if (flatIndex < 0 || flatIndex >= m_items.size())
        return;
    movePlayheadTo(flatIndex);
    m_elapsedMsInCurrentPanel = qMax(0, elapsedMs);
    updateTimecodeLabel();
    if (m_timeline)
        m_timeline->updatePlayhead();
    updatePreviewCamera();
    emit playheadMoved();
}




QWidget *AnimaticPage::previewSurface() const
{
    return m_display;
}

// --- Collapse ---------------------------------------------------------------

void AnimaticPage::setCollapsed(bool collapsed)
{
    if (m_collapsed == collapsed)
        return;
    m_collapsed = collapsed;
    if (m_body)
        m_body->setVisible(!collapsed && !m_compact); // compact: the bar stands in
    if (m_collapseButton) {
        // Down-pointing while open (click to fold away), up while collapsed.
        m_collapseButton->setIcon(SankoIcons::icon(
            QStringLiteral(":/icons/timeline/%1.svg")
                .arg(collapsed ? QStringLiteral("collapse_up")
                               : QStringLiteral("collapse_down")),
            QSize(10, 9)));
        m_collapseButton->setToolTip(collapsed
                                         ? QStringLiteral("Show Timeline")
                                         : QStringLiteral("Hide Timeline"));
    }
    // The zoom and view controls go with the body (the user's decision
    // 2026-10-18: the design shows no collapsed state).
    if (m_timeline) {
        if (QWidget *z = m_timeline->zoomControls())
            z->setVisible(!collapsed);
        if (QWidget *v = m_timeline->viewControls())
            v->setVisible(!collapsed);
    }
    layoutHeader();
    emit collapsedChanged(collapsed);
}

// --- The compact bar (2026-11-03, Figma PB-1) --------------------------------------

QWidget *AnimaticPage::createCompactBar()
{
    using namespace SankoTimelineTheme;
    auto *bar = new QWidget;
    m_compactBar = bar;
    bar->setObjectName(QStringLiteral("animaticCompact"));
    bar->setAttribute(Qt::WA_StyledBackground, true);
    bar->setFixedHeight(kCompactHeight);
    bar->setStyleSheet(QStringLiteral("QWidget#animaticCompact { background-color: %1;"
                                      " border-top: 1px solid %2; }")
                           .arg(kHeaderBg.name(), kHairline.name()));
    QHBoxLayout *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(10, 0, 12, 0);
    layout->setSpacing(4);
    auto add = [&](QPushButton *b) { layout->addWidget(b, 0, Qt::AlignVCenter); return b; };
    // The transport, the header's own buttons again.
    connect(add(transportButton(QStringLiteral("tr_first"), QSize(13, 13),
                                QStringLiteral("First panel"), QStringLiteral("compactFirst"))),
            &QPushButton::clicked, this, &AnimaticPage::goFirst);
    connect(add(transportButton(QStringLiteral("tr_prev"), QSize(10, 13),
                                QStringLiteral("Previous panel"), QStringLiteral("compactPrev"))),
            &QPushButton::clicked, this, &AnimaticPage::goPrev);
    m_compactPlay = add(transportButton(QStringLiteral("tr_pause"), QSize(11, 13),
                                        QStringLiteral("Play / Pause"), QStringLiteral("compactPlay")));
    m_compactPlay->setStyleSheet(kPlaySheet);
    connect(m_compactPlay, &QPushButton::clicked, this, &AnimaticPage::togglePlay);
    connect(add(transportButton(QStringLiteral("tr_next"), QSize(10, 13),
                                QStringLiteral("Next panel"), QStringLiteral("compactNext"))),
            &QPushButton::clicked, this, &AnimaticPage::goNext);
    connect(add(transportButton(QStringLiteral("tr_last"), QSize(13, 13),
                                QStringLiteral("Last panel"), QStringLiteral("compactLast"))),
            &QPushButton::clicked, this, &AnimaticPage::goLast);
    layout->addSpacing(10);
    // The timecode in the accent, the total dimmed.
    m_compactTimecode = new QLabel(QStringLiteral("00:00:00:00"));
    m_compactTimecode->setObjectName(QStringLiteral("compactTimecode"));
    m_compactTimecode->setStyleSheet(
        QStringLiteral("color: %1; font-size: 13px; font-weight: 600; background: transparent;")
            .arg(SankoTheme::kPurpleHex));
    layout->addWidget(m_compactTimecode, 0, Qt::AlignVCenter);
    m_compactTotal = new QLabel(QStringLiteral("/ 00:00:00:00"));
    m_compactTotal->setObjectName(QStringLiteral("compactTotal"));
    m_compactTotal->setStyleSheet(
        QStringLiteral("color: %1; font-size: 13px; background: transparent;").arg(kTotal.name()));
    layout->addSpacing(6);
    layout->addWidget(m_compactTotal, 0, Qt::AlignVCenter);
    layout->addSpacing(14);
    // The progress line takes the rest.
    auto *line = new ProgressLine;
    line->setObjectName(QStringLiteral("compactProgress"));
    line->fraction = [this]() -> double {
        const qint64 length = filmLengthMs();
        if (length <= 0 || m_current < 0 || m_current >= m_items.size())
            return 0.0;
        // The film's own clock, live while it runs (the preview's camera
        // reads the same value).
        const qint64 at = offsetForPanel(m_current) + liveElapsedMsInCurrentPanel();
        return qBound(0.0, double(at) / double(length), 1.0);
    };
    line->loop = [this] {
        int a = -1, b = -1;
        const qint64 length = filmLengthMs();
        if (!loopRegion(&a, &b) || length <= 0)
            return QPair<double, double>(-1.0, -1.0);
        return QPair<double, double>(double(offsetForPanel(a)) / length,
                                     double(offsetForPanel(b + 1)) / length);
    };
    line->seek = [this](double f) { seekToFilmMs(qRound64(f * filmLengthMs())); };
    m_compactProgress = line;
    layout->addWidget(line, 1);
    layout->addSpacing(14);
    // The speed, the header's menu; mute; the chevron.
    m_compactSpeed = new SpeedButton;
    m_compactSpeed->setObjectName(QStringLiteral("compactSpeed"));
    m_compactSpeed->setCursor(Qt::PointingHandCursor);
    m_compactSpeed->setFocusPolicy(Qt::NoFocus);
    m_compactSpeed->setToolTip(QStringLiteral("Playback Speed"));
    m_compactSpeed->setFixedSize(60, 28);
    m_compactSpeed->setPopupMode(QToolButton::InstantPopup);
    m_compactSpeed->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_compactSpeed->setStyleSheet(kSpeedDropdownSheet);
    m_compactSpeed->setText(QStringLiteral("1x"));
    layout->addWidget(m_compactSpeed, 0, Qt::AlignVCenter);
    m_compactMute = new QPushButton;
    m_compactMute->setObjectName(QStringLiteral("compactMute"));
    m_compactMute->setToolTip(QStringLiteral("Mute"));
    m_compactMute->setCursor(Qt::PointingHandCursor);
    m_compactMute->setFocusPolicy(Qt::NoFocus);
    m_compactMute->setFixedSize(28, 28);
    m_compactMute->setIconSize(QSize(16, 16));
    m_compactMute->setStyleSheet(kTransportSheet);
    connect(m_compactMute, &QPushButton::clicked, this, [this] {
        if (m_tracks.audioMuted()) {
            setAudioVolume(m_volumeBeforeMute > 0 ? m_volumeBeforeMute : 100);
        } else {
            m_volumeBeforeMute = m_tracks.audioVolume;
            setAudioVolume(0);
        }
        syncCompactBar();
    });
    layout->addWidget(m_compactMute, 0, Qt::AlignVCenter);
    auto *expand = new QPushButton;
    expand->setObjectName(QStringLiteral("compactExpand"));
    expand->setToolTip(QStringLiteral("Show Timeline"));
    expand->setCursor(Qt::PointingHandCursor);
    expand->setFocusPolicy(Qt::NoFocus);
    expand->setFixedSize(26, 26);
    expand->setIconSize(QSize(10, 9));
    expand->setIcon(SankoIcons::icon(QStringLiteral(":/icons/timeline/collapse_up.svg"), QSize(10, 9)));
    expand->setStyleSheet(kTransportSheet);
    connect(expand, &QPushButton::clicked, this, [this] { emit compactExpandRequested(); });
    layout->addWidget(expand, 0, Qt::AlignVCenter);
    bar->hide();
    return bar;
}

void AnimaticPage::setCompact(bool compact)
{
    if (m_compact == compact || !m_compactBar)
        return;
    m_compact = compact;
    if (m_compactSpeed && m_speedMenu && !m_compactSpeed->menu())
        m_compactSpeed->setMenu(m_speedMenu); // one menu, two buttons
    if (m_header)
        m_header->setVisible(!compact);
    if (m_body)
        m_body->setVisible(!compact && !m_collapsed);
    m_compactBar->setVisible(compact);
    // The picture fitted inside the viewport the preview now is, black around it.
    if (m_display)
        m_display->setFitShare(compact ? kStagePictureShare : 1.0);
    if (compact)
        syncCompactBar();
    emit compactChanged(compact);
}

// The bar's parts from the page's state: the play icon, the timecode and
// the total, the speed, the mute icon, the line.
void AnimaticPage::syncCompactBar()
{
    if (!m_compactBar || !m_compact)
        return;
    if (m_compactPlay)
        m_compactPlay->setIcon(SankoIcons::icon(
            m_playing ? QStringLiteral(":/icons/timeline/tr_pause.svg")
                      : QStringLiteral(":/icons/timeline/tr_play.svg"),
            QSize(11, 13)));
    if (m_compactTimecode && m_timecodeLabel)
        m_compactTimecode->setText(m_timecodeLabel->text());
    if (m_compactTotal)
        m_compactTotal->setText(QStringLiteral("/ ") + m_totalTime);
    if (m_compactSpeed)
        m_compactSpeed->setText(m_playbackSpeed < 0.99f ? QStringLiteral("0.5x")
                                : m_playbackSpeed > 1.01f ? QStringLiteral("2x")
                                                          : QStringLiteral("1x"));
    if (m_compactMute)
        m_compactMute->setIcon(SankoIcons::icon(
            m_tracks.audioMuted() ? QStringLiteral(":/icons/timeline/speaker_muted.svg")
                                  : QStringLiteral(":/icons/timeline/track_speaker.svg"),
            QSize(16, 16)));
    if (m_compactProgress)
        m_compactProgress->update();
}

qint64 AnimaticPage::filmLengthMs() const
{
    return offsetForPanel(int(m_items.size()));
}

// A seek to a time on the film. Playing, the film keeps running from there
// (the panel clock re-armed, the sound sought); paused, the frame-accurate
// scrub's path (onScrubbedTo).
void AnimaticPage::seekToFilmMs(qint64 ms)
{
    if (m_items.isEmpty())
        return;
    const qint64 length = filmLengthMs();
    ms = qBound<qint64>(0, ms, qMax<qint64>(0, length - 1));
    int index = 0;
    while (index + 1 < m_items.size() && offsetForPanel(index + 1) <= ms)
        ++index;
    const int elapsed = int(ms - offsetForPanel(index));
    const int fps = m_timeline ? qMax(1, m_timeline->fps()) : 24;
    if (!m_playing) {
        onScrubbedTo(index, shotcam::frameInPanelFromMs(elapsed, fps));
        return;
    }
    m_current = index;
    m_elapsedMsInCurrentPanel = elapsed;
    if (m_timeline)
        m_timeline->setCurrentPanel(index);
    updateTimecodeLabel();
    showPreviewFrame();
    if (!m_waitingForAudio)
        scheduleTick();
    if (hasAudio()) {
        seekAudio(ms);
        if (m_player->playbackState() != QMediaPlayer::PlayingState
            && (m_player->duration() <= 0 || ms < m_player->duration()))
            m_player->play();
    }
    updatePreviewCamera();
    if (m_timeline)
        m_timeline->updatePlayhead();
}

QRect AnimaticPage::compactProgressRectForTest() const
{
    if (!m_compactProgress || !m_compact)
        return QRect();
    return QRect(m_compactProgress->mapTo(this, QPoint(0, 0)), m_compactProgress->size());
}

int AnimaticPage::minimumExpandedHeight() const
{
    return kHeaderHeight
        + (m_timeline ? m_timeline->minimumSizeHint().height() : 0);
}

int AnimaticPage::defaultExpandedHeight() const
{
    return kHeaderHeight + (m_timeline ? m_timeline->sizeHint().height() : 0);
}

// --- Timing strip ---------------------------------------------------------

QWidget *AnimaticPage::createTimingStrip()
{
    QWidget *wrap = new QWidget;
    m_body = wrap;
    wrap->setAttribute(Qt::WA_StyledBackground, true);
    wrap->setStyleSheet(QStringLiteral(
        "background-color: #0d0d0d; border-top: 1px solid #1f1f1f;"));
    QVBoxLayout *wrapLayout = new QVBoxLayout(wrap);
    wrapLayout->setContentsMargins(0, 0, 0, 0);
    wrapLayout->setSpacing(0);

    // Professional NLE timeline (zoom toolbar + multi-track canvas). The
    // transport, loop and speed controls live in the header row above it
    // (createHeader), which stays when this body is collapsed away.
    m_timeline = new AnimaticTimeline;
    m_timeline->setHost(this);
    // The timeline REQUESTS; the workspace decides and pushes state back
    // (setSelectedPanel / refreshStructure / refreshTiming). Nothing below
    // changes a panel, a selection or an order by itself.
    connect(m_timeline, &AnimaticTimeline::panelSeekRequested,
            this, &AnimaticPage::panelSelectRequested);
    connect(m_timeline, &AnimaticTimeline::playheadScrubbed,
            this, &AnimaticPage::onScrubbed);
    connect(m_timeline, &AnimaticTimeline::playheadScrubbedTo,
            this, &AnimaticPage::onScrubbedTo);
    connect(m_timeline, &AnimaticTimeline::playheadDragStarted, this, &AnimaticPage::scrubDragStarted);
    connect(m_timeline, &AnimaticTimeline::playheadDragEnded, this, &AnimaticPage::scrubDragEnded);
    connect(m_timeline, &AnimaticTimeline::durationChanged,
            this, &AnimaticPage::onDurationChanged);
    connect(m_timeline, &AnimaticTimeline::rollRequested,
            this, &AnimaticPage::panelRollRequested);
    connect(m_timeline, &AnimaticTimeline::panelMoveRequested,
            this, &AnimaticPage::panelMoveRequested);
    connect(m_timeline, &AnimaticTimeline::clipContextMenuRequested,
            this, &AnimaticPage::clipContextMenuRequested);
    connect(m_timeline, &AnimaticTimeline::audioContextMenuRequested,
            this, &AnimaticPage::showAudioMenu);
    // The CAMERA row (Phase 1C): every key edit is the workspace's.
    connect(m_timeline, &AnimaticTimeline::cameraKeyActivated,
            this, &AnimaticPage::cameraKeyActivated);
    connect(m_timeline, &AnimaticTimeline::cameraKeyMoveRequested,
            this, &AnimaticPage::cameraKeyMoveRequested);
    connect(m_timeline, &AnimaticTimeline::cameraKeyContextMenuRequested,
            this, &AnimaticPage::cameraKeyContextMenuRequested);
    connect(m_timeline, &AnimaticTimeline::cameraRowContextMenuRequested,
            this, &AnimaticPage::cameraRowContextMenuRequested);
    connect(m_timeline, &AnimaticTimeline::cameraEaseMarkClicked,
            this, &AnimaticPage::cameraEaseMarkClicked);
    // The LAYER row (batch I-1): every key edit is the workspace's too.
    connect(m_timeline, &AnimaticTimeline::layerKeyActivated, this, &AnimaticPage::layerKeyActivated);
    connect(m_timeline, &AnimaticTimeline::layerKeyMoveRequested, this, &AnimaticPage::layerKeyMoveRequested);
    connect(m_timeline, &AnimaticTimeline::layerKeyContextMenuRequested, this,
            &AnimaticPage::layerKeyContextMenuRequested);
    connect(m_timeline, &AnimaticTimeline::layerEaseMarkClicked, this, &AnimaticPage::layerEaseMarkClicked);
    connect(m_timeline, &AnimaticTimeline::layerRowPressed, this, &AnimaticPage::layerRowPressed);
    connect(m_timeline, &AnimaticTimeline::layerRowContextMenuRequested, this,
            &AnimaticPage::layerRowContextMenuRequested);
    // The drawings lane (batch I-2).
    connect(m_timeline, &AnimaticTimeline::newDrawingRequested, this, &AnimaticPage::newDrawingRequested);
    connect(m_timeline, &AnimaticTimeline::rowsMinimumChanged, this, &AnimaticPage::rowsMinimumChanged);
    connect(m_timeline, &AnimaticTimeline::drawingBlockPressed, this, &AnimaticPage::drawingBlockPressed);
    connect(m_timeline, &AnimaticTimeline::cycleHandleMoveRequested, this, &AnimaticPage::cycleHandleMoveRequested);
    connect(m_timeline, &AnimaticTimeline::drawingCutMoveRequested, this,
            &AnimaticPage::drawingCutMoveRequested);
    connect(m_timeline, &AnimaticTimeline::drawingsLaneContextMenuRequested, this,
            &AnimaticPage::drawingsLaneContextMenuRequested);
    connect(m_timeline, &AnimaticTimeline::artExitChipClicked,
            this, &AnimaticPage::artExitChipClicked);
    connect(m_timeline, &AnimaticTimeline::cameraAnimateToggled,
            this, &AnimaticPage::cameraAnimateToggled);
    connect(m_timeline, &AnimaticTimeline::sceneContextMenuRequested,
            this, &AnimaticPage::sceneContextMenuRequested);
    connect(m_timeline, &AnimaticTimeline::sceneLengthLockToggleRequested,
            this, &AnimaticPage::sceneLengthLockToggleRequested);
    wrapLayout->addWidget(m_timeline, 1);

    return wrap;
}

// --- Loop region ----------------------------------------------------------

bool AnimaticPage::loopActive() const
{
    const int n = m_items.size();
    return m_loopStartIndex >= 0 && m_loopEndIndex >= 0
        && m_loopStartIndex < n && m_loopEndIndex < n
        && m_loopStartIndex <= m_loopEndIndex;
}

void AnimaticPage::validateLoop()
{
    const int n = m_items.size();
    if (n == 0) {
        m_loopStartIndex = -1;
        m_loopEndIndex = -1;
        return;
    }
    if (m_loopStartIndex >= 0)
        m_loopStartIndex = qBound(0, m_loopStartIndex, n - 1);
    if (m_loopEndIndex >= 0)
        m_loopEndIndex = qBound(0, m_loopEndIndex, n - 1);
    if (m_loopStartIndex >= 0 && m_loopEndIndex >= 0
        && m_loopStartIndex > m_loopEndIndex) {
        const int t = m_loopStartIndex; // swap so start precedes end
        m_loopStartIndex = m_loopEndIndex;
        m_loopEndIndex = t;
    }
}

void AnimaticPage::setLoopStart()
{
    if (m_current < 0 || m_items.isEmpty())
        return;
    m_loopStartIndex = m_current;
    validateLoop();
    updateLoopUi();
    if (m_timeline)
        m_timeline->setLoopRegion(m_loopStartIndex, m_loopEndIndex);
    if (m_loopEndIndex < 0)
        sayNote(QString::fromLatin1(kLoopHint));
}

void AnimaticPage::setLoopEnd()
{
    if (m_current < 0 || m_items.isEmpty())
        return;
    m_loopEndIndex = m_current;
    validateLoop();
    updateLoopUi();
    if (m_timeline)
        m_timeline->setLoopRegion(m_loopStartIndex, m_loopEndIndex);
    if (m_loopStartIndex < 0)
        sayNote(QString::fromLatin1(kLoopHint));
}

void AnimaticPage::clearLoop()
{
    m_loopStartIndex = -1;
    m_loopEndIndex = -1;
    updateLoopUi();
    if (m_timeline)
        m_timeline->setLoopRegion(m_loopStartIndex, m_loopEndIndex);
}

void AnimaticPage::updateLoopUi()
{
    if (m_clearLoopButton)
        m_clearLoopButton->setVisible(loopActive());
    // One point set: the hint is the status bar's note, said where the point is set (setLoopStart /
    // setLoopEnd). Until the UI tidy-up round it was also that button's tooltip; a tooltip is the
    // button's name now, in every state (the sankotv-ui skill, section 4).
    layoutHeader(); // the loop group's width changed
}

// --- Header row -------------------------------------------------------------

// ONE row, and the only part of the section that survives a collapse: the
// fold button, the transport, the timecode and total, then loop, speed and
// volume. Collapsed, the workspace keeps exactly this - so playback is one
// click away with the timeline folded and the canvas at its tallest.
// THE HEADER ROW, as the redesign draws it at 1920 px (every x is the
// design's): collapse at 12; Fit 61, - 108, the slider 149..309, + 323 (the
// timeline's own controls, in its container); the transport pill 846..1074
// (centred on the window, placed by layoutHeader); timecode 1127, separator
// 1258, total 1287; then the speed buttons, the audio label and volume
// (hidden until a track exists); the loop buttons 1655..1735; Frames 1764,
// Seconds 1810, Snap 1856; right margin 32. The groups to the right of the
// pill are right-aligned, the groups to its left are left-aligned, and the
// stretch between them is what the pill is centred over.
QWidget *AnimaticPage::createHeader()
{
    using namespace SankoTimelineTheme;
    auto *bar = new HeaderBar;
    m_header = bar;
    bar->setObjectName(QStringLiteral("animaticHeader"));
    bar->setAttribute(Qt::WA_StyledBackground, true);
    bar->setFixedHeight(kHeaderHeight);
    bar->setStyleSheet(QStringLiteral(
        "QWidget#animaticHeader { background-color: %1;"
        " border-bottom: 1px solid %2; }")
                           .arg(kHeaderBg.name(), kHairline.name()));
    bar->onResize = [this] { layoutHeader(); };

    QHBoxLayout *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(12, 0, 32, 0);
    layout->setSpacing(0);

    // --- Left group: collapse + the timeline's zoom controls ---------------
    m_leftGroup = new QWidget;
    m_leftGroup->setObjectName(QStringLiteral("animaticHeaderLeft"));
    // The page's background sheet cascades to plain children; with the
    // controls flat (Part D) a container would show as a dark box, so each
    // one is made transparent by name (the children keep their own sheets).
    auto transparent = [](QWidget *w) {
        w->setStyleSheet(QStringLiteral("QWidget#%1 { background: transparent; }").arg(w->objectName()));
    };
    transparent(m_leftGroup);
    QHBoxLayout *left = new QHBoxLayout(m_leftGroup);
    left->setContentsMargins(0, 0, 0, 0);
    left->setSpacing(0);

    m_collapseButton = new QPushButton;
    m_collapseButton->setObjectName(QStringLiteral("animaticCollapse"));
    m_collapseButton->setCursor(Qt::PointingHandCursor);
    m_collapseButton->setFocusPolicy(Qt::NoFocus);
    m_collapseButton->setFixedSize(26, 26);
    m_collapseButton->setIconSize(QSize(10, 9));
    m_collapseButton->setIcon(SankoIcons::icon(
        QStringLiteral(":/icons/timeline/collapse_down.svg"), QSize(10, 9)));
    m_collapseButton->setToolTip(QStringLiteral("Hide Timeline"));
    m_collapseButton->setStyleSheet(kCollapseSheet);
    connect(m_collapseButton, &QPushButton::clicked, this,
            [this] { setCollapsed(!m_collapsed); });
    left->addWidget(m_collapseButton);
    left->addSpacing(20); // the design of 2026-10-23: Fit at x 58
    if (m_timeline && m_timeline->zoomControls())
        left->addWidget(m_timeline->zoomControls());
    layout->addWidget(m_leftGroup, 0, Qt::AlignVCenter);

    layout->addStretch(1);

    // --- Right group: audio .. view controls (the design of 2026-10-23
    // moved the timecode and the total into the centre cluster, below) ----
    m_rightGroup = new QWidget;
    m_rightGroup->setObjectName(QStringLiteral("animaticHeaderRight"));
    transparent(m_rightGroup);
    QHBoxLayout *right = new QHBoxLayout(m_rightGroup);
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(0);

    // --- The audio warning (Part D, 2026-10-23; the user's rule, drawn as
    // Figma proposal frame 425:390): a 16 px warning glyph on a flat 28 x 28
    // hit area, shown ONLY while the track is missing, cannot be played or
    // there is no audio output device, with the message as its tooltip; 20
    // px before the loop group. The header's audio name and volume slider
    // are gone: the audio bar names the track, the Audio track's speaker
    // opens the volume.
    m_warningGroup = new QWidget;
    m_warningGroup->setObjectName(QStringLiteral("animaticAudioWarningGroup"));
    transparent(m_warningGroup);
    QHBoxLayout *warnLayout = new QHBoxLayout(m_warningGroup);
    warnLayout->setContentsMargins(0, 0, 20, 0);
    warnLayout->setSpacing(0);
    m_audioWarning = new QToolButton;
    m_audioWarning->setObjectName(QStringLiteral("animaticAudioWarning"));
    m_audioWarning->setFixedSize(28, 28);
    m_audioWarning->setIconSize(QSize(16, 16));
    m_audioWarning->setIcon(SankoIcons::icon(QStringLiteral(":/icons/timeline/audio_warning.svg"), QSize(16, 16)));
    m_audioWarning->setAutoRaise(true);
    m_audioWarning->setFocusPolicy(Qt::NoFocus);
    m_audioWarning->setCursor(Qt::ArrowCursor);
    m_audioWarning->setStyleSheet(kWarningButtonSheet);
    warnLayout->addWidget(m_audioWarning);
    m_warningGroup->setVisible(false);
    right->addWidget(m_warningGroup, 0, Qt::AlignVCenter);

    // --- Loop: icon buttons, the clear button when a loop is set. While one
    // point is set, the hint is a note at the pointer and that button's
    // tooltip (BEFORE SELLING 13: a header label widened the window by
    // about 170 px) --------------------------------------------------------------
    m_loopGroup = new QWidget;
    m_loopGroup->setObjectName(QStringLiteral("animaticLoop"));
    transparent(m_loopGroup);
    QHBoxLayout *loopLayout = new QHBoxLayout(m_loopGroup);
    loopLayout->setContentsMargins(0, 0, 0, 0); // right-anchored; the 105 px gap was to the total, now in the cluster
    loopLayout->setSpacing(6);

    const struct { const char *file; const char *tip; const char *name; void (AnimaticPage::*slot)(); } loops[] = {
        {"loop_start", "Loop Start", "animaticLoopStart", &AnimaticPage::setLoopStart},
        {"loop_end", "Loop End", "animaticLoopEnd", &AnimaticPage::setLoopEnd},
    };
    for (const auto &l : loops) {
        QPushButton *b = new QPushButton;
        (l.slot == &AnimaticPage::setLoopStart ? m_loopStartButton : m_loopEndButton) = b;
        b->setObjectName(QLatin1String(l.name));
        b->setCursor(Qt::PointingHandCursor);
        b->setToolTip(QLatin1String(l.tip));
        b->setFixedSize(36, 32);
        b->setIconSize(QSize(15, 14));
        b->setIcon(SankoIcons::icon(
            QStringLiteral(":/icons/timeline/%1.svg").arg(QLatin1String(l.file)), QSize(15, 14)));
        b->setStyleSheet(kLoopButtonSheet);
        connect(b, &QPushButton::clicked, this, l.slot);
        loopLayout->addWidget(b);
    }
    m_clearLoopButton = new QPushButton(QString::fromUtf8("\xE2\x9C\x95"));
    m_clearLoopButton->setObjectName(QStringLiteral("animaticLoopClear"));
    m_clearLoopButton->setCursor(Qt::PointingHandCursor);
    m_clearLoopButton->setToolTip(QStringLiteral("Clear Loop"));
    m_clearLoopButton->setFixedSize(36, 32);
    m_clearLoopButton->setStyleSheet(QStringLiteral(
        "QPushButton { background: #292b35; color: #cccccc; border: 1px solid #2a2a2a;"
        " border-radius: 6px; font-size: 13px; }"
        "QPushButton:hover { color: #e06c6c; border-color: #e06c6c; }"));
    m_clearLoopButton->setVisible(false);
    connect(m_clearLoopButton, &QPushButton::clicked, this, &AnimaticPage::clearLoop);
    loopLayout->addWidget(m_clearLoopButton);
    right->addWidget(m_loopGroup, 0, Qt::AlignVCenter);

    // --- Frames / Seconds / Snap: the timeline's view controls ------------------
    m_viewGap = new QSpacerItem(31, 0, QSizePolicy::Fixed, QSizePolicy::Minimum);
    right->addItem(m_viewGap); // the design: loop end at 1733, Frames at 1764 (16 compact)
    if (m_timeline && m_timeline->viewControls())
        right->addWidget(m_timeline->viewControls(), 0, Qt::AlignVCenter);
    layout->addWidget(m_rightGroup, 0, Qt::AlignVCenter);

    // --- The centre cluster (the design of 2026-10-23): the timecode, a
    // separator, the transport pill, a second separator, the total and the
    // speed dropdown, one widget placed by layoutHeader so the PILL is
    // centred on the window. Gaps from the design: timecode box 132, 6,
    // separator, 68, pill 228, 68, separator, 34, total, 28, speed 60.
    m_centreGroup = new QWidget(bar);
    m_centreGroup->setObjectName(QStringLiteral("animaticCentre"));
    transparent(m_centreGroup);
    m_centreGroup->setFixedHeight(kHeaderHeight);
    QHBoxLayout *centre = new QHBoxLayout(m_centreGroup);
    centre->setContentsMargins(0, 0, 0, 0);
    centre->setSpacing(0);

    m_timecodeLabel = new QLabel(QStringLiteral("00:00:00:00"));
    m_timecodeLabel->setObjectName(QStringLiteral("animaticTimecode"));
    m_timecodeLabel->setFixedSize(132, kHeaderHeight);
    m_timecodeLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_timecodeLabel->setStyleSheet(
        QStringLiteral("color: %1; font-family: 'Courier New'; font-size: 16px;"
                       " font-weight: bold; background: transparent;")
            .arg(kTimecode.name()));
    centre->addWidget(m_timecodeLabel);
    centre->addSpacing(6);

    auto separator = [&](const QString &name) {
        QWidget *s = new QWidget;
        s->setObjectName(name);
        s->setFixedSize(1, 22);
        s->setAttribute(Qt::WA_StyledBackground, true);
        s->setStyleSheet(QStringLiteral("background-color: %1;").arg(kTimecodeSeparator.name()));
        centre->addWidget(s, 0, Qt::AlignVCenter);
        return s;
    };
    m_timecodeSeparator = separator(QStringLiteral("animaticTimecodeSeparator"));
    // The design's gaps, adjustable for the compact header (applyHeaderSpacing).
    auto gap = [&](int w) {
        auto *s = new QSpacerItem(w, 0, QSizePolicy::Fixed, QSizePolicy::Minimum);
        centre->addItem(s);
        return s;
    };
    m_pillGapBefore = gap(68);

    // --- The transport pill: five buttons, inside the cluster ----------------
    m_transportPill = new QWidget(m_centreGroup);
    m_transportPill->setObjectName(QStringLiteral("animaticTransport"));
    transparent(m_transportPill);
    m_transportPill->setFixedSize(228, 32);
    QHBoxLayout *pill = new QHBoxLayout(m_transportPill);
    pill->setContentsMargins(0, 2, 0, 2);
    pill->setSpacing(7);
    QPushButton *first = transportButton(QStringLiteral("tr_first"), QSize(13, 13),
                                         QStringLiteral("First panel"),
                                         QStringLiteral("animaticFirst"));
    connect(first, &QPushButton::clicked, this, &AnimaticPage::goFirst);
    pill->addWidget(first);
    QPushButton *prev = transportButton(QStringLiteral("tr_prev"), QSize(10, 13),
                                        QStringLiteral("Previous panel"),
                                        QStringLiteral("animaticPrev"));
    connect(prev, &QPushButton::clicked, this, &AnimaticPage::goPrev);
    pill->addWidget(prev);
    m_playButton = transportButton(QStringLiteral("tr_play"), QSize(11, 13),
                                   QStringLiteral("Play / Pause"),
                                   QStringLiteral("animaticPlay"));
    m_playButton->setStyleSheet(kPlaySheet);
    connect(m_playButton, &QPushButton::clicked, this, &AnimaticPage::togglePlay);
    pill->addWidget(m_playButton);
    QPushButton *next = transportButton(QStringLiteral("tr_next"), QSize(10, 13),
                                        QStringLiteral("Next panel"),
                                        QStringLiteral("animaticNext"));
    connect(next, &QPushButton::clicked, this, &AnimaticPage::goNext);
    pill->addWidget(next);
    QPushButton *last = transportButton(QStringLiteral("tr_last"), QSize(13, 13),
                                        QStringLiteral("Last panel"),
                                        QStringLiteral("animaticLast"));
    connect(last, &QPushButton::clicked, this, &AnimaticPage::goLast);
    pill->addWidget(last);
    centre->addWidget(m_transportPill, 0, Qt::AlignVCenter);
    m_pillGapAfter = gap(68);
    m_totalSeparator = separator(QStringLiteral("animaticTotalSeparator"));
    m_totalGap = gap(34);

    m_totalLabel = new QLabel(QStringLiteral("Total: 00:00:00:00"));
    m_totalLabel->setObjectName(QStringLiteral("animaticTotal"));
    m_totalLabel->setFixedHeight(kHeaderHeight);
    m_totalLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_totalLabel->setStyleSheet(
        QStringLiteral("color: %1; font-size: 13px; background: transparent;")
            .arg(kTotal.name()));
    centre->addWidget(m_totalLabel);
    m_speedGap = gap(28);

    // --- Speed: one dropdown (the user's choice, 2026-10-23; Figma frame
    // 417:390), 60 x 28 at y 6, the current speed shown, a menu of the same
    // three speeds; the behaviour is setPlaybackSpeed's, unchanged ------------
    m_speedButton = new SpeedButton;
    m_speedButton->setObjectName(QStringLiteral("animaticSpeed"));
    m_speedButton->setCursor(Qt::PointingHandCursor);
    m_speedButton->setFocusPolicy(Qt::NoFocus);
    m_speedButton->setToolTip(QStringLiteral("Playback Speed"));
    m_speedButton->setFixedSize(60, 28);
    m_speedButton->setPopupMode(QToolButton::InstantPopup);
    m_speedButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_speedButton->setStyleSheet(kSpeedDropdownSheet);
    m_speedMenu = new QMenu(m_speedButton);
    m_speedMenu->setObjectName(QStringLiteral("animaticSpeedMenu"));
    m_speedMenu->setStyleSheet(kSpeedMenuSheet);
    auto *speedGroup = new QActionGroup(m_speedMenu);
    speedGroup->setExclusive(true);
    const struct { const char *text; float speed; } speeds[] = {
        {"0.5x", 0.5f}, {"1x", 1.0f}, {"2x", 2.0f}};
    for (int i = 0; i < 3; ++i) {
        QAction *a = m_speedMenu->addAction(QLatin1String(speeds[i].text));
        a->setCheckable(true);
        a->setObjectName(QStringLiteral("animaticSpeed%1").arg(QLatin1String(speeds[i].text)));
        speedGroup->addAction(a);
        const float speed = speeds[i].speed;
        connect(a, &QAction::triggered, this, [this, speed] { setPlaybackSpeed(speed); });
        m_speedActions[i] = a;
    }
    m_speedButton->setMenu(m_speedMenu);
    centre->addWidget(m_speedButton, 0, Qt::AlignVCenter);
    updateSpeedControl(); // 1x checked by default

    return bar;
}

// THE GIVE-WAY RULE (the user's, 2026-10-18) and the pill's place. The
// header's layout holds the left and right groups with a stretch between
// them; the centre cluster (timecode | pill | total | speed, since the
// design of 2026-10-23) is not in the layout: it is placed so the pill is
// centred on the window, and pushed inward only when a group would
// otherwise come within 16 px of the cluster. Nothing gives way (Part D
// took the slider and the audio name out of the header): the header's
// minimum width stops the window, so nothing overlaps and no button is
// cut off.
void AnimaticPage::layoutHeader()
{
    if (!m_header || !m_leftGroup || !m_rightGroup || !m_transportPill)
        return;
    constexpr int kPillW = 228, kPillGap = 16;
    const int available = m_header->width();

    // A changed size is seen by the widget's own layout item at once, but
    // the CONTAINER's item in the layout above keeps its cached size hint
    // (QWidgetItemV2) until the container itself reports a geometry
    // change. So every container on the path is told (updateGeometry) and
    // its layout invalidated, bottom up, before the row's layout is
    // activated and measured. (Measured 2026-10-18.)
    auto refresh = [&] {
        for (QWidget *w : {m_warningGroup, m_centreGroup, m_loopGroup,
                           m_timeline ? m_timeline->zoomControls() : nullptr,
                           m_timeline ? m_timeline->viewControls() : nullptr,
                           m_leftGroup, m_rightGroup}) {
            if (!w)
                continue;
            if (w->layout())
                w->layout()->invalidate();
            w->updateGeometry();
        }
        m_header->layout()->invalidate();
        m_header->layout()->activate();
    };
    refresh();

    // THE FLOOR (Part D, 2026-10-23): nothing gives way any more - the zoom
    // slider and the audio name are gone from the header - so the floor is
    // every group at its size, the cluster, and the 16 px it keeps from
    // each group. The window's minimum width follows it (MainWindow).
    // COMPACT (BEFORE SELLING 13, 2026-10-31): below the floor at the
    // design's full spacing the gaps shrink and the total drops its word;
    // the header's minimum is the COMPACT floor, so a 1366 px laptop fits
    // with every dock open. The two floors differ by exactly the gaps'
    // difference and the width of "Total: ", so one measurement gives both.
    auto floorNow = [&] {
        const QMargins m = m_header->layout()->contentsMargins();
        return m.left() + m_leftGroup->minimumSizeHint().width() + kPillGap
            + m_centreGroup->sizeHint().width() + kPillGap
            + m_rightGroup->minimumSizeHint().width() + m.right();
    };
    const QFontMetrics fm(m_totalLabel->font());
    const int wordWidth = fm.horizontalAdvance(QStringLiteral("Total: ") + m_totalTime)
        - fm.horizontalAdvance(m_totalTime);
    constexpr int kGapSaving = (68 - 24) * 2 + (34 - 16) + (28 - 12) + (31 - 16) + (32 - 16);
    const int measured = floorNow();
    const int fullFloor = m_headerCompact ? measured + kGapSaving + wordWidth : measured;
    int compactFloor = fullFloor - kGapSaving - wordWidth;
    m_headerFullFloor = fullFloor;
    const bool compact = available < fullFloor;
    if (compact != m_headerCompact) {
        applyHeaderSpacing(compact);
        refresh();
    }
    if (m_headerCompact)
        compactFloor = floorNow(); // measured whenever it is the one in force
    if (m_header->minimumWidth() != compactFloor)
        m_header->setMinimumWidth(compactFloor);

    // The pill: centred on the window, kept out of both groups.
    // The centre cluster is placed so that the PILL is centred on the window;
    // the cluster is pushed inward only when it would come within 16 px of
    // a group. The pill sits `before` px into the cluster (timecode, 6,
    // separator, 68) and `after` px of cluster follow it (68, separator,
    // 34, total, 28, speed).
    const int leftRight = m_leftGroup->geometry().right() + 1;
    const int rightLeft = m_rightGroup->geometry().left();
    m_centreGroup->layout()->activate();
    const int clusterW = m_centreGroup->sizeHint().width();
    m_centreGroup->resize(clusterW, kHeaderHeight);
    // The pill's offset in the cluster, from the layout's own item sizes,
    // not the pill's geometry: a hidden header has not laid its children
    // out, and after a spacing switch that geometry was the old spacing's
    // (measured: 177 for 207 - (aw) THE TRANSPORT PILL, BEFORE SELLING 13).
    int before = 0;
    if (QLayout *cl = m_centreGroup->layout()) {
        const QMargins cm = cl->contentsMargins();
        before = cm.left();
        for (int i = 0; i < cl->count(); ++i) {
            QLayoutItem *item = cl->itemAt(i);
            if (item->widget() == m_transportPill)
                break;
            before += item->sizeHint().width() + cl->spacing();
        }
    }
    const int after = clusterW - before - kPillW;
    int x = (available - kPillW) / 2;
    x = qMin(x, rightLeft - kPillGap - kPillW - after);
    x = qMax(x, leftRight + kPillGap + before);
    m_centreGroup->move(x - before, 0);
    m_centreGroup->raise();
}

int AnimaticPage::headerMinimumWidthForTest() const
{
    return m_header ? m_header->minimumWidth() : 0;
}

int AnimaticPage::headerRightMarginForTest() const
{
    return m_header && m_header->layout() ? m_header->layout()->contentsMargins().right() : 0;
}

// The design's spacing, or the compact one (BEFORE SELLING 13): the gaps
// beside the pill 68 -> 24, before the total 34 -> 16, before the speed
// 28 -> 12, before the view controls 31 -> 16, the right margin 32 -> 16,
// and "Total:" keeps its word only at full spacing (the tooltip always has
// it). Nothing is hidden and nothing moves group.
void AnimaticPage::applyHeaderSpacing(bool compact)
{
    m_headerCompact = compact;
    const auto set = [](QSpacerItem *s, int w) {
        if (s)
            s->changeSize(w, 0, QSizePolicy::Fixed, QSizePolicy::Minimum);
    };
    set(m_pillGapBefore, compact ? 24 : 68);
    set(m_pillGapAfter, compact ? 24 : 68);
    set(m_totalGap, compact ? 16 : 34);
    set(m_speedGap, compact ? 12 : 28);
    set(m_viewGap, compact ? 16 : 31);
    if (m_header && m_header->layout())
        m_header->layout()->setContentsMargins(12, 0, compact ? 16 : 32, 0);
    if (m_totalLabel && !m_totalTime.isEmpty())
        m_totalLabel->setText(compact ? m_totalTime : QStringLiteral("Total: ") + m_totalTime);
}

// The note, in the workspace's note (batch I-1b; the status bar since round 1). With no
// workspace it is only recorded: nothing is said at the pointer over the timeline any more
// (the UI rules, section 5; the UI tidy-up round took out the dark note at the pointer).
void AnimaticPage::sayNote(const QString &message)
{
    m_lastNote = message;
    if (m_noteSink)
        m_noteSink(message, false); // a hint, not a refusal: grey
}

void AnimaticPage::setNoteSink(std::function<void(const QString &, bool)> sink)
{
    m_noteSink = sink;
    if (m_timeline)
        m_timeline->setNoteSink(std::move(sink));
}

QRect AnimaticPage::transportPillRectForTest() const
{
    // In the header's coordinates (the pill lives inside the centre cluster).
    return m_transportPill && m_header
        ? QRect(m_transportPill->mapTo(m_header, QPoint(0, 0)), m_transportPill->size())
        : QRect();
}




bool AnimaticPage::audioMutedForTest() const
{
    return m_audioOutput && m_audioOutput->isMuted();
}



// --- The tracks' lock / visibility / mute (Part B) ---------------------------

void AnimaticPage::setTracks(const TimelineTracks &tracks)
{
    m_tracks = tracks; // a load: silent
    applyTracks();
}

void AnimaticPage::setTrackLocked(TimelineTrack track, bool locked)
{
    if (m_tracks.locked(track) == locked)
        return;
    m_tracks.setLocked(track, locked);
    applyTracks();
    emit tracksChanged();
}

void AnimaticPage::setTrackVisible(TimelineTrack track, bool visible)
{
    if (m_tracks.visible(track) == visible)
        return;
    m_tracks.setVisible(track, visible);
    applyTracks();
    emit tracksChanged();
}


// Mute is the player's own flag (QAudioOutput::setMuted): the volume
// slider's value is kept, so unmuting plays at the volume it had.
void AnimaticPage::applyTracks()
{
    if (m_timeline)
        m_timeline->setTracks(m_tracks);
    updatePreviewCamera(); // the CAMERA eye reaches the preview at once
    if (m_audioOutput) {
        m_audioOutput->setVolume(audioGainForExport()); // the same gain the export uses
        m_audioOutput->setMuted(m_tracks.audioMuted());
    }
}

// THE VOLUME (Part D, the user's rules): 0..100 on a PERCEPTUAL scale - the
// slider's value goes through the power curve in audioGainForExport, so
// 50 % sounds half as loud - applied to the player at once (QAudioOutput
// takes a new volume mid-stream without a restart), 0 mutes. Not an undo
// command: tracksChanged marks the project unsaved. The AUDIO lock does
// not touch it.
void AnimaticPage::setAudioVolume(int percent)
{
    percent = qBound(0, percent, 100);
    if (m_tracks.audioVolume == percent)
        return;
    m_tracks.audioVolume = percent;
    applyTracks();
    syncCompactBar(); // its mute icon
    emit tracksChanged();
}

// THE VOLUME CURVE (the user's choice, 2026-10-23): a power curve,
// gain = (v / 100) ^ (5/3), so 50 % is -10 dB (about half as loud, after
// Stevens' loudness law), 25 % -20.1 dB, 75 % -4.2 dB; 0 % is silence and
// 100 % full volume. The ONE function the player and the export read.
// (Qt's LogarithmicVolumeScale was tried first and measured -16.4 dB at
// 50 %, far quieter than half loudness.)
double AnimaticPage::audioGainForExport() const
{
    const double v = qBound(0, m_tracks.audioVolume, 100) / 100.0;
    return v <= 0.0 ? 0.0 : std::pow(v, 5.0 / 3.0);
}

QString AnimaticPage::audioWarningForTest() const
{
    return audioWarningShownForTest() ? m_audioWarning->toolTip() : QString();
}

bool AnimaticPage::audioWarningShownForTest() const
{
    return m_warningGroup && m_audioWarning && !m_warningGroup->isHidden();
}

QString AnimaticPage::volumeToolTipForTest() const
{
    return m_timeline && m_timeline->volumePopupForTest()
        ? m_timeline->volumePopupForTest()->toolTip()
        : QString();
}

// --- Data / display -------------------------------------------------------

// m_items is a DERIVED index - one row per panel, in play order - over the
// workspace's own scenes. It holds Panel pointers, so it must be rebuilt
// whenever the panel lists change (refreshStructure) and emptied before the
// scenes are destroyed (loadScenes({})): a row left pointing at a panel
// whose undo command has since been dropped is a use-after-free the moment
// playback, the preview or an export reads it. When this was a separate
// screen the list was rebuilt on every visit and that could not happen.
void AnimaticPage::rebuildItems()
{
    m_items.clear();
    for (Scene *scene : std::as_const(m_scenes)) {
        for (int pi = 0; pi < scene->panels.size(); ++pi)
            m_items.append({scene, scene->panels.at(pi), scene->number, pi + 1});
    }
}

void AnimaticPage::loadScenes(const QVector<Scene *> &scenes)
{
    leavePreview(); // stops playback; drops the picture of a panel that may be going
    m_scenes = scenes;
    rebuildItems();

    // Loop is a session-only tool; reset it whenever the scene set changes.
    m_loopStartIndex = -1;
    m_loopEndIndex = -1;
    updateLoopUi();

    m_current = -1;
    m_selected = -1;
    m_elapsedMsInCurrentPanel = 0;
    if (m_timeline) {
        m_timeline->setScenes(m_scenes);
        m_timeline->setLoopRegion(m_loopStartIndex, m_loopEndIndex);
        m_timeline->setAudioLoaded(!m_audioPath.isEmpty(),
                                   m_player ? m_player->duration() : 0);
        m_timeline->setCurrentPanel(-1);
        m_timeline->setSelectedPanel(-1);
    }
    // The workspace selects a panel right after loading scenes into its
    // strip, and that selection arrives here through setSelectedPanel.
    updateTotalLabel();
    updateTimecodeLabel();
}

// The same scenes, a different set or order of panels: a panel was added,
// removed, duplicated, pasted or moved in the workspace.
void AnimaticPage::refreshStructure()
{
    // PLAYBACK MODE STAYS (round PM-b, the user's answer 4; until then the preview was left):
    // the film pauses, and once the list is read again the preview shows the panel under the
    // playhead - the workspace selects the panel the change landed on right after. A new
    // list is a new start: the next Play does not go on from a place counted in the old one.
    if (m_playing)
        pause();
    m_pausedIndex = -1;
    m_pausedMs = -1;
    m_runStartIndex = -1;
    m_atFilmEnd = false;
    rebuildItems();
    // Loop points are flat indices; after an insert or a removal they would
    // name different panels than the ones the user marked.
    m_loopStartIndex = -1;
    m_loopEndIndex = -1;
    updateLoopUi();
    const int last = int(m_items.size()) - 1;
    m_current = qMin(m_current, last);
    m_selected = qMin(m_selected, last);
    m_elapsedMsInCurrentPanel = 0;
    if (m_timeline) {
        m_timeline->setScenes(m_scenes);
        m_timeline->setLoopRegion(m_loopStartIndex, m_loopEndIndex);
        m_timeline->setCurrentPanel(m_current);
        m_timeline->setSelectedPanel(m_selected);
    }
    updateTotalLabel();
    updateTimecodeLabel();
    if (m_items.isEmpty())
        leavePreview(); // no panel left to show
    else
        showPreviewFrame(); // the picture of a panel that may be gone replaced (no-op unless it is up)
}

// A panel's duration changed (the workspace applied it, or undid it).
void AnimaticPage::refreshTiming()
{
    // The running tick was armed with the old duration; rather than guess
    // what "mid-panel" should mean after it changes, playback stops.
    if (m_playing)
        pause();
    if (m_timeline)
        m_timeline->setScenes(m_scenes); // reflow block widths from the new value
    updateTotalLabel();
    updateTimecodeLabel();
}

void AnimaticPage::refreshThumbnails()
{
    if (m_timeline)
        m_timeline->refreshThumbnails();
    // A depth change is live on the preview too (Phase 2B, Q3): its layered
    // path reads the panel itself.
    if (m_display && m_previewShown)
        m_display->update();
}

void AnimaticPage::setDrawnThrough(const std::function<void(const std::function<void()> &draw)> &through)
{
    if (m_timeline)
        m_timeline->setDrawnThrough(through);
}

void AnimaticPage::setDragShown(bool on)
{
    if (m_timeline)
        m_timeline->setKeepArtExits(on);
}

// THE WORKSPACE SELECTED A PANEL (in the strip, by a timeline click it
// granted, by a transport button, by an undo landing somewhere). State in,
// nothing out: this never emits a selection request, which is what keeps the
// two views from answering each other. Selecting moves the playhead to that
// panel - Play starts from what is on the canvas; in Playback Mode the preview
// shows it (round PM-b).
void AnimaticPage::setSelectedPanel(int flatIndex)
{
    if (flatIndex < 0 || flatIndex >= m_items.size())
        flatIndex = -1;
    m_selected = flatIndex;
    if (m_timeline)
        m_timeline->setSelectedPanel(flatIndex);
    if (flatIndex < 0)
        return;
    seekTo(flatIndex);
    // PLAYBACK MODE STAYS (round PM-b, the user's answer 4 of 2026-12-06: only Esc, or a tap or
    // click on the picture, leaves it): a panel selected with the film paused in it - a clip or
    // the scenes lane, the strip, an undo landing - is shown in the preview. Until then such a
    // selection went back to drawing, and round PM kept the play bar's own steps alone (hand
    // test GA-b4: a click on the scenes lane left it).
}

// First, Previous, Next, Last (the play bar's, the compact bar's, Up and Down): the panel
// asked for, through the workspace - which keeps Playback Mode while it is up.
void AnimaticPage::requestTransportStep(int flatIndex)
{
    emit panelSelectRequested(flatIndex);
}

// The playhead, and whatever shows it: the timeline, the timecode, and the
// preview if it is up. (This was showPanel(), which also pushed a full
// flatten into the old screen's display on every call.)
void AnimaticPage::movePlayheadTo(int index)
{
    if (index < 0 || index >= m_items.size())
        return;
    m_current = index;
    m_elapsedMsInCurrentPanel = 0; // playhead restarts at the new panel's left edge
    if (!m_playing) { // moved by hand, not by the film: the next Play is a new playback (round PM-b)
        m_pausedIndex = -1;
        m_pausedMs = -1;
        m_atFilmEnd = false;
    }
    if (m_timeline)
        m_timeline->setCurrentPanel(index);
    updateTimecodeLabel();
    showPreviewFrame(); // no-op unless the preview is showing
    if (!m_playing)
        emit playheadMoved();
}

// movePlayheadTo + what a jump needs: the running tick re-armed for the new
// panel and the audio moved to match (seek only, no auto-play).
void AnimaticPage::seekTo(int index)
{
    if (index < 0 || index >= m_items.size())
        return;
    movePlayheadTo(index);
    if (m_playing)
        scheduleTick();
    if (hasAudio()) {
        seekAudio(offsetForPanel(index));
        // Jumping back into a track the film had run past: sound again.
        if (m_playing && m_player->playbackState() != QMediaPlayer::PlayingState
            && (m_player->duration() <= 0 || offsetForPanel(index) < m_player->duration()))
            m_player->play();
    }
}

// The playhead is being dragged along the ruler, or the ruler was clicked.
void AnimaticPage::onScrubbed(int index)
{
    if (index < 0 || index >= m_items.size())
        return;
    if (m_playing)
        pause();
    // IN THE WORKSPACE (the Camera tool's rule since 2026-10-26; every tool's since batch
    // I-1b, the user's note 1 - the workspace sets it) a scrub moves the playhead ON THE
    // CANVAS: the panel under it is SELECTED (the workspace decides, as for a clip click)
    // and no preview opens, so the canvas shows that panel at the playhead's frame. Only
    // Play opens the preview. In Playback Mode it stays, and the preview shows the frame
    // scrubbed to (round PM-b, the user's answer 4; until then a paused one closed). A page
    // with no workspace (the camera family's) still previews the panel it scrubs to.
    if (m_scrubShowsCanvas) {
        if (index != m_selected)
            emit panelSelectRequested(index); // -> setSelectedPanel -> seekTo
        if (index != m_current)
            seekTo(index); // the workspace did not select it: look anyway
        return;
    }
    seekTo(index);
    enterPreview();
}

void AnimaticPage::setScrubShowsCanvas(bool on)
{
    m_scrubShowsCanvas = on;
}

// FRAME-ACCURATE SCRUB (Phase 1A): the timeline reports the frame inside
// the panel as the playhead is dragged, and the playhead STAYS on it - a
// camera move is seen frame by frame, and the panel is no longer the only
// place a scrub can land. The sound is not sought here: Play seeks it to
// where the film is (filmPositionMs) before it starts, as it always has.
void AnimaticPage::onScrubbedTo(int index, int frameInPanel)
{
    if (index < 0 || index >= m_items.size())
        return;
    if (m_playing)
        pause();
    // In the workspace a scrub inside the panel under the playhead selects that panel if the
    // film had played on past the selected one (batch I-1b: while you scrub you are in the
    // workspace). A paused preview stays up (round PM-b; until then it closed here too).
    if (index != m_current || (m_scrubShowsCanvas && index != m_selected))
        onScrubbed(index);
    const int fps = m_timeline ? qMax(1, m_timeline->fps()) : 24;
    const int frames = shotcam::panelFrames(*m_items.at(index).panel, fps);
    m_elapsedMsInCurrentPanel =
        shotcam::msForFrameInPanel(qBound(0, frameInPanel, frames - 1), fps);
    updateTimecodeLabel();
    if (m_timeline)
        m_timeline->updatePlayhead();
    updatePreviewCamera();
    emit playheadMoved();
}

void AnimaticPage::updateTimecodeLabel()
{
    if (!m_timecodeLabel)
        return;
    // THE PROJECT'S frame rate. This said 24 whatever the project was: the
    // hours, minutes and seconds came out right (it multiplied and divided
    // by the same 24), but the FRAMES field counted 0-23 in a 60 fps
    // project while the ruler beside it, which always used the project's
    // rate, counted 0-59.
    const int fps = m_timeline ? qMax(1, m_timeline->fps()) : 24;
    int frame = int(framesBefore(m_current));
    // (Round 4G, the 60 fps fault.) The playhead's and the camera's own reading, in whole numbers. Until 4G:
    //   frame += static_cast<int>(m_elapsedMsInCurrentPanel / (1000.0 / fps));
    frame += shotcam::frameInPanelFromMs(m_elapsedMsInCurrentPanel, fps);
    const int ff = frame % fps;
    const int totalSec = frame / fps;
    const int ss = totalSec % 60;
    const int mm = (totalSec / 60) % 60;
    const int hh = totalSec / 3600;
    m_timecodeLabel->setText(QStringLiteral("%1:%2:%3:%4")
                                 .arg(hh, 2, 10, QChar('0'))
                                 .arg(mm, 2, 10, QChar('0'))
                                 .arg(ss, 2, 10, QChar('0'))
                                 .arg(ff, 2, 10, QChar('0')));
    if (m_compact && m_compactTimecode) { // the compact bar follows (cheap: text and a repaint)
        m_compactTimecode->setText(m_timecodeLabel->text());
        if (m_compactProgress)
            m_compactProgress->update();
    }
}

void AnimaticPage::updateTotalLabel()
{
    // Every panel's frames at the project's rate (2026-11-06: they were
    // whole seconds).
    const qint64 total = framesBefore(int(m_items.size()));

    // Show the speed-adjusted duration as HH:MM:SS:FF in the project's rate
    // (the redesign's format, the user's decision 2026-10-18), with a suffix
    // when not at 1x.
    const int fps = m_timeline ? qMax(1, m_timeline->fps()) : 24;
    const int frames = qRound(total / static_cast<double>(m_playbackSpeed));
    const int ff = frames % fps, totalSec = frames / fps;
    QString text = QStringLiteral("%1:%2:%3:%4")
                       .arg(totalSec / 3600, 2, 10, QChar('0'))
                       .arg((totalSec / 60) % 60, 2, 10, QChar('0'))
                       .arg(totalSec % 60, 2, 10, QChar('0'))
                       .arg(ff, 2, 10, QChar('0'));
    if (m_playbackSpeed < 0.99f)
        text += QStringLiteral(" (0.5x)");
    else if (m_playbackSpeed > 1.01f)
        text += QStringLiteral(" (2x)");
    // The compact header shows the time alone; the word is always in the
    // tooltip (BEFORE SELLING 13) - the word alone since the UI tidy-up round (a tooltip is a name).
    m_totalTime = text;
    m_totalLabel->setText(m_headerCompact ? text : QStringLiteral("Total: ") + text);
    if (m_compactTotal)
        m_compactTotal->setText(QStringLiteral("/ ") + text);
    m_totalLabel->setToolTip(QStringLiteral("Total"));
}

QString AnimaticPage::formatTime(int seconds) const
{
    const int m = seconds / 60;
    const int s = seconds % 60;
    return QStringLiteral("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
}

// --- Playback -------------------------------------------------------------

void AnimaticPage::play()
{
    if (m_items.isEmpty())
        return;
    // THE SAME PLAYBACK GOING ON, OR A NEW ONE (round PM-b, the user's answer 4 of 2026-12-06).
    // A Play where a pause left the playhead goes on with that playback; anywhere else - the
    // playhead moved since (a scrub, a panel selected, a step) - it is a new one, starting here.
    // At the film's end (paused on its last frame in Playback Mode) it plays again from where
    // that playback started. Decided by where the playhead is, never by the clock.
    const bool samePlace = m_pausedIndex >= 0 && m_pausedIndex == m_current
        && m_pausedMs == m_elapsedMsInCurrentPanel;
    const bool fromRunStart = samePlace && m_atFilmEnd && m_runStartIndex >= 0
        && m_runStartIndex < m_items.size();
    m_atFilmEnd = false;
    m_pausedIndex = -1;
    m_pausedMs = -1;
    if (fromRunStart) {
        movePlayheadTo(m_runStartIndex); // its first frame...
        m_elapsedMsInCurrentPanel = m_runStartMs; // ...then the time into it that playback began at
        if (m_timeline)
            m_timeline->updatePlayhead();
        updateTimecodeLabel();
        updatePreviewCamera();
    }
    // THE FILM'S LAST FRAME (round GA-c, the user's answer 2 of 2026-12-07): a new playback that would start on the
    // film's last frame (after Esc there, say) would show that one frame and stop - it starts from the selected
    // panel's first frame instead (the first panel when none is selected). Decided by where the playhead is.
    const bool newPlayback = !samePlace || m_runStartIndex < 0;
    if (newPlayback && !fromRunStart && !loopActive() && m_current == m_items.size() - 1
        && playheadFrameInPanel() == shotcam::panelFrames(*m_items.at(m_current).panel, projectFps()) - 1)
        movePlayheadTo(m_selected >= 0 && m_selected < m_items.size() ? m_selected : 0);
    if (loopActive()) {
        movePlayheadTo(m_loopStartIndex); // loop playback always starts at the loop start
        if (hasAudio())
            seekAudio(offsetForPanel(m_loopStartIndex));
    } else if (m_current < 0) {
        movePlayheadTo(0);
    }
    if (!samePlace || m_runStartIndex < 0) {
        m_runStartIndex = m_current;
        m_runStartMs = m_elapsedMsInCurrentPanel;
    }
    m_playing = true;
    enterPreview(); // playback is watched over the canvas, not on it
    emit playingChanged(true);
    // NOT reset here: a Play after a pause continues the panel from where
    // it was paused (movePlayheadTo resets it for every fresh start).
    m_playButton->setIcon(SankoIcons::icon( // the pause bars
        QStringLiteral(":/icons/timeline/tr_pause.svg"), QSize(11, 13)));
    if (m_timeline)
        m_timeline->setPlaying(true);
    syncCompactBar();
    // Asked again at every Play, not only when Windows reports a change:
    // the cost of being wrong is a film that plays in silence with nothing
    // to say why.
    syncAudioOutput();
    if (!hasAudio()) {
        startFilmClock(-1); // nothing to wait for
        return;
    }
    // WHERE THE SOUND MUST START: where the film is. Checked here as well
    // as when it was asked, because a seek made before the file had loaded
    // was dropped - and because after a pause the two are compared once
    // more rather than trusted.
    const qint64 wanted = filmPositionMs();
    // A track shorter than the film, with the film past its end: there is
    // no sound here to start, and asking the player to play past its end
    // would start it from the beginning.
    if (m_player->duration() > 0 && wanted >= m_player->duration()) {
        startFilmClock(-1);
        return;
    }
    if (m_audioWantedMs >= 0 || qAbs(m_player->position() - wanted) > 200)
        seekAudio(wanted);
    m_panelSpeed = m_playbackSpeed;
    m_player->setPlaybackRate(m_panelSpeed); // the sound at the picture's speed
    // THE PICTURE WAITS FOR THE SOUND. The panel timers start when the
    // player's position first moves on from where it was asked to start
    // (onAudioPosition), or when the cap says start anyway.
    m_waitingForAudio = true;
    m_audioStartFromMs = wanted;
    m_audioStartCap->start(m_audioStartCapMsForTest > 0 ? m_audioStartCapMsForTest
                                                        : 1000);
    m_player->play();
}

// The player's position has moved. While the film is waiting for its
// sound, a position that has moved on from where the sound was asked to
// start IS the sound beginning: the picture starts from the player's own
// position, so the two begin together.
void AnimaticPage::onAudioPosition(qint64 ms)
{
    if (!m_waitingForAudio || !m_playing || m_audioNeverBeginsForTest)
        return;
    // Moved on from the start, and not a stale report from before a
    // pending seek took effect (the file's beginning while 12 s in was
    // wanted, say).
    if (ms > m_audioStartFromMs && ms - m_audioStartFromMs < 2000)
        startFilmClock(ms);
}

// The picture's clock begins. With the sound's position given, the panel's
// elapsed time is taken from it; otherwise the picture starts from where
// it was. Every panel start and every resume runs the clock from here.
void AnimaticPage::startFilmClock(qint64 audioMs)
{
    m_waitingForAudio = false;
    m_audioStartCap->stop();
    if (audioMs >= 0 && m_current >= 0 && m_current < m_items.size()) {
        const qint64 duration = itemMs(m_current);
        m_elapsedMsInCurrentPanel =
            int(qBound<qint64>(0, audioMs - offsetForPanel(m_current), duration - 1));
    }
    scheduleTick();
    if (m_playheadTimer)
        m_playheadTimer->start();
    scheduleCameraTick(); // at the next frame's own time (round 4G, P5; until then m_cameraTimer->start(), every 16 ms)
}

int AnimaticPage::liveElapsedMsInCurrentPanel() const
{
    if (m_playing && !m_waitingForAudio && m_panelClock.isValid())
        return m_panelBaseMs + qRound(m_panelClock.elapsed() * double(m_panelSpeed));
    return m_elapsedMsInCurrentPanel;
}

qint64 AnimaticPage::filmPositionMs() const
{
    if (m_current < 0 || m_current >= m_items.size())
        return 0;
    return offsetForPanel(m_current) + m_elapsedMsInCurrentPanel;
}

// A seek the player may not be able to take yet (it drops one made before
// the file has loaded): remembered, and applied when it loads.
void AnimaticPage::seekAudio(qint64 ms)
{
    if (!m_player)
        return;
    const QMediaPlayer::MediaStatus status = m_player->mediaStatus();
    const bool loaded = status == QMediaPlayer::LoadedMedia
        || status == QMediaPlayer::BufferedMedia || status == QMediaPlayer::EndOfMedia
        || status == QMediaPlayer::BufferingMedia;
    if (loaded) {
        m_audioWantedMs = -1;
        m_player->setPosition(ms);
    } else {
        m_audioWantedMs = ms;
    }
}

qreal AnimaticPage::audioRateForTest() const
{
    return m_player ? m_player->playbackRate() : 0.0;
}

void AnimaticPage::pause()
{
    m_playing = false;
    emit playingChanged(false);
    // The panel's clock FREEZES where it is; Play continues from here.
    if (m_waitingForAudio) {
        m_waitingForAudio = false; // the sound never began: nothing elapsed
        m_audioStartCap->stop();
    } else if (m_panelClock.isValid()) {
        onPlayheadTick();
    }
    if (m_timer)
        m_timer->stop();
    if (m_playheadTimer)
        m_playheadTimer->stop();
    if (m_cameraTimer)
        m_cameraTimer->stop();
    if (m_display)
        m_display->setWarm(false); // the copies made ahead go back to the budget's rule (round GA-d2)
    updatePreviewCamera(); // the frame it stopped on
    if (m_timeline)
        m_timeline->setPlaying(false);
    if (m_playButton)
        m_playButton->setIcon(SankoIcons::icon( // the play triangle
            QStringLiteral(":/icons/timeline/tr_play.svg"), QSize(11, 13)));
    syncCompactBar();
    if (hasAudio())
        m_player->pause();
    // Where this playback paused (round PM-b): a Play from here goes on with it.
    m_pausedIndex = m_current;
    m_pausedMs = m_elapsedMsInCurrentPanel;
    emit playheadMoved(); // the frame it stopped on
}

void AnimaticPage::togglePlay()
{
    if (m_playing)
        pause();
    else
        play();
}

void AnimaticPage::onPlayheadTick()
{
    // Read the panel's wall clock, scaled by the speed the panel was started
    // at (so the playhead still sweeps the full block in real time at 0.5x
    // / 2x). It used to ADD 50 ms per tick, and a late tick was time lost.
    if (m_panelClock.isValid())
        m_elapsedMsInCurrentPanel =
            m_panelBaseMs + qRound(m_panelClock.elapsed() * double(m_panelSpeed));
    if (m_timeline)
        m_timeline->updatePlayhead();
    updateTimecodeLabel();
}

void AnimaticPage::onDurationChanged(int sceneIndex, int panelIndex, int newFrames)
{
    if (sceneIndex < 0 || sceneIndex >= m_scenes.size())
        return;
    Scene *scene = m_scenes.at(sceneIndex);
    if (panelIndex < 0 || panelIndex >= scene->panels.size())
        return;
    // FRAMES at the project's rate (2026-11-06, batch 5): at least 1, no
    // maximum (it was whole seconds, 1 to 30).
    const int bounded = qMax(1, newFrames);
    if (shotcam::panelFrames(*scene->panels.at(panelIndex), projectFps()) == bounded) {
        // A drag that ended where it began: nothing to change, nothing to
        // undo - but the clip is still drawn at its dragged width.
        if (m_timeline)
            m_timeline->setScenes(m_scenes);
        return;
    }
    // NOT applied here. A duration used to be written straight to the panel
    // with a documentChanged, which made it the one timeline edit Ctrl+Z
    // could not take back - and, with drawing on the same screen, made
    // Ctrl+Z after a timing drag undo the artist's last STROKE instead. The
    // workspace owns the undo history, so it applies this as a command and
    // calls refreshTiming() when the value lands (and again on undo/redo).
    emit durationChangeRequested(sceneIndex, panelIndex, bounded);
}

void AnimaticPage::setPlaybackSpeed(float speed)
{
    m_playbackSpeed = speed;
    updateSpeedControl();
    updateTotalLabel();
    // Intentionally do NOT re-arm the timer: a speed change takes effect on the
    // next panel (mid-playback) or when Play resumes (while paused).
}

void AnimaticPage::updateSpeedControl()
{
    const int which = m_playbackSpeed < 0.99f ? 0 : m_playbackSpeed > 1.01f ? 2 : 1;
    for (int i = 0; i < 3; ++i)
        if (m_speedActions[i])
            m_speedActions[i]->setChecked(i == which);
    if (m_speedButton && m_speedActions[which])
        m_speedButton->setText(m_speedActions[which]->text());
    syncCompactBar();
}

void AnimaticPage::scheduleTick()
{
    if (m_current < 0 || m_current >= m_items.size())
        return;
    // The REMAINDER of the panel, at the speed in force now - which is the
    // whole panel for a fresh start (movePlayheadTo zeroes the elapsed
    // time) and what is left for a resume. The sound is given the same
    // speed, so a speed change reaches both at the next panel.
    const qint64 duration = itemMs(m_current);
    const int remaining = int(qMax<qint64>(1, duration - m_elapsedMsInCurrentPanel));
    m_panelSpeed = m_playbackSpeed;
    m_panelBaseMs = m_elapsedMsInCurrentPanel;
    m_panelClock.start();
    if (m_player && hasAudio() && !qFuzzyCompare(m_player->playbackRate(), qreal(m_panelSpeed)))
        m_player->setPlaybackRate(m_panelSpeed);
    m_timer->start(qRound(remaining / double(m_panelSpeed)));
}

void AnimaticPage::advance()
{
    if (m_items.isEmpty())
        return;

    // Loop region: cycle within [start, end] indefinitely.
    if (loopActive()) {
        if (m_current >= m_loopEndIndex) {
            movePlayheadTo(m_loopStartIndex);
            if (hasAudio()) {
                seekAudio(offsetForPanel(m_loopStartIndex));
                if (m_playing)
                    m_player->play(); // restart audio if it had reached its end
            }
        } else {
            movePlayheadTo(m_current + 1);
        }
        if (m_playing)
            scheduleTick();
        return;
    }

    if (m_current >= m_items.size() - 1) {
        // THE FILM'S END IN PLAYBACK MODE (round PM-b, the user's answer 4 of 2026-12-06; until
        // then it stopped and went back to drawing, as below - hand test GA-b4, step 10): it
        // stays in Playback Mode, paused on the last frame. Space then plays again from where
        // that playback started (play()); only Esc, or a tap or click on the picture, leaves.
        if (m_previewShown) {
            const int fps = projectFps();
            const int frames = shotcam::panelFrames(*m_items.at(m_current).panel, fps);
            m_atFilmEnd = true;
            m_panelClock.invalidate(); // the pause below keeps this frame, not the clock's reading
            m_elapsedMsInCurrentPanel = shotcam::msForFrameInPanel(qMax(0, frames - 1), fps);
            pause();
            if (m_timeline)
                m_timeline->updatePlayhead();
            updateTimecodeLabel();
            return;
        }
        // Last panel finished with no preview up (a page with no workspace): stop, and go back
        // to drawing. leavePreview returns the playhead to the selected panel (it used to return to
        // the first panel of the film, when there was no selection to go
        // back to); the audio is stopped and parked there with it.
        const int home =
            (m_selected >= 0 && m_selected < m_items.size()) ? m_selected : 0;
        leavePreview();
        movePlayheadTo(home);
        if (hasAudio()) {
            m_player->stop();
            seekAudio(offsetForPanel(home));
        }
        return;
    }
    movePlayheadTo(m_current + 1);
    if (m_playing)
        scheduleTick();
}

// First / previous / next / last are NAVIGATION: they ask the workspace to
// select that panel, exactly as a click on its clip does, and the selection
// comes back through setSelectedPanel (which moves the playhead). Stepping
// is relative to the playhead, so during playback it steps from what is
// being watched. In Playback Mode, playing or paused, they keep it (round PM).
void AnimaticPage::goFirst()
{
    if (!m_items.isEmpty())
        requestTransportStep(0);
}

void AnimaticPage::goLast()
{
    if (!m_items.isEmpty())
        requestTransportStep(int(m_items.size()) - 1);
}

void AnimaticPage::goPrev()
{
    if (m_items.isEmpty())
        return;
    requestTransportStep(qMax(0, (m_current < 0 ? 0 : m_current) - 1));
}

void AnimaticPage::goNext()
{
    if (m_items.isEmpty())
        return;
    requestTransportStep(qMin(int(m_items.size()) - 1,
                              (m_current < 0 ? 0 : m_current) + 1));
}

// One frame on from the playhead, or back: past a panel's last frame the next panel's first,
// before its first the previous panel's last - every panel at least one frame long, so the
// walk ends.
bool AnimaticPage::frameFromPlayhead(int delta, int *flatIndex, int *frameInPanel) const
{
    if (m_items.isEmpty() || !flatIndex || !frameInPanel)
        return false;
    const int fps = projectFps();
    auto framesOf = [&](int flat) { return qMax(1, shotcam::panelFrames(*m_items.at(flat).panel, fps)); };
    int flat = qBound(0, m_current, int(m_items.size()) - 1);
    int frame = (m_current < 0 ? 0 : playheadFrameInPanel()) + delta;
    while (frame < 0) {
        if (flat == 0)
            return false; // the film's first frame
        --flat;
        frame += framesOf(flat);
    }
    while (frame >= framesOf(flat)) {
        if (flat + 1 >= m_items.size())
            return false; // the film's last frame
        frame -= framesOf(flat);
        ++flat;
    }
    *flatIndex = flat;
    *frameInPanel = frame;
    return true;
}

// --- Audio ----------------------------------------------------------------

namespace {
// Two paths to one file, as Windows compares names.
bool samePath(const QString &a, const QString &b)
{
    return !a.isEmpty() && !b.isEmpty()
        && QDir::cleanPath(QFileInfo(a).absoluteFilePath())
               .compare(QDir::cleanPath(QFileInfo(b).absoluteFilePath()),
                        Qt::CaseInsensitive) == 0;
}
} // namespace

// A track that can be PLAYED: the project names one and its file is there.
// (The project naming one is audioPath(); see installAudio.)
bool AnimaticPage::hasAudio() const
{
    return m_player && !m_audioPath.isEmpty() && !m_audioMissing
        && !m_audioUnplayable;
}

// --- Where the sound goes -------------------------------------------------

QString AnimaticPage::audioOutputName() const
{
    return m_noAudioOutput || !m_audioOutput ? QString()
                                             : m_audioOutput->device().description();
}

// Put the output on the system's default device, whatever that is NOW.
// QAudioOutput does not do this itself: it takes the default when it is
// constructed and keeps it, so an app started before the speaker was
// connected plays into the old device - successfully, as far as Qt and
// Windows are concerned - and is silent. No default at all (nothing
// connected, or the audio service not running) is a state of its own,
// which the track says.
void AnimaticPage::syncAudioOutput()
{
    if (!m_audioOutput)
        return;
    const QAudioDevice wanted = m_defaultOutputForTest
        ? m_defaultOutputForTest()
        : QMediaDevices::defaultAudioOutput();
    const bool none = wanted.isNull();
    bool changed = none != m_noAudioOutput;
    if (!none && m_audioOutput->device() != wanted) {
        m_audioOutput->setDevice(wanted);
        changed = true;
    }
    m_noAudioOutput = none;
    if (changed)
        updateAudioUi();
}

// The player could not open the track's file. Only that: an error after
// the file has loaded (it has a length) is not a statement about the file,
// and is not allowed to take a working track away.
void AnimaticPage::onPlayerProblem(const QString &reason)
{
    if (!m_player || m_audioPath.isEmpty() || m_audioMissing)
        return; // clearing the source, or no file to have a problem with
    // A report that belongs to a source already replaced: setSource has
    // reset the player's error by the time it arrives.
    if (m_player->error() == QMediaPlayer::NoError
        && m_player->mediaStatus() != QMediaPlayer::InvalidMedia)
        return;
    if (m_player->mediaStatus() != QMediaPlayer::InvalidMedia
        && m_player->duration() > 0)
        return;
    const QString why = reason.simplified().isEmpty()
        ? QStringLiteral("It could not be opened as audio.")
        : reason.simplified();
    if (m_audioUnplayable && m_audioProblem == why)
        return;
    m_audioUnplayable = true;
    m_audioProblem = why;
    updateAudioUi();
}

qint64 AnimaticPage::offsetForPanel(int index) const
{
    return framesToMs(framesBefore(index));
}

void AnimaticPage::openDurationField(int flatIndex)
{
    if (m_timeline)
        m_timeline->openDurationField(flatIndex);
}

int AnimaticPage::itemFrames(int index) const
{
    if (index < 0 || index >= m_items.size() || !m_items.at(index).panel)
        return 1;
    return shotcam::panelFrames(*m_items.at(index).panel, projectFps());
}

qint64 AnimaticPage::framesBefore(int index) const
{
    qint64 frames = 0;
    for (int i = 0; i < index && i < m_items.size(); ++i)
        frames += itemFrames(i);
    return frames;
}

qint64 AnimaticPage::framesToMs(qint64 frames) const
{
    return frames * 1000 / projectFps();
}

qint64 AnimaticPage::itemMs(int index) const
{
    return qMax<qint64>(1, offsetForPanel(index + 1) - offsetForPanel(index));
}

// IMPORT AND REMOVE ARE REQUESTS. They used to write the track here and emit
// documentChanged, which made them - like a duration drag before them - an
// edit Ctrl+Z could not take back, and on one screen with the drawing that
// means Ctrl+Z right after importing audio undoes the artist's last STROKE.
// The workspace owns the history: it turns the request into a command and
// calls applyAudioPath() when the command runs (and again on undo and redo).
// Both entry points - the Edit menu and the audio track's right-click menu
// - call these two functions, so there is one implementation of each.
void AnimaticPage::importAudio()
{
    if (m_tracks.audioLocked)
        return; // the menus say "(locked)"; this is the belt to their braces
    if (m_playing)
        pause(); // a dialog is about to open over the film
    const QString path = m_audioPickerForTest
        ? m_audioPickerForTest()
        : QFileDialog::getOpenFileName(
              this, QStringLiteral("Import Audio"), QString(),
              QStringLiteral("Audio (*.wav *.mp3 *.aac *.m4a)"));
    if (path.isEmpty())
        return; // cancelled: nothing changes, nothing joins the history
    // CAN IT BE READ AT ALL? Asked before anything is copied or changed.
    if (!readableAsAudio(path, QStringLiteral("Import Audio")))
        return;
    // INTO THE PROJECT FIRST. What the track will name is the project's own
    // copy, so the file picked can be moved, renamed or unplugged a moment
    // later. (A project with no file yet has nowhere to copy to: the track
    // names the file where it is, and the first save brings it in.)
    QString file = path;
    if (!m_projectFile.isEmpty()
        && !adoptIntoProject(path, QStringLiteral("Import Audio"), &file))
        return; // failed (and said so) or cancelled: nothing changes
    if (!m_audioLinked && samePath(file, m_audioPath)) {
        // The file the track already plays, picked again: reload it. The
        // document already names it, so there is nothing to undo. (A file
        // of the same NAME with different contents - a re-export - is not
        // this: it arrives as "name (2)", a new track, and undo returns to
        // the earlier one.)
        applyAudioPath(m_audioPath, false);
        return;
    }
    emit audioChangeRequested(file, false, QStringLiteral("Import Audio"));
}

void AnimaticPage::removeAudio()
{
    if (m_audioPath.isEmpty() || m_tracks.audioLocked)
        return;
    // The file stays in the project's folder: undo needs it, and nothing in
    // that folder is ever deleted by the app.
    emit audioChangeRequested(QString(), false, QStringLiteral("Remove Audio"));
}

// A LINKED track becomes the project's own: the deliberate step an old
// project's absolute path is converted by (a save never does it). A command
// like Import - undo returns to the linked track, and the copy stays.
void AnimaticPage::copyAudioIntoProject()
{
    if (m_audioPath.isEmpty() || !m_audioLinked || m_audioMissing
        || m_projectFile.isEmpty() || m_tracks.audioLocked)
        return;
    if (m_playing)
        pause();
    QString file;
    if (!adoptIntoProject(m_audioPath, QStringLiteral("Copy Audio Into Project"),
                          &file))
        return;
    emit audioChangeRequested(file, false,
                              QStringLiteral("Copy Audio Into Project"));
}

// A picked file that SankoTV cannot read as audio is REFUSED HERE, in words,
// before it is copied or the track is touched. It used to be accepted: the
// track then showed its name and no bar, played nothing, and only an MP4
// export ever said why. (A file that can be read but is decoded WRONGLY is
// not caught - nothing here can hear.)
bool AnimaticPage::readableAsAudio(const QString &picked, const QString &title)
{
    const AudioFileCheck::Result read = AudioFileCheck::check(picked);
    if (read.ok)
        return true;
    QMessageBox::warning(
        this, title,
        QStringLiteral("SankoTV cannot read this file as audio, so it was NOT "
                       "imported.\n\n%1\n\n%2\n\nNothing has been copied, and "
                       "the project's audio track has not been changed.")
            .arg(QDir::toNativeSeparators(picked), read.reason));
    return false;
}

// The copy, with its progress window and its one way of saying no. `title`
// is the command the artist chose, so the message is headed by what they
// were doing.
bool AnimaticPage::adoptIntoProject(const QString &picked, const QString &title,
                                    QString *file)
{
    ProjectMedia::Adoption copy;
    {
        MediaCopyProgress progress(
            this, QStringLiteral("Copying %1 into the project...")
                      .arg(QFileInfo(picked).fileName()));
        copy = ProjectMedia::adopt(picked, m_projectFile, progress.callback());
    }
    if (copy.ok()) {
        *file = copy.file;
        return true;
    }
    if (copy.outcome == ProjectMedia::Adoption::Failed)
        QMessageBox::warning(
            this, title,
            QStringLiteral("The audio file was NOT copied into the project, "
                           "and the project's audio track has not been "
                           "changed.\n\n%1\n\n%2")
                .arg(copy.failedFile, copy.reason));
    return false;
}

// The audio track changes - a command running, being undone or redone.
// ANY change to the track pauses playback first, the rule timing and
// structure changes already follow: the player is about to be stopped and
// re-sourced under a film that was in step with it.
void AnimaticPage::applyAudioPath(const QString &path, bool linked)
{
    if (m_playing)
        pause();
    installAudio(path, linked);
    // Parked where the film is, so Play resumes in step. The file has not
    // loaded yet, so this is the seek Qt used to drop: seekAudio keeps it.
    if (hasAudio() && m_current >= 0)
        seekAudio(filmPositionMs());
}

// A Save As has just made the new project its own copy of the track, and
// that is the file this project plays from now on. Not an edit - the
// document says what it said - and when the track is already there (every
// ordinary save) nothing is touched, so Ctrl+S never interrupts playback.
void AnimaticPage::relocateAudio(const QString &path)
{
    if (path.isEmpty() || m_audioPath.isEmpty() || m_audioLinked
        || samePath(path, m_audioPath))
        return;
    applyAudioPath(path, false);
}

// The one place the track is set, for a command and for a project load
// alike. It announces nothing about the DOCUMENT - a load adopting its
// saved path is not an edit, and an edit is announced by its command.
//
// THE PATH IS KEPT WHETHER OR NOT THE FILE IS THERE. This used to adopt a
// path only if its file existed and clear it otherwise - and save writes
// whatever path is held here. So a project opened while its audio file was
// unavailable (a drive not mounted, a folder renamed) opened clean, said
// nothing, and the next save erased the reference for good. The document's
// path and "a file is loaded" are two facts now: m_audioPath is what the
// project says, m_audioMissing is what the disk says about it.
void AnimaticPage::installAudio(const QString &path, bool linked)
{
    if (m_player)
        m_player->stop();
    // Another track, or none: the old one's peaks are dropped (Phase 2D).
    if (m_peaks && !m_audioPath.isEmpty() && m_audioPath != path)
        m_peaks->forget(m_audioPath);
    m_audioPath = path;
    m_audioLinked = linked && !path.isEmpty();
    m_audioUnplayable = false; // a new file: the player has not judged it yet
    m_audioProblem.clear();
    m_audioWantedMs = -1; // a seek meant for the file before
    m_audioMissing = !path.isEmpty() && !QFileInfo::exists(path);
    if (m_player)
        m_player->setSource(path.isEmpty() || m_audioMissing
                                ? QUrl()
                                : QUrl::fromLocalFile(path));
    syncAudioOutput(); // a new track: make sure of where it will be heard
    updateAudioUi();
}

void AnimaticPage::updateAudioUi()
{
    const bool has = !m_audioPath.isEmpty();
    // WHICH DEVICE, in the volume popup's tooltip: the one question "why
    // can I not hear it" needs answered first, and until 2026-10-05 nothing
    // in the app could answer it.
    const QString playingThrough = m_noAudioOutput
        ? QStringLiteral("No audio output device: Windows has nothing to play "
                         "through. Connect speakers or headphones and SankoTV "
                         "will use them.")
        : QStringLiteral("Playing through: %1").arg(audioOutputName());
    // One line, the data alone (the UI tidy-up round: until then "Audio volume" above it).
    if (m_timeline)
        m_timeline->setVolumeTooltip(m_noAudioOutput ? QStringLiteral("No audio output device") : playingThrough);

    // THE WARNING ICON (Part D, the user's rule): shown only while the
    // track is MISSING, CANNOT BE PLAYED, or there is NO AUDIO OUTPUT -
    // the three ways a track makes no sound - with the message the
    // header's name used to carry as its tooltip. Nothing shows when the
    // audio is fine; "linked" is the audio bar's to say. A file the player
    // cannot open outranks a missing output device: it is the one that
    // needs the artist to do something to the project.
    const QString native = QDir::toNativeSeparators(m_audioPath);
    QString warning;
    if (has && m_audioMissing)
        warning = QStringLiteral("This project's audio file was not found at:\n%1\n\n"
                                 "Right-click the audio track, or use Edit > Locate "
                                 "Audio File, to point to it.")
                      .arg(native);
    else if (has && m_audioUnplayable)
        warning = QStringLiteral("SankoTV cannot play this audio file:\n%1\n\n%2\n\n"
                                 "The film plays without sound. Right-click the audio "
                                 "track, or use Edit > Import Audio, to choose another "
                                 "file.")
                      .arg(native, m_audioProblem);
    else if (has && m_noAudioOutput)
        warning = QStringLiteral("%1\n\n%2").arg(native, playingThrough);
    if (m_audioWarning)
        m_audioWarning->setToolTip(warning);
    if (m_warningGroup)
        m_warningGroup->setVisible(!warning.isEmpty());

    if (m_timeline) {
        m_timeline->setAudioMissing(m_audioMissing);
        m_timeline->setAudioUnplayable(m_audioUnplayable);
        m_timeline->setAudioLoaded(has, m_player ? m_player->duration() : 0);
    }
    // A track that is there and not judged unplayable: read its peaks
    // (once; a track already read is left as it is).
    if (m_peaks && has && !m_audioMissing && !m_audioUnplayable)
        m_peaks->request(m_audioPath);
    layoutHeader(); // the warning came or went
    emit audioStateChanged(); // the menus enable Remove and Locate from this
}

// POINT THE TRACK AT ITS FILE AGAIN. The file chosen is COPIED INTO THE
// PROJECT, like an import - so Locate on an old project's linked track is
// also what makes that project carry its sound (the user's decision,
// 2026-10-04: a linked track converts by Copy Audio Into Project or by
// this, never by a save).
//
// For the project's OWN track the copy usually lands under the very name
// the project already says - the file was missing, so the name is free; or
// the artist put it back and picked it where it belongs. Then nothing in
// the document changes: the file is simply loaded, with no command and no
// unsaved change. Anything else - another name, or a linked track - changes
// what the project says, so it is a command like Import (undo returns to
// the missing track at the old path).
void AnimaticPage::locateAudio()
{
    if (m_audioPath.isEmpty() || m_tracks.audioLocked)
        return;
    if (m_playing)
        pause();
    const QFileInfo stored(m_audioPath);
    const QString folder = QDir(stored.absolutePath()).exists()
        ? stored.absolutePath()
        : QFileInfo(m_projectFile).absolutePath();
    const QString suggestion = folder.isEmpty()
        ? stored.fileName()
        : folder + QLatin1Char('/') + stored.fileName();
    const QString path = m_audioPickerForTest
        ? m_audioPickerForTest()
        : QFileDialog::getOpenFileName(
              this, QStringLiteral("Locate Audio File"), suggestion,
              QStringLiteral("Audio (*.wav *.mp3 *.aac *.m4a)"));
    if (path.isEmpty())
        return;
    if (!readableAsAudio(path, QStringLiteral("Locate Audio File")))
        return;
    if (m_projectFile.isEmpty()) {
        // No project file, so nowhere to copy to: as it was before the
        // media policy. The same path again just re-reads the disk.
        if (samePath(path, m_audioPath))
            applyAudioPath(m_audioPath, m_audioLinked);
        else
            emit audioChangeRequested(path, false,
                                      QStringLiteral("Locate Audio File"));
        return;
    }
    QString file;
    if (!adoptIntoProject(path, QStringLiteral("Locate Audio File"), &file))
        return;
    if (!m_audioLinked && samePath(file, m_audioPath)) {
        applyAudioPath(m_audioPath, false); // re-read the disk: same document
        return;
    }
    emit audioChangeRequested(file, false, QStringLiteral("Locate Audio File"));
}

QString AnimaticPage::audioPath() const
{
    return m_audioPath;
}

void AnimaticPage::setAudioPath(const QString &path, bool linked)
{
    // Used by project load (and New / Close, with an empty path). Silent:
    // no command, no dirty flag.
    installAudio(path, linked);
}

// The audio track's right-click menu: the same two functions the Edit menu
// calls.
void AnimaticPage::showAudioMenu(const QPoint &globalPos)
{
    QMenu menu(this);
    menu.setStyleSheet(QStringLiteral(
        "QMenu { background: #161616; color: #cccccc; border: 1px solid #2a2a2a; }"
        "QMenu::item { padding: 4px 18px; font-size: 11px; }"
        "QMenu::item:selected { background: #262626; color: #ffffff; }"
        "QMenu::item:disabled { color: #5c5c62; }")); // every menu's off grey (the UI tidy-up round; was #555555)
    if (m_audioMissing) {
        // Offered only while there is something to locate.
        QAction *locate = menu.addAction(QStringLiteral("Locate Audio File..."));
        connect(locate, &QAction::triggered, this, [this] { locateAudio(); });
        menu.addSeparator();
    } else if (m_audioLinked && !m_projectFile.isEmpty()) {
        // Offered only for a linked track whose file is there to copy.
        QAction *copyIn =
            menu.addAction(QStringLiteral("Copy Audio Into Project"));
        connect(copyIn, &QAction::triggered, this,
                [this] { copyAudioIntoProject(); });
        menu.addSeparator();
    }
    QAction *importAction = menu.addAction(QStringLiteral("Import Audio..."));
    connect(importAction, &QAction::triggered, this, [this] { importAudio(); });
    QAction *removeAction = menu.addAction(QStringLiteral("Remove Audio"));
    removeAction->setEnabled(!m_audioPath.isEmpty());
    connect(removeAction, &QAction::triggered, this, [this] { removeAudio(); });
    // A LOCKED AUDIO track (Part B): every entry stays, greyed and saying why - in its
    // tooltip, its label just its name (the user's rule, 2026-11-13; " (locked)" before)
    // - so the lock is seen rather than guessed at.
    if (m_tracks.audioLocked) {
        for (QAction *a : menu.actions())
            if (!a->isSeparator())
                sankoGreyWithReason(&menu, a, QStringLiteral("The AUDIO track is locked."));
    }
    if (m_audioMenuHookForTest) {
        m_audioMenuHookForTest(&menu);
        return;
    }
    menu.exec(globalPos);
}

void AnimaticPage::setFps(int fps)
{
    if (m_timeline)
        m_timeline->setFps(fps);
    updateTimecodeLabel(); // its frames field counts in the project's rate
    updateTotalLabel();    // a panel's frames at a new rate are rounded (batch 5)
}

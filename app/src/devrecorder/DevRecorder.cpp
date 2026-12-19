// TEMPORARY DEVELOPER RECORDER — see DevRecorder.h for the removal recipe.

#include "DevRecorder.h"
#include "FreezeWatchdog.h"
#include "SankoSettings.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QFile>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QWindow>
#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QAction>
#include <QMenu>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QTextEdit>

#ifdef SANKOTV_GIT_HEAD_GENERATED
#include "SankoGitHead.h" // GENERATED at build time; see cmake/WriteGitHead.cmake
#endif
#include <QLabel>
#include <QMouseEvent>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>
#include <QPainter>
#include <QProcess>
#include <QScreen>
#include <QSemaphore>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTabletEvent>
#include <QWheelEvent>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <limits>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#endif

namespace devrec {

namespace {

struct Record
{
    qint64 seq = 0;
    double t = 0.0; // ms since session start
    QString type;
    QJsonObject data;
};

QString eventName(QEvent::Type t)
{
    switch (t) {
    case QEvent::MouseButtonPress: return QStringLiteral("mousePress");
    case QEvent::MouseButtonRelease: return QStringLiteral("mouseRelease");
    case QEvent::MouseButtonDblClick: return QStringLiteral("mouseDblClick");
    case QEvent::MouseMove: return QStringLiteral("mouseMove");
    case QEvent::TabletPress: return QStringLiteral("tabletPress");
    case QEvent::TabletRelease: return QStringLiteral("tabletRelease");
    case QEvent::TabletMove: return QStringLiteral("tabletMove");
    case QEvent::Enter: return QStringLiteral("enter");
    case QEvent::Leave: return QStringLiteral("leave");
    case QEvent::FocusIn: return QStringLiteral("focusIn");
    case QEvent::FocusOut: return QStringLiteral("focusOut");
    case QEvent::WindowActivate: return QStringLiteral("windowActivate");
    case QEvent::WindowDeactivate: return QStringLiteral("windowDeactivate");
    case QEvent::GrabMouse: return QStringLiteral("grabMouse");
    case QEvent::UngrabMouse: return QStringLiteral("ungrabMouse");
    case QEvent::Show: return QStringLiteral("show");
    case QEvent::Hide: return QStringLiteral("hide");
    case QEvent::Move: return QStringLiteral("move");
    case QEvent::Resize: return QStringLiteral("resize");
    // A modal dialog blocking/unblocking a top-level: the generic signal
    // for "a modal opened/closed", covering message boxes and dialogs that
    // do not exist yet.
    case QEvent::WindowBlocked: return QStringLiteral("modalOpen");
    case QEvent::WindowUnblocked: return QStringLiteral("modalClose");
    case QEvent::Shortcut: return QStringLiteral("shortcut");
    case QEvent::Wheel: return QStringLiteral("wheel");
    case QEvent::KeyPress: return QStringLiteral("key");
    default: return QString();
    }
}

// WHAT A MODAL SAYS. A recording showed a message box open for 131 s and
// nothing about which one: class and geometry only. The title, the text,
// the informative text and the buttons name it; which button closed it
// is written at modalClose (see eventFilter). Mnemonic ampersands are
// stripped so "&Yes" reads "Yes". No host knowledge: QMessageBox and the
// window title are all Qt.
void describeModal(QWidget *modal, QJsonObject &o, const QString &prefix)
{
    o.insert(prefix + QLatin1String("title"), modal->windowTitle());
    if (auto *box = qobject_cast<QMessageBox *>(modal)) {
        o.insert(prefix + QLatin1String("text"), box->text());
        o.insert(prefix + QLatin1String("informativeText"), box->informativeText());
        QJsonArray buttons;
        for (QAbstractButton *b : box->buttons())
            buttons.append(b->text().remove(QLatin1Char('&')));
        o.insert(prefix + QLatin1String("buttons"), buttons);
    }
}

// WHICH KEYS ARE LOGGED (the user's rule, 2026-10-17): navigation and
// command keys only - the arrows, Home, End, Page Up / Down, Space,
// Delete, Backspace, Enter / Return, Escape, the F-keys - and any key
// pressed with Ctrl or Alt. Never a printable character on its own, never
// the event's text (so what is typed is never written, even with Ctrl),
// never a modifier key by itself, and never anything while a text field
// has the focus.
bool isTextField(const QWidget *w)
{
    return w
        && (qobject_cast<const QLineEdit *>(w) || qobject_cast<const QTextEdit *>(w)
            || qobject_cast<const QPlainTextEdit *>(w)
            || qobject_cast<const QAbstractSpinBox *>(w));
}

bool isLoggedKey(const QKeyEvent *e)
{
    const int k = e->key();
    switch (k) {
    case Qt::Key_Shift: case Qt::Key_Control: case Qt::Key_Alt: case Qt::Key_Meta:
    case Qt::Key_AltGr: case Qt::Key_CapsLock: case Qt::Key_NumLock:
    case Qt::Key_ScrollLock:
        return false; // a modifier by itself
    case Qt::Key_Left: case Qt::Key_Right: case Qt::Key_Up: case Qt::Key_Down:
    case Qt::Key_Home: case Qt::Key_End: case Qt::Key_PageUp: case Qt::Key_PageDown:
    case Qt::Key_Space: case Qt::Key_Delete: case Qt::Key_Backspace:
    case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Escape:
        return true;
    default:
        break;
    }
    if (k >= Qt::Key_F1 && k <= Qt::Key_F35)
        return true;
    return e->modifiers() & (Qt::ControlModifier | Qt::AltModifier);
}

QString widgetLabel(const QObject *o)
{
    QString name = o->objectName();
    if (name.isEmpty())
        name = QString::fromLatin1(o->metaObject()->className());
    else
        name += QLatin1Char(':')
            + QString::fromLatin1(o->metaObject()->className());
    return name;
}

qint64 workingSetMB()
{
#ifdef Q_OS_WIN
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    GetProcessMemoryInfo(GetCurrentProcess(),
                         reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pmc),
                         sizeof(pmc));
    return qint64(pmc.WorkingSetSize) >> 20;
#else
    return -1;
#endif
}

// Blinking-dot indicator; lives in the menubar corner, never floats.
class RecIndicator : public QWidget
{
public:
    RecIndicator()
    {
        setFixedSize(180, 20);
        // Its name and key (the UI tidy-up round); Ctrl+Shift+B, the Issue Happened mark, is in
        // its menu.
        setToolTip(QStringLiteral("Dev Recorder (Ctrl+Shift+R)"));
        m_tick.setInterval(500);
        connect(&m_tick, &QTimer::timeout, this, [this] {
            m_blink = !m_blink;
            update();
        });
    }
    void setActive(bool on)
    {
        m_active = on;
        m_blink = true;
        if (on) {
            m_started.start();
            m_tick.start();
        } else {
            m_tick.stop();
        }
        update();
    }
    void flashMarker()
    {
        m_flash = true;
        update();
        QTimer::singleShot(600, this, [this] {
            m_flash = false;
            update();
        });
    }
    // INTERACTIVE: where the host has no menu on screen to start a
    // recording from, the indicator is the mouse's way in. It then shows
    // itself while idle (an idle indicator normally paints nothing) and a
    // click toggles the recording. Off, it is exactly the passive readout
    // it always was - a click does nothing, so nothing invisible in a menu
    // bar's corner can start a recording by accident.
    void setInteractive(bool on, std::function<void()> onClick)
    {
        m_interactive = on;
        m_onClick = std::move(onClick);
        setCursor(on ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
    bool interactive() const { return m_interactive; }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (m_interactive && m_onClick && event->button() == Qt::LeftButton)
            m_onClick();
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        if (!m_active) {
            if (!m_interactive)
                return;
            // Idle and clickable: a hollow dot and what a click will do.
            p.setPen(QPen(QColor(0xe0, 0x40, 0x40), 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(QRectF(4.75, 5.75, 8.5, 8.5));
            p.setPen(QColor(0x99, 0x99, 0x99));
            p.drawText(rect().adjusted(20, 0, 0, 0),
                       Qt::AlignVCenter | Qt::AlignLeft,
                       QStringLiteral("Record  (Ctrl+Shift+R)"));
            return;
        }
        p.setPen(Qt::NoPen);
        p.setBrush(m_flash ? QColor(0xff, 0xa0, 0x20)
                           : (m_blink ? QColor(0xe0, 0x40, 0x40)
                                      : QColor(0x80, 0x30, 0x30)));
        p.drawEllipse(QRectF(4, 5, 10, 10));
        p.setPen(QColor(0xd0, 0xd0, 0xd0));
        const qint64 s = m_started.elapsed() / 1000;
        p.drawText(rect().adjusted(20, 0, 0, 0),
                   Qt::AlignVCenter | Qt::AlignLeft,
                   QStringLiteral("REC %1:%2  Ctrl+Sh+B=mark")
                       .arg(s / 60, 2, 10, QLatin1Char('0'))
                       .arg(s % 60, 2, 10, QLatin1Char('0')));
    }

private:
    bool m_interactive = false;
    std::function<void()> m_onClick;

    bool m_active = false;
    bool m_blink = true;
    bool m_flash = false;
    QTimer m_tick;
    QElapsedTimer m_started;
};

// THE RECORDER'S KEYS MUST WORK INSIDE A DIALOG, because dialog bugs are
// among the things this tool exists to catch - and they did not. Marking
// both actions ApplicationShortcut is not enough: Qt resolves a shortcut
// through the widgets its action is ATTACHED to, and an action attached
// only to the main window's menu is refused while a modal dialog blocks
// that window (measured: Ctrl+Shift+B fired 0 times with a modal open, and
// once the action was also attached to the dialog it fired).
//
// So every modal window of ours gets the two actions attached as it is
// shown. This filter is installed for the life of the application - it has
// to be, since a recording is STARTED with one of these keys - and it does
// one comparison per event, bailing on everything that is not a Show.
//
// It cannot reach a NATIVE dialog (the Windows file pickers): those are not
// Qt windows and their key presses never arrive here.
class ModalShortcutBridge : public QObject
{
public:
    ModalShortcutBridge(QAction *toggle, QAction *mark, QObject *parent)
        : QObject(parent), m_toggle(toggle), m_mark(mark)
    {
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (event->type() != QEvent::Show || !object->isWidgetType())
            return false;
        auto *w = static_cast<QWidget *>(object);
        if (w->isWindow() && w->isModal() && !w->actions().contains(m_mark)) {
            w->addAction(m_toggle);
            w->addAction(m_mark);
        }
        return false;
    }

private:
    QAction *m_toggle;
    QAction *m_mark;
};

} // namespace

// ---------------------------------------------------------------------------
// Worker: owns every file. Runs on its own thread; the UI thread only fills
// the bounded queues.
class RecorderWorker : public QObject
{
    Q_OBJECT

public:
    QMutex mutex;
    QVector<Record> queue;                     // bounded by capacity
    QVector<QPair<double, QImage>> shotQueue;  // bounded to 8
    int capacity = 20000;
    std::atomic<qint64> droppedRecords{0};
    std::atomic<qint64> droppedShots{0};

    QString dir;
    QString imageFormat = QStringLiteral("jpg");
    QString buildConfig;
    int imageQuality = 80;
    int downscale = 2;
    // THE SCREENSHOTS KEPT (round FR, the user's answer 7 of 2026-12-12): the newest capBytes of them (400 MB) - the
    // oldest is deleted as a new one comes - plus every one taken from pinMs before a freeze to pinMs after it,
    // kept whatever its age. Until FR the capture STOPPED at the cap: the review's 22-hour recording kept only its
    // first 68 minutes, and none of its three worst freezes.
    qint64 capBytes = qint64(400) * 1024 * 1024;
    double pinMs = 5000.0; // 5 s; setFreezeKeepMsForTest

public slots:
    void open(const QString &sessionDir)
    {
        dir = sessionDir;
        m_file.setFileName(dir + QStringLiteral("/events.jsonl"));
        if (!m_file.open(QIODevice::WriteOnly | QIODevice::Text))
            qWarning("devrecorder: cannot open %s",
                     qPrintable(m_file.fileName()));
        m_bytes = 0;
        m_rolling.clear();
        m_kept.clear();
        m_rollingBytes = 0;
        m_deleted = 0;
        m_firstDeletedT = m_lastDeletedT = -1.0;
        m_pins.clear();
        m_freezeSums.clear();
        m_titles.clear();
        m_unsaved.clear();
        m_counts.clear();
        m_markers.clear();
        m_recent.clear();
        m_warnings.clear();
        m_worstGaps.clear();
        m_drainTimer = new QTimer(this);
        m_drainTimer->setInterval(25);
        connect(m_drainTimer, &QTimer::timeout, this, &RecorderWorker::drain);
        m_drainTimer->start();
    }

    void drain()
    {
        QVector<Record> batch;
        QVector<QPair<double, QImage>> shots;
        {
            QMutexLocker lock(&mutex);
            batch.swap(queue);
            shots.swap(shotQueue);
        }
        for (const Record &r : batch)
            write(r);
        if (!m_file.isOpen())
            return;
        m_file.flush();
        for (const auto &s : shots)
            saveShot(s.first, s.second);
    }

    void finish(double durationMs, QSemaphore *done)
    {
        drain(); // everything buffered lands on disk — nothing is lost
        if (m_drainTimer)
            m_drainTimer->stop();
        writeSummary(durationMs);
        if (m_file.isOpen())
            m_file.close();
        done->release();
    }
    // The same finish when the application is being destroyed: no queued
    // call is delivered any more, so the caller has stopped this worker's
    // thread and finishes on its own. (The drain timer lived in that thread
    // and cannot fire now; it is left alone.)
    void finishStopped(double durationMs)
    {
        drain();
        writeSummary(durationMs);
        if (m_file.isOpen())
            m_file.close();
    }

private:
    void write(const Record &given)
    {
        Record r = given;
        // A FREEZE (the watchdog, round FR): the screenshot taken just before it is named in its start and its end,
        // and the screenshots from pinMs before it to pinMs after it are kept whatever their age.
        if (r.type == QLatin1String("freezeStart") || r.type == QLatin1String("freezeEnd")) {
            const double startedAt = r.data.value(QLatin1String("startedAt")).toDouble();
            const Shot *before = shotBefore(startedAt);
            if (before) {
                r.data.insert(QLatin1String("screenBefore"), before->file);
                r.data.insert(QLatin1String("screenBeforeT"), before->t);
            }
            if (r.type == QLatin1String("freezeStart")) {
                keepFrom(startedAt - pinMs);
            } else {
                const double ms = r.data.value(QLatin1String("ms")).toDouble();
                keepUntil(startedAt + ms + pinMs);
                FreezeSum f;
                f.freeze = r.data.value(QLatin1String("freeze")).toInt();
                f.startedAt = startedAt;
                f.ms = ms;
                f.samples = r.data.value(QLatin1String("samples")).toInt();
                f.screenBefore = before ? before->file : QString();
                const QJsonArray stacks = r.data.value(QLatin1String("stacks")).toArray();
                if (!stacks.isEmpty()) {
                    const QJsonObject top = stacks.first().toObject();
                    f.topCount = top.value(QLatin1String("n")).toInt();
                    for (const QJsonValue &v : top.value(QLatin1String("frames")).toArray())
                        if (f.topFrames.size() < 16)
                            f.topFrames << v.toString();
                }
                m_freezeSums.append(f);
            }
        } else if (r.type == QLatin1String("windowTitle") && m_titles.size() < 50) {
            m_titles.append(QStringLiteral("t=%1 ms  \"%2\"")
                                .arg(r.t, 0, 'f', 0)
                                .arg(r.data.value(QLatin1String("title")).toString()));
        } else if (r.type == QLatin1String("unsaved")) {
            // THE FIRST UNSAVED MARK (round 4E1b): its call stack named here, off the app's thread - every frame, and
            // the app's own in order (the exe's file name came with the record).
            const QString exe = r.data.take(QLatin1String("exe")).toString();
            QJsonArray frames, appFrames;
            for (const QJsonValue &v : r.data.take(QLatin1String("addresses")).toArray()) {
                bool ok = false;
                const quint64 address = v.toString().mid(2).toULongLong(&ok, 16);
                if (!ok)
                    continue;
                const QString name = nameOfAddress(address);
                frames.append(name);
                if (!exe.isEmpty() && name.startsWith(exe + QLatin1Char('!')))
                    appFrames.append(name);
            }
            r.data.insert(QLatin1String("frames"), frames);
            r.data.insert(QLatin1String("appFrames"), appFrames);
            if (m_unsaved.size() < 50) {
                QStringList what;
                for (const char *key : {"signal", "step", "sender"})
                    if (!r.data.value(QLatin1String(key)).toString().isEmpty())
                        what << r.data.value(QLatin1String(key)).toString();
                QString line = QStringLiteral("t=%1 ms  %2").arg(r.t, 0, 'f', 0).arg(what.join(QLatin1String("; ")));
                for (int i = 0; i < qMin(8, int(appFrames.size())); ++i)
                    line += QStringLiteral("\n      ") + appFrames.at(i).toString();
                m_unsaved.append(line);
            }
        }
        // Bookkeeping for the summary.
        m_counts[r.type]++;
        m_recent.append(r);
        if (m_recent.size() > 250)
            m_recent.removeFirst();
        if (r.type == QLatin1String("marker")) {
            Marker m;
            m.t = r.t;
            m.note = r.data.value(QLatin1String("note")).toString();
            const int n = qMin(21, m_recent.size());
            for (int i = m_recent.size() - n; i < m_recent.size() - 1; ++i)
                m.context.append(line(m_recent.at(i)));
            m_markers.append(m);
        } else if (r.type == QLatin1String("qtMessage")) {
            if (m_warnings.size() < 50)
                m_warnings.append(line(r));
        } else if (r.type == QLatin1String("perf")) {
            const double gap =
                r.data.value(QLatin1String("maxGapMs")).toDouble();
            m_worstGaps.append({gap, r.t});
            std::sort(m_worstGaps.begin(), m_worstGaps.end(),
                      [](const QPair<double, double> &a,
                         const QPair<double, double> &b) {
                          return a.first > b.first;
                      });
            if (m_worstGaps.size() > 5)
                m_worstGaps.resize(5);
        }
        if (!m_file.isOpen())
            return;
        QJsonObject o = r.data;
        o.insert(QLatin1String("seq"), r.seq);
        o.insert(QLatin1String("t"), r.t);
        o.insert(QLatin1String("type"), r.type);
        m_file.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
        m_file.write("\n");
    }

    static QString line(const Record &r)
    {
        return QStringLiteral("%1  #%2  %3  %4")
            .arg(r.t, 10, 'f', 2)
            .arg(r.seq)
            .arg(r.type, -14)
            .arg(QString::fromUtf8(
                QJsonDocument(r.data).toJson(QJsonDocument::Compact)));
    }

    void saveShot(double t, const QImage &img)
    {
        QImage out = img;
        if (downscale > 1)
            out = img.scaled(img.size() / downscale, Qt::KeepAspectRatio,
                             Qt::SmoothTransformation);
        const QString file = QStringLiteral("screenshots/t%1.%2")
                                 .arg(qint64(t), 8, 10, QLatin1Char('0'))
                                 .arg(imageFormat);
        const QString name = dir + QLatin1Char('/') + file;
        out.save(name, imageFormat.toLatin1().constData(),
                 imageFormat == QLatin1String("jpg") ? imageQuality : -1);
        Shot s;
        s.t = t;
        s.file = file;
        s.bytes = QFile(name).size();
        m_bytes += s.bytes;
        if (keptAt(t)) {
            m_kept.push_back(s);
            return;
        }
        m_rolling.push_back(s);
        m_rollingBytes += s.bytes;
        // THE NEWEST capBytes ARE KEPT: the oldest goes (the ones around a freeze are not in this list).
        while (m_rollingBytes > capBytes && m_rolling.size() > 1) {
            const Shot old = m_rolling.front();
            m_rolling.pop_front();
            m_rollingBytes -= old.bytes;
            QFile::remove(dir + QLatin1Char('/') + old.file);
            if (m_deleted++ == 0) {
                // Said once, as it begins: from here on the oldest screenshots are gone.
                m_firstDeletedT = old.t;
                Record r;
                r.type = QStringLiteral("shotsRolling");
                r.t = t;
                r.data.insert(QLatin1String("capMB"), double(capBytes) / 1048576.0);
                r.data.insert(QLatin1String("firstDeletedT"), old.t);
                write(r);
            }
            m_lastDeletedT = old.t;
        }
    }

    struct Shot
    {
        double t = 0.0;
        QString file; // relative to the session folder
        qint64 bytes = 0;
    };

    // The newest screenshot taken at or before `t`, kept or not (nullptr when there is none).
    const Shot *shotBefore(double t) const
    {
        const Shot *best = nullptr;
        for (auto it = m_rolling.crbegin(); it != m_rolling.crend(); ++it)
            if (it->t <= t) {
                best = &*it;
                break;
            }
        for (auto it = m_kept.crbegin(); it != m_kept.crend(); ++it)
            if (it->t <= t) {
                if (!best || it->t > best->t)
                    best = &*it;
                break;
            }
        return best;
    }
    // A screenshot taken while a freeze's window is open is kept.
    bool keptAt(double t) const
    {
        for (const auto &p : m_pins)
            if (t >= p.first && t <= p.second)
                return true;
        return false;
    }
    // A freeze has begun: every screenshot from `from` on is kept, and every one taken until its end says otherwise.
    void keepFrom(double from)
    {
        m_pins.append({from, std::numeric_limits<double>::infinity()});
        std::deque<Shot> still;
        for (const Shot &s : m_rolling) {
            if (s.t >= from) {
                m_kept.push_back(s);
                m_rollingBytes -= s.bytes;
            } else {
                still.push_back(s);
            }
        }
        m_rolling.swap(still);
        std::sort(m_kept.begin(), m_kept.end(), [](const Shot &a, const Shot &b) { return a.t < b.t; });
    }
    // The freeze has ended: the screenshots are kept until `until`.
    void keepUntil(double until)
    {
        for (auto it = m_pins.rbegin(); it != m_pins.rend(); ++it)
            if (std::isinf(it->second)) {
                it->second = until;
                break;
            }
    }

    void writeSummary(double durationMs)
    {
        QFile f(dir + QStringLiteral("/summary.txt"));
        if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
            return;
        QTextStream ts(&f);
        ts << "SANKOTV DEV RECORDER SESSION SUMMARY\n";
        ts << "BUILD: " << buildConfig
           << "  (read timings against this profile)" << Qt::endl;
        ts << "folder: " << dir << "\n";
        ts << "duration: " << QString::number(durationMs / 1000.0, 'f', 1)
           << " s\n\n";
        ts << "-- event counts --\n";
        for (auto it = m_counts.cbegin(); it != m_counts.cend(); ++it)
            ts << QStringLiteral("%1 %2\n").arg(it.key(), -16).arg(it.value());
        ts << "\n-- dropped (bounded-queue overflow, drop-newest) --\n";
        ts << "records: " << droppedRecords.load()
           << "   screenshots: " << droppedShots.load() << "\n";
        qint64 keptBytes = m_rollingBytes;
        for (const Shot &s : m_kept)
            keptBytes += s.bytes;
        ts << "\n-- screenshots (the newest " << QString::number(double(capBytes) / 1048576.0, 'f', 0)
           << " MB, and every one from " << QString::number(pinMs / 1000.0, 'f', 1)
           << " s before a freeze to as long after it) --\n";
        ts << "kept: " << (m_rolling.size() + m_kept.size()) << " ("
           << QString::number(double(keptBytes) / 1048576.0, 'f', 1) << " MB), of them around freezes: "
           << m_kept.size() << "\n";
        if (m_deleted > 0)
            ts << "deleted by the " << QString::number(double(capBytes) / 1048576.0, 'f', 0)
               << " MB rule: " << m_deleted << " (taken from t=" << QString::number(m_firstDeletedT, 'f', 0)
               << " to t=" << QString::number(m_lastDeletedT, 'f', 0) << " ms)\n";
        ts << "\n-- freezes over " << FreezeWatchdog::kFreezeMs << " ms (the watchdog: the main thread's stack, "
           << "sampled every " << FreezeWatchdog::kSampleMs << " ms) - " << m_freezeSums.size() << " --\n";
        for (const FreezeSum &f : m_freezeSums) {
            ts << "\n=== freeze " << f.freeze << " at t=" << QString::number(f.startedAt, 'f', 0) << " ms: "
               << QString::number(f.ms, 'f', 0) << " ms, " << f.samples << " sample(s)";
            if (!f.screenBefore.isEmpty())
                ts << "; on screen just before: " << f.screenBefore;
            ts << "\n";
            if (!f.topFrames.isEmpty()) {
                ts << "    the stack seen most (" << f.topCount << " of " << f.samples << "):\n";
                for (const QString &frame : f.topFrames)
                    ts << "      " << frame << "\n";
            }
        }
        ts << "\n-- window titles --\n";
        for (const QString &title : m_titles)
            ts << title << "\n";
        ts << "\n-- what first marked the project unsaved, each time (the app's own frames) --\n";
        for (const QString &mark : m_unsaved)
            ts << mark << "\n";
        ts << "\n-- ISSUE MARKERS (" << m_markers.size() << ") --\n";
        for (const Marker &m : m_markers) {
            ts << "\n=== marker at t=" << QString::number(m.t, 'f', 2)
               << " ms";
            if (!m.note.isEmpty())
                ts << "  note: " << m.note;
            ts << "\n    screenshot: the marker triggered an immediate "
                  "capture — see the screenshots/ file with the smallest t"
                  " >= this marker's t; find the log line by searching"
                  " events.jsonl for \"marker\" at this t\n";
            ts << "    last events before the marker:\n";
            for (const QString &l : m.context)
                ts << "      " << l << "\n";
        }
        ts << "\n-- worst UI-thread event-loop stalls --\n";
        for (const auto &g : m_worstGaps)
            ts << QStringLiteral("%1 ms at t=%2 ms\n")
                      .arg(g.first, 0, 'f', 1)
                      .arg(g.second, 0, 'f', 0);
        ts << "\n-- warnings / errors (" << m_warnings.size()
           << " captured, first 50) --\n";
        for (const QString &w : m_warnings)
            ts << w << "\n";
    }

    struct Marker
    {
        double t = 0.0;
        QString note;
        QStringList context;
    };

    struct FreezeSum
    {
        int freeze = 0;
        double startedAt = 0.0;
        double ms = 0.0;
        int samples = 0;
        int topCount = 0;
        QStringList topFrames;
        QString screenBefore;
    };

    QFile m_file;
    qint64 m_bytes = 0; // every screenshot's bytes written (some deleted since)
    std::deque<Shot> m_rolling;          // the screenshots under the rolling rule, oldest first
    QVector<Shot> m_kept;                // the screenshots kept around freezes
    qint64 m_rollingBytes = 0;
    int m_deleted = 0;
    double m_firstDeletedT = -1.0, m_lastDeletedT = -1.0;
    QVector<QPair<double, double>> m_pins; // the freezes' windows: from, until (infinite while one lasts)
    QVector<FreezeSum> m_freezeSums;
    QStringList m_titles;
    QStringList m_unsaved; // round 4E1b: the first unsaved marks, for the summary
    QTimer *m_drainTimer = nullptr;
    QMap<QString, qint64> m_counts;
    QVector<Marker> m_markers;
    QVector<Record> m_recent;
    QStringList m_warnings;
    QVector<QPair<double, double>> m_worstGaps; // gapMs, t
};

// ---------------------------------------------------------------------------
class RecorderPrivate
{
public:
    QWidget *window = nullptr;
    HostInfo info;
    QPointer<QAction> lastAction; // logAction's once-per-firing guard: the action logged last
    qint64 lastActionMs = 0;
    bool menuShownSince = true;   // a menu has been shown since (round FR)
    std::function<QVariantMap(QAction *)> actionDetail; // the host's words
    std::function<QVariantMap()> stateProvider;
    std::function<QVariantMap()> cameraProvider;
    std::function<QVariantMap(QWidget *, const QPoint &)> pressClassifier;
    QVariantMap lastCamera;
    QTimer cameraTimer;
    QJsonObject lastInput; // most recent input event, for attribution
    QPointer<QWidget> pressedWindow;
    QPoint pressedFramePos;
    // THE BOXES OPEN, innermost last (round FR: each box logged ONCE). Qt tells every top-level window a box blocks,
    // and the review's recording counted 941 "modalOpen" for 73 boxes - one per floating bar. A box is logged as the
    // first window it blocks hears of it, and closed as it leaves Qt's list of modal windows; the message box among
    // them says which button closed it. And the key press being propagated, so a key that walks up the parent chain
    // is logged once (the same QKeyEvent is delivered to each widget in turn; a release ends the chain).
    struct OpenModal
    {
        QPointer<QWidget> modal;
        QPointer<QMessageBox> box;
        QString cls, title;
        int blocked = 0; // the windows it blocked
    };
    QVector<OpenModal> openModals;
    const QEvent *keyChain = nullptr;
    // The main window's title as last logged (round FR: "the window title in the logs").
    QString lastTitle;
    // THE FREEZE WATCHDOG (round FR): see FreezeWatchdog.h. Started and stopped with the recording.
    FreezeWatchdog watchdog;

    bool recording = false;
    QString sessionDir;
    QString outputRoot;
    QElapsedTimer clock;
    std::atomic<qint64> seq{0};

    QThread thread;
    RecorderWorker *worker = nullptr;

    QTimer shotTimer;
    QTimer perfSampleTimer;
    QTimer probeTimer;
    QElapsedTimer probeClock;
    qint64 probeLast = 0;
    double probeMaxGap = 0.0;
    qint64 paintCount = 0;

    QAction *toggle = nullptr;
    QAction *mark = nullptr;
    // QPointer, NOT a raw pointer: QMenuBar::setCornerWidget takes
    // OWNERSHIP, so the indicator dies with the menu bar that holds it. In
    // the app there is one MainWindow per process and this never mattered;
    // the lifecycle gate constructs MainWindow repeatedly, and the second
    // window's setCornerWidget(indicatorWidget()) handed the menu bar a
    // DANGLING widget (crash in QMenuBar::setCornerWidget). The QPointer
    // nulls on deletion and indicatorWidget() recreates.
    QPointer<RecIndicator> indicator;
    bool indicatorInteractive = false; // outlives any one indicator widget

    int intervalMs = 500;
    QString format = QStringLiteral("jpg");
    int downscale = 2;
    int capMB = 400;
    int queueCap = 20000;

    QtMessageHandler previousHandler = nullptr;
};

static Recorder *s_instance = nullptr;

Recorder *Recorder::instance()
{
    if (!s_instance)
        s_instance = new Recorder(qApp);
    return s_instance;
}

static void messageHandler(QtMsgType type, const QMessageLogContext &ctx,
                           const QString &message);

Recorder::Recorder(QObject *parent) : QObject(parent), d(new RecorderPrivate)
{
    const QSettings s = sankoSettings();
    d->outputRoot = qEnvironmentVariable(
        "SANKOTV_DEVREC_DIR",
        s.value(QStringLiteral("devrecorder/outputDir"),
                QStandardPaths::writableLocation(
                    QStandardPaths::DocumentsLocation)
                    + QStringLiteral("/SankoTV-DevRecordings"))
            .toString());
    d->intervalMs =
        s.value(QStringLiteral("devrecorder/intervalMs"), 500).toInt();
    d->format = s.value(QStringLiteral("devrecorder/format"),
                        QStringLiteral("jpg"))
                    .toString();
    d->downscale =
        s.value(QStringLiteral("devrecorder/downscale"), 2).toInt();
    d->capMB = s.value(QStringLiteral("devrecorder/capMB"), 400).toInt();

    d->worker = new RecorderWorker;
    d->worker->moveToThread(&d->thread);
    d->thread.setObjectName(QStringLiteral("devrecWorker"));
    d->thread.start(QThread::LowPriority);

    d->toggle = new QAction(QStringLiteral("Start Recording (TEMP dev tool)"),
                            this);
    d->toggle->setCheckable(true);
    d->toggle->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_R));
    d->toggle->setShortcutContext(Qt::ApplicationShortcut);
    connect(d->toggle, &QAction::triggered, this,
            &Recorder::toggleRecording);

    d->mark = new QAction(QStringLiteral("Issue Happened!"), this);
    d->mark->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_B));
    d->mark->setShortcutContext(Qt::ApplicationShortcut);
    d->mark->setEnabled(false);
    connect(d->mark, &QAction::triggered, this, [this] { markIssue(); });
    qApp->installEventFilter(new ModalShortcutBridge(d->toggle, d->mark, this));

    d->shotTimer.setInterval(d->intervalMs);
    connect(&d->shotTimer, &QTimer::timeout, this, [this] {
        // Privacy guard: only grab while WE have focus, so an overlapping
        // foreign window can never be captured. A modal dialog of OURS
        // takes activation away from the main window, which is why this
        // used to skip capture AND the state poll for a modal's entire
        // lifetime — the recorder went blind exactly when a dialog bug was
        // on screen. Our own active modal counts as us; a foreign app with
        // focus still suppresses capture, because then neither the main
        // window nor our modal is the active window.
        if (!d->window)
            return;
        QWidget *modal = QApplication::activeModalWidget();
        const bool weHaveFocus = d->window->isActiveWindow()
            || (modal && modal->isActiveWindow());
        if (!weHaveFocus)
            return;
        captureNow();
        logState(QStringLiteral("statePoll"));
    });

    d->probeTimer.setInterval(10);
    connect(&d->probeTimer, &QTimer::timeout, this, [this] {
        const qint64 now = d->probeClock.elapsed();
        d->probeMaxGap = qMax(d->probeMaxGap, double(now - d->probeLast));
        d->probeLast = now;
        d->watchdog.beat(); // the main thread runs (round FR)
    });
    d->perfSampleTimer.setInterval(1000);
    connect(&d->perfSampleTimer, &QTimer::timeout, this, [this] {
        QJsonObject o;
        o.insert(QLatin1String("maxGapMs"), d->probeMaxGap);
        o.insert(QLatin1String("workingSetMB"), workingSetMB());
        o.insert(QLatin1String("paints"), d->paintCount);
        d->probeMaxGap = 0.0;
        d->paintCount = 0;
        enqueue(QStringLiteral("perf"), o);
    });
    d->cameraTimer.setInterval(150); // cheap: a handful of doubles
    connect(&d->cameraTimer, &QTimer::timeout, this,
            [this] { checkCamera(); });

    // QUITTING WHILE RECORDING (2026-10-31): end the session as the app
    // quits, while the window and the application are still whole - the
    // session gets its sessionEnd and summary like any stop. (The recorder
    // is the application's child, so without this it was stopped from
    // ~QCoreApplication, after qApp was already null: a crash on quit.)
    if (QCoreApplication *app = QCoreApplication::instance())
        connect(app, &QCoreApplication::aboutToQuit, this, [this] { stopRecording(); });
}

Recorder::~Recorder()
{
    if (d->recording)
        stopRecording();
    d->thread.quit();
    d->thread.wait(3000);
    delete d->worker;
    delete d;
}

void Recorder::initialize(QWidget *window, const HostInfo &info)
{
    d->window = window;
    d->info = info;
}

void Recorder::setStateProvider(std::function<QVariantMap()> provider)
{
    d->stateProvider = std::move(provider);
}

void Recorder::setCameraProvider(std::function<QVariantMap()> provider)
{
    d->cameraProvider = std::move(provider);
}

void Recorder::setPressClassifier(
    std::function<QVariantMap(QWidget *, const QPoint &)> classifier)
{
    d->pressClassifier = std::move(classifier);
}

// Compare the live camera snapshot to the last one; on ANY change emit a
// cameraChange record carrying before/after, the most recent input event
// (stale or absent input = programmatic change), and explicit DEGENERATE
// flags so a broken transform is visible in the log, not inferred.
void Recorder::checkCamera()
{
    if (!d->recording || !d->cameraProvider)
        return;
    const QVariantMap now = d->cameraProvider();
    if (now == d->lastCamera)
        return;
    QJsonObject o;
    o.insert(QLatin1String("before"),
             QJsonObject::fromVariantMap(d->lastCamera));
    o.insert(QLatin1String("after"), QJsonObject::fromVariantMap(now));
    o.insert(QLatin1String("lastInput"), d->lastInput);
    QStringList degenerate;
    const double zoom = now.value(QStringLiteral("zoom")).toDouble();
    const double scalePx =
        now.value(QStringLiteral("scalePx"), 1.0).toDouble();
    if (!(zoom > 0.0) || !qIsFinite(zoom))
        degenerate << QStringLiteral("zoom<=0-or-nonfinite");
    if (!(scalePx > 0.0) || !qIsFinite(scalePx))
        degenerate << QStringLiteral("scale<=0-or-nonfinite");
    if (now.contains(QStringLiteral("visW"))) {
        const QRect vis(now.value(QStringLiteral("visX")).toInt(),
                        now.value(QStringLiteral("visY")).toInt(),
                        now.value(QStringLiteral("visW")).toInt(),
                        now.value(QStringLiteral("visH")).toInt());
        const QRect canvasR(0, 0,
                            now.value(QStringLiteral("canvasW")).toInt(),
                            now.value(QStringLiteral("canvasH")).toInt());
        if (vis.isEmpty())
            degenerate << QStringLiteral("empty-visible-rect");
        else if (!canvasR.isEmpty() && !vis.intersects(canvasR))
            degenerate << QStringLiteral("visible-rect-misses-canvas");
    }
    if (now.value(QStringLiteral("paperOnScreen")).isValid()
        && !now.value(QStringLiteral("paperOnScreen")).toBool())
        degenerate << QStringLiteral("paper-off-screen");
    if (!degenerate.isEmpty())
        o.insert(QLatin1String("DEGENERATE"),
                 degenerate.join(QLatin1Char(',')));
    d->lastCamera = now;
    enqueue(QStringLiteral("cameraChange"), o);
}

bool Recorder::isRecording() const { return d->recording; }
QString Recorder::sessionDir() const { return d->sessionDir; }
QAction *Recorder::toggleAction() { return d->toggle; }
QAction *Recorder::markAction() { return d->mark; }

QWidget *Recorder::indicatorWidget()
{
    if (!d->indicator) {
        d->indicator = new RecIndicator;
        // A RECREATED indicator (the previous one died with the window that
        // held it) must come up in the state the recorder is in, not blank.
        d->indicator->setInteractive(d->indicatorInteractive,
                                     [this] { toggleRecording(); });
        if (d->recording)
            d->indicator->setActive(true);
    }
    return d->indicator;
}

void Recorder::setIndicatorInteractive(bool on)
{
    d->indicatorInteractive = on;
    if (d->indicator)
        d->indicator->setInteractive(on, [this] { toggleRecording(); });
}

bool Recorder::indicatorInteractive() const { return d->indicatorInteractive; }

void Recorder::setOutputRoot(const QString &dir) { d->outputRoot = dir; }
void Recorder::setCaptureIntervalMs(int ms)
{
    d->intervalMs = qMax(50, ms);
    d->shotTimer.setInterval(d->intervalMs);
}
void Recorder::setImageFormat(const QString &fm) { d->format = fm; }
void Recorder::setDownscaleFactor(int f) { d->downscale = qMax(1, f); }
void Recorder::setSessionCapMB(int mb) { d->capMB = qMax(1, mb); }
void Recorder::setFreezeKeepMsForTest(double ms) { d->worker->pinMs = ms > 0.0 ? ms : 5000.0; }
int Recorder::freezesForTest() const { return d->watchdog.freezesForTest(); }
int Recorder::freezeSamplesForTest() const { return d->watchdog.samplesForTest(); }
void Recorder::setQueueCapacity(int records)
{
    d->queueCap = qMax(16, records);
}

void Recorder::toggleRecording()
{
    if (d->recording)
        stopRecording();
    else
        startRecording();
}

void Recorder::startRecording()
{
    if (d->recording || !d->window)
        return;
    const QString stamp = QDateTime::currentDateTime().toString(
        QStringLiteral("yyyyMMdd-HHmmss"));
    d->sessionDir = d->outputRoot + QLatin1Char('/') + stamp;
    // A folder that cannot be made or written records nothing - refuse, and
    // let the host say why, rather than "record" into nowhere.
    {
        QFile probe(d->sessionDir + QStringLiteral("/system.txt"));
        if (!QDir().mkpath(d->sessionDir + QStringLiteral("/screenshots"))
            || !probe.open(QIODevice::WriteOnly)) {
            const QString folder = d->sessionDir;
            d->sessionDir.clear();
            emit recordingRefused(folder);
            return;
        }
    }

    d->worker->imageFormat = d->format;
    d->worker->buildConfig = d->info.buildConfig;
    d->worker->downscale = d->downscale;
    d->worker->capBytes = qint64(d->capMB) * 1024 * 1024;
    d->worker->capacity = d->queueCap;
    d->worker->droppedRecords = 0;
    d->worker->droppedShots = 0;
    QMetaObject::invokeMethod(d->worker, "open", Qt::QueuedConnection,
                              Q_ARG(QString, d->sessionDir));

    writeSystemInfo();

    d->clock.start();
    d->seq = 0;
    d->recording = true;
    d->probeClock.start();
    d->probeLast = 0;
    d->probeMaxGap = 0.0;
    d->paintCount = 0;
    qApp->installEventFilter(this);
    d->previousHandler = qInstallMessageHandler(messageHandler);
    d->shotTimer.start();
    d->probeTimer.start();
    d->perfSampleTimer.start();
    d->lastCamera.clear();
    d->lastInput = QJsonObject();
    if (d->cameraProvider) {
        d->lastCamera = d->cameraProvider();
        enqueue(QStringLiteral("cameraInitial"),
                QJsonObject::fromVariantMap(d->lastCamera));
        d->cameraTimer.start();
    }
    d->toggle->setChecked(true);
    d->toggle->setText(QStringLiteral("Stop Recording (TEMP dev tool)"));
    d->mark->setEnabled(true);
    if (d->indicator)
        d->indicator->setActive(true);
    d->openModals.clear();
    enqueue(QStringLiteral("sessionStart"), {});
    d->lastTitle.clear();
    logTitle();
    logState(QStringLiteral("stateInitial"));
    captureNow();
    // The freeze watchdog watches this thread from now on; its records go through the same queue.
    d->watchdog.start([this](const QString &type, const QJsonObject &o) { enqueue(type, o); },
                      [this] { return double(d->clock.nsecsElapsed()) / 1e6; });
}

// THE WINDOW'S TITLE as the user sees it (round FR): Qt's "[*]" is the star while the window is marked modified, and
// nothing when it is not. Logged when the recording starts and whenever it changes.
void Recorder::logTitle()
{
    if (!d->window || !d->recording)
        return;
    QString title = d->window->windowTitle();
    title.replace(QStringLiteral("[*]"), d->window->isWindowModified() ? QStringLiteral("*") : QString());
    if (title == d->lastTitle)
        return;
    d->lastTitle = title;
    QJsonObject o;
    o.insert(QLatin1String("title"), title);
    o.insert(QLatin1String("modified"), d->window->isWindowModified());
    enqueue(QStringLiteral("windowTitle"), o);
}

void Recorder::stopRecording()
{
    if (!d->recording)
        return;
    d->watchdog.stop(); // its last records land before sessionEnd
    enqueue(QStringLiteral("sessionEnd"), {});
    d->recording = false;
    // Reached from ~Recorder during ~QCoreApplication too (an application
    // destroyed without its loop quitting): qApp is null by then.
    if (QCoreApplication *app = QCoreApplication::instance())
        app->removeEventFilter(this);
    qInstallMessageHandler(d->previousHandler);
    d->previousHandler = nullptr;
    d->shotTimer.stop();
    d->probeTimer.stop();
    d->perfSampleTimer.stop();
    d->cameraTimer.stop();
    d->toggle->setChecked(false);
    d->toggle->setText(QStringLiteral("Start Recording (TEMP dev tool)"));
    d->mark->setEnabled(false);
    if (d->indicator)
        d->indicator->setActive(false);
    // Drain EVERYTHING buffered before returning: no record is lost on a
    // graceful stop.
    QSemaphore done;
    RecorderWorker *worker = d->worker;
    const double duration = double(d->clock.elapsed());
    if (!QCoreApplication::instance() || QCoreApplication::closingDown()) {
        // The application is being destroyed (quit with no event loop, or
        // ~QCoreApplication deleting its children): a queued finish would
        // never be delivered and this wait would never end. Stop the
        // worker's thread and finish here.
        d->thread.quit();
        d->thread.wait(3000);
        worker->finishStopped(duration);
    } else {
        QMetaObject::invokeMethod(
            d->worker, [worker, duration, &done] { worker->finish(duration, &done); },
            Qt::QueuedConnection);
        done.acquire();
    }
    d->sessionDir.clear();
}

void Recorder::markIssue(const QString &note)
{
    if (!d->recording)
        return;
    QJsonObject o;
    if (!note.isEmpty())
        o.insert(QLatin1String("note"), note);
    // Markers bypass the queue bound: they must never be dropped.
    Record r;
    r.seq = ++d->seq;
    r.t = double(d->clock.nsecsElapsed()) / 1e6;
    r.type = QStringLiteral("marker");
    r.data = o;
    {
        QMutexLocker lock(&d->worker->mutex);
        d->worker->queue.append(r);
    }
    logState(QStringLiteral("stateAtMarker"));
    captureNow(); // immediate capture, regardless of the interval
    if (d->indicator)
        d->indicator->flashMarker();
}

void Recorder::captureNow()
{
    if (!d->window)
        return;
    QScreen *screen = d->window->screen();
    if (!screen)
        return;
    // Grab the SCREEN REGION the application window occupies (not the
    // window's own surface: on Windows a per-window grab excludes the
    // app's OTHER top-level windows — the floating tool bars this tool
    // exists to observe). Bounded to the app window's frame, never the
    // desktop or other screens; the active-window gate above keeps foreign
    // windows out of the region in practice (an always-on-top foreign
    // window overlapping the app is the one residual caveat).
    QRect fg = d->window->frameGeometry();
    // A modal dialog is normally centred ON the app window, so the app
    // frame already contains it and the captured region — and therefore the
    // privacy bound — is unchanged. Only when a dialog has been dragged
    // clear of the window (now possible: the frameless dialogs drag by
    // their header, and can cross monitors) is the region extended to
    // include it, because a capture that cannot see the dialog is useless
    // for the dialog bugs this exists to catch. Extending costs nothing:
    // the grab is a fixed ~16.6 ms regardless of region size (measured).
    // A modal on ANOTHER screen is captured only as far as this screen
    // reaches — noted in the record via "modalClipped".
    bool modalOutside = false, modalClipped = false;
    if (QWidget *modal = QApplication::activeModalWidget()) {
        const QRect mf = modal->frameGeometry();
        if (!fg.contains(mf)) {
            modalOutside = true;
            fg = fg.united(mf);
            modalClipped = modal->screen() != screen;
        }
    }
    const QRect sg = screen->geometry();
    fg = fg.intersected(sg); // never grab beyond this screen
    if (fg.isEmpty())
        return;
    const QPixmap shot =
        screen->grabWindow(0, fg.x() - sg.x(), fg.y() - sg.y(), fg.width(),
                           fg.height());
    if (modalOutside) {
        QJsonObject o;
        o.insert(QLatin1String("region"),
                 QStringLiteral("%1,%2 %3x%4").arg(fg.x()).arg(fg.y())
                     .arg(fg.width()).arg(fg.height()));
        o.insert(QLatin1String("modalClipped"), modalClipped);
        enqueue(QStringLiteral("captureRegionExtended"), o);
    }
    if (shot.isNull())
        return;
    const double t = double(d->clock.nsecsElapsed()) / 1e6;
    QMutexLocker lock(&d->worker->mutex);
    if (d->worker->shotQueue.size() >= 8) {
        ++d->worker->droppedShots;
        return;
    }
    d->worker->shotQueue.append({t, shot.toImage()});
}

void Recorder::logState(const QString &type)
{
    QJsonObject o;
    if (d->stateProvider)
        o = QJsonObject::fromVariantMap(d->stateProvider());
    // MODAL CONTEXT. A recording could show that a dialog interaction ran
    // but never what it was SEEDED with or what it would paint, which is
    // exactly what a "the values look blank" report needs. The identity and
    // geometry below need no host knowledge; the values come from an
    // OPTIONAL invokable the dialog may implement
    // (Q_INVOKABLE QVariantMap devrecState() const), so the recorder stays
    // host-agnostic and any dialog opts in with a few lines.
    if (QWidget *modal = QApplication::activeModalWidget()) {
        const QRect mf = modal->frameGeometry();
        o.insert(QLatin1String("modal.class"),
                 QString::fromLatin1(modal->metaObject()->className()));
        o.insert(QLatin1String("modal.name"), modal->objectName());
        describeModal(modal, o, QStringLiteral("modal."));
        o.insert(QLatin1String("modal.geom"),
                 QStringLiteral("%1,%2 %3x%4").arg(mf.x()).arg(mf.y())
                     .arg(mf.width()).arg(mf.height()));
        o.insert(QLatin1String("modal.appModal"),
                 modal->windowModality() == Qt::ApplicationModal);
        if (d->window)
            o.insert(QLatin1String("modal.insideApp"),
                     d->window->frameGeometry().contains(mf));
        // Only when the dialog implements it: invokeMethod on a dialog
        // that does not warns "No such method" on every poll.
        QVariantMap hostState;
        if (modal->metaObject()->indexOfMethod("devrecState()") >= 0
            && QMetaObject::invokeMethod(modal, "devrecState",
                                      Qt::DirectConnection,
                                      Q_RETURN_ARG(QVariantMap, hostState))) {
            for (auto it = hostState.cbegin(); it != hostState.cend(); ++it)
                o.insert(QLatin1String("modal.") + it.key(),
                         QJsonValue::fromVariant(it.value()));
        }
    } else if (!d->stateProvider) {
        return; // nothing to say
    }
    enqueue(type, o);
}

// Every visible top-level of OURS, with geometry, whether it overlaps the
// modal, and its z-order — the record that would have named an obscuring
// floating panel instead of costing an investigation. Overlap alone only
// proves adjacency; the z-index says which one is actually in front.
QJsonArray Recorder::topLevelAudit(const QRect &modalRect) const
{
    QHash<WId, int> zIndex; // lower = closer to the front
#ifdef Q_OS_WIN
    int idx = 0;
    for (HWND h = GetTopWindow(nullptr); h; h = GetWindow(h, GW_HWNDNEXT))
        zIndex.insert(reinterpret_cast<WId>(h), idx++);
#endif
    QJsonArray arr;
    for (QWidget *w : QApplication::topLevelWidgets()) {
        if (!w->isVisible())
            continue;
        const QRect g = w->frameGeometry();
        QJsonObject o;
        o.insert(QLatin1String("w"), widgetLabel(w));
        o.insert(QLatin1String("geom"),
                 QStringLiteral("%1,%2 %3x%4").arg(g.x()).arg(g.y())
                     .arg(g.width()).arg(g.height()));
        o.insert(QLatin1String("overlapsModal"),
                 !modalRect.isNull() && g.intersects(modalRect));
        // windowHandle() rather than winId(): asking a non-native widget
        // for winId() would CREATE a native window — the recorder must not
        // change what it measures. A shown top-level already has one.
        const int z = w->windowHandle()
            ? zIndex.value(w->windowHandle()->winId(), -1) : -1;
        o.insert(QLatin1String("z"), z);
        arr.append(o);
    }
    return arr;
}

void Recorder::enqueue(const QString &type, const QJsonObject &data)
{
    Record r;
    r.seq = ++d->seq;
    r.t = d->clock.isValid() ? double(d->clock.nsecsElapsed()) / 1e6 : 0.0;
    r.type = type;
    r.data = data;
    QMutexLocker lock(&d->worker->mutex);
    if (d->worker->queue.size() >= d->worker->capacity) {
        ++d->worker->droppedRecords; // drop-NEWEST, counted, never silent
        return;
    }
    d->worker->queue.append(r);
}

bool Recorder::eventFilter(QObject *object, QEvent *event)
{
    // ACTIONS (2026-10-26, after the second 1B hand test: an undo by Ctrl+Z
    // left no trace). A key claimed by a QAction or QShortcut never arrives
    // as a KeyPress, and its QShortcutEvent goes to the action - not a
    // widget - so the widget-only path below never saw it. Every shortcut
    // that fires is logged as "action" (with the action's text), and every
    // menu, the first time it is shown, reports its triggered actions too.
    if (event->type() == QEvent::Show)
        if (auto *menu = qobject_cast<QMenu *>(object)) {
            hookMenu(menu);
            d->menuShownSince = true; // a firing from a menu may follow (see logAction)
        }
    // A menu item is logged as the release (or Enter) that ACTIVATES it -
    // before it runs, so the host's words (setActionDetailProvider) say what
    // it is about to do; the menu's own triggered relay then finds it
    // logged. A release on a separator, a submenu or a disabled item
    // activates nothing and logs nothing.
    if (d->recording && (event->type() == QEvent::MouseButtonRelease
                         || event->type() == QEvent::KeyPress))
        if (auto *menu = qobject_cast<QMenu *>(object)) {
            QAction *action = nullptr;
            if (event->type() == QEvent::MouseButtonRelease) {
                action = menu->actionAt(
                    static_cast<QMouseEvent *>(event)->position().toPoint());
            } else {
                const int key = static_cast<QKeyEvent *>(event)->key();
                if (key == Qt::Key_Return || key == Qt::Key_Enter)
                    action = menu->activeAction();
            }
            if (action && action->isEnabled() && !action->isSeparator()
                && !action->menu())
                logAction(action, action->shortcut().toString(QKeySequence::PortableText),
                          QStringLiteral("menu"));
        }
    if (d->recording && event->type() == QEvent::Shortcut
        && !object->isWidgetType()) {
        const QString key = static_cast<QShortcutEvent *>(event)->key()
                                .toString(QKeySequence::PortableText);
        if (auto *action = qobject_cast<QAction *>(object)) {
            logAction(action, key, QStringLiteral("shortcut"));
        } else {
            QJsonObject o; // a QShortcut: its key and its name
            o.insert(QLatin1String("via"), QStringLiteral("shortcut"));
            o.insert(QLatin1String("key"), key);
            o.insert(QLatin1String("object"),
                     object->objectName().isEmpty()
                         ? QString::fromLatin1(object->metaObject()->className())
                         : object->objectName());
            enqueue(QStringLiteral("action"), o);
        }
    }
    if (!d->recording || !object->isWidgetType())
        return false;
    const QEvent::Type t = event->type();
    if (t == QEvent::Paint) {
        if (object == d->window)
            ++d->paintCount;
        return false;
    }
    if ((t == QEvent::WindowTitleChange || t == QEvent::ModifiedChange) && object == d->window) {
        logTitle(); // round FR: the title as the user sees it, star included
        return false;
    }
    // EACH BOX ONCE (round FR). A box blocking a window that has heard of it already is not logged again (it counts
    // the windows it blocked); and an unblock closes, once each, the boxes no longer in Qt's list of modal windows -
    // innermost first - and nothing when the box under it is still open.
    if (t == QEvent::WindowBlocked && static_cast<QWidget *>(object)->isWindow()) {
        QWidget *modal = QApplication::activeModalWidget();
        for (auto &m : d->openModals)
            if (modal && m.modal == modal) {
                ++m.blocked;
                return false;
            }
    } else if (t == QEvent::WindowUnblocked && static_cast<QWidget *>(object)->isWindow()) {
        QWidget *now = QApplication::activeModalWidget();
        int keep = 0;
        for (int i = d->openModals.size() - 1; i >= 0; --i)
            if (now && d->openModals.at(i).modal == now) {
                keep = i + 1;
                break;
            }
        for (int i = d->openModals.size() - 1; i >= keep; --i) {
            const RecorderPrivate::OpenModal &m = d->openModals.at(i);
            QJsonObject o;
            o.insert(QLatin1String("w"), widgetLabel(object));
            o.insert(QLatin1String("modal"), m.cls);
            o.insert(QLatin1String("title"), m.title);
            o.insert(QLatin1String("blocked"), m.blocked);
            // The message box has already recorded the button that closed it (or none: Escape / the close box fall
            // to its escape button, which Qt also reports as clicked; a close with no escape button reads "", with
            // the dialog's result code beside it).
            if (QMessageBox *box = m.box) {
                QAbstractButton *clicked = box->clickedButton();
                o.insert(QLatin1String("closedBy"),
                         clicked ? clicked->text().remove(QLatin1Char('&')) : QString());
                o.insert(QLatin1String("result"), box->result());
            }
            enqueue(QStringLiteral("modalClose"), o);
        }
        d->openModals.resize(keep);
        return false;
    }
    const QString name = eventName(t);
    if (t == QEvent::KeyRelease)
        d->keyChain = nullptr;
    if (name.isEmpty())
        return false;
    auto *w = static_cast<QWidget *>(object);
    if (t == QEvent::KeyPress) {
        // Once per press: the same event object is delivered up the
        // parent chain until a widget accepts it.
        if (d->keyChain == event)
            return false;
        d->keyChain = event;
        if (isTextField(w) || isTextField(QApplication::focusWidget()))
            return false; // never while a text field has the focus
        if (!isLoggedKey(static_cast<QKeyEvent *>(event)))
            return false;
    }
    // WINDOW-SCOPED events belong to the WINDOW, but Qt delivers them to
    // every widget inside it — so without this filter one modal dialog
    // opening produced 388 "modalOpen" records (one per button, label and
    // scrollbar), each running a full desktop z-order walk, and one window
    // activation produced a comparable burst. Geometry and visibility churn
    // were already filtered here; blocking and activation were not, and the
    // activation noise sat in HANDOFF for two days being read as noise
    // rather than as this same defect.
    if ((t == QEvent::Move || t == QEvent::Resize || t == QEvent::Show
         || t == QEvent::Hide || t == QEvent::WindowBlocked
         || t == QEvent::WindowUnblocked || t == QEvent::WindowActivate
         || t == QEvent::WindowDeactivate)
        && !w->isWindow())
        return false;

    QJsonObject o;
    o.insert(QLatin1String("w"), widgetLabel(w));
    switch (t) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseMove: {
        auto *e = static_cast<QMouseEvent *>(event);
        o.insert(QLatin1String("x"), e->position().x());
        o.insert(QLatin1String("y"), e->position().y());
        o.insert(QLatin1String("gx"), e->globalPosition().x());
        o.insert(QLatin1String("gy"), e->globalPosition().y());
        o.insert(QLatin1String("btn"), int(e->button()));
        o.insert(QLatin1String("btns"), int(e->buttons()));
        o.insert(QLatin1String("mods"), int(e->modifiers()));
        if (t == QEvent::MouseButtonPress && w->isWindow()) {
            // Grab-acceptance classification + frame tracking, so a
            // motionless press-and-hold is unambiguous at release.
            if (d->pressClassifier) {
                const QVariantMap c =
                    d->pressClassifier(w, e->position().toPoint());
                for (auto it = c.cbegin(); it != c.cend(); ++it)
                    o.insert(it.key(), QJsonValue::fromVariant(it.value()));
            }
            d->pressedWindow = w;
            d->pressedFramePos = w->frameGeometry().topLeft();
        } else if (t == QEvent::MouseButtonRelease
                   && d->pressedWindow == w) {
            const QPoint delta =
                w->frameGeometry().topLeft() - d->pressedFramePos;
            o.insert(QLatin1String("frameDx"), delta.x());
            o.insert(QLatin1String("frameDy"), delta.y());
            o.insert(QLatin1String("dragMoved"), !delta.isNull());
            d->pressedWindow = nullptr;
        }
        break;
    }
    case QEvent::Wheel: {
        auto *e = static_cast<QWheelEvent *>(event);
        o.insert(QLatin1String("x"), e->position().x());
        o.insert(QLatin1String("y"), e->position().y());
        o.insert(QLatin1String("angleX"), e->angleDelta().x());
        o.insert(QLatin1String("angleY"), e->angleDelta().y());
        o.insert(QLatin1String("pixelX"), e->pixelDelta().x());
        o.insert(QLatin1String("pixelY"), e->pixelDelta().y());
        o.insert(QLatin1String("inverted"), e->inverted());
        o.insert(QLatin1String("mods"), int(e->modifiers()));
        break;
    }
    case QEvent::KeyPress: {
        // The key and its modifiers as a portable name ("Ctrl+Z", "Del",
        // "F5"); never the event's text.
        auto *e = static_cast<QKeyEvent *>(event);
        o.insert(QLatin1String("key"), e->key());
        o.insert(QLatin1String("mods"), int(e->modifiers()));
        o.insert(QLatin1String("name"),
                 QKeySequence(e->keyCombination()).toString(QKeySequence::PortableText));
        o.insert(QLatin1String("autoRepeat"), e->isAutoRepeat());
        break;
    }
    case QEvent::Shortcut: {
        // A key claimed by a shortcut never arrives as a KeyPress; the
        // sequence says which one it was.
        auto *e = static_cast<QShortcutEvent *>(event);
        o.insert(QLatin1String("seq"), e->key().toString(QKeySequence::PortableText));
        break;
    }
    case QEvent::TabletPress:
    case QEvent::TabletRelease:
    case QEvent::TabletMove: {
        auto *e = static_cast<QTabletEvent *>(event);
        o.insert(QLatin1String("x"), e->position().x());
        o.insert(QLatin1String("y"), e->position().y());
        o.insert(QLatin1String("pressure"), e->pressure());
        o.insert(QLatin1String("tiltX"), e->xTilt());
        o.insert(QLatin1String("tiltY"), e->yTilt());
        o.insert(QLatin1String("rotation"), e->rotation());
        o.insert(QLatin1String("btns"), int(e->buttons()));
        break;
    }
    // Move/Resize/Show carry the FULL frame rect, not just the half each
    // event happens to be about: a panel that moves while a modal is open
    // is otherwise untraceable after the fact — you can see THAT it moved
    // but never to where, so overlap can never be reconstructed. Show is
    // included so a window that never moves still has a geometry on record.
    case QEvent::Move:
    case QEvent::Resize:
    case QEvent::Show: {
        const QRect g = w->frameGeometry();
        o.insert(QLatin1String("x"), w->x());
        o.insert(QLatin1String("y"), w->y());
        o.insert(QLatin1String("wd"), w->width());
        o.insert(QLatin1String("ht"), w->height());
        o.insert(QLatin1String("geom"),
                 QStringLiteral("%1,%2 %3x%4").arg(g.x()).arg(g.y())
                     .arg(g.width()).arg(g.height()));
        break;
    }
    case QEvent::WindowBlocked: {
        // A modal just blocked this window - the first to hear of it (each box once, round FR): enumerate every
        // visible top-level with geometry, modal overlap and z-order, and snapshot the modal's own state in the
        // same breath.
        QRect modalRect;
        if (QWidget *modal = QApplication::activeModalWidget()) {
            modalRect = modal->frameGeometry();
            o.insert(QLatin1String("modal"),
                     QString::fromLatin1(modal->metaObject()->className()));
            o.insert(QLatin1String("modalGeom"),
                     QStringLiteral("%1,%2 %3x%4").arg(modalRect.x())
                         .arg(modalRect.y()).arg(modalRect.width())
                         .arg(modalRect.height()));
            describeModal(modal, o, QString());
            RecorderPrivate::OpenModal m;
            m.modal = modal;
            m.box = qobject_cast<QMessageBox *>(modal);
            m.cls = QString::fromLatin1(modal->metaObject()->className());
            m.title = modal->windowTitle();
            m.blocked = 1;
            d->openModals.append(m);
        }
        o.insert(QLatin1String("topLevels"), topLevelAudit(modalRect));
        break;
    }
    default:
        break;
    }
    // Remember the input for camera-change attribution, then re-check the
    // camera right after inputs that can move it (wheel, press, release).
    if (t != QEvent::MouseMove && t != QEvent::TabletMove) {
        QJsonObject li;
        li.insert(QLatin1String("type"), name);
        li.insert(QLatin1String("w"), o.value(QLatin1String("w")));
        li.insert(QLatin1String("t"),
                  double(d->clock.nsecsElapsed()) / 1e6);
        d->lastInput = li;
    }
    enqueue(name, o);
    // A modal just opened: capture and poll state IMMEDIATELY rather than
    // waiting up to a full interval — the dialog's opening appearance and
    // its seeded values are the evidence a dialog report needs. (Once per box:
    // a box already logged returned above.)
    if (t == QEvent::WindowBlocked) {
        captureNow();
        logState(QStringLiteral("statePoll"));
    }
    if (t == QEvent::Wheel || t == QEvent::MouseButtonRelease
        || t == QEvent::MouseButtonPress || t == QEvent::Shortcut
        || t == QEvent::KeyPress)
        checkCamera();
    return false; // observe only — never consume, never perturb routing
}

void Recorder::writeSystemInfo()
{
    QFile f(d->sessionDir + QStringLiteral("/system.txt"));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
        return;
    QTextStream ts(&f);
    ts << "app: " << d->info.appName << " " << d->info.appVersion << "\n";
    ts << "build: " << d->info.buildConfig << "\n";
    ts << "git: " << d->info.gitHead << "\n";
    ts << "built: " << d->info.buildStamp << "\n";
    ts << "os: " << QSysInfo::prettyProductName() << " ("
       << QSysInfo::kernelVersion() << ")\n";
    ts << "qt: " << QLatin1String(qVersion()) << "\n";
    const auto screens = QGuiApplication::screens();
    ts << "screens: " << screens.size() << "\n";
    for (QScreen *s : screens)
        ts << "  " << s->name() << " " << s->geometry().width() << "x"
           << s->geometry().height() << " @" << s->geometry().x() << ","
           << s->geometry().y() << " dpr=" << s->devicePixelRatio() << "\n";
#ifdef Q_OS_WIN
    QProcess gpu;
    gpu.start(QStringLiteral("wmic"),
              {QStringLiteral("path"), QStringLiteral("win32_VideoController"),
               QStringLiteral("get"), QStringLiteral("name")});
    if (gpu.waitForFinished(1500))
        ts << "gpu: "
           << QString::fromLocal8Bit(gpu.readAllStandardOutput())
                  .simplified()
           << "\n";
#endif
}

// Message handler: forwards to the previous handler after recording.
static void messageHandler(QtMsgType type, const QMessageLogContext &ctx,
                           const QString &message)
{
    if (s_instance && s_instance->isRecording()
        && (type == QtWarningMsg || type == QtCriticalMsg
            || type == QtFatalMsg)) {
        QJsonObject o;
        o.insert(QLatin1String("level"),
                 type == QtWarningMsg
                     ? QStringLiteral("warning")
                     : (type == QtCriticalMsg ? QStringLiteral("critical")
                                              : QStringLiteral("fatal")));
        o.insert(QLatin1String("msg"), message);
        if (ctx.file)
            o.insert(QLatin1String("src"),
                     QStringLiteral("%1:%2").arg(QLatin1String(ctx.file))
                         .arg(ctx.line));
        // Route through the public-ish enqueue via a queued call is
        // unnecessary: the handler can run on any thread, and enqueue only
        // touches the mutex-guarded queue and atomics — thread-safe here.
        static_cast<Recorder *>(s_instance)->enqueueFromHandler(o);
    }
    if (s_instance && s_instance->d_previousHandler())
        s_instance->d_previousHandler()(type, ctx, message);
}

void Recorder::enqueueFromHandler(const QJsonObject &o)
{
    enqueue(QStringLiteral("qtMessage"), o);
}

void Recorder::logEvent(const QString &type, const QVariantMap &data)
{
    enqueue(type, QJsonObject::fromVariantMap(data));
}

void Recorder::logUnsaved(const QVariantMap &data)
{
    // The stack from the caller up (this function left out), unnamed: the names are looked up by the writer, off the
    // app's thread (the first look loads the app's symbols, which takes a while). The exe's file name goes with it, to
    // tell the app's own frames - read here, on the app's thread; the writer takes both out.
    QJsonObject o = QJsonObject::fromVariantMap(data);
    o.insert(QLatin1String("addresses"), QJsonArray::fromStringList(callStackHere(1)));
    o.insert(QLatin1String("exe"), QFileInfo(QCoreApplication::applicationFilePath()).fileName());
    enqueue(QStringLiteral("unsaved"), o);
}

void Recorder::hookMenu(QMenu *menu)
{
    if (menu->property("devrecHooked").toBool())
        return;
    menu->setProperty("devrecHooked", true);
    connect(menu, &QMenu::triggered, this, [this, menu](QAction *action) {
        // Qt relays a submenu's click to its parent menus with the action's
        // pointer even when the click DELETED the action (File > Open Recent
        // rebuilt its menu under the click: the 2A hand test's crash). Read
        // only an action still in this menu's tree - found by comparing
        // pointers, never by touching the one relayed.
        if (d->recording && action && menuTreeHolds(menu, action))
            logAction(action, action->shortcut().toString(QKeySequence::PortableText),
                      QStringLiteral("menu"), true);
    });
}

bool Recorder::menuTreeHolds(QMenu *menu, QAction *action)
{
    for (QAction *a : menu->actions()) {
        if (a == action)
            return true;
        if (QMenu *sub = a->menu(); sub && sub != menu && menuTreeHolds(sub, action))
            return true;
    }
    return false;
}

void Recorder::logAction(QAction *action, const QString &key, const QString &via, bool relay)
{
    // ONCE PER FIRING, AND EVERY FIRING (round FR, the review of recording 20261210-091948). A key or a click that
    // fires an action is always logged, as it arrives. The menus holding the action then RELAY the same trigger
    // (QMenu::triggered): the menu itself at once, and its parent menus only after the action's own work has
    // returned (Qt's activateCausedStack: File > Export > MP4 Video... was relayed by File when its file dialog
    // closed, 40 s later, and the old 250 ms window logged it twice). So a relay of the action logged last is that
    // firing's own, unless a menu has been shown since - a new firing from a menu (a menu's letter key, which reaches
    // the recorder only as a relay) needs its menu shown first, and is logged. Until FR, any second log of one
    // action within 250 ms was dropped, and quick repeated presses of Ctrl+Z were lost with it.
    if (relay && d->lastAction == action && !d->menuShownSince)
        return; // the firing just logged, relayed by a menu holding it (or by its parent menus, after its work)
    d->lastAction = action;
    d->lastActionMs = QDateTime::currentMSecsSinceEpoch();
    d->menuShownSince = false;
    QJsonObject o;
    o.insert(QLatin1String("text"), action->text().remove(QLatin1Char('&')));
    o.insert(QLatin1String("via"), via);
    if (!key.isEmpty())
        o.insert(QLatin1String("key"), key);
    if (action->isCheckable())
        o.insert(QLatin1String("checked"), action->isChecked());
    if (d->actionDetail) {
        const QVariantMap extra = d->actionDetail(action);
        for (auto it = extra.cbegin(); it != extra.cend(); ++it)
            o.insert(it.key(), QJsonValue::fromVariant(it.value()));
    }
    enqueue(QStringLiteral("action"), o);
}

void Recorder::setActionDetailProvider(std::function<QVariantMap(QAction *)> provider)
{
    d->actionDetail = std::move(provider);
}

QtMessageHandler Recorder::d_previousHandler() const
{
    return d->previousHandler;
}

} // namespace devrec

#include "DevRecorder.moc"

#pragma once

// ============================================================================
// TEMPORARY DEVELOPER RECORDER — remove before release.
// Removal: delete app/src/devrecorder/ and the single
// "Developer recorder (TEMP)" block in app/CMakeLists.txt, plus the one
// guarded block in MainWindow.cpp. CMake option: SANKOTV_DEV_RECORDER.
// ============================================================================
//
// Self-contained bug-capture tool for intermittent, hard-to-reproduce UI
// issues (motivating case: the floating-toolbar Grab Control hang). While
// recording it captures, into ONE session folder per run:
//   screenshots/   app-window grabs (true screen content, so partial
//                  repaints and floating tool windows are visible)
//   events.jsonl   machine-readable log: mouse/tablet input, enter/leave,
//                  focus, activation, mouse grab/ungrab, top-level
//                  show/hide/move/resize, shortcuts, host state snapshots,
//                  Qt warnings/criticals, perf samples, Issue markers
//   system.txt     OS / Qt / screens / build info
//   summary.txt    human-readable digest: counts, markers with the last
//                  events before each, worst UI stalls, dropped counts
//
// MODULARITY: no dependency on any host-app type. The host provides a
// window to capture and (optionally) a state-snapshot callback returning
// key/value pairs. Depends only on QtCore/QtGui/QtWidgets — portable to any
// Qt6 widgets app.
//
// Host integration surface (all one-liners):
//   auto *rec = devrec::Recorder::instance();
//   rec->initialize(mainWindow, {"MyApp", "1.0", "Debug", "abc123"});
//   rec->setStateProvider([]{ return QVariantMap{...}; });
//   menu->addAction(rec->toggleAction());   // Ctrl+Shift+R
//   menu->addAction(rec->markAction());     // Ctrl+Shift+B (Issue Happened)
//   menuBar->setCornerWidget(rec->indicatorWidget());
//
// THREADING: the UI thread only enqueues small records and performs the
// (unavoidable, GUI-thread-only) QScreen::grabWindow; downscale, encoding,
// disk I/O, and summary generation run on a dedicated worker thread.
// Queues are bounded; overflow drops the NEWEST record (history before an
// issue is what matters), and every drop is counted and reported.
//
// PRIVACY: captures the application window's rect only — never the desktop
// or other screens — and skips capture while the app is not the active
// window (so other applications' windows cannot be caught overlapping it).
// Screenshots kept (round FR, 2026-12-12): the newest 400 MB of them - the
// oldest is deleted as a new one comes - plus every one from 5 s before a
// freeze to 5 s after it (until FR the capture stopped at 400 MB).
//
// THE FREEZE WATCHDOG (round FR; FreezeWatchdog.h): while recording, a
// thread of its own watches the main thread; blocked for more than 500 ms,
// its call stack is read every 250 ms and written as freezeStart /
// freezeSample / freezeEnd records, with the screenshot taken just before.

#include <QAction>
#include <QJsonArray>
#include <QJsonObject>
#include <QRect>
#include <QObject>
#include <QString>
#include <QVariantMap>
#include <QtLogging>

#include <functional>

class QWidget;
class QMenu;

namespace devrec {

struct HostInfo
{
    QString appName;
    QString appVersion;
    QString buildConfig; // "Debug" / "Release"
    QString gitHead;     // optional; captured at BUILD time, and suffixed
                         // "+dirty" when built from uncommitted work
    // When the BINARY was built. A build from a dirty tree is not any
    // commit, so the hash alone cannot tell you whether a recording
    // predates the work being investigated; this can.
    QString buildStamp;
};

class RecorderPrivate;

class Recorder : public QObject
{
    Q_OBJECT

public:
    static Recorder *instance();

    // Call once at startup. window = the top-level widget to capture.
    void initialize(QWidget *window, const HostInfo &info);

    // Optional: key/value snapshot of host state (current tool, brush
    // settings, ...), polled at the screenshot cadence and on markers.
    void setStateProvider(std::function<QVariantMap()> provider);

    // Optional: the host's CAMERA/VIEW state. Polled every 150 ms and
    // re-checked after every input event; a "cameraChange" record with
    // before/after values is emitted WHENEVER IT CHANGES, attributed to the
    // most recent input event ("lastInput" - a change with stale/no input
    // is programmatic). Degenerate states are flagged in the record itself:
    // non-finite/zero "scalePx" or "zoom", an empty visible rect
    // (visW/visH), or a visible rect (visX..) that does not intersect
    // canvasW/canvasH.
    void setCameraProvider(std::function<QVariantMap()> provider);

    // Optional: classifies a mouse press on a host widget (e.g. "grab
    // accepted on the floating-toolbar strip" vs "child button" vs
    // "outside"). Merged into every mousePress record; the matching
    // mouseRelease record gains dragMoved/frameDx/frameDy computed from the
    // pressed window's frame position, turning a motionless press-and-hold
    // into an unambiguous "grab accepted, hand never moved".
    void setPressClassifier(
        std::function<QVariantMap(QWidget *, const QPoint &)> classifier);

    bool isRecording() const;
    QString sessionDir() const; // empty when not recording

    // Ready-made UI: a checkable start/stop action (Ctrl+Shift+R), an
    // Issue Happened action (Ctrl+Shift+B, ApplicationShortcut so it works
    // mid-interaction without stealing focus), and a small menubar-corner
    // indicator (never a floating window, so it cannot interfere with the
    // floating toolbars under test).
    //
    // Both keys also work while one of the app's own MODAL dialogs is open:
    // the recorder attaches the two actions to each modal window as it is
    // shown (see ModalShortcutBridge). Native dialogs - the Windows file
    // pickers - are out of reach; mark just before or just after those.
    QAction *toggleAction();
    QAction *markAction();
    QWidget *indicatorWidget();
    // Make the indicator a CONTROL as well as a readout: it shows itself
    // while idle and a click starts or stops the recording. For a host
    // screen with no menu to start one from. Off by default, and off is
    // exactly the passive indicator - it paints nothing when idle and
    // ignores clicks.
    void setIndicatorInteractive(bool on);
    bool indicatorInteractive() const;

    // Configuration (persisted in QSettings under devrecorder/*; the
    // output directory can also be forced with SANKOTV_DEVREC_DIR).
    void setOutputRoot(const QString &dir);
    void setCaptureIntervalMs(int ms);      // default 500 (~2/second)
    void setImageFormat(const QString &fm); // "jpg" (default) or "png"
    void setDownscaleFactor(int f);         // default 2 (half resolution)
    void setSessionCapMB(int mb);           // default 400: the newest screenshots kept (round FR)
    void setQueueCapacity(int records);     // default 20000 (tests use tiny)
    // Round FR, for the checks: how long before and after a freeze its screenshots are kept (default 5000 ms), and
    // the watchdog's counts since the app started (freezes seen, stack samples taken).
    void setFreezeKeepMsForTest(double ms);
    int freezesForTest() const;
    int freezeSamplesForTest() const;

public slots:
    void startRecording();
    void stopRecording(); // drains every buffered record before returning
    void toggleRecording();
    // Timestamped Issue Happened marker + immediate capture + state
    // snapshot. Safe mid-interaction: changes no focus, grabs nothing.
    void markIssue(const QString &note = QString());

    // A host event of the app's own (Phase 1B: "shotCamEdit", one per shot
    // camera edit). Recorded only while recording, like every other event.
    void logEvent(const QString &type, const QVariantMap &data);
    // THE FIRST UNSAVED MARK (round 4E1b, the user's answer 8 of 2026-12-19: a "*" in the title that no input
    // explained). The host calls this when its document goes from saved to unsaved, with what it knows (the signal
    // that did it, the step); the record "unsaved" adds the call stack that led here - read on the calling thread as
    // bare addresses, named on the writer's thread: "frames" (all) and "appFrames" (the app's own, in order). A
    // developer tool like the rest of the recorder: it must not ship (BEFORE SELLING item 21).
    void logUnsaved(const QVariantMap &data);
    // The host's words for an action, merged into its "action" record (the
    // undo history's "Undo Move Camera" for Edit > Undo). Asked BEFORE the
    // action runs - for a shortcut and for a menu click alike - so it
    // describes what the action is about to do.
    void setActionDetailProvider(std::function<QVariantMap(QAction *)> provider);

    // Internal bridge for the installed Qt message handler (a free
    // function); not part of the host integration surface.
    void enqueueFromHandler(const QJsonObject &data);
    QtMessageHandler d_previousHandler() const;

signals:
    // A recording that could not start because its folder could not be
    // made or written (Windows' Controlled Folder Access blocks exactly
    // that in Documents, 2026-10-31). Nothing was recorded; the host says
    // why. `folder` is the session folder it tried.
    void recordingRefused(const QString &folder);

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    explicit Recorder(QObject *parent = nullptr);
    ~Recorder() override;

    void captureNow();
    void logState(const QString &type);
    void logTitle(); // round FR: the main window's title, when the recording starts and when it changes
    // Visible top-levels with geometry, modal overlap and z-order.
    QJsonArray topLevelAudit(const QRect &modalRect) const;
    void checkCamera();
    void enqueue(const QString &type, const QJsonObject &data);
    // Menu and shortcut actions ("action" records; see eventFilter).
    void hookMenu(QMenu *menu);
    // `action` is one of `menu`'s or one of its submenus' (pointers compared).
    static bool menuTreeHolds(QMenu *menu, QAction *action);
    // `relay`: a menu's relay of a trigger (QMenu::triggered), not the key or the click itself (round FR).
    void logAction(QAction *action, const QString &key, const QString &via, bool relay = false);
    void writeSystemInfo();

    RecorderPrivate *d;
};

} // namespace devrec

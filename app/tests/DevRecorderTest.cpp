// Tests for the TEMPORARY developer recorder (app/src/devrecorder/).
// Pattern follows SankoPaintPixelLock: a console exe, one PASS/FAIL line per
// check, exit code = failure count.
// Run: build/<config>/SankoDevRecorderTest.exe

#include "devrecorder/DevRecorder.h"
#include "SankoSettings.h"

#include <QApplication>
#include <QTimer>
#include <QVBoxLayout>
#include <QPushButton>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QFileDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QLabel>
#include <QAction>
#include <QMenu>
#include <QMouseEvent>

#include <QProcess>
#include <QTextStream>
#include <QFileInfo>
#include <QPixmap>
#include <QRandomGenerator>

#include <algorithm>
#include <cstdio>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#ifdef Q_OS_WIN
// ROUND FR (2026-12-12): blocks of the main thread the freeze watchdog must name - functions of this test's own,
// never inlined, waiting in Windows' Sleep as a thread waits on a lock or a driver. Two different bodies, so the
// linker's identical-code folding (/OPT:ICF) cannot make them one function.
static volatile int g_frBlocks = 0;
__declspec(noinline) void frWatchdogLongBlock(int ms)
{
    ++g_frBlocks;
    ::Sleep(DWORD(ms));
    ++g_frBlocks;
}
__declspec(noinline) void frWatchdogShortBlock(int ms)
{
    g_frBlocks += 2;
    ::Sleep(DWORD(ms));
    g_frBlocks -= 1;
}
// ROUND 4E1b (2026-12-19, the user's answer 8): two callers that mark a project unsaved, named in the record's stack. Work
// after the call keeps each frame on the stack (a call at the very end could be made a jump, the caller's frame gone).
__declspec(noinline) void urMarksUnsavedFirst(devrec::Recorder *rec)
{
    rec->logUnsaved({{QStringLiteral("signal"), QStringLiteral("Test::first()")}});
    ++g_frBlocks;
}
__declspec(noinline) void urMarksUnsavedSecond(devrec::Recorder *rec)
{
    g_frBlocks += 3;
    rec->logUnsaved({{QStringLiteral("signal"), QStringLiteral("Test::second()")},
                     {QStringLiteral("step"), QStringLiteral("Brush Stroke")}});
    g_frBlocks -= 2;
}
#endif

static int failures = 0;
static void check(bool ok, const char *name, const QString &info = {})
{
    std::printf("%s %s%s%s\n", ok ? "PASS" : "FAIL", name,
                info.isEmpty() ? "" : "  ", qPrintable(info));
    if (!ok)
        ++failures;
}

static void settle(int ms)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}

// QtGui's own "a key arrived - does a shortcut claim it?" entry point: the
// function QTest::keyClick calls before it delivers the key. Declared here
// (as QtTest's header does) instead of linking QtTest for one function.
Q_GUI_EXPORT bool qt_sendShortcutOverrideEvent(
    QObject *o, ulong timestamp, int k, Qt::KeyboardModifiers mods,
    const QString &text = QString(), bool autorep = false, ushort count = 1);

// Shortcuts resolve against the ACTIVE window. Windows may refuse to hand
// focus to a test that was started from another program, so when asking
// nicely does not work the application is told directly - what is under
// test is which widgets a shortcut is attached to, not the focus policy of
// the desktop.
static void activate(QWidget *w)
{
    w->activateWindow();
    w->raise();
    settle(120);
    if (QApplication::activeWindow() != w) {
        QT_WARNING_PUSH
        QT_WARNING_DISABLE_DEPRECATED
        QApplication::setActiveWindow(w);
        QT_WARNING_POP
        settle(60);
    }
}

// A CHILD RUN (2026-10-31, the 2A hand test's quit crash): the app shut
// down with the recorder still recording - "quit" through the event loop
// as the app quits, "destroy" with the application destroyed and no loop,
// "stop" stopped first (the control). A crash ends the child at once with
// 0xDEAD: no Windows error report, no dialog left waiting.
static int quitChild(int argc, char **argv, const QString &mode, const QString &root)
{
#ifdef Q_OS_WIN
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    SetUnhandledExceptionFilter([](EXCEPTION_POINTERS *) -> LONG {
        TerminateProcess(GetCurrentProcess(), 0xDEAD);
        return EXCEPTION_EXECUTE_HANDLER;
    });
#endif
    QApplication app(argc, argv);
    sankoSettingsSetOverrideForTest(root + QStringLiteral("/sanko_settings.ini"));
    QLabel window(QStringLiteral("devrec quit child"));
    window.resize(200, 100);
    window.show();
    settle(200);
    auto *rec = devrec::Recorder::instance();
    rec->initialize(&window, {QStringLiteral("DevRecorderQuitChild"), QStringLiteral("1"),
                              QStringLiteral("test"), QStringLiteral("none")});
    rec->setOutputRoot(root);
    rec->startRecording();
    settle(300);
    if (mode == QLatin1String("stop")) {
        rec->stopRecording();
        return 0;
    }
    if (mode == QLatin1String("quit")) {
        QTimer::singleShot(100, &app, &QCoreApplication::quit);
        app.exec();
    }
    return 0; // the window, then the application, go with the recording on
}

int main(int argc, char **argv)
{
    if (argc >= 4 && QByteArray(argv[1]) == "--quit-child")
        return quitChild(argc, argv, QString::fromLocal8Bit(argv[2]),
                         QString::fromLocal8Bit(argv[3]));
    QApplication app(argc, argv);

    QLabel window(QStringLiteral("devrec test window"));
    window.setObjectName(QStringLiteral("devrecTestWindow"));
    window.resize(400, 300);
    window.show();
    settle(300);

    const QString root =
        QDir::tempPath() + QStringLiteral("/sankotv_devrec_test");
    // Every settings read/write in app code goes through sankoSettings();
    // point the store at scratch so the family can NEVER touch the
    // user's real settings, driven or not.
    sankoSettingsSetOverrideForTest(root
                                    + QStringLiteral("/sanko_settings.ini"));
    QDir(root).removeRecursively();

    auto *rec = devrec::Recorder::instance();
    rec->initialize(&window,
                    {QStringLiteral("DevRecorderTest"), QStringLiteral("1"),
                     QStringLiteral("test"), QStringLiteral("none")});
    rec->setOutputRoot(root);
    rec->setCaptureIntervalMs(200);
    rec->setDownscaleFactor(1);
    rec->setStateProvider([] {
        return QVariantMap{{QStringLiteral("tool"), QStringLiteral("Brush")},
                           {QStringLiteral("size"), 24}};
    });

    // --- 1. session folder creation and structure ------------------------
    rec->startRecording();
    const QString dir = rec->sessionDir();
    settle(600); // at least two interval captures land
    // synthetic input for the event log
    for (int i = 0; i < 10; ++i) {
        QMouseEvent mv(QEvent::MouseMove, QPointF(10 + i, 20),
                       window.mapToGlobal(QPoint(10 + i, 20)), Qt::NoButton,
                       Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(&window, &mv);
    }
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(30, 30),
                      window.mapToGlobal(QPoint(30, 30)), Qt::LeftButton,
                      Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&window, &press);

    // --- 3. Issue Happened marker ---------------------------------------
    const double beforeMark = 0.0; // markers carry their own t
    rec->markIssue(QStringLiteral("test marker note"));
    settle(300);
    rec->stopRecording();

    check(!dir.isEmpty() && QDir(dir).exists(), "session folder created",
          dir);
    check(QFile::exists(dir + QStringLiteral("/events.jsonl")),
          "events.jsonl exists");
    check(QFile::exists(dir + QStringLiteral("/system.txt")),
          "system.txt exists");
    check(QFile::exists(dir + QStringLiteral("/summary.txt")),
          "summary.txt exists");
    const QStringList shots =
        QDir(dir + QStringLiteral("/screenshots"))
            .entryList(QDir::Files, QDir::Name);
    check(shots.size() >= 2, "screenshots captured",
          QStringLiteral("count=%1").arg(shots.size()));

    // --- 2. records parseable; ordering by seq ---------------------------
    QFile ev(dir + QStringLiteral("/events.jsonl"));
    ev.open(QIODevice::ReadOnly | QIODevice::Text);
    qint64 lastSeq = -1;
    int parsed = 0, mouseMoves = 0, markers = 0;
    double markerT = -1.0;
    bool ordered = true, allParse = true;
    while (!ev.atEnd()) {
        const QByteArray line = ev.readLine().trimmed();
        if (line.isEmpty())
            continue;
        QJsonParseError err;
        const QJsonDocument doc = QJsonDocument::fromJson(line, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            allParse = false;
            continue;
        }
        ++parsed;
        const QJsonObject o = doc.object();
        const qint64 seq = qint64(o.value(QLatin1String("seq")).toDouble());
        if (seq <= lastSeq)
            ordered = false;
        lastSeq = seq;
        const QString type = o.value(QLatin1String("type")).toString();
        if (type == QLatin1String("mouseMove"))
            ++mouseMoves;
        if (type == QLatin1String("marker")) {
            ++markers;
            markerT = o.value(QLatin1String("t")).toDouble();
        }
    }
    check(allParse && parsed > 10, "all records parse as JSON",
          QStringLiteral("records=%1").arg(parsed));
    check(ordered, "sequence numbers strictly increasing");
    check(mouseMoves >= 10, "synthetic mouse events recorded",
          QStringLiteral("moves=%1").arg(mouseMoves));
    check(markers == 1 && markerT > beforeMark, "marker with sane timestamp",
          QStringLiteral("t=%1").arg(markerT));

    // --- marker appears in summary with context --------------------------
    QFile sum(dir + QStringLiteral("/summary.txt"));
    sum.open(QIODevice::ReadOnly | QIODevice::Text);
    const QString summary = QString::fromUtf8(sum.readAll());
    check(summary.contains(QStringLiteral("ISSUE MARKERS (1)"))
              && summary.contains(QStringLiteral("test marker note"))
              && summary.contains(QStringLiteral("last events before")),
          "marker + context in summary.txt");

    // --- 6. capture targets the app window only --------------------------
    bool sizeOk = !shots.isEmpty();
    if (!shots.isEmpty()) {
        const QImage img(dir + QStringLiteral("/screenshots/")
                         + shots.first());
        const qreal dpr = window.devicePixelRatio();
        // window-sized (within DPR rounding), never screen-sized
        sizeOk = qAbs(img.width() - qRound(window.width() * dpr)) <= 4
            && qAbs(img.height() - qRound(window.height() * dpr)) <= 40;
    }
    check(sizeOk, "capture is window-sized (never the desktop)");

    // --- 4. bounded queue drop policy counts ------------------------------
    rec->setQueueCapacity(16);
    rec->startRecording();
    for (int i = 0; i < 500; ++i) { // flood without letting the drain run
        QMouseEvent mv(QEvent::MouseMove, QPointF(1 + (i % 50), 5),
                       window.mapToGlobal(QPoint(1, 5)), Qt::NoButton,
                       Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(&window, &mv);
    }
    settle(200);
    rec->stopRecording();
    const QString dir2 = QDir(root).entryList(QDir::Dirs | QDir::NoDotAndDotDot,
                                              QDir::Name)
                             .constLast();
    QFile sum2(root + QLatin1Char('/') + dir2
               + QStringLiteral("/summary.txt"));
    sum2.open(QIODevice::ReadOnly | QIODevice::Text);
    const QString summary2 = QString::fromUtf8(sum2.readAll());
    bool droppedCounted = false;
    for (const QString &line : summary2.split(QLatin1Char('\n')))
        if (line.startsWith(QStringLiteral("records: "))) {
            const qint64 n =
                line.mid(9, line.indexOf(QStringLiteral("   ")) - 9)
                    .toLongLong();
            droppedCounted = n > 0;
        }
    check(droppedCounted, "overflow drops are counted in the summary");

    // --- 5. graceful stop keeps every buffered record ---------------------
    rec->setQueueCapacity(20000);
    rec->startRecording();
    const QString dir3 = rec->sessionDir();
    for (int i = 0; i < 200; ++i) {
        QMouseEvent mv(QEvent::MouseMove, QPointF(2 + (i % 60), 8),
                       window.mapToGlobal(QPoint(2, 8)), Qt::NoButton,
                       Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(&window, &mv);
    }
    rec->stopRecording(); // immediate stop: buffered records must survive
    QFile ev3(dir3 + QStringLiteral("/events.jsonl"));
    ev3.open(QIODevice::ReadOnly | QIODevice::Text);
    int moves3 = 0;
    while (!ev3.atEnd())
        if (ev3.readLine().contains("\"mouseMove\""))
            ++moves3;
    check(moves3 >= 200, "graceful stop loses no buffered records",
          QStringLiteral("moves=%1").arg(moves3));

    // --- wheel, camera, classifier (logging-gap coverage) -----------------
    struct Cam
    {
        double zoom = 1.0;
        int visX = 0;
    } cam;
    rec->setCameraProvider([&cam]() -> QVariantMap {
        return {{QStringLiteral("zoom"), cam.zoom},
                {QStringLiteral("scalePx"), cam.zoom},
                {QStringLiteral("visX"), cam.visX},
                {QStringLiteral("visY"), 0},
                {QStringLiteral("visW"), 400},
                {QStringLiteral("visH"), 300},
                {QStringLiteral("canvasW"), 960},
                {QStringLiteral("canvasH"), 540},
                {QStringLiteral("paperOnScreen"), cam.zoom > 0.0}};
    });
    rec->setPressClassifier([](QWidget *, const QPoint &) -> QVariantMap {
        return {{QStringLiteral("grabAccepted"), true},
                {QStringLiteral("hitRegion"), QStringLiteral("strip")}};
    });
    rec->startRecording();
    const QString dir4 = rec->sessionDir();
    settle(100);
    // wheel event
    QWheelEvent wheel(QPointF(50, 50), window.mapToGlobal(QPoint(50, 50)),
                      QPoint(0, 0), QPoint(0, 120), Qt::NoButton,
                      Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&window, &wheel);
    // classified press/release (attribution input for the camera change)
    QMouseEvent p4(QEvent::MouseButtonPress, QPointF(40, 40),
                   window.mapToGlobal(QPoint(40, 40)), Qt::LeftButton,
                   Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(&window, &p4);
    QMouseEvent r4(QEvent::MouseButtonRelease, QPointF(40, 40),
                   window.mapToGlobal(QPoint(40, 40)), Qt::LeftButton,
                   Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&window, &r4);
    cam.visX = 200; // camera pan: change-driven record expected
    settle(400);
    cam.zoom = 0.0; // degenerate: zero scale + paper off-screen
    settle(400);
    rec->stopRecording();
    QFile ev4(dir4 + QStringLiteral("/events.jsonl"));
    ev4.open(QIODevice::ReadOnly | QIODevice::Text);
    bool wheelSeen = false, camChange = false, camBeforeAfter = false;
    bool degenerate = false, attributed = false, classified = false;
    bool dragMovedSeen = false;
    while (!ev4.atEnd()) {
        const QJsonObject o =
            QJsonDocument::fromJson(ev4.readLine()).object();
        const QString type = o.value(QLatin1String("type")).toString();
        if (type == QLatin1String("wheel")
            && o.value(QLatin1String("angleY")).toInt() == 120)
            wheelSeen = true;
        if (type == QLatin1String("mousePress")
            && o.value(QLatin1String("grabAccepted")).toBool()
            && o.value(QLatin1String("hitRegion")).toString()
                   == QLatin1String("strip"))
            classified = true;
        if (type == QLatin1String("mouseRelease")
            && o.contains(QLatin1String("dragMoved")))
            dragMovedSeen = true;
        if (type == QLatin1String("cameraChange")) {
            camChange = true;
            const QJsonObject before =
                o.value(QLatin1String("before")).toObject();
            const QJsonObject after =
                o.value(QLatin1String("after")).toObject();
            if (before.value(QLatin1String("visX")).toInt() == 0
                && after.value(QLatin1String("visX")).toInt() == 200)
                camBeforeAfter = true;
            if (o.contains(QLatin1String("DEGENERATE")))
                degenerate = true;
            if (o.value(QLatin1String("lastInput"))
                    .toObject()
                    .value(QLatin1String("type"))
                    .toString()
                    .startsWith(QLatin1String("mouse")))
                attributed = true;
        }
    }
    check(wheelSeen, "wheel event recorded with delta");
    check(camChange && camBeforeAfter,
          "camera change emitted on change with before/after");
    check(degenerate, "degenerate camera state flagged");
    check(attributed, "camera change attributed to last input");
    check(classified && dragMovedSeen,
          "press classified; release carries dragMoved");
    // summary states the build config prominently
    QFile sum4(dir4 + QStringLiteral("/summary.txt"));
    sum4.open(QIODevice::ReadOnly | QIODevice::Text);
    check(QString::fromUtf8(sum4.readAll())
              .contains(QStringLiteral("BUILD: test")),
          "summary.txt states build config");
    rec->setCameraProvider({});
    rec->setPressClassifier({});

    // --- 5. a modal produces ONE modalOpen, not one per widget -----------
    // Qt delivers WindowBlocked/WindowUnblocked (and WindowActivate/
    // Deactivate) to EVERY widget in the application, not just top-levels.
    // Unfiltered, a single dialog produced 388 modalOpen records in a real
    // session - one per button, label and scrollbar - and each ran a full
    // desktop z-order walk. The count is the regression check: it is not a
    // number that happens to match today, it is "one modal, one record".
    {
        const QString root5 = root + QStringLiteral("/modal");
        rec->setOutputRoot(root5);
        rec->startRecording();
        const QString dir5 = rec->sessionDir();
        settle(200);
        // The children must be on the BLOCKED window, not on the dialog:
        // WindowBlocked is delivered to the widgets being blocked, and the
        // modal's own hierarchy is not among them. A bare window with no
        // children yields exactly one record whether the filter is there or
        // not - which is how the first version of this check passed while
        // the filter was disabled, i.e. proved nothing.
        QVector<QPushButton *> kids;
        for (int i = 0; i < 8; ++i) {
            auto *b = new QPushButton(QStringLiteral("kid %1").arg(i), &window);
            b->setGeometry(4, 4 + i * 20, 90, 18);
            b->show();
            kids.append(b);
        }
        settle(150);
        {
            QDialog dialog(&window);
            dialog.setModal(true);
            dialog.resize(220, 120);
            QTimer::singleShot(250, &dialog, [&dialog] { dialog.accept(); });
            dialog.exec();
        }
        settle(300);
        rec->stopRecording();

        int opens = 0, closes = 0, nonWindow = 0;
        QFile f5(dir5 + QStringLiteral("/events.jsonl"));
        if (f5.open(QIODevice::ReadOnly | QIODevice::Text)) {
            while (!f5.atEnd()) {
                const QJsonObject o =
                    QJsonDocument::fromJson(f5.readLine()).object();
                const QString type = o.value(QLatin1String("type")).toString();
                if (type == QLatin1String("modalOpen")) {
                    ++opens;
                    if (o.value(QLatin1String("w")).toString().contains(
                            QLatin1String("QPushButton")))
                        ++nonWindow;
                } else if (type == QLatin1String("modalClose")) {
                    ++closes;
                }
            }
        }
        // The window under test is the only top-level that gets blocked, so
        // exactly one of each. Anything more means the filter is gone.
        check(opens == 1, "one modalOpen per modal (not one per widget)",
              QStringLiteral("got %1").arg(opens));
        check(closes == 1, "one modalClose per modal",
              QStringLiteral("got %1").arg(closes));
        check(nonWindow == 0,
              "no modalOpen from a non-window child widget",
              QStringLiteral("got %1").arg(nonWindow));
        rec->setOutputRoot(root);
        qDeleteAll(kids);
    }

    // --- 6. the recorder's keys work INSIDE a modal dialog ----------------
    // They did not: both actions hung off the host's menu, and Qt refuses a
    // shortcut whose only widget is blocked by a modal - so the one moment
    // a dialog bug is on screen was the one moment it could not be marked.
    // The recorder now attaches its actions to each modal window as it is
    // shown. Keys are delivered the way a real key press is resolved
    // (qt_sendShortcutOverrideEvent: true when a shortcut claimed the key).
    {
        const QString root6 = root + QStringLiteral("/modalkeys");
        rec->setOutputRoot(root6);
        // What the host does: the actions live on its window.
        window.addAction(rec->toggleAction());
        window.addAction(rec->markAction());
        activate(&window);
        const bool startsFromWindow = qt_sendShortcutOverrideEvent(
            &window, 0, Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier);
        settle(200);
        check(startsFromWindow && rec->isRecording(),
              "control: Ctrl+Shift+R starts a recording from the host window");
        const QString dir6 = rec->sessionDir();

        QDialog dialog(&window);
        dialog.setModal(true);
        dialog.resize(220, 120);
        dialog.show();
        activate(&dialog);
        check(dialog.actions().contains(rec->markAction())
                  && dialog.actions().contains(rec->toggleAction()),
              "a modal dialog is given both recorder actions as it is shown");
        const bool marked = qt_sendShortcutOverrideEvent(
            &dialog, 0, Qt::Key_B, Qt::ControlModifier | Qt::ShiftModifier);
        settle(150);
        check(marked, "Ctrl+Shift+B is claimed with a modal dialog open");

        // THE CONTROL: take the actions back off the dialog and the same
        // key press, sent the same way, is claimed by nothing. Without this
        // the check above could not tell the bridge from an accident.
        dialog.removeAction(rec->markAction());
        dialog.removeAction(rec->toggleAction());
        const bool markedWithout = qt_sendShortcutOverrideEvent(
            &dialog, 0, Qt::Key_B, Qt::ControlModifier | Qt::ShiftModifier);
        settle(150);
        check(!markedWithout,
              "control: without the bridge's attachment the key is NOT "
              "claimed under a modal (the defect, reproduced)");
        dialog.addAction(rec->toggleAction());
        dialog.addAction(rec->markAction());

        const bool stopped = qt_sendShortcutOverrideEvent(
            &dialog, 0, Qt::Key_R, Qt::ControlModifier | Qt::ShiftModifier);
        settle(200);
        check(stopped && !rec->isRecording(),
              "Ctrl+Shift+R stops the recording from inside the modal");
        dialog.close();
        settle(150);

        int markers6 = 0;
        QFile f6(dir6 + QStringLiteral("/events.jsonl"));
        if (f6.open(QIODevice::ReadOnly | QIODevice::Text))
            while (!f6.atEnd())
                if (QJsonDocument::fromJson(f6.readLine())
                        .object()
                        .value(QLatin1String("type"))
                        .toString()
                    == QLatin1String("marker"))
                    ++markers6;
        check(markers6 == 1,
              "exactly ONE marker landed in the session: the press under the "
              "modal, and not the refused one",
              QStringLiteral("got %1").arg(markers6));
        window.removeAction(rec->toggleAction());
        window.removeAction(rec->markAction());
        rec->setOutputRoot(root);
    }

    // Every record of a session, in order.
    auto records = [](const QString &dir) {
        QVector<QJsonObject> rs;
        QFile f(dir + QStringLiteral("/events.jsonl"));
        if (f.open(QIODevice::ReadOnly | QIODevice::Text))
            while (!f.atEnd())
                rs.append(QJsonDocument::fromJson(f.readLine()).object());
        return rs;
    };

    // --- 7. a message box is logged by what it says ------------------------
    // A real session had a message box open for 131 s and the record said
    // only "QMessageBox, 400x150": not which one, not what it asked, not
    // what was answered. Title, text, informative text and buttons at
    // modalOpen (and on the state poll that follows it); the button that
    // closed it at modalClose; a file dialog's title at modalOpen.
    {
        const QString root7 = root + QStringLiteral("/msgbox");
        rec->setOutputRoot(root7);
        rec->startRecording();
        const QString dir7 = rec->sessionDir();
        settle(200);
        {
            QMessageBox box(QMessageBox::Question, QStringLiteral("Delete this panel?"),
                            QStringLiteral("Panel 3 of scene 1 will be deleted."),
                            QMessageBox::Yes | QMessageBox::No, &window);
            box.setInformativeText(QStringLiteral("This can be undone."));
            box.setDefaultButton(QMessageBox::No);
            QTimer::singleShot(250, &box, [&box] {
                box.button(QMessageBox::No)->click();
            });
            box.exec();
        }
        settle(300);
        {
            // Not the native dialog: that is a shell window, not a QWidget,
            // and the check is about the title the recorder reads.
            QFileDialog dlg(&window, QStringLiteral("Locate the sound"));
            dlg.setOption(QFileDialog::DontUseNativeDialog, true);
            QTimer::singleShot(250, &dlg, [&dlg] { dlg.reject(); });
            dlg.exec();
        }
        settle(300);
        rec->stopRecording();

        QJsonObject boxOpen, boxClose, boxPoll, fileOpen;
        for (const QJsonObject &o : records(dir7)) {
            const QString type = o.value(QLatin1String("type")).toString();
            const QString modal = o.value(QLatin1String("modal")).toString();
            if (type == QLatin1String("modalOpen") && modal == QLatin1String("QMessageBox"))
                boxOpen = o;
            else if (type == QLatin1String("modalClose")
                     && modal == QLatin1String("QMessageBox"))
                boxClose = o;
            else if (type == QLatin1String("statePoll")
                     && o.value(QLatin1String("modal.class")).toString()
                         == QLatin1String("QMessageBox")
                     && boxPoll.isEmpty())
                boxPoll = o;
            else if (type == QLatin1String("modalOpen")
                     && modal == QLatin1String("QFileDialog"))
                fileOpen = o;
        }
        QStringList buttons;
        for (const QJsonValue &v : boxOpen.value(QLatin1String("buttons")).toArray())
            buttons << v.toString();
        check(boxOpen.value(QLatin1String("title")).toString()
                      == QLatin1String("Delete this panel?")
                  && boxOpen.value(QLatin1String("text")).toString()
                      == QLatin1String("Panel 3 of scene 1 will be deleted.")
                  && boxOpen.value(QLatin1String("informativeText")).toString()
                      == QLatin1String("This can be undone.")
                  && buttons.size() == 2 && buttons.contains(QStringLiteral("Yes"))
                  && buttons.contains(QStringLiteral("No")),
              "modalOpen of a message box carries its title, text, informative "
              "text and buttons (mnemonics stripped)",
              QStringLiteral("title '%1' text '%2' info '%3' buttons [%4]")
                  .arg(boxOpen.value(QLatin1String("title")).toString(),
                       boxOpen.value(QLatin1String("text")).toString(),
                       boxOpen.value(QLatin1String("informativeText")).toString(),
                       buttons.join(QLatin1String(", "))));
        check(boxPoll.value(QLatin1String("modal.text")).toString()
                      == QLatin1String("Panel 3 of scene 1 will be deleted.")
                  && boxPoll.value(QLatin1String("modal.title")).toString()
                      == QLatin1String("Delete this panel?"),
              "the state poll taken at modalOpen carries the same text",
              QStringLiteral("modal.text '%1'")
                  .arg(boxPoll.value(QLatin1String("modal.text")).toString()));
        check(boxClose.value(QLatin1String("closedBy")).toString() == QLatin1String("No")
                  && boxClose.value(QLatin1String("title")).toString()
                      == QLatin1String("Delete this panel?"),
              "modalClose names the button that closed the message box",
              QStringLiteral("closedBy '%1' result %2")
                  .arg(boxClose.value(QLatin1String("closedBy")).toString())
                  .arg(boxClose.value(QLatin1String("result")).toInt()));
        check(fileOpen.value(QLatin1String("title")).toString()
                  == QLatin1String("Locate the sound"),
              "modalOpen of a file dialog carries its title",
              QStringLiteral("title '%1'")
                  .arg(fileOpen.value(QLatin1String("title")).toString()));
        rec->setOutputRoot(root);
    }

    // --- 8. keys: navigation and command keys only, never in a text field --
    // Synthetic QKeyEvents sent straight to the widgets (never the real
    // keyboard, never dependent on which window is active): a press and
    // its release, as a keyboard sends them.
    {
        const QString root8 = root + QStringLiteral("/keys");
        auto *field = new QLineEdit(&window);
        field->setObjectName(QStringLiteral("nameField"));
        field->setGeometry(4, 200, 120, 22);
        field->show();
        auto *button = new QPushButton(QStringLiteral("target"), &window);
        button->setObjectName(QStringLiteral("target"));
        button->setGeometry(4, 230, 90, 22);
        button->show();
        settle(150);
        auto press = [](QWidget *to, int key, Qt::KeyboardModifiers mods,
                        const QString &text = QString()) {
            QKeyEvent down(QEvent::KeyPress, key, mods, text);
            QApplication::sendEvent(to, &down);
            QKeyEvent up(QEvent::KeyRelease, key, mods, text);
            QApplication::sendEvent(to, &up);
        };
        rec->setOutputRoot(root8);
        rec->startRecording();
        const QString dir8 = rec->sessionDir();
        settle(200);
        // Typing into the text field: a word, then the keys that ARE
        // logged elsewhere, then Ctrl+A and F5 - none of it may appear.
        for (QChar c : QStringLiteral("panel"))
            press(field, c.unicode() - 'a' + Qt::Key_A, Qt::NoModifier, QString(c));
        press(field, Qt::Key_Delete, Qt::NoModifier);
        press(field, Qt::Key_Left, Qt::NoModifier);
        press(field, Qt::Key_Home, Qt::NoModifier);
        press(field, Qt::Key_A, Qt::ControlModifier, QStringLiteral("\x01"));
        press(field, Qt::Key_F5, Qt::NoModifier);
        press(field, Qt::Key_Return, Qt::NoModifier);
        settle(100);
        rec->markIssue(QStringLiteral("field done"));
        // Outside the text field: Delete (the positive control), a letter
        // on its own (not logged), Ctrl+Z, F5, Left, Escape, Control alone
        // (not logged), and the same Delete twice in a row (two records).
        press(button, Qt::Key_Delete, Qt::NoModifier);
        press(button, Qt::Key_A, Qt::NoModifier, QStringLiteral("a"));
        press(button, Qt::Key_Z, Qt::ControlModifier, QStringLiteral("\x1a"));
        press(button, Qt::Key_F5, Qt::NoModifier);
        press(button, Qt::Key_Left, Qt::NoModifier);
        press(button, Qt::Key_Escape, Qt::NoModifier);
        press(button, Qt::Key_Control, Qt::ControlModifier);
        press(button, Qt::Key_Delete, Qt::NoModifier);
        press(button, Qt::Key_Delete, Qt::NoModifier);
        settle(300);
        rec->stopRecording();

        int beforeMark = 0;
        QStringList after;
        QStringList widgets;
        bool marked = false, textLeaked = false;
        for (const QJsonObject &o : records(dir8)) {
            const QString type = o.value(QLatin1String("type")).toString();
            if (type == QLatin1String("marker")) {
                marked = true;
                continue;
            }
            if (type != QLatin1String("key"))
                continue;
            if (o.contains(QLatin1String("text")))
                textLeaked = true;
            if (!marked) {
                ++beforeMark;
                continue;
            }
            after << o.value(QLatin1String("name")).toString();
            widgets << o.value(QLatin1String("w")).toString();
        }
        check(marked, "the marker between the two halves was written");
        check(beforeMark == 0,
              "typing into a text field logs NO key - not the letters, not "
              "Delete, Left, Home, Ctrl+A, F5 or Enter",
              QStringLiteral("%1 key record(s) before the marker").arg(beforeMark));
        const QStringList expected{QStringLiteral("Del"),  QStringLiteral("Ctrl+Z"),
                                   QStringLiteral("F5"),   QStringLiteral("Left"),
                                   QStringLiteral("Esc"),  QStringLiteral("Del"),
                                   QStringLiteral("Del")};
        check(after == expected,
              "CONTROL, outside a text field: Delete, Ctrl+Z, F5, Left, Escape and "
              "two more Deletes are logged, once each, in order; a letter on its "
              "own and Control by itself are not",
              QStringLiteral("logged [%1]").arg(after.join(QLatin1String(", "))));
        check(!widgets.isEmpty()
                  && std::all_of(widgets.cbegin(), widgets.cend(), [](const QString &w) {
                         return w == QLatin1String("target:QPushButton");
                     }),
              "each key record names the widget that received it",
              QStringLiteral("widgets [%1]").arg(widgets.join(QLatin1String(", "))));
        check(!textLeaked, "no key record carries the event's text");
        delete field;
        delete button;
        rec->setOutputRoot(root);
    }

    // --- 9. menu and shortcut ACTIONS are logged (2026-10-26) --------------
    // The second 1B hand test lost an undo: Ctrl+Z belongs to a QAction, so
    // its key never arrives as a KeyPress and its QShortcutEvent goes to the
    // action, not a widget. Every action that fires is now an "action"
    // record with its text: through the shortcut map (the real resolution,
    // qt_sendShortcutOverrideEvent) and through a menu click.
    {
        const QString root9 = root + QStringLiteral("/actions");
        rec->setOutputRoot(root9);
        QAction undo(QStringLiteral("&Undo Move Camera"), &window);
        undo.setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Z));
        window.addAction(&undo);
        QAction never(QStringLiteral("Never Fired"), &window);
        never.setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_F12));
        window.addAction(&never);
        QMenu menu(&window);
        menu.addAction(&undo); // the same action in a menu: one record, not two
        QAction *redo = menu.addAction(QStringLiteral("Redo Move Camera"));
        // The host's words (2026-10-27), asked BEFORE the action runs: a
        // counter each action bumps when it fires must still read 0.
        int undoFired = 0, redoFired = 0;
        QObject::connect(&undo, &QAction::triggered, [&undoFired] { ++undoFired; });
        QObject::connect(redo, &QAction::triggered, [&redoFired] { ++redoFired; });
        rec->setActionDetailProvider([&](QAction *a) -> QVariantMap {
            if (a == &undo)
                return {{QStringLiteral("step"),
                         QStringLiteral("undo fired %1").arg(undoFired)}};
            if (a == redo)
                return {{QStringLiteral("step"),
                         QStringLiteral("redo fired %1").arg(redoFired)}};
            return {};
        });
        activate(&window);
        rec->startRecording();
        const QString dir9 = rec->sessionDir();
        settle(150);
        menu.popup(window.mapToGlobal(QPoint(10, 10)));
        settle(150);
        const QPoint item = menu.actionGeometry(redo).center();
        QMouseEvent down(QEvent::MouseButtonPress, QPointF(item),
                         menu.mapToGlobal(item), Qt::LeftButton, Qt::LeftButton,
                         Qt::NoModifier);
        QApplication::sendEvent(&menu, &down);
        QMouseEvent up(QEvent::MouseButtonRelease, QPointF(item),
                       menu.mapToGlobal(item), Qt::LeftButton, Qt::NoButton,
                       Qt::NoModifier);
        QApplication::sendEvent(&menu, &up);
        settle(150);
        activate(&window);
        const bool claimed =
            qt_sendShortcutOverrideEvent(&window, 0, Qt::Key_Z, Qt::ControlModifier);
        settle(300);
        rec->stopRecording();
        rec->setActionDetailProvider({});

        QStringList actions, steps;
        for (const QJsonObject &o : records(dir9))
            if (o.value(QLatin1String("type")).toString() == QLatin1String("action")) {
                actions << QStringLiteral("%1|%2|%3")
                               .arg(o.value(QLatin1String("text")).toString(),
                                    o.value(QLatin1String("via")).toString(),
                                    o.value(QLatin1String("key")).toString());
                steps << o.value(QLatin1String("step")).toString();
            }
        check(steps == QStringList{QStringLiteral("redo fired 0"),
                                   QStringLiteral("undo fired 0")}
                  && redoFired == 1 && undoFired == 1,
              "the host's words are asked BEFORE the action runs, for a menu click "
              "and for a shortcut alike (each record reads 'fired 0'; each fired once)",
              QStringLiteral("[%1] fired %2/%3").arg(steps.join(QLatin1String(", ")))
                  .arg(redoFired).arg(undoFired));
        check(claimed && undoFired == 1
                  && actions.count(QStringLiteral("Undo Move Camera|shortcut|Ctrl+Z")) == 1
                  && actions.filter(QStringLiteral("Undo Move Camera")).size() == 1,
              "a shortcut that fires (Ctrl+Z on an action that is also in a menu) is "
              "logged ONCE as an action, with its text and key",
              QStringLiteral("claimed=%1 fired=%2 [%3]").arg(claimed).arg(undoFired)
                  .arg(actions.join(QLatin1String(", "))));
        check(actions.contains(QStringLiteral("Redo Move Camera|menu|")),
              "a menu item clicked is logged as an action with its text",
              actions.join(QLatin1String(", ")));
        check(actions.filter(QStringLiteral("Never Fired")).isEmpty() && actions.size() == 2,
              "control: an action that never fired is not logged; nothing else is",
              actions.join(QLatin1String(", ")));
        window.removeAction(&undo);
        window.removeAction(&never);
        rec->setOutputRoot(root);
    }

    // --- perturbation: UI event-loop gap, recording OFF vs ON -------------
    auto measureGap = [&](int ms) {
        QElapsedTimer total, gapClock;
        total.start();
        gapClock.start();
        qint64 last = 0;
        double maxGap = 0.0;
        while (total.elapsed() < ms) {
            for (int i = 0; i < 20; ++i) {
                QMouseEvent mv(QEvent::MouseMove, QPointF(3 + (i % 40), 9),
                               window.mapToGlobal(QPoint(3, 9)), Qt::NoButton,
                               Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(&window, &mv);
            }
            QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
            const qint64 now = gapClock.elapsed();
            maxGap = qMax(maxGap, double(now - last));
            last = now;
        }
        return maxGap;
    };
    const double offGap = measureGap(1500);
    rec->startRecording();
    const double onGap = measureGap(1500);
    rec->stopRecording();
    std::printf("INFO overhead under synthetic load: max UI-thread gap "
                "OFF=%.1f ms ON=%.1f ms\n",
                offGap, onGap);

    // --- 10. a menu relay of an action no longer in it (2026-10-31) -------
    // Qt relays a submenu click to its parent menus with the action's
    // pointer even when the click deleted the action (File > Open Recent
    // did); the hook must not read an action that is not in the menu's
    // tree. A STRANGER action (alive, but in no menu) stands for the
    // deleted one, so the old code reads it harmlessly and logs it.
    {
        rec->startRecording();
        const QString d10 = rec->sessionDir();
        QMenu parentMenu(&window);
        QMenu *sub = parentMenu.addMenu(QStringLiteral("Open Recent"));
        QAction *inside = sub->addAction(QStringLiteral("Inside Sub"));
        QAction stranger(QStringLiteral("Stranger Action"), &window);
        parentMenu.popup(window.mapToGlobal(QPoint(10, 10))); // hooked when shown
        settle(150);
        parentMenu.hide();
        settle(100);
        emit parentMenu.triggered(&stranger);
        settle(300); // past the once-per-firing window
        emit parentMenu.triggered(inside);
        settle(200);
        rec->stopRecording();
        QStringList seen;
        QFile f(d10 + QStringLiteral("/events.jsonl"));
        if (f.open(QIODevice::ReadOnly))
            while (!f.atEnd()) {
                const QJsonObject o = QJsonDocument::fromJson(f.readLine()).object();
                if (o.value(QStringLiteral("type")).toString() == QLatin1String("action"))
                    seen << o.value(QStringLiteral("text")).toString();
            }
        check(!seen.contains(QStringLiteral("Stranger Action")),
              "a menu's relay of an action that is not in its tree (a submenu item deleted by "
              "its own click) is not read or logged",
              seen.join(QStringLiteral(", ")));
        check(seen.contains(QStringLiteral("Inside Sub")),
              "control: the relay of an action in the menu's submenu is logged",
              seen.join(QStringLiteral(", ")));
    }

#ifdef Q_OS_WIN
    // --- 12. THE FREEZE WATCHDOG (round FR, 2026-12-12) ----------------------
    // The review of recording 20261210-091948 counted 47 freezes of the window and could not say what the main thread
    // was doing in any of them. While recording, the watchdog reads the main thread's call stack once it has not run
    // for 500 ms, and every 250 ms after, with the functions named; the freeze's records name the screenshot taken
    // just before it. A real block of the main thread (frWatchdogLongBlock, 1.6 s); the control, a block too short to
    // be a freeze (frWatchdogShortBlock, 250 ms).
    {
        const QString root12 = root + QStringLiteral("/freeze");
        rec->setOutputRoot(root12);
        rec->setCaptureIntervalMs(100);
        activate(&window);
        rec->startRecording();
        const QString dir12 = rec->sessionDir();
        settle(700);
        frWatchdogShortBlock(250);
        settle(500);
        frWatchdogLongBlock(1600);
        settle(900);
        rec->stopRecording();
        rec->setCaptureIntervalMs(200);
        rec->setOutputRoot(root);

        int longFreezes = 0, longSamples = 0, shortSamples = 0, withLine = 0;
        double lasted = -1.0, startedAt = -1.0, beforeT = -1.0;
        QString screenBefore, firstFrames;
        for (const QJsonObject &o : records(dir12)) {
            const QString type = o.value(QLatin1String("type")).toString();
            if (type == QLatin1String("freezeSample")) {
                QStringList names;
                for (const QJsonValue &v : o.value(QLatin1String("frames")).toArray())
                    names << v.toString();
                const QString all = names.join(QLatin1Char('\n'));
                if (all.contains(QLatin1String("frWatchdogLongBlock"))) {
                    ++longSamples;
                    for (const QString &n : names)
                        if (n.contains(QLatin1String("frWatchdogLongBlock"))
                            && n.contains(QLatin1String("DevRecorderTest.cpp:"))) {
                            ++withLine;
                            break;
                        }
                    if (firstFrames.isEmpty())
                        firstFrames = names.mid(0, 5).join(QLatin1String(" | "));
                }
                if (all.contains(QLatin1String("frWatchdogShortBlock")))
                    ++shortSamples;
            } else if (type == QLatin1String("freezeEnd")) {
                const QString stacks = QString::fromUtf8(
                    QJsonDocument(o.value(QLatin1String("stacks")).toArray()).toJson(QJsonDocument::Compact));
                if (stacks.contains(QLatin1String("frWatchdogLongBlock"))) {
                    ++longFreezes;
                    lasted = o.value(QLatin1String("ms")).toDouble();
                    startedAt = o.value(QLatin1String("startedAt")).toDouble();
                    screenBefore = o.value(QLatin1String("screenBefore")).toString();
                    beforeT = o.value(QLatin1String("screenBeforeT")).toDouble(-1.0);
                }
            }
        }
        check(longFreezes == 1 && longSamples >= 4 && lasted >= 1500.0,
              "(fr-w1) THE FREEZE WATCHDOG: a 1.6 s block of the main thread is ONE freeze - its start, four or more "
              "samples of the main thread's stack (one every 250 ms) naming the function that blocks "
              "(frWatchdogLongBlock), and its end, lasting 1.5 s or more",
              QStringLiteral("freezes naming it %1, samples naming it %2, lasted %3 ms; first sample: %4")
                  .arg(longFreezes).arg(longSamples).arg(lasted, 0, 'f', 0).arg(firstFrames));
        check(shortSamples == 0,
              "(fr-w1) control: a 250 ms block of the main thread is not a freeze - no sample names its function",
              QStringLiteral("samples naming frWatchdogShortBlock: %1").arg(shortSamples));
        check(longSamples > 0 && withLine == longSamples,
              "(fr-w2) each sample names the function with its file and line (the build's own symbols: Release "
              "builds write a .pdb since round FR)",
              QStringLiteral("%1 of %2 samples with DevRecorderTest.cpp:<line>").arg(withLine).arg(longSamples));
        const bool shotThere = !screenBefore.isEmpty() && QFileInfo::exists(dir12 + QLatin1Char('/') + screenBefore);
        check(shotThere && beforeT >= 0.0 && beforeT <= startedAt && startedAt - beforeT < 1000.0,
              "(fr-w3) WHAT WAS ON SCREEN JUST BEFORE: the freeze names the screenshot taken last before it began "
              "(less than 1 s before), and the file is there",
              QStringLiteral("'%1' taken at %2 ms, the freeze from %3 ms, on disk %4")
                  .arg(screenBefore).arg(beforeT, 0, 'f', 0).arg(startedAt, 0, 'f', 0).arg(shotThere));
        QFile sum12(dir12 + QStringLiteral("/summary.txt"));
        const QString summary12 = sum12.open(QIODevice::ReadOnly | QIODevice::Text)
            ? QString::fromUtf8(sum12.readAll()) : QString();
        check(summary12.contains(QLatin1String("-- freezes over 500 ms"))
                  && summary12.contains(QLatin1String("frWatchdogLongBlock")),
              "(fr-w4) the summary lists the freeze, with the stack seen most");
    }

    // --- 12b. WHAT FIRST MARKS A PROJECT UNSAVED (round 4E1b, the user's answer 8 of 2026-12-19) -------------------
    // A "*" in the title that no input explained: the host now tells the recorder when its project first becomes unsaved,
    // with the signal that did it, and the record adds the call stack - read on the calling thread as bare addresses and
    // named by the writer. Two callers of this test's own, never inlined: each named in its own record and not in the
    // other's (the control), the addresses and the exe's name taken out, both listed in the summary.
    {
        const QString root12b = root + QStringLiteral("/unsaved");
        rec->setOutputRoot(root12b);
        activate(&window);
        rec->startRecording();
        const QString dir12b = rec->sessionDir();
        settle(200);
        urMarksUnsavedFirst(rec);
        settle(100);
        urMarksUnsavedSecond(rec);
        settle(300);
        rec->stopRecording();
        rec->setOutputRoot(root);
        QVector<QJsonObject> marks;
        for (const QJsonObject &o : records(dir12b))
            if (o.value(QLatin1String("type")).toString() == QLatin1String("unsaved"))
                marks << o;
        auto names = [&](int i, const char *what) {
            QStringList all;
            if (i < marks.size())
                for (const QJsonValue &v : marks.at(i).value(QLatin1String(what)).toArray())
                    all << v.toString();
            return all.join(QLatin1Char('\n'));
        };
        const QString app0 = names(0, "appFrames"), app1 = names(1, "appFrames");
        const bool two = marks.size() == 2
            && marks.at(0).value(QLatin1String("signal")).toString() == QLatin1String("Test::first()")
            && marks.at(1).value(QLatin1String("signal")).toString() == QLatin1String("Test::second()")
            && marks.at(1).value(QLatin1String("step")).toString() == QLatin1String("Brush Stroke");
        const bool named = app0.contains(QLatin1String("urMarksUnsavedFirst")) && !app0.contains(QLatin1String("urMarksUnsavedSecond"))
            && app1.contains(QLatin1String("urMarksUnsavedSecond")) && !app1.contains(QLatin1String("urMarksUnsavedFirst"))
            && app0.contains(QLatin1String("DevRecorderTest.cpp:"));
        const bool tidy = marks.size() == 2 && !marks.at(0).contains(QLatin1String("addresses"))
            && !marks.at(0).contains(QLatin1String("exe")) && names(0, "frames").count(QLatin1Char('\n')) >= 2;
        QFile sum12b(dir12b + QStringLiteral("/summary.txt"));
        const QString summary12b = sum12b.open(QIODevice::ReadOnly | QIODevice::Text)
            ? QString::fromUtf8(sum12b.readAll()) : QString();
        const bool listed = summary12b.contains(QLatin1String("-- what first marked the project unsaved"))
            && summary12b.contains(QLatin1String("Test::second(); Brush Stroke"))
            && summary12b.contains(QLatin1String("urMarksUnsavedFirst"));
        check(two && named && tidy && listed,
              "(ur-1) WHAT FIRST MARKS A PROJECT UNSAVED: each call is an \"unsaved\" record with the host's signal (and "
              "step), and the call stack that led to it named by the writer - its own caller with file and line, and not the "
              "other's (the control); the bare addresses taken out; both listed in the summary",
              QStringLiteral("%1 records; first: %2; second: %3; tidy %4; in the summary %5")
                  .arg(marks.size()).arg(app0.section(QLatin1Char('\n'), 0, 1).replace(QLatin1Char('\n'), QLatin1String(" | ")))
                  .arg(app1.section(QLatin1Char('\n'), 0, 1).replace(QLatin1Char('\n'), QLatin1String(" | ")))
                  .arg(tidy).arg(listed));
    }

    // --- 13. THE SCREENSHOTS KEPT (round FR, the user's answer 7) ------------
    // The newest screenshots up to the cap, the oldest deleted as new ones come (until FR the capture STOPPED at the
    // cap: the review's 22-hour recording kept its first 68 minutes), plus every one from a set time before a freeze
    // to as long after it, whatever its age. Here the cap is 1 MB, the window shows noise (a screenshot is tens of KB)
    // taken every 60 ms, and the time around a freeze 600 ms.
    {
        const QString root13 = root + QStringLiteral("/rolling");
        QLabel noise(&window);
        noise.setGeometry(window.rect());
        QImage grain(window.size(), QImage::Format_RGB32);
        QRandomGenerator dice(20261212);
        for (int y = 0; y < grain.height(); ++y) {
            auto *row = reinterpret_cast<quint32 *>(grain.scanLine(y));
            for (int x = 0; x < grain.width(); ++x)
                row[x] = 0xff000000u | (dice.generate() & 0xffffffu);
        }
        noise.setPixmap(QPixmap::fromImage(grain));
        noise.show();
        settle(150);
        rec->setOutputRoot(root13);
        rec->setCaptureIntervalMs(60);
        rec->setSessionCapMB(1);
        rec->setFreezeKeepMsForTest(600);
        activate(&window);
        rec->startRecording();
        const QString dir13 = rec->sessionDir();
        settle(3000);
        frWatchdogLongBlock(900);
        settle(4000);
        rec->stopRecording();
        rec->setCaptureIntervalMs(200);
        rec->setSessionCapMB(400);
        rec->setFreezeKeepMsForTest(0);
        rec->setOutputRoot(root);
        noise.hide();

        double startedAt = -1.0, lasted = -1.0;
        for (const QJsonObject &o : records(dir13))
            if (o.value(QLatin1String("type")).toString() == QLatin1String("freezeEnd")) {
                startedAt = o.value(QLatin1String("startedAt")).toDouble();
                lasted = o.value(QLatin1String("ms")).toDouble();
            }
        const double from = startedAt - 600.0, until = startedAt + lasted + 600.0;
        qint64 rollingBytes = 0, biggest = 0;
        int aroundBefore = 0, aroundAfter = 0, olderLeft = 0, files = 0;
        for (const QFileInfo &fi : QDir(dir13 + QStringLiteral("/screenshots")).entryInfoList(QDir::Files)) {
            const double t = fi.fileName().mid(1, 8).toDouble();
            ++files;
            biggest = qMax(biggest, fi.size());
            if (startedAt >= 0.0 && t >= from && t <= until)
                (t < startedAt ? aroundBefore : aroundAfter) += 1;
            else
                rollingBytes += fi.size();
            if (startedAt >= 0.0 && t >= startedAt - 2500.0 && t <= startedAt - 1500.0)
                ++olderLeft;
        }
        QFile sum13(dir13 + QStringLiteral("/summary.txt"));
        const QString summary13 = sum13.open(QIODevice::ReadOnly | QIODevice::Text)
            ? QString::fromUtf8(sum13.readAll()) : QString();
        int deleted = 0;
        for (const QString &line : summary13.split(QLatin1Char('\n')))
            if (line.startsWith(QLatin1String("deleted by the ")))
                deleted = line.section(QLatin1String(": "), 1).section(QLatin1Char(' '), 0, 0).toInt();
        check(deleted > 0 && rollingBytes <= 1024 * 1024 + biggest && files > 0,
              "(fr-s1) THE NEWEST SCREENSHOTS KEPT: with a 1 MB cap the oldest are deleted as new ones come (the "
              "summary counts them), and the ones left outside a freeze's time hold no more than the cap and one "
              "screenshot",
              QStringLiteral("deleted %1; on disk %2 files, %3 KB outside the freeze's time (largest %4 KB)")
                  .arg(deleted).arg(files).arg(rollingBytes / 1024).arg(biggest / 1024));
        check(startedAt >= 0.0 && aroundBefore >= 3 && aroundAfter >= 3,
              "(fr-s2) THE SCREENSHOTS AROUND A FREEZE ARE KEPT whatever their age: those taken in the 600 ms before "
              "it began and the 600 ms after it ended are on disk, though megabytes of newer ones came after them",
              QStringLiteral("freeze at %1 ms for %2 ms; kept before it %3, after it %4")
                  .arg(startedAt, 0, 'f', 0).arg(lasted, 0, 'f', 0).arg(aroundBefore).arg(aroundAfter));
        check(startedAt >= 0.0 && olderLeft == 0,
              "(fr-s2) control: the screenshots taken 2.5 to 1.5 s before the freeze - outside its time - were "
              "deleted by the rule",
              QStringLiteral("%1 left").arg(olderLeft));
    }
#endif

    // --- 14. EACH BOX ONCE (round FR) -----------------------------------------
    // Qt tells every top-level window a box blocks; the review's recording counted 941 "modalOpen" for 73 boxes (one
    // per floating bar). A box over TWO top-level windows, and a message box opened over it: each box is logged once
    // as it opens and once as it closes, the inner one first, with the button that closed it.
    {
        const QString root14 = root + QStringLiteral("/boxes");
        QLabel second(QStringLiteral("a second top-level window"));
        second.resize(220, 80);
        second.move(window.geometry().topRight() + QPoint(20, 0));
        second.show();
        settle(150);
        struct BlockCounter : QObject
        {
            int n = 0;
            bool eventFilter(QObject *o, QEvent *e) override
            {
                if (e->type() == QEvent::WindowBlocked && o->isWidgetType()
                    && static_cast<QWidget *>(o)->isWindow())
                    ++n;
                return false;
            }
        } counter;
        qApp->installEventFilter(&counter);
        rec->setOutputRoot(root14);
        rec->startRecording();
        const QString dir14 = rec->sessionDir();
        settle(150);
        {
            QDialog outer(&window);
            outer.setWindowTitle(QStringLiteral("Outer Box"));
            outer.setModal(true);
            outer.resize(240, 140);
            QTimer::singleShot(250, &outer, [&outer] {
                QMessageBox inner(QMessageBox::Information, QStringLiteral("Inner Box"),
                                  QStringLiteral("Over the outer box."), QMessageBox::Ok, &outer);
                QTimer::singleShot(250, &inner, [&inner] { inner.button(QMessageBox::Ok)->click(); });
                inner.exec();
                QTimer::singleShot(150, &outer, [&outer] { outer.accept(); });
            });
            outer.exec();
        }
        settle(300);
        rec->stopRecording();
        qApp->removeEventFilter(&counter);
        rec->setOutputRoot(root);
        QStringList opens, closes;
        for (const QJsonObject &o : records(dir14)) {
            const QString type = o.value(QLatin1String("type")).toString();
            if (type == QLatin1String("modalOpen"))
                opens << o.value(QLatin1String("title")).toString();
            else if (type == QLatin1String("modalClose"))
                closes << QStringLiteral("%1/%2").arg(o.value(QLatin1String("title")).toString(),
                                                      o.value(QLatin1String("closedBy")).toString());
        }
        check(opens == QStringList{QStringLiteral("Outer Box"), QStringLiteral("Inner Box")}
                  && closes == QStringList{QStringLiteral("Inner Box/OK"), QStringLiteral("Outer Box/")},
              "(fr-m1) EACH BOX ONCE: a box over two top-level windows and a message box opened over it - one "
              "modalOpen and one modalClose each, the inner closed first, by OK",
              QStringLiteral("opens [%1], closes [%2]").arg(opens.join(QLatin1String(", ")),
                                                           closes.join(QLatin1String(", "))));
        check(counter.n >= 3,
              "(fr-m1) control: Qt told the windows they were blocked three times or more (the outer box blocked two "
              "windows, the inner one the outer box)",
              QStringLiteral("%1 times").arg(counter.n));
    }

    // --- 15. EVERY KEY PRESS, AND EACH MENU FIRING ONCE (round FR) --------------
    // Until FR any second log of one action within 250 ms was dropped, so quick repeated presses of Ctrl+Z were lost;
    // and a menu entry whose own work outlasted 250 ms was logged twice, because its parent menu relays the trigger
    // only after that work (the review's 18 "MP4 Video..." for 9 exports: File > Export > MP4 Video... and its file
    // dialog). Two Ctrl+Z 60 ms apart through the shortcut map, then an entry of a submenu opened from its parent menu
    // (as File > Export is), whose work holds a box open for 400 ms.
    {
        const QString root15 = root + QStringLiteral("/presses");
        QAction undo2(QStringLiteral("Undo Stroke"), &window);
        undo2.setShortcut(QKeySequence(Qt::CTRL | Qt::Key_Z));
        window.addAction(&undo2);
        int undoFired = 0, slowFired = 0;
        QObject::connect(&undo2, &QAction::triggered, [&undoFired] { ++undoFired; });
        QMenu fileMenu(&window);
        fileMenu.addAction(&undo2);
        QMenu *exportMenu = fileMenu.addMenu(QStringLiteral("Export"));
        QAction *slow = exportMenu->addAction(QStringLiteral("Export Slowly"));
        QObject::connect(slow, &QAction::triggered, &window, [&window, &slowFired] {
            ++slowFired;
            QDialog box(&window);
            box.setModal(true);
            QTimer::singleShot(400, &box, [&box] { box.accept(); });
            box.exec();
        });
        rec->setOutputRoot(root15);
        activate(&window);
        rec->startRecording();
        const QString dir15 = rec->sessionDir();
        settle(150);
        const bool firstClaimed = qt_sendShortcutOverrideEvent(&window, 0, Qt::Key_Z, Qt::ControlModifier);
        settle(60);
        const bool secondClaimed = qt_sendShortcutOverrideEvent(&window, 0, Qt::Key_Z, Qt::ControlModifier);
        settle(200);
        // File, then Export opened from it (Right on its entry: the submenu knows the menu that opened it), then the
        // slow entry clicked.
        fileMenu.popup(window.mapToGlobal(QPoint(10, 10)));
        settle(150);
        fileMenu.setActiveAction(exportMenu->menuAction());
        QKeyEvent right(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
        QApplication::sendEvent(&fileMenu, &right);
        settle(250);
        const bool subOpen = exportMenu->isVisible();
        const QPoint item = exportMenu->actionGeometry(slow).center();
        QMouseEvent down(QEvent::MouseButtonPress, QPointF(item), exportMenu->mapToGlobal(item), Qt::LeftButton,
                         Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(exportMenu, &down);
        QMouseEvent up(QEvent::MouseButtonRelease, QPointF(item), exportMenu->mapToGlobal(item), Qt::LeftButton,
                       Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(exportMenu, &up);
        settle(800);
        rec->stopRecording();
        rec->setOutputRoot(root);
        window.removeAction(&undo2);
        int undoLogged = 0, slowLogged = 0;
        for (const QJsonObject &o : records(dir15))
            if (o.value(QLatin1String("type")).toString() == QLatin1String("action")) {
                const QString text = o.value(QLatin1String("text")).toString();
                undoLogged += text == QLatin1String("Undo Stroke") ? 1 : 0;
                slowLogged += text == QLatin1String("Export Slowly") ? 1 : 0;
            }
        check(firstClaimed && secondClaimed && undoFired == 2 && undoLogged == 2,
              "(fr-a1) EVERY KEY PRESS: two Ctrl+Z 60 ms apart fire the action twice and are logged twice (the old "
              "250 ms window dropped the second)",
              QStringLiteral("claimed %1/%2, fired %3, logged %4").arg(firstClaimed).arg(secondClaimed)
                  .arg(undoFired).arg(undoLogged));
        check(subOpen && slowFired == 1 && slowLogged == 1,
              "(fr-a2) EACH MENU FIRING ONCE: a submenu's entry whose own work holds a box open for 400 ms is logged "
              "once - its parent menu's relay, after the work, is not a second record",
              QStringLiteral("submenu open %1, fired %2, logged %3").arg(subOpen).arg(slowFired).arg(slowLogged));
    }

    // --- 16. THE WINDOW'S TITLE IN THE LOG (round FR) ---------------------------
    // The title as the user sees it - Qt's "[*]" a star while the window is marked modified - when the recording
    // starts and whenever it changes (a hand test's "the title bar names ..." can then be read from the log).
    {
        const QString root16 = root + QStringLiteral("/title");
        window.setWindowTitle(QStringLiteral("SANKO TV - First Project[*]"));
        window.setWindowModified(false);
        rec->setOutputRoot(root16);
        rec->startRecording();
        const QString dir16 = rec->sessionDir();
        settle(100);
        window.setWindowModified(true);
        settle(100);
        window.setWindowTitle(QStringLiteral("SANKO TV - Second Project[*]"));
        settle(100);
        window.setWindowModified(false);
        settle(100);
        rec->stopRecording();
        rec->setOutputRoot(root);
        QStringList titles;
        for (const QJsonObject &o : records(dir16))
            if (o.value(QLatin1String("type")).toString() == QLatin1String("windowTitle"))
                titles << o.value(QLatin1String("title")).toString();
        const QStringList expected{QStringLiteral("SANKO TV - First Project"),
                                   QStringLiteral("SANKO TV - First Project*"),
                                   QStringLiteral("SANKO TV - Second Project*"),
                                   QStringLiteral("SANKO TV - Second Project")};
        check(titles == expected,
              "(fr-t1) THE WINDOW'S TITLE IN THE LOG: as the recording starts and at each change, as the user sees it "
              "(the star while the window is marked modified)",
              QStringLiteral("[%1]").arg(titles.join(QLatin1String(" | "))));
        window.setWindowTitle(QString());
    }

    // --- 11. quitting while recording (2026-10-31) -------------------------
    // A child process records, then: quits through the event loop, as the
    // app does (the 2A hand test's crash); is destroyed with no loop; or
    // (control) stops first. Each must exit cleanly with its session
    // finished: summary.txt, and sessionEnd the last record.
    auto runChild = [&](const QString &mode) {
        const QString childRoot = root + QStringLiteral("/quit_") + mode;
        QDir(childRoot).removeRecursively();
        QDir().mkpath(childRoot);
        QProcess p;
        p.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--quit-child"), mode, childRoot});
        const bool done = p.waitForFinished(60000);
        const int code = done && p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
        QString session;
        for (const QFileInfo &fi : QDir(childRoot).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
            if (QFileInfo::exists(fi.absoluteFilePath() + QStringLiteral("/events.jsonl")))
                session = fi.absoluteFilePath();
        QString last;
        QFile f(session + QStringLiteral("/events.jsonl"));
        if (f.open(QIODevice::ReadOnly))
            while (!f.atEnd()) {
                const QByteArray line = f.readLine().trimmed();
                if (!line.isEmpty())
                    last = QJsonDocument::fromJson(line).object().value(QStringLiteral("type")).toString();
            }
        const bool summary = QFileInfo::exists(session + QStringLiteral("/summary.txt"));
        const bool ok = code == 0 && summary && last == QLatin1String("sessionEnd");
        return qMakePair(ok, QStringLiteral("exit 0x%1, summary %2, last record '%3'")
                                 .arg(uint(code), 0, 16).arg(summary).arg(last));
    };
    const auto quitRun = runChild(QStringLiteral("quit"));
    check(quitRun.first,
          "QUITTING WHILE RECORDING (the app's own quit): the child exits cleanly and the "
          "session is finished - sessionEnd last, summary written",
          quitRun.second);
    const auto destroyRun = runChild(QStringLiteral("destroy"));
    check(destroyRun.first,
          "the application destroyed with no event loop while recording: exits cleanly, the "
          "session finished",
          destroyRun.second);
    const auto stopRun = runChild(QStringLiteral("stop"));
    check(stopRun.first,
          "control: a child that stops recording before it quits exits cleanly with its session "
          "finished",
          stopRun.second);

    std::printf("%s (%d failure%s)\n",
                failures ? "RESULT FAIL" : "RESULT PASS", failures,
                failures == 1 ? "" : "s");
    return failures;
}

#include "MainWindow.h"
#include "SankoSettings.h"
#include "SankoTheme.h"

#ifdef SANKOTV_DEV_RECORDER
#include "devrecorder/DevRecorder.h" // TEMP dev tool; see that header to remove
#include <QMetaMethod>               // the signal that first marks a project unsaved, named for the recorder (4E1b)
// THE GENERATED GIT-HEAD HEADER MUST BE INCLUDED IN THIS FILE. The
// SANKOTV_GIT_HEAD macro is consumed by an #ifdef in THIS translation
// unit (the HostInfo built in the constructor below); for months it was
// included only in DevRecorder.cpp — where nothing uses it — so the
// #ifdef here silently compiled the empty-string branch and every
// recording's system.txt carried "git:" with no value. That replaced the
// configure-time hash that LIED (c7b1b37c5's motivation) with a hash
// that WASN'T THERE, and the old lie is exactly why nobody noticed. The
// #error below turns the third silent failure into a build failure
// (proven: removing the include fails the build with C1189).
#ifdef SANKOTV_GIT_HEAD_GENERATED
#include "SankoGitHead.h"
#endif
#ifndef SANKOTV_GIT_HEAD
#error "SankoGitHead.h did not reach MainWindow.cpp - system.txt would \
silently lose its git provenance again. Fix the include, do not delete \
this fence."
#endif
#include "DrawingCanvas.h"
#include "FloatingToolWindow.h"
#include <QApplication>
#include <QCoreApplication>
#include <QTimer>
#endif

#include "SankoColorPicker.h" // Preferences > Keyframes' Custom... (batch I-1b round 2)
#include "SankoKeyColors.h"
#include "SankoNoteStyle.h"
#include "SankoOnionSkin.h"          // Preferences > Onion Skin (batch I-2)
#include "SankoLightTable.h"         // Preferences > Light Table (OS-1)
#include "brushlib/StudioControls.h" // its "Drawings shown" rows: the shared segmented row
#include "SankoTimelineTheme.h"
#include "SankoTip.h"
#include "AnimaticPage.h"
#include "AnimaticTimeline.h"
#include "ConsistencyBoard.h"
#include "DashboardPage.h"
#include "MediaCopyProgress.h"
#include "NewProjectDialog.h"
#include "LayerFolder.h"
#include "Layer3D.h" // the 3D layers' host: closed with the project (Camera Phase 3, round 3B)
#include "ProjectResize.h"
#include "ProjectSettingsDialog.h"
#include "ResizeProjectDialog.h"
#include "StageMarginDialog.h"
#include "ProjectIO.h"
#include "ProtectedFolders.h"
#include "RecentProjects.h"
#include "ScriptEditorPage.h"
#include "StoryboardModel.h"
#include "camera/ShotCamera.h"
#include "StoryboardPage.h"
#include "SankoStandardSlider.h" // Preferences' sliders: the standard one, the Zoom Toolbar's
#include "export/MovieEncoder.h"
#include "export/ProjectExport.h"

#include <QAction>
#include <QAbstractButton>
#include <QDialog>
#include <QEnterEvent>
#include <QPainter>
#include <QPolygonF>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QProgressBar>
#include <QProgressDialog>
#include <QSaveFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QKeySequence>
#include <QLabel>
#include <QListWidget>
#include <QCheckBox>
#include <QMenu>
#include <QSet>
#include <QMenuBar>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QUndoStack>
#include <QUuid>
#include <QVBoxLayout>
#include <Qt>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QFuture>
#include <QLocale>
#include <QRadioButton>
#include <QSpinBox>
#include <QThread>
#include <QThreadPool>
#include <QUrl>
#include <QDragEnterEvent> // 3D model files dropped on the window (round 3D)
#include <QDropEvent>
#include <QMimeData>
#include <QtConcurrent/QtConcurrentRun>

#include <atomic>

#include "ProjectMedia.h"    // isInAssets: a recovered document's audio
#include "ProjectRecovery.h" // auto-save and crash recovery (2026-11-04)

// A RECOVERY COPY IN FLIGHT (2026-11-05). Everything its worker needs was
// taken on the UI thread as shared copies (the plan's images, the panels'
// layer snapshots, the manifest's JSON); the worker writes and reports back
// here; the UI thread releases it (the snapshots hold QPixmap caches).
struct RecoveryCopyRun
{
    quint64 serial = 0;
    QString base;   // the project the copy is of
    QString target; // its manifest
    ProjectIO::ImagePlan plan;
    QJsonObject root; // the manifest, header included
    bool failAtManifest = false;
    std::atomic<bool> cancel{false};
    std::atomic<bool> hold{false}; // the gate's: the worker waits at its start
    QFuture<void> future;
    QElapsedTimer clock; // from the tick
    qint64 uiMs = 0;     // the tick's own time on the UI thread
    // The worker's report, read after the future finishes.
    bool imagesOk = false;
    bool committed = false;
    Qt::HANDLE manifestThread = nullptr;
    qint64 bytes = 0;
};

// A SAVE IN FLIGHT (saving step 2, 2026-11-23). As the recovery copy's: everything its
// worker needs was taken on the UI thread at Ctrl+S - the plan's images and panel
// snapshots as shared copies, the project file's text - and the worker writes and
// reports back here; the UI thread releases it.
struct SaveRun
{
    quint64 serial = 0;
    QString path;                    // the project file it writes
    bool saveAs = false;             // (saving step 3) a Save As: the name it takes, the one it had
    QString previousName;
    quint64 editSerial = 0;          // the window's count of edits at the snapshot
    bool onUiThread = false;         // the checks' control: the writer of before this step
    bool cancelledRecovery = false;  // a recovery copy in flight was told to stop for it
    ProjectIO::ImagePlan plan;       // every image to write
    ProjectIO::WriteResult written;  // the snapshot's own result (the text, the skips, the audio)
    QJsonObject root;                // the project file's text
    ProjectIO::SaveOptions options;
    std::atomic<bool> hold{false};   // the gate's: the worker waits at its start
    QFuture<void> future;
    QElapsedTimer clock;             // from Ctrl+S
    qint64 uiMs = 0;                 // the snapshot's own time on the UI thread
    // The worker's report, read after the future finishes.
    ProjectIO::PlanResult images;
    bool switchRan = false;
    ProjectIO::SwitchResult switched;
    Qt::HANDLE switchThread = nullptr;
};

namespace {
// What a save does off the UI thread: every image of its plan, and only when each of
// them is on disk, the project file - the one switch - and the tidying after it.
void runSaveWork(SaveRun *r)
{
    if (!r->onUiThread) {
        while (r->hold.load())
            QThread::msleep(2);
        r->images = ProjectIO::runSavePlan(r->plan, &r->root);
        if (!r->images.ok)
            return;
    }
    r->switchThread = QThread::currentThreadId();
    r->switched = ProjectIO::switchProjectFile(r->path, r->root, r->options);
    r->switchRan = true;
}

// "Finishing the save..." (Figma S-1, 675:755): what waits for a running save shows
// this. No buttons and no way to close it - Esc and Alt+F4 do nothing - it goes by
// itself when the save has ended. It never cancels the save.
class FinishingSaveBox : public QDialog
{
public:
    explicit FinishingSaveBox(QWidget *parent)
        : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint)
    {
        setObjectName(QStringLiteral("finishingSaveBox"));
        setModal(true);
        setFixedWidth(340);
        setStyleSheet(SankoTheme::themed(
            "QDialog#finishingSaveBox { background-color: #161616; border: 1px solid #2a2a2a; border-radius: 8px; }"
            "QLabel { color: #e6e6e6; font-size: 13px; background: transparent; }"
            "QProgressBar { background-color: #262626; border: none; border-radius: 2px; }"
            "QProgressBar::chunk { background-color: %ACCENT%; border-radius: 2px; }"));
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(20, 24, 20, 26);
        layout->setSpacing(18);
        auto *words = new QLabel(QString::fromUtf8("Finishing the save\xE2\x80\xA6"), this);
        words->setObjectName(QStringLiteral("finishingSaveText"));
        layout->addWidget(words);
        auto *bar = new QProgressBar(this);
        bar->setRange(0, 0); // no end to show: it runs until the save has ended
        bar->setTextVisible(false);
        bar->setFixedHeight(4);
        layout->addWidget(bar);
    }
    void reject() override {} // Esc closes nothing

protected:
    void closeEvent(QCloseEvent *event) override { event->ignore(); } // nor does Alt+F4
};
} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), m_imageLedger(std::make_unique<ProjectIO::ImageLedger>())
{
    setObjectName(QStringLiteral("SankoTVMainWindow")); // stable saveState key
    setAcceptDrops(true); // 3D model files dropped on the window (round 3D): dragEnterEvent, dropEvent
    // THE WINDOW'S MINIMUM WIDTH IS ITS CONTENT'S (Part B, 2026-10-18: the
    // user's rule that the timeline section can never be made narrower
    // than its header's floor - the docks or the window give way instead).
    // Only the height is fixed here; with no explicit minimum width Qt's
    // layout sets it to the layout's own minimum (QLayout's default size
    // constraint), which is the docks at their minimums plus the central
    // column at its - and the timeline's floor is the column's minimum
    // (AnimaticPage::layoutHeader). It used to be a flat 1280 x 720, which
    // let the window shrink under the content and cut the header's right
    // group at the edge.
    setMinimumHeight(720);

    // Every note and hover tooltip drawn as the Brush bar's tip (batch C; SankoTip.h),
    // installed before any child exists. Qt's own label, which it mirrors unseen, keeps
    // the note style (Phase 1B) that sizes and places it.
    installSankoTips();
    applySankoNoteStyle();
    loadKeyColors(); // Preferences > Keyframes, before anything paints a key (batch I-1b round 2)
    loadOnionSkin(); // Preferences > Onion Skin, before the canvas makes a ghost (batch I-2)

    setupMenuBar();

    m_stack = new QStackedWidget(this);
    m_dashboard = new DashboardPage;
    m_scriptEditor = new ScriptEditorPage;
    m_storyboard = new StoryboardPage;
    // The animatic is not a page any more: it is the timeline section of
    // the storyboard workspace, which creates and owns it. This window still
    // reaches it for the things it always did - the project's audio path
    // and frame rate, and its "the document changed" signal.
    m_animatic = m_storyboard->animatic();
    m_consistencyBoard = new ConsistencyBoard;
    // (A Generation page was created here: AI video clips through fal.ai,
    // reached from the old Animatic screen. It was removed with that screen;
    // the take data it wrote is still read and written by ProjectIO, with no
    // UI. HANDOFF "Pass 3" names the commit to revive it from.)

    // ONE app-wide chronological undo history: drawing, selection, panel,
    // and transform actions all funnel into this shared stack.
    m_undoStack = new QUndoStack(this);
    m_undoStack->setUndoLimit(60);
    m_storyboard->setUndoStack(m_undoStack);

    // UNSAVED-CHANGES BACKSTOP. Every undoable change marks the project
    // dirty BY CONSTRUCTION rather than by someone remembering to wire it:
    // strokes, fills, erases, pastes, transforms, layer stack edits, panel
    // add/remove/move and perspective edits are all undo commands, and so
    // is any command type added in future. Enumerating them by hand would
    // age badly; the risk being guarded against is a change type nobody
    // wired.
    //
    // One command is excluded. Changing what is SELECTED does not change
    // the document, so a marquee drag must not claim there is work to save.
    // The command identifies itself (SelectionCommand::id()) rather than
    // being matched by its text.
    connect(m_undoStack, &QUndoStack::indexChanged, this, [this](int index) {
        if (index <= 0)
            return; // undone back to the start: nothing was just done
        const QUndoCommand *command = m_undoStack->command(index - 1);
        if (command && command->id() == 0x5E1EC7)
            return; // selection: not a document change
        markDirty();
    });
    // SAVED AGAIN AFTER UNDO (round FR, the user's answer 6 of 2026-12-12: "a project undone back to its saved state
    // counts as saved again"). A completed save marks where the history stands (markSavedTo); an Undo or a Redo that
    // brings it back there makes the project saved again - no star, no question at exit, no recovery copies - unless
    // something the history cannot take back has changed since (m_offStackDirty), or a save is under way (what it
    // writes is not what the window now holds). Qt's own clean state does the bookkeeping: it is lost for good when
    // the marked command falls off the 60-command limit or another command merges into it - then only a save makes the
    // project saved, as before. (QUndoStack signals indexChanged before cleanChanged, so the edit that the step's undo
    // reported is already counted here.)
    connect(m_undoStack, &QUndoStack::cleanChanged, this, [this](bool clean) {
        if (clean && m_dirty && !m_offStackDirty && !m_saveRun)
            setClean();
    });

    m_storyboard->setConsistencyEntries(&m_consistencyEntries); // read-only
    m_consistencyBoard->setEntries(&m_consistencyEntries);      // read-write

    // Paste / Paste in Place enable once a panel lands on the clipboard.
    // The changes the undo stack cannot see, because they are not undoable:
    // Shot Info fields and the consistency entries. Each page says so
    // itself rather than the window guessing from repaints. (Round FR: they
    // keep the project unsaved whatever Undo does next.)
    connect(m_storyboard, &StoryboardPage::documentChanged, this,
            &MainWindow::markDirtyOffStack);
    // (The animatic used to be connected here for its duration drags and
    // its audio track. Both are undoable commands now and reach the flag
    // through the undo stack above; it has no documentChanged any more.)
    // Remove Audio is offered only while there is a track to remove.
    connect(m_animatic, &AnimaticPage::audioStateChanged, this,
            &MainWindow::updateAudioActions);
    // A track locked, hidden or muted (Part B): not an undo command (the
    // user's decision c), so it marks the project unsaved from here; the
    // Edit menu's audio entries follow the AUDIO lock.
    connect(m_animatic, &AnimaticPage::tracksChanged, this, &MainWindow::markDirtyOffStack);
    connect(m_animatic, &AnimaticPage::tracksChanged, this,
            &MainWindow::updateAudioActions);
    if (m_consistencyBoard)
        connect(m_consistencyBoard, &ConsistencyBoard::documentChanged, this,
                &MainWindow::markDirtyOffStack);
    // Pixel edits also arrive here directly. Redundant with the undo-stack
    // backstop (they are undoable), and kept for exactly that reason: a
    // pixel change that somehow never reached the stack still counts.
    if (auto *canvas = m_storyboard->findChild<DrawingCanvas *>()) {
        connect(canvas, &DrawingCanvas::contentChanged, this,
                &MainWindow::markDirty);
        connect(canvas, &DrawingCanvas::layersChanged, this,
                &MainWindow::markDirty);
    }

    connect(m_storyboard, &StoryboardPage::panelClipboardChanged, this, [this](bool available) {
        m_panelPasteAvailable = available;
        refreshPasteAction();
        if (m_pastePanelInPlaceAct)
            m_pastePanelInPlaceAct->setEnabled(available);
    });
    connect(m_storyboard, &StoryboardPage::layerKeyPasteChanged, this, &MainWindow::refreshPasteAction);

    m_stack->addWidget(m_dashboard);        // index 0
    m_stack->addWidget(m_scriptEditor);     // index 1
    m_stack->addWidget(m_storyboard);       // index 2 (the workspace)
    m_stack->addWidget(m_consistencyBoard); // index 3

    // Dashboard -> New Project window -> Script Editor. Through the same
    // guarded request File > New Project uses: see requestNewProject().
    connect(m_dashboard, &DashboardPage::newProjectRequested, this,
            &MainWindow::requestNewProject);

    // Script Editor: parse materializes scenes; Continue navigates.
    connect(m_scriptEditor, &ScriptEditorPage::backRequested, this, [this] {
        m_stack->setCurrentWidget(m_dashboard);
    });
    connect(m_scriptEditor, &ScriptEditorPage::scenesReady, this,
            [this](const QJsonArray &scenes) { onScenesReady(scenes); });
    connect(m_scriptEditor, &ScriptEditorPage::continueRequested, this, [this] {
        if (m_scenes.isEmpty())
            return;
        m_storyboard->loadScenes(m_scenes);
        m_stack->setCurrentWidget(m_storyboard);
    });

    // Storyboard -> Script Editor. (There is no Storyboard <-> Animatic any
    // more: the animatic is in the workspace, fed by StoryboardPage's own
    // loadScenes / detachScenes, so it holds the project's scenes from the
    // moment a project opens instead of from the first visit.)
    connect(m_storyboard, &StoryboardPage::backRequested, this, [this] {
        m_stack->setCurrentWidget(m_scriptEditor);
    });

    // Storyboard <-> Consistency Board.
    connect(m_storyboard, &StoryboardPage::settingsRequested, this,
            [this] { onPreferences(); });
    // A right-click on the Light Table's or the Onion Skin's button: its page (OS-1).
    connect(m_storyboard, &StoryboardPage::preferencesPageRequested, this,
            [this](const QString &page) { openPreferencesAt(page); });
    connect(m_storyboard, &StoryboardPage::consistencyBoardRequested, this, [this] {
        m_consistencyBoard->refresh();
        m_stack->setCurrentWidget(m_consistencyBoard);
    });
    connect(m_consistencyBoard, &ConsistencyBoard::backRequested, this, [this] {
        m_stack->setCurrentWidget(m_storyboard);
    });

    setCentralWidget(m_stack);

    // The start window's own two ways into a project. Both reach the paths
    // the menu uses - the file picker, and THE open path with its
    // unsaved-changes prompt and its missing-file handling - so a card
    // click cannot do anything File > Open Recent would not.
    connect(m_dashboard, &DashboardPage::openProjectRequested, this,
            &MainWindow::onOpenProject);
    connect(m_dashboard, &DashboardPage::openRecentRequested, this,
            &MainWindow::openProject);
    // What surrounds the page depends on which page it is.
    connect(m_stack, &QStackedWidget::currentChanged, this, [this] {
        updateChromeForPage();
        updateAudioActions(); // they belong to the workspace page only
    });

    updateSaveActions();
    updateTitle();

    // AUTO-SAVE AND CRASH RECOVERY (2026-11-04): a recovery copy every N
    // minutes while the project has unsaved changes, between actions; a
    // tick that finds the artist holding something retries every 250 ms
    // until the hold ends.
    m_sessionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_recoveryLedger = std::make_unique<ProjectIO::ImageLedger>();
    // The copy's writing runs here, off the UI thread (2026-11-05); one at a
    // time - the next tick takes whatever changed since.
    m_uiThread = QThread::currentThreadId();
    m_recoveryPool = new QThreadPool(this);
    m_recoveryPool->setMaxThreadCount(1);
    m_recoveryTimer = new QTimer(this);
    connect(m_recoveryTimer, &QTimer::timeout, this, [this] { onRecoveryTick(); });
    m_recoveryRetry = new QTimer(this);
    m_recoveryRetry->setInterval(250);
    connect(m_recoveryRetry, &QTimer::timeout, this, [this] {
        if (!m_recoveryPending)
            m_recoveryRetry->stop();
        else if (!actionInProgress())
            onRecoveryTick();
    });
    m_recoveryMinutes =
        qBound(0, sankoSettings().value(QStringLiteral("recovery/minutes"), 2).toInt(), 10);
    // THE SAVE IN THE BACKGROUND (saving step 2, 2026-11-23): a Save's writing runs
    // here, off the UI thread, one save at a time. A failed save's message waits for a
    // stroke in flight to end, looked for every 250 ms as the recovery copy's tick is.
    m_savePool = new QThreadPool(this);
    m_savePool->setMaxThreadCount(1);
    m_saveFailureRetry = new QTimer(this);
    m_saveFailureRetry->setInterval(250);
    connect(m_saveFailureRetry, &QTimer::timeout, this, [this] { tellSaveFailure(); });
    updateSavedIndicator();

#ifdef SANKOTV_DEV_RECORDER
    // TEMP developer recorder — remove with app/src/devrecorder/ and the
    // CMake block (option SANKOTV_DEV_RECORDER). Nothing else depends on it.
    {
        auto *rec = devrec::Recorder::instance();
        rec->initialize(this,
                        {QStringLiteral("SankoTV"),
                         QCoreApplication::applicationVersion(),
#ifdef QT_NO_DEBUG
                         QStringLiteral("Release"),
#else
                         QStringLiteral("Debug"),
#endif
#ifdef SANKOTV_GIT_HEAD
                         // Captured at BUILD time, and marked "+dirty" when
                         // built from uncommitted work — a build from a
                         // dirty tree is not any commit, and a bare hash
                         // cannot say so.
                         QStringLiteral(SANKOTV_GIT_HEAD),
#else
                         QString(),
#endif
                         // When the binary was built, which is what tells
                         // you whether it predates the work you are looking
                         // at. The hash alone never can.
                         QStringLiteral(__DATE__ " " __TIME__)});
        rec->setStateProvider([this]() -> QVariantMap {
            auto *canvas = m_storyboard
                ? m_storyboard->findChild<DrawingCanvas *>() : nullptr;
            if (!canvas)
                return {};
            const ::Brush &b = canvas->paintBrush();
            QVariantMap m{{QStringLiteral("tool"), int(canvas->tool())},
                          {QStringLiteral("brushSize"), b.size()},
                          {QStringLiteral("brushOpacity"), b.opacity()},
                          {QStringLiteral("brushHardness"), b.hardness()},
                          {QStringLiteral("color"), b.color().name()},
                          {QStringLiteral("zoom"), canvas->viewZoom()},
                          {QStringLiteral("rotation"),
                           canvas->viewRotation()}};
            // Symmetry (batch H): the switch and where the axis is (px from the frame's left
            // edge), so a recording says which strokes were mirrored, and across what.
            m.insert(QStringLiteral("symmetry"), canvas->symmetry());
            m.insert(QStringLiteral("symmetry.axis"), canvas->symmetryAxis());
            // Grab Control instrumentation: every floating toolbar's pill
            // state lands in each snapshot, so a stuck pill is visible in
            // the LOG even without pixels.
            for (QWidget *tl : QApplication::topLevelWidgets())
                if (auto *bar = qobject_cast<FloatingToolWindow *>(tl))
                    m.insert(QStringLiteral("bar.")
                                 + (bar->objectName().isEmpty()
                                        ? QString::fromLatin1(
                                              bar->metaObject()->className())
                                        : bar->objectName()),
                             QStringLiteral("%1,%2 vis=%3 pill=%4")
                                 .arg(bar->x())
                                 .arg(bar->y())
                                 .arg(int(bar->isVisible()))
                                 .arg(0));
            // The timeline's view (2026-10-16): a recording of "the
            // playhead left the view" had no zoom, offset, width or
            // playhead in it; the screenshots had to do. Now every poll
            // carries them, with the following state.
            if (auto *timeline = m_animatic
                    ? m_animatic->findChild<AnimaticTimeline *>() : nullptr)
                m.insert(timeline->devrecState());
            // The SHOT camera at the playhead (Phase 1A). "shotCam.", never
            // "camera": the recorder's cameraChange is the canvas VIEW.
            if (m_animatic)
                m.insert(m_animatic->shotCamDevrecState());
            // ...and the Camera tool's own state (Phase 1B).
            if (m_storyboard)
                m.insert(m_storyboard->shotCamToolDevrecState());
            // The panels at rest (batch 6b-V): what is held, and the last wait.
            if (m_storyboard && m_storyboard->layerFolder()) {
                const LayerFolder *folder = m_storyboard->layerFolder();
                const LayerFolder::Held held = folder->held();
                m.insert(QStringLiteral("layers.denseMB"), qRound64(held.denseBytes / 1048576.0));
                m.insert(QStringLiteral("layers.tilesMB"), qRound64(held.tileBytes / 1048576.0));
                m.insert(QStringLiteral("layers.dense"), held.denseLayers);
                m.insert(QStringLiteral("layers.atRest"), held.foldedLayers);
                m.insert(QStringLiteral("layers.lastUnfoldMs"), qRound(folder->lastUnfoldMs() * 10.0) / 10.0);
                m.insert(QStringLiteral("layers.lastUnfoldLayers"), folder->lastUnfoldLayers());
            }
            return m;
        });
        // Undo / Redo name their step ("Undo Move Camera"), asked before
        // the action runs (2026-10-27).
        rec->setActionDetailProvider([this](QAction *action) {
            return recorderActionDetail(action);
        });
        // One shotCamEdit event per camera edit (Phase 1B).
        if (m_storyboard)
            connect(m_storyboard, &StoryboardPage::shotCameraEdited, rec,
                    [rec](const QVariantMap &event) {
                        rec->logEvent(QStringLiteral("shotCamEdit"), event);
                    });
        // One layerDepth event per "Layer Depth" step (Phase 2B).
        if (m_storyboard)
            connect(m_storyboard, &StoryboardPage::layerDepthEdited, rec,
                    [rec](const QVariantMap &event) {
                        rec->logEvent(QStringLiteral("layerDepth"), event);
                    });
        // One layerMotion event per step of a layer's motion (batch I-1).
        if (m_storyboard)
            connect(m_storyboard, &StoryboardPage::layerMotionEdited, rec,
                    [rec](const QVariantMap &event) {
                        rec->logEvent(QStringLiteral("layerMotion"), event);
                    });
        // One layerDrawing event per step of a layer's run of drawings (batch I-2).
        if (m_storyboard)
            connect(m_storyboard, &StoryboardPage::layerDrawingEdited, rec,
                    [rec](const QVariantMap &event) {
                        rec->logEvent(QStringLiteral("layerDrawing"), event);
                    });
        rec->setCameraProvider([this]() -> QVariantMap {
            auto *canvas = m_storyboard
                ? m_storyboard->findChild<DrawingCanvas *>() : nullptr;
            return canvas ? canvas->devCameraState() : QVariantMap();
        });
        rec->setPressClassifier(
            [](QWidget *w, const QPoint &at) -> QVariantMap {
                auto *bar = qobject_cast<FloatingToolWindow *>(w);
                if (!bar)
                    return {};
                QWidget *child = bar->childAt(at);
                // Managed bars use the base helper; the unmanaged Size CTL
                // bar drags from background too, via the same rule.
                const bool background = bar->isManaged()
                    ? bar->isDragBackgroundAt(at)
                    : (bar->rect().contains(at) && !child);
                return {{QStringLiteral("grabAccepted"), background},
                        {QStringLiteral("hitRegion"),
                         background ? QStringLiteral("background")
                                    : QStringLiteral("child")},
                        {QStringLiteral("consumedBy"),
                         child ? QString::fromLatin1(
                                     child->metaObject()->className())
                               : QStringLiteral("toolbar")},
                        {QStringLiteral("dragThresholdPx"),
                         QApplication::startDragDistance()}};
            });
        QMenu *dev = menuBar()->addMenu(QStringLiteral("Developer"));
        dev->addAction(rec->toggleAction());
        dev->addAction(rec->markAction());
        // A recording whose folder Windows will not let it write (Controlled
        // Folder Access in Documents): said, not silently recorded nowhere.
        connect(rec, &devrec::Recorder::recordingRefused, this, [this](const QString &folder) {
            sayWriteFailed(QStringLiteral("Recording"),
                           QStringLiteral("The recording did not start."), folder,
                           QStringLiteral("recording"),
                           QStringLiteral("The recording did not start: its folder could not "
                                          "be written.\n\n%1")
                               .arg(QDir::toNativeSeparators(folder)),
                           QString(), false);
        });
        menuBar()->setCornerWidget(rec->indicatorWidget(),
                                   Qt::TopRightCorner);
        // Autostart (env-guarded): record from process start — startup
        // sequencing (camera writes, dock restores) happens before any
        // hotkey can arm the recorder. SANKOTV_DEVREC_AUTOSTART=<ms>
        // optionally stops and quits after that many milliseconds, so a
        // scripted startup-trail capture ends with a clean session summary.
        if (qEnvironmentVariableIsSet("SANKOTV_DEVREC_AUTOSTART")) {
            rec->startRecording();
            bool ok = false;
            const int ms =
                qEnvironmentVariable("SANKOTV_DEVREC_AUTOSTART").toInt(&ok);
            if (ok && ms > 0)
                QTimer::singleShot(ms, this, [rec] {
                    rec->stopRecording();
                    QCoreApplication::quit();
                });
        }
    }
#endif

    // LAST: every menu exists by now, the recorder's included.
    keepMenuShortcutsAlive();
    updateChromeForPage(); // the stack already shows the start window
}

// THE MENU BAR IS HIDDEN ON THE START WINDOW, and a hidden menu bar takes
// its shortcuts with it. Qt resolves a shortcut through the widgets its
// action is attached to; an action that lives only in a menu is attached to
// nothing visible once the bar is hidden. Measured before this was built
// (tests/_backups/seam_shortcutprobe_20261001.cpp): with the bar hidden,
// Ctrl+N fired 0 times, and so did the recorder's Ctrl+Shift+B even though
// it is an ApplicationShortcut; hiding the menus' entries instead of the
// bar killed them just the same.
//
// So every action that carries a shortcut is ALSO attached to the window
// itself. Measured: it then fires once with the bar hidden, and still once
// - not twice, not "ambiguous" - with the bar shown. Nothing about what the
// actions do changes; they were already window-wide while the bar showed,
// and each still guards itself (Save is disabled with no project, the Edit
// actions act only on the Storyboard).
void MainWindow::keepMenuShortcutsAlive()
{
    std::function<void(QMenu *)> adopt = [this, &adopt](QMenu *menu) {
        for (QAction *action : menu->actions()) {
            if (action->menu())
                adopt(action->menu());
            else if (!action->shortcut().isEmpty())
                addAction(action);
        }
    };
    for (QAction *top : menuBar()->actions())
        if (top->menu())
            adopt(top->menu());
}

// What surrounds the page. On the start window there is no menu bar: the
// page carries its own Open and New, and File / Edit / View / Developer
// have nothing to act on. Every other page gets the bar back.
//
// The developer recorder's indicator lives in the bar's corner, so it would
// vanish with the bar. It moves into the start window's header instead, and
// becomes clickable there - with the Developer menu out of sight, a click on
// it is the only way to start a recording with the mouse.
void MainWindow::updateChromeForPage()
{
    updateChromeFor(m_stack ? m_stack->currentWidget() : nullptr);
}

void MainWindow::updateChromeFor(const QWidget *page)
{
    const bool start = page && page == m_dashboard;
    menuBar()->setVisible(!start);
#ifdef SANKOTV_DEV_RECORDER
    auto *rec = devrec::Recorder::instance();
    QWidget *indicator = rec->indicatorWidget();
    if (start) {
        // Released from the bar FIRST: the bar keeps a pointer to its corner
        // widget and an event filter on it, and reparenting behind its back
        // leaves both dangling.
        if (menuBar()->cornerWidget(Qt::TopRightCorner) == indicator)
            menuBar()->setCornerWidget(nullptr, Qt::TopRightCorner);
        m_dashboard->setHeaderAccessory(indicator);
    } else {
        m_dashboard->setHeaderAccessory(nullptr);
        menuBar()->setCornerWidget(indicator, Qt::TopRightCorner);
        indicator->show(); // reparenting hides a widget
    }
    rec->setIndicatorInteractive(start);
#endif
}

MainWindow::~MainWindow()
{
    // No worker may outlive what it reports to. A save in flight is let end - it is
    // never cancelled - and its report is dropped: the window is going (closeEvent has
    // waited for it and read it; this is for a window deleted without a close).
    if (m_saveRun) {
        m_saveRun->hold.store(false);
        if (!m_saveRun->onUiThread)
            m_saveRun->future.waitForFinished();
        m_saveRun.reset();
    }
    finishRecoveryCopy(true);
    freeScenes();
}

// --- Menu -----------------------------------------------------------------

void MainWindow::setupMenuBar()
{
    QMenu *fileMenu = menuBar()->addMenu(QStringLiteral("File"));

    // New Project reaches the same dialog the Dashboard offers, so there is
    // one way to create a project rather than two that must agree.
    QAction *newAct = fileMenu->addAction(QStringLiteral("New Project..."));
    newAct->setShortcut(QKeySequence::New);
    connect(newAct, &QAction::triggered, this, &MainWindow::requestNewProject);

    QAction *openAct = fileMenu->addAction(QStringLiteral("Open Project..."));
    openAct->setShortcut(QKeySequence::Open);
    connect(openAct, &QAction::triggered, this, &MainWindow::onOpenProject);

    m_recentMenu = fileMenu->addMenu(QStringLiteral("Open Recent"));
    // Each entry's tooltip is its project's path: set since the menu was made, shown
    // since batch C (a QMenu shows only tooltips set on purpose, never an entry's text).
    m_recentMenu->setToolTipsVisible(true);
    // Rebuilt each time it opens: the list changes as projects are opened
    // and saved, including from the New Project window.
    connect(m_recentMenu, &QMenu::aboutToShow, this,
            &MainWindow::rebuildRecentMenu);
    rebuildRecentMenu();

    m_closeProjectAct = fileMenu->addAction(QStringLiteral("Close Project"));
    m_closeProjectAct->setShortcut(QKeySequence::Close); // Ctrl+W
    connect(m_closeProjectAct, &QAction::triggered, this,
            &MainWindow::onCloseProject);

    fileMenu->addSeparator();

    m_saveAct = fileMenu->addAction(QStringLiteral("Save Project"));
    m_saveAct->setShortcut(QKeySequence::Save);
    connect(m_saveAct, &QAction::triggered, this, &MainWindow::onSaveProject);

    m_saveAsAct = fileMenu->addAction(QStringLiteral("Save Project As..."));
    m_saveAsAct->setShortcut(QKeySequence::SaveAs);
    connect(m_saveAsAct, &QAction::triggered, this, &MainWindow::onSaveProjectAs);

    // RESTORE PREVIOUS SAVED VERSION (the safe save, 2026-11-23; Figma S-1 675:755,
    // approved that day): under Save Project As.... The version the last save replaced is
    // kept (Preferences > Saving); this opens it in the window, after a warning, and
    // changes nothing on disk until a save. Greyed when there is none - its tooltip then
    // says why (a QMenu shows only tooltips set on purpose) - and looked at again each
    // time the menu opens.
    m_restorePreviousAct = fileMenu->addAction(QStringLiteral("Restore Previous Saved Version..."));
    m_restorePreviousAct->setObjectName(QStringLiteral("fileRestorePrevious"));
    connect(m_restorePreviousAct, &QAction::triggered, this, [this] { restorePreviousVersion(); });
    fileMenu->setToolTipsVisible(true);
    connect(fileMenu, &QMenu::aboutToShow, this, [this] { refreshRestorePreviousAction(); });

    fileMenu->addSeparator();
    // Project Settings lives under File, NOT under Edit > Preferences:
    // Preferences are application-wide; these belong to the open project.
    m_projectSettingsAct = fileMenu->addAction(QStringLiteral("Project Settings..."));
    connect(m_projectSettingsAct, &QAction::triggered, this,
            &MainWindow::onProjectSettings);
    // TRIM HIDDEN ART (batch 6b-V, Q13): art outside a shrunk stage is kept until
    // the artist means otherwise.
    m_trimHiddenAct = fileMenu->addAction(QStringLiteral("Trim Hidden Art..."));
    m_trimHiddenAct->setObjectName(QStringLiteral("fileTrimHiddenArt"));
    connect(m_trimHiddenAct, &QAction::triggered, this, &MainWindow::onTrimHiddenArt);
    // CLEAN UP PROJECT FOLDER (2026-11-04): the id-named image files the
    // saved project no longer references, removed on the artist's word -
    // never by a save (the orphan rule), never a legacy name, never a file
    // of a panel the undo history can still bring back.
    m_cleanUpAct = fileMenu->addAction(QStringLiteral("Clean Up Project Folder..."));
    m_cleanUpAct->setObjectName(QStringLiteral("fileCleanUp"));
    connect(m_cleanUpAct, &QAction::triggered, this, &MainWindow::onCleanUpProjectFolder);
    // DISCARD RECOVERY COPY (2026-11-04): the copy left for the open project,
    // removed on the artist's word (a clean Save removes it too).
    m_discardRecoveryAct = fileMenu->addAction(QStringLiteral("Discard Recovery Copy"));
    m_discardRecoveryAct->setObjectName(QStringLiteral("fileDiscardRecovery"));
    connect(m_discardRecoveryAct, &QAction::triggered, this, &MainWindow::onDiscardRecoveryCopy);

    // EXPORT: the film, the panels, the board. This is where the old
    // Animatic screen's "Export MP4" button went (it sat in the workspace's
    // bottom bar between the passes); PNG and PDF are new beside it.
    // Enabled once the project has a panel (updateExportActions).
    fileMenu->addSeparator();
    m_exportMenu = fileMenu->addMenu(QStringLiteral("Export"));
    // (Its tooltips were shown for Stills Show Full Artwork's, batch C; that entry has none since the UI
    // tidy-up round - an entry is its name.)
    m_exportMp4Act = m_exportMenu->addAction(QStringLiteral("MP4 Video..."));
    connect(m_exportMp4Act, &QAction::triggered, this, &MainWindow::onExportMp4);
    m_exportPngAct = m_exportMenu->addAction(QStringLiteral("PNG Images..."));
    connect(m_exportPngAct, &QAction::triggered, this, &MainWindow::onExportPng);
    m_exportPdfAct = m_exportMenu->addAction(QStringLiteral("PDF Storyboard..."));
    connect(m_exportPdfAct, &QAction::triggered, this, &MainWindow::onExportPdf);
    // FULL ARTWORK (the user's decision 3, Phase 1B): PNG and PDF stills
    // show the shot at each panel's first frame; checked, they show the
    // whole panel instead, as before the camera. The MP4 is always the
    // shot. Off at every launch (a session choice, like the export dialogs'
    // folders being asked each time).
    m_exportMenu->addSeparator();
    m_exportFullArtworkAct =
        m_exportMenu->addAction(QStringLiteral("Stills Show Full Artwork"));
    m_exportFullArtworkAct->setObjectName(QStringLiteral("exportFullArtwork"));
    m_exportFullArtworkAct->setCheckable(true);
    m_exportFullArtworkAct->setChecked(false);
    // An entry is its name (the UI tidy-up round; until then its tooltip explained it: "PNG and PDF:
    // the whole panel instead of the camera's shot").

    fileMenu->addSeparator();

    // Exit does NOTHING but close the window, so the unsaved-changes prompt
    // has exactly one implementation (closeEvent) and the menu cannot drift
    // from what the X button does.
    //
    // Alt+F4 is shown as TEXT and deliberately not bound: Windows already
    // delivers it as a close request, and binding it would put a second
    // close path in front of the one that must stay correct.
    QAction *exitAct = fileMenu->addAction(QStringLiteral("Exit"));
    exitAct->setShortcutVisibleInContextMenu(false);
    exitAct->setText(QStringLiteral("Exit\tAlt+F4"));
    connect(exitAct, &QAction::triggered, this, [this] { close(); });

    QMenu *editMenu = menuBar()->addMenu(QStringLiteral("Edit"));

    // Clipboard actions (Storyboard page only). They act on the CANVAS
    // selection when one exists, falling back to the panel clipboard —
    // StoryboardPage::editCopy/editCut/editPaste route it. Focused text
    // fields keep their native Ctrl+C/X/V: Qt's ShortcutOverride lets
    // editors claim the keys before these window-level actions fire.
    auto editAction = [this, editMenu](const QString &text, const QKeySequence &shortcut,
                                       void (StoryboardPage::*slot)()) {
        QAction *action = editMenu->addAction(text);
        action->setShortcut(shortcut);
        connect(action, &QAction::triggered, this, [this, slot] {
            if (m_stack && m_stack->currentWidget() == m_storyboard && m_storyboard)
                (m_storyboard->*slot)();
        });
        return action;
    };
    // App-wide undo/redo (Ctrl+Z / Ctrl+Y or Ctrl+Shift+Z): ONE chronological
    // history shared with the Brush-bar Undo/Redo buttons — drawing,
    // selection, panel, and transform actions in strict order.
    m_undoAct = editAction(QStringLiteral("Undo"), QKeySequence(Qt::CTRL | Qt::Key_Z),
                           &StoryboardPage::editUndo);
    QAction *redoAct = editAction(QStringLiteral("Redo"),
                                  QKeySequence(Qt::CTRL | Qt::Key_Y),
                                  &StoryboardPage::editRedo);
    m_redoAct = redoAct;
    redoAct->setShortcuts({QKeySequence(Qt::CTRL | Qt::Key_Y),
                           QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)});
    editMenu->addSeparator();

    QAction *copyAct = editAction(QStringLiteral("Copy"), QKeySequence::Copy, &StoryboardPage::editCopy);
    QAction *cutAct = editAction(QStringLiteral("Cut"), QKeySequence::Cut, &StoryboardPage::editCut);
    m_pastePanelAct = editAction(QStringLiteral("Paste"), QKeySequence::Paste,
                                 &StoryboardPage::editPaste);
    m_pastePanelInPlaceAct = editAction(QStringLiteral("Paste in Place"),
                                        QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_V),
                                        &StoryboardPage::editPasteInPlace);
    // ONCE PER PRESS (the user's answer 3, 2026-11-26): a held Ctrl+X, Ctrl+C, Ctrl+V or
    // Ctrl+Shift+V never repeats. In hand test I1b-4 a held Ctrl+X cut the key and then the panel
    // under it; in I2-1 it ran Cut nine times. The key is still the action's while it is held
    // (Qt's shortcut map takes the repeats and drops them), so nothing behind it hears them.
    // Undo and Redo keep their repeat: holding Ctrl+Z steps back through the history.
    copyAct->setObjectName(QStringLiteral("editCopy"));
    cutAct->setObjectName(QStringLiteral("editCut"));
    m_pastePanelAct->setObjectName(QStringLiteral("editPaste"));
    m_pastePanelInPlaceAct->setObjectName(QStringLiteral("editPasteInPlace"));
    for (QAction *once : {copyAct, cutAct, m_pastePanelAct, m_pastePanelInPlaceAct})
        once->setAutoRepeat(false);
    // FLIP H / V (batch D; the user's D-2): the Move bar's two buttons, here too - part of the
    // open Move box. Greyed, with why as the tooltip, while no box is open (checked as the
    // menu opens).
    editMenu->addSeparator();
    m_flipHAct = editAction(QStringLiteral("Flip Horizontal"), QKeySequence(),
                            &StoryboardPage::editFlipHorizontal);
    m_flipHAct->setObjectName(QStringLiteral("editFlipHorizontal"));
    m_flipVAct = editAction(QStringLiteral("Flip Vertical"), QKeySequence(),
                            &StoryboardPage::editFlipVertical);
    m_flipVAct->setObjectName(QStringLiteral("editFlipVertical"));
    connect(editMenu, &QMenu::aboutToShow, this, [this, editMenu] {
        const bool can = m_stack && m_storyboard && m_stack->currentWidget() == m_storyboard
                         && m_storyboard->canFlipTransform();
        const QString why = QStringLiteral("Works on the Move tool's box: pick the Move tool (V) first.");
        sankoGreyWithReason(editMenu, m_flipHAct, why, !can);
        sankoGreyWithReason(editMenu, m_flipVAct, why, !can);
    });
    m_pastePanelAct->setEnabled(false);        // until something is copied
    m_pastePanelInPlaceAct->setEnabled(false); // (wired after m_storyboard exists)

    // The scratch audio track. The same two functions the audio track's
    // right-click menu calls (AnimaticPage::importAudio / removeAudio), so
    // the two ways in cannot drift apart. Created HERE, before
    // keepMenuShortcutsAlive runs, so that a shortcut given to either one
    // later survives the hidden menu bar without anyone remembering to
    // attach it. Disabled until a project is open (updateAudioActions).
    editMenu->addSeparator();
    // A 3D MODEL AS A LAYER (Camera Phase 3, round 3B; Figma C3-1 section 2: "in the Edit menu beside
    // Import Audio..."). The same function the bottom bar's Import 3D Model... button calls; and,
    // only while the active layer is a 3D layer whose model's file is not where the project says,
    // the way to point to it again, as Locate Audio File... is for the track. Enabled as the menu
    // opens (update3DActions).
    m_import3DAct = editMenu->addAction(QStringLiteral("Import 3D Model..."));
    m_import3DAct->setObjectName(QStringLiteral("editImport3DModel"));
    connect(m_import3DAct, &QAction::triggered, this, [this] {
        if (m_stack && m_stack->currentWidget() == m_storyboard && m_storyboard)
            m_storyboard->importModelToPanel();
    });
    m_locate3DAct = editMenu->addAction(QStringLiteral("Locate 3D Model File..."));
    m_locate3DAct->setObjectName(QStringLiteral("editLocate3DModel"));
    connect(m_locate3DAct, &QAction::triggered, this, [this] {
        if (m_stack && m_stack->currentWidget() == m_storyboard && m_storyboard)
            m_storyboard->locateActiveModelFile();
    });
    m_import3DAct->setEnabled(false);
    m_locate3DAct->setEnabled(false);
    connect(editMenu, &QMenu::aboutToShow, this, &MainWindow::update3DActions);
    m_importAudioAct = editMenu->addAction(QStringLiteral("Import Audio..."));
    connect(m_importAudioAct, &QAction::triggered, this, [this] {
        if (m_stack && m_stack->currentWidget() == m_storyboard && m_animatic)
            m_animatic->importAudio();
    });
    m_removeAudioAct = editMenu->addAction(QStringLiteral("Remove Audio"));
    connect(m_removeAudioAct, &QAction::triggered, this, [this] {
        if (m_stack && m_stack->currentWidget() == m_storyboard && m_animatic)
            m_animatic->removeAudio();
    });
    // For a project whose audio file is not where the project says: enabled
    // only then.
    m_locateAudioAct = editMenu->addAction(QStringLiteral("Locate Audio File..."));
    connect(m_locateAudioAct, &QAction::triggered, this, [this] {
        if (m_stack && m_stack->currentWidget() == m_storyboard && m_animatic)
            m_animatic->locateAudio();
    });
    // For an old project whose audio is a LINK to a file outside it: copy
    // the file into the project, so the project carries its sound. Enabled
    // only for a linked track whose file is there.
    m_copyAudioAct = editMenu->addAction(QStringLiteral("Copy Audio Into Project"));
    connect(m_copyAudioAct, &QAction::triggered, this, [this] {
        if (m_stack && m_stack->currentWidget() == m_storyboard && m_animatic)
            m_animatic->copyAudioIntoProject();
    });
    m_importAudioAct->setEnabled(false);
    m_removeAudioAct->setEnabled(false);
    m_locateAudioAct->setEnabled(false);
    m_copyAudioAct->setEnabled(false);

    // EVERY SCENE'S LENGTH, locked or unlocked in one step (batch F2; the user's
    // decision 5: here and in a scene's menu only). Enabled as the menu opens, when a
    // scene would change.
    editMenu->addSeparator();
    m_lockAllScenesAct = editMenu->addAction(QStringLiteral("Lock All Scene Lengths"));
    m_lockAllScenesAct->setObjectName(QStringLiteral("editLockAllScenes"));
    connect(m_lockAllScenesAct, &QAction::triggered, this, [this] {
        if (m_stack && m_stack->currentWidget() == m_storyboard && m_storyboard)
            m_storyboard->setAllSceneLengthsLocked(true);
    });
    m_unlockAllScenesAct = editMenu->addAction(QStringLiteral("Unlock All Scene Lengths"));
    m_unlockAllScenesAct->setObjectName(QStringLiteral("editUnlockAllScenes"));
    connect(m_unlockAllScenesAct, &QAction::triggered, this, [this] {
        if (m_stack && m_stack->currentWidget() == m_storyboard && m_storyboard)
            m_storyboard->setAllSceneLengthsLocked(false);
    });
    connect(editMenu, &QMenu::aboutToShow, this, &MainWindow::updateSceneLockActions);
    updateSceneLockActions();


    editMenu->addSeparator();
    QAction *prefsAct = editMenu->addAction(QStringLiteral("Preferences..."));
    prefsAct->setShortcut(QKeySequence::Preferences);
    connect(prefsAct, &QAction::triggered, this, &MainWindow::onPreferences);

    QMenu *viewMenu = menuBar()->addMenu(QStringLiteral("View"));
    // CLEAR THE STAGE while the film plays (2026-11-02; round PM, 2026-12-05):
    // in Playback Mode every bar over the canvas goes at once - no fade - and
    // comes back as it was when Playback Mode is left (StageClear). Off, the
    // bars stay. Remembered; the same switch sits in Preferences > Playback.
    m_clearStageAct = viewMenu->addAction(QStringLiteral("Clear the Stage While the Film Plays"));
    m_clearStageAct->setObjectName(QStringLiteral("viewClearStage"));
    m_clearStageAct->setCheckable(true);
    m_clearStageAct->setChecked(
        sankoSettings().value(QStringLiteral("storyboard/clearStageOnPlay"), true).toBool());
    connect(m_clearStageAct, &QAction::toggled, this, [this](bool on) {
        if (m_storyboard)
            m_storyboard->setClearStageOnPlay(on);
    });
}

namespace {

// Preferences > Keyframes (batch I-1b round 2): one colour as a diamond; chosen, ringed in white.
class KeySwatch : public QAbstractButton
{
public:
    KeySwatch(const QColor &color, const QString &name, QWidget *parent = nullptr)
        : QAbstractButton(parent), m_color(color)
    {
        setCheckable(true);
        setFixedSize(24, 24);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setToolTip(name);
        setAccessibleName(name);
    }
    QColor color() const { return m_color; }
    void setColor(const QColor &color)
    {
        m_color = color;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QPointF c(width() / 2.0, height() / 2.0);
        auto diamond = [&c](qreal h) {
            QPolygonF d;
            d << c + QPointF(0, -h) << c + QPointF(h, 0) << c + QPointF(0, h) << c + QPointF(-h, 0);
            return d;
        };
        if (isChecked() || underMouse()) {
            p.setPen(QPen(isChecked() ? QColor(Qt::white) : QColor(255, 255, 255, 90), isChecked() ? 1.5 : 1.0));
            p.setBrush(Qt::NoBrush);
            p.drawPolygon(diamond(10.5));
        }
        p.setPen(Qt::NoPen);
        p.setBrush(m_color);
        p.drawPolygon(diamond(7.0));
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
    QColor m_color;
};

// The two rows as the timeline paints them, in the colours chosen now: the CAMERA row's line and
// keys, one of them selected; the LAYER row's line, keys and a dim mark of another layer.
class KeyColorPreview : public QWidget
{
public:
    explicit KeyColorPreview(QWidget *parent = nullptr) : QWidget(parent)
    {
        setObjectName(QStringLiteral("prefsKeysPreview"));
        setFixedHeight(56);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        using SankoKeyColors::Row;
        using namespace SankoTimelineTheme;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(QColor(0x2a, 0x2a, 0x2a), 1.0));
        p.setBrush(kCameraRowBg);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
        QFont f = font();
        f.setPixelSize(9);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        const qreal rowH = height() / 2.0, x0 = 104.0, span = width() - x0 - 18.0;
        auto diamond = [](const QPointF &c, qreal h) {
            QPolygonF d;
            d << c + QPointF(0, -h) << c + QPointF(h, 0) << c + QPointF(0, h) << c + QPointF(-h, 0);
            return d;
        };
        for (int i = 0; i < 2; ++i) {
            const Row row = i == 0 ? Row::Camera : Row::Layer;
            const qreal cy = rowH * i + rowH / 2.0;
            p.setPen(QColor(0x99, 0x99, 0x99));
            p.drawText(QRectF(12, rowH * i, x0 - 12, rowH), Qt::AlignVCenter | Qt::AlignLeft,
                       i == 0 ? QStringLiteral("CAMERA") : QStringLiteral("LAYER ") + QChar(0x00B7)
                                                               + QStringLiteral(" Boat"));
            const QVector<qreal> at = i == 0 ? QVector<qreal>{0.0, 0.45, 1.0} : QVector<qreal>{0.1, 0.4, 0.7};
            // As the rows paint them (AnimaticTimeline): the line and the resting keys the colour,
            // their outline the colour toward white; the CAMERA row's selected key and its move the
            // lighter shade, the key ringed white.
            for (int k = 0; k + 1 < at.size(); ++k)
                p.fillRect(QRectF(x0 + span * at.at(k) + 6, cy - 1.0, span * (at.at(k + 1) - at.at(k)) - 12, 2.0),
                           i == 0 && k == 0 ? SankoKeyColors::keyEdge(row) : SankoKeyColors::key(row));
            for (int k = 0; k < at.size(); ++k) {
                const bool selected = i == 0 && k == 0;
                p.setPen(QPen(selected ? QColor(Qt::white) : SankoKeyColors::keyEdge(row), 1.5, Qt::SolidLine,
                              Qt::FlatCap, Qt::RoundJoin));
                p.setBrush(selected ? SankoKeyColors::keyEdge(row) : SankoKeyColors::key(row));
                p.drawPolygon(diamond(QPointF(x0 + span * at.at(k), cy), 5.0));
            }
            if (i == 1) { // another layer's key, dim
                p.setPen(QPen(SankoKeyColors::dim(row), 1.2));
                p.setBrush(Qt::NoBrush);
                p.drawPolygon(diamond(QPointF(x0 + span * 0.92, cy), 3.0));
            }
        }
    }
};

// Preferences > Onion Skin (batch I-2): a drawing on white paper with its ghosts as the canvas
// paints them now - as many before and after as are shown, each side in its colour, the
// nearest at the opacity set and each one further at SankoOnionSkin::kFalloff of it. A bird's
// wings: the drawings before hang lower, the ones after are raised.
class OnionPreview : public QWidget
{
public:
    explicit OnionPreview(QWidget *parent = nullptr) : QWidget(parent)
    {
        setObjectName(QStringLiteral("prefsOnionPreview"));
        setFixedHeight(64);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        using SankoOnionSkin::Side;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(QColor(0x2a, 0x2a, 0x2a), 1.0));
        p.setBrush(SankoTimelineTheme::kCameraRowBg);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
        const QRectF paper = QRectF(rect()).adjusted(10, 8, -10, -8);
        p.setPen(Qt::NoPen);
        p.setBrush(Qt::white);
        p.drawRoundedRect(paper, 2, 2);
        p.setClipRect(paper);
        const QPointF c = paper.center() + QPointF(0, 2);
        auto wings = [&c](qreal lift) {
            QPainterPath path;
            path.moveTo(c + QPointF(-52, lift));
            path.quadTo(c + QPointF(-22, -10 + lift * 0.3), c + QPointF(0, 2));
            path.quadTo(c + QPointF(22, -10 + lift * 0.3), c + QPointF(52, lift));
            return path;
        };
        p.setBrush(Qt::NoBrush);
        for (Side side : {Side::After, Side::Before}) {
            const SankoOnionSkin::Choice choice = SankoOnionSkin::choice(side);
            for (int distance = choice.count; distance >= 1; --distance) {
                QColor ink = choice.color;
                ink.setAlphaF(float(SankoOnionSkin::opacityAt(side, distance)));
                p.setPen(QPen(ink, 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.drawPath(wings(side == Side::Before ? 6.0 * distance : -6.0 * distance));
            }
        }
        p.setPen(QPen(QColor(0x11, 0x11, 0x11), 3.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(wings(0.0));
    }
};

} // namespace

// Modal Preferences dialog: category list on the left, settings pane on the
// right. Currently one category (Camera) with the safe-area guide opacities;
// values persist in QSettings and push into the canvas live while dragging.
void MainWindow::onPreferences()
{
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Preferences"));
    dialog.setFixedSize(520, 370); // 300 until the Keyframes page (batch I-1b round 2)
    dialog.setStyleSheet(SankoTheme::themed("QDialog { background-color: #161616; }"
        "QLabel { color: #cccccc; font-size: 11px; }"
        "QListWidget { background-color: #111111; color: #cccccc; font-size: 12px;"
        " border: none; border-right: 1px solid #1f1f1f; outline: none; }"
        "QListWidget::item { padding: 8px 12px; }"
        "QListWidget::item:selected { background-color: #262626; color: %ACCENT%; }"
        "QPushButton { background-color: #1c1c1c; color: #cccccc; border: 1px solid #2a2a2a;"
        " border-radius: 4px; font-size: 11px; padding: 6px 16px; }"
        "QPushButton:hover { background-color: #262626; }"));

    QHBoxLayout *split = new QHBoxLayout(&dialog);
    split->setContentsMargins(0, 0, 0, 0);
    split->setSpacing(0);

    QListWidget *categories = new QListWidget;
    categories->setFixedWidth(130);
    categories->addItem(QStringLiteral("Camera"));
    categories->addItem(QStringLiteral("Keyframes")); // batch I-1b round 2: the list is alphabetical
    categories->addItem(QStringLiteral("Light Table")); // OS-1
    categories->addItem(QStringLiteral("Onion Skin")); // batch I-2
    categories->addItem(QStringLiteral("Playback"));
    categories->addItem(QStringLiteral("Recovery"));
    categories->setCurrentRow(0);
    split->addWidget(categories);

    QStackedWidget *pages = new QStackedWidget;
    split->addWidget(pages, 1);
    connect(categories, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);

    const QString keyHeadStyle = QStringLiteral("QLabel { color: #e6e6e6; font-size: 11px; font-weight: 600; }");
    const QString keyNoteStyle = QStringLiteral("QLabel { color: #8a8a90; font-size: 10px; }");

    // --- Camera page -------------------------------------------------------
    // THE SAFE-AREA GUIDES (2026-11-27, the user's word: "Preferences > Camera: standard Sanko
    // sliders for the Action Safe and Title Safe opacity, plus a line-thickness slider for
    // each"). For the Action Safe and the Title Safe guide each: its opacity, 0 to 100 %, and
    // its line's thickness in screen pixels, 1 to DrawingCanvas::kSafeLineMax - two standard
    // Sanko sliders (the Zoom Toolbar's) side by side. A change is saved at once and shows at
    // once on the canvas. (Until then: two rows of the older round-handled slider, opacity
    // only.)
    QWidget *cameraPage = new QWidget;
    QVBoxLayout *cameraLayout = new QVBoxLayout(cameraPage);
    cameraLayout->setContentsMargins(16, 14, 16, 12);
    cameraLayout->setSpacing(4);

    QSettings settings = sankoSettings();

    auto addSafeGuide = [&](const QString &title, const QString &prefix, const QString &opacityKey,
                            const QString &thicknessKey, void (StoryboardPage::*applyOpacity)(int),
                            void (StoryboardPage::*applyThickness)(int)) {
        QLabel *head = new QLabel(title);
        head->setStyleSheet(keyHeadStyle);
        cameraLayout->addWidget(head);
        auto *line = new QHBoxLayout;
        line->setSpacing(16);
        auto *opacity = new SankoStandardSlider(QStringLiteral("Opacity"));
        opacity->setObjectName(prefix + QStringLiteral("Opacity"));
        opacity->setRange(0, 100);
        opacity->setValueSuffix(QStringLiteral("%"));
        opacity->setValue(qBound(0, settings.value(opacityKey, 50).toInt(), 100));
        connect(opacity, &SankoStandardSlider::valueChanged, this, [this, opacityKey, applyOpacity](int v) {
            sankoSettings().setValue(opacityKey, v);
            if (m_storyboard)
                (m_storyboard->*applyOpacity)(v);
        });
        line->addWidget(opacity, 1);
        auto *thickness = new SankoStandardSlider(QStringLiteral("Line Thickness"));
        thickness->setObjectName(prefix + QStringLiteral("Thickness"));
        thickness->setRange(1, DrawingCanvas::kSafeLineMax);
        thickness->setValueSuffix(QStringLiteral(" px"));
        thickness->setValue(qBound(1, settings.value(thicknessKey, 1).toInt(), int(DrawingCanvas::kSafeLineMax)));
        connect(thickness, &SankoStandardSlider::valueChanged, this, [this, thicknessKey, applyThickness](int v) {
            sankoSettings().setValue(thicknessKey, v);
            if (m_storyboard)
                (m_storyboard->*applyThickness)(v);
        });
        line->addWidget(thickness, 1);
        cameraLayout->addLayout(line);
    };
    addSafeGuide(QStringLiteral("Action Safe"), QStringLiteral("prefsActionSafe"),
                 QStringLiteral("camera/actionSafeOpacity"), QStringLiteral("camera/actionSafeThickness"),
                 &StoryboardPage::setActionSafeMaskOpacity, &StoryboardPage::setActionSafeLineWidth);
    cameraLayout->addSpacing(10);
    addSafeGuide(QStringLiteral("Title Safe"), QStringLiteral("prefsTitleSafe"),
                 QStringLiteral("camera/titleSafeOpacity"), QStringLiteral("camera/titleSafeThickness"),
                 &StoryboardPage::setTitleSafeMaskOpacity, &StoryboardPage::setTitleSafeLineWidth);
    cameraLayout->addSpacing(8);
    QLabel *cameraNote = new QLabel(QStringLiteral(
        "The lines of the two safe-area guides. Shown at once on the canvas; the guides themselves "
        "are switched on and off in the Camera tool's bar."));
    cameraNote->setWordWrap(true);
    cameraNote->setStyleSheet(keyNoteStyle);
    cameraLayout->addWidget(cameraNote);

    cameraLayout->addStretch(1);

    QHBoxLayout *buttonRow = new QHBoxLayout;
    buttonRow->addStretch(1);
    QPushButton *closeButton = new QPushButton(QStringLiteral("Close"));
    connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);
    buttonRow->addWidget(closeButton);
    cameraLayout->addLayout(buttonRow);

    pages->addWidget(cameraPage);

    // --- Keyframes page (batch I-1b round 2, 2026-11-25; the user's note 7, Figma I-1b 701:755
    // section 5) ---------------------------------------------------------------------------------
    // The colour of the camera's keys and of the layers' keys, each on its own: the eight presets
    // (purple, the default, first; the chosen one ringed in white), the row's custom colour as its
    // own diamond once Custom... has picked one, and Custom... - the SankoTV colour picker, with
    // the row's colour in it. A choice shows at once, as on the other pages; it is a setting of
    // SankoTV on this computer, never in the project file (SankoKeyColors.h).
    QWidget *keysPage = new QWidget;
    QVBoxLayout *keysLayout = new QVBoxLayout(keysPage);
    keysLayout->setContentsMargins(16, 14, 16, 12);
    keysLayout->setSpacing(4);
    auto *keysPreview = new KeyColorPreview;
    QVector<std::function<void()>> keySyncers;
    auto refreshKeysPage = [&keySyncers, keysPreview] {
        for (const std::function<void()> &sync : std::as_const(keySyncers))
            sync();
        keysPreview->update();
    };
    auto applyKeyColor = [this, &refreshKeysPage](SankoKeyColors::Row row, const QColor &color) {
        SankoKeyColors::setBase(row, color);
        sankoSettings().setValue(SankoKeyColors::settingsKey(row), SankoKeyColors::base(row).name());
        if (m_storyboard)
            m_storyboard->keyColorsChanged();
        refreshKeysPage();
    };
    auto addKeyRow = [&](SankoKeyColors::Row row, const QString &title, const QString &caption,
                         const QString &prefix) {
        QLabel *head = new QLabel(title);
        head->setStyleSheet(keyHeadStyle);
        keysLayout->addWidget(head);
        auto *line = new QHBoxLayout;
        line->setSpacing(4);
        QVector<KeySwatch *> swatches;
        for (const SankoKeyColors::Preset &preset : SankoKeyColors::presets()) {
            auto *swatch = new KeySwatch(preset.color, preset.name);
            swatch->setObjectName(prefix + preset.name);
            connect(swatch, &QAbstractButton::clicked, &dialog,
                    [applyKeyColor, row, color = preset.color] { applyKeyColor(row, color); });
            line->addWidget(swatch);
            swatches.append(swatch);
        }
        auto *custom = new KeySwatch(QColor(), QStringLiteral("Your custom colour"));
        custom->setObjectName(prefix + QStringLiteral("Custom"));
        connect(custom, &QAbstractButton::clicked, &dialog,
                [applyKeyColor, row, custom] { applyKeyColor(row, custom->color()); });
        line->addWidget(custom);
        line->addSpacing(6);
        QPushButton *pick = new QPushButton(QStringLiteral("Custom..."));
        pick->setObjectName(prefix + QStringLiteral("Pick"));
        pick->setStyleSheet(QStringLiteral("QPushButton { padding: 3px 10px; }"));
        connect(pick, &QPushButton::clicked, &dialog, [&dialog, applyKeyColor, row, title] {
            const QColor chosen =
                SankoColorPicker::getColor(SankoKeyColors::base(row), &dialog, title + QStringLiteral(" - Custom Colour"));
            if (!chosen.isValid())
                return;
            sankoSettings().setValue(SankoKeyColors::customSettingsKey(row), QColor(chosen.rgb()).name());
            applyKeyColor(row, chosen);
        });
        line->addWidget(pick);
        line->addStretch(1);
        keysLayout->addLayout(line);
        QLabel *note = new QLabel(caption);
        note->setWordWrap(true);
        note->setStyleSheet(keyNoteStyle);
        keysLayout->addWidget(note);
        keySyncers.append([row, swatches, custom] {
            const QColor now = SankoKeyColors::base(row);
            const QColor saved =
                QColor::fromString(sankoSettings().value(SankoKeyColors::customSettingsKey(row)).toString());
            custom->setColor(saved);
            custom->setVisible(saved.isValid());
            bool preset = false;
            for (KeySwatch *s : swatches) {
                const bool on = s->color().rgb() == now.rgb();
                s->setChecked(on);
                preset = preset || on;
            }
            custom->setChecked(!preset && saved.isValid() && saved.rgb() == now.rgb());
        });
    };
    addKeyRow(SankoKeyColors::Row::Camera, QStringLiteral("Camera keys"),
              QStringLiteral("The CAMERA row's keys and lines, and the Camera tool's key marks."),
              QStringLiteral("prefsCameraKey"));
    keysLayout->addSpacing(6);
    addKeyRow(SankoKeyColors::Row::Layer, QStringLiteral("Layer keys"),
              QStringLiteral("The LAYER row's keys, lines and dim marks, the Layers panel's diamond, and the "
                             "Move tool's path and key marks on the canvas."),
              QStringLiteral("prefsLayerKey"));
    keysLayout->addSpacing(6);
    keysLayout->addWidget(keysPreview);
    keysLayout->addStretch(1);
    QHBoxLayout *keysButtons = new QHBoxLayout;
    QPushButton *keysDefault = new QPushButton(QStringLiteral("Use the default (purple for both)"));
    keysDefault->setObjectName(QStringLiteral("prefsKeysDefault"));
    keysDefault->setCursor(Qt::PointingHandCursor);
    keysDefault->setStyleSheet(SankoTheme::themed(
        "QPushButton { background: transparent; border: none; color: %ACCENT%; padding: 6px 0px; }"
        "QPushButton:hover { background: transparent; text-decoration: underline; }"));
    connect(keysDefault, &QPushButton::clicked, &dialog, [applyKeyColor] {
        applyKeyColor(SankoKeyColors::Row::Camera, SankoKeyColors::kDefault);
        applyKeyColor(SankoKeyColors::Row::Layer, SankoKeyColors::kDefault);
    });
    keysButtons->addWidget(keysDefault);
    keysButtons->addStretch(1);
    QPushButton *closeKeys = new QPushButton(QStringLiteral("Close"));
    connect(closeKeys, &QPushButton::clicked, &dialog, &QDialog::accept);
    keysButtons->addWidget(closeKeys);
    keysLayout->addLayout(keysButtons);
    refreshKeysPage();
    pages->addWidget(keysPage);

    // --- Light Table page (OS-1, 2026-11-27; the user's answer 3 A, Figma OS-1 745:757 section
    // 4) ------------------------------------------------------------------------------------------
    // Made like the Onion Skin page: the panel before (as it ends) and the panel after (as it
    // begins), each a hue slider and a standard opacity slider side by side - red, green and the
    // 35 % the Light Table has always had, by default - and "Use the default". A choice shows at
    // once on the canvas; nothing is flattened while a slider is dragged (the two ghosts are
    // coloured again where they lie, an opacity is read when they are painted). A setting of
    // SankoTV on this computer, never in the project file (SankoLightTable.h). Opening the page
    // changes nothing: as on the Onion Skin page the dragger is put on the colour's hue quietly,
    // and the default red and green stay exactly as they are until a slider is dragged.
    QWidget *lightPage = new QWidget;
    QVBoxLayout *lightLayout = new QVBoxLayout(lightPage);
    lightLayout->setContentsMargins(16, 12, 16, 12);
    lightLayout->setSpacing(4);
    QVector<std::function<void()>> lightSyncers;
    auto refreshLightPage = [&lightSyncers] {
        for (const std::function<void()> &sync : std::as_const(lightSyncers))
            sync();
    };
    auto lightChanged = [this, &refreshLightPage](StoryboardPage::LightTableChange what) {
        if (m_storyboard)
            m_storyboard->lightTableSettingsChanged(what);
        refreshLightPage();
    };
    auto addLightSide = [&](SankoLightTable::Side side, const QString &title, const QString &prefix) {
        QLabel *head = new QLabel(title);
        head->setStyleSheet(keyHeadStyle);
        lightLayout->addWidget(head);
        auto *line = new QHBoxLayout;
        line->setSpacing(16);
        auto *hue = new SankoStandardSlider(QStringLiteral("Colour"), SankoStandardSlider::Kind::Hue);
        hue->setObjectName(prefix + QStringLiteral("Hue"));
        connect(hue, &SankoStandardSlider::valueChanged, &dialog, [lightChanged, side](int h) {
            SankoLightTable::setColor(side, QColor::fromHsv(h, 255, 255));
            sankoSettings().setValue(SankoLightTable::colorKey(side), SankoLightTable::choice(side).color.name());
            lightChanged(StoryboardPage::LightTableChange::Color);
        });
        line->addWidget(hue, 1);
        auto *opacity = new SankoStandardSlider(QStringLiteral("Opacity"));
        opacity->setObjectName(prefix + QStringLiteral("Opacity"));
        opacity->setRange(SankoLightTable::kMinOpacityPercent, 100);
        opacity->setValueSuffix(QStringLiteral("%"));
        opacity->setValue(SankoLightTable::choice(side).opacityPercent);
        connect(opacity, &SankoStandardSlider::valueChanged, &dialog, [lightChanged, side](int v) {
            if (v == SankoLightTable::choice(side).opacityPercent)
                return;
            SankoLightTable::setOpacityPercent(side, v);
            sankoSettings().setValue(SankoLightTable::opacityKey(side), SankoLightTable::choice(side).opacityPercent);
            lightChanged(StoryboardPage::LightTableChange::Opacity);
        });
        line->addWidget(opacity, 1);
        lightLayout->addLayout(line);
        lightSyncers.append([side, hue, opacity] {
            const SankoLightTable::Choice now = SankoLightTable::choice(side);
            if (QColor::fromHsv(hue->value(), 255, 255).rgb() != now.color.rgb()) {
                const QSignalBlocker quiet(hue);
                hue->setValue(qMax(0, now.color.hsvHue()));
            }
            hue->setSwatch(now.color);
            if (opacity->value() != now.opacityPercent)
                opacity->setValue(now.opacityPercent);
        });
    };
    addLightSide(SankoLightTable::Side::Before, QStringLiteral("Panel before (as it ends)"),
                 QStringLiteral("prefsLightBefore"));
    lightLayout->addSpacing(8);
    addLightSide(SankoLightTable::Side::After, QStringLiteral("Panel after (as it begins)"),
                 QStringLiteral("prefsLightAfter"));
    lightLayout->addSpacing(8);
    QLabel *lightNote = new QLabel(QStringLiteral(
        "Under your drawing, on the canvas only. Shift+L or the bulb in the panel strip switches the Light "
        "Table on and off; the frames of a layer are the Onion Skin's."));
    lightNote->setWordWrap(true);
    lightNote->setStyleSheet(keyNoteStyle);
    lightLayout->addWidget(lightNote);
    lightLayout->addStretch(1);
    QHBoxLayout *lightButtons = new QHBoxLayout;
    QPushButton *lightDefault = new QPushButton(QStringLiteral("Use the default (red before, green after)"));
    lightDefault->setObjectName(QStringLiteral("prefsLightDefault"));
    lightDefault->setCursor(Qt::PointingHandCursor);
    lightDefault->setStyleSheet(SankoTheme::themed(
        "QPushButton { background: transparent; border: none; color: %ACCENT%; padding: 6px 0px; }"
        "QPushButton:hover { background: transparent; text-decoration: underline; }"));
    connect(lightDefault, &QPushButton::clicked, &dialog, [lightChanged] {
        SankoLightTable::setDefaults();
        for (SankoLightTable::Side side : {SankoLightTable::Side::Before, SankoLightTable::Side::After}) {
            sankoSettings().setValue(SankoLightTable::colorKey(side), SankoLightTable::choice(side).color.name());
            sankoSettings().setValue(SankoLightTable::opacityKey(side), SankoLightTable::choice(side).opacityPercent);
        }
        lightChanged(StoryboardPage::LightTableChange::Everything);
    });
    lightButtons->addWidget(lightDefault);
    lightButtons->addStretch(1);
    QPushButton *closeLight = new QPushButton(QStringLiteral("Close"));
    connect(closeLight, &QPushButton::clicked, &dialog, &QDialog::accept);
    lightButtons->addWidget(closeLight);
    lightLayout->addLayout(lightButtons);
    refreshLightPage();
    pages->addWidget(lightPage);

    // --- Onion Skin page (batch I-2, 2026-11-26; the user's answer 5, Figma I-2 727:757 section
    // 3b) -----------------------------------------------------------------------------------------
    // "In the style of the Keyframes page: the number of previous drawings and of next drawings
    // shown, and separate ghost colours and separate opacities for previous and next. Today's blue
    // stays the default for previous; choose a clear default for next. Remembered by the app."
    // For the frames before and for the frames after, each on its own: how many are shown (0 to
    // 3), the ghost's colour and its opacity. A choice shows at once on the canvas and in the
    // preview; it is a setting of SankoTV on this computer, never in the project file
    // (SankoOnionSkin.h).
    // THE COLOUR AND THE OPACITY ARE TWO STANDARD SANKO SLIDERS, SIDE BY SIDE (2026-11-27, the
    // user's word after hand tests I2-1 and I2-2: "hue sliders for the previous and next
    // colours, as in the Perspective tool's guides, and standard Sanko sliders (the Zoom
    // Toolbar's) for their opacity, with no stalls while I drag"). The colour is a hue slider:
    // the spectrum, and the colour under its dragger - full strength, QColor::fromHsv(h, 255,
    // 255), as the Perspective bar's "Hue Colors" gives a guide its colour. It stands where
    // the eight preset diamonds and Custom... stood. The default blue and orange are softer
    // than their hues at full strength: they stay exactly as they were until the slider is
    // dragged, the dragger lying on their hue, and "Use the default" brings them back. The
    // swatch above the track's right end is the colour as it is. While either slider is
    // dragged nothing is flattened and no ghost is tinted from its pixels
    // (StoryboardPage::OnionChange).
    QWidget *onionPage = new QWidget;
    QVBoxLayout *onionLayout = new QVBoxLayout(onionPage);
    onionLayout->setContentsMargins(16, 12, 16, 12);
    onionLayout->setSpacing(4);
    auto *onionPreview = new OnionPreview;
    QVector<std::function<void()>> onionSyncers;
    auto refreshOnionPage = [&onionSyncers, onionPreview] {
        for (const std::function<void()> &sync : std::as_const(onionSyncers))
            sync();
        onionPreview->update();
    };
    auto onionChanged = [this, &refreshOnionPage](StoryboardPage::OnionChange what) {
        if (m_storyboard)
            m_storyboard->onionSkinSettingsChanged(what);
        refreshOnionPage();
    };
    auto addOnionSide = [&](SankoOnionSkin::Side side, const QString &title, const QString &prefix) {
        QLabel *head = new QLabel(title);
        head->setStyleSheet(keyHeadStyle);
        onionLayout->addWidget(head);
        auto *count = new brushlib::StudioSegmentedRow(QStringLiteral("Frames shown"),
                                             {QStringLiteral("0"), QStringLiteral("1"), QStringLiteral("2"),
                                              QStringLiteral("3")});
        count->setObjectName(prefix + QStringLiteral("Count"));
        connect(count, &brushlib::StudioSegmentedRow::chosen, &dialog, [onionChanged, side](int index) {
            SankoOnionSkin::setCount(side, index);
            sankoSettings().setValue(SankoOnionSkin::countKey(side), SankoOnionSkin::choice(side).count);
            onionChanged(StoryboardPage::OnionChange::Everything);
        });
        onionLayout->addWidget(count);
        auto *line = new QHBoxLayout;
        line->setSpacing(16);
        auto *hue = new SankoStandardSlider(QStringLiteral("Colour"), SankoStandardSlider::Kind::Hue);
        hue->setObjectName(prefix + QStringLiteral("Hue"));
        connect(hue, &SankoStandardSlider::valueChanged, &dialog, [onionChanged, side](int h) {
            SankoOnionSkin::setColor(side, QColor::fromHsv(h, 255, 255));
            sankoSettings().setValue(SankoOnionSkin::colorKey(side), SankoOnionSkin::choice(side).color.name());
            onionChanged(StoryboardPage::OnionChange::Color);
        });
        line->addWidget(hue, 1);
        auto *opacity = new SankoStandardSlider(QStringLiteral("Opacity"));
        opacity->setObjectName(prefix + QStringLiteral("Opacity"));
        opacity->setRange(SankoOnionSkin::kMinOpacityPercent, 100);
        opacity->setValueSuffix(QStringLiteral("%"));
        opacity->setValue(SankoOnionSkin::choice(side).opacityPercent);
        connect(opacity, &SankoStandardSlider::valueChanged, &dialog, [onionChanged, side](int v) {
            if (v == SankoOnionSkin::choice(side).opacityPercent)
                return;
            SankoOnionSkin::setOpacityPercent(side, v);
            sankoSettings().setValue(SankoOnionSkin::opacityKey(side), SankoOnionSkin::choice(side).opacityPercent);
            onionChanged(StoryboardPage::OnionChange::Opacity);
        });
        line->addWidget(opacity, 1);
        onionLayout->addLayout(line);
        onionSyncers.append([side, count, hue, opacity] {
            const SankoOnionSkin::Choice now = SankoOnionSkin::choice(side);
            count->setCurrentIndex(now.count);
            // The dragger follows the colour's hue without choosing anything: a colour that is
            // not its hue at full strength (the defaults) stays the colour it is.
            // (And where the dragger already gives this very colour it is left where it is.)
            if (QColor::fromHsv(hue->value(), 255, 255).rgb() != now.color.rgb()) {
                const QSignalBlocker quiet(hue);
                hue->setValue(qMax(0, now.color.hsvHue()));
            }
            hue->setSwatch(now.color);
            if (opacity->value() != now.opacityPercent)
                opacity->setValue(now.opacityPercent);
        });
    };
    addOnionSide(SankoOnionSkin::Side::Before, QStringLiteral("Frames before"), QStringLiteral("prefsOnionBefore"));
    onionLayout->addSpacing(8);
    addOnionSide(SankoOnionSkin::Side::After, QStringLiteral("Frames after"), QStringLiteral("prefsOnionAfter"));
    onionLayout->addSpacing(8);
    onionLayout->addWidget(onionPreview);
    QLabel *onionNote = new QLabel(QStringLiteral(
        "Shown at once on the canvas. The O key switches the onion skin on and off."));
    // (OS-1: the line "The before colour is also the previous panel's ghost." went - it no longer is.)
    onionNote->setWordWrap(true);
    onionNote->setStyleSheet(keyNoteStyle);
    onionLayout->addWidget(onionNote);
    onionLayout->addStretch(1);
    QHBoxLayout *onionButtons = new QHBoxLayout;
    QPushButton *onionDefault = new QPushButton(QStringLiteral("Use the default (blue before, orange after)"));
    onionDefault->setObjectName(QStringLiteral("prefsOnionDefault"));
    onionDefault->setCursor(Qt::PointingHandCursor);
    onionDefault->setStyleSheet(SankoTheme::themed(
        "QPushButton { background: transparent; border: none; color: %ACCENT%; padding: 6px 0px; }"
        "QPushButton:hover { background: transparent; text-decoration: underline; }"));
    connect(onionDefault, &QPushButton::clicked, &dialog, [onionChanged] {
        SankoOnionSkin::setDefaults();
        for (SankoOnionSkin::Side side : {SankoOnionSkin::Side::Before, SankoOnionSkin::Side::After}) {
            sankoSettings().setValue(SankoOnionSkin::countKey(side), SankoOnionSkin::choice(side).count);
            sankoSettings().setValue(SankoOnionSkin::colorKey(side), SankoOnionSkin::choice(side).color.name());
            sankoSettings().setValue(SankoOnionSkin::opacityKey(side), SankoOnionSkin::choice(side).opacityPercent);
        }
        onionChanged(StoryboardPage::OnionChange::Everything);
    });
    onionButtons->addWidget(onionDefault);
    onionButtons->addStretch(1);
    QPushButton *closeOnion = new QPushButton(QStringLiteral("Close"));
    connect(closeOnion, &QPushButton::clicked, &dialog, &QDialog::accept);
    onionButtons->addWidget(closeOnion);
    onionLayout->addLayout(onionButtons);
    refreshOnionPage();
    pages->addWidget(onionPage);

    // --- Playback page (2026-11-02) ------------------------------------------
    // The one switch of the stage clear, the same as View's; each follows
    // the other.
    QWidget *playbackPage = new QWidget;
    QVBoxLayout *playbackLayout = new QVBoxLayout(playbackPage);
    playbackLayout->setContentsMargins(16, 16, 16, 12);
    playbackLayout->setSpacing(6);
    QCheckBox *clearStage = new QCheckBox(QStringLiteral("Clear the stage while the film plays"));
    clearStage->setObjectName(QStringLiteral("prefsClearStage"));
    clearStage->setStyleSheet(QStringLiteral("QCheckBox { color: #cccccc; font-size: 11px; }"));
    clearStage->setChecked(
        settings.value(QStringLiteral("storyboard/clearStageOnPlay"), true).toBool());
    connect(clearStage, &QCheckBox::toggled, this, [this](bool on) {
        if (m_storyboard)
            m_storyboard->setClearStageOnPlay(on);
        if (m_clearStageAct && m_clearStageAct->isChecked() != on)
            m_clearStageAct->setChecked(on);
    });
    playbackLayout->addWidget(clearStage);
    // (Its words said the bars and a caption faded out on Play until round PM-b: since round PM
    // they go at once, and the caption is the status bar's.)
    QLabel *clearNote = new QLabel(QStringLiteral(
        "In Playback Mode every floating bar goes at once, so the whole picture shows. They come "
        "back as they were when you leave it: Esc, or a click or tap on the picture."));
    clearNote->setWordWrap(true);
    playbackLayout->addWidget(clearNote);
    playbackLayout->addStretch(1);
    QHBoxLayout *playbackButtons = new QHBoxLayout;
    playbackButtons->addStretch(1);
    QPushButton *closePlayback = new QPushButton(QStringLiteral("Close"));
    connect(closePlayback, &QPushButton::clicked, &dialog, &QDialog::accept);
    playbackButtons->addWidget(closePlayback);
    playbackLayout->addLayout(playbackButtons);
    pages->addWidget(playbackPage);

    // --- Recovery page (2026-11-04) ------------------------------------------
    // How often the recovery copy is written; 0 turns it off.
    QWidget *recoveryPage = new QWidget;
    QVBoxLayout *recoveryLayout = new QVBoxLayout(recoveryPage);
    recoveryLayout->setContentsMargins(16, 16, 16, 12);
    recoveryLayout->setSpacing(6);
    QHBoxLayout *minutesRow = new QHBoxLayout;
    minutesRow->addWidget(new QLabel(QStringLiteral("Write a recovery copy every")));
    QSpinBox *minutes = new QSpinBox;
    minutes->setObjectName(QStringLiteral("prefsRecoveryMinutes"));
    minutes->setRange(0, 10);
    minutes->setValue(m_recoveryMinutes);
    minutes->setSpecialValueText(QStringLiteral("never"));
    minutes->setStyleSheet(QStringLiteral(
        "QSpinBox { background-color: #1c1c1c; color: #cccccc; border: 1px solid #2a2a2a;"
        " border-radius: 4px; padding: 2px 6px; font-size: 11px; }"));
    connect(minutes, &QSpinBox::valueChanged, this, [this](int v) { setRecoveryMinutes(v); });
    minutesRow->addWidget(minutes);
    minutesRow->addWidget(new QLabel(QStringLiteral("minutes while the project has unsaved changes")));
    minutesRow->addStretch(1);
    recoveryLayout->addLayout(minutesRow);
    QLabel *recoveryNote = new QLabel(QStringLiteral(
        "The copy is written beside the project in its own folder, never over the project "
        "file, and only between actions. If SankoTV closes without saving, the next open of "
        "the project offers the copy. A Save removes it."));
    recoveryNote->setWordWrap(true);
    recoveryLayout->addWidget(recoveryNote);
    recoveryLayout->addStretch(1);
    QHBoxLayout *recoveryButtons = new QHBoxLayout;
    recoveryButtons->addStretch(1);
    QPushButton *closeRecovery = new QPushButton(QStringLiteral("Close"));
    connect(closeRecovery, &QPushButton::clicked, &dialog, &QDialog::accept);
    recoveryButtons->addWidget(closeRecovery);
    recoveryLayout->addLayout(recoveryButtons);
    pages->addWidget(recoveryPage);

    // --- Saving page (the safe save, 2026-11-23; Figma S-1 675:755) ------------
    // What becomes of the version a save replaces: kept as the previous saved
    // version (the default), or its pictures deleted right away. A preference of
    // the app, like the other pages; it takes effect at the next save, once that
    // save has completed - never at the click.
    QWidget *savingPage = new QWidget;
    QVBoxLayout *savingLayout = new QVBoxLayout(savingPage);
    savingLayout->setContentsMargins(16, 16, 16, 12);
    savingLayout->setSpacing(6);
    QLabel *savingHead = new QLabel(QStringLiteral("After each save"));
    savingHead->setStyleSheet(QStringLiteral("QLabel { color: #e6e6e6; font-size: 11px; font-weight: 600; }"));
    savingLayout->addWidget(savingHead);
    // (The choice's dot in the accent colour, as S-1 shows it.)
    const QString radioStyle = SankoTheme::themed(
        "QRadioButton { color: #cccccc; font-size: 11px; spacing: 8px; }"
        "QRadioButton::indicator { width: 11px; height: 11px; border-radius: 6px;"
        " border: 1px solid #6a6a70; background: transparent; }"
        "QRadioButton::indicator:checked { border: 1px solid %ACCENT%;"
        " background: qradialgradient(cx:0.5, cy:0.5, radius:0.5, fx:0.5, fy:0.5,"
        " stop:0 %ACCENT%, stop:0.5 %ACCENT%, stop:0.6 transparent, stop:1 transparent); }");
    const QString noteStyle =
        QStringLiteral("QLabel { color: #8a8a90; font-size: 11px; margin-left: 20px; }");
    QRadioButton *keepPrevious = new QRadioButton(QStringLiteral("Keep the previous saved version"));
    keepPrevious->setObjectName(QStringLiteral("prefsSavingKeep"));
    keepPrevious->setStyleSheet(radioStyle);
    savingLayout->addWidget(keepPrevious);
    QLabel *keepNote = new QLabel(QStringLiteral(
        "The project as it was before your last save stays beside it until the next save has "
        "completed. File > Restore Previous Saved Version... brings it back."));
    keepNote->setWordWrap(true);
    keepNote->setStyleSheet(noteStyle);
    savingLayout->addWidget(keepNote);
    savingLayout->addSpacing(8);
    QRadioButton *deletePrevious = new QRadioButton(QStringLiteral("Delete the previous pictures right away"));
    deletePrevious->setObjectName(QStringLiteral("prefsSavingDelete"));
    deletePrevious->setStyleSheet(radioStyle);
    savingLayout->addWidget(deletePrevious);
    QLabel *deleteNote = new QLabel(QStringLiteral(
        "Uses less disk space. There is then no previous version to go back to."));
    deleteNote->setWordWrap(true);
    deleteNote->setStyleSheet(noteStyle);
    savingLayout->addWidget(deleteNote);
    (keepPreviousVersion() ? keepPrevious : deletePrevious)->setChecked(true);
    connect(keepPrevious, &QRadioButton::toggled, this, [this](bool keep) {
        setKeepPreviousVersion(keep);
        refreshRestorePreviousAction(); // its tooltip names the choice
    });
    savingLayout->addStretch(1);
    QHBoxLayout *savingButtons = new QHBoxLayout;
    savingButtons->addStretch(1);
    QPushButton *closeSaving = new QPushButton(QStringLiteral("Close"));
    connect(closeSaving, &QPushButton::clicked, &dialog, &QDialog::accept);
    savingButtons->addWidget(closeSaving);
    savingLayout->addLayout(savingButtons);
    categories->addItem(QStringLiteral("Saving"));
    pages->addWidget(savingPage);

    // At the page asked for (a right-click on a switch's button, OS-1), else the first.
    if (!m_prefsStartPage.isEmpty()) {
        const QList<QListWidgetItem *> found = categories->findItems(m_prefsStartPage, Qt::MatchExactly);
        if (!found.isEmpty())
            categories->setCurrentItem(found.first());
    }
    dialog.exec();
}

void MainWindow::loadKeyColors()
{
    QSettings settings = sankoSettings();
    for (SankoKeyColors::Row row : {SankoKeyColors::Row::Camera, SankoKeyColors::Row::Layer}) {
        const QColor color = QColor::fromString(settings.value(SankoKeyColors::settingsKey(row)).toString());
        SankoKeyColors::setBase(row, color.isValid() ? color : SankoKeyColors::kDefault);
    }
}

void MainWindow::loadOnionSkin()
{
    using namespace SankoOnionSkin;
    QSettings settings = sankoSettings();
    for (Side side : {Side::Before, Side::After}) {
        setCount(side, settings.value(countKey(side), kDefaultCount).toInt());
        setColor(side, QColor::fromString(settings.value(colorKey(side)).toString()));
        setOpacityPercent(side, settings.value(opacityKey(side), kDefaultOpacityPercent).toInt());
    }
    // ...and the Light Table's (OS-1): red and green at 35 % unless set otherwise.
    for (SankoLightTable::Side side : {SankoLightTable::Side::Before, SankoLightTable::Side::After}) {
        SankoLightTable::setColor(side, QColor::fromString(settings.value(SankoLightTable::colorKey(side)).toString()));
        SankoLightTable::setOpacityPercent(
            side, settings.value(SankoLightTable::opacityKey(side), SankoLightTable::kDefaultOpacityPercent).toInt());
    }
}

void MainWindow::openPreferencesAt(const QString &page)
{
    m_prefsStartPage = page;
    onPreferences();
    m_prefsStartPage.clear();
}

// Edit > Paste: a panel or a drawing is copied - or, while the LAYER row is the last thing
// pressed, a layer key is (batch I-1b round 2). Paste in Place stays the panel's and the drawing's.
// Round PN: a key or frames copied keep it on wherever the last press was, so a Ctrl+V after a click
// in the Layers list reaches the page, which says in amber where to click (StoryboardPage::editPaste).
void MainWindow::refreshPasteAction()
{
    if (m_pastePanelAct)
        m_pastePanelAct->setEnabled(m_panelPasteAvailable
                                    || (m_storyboard
                                        && (m_storyboard->layerKeyPasteReady() || m_storyboard->rowClipboardHeld())));
}

// --- Auto-save and crash recovery (2026-11-04) ----------------------------------

QString MainWindow::buildStamp() const
{
#ifdef SANKOTV_GIT_HEAD
    return QStringLiteral(SANKOTV_GIT_HEAD);
#else
    return QString();
#endif
}

// The project the recovery copy belongs to: the open file, or - for a
// document recovered from a crash, which has no file yet - the one it came
// from (its copy is this document's copy).
QString MainWindow::recoveryBasePath() const
{
    return m_currentProjectPath.isEmpty() ? m_recoveredFrom : m_currentProjectPath;
}

void MainWindow::setRecoveryMinutes(int minutes)
{
    m_recoveryMinutes = qBound(0, minutes, 10);
    sankoSettings().setValue(QStringLiteral("recovery/minutes"), m_recoveryMinutes);
    armRecoveryTimer();
}

void MainWindow::armRecoveryTimer()
{
    if (!m_recoveryTimer)
        return;
    if (m_recoveryMinutes > 0 && !recoveryBasePath().isEmpty())
        m_recoveryTimer->start(m_recoveryMinutes * 60000);
    else
        m_recoveryTimer->stop();
}

int MainWindow::recoveryTimerIntervalForTest() const
{
    return m_recoveryTimer && m_recoveryTimer->isActive() ? m_recoveryTimer->interval() : 0;
}

bool MainWindow::actionInProgress() const
{
    return m_exporting || (m_storyboard && m_storyboard->actionInProgress());
}

// One tick of the timer. Nothing to do while the project is saved, the
// copies are off or there is no project; a tick that finds the artist
// mid-action waits (the retry timer) and writes when the hold ends.
bool MainWindow::onRecoveryTick()
{
    if (!m_dirty || m_recoveryMinutes <= 0 || recoveryBasePath().isEmpty())
        return false;
    if (m_saveRun)
        return false; // (saving step 2) the copy skips its turn while a save runs
    if (m_recoveryRun)
        return false; // one copy at a time: the next tick takes what changed since
    if (actionInProgress()) {
        m_recoveryPending = true;
        if (m_recoveryRetry)
            m_recoveryRetry->start();
        return false;
    }
    return startRecoveryCopy();
}

bool MainWindow::fireRecoveryTickForTest()
{
    m_lastRecoveryCommitted = false;
    if (!onRecoveryTick())
        return false;
    waitForRecoveryCopyForTest();
    return m_lastRecoveryCommitted;
}

bool MainWindow::waitForRecoveryCopyForTest(int maxMs)
{
    QElapsedTimer clock;
    clock.start();
    while (m_recoveryRun && clock.elapsed() < maxMs)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    return !m_recoveryRun;
}

void MainWindow::setRecoveryHoldForTest(bool hold)
{
    m_recoveryHoldForTest = hold;
    if (!hold && m_recoveryRun)
        m_recoveryRun->hold.store(false);
}

// THE COPY: the same ProjectIO path as a Save, into the project's recovery
// folder - never the project's own files (isSafeTarget, checked here, not
// assumed). Its ledger is its own, so a layer unchanged since the previous
// copy is not re-encoded; each image lands whole (.part, then renamed); the
// manifest last, atomically, with a "recovery" header saying where it came
// from and when. The audio track is written as a reference to the project's
// file, never copied. No dialog, ever: a copy that cannot be written is
// tried again at the next tick.
//
// OFF THE UI THREAD (2026-11-05; the hand test measured 0.45 s held on the
// UI thread when the encoders ran under it). Here, on the UI thread: the
// names, the manifest's JSON, the ledger's skips, and the images as SHARED
// copies - a layer's QImage, a flatten's panel layers - into a plan. On the
// worker: every composite, every encode, every write, the manifest. The
// ledger learns what landed when the worker reports back (finishRecoveryRun).
// No save-time pixel sync is needed: the canvas publishes each stroke into
// the layer's own image, and a tick waits while a commit is in flight
// (DrawingCanvas::inputHeld).
bool MainWindow::startRecoveryCopy()
{
    const QString base = recoveryBasePath();
    const QString target = ProjectRecovery::copyPathFor(base);
    if (base.isEmpty() || !m_storyboard || !m_animatic
        || !ProjectRecovery::isSafeTarget(base, target))
        return false;
    auto run = std::make_unique<RecoveryCopyRun>();
    run->clock.start();
    ProjectIO::SaveData data;
    data.projectName = m_projectName;
    data.fps = m_projectFps;
    data.canvasSize = QSize(m_canvasWidth, m_canvasHeight);
    data.stageMargin = m_stageMargin;
    data.scenes = m_scenes;
    data.consistency = m_consistencyEntries;
    data.audioPath = m_animatic->audioPath();
    data.audioLinked = true; // a reference, written back as given: never copied
    data.modelsLinked = true; // 3D layers' models (round 3B) the same: named where they are
    data.tracks = m_animatic->tracks();
    data.perspective = m_storyboard->perspectiveToJson();
    data.symmetry = m_storyboard->symmetryToJson(); // the switch and the axis (batch H)
    data.ledger = m_recoveryLedger.get();
    data.plan = &run->plan;
    const ProjectIO::WriteResult written = ProjectIO::projectToJson(data, target);
    if (!written.ok)
        return false;
    QJsonObject root = written.root;
    QJsonObject header;
    header[QStringLiteral("savedFrom")] = QFileInfo(base).absoluteFilePath();
    header[QStringLiteral("savedAt")] =
        QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    header[QStringLiteral("sessionId")] = m_sessionId;
    header[QStringLiteral("buildStamp")] = buildStamp();
    header[QStringLiteral("editCount")] = m_undoStack ? m_undoStack->index() : 0;
    root[QStringLiteral("recovery")] = header;
    run->serial = ++m_recoverySerial;
    run->base = base;
    run->target = target;
    run->root = root;
    run->failAtManifest = m_recoveryFailAtManifestForTest;
    run->hold.store(m_recoveryHoldForTest);
    m_lastRecoveryCommitted = false;
    m_recoveryPending = false;
    if (m_recoveryRetry)
        m_recoveryRetry->stop();
    RecoveryCopyRun *r = run.get();
    m_recoveryRun = std::move(run);
    const quint64 serial = r->serial;
    r->uiMs = r->clock.elapsed();
    r->future = QtConcurrent::run(m_recoveryPool, [this, r, serial] {
        while (r->hold.load() && !r->cancel.load())
            QThread::msleep(2);
        r->imagesOk = ProjectIO::runImagePlan(r->plan, r->cancel);
        if (r->imagesOk && !r->cancel.load()) {
            const QByteArray json = QJsonDocument(r->root).toJson(QJsonDocument::Indented);
            r->manifestThread = QThread::currentThreadId();
            QSaveFile file(r->target);
            if (file.open(QIODevice::WriteOnly)) {
                if (file.write(json) != json.size() || r->failAtManifest)
                    file.cancelWriting(); // the previous copy's manifest stays whole
                else
                    r->committed = file.commit();
            }
            r->bytes = json.size();
            for (const ProjectIO::ImageJob &job : r->plan.jobs)
                r->bytes += QFileInfo(job.file).size();
        }
        // Back on the UI thread; dropped if the window is gone (it waits
        // for this worker before it goes).
        QMetaObject::invokeMethod(
            this, [this, serial] { finishRecoveryRun(serial); }, Qt::QueuedConnection);
    });
    return true;
}

// The copy's result, on the UI thread: the ledger learns what landed, the
// steps are counted by thread, and - when the manifest was written and the
// copy is still this window's project's - the artist is told.
void MainWindow::finishRecoveryRun(quint64 serial)
{
    if (!m_recoveryRun || m_recoveryRun->serial != serial)
        return; // already finished (waited for), or another copy's report
    std::unique_ptr<RecoveryCopyRun> run = std::move(m_recoveryRun);
    run->future.waitForFinished(); // the report is posted as its last act
    QStringList written;
    int steps = 0, uiSteps = 0;
    for (const ProjectIO::ImageJob &job : run->plan.jobs) {
        if (job.ok) {
            m_recoveryLedger->record(job.file, job.content, job.origin);
            written << job.file;
        } else {
            m_recoveryLedger->forget(job.file);
        }
        if (job.composeThread) {
            ++steps;
            uiSteps += job.composeThread == m_uiThread ? 1 : 0;
        }
        if (job.encodeThread) {
            ++steps;
            uiSteps += job.encodeThread == m_uiThread ? 1 : 0;
        }
    }
    if (run->manifestThread) {
        ++steps;
        uiSteps += run->manifestThread == m_uiThread ? 1 : 0;
    }
    m_lastRecoverySteps = steps;
    m_lastRecoveryUiSteps = uiSteps;
    m_lastRecoveryUiMs = run->uiMs;
    m_lastRecoveryCommitted = run->committed;
    if (!run->committed)
        return; // no new manifest: the previous copy stands; the next tick tries again
    if (run->base.compare(recoveryBasePath(), Qt::CaseInsensitive) != 0)
        return; // another project is open now: this one's word is not its
    m_lastRecoveryWritten = written;
    m_lastRecoveryAt = QDateTime::currentDateTime();
    updateWorkspaceStatus(); // "Recovery copy saved 19:42"
    updateSavedIndicator();
    updateSaveActions(); // Discard Recovery Copy
#ifdef SANKOTV_DEV_RECORDER
    if (auto *rec = devrec::Recorder::instance(); rec && rec->isRecording()) {
        QVariantMap event;
        event.insert(QStringLiteral("ms"), qint64(run->clock.elapsed()));
        event.insert(QStringLiteral("uiMs"), run->uiMs);
        event.insert(QStringLiteral("bytes"), run->bytes);
        event.insert(QStringLiteral("files"), written.size());
        rec->logEvent(QStringLiteral("recoverySaved"), event);
    }
#endif
}

void MainWindow::finishRecoveryCopy(bool cancel)
{
    if (!m_recoveryRun)
        return;
    if (cancel)
        m_recoveryRun->cancel.store(true);
    m_recoveryRun->hold.store(false);
    m_recoveryRun->future.waitForFinished();
    finishRecoveryRun(m_recoveryRun->serial);
}

// The crash prompt: the copy, the file, the folder, or nothing. The gate
// answers it through the hook instead of the box.
MainWindow::RecoveryAnswer MainWindow::askRecovery(const QString &path,
                                                   const ProjectRecovery::Pending &pending)
{
    ++m_recoveryPromptCount;
    if (m_recoveryPromptForTest)
        return m_recoveryPromptForTest();
    const QString name = QFileInfo(path).completeBaseName();
    QString when = pending.copyTime.toString(QStringLiteral("HH:mm"));
    if (pending.projectTime.isValid()) {
        const qint64 secs = pending.projectTime.secsTo(pending.copyTime);
        const QString span = secs < 90
            ? QStringLiteral("%1 seconds").arg(secs)
            : secs < 5400 ? QStringLiteral("%1 minutes").arg((secs + 30) / 60)
                          : QStringLiteral("%1 hours").arg((secs + 1800) / 3600);
        when += QStringLiteral(" (%1 after your last save)").arg(span);
    }
    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(QStringLiteral("Recover Project"));
    box.setText(QString::fromUtf8("SankoTV closed without saving \xE2\x80\x9C%1\xE2\x80\x9D.").arg(name));
    box.setInformativeText(QStringLiteral("A recovery copy from %1 is available.").arg(when));
    QPushButton *openCopy =
        box.addButton(QStringLiteral("Open the recovery copy"), QMessageBox::AcceptRole);
    QPushButton *openSaved =
        box.addButton(QStringLiteral("Open the last saved version"), QMessageBox::ActionRole);
    QPushButton *show =
        box.addButton(QStringLiteral("Show both in the folder"), QMessageBox::ActionRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(openCopy);
    box.exec();
    if (box.clickedButton() == openCopy)
        return RecoveryAnswer::OpenCopy;
    if (box.clickedButton() == openSaved)
        return RecoveryAnswer::OpenSaved;
    if (box.clickedButton() == show)
        return RecoveryAnswer::ShowFolder;
    return RecoveryAnswer::Cancel;
}

// The recovered document is about to be saved over an existing file: the
// project it was recovered from (the usual case - Save As starts there) or
// another one. Cancel is the default; true only for Replace.
bool MainWindow::confirmReplaceForRecovered(const QString &path)
{
    const bool original = QFileInfo(path) == QFileInfo(m_recoveredFrom);
    ++m_replacePromptCount;
    if (m_replacePromptForTest)
        return m_replacePromptForTest(path, original);
    const QString name = QFileInfo(path).completeBaseName();
    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(QStringLiteral("Replace Saved Version"));
    if (original) {
        box.setText(QString::fromUtf8("Replace the saved version of \xE2\x80\x9C%1\xE2\x80\x9D "
                                      "with the recovered work?")
                        .arg(name));
        box.setInformativeText(
            QStringLiteral("The version saved on %1 will be replaced. This cannot be undone.")
                .arg(QFileInfo(path).lastModified().toString(QStringLiteral("d MMM yyyy 'at' HH:mm"))));
    } else {
        box.setText(QString::fromUtf8("\xE2\x80\x9C%1\xE2\x80\x9D already exists. Replace it with "
                                      "the recovered work?")
                        .arg(name));
        box.setInformativeText(QStringLiteral("This cannot be undone."));
    }
    QPushButton *replace = box.addButton(QStringLiteral("Replace"), QMessageBox::DestructiveRole);
    box.addButton(QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    return box.clickedButton() == replace;
}

void MainWindow::openRecoveryCopy(const QString &original, const QString &copyPath)
{
    m_recoveredFrom = original;
    if (!loadFromPath(copyPath, true)) {
        m_recoveredFrom.clear();
        updateTitle();
    }
}

// THE WORD (saving step 2, 2026-11-23; Figma S-1): "Saving..." from Ctrl+S until the
// save has ended, in both places - here, the Script Editor's indicator, and at the right
// of the workspace's bottom bar (updateWorkspaceStatus). Then "Saved" (the bar: "Saved
// 14:32"), or "Unsaved changes" when something was drawn meanwhile, or "NOT saved" in red
// when it failed - until the next edit, when both show again what they showed before.
void MainWindow::updateSavedIndicator()
{
    if (!m_scriptEditor)
        return;
    if (m_saveRun)
        m_scriptEditor->setSavedState(QString::fromUtf8("Saving\xE2\x80\xA6"), true);
    else if (m_saveNote == SaveNote::Failed)
        m_scriptEditor->setSavedState(QStringLiteral("NOT saved"), true, true);
    else if (!m_dirty)
        m_scriptEditor->setSavedState(QStringLiteral("Saved"), false);
    else if (m_lastRecoveryAt.isValid())
        m_scriptEditor->setSavedState(
            QString::fromUtf8("Unsaved \xC2\xB7 recovery copy %1")
                .arg(m_lastRecoveryAt.toString(QStringLiteral("HH:mm"))),
            true);
    else
        m_scriptEditor->setSavedState(QStringLiteral("Unsaved changes"), true);
}

// The right of the workspace's bottom bar: the save's word while there is one to say,
// else the recovery copy's, as before ("Recovery copy saved 19:42", empty until one is
// written).
void MainWindow::updateWorkspaceStatus()
{
    if (!m_storyboard)
        return;
    if (m_saveRun)
        m_storyboard->setRecoveryStatus(QString::fromUtf8("Saving\xE2\x80\xA6"), true);
    else if (m_saveNote == SaveNote::Failed)
        m_storyboard->setRecoveryStatus(QStringLiteral("NOT saved"), true, true);
    else if (m_saveNote == SaveNote::Saved)
        m_storyboard->setRecoveryStatus(
            QStringLiteral("Saved %1").arg(m_lastSavedAt.toString(QStringLiteral("HH:mm"))));
    else if (m_lastRecoveryAt.isValid())
        m_storyboard->setRecoveryStatus(QStringLiteral("Recovery copy saved %1")
                                            .arg(m_lastRecoveryAt.toString(QStringLiteral("HH:mm"))));
    else
        m_storyboard->setRecoveryStatus(QString());
}

QString MainWindow::savedIndicatorForTest() const
{
    return m_scriptEditor ? m_scriptEditor->savedStateForTest() : QString();
}

QString MainWindow::recoveryStatusForTest() const
{
    return m_storyboard ? m_storyboard->recoveryStatusForTest() : QString();
}

int MainWindow::discardRecoveryCopy(std::function<bool()> confirm, QString *why)
{
    const QString base = recoveryBasePath();
    if (base.isEmpty() || !ProjectRecovery::hasCopy(base)) {
        if (why)
            *why = QStringLiteral("There is no recovery copy for this project.");
        return 0;
    }
    if (!confirm())
        return 0;
    finishRecoveryCopy(true); // nothing may write into what is being removed
    ProjectRecovery::discardCopy(base);
    m_lastRecoveryAt = QDateTime();
    updateWorkspaceStatus();
    updateSavedIndicator();
    updateSaveActions();
    return 1;
}

void MainWindow::onDiscardRecoveryCopy()
{
    QString why;
    const int removed = discardRecoveryCopy(
        [this] {
            return QMessageBox::question(
                       this, QStringLiteral("Discard Recovery Copy"),
                       QStringLiteral("Remove the recovery copy of this project? Only the "
                                      "saved project file remains. This cannot be undone."),
                       QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
                == QMessageBox::Yes;
        },
        &why);
    if (removed == 0 && !why.isEmpty())
        QMessageBox::information(this, QStringLiteral("Discard Recovery Copy"), why);
}

int MainWindow::discardRecoveryCopyForTest(bool confirm)
{
    QString why;
    return discardRecoveryCopy([confirm] { return confirm; }, &why);
}

// --- Clean Up Project Folder (2026-11-04) -------------------------------------
// The files in the project's assets folder that carry an id name
// (ProjectIO::isIdImageName) and that the project, as saved, no longer
// references - a deleted panel's, a removed layer's - are listed and, on
// the artist's word, removed. Kept: every legacy (position-named or flat)
// file, which the rule leaves to the artist; and every file of a panel the
// undo history still holds, since Undo can bring it back. Refused with a
// reason while the project is unsaved (the folder must match the model) or
// has no file yet.
// (The safe save, 2026-11-23) "As saved" is read from the project file itself and
// from the kept previous saved version: a picture written again by a later save is
// under a "~n" name the scenes alone cannot tell, and the previous version's pictures
// are in use - File > Restore Previous Saved Version... opens them.
int MainWindow::cleanUpProjectFolder(std::function<bool(int, qint64)> confirm, QString *why)
{
    waitForSave(); // (saving step 2) a running save is making and removing files there
    if (m_currentProjectPath.isEmpty()) {
        if (why)
            *why = QStringLiteral("Save the project first: there is no project folder to clean up yet.");
        return -1;
    }
    if (m_dirty) {
        if (why)
            *why = QStringLiteral("Save the project first, so the folder can be compared with "
                                  "what the project uses.");
        return -1;
    }
    const QString folder = QFileInfo(m_currentProjectPath).absolutePath();
    const QString assets = folder + QStringLiteral("/") + ProjectIO::assetSubdirFor(m_currentProjectPath);
    QSet<QString> used;
    if (!ProjectIO::savedImageNames(m_currentProjectPath, &used)) {
        if (why)
            *why = QStringLiteral("The project file could not be read, so the folder cannot be "
                                  "compared with what the project uses. Nothing was removed.");
        return -1;
    }
    QSet<QString> kept;
    if (m_storyboard)
        for (const QString &id : m_storyboard->panelIdsHeldByHistory())
            kept.insert(ProjectIO::imageIdStem(id));
    QStringList remove;
    qint64 bytes = 0;
    for (const QFileInfo &fi : QDir(assets).entryInfoList({QStringLiteral("*.png")}, QDir::Files, QDir::Name)) {
        const QString name = fi.fileName();
        if (!ProjectIO::isIdImageName(name) || used.contains(name.toLower()))
            continue;
        const QString stem = ProjectIO::panelStemOfImageName(name);
        bool held = false;
        for (const QString &k : kept)
            held = held || stem.startsWith(k) || k.startsWith(stem);
        if (held)
            continue;
        remove.append(fi.absoluteFilePath());
        bytes += fi.size();
    }
    if (remove.isEmpty()) {
        if (why)
            *why = QStringLiteral("Nothing to remove: every image file in the project folder is in use.");
        return 0;
    }
    if (!confirm(int(remove.size()), bytes))
        return 0;
    int removed = 0;
    for (const QString &file : remove)
        if (QFile::remove(file)) {
            ++removed;
            if (m_imageLedger)
                m_imageLedger->forget(file);
        }
    return removed;
}

void MainWindow::onCleanUpProjectFolder()
{
    QString why;
    const int removed = cleanUpProjectFolder(
        [this](int count, qint64 bytes) {
            return QMessageBox::question(
                       this, QStringLiteral("Clean Up Project Folder"),
                       QStringLiteral("%1 image file%2 (%3 KB) in the project folder %4 no longer "
                                      "used by this project.\n\nRemove %5? This cannot be undone.")
                           .arg(count).arg(count == 1 ? QString() : QStringLiteral("s"))
                           .arg((bytes + 1023) / 1024)
                           .arg(count == 1 ? QStringLiteral("is") : QStringLiteral("are"))
                           .arg(count == 1 ? QStringLiteral("it") : QStringLiteral("them")),
                       QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
                == QMessageBox::Yes;
        },
        &why);
    if (removed < 0 || (removed == 0 && !why.isEmpty())) {
        QMessageBox::information(this, QStringLiteral("Clean Up Project Folder"), why);
        return;
    }
    if (removed > 0)
        QMessageBox::information(this, QStringLiteral("Clean Up Project Folder"),
                                 QStringLiteral("Removed %1 file%2.").arg(removed)
                                     .arg(removed == 1 ? QString() : QStringLiteral("s")));
}

int MainWindow::cleanUpProjectFolderForTest(bool confirm)
{
    QString why;
    return cleanUpProjectFolder([confirm](int, qint64) { return confirm; }, &why);
}

void MainWindow::updateSaveActions()
{
    const bool hasScenes = !m_scenes.isEmpty();
    if (m_saveAct)
        m_saveAct->setEnabled(hasScenes);
    if (m_saveAsAct)
        m_saveAsAct->setEnabled(hasScenes);
    // A project is "open" once it has a file (New Project creates one
    // immediately) or scenes; Project Settings has nothing to edit before.
    if (m_projectSettingsAct)
        m_projectSettingsAct->setEnabled(hasScenes
                                         || !m_currentProjectPath.isEmpty());
    // Close Project follows the same definition of "a project is open".
    if (m_closeProjectAct)
        m_closeProjectAct->setEnabled(hasScenes
                                      || !m_currentProjectPath.isEmpty());
    if (m_cleanUpAct) // needs a project file on disk to compare against
        m_cleanUpAct->setEnabled(!m_currentProjectPath.isEmpty());
    if (m_trimHiddenAct)
        m_trimHiddenAct->setEnabled(hasScenes);
    if (m_discardRecoveryAct)
        m_discardRecoveryAct->setEnabled(!recoveryBasePath().isEmpty()
                                         && ProjectRecovery::hasCopy(recoveryBasePath()));
    refreshRestorePreviousAction();
    updateAudioActions();
    updateExportActions();
}

// --- The previous saved version (the safe save, 2026-11-23) ---------------------------------

bool MainWindow::keepPreviousVersion() const
{
    return sankoSettings().value(QStringLiteral("saving/keepPrevious"), true).toBool();
}

void MainWindow::setKeepPreviousVersion(bool keep)
{
    sankoSettings().setValue(QStringLiteral("saving/keepPrevious"), keep);
}

// File > Restore Previous Saved Version...: enabled when the open project has a previous
// saved version and every picture it names is there; else its tooltip says why not.
void MainWindow::refreshRestorePreviousAction()
{
    if (!m_restorePreviousAct)
        return;
    // (Saving step 2) While a save runs the entry stays as it was: its worker is
    // replacing the very file this would read, and a file held open here could not be
    // replaced there. The save's end asks again (finishSaveRun, updateSaveActions).
    if (m_saveRun)
        return;
    QString why;
    bool can = false;
    if (m_currentProjectPath.isEmpty()) {
        why = QStringLiteral("There is no previous saved version: this project has not been saved yet.");
    } else {
        const ProjectIO::PreviousVersion previous = ProjectIO::readPreviousVersion(m_currentProjectPath);
        if (!previous.exists) {
            why = keepPreviousVersion()
                ? QStringLiteral("There is no previous saved version yet: one is kept from the next save "
                                 "that changes the project.")
                : QStringLiteral("No previous saved version is kept: Preferences > Saving is set to "
                                 "delete the previous pictures right away.");
        } else if (previous.missingFiles > 0) {
            why = QStringLiteral("The previous saved version is not whole: %1 of its picture files %2 missing.")
                      .arg(previous.missingFiles)
                      .arg(previous.missingFiles == 1 ? QStringLiteral("is") : QStringLiteral("are"));
        } else {
            can = true;
        }
    }
    m_restorePreviousAct->setEnabled(can);
    m_restorePreviousAct->setToolTip(can ? QString() : why);
}

// THE WARNING AND THE RESTORE (Figma S-1 675:755, the wording approved 2026-11-23, Cancel
// the default). The previous saved version is opened in the window in the project's place;
// the project keeps its file and its name, and is unsaved: nothing on disk changes until a
// save. Saved then, it becomes the saved version and the one that was saved until then the
// previous one - so the artist can change their mind once more.
bool MainWindow::restorePreviousVersion()
{
    waitForSave(); // (saving step 2) the version a running save is about to replace
    if (m_currentProjectPath.isEmpty())
        return false;
    const QString project = m_currentProjectPath;
    const ProjectIO::PreviousVersion previous = ProjectIO::readPreviousVersion(project);
    if (!previous.exists || previous.missingFiles > 0) {
        refreshRestorePreviousAction();
        return false;
    }
    const QLocale english(QLocale::English, QLocale::UnitedKingdom);
    const QString when = !previous.savedAt.isValid()
        ? QStringLiteral("an earlier save")
        : previous.savedAt.date().year() == QDate::currentDate().year()
            ? english.toString(previous.savedAt, QStringLiteral("d MMMM 'at' HH:mm"))
            : english.toString(previous.savedAt, QStringLiteral("d MMMM yyyy 'at' HH:mm"));
    const QString title = QStringLiteral("Restore Previous Saved Version");
    const QString text = previous.savedAt.isValid()
        ? QStringLiteral("Open this project as it was saved on %1?").arg(when)
        : QStringLiteral("Open this project as it was at %1?").arg(when);
    const QString takes = QStringLiteral("It takes the place of what is open now. Nothing on disk changes "
                                         "until you save.");
    const QString lost = QStringLiteral("You have changes that are not saved. They are in no saved version "
                                        "and will be lost.");
    const QString first = QStringLiteral("(Saving them first would replace the previous version you are "
                                         "asking for.)");
    bool go = false;
    if (m_restorePromptForTest) {
        go = m_restorePromptForTest(title, text,
                                    m_dirty ? takes + QStringLiteral("\n\n") + lost + QStringLiteral("\n") + first
                                            : takes);
    } else {
        QMessageBox box(QMessageBox::Warning, title, text, QMessageBox::NoButton, this);
        box.setInformativeText(
            m_dirty ? QStringLiteral("%1<br><br><span style=\"color:#e0a860;\"><b>%2</b></span><br>"
                                     "<span style=\"color:#9a9aa2;\">%3</span>")
                          .arg(takes, lost, first)
                    : takes);
        QPushButton *restore = box.addButton(QStringLiteral("Restore Previous Version"), QMessageBox::AcceptRole);
        QPushButton *cancel = box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(cancel);
        box.setEscapeButton(cancel);
        box.exec();
        go = box.clickedButton() == restore;
    }
    if (!go)
        return false;
    return loadFromPath(ProjectIO::previousVersionFile(project), false, project);
}

// Import Audio needs a film to put the track under (scenes) and the
// workspace on screen; Remove Audio needs, in addition, a track. On the
// start window, the Script Editor and the Consistency Board both are
// disabled - there the menu says so instead of silently doing nothing.
void MainWindow::updateAudioActions()
{
    const bool inWorkspace = m_stack && m_storyboard
        && m_stack->currentWidget() == m_storyboard && !m_scenes.isEmpty();
    // A LOCKED AUDIO track (Part B): the four entries stay, greyed, their labels just
    // their names and why as their tooltip (the user's rule, 2026-11-13; they said
    // " (locked)" before); the tooltip goes again with the lock.
    const bool locked = m_animatic && m_animatic->tracks().audioLocked;
    auto apply = [&](QAction *act, bool enabled) {
        if (!act)
            return;
        sankoGreyWithReason(qobject_cast<QMenu *>(act->parent()), act,
                            locked ? QStringLiteral("The AUDIO track is locked.") : QString(), locked);
        if (!locked)
            act->setEnabled(enabled);
    };
    apply(m_importAudioAct, inWorkspace);
    apply(m_removeAudioAct, inWorkspace && m_animatic && !m_animatic->audioPath().isEmpty());
    apply(m_locateAudioAct, inWorkspace && m_animatic && m_animatic->audioMissing());
    apply(m_copyAudioAct, inWorkspace && m_animatic && m_animatic->audioLinked()
                              && !m_animatic->audioMissing()
                              && !m_currentProjectPath.isEmpty());
    update3DActions(); // the same moments: a project opened or closed, the workspace shown or left
}

// Edit > Import 3D Model... needs the workspace on screen and a panel to put the layer on; Locate
// 3D Model File..., in addition, an active 3D layer whose model's file is missing (round 3B).
void MainWindow::update3DActions()
{
    const bool inWorkspace = m_stack && m_storyboard && m_stack->currentWidget() == m_storyboard
        && !m_scenes.isEmpty() && m_storyboard->canImportModel();
    if (m_import3DAct)
        m_import3DAct->setEnabled(inWorkspace);
    if (m_locate3DAct)
        m_locate3DAct->setEnabled(inWorkspace && m_storyboard->activeLayerModelMissing());
}

void MainWindow::updateSceneLockActions()
{
    const bool inWorkspace = m_stack && m_storyboard && m_stack->currentWidget() == m_storyboard
        && !m_scenes.isEmpty();
    if (m_lockAllScenesAct)
        m_lockAllScenesAct->setEnabled(inWorkspace && m_storyboard->anySceneLengthLocked(false));
    if (m_unlockAllScenesAct)
        m_unlockAllScenesAct->setEnabled(inWorkspace && m_storyboard->anySceneLengthLocked(true));
}

// --- File > Export ----------------------------------------------------------
//
// Three outputs of the project's panels in play order, each reading the same
// Panel::flattenedPixmap() that Save writes - an export shows what a save
// would save. The work is in src/export/; what is here is the asking (which
// file, replace these?), the progress, and the telling.

void MainWindow::updateExportActions()
{
    bool hasPanels = false;
    for (const Scene *scene : m_scenes)
        if (scene && !scene->panels.isEmpty())
            hasPanels = true;
    if (m_exportMenu)
        m_exportMenu->setEnabled(hasPanels);
    for (QAction *action : {m_exportMp4Act, m_exportPngAct, m_exportPdfAct,
                            m_exportFullArtworkAct})
        if (action)
            action->setEnabled(hasPanels);
}

QString MainWindow::exportStartDir() const
{
    if (!m_currentProjectPath.isEmpty()) {
        const QString folder = QFileInfo(m_currentProjectPath).absolutePath();
        if (QFileInfo(folder).isDir())
            return folder;
    }
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
}

// Empty when this machine can write an H.264 MP4. Otherwise the sentence to
// show - on Windows, the one that points to the Media Feature Pack. There is
// NO fallback to another codec: a film quietly exported in a format the
// client's player may not open is worse than being told what to install.
QString MainWindow::mp4UnavailableReason() const
{
    if (!m_mp4UnavailableForTest.isNull())
        return m_mp4UnavailableForTest;
    return sankoexport::movieEncoderUnavailableReason();
}

// The project names an audio file that is not there (HANDOFF "Pass 2": the
// path is kept, the track shown as missing). The old export skipped the
// sound without a word; this says so first and lets the artist decide.
// The track the film carries: the project's, when its file is there and
// the track is not MUTED (a muted track is left out, the user's decision
// b; the pre-export message said so and offered Cancel). Empty: silent.
QString MainWindow::exportAudioPath() const
{
    if (!m_animatic || m_animatic->audioPath().isEmpty() || m_animatic->audioMissing()
        || m_animatic->tracks().audioMuted())
        return QString();
    return m_animatic->audioPath();
}

QString MainWindow::mp4AudioWarning() const
{
    if (!m_animatic || m_animatic->audioPath().isEmpty())
        return QString();
    // Muted (Part B): the track is there and would be left out on purpose;
    // said before the file dialog, with Cancel, like the missing case.
    if (m_animatic->tracks().audioMuted())
        return QStringLiteral(
            "The audio track's volume is 0 %, so the film would have no sound.\n\n"
            "The film can be exported without sound, or you can cancel and "
            "turn the volume up first (the speaker on the timeline's AUDIO track).");
    if (!m_animatic->audioMissing())
        return QString();
    return QStringLiteral(
               "The project's audio file cannot be found:\n%1\n\n"
               "The film can be exported without sound, or you can cancel and "
               "point the track at its file first (Edit > Locate Audio File...).")
        .arg(QDir::toNativeSeparators(m_animatic->audioPath()));
}

sankoexport::MovieResult MainWindow::runMovieExport(const QString &path)
{
    using namespace sankoexport;
    if (m_exporting) {
        MovieResult busy;
        busy.error = QStringLiteral("An export is already running.");
        return busy;
    }
    m_exporting = true;
    if (m_animatic && m_animatic->isPlaying())
        m_animatic->togglePlay(); // playback does not run under an export: it pauses, Playback Mode kept (round PM-b)

    MovieRequest request;
    request.outPath = path;
    request.panels = collectPanels(m_scenes, m_projectFps, false, exportCameraOff(),
                                   m_stageMargin);
    request.fps = m_projectFps; // THE PROJECT'S, not a constant 24
    request.audioPath = exportAudioPath();
    request.audioGain = m_animatic ? m_animatic->audioGainForExport() : 1.0; // the track volume (Part D)

    // The platform's encoder: Media Foundation called directly on Windows.
    // (Its availability was asked before the file dialog; null here means
    // a platform with no encoder yet, and the job says so.)
    MovieEncoder *encoder = m_movieEncoderFactoryForTest
        ? m_movieEncoderFactoryForTest()
        : createMovieEncoder();
    MovieExportJob job(request, encoder);
    if (m_exportStallMsForTest > 0)
        job.setStallTimeoutForTest(m_exportStallMsForTest);

    QEventLoop loop;
    connect(&job, &MovieExportJob::finished, &loop, &QEventLoop::quit);

    QProgressDialog *dialog = nullptr;
    if (!m_exportProgressHookForTest) {
        dialog = new QProgressDialog(QStringLiteral("Preparing..."),
                                     QStringLiteral("Cancel"), 0, 0, this);
        dialog->setWindowTitle(QStringLiteral("Export MP4"));
        dialog->setWindowModality(Qt::WindowModal);
        dialog->setMinimumDuration(0);
        dialog->setAutoReset(false);
        dialog->setAutoClose(false);
        connect(dialog, &QProgressDialog::canceled, &job, &MovieExportJob::cancel);
        dialog->show();
    }
    // QUEUED on purpose: a modal progress dialog runs the event loop inside
    // setValue(), and that must never happen in the middle of the job's own
    // code handing a frame to the encoder. The receiver is an object that
    // dies with this function, taking any still-queued call with it - the
    // lambda refers to the job and the dialog, which die here too.
    QObject relay;
    connect(&job, &MovieExportJob::progress, &relay,
            [this, dialog, &job](const QString &stage, int done, int total) {
        if (job.isDone())
            return;
        if (m_exportProgressHookForTest) {
            if (!m_exportProgressHookForTest(done, total))
                job.cancel();
            return;
        }
        dialog->setRange(0, total);
        dialog->setLabelText(total > 0
            ? QStringLiteral("%1  %2 / %3 frames").arg(stage).arg(done).arg(total)
            : stage);
        dialog->setValue(done);
    }, Qt::QueuedConnection);

    job.start();
    loop.exec();
    delete dialog;
    m_exporting = false;
    return job.result();
}

sankoexport::FilesResult MainWindow::runPngExport(const QString &folder)
{
    using namespace sankoexport;
    if (m_exporting) {
        FilesResult busy;
        busy.error = QStringLiteral("An export is already running.");
        return busy;
    }
    m_exporting = true;
    if (m_animatic && m_animatic->isPlaying())
        m_animatic->togglePlay(); // it pauses, Playback Mode kept (round PM-b)
    // The stills show the shot at each panel's first frame (Phase 1A), or
    // the whole panel with File > Export > Stills Show Full Artwork (1B) -
    // or with the CAMERA track hidden (1C). With a stage margin (2A) the shot
    // is the frame and Full Artwork the whole stage.
    const QVector<ExportPanel> panels = collectPanels(
        m_scenes, m_projectFps, stillsFullArtwork(), exportCameraOff(), m_stageMargin);
    QProgressDialog *dialog = nullptr;
    if (!m_exportProgressHookForTest) {
        dialog = new QProgressDialog(QStringLiteral("Writing PNG files..."),
                                     QStringLiteral("Cancel"), 0,
                                     int(panels.size()), this);
        dialog->setWindowTitle(QStringLiteral("Export PNG"));
        dialog->setWindowModality(Qt::WindowModal);
        dialog->setMinimumDuration(300);
    }
    const FilesResult result = exportPng(
        panels, folder, m_projectName, [this, dialog](int done, int total) {
            if (m_exportProgressHookForTest)
                return m_exportProgressHookForTest(done, total);
            dialog->setValue(done);
            return !dialog->wasCanceled();
        });
    delete dialog;
    m_exporting = false;
    return result;
}

sankoexport::FilesResult MainWindow::runPdfExport(const QString &path)
{
    using namespace sankoexport;
    if (m_exporting) {
        FilesResult busy;
        busy.error = QStringLiteral("An export is already running.");
        return busy;
    }
    m_exporting = true;
    if (m_animatic && m_animatic->isPlaying())
        m_animatic->togglePlay(); // it pauses, Playback Mode kept (round PM-b)
    // The stills show the shot at each panel's first frame (Phase 1A), or
    // the whole panel with File > Export > Stills Show Full Artwork (1B) -
    // or with the CAMERA track hidden (1C). With a stage margin (2A) the shot
    // is the frame and Full Artwork the whole stage.
    const QVector<ExportPanel> panels = collectPanels(
        m_scenes, m_projectFps, stillsFullArtwork(), exportCameraOff(), m_stageMargin);
    QProgressDialog *dialog = nullptr;
    if (!m_exportProgressHookForTest) {
        dialog = new QProgressDialog(QStringLiteral("Writing the PDF..."),
                                     QStringLiteral("Cancel"), 0,
                                     int(panels.size()), this);
        dialog->setWindowTitle(QStringLiteral("Export PDF"));
        dialog->setWindowModality(Qt::WindowModal);
        dialog->setMinimumDuration(300);
    }
    const FilesResult result = exportPdf(
        panels, path, m_projectName, [this, dialog](int done, int total) {
            if (m_exportProgressHookForTest)
                return m_exportProgressHookForTest(done, total);
            dialog->setValue(done);
            return !dialog->wasCanceled();
        });
    delete dialog;
    m_exporting = false;
    return result;
}

QStringList MainWindow::pngExportClashes(const QString &folder) const
{
    QStringList clashes;
    const QDir dir(folder);
    for (const sankoexport::ExportPanel &row : sankoexport::collectPanels(m_scenes)) {
        const QString name = sankoexport::pngFileName(m_projectName, row);
        if (dir.exists(name))
            clashes << name;
    }
    return clashes;
}

sankoexport::MovieResult MainWindow::exportMp4ForTest(const QString &path)
{
    return runMovieExport(path);
}

QVariantMap MainWindow::recorderActionDetail(QAction *action) const
{
    if (!m_storyboard || !action)
        return {};
    if (action == m_undoAct)
        return {{QStringLiteral("step"), m_storyboard->undoStepText()}};
    if (action == m_redoAct)
        return {{QStringLiteral("step"), m_storyboard->redoStepText()}};
    return {};
}

bool MainWindow::stillsFullArtwork() const
{
    return m_exportFullArtworkAct && m_exportFullArtworkAct->isChecked();
}

// The CAMERA track hidden (Phase 1C): the camera is off in every export.
bool MainWindow::exportCameraOff() const
{
    return m_animatic && !m_animatic->tracks().cameraVisible;
}

// Said before the MP4's file dialog, with Cancel, like the audio warnings -
// only when it changes the film: the track hidden AND a scene has a move.
QString MainWindow::mp4CameraWarning() const
{
    if (!exportCameraOff())
        return QString();
    bool moves = false;
    const int fps = qMax(1, m_projectFps);
    int filmStart = 0; // a pinned key is a move only inside its scene (Phase 2E)
    for (const Scene *scene : m_scenes) {
        if (!scene)
            continue;
        moves = moves || shotcam::liveKeyCount(*scene, fps, filmStart) > 0;
        for (const Panel *panel : scene->panels)
            filmStart += shotcam::panelFrames(*panel, fps);
    }
    if (!moves)
        return QString();
    return QStringLiteral(
        "The CAMERA track is hidden, so the film will not move: every panel will "
        "show its whole artwork.\n\n"
        "The film can be exported without its camera moves, or you can cancel and "
        "show the track first (the eye on the timeline's CAMERA track).");
}

sankoexport::FilesResult MainWindow::exportPngForTest(const QString &folder)
{
    return runPngExport(folder);
}

sankoexport::FilesResult MainWindow::exportPdfForTest(const QString &path)
{
    return runPdfExport(path);
}

void MainWindow::onExportMp4()
{
    if (m_exporting || sankoexport::collectPanels(m_scenes).isEmpty())
        return;
    const QString unavailable = mp4UnavailableReason();
    if (!unavailable.isEmpty()) {
        QMessageBox::warning(this, QStringLiteral("MP4 export is not available"),
                             unavailable);
        return;
    }
    const QString audioWarning = mp4AudioWarning();
    if (!audioWarning.isEmpty()) {
        QMessageBox box(QMessageBox::Warning, QStringLiteral("Export MP4"),
                        audioWarning, QMessageBox::NoButton, this);
        QPushButton *silent = box.addButton(QStringLiteral("Export Without Sound"),
                                            QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() != silent)
            return;
    }
    const QString cameraWarning = mp4CameraWarning();
    if (!cameraWarning.isEmpty()) {
        QMessageBox box(QMessageBox::Warning, QStringLiteral("Export MP4"),
                        cameraWarning, QMessageBox::NoButton, this);
        QPushButton *still = box.addButton(QStringLiteral("Export Without Camera Moves"),
                                           QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() != still)
            return;
    }
    QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Export MP4"),
        exportStartDir() + QLatin1Char('/') + sankoexport::fileStem(m_projectName)
            + QStringLiteral(".mp4"),
        QStringLiteral("MP4 Video (*.mp4)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".mp4"), Qt::CaseInsensitive))
        path += QStringLiteral(".mp4");

    const sankoexport::MovieResult result = runMovieExport(path);
    if (result.cancelled)
        return;
    if (!result.ok) {
        if (sayWriteFailed(QStringLiteral("Export failed"),
                           QStringLiteral("The film was not exported."), path,
                           QStringLiteral("exporting"),
                           QStringLiteral("The film was not exported.\n\n%1").arg(result.error),
                           QStringLiteral("Export to Another Folder..."), true))
            QTimer::singleShot(0, this, &MainWindow::onExportMp4);
        return;
    }
    const int seconds = int(result.videoSeconds + 0.5);
    QMessageBox::information(
        this, QStringLiteral("Export complete"),
        QStringLiteral("The film was exported to:\n%1\n\n%2 frames at %3 fps "
                       "(%4:%5), %6 MB, %7.")
            .arg(QDir::toNativeSeparators(path))
            .arg(result.framesInFile).arg(m_projectFps)
            .arg(seconds / 60).arg(seconds % 60, 2, 10, QLatin1Char('0'))
            .arg(result.bytes / 1024.0 / 1024.0, 0, 'f', 1)
            .arg(result.audioTrack ? QStringLiteral("with sound")
                                   : QStringLiteral("no sound")));
}

void MainWindow::onExportPng()
{
    if (m_exporting || sankoexport::collectPanels(m_scenes).isEmpty())
        return;
    const QString folder = QFileDialog::getExistingDirectory(
        this, QStringLiteral("Export PNG Images - Choose a Folder"),
        exportStartDir());
    if (folder.isEmpty())
        return;
    // A folder picker asks nothing about what is already in the folder, so
    // the question the Save dialog would have asked is asked here.
    const QStringList clashes = pngExportClashes(folder);
    if (!clashes.isEmpty()) {
        const QMessageBox::StandardButton answer = QMessageBox::question(
            this, QStringLiteral("Export PNG"),
            QStringLiteral("%1 of the files this export writes already exist in "
                           "that folder (the first is %2).\n\nReplace them?")
                .arg(clashes.size()).arg(clashes.first()),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Yes)
            return;
    }
    const sankoexport::FilesResult result = runPngExport(folder);
    if (result.cancelled)
        return;
    if (!result.ok) {
        if (sayWriteFailed(QStringLiteral("Export failed"),
                           QStringLiteral("%1 file(s) were written before this.")
                               .arg(result.written.size()),
                           folder, QStringLiteral("exporting"),
                           QStringLiteral("%1\n\n%2 file(s) were written before this.")
                               .arg(result.error).arg(result.written.size()),
                           QStringLiteral("Export to Another Folder..."), true))
            QTimer::singleShot(0, this, &MainWindow::onExportPng);
        return;
    }
    QMessageBox::information(
        this, QStringLiteral("Export complete"),
        QStringLiteral("%1 PNG file(s) were written to:\n%2")
            .arg(result.written.size()).arg(QDir::toNativeSeparators(folder)));
}

void MainWindow::onExportPdf()
{
    if (m_exporting || sankoexport::collectPanels(m_scenes).isEmpty())
        return;
    QString path = QFileDialog::getSaveFileName(
        this, QStringLiteral("Export PDF"),
        exportStartDir() + QLatin1Char('/') + sankoexport::fileStem(m_projectName)
            + QStringLiteral(".pdf"),
        QStringLiteral("PDF Document (*.pdf)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive))
        path += QStringLiteral(".pdf");
    const sankoexport::FilesResult result = runPdfExport(path);
    if (result.cancelled)
        return;
    if (!result.ok) {
        if (sayWriteFailed(QStringLiteral("Export failed"),
                           QStringLiteral("The storyboard was not exported."), path,
                           QStringLiteral("exporting"), result.error,
                           QStringLiteral("Export to Another Folder..."), true))
            QTimer::singleShot(0, this, &MainWindow::onExportPdf);
        return;
    }
    QMessageBox::information(this, QStringLiteral("Export complete"),
                             QStringLiteral("The storyboard was exported to:\n%1")
                                 .arg(QDir::toNativeSeparators(path)));
}

// --- Project Settings -----------------------------------------------------

void MainWindow::onProjectSettings()
{
    // Canvas facts come from the RUNTIME authority when a panel exists
    // (Panel::canvasSize() — pixels are the truth since the resolution
    // epic), else from the project's stored size.
    QSize canvas(m_canvasWidth, m_canvasHeight);
    for (Scene *scene : m_scenes) {
        if (!scene->panels.isEmpty() && scene->panels.first()->canvasSize().isValid()) {
            canvas = scene->panels.first()->cameraCanvas(); // not a panel's own margin (6c)
            break;
        }
    }
    ProjectSettingsDialog dialog(m_projectName, m_projectFps, canvas, this, m_stageMargin);
    // Apply and OK both route here; Cancel emits nothing, so the project is
    // untouched until the artist commits — the dialog holds the pending
    // values, the window holds the truth.
    connect(&dialog, &ProjectSettingsDialog::applied, this,
            &MainWindow::applyProjectSettings);
    // Resize is its own confirmed, non-undoable workflow rather than a
    // pending edit: close the settings window first so the size prompt and
    // the confirm are not stacked three dialogs deep.
    bool resizeAsked = false;
    bool marginAsked = false;
    connect(&dialog, &ProjectSettingsDialog::resizeRequested, this,
            [&dialog, &resizeAsked] {
                resizeAsked = true;
                dialog.reject();
            });
    // Stage Margin... (Phase 2A): the same, for the margin around the shot.
    connect(&dialog, &ProjectSettingsDialog::stageMarginRequested, this,
            [&dialog, &marginAsked] {
                marginAsked = true;
                dialog.reject();
            });
    dialog.exec();
    if (resizeAsked)
        onResizeProject(canvas);
    else if (marginAsked)
        onStageMargin();
}

// Canvas-only resize. The order here is the whole safety argument: refuse
// while an edit is in flight, ask for the size, PRECHECK the memory before
// anything is touched, offer to save (that file is the rollback if a panel
// still fails), confirm the irreversible part in the user's terms, and only
// then swap panel by panel.
void MainWindow::onResizeProject(const QSize &currentSize)
{
    // 1. In-flight work: refuse rather than commit it. Committing an
    // unfinished stroke or a half-placed transform writes pixels the user
    // never chose to keep, into an undo stack this operation then clears.
    QString active;
    if (m_storyboard && m_storyboard->hasActiveEdit(&active)) {
        QMessageBox::information(
            this, QStringLiteral("Resize Project"),
            QStringLiteral("Finish %1 before resizing the project.\n\nNothing "
                           "has been changed.")
                .arg(active));
        return;
    }

    // With a stage margin (Phase 2A, the user's decision D4) the size asked
    // for is the SHOT's, and the margins stay: the canvas is that plus them.
    const shotcam::Stage stageNow = shotcam::stageWithMargin(currentSize, m_stageMargin);
    ResizeProjectDialog sizeDialog(stageNow.frame, this,
                                   stageNow.hasMargin() ? currentSize : QSize());
    if (sizeDialog.exec() != QDialog::Accepted)
        return;
    const QSize newFrame = sizeDialog.chosenSize();
    const QSize newSize = stageNow.hasMargin()
        ? QSize(newFrame.width() + 2 * m_stageMargin.width(),
                newFrame.height() + 2 * m_stageMargin.height())
        : newFrame;
    if (newSize.width() > 8192 || newSize.height() > 8192) {
        QMessageBox::warning(
            this, QStringLiteral("Resize Project"),
            QStringLiteral("With its stage margin the canvas would be %1 × %2 pixels, "
                           "more than 8192 on a side.\n\nNothing has been changed. Choose a "
                           "smaller shot, or a smaller margin first.")
                .arg(newSize.width())
                .arg(newSize.height()));
        return;
    }

    // 2. PRECHECK, before a single pixel moves. A refusal at this point is
    // perfectly atomic: nothing has been touched.
    const ProjectResize::Plan plan =
        ProjectResize::plan(m_scenes, currentSize, newSize);
    if (!plan.fits) {
        QMessageBox::warning(this, QStringLiteral("Resize Project"),
                             plan.refusal);
        return;
    }

    // 3. Offer to save FIRST. This file is the rollback: if a panel fails
    // to allocate despite the precheck, reopening it restores the project
    // exactly as it was.
    if (!m_currentProjectPath.isEmpty() || !m_scenes.isEmpty()) {
        const QMessageBox::StandardButton save = QMessageBox::question(
            this, QStringLiteral("Resize Project"),
            QStringLiteral("Save the project before resizing?\n\nResizing "
                           "cannot be undone. A saved copy is the only way "
                           "back to the current canvas."),
            QMessageBox::Save | QMessageBox::No | QMessageBox::Cancel,
            QMessageBox::Save);
        if (save == QMessageBox::Cancel)
            return;
        if (save == QMessageBox::Save) {
            onSaveProject();
            if (m_currentProjectPath.isEmpty())
                return; // the save was cancelled: treat it as cancelling
        }
    }

    // 4. Confirm the irreversible part, in the user's terms. The crop
    // sentence appears ONLY when something is actually cropped.
    const bool grows = !plan.crops;
    QString body =
        QStringLiteral("The canvas changes from %1 \xC3\x97 %2 to %3 \xC3\x97 %4.\n\n")
            .arg(currentSize.width())
            .arg(currentSize.height())
            .arg(newSize.width())
            .arg(newSize.height());
    if (stageNow.hasMargin())
        body = QStringLiteral("The shot changes from %1 × %2 to %3 × %4; with the "
                              "stage margin kept, the canvas becomes %5 × %6.\n\n")
                   .arg(stageNow.frame.width())
                   .arg(stageNow.frame.height())
                   .arg(newFrame.width())
                   .arg(newFrame.height())
                   .arg(newSize.width())
                   .arg(newSize.height());
    body += grows
        ? QStringLiteral("Artwork keeps its current size and position, "
                         "centred on the new canvas. Nothing is scaled.\n\n")
        : QStringLiteral("Artwork keeps its current size and is centred on "
                         "the new canvas; nothing is scaled. Artwork outside "
                         "the new canvas will be cropped and cannot be "
                         "recovered.\n\n");
    body += QStringLiteral("This cannot be undone. Your undo history will be "
                           "cleared.");
    QMessageBox confirm(QMessageBox::Question,
                        QStringLiteral("Resize project to %1 \xC3\x97 %2?")
                            .arg(newSize.width())
                            .arg(newSize.height()),
                        body, QMessageBox::NoButton, this);
    QPushButton *go =
        confirm.addButton(QStringLiteral("Resize Project"),
                          QMessageBox::AcceptRole);
    confirm.addButton(QMessageBox::Cancel);
    confirm.setDefaultButton(QMessageBox::Cancel);
    confirm.exec();
    if (confirm.clickedButton() != go)
        return;

    // 5-6. Swap and settle. One definition, shared with the test hook.
    const ProjectResize::Outcome outcome = applyCanvasResizeInternal(newSize);

    if (!outcome.ok) {
        // Should be unreachable after the precheck. Never leave this
        // quiet: a partially resized project is exactly what the loader's
        // panel census now reports, and the saved file is the way back.
        QMessageBox::critical(
            this, QStringLiteral("Resize Project"),
            QStringLiteral(
                "The resize ran out of memory at scene %1, panel %2, after "
                "%3 panel%4.\n\nThe project now holds panels of two sizes. "
                "Close it WITHOUT saving and reopen the version you saved a "
                "moment ago to get back to %5 \xC3\x97 %6.")
                .arg(outcome.failedSceneNumber)
                .arg(outcome.failedPanelIndex)
                .arg(outcome.panelsResized)
                .arg(outcome.panelsResized == 1 ? "" : "s")
                .arg(currentSize.width())
                .arg(currentSize.height()));
    }
}

// The resize proper: swap every panel, then put the project's state right.
// No dialogs, so this is also what the gate drives.
ProjectResize::Outcome MainWindow::applyCanvasResizeInternal(const QSize &newSize)
{
    // A resize keeps the margins (the user's decision D4): the stage is the
    // new canvas, the shot that minus the margins.
    return applyStageResizeInternal(newSize, m_stageMargin);
}

// THE MARGIN AS A RECTANGLE (batch 6b-V, Q12 V): one undo step that stores two
// margins and the cameras it moved. No pixel moves: a shrink cuts nothing (the art
// stays in its tiles, hidden, Q13), so nothing is stored for one.
//
// `allPanels` (batch 6c, Q10): every panel takes the margin. Without it, only the
// project's: what new panels get. No panel moves, and the keys' one space, measured
// from the project's margin, goes with it, so nothing on any panel is anywhere else.
class StageMarginCommand : public QUndoCommand, public ShotsTrackStep
{
public:
    StageMarginCommand(MainWindow *window, const QSize &before, const QSize &after, bool allPanels)
        : QUndoCommand(allPanels ? QStringLiteral("Change Stage Margin")
                                 : QStringLiteral("Stage Margin for New Panels")),
          m_window(window), m_before(before), m_after(after), m_allPanels(allPanels)
    {
    }
    void redo() override
    {
        if (m_camerasBefore.isEmpty())
            m_camerasBefore = m_window->sceneCamerasForMargin();
        if (m_panelsBefore.isEmpty())
            m_panelsBefore = m_window->panelMarginsForMargin();
        m_window->setMarginRect(m_after, m_camerasAfter.isEmpty() ? nullptr : &m_camerasAfter,
                                m_allPanels, nullptr);
        if (m_camerasAfter.isEmpty())
            m_camerasAfter = m_window->sceneCamerasForMargin();
    }
    void undo() override { m_window->setMarginRect(m_before, &m_camerasBefore, false, &m_panelsBefore); }
    bool changesPanels() const override { return m_allPanels; }

private:
    MainWindow *m_window;
    QSize m_before, m_after;
    bool m_allPanels;
    QVector<shotcam::SceneCamera> m_camerasBefore, m_camerasAfter;
    QVector<QMargins> m_panelsBefore;
};

// The art kept outside the stage, freed (Q13): one undo step that holds what it
// trims, as the tiles it had.
class TrimHiddenCommand : public QUndoCommand
{
public:
    struct Step
    {
        Panel *panel = nullptr;
        QString layerId;
        layertiles::TilesPtr before, after;
    };
    explicit TrimHiddenCommand(const QVector<Step> &steps)
        : QUndoCommand(QStringLiteral("Trim Hidden Art")), m_steps(steps)
    {
    }
    void redo() override { apply(false); }
    void undo() override { apply(true); }

private:
    void apply(bool back)
    {
        for (const Step &step : std::as_const(m_steps))
            for (Layer &layer : step.panel->layers)
                if (layer.id == step.layerId) {
                    // The stage's pixels are the same before and after, so a
                    // full image here still says what its tiles say.
                    const bool current = layer.tilesCurrent();
                    layer.tiles = back ? step.before : step.after;
                    if (current)
                        layer.tilesOf = layer.image.cacheKey();
                }
    }
    QVector<Step> m_steps;
};

QVector<shotcam::SceneCamera> MainWindow::sceneCamerasForMargin() const
{
    QVector<shotcam::SceneCamera> cameras;
    for (const Scene *scene : std::as_const(m_scenes))
        cameras.append(scene ? scene->camera : shotcam::SceneCamera());
    return cameras;
}

QVector<QMargins> MainWindow::panelMarginsForMargin() const
{
    const QMargins project = projectMargin();
    QVector<QMargins> margins;
    for (const Scene *scene : std::as_const(m_scenes))
        if (scene)
            for (const Panel *panel : scene->panels)
                if (panel)
                    margins.append(panel->ownMargin ? panel->margin : project);
    return margins;
}

void MainWindow::setMarginRect(const QSize &newMargin, const QVector<shotcam::SceneCamera> *cameras,
                               bool allPanels, const QVector<QMargins> *panelMargins)
{
    const QMargins projectBefore = projectMargin();
    const QSize currentSize(m_canvasWidth, m_canvasHeight);
    const shotcam::Stage oldStage = shotcam::stageWithMargin(currentSize, m_stageMargin);
    const QSize newSize(oldStage.frame.width() + 2 * newMargin.width(),
                        oldStage.frame.height() + 2 * newMargin.height());
    const shotcam::Stage newStage = shotcam::stageWithMargin(newSize, newMargin);
    const QPoint offset = ProjectResize::centreOffset(currentSize, newSize);
    // The shot camera keeps each framing over the same artwork; an undo, the very
    // keys it had.
    for (int s = 0; s < m_scenes.size(); ++s) {
        Scene *scene = m_scenes.at(s);
        if (!scene)
            continue;
        if (cameras && s < cameras->size())
            scene->camera = cameras->at(s);
        else
            shotcam::remapForResize(scene->camera, oldStage, newStage, offset);
    }
    // EVERY LAYER AT REST, then only its rectangle: nothing to copy (Panel::marginTo).
    // Only the panels whose margin this changes: all of them, as every panel held
    // the project's until 6c; an undo, what each had; for new panels, none.
    m_canvasWidth = newSize.width();
    m_canvasHeight = newSize.height();
    m_stageMargin = newStage.hasMargin() ? newStage.margin() : QSize(0, 0);
    const QMargins margin = projectMargin();
    const QSize frame = newStage.frame;
    bool panelsMoved = false;
    QVector<Panel *> moved;
    int index = 0;
    for (Scene *scene : std::as_const(m_scenes)) {
        if (!scene)
            continue;
        for (Panel *panel : std::as_const(scene->panels)) {
            if (!panel)
                continue;
            const QMargins held = panel->ownMargin ? panel->margin : projectBefore;
            const QMargins target = panelMargins && index < panelMargins->size()
                ? panelMargins->at(index)
                : (allPanels ? margin : held);
            ++index;
            if (target != held) {
                panel->marginTo(target, QSize(frame.width() + target.left() + target.right(),
                                              frame.height() + target.top() + target.bottom()));
                panelsMoved = true;
                moved.append(panel);
            }
            panel->margin = target;
            panel->settleMargin(m_stageMargin);
        }
    }
    pushStageMargin();
    if (m_storyboard) {
        // A 3D LAYER'S PICTURE IS ITS MODEL DRAWN FOR A STAGE (Camera Phase 3, round 3B): on the
        // panels whose stage this changed it is drawn again, for the stage they have now.
        if (panelsMoved)
            m_storyboard->redraw3DLayers(moved);
        if (panelsMoved) {
            m_storyboard->reopenCurrentPanel(); // its full images, at the new stage
            m_storyboard->applyProjectResize(newSize, offset);
        } else {
            m_storyboard->projectMarginMoved(newSize, offset);
        }
    }
    updateSaveActions();
    updateTitle();
}

int MainWindow::panelsWithHiddenArt() const
{
    int panels = 0;
    for (const Scene *scene : std::as_const(m_scenes)) {
        if (!scene)
            continue;
        for (const Panel *panel : scene->panels) {
            if (!panel)
                continue;
            bool hidden = false;
            for (const Layer &layer : panel->layers)
                hidden = hidden
                    || (layer.tiles && !isGroupLayer(layer)
                        && layertiles::hasHidden(*layer.tiles, QRect(-panel->frameAt(), layer.pixelSize())));
            panels += hidden ? 1 : 0;
        }
    }
    return panels;
}

// Trim Hidden Art (Q13): only what lies outside each panel's stage.
void MainWindow::trimHiddenArt()
{
    QVector<TrimHiddenCommand::Step> steps;
    for (Scene *scene : std::as_const(m_scenes)) {
        if (!scene)
            continue;
        for (Panel *panel : std::as_const(scene->panels)) {
            if (!panel)
                continue;
            for (Layer &layer : panel->layers) {
                if (isGroupLayer(layer) || !layer.tiles)
                    continue;
                const QRect stage(-panel->frameAt(), layer.pixelSize());
                if (!layertiles::hasHidden(*layer.tiles, stage))
                    continue;
                // An edited full image folds first: the step's "before" is the
                // layer as it stands.
                if (!layer.image.isNull() && !layer.tilesCurrent()) {
                    const qint64 key = layer.image.cacheKey();
                    layer.tiles = layertiles::fold(layer.image, panel->frameAt(), layer.tiles->fill, layer.tiles, key);
                    layer.tilesOf = key;
                }
                steps.append({panel, layer.id, layer.tiles, layertiles::trimmed(*layer.tiles, stage)});
            }
        }
    }
    if (!steps.isEmpty() && m_undoStack)
        m_undoStack->push(new TrimHiddenCommand(steps));
}

void MainWindow::onTrimHiddenArt()
{
    const int panels = panelsWithHiddenArt();
    if (panels == 0) {
        QMessageBox::information(this, QStringLiteral("Trim Hidden Art"),
                                 QStringLiteral("No panel has art outside its stage."));
        return;
    }
    QMessageBox confirm(QMessageBox::Question, QStringLiteral("Trim Hidden Art"),
                        QStringLiteral("%1 has art outside the stage, kept and hidden.\n\nTrimming frees it: "
                                       "it will not come back when the stage grows. You can undo this.")
                            .arg(panels == 1 ? QStringLiteral("1 panel") : QStringLiteral("%1 panels").arg(panels)),
                        QMessageBox::NoButton, this);
    QPushButton *go = confirm.addButton(QStringLiteral("Trim"), QMessageBox::AcceptRole);
    confirm.addButton(QMessageBox::Cancel);
    confirm.setDefaultButton(QMessageBox::Cancel);
    confirm.exec();
    if (confirm.clickedButton() == go)
        trimHiddenArt();
}

ProjectResize::Outcome MainWindow::applyStageResizeInternal(const QSize &newSize,
                                                            const QSize &newMargin)
{
    const QSize currentSize(m_canvasWidth, m_canvasHeight);
    const shotcam::Stage oldStage = shotcam::stageWithMargin(currentSize, m_stageMargin);
    const shotcam::Stage newStage = shotcam::stageWithMargin(newSize, newMargin);
    // Only the margin: a rectangle and one undo step (batch 6b-V). No pixel moves.
    const QSize marginBefore = oldStage.hasMargin() ? oldStage.margin() : QSize(0, 0);
    const QSize marginAfter = newStage.hasMargin() ? newStage.margin() : QSize(0, 0);
    if (newStage.frame == oldStage.frame && marginAfter != marginBefore && m_undoStack) {
        m_undoStack->push(new StageMarginCommand(this, marginBefore, marginAfter, true));
        ProjectResize::Outcome done;
        for (const Scene *scene : std::as_const(m_scenes))
            done.panelsResized += scene ? int(scene->panels.size()) : 0;
        return done;
    }
    const QPoint offset = ProjectResize::centreOffset(currentSize, newSize);
    const ProjectResize::Outcome outcome =
        ProjectResize::apply(m_scenes, newSize, offset);
    // The shot camera keeps each framing over the same artwork (Phase 1A).
    // Only after a complete resize: a partial one leaves panels at two
    // sizes, which the load census reports, and no framing can be right
    // for both. With a margin (Phase 2A) the zoom follows the FRAME: a
    // margin change keeps it, a frame resize keeps the frame's pixel width.
    if (outcome.ok)
        for (Scene *scene : std::as_const(m_scenes))
            if (scene)
                shotcam::remapForResize(scene->camera, oldStage, newStage, offset);

    // ORDER MATTERS: the members must be updated before anything can save,
    // or a save would write the old manifest against new pixels — a
    // mismatch of our own making.
    m_canvasWidth = newSize.width();
    m_canvasHeight = newSize.height();
    m_stageMargin = newStage.hasMargin() ? newStage.margin() : QSize(0, 0);
    // EVERY PANEL'S STAGE follows (batch 6a): the panels resized above are
    // the frame plus the new margin, or its own (batch 6c). Only after a complete
    // resize - a partial one leaves each panel the margin its pixels still have.
    if (outcome.ok) {
        const QMargins margin = projectMargin();
        for (Scene *scene : std::as_const(m_scenes))
            if (scene)
                for (Panel *panel : scene->panels)
                    if (panel) {
                        if (!panel->ownMargin)
                            panel->margin = margin;
                        panel->settleMargin(m_stageMargin);
                    }
    }
    pushStageMargin();
    // A 3D layer's picture (round 3B) is its model drawn for the stage: at the project's new size
    // it is drawn again, fitted to the new frame - never the old picture cut or padded.
    if (m_storyboard && outcome.ok)
        m_storyboard->redrawAll3DLayers();
    if (m_storyboard)
        m_storyboard->applyProjectResize(newSize, offset);
    if (m_undoStack)
        m_undoStack->clear(); // every canvas-space command is now invalid
    // A resize changes every panel AND clears the history that could undo
    // it, so the unsaved-changes flag cannot come from the undo stack here.
    markDirtyOffStack();
    updateSaveActions();
    updateTitle();
    return outcome;
}

void MainWindow::applyCanvasResize(const QSize &newSize)
{
    applyCanvasResizeInternal(newSize);
}

namespace {
// The tight bounds of what is drawn on a layer: every pixel that is not
// fully transparent. Empty for an empty layer.
QRect drawnBounds(const QImage &image)
{
    const QImage a = image.format() == QImage::Format_ARGB32_Premultiplied
        ? image : image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    int top = -1, bottom = -1, left = a.width(), right = -1;
    for (int y = 0; y < a.height(); ++y) {
        const QRgb *row = reinterpret_cast<const QRgb *>(a.constScanLine(y));
        int first = -1, last = -1;
        for (int x = 0; x < a.width(); ++x)
            if (qAlpha(row[x])) {
                if (first < 0)
                    first = x;
                last = x;
            }
        if (first < 0)
            continue;
        if (top < 0)
            top = y;
        bottom = y;
        left = qMin(left, first);
        right = qMax(right, last);
    }
    return top < 0 ? QRect() : QRect(QPoint(left, top), QPoint(right, bottom));
}
} // namespace

// Stage Margin... (Phase 2A, Figma 2A-3): refuse while an edit is in flight, ask,
// and change the rectangle - the shot kept, the stage grown or shrunk around it, one
// undo step (batch 6b-V). Nothing moves, so nothing is prechecked or confirmed.
void MainWindow::onStageMargin()
{
    QString active;
    if (m_storyboard && m_storyboard->hasActiveEdit(&active)) {
        QMessageBox::information(
            this, QStringLiteral("Stage Margin"),
            QStringLiteral("Finish %1 before changing the stage margin.\n\nNothing has "
                           "been changed.")
                .arg(active));
        return;
    }
    const QSize currentSize(m_canvasWidth, m_canvasHeight);
    const shotcam::Stage stageNow = shotcam::stageWithMargin(currentSize, m_stageMargin);
    const QSize marginNow = stageNow.hasMargin() ? m_stageMargin : QSize(0, 0);

    // What a shrink would cut, asked live by the dialog: the panels whose
    // art reaches into the part that goes, and the camera keys whose frame
    // does (the user's Q2). The art's bounds are measured once, at the
    // first shrink asked about - a grow never needs them.
    QVector<QRect> art;
    bool artMeasured = false;
    auto probe = [&](const QSize &newMargin) {
        StageMarginDialog::Band band;
        // The new stage, in the CURRENT canvas's pixels.
        const QRectF kept(marginNow.width() - newMargin.width(),
                          marginNow.height() - newMargin.height(),
                          stageNow.frame.width() + 2.0 * newMargin.width(),
                          stageNow.frame.height() + 2.0 * newMargin.height());
        if (!artMeasured) {
            artMeasured = true;
            for (const Scene *scene : std::as_const(m_scenes))
                for (const Panel *panel : scene->panels) {
                    QRect drawn;
                    for (const Layer &layer : panel->layers)
                        if (!isGroupLayer(layer) && layer.type != QLatin1String("background")
                            && layer.hasPixels())
                            drawn |= layer.atRest()
                                ? layertiles::drawnBounds(*layer.tiles, layer.stageRect)
                                : drawnBounds(layer.image);
                    art.append(drawn.translated(-panel->keyShift)); // a panel's own stage (6c)
                }
        }
        for (const QRect &drawn : std::as_const(art))
            if (!drawn.isEmpty() && !kept.contains(QRectF(drawn)))
                ++band.panelsWithArt;
        for (const Scene *scene : std::as_const(m_scenes))
            for (const shotcam::CameraKey &key : scene->camera.keys)
                if (shotcam::panelIndexOfUid(*scene, key.panelUid) >= 0
                    && !kept.adjusted(-0.5, -0.5, 0.5, 0.5).contains(
                        shotcam::frameQuad(key.state, stageNow).boundingRect()))
                    ++band.keysInBand;
        return band;
    };
    StageMarginDialog dialog(stageNow.frame, marginNow, probe, this);
    // What Set applies to (the user's decision, 2026-11-10): every panel, while none
    // has its own margin; new panels, once one has. The dialog says which.
    int panelCount = 0, ownCount = 0;
    for (const Scene *scene : std::as_const(m_scenes))
        for (const Panel *panel : scene->panels) {
            ++panelCount;
            ownCount += panel->ownMargin ? 1 : 0;
        }
    dialog.setPanelScope(panelCount, ownCount);
    // The whole project's estimate at each margin offered, against the
    // PC's free memory (the user's item, 2026-10-31): measured by the
    // resize precheck's own count, at the size the project is now.
    const ProjectResize::Plan held = ProjectResize::plan(m_scenes, currentSize, currentSize);
    dialog.setProjectMemory(held.layerCount, held.panelCount, held.currentBytes,
                            held.availableBytes, held.memoryKnown);
    if (dialog.exec() != QDialog::Accepted)
        return;
    chooseStageMargin(dialog.chosenMargin(), dialog.applyToAllChosen());
}

// One undo step that moves no pixel (batch 6b-V): nothing to precheck, nothing to
// save first. The dialog said what the change does.
void MainWindow::chooseStageMargin(const QSize &newMargin, bool allPanels)
{
    if (!m_undoStack)
        return;
    const shotcam::Stage stageNow =
        shotcam::stageWithMargin(QSize(m_canvasWidth, m_canvasHeight), m_stageMargin);
    const QSize marginNow = stageNow.hasMargin() ? m_stageMargin : QSize(0, 0);
    if (!allPanels) {
        // FOR NEW PANELS (batch 6c, Q10): the panels already made keep theirs.
        if (newMargin != marginNow)
            m_undoStack->push(new StageMarginCommand(this, marginNow, newMargin, false));
        return;
    }
    if (m_storyboard && m_storyboard->refuseMarginChange()) // Q8
        return;
    int differing = 0, own = 0;
    const QMargins wanted(newMargin.width(), newMargin.height(), newMargin.width(), newMargin.height());
    for (const QMargins &held : panelMarginsForMargin())
        differing += held == wanted ? 0 : 1;
    for (const Scene *scene : std::as_const(m_scenes))
        for (const Panel *panel : scene->panels)
            own += panel->ownMargin ? 1 : 0;
    // A panel's own margin was the artist's choice: said before it goes.
    if (own > 0) {
        QMessageBox confirm(QMessageBox::Question, QStringLiteral("Apply to All Panels"),
                            QStringLiteral("%1 its own stage margin, and will take this one. Art outside "
                                           "a new stage is kept, hidden. You can undo this.")
                                .arg(own == 1 ? QStringLiteral("1 panel has")
                                              : QStringLiteral("%1 panels have").arg(own)),
                            QMessageBox::NoButton, this);
        QPushButton *go = confirm.addButton(QStringLiteral("Apply"), QMessageBox::AcceptRole);
        confirm.addButton(QMessageBox::Cancel);
        confirm.setDefaultButton(QMessageBox::Cancel);
        confirm.exec();
        if (confirm.clickedButton() != go)
            return;
    }
    if (differing > 0 || newMargin != marginNow)
        m_undoStack->push(new StageMarginCommand(this, marginNow, newMargin, true));
}

void MainWindow::pushStageMargin()
{
    if (m_storyboard)
        m_storyboard->setStageMargin(m_stageMargin);
    if (m_animatic)
        m_animatic->setStageMargin(m_stageMargin);
}

QMargins MainWindow::projectMargin() const
{
    // Phase 2A's one margin, as each side of a panel's stage (batch 6a).
    const shotcam::Stage stage =
        shotcam::stageWithMargin(QSize(m_canvasWidth, m_canvasHeight), m_stageMargin);
    if (!stage.hasMargin())
        return QMargins();
    return QMargins(stage.margin().width(), stage.margin().height(), stage.margin().width(),
                    stage.margin().height());
}

void MainWindow::applyProjectSettings(const QString &projectName, int fps)
{
    m_projectName = projectName;
    const int oldFps = m_projectFps;
    m_projectFps = fps;
    // FPS drives TIMING only: the animatic's per-block frame counts
    // re-derive from it (AnimaticTimeline::setFps -> rebuildBlocks). No
    // layer pixel is touched — the frame rate is metadata about playback,
    // not about the artwork. A panel's length is frames AT ITS OWN RATE
    // (2026-11-06, batch 5), so no panel is rewritten either: each keeps
    // its time, counted at the new rate to the nearest frame, and the note
    // names any panel that rounding changed (Q3).
    if (m_animatic)
        m_animatic->setFps(m_projectFps);
    if (m_storyboard && oldFps != fps)
        m_storyboard->sayFrameRateNote(oldFps, fps);
    markDirtyOffStack(); // name and frame rate are saved, and neither is undoable
    updateTitle();
}

void MainWindow::updateTitle()
{
    // [*] is Qt's modified marker: it renders as an asterisk while
    // windowModified is true and disappears when it is not.
    setWindowTitle(QString::fromUtf8("SANKO TV \xE2\x80\x94 %1%2[*]")
                       .arg(m_projectName, m_recoveredFrom.isEmpty()
                                               ? QString()
                                               : QStringLiteral(" (recovered)")));
    setWindowModified(m_dirty);
}

void MainWindow::markDirty()
{
    // EVERY EDIT IS COUNTED (saving step 2, 2026-11-23), also one made while the project
    // is unsaved already: a save in the background asks by this count whether anything
    // changed after its snapshot, and so whether the project is saved when it ends.
    ++m_editSerial;
    // "Saved 14:32" and "NOT saved" stay until the next edit: this is it.
    if (m_saveNote != SaveNote::None && !m_saveRun) {
        m_saveNote = SaveNote::None;
        updateWorkspaceStatus();
        if (m_dirty)
            updateSavedIndicator();
    }
    if (m_dirty)
        return; // idempotent: this is called from very many places
    m_dirty = true;
    setWindowModified(true);
    updateSavedIndicator();
#ifdef SANKOTV_DEV_RECORDER
    // WHAT FIRST MARKED IT UNSAVED (round 4E1b, the user's answer 8 of 2026-12-19: a "*" that no input explained), for
    // the Dev Recorder - a developer tool, it must not ship (BEFORE SELLING item 21): the signal that called here (when
    // one did), the undo step it reported, whether it was a change the history cannot take back; the recorder adds the
    // call stack.
    if (auto *rec = devrec::Recorder::instance(); rec && rec->isRecording()) {
        QVariantMap data;
        if (QObject *from = sender()) {
            const QMetaObject *meta = from->metaObject();
            data.insert(QStringLiteral("sender"), QString::fromLatin1(meta->className())
                                                      + (from->objectName().isEmpty()
                                                             ? QString()
                                                             : QStringLiteral(" '%1'").arg(from->objectName())));
            const int index = senderSignalIndex();
            if (index >= 0)
                data.insert(QStringLiteral("signal"), QString::fromLatin1(meta->className()) + QStringLiteral("::")
                                                          + QString::fromLatin1(meta->method(index).methodSignature()));
            if (from == m_undoStack && m_undoStack->index() > 0)
                data.insert(QStringLiteral("step"), m_undoStack->text(m_undoStack->index() - 1));
        }
        data.insert(QStringLiteral("offStack"), m_offStackDirty);
        rec->logUnsaved(data);
    }
#endif
}

void MainWindow::markDirtyOffStack()
{
    m_offStackDirty = true;
    markDirty();
}

void MainWindow::setClean()
{
    m_dirty = false;
    m_offStackDirty = false;
    setWindowModified(false);
    // Nothing unsaved: a tick that was waiting for a held action has
    // nothing to write any more (2026-11-04).
    m_recoveryPending = false;
    if (m_recoveryRetry)
        m_recoveryRetry->stop();
    updateSavedIndicator();
}

// --- Scene ownership ------------------------------------------------------

QSize MainWindow::activePanelSizeForTest() const
{
    auto *canvas =
        m_storyboard ? m_storyboard->findChild<DrawingCanvas *>() : nullptr;
    return canvas ? canvas->canvasSize() : QSize();
}

void MainWindow::freeScenes()
{
    // DETACH BEFORE DESTROYING. Several pages hold NON-OWNING Scene*/Panel*
    // into m_scenes, and deleting the scenes underneath them leaves those
    // members dangling — not harmlessly, but until something dereferences
    // them:
    //   * DrawingCanvas::m_panel — the crash a user reported as "File >
    //     Open closes the app": the canvas kept pointing at a deleted panel
    //     for the whole of the following load, and setActivePanel then read
    //     it through invalidateComposite().
    //   * AnimaticTimeline::m_scenes — loadFromPath calls setFps() AFTER
    //     this, and a CHANGED rate rebuilds the timeline by walking the
    //     scene list. (When the animatic was a screen it only reloaded on a
    //     visit, so a stale list survived until then. It lives in the
    //     workspace now and StoryboardPage::detachScenes empties it; the
    //     explicit call below stays as the second lock on the same door.)
    // (A third holder, the Generation page's rows, went with that page.)
    // The detach lives HERE rather than at the four call sites (this one,
    // the destructor, buildScenesFromJson and onNewProject) because a fifth
    // caller added later would have to remember, and this is the last
    // moment where every holder is still consistent.
    // The camera and the per-drawing view aids belong to the project being
    // left, not the one arriving: one canvas serves them all, so without
    // this the zoom, rotation, pan, flip, onion skin and light table simply
    // carry over. It lives HERE rather than in resetProjectState because
    // this is the teardown all three transitions actually share — Open goes
    // through loadFromPath, which calls freeScenes() directly and never
    // touches resetProjectState.
    if (auto *canvas =
            m_storyboard ? m_storyboard->findChild<DrawingCanvas *>() : nullptr)
        canvas->resetViewForNewProject();
    if (m_storyboard)
        m_storyboard->detachScenes(); // NOT loadScenes({}): see detachScenes
    if (m_animatic)
        m_animatic->loadScenes({}); // clears its rows AND its timeline's list
    for (Scene *scene : m_scenes)
        delete scene; // Scene destructor deletes its panels
    m_scenes.clear();
    // OPENGL IS ON ONLY WHILE A PROJECT WITH A 3D LAYER NEEDS IT (Camera Phase 3, round 3B; the user's
    // answer A): the project is gone, so whatever was read and drawn with for its 3D layers goes,
    // and the renderer with its OpenGL context. A project without a 3D layer never made one.
    layer3d::Host::instance().close();
    // THE SHOT CAMERA'S KEPT COPIES GO WITH THE PROJECT (round 4G, P1; the user's answer 1 of 2026-12-23): the layers'
    // reduced copies, the clips' and strip's pictures and the notes of where art reaches, all of the scenes just deleted -
    // here, where New, Open, Close and an applied script all pass. Nothing drawn changes (shotcam::releaseKeptCopies).
    shotcam::releaseKeptCopies();
}

// The Script Editor's parse, arriving as scenes. A re-parse replaces every
// scene and every panel with them: while the SCENES or the SHOTS track is
// locked (Part B) it is refused, with a message, and the project is left
// as it is.
bool MainWindow::onScenesReady(const QJsonArray &scenes)
{
    if (m_animatic && !m_scenes.isEmpty()
        && (m_animatic->tracks().scenesLocked || m_animatic->tracks().shotsLocked)) {
        const QString which = m_animatic->tracks().scenesLocked
            ? QStringLiteral("SCENES") : QStringLiteral("SHOTS");
        m_lastLockRefusal = QStringLiteral(
            "The script was not applied: the %1 track is locked, and applying "
            "the script replaces every scene and panel. Unlock the track (the "
            "lock on the timeline) and apply the script again.").arg(which);
        if (m_lockMessageHookForTest)
            m_lockMessageHookForTest(m_lastLockRefusal);
        else
            QMessageBox::information(this, QStringLiteral("Locked track"), m_lastLockRefusal);
        return false;
    }
    // THE SCENE LENGTH LOCK (batch F1): applying the script replaces every scene, so a
    // scene whose length is locked refuses it too.
    int lockedScenes = 0, lockedNumber = 0;
    for (const Scene *scene : m_scenes)
        if (scene && scene->lengthLocked && ++lockedScenes == 1)
            lockedNumber = scene->number;
    if (lockedScenes > 0) {
        m_lastLockRefusal = lockedScenes == 1
            ? QStringLiteral("The script was not applied: scene %1's length is locked, and applying the "
                             "script replaces every scene and panel. Unlock it (right-click the scene on "
                             "the timeline) and apply the script again.").arg(lockedNumber)
            : QStringLiteral("The script was not applied: %1 scenes have their lengths locked, and "
                             "applying the script replaces every scene and panel. Unlock them "
                             "(right-click each scene on the timeline) and apply the script again.")
                  .arg(lockedScenes);
        if (m_lockMessageHookForTest)
            m_lockMessageHookForTest(m_lastLockRefusal);
        else
            QMessageBox::information(this, QStringLiteral("Locked scene length"), m_lastLockRefusal);
        return false;
    }
    buildScenesFromJson(scenes);
    updateSaveActions();
    return true;
}

void MainWindow::buildScenesFromJson(const QJsonArray &scenes)
{
    // A Script Editor re-parse REPLACES every scene in the project. That is
    // as large a change as there is, and none of it is undoable.
    markDirtyOffStack();
    freeScenes();
    for (const QJsonValue &value : scenes) {
        const QJsonObject obj = value.toObject();
        Scene *scene = new Scene;
        scene->number = obj.value(QStringLiteral("scene_number")).toInt();
        scene->location = obj.value(QStringLiteral("location")).toString();
        scene->timeOfDay = obj.value(QStringLiteral("time_of_day")).toString();
        scene->action = obj.value(QStringLiteral("action")).toString();
        // One blank panel per scene, at the PROJECT's canvas size (set by
        // the New Project dialog before the Script Editor can run), 1 s
        // long at the project's rate (2026-11-06, batch 5; it was 3 s).
        Panel *panel = makeBlankPanel(QSize(m_canvasWidth, m_canvasHeight));
        panel->setLength(m_projectFps, m_projectFps);
        panel->margin = projectMargin(); // the project's stage (batch 6a)
        scene->panels.append(panel);
        m_scenes.append(scene);
    }
}

// --- Project lifecycle ----------------------------------------------------

// THE teardown, shared by New, Open and Close. They differ only in what they
// do AFTERWARDS — New applies the dialog's values and goes to the Script
// Editor, Open applies the file's and goes to the Storyboard, Close applies
// nothing and goes to the Dashboard — so there is no second reset to keep
// correct.
//
// This deliberately clears more than the old onNewProject did. That function
// left the previous project's undo history, panel clipboard and perspective
// vanishing points in place, so starting a new project inherited the last
// one's construction lines and an undo stack describing panels that no
// longer existed. Open happened to escape it (perspectiveFromJson overwrites
// the VPs, loadScenes clears the stack), which is why only New showed it.
void MainWindow::resetProjectState(ClipboardPolicy clipboards)
{
    // (Saving step 2) A save in flight is of the project that is about to go: it is let
    // end and read first, where the caller stands. (What the artist can reach - New,
    // Open, Close - has waited behind "Finishing the save..." already: waitForSave.)
    if (m_saveRun)
        finishSaveNow();
    m_saveAgain = false;
    m_saveNote = SaveNote::None;
    m_saveFailureWaiting = false;
    if (m_saveFailureRetry)
        m_saveFailureRetry->stop();
    // A clean teardown takes the session lock with it (a crash leaves it,
    // 2026-11-04); the recovery copy stays until a clean Save of that
    // project removes it. A waiting tick has nothing to write any more, and
    // a copy in flight is stopped before the scenes it copied go.
    finishRecoveryCopy(true);
    ProjectRecovery::removeLock(m_currentProjectPath);
    m_recoveredFrom.clear();
    m_recoveryPending = false;
    if (m_recoveryRetry)
        m_recoveryRetry->stop();
    if (m_recoveryTimer)
        m_recoveryTimer->stop();
    m_lastRecoveryAt = QDateTime();
    updateWorkspaceStatus(); // nothing to say

    freeScenes(); // detaches every page BEFORE deleting the scenes

    m_currentProjectPath.clear();
    m_projectName = QStringLiteral("Untitled Project");
    m_projectFps = 24;
    // The 960x540 members are the documented PRE-PROJECT IDLE values, not a
    // guess: going back to them beats an invalid size that any panel-making
    // path would build garbage from.
    m_canvasWidth = 960;
    m_canvasHeight = 540;
    m_stageMargin = QSize(0, 0);
    if (m_storyboard)
        m_storyboard->setProjectCanvasSize(QSize(m_canvasWidth, m_canvasHeight));
    pushStageMargin();

    m_consistencyEntries.clear();
    if (m_consistencyBoard)
        m_consistencyBoard->refresh();
    if (m_animatic) {
        m_animatic->setAudioPath(QString()); // stops the player too
        m_animatic->setTracks(TimelineTracks()); // unlocked, visible, unmuted
        m_animatic->setProjectFile(QString());
        m_animatic->setFps(m_projectFps);
    }
    if (m_undoStack)
        m_undoStack->clear(); // its commands describe panels that are gone

    if (auto *canvas =
            m_storyboard ? m_storyboard->findChild<DrawingCanvas *>() : nullptr) {
        // Vanishing points are per project: reset() removes every VP and
        // keeps the density/thickness/snap defaults.
        canvas->perspective()->reset();
        // Symmetry is per project too (batch H): off, the axis in the frame's middle.
        canvas->resetSymmetryAxis();
        canvas->setSymmetry(false);
        if (clipboards == ClipboardPolicy::Clear)
            canvas->clearCanvasClipboard();
        canvas->update();
    }
    if (clipboards == ClipboardPolicy::Clear && m_storyboard)
        m_storyboard->clearPanelClipboard();

    updateSaveActions();
    updateTitle();
    setClean(); // LAST: tearing the old project down marks dirty on the way
}

void MainWindow::onNewProject()
{
    // New and Open keep the clipboards: pasting a panel into the next
    // project is a real workflow, and the paste guard refuses a mismatched
    // size. Close does not, because there is nothing to paste into.
    resetProjectState(ClipboardPolicy::Keep);
}

// EVERY way of asking for a new project arrives here, and so every one of
// them asks about unsaved work FIRST. There used to be two entrances: File >
// New Project prompted and then raised the Dashboard's signal, while the
// Dashboard's own button was wired straight to the dialog. So the button -
// reachable with a project open, by going Back from the Script Editor -
// replaced the open project with no prompt at all, and so did the dialog's
// Open Project on that route. One entrance means the prompt has one answer
// that covers whatever the dialog then does, and it is asked exactly once.
void MainWindow::requestNewProject()
{
    waitForSave(); // (saving step 2) "Finishing the save...": never under a running save
    if (!confirmDiscardChanges(QStringLiteral("starting a new project")))
        return;
    runNewProjectDialog();
}

// The New Project window (Figma 350:24) and what follows from it. Create
// writes <Location>/<Name>/<Name>.sankotv IMMEDIATELY and lands in recents.
// The window only creates: opening an existing project is the start
// window's business now (its recents and its Open Project button), so there
// is no second way to open one hiding inside a dialog about making one.
void MainWindow::runNewProjectDialog()
{
    NewProjectDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted
        || dialog.mode() != NewProjectDialog::Mode::Created)
        return;
    onNewProject();
    m_projectName = dialog.projectName();
    m_currentProjectPath = dialog.projectFilePath();
    m_projectFps = dialog.fps();
    m_canvasWidth = dialog.canvasWidth();   // APPLIED: the project's
    m_canvasHeight = dialog.canvasHeight(); // real canvas resolution (the stage)
    m_stageMargin = dialog.stageMargin();   // Phase 2A: px each side; none
    m_storyboard->setProjectCanvasSize(QSize(m_canvasWidth, m_canvasHeight));
    pushStageMargin();
    m_animatic->setFps(m_projectFps);
    // The project has a file from this moment (Create wrote it), so audio
    // imported before its first save has a folder to be copied into.
    m_animatic->setProjectFile(m_currentProjectPath);
    updateSaveActions();
    updateTitle();
    // Open from this moment: its lock, and its recovery copies (2026-11-04).
    ProjectRecovery::writeLock(m_currentProjectPath, m_sessionId, buildStamp());
    armRecoveryTimer();
    m_stack->setCurrentWidget(m_scriptEditor);
}

void MainWindow::onCloseProject()
{
    waitForSave(); // (saving step 2) "Finishing the save..."
    if (!confirmDiscardChanges(QStringLiteral("closing the project")))
        return;
    resetProjectState(ClipboardPolicy::Clear);
    if (m_stack && m_dashboard)
        m_stack->setCurrentWidget(m_dashboard);
}

bool MainWindow::onDashboardForTest() const
{
    return m_stack && m_dashboard && m_stack->currentWidget() == m_dashboard;
}

// Save, reporting whether it ACTUALLY HAPPENED. onSaveProject returns void:
// a Save As that the artist cancels, or a write that fails, is
// indistinguishable from success to its caller. That is exactly the hole
// this closes, because the prompt's whole purpose is to not lose work.
bool MainWindow::saveForPrompt()
{
    if (m_currentProjectPath.isEmpty()) {
        // (Saving step 3) Save As here SAVES AND WAITS: the question needs the answer.
        if (m_scenes.isEmpty())
            return false;
        waitForSave();
        const QString path = askSaveAsPath(); // modal; may be cancelled, leaving no path
        if (path.isEmpty())
            return false;
        return startSaveAs(path, true) && !m_currentProjectPath.isEmpty() && !isDirty();
    }
    return saveToPath(m_currentProjectPath) && !isDirty();
}

bool MainWindow::mayDiscardAfterAnswer(DiscardAnswer answer)
{
    switch (answer) {
    case DiscardAnswer::Save:
        // NOT an unconditional yes. If the save did not happen, the
        // transition must not proceed: otherwise the prompt that exists to
        // prevent data loss becomes the thing that causes it.
        return saveForPrompt();
    case DiscardAnswer::Discard:
        return true;
    case DiscardAnswer::Cancel:
        return false;
    }
    return false;
}

bool MainWindow::confirmDiscardChanges(const QString &actionDescription)
{
    if (!shouldPromptToSave())
        return true; // nothing to lose
    if (m_discardPromptForTest) {
        // The gate cannot click a modal. It supplies the ANSWER; whether
        // the question was asked at all, and what the answer then does, are
        // still this function's and mayDiscardAfterAnswer's to decide.
        ++m_discardPromptCount;
        return mayDiscardAfterAnswer(m_discardPromptForTest());
    }
    QMessageBox box(this);
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(QStringLiteral("Unsaved Changes"));
    box.setText(QStringLiteral("Save changes to “%1” before %2?")
                    .arg(m_projectName, actionDescription));
    box.setInformativeText(
        QStringLiteral("Your changes will be lost if you don't save them."));
    box.setStandardButtons(QMessageBox::Save | QMessageBox::Discard
                           | QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Save);
    switch (box.exec()) {
    case QMessageBox::Save:
        return mayDiscardAfterAnswer(DiscardAnswer::Save);
    case QMessageBox::Discard:
        return mayDiscardAfterAnswer(DiscardAnswer::Discard);
    default:
        return mayDiscardAfterAnswer(DiscardAnswer::Cancel);
    }
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    // (Saving step 2) A running save is let end first, behind "Finishing the save...";
    // closing then still asks about what was changed since.
    waitForSave();
    if (!confirmDiscardChanges(QStringLiteral("exiting"))) {
        event->ignore(); // Cancel must actually cancel, X included
        return;
    }
    event->accept();
    // A clean exit: the lock goes (2026-11-04). The recovery copy of an
    // unsaved document the artist chose to discard goes with it - there is
    // nothing left to recover from it.
    if (m_recoveryTimer)
        m_recoveryTimer->stop();
    finishRecoveryCopy(true);
    ProjectRecovery::removeLock(m_currentProjectPath);
}

// Where the Open Project picker starts. It used to start in the home
// folder, two levels above where projects live (New Project puts each in
// its own folder under Documents/SankoTV), which mattered less while the
// recents list sat one click away in the same dialog. Now: beside the most
// recent project that still exists; failing that, the folder New Project
// saves into, if it has been made; failing that, Documents; then home.
// Nothing here CREATES a folder - looking for a project must not leave an
// empty directory behind.
QString MainWindow::openDialogStartDir() const
{
    for (const RecentProjects::Entry &entry : RecentProjects::entries())
        if (QFileInfo::exists(entry.path))
            return QFileInfo(entry.path).absolutePath();
    const QString documents =
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (!documents.isEmpty()) {
        if (QDir(documents + QStringLiteral("/SankoTV")).exists())
            return documents + QStringLiteral("/SankoTV");
        if (QDir(documents).exists())
            return documents;
    }
    return QDir::homePath();
}

void MainWindow::onOpenProject()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("Open Project"), openDialogStartDir(),
        QStringLiteral("SankoTV Project (*.sankotv)"));
    if (path.isEmpty())
        return;
    openProject(path);
}

// THE open path. File > Open reaches it after its file dialog, Open Recent
// reaches it directly — so the unsaved-changes prompt, the teardown and the
// load exist once rather than once per entry point.
void MainWindow::openProject(const QString &path)
{
    waitForSave(); // (saving step 2) "Finishing the save..."
    if (!confirmDiscardChanges(QStringLiteral("opening another project")))
        return;
    if (!QFileInfo::exists(path)) {
        // A recent entry whose file has been moved or deleted: say so and
        // forget it, rather than failing to load something invisible.
        RecentProjects::remove(path);
        rebuildRecentMenuLater();
        if (m_dashboard)
            m_dashboard->reloadRecents(); // it may be the page on screen
        QMessageBox::warning(
            this, QStringLiteral("Open Project"),
            QStringLiteral("This project could not be found:\n\n%1\n\nIt has "
                           "been removed from the recent list.")
                .arg(path));
        return;
    }
    // A CRASH LEFT A COPY (2026-11-04): the session lock is still there and
    // the recovery copy is newer than the file. Offer it; never open
    // either silently.
    const ProjectRecovery::Pending pending = ProjectRecovery::pendingFor(path);
    if (pending.crashed) {
        switch (askRecovery(path, pending)) {
        case RecoveryAnswer::OpenCopy:
            openRecoveryCopy(path, pending.copyPath);
            rebuildRecentMenuLater();
            return;
        case RecoveryAnswer::OpenSaved:
            break; // the file, below; the copy stays until a clean Save
        case RecoveryAnswer::ShowFolder:
            if (m_openFolderForTest)
                m_openFolderForTest(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
            else
                QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
            return;
        case RecoveryAnswer::Cancel:
            return;
        }
    }
    loadFromPath(path);
    rebuildRecentMenuLater(); // the just-opened project moves to the top
}

// The recent menu is rebuilt AFTER the event that asked for it (2026-10-31).
// openProject runs inside a click on one of that menu's own items (File >
// Open Recent): rebuilding at once deleted the item being clicked, and Qt
// then relayed the click to the File menu with a pointer to it - the Dev
// Recorder read that freed memory (the 2A hand test's crash), and anything
// else listening would have too, in a customer's build as much as ours.
void MainWindow::rebuildRecentMenuLater()
{
    QTimer::singleShot(0, this, &MainWindow::rebuildRecentMenu);
}

// Rebuilt from the shared recents store. Every entry routes through
// openProject(), so nothing about loading is duplicated here.
void MainWindow::rebuildRecentMenu()
{
    if (!m_recentMenu)
        return;
    m_recentMenu->clear();
    const QVector<RecentProjects::Entry> recents = RecentProjects::entries();
    if (recents.isEmpty()) {
        QAction *empty =
            m_recentMenu->addAction(QStringLiteral("No Recent Projects"));
        empty->setEnabled(false);
        return;
    }
    for (const RecentProjects::Entry &entry : recents) {
        const QString name = QFileInfo(entry.path).completeBaseName();
        QAction *action = m_recentMenu->addAction(name);
        action->setToolTip(entry.path);
        const QString path = entry.path;
        connect(action, &QAction::triggered, this,
                [this, path] { openProject(path); });
    }
}

void MainWindow::onSaveProject()
{
    if (m_scenes.isEmpty())
        return;
    if (m_currentProjectPath.isEmpty()) {
        onSaveProjectAs();
        return;
    }
    // THE SAVE IN THE BACKGROUND (saving step 2, 2026-11-23): Ctrl+S takes the snapshot
    // and returns; the worker writes; finishSaveRun reads the result. ONE SAVE AT A TIME:
    // a Ctrl+S during a save is remembered and runs once, after it.
    if (m_saveRun) {
        m_saveAgain = true;
        return;
    }
    // (The checks' control and red run: the writer of before this step did all of a save
    // before Ctrl+S returned, and said a failure at once.)
    if (beginSave(m_currentProjectPath) && m_saveRun && m_saveRun->onUiThread)
        finishSaveNow();
}

bool MainWindow::startSaveForTest()
{
    onSaveProject();
    return m_saveRun != nullptr;
}

bool MainWindow::waitForSaveForTest(int maxMs)
{
    QElapsedTimer clock;
    clock.start();
    while (m_saveRun && clock.elapsed() < maxMs)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
    return !m_saveRun;
}

void MainWindow::setSaveHoldForTest(bool hold)
{
    m_saveHoldForTest = hold;
    if (!hold && m_saveRun)
        m_saveRun->hold.store(false);
}

void MainWindow::onSaveProjectAs()
{
    if (m_scenes.isEmpty())
        return;
    // (Saving step 2) Save As waits for a running save, behind "Finishing the save...",
    // and never cancels it.
    waitForSave();
    const QString path = askSaveAsPath();
    if (path.isEmpty())
        return;
    // SAVE AS IN THE BACKGROUND (saving step 3, 2026-11-24): the same snapshot as Ctrl+S's -
    // its audio copy, with its progress window, among it - and the worker writes the new
    // project; the window goes back to the artist at once. (The checks' red run: as it was,
    // saved and waited for.)
    startSaveAs(path, m_saveAsWaitsForTest);
}

// SAVE AS: the project takes the new file's name for the save - the name is written into it -
// and keeps it only if the save completes (finishSaveRun puts the old one back otherwise).
// `wait`: saved and waited for, the result returned (the unsaved-changes prompt's Save).
bool MainWindow::startSaveAs(const QString &path, bool wait)
{
    if (m_saveRun)
        finishSaveNow();
    const QString previousName = m_projectName;
    m_projectName = QFileInfo(path).completeBaseName();
    if (!beginSave(path, true, previousName)) {
        m_projectName = previousName; // a Save As that failed at once, or was cancelled
        return false;
    }
    if (wait || (m_saveRun && m_saveRun->onUiThread))
        return finishSaveNow();
    return true;
}

// The Save As file dialog (or the checks' picker), and the recovered work's question: the
// path to save as, or empty for none.
QString MainWindow::askSaveAsPath()
{
    // A recovered document's Save As defaults to the project it came from
    // (2026-11-04). For it the file dialog's own "already exists" question is
    // turned off: SankoTV asks below instead, once, after the final name is
    // known (see confirmReplaceForRecovered).
    const bool recovered = !m_recoveredFrom.isEmpty();
    const QString start = !m_currentProjectPath.isEmpty() ? m_currentProjectPath
        : recovered                                       ? m_recoveredFrom
        : QDir::homePath() + QStringLiteral("/") + m_projectName + QStringLiteral(".sankotv");

    QString path = m_saveAsPathForTest
        ? m_saveAsPathForTest()
        : QFileDialog::getSaveFileName(this, QStringLiteral("Save Project As"), start,
                                       QStringLiteral("SankoTV Project (*.sankotv)"), nullptr,
                                       recovered ? QFileDialog::DontConfirmOverwrite
                                                 : QFileDialog::Options());
    if (path.isEmpty())
        return QString();
    if (!path.endsWith(QStringLiteral(".sankotv"), Qt::CaseInsensitive))
        path += QStringLiteral(".sankotv");
    // THE RECOVERED WORK REPLACES NOTHING UNASKED (2026-11-05, the approved
    // proposal's "plain confirmation that it replaces the saved version").
    // Asked here, on the name the save will really use: the file dialog's
    // question checks the name as typed, before ".sankotv" is added, and the
    // gate's Save As seam never shows that dialog at all.
    if (recovered && QFileInfo::exists(path) && !confirmReplaceForRecovered(path))
        return QString();

    // There used to be a guard here warning that saving into a folder which
    // already held a project would make the two share their artwork files.
    // It was true when written and is not any more: projectToJson gives
    // every project its own "<basename>_assets/" folder, so two projects in
    // one directory cannot reach each other's images at all. The warning was
    // a stand-in for the fix; the fix landed, so the warning went with it.
    // Keeping a softened version would have put a modal in front of a common
    // operation to report a filing preference — and worse, would discourage
    // the first save of a legacy project sharing a folder, which is now the
    // very thing that RESCUES it out of the shared pool.
    // The name has to be set BEFORE the save, because it is what gets
    // written — but a Save As that FAILS must not leave the open project
    // renamed after the file it did not manage to create (startSaveAs, and
    // finishSaveRun for a Save As that fails in the background).
    return path;
}

// --- A write Windows blocked (Controlled Folder Access, 2026-10-31) --------
// Every save, export and recording failure comes through here. When Windows
// denied the write in a protected folder the artist is told so in plain
// words, with the way to allow SankoTV and an offer to write elsewhere;
// any other failure keeps the message it always had.
bool MainWindow::sayWriteFailed(const QString &title, const QString &lead, const QString &target,
                                const QString &doing, const QString &generic,
                                const QString &elsewhereLabel, bool criticalIcon)
{
    const QString blocked = ProtectedFolders::blockedMessage(target, doing);
    if (blocked.isEmpty()) {
        m_lastWriteFailure = generic;
        if (m_blockedPromptForTest)
            m_blockedPromptForTest(title, generic);
        else if (criticalIcon)
            QMessageBox::critical(this, title, generic);
        else
            QMessageBox::warning(this, title, generic);
        return false;
    }
    const QString text = lead.isEmpty() ? blocked : lead + QStringLiteral("\n\n") + blocked;
    m_lastWriteFailure = text;
    if (m_blockedPromptForTest)
        return m_blockedPromptForTest(title, text);
    QMessageBox box(QMessageBox::Warning, title, text, QMessageBox::NoButton, this);
    QPushButton *elsewhere =
        elsewhereLabel.isEmpty() ? nullptr : box.addButton(elsewhereLabel, QMessageBox::AcceptRole);
    box.addButton(QMessageBox::Cancel);
    if (elsewhere)
        box.setDefaultButton(elsewhere);
    box.exec();
    return elsewhere && box.clickedButton() == elsewhere;
}

// A save that failed. Blocked by Windows: "Save As..." is offered and, taken,
// opens right after this save has finished failing (the work stays open and
// unsaved either way).
void MainWindow::saySaveFailed(const QString &target, const QString &generic)
{
    if (sayWriteFailed(QStringLiteral("Save Project"),
                       QStringLiteral("This project was NOT saved. Your work is still "
                                      "open and still unsaved."),
                       target, QStringLiteral("saving"),
                       generic, QStringLiteral("Save As..."), false))
        QTimer::singleShot(0, this, &MainWindow::onSaveProjectAs);
}

// --- Save / Load ----------------------------------------------------------

// SAVE AND WAIT (saving step 2, 2026-11-23): the same save as Ctrl+S's - its snapshot
// here, its writing on the worker - with the caller standing still until it has ended and
// been read. Save As, the unsaved-changes prompt's Save and the checks come this way; a
// save already in flight is let end first.
bool MainWindow::saveToPath(const QString &path)
{
    if (m_saveRun)
        finishSaveNow();
    if (!beginSave(path))
        return false;
    return finishSaveNow();
}

bool MainWindow::finishSaveNow()
{
    if (!m_saveRun)
        return false;
    m_saveRun->hold.store(false);
    if (!m_saveRun->onUiThread)
        m_saveRun->future.waitForFinished();
    return finishSaveRun(m_saveRun->serial, true);
}

// "FINISHING THE SAVE..." (Figma S-1): shown while a save is in flight and something
// asks for what must not meet it. The box goes when finishSaveRun has read the save;
// what was asked for then goes on. Nothing here cancels the save.
void MainWindow::waitForSave()
{
    if (!m_saveRun)
        return;
    FinishingSaveBox box(this);
    m_finishingBox = &box;
    box.exec(); // finishSaveRun ends it
    m_finishingBox = nullptr;
}

// The message of a save that failed in the background, once no stroke is in flight: a
// box never opens under the pen.
void MainWindow::tellSaveFailure()
{
    if (!m_saveFailureWaiting) {
        if (m_saveFailureRetry)
            m_saveFailureRetry->stop();
        return;
    }
    if (actionInProgress())
        return; // looked for again by the timer
    m_saveFailureWaiting = false;
    if (m_saveFailureRetry)
        m_saveFailureRetry->stop();
    const QString target = m_saveFailureTarget, text = m_saveFailureText;
    saySaveFailed(target, text);
}

// THE DEV RECORDER NOTES EACH SAVE (saving step 3, 2026-11-24; the user's word: "when it started
// and ended, and whether it succeeded"). A recording's events carry their own time.
void MainWindow::noteSave(const char *type, const QVariantMap &data)
{
#ifdef SANKOTV_DEV_RECORDER
    if (m_saveNotesOffForTest)
        return;
    if (auto *rec = devrec::Recorder::instance(); rec && rec->isRecording())
        rec->logEvent(QString::fromLatin1(type), data);
#else
    Q_UNUSED(type);
    Q_UNUSED(data);
#endif
}

bool MainWindow::beginSave(const QString &path, bool saveAs, const QString &previousName)
{
    m_storyboard->commitQuickShape(); // temporary vectors are not serialized
    m_storyboard->ensureBrushPixelsForSave();
    auto run = std::make_unique<SaveRun>();
    run->clock.start();
    run->path = path;
    run->saveAs = saveAs;
    run->previousName = previousName;
    run->serial = ++m_saveSerial; // from here: the two notes of this save are paired by it
    const QString kind = saveAs ? QStringLiteral("Save As") : QStringLiteral("Save");
    noteSave("saveStarted", {{QStringLiteral("serial"), run->serial}, {QStringLiteral("kind"), kind}});
    // A save that ended before it was in flight: noted so, with why.
    auto endedAtOnce = [this, &run, &kind](const QString &outcome) {
        noteSave("saveEnded", {{QStringLiteral("serial"), run->serial},
                               {QStringLiteral("kind"), kind},
                               {QStringLiteral("ok"), false},
                               {QStringLiteral("outcome"), outcome},
                               {QStringLiteral("ms"), qint64(run->clock.elapsed())}});
    };
    run->editSerial = m_editSerial; // what is changed after this is not in the save
    run->onUiThread = m_saveOnUiThreadForTest;
    run->options.keepPrevious = keepPreviousVersion();
    m_lastSaveChangedSince = false;
    m_lastSaveTries = 0;
    m_lastSaveHeld = false;
    // A failure still waiting to be told is of an older save: this one tells its own.
    m_saveFailureWaiting = false;
    if (m_saveFailureRetry)
        m_saveFailureRetry->stop();

    // THE PROJECT FILE FIRST (the safe save, 2026-11-23). It is the one file a save still
    // replaces - every picture that changed goes into a new file. A project file that may
    // not be replaced - read-only, or refused to SankoTV as Norton 360 refused it every
    // overwrite in Documents on 2026-11-08 while it let new files be made - stops the save
    // here, before a picture is written beside a project file that could never name it.
    {
        m_lastSaveRemoved.clear(); // what this save does, not the one before it
        m_lastSavePreviousKept = false;
        QString systemSays;
        if (ProjectIO::projectFileRefused(path, &systemSays)) {
            m_lastSaveWritten.clear();
            m_lastSaveSkipped = 0;
            m_lastSaveRenamed.clear();
            m_lastSaveSteps = 0;
            m_lastSaveUiSteps = 0;
            m_saveNote = SaveNote::Failed; // "NOT saved", in both places
            updateSavedIndicator();
            updateWorkspaceStatus();
            endedAtOnce(QStringLiteral("not saved: the project file may not be replaced"));
            saySaveFailed(path, QStringLiteral("This project was NOT saved.\n\n"
                                               "Could not write to:\n%1\n\n(%2)\n\n"
                                               "Your work is still open and "
                                               "still unsaved.").arg(path, systemSays));
            return false;
        }
    }

    // The serialization core lives in ProjectIO (extracted with the
    // resolution epic so the seam can drive it without this window); this
    // shell owns the page prep above, the dialogs, and the recents.
    ProjectIO::SaveData data;
    data.projectName = m_projectName;
    data.fps = m_projectFps;
    data.canvasSize = QSize(m_canvasWidth, m_canvasHeight);
    data.stageMargin = m_stageMargin;
    data.scenes = m_scenes;
    data.consistency = m_consistencyEntries;
    data.audioPath = m_animatic->audioPath(); // where the track's file is
    data.audioLinked = m_animatic->audioLinked();
    // 3D layers' models that are not in this project's folder yet (round 3B), each with the files
    // it is read from: the save copies them in first, as it does the audio.
    data.modelSets = m_storyboard->modelSetsForSave(path);
    data.tracks = m_animatic->tracks(); // lock / visibility / mute (Part B)
    data.perspective = m_storyboard->perspectiveToJson();
    data.symmetry = m_storyboard->symmetryToJson(); // the switch and the axis (batch H)
    // Only the images whose files do not already hold them are written (the 25-second
    // save, 2026-10-27).
    data.ledger = m_imageLedger.get();
    // THE SNAPSHOT (saving step 2, 2026-11-23): with a plan that is a Save's, this call
    // composites nothing, encodes nothing and writes no image - it decides the names,
    // writes down the project file's text and takes every image that changed as a shared
    // copy. The worker does the rest (runSaveWork). The checks' control leaves the plan
    // out: the writer of before this step, every step where the caller stands.
    if (!run->onUiThread) {
        data.plan = &run->plan;
        data.planIsSave = true;
    }
    // The project's own AUDIO TRACK is still part of this call: a save whose
    // assets folder does not hold it yet (Save As) copies it in first, with
    // a progress window if that takes long enough to notice. The window
    // lives only for this call - it must not be alive under the warnings
    // below.
    run->written = [&] {
        MediaCopyProgress progress(
            this, QStringLiteral("Copying the audio file into the project..."));
        return ProjectIO::projectToJson(data, path, progress.callback());
    }();
    const ProjectIO::WriteResult &written = run->written;
    if (!written.ok) {
        // Failed before anything was in flight: the images folder that could not be
        // made, the audio copy - or, in the control, an image written where the caller
        // stands.
        m_lastSaveWritten = written.writtenFiles;
        m_lastSaveSkipped = written.imagesSkipped;
        m_lastSaveRenamed = written.renamedFiles;
        m_lastSaveEncodeThreads = written.encodeThreads;
        m_lastSaveSteps = int(written.composeThreadIds.size() + written.encodeThreadIds.size());
        m_lastSaveUiSteps = 0;
        for (Qt::HANDLE t : written.composeThreadIds)
            m_lastSaveUiSteps += t == m_uiThread ? 1 : 0;
        for (Qt::HANDLE t : written.encodeThreadIds)
            m_lastSaveUiSteps += t == m_uiThread ? 1 : 0;
        if (written.cancelled) {
            endedAtOnce(QStringLiteral("cancelled"));
            return false; // the artist pressed Cancel: nothing to tell them
        }
        if (written.stopped) {
            endedAtOnce(QStringLiteral("stopped by a check"));
            return false; // a check stopped the writer at one of its steps: nobody to tell
        }
        m_saveNote = SaveNote::Failed;
        updateSavedIndicator();
        updateWorkspaceStatus();
        endedAtOnce(QStringLiteral("not saved"));
        saySaveFailed(written.failedFile.isEmpty() ? path : written.failedFile,
                      QStringLiteral("This project was NOT saved.\n\n%1\n\n%2\n\n"
                                     "Your work is still open and still unsaved. The "
                                     "previous version of the project file has not "
                                     "been changed. Try saving again, or use Save As "
                                     "to write it somewhere else.")
                          .arg(written.failedFile, written.reason));
        return false; // no token is made: the dirty flag stays set
    }

    // IN FLIGHT FROM HERE. The worker gets the plan and the text; this thread goes back
    // to the artist. "Saving..." shows in both places until finishSaveRun.
    run->root = written.root;
    run->hold.store(m_saveHoldForTest);
    // A recovery copy in flight is of work this save is about to make the saved file:
    // it is told to stop (not waited for here), so the save's end does not wait for it.
    if (m_recoveryRun) {
        m_recoveryRun->cancel.store(true);
        run->cancelledRecovery = true;
    }
    SaveRun *r = run.get();
    m_saveRun = std::move(run);
    updateSavedIndicator();
    updateWorkspaceStatus();
    const quint64 serial = r->serial;
    r->uiMs = r->clock.elapsed();
    if (r->onUiThread) {
        runSaveWork(r); // the control: where the caller stands, as before this step
        return true;
    }
    r->future = QtConcurrent::run(m_savePool, [this, r, serial] {
        runSaveWork(r);
        // Back on the UI thread; dropped if the save was waited for and read already
        // (finishSaveNow), or if the window is gone (it waits for this worker first).
        QMetaObject::invokeMethod(
            this, [this, serial] { finishSaveRun(serial, false); }, Qt::QueuedConnection);
    });
    return true;
}

// THE SAVE'S RESULT, on the UI thread (saving step 2, 2026-11-23). The ledger learns what
// landed; the steps are counted by thread; and the project is marked saved - when
// nothing was changed after the snapshot - or stays unsaved: because something was, or
// because the save failed, with the message a failed save always gave.
bool MainWindow::finishSaveRun(quint64 serial, bool tellNow)
{
    if (!m_saveRun || m_saveRun->serial != serial)
        return false; // already read (waited for), or another save's report
    std::unique_ptr<SaveRun> run = std::move(m_saveRun);
    if (!run->onUiThread)
        run->future.waitForFinished(); // the report is posted as its last act
    const QString path = run->path;
    const ProjectIO::WriteResult &written = run->written;
    // What landed is in its file, whatever became of the save: the next one need not
    // write it again. (The control's writer told the ledger itself.)
    for (const ProjectIO::ImageJob &job : run->plan.jobs) {
        if (job.ok)
            m_imageLedger->record(job.file, job.content, job.origin);
        else if (job.tried)
            m_imageLedger->forget(job.file); // may be half-written now
    }
    // (What the snapshot's call wrote itself - the control's writer, and the writer of
    // before 2026-11-23 - and what the plan wrote: one of the two is empty.)
    m_lastSaveWritten = written.writtenFiles + run->images.writtenFiles;
    m_lastSaveSkipped = written.imagesSkipped;
    m_lastSaveRenamed = written.renamedFiles;
    m_lastSaveEncodeThreads = written.encodeThreads + run->images.encodeThreads;
    m_lastSaveUiMs = run->uiMs;
    // WHERE THE SAVE'S WORK RAN, counted as the recovery copy's is: each full layer
    // reduced to its drawn part, each flatten composited, each image encoded and
    // written, and the project file. None of them on the UI thread - but in the control.
    {
        QVector<Qt::HANDLE> ran = run->images.foldThreadIds + run->images.composeThreadIds
            + run->images.encodeThreadIds + written.composeThreadIds + written.encodeThreadIds;
        if (run->switchThread)
            ran.append(run->switchThread);
        m_lastSaveSteps = int(ran.size());
        m_lastSaveUiSteps = 0;
        for (Qt::HANDLE t : ran)
            m_lastSaveUiSteps += t == m_uiThread ? 1 : 0;
    }
    m_lastSaveTries = run->switched.tries;
    m_lastSaveHeld = run->switched.held;
    const bool changedSince = m_editSerial != run->editSerial;
    m_lastSaveChangedSince = changedSince;

    // A recovery copy this save stopped: read now (it was told to stop at the snapshot).
    if (run->cancelledRecovery)
        finishRecoveryCopy(true);

    // The failure, if there is one: its target and its words, as they always were.
    bool stopped = false;
    QString failTarget, failText;
    if (!run->onUiThread && !run->images.ok) {
        stopped = run->images.stopped; // a check stopped the writer: nobody to tell
        failTarget = run->images.failedFile.isEmpty() ? path : run->images.failedFile;
        failText = QStringLiteral("This project was NOT saved.\n\n%1\n\n%2\n\n"
                                  "Your work is still open and still unsaved. The "
                                  "previous version of the project file has not "
                                  "been changed. Try saving again, or use Save As "
                                  "to write it somewhere else.")
                       .arg(run->images.failedFile, run->images.reason);
    }

    // STEP 2 — THE PROJECT FILE IS THE ONE SWITCH (the safe save, 2026-11-23; ProjectIO.h).
    // Every image of this save is on disk by now under a name nothing else had, whole and
    // pushed through to the disk; no file of the saved project has been touched. The new
    // project file is written beside the old one, pushed through, and put in its place in
    // one step: before that step the disk holds the whole old save, after it the whole new
    // one. What it replaced is then kept as the previous saved version (Preferences >
    // Saving; File > Restore Previous Saved Version...) - replaced only now, after the save
    // has completed - and only after that are the pictures nothing names any more removed.
    // (It was QSaveFile here: the same temp file and one-step replace for the project file,
    // but the images before it were written over their own files.)
    // (Saving step 2: the worker made the switch, runSaveWork; its result is read here.)
    const ProjectIO::SwitchResult &switched = run->switched;
    if (failText.isEmpty() && !stopped && !switched.ok) {
        stopped = switched.stopped; // a check stopped the writer: nobody to tell
        failTarget = path;
        if (switched.failure == ProjectIO::SwitchFailure::CannotOpen) {
            failText = QStringLiteral("This project was NOT saved.\n\n"
                                      "Could not write to:\n%1\n\n"
                                      "Your work is still open and "
                                      "still unsaved.").arg(path);
        } else if (switched.failure == ProjectIO::SwitchFailure::ShortWrite) {
            // A SHORT WRITE IS A FAILED WRITE: the new file is dropped, the old one is
            // where it was.
            failText = QStringLiteral("This project was NOT saved.\n\n"
                                      "Only part of the project file "
                                      "could be written to:\n%1\n\n"
                                      "The disk may be full. The "
                                      "previous version has not been "
                                      "changed.").arg(path);
        } else if (switched.held) {
            // THE SHORT RETRY (saving step 2): Windows refused the project file's name as
            // it refuses a file another program holds, and still did after about 2 seconds
            // of trying again. (It says the same of a lasting refusal: hence "may be".)
            failText = QStringLiteral("This project was NOT saved.\n\n"
                                      "The project file could not be "
                                      "completed at:\n%1\n\n%2\n\n"
                                      "The file may be in use by another program (an "
                                      "antivirus or a sync program such as OneDrive). "
                                      "SankoTV tried again for about 2 seconds. Your "
                                      "work is still open and still unsaved.")
                           .arg(path, switched.systemSays);
        } else {
            failText = QStringLiteral("This project was NOT saved.\n\n"
                                      "The project file could not be "
                                      "completed at:\n%1\n\n%2")
                           .arg(path, switched.systemSays);
        }
    }
    // The save's end, as the Dev Recorder notes it (saving step 3).
    auto noteEnd = [&](bool ok, const QString &outcome) {
        noteSave("saveEnded", {{QStringLiteral("serial"), run->serial},
                               {QStringLiteral("kind"), run->saveAs ? QStringLiteral("Save As") : QStringLiteral("Save")},
                               {QStringLiteral("ok"), ok},
                               {QStringLiteral("outcome"), outcome},
                               {QStringLiteral("ms"), qint64(run->clock.elapsed())},
                               {QStringLiteral("uiMs"), run->uiMs},
                               {QStringLiteral("images"), int(m_lastSaveWritten.size())},
                               {QStringLiteral("tries"), run->switched.tries}});
    };
    if (stopped || !failText.isEmpty()) {
        // NOT SAVED. The dirty flag stays set; no token is made.
        // (Saving step 3) A Save As that failed: the project keeps the name it had.
        if (run->saveAs && m_projectName == QFileInfo(path).completeBaseName())
            m_projectName = run->previousName;
        noteEnd(false, stopped ? QStringLiteral("stopped by a check") : QStringLiteral("not saved"));
        m_saveNote = stopped ? SaveNote::None : SaveNote::Failed;
        m_saveAgain = false; // a Ctrl+S remembered during it is not run on top of a failure
        updateSavedIndicator();
        updateWorkspaceStatus();
        updateSaveActions();
        // The recovery copy this save stopped has a turn again now, the work being unsaved.
        if (run->cancelledRecovery)
            onRecoveryTick();
        if (m_finishingBox)
            m_finishingBox->done(0); // what waited for the save goes on
        if (!stopped) {
            if (tellNow || !actionInProgress()) {
                saySaveFailed(failTarget, failText);
            } else {
                // Never under the pen: told when the stroke has ended (tellSaveFailure).
                m_saveFailureWaiting = true;
                m_saveFailureTarget = failTarget;
                m_saveFailureText = failText;
                if (m_saveFailureRetry)
                    m_saveFailureRetry->start();
            }
        }
        return false;
    }
    // A picture the save removed is in no file any more.
    for (const QString &gone : switched.removedFiles)
        m_imageLedger->forget(gone);
    m_lastSaveRemoved = switched.removedFiles;
    m_lastSavePreviousKept = switched.previousKept;

    // Reached only when every image and the project file are on disk. This is
    // the one place a SaveCompleted can be made. What was changed after the
    // snapshot is not in the save: the project is then still unsaved.
    m_saveNote = changedSince ? SaveNote::None : SaveNote::Saved;
    m_lastSavedAt = QDateTime::currentDateTime();
    markSavedTo(path, SaveCompleted{}, changedSince);
    noteEnd(true, changedSince ? QStringLiteral("saved; changed since") : QStringLiteral("saved"));
    // The project's own audio track is now the copy in THIS project's
    // folder. After an ordinary save that is where it already was and
    // nothing happens; after a Save As it is the new project's copy, and
    // the old project's is left to the old project. Not an edit.
    if (m_animatic && !written.audioFile.isEmpty())
        m_animatic->relocateAudio(written.audioFile);
    // The same for a 3D layer's model (round 3B): one the save copied into this project's folder
    // - imported before the project had a file, or a Save As - is the copy its layers name from
    // now on. Not an edit.
    if (m_storyboard && !written.modelFiles.isEmpty())
        m_storyboard->modelsMovedBySave(written.modelFiles);
    const bool waitedFor = tellNow || m_finishingBox;
    if (m_finishingBox)
        m_finishingBox->done(0); // what waited for the save goes on
    // A CTRL+S DURING THE SAVE WAS REMEMBERED: it runs once, now - when there is
    // something for it to save, and nothing is waiting that takes the project over.
    if (m_saveAgain) {
        m_saveAgain = false;
        if (changedSince && !waitedFor)
            QTimer::singleShot(0, this, &MainWindow::onSaveProject);
    }
    return true;
}

// Adopt what was just written. Unreachable without a SaveCompleted, which
// only the tail of finishSaveRun can construct — see the declaration.
void MainWindow::markSavedTo(const QString &path, SaveCompleted, bool changedSince)
{
    const QString previous = m_currentProjectPath;
    m_currentProjectPath = path;
    if (m_animatic)
        m_animatic->setProjectFile(path);
    RecentProjects::record(path);
    // What is on disk now matches what is in memory - unless something was changed
    // after the save's snapshot (saving step 2): then the project stays unsaved.
    // Round FR: the undo history's place is marked as the saved one (an Undo or Redo
    // back to it makes the project saved again); after a save whose snapshot is not
    // what the window holds, no place in the history matches the file any more.
    if (!changedSince) {
        setClean();
        if (m_undoStack)
            m_undoStack->setClean();
    } else if (m_undoStack) {
        m_undoStack->resetClean();
    }
    // THE SAVED FILE IS THE TRUTH AGAIN (2026-11-04): its recovery copy goes
    // (r5) and its lock marks this session; a Save As leaves the previous
    // file's lock behind it; a document recovered from a crash is an
    // ordinary open project from here.
    if (!previous.isEmpty() && previous.compare(path, Qt::CaseInsensitive) != 0)
        ProjectRecovery::removeLock(previous);
    m_recoveredFrom.clear();
    finishRecoveryCopy(true); // a copy in flight is of work now saved
    ProjectRecovery::discardCopy(path);
    ProjectRecovery::writeLock(path, m_sessionId, buildStamp());
    m_lastRecoveryAt = QDateTime();
    updateWorkspaceStatus(); // "Saved 14:32" - or nothing, when it was drawn on meanwhile
    updateSavedIndicator();
    updateSaveActions();
    updateTitle();
    armRecoveryTimer();
}

bool MainWindow::loadFromPath(const QString &path, bool asRecoveryCopy, const QString &asPreviousOf)
{
    // (Saving step 2) No file is read under a save in flight: it is let end and read
    // first. (Open and Restore have waited behind "Finishing the save..." already.)
    if (m_saveRun)
        finishSaveNow();
    m_storyboard->commitQuickShape(); // resolve before panels are replaced
    // THE PREVIOUS SAVED VERSION (the safe save, 2026-11-23): `path` is then the kept
    // project file of the version before the last save, and `project` the project it is a
    // version of. Its pictures are named from the project's folder, and it is loaded in the
    // project's place: the project's file, name, lock and place in the recents all stay.
    const bool asPrevious = !asPreviousOf.isEmpty();
    const QString project = asPrevious ? asPreviousOf : path;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, QStringLiteral("Open Project"),
                             QStringLiteral("Could not open:\n%1").arg(path));
        return false;
    }
    const QByteArray data = file.readAll();
    file.close();

    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        QMessageBox::warning(this, QStringLiteral("Open Project"),
                             QStringLiteral("Not a valid SankoTV project file."));
        return false;
    }

    const QJsonObject root = doc.object();
    const QString folder = QFileInfo(project).absolutePath();

    // A NEWER FILE (2026-11-06, batch 6a). This build reads up to
    // ProjectIO::kFileVersionNewest (5 since batch F1: a locked scene); a later
    // version may mean its numbers in a way this one would misread (version 2
    // moved the camera keys into frame space), so it is refused, before
    // anything open is left.
    const int fileVersion = root.value(QStringLiteral("version")).toInt(1);
    if (fileVersion > ProjectIO::kFileVersionNewest) {
        QMessageBox::warning(this, QStringLiteral("Open Project"),
                             QStringLiteral("This project was saved by a newer version of SankoTV "
                                            "(file version %1). This version opens files up to "
                                            "version %2.\n\nNothing has been opened.")
                                 .arg(fileVersion)
                                 .arg(ProjectIO::kFileVersionNewest));
        return false;
    }

    // LEAVING THE OPEN PROJECT (2026-11-05): its copy in flight is stopped,
    // and its session lock goes - opening another project is a clean close
    // of this one. (Batch 3 left the lock, so a project left by File > Open
    // with its changes discarded was offered as "closed without saving" next
    // time.) Reopening the same file keeps it; a recovered document has no
    // file, and the crash it came from keeps its lock until it is resolved.
    finishRecoveryCopy(true);
    if (!m_currentProjectPath.isEmpty()
        && m_currentProjectPath.compare(project, Qt::CaseInsensitive) != 0)
        ProjectRecovery::removeLock(m_currentProjectPath);

    freeScenes();

    // The model rebuild + every migration + the pixels-win reconciliation
    // live in ProjectIO (extracted with the resolution epic); this shell
    // owns dialogs, member assignment, and page updates.
    // (`path` is the file whose time the flatten trust test reads: a previous version's
    // kept project file was written after every picture it names.)
    ProjectIO::LoadedProject loaded = ProjectIO::projectFromJson(root, folder, path);
    // The files just read hold exactly these images: the next save skips
    // every one that is still unchanged.
    m_imageLedger->merge(loaded.images);

    m_projectName = loaded.projectName;
    if (m_projectName.isEmpty())
        m_projectName = QFileInfo(project).completeBaseName();
    m_projectFps = loaded.fps;
    m_scenes = loaded.scenes; // ownership transfers to MainWindow
    m_consistencyEntries = loaded.consistency;
    if (m_consistencyBoard)
        m_consistencyBoard->refresh();

    // Scratch audio track. The path is adopted as the project gives it,
    // whether or not the file is there right now: a missing file is shown
    // as missing (and can be located), never dropped - dropping it here is
    // how the next save used to erase the reference. A track the project
    // OWNS arrives resolved against this project's folder (so a moved or
    // copied folder plays); an old project's absolute path arrives as it
    // was stored, LINKED, and stays that way until the artist converts it.
    m_animatic->setProjectFile(project);
    m_animatic->setAudioPath(loaded.audioPath, loaded.audioLinked);
    // The tracks' lock / visibility / mute, silently (a load is not an
    // edit); the Edit menu's audio entries follow the AUDIO lock.
    m_animatic->setTracks(loaded.tracks);
    updateAudioActions();

    m_currentProjectPath = project;
    updateSaveActions();
    updateTitle();

    // PIXELS WIN (reconciled inside ProjectIO): the project opens at the
    // artwork's real size; a lying manifest is reported here — never
    // silently — and corrected by the next save. Artwork is untouched.
    // A MIXED project takes precedence and gets its own message: the plain
    // mismatch text would claim the artwork is one size when only some of
    // it is. Neither case alters a pixel.
    if (loaded.mixedSizes)
        QMessageBox::information(
            this, QStringLiteral("Project Size"),
            ProjectIO::mixedCanvasSizesDialogText(
                loaded.manifestSize, loaded.pixelSize,
                loaded.majorityPanelCount, loaded.offSizePanels));
    else if (loaded.mismatch)
        QMessageBox::information(
            this, QStringLiteral("Project Size"),
            canvasMismatchDialogText(loaded.manifestSize, loaded.pixelSize));
    m_canvasWidth = loaded.pixelSize.width();
    m_canvasHeight = loaded.pixelSize.height();
    // THE STAGE MARGIN (Phase 2A), before the pages adopt the scenes: the
    // strip and the clips are drawn from it. A frame size the artwork cannot
    // have is reported, never silently dropped; the next save writes none.
    m_stageMargin = loaded.stageMargin;
    if (loaded.stageMarginRepaired)
        QMessageBox::information(
            this, QStringLiteral("Stage Margin"),
            QStringLiteral("This project names a shot size that does not fit its "
                           "artwork, so it opens without a stage margin: the whole "
                           "canvas is the shot. No artwork was changed."));
    else if (loaded.panelMarginsRepaired > 0) // batch 6a: a panel's own margin
        QMessageBox::information(
            this, QStringLiteral("Stage Margin"),
            QStringLiteral("%1 panel(s) of this project name a stage margin their artwork "
                           "does not have, so they open with the margin the artwork has. "
                           "No artwork was changed.").arg(loaded.panelMarginsRepaired));
    m_storyboard->setProjectCanvasSize(QSize(m_canvasWidth, m_canvasHeight));
    pushStageMargin();
    m_animatic->setFps(m_projectFps);
    if (!asRecoveryCopy && !asPrevious)
        RecentProjects::record(path);

    // Skip the Script Editor: go straight to the Storyboard.
    m_storyboard->loadScenes(m_scenes);
    m_storyboard->perspectiveFromJson(loaded.perspective);
    m_storyboard->symmetryFromJson(loaded.symmetry); // this project's switch and axis (batch H)
    // THE BAR BEFORE THE PAGE (2026-11-07, seen in the user's hand test). The
    // start window has no menu bar, so the stack is the bar's height taller
    // there. Switched first, the workspace came back that much taller for a
    // moment and then shrank; the dock host gives such growth to the upper
    // dock and takes the shrink from both in proportion, so every reopen moved
    // the Layers dock lower. With the bar's room taken first, the page returns
    // at the height it left with, and the docks never hear of it.
    if (!m_lateChromeForTest) {
        updateChromeFor(m_storyboard);
        if (layout())
            layout()->activate();
    }
    m_stack->setCurrentWidget(m_storyboard);
    // LAST, and it must stay last. Opening a project fires the very signals
    // that mark it dirty — panels are selected, the canvas repaints and
    // publishes, pages rebuild — so a freshly opened project would otherwise
    // be born modified and prompt to save work nobody did. Anything added
    // below this line that touches the model must clear the flag again.
    setClean();
    if (asRecoveryCopy) {
        // THE RECOVERED DOCUMENT (2026-11-04): the copy's contents, UNSAVED,
        // named for the project it came from - "X (recovered)" - with no
        // file of its own: its Save asks where, defaulting to the original.
        // The copy wrote the audio track as a reference to the original's
        // file; inside the original's assets folder it is the original's own.
        m_currentProjectPath.clear();
        m_animatic->setProjectFile(m_recoveredFrom);
        if (m_animatic->audioLinked()
            && ProjectMedia::isInAssets(m_animatic->audioPath(), m_recoveredFrom))
            m_animatic->setAudioPath(m_animatic->audioPath(), false);
        markDirtyOffStack(); // the window differs from the file: no Undo takes that back
        updateSaveActions();
    } else if (asPrevious) {
        // THE PREVIOUS SAVED VERSION, OPEN AND UNSAVED: the project's file on disk is still
        // the version saved last, so what is in the window differs from it until a save.
        m_recoveredFrom.clear();
        ProjectRecovery::writeLock(project, m_sessionId, buildStamp());
        markDirtyOffStack();
        updateSaveActions();
    } else {
        m_recoveredFrom.clear();
        ProjectRecovery::writeLock(path, m_sessionId, buildStamp());
    }
    m_lastRecoveryAt = QDateTime();
    updateWorkspaceStatus();
    updateSavedIndicator();
    updateTitle();
    armRecoveryTimer();
    // A 3D LAYER WHOSE MODEL'S FILE IS NOT WHERE THE PROJECT SAYS (Camera Phase 3, round 3B; Figma
    // C3-1 section 2: "A missing file is asked for when the project opens, as the audio's Locate
    // Audio File... does"): the project opens whole - each such layer shows the picture it had -
    // and says so in amber, with the way to point to the file. A note: nothing in the document
    // changes, so the project stays as clean as it opened.
    m_storyboard->sayMissingModels();
    // ROUND 3D (the user's word, 2026-12-01: "a 3D layer whose saved picture is missing is drawn again
    // from its model instead of opening blank"): the loader named each such layer; the page draws it,
    // and says so. The document then holds a picture its files do not, so - unlike the note above - it
    // is not as clean as it opened: a Save keeps the picture. (The same call gives each 3D layer its
    // keys make larger its sharp picture, which is never saved and changes nothing to save.)
    if (m_storyboard->redrawModelPicturesAtOpen(loaded.modelPicturesMissing)) {
        markDirtyOffStack();
        updateSaveActions();
        updateSavedIndicator();
        updateTitle();
    }
    return true;
}

namespace {
// The local files of a drop that are 3D models by their names' endings.
QStringList droppedModels(const QMimeData *mime)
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
} // namespace

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    // Only on the workspace, with a project's panel to put it on (not the start screen, not while a
    // box is open - a blocked window gets no drop).
    if (m_stack && m_stack->currentWidget() == m_storyboard && m_storyboard->canImportModel()
        && !droppedModels(event->mimeData()).isEmpty())
        event->acceptProposedAction();
    else
        QMainWindow::dragEnterEvent(event);
}

void MainWindow::dropEvent(QDropEvent *event)
{
    const QStringList models = droppedModels(event->mimeData());
    if (!m_stack || m_stack->currentWidget() != m_storyboard || models.isEmpty()) {
        QMainWindow::dropEvent(event);
        return;
    }
    event->acceptProposedAction();
    // Once the drop itself is over: the import may show its copy's progress or a box, and the program
    // the file was dragged from waits for this drop to return.
    QMetaObject::invokeMethod(this, [this, models] { m_storyboard->importDroppedModels(models); }, Qt::QueuedConnection);
}

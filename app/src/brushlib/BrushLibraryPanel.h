#pragma once

#include "FloatingToolWindow.h"

#include "BrushLibraryModel.h"
#include "BrushPreviewRenderer.h"

#include <QPointer>

class QLabel;
class QLineEdit;
class QMenu;
class QScrollArea;
class QVBoxLayout;

namespace brushlib {

class CategoryRow;
class BrushRow;

// The Brush Library panel (Figma 245:23): an UNMANAGED FloatingToolWindow —
// like SizeCtlBar it takes no part in managed snapping/collision for itself
// and is automatically an obstacle for the three managed toolbars; its drag
// and restore clamps derive from the base's marginRect(), so the 4px window
// margin holds for free. Resizable in THIS subclass only (right/bottom/
// corner edge drag, min 360x420) so the managed toolbars cannot regress.
// Geometry and visibility persist under storyboard/brushLibrary/v1/*.
class BrushLibraryPanel : public FloatingToolWindow
{
    Q_OBJECT
public:
    BrushLibraryPanel(BrushLibraryModel *model, QWidget *anchor,
                      QWidget *parent);

    // First show: default height min(824, marginRect().height()). On a
    // window too small for the minimum (e.g. 1280x720), the base clamp keeps
    // the top/left on-canvas and the panel overflows bottom/right — it is
    // never hidden.
    void openAtDefault();

    // --- Tool scope -------------------------------------------------------
    // ONE panel, scoped to the active tool: under the Brush it is the Brush
    // Library (Recent + the brush categories + Imported), under the Eraser
    // it is the Eraser Library (the Eraser category), never both at once.
    // The sidebar rows are toggled by visibility — the m_importedRow
    // pattern, generalised — and when the selected category leaves scope
    // the panel falls back to the scope's default view (Recent / Eraser).
    enum class ToolScope { Brush, Eraser };
    void setToolScope(ToolScope scope);
    ToolScope toolScope() const { return m_scope; }
    // Test seams: the row widgets are file-local, so the gate asserts scope
    // through these — what the sidebar SHOWS and what the list is on.
    QString currentCategoryForTest() const { return m_category; }
    QStringList visibleCategoriesForTest() const;
    QStringList visiblePresetIdsForTest() const; // the LIST, post-filter
    int overrideMarkForTest(const QString &presetId) const; // row's mark
    // The size LABEL the row is showing (the visible width), or -1 while
    // the row is still blank because its ratio has not been measured.
    int rowSizeLabelForTest(const QString &presetId) const;
    void selectCategoryForTest(const QString &category)
    {
        selectCategory(category);
    }
    // How many times the row list was rebuilt (2026-10-24): a second open
    // of an unchanged list must add nothing.
    int rebuildCountForTest() const { return m_rebuildCount; }
    // (2026-11-24) The row a brush is shown in (null: not in the list), so the gate can
    // right-click it as the artist does; and the model behind the panel.
    QWidget *rowForTest(const QString &presetId) const;
    BrushLibraryModel *modelForTest() const { return m_model; }
    // RENAME IN PLACE (2026-11-24; the .cpp): the name field while a name is typed (null
    // otherwise); and, for the checks' red run only, Rename Brush as the box it was.
    QLineEdit *renameFieldForTest() const;
    static void setRenameByDialogForTest(bool on) { s_renameByDialogForTest = on; }
    // ...and the Library's whole picture NOT sent again after its window's flags change (the
    // red run of (rn6) only: the Library as it went from the screen in hand test S3).
    static void setWholePictureOffForTest(bool off) { s_wholePictureOffForTest = off; }

    // --- Brush-button anchoring -------------------------------------------
    // The panel opens attached to the Brush BUTTON: directly below it when
    // the brush toolbar sits in the top half of the canvas, directly above
    // it when it sits in the bottom half, left edge aligned to the button's
    // and shifted inward (never clipped) by the base's margined clamp. The
    // provider returns (brush button global rect, toolbar global rect);
    // invalid rects fall back to the legacy right-centre default. Position
    // no longer persists — it is DERIVED — but the user's panel SIZE does.
    void setAnchorProvider(
        std::function<QPair<QRect, QRect>()> provider);
    void reanchor(); // re-derive the anchored position (toolbar moved, open)

    // Programmatic hide for the draw-to-dismiss behaviour: unlike
    // setVisible(false), this does NOT record "hidden" as the user's intent
    // (D1) — a panel auto-hidden by drawing still restores visible at the
    // next launch.
    void autoHide();

    // Visibility persistence records INTENT, not window state (phase 5
    // defect D1): teardown hides the window, hideEvent ran saveGeometry(),
    // and isVisible() was already false — so quitting always recorded
    // "hidden" and the restore was dead. This override sees exactly the
    // intent paths (tool re-click, View menu, openAtDefault); the manager's
    // effective-visibility machinery calls QWidget::setVisible directly and
    // never lands here.
    void setVisible(bool visible) override;

    // Phase 4 dirty-state affordance: the page reports when the canvas's
    // working brush has been edited away from the named preset (colour is
    // app-global and never counts). The matching row shows a white dot and
    // a "Reset" chip; Reset re-emits brushActivated — the pristine preset.
    void setActiveDirty(const QString &presetId, bool dirty);

signals:
    // A brush was selected: the canvas applies preset.brush wholesale.
    void brushActivated(const QString &presetId);

public:
    // Test seam: activate a preset through the SAME signal a row click
    // emits, so the gate can drive the page's activation lambda (tool
    // switch, eraser-vs-brush routing) end-to-end without synthesizing
    // clicks on a floating window.
    void activatePresetForTest(const QString &presetId)
    {
        emit brushActivated(presetId);
    }

signals:
    // Double-click: the Phase 4 Brush Settings studio (unwired until then).
    void brushSettingsRequested(const QString &presetId);
    void visibilityChanged(bool visible); // View-menu checkbox sync

protected:
    void paintEvent(QPaintEvent *event) override; // panel chrome
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    enum class Edge { None, Right, Bottom, Corner };
    Edge edgeAt(const QPoint &pos) const;
    void buildUi();
    void selectCategory(const QString &category);
    void updateEraserRow(); // legacy-eraser row visibility (mirror pass)
    bool presetFitsScope(const BrushPreset &preset) const;
    void rebuildBrushList();
    bool listStale() const; // what the rows show vs what they should
    void showRowMenu(BrushRow *row, const QPoint &globalPos);
    void showChevronMenu(const QPoint &globalPos);
    void importBrushes();
    QWidget *fileDialogOwner() const; // the app's window (2026-11-24; the .cpp)
    void beginRename(const QString &presetId); // rename in place (2026-11-24)
    void finishRename(bool keep);              // keep: Enter, a click away; else Esc
    QString m_renamingId;                      // the brush whose name is being typed
    QString m_renameOld;
    QObject *m_pressWatch = nullptr;           // a click anywhere else confirms
    void takesFocus(bool on);                  // the window's "takes no focus", lifted or put back
    static bool s_renameByDialogForTest;
    static bool s_wholePictureOffForTest;
    void showImportReport(const QString &report);
    void updateImportedRow(); // sidebar row shown only once imports exist
    void saveGeometry() const;

    BrushLibraryModel *m_model;
    BrushPreviewRenderer m_previews;
    QString m_category = QStringLiteral("Recent");
    ToolScope m_scope = ToolScope::Brush;
    QString m_selectedId;
    QString m_dirtyId; // preset whose row shows the dirty dot + Reset chip
    // The record of the last rebuild (listStale()).
    bool m_listed = false;
    ToolScope m_listedScope = ToolScope::Brush;
    QString m_listedCategory;
    quint64 m_listedRevision = 0;
    int m_rebuildCount = 0;

    QLabel *m_titleLabel = nullptr;
    QWidget *m_headerWidget = nullptr;
    QWidget *m_sidebarWidget = nullptr;
    QVBoxLayout *m_sidebarLayout = nullptr;
    QScrollArea *m_scroll = nullptr;
    QWidget *m_listWidget = nullptr;
    QVBoxLayout *m_listLayout = nullptr;
    QVector<CategoryRow *> m_categoryRows;
    CategoryRow *m_importedRow = nullptr; // hidden until an import lands
    QVector<BrushRow *> m_brushRows;

    // Subclass-only move/resize state.
    bool m_pressed = false;
    bool m_dragging = false;
    Edge m_resizing = Edge::None;
    QPoint m_dragStartGlobal;
    QPoint m_dragStartPos;
    QSize m_dragStartSize;
    QPoint m_anchorOffset; // last placed offset; served as defaultOffset()
    bool m_restored = false;
    // The height the Library is meant to have (its saved size, or the user's resize): a placement
    // with less room shortens it for there only, and the next one starts from this again
    // (round FC-b, 2026-11-28).
    int m_wantH = 0;
    std::function<QPair<QRect, QRect>()> m_anchorProvider;
};

} // namespace brushlib

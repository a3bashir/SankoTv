#pragma once

// THE DEPTH POPOVER (Phase 2B, 2026-11-01; Figma 2B-2, the user's Q1-Q6).
// Opened from a layer's depth badge or from Depth... in its row menu, under
// the row: a slider 0 - 200 % with five named stops it snaps to within 3 %
// (Fixed to camera 0, Sky 10, Far 50, Picture plane 100, Near 150), the
// value field for an exact %, and one line saying what the depth does when
// the camera moves. It only reports: onLive while the slider moves (the
// workspace shows it at once), onCommit when the slider is let go or the
// field is entered (the workspace makes it ONE undo step, "Layer Depth").
// Escape or a click outside closes it (a Qt::Popup).

#include <QColor>
#include <QFrame>
#include <QString>

#include <functional>

class QAbstractButton;
class QLabel;
class QLineEdit;

namespace layerdepth {
// The words the Layers panel and the popover use, one place.
QString percentText(double parallax);  // "50 %"
// (badgeTooltip, the badge's hover "Depth 50 % · moves half as far as ...", went in the UI tidy-up
// round: the badge's tip is its name, "Depth"; what a depth does is the popover's readout.)
QString readout(double parallax);      // the popover's line
QString memberTooltip(const QString &folderName); // why a member's badge is not its own
QString paperTooltip();                           // why the paper's Depth... is off
// A slider value snapped to a named stop within 3 % (the field never is).
int snapPercent(int percent);
} // namespace layerdepth

class SankoStandardSlider;
class LayerDepthCheck;

class LayerDepthPopover : public QFrame
{
    Q_OBJECT

public:
    LayerDepthPopover(const QString &layerName, double parallax, QWidget *parent = nullptr);

    std::function<void(double)> onLive;   // the slider moved: show it
    std::function<void(double)> onCommit; // let go / Enter: one undo step
    std::function<void()> onClosed;       // a real close (never the destructor)

    // Opens under `anchor` (global px), kept on its screen.
    void popupBelow(const QPoint &anchor);

    // THE EVERY-PANEL BOX (Phase 2C, decision D13; Figma 2C-1): how many
    // panels of scene `sceneNumber` have a layer of this name (this one
    // counted) and in how many of the others it sits in a folder. Fewer
    // than 2: the box is off and says why. Off each time (the user's Q4).
    void setEveryPanel(const QString &layerName, int sceneNumber, int panelsWithName,
                       int inFolders);
    bool everyPanel() const; // on: a step sets the depth in every such panel
    // A LAYER THAT WALKS IN A 3D SCENE (round 4D2): what is set is its key at the playhead, so the box is off, and says so.
    void setKeyOnly(const QString &layerName);
    // THE CARD ROW (round 4E; Figma C4-1 section 5): in a 3D scene only, how the card sits - Stands, Lies Flat, On a
    // Surface, Faces the Camera (0, 1, 3, 2: Layer::cardWay) - the one in use in the on look. The popover grows to hold it
    // (C4-1's mock). A press reports onCardWay; the page makes the step and calls setCardWay again.
    void setCardWay(int way);
    std::function<void(int)> onCardWay;
    QString cardWayForTest() const;              // the one in the on look ("Lies Flat"), or empty
    QAbstractButton *cardButtonForTest(int way) const;

    // Test hooks: the same paths the pointer and the keyboard take.
    int percentForTest() const;
    QString fieldTextForTest() const;
    QString readoutForTest() const;
    QString activeStopForTest() const; // the stop label lit, or empty
    SankoStandardSlider *sliderForTest() const; // the standard slider with the five stops (round UT2)
    QColor fieldSelectionForTest() const; // the value field's selected-text background
    void slideForTest(int percent, bool release);
    void typeForTest(const QString &text); // then Enter
    QString everyPanelTextForTest() const;
    QString everyPanelLineForTest() const;
    bool everyPanelEnabledForTest() const;
    void setEveryPanelForTest(bool on); // as a click on the box
    QString footForTest() const;

protected:
    void closeEvent(QCloseEvent *event) override;
    // Esc closes it with no press left behind (round 4E1b, as the Ease popover's in round 4D).
    void keyPressEvent(QKeyEvent *event) override;

private:
    void showValue(int percent);
    void slid(int percent); // the slider moved by the pen: shown, and reported live
    void applyField();
    void showEveryPanel();

    SankoStandardSlider *m_slider = nullptr;
    QLineEdit *m_field = nullptr;
    QLabel *m_readout = nullptr;
    LayerDepthCheck *m_everyBox = nullptr;
    QLabel *m_everyLine = nullptr;
    QLabel *m_foot = nullptr;
    QList<QAbstractButton *> m_cardButtons; // by way, 0 .. 3 (round 4E)
    QString m_layerName;
    QString m_cardName; // the layer's name, from the start (round 4E1b)
    int m_sceneNumber = 0;
    int m_panelsWithName = 1;
    int m_inFolders = 0;
};

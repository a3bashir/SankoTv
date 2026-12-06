#pragma once

// PLAYBACK MODE CLEARS THE STAGE (round PM, the user's word of 2026-12-05; until then
// "clear the stage while the film plays", Figma PLAYBACK-2 Option A of 2026-11-02).
//
// The preview is a widget over the drawing canvas, so it covers every mark the canvas
// paints - the Move tool's box, the pivot cross, the onion skins, the guides, the dotted
// path. Every bar that floats over the canvas is a top-level tool window
// (FloatingToolWindow), which the preview cannot cover. So while the preview is up -
// Playback Mode, playing or paused in it - the stage is HELD
// (FloatingToolWindow::setStageHeld): every bar over the canvas is hidden at once on
// entering, with no fade and no delay, and stays hidden however the pointer moves; on
// leaving, each comes back as it was - shown or hidden, where it was, its switches as they
// were. (Until round PM the bars faded out in 150 ms while the film ran, came back on a
// pointer move and faded again 1.5 s later, and came back on a pause; a click on a faded
// bar only woke them. The user: "there must be no fade, no delay and no flicker".)
//
// The compact bar and the strip stepping aside follow the film PLAYING in Playback Mode,
// as before (stageActiveChanged).
//
// The setting "Clear the stage while the film plays" (View menu and Preferences >
// Playback; storyboard/clearStageOnPlay, default on); off, the bars stay up in Playback
// Mode and the timeline stays as it is - the behaviour before 2026-11-02.
//
// Nothing here depends on the clock: the hold is one call, made as the preview comes or
// goes.

#include <QObject>
#include <QPointer>
#include <QVector>

class QWidget;
class FloatingToolWindow;

class StageClear : public QObject
{
    Q_OBJECT

public:
    explicit StageClear(QWidget *canvas, QObject *parent = nullptr);
    ~StageClear() override;

    void setEnabled(bool on); // the setting
    bool isEnabled() const { return m_enabled; }

    // The film's state, from the animatic page.
    void setPlaying(bool playing);
    void setPreviewShown(bool shown);

    // The stage held (Playback Mode, the setting on), and the bars the hold took off the
    // screen as it began - those that were shown then.
    bool cleared() const { return m_held; }
    QVector<QWidget *> hiddenBars() const;

    // Called just before the hold lets go: the layout the film's end changes (the
    // timeline back from its compact bar, the strip back) is applied first, so that each
    // bar comes back at its own place in the canvas as it will stay - not at a place for
    // the larger canvas the film had, for a frame.
    std::function<void()> beforeRelease;

signals:
    // The stage is PLAYING (enabled, the film running, the preview shown) or not: what the
    // compact bar and the strip follow (StoryboardPage).
    void stageActiveChanged(bool active);

private:
    bool stageActive() const { return m_enabled && m_playing && m_preview; }
    void applyHold();

    QPointer<QWidget> m_canvas;
    bool m_enabled = true;
    bool m_playing = false;
    bool m_preview = false;
    bool m_held = false;
    QVector<QPointer<FloatingToolWindow>> m_hidden;
};

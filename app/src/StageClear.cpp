#include "StageClear.h"

#include "FloatingToolWindow.h"

#include <QWidget>

StageClear::StageClear(QWidget *canvas, QObject *parent)
    : QObject(parent), m_canvas(canvas)
{
}

StageClear::~StageClear()
{
    // Never leave the bars of a canvas held after this is gone.
    if (m_held && m_canvas)
        FloatingToolWindow::setStageHeld(m_canvas, false);
}

void StageClear::setEnabled(bool on)
{
    if (m_enabled == on)
        return;
    const bool was = stageActive();
    m_enabled = on;
    if (was != stageActive())
        emit stageActiveChanged(stageActive());
    applyHold();
}

void StageClear::setPlaying(bool playing)
{
    if (m_playing == playing)
        return;
    const bool was = stageActive();
    m_playing = playing;
    // The layout (the compact bar, the strip) follows playing; the hold, Playback Mode -
    // a pause in it changes no bar.
    if (was != stageActive())
        emit stageActiveChanged(stageActive());
}

// Playback Mode comes or goes. Coming, the bars go in the same call that showed the
// preview - before anything is painted. Going, the film's own layout first (the compact
// bar and the strip, when it was playing), then the bars back.
void StageClear::setPreviewShown(bool shown)
{
    if (m_preview == shown)
        return;
    const bool was = stageActive();
    m_preview = shown;
    if (shown)
        applyHold();
    if (was != stageActive())
        emit stageActiveChanged(stageActive());
    if (!shown)
        applyHold();
}

QVector<QWidget *> StageClear::hiddenBars() const
{
    QVector<QWidget *> list;
    for (const QPointer<FloatingToolWindow> &w : m_hidden)
        if (w)
            list.append(w);
    return list;
}

void StageClear::applyHold()
{
    const bool hold = m_enabled && m_preview && m_canvas;
    if (hold == m_held)
        return;
    if (hold) {
        m_hidden.clear();
        for (FloatingToolWindow *w : FloatingToolWindow::windowsOver(m_canvas))
            if (w->isVisible())
                m_hidden.append(w);
    } else if (beforeRelease) {
        beforeRelease();
    }
    m_held = hold;
    if (m_canvas)
        FloatingToolWindow::setStageHeld(m_canvas, hold);
    if (!hold)
        m_hidden.clear();
}

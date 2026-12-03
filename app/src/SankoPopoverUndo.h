#pragma once

// CTRL+Z, CTRL+Y AND CTRL+SHIFT+Z WITH A POPOVER OPEN (.claude/skills/sankotv-ui, sections 7 and 9; the UI
// tidy-up round, 2026-12-03): the popover closes - leaving no "press to replay" behind it - and the page
// undoes or redoes, as the 3D bar's boxes do (Model3DSlideBox::leaveAndUndo, round 3C's fix). Until this
// round Ctrl+Z did nothing with the Ease, Quick Move, Depth or Repeat popover open: while a popup is up Qt
// matches no shortcut of the window under it, and a field in it took Ctrl+Z as its own undo of the typing.
//
// Watched on the popover and on every widget in it when it is built, before any of them: the key reaches
// the widget that has the keyboard first (a spin box's text, a button), and is taken there.

#include <QEvent>
#include <QKeyEvent>
#include <QList>
#include <QObject>
#include <QWidget>

#include <functional>
#include <utility>

namespace sankopop {

// 0: not undo or redo; 1: undo (Ctrl+Z); 2: redo (Ctrl+Y, Ctrl+Shift+Z) - the keys the page's own Edit menu has.
inline int undoRedoKey(const QKeyEvent *key)
{
    const Qt::KeyboardModifiers held =
        key->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
    if (key->key() == Qt::Key_Z && held == Qt::ControlModifier)
        return 1;
    if ((key->key() == Qt::Key_Y && held == Qt::ControlModifier)
        || (key->key() == Qt::Key_Z && held == (Qt::ControlModifier | Qt::ShiftModifier)))
        return 2;
    return 0;
}

class UndoKeys : public QObject
{
public:
    // `undoRedo(redo)` is the page's own undo or redo, called once the popover has closed.
    static void watch(QWidget *popover, std::function<void(bool redo)> undoRedo)
    {
        if (!popover)
            return;
        auto *keys = new UndoKeys(popover, std::move(undoRedo));
        popover->installEventFilter(keys);
        const QList<QWidget *> inside = popover->findChildren<QWidget *>();
        for (QWidget *w : inside)
            w->installEventFilter(keys);
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() != QEvent::KeyPress)
            return false;
        const int which = undoRedoKey(static_cast<const QKeyEvent *>(event));
        if (which == 0)
            return false;
        auto *popover = static_cast<QWidget *>(parent());
        const auto after = m_undoRedo; // a popover that deletes itself on close takes this filter with it
        popover->setAttribute(Qt::WA_NoMouseReplay, true);
        popover->close();
        if (after)
            after(which == 2);
        return true;
    }

private:
    UndoKeys(QWidget *popover, std::function<void(bool)> undoRedo)
        : QObject(popover), m_undoRedo(std::move(undoRedo))
    {
    }
    std::function<void(bool)> m_undoRedo;
};

} // namespace sankopop

#pragma once

// WHERE A POPOVER OPENED FROM A BAR GOES (the user's rule of 2026-12-01; .claude/skills/sankotv-ui, section
// 7): "a popover opened from a bar opens above the bar (below it only when there is no room above), and
// never covers the timeline or its playback controls". Until round 3D the 3D bar's Lens and Distance boxes
// opened under the bar, over the timeline's playback buttons (the retest of hand test 3C).
//
// Every rectangle here is in the screen's own coordinates (global). `bar`: the bar the popover is opened
// from. `left`: where its left edge is wanted - the left of the button that opens it. `area`: the part of
// the screen it may use (the screen's available geometry). `keepOff`: what it must not cover - the timeline
// with its playback controls - or nothing.
//   1 ABOVE the bar, `gap` px clear of it, when it fits under the area's top.
//   2 Else BELOW the bar - when it fits above the area's bottom and does not touch `keepOff`.
//   3 Else above all the same, as high as the area lets it: over the bar rather than over the timeline.
// Sideways it is kept inside the area.
// A header of its own, with no widget in it, so that a check can ask it anything (and so that the UI
// tidy-up round can give the older popovers the same rule).

#include <QPoint>
#include <QRect>
#include <QSize>
#include <QtGlobal>

namespace sankopop {

enum class Side { Above, Below, AboveOverBar };

struct Place
{
    QPoint at;        // the popover's top left
    Side side = Side::Above;
};

inline Place fromBar(const QRect &bar, int left, const QSize &popover, const QRect &area, const QRect &keepOff = QRect(),
                     int gap = 6, int edge = 4)
{
    Place place;
    const int most = qMax(area.left() + edge, area.right() + 1 - popover.width() - edge);
    const int x = qBound(area.left() + edge, left, most);
    const int above = bar.top() - gap - popover.height();
    const int below = bar.bottom() + 1 + gap;
    if (above >= area.top() + edge) {
        place.at = QPoint(x, above);
        place.side = Side::Above;
        return place;
    }
    const QRect under(QPoint(x, below), popover);
    if (under.bottom() <= area.bottom() - edge && (keepOff.isEmpty() || !under.intersects(keepOff))) {
        place.at = QPoint(x, below);
        place.side = Side::Below;
        return place;
    }
    place.at = QPoint(x, area.top() + edge);
    place.side = Side::AboveOverBar;
    return place;
}

} // namespace sankopop

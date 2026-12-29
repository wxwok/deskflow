/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "base/DirectionTypes.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace deskflow {

//! One monitor in a computer's own coordinate space.
/*!
Coordinates are pixels. The rectangle is half-open: it covers
\c x .. \c x+width-1 and \c y .. \c y+height-1. Two monitors touch
when one rectangle's right/bottom edge equals the other's left/top
edge (no gap and no overlap).
*/
struct MonitorRect
{
  std::string name;
  int32_t x = 0;
  int32_t y = 0;
  int32_t width = 0;
  int32_t height = 0;

  bool valid() const
  {
    return width > 0 && height > 0;
  }

  bool contains(int32_t px, int32_t py) const
  {
    return px >= x && py >= y && px < x + width && py < y + height;
  }

  int32_t right() const
  {
    return x + width;
  }

  int32_t bottom() const
  {
    return y + height;
  }

  bool operator==(const MonitorRect &) const = default;
};

//! True for the synthetic unnamed 1×1 rectangle used before real monitors exist.
inline bool isPlaceholderMonitor(const MonitorRect &monitor)
{
  return monitor.name.empty() && monitor.width <= 1 && monitor.height <= 1;
}

//! True when the list contains at least one real monitor rectangle.
inline bool hasUsableMonitors(const std::vector<MonitorRect> &monitors)
{
  for (const auto &monitor : monitors) {
    if (monitor.valid() && !isPlaceholderMonitor(monitor)) {
      return true;
    }
  }
  return false;
}

//! Virtual top-left of one monitor on the shared desktop.
/*!
\c x and \c y are shared-desktop pixels. They are not the monitor's
position in the client operating system. A grouped computer does not
use these: its monitors stay at \c origin + the operating-system rect.
*/
struct MonitorPlace
{
  std::string name;
  int32_t x = 0;
  int32_t y = 0;

  bool operator==(const MonitorPlace &) const = default;
};

//! Offset that turns an operating-system point into a shared-desktop point.
/*!
Grouped placement uses \p originX/Y for every monitor. A separated
monitor with a saved place uses \c place - operating-system origin, so
the screen can sit somewhere else while the coordinates sent to the
client stay in that monitor's real operating-system space. A separated
monitor with no saved place keeps the group origin.
*/
inline void monitorVirtualOffset(
    bool separated, int32_t originX, int32_t originY, const MonitorRect &monitor,
    const std::vector<MonitorPlace> &places, int32_t &offsetX, int32_t &offsetY
)
{
  offsetX = originX;
  offsetY = originY;
  if (!separated) {
    return;
  }
  for (const auto &place : places) {
    if (place.name == monitor.name) {
      offsetX = place.x - monitor.x;
      offsetY = place.y - monitor.y;
      return;
    }
  }
}

//! A monitor edge segment that should switch to another computer.
/*!
\c position is the pixel column (left/right) or row (top/bottom) on this
computer. \c begin and \c end are inclusive coordinates along that edge.
*/
struct EdgeSpan
{
  Direction side = Direction::NoDirection;
  int32_t position = 0;
  int32_t begin = 0;
  int32_t end = 0;
  //! True when this edge is not on the computer's outermost bound in its
  //! direction (a recessed / concave edge, e.g. the side of a monitor that
  //! sticks out below the others). Mutter re-grabs ReleaseAt near such edges,
  //! so the return point is pushed half a monitor in. Outer edges only need
  //! the small jump-zone inset and the pointer comes back next to the edge.
  bool inner = false;

  bool contains(int32_t along) const
  {
    return along >= begin && along <= end;
  }
};

//! Where the pointer should appear after crossing onto another computer.
struct MonitorCrossing
{
  std::string computer;
  int32_t x = 0;
  int32_t y = 0;
  //! Direction of travel on the computer that was left.
  Direction travel = Direction::NoDirection;
};

//! Move a primary-computer return point away from nearby switch barriers.
/*!
\p travel is the direction the pointer was moving when it crossed back.
\p monitors and \p edges are in the computer's own coordinates. Outer switch
edges (on the computer's outermost bound) only step in by \p zone, so the
pointer returns next to the edge. Inner edges, recessed from that bound
(concave layouts), keep the half-monitor inset that stops Mutter from
re-grabbing ReleaseAt. Edges carry the classification in EdgeSpan::inner.
*/
inline void insetLayoutRelease(
    const std::vector<MonitorRect> &monitors, const std::vector<EdgeSpan> &switchEdges, Direction travel, int32_t zone,
    int32_t &x, int32_t &y
)
{
  Direction arrival = Direction::NoDirection;
  using enum Direction;
  switch (travel) {
  case Left:
    arrival = Right;
    break;
  case Right:
    arrival = Left;
    break;
  case Top:
    arrival = Bottom;
    break;
  case Bottom:
    arrival = Top;
    break;
  case NoDirection:
    // stackTarget crossings have no side; still inset below from every nearby
    // switch barrier so portal ReleaseAt cannot re-grab.
    break;
  }

  const deskflow::MonitorRect *hit = nullptr;
  for (const auto &monitor : monitors) {
    if (monitor.contains(x, y)) {
      hit = &monitor;
      break;
    }
  }
  if (hit == nullptr) {
    return;
  }

  // Portal InputCapture re-grabs when ReleaseAt lands near a switch barrier.
  // crossAt already insets by overshoot, so the point is usually no longer
  // exactly on edge.position — match a near-edge band, then push well inside.
  // A one-pixel jump zone is nowhere near enough for concave bottoms (e.g.
  // work output-3 above a stacked neighbour): ~60px still bounced in testing.
  // Mutter re-grabs ReleaseAt on concave bottoms even ~480px in (output-3
  // above stacked sp7). Half-monitor inset held in testing; quarter did not.
  constexpr int32_t kPortalEdgeTolerance = 512;
  constexpr int32_t kPortalMinInset = 512;
  const int32_t halfW = (std::max<int32_t>)(0, (hit->width - 1) / 2);
  const int32_t halfH = (std::max<int32_t>)(0, (hit->height - 1) / 2);
  const int32_t insetX = (std::max)({zone, kPortalMinInset, halfW});
  const int32_t insetY = (std::max)({zone, kPortalMinInset, halfH});

  auto edgeMatches = [&](const deskflow::EdgeSpan &edge, Direction side) {
    if (edge.side != side) {
      return false;
    }
    const int32_t along = (side == Left || side == Right) ? y : x;
    const int32_t position = (side == Left || side == Right) ? x : y;
    if (!edge.contains(along)) {
      return false;
    }
    const int32_t dist = std::abs(edge.position - position);
    bool insideFromEdge = false;
    switch (side) {
    case Left:
      insideFromEdge = position >= edge.position;
      break;
    case Right:
      insideFromEdge = position <= edge.position;
      break;
    case Top:
      insideFromEdge = position >= edge.position;
      break;
    case Bottom:
      insideFromEdge = position <= edge.position;
      break;
    case NoDirection:
      break;
    }
    return insideFromEdge && dist <= kPortalEdgeTolerance;
  };

  // Only recessed (inner / concave) switch edges need the half-monitor push.
  // An outer edge, such as the right side of a15 next to t400, returns next
  // to the edge with just the jump-zone inset, like upstream avoidJumpZone.
  const int32_t outerInsetX = (std::max<int32_t>)(zone, 1);
  const int32_t outerInsetY = (std::max<int32_t>)(zone, 1);

  const auto &edges = switchEdges;
  auto applySide = [&](Direction side) {
    bool matched = false;
    bool inner = false;
    for (const auto &edge : edges) {
      if (edgeMatches(edge, side)) {
        matched = true;
        inner = inner || edge.inner;
      }
    }
    if (!matched) {
      return;
    }
    const int32_t sideInsetX = inner ? insetX : outerInsetX;
    const int32_t sideInsetY = inner ? insetY : outerInsetY;
    switch (side) {
    case Left:
      x = (std::min)(hit->right() - 1, (std::max)(x, hit->x + sideInsetX));
      break;
    case Right:
      x = (std::max)(hit->x, (std::min)(x, hit->right() - 1 - sideInsetX));
      break;
    case Top:
      y = (std::min)(hit->bottom() - 1, (std::max)(y, hit->y + sideInsetY));
      break;
    case Bottom:
      y = (std::max)(hit->y, (std::min)(y, hit->bottom() - 1 - sideInsetY));
      break;
    case NoDirection:
      break;
    }
  };

  if (arrival == NoDirection) {
    applySide(Left);
    applySide(Right);
    applySide(Top);
    applySide(Bottom);
  } else {
    applySide(arrival);
  }
}

} // namespace deskflow

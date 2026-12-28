/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QPoint>
#include <QRect>
#include <QString>

namespace deskflow::phone {

//! Active top-level window id, or 0 when the desktop reports no X11/Win32 focus.
quintptr activeDesktopWindow();
//! True when that window's title contains \p needle.
bool desktopWindowTitleContains(quintptr window, const QString &needle);
//! First visible top-level window whose title contains \p needle, or 0.
quintptr findDesktopWindowByTitle(const QString &needle);
//! Pointer position in the same pixel space as X11/XWayland window coordinates.
QPoint desktopPointerPosition();
//! True when the window exists and is mapped/visible.
bool desktopWindowMapped(quintptr window);
//! True when \p window is \p ancestor or a child/transient of it.
bool desktopWindowBelongsTo(quintptr window, quintptr ancestor);
//! Focused window id, or 0.
quintptr desktopFocusWindow();
//! True when any mouse button is currently held.
bool desktopPointerButtonsDown();
//! Outer rectangle of a mapped window, in desktop pixels.
QRect desktopWindowRect(quintptr window);
//! Add or remove always-on-top for the first window whose title contains \p needle.
bool setDesktopWindowAboveByTitle(const QString &needle, bool above);

struct BezelDesktopSample
{
  bool pointerInBezel = false;
  bool pointerInOptions = false;
  bool buttonPressedOnBezel = false;
  bool bezelOrChildFocused = false;
  bool activeWindowIsBezelOrChild = false;
};

//! Sample pointer, buttons, focus, and the active window against the bezel and Options dialog.
BezelDesktopSample sampleBezelDesktop(
    quintptr bezelWindow, quintptr optionsWindow, const QRect &bezelRect, const QRect &optionsRect,
    quintptr activeWindow
);

} // namespace deskflow::phone

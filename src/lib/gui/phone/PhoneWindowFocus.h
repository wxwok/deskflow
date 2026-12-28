/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QPoint>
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

} // namespace deskflow::phone

/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/phone/PhoneWindowFocus.h"

#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(Q_OS_LINUX)
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#endif

namespace deskflow::phone {

#if defined(Q_OS_LINUX)
namespace {

QString readWindowTitle(Display *display, Window window)
{
  if (display == nullptr || window == 0) {
    return {};
  }
  const Atom netName = XInternAtom(display, "_NET_WM_NAME", True);
  const Atom utf8 = XInternAtom(display, "UTF8_STRING", True);
  if (netName != None && utf8 != None) {
    Atom type = None;
    int format = 0;
    unsigned long count = 0;
    unsigned long remaining = 0;
    unsigned char *data = nullptr;
    if (XGetWindowProperty(display, window, netName, 0, 1024, False, utf8, &type, &format, &count, &remaining, &data) ==
            Success &&
        data != nullptr) {
      const auto title = QString::fromUtf8(reinterpret_cast<char *>(data), static_cast<int>(count));
      XFree(data);
      if (!title.isEmpty()) {
        return title;
      }
    }
  }
  char *legacy = nullptr;
  if (XFetchName(display, window, &legacy) != 0 && legacy != nullptr) {
    const auto title = QString::fromLocal8Bit(legacy);
    XFree(legacy);
    return title;
  }
  return {};
}

Window readActiveWindow(Display *display)
{
  const Atom active = XInternAtom(display, "_NET_ACTIVE_WINDOW", True);
  if (active == None) {
    return 0;
  }
  Atom type = None;
  int format = 0;
  unsigned long count = 0;
  unsigned long remaining = 0;
  unsigned char *data = nullptr;
  if (XGetWindowProperty(
          display, DefaultRootWindow(display), active, 0, 1, False, XA_WINDOW, &type, &format, &count, &remaining, &data
      ) != Success ||
      data == nullptr) {
    return 0;
  }
  const Window window = *reinterpret_cast<Window *>(data);
  XFree(data);
  return window;
}

} // namespace
#endif

quintptr activeDesktopWindow()
{
#if defined(Q_OS_WIN)
  return reinterpret_cast<quintptr>(GetForegroundWindow());
#elif defined(Q_OS_LINUX)
  Display *display = XOpenDisplay(nullptr);
  if (display == nullptr) {
    return 0;
  }
  const auto window = static_cast<quintptr>(readActiveWindow(display));
  XCloseDisplay(display);
  return window;
#else
  return 0;
#endif
}

bool desktopWindowTitleContains(quintptr window, const QString &needle)
{
  if (window == 0 || needle.isEmpty()) {
    return false;
  }
#if defined(Q_OS_WIN)
  wchar_t title[512] = {};
  const int length = GetWindowTextW(reinterpret_cast<HWND>(window), title, 511);
  return length > 0 && QString::fromWCharArray(title, length).contains(needle);
#elif defined(Q_OS_LINUX)
  Display *display = XOpenDisplay(nullptr);
  if (display == nullptr) {
    return false;
  }
  const bool matched = readWindowTitle(display, static_cast<Window>(window)).contains(needle);
  XCloseDisplay(display);
  return matched;
#else
  return false;
#endif
}

quintptr findDesktopWindowByTitle(const QString &needle)
{
  if (needle.isEmpty()) {
    return 0;
  }
#if defined(Q_OS_WIN)
  struct Search
  {
    QString needle;
    HWND found = nullptr;
  } search{needle, nullptr};
  EnumWindows(
      [](HWND window, LPARAM param) -> BOOL {
        auto *search = reinterpret_cast<Search *>(param);
        if (!IsWindowVisible(window)) {
          return TRUE;
        }
        wchar_t title[512] = {};
        const int length = GetWindowTextW(window, title, 511);
        if (length > 0 && QString::fromWCharArray(title, length).contains(search->needle)) {
          search->found = window;
          return FALSE;
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&search)
  );
  return reinterpret_cast<quintptr>(search.found);
#elif defined(Q_OS_LINUX)
  Display *display = XOpenDisplay(nullptr);
  if (display == nullptr) {
    return 0;
  }
  const Atom clients = XInternAtom(display, "_NET_CLIENT_LIST", True);
  quintptr found = 0;
  if (clients != None) {
    Atom type = None;
    int format = 0;
    unsigned long count = 0;
    unsigned long remaining = 0;
    unsigned char *data = nullptr;
    if (XGetWindowProperty(
            display, DefaultRootWindow(display), clients, 0, 4096, False, XA_WINDOW, &type, &format, &count, &remaining,
            &data
        ) == Success &&
        data != nullptr) {
      const auto *windows = reinterpret_cast<Window *>(data);
      for (unsigned long index = 0; index < count; ++index) {
        if (readWindowTitle(display, windows[index]).contains(needle)) {
          found = static_cast<quintptr>(windows[index]);
          break;
        }
      }
      XFree(data);
    }
  }
  XCloseDisplay(display);
  return found;
#else
  return 0;
#endif
}

QPoint desktopPointerPosition()
{
#if defined(Q_OS_WIN)
  POINT point{};
  if (GetCursorPos(&point)) {
    return QPoint(point.x, point.y);
  }
  return {};
#elif defined(Q_OS_LINUX)
  Display *display = XOpenDisplay(nullptr);
  if (display == nullptr) {
    return {};
  }
  Window root = 0;
  Window child = 0;
  int rootX = 0;
  int rootY = 0;
  int winX = 0;
  int winY = 0;
  unsigned int mask = 0;
  const Bool ok =
      XQueryPointer(display, DefaultRootWindow(display), &root, &child, &rootX, &rootY, &winX, &winY, &mask);
  XCloseDisplay(display);
  return ok ? QPoint(rootX, rootY) : QPoint();
#else
  return {};
#endif
}

bool desktopWindowMapped(quintptr window)
{
  if (window == 0) {
    return false;
  }
#if defined(Q_OS_WIN)
  return IsWindowVisible(reinterpret_cast<HWND>(window)) != FALSE;
#elif defined(Q_OS_LINUX)
  Display *display = XOpenDisplay(nullptr);
  if (display == nullptr) {
    return false;
  }
  XWindowAttributes attributes{};
  const bool mapped = XGetWindowAttributes(display, static_cast<Window>(window), &attributes) != 0 &&
                      attributes.map_state == IsViewable;
  XCloseDisplay(display);
  return mapped;
#else
  return false;
#endif
}

} // namespace deskflow::phone

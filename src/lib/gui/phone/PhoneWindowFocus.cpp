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

Window readTransientFor(Display *display, Window window)
{
  Window transient = 0;
  if (display == nullptr || window == 0) {
    return 0;
  }
  if (XGetTransientForHint(display, window, &transient) == 0) {
    return 0;
  }
  return transient;
}

bool windowBelongsTo(Display *display, Window window, Window ancestor)
{
  if (display == nullptr || window == 0 || ancestor == 0) {
    return false;
  }
  const Window root = DefaultRootWindow(display);
  for (int depth = 0; depth < 32 && window != 0 && window != root; ++depth) {
    if (window == ancestor || readTransientFor(display, window) == ancestor) {
      return true;
    }
    Window queryRoot = 0;
    Window parent = 0;
    Window *children = nullptr;
    unsigned int childCount = 0;
    if (XQueryTree(display, window, &queryRoot, &parent, &children, &childCount) == 0) {
      break;
    }
    if (children != nullptr) {
      XFree(children);
    }
    if (parent == 0 || parent == window) {
      break;
    }
    window = parent;
  }
  return window == ancestor;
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

bool desktopWindowBelongsTo(quintptr window, quintptr ancestor)
{
  if (window == 0 || ancestor == 0) {
    return false;
  }
  if (window == ancestor) {
    return true;
  }
#if defined(Q_OS_WIN)
  const HWND child = reinterpret_cast<HWND>(window);
  const HWND root = reinterpret_cast<HWND>(ancestor);
  return IsChild(root, child) != FALSE || GetAncestor(child, GA_ROOTOWNER) == root ||
         GetWindow(child, GW_OWNER) == root;
#elif defined(Q_OS_LINUX)
  Display *display = XOpenDisplay(nullptr);
  if (display == nullptr) {
    return false;
  }
  const bool belongs = windowBelongsTo(display, static_cast<Window>(window), static_cast<Window>(ancestor));
  XCloseDisplay(display);
  return belongs;
#else
  return false;
#endif
}

quintptr desktopFocusWindow()
{
#if defined(Q_OS_WIN)
  const HWND focus = GetFocus();
  return reinterpret_cast<quintptr>(focus != nullptr ? focus : GetForegroundWindow());
#elif defined(Q_OS_LINUX)
  Display *display = XOpenDisplay(nullptr);
  if (display == nullptr) {
    return 0;
  }
  Window focus = 0;
  int revert = 0;
  XGetInputFocus(display, &focus, &revert);
  XCloseDisplay(display);
  if (focus == PointerRoot || focus == None) {
    return 0;
  }
  return static_cast<quintptr>(focus);
#else
  return 0;
#endif
}

bool desktopPointerButtonsDown()
{
#if defined(Q_OS_WIN)
  return (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0 || (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0 ||
         (GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0;
#elif defined(Q_OS_LINUX)
  Display *display = XOpenDisplay(nullptr);
  if (display == nullptr) {
    return false;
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
  return ok && (mask & (Button1Mask | Button2Mask | Button3Mask | Button4Mask | Button5Mask)) != 0;
#else
  return false;
#endif
}

QRect desktopWindowRect(quintptr window)
{
  if (window == 0) {
    return {};
  }
#if defined(Q_OS_WIN)
  RECT rect{};
  if (!GetWindowRect(reinterpret_cast<HWND>(window), &rect)) {
    return {};
  }
  return QRect(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
#elif defined(Q_OS_LINUX)
  Display *display = XOpenDisplay(nullptr);
  if (display == nullptr) {
    return {};
  }
  XWindowAttributes attributes{};
  QRect rect;
  if (XGetWindowAttributes(display, static_cast<Window>(window), &attributes) != 0) {
    int x = 0;
    int y = 0;
    Window child = 0;
    if (XTranslateCoordinates(display, static_cast<Window>(window), DefaultRootWindow(display), 0, 0, &x, &y, &child) !=
        0) {
      rect = QRect(x, y, attributes.width, attributes.height);
    }
  }
  XCloseDisplay(display);
  return rect;
#else
  return {};
#endif
}

bool setDesktopWindowAboveByTitle(const QString &needle, bool above)
{
  const quintptr window = findDesktopWindowByTitle(needle);
  if (window == 0) {
    return false;
  }
#if defined(Q_OS_WIN)
  return SetWindowPos(
             reinterpret_cast<HWND>(window), above ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE
         ) != FALSE;
#elif defined(Q_OS_LINUX)
  Display *display = XOpenDisplay(nullptr);
  if (display == nullptr) {
    return false;
  }
  const Atom state = XInternAtom(display, "_NET_WM_STATE", False);
  const Atom aboveAtom = XInternAtom(display, "_NET_WM_STATE_ABOVE", False);
  XEvent event{};
  event.xclient.type = ClientMessage;
  event.xclient.window = static_cast<Window>(window);
  event.xclient.message_type = state;
  event.xclient.format = 32;
  event.xclient.data.l[0] = above ? 1 : 0;
  event.xclient.data.l[1] = static_cast<long>(aboveAtom);
  event.xclient.data.l[2] = 0;
  event.xclient.data.l[3] = 1;
  const bool sent =
      XSendEvent(
          display, DefaultRootWindow(display), False, SubstructureRedirectMask | SubstructureNotifyMask, &event
      ) != 0;
  XFlush(display);
  XCloseDisplay(display);
  return sent;
#else
  Q_UNUSED(above);
  return false;
#endif
}

BezelDesktopSample sampleBezelDesktop(
    quintptr bezelWindow, quintptr optionsWindow, const QRect &bezelRect, const QRect &optionsRect,
    quintptr activeWindow
)
{
  BezelDesktopSample sample;
  const QPoint pointer = desktopPointerPosition();
  sample.pointerInBezel = bezelRect.isValid() && bezelRect.contains(pointer);
  sample.pointerInOptions = optionsRect.isValid() && optionsRect.contains(pointer);
  sample.buttonPressedOnBezel = desktopPointerButtonsDown() && (sample.pointerInBezel || sample.pointerInOptions);
  const quintptr focus = desktopFocusWindow();
  sample.bezelOrChildFocused =
      desktopWindowBelongsTo(focus, bezelWindow) || desktopWindowBelongsTo(focus, optionsWindow);
  sample.activeWindowIsBezelOrChild =
      desktopWindowBelongsTo(activeWindow, bezelWindow) || desktopWindowBelongsTo(activeWindow, optionsWindow);
  return sample;
}

} // namespace deskflow::phone

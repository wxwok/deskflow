/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/phone/PhoneBezelHelper.h"

#include "gui/phone/PhoneBezel.h"
#include "gui/phone/PhoneBezelProtocol.h"
#include "gui/phone/PhoneEdgeIndicator.h"
#include "gui/phone/PhoneTypes.h"
#include "gui/phone/PhoneWindowFocus.h"

#include <QApplication>
#include <QColor>
#include <QDateTime>
#include <QGuiApplication>
#include <QHash>
#include <QPalette>
#include <QScreen>
#include <QSet>
#include <QSocketNotifier>
#include <QTextStream>
#include <QTimer>
#include <QWidget>
#include <QWindow>

#if defined(Q_OS_UNIX)
#include <unistd.h>
#endif

namespace deskflow::phone {

namespace {

void writeEvent(const BezelHelperEvent &event)
{
  const auto line = encodeBezelHelperEvent(event);
  QTextStream(stdout) << QString::fromUtf8(line);
  QTextStream(stdout).flush();
}

QList<XcbScreenScale> currentXcbScreens()
{
  QList<XcbScreenScale> screens;
  for (auto *screen : QGuiApplication::screens()) {
    if (screen == nullptr) {
      continue;
    }
    XcbScreenScale item;
    item.topLeft = screen->geometry().topLeft();
    item.logicalSize = screen->geometry().size();
    item.devicePixelRatio = screen->devicePixelRatio();
    screens.append(item);
  }
  return screens;
}

void applyHelperTheme(PhoneBezel *bezel, const BezelHelperCommand &command)
{
  if (bezel == nullptr) {
    return;
  }
  QPalette palette = QApplication::palette();
  const auto apply = [&](QPalette::ColorRole role, const QString &name) {
    const QColor color(name);
    if (color.isValid()) {
      palette.setColor(role, color);
    }
  };
  apply(QPalette::Window, command.windowColor);
  apply(QPalette::WindowText, command.windowTextColor);
  apply(QPalette::Button, command.buttonColor);
  apply(QPalette::ButtonText, command.buttonTextColor);
  apply(QPalette::Mid, command.midColor);
  palette = phoneBezelPalette(command.colorScheme == QLatin1String("dark"), palette);
  QApplication::setPalette(palette);
  bezel->applyTheme(palette);
}

QRect compactHelperGeometry(PhoneBezel *bezel, const BezelHelperCommand &command, const QList<XcbScreenScale> &screens)
{
  const QRect mappedBezel = mapXwaylandNativeRectToQtLogical(command.geometry, screens);
  if (!command.video.isValid() || bezel == nullptr) {
    return mappedBezel;
  }
  const QRect video = mapXwaylandNativeRectToQtLogical(command.video, screens);
  DockGeometry dock;
  dock.side = static_cast<ScreenEdge>(command.side);
  dock.video = video;
  dock.bezel = mappedBezel;
  QRect available = video;
  const int screenIndex = xcbScreenIndexForNativeRect(command.video, screens);
  if (screenIndex >= 0) {
    const auto &screen = screens.at(screenIndex);
    available = QRect(screen.topLeft, screen.logicalSize);
  }
  bezel->setMaximumBezelHeight(std::min(video.height(), available.height()));
  const QRect fitted = fitBezelToContent(dock, bezel->compactSize(), available).bezel;
  return fitted.isValid() ? fitted : mappedBezel;
}

QRect qtLogicalRectToXwaylandNative(
    const QRect &logical, const QList<XcbScreenScale> &screens, const QRect &nativeAnchor
)
{
  const int index = xcbScreenIndexForNativeRect(nativeAnchor.isValid() ? nativeAnchor : logical, screens);
  if (index < 0) {
    return logical;
  }
  const auto &screen = screens.at(index);
  const qreal dpr = screen.devicePixelRatio > 0.0 ? screen.devicePixelRatio : 1.0;
  const int x = screen.topLeft.x() + qRound((logical.x() - screen.topLeft.x()) * dpr);
  const int y = screen.topLeft.y() + qRound((logical.y() - screen.topLeft.y()) * dpr);
  return QRect(x, y, qMax(1, qRound(logical.width() * dpr)), qMax(1, qRound(logical.height() * dpr)));
}

void placeEdgeIndicator(PhoneEdgeIndicator *indicator, const QRect &native, int side, const QString &mode)
{
  if (indicator == nullptr) {
    return;
  }
  const auto screens = currentXcbScreens();
  const QRect logical = mapXwaylandNativeRectToQtLogical(native, screens);
  const QRect placed = logical.isValid() ? logical : native;
  const int screenIndex = xcbScreenIndexForNativeRect(native.isValid() ? native : placed, screens);
  indicator->setAttribute(Qt::WA_NativeWindow, true);
  indicator->winId();
  if (screenIndex >= 0) {
    const auto liveScreens = QGuiApplication::screens();
    if (screenIndex < liveScreens.size() && indicator->windowHandle() != nullptr) {
      indicator->windowHandle()->setScreen(liveScreens.at(screenIndex));
    }
  }
  indicator->showIndicator(placed, side, mode);
  indicator->setGeometry(placed);
  indicator->move(placed.topLeft());
  indicator->raise();
}

QString edgeIndicatorKey(const QString &phoneId, int side)
{
  return phoneEdgeBarKey(phoneId, side);
}

BezelDesktopSample sampleHelperGroup(quintptr active)
{
  BezelDesktopSample sample;
  const quintptr focus = desktopFocusWindow();
  bool underMouse = false;
  for (auto *widget : QApplication::topLevelWidgets()) {
    if (widget == nullptr || !widget->isVisible()) {
      continue;
    }
    if (qobject_cast<PhoneEdgeIndicator *>(widget) != nullptr) {
      continue;
    }
    const quintptr window = static_cast<quintptr>(widget->winId());
    underMouse = underMouse || widget->underMouse();
    sample.bezelOrChildFocused = sample.bezelOrChildFocused || desktopWindowBelongsTo(focus, window);
    sample.activeWindowIsBezelOrChild = sample.activeWindowIsBezelOrChild || desktopWindowBelongsTo(active, window);
  }
  sample.pointerInBezel = underMouse;
  sample.pointerInOptions = underMouse;
  sample.buttonPressedOnBezel =
      underMouse && (QApplication::mouseButtons() != Qt::NoButton || QWidget::mouseGrabber() != nullptr);
  return sample;
}

void placeHelperBezel(PhoneBezel *bezel, const QRect &logical, const QRect &nativeAnchor)
{
  if (bezel == nullptr || !logical.isValid()) {
    return;
  }
  const auto screens = currentXcbScreens();
  const int screenIndex = xcbScreenIndexForNativeRect(nativeAnchor.isValid() ? nativeAnchor : logical, screens);
  bezel->setMinimumSize(1, 1);
  bezel->setAttribute(Qt::WA_NativeWindow, true);
  bezel->winId();
  if (screenIndex >= 0) {
    const auto liveScreens = QGuiApplication::screens();
    if (screenIndex < liveScreens.size() && bezel->windowHandle() != nullptr) {
      bezel->windowHandle()->setScreen(liveScreens.at(screenIndex));
    }
  }
  bezel->setGeometry(logical);
  bezel->move(logical.topLeft());
  bezel->show();
  if (screenIndex >= 0) {
    const auto liveScreens = QGuiApplication::screens();
    if (screenIndex < liveScreens.size() && bezel->windowHandle() != nullptr) {
      bezel->windowHandle()->setScreen(liveScreens.at(screenIndex));
    }
  }
  bezel->setGeometry(logical);
  bezel->move(logical.topLeft());
  bezel->raise();
}

class BezelHelperSession : public QObject
{
public:
  explicit BezelHelperSession(QObject *parent = nullptr) : QObject(parent)
  {
#if defined(Q_OS_UNIX)
    m_input = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, this);
    connect(m_input, &QSocketNotifier::activated, this, [this]() { readInput(); });
#endif
    m_focusTimer = new QTimer(this);
    m_focusTimer->setInterval(120);
    connect(m_focusTimer, &QTimer::timeout, this, [this]() { watchFocus(); });
    m_focusTimer->start();
    BezelHelperEvent ready;
    ready.event = QStringLiteral("ready");
    writeEvent(ready);
  }

private:
  void readInput()
  {
#if !defined(Q_OS_UNIX)
    return;
#else
    char buffer[1024];
    const auto count = ::read(STDIN_FILENO, buffer, sizeof(buffer));
    if (count <= 0) {
      QApplication::quit();
      return;
    }
    m_pending.append(buffer, static_cast<int>(count));
    while (true) {
      const int newline = m_pending.indexOf('\n');
      if (newline < 0) {
        break;
      }
      const auto line = m_pending.left(newline);
      m_pending.remove(0, newline + 1);
      handleLine(line);
    }
#endif
  }

  void handleLine(const QByteArray &line)
  {
    const auto command = decodeBezelHelperCommand(line);
    if (!command.has_value()) {
      return;
    }
    if (command->cmd == QLatin1String("quit")) {
      QApplication::quit();
      return;
    }
    if (command->cmd == QLatin1String("edge-indicator-hide")) {
      if (command->phoneId.isEmpty()) {
        for (auto *indicator : m_indicators) {
          if (indicator != nullptr) {
            indicator->hideIndicator();
            indicator->deleteLater();
          }
        }
        m_indicators.clear();
        return;
      }
      const QString key = edgeIndicatorKey(command->phoneId, command->side);
      if (auto *indicator = m_indicators.take(key)) {
        indicator->hideIndicator();
        indicator->deleteLater();
      }
      return;
    }
    if (command->cmd == QLatin1String("edge-indicator-show")) {
      const QString key = edgeIndicatorKey(command->phoneId, command->side);
      auto *indicator = m_indicators.value(key, nullptr);
      if (indicator == nullptr) {
        indicator = new PhoneEdgeIndicator();
        m_indicators.insert(key, indicator);
      }
      placeEdgeIndicator(indicator, command->geometry, command->side, command->indicatorMode);
      return;
    }
    if (command->cmd == QLatin1String("hide")) {
      m_wanted.remove(command->phoneId);
      m_blurSentAt.remove(command->phoneId);
      if (auto *bezel = m_bezels.value(command->phoneId, nullptr)) {
        bezel->hide();
      }
      return;
    }
    if (command->cmd != QLatin1String("show") && command->cmd != QLatin1String("update")) {
      return;
    }
    auto *bezel = m_bezels.value(command->phoneId, nullptr);
    if (bezel == nullptr) {
      bezel = new PhoneBezel(command->phoneId, false);
      m_bezels.insert(command->phoneId, bezel);
      wire(bezel);
    }
    const auto previous = m_commands.value(command->phoneId);
    const bool first = !m_commands.contains(command->phoneId);
    if (first || !sameBezelHelperTheme(previous, *command)) {
      applyHelperTheme(bezel, *command);
    }
    bezel->setDisplayName(command->title);
    bezel->setPinned(command->pinned);
    bezel->setMuted(command->muted);
    bezel->setBattery(command->battery, command->batteryCharging);
    bezel->setHideMode(command->hideMode, command->autoHideDelayMs);
    const bool wasVisible = bezel->isVisible();
    if (!bezel->windowFlags().testFlag(Qt::WindowStaysOnTopHint)) {
      bezel->setWindowFlag(Qt::WindowStaysOnTopHint, true);
    }
    const bool appsChanged = previous.apps != command->apps;
    if (appsChanged) {
      bezel->setApps(command->apps);
    }
    m_titles.insert(command->phoneId, command->phoneTitle);
    const bool popupClosed = previous.popupOpen && !command->popupOpen;
    const bool leftPin = phoneHideModeLeftPin(previous.hideMode, command->hideMode);
    m_commands.insert(command->phoneId, *command);
    const bool showCommand = command->cmd == QLatin1String("show");
    if (showCommand) {
      m_wanted.insert(command->phoneId);
      m_shownAt.insert(command->phoneId, QDateTime::currentMSecsSinceEpoch());
      m_blurSentAt.remove(command->phoneId);
    }
    if ((popupClosed || leftPin) && m_wanted.contains(command->phoneId)) {
      const qint64 now = QDateTime::currentMSecsSinceEpoch();
      m_shownAt.insert(command->phoneId, now);
      m_popupClosedAt.insert(command->phoneId, now);
      m_pointerOutsideMs.insert(command->phoneId, 0);
      m_blurSentAt.remove(command->phoneId);
    }
    if (!showCommand && !wasVisible) {
      return;
    }
    if (m_wanted.contains(command->phoneId) && (showCommand || wasVisible)) {
      const QRect nativeAnchor = command->video.isValid() ? command->video : command->geometry;
      const auto screens = currentXcbScreens();
      const QRect logical = compactHelperGeometry(bezel, *command, screens);
      const QRect previousLogical = bezel->geometry();
      m_bezelNative.insert(command->phoneId, qtLogicalRectToXwaylandNative(logical, screens, nativeAnchor));
      if (showCommand || !wasVisible || previousLogical != logical) {
        placeHelperBezel(bezel, logical, nativeAnchor);
      }
    }
  }

  void watchFocus()
  {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const quintptr active = activeDesktopWindow();
    for (auto it = m_bezels.begin(); it != m_bezels.end(); ++it) {
      auto *bezel = it.value();
      if (bezel == nullptr || !m_wanted.contains(it.key())) {
        continue;
      }
      const bool restoreGrace = phoneFocusRestoreGraceActive(now, m_popupClosedAt.value(it.key(), 0));
      const bool grace = now - m_shownAt.value(it.key(), 0) < phoneShowGraceMs() || restoreGrace;
      const QString needle = m_titles.value(it.key(), scrcpyWindowMatch(it.key()));
      const bool phoneActive = active != 0 && desktopWindowTitleContains(active, needle);
      const auto command = m_commands.value(it.key());
      const bool optionsOpen = bezel->optionsOpen();
      const bool popupOpen = phonePopupKeepsFocus(command.popupOpen || optionsOpen);
      const QRect nativeAnchor = command.video.isValid() ? command.video : command.geometry;
      const auto screens = currentXcbScreens();
      const QRect bezelNative = m_bezelNative.value(it.key(), command.geometry);
      QRect optionsNative;
      if (optionsOpen && bezel->optionsFrameGeometry().isValid()) {
        optionsNative = qtLogicalRectToXwaylandNative(bezel->optionsFrameGeometry(), screens, nativeAnchor);
      }
      const quintptr bezelWin = bezel->isVisible() ? static_cast<quintptr>(bezel->winId()) : 0;
      const auto bezelSample = sampleBezelDesktop(bezelWin, bezel->optionsWinId(), bezelNative, optionsNative, active);
      const auto groupSample = sampleHelperGroup(active);
      BezelDesktopSample sample = groupSample;
      sample.bezelOrChildFocused = bezelSample.bezelOrChildFocused || groupSample.bezelOrChildFocused;
      sample.activeWindowIsBezelOrChild =
          bezelSample.activeWindowIsBezelOrChild || groupSample.activeWindowIsBezelOrChild;
      const bool interaction = phoneBezelInteractionActive(
                                   sample.pointerInBezel, sample.pointerInOptions, sample.buttonPressedOnBezel,
                                   sample.bezelOrChildFocused, sample.activeWindowIsBezelOrChild, optionsOpen
                               ) ||
                               popupOpen;
      const bool bezelActive = interaction || (bezel->isVisible() && bezelWin == active);
      if ((optionsOpen || popupOpen) && !bezel->isVisible()) {
        const QRect logical = compactHelperGeometry(bezel, command, screens);
        m_bezelNative.insert(it.key(), qtLogicalRectToXwaylandNative(logical, screens, nativeAnchor));
        placeHelperBezel(bezel, logical, nativeAnchor);
      }
      if (phoneHideModeKeepsVisible(command.hideMode) || popupOpen) {
        m_blurSentAt.remove(it.key());
        continue;
      }
      if (phoneHideModeHidesOnPointerLeave(command.hideMode)) {
        const QPoint pointer = desktopPointerPosition();
        const bool inside = (phoneActive && command.video.contains(pointer)) || sample.pointerInBezel ||
                            sample.pointerInOptions || restoreGrace;
        int outsideMs = m_pointerOutsideMs.value(it.key(), 0);
        if (advancePhonePointerLeave(inside, popupOpen, command.autoHideDelayMs, 120, outsideMs)) {
          const auto again = sampleHelperGroup(active);
          const QPoint latest = desktopPointerPosition();
          const bool stillInside =
              (phoneActive && command.video.contains(latest)) || again.pointerInBezel || again.pointerInOptions ||
              bezel->optionsOpen() || command.popupOpen ||
              phoneFocusRestoreGraceActive(QDateTime::currentMSecsSinceEpoch(), m_popupClosedAt.value(it.key(), 0));
          if (!stillInside && phoneBlurMayResend(now, m_blurSentAt.value(it.key(), 0))) {
            if (phoneHelperHidesBezelOnBlur()) {
              bezel->hide();
            }
            BezelHelperEvent blur;
            blur.event = QStringLiteral("action");
            blur.phoneId = it.key();
            blur.action = QStringLiteral("blur");
            writeEvent(blur);
            m_blurSentAt.insert(it.key(), now);
            outsideMs = 0;
          }
        }
        m_pointerOutsideMs.insert(it.key(), outsideMs);
        continue;
      }
      if (phoneBezelKeepsFocus(grace, bezelActive, phoneActive || popupOpen)) {
        m_blurSentAt.remove(it.key());
        if (!bezel->isVisible() && (phoneActive || interaction)) {
          m_shownAt.insert(it.key(), now);
          const QRect logical = compactHelperGeometry(bezel, command, screens);
          m_bezelNative.insert(it.key(), qtLogicalRectToXwaylandNative(logical, screens, nativeAnchor));
          placeHelperBezel(bezel, logical, nativeAnchor);
        }
        continue;
      }
      const auto again = sampleHelperGroup(activeDesktopWindow());
      if (phoneBezelInteractionActive(
              again.pointerInBezel, again.pointerInOptions, again.buttonPressedOnBezel, again.bezelOrChildFocused,
              again.activeWindowIsBezelOrChild, bezel->optionsOpen()
          ) ||
          command.popupOpen ||
          phoneFocusRestoreGraceActive(QDateTime::currentMSecsSinceEpoch(), m_popupClosedAt.value(it.key(), 0))) {
        continue;
      }
      if (!phoneBlurMayResend(now, m_blurSentAt.value(it.key(), 0))) {
        continue;
      }
      if (phoneHelperHidesBezelOnBlur()) {
        bezel->hide();
      }
      BezelHelperEvent blur;
      blur.event = QStringLiteral("action");
      blur.phoneId = it.key();
      blur.action = QStringLiteral("blur");
      writeEvent(blur);
      m_blurSentAt.insert(it.key(), now);
    }
  }

  void wire(PhoneBezel *bezel)
  {
    const auto phoneId = bezel->phoneId();
    connect(bezel, &PhoneBezel::hideOptionsChanged, this, [phoneId](const QString &, const QString &mode, int delayMs) {
      BezelHelperEvent event;
      event.event = QStringLiteral("action");
      event.phoneId = phoneId;
      event.action = QStringLiteral("options");
      event.hideMode = mode;
      event.autoHideDelayMs = delayMs;
      writeEvent(event);
    });
    connect(bezel, &PhoneBezel::optionsOpenChanged, this, [this, phoneId](const QString &, bool open) {
      BezelHelperEvent event;
      event.event = QStringLiteral("action");
      event.phoneId = phoneId;
      event.action = QStringLiteral("options_open");
      event.flag = open;
      writeEvent(event);
      if (!open) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        m_shownAt.insert(phoneId, now);
        m_popupClosedAt.insert(phoneId, now);
        BezelHelperEvent restore;
        restore.event = QStringLiteral("action");
        restore.phoneId = phoneId;
        restore.action = QStringLiteral("focus_phone");
        writeEvent(restore);
      }
    });
    connect(bezel, &PhoneBezel::pinToggled, this, [phoneId](const QString &, bool pinned) {
      BezelHelperEvent event;
      event.event = QStringLiteral("action");
      event.phoneId = phoneId;
      event.action = QStringLiteral("pin");
      event.flag = pinned;
      writeEvent(event);
    });
    connect(bezel, &PhoneBezel::keyRequested, this, [phoneId](const QString &, PhoneKey key) {
      BezelHelperEvent event;
      event.event = QStringLiteral("action");
      event.phoneId = phoneId;
      event.action = QStringLiteral("key");
      event.key = phoneKeyName(key);
      writeEvent(event);
    });
    connect(bezel, &PhoneBezel::clipboardRequested, this, [phoneId](const QString &) {
      BezelHelperEvent event;
      event.event = QStringLiteral("action");
      event.phoneId = phoneId;
      event.action = QStringLiteral("clipboard");
      writeEvent(event);
    });
    connect(bezel, &PhoneBezel::pasteRequested, this, [phoneId](const QString &) {
      BezelHelperEvent event;
      event.event = QStringLiteral("action");
      event.phoneId = phoneId;
      event.action = QStringLiteral("paste");
      writeEvent(event);
    });
    connect(bezel, &PhoneBezel::hideRequested, this, [phoneId](const QString &) {
      BezelHelperEvent event;
      event.event = QStringLiteral("action");
      event.phoneId = phoneId;
      event.action = QStringLiteral("hide");
      writeEvent(event);
    });
    connect(bezel, &PhoneBezel::muteToggled, this, [phoneId](const QString &, bool muted) {
      BezelHelperEvent event;
      event.event = QStringLiteral("action");
      event.phoneId = phoneId;
      event.action = QStringLiteral("mute");
      event.flag = muted;
      writeEvent(event);
    });
    connect(bezel, &PhoneBezel::appsRequested, this, [phoneId](const QString &) {
      BezelHelperEvent event;
      event.event = QStringLiteral("action");
      event.phoneId = phoneId;
      event.action = QStringLiteral("apps");
      writeEvent(event);
    });
    connect(bezel, &PhoneBezel::appLaunchRequested, this, [phoneId](const QString &, const QString &packageName) {
      BezelHelperEvent event;
      event.event = QStringLiteral("action");
      event.phoneId = phoneId;
      event.action = QStringLiteral("launch");
      event.packageName = packageName;
      writeEvent(event);
    });
    connect(bezel, &PhoneBezel::filesDropped, this, [phoneId](const QString &, const QStringList &paths) {
      BezelHelperEvent event;
      event.event = QStringLiteral("action");
      event.phoneId = phoneId;
      event.action = QStringLiteral("drop");
      event.paths = paths;
      writeEvent(event);
    });
  }

  QSocketNotifier *m_input = nullptr;
  QTimer *m_focusTimer = nullptr;
  QByteArray m_pending;
  QHash<QString, PhoneBezel *> m_bezels;
  QHash<QString, BezelHelperCommand> m_commands;
  QHash<QString, QString> m_titles;
  QHash<QString, qint64> m_shownAt;
  QHash<QString, qint64> m_popupClosedAt;
  QHash<QString, QRect> m_bezelNative;
  QHash<QString, int> m_pointerOutsideMs;
  QSet<QString> m_wanted;
  QHash<QString, qint64> m_blurSentAt;
  QHash<QString, PhoneEdgeIndicator *> m_indicators;
};

} // namespace

int runPhoneBezelHelper()
{
#if !defined(Q_OS_UNIX)
  return 1;
#else
  QApplication::setQuitOnLastWindowClosed(false);
  BezelHelperSession session;
  return QApplication::exec();
#endif
}

} // namespace deskflow::phone

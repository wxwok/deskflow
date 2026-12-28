/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/phone/PhoneBezelHelper.h"

#include "gui/phone/PhoneBezel.h"
#include "gui/phone/PhoneBezelProtocol.h"

#include <QApplication>
#include <QGuiApplication>
#include <QHash>
#include <QScreen>
#include <QSocketNotifier>
#include <QTextStream>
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

void placeHelperBezel(PhoneBezel *bezel, const QRect &nativeRect)
{
  if (bezel == nullptr || !nativeRect.isValid()) {
    return;
  }
  const auto screens = currentXcbScreens();
  const QRect logical = mapXwaylandNativeRectToQtLogical(nativeRect, screens);
  const int screenIndex = xcbScreenIndexForNativeRect(nativeRect, screens);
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
    if (command->cmd == QLatin1String("hide")) {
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
    bezel->setDisplayName(command->title);
    bezel->setPinned(command->pinned);
    bezel->setMuted(command->muted);
    bezel->setBattery(command->battery);
    bezel->setApps(command->apps);
    if (command->cmd == QLatin1String("show") || bezel->isVisible()) {
      placeHelperBezel(bezel, command->geometry);
    }
  }

  void wire(PhoneBezel *bezel)
  {
    const auto phoneId = bezel->phoneId();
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
  QByteArray m_pending;
  QHash<QString, PhoneBezel *> m_bezels;
};

} // namespace

int runPhoneBezelHelper()
{
#if !defined(Q_OS_UNIX)
  return 1;
#else
  BezelHelperSession session;
  return QApplication::exec();
#endif
}

} // namespace deskflow::phone

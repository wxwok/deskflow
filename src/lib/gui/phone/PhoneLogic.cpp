/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/phone/PhoneTypes.h"

#include <QColor>
#include <QFile>
#include <QHostAddress>
#include <QPalette>
#include <QRegularExpression>
#include <QStringList>

#if defined(Q_OS_UNIX)
#include <signal.h>
#include <unistd.h>
#endif
#if defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include <algorithm>
#include <cmath>
#include <limits>

namespace deskflow::phone {

namespace {

constexpr int kEdgeTouchTolerance = 8;
constexpr int kMinimumFreeSpan = 32;

QStringList tokensOf(const QString &line)
{
  return line.simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
}

QString field(const QStringList &tokens, const QString &key)
{
  const auto prefix = key + QLatin1Char(':');
  for (const auto &token : tokens) {
    if (token.startsWith(prefix)) {
      return token.mid(prefix.size());
    }
  }
  return {};
}

QString embeddedAdbSerial(const QString &serial)
{
  static const QRegularExpression pattern(QStringLiteral("^adb-([A-Za-z0-9]+)"));
  const auto match = pattern.match(serial);
  return match.hasMatch() ? match.captured(1) : QString();
}

bool isIpEndpoint(const QString &serial)
{
  QString host = serial;
  int port = -1;
  if (serial.startsWith(QLatin1Char('['))) {
    const auto close = serial.indexOf(QLatin1Char(']'));
    if (close < 2 || close + 1 >= serial.size() || serial.at(close + 1) != QLatin1Char(':')) {
      return false;
    }
    host = serial.mid(1, close - 1);
    bool portOk = false;
    port = serial.mid(close + 2).toInt(&portOk);
    if (!portOk) {
      return false;
    }
  } else {
    const auto colon = serial.lastIndexOf(QLatin1Char(':'));
    if (colon <= 0 || colon == serial.size() - 1) {
      return false;
    }
    host = serial.left(colon);
    bool portOk = false;
    port = serial.mid(colon + 1).toInt(&portOk);
    if (!portOk) {
      return false;
    }
  }
  if (port < 1 || port > 65535) {
    return false;
  }
  return !QHostAddress(host).isNull();
}

QString groupId(const AdbDeviceLine &line, const QHash<QString, QString> &serialByEndpoint)
{
  if (const auto embedded = embeddedAdbSerial(line.serial); !embedded.isEmpty()) {
    return embedded;
  }
  if (const auto known = serialByEndpoint.value(line.serial); !known.isEmpty()) {
    return known;
  }
  return line.serial;
}

QRect layoutRect(const LayoutScreen &screen)
{
  return layoutScreenRect(screen);
}

struct Range
{
  int begin = 0;
  int end = 0;
};

QList<Range> subtractRange(Range source, const QList<Range> &blocked)
{
  QList<Range> pieces{source};
  for (const auto &block : blocked) {
    QList<Range> next;
    for (const auto &piece : pieces) {
      if (block.end <= piece.begin || block.begin >= piece.end) {
        next.append(piece);
        continue;
      }
      if (block.begin > piece.begin) {
        next.append(Range{piece.begin, block.begin});
      }
      if (block.end < piece.end) {
        next.append(Range{block.end, piece.end});
      }
    }
    pieces = next;
  }
  return pieces;
}

bool overlap1D(int a0, int a1, int b0, int b1, int &begin, int &end)
{
  begin = std::max(a0, b0);
  end = std::min(a1, b1);
  return end > begin;
}

int gapOnSide(const QRect &server, const QRect &other, ScreenEdge side)
{
  switch (side) {
  case ScreenEdge::Right:
    return other.left() - (server.left() + server.width());
  case ScreenEdge::Left:
    return server.left() - (other.left() + other.width());
  case ScreenEdge::Bottom:
    return other.top() - (server.top() + server.height());
  case ScreenEdge::Top:
    return server.top() - (other.top() + other.height());
  }
  return 1000000;
}

bool spansTouch(const QRect &server, const QRect &other, ScreenEdge side, int &begin, int &end)
{
  if (std::abs(gapOnSide(server, other, side)) > kEdgeTouchTolerance) {
    return false;
  }
  if (side == ScreenEdge::Left || side == ScreenEdge::Right) {
    return overlap1D(
        server.top(), server.top() + server.height(), other.top(), other.top() + other.height(), begin, end
    );
  }
  return overlap1D(
      server.left(), server.left() + server.width(), other.left(), other.left() + other.width(), begin, end
  );
}

QString shellSingleQuote(const QString &text)
{
  QString escaped = text;
  escaped.replace(QLatin1Char('\''), QStringLiteral("'\\''"));
  return QStringLiteral("'") + escaped + QStringLiteral("'");
}

bool packageNameOk(const QString &packageName)
{
  static const QRegularExpression pattern(QStringLiteral("^[A-Za-z][A-Za-z0-9_]*(\\.[A-Za-z0-9_]+)+$"));
  return pattern.match(packageName).hasMatch();
}

} // namespace

QList<AdbDeviceLine> parseAdbDevices(const QString &text)
{
  QList<AdbDeviceLine> lines;
  const auto rows = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
  for (const auto &row : rows) {
    const auto tokens = tokensOf(row);
    if (tokens.size() < 2 || tokens.at(0) == QLatin1String("List")) {
      continue;
    }
    AdbDeviceLine line;
    line.serial = tokens.at(0);
    line.state = tokens.at(1);
    line.model = field(tokens, QStringLiteral("model")).replace(QLatin1Char('_'), QLatin1Char(' '));
    line.product = field(tokens, QStringLiteral("product"));
    line.usb = field(tokens, QStringLiteral("usb")).isEmpty() == false;
    if (!line.usb) {
      for (const auto &token : tokens) {
        if (token.startsWith(QLatin1String("usb:"))) {
          line.usb = true;
          break;
        }
      }
    }
    lines.append(line);
  }
  return lines;
}

QList<ResolvedDevice> resolveDevices(const QString &adbDevicesText, const QHash<QString, QString> &serialByEndpoint)
{
  struct Group
  {
    ResolvedDevice device;
    QList<AdbDeviceLine> lines;
  };
  QList<Group> groups;
  auto findGroup = [&](const QString &id) -> Group * {
    for (auto &group : groups) {
      if (group.device.id == id) {
        return &group;
      }
    }
    return nullptr;
  };

  for (const auto &line : parseAdbDevices(adbDevicesText)) {
    const auto id = groupId(line, serialByEndpoint);
    auto *group = findGroup(id);
    if (group == nullptr) {
      Group created;
      created.device.id = id;
      groups.append(created);
      group = &groups.last();
    }
    group->lines.append(line);
    if (group->device.model.isEmpty()) {
      group->device.model = line.model;
    }
    if (!line.model.isEmpty()) {
      group->device.label = line.model;
    }
  }

  QList<ResolvedDevice> resolved;
  for (auto &group : groups) {
    const AdbDeviceLine *usbReady = nullptr;
    const AdbDeviceLine *wirelessReady = nullptr;
    QString detail;
    for (const auto &line : group.lines) {
      const bool ready = line.state == QLatin1String("device");
      const bool wireless = !line.usb || isIpEndpoint(line.serial) || !embeddedAdbSerial(line.serial).isEmpty();
      if (ready && line.usb && usbReady == nullptr) {
        usbReady = &line;
      }
      if (ready && wireless && wirelessReady == nullptr) {
        wirelessReady = &line;
      }
      if (detail.isEmpty() || line.state == QLatin1String("device")) {
        detail = line.state;
      }
    }
    group.device.usb = usbReady != nullptr;
    group.device.wireless = wirelessReady != nullptr;
    group.device.online = group.device.usb || group.device.wireless;
    group.device.stateDetail = detail;
    if (usbReady != nullptr) {
      group.device.scrcpySerial = usbReady->serial;
    } else if (wirelessReady != nullptr) {
      group.device.scrcpySerial = wirelessReady->serial;
    }
    if (group.device.label.isEmpty()) {
      group.device.label = group.device.id;
    }
    resolved.append(group.device);
  }
  std::sort(resolved.begin(), resolved.end(), [](const ResolvedDevice &left, const ResolvedDevice &right) {
    return left.id < right.id;
  });
  return resolved;
}

LinkDecision decideLink(bool usbReady, bool wirelessReady)
{
  LinkDecision decision;
  decision.online = usbReady || wirelessReady;
  decision.writeDisabled = false;
  return decision;
}

bool isPrivateLanHost(const QString &host)
{
  const QHostAddress address(host.trimmed());
  if (address.isNull() || address.isLoopback() || address.isMulticast()) {
    return false;
  }
  if (address.protocol() == QAbstractSocket::IPv4Protocol) {
    const quint32 ip = address.toIPv4Address();
    const auto inPrefix = [ip](quint32 base, int bits) {
      const quint32 mask = bits == 0 ? 0 : (0xFFFFFFFFu << (32 - bits));
      return (ip & mask) == (base & mask);
    };
    return inPrefix(0x0A000000u, 8) || inPrefix(0xAC100000u, 12) || inPrefix(0xC0A80000u, 16) ||
           inPrefix(0xA9FE0000u, 16);
  }
  if (address.protocol() == QAbstractSocket::IPv6Protocol) {
    const auto bytes = address.toIPv6Address();
    const unsigned first = bytes[0];
    const unsigned second = bytes[1];
    const bool uniqueLocal = (first & 0xFE) == 0xFC;
    const bool linkLocal = first == 0xFE && (second & 0xC0) == 0x80;
    return uniqueLocal || linkLocal;
  }
  return false;
}

QString adbHostPort(const QString &host, int port)
{
  const auto trimmed = host.trimmed();
  const QHostAddress address(trimmed);
  if (address.protocol() == QAbstractSocket::IPv6Protocol) {
    return QStringLiteral("[%1]:%2").arg(trimmed).arg(port);
  }
  return QStringLiteral("%1:%2").arg(trimmed).arg(port);
}

PairPlan planWirelessPair(const QString &host, int pairPort, const QString &code, int connectPort)
{
  PairPlan plan;
  const auto trimmedHost = host.trimmed();
  const auto trimmedCode = code.trimmed();
  if (!isPrivateLanHost(trimmedHost)) {
    plan.error = QStringLiteral("wireless-adb-not-lan");
    return plan;
  }
  if (pairPort < 1 || pairPort > 65535 || connectPort < 1 || connectPort > 65535) {
    plan.error = QStringLiteral("wireless-adb-bad-port");
    return plan;
  }
  if (trimmedCode.isEmpty()) {
    plan.error = QStringLiteral("wireless-adb-missing-code");
    return plan;
  }
  plan.ok = true;
  plan.pairArgs = {QStringLiteral("pair"), adbHostPort(trimmedHost, pairPort), trimmedCode};
  plan.connectArgs = {QStringLiteral("connect"), adbHostPort(trimmedHost, connectPort)};
  return plan;
}

QList<PhoneDisplay> parseListDisplays(const QString &text)
{
  QList<PhoneDisplay> displays;
  const auto rows = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
  static const QRegularExpression sizePattern(QStringLiteral("(\\d{2,5})x(\\d{2,5})"));
  static const QRegularExpression idPattern(QStringLiteral("(?:display[-_ ]?id[=:]\\s*)?(\\d+)"));
  for (const auto &row : rows) {
    const auto size = sizePattern.match(row);
    if (!size.hasMatch()) {
      continue;
    }
    PhoneDisplay display;
    display.width = size.captured(1).toInt();
    display.height = size.captured(2).toInt();
    const auto id = idPattern.match(row);
    display.id = id.hasMatch() ? id.captured(1).toInt() : displays.size();
    const auto lowered = row.toLower();
    display.current = row.contains(QLatin1Char('*')) || lowered.contains(QLatin1String("current")) ||
                      lowered.contains(QLatin1String("(on)")) || lowered.contains(QLatin1String(" active"));
    if (display.width > 0 && display.height > 0) {
      displays.append(display);
    }
  }
  return displays;
}

PhoneDisplay selectLogicalDisplay(const QList<PhoneDisplay> &displays)
{
  const PhoneDisplay *chosen = nullptr;
  for (const auto &display : displays) {
    if (!display.current) {
      continue;
    }
    if (chosen == nullptr || display.width * display.height > chosen->width * chosen->height) {
      chosen = &display;
    }
  }
  if (chosen == nullptr) {
    for (const auto &display : displays) {
      if (chosen == nullptr || display.width * display.height > chosen->width * chosen->height) {
        chosen = &display;
      }
    }
  }
  return chosen == nullptr ? PhoneDisplay{} : *chosen;
}

QSize parseWmSize(const QString &text)
{
  static const QRegularExpression pattern(QStringLiteral("(\\d{2,5})x(\\d{2,5})"));
  QSize physical;
  QSize overrideSize;
  const auto rows = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
  for (const auto &row : rows) {
    const auto match = pattern.match(row);
    if (!match.hasMatch()) {
      continue;
    }
    const QSize size(match.captured(1).toInt(), match.captured(2).toInt());
    if (row.contains(QLatin1String("Override"), Qt::CaseInsensitive)) {
      overrideSize = size;
    } else {
      physical = size;
    }
  }
  if (overrideSize.isValid()) {
    return overrideSize;
  }
  return physical;
}

SizeUpdate applySizeInPlace(int originX, int originY, int width, int height, const QSize &next)
{
  SizeUpdate update;
  update.originX = originX;
  update.originY = originY;
  update.width = width;
  update.height = height;
  if (!next.isValid() || next.width() < 1 || next.height() < 1) {
    return update;
  }
  update.changed = next.width() != width || next.height() != height;
  update.width = next.width();
  update.height = next.height();
  return update;
}

bool parseBatteryCharging(const QString &dumpsys)
{
  static const QRegularExpression pattern(QStringLiteral("(?m)^\\s*status:\\s*(\\d+)\\s*$"));
  const auto match = pattern.match(dumpsys);
  if (!match.hasMatch()) {
    return false;
  }
  const int status = match.captured(1).toInt();
  return status == 2 || status == 5;
}

int parseBatteryPercent(const QString &dumpsys)
{
  static const QRegularExpression pattern(QStringLiteral("(?m)^\\s*level:\\s*(\\d{1,3})\\s*$"));
  const auto match = pattern.match(dumpsys);
  if (!match.hasMatch()) {
    return -1;
  }
  const int level = match.captured(1).toInt();
  return level >= 0 && level <= 100 ? level : -1;
}

QList<PhoneApp> parseLauncherPackages(const QString &text)
{
  QList<PhoneApp> apps;
  const auto rows = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
  static const QRegularExpression packageLine(QStringLiteral("^package:(\\S+)$"));
  for (const auto &row : rows) {
    const auto trimmed = row.trimmed();
    const auto packaged = packageLine.match(trimmed);
    PhoneApp app;
    if (packaged.hasMatch()) {
      app.packageName = packaged.captured(1);
      app.label = app.packageName;
    } else {
      const auto parts = trimmed.split(QLatin1Char(' '), Qt::SkipEmptyParts);
      if (parts.isEmpty() || !packageNameOk(parts.at(0))) {
        continue;
      }
      app.packageName = parts.at(0);
      app.label = parts.size() > 1 ? parts.mid(1).join(QLatin1Char(' ')) : app.packageName;
    }
    if (!packageNameOk(app.packageName)) {
      continue;
    }
    bool duplicate = false;
    for (const auto &existing : apps) {
      if (existing.packageName == app.packageName) {
        duplicate = true;
        break;
      }
    }
    if (!duplicate) {
      apps.append(app);
    }
  }
  std::sort(apps.begin(), apps.end(), [](const PhoneApp &left, const PhoneApp &right) {
    return left.label.localeAwareCompare(right.label) < 0;
  });
  return apps;
}

QList<PhoneApp> parseScrcpyApps(const QString &text)
{
  QList<PhoneApp> userApps;
  QList<PhoneApp> systemApps;
  const auto rows = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
  for (const auto &row : rows) {
    const auto trimmed = row.trimmed();
    const bool userApp = trimmed.startsWith(QLatin1String("- "));
    const bool systemApp = trimmed.startsWith(QLatin1String("* "));
    if (!userApp && !systemApp) {
      continue;
    }
    const auto body = trimmed.mid(2).trimmed();
    const int split = body.lastIndexOf(QLatin1Char(' '));
    if (split <= 0) {
      continue;
    }
    PhoneApp app;
    app.packageName = body.mid(split + 1).trimmed();
    app.label = body.left(split).trimmed();
    if (!packageNameOk(app.packageName) || !app.packageName.contains(QLatin1Char('.'))) {
      continue;
    }
    if (app.label.isEmpty()) {
      app.label = app.packageName;
    }
    auto &target = userApp ? userApps : systemApps;
    bool duplicate = false;
    for (const auto &existing : target) {
      if (existing.packageName == app.packageName) {
        duplicate = true;
        break;
      }
    }
    if (!duplicate) {
      target.append(app);
    }
  }
  const auto byLabel = [](const PhoneApp &left, const PhoneApp &right) {
    return left.label.localeAwareCompare(right.label) < 0;
  };
  std::sort(userApps.begin(), userApps.end(), byLabel);
  std::sort(systemApps.begin(), systemApps.end(), byLabel);
  userApps.append(systemApps);
  return userApps;
}

QList<PhoneApp> upgradePinnedAppLabels(QList<PhoneApp> pinned, const QList<PhoneApp> &available)
{
  for (auto &pin : pinned) {
    for (const auto &app : available) {
      if (app.packageName != pin.packageName || app.label.isEmpty()) {
        continue;
      }
      if (pin.label.isEmpty() || pin.label == pin.packageName || pin.label != app.label) {
        pin.label = app.label;
      }
      break;
    }
  }
  return pinned;
}

PlacedOrigin placeBelowExisting(const QList<QRect> &existing, int width, int height, int gap)
{
  PlacedOrigin origin;
  if (width < 1) {
    width = 1;
  }
  if (height < 1) {
    height = 1;
  }
  if (existing.isEmpty()) {
    return origin;
  }
  QRect bounds = existing.first();
  for (const auto &rect : existing) {
    bounds = bounds.united(rect);
  }
  origin.x = bounds.center().x() - width / 2;
  origin.y = bounds.y() + bounds.height() + std::max(1, gap);
  return origin;
}

QRect layoutScreenRect(const LayoutScreen &screen)
{
  if (screen.hasLayout) {
    return {screen.layoutX, screen.layoutY, screen.local.width(), screen.local.height()};
  }
  return {
      screen.originX + screen.local.x(), screen.originY + screen.local.y(), screen.local.width(), screen.local.height()
  };
}

LayoutScreen layoutScreenFromMonitor(
    const QString &computer, bool server, int originX, int originY, const QString &monitorName, const QRect &osLocal,
    const QRect &layoutRect
)
{
  LayoutScreen screen;
  screen.computer = computer;
  screen.monitorName = monitorName;
  screen.server = server;
  screen.originX = originX;
  screen.originY = originY;
  screen.local = osLocal;
  screen.layoutX = layoutRect.x();
  screen.layoutY = layoutRect.y();
  screen.hasLayout = true;
  return screen;
}

QList<HotEdge> hotEdges(const QList<LayoutScreen> &screens, const QList<PhoneLayoutItem> &phones)
{
  QList<HotEdge> edges;
  const ScreenEdge sides[] = {ScreenEdge::Left, ScreenEdge::Right, ScreenEdge::Top, ScreenEdge::Bottom};
  for (const auto &phone : phones) {
    if (!phone.placed || !phone.online || phone.width < 1 || phone.height < 1) {
      continue;
    }
    const QRect phoneRect(phone.originX, phone.originY, phone.width, phone.height);
    for (const auto &screen : screens) {
      if (!screen.server || screen.local.width() < 1 || screen.local.height() < 1) {
        continue;
      }
      const QRect server = layoutRect(screen);
      for (const auto side : sides) {
        int begin = 0;
        int end = 0;
        if (!spansTouch(server, phoneRect, side, begin, end)) {
          continue;
        }
        QList<Range> blocked;
        for (const auto &other : screens) {
          // Offline and disabled computers stay in the layout, but they do not own switch edges.
          if (other.server || !other.online || other.disabled || other.local.width() < 1 || other.local.height() < 1) {
            continue;
          }
          int otherBegin = 0;
          int otherEnd = 0;
          if (spansTouch(server, layoutRect(other), side, otherBegin, otherEnd)) {
            blocked.append(Range{otherBegin, otherEnd});
          }
        }
        const auto free = subtractRange(Range{begin, end}, blocked);
        const Range *best = nullptr;
        for (const auto &piece : free) {
          if (piece.end - piece.begin < kMinimumFreeSpan) {
            continue;
          }
          if (best == nullptr || piece.end - piece.begin > best->end - best->begin) {
            best = &piece;
          }
        }
        if (best == nullptr) {
          continue;
        }
        HotEdge edge;
        edge.phoneId = phone.id;
        edge.monitorName = screen.monitorName;
        edge.side = side;
        edge.serverOriginX = screen.originX;
        edge.serverOriginY = screen.originY;
        edge.layoutX = server.x();
        edge.layoutY = server.y();
        edge.monitorX = screen.local.x();
        edge.monitorY = screen.local.y();
        edge.monitorWidth = screen.local.width();
        edge.monitorHeight = screen.local.height();
        edge.phoneOriginX = phone.originX;
        edge.phoneOriginY = phone.originY;
        edge.phoneWidth = phone.width;
        edge.phoneHeight = phone.height;
        if (side == ScreenEdge::Left || side == ScreenEdge::Right) {
          edge.alongBegin = screen.local.y() + (best->begin - server.y());
          edge.alongEnd = screen.local.y() + (best->end - server.y());
          edge.edgePosition = side == ScreenEdge::Left ? screen.local.x() : screen.local.x() + screen.local.width() - 1;
        } else {
          edge.alongBegin = screen.local.x() + (best->begin - server.x());
          edge.alongEnd = screen.local.x() + (best->end - server.x());
          edge.edgePosition = side == ScreenEdge::Top ? screen.local.y() : screen.local.y() + screen.local.height() - 1;
        }
        edges.append(edge);
      }
    }
  }
  return edges;
}

namespace {

ScreenEdge oppositeEdge(ScreenEdge side)
{
  switch (side) {
  case ScreenEdge::Left:
    return ScreenEdge::Right;
  case ScreenEdge::Right:
    return ScreenEdge::Left;
  case ScreenEdge::Top:
    return ScreenEdge::Bottom;
  case ScreenEdge::Bottom:
    return ScreenEdge::Top;
  }
  return ScreenEdge::Left;
}

bool computerTouchesPhone(
    const LayoutScreen &screen, const QRect &phoneRect, ScreenEdge phoneSide, int &begin, int &end
)
{
  const QRect rect = layoutRect(screen);
  return spansTouch(rect, phoneRect, phoneSide, begin, end) && end - begin >= kMinimumFreeSpan;
}

} // namespace

QList<PhoneBridge> phoneBridges(const QList<LayoutScreen> &screens, const QList<PhoneLayoutItem> &phones)
{
  QList<PhoneBridge> bridges;
  const ScreenEdge sides[] = {ScreenEdge::Left, ScreenEdge::Right, ScreenEdge::Top, ScreenEdge::Bottom};
  for (const auto &phone : phones) {
    if (!phone.placed || !phone.online || phone.width < 1 || phone.height < 1) {
      continue;
    }
    const QRect phoneRect(phone.originX, phone.originY, phone.width, phone.height);
    for (const auto sideOnA : sides) {
      int beginA = 0;
      int endA = 0;
      const LayoutScreen *server = nullptr;
      for (const auto &screen : screens) {
        if (!screen.server || screen.local.width() < 1 || screen.local.height() < 1) {
          continue;
        }
        if (computerTouchesPhone(screen, phoneRect, sideOnA, beginA, endA)) {
          server = &screen;
          break;
        }
      }
      if (server == nullptr) {
        continue;
      }
      const ScreenEdge sideOnB = oppositeEdge(sideOnA);
      int beginB = 0;
      int endB = 0;
      const LayoutScreen *remote = nullptr;
      for (const auto &screen : screens) {
        if (screen.server || !screen.online || screen.disabled || screen.local.width() < 1 ||
            screen.local.height() < 1) {
          continue;
        }
        if (computerTouchesPhone(screen, phoneRect, sideOnB, beginB, endB)) {
          remote = &screen;
          break;
        }
      }
      if (remote == nullptr) {
        continue;
      }
      const int overlapBegin = std::max(beginA, beginB);
      const int overlapEnd = std::min(endA, endB);
      if (overlapEnd - overlapBegin < kMinimumFreeSpan) {
        continue;
      }
      PhoneBridge bridge;
      bridge.phoneId = phone.id;
      bridge.computerA = server->computer;
      bridge.computerB = remote->computer;
      bridge.sideOnA = sideOnA;
      bridge.sideOnB = sideOnB;
      bridge.overlapBegin = overlapBegin;
      bridge.overlapEnd = overlapEnd;
      bridges.append(bridge);
    }
  }
  return bridges;
}

std::optional<PhoneBridge> phoneBridgeFor(const QList<PhoneBridge> &bridges, const QString &phoneId)
{
  for (const auto &bridge : bridges) {
    if (bridge.phoneId == phoneId) {
      return bridge;
    }
  }
  return std::nullopt;
}

PhoneEdgeDecision decidePhoneEdgeHit(const PhoneEdgeHit &hit)
{
  PhoneEdgeDecision decision;
  if (hit.pinned && hit.phoneVisible && !hit.hasBridge) {
    decision.intent = PhoneEdgeIntent::Ignore;
    decision.keepPhoneVisible = true;
    return decision;
  }
  if (hit.hasBridge && hit.shiftHeld) {
    decision.intent = PhoneEdgeIntent::PassThrough;
    decision.concealPhone = hit.phoneVisible && !hit.pinned;
    decision.keepPhoneVisible = hit.pinned && hit.phoneVisible;
    return decision;
  }
  if (hit.hasBridge && hit.phoneVisible && !hit.graceActive) {
    decision.intent = PhoneEdgeIntent::PassThrough;
    decision.concealPhone = !hit.pinned;
    decision.keepPhoneVisible = hit.pinned;
    return decision;
  }
  if (hit.hasBridge && hit.phoneVisible && hit.graceActive) {
    decision.intent = PhoneEdgeIntent::Ignore;
    decision.keepPhoneVisible = true;
    return decision;
  }
  decision.intent = PhoneEdgeIntent::Popup;
  return decision;
}

bool phoneEdgeReportsVisible(bool phoneMapped, bool presenting)
{
  return phoneMapped || presenting;
}

SessionState phoneSessionAfterHide(SessionState state, const SessionConfig &config)
{
  if (state.phase == SessionPhase::Visible || state.phase == SessionPhase::Prewarming) {
    return reduceSession(state, config, SessionEvent::HideRequested).state;
  }
  return state;
}

int phonePassThroughGraceMs()
{
  return 400;
}

bool phonePassThroughGraceActive(qint64 nowMs, qint64 shownAtMs, int graceMs)
{
  return shownAtMs > 0 && nowMs >= shownAtMs && nowMs - shownAtMs < std::max(0, graceMs);
}

QString hotEdgeSignature(const QList<HotEdge> &edges)
{
  QStringList parts;
  for (const auto &edge : edges) {
    parts.append(QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8|%9")
                     .arg(edge.phoneId, edge.monitorName)
                     .arg(static_cast<int>(edge.side))
                     .arg(edge.alongBegin)
                     .arg(edge.alongEnd)
                     .arg(edge.edgePosition)
                     .arg(edge.monitorX)
                     .arg(edge.monitorY)
                     .arg(edge.monitorWidth));
  }
  parts.sort();
  return parts.join(QLatin1Char(';'));
}

double alongFraction(const HotEdge &edge, const QPoint &localPointer)
{
  double raw = 0.0;
  if (edge.side == ScreenEdge::Left || edge.side == ScreenEdge::Right) {
    const int layoutY = edge.layoutY + (localPointer.y() - edge.monitorY);
    raw = edge.phoneHeight < 1 ? 0.0 : (layoutY - edge.phoneOriginY) / static_cast<double>(edge.phoneHeight);
  } else {
    const int layoutX = edge.layoutX + (localPointer.x() - edge.monitorX);
    raw = edge.phoneWidth < 1 ? 0.0 : (layoutX - edge.phoneOriginX) / static_cast<double>(edge.phoneWidth);
  }
  return std::clamp(raw, 0.0, 1.0);
}

std::optional<EdgeHit> hitTestEdge(const HotEdge &edge, const QPoint &localPointer, int zone)
{
  if (zone < 1 || edge.alongEnd <= edge.alongBegin) {
    return std::nullopt;
  }
  bool inside = false;
  switch (edge.side) {
  case ScreenEdge::Left:
    inside = localPointer.x() >= edge.edgePosition && localPointer.x() < edge.edgePosition + zone &&
             localPointer.y() >= edge.alongBegin && localPointer.y() < edge.alongEnd;
    break;
  case ScreenEdge::Right:
    inside = localPointer.x() <= edge.edgePosition && localPointer.x() > edge.edgePosition - zone &&
             localPointer.y() >= edge.alongBegin && localPointer.y() < edge.alongEnd;
    break;
  case ScreenEdge::Top:
    inside = localPointer.y() >= edge.edgePosition && localPointer.y() < edge.edgePosition + zone &&
             localPointer.x() >= edge.alongBegin && localPointer.x() < edge.alongEnd;
    break;
  case ScreenEdge::Bottom:
    inside = localPointer.y() <= edge.edgePosition && localPointer.y() > edge.edgePosition - zone &&
             localPointer.x() >= edge.alongBegin && localPointer.x() < edge.alongEnd;
    break;
  }
  if (!inside) {
    return std::nullopt;
  }
  EdgeHit hit;
  hit.phoneId = edge.phoneId;
  hit.side = edge.side;
  hit.alongFraction = alongFraction(edge, localPointer);
  return hit;
}

namespace {

int clampSpanOrigin(int origin, int size, int minEdge, int maxEdge)
{
  const int maxOrigin = maxEdge - size + 1;
  if (maxOrigin < minEdge) {
    return minEdge;
  }
  return std::clamp(origin, minEdge, maxOrigin);
}

} // namespace

DockGeometry placeBezelBesideVideo(DockGeometry dock, const QRect &available)
{
  const int bezelW = std::max(32, dock.bezel.width() > 0 ? dock.bezel.width() : 148);
  bool bezelOnLeft = false;
  switch (dock.side) {
  case ScreenEdge::Left:
    bezelOnLeft = false;
    break;
  case ScreenEdge::Right:
    bezelOnLeft = true;
    break;
  case ScreenEdge::Top:
  case ScreenEdge::Bottom:
    bezelOnLeft = dock.video.center().x() >= available.center().x();
    break;
  }
  int bezelX = bezelOnLeft ? dock.video.left() - bezelW : dock.video.right() + 1;
  if (bezelX < available.left()) {
    bezelX = available.left();
    dock.video.moveLeft(bezelX + bezelW);
  } else if (bezelX + bezelW - 1 > available.right()) {
    bezelX = available.right() - bezelW + 1;
    dock.video.moveRight(bezelX - 1);
  }
  const int bezelH = dock.bezel.height() > 0 ? std::min(dock.bezel.height(), std::max(1, dock.video.height()))
                                             : std::max(1, dock.video.height());
  dock.bezel = QRect(bezelX, dock.video.top(), bezelW, bezelH);
  dock.combined = dock.video.united(dock.bezel);
  return dock;
}

int phoneHotEdgeBarThickness()
{
  return 6;
}

int phoneHotEdgeReservePx()
{
  return phoneHotEdgeBarThickness() + 4;
}

QRect insetRectForHotEdge(const QRect &area, ScreenEdge side, int reservePx)
{
  if (!area.isValid()) {
    return area;
  }
  const int reserve = reservePx >= 0 ? reservePx : phoneHotEdgeReservePx();
  if (reserve <= 0) {
    return area;
  }
  QRect inset = area;
  switch (side) {
  case ScreenEdge::Left:
    inset.setLeft(std::min(area.right(), area.left() + reserve));
    break;
  case ScreenEdge::Right:
    inset.setRight(std::max(area.left(), area.right() - reserve));
    break;
  case ScreenEdge::Top:
    inset.setTop(std::min(area.bottom(), area.top() + reserve));
    break;
  case ScreenEdge::Bottom:
    inset.setBottom(std::max(area.top(), area.bottom() - reserve));
    break;
  }
  return inset.isValid() ? inset : area;
}

DockGeometry dockOnMonitor(
    const QRect &monitor, ScreenEdge side, int phoneWidth, int phoneHeight, double alongFraction, int bezelThickness,
    double maxAlongFraction, int hotEdgeReservePx
)
{
  const QRect area = insetRectForHotEdge(monitor, side, hotEdgeReservePx);
  DockGeometry dock;
  dock.side = side;
  const int bezel = std::max(32, bezelThickness);
  const double fraction = std::clamp(alongFraction, 0.0, 1.0);
  const double alongCap = std::clamp(maxAlongFraction, 0.30, 1.0);
  const bool verticalEdge = side == ScreenEdge::Left || side == ScreenEdge::Right;
  // The bezel is a vertical strip beside the picture on every edge, so it always consumes width.
  const int alongAvailable = verticalEdge ? area.height() : std::max(1, area.width() - bezel);
  const int thickAvailable = std::max(1, verticalEdge ? area.width() - bezel : area.height());
  const int safePhoneW = std::max(1, phoneWidth);
  const int safePhoneH = std::max(1, phoneHeight);
  int along = std::max(1, static_cast<int>(std::lround(alongAvailable * alongCap)));
  int thick = verticalEdge ? static_cast<int>(std::lround(along * (safePhoneW / static_cast<double>(safePhoneH))))
                           : static_cast<int>(std::lround(along * (safePhoneH / static_cast<double>(safePhoneW))));
  if (thick > thickAvailable) {
    thick = thickAvailable;
    along = verticalEdge ? static_cast<int>(std::lround(thick * (safePhoneH / static_cast<double>(safePhoneW))))
                         : static_cast<int>(std::lround(thick * (safePhoneW / static_cast<double>(safePhoneH))));
  }
  along = std::clamp(along, 1, std::max(1, alongAvailable));
  thick = std::clamp(thick, 1, thickAvailable);
  const int alongOffset = std::max(0, (alongAvailable - along) / 2);

  if (side == ScreenEdge::Left || side == ScreenEdge::Right) {
    const int x = side == ScreenEdge::Left ? area.left() : area.left() + area.width() - thick - bezel;
    const int y = area.top() + alongOffset;
    const int videoX = side == ScreenEdge::Left ? x : x + bezel;
    const int bezelX = side == ScreenEdge::Left ? x + thick : x;
    dock.video = QRect(videoX, y, thick, along);
    dock.bezel = QRect(bezelX, y, bezel, along);
  } else {
    const int videoY = side == ScreenEdge::Top ? area.top() : area.top() + area.height() - thick;
    const int x = area.left() + alongOffset;
    dock.video = QRect(x, videoY, along, thick);
    dock.bezel = QRect(x, videoY, bezel, thick);
  }
  dock = placeBezelBesideVideo(dock, area);
  dock.combined = dock.video.united(dock.bezel);
  const int alongPos = verticalEdge
                           ? dock.video.top() + static_cast<int>(std::lround(fraction * (dock.video.height() - 1)))
                           : dock.video.left() + static_cast<int>(std::lround(fraction * (dock.video.width() - 1)));
  if (verticalEdge) {
    const int into = side == ScreenEdge::Left ? dock.video.left() + 2 : dock.video.right() - 2;
    dock.pointer = QPoint(std::clamp(into, dock.video.left(), dock.video.right()), alongPos);
  } else {
    const int into = side == ScreenEdge::Top ? dock.video.top() + 2 : dock.video.bottom() - 2;
    dock.pointer = QPoint(alongPos, std::clamp(into, dock.video.top(), dock.video.bottom()));
  }
  return dock;
}

DockGeometry alignPointer(DockGeometry dock, const QPoint &cursor, const QRect &monitor)
{
  const QRect area = insetRectForHotEdge(monitor, dock.side);
  const bool verticalEdge = dock.side == ScreenEdge::Left || dock.side == ScreenEdge::Right;
  int delta = verticalEdge ? cursor.y() - dock.pointer.y() : cursor.x() - dock.pointer.x();
  auto shift = [&](int amount) {
    if (verticalEdge) {
      dock.video.translate(0, amount);
      dock.bezel.translate(0, amount);
      dock.pointer.ry() += amount;
    } else {
      dock.video.translate(amount, 0);
      dock.bezel.translate(amount, 0);
      dock.pointer.rx() += amount;
    }
    dock.combined = dock.video.united(dock.bezel);
  };
  shift(delta);
  if (verticalEdge) {
    if (dock.combined.top() < area.top()) {
      shift(area.top() - dock.combined.top());
    }
    if (dock.combined.bottom() > area.bottom()) {
      shift(area.bottom() - dock.combined.bottom());
    }
  } else {
    if (dock.combined.left() < area.left()) {
      shift(area.left() - dock.combined.left());
    }
    if (dock.combined.right() > area.right()) {
      shift(area.right() - dock.combined.right());
    }
  }
  dock = placeBezelBesideVideo(dock, area);
  return dock;
}

DockGeometry alignDockToTrigger(DockGeometry dock, const QPoint &trigger, const QRect &available)
{
  if (!available.isValid() || !dock.video.isValid()) {
    return dock;
  }
  const bool verticalEdge = dock.side == ScreenEdge::Left || dock.side == ScreenEdge::Right;
  if (verticalEdge) {
    const int y = clampSpanOrigin(
        trigger.y() - dock.video.height() / 2, dock.video.height(), available.top(), available.bottom()
    );
    dock.video.moveTop(y);
    if (dock.side == ScreenEdge::Left) {
      dock.video.moveLeft(available.left());
    } else {
      dock.video.moveRight(available.right());
    }
  } else {
    const int x =
        clampSpanOrigin(trigger.x() - dock.video.width() / 2, dock.video.width(), available.left(), available.right());
    dock.video.moveLeft(x);
    if (dock.side == ScreenEdge::Top) {
      dock.video.moveTop(available.top());
    } else {
      dock.video.moveBottom(available.bottom());
    }
  }
  dock = placeBezelBesideVideo(dock, available);
  if (verticalEdge) {
    if (dock.combined.top() < available.top()) {
      const int delta = available.top() - dock.combined.top();
      dock.video.translate(0, delta);
      dock.bezel.translate(0, delta);
    }
    if (dock.combined.bottom() > available.bottom()) {
      const int delta = available.bottom() - dock.combined.bottom();
      dock.video.translate(0, delta);
      dock.bezel.translate(0, delta);
    }
  } else {
    if (dock.combined.left() < available.left()) {
      const int delta = available.left() - dock.combined.left();
      dock.video.translate(delta, 0);
      dock.bezel.translate(delta, 0);
    }
    if (dock.combined.right() > available.right()) {
      const int delta = available.right() - dock.combined.right();
      dock.video.translate(delta, 0);
      dock.bezel.translate(delta, 0);
    }
    if (dock.side == ScreenEdge::Top) {
      dock.video.moveTop(available.top());
      dock.bezel.moveTop(available.top());
    } else {
      dock.video.moveBottom(available.bottom());
      dock.bezel.moveBottom(available.bottom());
    }
  }
  dock.combined = dock.video.united(dock.bezel);
  const bool vertical = verticalEdge;
  if (vertical) {
    const int into = dock.side == ScreenEdge::Left ? dock.video.left() + 2 : dock.video.right() - 2;
    dock.pointer = QPoint(
        std::clamp(into, dock.video.left(), dock.video.right()),
        std::clamp(trigger.y(), dock.video.top(), dock.video.bottom())
    );
  } else {
    const int into = dock.side == ScreenEdge::Top ? dock.video.top() + 2 : dock.video.bottom() - 2;
    dock.pointer = QPoint(
        std::clamp(trigger.x(), dock.video.left(), dock.video.right()),
        std::clamp(into, dock.video.top(), dock.video.bottom())
    );
  }
  return dock;
}

DockGeometry placePhoneDock(
    const QRect &monitor, const QRect &available, ScreenEdge side, int phoneWidth, int phoneHeight,
    const QPoint &trigger, int bezelThickness
)
{
  QRect area = available.isValid() ? available.intersected(monitor) : monitor;
  if (!area.isValid()) {
    area = monitor;
  }
  area = insetRectForHotEdge(area, side);
  auto dock = dockOnMonitor(area, side, phoneWidth, phoneHeight, 0.5, bezelThickness, 0.90, 0);
  return alignDockToTrigger(dock, trigger, area);
}

bool combinedContains(
    const QRect &video, const QRect &bezel, const QRect &edgeBar, const QPoint &point, bool dragActive
)
{
  if (dragActive) {
    return true;
  }
  return video.contains(point) || bezel.contains(point) || edgeBar.contains(point);
}

SessionStep reduceSession(const SessionState &state, const SessionConfig &config, SessionEvent event)
{
  SessionStep step;
  step.state = state;
  step.pointerFrozen = false;
  const bool ownsProcess = state.phase == SessionPhase::Prewarming || state.phase == SessionPhase::HiddenReady ||
                           state.phase == SessionPhase::Visible;

  if (event == SessionEvent::DeviceOffline) {
    step.state.phase = SessionPhase::Idle;
    step.state.pinned = false;
    step.action = ownsProcess ? SessionAction::Stop : SessionAction::None;
    return step;
  }

  switch (state.phase) {
  case SessionPhase::Idle:
    if (event == SessionEvent::DeviceOnline && config.prewarmHidden) {
      step.state.phase = SessionPhase::Prewarming;
      step.action = SessionAction::SpawnHidden;
    } else if (event == SessionEvent::EdgeEntered) {
      step.state.phase = SessionPhase::Visible;
      step.action = SessionAction::SpawnVisible;
    } else if (event == SessionEvent::Adopted) {
      step.state.phase = SessionPhase::HiddenReady;
    }
    break;
  case SessionPhase::Prewarming:
    if (event == SessionEvent::PrewarmOk || event == SessionEvent::Adopted) {
      step.state.phase = SessionPhase::HiddenReady;
    } else if (event == SessionEvent::PrewarmFailed) {
      step.state.phase = SessionPhase::Failed;
      step.action = SessionAction::Notify;
      step.notice = QStringLiteral("prewarm-failed");
    } else if (event == SessionEvent::EdgeEntered) {
      step.state.phase = SessionPhase::Visible;
      step.action = SessionAction::Show;
    } else if (event == SessionEvent::HideRequested) {
      step.state.phase = config.hideKeepsProcess ? SessionPhase::HiddenReady : SessionPhase::Idle;
      step.action = config.hideKeepsProcess ? SessionAction::Hide : SessionAction::Stop;
    }
    break;
  case SessionPhase::HiddenReady:
    if (event == SessionEvent::EdgeEntered) {
      step.state.phase = SessionPhase::Visible;
      step.action = SessionAction::Show;
    } else if (event == SessionEvent::Adopted) {
      step.action = SessionAction::None;
    }
    break;
  case SessionPhase::Visible:
    if (event == SessionEvent::HideRequested) {
      if (config.hideKeepsProcess) {
        step.state.phase = SessionPhase::HiddenReady;
        step.action = SessionAction::Hide;
      } else {
        step.state.phase = SessionPhase::Idle;
        step.action = SessionAction::Stop;
      }
    } else if (event == SessionEvent::EdgeEntered || event == SessionEvent::Adopted ||
               event == SessionEvent::DeviceOnline) {
      step.action = SessionAction::None;
    }
    break;
  case SessionPhase::Failed:
    if (event == SessionEvent::EdgeEntered) {
      step.state.phase = SessionPhase::Visible;
      step.action = SessionAction::SpawnVisible;
    } else if (event == SessionEvent::DeviceOnline && config.prewarmHidden) {
      step.state.phase = SessionPhase::Prewarming;
      step.action = SessionAction::SpawnHidden;
    }
    break;
  }
  return step;
}

LeaveResult advanceLeave(const LeaveTracker &tracker, const LeaveSample &sample, int dtMs)
{
  LeaveResult result;
  result.tracker = tracker;
  if (sample.pinned || sample.insideCombined) {
    result.tracker = {};
    result.effect = LeaveEffect::Stay;
    return result;
  }
  result.tracker.outside = true;
  result.tracker.outsideMs += std::max(0, dtMs);
  if (result.tracker.outsideMs >= std::max(0, sample.hysteresisMs)) {
    result.effect = LeaveEffect::Hide;
    result.tracker = {};
  }
  return result;
}

WaylandInside waylandPointerInside(const WaylandPointer &pointer)
{
  WaylandInside result;
  result.bezelHot = pointer.bezelHot || pointer.onBezel;
  if (pointer.drag || pointer.onBezel || pointer.onEdge) {
    result.inside = true;
    return result;
  }
  if (pointer.onSensor && pointer.bezelHot) {
    result.inside = false;
    result.bezelHot = true;
    return result;
  }
  if (pointer.onSensor) {
    result.inside = true;
    result.bezelHot = false;
    return result;
  }
  // Leaving the picture onto the desktop can miss the inner sensor. Once our
  // chrome has been seen and then lost, treat that as leaving.
  if (pointer.lostChrome && (pointer.bezelHot || pointer.onEdge)) {
    result.inside = false;
    return result;
  }
  if (pointer.lostChrome && !pointer.bezelHot) {
    result.inside = false;
    return result;
  }
  // The pointer is over the scrcpy window, which this process cannot see.
  result.inside = true;
  return result;
}

bool isPlainText(const QString &text)
{
  for (const auto ch : text) {
    const ushort code = ch.unicode();
    if (code == u'\n' || code == u'\r' || code == u'\t') {
      continue;
    }
    if (code < 0x20 || code == 0x7F) {
      return false;
    }
  }
  return true;
}

ClipPlan planClipboard(ClipboardIntent intent, const QString &text, bool canFocusAndPaste)
{
  ClipPlan plan;
  if (!isPlainText(text)) {
    plan.steps.append(ClipStep{ClipOp::Error, {}, QStringLiteral("not-plain-text")});
    return plan;
  }
  if (intent == ClipboardIntent::Send) {
    plan.steps.append(ClipStep{ClipOp::SetDeviceClipboard, text, {}});
    return plan;
  }
  plan.steps.append(ClipStep{ClipOp::SetDeviceClipboard, text, {}});
  plan.steps.append(ClipStep{ClipOp::SetComputerClipboard, text, {}});
  if (!canFocusAndPaste) {
    plan.steps.append(ClipStep{ClipOp::Error, text, QStringLiteral("cannot-focus-phone-window")});
    return plan;
  }
  plan.steps.append(ClipStep{ClipOp::FocusWindow, text, {}});
  plan.steps.append(ClipStep{ClipOp::InjectPaste, text, {}});
  plan.pastes = true;
  return plan;
}

AdbCommand readClipboardCommand(const QString &serial)
{
  return AdbCommand{
      {QStringLiteral("-s"), serial, QStringLiteral("shell"), QStringLiteral("cmd"), QStringLiteral("clipboard"),
       QStringLiteral("get-text")}
  };
}

bool clipboardTextFits(const QString &text)
{
  return text.size() <= kMaxClipboardChars;
}

AdbCommand writeClipboardCommand(const QString &serial, const QString &text)
{
  if (!clipboardTextFits(text)) {
    return {};
  }
  return AdbCommand{
      {QStringLiteral("-s"), serial, QStringLiteral("shell"), QStringLiteral("cmd"), QStringLiteral("clipboard"),
       QStringLiteral("set-text"), shellSingleQuote(text)}
  };
}

LaunchPlan planAppLaunch(const QString &serial, const QString &packageName, bool windowHidden)
{
  LaunchPlan plan;
  plan.showWindowFirst = windowHidden;
  if (!packageNameOk(packageName)) {
    return plan;
  }
  plan.command.args = {QStringLiteral("-s"),    serial,
                       QStringLiteral("shell"), QStringLiteral("monkey"),
                       QStringLiteral("-p"),    packageName,
                       QStringLiteral("-c"),    QStringLiteral("android.intent.category.LAUNCHER"),
                       QStringLiteral("1")};
  return plan;
}

AdbCommand pushFileCommand(const QString &serial, const QString &localPath)
{
  const auto name =
      localPath.mid(std::max(localPath.lastIndexOf(QLatin1Char('/')), localPath.lastIndexOf(QLatin1Char('\\'))) + 1);
  if (serial.isEmpty() || name.isEmpty() || name.contains(QLatin1Char('/')) || name == QLatin1String(".") ||
      name == QLatin1String("..")) {
    return {};
  }
  return AdbCommand{
      {QStringLiteral("-s"), serial, QStringLiteral("push"), localPath, QStringLiteral("/sdcard/Download/%1").arg(name)}
  };
}

QString scrcpyWindowMatch(const QString &phoneId)
{
  QString safe;
  safe.reserve(phoneId.size());
  for (const auto ch : phoneId) {
    safe.append(ch.isLetterOrNumber() ? ch : QLatin1Char('_'));
  }
  if (safe.isEmpty()) {
    safe = QStringLiteral("phone");
  }
  return QStringLiteral("deskflow-phone-%1").arg(safe);
}

QString scrcpyWindowTitle(const QString &phoneId)
{
  return scrcpyWindowMatch(phoneId);
}

QString scrcpyWindowTitle(const QString &phoneId, const QString &displayName)
{
  const auto match = scrcpyWindowMatch(phoneId);
  const auto name = displayName.trimmed();
  if (name.isEmpty() || name == match) {
    return match;
  }
  return QStringLiteral("%1 [%2]").arg(name, match);
}

bool scrcpyPrefersXwayland(const QString &platformName, const QString &display)
{
  return platformName.trimmed().toLower().startsWith(QLatin1String("wayland")) && !display.trimmed().isEmpty();
}

QRect mapLogicalRectToXwayland(const QRect &logicalRect, const QRect &logicalScreen, const QRect &xwaylandScreen)
{
  if (logicalScreen.width() < 1 || logicalScreen.height() < 1 || xwaylandScreen.width() < 1 ||
      xwaylandScreen.height() < 1) {
    return logicalRect;
  }
  const auto mapX = [&](int x) {
    const double fraction = (x - logicalScreen.x()) / static_cast<double>(logicalScreen.width());
    return xwaylandScreen.x() + static_cast<int>(std::lround(fraction * xwaylandScreen.width()));
  };
  const auto mapY = [&](int y) {
    const double fraction = (y - logicalScreen.y()) / static_cast<double>(logicalScreen.height());
    return xwaylandScreen.y() + static_cast<int>(std::lround(fraction * xwaylandScreen.height()));
  };
  const int left = mapX(logicalRect.x());
  const int top = mapY(logicalRect.y());
  const int right = mapX(logicalRect.x() + logicalRect.width());
  const int bottom = mapY(logicalRect.y() + logicalRect.height());
  QRect mapped(left, top, std::max(1, right - left), std::max(1, bottom - top));
  return mapped.intersected(xwaylandScreen);
}

qreal xwaylandScaleForPixelRatios(const QList<qreal> &pixelRatios)
{
  qreal scale = 1.0;
  for (const qreal ratio : pixelRatios) {
    const qreal usable = ratio > 0.0 ? ratio : 1.0;
    scale = std::max(scale, std::ceil(usable));
  }
  return scale;
}

QRect scaleLogicalRectToXwayland(const QRect &logical, qreal scale)
{
  const qreal usable = scale > 0.0 ? scale : 1.0;
  return QRect(
      static_cast<int>(std::lround(logical.x() * usable)), static_cast<int>(std::lround(logical.y() * usable)),
      std::max(1, static_cast<int>(std::lround(logical.width() * usable))),
      std::max(1, static_cast<int>(std::lround(logical.height() * usable)))
  );
}

QList<QRect> xwaylandMonitorsFromLogical(const QList<QRect> &logicalMonitors, qreal scale)
{
  QList<QRect> mapped;
  mapped.reserve(logicalMonitors.size());
  for (const auto &logical : logicalMonitors) {
    mapped.append(scaleLogicalRectToXwayland(logical, scale));
  }
  return mapped;
}

QList<QRect> parseXrandrMonitorGeometries(const QString &xrandrOutput)
{
  QList<QRect> monitors;
  const QRegularExpression connected(
      QStringLiteral(R"((?:^|\n)[^\s]+ connected(?: primary)? (\d+)x(\d+)\+(-?\d+)\+(-?\d+))")
  );
  auto matches = connected.globalMatch(xrandrOutput);
  while (matches.hasNext()) {
    const auto match = matches.next();
    monitors.append(QRect(
        match.captured(3).toInt(), match.captured(4).toInt(), match.captured(1).toInt(), match.captured(2).toInt()
    ));
  }
  if (!monitors.isEmpty()) {
    return monitors;
  }
  const QRegularExpression listed(QStringLiteral(R"((\d+)/\d+x(\d+)/\d+\+(-?\d+)\+(-?\d+))"));
  matches = listed.globalMatch(xrandrOutput);
  while (matches.hasNext()) {
    const auto match = matches.next();
    monitors.append(QRect(
        match.captured(3).toInt(), match.captured(4).toInt(), match.captured(1).toInt(), match.captured(2).toInt()
    ));
  }
  return monitors;
}

QRect matchXwaylandMonitor(const QRect &logicalMonitor, const QList<QRect> &xwaylandMonitors, qreal scale)
{
  const QRect expected = scaleLogicalRectToXwayland(logicalMonitor, scale);
  if (xwaylandMonitors.isEmpty()) {
    return expected;
  }
  int best = 0;
  qint64 bestScore = std::numeric_limits<qint64>::max();
  for (int index = 0; index < xwaylandMonitors.size(); ++index) {
    const QRect &candidate = xwaylandMonitors.at(index);
    const qint64 score = qAbs(candidate.x() - expected.x()) + qAbs(candidate.y() - expected.y()) +
                         qAbs(candidate.width() - expected.width()) + qAbs(candidate.height() - expected.height());
    if (score < bestScore) {
      bestScore = score;
      best = index;
    }
  }
  return xwaylandMonitors.at(best);
}

QRect mapLogicalRectToXwaylandDesktop(
    const QRect &logicalRect, const QList<QRect> &logicalMonitors, const QList<QRect> &xwaylandMonitors, qreal scale
)
{
  if (!logicalRect.isValid() || logicalMonitors.isEmpty()) {
    return scaleLogicalRectToXwayland(logicalRect, scale > 0.0 ? scale : 1.0);
  }
  int best = 0;
  int bestOverlap = -1;
  qint64 bestDistance = std::numeric_limits<qint64>::max();
  const QPoint center = logicalRect.center();
  for (int index = 0; index < logicalMonitors.size(); ++index) {
    const QRect &monitor = logicalMonitors.at(index);
    const QRect overlap = monitor.intersected(logicalRect);
    const int area = overlap.isValid() ? overlap.width() * overlap.height() : 0;
    const qint64 dx = static_cast<qint64>(center.x()) - monitor.center().x();
    const qint64 dy = static_cast<qint64>(center.y()) - monitor.center().y();
    const qint64 distance = dx * dx + dy * dy;
    if (area > bestOverlap || (area == bestOverlap && distance < bestDistance)) {
      bestOverlap = area;
      bestDistance = distance;
      best = index;
    }
  }
  const QRect logicalMonitor = logicalMonitors.at(best);
  const QRect xwaylandMonitor = matchXwaylandMonitor(logicalMonitor, xwaylandMonitors, scale);
  return mapLogicalRectToXwayland(logicalRect, logicalMonitor, xwaylandMonitor);
}

QString phoneEdgeBarKey(const QString &phoneId, int side)
{
  return phoneId + QLatin1Char(':') + QString::number(side);
}

void PhoneEdgeBarBook::sync(const QList<PhoneEdgeBar> &edges)
{
  QList<PhoneEdgeBar> next;
  next.reserve(edges.size());
  for (const auto &edge : edges) {
    PhoneEdgeBar bar = edge;
    const QString previous = mode(edge.phoneId, edge.side);
    if (!previous.isEmpty() && bar.mode == QLatin1String("idle")) {
      bar.mode = previous;
    }
    if (bar.mode.isEmpty()) {
      bar.mode = QStringLiteral("idle");
    }
    next.append(bar);
  }
  m_bars = next;
}

void PhoneEdgeBarBook::setMode(const QString &phoneId, int side, const QString &mode)
{
  for (auto &bar : m_bars) {
    if (bar.phoneId == phoneId && bar.side == side) {
      bar.mode = mode.isEmpty() ? QStringLiteral("idle") : mode;
      return;
    }
  }
  PhoneEdgeBar bar;
  bar.phoneId = phoneId;
  bar.side = side;
  bar.mode = mode.isEmpty() ? QStringLiteral("idle") : mode;
  m_bars.append(bar);
}

void PhoneEdgeBarBook::settle(const QString &phoneId, int side)
{
  for (auto &bar : m_bars) {
    if (bar.phoneId == phoneId && (side < 0 || bar.side == side)) {
      bar.mode = QStringLiteral("idle");
    }
  }
}

void PhoneEdgeBarBook::clear()
{
  m_bars.clear();
}

bool PhoneEdgeBarBook::contains(const QString &phoneId, int side) const
{
  for (const auto &bar : m_bars) {
    if (bar.phoneId == phoneId && bar.side == side) {
      return true;
    }
  }
  return false;
}

QString PhoneEdgeBarBook::mode(const QString &phoneId, int side) const
{
  for (const auto &bar : m_bars) {
    if (bar.phoneId == phoneId && bar.side == side) {
      return bar.mode;
    }
  }
  return {};
}

QList<PhoneEdgeBar> PhoneEdgeBarBook::bars() const
{
  return m_bars;
}

bool phoneHotEdgesShown(bool showAll, SessionPhase phase, bool edgeActive)
{
  return showAll || phase == SessionPhase::Visible || edgeActive;
}

int phoneEdgeSafetyTimeoutMs(const QString &mode)
{
  if (mode == QLatin1String("dwell")) {
    return 2500;
  }
  if (mode == QLatin1String("loading")) {
    return 8000;
  }
  return 0;
}

int PhoneEdgeSafetyWatch::arm(const QString &phoneId, int side, const QString &mode, qint64 nowMs)
{
  const int timeout = phoneEdgeSafetyTimeoutMs(mode);
  if (phoneId.isEmpty() || timeout <= 0) {
    clear(phoneId, side);
    return 0;
  }
  for (auto &entry : m_entries) {
    if (entry.phoneId == phoneId && entry.side == side) {
      if (entry.mode == mode) {
        return entry.generation;
      }
      entry.mode = mode;
      entry.generation = ++m_generation;
      entry.deadlineMs = nowMs + timeout;
      return entry.generation;
    }
  }
  Entry entry;
  entry.phoneId = phoneId;
  entry.side = side;
  entry.mode = mode;
  entry.generation = ++m_generation;
  entry.deadlineMs = nowMs + timeout;
  m_entries.append(entry);
  return entry.generation;
}

void PhoneEdgeSafetyWatch::clear(const QString &phoneId, int side)
{
  for (int index = m_entries.size() - 1; index >= 0; --index) {
    if (m_entries.at(index).phoneId == phoneId && (side < 0 || m_entries.at(index).side == side)) {
      m_entries.removeAt(index);
    }
  }
}

void PhoneEdgeSafetyWatch::clearAll()
{
  m_entries.clear();
}

bool PhoneEdgeSafetyWatch::armed(const QString &phoneId, int side) const
{
  for (const auto &entry : m_entries) {
    if (entry.phoneId == phoneId && entry.side == side) {
      return true;
    }
  }
  return false;
}

int PhoneEdgeSafetyWatch::generation(const QString &phoneId, int side) const
{
  for (const auto &entry : m_entries) {
    if (entry.phoneId == phoneId && entry.side == side) {
      return entry.generation;
    }
  }
  return 0;
}

qint64 PhoneEdgeSafetyWatch::deadline(const QString &phoneId, int side) const
{
  for (const auto &entry : m_entries) {
    if (entry.phoneId == phoneId && entry.side == side) {
      return entry.deadlineMs;
    }
  }
  return 0;
}

QList<PhoneEdgeBar> PhoneEdgeSafetyWatch::takeExpired(qint64 nowMs)
{
  QList<PhoneEdgeBar> expired;
  for (int index = m_entries.size() - 1; index >= 0; --index) {
    if (m_entries.at(index).deadlineMs > nowMs) {
      continue;
    }
    PhoneEdgeBar bar;
    bar.phoneId = m_entries.at(index).phoneId;
    bar.side = m_entries.at(index).side;
    bar.mode = m_entries.at(index).mode;
    expired.append(bar);
    m_entries.removeAt(index);
  }
  return expired;
}

bool phoneBezelAutoShows(const QString &platformName)
{
  return !platformName.trimmed().toLower().startsWith(QLatin1String("wayland"));
}

bool phoneBezelHelperWanted(const QString &platformName, const QString &display)
{
  return platformName.trimmed().toLower().startsWith(QLatin1String("wayland")) && !display.trimmed().isEmpty();
}

namespace {

qreal usablePixelRatio(qreal devicePixelRatio)
{
  return devicePixelRatio > 0.0 ? devicePixelRatio : 1.0;
}

qint64 squaredDistance(const QPoint &a, const QPoint &b)
{
  const qint64 dx = static_cast<qint64>(a.x()) - b.x();
  const qint64 dy = static_cast<qint64>(a.y()) - b.y();
  return dx * dx + dy * dy;
}

} // namespace

QRect xcbNativeScreenRect(const XcbScreenScale &screen)
{
  const qreal dpr = usablePixelRatio(screen.devicePixelRatio);
  return QRect(
      screen.topLeft, QSize(qRound(screen.logicalSize.width() * dpr), qRound(screen.logicalSize.height() * dpr))
  );
}

int xcbScreenIndexForNativeRect(const QRect &nativeRect, const QList<XcbScreenScale> &screens)
{
  if (screens.isEmpty() || !nativeRect.isValid()) {
    return -1;
  }
  const QPoint center = nativeRect.center();
  for (int index = 0; index < screens.size(); ++index) {
    if (xcbNativeScreenRect(screens.at(index)).contains(center)) {
      return index;
    }
  }
  int best = -1;
  int bestArea = 0;
  for (int index = 0; index < screens.size(); ++index) {
    const QRect overlap = xcbNativeScreenRect(screens.at(index)).intersected(nativeRect);
    const int area = overlap.isValid() ? overlap.width() * overlap.height() : 0;
    if (area > bestArea) {
      bestArea = area;
      best = index;
    }
  }
  if (best >= 0) {
    return best;
  }
  best = 0;
  qint64 bestDistance = squaredDistance(center, xcbNativeScreenRect(screens.first()).center());
  for (int index = 1; index < screens.size(); ++index) {
    const qint64 distance = squaredDistance(center, xcbNativeScreenRect(screens.at(index)).center());
    if (distance < bestDistance) {
      bestDistance = distance;
      best = index;
    }
  }
  return best;
}

QString phoneBatteryLabel(int percent)
{
  if (percent < 0) {
    return QStringLiteral("--%");
  }
  return QStringLiteral("%1%").arg(percent);
}

DockGeometry fitBezelToContent(DockGeometry dock, const QSize &content, const QRect &available)
{
  if (!dock.video.isValid()) {
    return dock;
  }
  const int width = std::max(32, content.width());
  const int phoneHeight = std::max(1, dock.video.height());
  const int workHeight = available.isValid() ? std::max(1, available.height()) : phoneHeight;
  const int height = std::clamp(content.height(), 1, std::min(phoneHeight, workHeight));
  dock.bezel = QRect(dock.bezel.x(), dock.video.top(), width, height);
  return placeBezelBesideVideo(dock, available.isValid() ? available : dock.video);
}

bool phoneBezelKeepsFocus(bool graceActive, bool bezelActive, bool phoneActive)
{
  return graceActive || bezelActive || phoneActive;
}

bool phonePresentNeedsRemap(bool mapped, bool phoneActive, bool bezelActive, bool pinned)
{
  if (!mapped) {
    return true;
  }
  return !(pinned || phoneActive || bezelActive);
}

QString normalizePhoneHideMode(const QString &mode)
{
  const auto trimmed = mode.trimmed().toLower();
  if (trimmed == QLatin1String("pin") || trimmed == QLatin1String("focus_loss") ||
      trimmed == QLatin1String("pointer_leave")) {
    return trimmed;
  }
  return QStringLiteral("focus_loss");
}

bool phoneHideModeKeepsVisible(const QString &mode)
{
  return normalizePhoneHideMode(mode) == QLatin1String("pin");
}

bool phoneHideModeHidesOnFocusLoss(const QString &mode)
{
  return normalizePhoneHideMode(mode) == QLatin1String("focus_loss");
}

bool phoneHideModeHidesOnPointerLeave(const QString &mode)
{
  return normalizePhoneHideMode(mode) == QLatin1String("pointer_leave");
}

int clampPhoneAutoHideDelayMs(int delayMs)
{
  return std::clamp(delayMs, 500, 60000);
}

bool advancePhonePointerLeave(bool pointerInside, bool optionsOpen, int delayMs, int dtMs, int &outsideMs)
{
  if (pointerInside || optionsOpen) {
    outsideMs = 0;
    return false;
  }
  outsideMs += std::max(0, dtMs);
  return outsideMs >= clampPhoneAutoHideDelayMs(delayMs);
}

bool phoneFocusLossShouldHide(
    const QString &mode, bool graceActive, bool phoneActive, bool bezelActive, bool optionsActive
)
{
  if (!phoneHideModeHidesOnFocusLoss(mode) || graceActive || phoneActive || bezelActive || optionsActive) {
    return false;
  }
  return true;
}

bool phoneBezelInteractionActive(
    bool pointerInBezel, bool pointerInOptions, bool buttonPressedOnBezel, bool bezelOrChildFocused,
    bool activeWindowIsBezelOrChild, bool optionsOpen
)
{
  return optionsOpen || pointerInBezel || pointerInOptions || buttonPressedOnBezel || bezelOrChildFocused ||
         activeWindowIsBezelOrChild;
}

bool phonePopupKeepsFocus(bool popupOpen)
{
  return popupOpen;
}

bool phoneFocusRestoreGraceActive(qint64 nowMs, qint64 closedAtMs, int graceMs)
{
  return closedAtMs > 0 && nowMs >= closedAtMs && nowMs - closedAtMs < std::max(0, graceMs);
}

int phoneBezelHelperCrashCount(int previousCount, qint64 previousCrashAtMs, qint64 nowMs, int windowMs)
{
  if (previousCrashAtMs <= 0 || nowMs - previousCrashAtMs > std::max(0, windowMs)) {
    return 1;
  }
  return std::max(0, previousCount) + 1;
}

bool phoneBezelHelperShouldGiveUp(bool failedToStart, int crashCount, int limit)
{
  return failedToStart || crashCount >= std::max(1, limit);
}

PhoneRecord applyPhonePinButton(PhoneRecord record, bool pinned)
{
  record.pinned = pinned;
  if (pinned) {
    if (record.hideMode != QLatin1String("pin")) {
      record.hideModeBeforePin = normalizePhoneHideMode(record.hideMode);
    }
    record.hideMode = QStringLiteral("pin");
  } else {
    record.hideMode = normalizePhoneHideMode(record.hideModeBeforePin);
    if (record.hideMode == QLatin1String("pin")) {
      record.hideMode = QStringLiteral("focus_loss");
    }
    record.hideModeBeforePin = record.hideMode;
  }
  return record;
}

PhoneRecord applyPhoneHideModeChoice(PhoneRecord record, const QString &mode, int autoHideDelayMs)
{
  record.hideMode = normalizePhoneHideMode(mode);
  record.autoHideDelayMs = clampPhoneAutoHideDelayMs(autoHideDelayMs);
  record.pinned = phoneHideModeKeepsVisible(record.hideMode);
  if (!record.pinned) {
    record.hideModeBeforePin = record.hideMode;
  } else if (record.hideModeBeforePin == QLatin1String("pin") || record.hideModeBeforePin.isEmpty()) {
    record.hideModeBeforePin = QStringLiteral("focus_loss");
  }
  return record;
}

bool phoneHelperUpdateKeepsBezelVisible(bool showCommand, bool wasVisible)
{
  return showCommand || wasVisible;
}

bool phoneHelperUpdateMayShowBezel(bool showCommand, bool currentlyVisible)
{
  Q_UNUSED(currentlyVisible);
  return showCommand;
}

bool phonePinnedSessionIgnoresHotEdge(bool phoneMapped, const QString &hideMode)
{
  return phoneMapped && phoneHideModeKeepsVisible(hideMode);
}

bool phoneHotEdgeStaysArmed(bool phoneMapped, const QString &hideMode, bool hasBridge)
{
  if (!phonePinnedSessionIgnoresHotEdge(phoneMapped, hideMode)) {
    return true;
  }
  return hasBridge;
}

bool phoneHideModeLeftPin(const QString &oldMode, const QString &newMode)
{
  return phoneHideModeKeepsVisible(oldMode) && !phoneHideModeKeepsVisible(newMode);
}

int phoneShowGraceMs()
{
  return 1500;
}

bool phoneHelperHidesBezelOnBlur()
{
  return false;
}

bool phoneBlurMayResend(qint64 nowMs, qint64 lastSentAtMs, int throttleMs)
{
  return lastSentAtMs <= 0 || nowMs - lastSentAtMs >= std::max(0, throttleMs);
}

bool phoneDesktopPrefersDark(
    Qt::ColorScheme qtScheme, uint portalColorScheme, const QString &gnomeColorScheme, const QString &gtkTheme
)
{
  if (qtScheme == Qt::ColorScheme::Dark || portalColorScheme == 1) {
    return true;
  }
  if (gnomeColorScheme.trimmed().compare(QLatin1String("prefer-dark"), Qt::CaseInsensitive) == 0) {
    return true;
  }
  return gtkTheme.contains(QLatin1String("dark"), Qt::CaseInsensitive);
}

bool phonePaletteLooksLight(const QPalette &palette)
{
  return palette.color(QPalette::Window).lightness() > 128;
}

QPalette phoneBezelPalette(bool dark, const QPalette &supplied)
{
  if (!dark || !phonePaletteLooksLight(supplied)) {
    return supplied;
  }
  QPalette palette = supplied;
  const QColor window(QStringLiteral("#242424"));
  const QColor button(QStringLiteral("#333333"));
  const QColor text(QStringLiteral("#f2f2f2"));
  const QColor border(QStringLiteral("#4a4a4a"));
  const QColor highlight(QStringLiteral("#e95420"));
  palette.setColor(QPalette::Window, window);
  palette.setColor(QPalette::WindowText, text);
  palette.setColor(QPalette::Base, window);
  palette.setColor(QPalette::Text, text);
  palette.setColor(QPalette::Button, button);
  palette.setColor(QPalette::ButtonText, text);
  palette.setColor(QPalette::Mid, border);
  palette.setColor(QPalette::Highlight, highlight);
  palette.setColor(QPalette::HighlightedText, text);
  return palette;
}

QRect mapXwaylandNativeRectToQtLogical(const QRect &nativeRect, const QList<XcbScreenScale> &screens)
{
  const int index = xcbScreenIndexForNativeRect(nativeRect, screens);
  if (index < 0) {
    return nativeRect;
  }
  const auto &screen = screens.at(index);
  const qreal dpr = usablePixelRatio(screen.devicePixelRatio);
  return QRect(
      screen.topLeft.x() + qRound((nativeRect.x() - screen.topLeft.x()) / dpr),
      screen.topLeft.y() + qRound((nativeRect.y() - screen.topLeft.y()) / dpr),
      qMax(1, qRound(nativeRect.width() / dpr)), qMax(1, qRound(nativeRect.height() / dpr))
  );
}

bool phoneBezelShouldShow(bool sessionVisible, bool userOpened, bool autoShow)
{
  return sessionVisible && (autoShow || userOpened);
}

QStringList scrcpyArguments(const ScrcpyRequest &request)
{
  QStringList args;
  if (!request.serial.isEmpty()) {
    args << QStringLiteral("-s") << request.serial;
  }
  args << QStringLiteral("--keyboard=uhid");
  args << QStringLiteral("--window-title=%1")
              .arg(request.windowTitle.isEmpty() ? scrcpyWindowTitle(request.phoneId) : request.windowTitle);
  args << QStringLiteral("--window-borderless");
  if (request.displayId >= 0) {
    args << QStringLiteral("--display-id=%1").arg(request.displayId);
  }
  if (!request.audio) {
    args << QStringLiteral("--no-audio");
  }
  if (request.placeWindow) {
    args << QStringLiteral("--window-x=%1").arg(request.x) << QStringLiteral("--window-y=%1").arg(request.y)
         << QStringLiteral("--window-width=%1").arg(std::max(1, request.width))
         << QStringLiteral("--window-height=%1").arg(std::max(1, request.height));
  }
  return args;
}

KeyPlan planKey(PhoneKey key, bool canInject, const QString &serial)
{
  KeyPlan plan;
  plan.inject = canInject;
  switch (key) {
  case PhoneKey::Back:
    plan.xdotoolKey = QStringLiteral("alt+b");
    plan.adb.args = {QStringLiteral("-s"),       serial,
                     QStringLiteral("shell"),    QStringLiteral("input"),
                     QStringLiteral("keyevent"), QStringLiteral("4")};
    break;
  case PhoneKey::Home:
    plan.xdotoolKey = QStringLiteral("alt+h");
    plan.adb.args = {QStringLiteral("-s"),       serial,
                     QStringLiteral("shell"),    QStringLiteral("input"),
                     QStringLiteral("keyevent"), QStringLiteral("3")};
    break;
  case PhoneKey::Recents:
    plan.xdotoolKey = QStringLiteral("alt+s");
    plan.adb.args = {QStringLiteral("-s"),       serial,
                     QStringLiteral("shell"),    QStringLiteral("input"),
                     QStringLiteral("keyevent"), QStringLiteral("187")};
    break;
  case PhoneKey::Power:
    plan.xdotoolKey = QStringLiteral("alt+p");
    plan.adb.args = {QStringLiteral("-s"),       serial,
                     QStringLiteral("shell"),    QStringLiteral("input"),
                     QStringLiteral("keyevent"), QStringLiteral("26")};
    break;
  case PhoneKey::VolumeUp:
    plan.xdotoolKey = QStringLiteral("alt+Up");
    plan.adb.args = {QStringLiteral("-s"),       serial,
                     QStringLiteral("shell"),    QStringLiteral("input"),
                     QStringLiteral("keyevent"), QStringLiteral("24")};
    break;
  case PhoneKey::VolumeDown:
    plan.xdotoolKey = QStringLiteral("alt+Down");
    plan.adb.args = {QStringLiteral("-s"),       serial,
                     QStringLiteral("shell"),    QStringLiteral("input"),
                     QStringLiteral("keyevent"), QStringLiteral("25")};
    break;
  case PhoneKey::Notifications:
    plan.xdotoolKey = QStringLiteral("alt+n");
    plan.adb.args = {QStringLiteral("-s"),        serial,
                     QStringLiteral("shell"),     QStringLiteral("cmd"),
                     QStringLiteral("statusbar"), QStringLiteral("expand-notifications")};
    break;
  case PhoneKey::ScreenOff:
    plan.xdotoolKey = QStringLiteral("alt+o");
    plan.unsupportedWithoutInject = true;
    break;
  case PhoneKey::ScreenOn:
    plan.xdotoolKey = QStringLiteral("alt+shift+o");
    plan.unsupportedWithoutInject = true;
    break;
  case PhoneKey::KeyboardLayout:
    plan.xdotoolKey = QStringLiteral("alt+k");
    plan.unsupportedWithoutInject = true;
    break;
  case PhoneKey::Paste:
    plan.xdotoolKey = QStringLiteral("alt+v");
    plan.unsupportedWithoutInject = true;
    break;
  }
  if (!canInject && plan.unsupportedWithoutInject) {
    plan.adb = {};
    plan.inject = false;
  }
  if (canInject) {
    plan.adb = {};
  }
  return plan;
}

ExecutableChoice
chooseExecutable(const QString &configured, bool configuredUsable, const QString &pathHit, const QStringList &wellKnown)
{
  if (!configured.trimmed().isEmpty() && configuredUsable) {
    return {ExecutableSource::Configured, configured.trimmed()};
  }
  if (!pathHit.isEmpty()) {
    return {ExecutableSource::Path, pathHit};
  }
  for (const auto &candidate : wellKnown) {
    if (!candidate.isEmpty()) {
      return {ExecutableSource::WellKnown, candidate};
    }
  }
  return {};
}

bool sessionIsWayland(const QString &platformName, const QString &sessionType, const QString &waylandDisplay)
{
  const auto platform = platformName.trimmed().toLower();
  if (platform.startsWith(QLatin1String("wayland"))) {
    return true;
  }
  if (platform == QLatin1String("xcb") || platform.startsWith(QLatin1String("xcb"))) {
    return false;
  }
  if (sessionType.compare(QLatin1String("wayland"), Qt::CaseInsensitive) == 0) {
    return true;
  }
  return sessionType.isEmpty() && !waylandDisplay.isEmpty() && platform.isEmpty();
}

WindowControl windowControlFor(const QString &sessionType, bool xdotoolFound, bool unixLike)
{
  return windowControlForPlatform(QString(), sessionType, QString(), xdotoolFound, unixLike);
}

WindowControl windowControlForPlatform(
    const QString &platformName, const QString &sessionType, const QString &waylandDisplay, bool xdotoolFound,
    bool unixLike, bool hasX11Display
)
{
  WindowControl control;
  if (!unixLike) {
    control.limit = WindowLimit::UnsupportedOs;
    return control;
  }
  if (sessionIsWayland(platformName, sessionType, waylandDisplay)) {
    // scrcpy itself is an XWayland window when DISPLAY is set, so map, unmap, and raise still work.
    if (hasX11Display && xdotoolFound) {
      control.findWindow = true;
      control.hideWindow = true;
      control.activateWindow = true;
    }
    control.limit = WindowLimit::Wayland;
    return control;
  }
  if (!xdotoolFound) {
    control.limit = WindowLimit::NoXdotool;
    return control;
  }
  control.findWindow = true;
  control.hideWindow = true;
  control.activateWindow = true;
  control.warpPointer = true;
  control.injectKeys = true;
  control.limit = WindowLimit::None;
  return control;
}

bool shouldRestartOwnedScrcpy(const QString &runningSerial, const QString &nextSerial, bool spawnedByUs)
{
  return spawnedByUs && !runningSerial.isEmpty() && !nextSerial.isEmpty() && runningSerial != nextSerial;
}

bool shouldRestartForDisplay(int runningDisplayId, int nextDisplayId, bool spawnedByUs)
{
  return spawnedByUs && nextDisplayId >= 0 && runningDisplayId != nextDisplayId;
}

bool ownedProcessBlocksSpawn(bool processAlive, bool stopping)
{
  return processAlive && !stopping;
}

QList<RunningScrcpy> parseScrcpyProcessList(const QString &text)
{
  QList<RunningScrcpy> found;
  const auto rows = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")), Qt::SkipEmptyParts);
  for (const auto &row : rows) {
    const auto trimmed = row.trimmed();
    if (!trimmed.contains(QLatin1String("scrcpy"))) {
      continue;
    }
    const auto space = trimmed.indexOf(QLatin1Char(' '));
    bool pidOk = false;
    const auto pidToken = space < 0 ? trimmed : trimmed.left(space);
    const qint64 pid = pidToken.toLongLong(&pidOk);
    if (!pidOk || pid <= 0) {
      continue;
    }
    const auto args = space < 0 ? QString() : trimmed.mid(space + 1);
    if (!args.contains(QLatin1String("scrcpy"))) {
      continue;
    }
    found.append(RunningScrcpy{pid, args});
  }
  return found;
}

bool scrcpyCommandIsSession(const QString &args)
{
  const auto parts = args.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  const QStringList queries = {QStringLiteral("--list-displays"), QStringLiteral("--list-cameras"),
                               QStringLiteral("--list-encoders"), QStringLiteral("--list-apps"),
                               QStringLiteral("--version"),       QStringLiteral("-v"),
                               QStringLiteral("--help"),          QStringLiteral("-h")};
  for (const auto &part : parts) {
    if (queries.contains(part)) {
      return false;
    }
  }
  return args.contains(QLatin1String("scrcpy"));
}

bool scrcpyProcessAlive(qint64 pid)
{
  if (pid <= 0) {
    return false;
  }
#if defined(Q_OS_WIN)
  const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, static_cast<DWORD>(pid));
  if (process == nullptr) {
    return GetLastError() == ERROR_ACCESS_DENIED;
  }
  DWORD code = 0;
  const BOOL queried = GetExitCodeProcess(process, &code);
  CloseHandle(process);
  return queried && code == STILL_ACTIVE;
#elif defined(Q_OS_UNIX)
  if (::kill(static_cast<pid_t>(pid), 0) != 0) {
    return false;
  }
#ifdef Q_OS_LINUX
  QFile stat(QStringLiteral("/proc/%1/stat").arg(pid));
  if (!stat.open(QIODevice::ReadOnly)) {
    return false;
  }
  const auto text = QString::fromUtf8(stat.readAll());
  const auto close = text.lastIndexOf(QLatin1Char(')'));
  if (close < 0 || close + 2 >= text.size()) {
    return false;
  }
  return text.at(close + 2) != QLatin1Char('Z');
#else
  return true;
#endif
#else
  return true;
#endif
}

SessionState resetDeadScrcpySession(const SessionState &state, bool processAlive)
{
  if (processAlive) {
    return state;
  }
  if (state.phase == SessionPhase::Idle || state.phase == SessionPhase::Failed) {
    return state;
  }
  SessionState reset = state;
  reset.phase = SessionPhase::Idle;
  return reset;
}

QString phoneDisplayName(const PhoneRecord &record)
{
  if (record.customLabel && !record.label.trimmed().isEmpty()) {
    return record.label.trimmed();
  }
  if (!record.model.trimmed().isEmpty()) {
    return record.model.trimmed();
  }
  if (!record.label.trimmed().isEmpty()) {
    return record.label.trimmed();
  }
  return record.id;
}

PhoneRecord applyPhoneRename(PhoneRecord record, const QString &requested)
{
  const auto name = requested.trimmed();
  if (name.isEmpty()) {
    record.customLabel = false;
    record.label = record.model.trimmed().isEmpty() ? record.id : record.model.trimmed();
    return record;
  }
  record.customLabel = true;
  record.label = name;
  return record;
}

PhoneRecord followPhoneModel(PhoneRecord record, const QString &model)
{
  if (!model.trimmed().isEmpty()) {
    record.model = model.trimmed();
  }
  if (!record.customLabel) {
    record.label = record.model.trimmed().isEmpty() ? record.id : record.model.trimmed();
  }
  return record;
}

namespace {

bool scrcpySerialTokenMatches(const QString &wanted, const QString &candidate)
{
  if (wanted.isEmpty() || candidate.isEmpty()) {
    return false;
  }
  if (wanted == candidate) {
    return true;
  }
  const auto stripPort = [](const QString &value) {
    if (value.startsWith(QLatin1Char('['))) {
      const int close = value.indexOf(QLatin1Char(']'));
      return close > 0 ? value.left(close + 1) : value;
    }
    const int colon = value.lastIndexOf(QLatin1Char(':'));
    if (colon <= 0 || value.indexOf(QLatin1Char(':')) != colon) {
      return value;
    }
    bool portOk = false;
    value.mid(colon + 1).toInt(&portOk);
    return portOk ? value.left(colon) : value;
  };
  return stripPort(wanted) == stripPort(candidate);
}

} // namespace

bool scrcpyCommandOwnsSerial(const QString &args, const QString &serial)
{
  if (serial.isEmpty() || !scrcpyCommandIsSession(args)) {
    return false;
  }
  const auto parts = args.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  for (int index = 0; index < parts.size(); ++index) {
    const auto &part = parts.at(index);
    if ((part == QLatin1String("-s") || part == QLatin1String("--serial") || part == QLatin1String("--tcpip")) &&
        index + 1 < parts.size() && scrcpySerialTokenMatches(serial, parts.at(index + 1))) {
      return true;
    }
    if (part.startsWith(QLatin1String("--serial=")) &&
        scrcpySerialTokenMatches(serial, part.mid(QStringLiteral("--serial=").size()))) {
      return true;
    }
    if (part.startsWith(QLatin1String("--tcpip=")) &&
        scrcpySerialTokenMatches(serial, part.mid(QStringLiteral("--tcpip=").size()))) {
      return true;
    }
  }
  return false;
}

bool scrcpyCommandIsDeskflowManaged(const QString &args, const QString &phoneId)
{
  if (phoneId.isEmpty() || !scrcpyCommandIsSession(args)) {
    return false;
  }
  return args.contains(scrcpyWindowMatch(phoneId));
}

bool shouldAdoptRunningScrcpy(const QString &args, const QString &serial, const QString &phoneId)
{
  return scrcpyCommandOwnsSerial(args, serial) && scrcpyCommandIsDeskflowManaged(args, phoneId);
}

QRect hiddenScrcpyPlacement(const QRect &monitor)
{
  if (monitor.width() > 0 && monitor.height() > 0) {
    return {monitor.x() + 8, monitor.y() + 8, 200, 400};
  }
  return {8, 8, 200, 400};
}

QRect sanitizedPhoneDockRect(const QRect &rect)
{
  if (rect.width() < 1 || rect.height() < 1 || rect.width() > 16384 || rect.height() > 16384) {
    return {};
  }
  return rect;
}

bool prewarmHideShouldRetry(bool hidden, bool presentRequested, int elapsedMs, int timeoutMs)
{
  if (hidden || presentRequested) {
    return false;
  }
  return elapsedMs < timeoutMs;
}

QStringList xdotoolSearchWindowArgs(const QString &title, bool onlyVisible)
{
  QStringList args{QStringLiteral("search")};
  if (onlyVisible) {
    args << QStringLiteral("--onlyvisible");
  }
  args << QStringLiteral("--name") << title;
  return args;
}

PrewarmHideStep
prewarmHideStep(bool processAlive, bool presentRequested, bool visibleWindowFound, int elapsedMs, int timeoutMs)
{
  if (!processAlive || presentRequested) {
    return PrewarmHideStep::Abort;
  }
  if (visibleWindowFound) {
    return PrewarmHideStep::UnmapVisible;
  }
  if (elapsedMs >= timeoutMs) {
    return PrewarmHideStep::FinishReady;
  }
  return PrewarmHideStep::Retry;
}

bool presentMoveShouldRetry(bool moved, int attempt, int maxAttempts)
{
  return !moved && attempt < maxAttempts;
}

QList<SinkInput> parsePactlSinkInputs(const QString &text)
{
  QList<SinkInput> inputs;
  SinkInput current;
  bool inInput = false;
  const auto rows = text.split(QRegularExpression(QStringLiteral("[\\r\\n]+")));
  for (const auto &row : rows) {
    const auto trimmed = row.trimmed();
    if (trimmed.startsWith(QLatin1String("Sink Input #"))) {
      if (inInput && current.id >= 0) {
        inputs.append(current);
      }
      current = {};
      inInput = true;
      current.id = trimmed.mid(QStringLiteral("Sink Input #").size()).toInt();
      continue;
    }
    if (!inInput) {
      continue;
    }
    if (trimmed.startsWith(QLatin1String("application.name = "))) {
      auto name = trimmed.mid(QStringLiteral("application.name = ").size()).trimmed();
      if (name.startsWith(QLatin1Char('"')) && name.endsWith(QLatin1Char('"')) && name.size() >= 2) {
        name = name.mid(1, name.size() - 2);
      }
      current.application = name;
    }
  }
  if (inInput && current.id >= 0) {
    inputs.append(current);
  }
  return inputs;
}

QStringList proxyVariablesToDrop()
{
  return {QStringLiteral("http_proxy"),  QStringLiteral("https_proxy"), QStringLiteral("all_proxy"),
          QStringLiteral("ftp_proxy"),   QStringLiteral("socks_proxy"), QStringLiteral("HTTP_PROXY"),
          QStringLiteral("HTTPS_PROXY"), QStringLiteral("ALL_PROXY"),   QStringLiteral("FTP_PROXY"),
          QStringLiteral("SOCKS_PROXY")};
}

QString storageKeyForId(const QString &id)
{
  return QString::fromLatin1(id.toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

} // namespace deskflow::phone

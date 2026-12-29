/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/phone/PhoneBezelProtocol.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace deskflow::phone {

bool sameBezelHelperTheme(const BezelHelperCommand &left, const BezelHelperCommand &right)
{
  return left.colorScheme == right.colorScheme && left.windowColor == right.windowColor &&
         left.windowTextColor == right.windowTextColor && left.buttonColor == right.buttonColor &&
         left.buttonTextColor == right.buttonTextColor && left.midColor == right.midColor;
}

bool sameBezelHelperPayload(const BezelHelperCommand &left, const BezelHelperCommand &right)
{
  return left.phoneId == right.phoneId && left.title == right.title && left.geometry == right.geometry &&
         left.video == right.video && left.side == right.side && left.phoneTitle == right.phoneTitle &&
         sameBezelHelperTheme(left, right) && left.pinned == right.pinned && left.muted == right.muted &&
         left.battery == right.battery && left.batteryCharging == right.batteryCharging &&
         left.hideMode == right.hideMode && left.autoHideDelayMs == right.autoHideDelayMs &&
         left.popupOpen == right.popupOpen && left.apps == right.apps;
}

namespace {

QJsonArray appsToJson(const QList<PhoneApp> &apps)
{
  QJsonArray array;
  for (const auto &app : apps) {
    QJsonObject item;
    item.insert(QStringLiteral("package"), app.packageName);
    item.insert(QStringLiteral("label"), app.label);
    array.append(item);
  }
  return array;
}

QList<PhoneApp> appsFromJson(const QJsonArray &array)
{
  QList<PhoneApp> apps;
  for (const auto &value : array) {
    const auto item = value.toObject();
    PhoneApp app;
    app.packageName = item.value(QStringLiteral("package")).toString();
    app.label = item.value(QStringLiteral("label")).toString();
    if (!app.packageName.isEmpty()) {
      apps.append(app);
    }
  }
  return apps;
}

QByteArray compactLine(const QJsonObject &object)
{
  QByteArray line = QJsonDocument(object).toJson(QJsonDocument::Compact);
  line.append('\n');
  return line;
}

std::optional<QJsonObject> parseObject(const QByteArray &line)
{
  const auto document = QJsonDocument::fromJson(line.trimmed());
  if (!document.isObject()) {
    return std::nullopt;
  }
  return document.object();
}

} // namespace

QString phoneKeyName(PhoneKey key)
{
  switch (key) {
  case PhoneKey::Back:
    return QStringLiteral("back");
  case PhoneKey::Home:
    return QStringLiteral("home");
  case PhoneKey::Recents:
    return QStringLiteral("recents");
  case PhoneKey::Power:
    return QStringLiteral("power");
  case PhoneKey::ScreenOff:
    return QStringLiteral("screenOff");
  case PhoneKey::ScreenOn:
    return QStringLiteral("screenOn");
  case PhoneKey::VolumeUp:
    return QStringLiteral("volumeUp");
  case PhoneKey::VolumeDown:
    return QStringLiteral("volumeDown");
  case PhoneKey::Notifications:
    return QStringLiteral("notifications");
  case PhoneKey::KeyboardLayout:
    return QStringLiteral("keyboardLayout");
  case PhoneKey::Paste:
    return QStringLiteral("paste");
  }
  return {};
}

std::optional<PhoneKey> phoneKeyFromName(const QString &name)
{
  if (name == QLatin1String("back")) {
    return PhoneKey::Back;
  }
  if (name == QLatin1String("home")) {
    return PhoneKey::Home;
  }
  if (name == QLatin1String("recents")) {
    return PhoneKey::Recents;
  }
  if (name == QLatin1String("power")) {
    return PhoneKey::Power;
  }
  if (name == QLatin1String("screenOff")) {
    return PhoneKey::ScreenOff;
  }
  if (name == QLatin1String("screenOn")) {
    return PhoneKey::ScreenOn;
  }
  if (name == QLatin1String("volumeUp")) {
    return PhoneKey::VolumeUp;
  }
  if (name == QLatin1String("volumeDown")) {
    return PhoneKey::VolumeDown;
  }
  if (name == QLatin1String("notifications")) {
    return PhoneKey::Notifications;
  }
  if (name == QLatin1String("keyboardLayout")) {
    return PhoneKey::KeyboardLayout;
  }
  if (name == QLatin1String("paste")) {
    return PhoneKey::Paste;
  }
  return std::nullopt;
}

QByteArray encodeBezelHelperCommand(const BezelHelperCommand &command)
{
  QJsonObject object;
  object.insert(QStringLiteral("cmd"), command.cmd);
  object.insert(QStringLiteral("phoneId"), command.phoneId);
  object.insert(QStringLiteral("title"), command.title);
  object.insert(QStringLiteral("x"), command.geometry.x());
  object.insert(QStringLiteral("y"), command.geometry.y());
  object.insert(QStringLiteral("w"), command.geometry.width());
  object.insert(QStringLiteral("h"), command.geometry.height());
  object.insert(QStringLiteral("videoX"), command.video.x());
  object.insert(QStringLiteral("videoY"), command.video.y());
  object.insert(QStringLiteral("videoW"), command.video.width());
  object.insert(QStringLiteral("videoH"), command.video.height());
  object.insert(QStringLiteral("side"), command.side);
  object.insert(QStringLiteral("phoneTitle"), command.phoneTitle);
  object.insert(QStringLiteral("colorScheme"), command.colorScheme);
  object.insert(QStringLiteral("windowColor"), command.windowColor);
  object.insert(QStringLiteral("windowTextColor"), command.windowTextColor);
  object.insert(QStringLiteral("buttonColor"), command.buttonColor);
  object.insert(QStringLiteral("buttonTextColor"), command.buttonTextColor);
  object.insert(QStringLiteral("midColor"), command.midColor);
  object.insert(QStringLiteral("pinned"), command.pinned);
  object.insert(QStringLiteral("muted"), command.muted);
  object.insert(QStringLiteral("battery"), command.battery);
  object.insert(QStringLiteral("batteryCharging"), command.batteryCharging);
  object.insert(QStringLiteral("hideMode"), command.hideMode);
  object.insert(QStringLiteral("autoHideDelayMs"), command.autoHideDelayMs);
  object.insert(QStringLiteral("popupOpen"), command.popupOpen);
  object.insert(QStringLiteral("apps"), appsToJson(command.apps));
  object.insert(QStringLiteral("indicatorMode"), command.indicatorMode);
  return compactLine(object);
}

std::optional<BezelHelperCommand> decodeBezelHelperCommand(const QByteArray &line)
{
  const auto object = parseObject(line);
  if (!object.has_value()) {
    return std::nullopt;
  }
  BezelHelperCommand command;
  command.cmd = object->value(QStringLiteral("cmd")).toString();
  if (command.cmd.isEmpty()) {
    return std::nullopt;
  }
  command.phoneId = object->value(QStringLiteral("phoneId")).toString();
  command.title = object->value(QStringLiteral("title")).toString();
  command.geometry = QRect(
      object->value(QStringLiteral("x")).toInt(), object->value(QStringLiteral("y")).toInt(),
      object->value(QStringLiteral("w")).toInt(), object->value(QStringLiteral("h")).toInt()
  );
  command.video = QRect(
      object->value(QStringLiteral("videoX")).toInt(), object->value(QStringLiteral("videoY")).toInt(),
      object->value(QStringLiteral("videoW")).toInt(), object->value(QStringLiteral("videoH")).toInt()
  );
  command.side = object->value(QStringLiteral("side")).toInt();
  command.phoneTitle = object->value(QStringLiteral("phoneTitle")).toString();
  command.colorScheme = object->value(QStringLiteral("colorScheme")).toString();
  command.windowColor = object->value(QStringLiteral("windowColor")).toString();
  command.windowTextColor = object->value(QStringLiteral("windowTextColor")).toString();
  command.buttonColor = object->value(QStringLiteral("buttonColor")).toString();
  command.buttonTextColor = object->value(QStringLiteral("buttonTextColor")).toString();
  command.midColor = object->value(QStringLiteral("midColor")).toString();
  command.pinned = object->value(QStringLiteral("pinned")).toBool();
  command.muted = object->value(QStringLiteral("muted")).toBool();
  command.battery = object->value(QStringLiteral("battery")).toInt(-1);
  command.batteryCharging = object->value(QStringLiteral("batteryCharging")).toBool();
  command.hideMode = normalizePhoneHideMode(object->value(QStringLiteral("hideMode")).toString());
  command.autoHideDelayMs = clampPhoneAutoHideDelayMs(object->value(QStringLiteral("autoHideDelayMs")).toInt(3000));
  command.popupOpen = object->value(QStringLiteral("popupOpen")).toBool();
  command.apps = appsFromJson(object->value(QStringLiteral("apps")).toArray());
  command.indicatorMode = object->value(QStringLiteral("indicatorMode")).toString();
  return command;
}

QByteArray encodeBezelHelperEvent(const BezelHelperEvent &event)
{
  QJsonObject object;
  object.insert(QStringLiteral("event"), event.event);
  object.insert(QStringLiteral("phoneId"), event.phoneId);
  object.insert(QStringLiteral("action"), event.action);
  object.insert(QStringLiteral("key"), event.key);
  object.insert(QStringLiteral("package"), event.packageName);
  object.insert(QStringLiteral("flag"), event.flag);
  object.insert(QStringLiteral("hideMode"), event.hideMode);
  object.insert(QStringLiteral("autoHideDelayMs"), event.autoHideDelayMs);
  QJsonArray paths;
  for (const auto &path : event.paths) {
    paths.append(path);
  }
  object.insert(QStringLiteral("paths"), paths);
  return compactLine(object);
}

std::optional<BezelHelperEvent> decodeBezelHelperEvent(const QByteArray &line)
{
  const auto object = parseObject(line);
  if (!object.has_value()) {
    return std::nullopt;
  }
  BezelHelperEvent event;
  event.event = object->value(QStringLiteral("event")).toString();
  if (event.event.isEmpty()) {
    return std::nullopt;
  }
  event.phoneId = object->value(QStringLiteral("phoneId")).toString();
  event.action = object->value(QStringLiteral("action")).toString();
  event.key = object->value(QStringLiteral("key")).toString();
  event.packageName = object->value(QStringLiteral("package")).toString();
  event.flag = object->value(QStringLiteral("flag")).toBool();
  event.hideMode = object->value(QStringLiteral("hideMode")).toString();
  event.autoHideDelayMs = object->value(QStringLiteral("autoHideDelayMs")).toInt();
  for (const auto &path : object->value(QStringLiteral("paths")).toArray()) {
    event.paths.append(path.toString());
  }
  return event;
}

} // namespace deskflow::phone

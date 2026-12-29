/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "gui/phone/PhoneTypes.h"

#include <QByteArray>
#include <QRect>

#include <optional>

namespace deskflow::phone {

struct BezelHelperCommand
{
  QString cmd;
  QString phoneId;
  QString title;
  QRect geometry;
  QRect video;
  int side = 0;
  QString phoneTitle;
  QString colorScheme;
  QString windowColor;
  QString windowTextColor;
  QString buttonColor;
  QString buttonTextColor;
  QString midColor;
  bool pinned = false;
  bool muted = false;
  int battery = -1;
  bool batteryCharging = false;
  QString hideMode = QStringLiteral("focus_loss");
  int autoHideDelayMs = 3000;
  bool popupOpen = false;
  QList<PhoneApp> apps;
  QString indicatorMode;
};

struct BezelHelperEvent
{
  QString event;
  QString phoneId;
  QString action;
  QString key;
  QString packageName;
  QStringList paths;
  bool flag = false;
  QString hideMode;
  int autoHideDelayMs = 0;
};

bool sameBezelHelperPayload(const BezelHelperCommand &left, const BezelHelperCommand &right);
bool sameBezelHelperTheme(const BezelHelperCommand &left, const BezelHelperCommand &right);
QByteArray encodeBezelHelperCommand(const BezelHelperCommand &command);
std::optional<BezelHelperCommand> decodeBezelHelperCommand(const QByteArray &line);
QByteArray encodeBezelHelperEvent(const BezelHelperEvent &event);
std::optional<BezelHelperEvent> decodeBezelHelperEvent(const QByteArray &line);
QString phoneKeyName(PhoneKey key);
std::optional<PhoneKey> phoneKeyFromName(const QString &name);

} // namespace deskflow::phone

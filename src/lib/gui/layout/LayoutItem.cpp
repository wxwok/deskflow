/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/layout/LayoutItem.h"

namespace deskflow::gui {

bool LayoutItem::matchesFilter(const QString &query) const
{
  if (query.trimmed().isEmpty()) {
    return true;
  }
  const auto needle = query.trimmed();
  if (title().contains(needle, Qt::CaseInsensitive) || subtitle().contains(needle, Qt::CaseInsensitive) ||
      id().contains(needle, Qt::CaseInsensitive)) {
    return true;
  }
  for (const auto &badge : badges()) {
    if (badge.contains(needle, Qt::CaseInsensitive)) {
      return true;
    }
  }
  return false;
}

QString ComputerDisplayItem::title() const
{
  return computerName;
}

QString ComputerDisplayItem::subtitle() const
{
  if (displayName.isEmpty()) {
    return QStringLiteral("%1×%2").arg(width).arg(height);
  }
  return QStringLiteral("%1  %2×%3").arg(displayName).arg(width).arg(height);
}

QStringList ComputerDisplayItem::badges() const
{
  QStringList list;
  if (disabled) {
    list.append(QStringLiteral("Disabled"));
  } else if (!isOnline) {
    list.append(QStringLiteral("Offline"));
  } else {
    list.append(QStringLiteral("Online"));
  }
  if (locked && !server) {
    list.append(QStringLiteral("Locked"));
  }
  if (split) {
    list.append(QStringLiteral("Split"));
  }
  if (server) {
    list.append(QStringLiteral("Server"));
  }
  return list;
}

QString UnplacedComputerItem::subtitle() const
{
  if (connected && reported) {
    return QStringLiteral("Connected, reported geometry");
  }
  if (connected) {
    return QStringLiteral("Connected");
  }
  if (reported) {
    return QStringLiteral("Reported geometry");
  }
  return QStringLiteral("Not in the layout");
}

QStringList UnplacedComputerItem::badges() const
{
  QStringList list{QStringLiteral("Unplaced")};
  list.append(connected ? QStringLiteral("Online") : QStringLiteral("Offline"));
  return list;
}

QString RegisteredPhoneItem::title() const
{
  return label.isEmpty() ? phoneId : label;
}

QString RegisteredPhoneItem::subtitle() const
{
  QString text = transport;
  if (!model.isEmpty() && model != label) {
    text = text.isEmpty() ? model : QStringLiteral("%1 · %2").arg(model, transport);
  }
  if (!isPlaced) {
    text = text.isEmpty() ? QStringLiteral("Not in the layout") : QStringLiteral("%1 · not placed").arg(text);
  }
  return text;
}

QStringList RegisteredPhoneItem::badges() const
{
  QStringList list;
  list.append(isOnline ? QStringLiteral("Online") : QStringLiteral("Offline"));
  if (!isPlaced) {
    list.append(QStringLiteral("Unplaced"));
  }
  if (pinned) {
    list.append(QStringLiteral("Pinned"));
  }
  list.append(QStringLiteral("Phone"));
  return list;
}

QString DiscoveredPhoneItem::title() const
{
  if (!label.isEmpty()) {
    return label;
  }
  if (!model.isEmpty()) {
    return model;
  }
  return phoneId;
}

QString DiscoveredPhoneItem::subtitle() const
{
  if (!stateDetail.isEmpty()) {
    return QStringLiteral("%1 · %2").arg(serial.isEmpty() ? phoneId : serial, stateDetail);
  }
  return serial.isEmpty() ? phoneId : serial;
}

QStringList DiscoveredPhoneItem::badges() const
{
  QStringList list{QStringLiteral("Unregistered"), QStringLiteral("Phone")};
  list.append(isOnline ? QStringLiteral("Online") : QStringLiteral("Offline"));
  return list;
}

} // namespace deskflow::gui

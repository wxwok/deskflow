/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "gui/layout/LayoutSelection.h"

#include <QRect>
#include <QString>
#include <QStringList>

#include <memory>

namespace deskflow::gui {

//! One row in the Monitor layout workspace: a computer display, phone, or discovery.
class LayoutItem
{
public:
  virtual ~LayoutItem() = default;

  virtual LayoutItemKind kind() const = 0;
  virtual QString id() const = 0;
  virtual QString title() const = 0;
  virtual QString subtitle() const = 0;
  virtual QStringList badges() const = 0;
  virtual bool placed() const = 0;
  virtual bool online() const = 0;
  virtual QRect geometry() const = 0;
  virtual LayoutSelection selection() const = 0;
  virtual bool matchesFilter(const QString &query) const;
  virtual std::unique_ptr<LayoutItem> clone() const = 0;
};

class ComputerDisplayItem : public LayoutItem
{
public:
  QString computerName;
  QString displayName;
  bool server = false;
  bool isOnline = true;
  bool disabled = false;
  bool locked = true;
  bool split = false;
  int originX = 0;
  int originY = 0;
  int width = 0;
  int height = 0;
  int z = 0;
  int monitorIndex = 0;
  QString switchEdges;

  LayoutItemKind kind() const override
  {
    return LayoutItemKind::ComputerDisplay;
  }
  QString id() const override
  {
    return computerName;
  }
  QString title() const override;
  QString subtitle() const override;
  QStringList badges() const override;
  bool placed() const override
  {
    return true;
  }
  bool online() const override
  {
    return isOnline && !disabled;
  }
  QRect geometry() const override
  {
    return {originX, originY, width, height};
  }
  LayoutSelection selection() const override
  {
    return LayoutSelection::computer(computerName, split ? monitorIndex : -1);
  }
  std::unique_ptr<LayoutItem> clone() const override
  {
    return std::make_unique<ComputerDisplayItem>(*this);
  }
};

class UnplacedComputerItem : public LayoutItem
{
public:
  QString computerName;
  bool connected = false;
  bool reported = false;

  LayoutItemKind kind() const override
  {
    return LayoutItemKind::UnplacedComputer;
  }
  QString id() const override
  {
    return computerName;
  }
  QString title() const override
  {
    return computerName;
  }
  QString subtitle() const override;
  QStringList badges() const override;
  bool placed() const override
  {
    return false;
  }
  bool online() const override
  {
    return connected;
  }
  QRect geometry() const override
  {
    return {};
  }
  LayoutSelection selection() const override
  {
    return LayoutSelection::unplacedComputer(computerName);
  }
  std::unique_ptr<LayoutItem> clone() const override
  {
    return std::make_unique<UnplacedComputerItem>(*this);
  }
};

class RegisteredPhoneItem : public LayoutItem
{
public:
  QString phoneId;
  QString label;
  QString model;
  QString serial;
  QString transport;
  bool isOnline = false;
  bool isPlaced = false;
  bool pinned = false;
  QString hideMode = QStringLiteral("focus_loss");
  int autoHideDelayMs = 3000;
  int battery = -1;
  int originX = 0;
  int originY = 0;
  int width = 1080;
  int height = 2640;
  int pinnedApps = 0;
  QString hotEdges;
  QString passThroughTarget;

  LayoutItemKind kind() const override
  {
    return LayoutItemKind::RegisteredPhone;
  }
  QString id() const override
  {
    return phoneId;
  }
  QString title() const override;
  QString subtitle() const override;
  QStringList badges() const override;
  bool placed() const override
  {
    return isPlaced;
  }
  bool online() const override
  {
    return isOnline;
  }
  QRect geometry() const override
  {
    return {originX, originY, width, height};
  }
  LayoutSelection selection() const override
  {
    return LayoutSelection::registeredPhone(phoneId);
  }
  std::unique_ptr<LayoutItem> clone() const override
  {
    return std::make_unique<RegisteredPhoneItem>(*this);
  }
};

class DiscoveredPhoneItem : public LayoutItem
{
public:
  QString phoneId;
  QString label;
  QString model;
  QString serial;
  QString transport;
  bool isOnline = false;
  QString stateDetail;

  LayoutItemKind kind() const override
  {
    return LayoutItemKind::DiscoveredPhone;
  }
  QString id() const override
  {
    return phoneId;
  }
  QString title() const override;
  QString subtitle() const override;
  QStringList badges() const override;
  bool placed() const override
  {
    return false;
  }
  bool online() const override
  {
    return isOnline;
  }
  QRect geometry() const override
  {
    return {};
  }
  LayoutSelection selection() const override
  {
    return LayoutSelection::discoveredPhone(phoneId);
  }
  std::unique_ptr<LayoutItem> clone() const override
  {
    return std::make_unique<DiscoveredPhoneItem>(*this);
  }
};

} // namespace deskflow::gui

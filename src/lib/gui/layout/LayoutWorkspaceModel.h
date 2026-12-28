/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "gui/config/LayoutClients.h"
#include "gui/config/ServerConfig.h"
#include "gui/layout/LayoutItem.h"
#include "gui/phone/PhoneTypes.h"

#include <QList>
#include <QString>
#include <QStringList>

#include <memory>
#include <vector>

namespace deskflow::gui {

struct PhoneWorkspaceDevice
{
  QString id;
  QString label;
  QString model;
  QString serial;
  QString transport;
  QString stateDetail;
  bool registered = false;
  bool online = false;
  bool placed = false;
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
};

enum class ScreenListFilter
{
  All,
  Online,
  Offline,
  Unplaced,
  Phones
};

struct LayoutOverview
{
  int onlineComputers = 0;
  int onlinePhones = 0;
  int unplaced = 0;
  int unregistered = 0;
};

//! Builds the polymorphic item list shown by the Screen List and Property Inspector.
class LayoutWorkspaceModel
{
public:
  void rebuild(
      const QList<LayoutComputer> &layout, const QString &serverName, const QStringList &connected,
      const QList<deskflow::ClientPresence> &unplaced, const QList<PhoneWorkspaceDevice> &phones
  );

  const std::vector<std::unique_ptr<LayoutItem>> &items() const
  {
    return m_items;
  }

  const LayoutItem *find(const LayoutSelection &selection) const;
  QList<const LayoutItem *> filtered(const QString &query, ScreenListFilter filter) const;
  LayoutOverview overview() const;
  LayoutSelection selectionForComputer(const QString &name) const;
  LayoutSelection selectionForPhone(const QString &id) const;

private:
  std::vector<std::unique_ptr<LayoutItem>> m_items;
};

} // namespace deskflow::gui

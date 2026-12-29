/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/layout/LayoutWorkspaceModel.h"

#include "gui/config/LayoutClients.h"

namespace deskflow::gui {

void LayoutWorkspaceModel::rebuild(
    const QList<LayoutComputer> &layout, const QString &serverName, const QStringList &connected,
    const QList<deskflow::ClientPresence> &unplaced, const QList<PhoneWorkspaceDevice> &phones
)
{
  m_items.clear();
  for (const auto &computer : layout) {
    const bool server = computer.name.compare(serverName, Qt::CaseInsensitive) == 0;
    const bool disabled = !server && deskflow::isComputerDisabled(computer.name);
    const bool online = server || connected.contains(computer.name, Qt::CaseInsensitive);
    int monitorIndex = 0;
    for (const auto &monitor : computer.monitors) {
      auto item = std::make_unique<ComputerDisplayItem>();
      item->computerName = computer.name;
      item->displayName = monitor.name;
      item->server = server;
      item->isOnline = online;
      item->disabled = disabled;
      item->locked = !computer.separated;
      item->split = computer.separated;
      const auto rect = layoutMonitorRect(computer, monitor);
      item->originX = rect.x();
      item->originY = rect.y();
      item->width = monitor.width;
      item->height = monitor.height;
      item->z = computer.z;
      item->monitorIndex = monitorIndex;
      m_items.push_back(std::move(item));
      ++monitorIndex;
      if (!computer.separated) {
        break;
      }
    }
  }

  for (const auto &client : unplaced) {
    auto item = std::make_unique<UnplacedComputerItem>();
    item->computerName = client.name;
    item->connected = client.connected;
    item->reported = client.reported;
    m_items.push_back(std::move(item));
  }

  for (const auto &phone : phones) {
    if (phone.registered) {
      auto item = std::make_unique<RegisteredPhoneItem>();
      item->phoneId = phone.id;
      item->label = phone.label;
      item->model = phone.model;
      item->serial = phone.serial.isEmpty() ? phone.id : phone.serial;
      item->transport = phone.transport;
      item->isOnline = phone.online;
      item->isPlaced = phone.placed;
      item->pinned = phone.pinned;
      item->hideMode = phone.hideMode;
      item->autoHideDelayMs = phone.autoHideDelayMs;
      item->battery = phone.battery;
      item->originX = phone.originX;
      item->originY = phone.originY;
      item->width = phone.width;
      item->height = phone.height;
      item->pinnedApps = phone.pinnedApps;
      item->hotEdges = phone.hotEdges;
      item->passThroughTarget = phone.passThroughTarget;
      m_items.push_back(std::move(item));
    } else {
      auto item = std::make_unique<DiscoveredPhoneItem>();
      item->phoneId = phone.id;
      item->label = phone.label;
      item->model = phone.model;
      item->serial = phone.serial.isEmpty() ? phone.id : phone.serial;
      item->transport = phone.transport;
      item->isOnline = phone.online;
      item->stateDetail = phone.stateDetail;
      m_items.push_back(std::move(item));
    }
  }
}

const LayoutItem *LayoutWorkspaceModel::find(const LayoutSelection &selection) const
{
  if (selection.isEmpty()) {
    return nullptr;
  }
  for (const auto &item : m_items) {
    if (item->selection() == selection) {
      return item.get();
    }
    if (selection.isComputer() && item->kind() == LayoutItemKind::ComputerDisplay &&
        item->id().compare(selection.id(), Qt::CaseInsensitive) == 0) {
      const auto *computer = static_cast<const ComputerDisplayItem *>(item.get());
      if (selection.monitorIndex() < 0 || computer->monitorIndex == selection.monitorIndex()) {
        return item.get();
      }
    }
  }
  return nullptr;
}

QList<const LayoutItem *> LayoutWorkspaceModel::filtered(const QString &query, ScreenListFilter filter) const
{
  QList<const LayoutItem *> rows;
  for (const auto &item : m_items) {
    if (!item->matchesFilter(query)) {
      continue;
    }
    switch (filter) {
    case ScreenListFilter::All:
      break;
    case ScreenListFilter::Online:
      if (!item->online()) {
        continue;
      }
      break;
    case ScreenListFilter::Offline:
      if (item->online()) {
        continue;
      }
      break;
    case ScreenListFilter::Unplaced:
      if (item->placed()) {
        continue;
      }
      break;
    case ScreenListFilter::Phones:
      if (item->kind() != LayoutItemKind::RegisteredPhone && item->kind() != LayoutItemKind::DiscoveredPhone) {
        continue;
      }
      break;
    }
    rows.append(item.get());
  }
  return rows;
}

LayoutOverview LayoutWorkspaceModel::overview() const
{
  LayoutOverview overview;
  QStringList seenComputers;
  for (const auto &item : m_items) {
    switch (item->kind()) {
    case LayoutItemKind::ComputerDisplay: {
      const auto *computer = static_cast<const ComputerDisplayItem *>(item.get());
      if (!seenComputers.contains(computer->computerName, Qt::CaseInsensitive)) {
        seenComputers.append(computer->computerName);
        if (computer->isOnline && !computer->disabled) {
          ++overview.onlineComputers;
        }
      }
      break;
    }
    case LayoutItemKind::UnplacedComputer:
      ++overview.unplaced;
      break;
    case LayoutItemKind::RegisteredPhone:
      if (item->online()) {
        ++overview.onlinePhones;
      }
      if (!item->placed()) {
        ++overview.unplaced;
      }
      break;
    case LayoutItemKind::DiscoveredPhone:
      ++overview.unregistered;
      if (item->online()) {
        ++overview.onlinePhones;
      }
      break;
    case LayoutItemKind::None:
      break;
    }
  }
  return overview;
}

LayoutSelection LayoutWorkspaceModel::selectionForComputer(const QString &name) const
{
  for (const auto &item : m_items) {
    if (item->kind() == LayoutItemKind::ComputerDisplay && item->id().compare(name, Qt::CaseInsensitive) == 0) {
      return item->selection();
    }
    if (item->kind() == LayoutItemKind::UnplacedComputer && item->id().compare(name, Qt::CaseInsensitive) == 0) {
      return item->selection();
    }
  }
  return LayoutSelection::none();
}

LayoutSelection LayoutWorkspaceModel::selectionForPhone(const QString &id) const
{
  for (const auto &item : m_items) {
    if ((item->kind() == LayoutItemKind::RegisteredPhone || item->kind() == LayoutItemKind::DiscoveredPhone) &&
        item->id() == id) {
      return item->selection();
    }
  }
  return LayoutSelection::none();
}

} // namespace deskflow::gui

/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QString>

namespace deskflow::gui {

enum class LayoutItemKind
{
  None,
  ComputerDisplay,
  UnplacedComputer,
  RegisteredPhone,
  DiscoveredPhone
};

//! Unambiguous identity shared by the list, inspector, action panel, and canvas.
class LayoutSelection
{
public:
  LayoutSelection() = default;

  static LayoutSelection none()
  {
    return {};
  }

  static LayoutSelection computer(const QString &name, int monitorIndex = -1)
  {
    LayoutSelection selection;
    selection.m_kind = LayoutItemKind::ComputerDisplay;
    selection.m_id = name;
    selection.m_monitorIndex = monitorIndex;
    return selection;
  }

  static LayoutSelection unplacedComputer(const QString &name)
  {
    LayoutSelection selection;
    selection.m_kind = LayoutItemKind::UnplacedComputer;
    selection.m_id = name;
    return selection;
  }

  static LayoutSelection registeredPhone(const QString &id)
  {
    LayoutSelection selection;
    selection.m_kind = LayoutItemKind::RegisteredPhone;
    selection.m_id = id;
    return selection;
  }

  static LayoutSelection discoveredPhone(const QString &id)
  {
    LayoutSelection selection;
    selection.m_kind = LayoutItemKind::DiscoveredPhone;
    selection.m_id = id;
    return selection;
  }

  LayoutItemKind kind() const
  {
    return m_kind;
  }

  const QString &id() const
  {
    return m_id;
  }

  int monitorIndex() const
  {
    return m_monitorIndex;
  }

  bool isEmpty() const
  {
    return m_kind == LayoutItemKind::None || m_id.isEmpty();
  }

  bool isComputer() const
  {
    return m_kind == LayoutItemKind::ComputerDisplay;
  }

  bool isUnplacedComputer() const
  {
    return m_kind == LayoutItemKind::UnplacedComputer;
  }

  bool isRegisteredPhone() const
  {
    return m_kind == LayoutItemKind::RegisteredPhone;
  }

  bool isDiscoveredPhone() const
  {
    return m_kind == LayoutItemKind::DiscoveredPhone;
  }

  bool isPhone() const
  {
    return isRegisteredPhone() || isDiscoveredPhone();
  }

  bool operator==(const LayoutSelection &other) const
  {
    return m_kind == other.m_kind && m_id.compare(other.m_id, Qt::CaseInsensitive) == 0 &&
           m_monitorIndex == other.m_monitorIndex;
  }

  bool operator!=(const LayoutSelection &other) const
  {
    return !(*this == other);
  }

private:
  LayoutItemKind m_kind = LayoutItemKind::None;
  QString m_id;
  int m_monitorIndex = -1;
};

} // namespace deskflow::gui

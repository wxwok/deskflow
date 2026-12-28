/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "gui/config/ServerConfig.h"
#include "gui/phone/PhoneTypes.h"

#include <QList>
#include <QString>
#include <QStringList>

namespace deskflow::gui {

struct PhoneUndoState
{
  QString id;
  QString label;
  bool customLabel = false;
  bool placed = false;
  bool pinned = false;
  QString hideMode;
  int autoHideDelayMs = 3000;
  int originX = 0;
  int originY = 0;
  int width = 0;
  int height = 0;

  bool operator==(const PhoneUndoState &) const = default;
};

struct LayoutUndoSnapshot
{
  QList<LayoutComputer> layout;
  QStringList disabledComputers;
  QList<PhoneUndoState> phones;
  QString label;

  bool operator==(const LayoutUndoSnapshot &other) const
  {
    return layout == other.layout && disabledComputers == other.disabledComputers && phones == other.phones;
  }
};

//! Snapshot undo/redo for canvas moves and property-panel edits.
class LayoutUndoStack
{
public:
  static constexpr int kMaxDepth = 80;

  void clear();
  void reset(const LayoutUndoSnapshot &snapshot);
  bool canUndo() const
  {
    return m_index > 0;
  }
  bool canRedo() const
  {
    return m_index >= 0 && m_index + 1 < m_history.size();
  }
  void push(const LayoutUndoSnapshot &snapshot);
  LayoutUndoSnapshot undo();
  LayoutUndoSnapshot redo();
  const LayoutUndoSnapshot &current() const;
  int size() const
  {
    return m_history.size();
  }

private:
  QList<LayoutUndoSnapshot> m_history;
  int m_index = -1;
};

} // namespace deskflow::gui

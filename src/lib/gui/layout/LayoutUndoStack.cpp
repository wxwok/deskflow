/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/layout/LayoutUndoStack.h"

namespace deskflow::gui {

void LayoutUndoStack::clear()
{
  m_history.clear();
  m_index = -1;
}

void LayoutUndoStack::reset(const LayoutUndoSnapshot &snapshot)
{
  m_history = {snapshot};
  m_index = 0;
}

void LayoutUndoStack::push(const LayoutUndoSnapshot &snapshot)
{
  if (m_index >= 0 && m_index < m_history.size() && m_history.at(m_index) == snapshot) {
    return;
  }
  while (m_history.size() > m_index + 1) {
    m_history.removeLast();
  }
  m_history.append(snapshot);
  if (m_history.size() > kMaxDepth) {
    m_history.removeFirst();
  }
  m_index = m_history.size() - 1;
}

LayoutUndoSnapshot LayoutUndoStack::undo()
{
  if (!canUndo()) {
    return current();
  }
  --m_index;
  return m_history.at(m_index);
}

LayoutUndoSnapshot LayoutUndoStack::redo()
{
  if (!canRedo()) {
    return current();
  }
  ++m_index;
  return m_history.at(m_index);
}

const LayoutUndoSnapshot &LayoutUndoStack::current() const
{
  static const LayoutUndoSnapshot empty;
  if (m_index < 0 || m_index >= m_history.size()) {
    return empty;
  }
  return m_history.at(m_index);
}

} // namespace deskflow::gui

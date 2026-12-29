/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "gui/layout/LayoutSelection.h"
#include "gui/layout/LayoutWorkspaceModel.h"

#include <QWidget>

class QComboBox;
class QLineEdit;
class QListWidget;
class QListWidgetItem;

//! Far-left list of every computer display, unplaced client, and Android phone.
class ScreenListPanel : public QWidget
{
  Q_OBJECT

public:
  explicit ScreenListPanel(QWidget *parent = nullptr);

  void setModel(const deskflow::gui::LayoutWorkspaceModel *model);
  void setSelection(const deskflow::gui::LayoutSelection &selection);
  deskflow::gui::LayoutSelection selection() const;
  void refresh();

Q_SIGNALS:
  void selectionChosen(const deskflow::gui::LayoutSelection &selection);

private:
  void rebuild();
  void applyFilter();
  QListWidgetItem *itemFor(const deskflow::gui::LayoutSelection &selection) const;

  const deskflow::gui::LayoutWorkspaceModel *m_model = nullptr;
  QLineEdit *m_search = nullptr;
  QComboBox *m_filter = nullptr;
  QListWidget *m_list = nullptr;
  deskflow::gui::LayoutSelection m_selection;
  bool m_syncing = false;
};

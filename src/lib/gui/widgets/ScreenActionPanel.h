/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "gui/layout/LayoutItem.h"
#include "gui/layout/LayoutSelection.h"

#include <QWidget>

class QLabel;
class QPushButton;
class QVBoxLayout;

//! Context-sensitive actions for the current layout selection.
class ScreenActionPanel : public QWidget
{
  Q_OBJECT

public:
  explicit ScreenActionPanel(QWidget *parent = nullptr);

  void
  showItem(const deskflow::gui::LayoutItem *item, bool server, bool canFront, bool canUp, bool canDown, bool canBack);

Q_SIGNALS:
  void enableDisableRequested();
  void lockToggleRequested();
  void stackFrontRequested();
  void stackUpRequested();
  void stackDownRequested();
  void stackBackRequested();
  void centerRequested();
  void snapAlignRequested();
  void refreshGeometryRequested();
  void placeRequested();
  void showHidePhoneRequested();
  void openControlsRequested();
  void openAppsRequested();
  void openClipboardRequested();
  void pinToggleRequested();
  void removeFromLayoutRequested();
  void unregisterRequested();
  void registerAndPlaceRequested();

private:
  QPushButton *makeButton(const QString &text, const QString &objectName);
  void hideAll();
  void setButtonVisible(QPushButton *button, bool visible);

  QLabel *m_title = nullptr;
  QLabel *m_hint = nullptr;
  QVBoxLayout *m_buttons = nullptr;
  QPushButton *m_disable = nullptr;
  QPushButton *m_lock = nullptr;
  QPushButton *m_front = nullptr;
  QPushButton *m_up = nullptr;
  QPushButton *m_down = nullptr;
  QPushButton *m_back = nullptr;
  QPushButton *m_center = nullptr;
  QPushButton *m_snap = nullptr;
  QPushButton *m_refresh = nullptr;
  QPushButton *m_place = nullptr;
  QPushButton *m_showPhone = nullptr;
  QPushButton *m_controls = nullptr;
  QPushButton *m_apps = nullptr;
  QPushButton *m_clip = nullptr;
  QPushButton *m_pin = nullptr;
  QPushButton *m_unplace = nullptr;
  QPushButton *m_unregister = nullptr;
  QPushButton *m_register = nullptr;
};

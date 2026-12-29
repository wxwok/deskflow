/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "gui/layout/LayoutItem.h"
#include "gui/layout/LayoutSelection.h"
#include "gui/layout/LayoutWorkspaceModel.h"

#include <QWidget>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QSpinBox;
class QStackedWidget;

//! Middle-left inspector for the current layout selection, or global phone settings.
class ScreenPropertyPanel : public QWidget
{
  Q_OBJECT

public:
  explicit ScreenPropertyPanel(QWidget *parent = nullptr);

  void showOverview(const deskflow::gui::LayoutOverview &overview);
  void showItem(const deskflow::gui::LayoutItem *item, bool server);
  void setValidationMessage(const QString &message);
  void setGlobalPhoneSettings(const QString &adb, const QString &scrcpy, const QString &clipboardShortcut);
  void setShowPhoneHotEdges(bool show);

  int originX() const;
  int originY() const;
  int zOrder() const;
  QString editedName() const;
  //! Interpret in-progress spin boxes without emitting a layout commit.
  void finishEditingWithoutCommit();
  void setCommitSuppressed(bool suppressed);

Q_SIGNALS:
  void originPreviewed(int x, int y);
  void originEdited(int x, int y);
  void zOrderPreviewed(int z);
  void zOrderEdited(int z);
  void nameEdited(const QString &name);
  void lockedToggled(bool locked);
  void disabledToggled(bool disabled);
  void hideModeChanged(const QString &mode, int delaySeconds);
  void adbPathEdited(const QString &path);
  void scrcpyPathEdited(const QString &path);
  void clipboardShortcutEdited(const QString &shortcut);
  void showPhoneHotEdgesToggled(bool show);

private:
  void showComputer(const deskflow::gui::ComputerDisplayItem &item, bool server);
  void showRegisteredPhone(const deskflow::gui::RegisteredPhoneItem &item);
  void showDiscoveredPhone(const deskflow::gui::DiscoveredPhoneItem &item);
  void showUnplaced(const deskflow::gui::UnplacedComputerItem &item);
  bool applyOriginFromFields(bool commit);
  bool applyZOrderFromFields(bool commit);

  QStackedWidget *m_stack = nullptr;
  QLabel *m_overview = nullptr;
  QLineEdit *m_adb = nullptr;
  QLineEdit *m_scrcpy = nullptr;
  QLineEdit *m_clipboard = nullptr;
  QCheckBox *m_showHotEdges = nullptr;
  QLabel *m_globalError = nullptr;

  QLabel *m_computerTitle = nullptr;
  QLabel *m_computerBadge = nullptr;
  QLabel *m_computerDisplay = nullptr;
  QSpinBox *m_computerX = nullptr;
  QSpinBox *m_computerY = nullptr;
  QLabel *m_computerSize = nullptr;
  QSpinBox *m_computerZ = nullptr;
  QCheckBox *m_computerLocked = nullptr;
  QCheckBox *m_computerDisabled = nullptr;
  QLabel *m_computerEdges = nullptr;
  QLabel *m_computerError = nullptr;

  QLineEdit *m_phoneName = nullptr;
  QLabel *m_phoneSerial = nullptr;
  QLabel *m_phoneTransport = nullptr;
  QLabel *m_phoneBattery = nullptr;
  QComboBox *m_phoneHideMode = nullptr;
  QSpinBox *m_phoneDelay = nullptr;
  QSpinBox *m_phoneX = nullptr;
  QSpinBox *m_phoneY = nullptr;
  QLabel *m_phoneSize = nullptr;
  QLabel *m_phoneApps = nullptr;
  QLabel *m_phoneEdges = nullptr;
  QLabel *m_phoneError = nullptr;

  QLabel *m_discovered = nullptr;
  QLabel *m_unplaced = nullptr;
  QLabel *m_status = nullptr;
  bool m_syncing = false;
  bool m_editingPhone = false;
  bool m_suppressCommit = false;
};

/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "gui/phone/PhoneTypes.h"

#include <QPalette>
#include <QRect>
#include <QSize>
#include <QWidget>

class QDialog;
class QScrollArea;
class QWheelEvent;

class QHBoxLayout;
class QLabel;
class QPushButton;
class QVBoxLayout;

namespace deskflow::phone {

class PhoneBatteryIcon;

class PhoneBezel : public QWidget
{
  Q_OBJECT

public:
  //! \p userPlaced keeps a title bar so the compositor cannot strand a frameless bar.
  explicit PhoneBezel(const QString &phoneId, bool userPlaced = false, QWidget *parent = nullptr);

  QString phoneId() const
  {
    return m_phoneId;
  }
  bool userPlaced() const
  {
    return m_userPlaced;
  }
  void setPinned(bool pinned);
  void setHideMode(const QString &mode, int autoHideDelayMs);
  QString hideMode() const
  {
    return m_hideMode;
  }
  int autoHideDelayMs() const
  {
    return m_autoHideDelayMs;
  }
  bool optionsOpen() const
  {
    return m_optionsOpen;
  }
  QRect optionsFrameGeometry() const;
  quintptr optionsWinId() const;
  void setBattery(int percent, bool charging = false);
  void setMuted(bool muted);
  void setDisplayName(const QString &name);
  void setApps(const QList<PhoneApp> &apps);
  void applyTheme(const QPalette &palette);
  QSize compactSize() const;
  //! Cap the bezel height. Extra pinned apps scroll instead of shrinking buttons.
  void setMaximumBezelHeight(int height);
  int maximumBezelHeight() const
  {
    return m_maximumBezelHeight;
  }
  QScrollArea *appsScrollArea() const
  {
    return m_scroll;
  }
  QScrollArea *contentScrollArea() const
  {
    return m_scroll;
  }
  QWidget *contentWidget() const
  {
    return m_content;
  }
  QList<PhoneApp> apps() const
  {
    return m_apps;
  }
  bool dragActive() const
  {
    return m_dragActive;
  }

Q_SIGNALS:
  void pinToggled(const QString &phoneId, bool pinned);
  void hideOptionsChanged(const QString &phoneId, const QString &hideMode, int autoHideDelayMs);
  void optionsOpenChanged(const QString &phoneId, bool open);
  void keyRequested(const QString &phoneId, deskflow::phone::PhoneKey key);
  void clipboardRequested(const QString &phoneId);
  void pasteRequested(const QString &phoneId);
  void hideRequested(const QString &phoneId);
  void muteToggled(const QString &phoneId, bool muted);
  void appsRequested(const QString &phoneId);
  void appLaunchRequested(const QString &phoneId, const QString &packageName);
  void filesDropped(const QString &phoneId, const QStringList &paths);
  void windowDeactivated(const QString &phoneId);

protected:
  void closeEvent(QCloseEvent *event) override;
  void changeEvent(QEvent *event) override;
  void dragEnterEvent(QDragEnterEvent *event) override;
  void dragLeaveEvent(QDragLeaveEvent *event) override;
  void dropEvent(QDropEvent *event) override;
  bool eventFilter(QObject *watched, QEvent *event) override;

private:
  QPushButton *addButton(const QString &text, const QString &tip, PhoneKey key);
  void rebuildApps();
  void applyChrome();
  void openOptions();
  int desiredHeight() const;
  int buttonHeight() const;
  void syncAppsScrollHeight();
  void installWheelFilters(QWidget *root);
  bool appsMatch(const QList<PhoneApp> &apps) const;

  QString m_phoneId;
  bool m_userPlaced = false;
  bool m_pinned = false;
  bool m_muted = false;
  bool m_dragActive = false;
  QLabel *m_battery = nullptr;
  PhoneBatteryIcon *m_batteryIcon = nullptr;
  QPushButton *m_pin = nullptr;
  QPushButton *m_options = nullptr;
  QString m_hideMode = QStringLiteral("focus_loss");
  QString m_hideModeBeforePin = QStringLiteral("focus_loss");
  int m_autoHideDelayMs = 3000;
  bool m_optionsOpen = false;
  QDialog *m_optionsDialog = nullptr;
  QPushButton *m_mute = nullptr;
  QVBoxLayout *m_appsLayout = nullptr;
  QScrollArea *m_scroll = nullptr;
  QWidget *m_content = nullptr;
  QWidget *m_appsHost = nullptr;
  bool m_forwardingWheel = false;
  int m_maximumBezelHeight = 0;
  QList<PhoneApp> m_apps;
};

//! Sits on the desktop side of the bezel so leaving the phone can be seen without a global cursor.
class PhoneExitSensor : public QWidget
{
  Q_OBJECT

public:
  explicit PhoneExitSensor(QWidget *parent = nullptr);

protected:
  void paintEvent(QPaintEvent *event) override;
};

} // namespace deskflow::phone

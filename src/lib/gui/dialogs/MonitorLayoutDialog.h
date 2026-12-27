/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "gui/config/ServerConfig.h"

#include <QDialog>

class MonitorLayoutWidget;
class QCloseEvent;

//! Monitor layout by itself, opened from the tray or the View menu.
class MonitorLayoutDialog : public QDialog
{
  Q_OBJECT

public:
  MonitorLayoutDialog(ServerConfig &config, QWidget *parent = nullptr);

  MonitorLayoutWidget *layoutWidget() const
  {
    return m_layout;
  }

  void applyReportedGeometry(const QString &computer, const QString &monitors);
  void refreshMonitorDiscovery();

Q_SIGNALS:
  //! The layout was written with the same save the Configure Server layout page uses.
  void layoutSaved();

protected:
  void closeEvent(QCloseEvent *event) override;
  void changeEvent(QEvent *event) override;

private:
  void persistLayout();

  ServerConfig &m_config;
  MonitorLayoutWidget *m_layout = nullptr;
};

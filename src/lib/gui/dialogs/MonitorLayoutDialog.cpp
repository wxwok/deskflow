/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "MonitorLayoutDialog.h"

#include "gui/config/LayoutClients.h"
#include "gui/widgets/MonitorLayoutWidget.h"

#include <QCloseEvent>
#include <QVBoxLayout>

MonitorLayoutDialog::MonitorLayoutDialog(ServerConfig &config, QWidget *parent)
    : QDialog(parent),
      m_config(config),
      m_layout(new MonitorLayoutWidget(config, this))
{
  setWindowTitle(tr("Monitor layout"));
  setWindowFlags(windowFlags() | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
  auto *layout = new QVBoxLayout(this);
  layout->addWidget(m_layout);
  resize(1280, 860);
  connect(m_layout, &MonitorLayoutWidget::layoutChanged, this, &MonitorLayoutDialog::persistLayout);
  connect(m_layout, &MonitorLayoutWidget::authoritativeLayoutChanged, this, &MonitorLayoutDialog::persistLayout);
}

void MonitorLayoutDialog::applyReportedGeometry(const QString &computer, const QString &monitors)
{
  if (m_layout != nullptr) {
    m_layout->applyReportedGeometry(computer, monitors);
  }
}

void MonitorLayoutDialog::refreshMonitorDiscovery()
{
  if (m_layout != nullptr) {
    m_layout->reloadDiscovery();
  }
}

void MonitorLayoutDialog::persistLayout()
{
  if (m_layout == nullptr) {
    return;
  }
  if (m_config.useExternalConfig()) {
    // Configure Server writes an external layout on Save. This window has no Save
    // button, so the same write happens as soon as the layout changes.
    if (!m_layout->hasPendingLayoutWrite()) {
      return;
    }
    if (!m_layout->commitPendingLayout()) {
      return;
    }
  } else {
    deskflow::saveInternalMonitorLayout(m_config);
  }
  Q_EMIT layoutSaved();
}

void MonitorLayoutDialog::closeEvent(QCloseEvent *event)
{
  if (m_layout != nullptr && m_config.useExternalConfig() && m_layout->hasPendingLayoutWrite()) {
    if (!m_layout->commitPendingLayout()) {
      event->ignore();
      return;
    }
    Q_EMIT layoutSaved();
  }
  QDialog::closeEvent(event);
}

void MonitorLayoutDialog::changeEvent(QEvent *event)
{
  if (event->type() == QEvent::LanguageChange) {
    setWindowTitle(tr("Monitor layout"));
  }
  QDialog::changeEvent(event);
}

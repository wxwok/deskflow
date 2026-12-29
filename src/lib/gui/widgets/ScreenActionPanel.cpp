/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/widgets/ScreenActionPanel.h"

#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

ScreenActionPanel::ScreenActionPanel(QWidget *parent) : QWidget(parent)
{
  setObjectName(QStringLiteral("screen-action-panel"));
  auto *outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  auto *scroll = new QScrollArea(this);
  scroll->setObjectName(QStringLiteral("screen-action-scroll"));
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  auto *content = new QWidget(scroll);
  auto *layout = new QVBoxLayout(content);
  layout->setContentsMargins(8, 8, 8, 8);
  m_title = new QLabel(tr("Actions"), content);
  m_title->setObjectName(QStringLiteral("screen-action-heading"));
  m_hint = new QLabel(tr("Select a screen or phone to see actions."), content);
  m_hint->setWordWrap(true);
  m_buttons = new QVBoxLayout();
  m_buttons->setContentsMargins(0, 0, 0, 0);
  m_disable = makeButton(tr("Disable"), QStringLiteral("action-disable"));
  m_lock = makeButton(tr("Unlock screens"), QStringLiteral("action-lock"));
  m_front = makeButton(tr("Bring to front"), QStringLiteral("stack-front"));
  m_up = makeButton(tr("Move up one"), QStringLiteral("stack-up"));
  m_down = makeButton(tr("Move down one"), QStringLiteral("stack-down"));
  m_back = makeButton(tr("Send to back"), QStringLiteral("stack-back"));
  m_center = makeButton(tr("Center in view"), QStringLiteral("action-center"));
  m_snap = makeButton(tr("Snap to nearest neighbor"), QStringLiteral("action-snap"));
  m_refresh = makeButton(tr("Refresh reported geometry"), QStringLiteral("action-refresh"));
  m_place = makeButton(tr("Place in layout"), QStringLiteral("action-place"));
  m_showPhone = makeButton(tr("Show / hide phone window"), QStringLiteral("action-show-phone"));
  m_controls = makeButton(tr("Open controls"), QStringLiteral("action-controls"));
  m_apps = makeButton(tr("Apps"), QStringLiteral("action-apps"));
  m_clip = makeButton(tr("Clip"), QStringLiteral("action-clip"));
  m_pin = makeButton(tr("Pin"), QStringLiteral("action-pin"));
  m_unplace = makeButton(tr("Remove from layout"), QStringLiteral("action-unplace"));
  m_unregister = makeButton(tr("Unregister"), QStringLiteral("action-unregister"));
  m_register = makeButton(tr("Register & place in layout"), QStringLiteral("action-register"));
  connect(m_disable, &QPushButton::clicked, this, &ScreenActionPanel::enableDisableRequested);
  connect(m_lock, &QPushButton::clicked, this, &ScreenActionPanel::lockToggleRequested);
  connect(m_front, &QPushButton::clicked, this, &ScreenActionPanel::stackFrontRequested);
  connect(m_up, &QPushButton::clicked, this, &ScreenActionPanel::stackUpRequested);
  connect(m_down, &QPushButton::clicked, this, &ScreenActionPanel::stackDownRequested);
  connect(m_back, &QPushButton::clicked, this, &ScreenActionPanel::stackBackRequested);
  connect(m_center, &QPushButton::clicked, this, &ScreenActionPanel::centerRequested);
  connect(m_snap, &QPushButton::clicked, this, &ScreenActionPanel::snapAlignRequested);
  connect(m_refresh, &QPushButton::clicked, this, &ScreenActionPanel::refreshGeometryRequested);
  connect(m_place, &QPushButton::clicked, this, &ScreenActionPanel::placeRequested);
  connect(m_showPhone, &QPushButton::clicked, this, &ScreenActionPanel::showHidePhoneRequested);
  connect(m_controls, &QPushButton::clicked, this, &ScreenActionPanel::openControlsRequested);
  connect(m_apps, &QPushButton::clicked, this, &ScreenActionPanel::openAppsRequested);
  connect(m_clip, &QPushButton::clicked, this, &ScreenActionPanel::openClipboardRequested);
  connect(m_pin, &QPushButton::clicked, this, &ScreenActionPanel::pinToggleRequested);
  connect(m_unplace, &QPushButton::clicked, this, &ScreenActionPanel::removeFromLayoutRequested);
  connect(m_unregister, &QPushButton::clicked, this, &ScreenActionPanel::unregisterRequested);
  connect(m_register, &QPushButton::clicked, this, &ScreenActionPanel::registerAndPlaceRequested);
  layout->addWidget(m_title);
  layout->addWidget(m_hint);
  layout->addLayout(m_buttons);
  layout->addStretch(1);
  scroll->setWidget(content);
  outer->addWidget(scroll);
  hideAll();
}

QPushButton *ScreenActionPanel::makeButton(const QString &text, const QString &objectName)
{
  auto *button = new QPushButton(text, this);
  button->setObjectName(objectName);
  m_buttons->addWidget(button);
  return button;
}

void ScreenActionPanel::setButtonVisible(QPushButton *button, bool visible)
{
  if (button != nullptr && button->isVisible() != visible) {
    button->setVisible(visible);
  }
}

void ScreenActionPanel::hideAll()
{
  const auto buttons = findChildren<QPushButton *>();
  for (auto *button : buttons) {
    setButtonVisible(button, false);
  }
}

void ScreenActionPanel::showItem(
    const deskflow::gui::LayoutItem *item, bool server, bool canFront, bool canUp, bool canDown, bool canBack
)
{
  hideAll();
  setButtonVisible(m_front, true);
  setButtonVisible(m_up, true);
  setButtonVisible(m_down, true);
  setButtonVisible(m_back, true);
  m_front->setEnabled(canFront);
  m_up->setEnabled(canUp);
  m_down->setEnabled(canDown);
  m_back->setEnabled(canBack);

  if (item == nullptr) {
    m_title->setText(tr("Actions"));
    if (!m_hint->isVisible()) {
      m_hint->show();
    }
    return;
  }

  if (m_hint->isVisible()) {
    m_hint->hide();
  }
  m_title->setText(tr("Actions · %1").arg(item->title()));
  switch (item->kind()) {
  case deskflow::gui::LayoutItemKind::ComputerDisplay: {
    const auto *computer = static_cast<const deskflow::gui::ComputerDisplayItem *>(item);
    if (!server) {
      m_disable->setText(computer->disabled ? tr("Enable") : tr("Disable"));
      setButtonVisible(m_disable, true);
      m_lock->setText(computer->locked ? tr("Unlock screens") : tr("Lock screens"));
      setButtonVisible(m_lock, true);
      setButtonVisible(m_snap, true);
    }
    setButtonVisible(m_center, true);
    setButtonVisible(m_refresh, true);
    break;
  }
  case deskflow::gui::LayoutItemKind::UnplacedComputer:
    m_place->setText(tr("Place in layout"));
    setButtonVisible(m_place, true);
    break;
  case deskflow::gui::LayoutItemKind::RegisteredPhone: {
    const auto *phone = static_cast<const deskflow::gui::RegisteredPhoneItem *>(item);
    if (phone->isOnline) {
      setButtonVisible(m_showPhone, true);
      setButtonVisible(m_controls, true);
    }
    setButtonVisible(m_apps, true);
    setButtonVisible(m_clip, true);
    m_pin->setText(phone->pinned ? tr("Unpin") : tr("Pin"));
    setButtonVisible(m_pin, true);
    if (phone->isPlaced) {
      setButtonVisible(m_unplace, true);
      setButtonVisible(m_center, true);
    } else {
      m_place->setText(tr("Place in layout"));
      setButtonVisible(m_place, true);
    }
    setButtonVisible(m_unregister, true);
    break;
  }
  case deskflow::gui::LayoutItemKind::DiscoveredPhone:
    setButtonVisible(m_register, true);
    break;
  case deskflow::gui::LayoutItemKind::None:
    break;
  }
}

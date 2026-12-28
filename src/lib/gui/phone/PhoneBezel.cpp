/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/phone/PhoneBezel.h"

#include <QCloseEvent>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QLabel>
#include <QMimeData>
#include <QPushButton>
#include <QSizePolicy>
#include <QVBoxLayout>

#include <algorithm>

namespace deskflow::phone {

PhoneBezel::PhoneBezel(const QString &phoneId, bool userPlaced, QWidget *parent)
    : QWidget(parent),
      m_phoneId(phoneId),
      m_userPlaced(userPlaced)
{
  if (m_userPlaced) {
    setWindowFlags(Qt::Tool | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
    setWindowTitle(tr("Phone controls"));
    resize(240, 560);
  } else {
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool);
  }
  setAcceptDrops(true);
  setFocusPolicy(Qt::ClickFocus);
  setAutoFillBackground(true);
  QFont bezelFont = font();
  bezelFont.setPixelSize(25);
  setFont(bezelFont);
  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(6, 6, 6, 6);
  layout->setSpacing(3);
  m_battery = new QLabel(phoneBatteryLabel(-1), this);
  m_battery->setObjectName(QStringLiteral("phone-battery"));
  layout->addWidget(m_battery);
  m_pin = new QPushButton(tr("Pin"), this);
  m_pin->setObjectName(QStringLiteral("phone-pin"));
  m_pin->setCheckable(true);
  m_pin->setToolTip(tr("Keep the phone window open after the pointer leaves."));
  layout->addWidget(m_pin);
  connect(m_pin, &QPushButton::toggled, this, [this](bool pinned) {
    m_pinned = pinned;
    m_pin->setText(pinned ? tr("Unpin") : tr("Pin"));
    Q_EMIT pinToggled(m_phoneId, pinned);
  });
  layout->addWidget(addButton(tr("Back"), tr("Back"), PhoneKey::Back));
  layout->addWidget(addButton(tr("Home"), tr("Home"), PhoneKey::Home));
  layout->addWidget(addButton(tr("Recents"), tr("Recents"), PhoneKey::Recents));
  layout->addWidget(addButton(tr("Power"), tr("Power"), PhoneKey::Power));
  layout->addWidget(addButton(tr("Off"), tr("Screen off"), PhoneKey::ScreenOff));
  layout->addWidget(addButton(tr("On"), tr("Screen on"), PhoneKey::ScreenOn));
  layout->addWidget(addButton(tr("Vol+"), tr("Volume +"), PhoneKey::VolumeUp));
  layout->addWidget(addButton(tr("Vol-"), tr("Volume -"), PhoneKey::VolumeDown));
  m_mute = new QPushButton(tr("Mute"), this);
  m_mute->setObjectName(QStringLiteral("phone-mute"));
  m_mute->setCheckable(true);
  m_mute->setToolTip(tr("Mute audio"));
  layout->addWidget(m_mute);
  connect(m_mute, &QPushButton::toggled, this, [this](bool muted) {
    m_muted = muted;
    m_mute->setText(muted ? tr("Unmute") : tr("Mute"));
    m_mute->setToolTip(muted ? tr("Unmute audio") : tr("Mute audio"));
    Q_EMIT muteToggled(m_phoneId, muted);
  });
  layout->addWidget(addButton(tr("Notify"), tr("Notifications"), PhoneKey::Notifications));
  layout->addWidget(addButton(tr("Keys"), tr("Keyboard layout"), PhoneKey::KeyboardLayout));
  auto *paste = new QPushButton(tr("Paste"), this);
  paste->setObjectName(QStringLiteral("phone-paste"));
  paste->setToolTip(tr("Paste clipboard"));
  layout->addWidget(paste);
  connect(paste, &QPushButton::clicked, this, [this]() { Q_EMIT pasteRequested(m_phoneId); });
  auto *editor = new QPushButton(tr("Clip"), this);
  editor->setObjectName(QStringLiteral("phone-clip"));
  editor->setToolTip(tr("Clipboard editor"));
  layout->addWidget(editor);
  connect(editor, &QPushButton::clicked, this, [this]() { Q_EMIT clipboardRequested(m_phoneId); });
  auto *apps = new QPushButton(tr("Apps"), this);
  apps->setObjectName(QStringLiteral("phone-apps"));
  apps->setToolTip(tr("Pin apps"));
  layout->addWidget(apps);
  connect(apps, &QPushButton::clicked, this, [this]() { Q_EMIT appsRequested(m_phoneId); });
  m_appsLayout = new QVBoxLayout();
  layout->addLayout(m_appsLayout);
  auto *hide = new QPushButton(tr("Hide"), this);
  hide->setObjectName(QStringLiteral("phone-hide"));
  hide->setToolTip(tr("Hide the phone window"));
  layout->addWidget(hide);
  connect(hide, &QPushButton::clicked, this, [this]() { Q_EMIT hideRequested(m_phoneId); });
  auto *dropHint = new QLabel(tr("Drop"), this);
  dropHint->setAlignment(Qt::AlignCenter);
  dropHint->setToolTip(tr("Drop files here or on the phone picture"));
  layout->addWidget(dropHint);
  applyChrome();
}

void PhoneBezel::applyChrome()
{
  setStyleSheet(QStringLiteral(
      "PhoneBezel { background: palette(window); color: palette(window-text); font-size: 25px; }"
      "QLabel { color: palette(window-text); background: transparent; font-size: 25px; }"
      "QPushButton { color: palette(button-text); background: palette(button);"
      " border: 1px solid palette(mid); padding: 2px 8px; font-size: 25px; }"
  ));
  const int buttonHeight = fontMetrics().height() + 8;
  for (auto *button : findChildren<QPushButton *>()) {
    button->setMinimumHeight(buttonHeight);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  }
}

void PhoneBezel::applyTheme(const QPalette &palette)
{
  setPalette(palette);
  for (auto *child : findChildren<QWidget *>()) {
    child->setPalette(palette);
  }
  applyChrome();
}

QSize PhoneBezel::compactSize() const
{
  const QSize hint = sizeHint();
  return QSize(std::max(32, hint.width()), std::max(1, hint.height()));
}

QPushButton *PhoneBezel::addButton(const QString &text, const QString &tip, PhoneKey key)
{
  auto *button = new QPushButton(text, this);
  button->setToolTip(tip);
  connect(button, &QPushButton::clicked, this, [this, key]() { Q_EMIT keyRequested(m_phoneId, key); });
  return button;
}

void PhoneBezel::setPinned(bool pinned)
{
  m_pinned = pinned;
  m_pin->blockSignals(true);
  m_pin->setChecked(pinned);
  m_pin->setText(pinned ? tr("Unpin") : tr("Pin"));
  m_pin->blockSignals(false);
}

void PhoneBezel::setBattery(int percent)
{
  m_battery->setText(phoneBatteryLabel(percent));
  m_battery->setToolTip(percent < 0 ? tr("Battery unknown") : tr("Battery %1%").arg(percent));
}

void PhoneBezel::setDisplayName(const QString &name)
{
  if (m_userPlaced) {
    setWindowTitle(name.trimmed().isEmpty() ? tr("Phone controls") : name.trimmed());
  }
}

void PhoneBezel::setMuted(bool muted)
{
  m_muted = muted;
  m_mute->blockSignals(true);
  m_mute->setChecked(muted);
  m_mute->setText(muted ? tr("Unmute") : tr("Mute"));
  m_mute->setToolTip(muted ? tr("Unmute audio") : tr("Mute audio"));
  m_mute->blockSignals(false);
}

void PhoneBezel::setApps(const QList<PhoneApp> &apps)
{
  m_apps = apps;
  rebuildApps();
}

void PhoneBezel::rebuildApps()
{
  while (QLayoutItem *item = m_appsLayout->takeAt(0)) {
    if (auto *widget = item->widget()) {
      widget->deleteLater();
    }
    delete item;
  }
  for (const auto &app : m_apps) {
    auto *button = new QPushButton(app.label.isEmpty() ? app.packageName : app.label, this);
    button->setMinimumHeight(fontMetrics().height() + 8);
    button->setToolTip(app.packageName);
    const auto package = app.packageName;
    connect(button, &QPushButton::clicked, this, [this, package]() { Q_EMIT appLaunchRequested(m_phoneId, package); });
    m_appsLayout->addWidget(button);
  }
  applyChrome();
}

void PhoneBezel::closeEvent(QCloseEvent *event)
{
  QWidget::closeEvent(event);
  Q_EMIT hideRequested(m_phoneId);
}

void PhoneBezel::changeEvent(QEvent *event)
{
  QWidget::changeEvent(event);
  if (event->type() == QEvent::WindowDeactivate) {
    Q_EMIT windowDeactivated(m_phoneId);
  }
}

void PhoneBezel::dragEnterEvent(QDragEnterEvent *event)
{
  if (event->mimeData()->hasUrls()) {
    m_dragActive = true;
    event->acceptProposedAction();
    return;
  }
  event->ignore();
}

void PhoneBezel::dragLeaveEvent(QDragLeaveEvent *event)
{
  m_dragActive = false;
  QWidget::dragLeaveEvent(event);
}

void PhoneBezel::dropEvent(QDropEvent *event)
{
  m_dragActive = false;
  QStringList paths;
  for (const auto &url : event->mimeData()->urls()) {
    if (url.isLocalFile()) {
      paths.append(url.toLocalFile());
    }
  }
  if (!paths.isEmpty()) {
    event->acceptProposedAction();
    Q_EMIT filesDropped(m_phoneId, paths);
    return;
  }
  event->ignore();
}

PhoneExitSensor::PhoneExitSensor(QWidget *parent) : QWidget(parent)
{
  setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool | Qt::WindowDoesNotAcceptFocus);
  setAttribute(Qt::WA_ShowWithoutActivating, true);
  setAttribute(Qt::WA_TranslucentBackground, true);
}

void PhoneExitSensor::paintEvent(QPaintEvent *)
{
}

} // namespace deskflow::phone

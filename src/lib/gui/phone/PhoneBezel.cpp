/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/phone/PhoneBezel.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSizePolicy>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace deskflow::phone {

class PhoneBatteryIcon : public QWidget
{
public:
  explicit PhoneBatteryIcon(QWidget *parent = nullptr) : QWidget(parent)
  {
    setFixedSize(28, 16);
  }

  void setLevel(int percent, bool charging)
  {
    m_percent = percent;
    m_charging = charging;
    update();
  }

protected:
  void paintEvent(QPaintEvent *) override
  {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QColor ink = palette().color(QPalette::WindowText);
    if (m_percent >= 0 && m_percent <= 20) {
      ink = m_percent <= 10 ? QColor(QStringLiteral("#e01b24")) : QColor(QStringLiteral("#e5a50a"));
    }
    painter.setPen(QPen(ink, 1.4));
    painter.setBrush(Qt::NoBrush);
    const QRectF body(1.0, 2.0, 22.0, 12.0);
    painter.drawRoundedRect(body, 2.0, 2.0);
    painter.setBrush(ink);
    painter.drawRoundedRect(QRectF(23.5, 5.5, 3.0, 5.0), 1.0, 1.0);
    if (m_percent > 0) {
      const qreal fill = 18.0 * std::clamp(m_percent, 0, 100) / 100.0;
      painter.drawRoundedRect(QRectF(3.0, 4.0, fill, 8.0), 1.0, 1.0);
    }
    if (m_charging) {
      QPolygonF bolt;
      bolt << QPointF(12.0, 3.0) << QPointF(8.5, 8.5) << QPointF(11.5, 8.5) << QPointF(10.0, 13.0) << QPointF(15.5, 7.0)
           << QPointF(12.2, 7.0);
      painter.setPen(Qt::NoPen);
      painter.setBrush(palette().color(QPalette::Window));
      painter.drawPolygon(bolt);
      painter.setBrush(ink);
      painter.drawPolygon(bolt);
    }
  }

private:
  int m_percent = -1;
  bool m_charging = false;
};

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
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowStaysOnTopHint);
  }
  setAcceptDrops(true);
  setFocusPolicy(Qt::ClickFocus);
  setAutoFillBackground(true);
  QFont bezelFont = font();
  bezelFont.setPixelSize(25);
  setFont(bezelFont);
  auto *outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  outer->setSpacing(0);
  m_scroll = new QScrollArea(this);
  m_scroll->setObjectName(QStringLiteral("phone-bezel-scroll"));
  m_scroll->setWidgetResizable(true);
  m_scroll->setFrameShape(QFrame::NoFrame);
  m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  m_scroll->setFocusPolicy(Qt::NoFocus);
  m_content = new QWidget(m_scroll);
  m_content->setObjectName(QStringLiteral("phone-bezel-content"));
  m_content->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
  auto *layout = new QVBoxLayout(m_content);
  layout->setContentsMargins(6, 6, 6, 6);
  layout->setSpacing(3);
  auto *batteryRow = new QHBoxLayout();
  batteryRow->setContentsMargins(0, 0, 0, 0);
  batteryRow->setSpacing(4);
  m_batteryIcon = new PhoneBatteryIcon(m_content);
  m_battery = new QLabel(phoneBatteryLabel(-1), m_content);
  m_battery->setObjectName(QStringLiteral("phone-battery"));
  batteryRow->addWidget(m_batteryIcon, 0, Qt::AlignVCenter);
  batteryRow->addWidget(m_battery, 1, Qt::AlignVCenter);
  layout->addLayout(batteryRow);
  m_pin = new QPushButton(tr("Pin"), m_content);
  m_pin->setObjectName(QStringLiteral("phone-pin"));
  m_pin->setCheckable(true);
  m_pin->setToolTip(tr("Keep the phone window open after the pointer leaves."));
  layout->addWidget(m_pin);
  connect(m_pin, &QPushButton::toggled, this, [this](bool pinned) {
    m_pinned = pinned;
    m_pin->setText(pinned ? tr("Unpin") : tr("Pin"));
    if (pinned) {
      if (m_hideMode != QLatin1String("pin")) {
        m_hideModeBeforePin = m_hideMode;
      }
      m_hideMode = QStringLiteral("pin");
    } else {
      m_hideMode = m_hideModeBeforePin;
    }
    Q_EMIT pinToggled(m_phoneId, pinned);
    Q_EMIT hideOptionsChanged(m_phoneId, m_hideMode, m_autoHideDelayMs);
  });
  m_options = new QPushButton(tr("Options"), m_content);
  m_options->setObjectName(QStringLiteral("phone-options"));
  m_options->setToolTip(tr("Phone visibility options"));
  layout->addWidget(m_options);
  connect(m_options, &QPushButton::clicked, this, [this]() { openOptions(); });
  layout->addWidget(addButton(tr("Back"), tr("Back"), PhoneKey::Back));
  layout->addWidget(addButton(tr("Home"), tr("Home"), PhoneKey::Home));
  layout->addWidget(addButton(tr("Recents"), tr("Recents"), PhoneKey::Recents));
  layout->addWidget(addButton(tr("Power"), tr("Power"), PhoneKey::Power));
  layout->addWidget(addButton(tr("Off"), tr("Screen off"), PhoneKey::ScreenOff));
  layout->addWidget(addButton(tr("On"), tr("Screen on"), PhoneKey::ScreenOn));
  layout->addWidget(addButton(tr("Vol+"), tr("Volume +"), PhoneKey::VolumeUp));
  layout->addWidget(addButton(tr("Vol-"), tr("Volume -"), PhoneKey::VolumeDown));
  m_mute = new QPushButton(tr("Mute"), m_content);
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
  auto *paste = new QPushButton(tr("Paste"), m_content);
  paste->setObjectName(QStringLiteral("phone-paste"));
  paste->setToolTip(tr("Paste clipboard"));
  layout->addWidget(paste);
  connect(paste, &QPushButton::clicked, this, [this]() { Q_EMIT pasteRequested(m_phoneId); });
  auto *editor = new QPushButton(tr("Clip"), m_content);
  editor->setObjectName(QStringLiteral("phone-clip"));
  editor->setToolTip(tr("Clipboard editor"));
  layout->addWidget(editor);
  connect(editor, &QPushButton::clicked, this, [this]() { Q_EMIT clipboardRequested(m_phoneId); });
  auto *apps = new QPushButton(tr("Apps"), m_content);
  apps->setObjectName(QStringLiteral("phone-apps"));
  apps->setToolTip(tr("Pin apps"));
  layout->addWidget(apps);
  connect(apps, &QPushButton::clicked, this, [this]() { Q_EMIT appsRequested(m_phoneId); });
  m_appsHost = new QWidget(m_content);
  m_appsHost->setObjectName(QStringLiteral("phone-apps-host"));
  m_appsLayout = new QVBoxLayout(m_appsHost);
  m_appsLayout->setContentsMargins(0, 0, 0, 0);
  m_appsLayout->setSpacing(3);
  layout->addWidget(m_appsHost);
  auto *hide = new QPushButton(tr("Hide"), m_content);
  hide->setObjectName(QStringLiteral("phone-hide"));
  hide->setToolTip(tr("Hide the phone window"));
  layout->addWidget(hide);
  connect(hide, &QPushButton::clicked, this, [this]() { Q_EMIT hideRequested(m_phoneId); });
  auto *dropHint = new QLabel(tr("Drop"), m_content);
  dropHint->setObjectName(QStringLiteral("phone-drop"));
  dropHint->setAlignment(Qt::AlignCenter);
  dropHint->setToolTip(tr("Drop files here or on the phone picture"));
  layout->addWidget(dropHint);
  m_scroll->setWidget(m_content);
  outer->addWidget(m_scroll);
  applyChrome();
  installWheelFilters(this);
}

void PhoneBezel::applyChrome()
{
  setStyleSheet(QStringLiteral(
      "PhoneBezel { background: palette(window); color: palette(window-text); font-size: 25px; }"
      "QLabel { color: palette(window-text); background: transparent; font-size: 25px; }"
      "QPushButton { color: palette(button-text); background: palette(button);"
      " border: 1px solid palette(mid); padding: 2px 8px; font-size: 25px; }"
      "QPushButton:hover { background: palette(midlight); }"
      "QPushButton:pressed { background: palette(dark); }"
      "QScrollArea { background: transparent; border: none; }"
      "QScrollBar:vertical { width: 6px; background: transparent; margin: 0; }"
      "QScrollBar::handle:vertical { background: palette(mid); border-radius: 3px; min-height: 24px; }"
      "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
      "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }"
  ));
  const int height = buttonHeight();
  for (auto *button : findChildren<QPushButton *>()) {
    button->setMinimumHeight(height);
    button->setMaximumHeight(height);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  }
  syncAppsScrollHeight();
}

int PhoneBezel::buttonHeight() const
{
  return fontMetrics().height() + 8;
}

int PhoneBezel::desiredHeight() const
{
  if (m_content == nullptr) {
    return 1;
  }
  if (auto *root = m_content->layout()) {
    root->activate();
  }
  return std::max(1, m_content->sizeHint().height());
}

void PhoneBezel::syncAppsScrollHeight()
{
  if (m_appsHost != nullptr) {
    m_appsHost->setVisible(!m_apps.isEmpty());
  }
  if (m_content != nullptr) {
    m_content->setMinimumHeight(desiredHeight());
  }
}

void PhoneBezel::setMaximumBezelHeight(int height)
{
  m_maximumBezelHeight = std::max(0, height);
  syncAppsScrollHeight();
  updateGeometry();
}

void PhoneBezel::installWheelFilters(QWidget *root)
{
  if (root == nullptr) {
    return;
  }
  if (m_scroll == nullptr || root != m_scroll->viewport()) {
    root->installEventFilter(this);
  }
  const auto children = root->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
  for (auto *child : children) {
    installWheelFilters(child);
  }
}

bool PhoneBezel::appsMatch(const QList<PhoneApp> &apps) const
{
  return m_apps == apps;
}

void PhoneBezel::applyTheme(const QPalette &palette)
{
  setPalette(palette);
  for (auto *child : findChildren<QWidget *>()) {
    child->setPalette(palette);
  }
  applyChrome();
  if (m_batteryIcon != nullptr) {
    m_batteryIcon->update();
  }
}

QSize PhoneBezel::compactSize() const
{
  auto *self = const_cast<PhoneBezel *>(this);
  self->syncAppsScrollHeight();
  if (m_content != nullptr) {
    if (auto *root = m_content->layout()) {
      root->activate();
    }
  }
  const QSize hint = m_content != nullptr ? m_content->sizeHint() : sizeHint();
  int height = desiredHeight();
  int width = std::max(32, hint.width());
  if (m_maximumBezelHeight > 0 && height > m_maximumBezelHeight) {
    height = m_maximumBezelHeight;
    if (m_scroll != nullptr) {
      width += m_scroll->verticalScrollBar()->sizeHint().width();
    }
  }
  return QSize(width, std::max(1, height));
}

QPushButton *PhoneBezel::addButton(const QString &text, const QString &tip, PhoneKey key)
{
  auto *button = new QPushButton(text, m_content);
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
  if (pinned) {
    m_hideMode = QStringLiteral("pin");
  } else if (m_hideMode == QLatin1String("pin")) {
    m_hideMode = m_hideModeBeforePin;
  }
}

void PhoneBezel::setHideMode(const QString &mode, int autoHideDelayMs)
{
  m_hideMode = normalizePhoneHideMode(mode);
  m_autoHideDelayMs = clampPhoneAutoHideDelayMs(autoHideDelayMs);
  if (m_hideMode != QLatin1String("pin")) {
    m_hideModeBeforePin = m_hideMode;
  }
  setPinned(m_hideMode == QLatin1String("pin"));
}

QRect PhoneBezel::optionsFrameGeometry() const
{
  if (m_optionsDialog == nullptr || !m_optionsDialog->isVisible()) {
    return {};
  }
  return m_optionsDialog->frameGeometry();
}

quintptr PhoneBezel::optionsWinId() const
{
  if (m_optionsDialog == nullptr) {
    return 0;
  }
  return static_cast<quintptr>(m_optionsDialog->winId());
}

void PhoneBezel::openOptions()
{
  if (m_optionsOpen) {
    if (m_optionsDialog != nullptr) {
      m_optionsDialog->raise();
      m_optionsDialog->activateWindow();
    }
    return;
  }
  QDialog dialog;
  dialog.setWindowTitle(tr("Phone options"));
  dialog.setWindowFlags(Qt::Dialog | Qt::WindowStaysOnTopHint | Qt::WindowTitleHint | Qt::WindowCloseButtonHint);
  dialog.setWindowModality(Qt::ApplicationModal);
  dialog.setPalette(palette());
  dialog.setFont(font());
  auto *layout = new QVBoxLayout(&dialog);
  auto *pin = new QRadioButton(tr("Pin: always on top"), &dialog);
  auto *focus = new QRadioButton(tr("Hide after focus loss"), &dialog);
  auto *leave = new QRadioButton(tr("Hide after the pointer leaves"), &dialog);
  pin->setChecked(m_hideMode == QLatin1String("pin"));
  focus->setChecked(m_hideMode == QLatin1String("focus_loss"));
  leave->setChecked(m_hideMode == QLatin1String("pointer_leave"));
  layout->addWidget(pin);
  layout->addWidget(focus);
  layout->addWidget(leave);
  auto *delay = new QDoubleSpinBox(&dialog);
  delay->setRange(0.5, 60.0);
  delay->setSingleStep(0.5);
  delay->setSuffix(tr(" s"));
  delay->setValue(m_autoHideDelayMs / 1000.0);
  layout->addWidget(delay);
  auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
  layout->addWidget(buttons);
  connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
  dialog.adjustSize();
  const QRect bezelRect = frameGeometry();
  QPoint topLeft(bezelRect.left() - dialog.width() - 12, bezelRect.top());
  if (QScreen *currentScreen = screen() != nullptr ? screen() : QGuiApplication::primaryScreen();
      currentScreen != nullptr) {
    const QRect available = currentScreen->availableGeometry();
    if (topLeft.x() < available.left()) {
      topLeft.setX(bezelRect.right() + 12);
    }
    topLeft.setX(
        std::clamp(topLeft.x(), available.left(), std::max(available.left(), available.right() - dialog.width()))
    );
    topLeft.setY(
        std::clamp(topLeft.y(), available.top(), std::max(available.top(), available.bottom() - dialog.height()))
    );
  }
  dialog.move(topLeft);
  m_optionsDialog = &dialog;
  m_optionsOpen = true;
  Q_EMIT optionsOpenChanged(m_phoneId, true);
  dialog.show();
  dialog.raise();
  dialog.activateWindow();
  const int result = dialog.exec();
  m_optionsDialog = nullptr;
  m_optionsOpen = false;
  Q_EMIT optionsOpenChanged(m_phoneId, false);
  if (result != QDialog::Accepted) {
    return;
  }
  QString mode = QStringLiteral("focus_loss");
  if (pin->isChecked()) {
    mode = QStringLiteral("pin");
  } else if (leave->isChecked()) {
    mode = QStringLiteral("pointer_leave");
  }
  setHideMode(mode, static_cast<int>(std::lround(delay->value() * 1000.0)));
  Q_EMIT hideOptionsChanged(m_phoneId, m_hideMode, m_autoHideDelayMs);
}

void PhoneBezel::setBattery(int percent, bool charging)
{
  m_battery->setText(phoneBatteryLabel(percent));
  m_battery->setToolTip(percent < 0 ? tr("Battery unknown") : tr("Battery %1%").arg(percent));
  if (m_batteryIcon != nullptr) {
    m_batteryIcon->setPalette(palette());
    m_batteryIcon->setLevel(percent, charging);
  }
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
  if (appsMatch(apps)) {
    return;
  }
  m_apps = apps;
  rebuildApps();
  if (!m_userPlaced && isVisible()) {
    resize(compactSize());
  }
}

void PhoneBezel::rebuildApps()
{
  const int scrollValue = m_scroll != nullptr ? m_scroll->verticalScrollBar()->value() : 0;
  setUpdatesEnabled(false);
  if (m_content != nullptr) {
    m_content->setUpdatesEnabled(false);
  }
  while (QLayoutItem *item = m_appsLayout->takeAt(0)) {
    if (auto *widget = item->widget()) {
      widget->hide();
      widget->setParent(nullptr);
      widget->deleteLater();
    }
    delete item;
  }
  constexpr int kAppButtonWidth = 220;
  for (const auto &app : m_apps) {
    const QString label = app.label.isEmpty() ? app.packageName : app.label;
    auto *button = new QPushButton(m_appsHost);
    button->setObjectName(QStringLiteral("phone-app"));
    button->ensurePolished();
    button->setMinimumHeight(buttonHeight());
    button->setMaximumHeight(buttonHeight());
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    button->setMaximumWidth(kAppButtonWidth);
    button->setText(button->fontMetrics().elidedText(label, Qt::ElideRight, kAppButtonWidth - 20));
    button->setToolTip(label == app.packageName ? app.packageName : label + QLatin1Char('\n') + app.packageName);
    const auto package = app.packageName;
    connect(button, &QPushButton::clicked, this, [this, package]() { Q_EMIT appLaunchRequested(m_phoneId, package); });
    m_appsLayout->addWidget(button);
  }
  applyChrome();
  m_appsLayout->invalidate();
  m_appsLayout->activate();
  if (m_content != nullptr) {
    if (auto *root = m_content->layout()) {
      root->invalidate();
      root->activate();
    }
  }
  syncAppsScrollHeight();
  installWheelFilters(this);
  if (m_scroll != nullptr) {
    auto *bar = m_scroll->verticalScrollBar();
    bar->setValue(std::clamp(scrollValue, bar->minimum(), bar->maximum()));
  }
  if (m_content != nullptr) {
    m_content->setUpdatesEnabled(true);
  }
  setUpdatesEnabled(true);
  updateGeometry();
}

bool PhoneBezel::eventFilter(QObject *watched, QEvent *event)
{
  if (event->type() == QEvent::Wheel && m_scroll != nullptr && !m_forwardingWheel && watched != m_scroll &&
      watched != m_scroll->viewport()) {
    auto *wheel = static_cast<QWheelEvent *>(event);
    m_forwardingWheel = true;
    QApplication::sendEvent(m_scroll->viewport(), wheel);
    m_forwardingWheel = false;
    return true;
  }
  return QWidget::eventFilter(watched, event);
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

/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/widgets/ScreenPropertyPanel.h"

#include "gui/layout/LayoutPropertyValidator.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace {

QLabel *errorLabel(QWidget *parent)
{
  auto *label = new QLabel(parent);
  label->setWordWrap(true);
  label->setStyleSheet(QStringLiteral("color: #c0392b;"));
  label->hide();
  return label;
}

void configureOrigin(QSpinBox *box)
{
  box->setRange(deskflow::gui::LayoutPropertyValidator::kMinOrigin, deskflow::gui::LayoutPropertyValidator::kMaxOrigin);
  box->setKeyboardTracking(false);
}

void configureStackedForm(QFormLayout *form)
{
  form->setRowWrapPolicy(QFormLayout::WrapAllRows);
  form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  form->setFormAlignment(Qt::AlignLeft | Qt::AlignTop);
  form->setContentsMargins(0, 0, 0, 0);
}

} // namespace

ScreenPropertyPanel::ScreenPropertyPanel(QWidget *parent) : QWidget(parent)
{
  setObjectName(QStringLiteral("screen-property-panel"));
  auto *outer = new QVBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  auto *scroll = new QScrollArea(this);
  scroll->setObjectName(QStringLiteral("screen-property-scroll"));
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  auto *content = new QWidget(scroll);
  auto *layout = new QVBoxLayout(content);
  layout->setContentsMargins(8, 8, 8, 8);
  auto *heading = new QLabel(tr("Properties"), content);
  heading->setObjectName(QStringLiteral("screen-property-heading"));
  m_status = new QLabel(content);
  m_status->setWordWrap(true);
  m_stack = new QStackedWidget(content);

  auto *overviewPage = new QWidget(m_stack);
  auto *overviewLayout = new QVBoxLayout(overviewPage);
  overviewLayout->setContentsMargins(0, 0, 0, 0);
  m_overview = new QLabel(overviewPage);
  m_overview->setWordWrap(true);
  m_overview->setObjectName(QStringLiteral("layout-overview"));
  auto *globalForm = new QFormLayout();
  configureStackedForm(globalForm);
  m_adb = new QLineEdit(overviewPage);
  m_adb->setObjectName(QStringLiteral("adb-executable"));
  m_adb->setPlaceholderText(tr("adb path, or empty to search PATH"));
  m_scrcpy = new QLineEdit(overviewPage);
  m_scrcpy->setObjectName(QStringLiteral("scrcpy-executable"));
  m_scrcpy->setPlaceholderText(tr("scrcpy path, or empty to search PATH"));
  m_clipboard = new QLineEdit(overviewPage);
  m_clipboard->setObjectName(QStringLiteral("phone-clipboard-shortcut"));
  globalForm->addRow(tr("adb"), m_adb);
  globalForm->addRow(tr("scrcpy"), m_scrcpy);
  globalForm->addRow(tr("Clipboard shortcut"), m_clipboard);
  m_showHotEdges = new QCheckBox(tr("Show all hot edges"), overviewPage);
  m_showHotEdges->setObjectName(QStringLiteral("show-phone-hot-edges"));
  m_showHotEdges->setChecked(true);
  m_showHotEdges->setToolTip(
      tr("When disabled, a phone's hot edges are shown only while that phone is connecting or visible.")
  );
  globalForm->addRow(tr("Hot edges"), m_showHotEdges);
  m_globalError = errorLabel(overviewPage);
  overviewLayout->addWidget(m_overview);
  overviewLayout->addLayout(globalForm);
  overviewLayout->addWidget(m_globalError);
  overviewLayout->addStretch(1);

  auto *computerPage = new QWidget(m_stack);
  auto *computerForm = new QFormLayout(computerPage);
  configureStackedForm(computerForm);
  m_computerTitle = new QLabel(computerPage);
  m_computerBadge = new QLabel(computerPage);
  m_computerDisplay = new QLabel(computerPage);
  m_computerX = new QSpinBox(computerPage);
  m_computerY = new QSpinBox(computerPage);
  m_computerX->setObjectName(QStringLiteral("property-origin-x"));
  m_computerY->setObjectName(QStringLiteral("property-origin-y"));
  configureOrigin(m_computerX);
  configureOrigin(m_computerY);
  m_computerX->setPrefix(QStringLiteral("X "));
  m_computerY->setPrefix(QStringLiteral("Y "));
  m_computerSize = new QLabel(computerPage);
  m_computerZ = new QSpinBox(computerPage);
  m_computerZ->setObjectName(QStringLiteral("property-z-order"));
  m_computerZ->setRange(deskflow::gui::LayoutPropertyValidator::kMinZ, deskflow::gui::LayoutPropertyValidator::kMaxZ);
  m_computerZ->setKeyboardTracking(false);
  m_computerLocked = new QCheckBox(tr("Screens locked together"), computerPage);
  m_computerLocked->setObjectName(QStringLiteral("property-locked"));
  m_computerDisabled = new QCheckBox(tr("Disabled"), computerPage);
  m_computerDisabled->setObjectName(QStringLiteral("property-disabled"));
  m_computerEdges = new QLabel(computerPage);
  m_computerEdges->setWordWrap(true);
  m_computerError = errorLabel(computerPage);
  computerForm->addRow(tr("Computer"), m_computerTitle);
  computerForm->addRow(tr("Status"), m_computerBadge);
  computerForm->addRow(tr("Display"), m_computerDisplay);
  computerForm->addRow(tr("X"), m_computerX);
  computerForm->addRow(tr("Y"), m_computerY);
  computerForm->addRow(tr("Size"), m_computerSize);
  computerForm->addRow(tr("Z-order"), m_computerZ);
  computerForm->addRow(m_computerLocked);
  computerForm->addRow(m_computerDisabled);
  computerForm->addRow(tr("Switch edges"), m_computerEdges);
  computerForm->addRow(m_computerError);

  auto *phonePage = new QWidget(m_stack);
  auto *phoneForm = new QFormLayout(phonePage);
  configureStackedForm(phoneForm);
  m_phoneName = new QLineEdit(phonePage);
  m_phoneName->setObjectName(QStringLiteral("property-phone-name"));
  m_phoneSerial = new QLabel(phonePage);
  m_phoneTransport = new QLabel(phonePage);
  m_phoneBattery = new QLabel(phonePage);
  m_phoneHideMode = new QComboBox(phonePage);
  m_phoneHideMode->setObjectName(QStringLiteral("property-hide-mode"));
  m_phoneHideMode->addItem(tr("Pin"), QStringLiteral("pin"));
  m_phoneHideMode->addItem(tr("Hide on focus loss"), QStringLiteral("focus_loss"));
  m_phoneHideMode->addItem(tr("Auto-hide after pointer leaves"), QStringLiteral("pointer_leave"));
  m_phoneDelay = new QSpinBox(phonePage);
  m_phoneDelay->setObjectName(QStringLiteral("property-auto-hide"));
  m_phoneDelay->setRange(
      deskflow::gui::LayoutPropertyValidator::kMinAutoHideSeconds,
      deskflow::gui::LayoutPropertyValidator::kMaxAutoHideSeconds
  );
  m_phoneDelay->setSuffix(tr(" s"));
  m_phoneDelay->setKeyboardTracking(false);
  m_phoneX = new QSpinBox(phonePage);
  m_phoneY = new QSpinBox(phonePage);
  m_phoneX->setObjectName(QStringLiteral("property-phone-x"));
  m_phoneY->setObjectName(QStringLiteral("property-phone-y"));
  configureOrigin(m_phoneX);
  configureOrigin(m_phoneY);
  m_phoneSize = new QLabel(phonePage);
  m_phoneApps = new QLabel(phonePage);
  m_phoneEdges = new QLabel(phonePage);
  m_phoneEdges->setWordWrap(true);
  m_phoneError = errorLabel(phonePage);
  phoneForm->addRow(tr("Name"), m_phoneName);
  phoneForm->addRow(tr("Serial / model"), m_phoneSerial);
  phoneForm->addRow(tr("Transport"), m_phoneTransport);
  phoneForm->addRow(tr("Battery"), m_phoneBattery);
  phoneForm->addRow(tr("Visibility"), m_phoneHideMode);
  phoneForm->addRow(tr("Auto-hide delay"), m_phoneDelay);
  phoneForm->addRow(tr("X"), m_phoneX);
  phoneForm->addRow(tr("Y"), m_phoneY);
  phoneForm->addRow(tr("Size"), m_phoneSize);
  phoneForm->addRow(tr("Pinned apps"), m_phoneApps);
  phoneForm->addRow(tr("Hot edges"), m_phoneEdges);
  phoneForm->addRow(m_phoneError);

  auto *discoveredPage = new QWidget(m_stack);
  auto *discoveredLayout = new QVBoxLayout(discoveredPage);
  m_discovered = new QLabel(discoveredPage);
  m_discovered->setWordWrap(true);
  m_discovered->setObjectName(QStringLiteral("property-discovered"));
  discoveredLayout->addWidget(m_discovered);
  discoveredLayout->addStretch(1);

  auto *unplacedPage = new QWidget(m_stack);
  auto *unplacedLayout = new QVBoxLayout(unplacedPage);
  m_unplaced = new QLabel(unplacedPage);
  m_unplaced->setWordWrap(true);
  unplacedLayout->addWidget(m_unplaced);
  unplacedLayout->addStretch(1);

  for (auto *form : {globalForm, computerForm, phoneForm}) {
    for (int row = 0; row < form->rowCount(); ++row) {
      auto *labelItem = form->itemAt(row, QFormLayout::LabelRole);
      if (labelItem != nullptr) {
        if (auto *label = qobject_cast<QLabel *>(labelItem->widget())) {
          label->setWordWrap(true);
        }
      }
      for (const auto role : {QFormLayout::FieldRole, QFormLayout::SpanningRole}) {
        auto *item = form->itemAt(row, role);
        if (item == nullptr || item->widget() == nullptr) {
          continue;
        }
        auto *field = item->widget();
        if (auto *label = qobject_cast<QLabel *>(field)) {
          label->setWordWrap(true);
          label->setMinimumWidth(1);
        } else if (auto *combo = qobject_cast<QComboBox *>(field)) {
          combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
          combo->setMinimumContentsLength(6);
          combo->setSizePolicy(QSizePolicy::Expanding, combo->sizePolicy().verticalPolicy());
          connect(combo, &QComboBox::currentTextChanged, combo, [combo](const QString &text) {
            combo->setToolTip(text);
          });
        } else {
          field->setSizePolicy(QSizePolicy::Expanding, field->sizePolicy().verticalPolicy());
        }
      }
    }
  }
  for (auto *line : {m_adb, m_scrcpy, m_clipboard, m_phoneName}) {
    connect(line, &QLineEdit::textChanged, line, [line](const QString &text) { line->setToolTip(text); });
  }

  m_stack->addWidget(overviewPage);
  m_stack->addWidget(computerPage);
  m_stack->addWidget(phonePage);
  m_stack->addWidget(discoveredPage);
  m_stack->addWidget(unplacedPage);
  layout->addWidget(heading);
  layout->addWidget(m_status);
  layout->addWidget(m_stack, 1);
  scroll->setWidget(content);
  outer->addWidget(scroll);

  const auto previewOrigin = [this](int) {
    if (m_syncing) {
      return;
    }
    applyOriginFromFields(false);
  };
  const auto commitOrigin = [this]() {
    if (m_syncing || m_suppressCommit || (QApplication::mouseButtons() & Qt::LeftButton) != 0) {
      if (!m_syncing) {
        applyOriginFromFields(false);
      }
      return;
    }
    applyOriginFromFields(true);
  };
  connect(m_computerX, &QSpinBox::valueChanged, this, previewOrigin);
  connect(m_computerY, &QSpinBox::valueChanged, this, previewOrigin);
  connect(m_phoneX, &QSpinBox::valueChanged, this, previewOrigin);
  connect(m_phoneY, &QSpinBox::valueChanged, this, previewOrigin);
  connect(m_computerX, &QSpinBox::editingFinished, this, commitOrigin);
  connect(m_computerY, &QSpinBox::editingFinished, this, commitOrigin);
  connect(m_phoneX, &QSpinBox::editingFinished, this, commitOrigin);
  connect(m_phoneY, &QSpinBox::editingFinished, this, commitOrigin);
  connect(m_computerZ, &QSpinBox::valueChanged, this, [this](int) {
    if (m_syncing) {
      return;
    }
    applyZOrderFromFields(false);
  });
  connect(m_computerZ, &QSpinBox::editingFinished, this, [this]() {
    if (m_syncing || m_suppressCommit || (QApplication::mouseButtons() & Qt::LeftButton) != 0) {
      if (!m_syncing) {
        applyZOrderFromFields(false);
      }
      return;
    }
    applyZOrderFromFields(true);
  });
  connect(m_computerLocked, &QCheckBox::toggled, this, [this](bool locked) {
    if (!m_syncing) {
      Q_EMIT lockedToggled(locked);
    }
  });
  connect(m_computerDisabled, &QCheckBox::toggled, this, [this](bool disabled) {
    if (!m_syncing) {
      Q_EMIT disabledToggled(disabled);
    }
  });
  connect(m_phoneName, &QLineEdit::editingFinished, this, [this]() {
    if (m_syncing) {
      return;
    }
    const auto check = deskflow::gui::LayoutPropertyValidator::phoneName(m_phoneName->text(), true);
    if (!check.ok) {
      setValidationMessage(check.message);
      return;
    }
    setValidationMessage({});
    Q_EMIT nameEdited(m_phoneName->text());
  });
  const auto emitHide = [this]() {
    if (m_syncing) {
      return;
    }
    const auto check = deskflow::gui::LayoutPropertyValidator::autoHideSeconds(m_phoneDelay->value());
    if (!check.ok) {
      setValidationMessage(check.message);
      return;
    }
    setValidationMessage({});
    Q_EMIT hideModeChanged(m_phoneHideMode->currentData().toString(), m_phoneDelay->value());
  };
  connect(m_phoneHideMode, &QComboBox::currentIndexChanged, this, [emitHide](int) { emitHide(); });
  connect(m_phoneDelay, &QSpinBox::valueChanged, this, [emitHide](int) { emitHide(); });
  connect(m_adb, &QLineEdit::editingFinished, this, [this]() {
    const auto check = deskflow::gui::LayoutPropertyValidator::executablePath(m_adb->text(), true);
    if (!check.ok) {
      m_globalError->setText(check.message);
      m_globalError->show();
      return;
    }
    m_globalError->hide();
    Q_EMIT adbPathEdited(m_adb->text().trimmed());
  });
  connect(m_scrcpy, &QLineEdit::editingFinished, this, [this]() {
    const auto check = deskflow::gui::LayoutPropertyValidator::executablePath(m_scrcpy->text(), true);
    if (!check.ok) {
      m_globalError->setText(check.message);
      m_globalError->show();
      return;
    }
    m_globalError->hide();
    Q_EMIT scrcpyPathEdited(m_scrcpy->text().trimmed());
  });
  connect(m_clipboard, &QLineEdit::editingFinished, this, [this]() {
    Q_EMIT clipboardShortcutEdited(m_clipboard->text().trimmed());
  });
  connect(m_showHotEdges, &QCheckBox::toggled, this, [this](bool show) {
    if (!m_syncing) {
      Q_EMIT showPhoneHotEdgesToggled(show);
    }
  });
}

void ScreenPropertyPanel::showOverview(const deskflow::gui::LayoutOverview &overview)
{
  m_syncing = true;
  m_editingPhone = false;
  m_stack->setCurrentIndex(0);
  m_overview->setText(tr("Online computers: %1\nOnline phones: %2\nUnplaced items: %3\nUnregistered phones: %4")
                          .arg(overview.onlineComputers)
                          .arg(overview.onlinePhones)
                          .arg(overview.unplaced)
                          .arg(overview.unregistered));
  m_status->setText(tr("Nothing selected"));
  setValidationMessage({});
  m_syncing = false;
}

void ScreenPropertyPanel::showItem(const deskflow::gui::LayoutItem *item, bool server)
{
  if (item == nullptr) {
    deskflow::gui::LayoutOverview empty;
    showOverview(empty);
    return;
  }
  m_syncing = true;
  m_status->setText(item->title());
  switch (item->kind()) {
  case deskflow::gui::LayoutItemKind::ComputerDisplay:
    showComputer(*static_cast<const deskflow::gui::ComputerDisplayItem *>(item), server);
    break;
  case deskflow::gui::LayoutItemKind::RegisteredPhone:
    showRegisteredPhone(*static_cast<const deskflow::gui::RegisteredPhoneItem *>(item));
    break;
  case deskflow::gui::LayoutItemKind::DiscoveredPhone:
    showDiscoveredPhone(*static_cast<const deskflow::gui::DiscoveredPhoneItem *>(item));
    break;
  case deskflow::gui::LayoutItemKind::UnplacedComputer:
    showUnplaced(*static_cast<const deskflow::gui::UnplacedComputerItem *>(item));
    break;
  case deskflow::gui::LayoutItemKind::None:
    break;
  }
  setValidationMessage({});
  m_syncing = false;
}

void ScreenPropertyPanel::showComputer(const deskflow::gui::ComputerDisplayItem &item, bool server)
{
  m_editingPhone = false;
  m_stack->setCurrentIndex(1);
  m_computerTitle->setText(item.computerName);
  m_computerBadge->setText(item.badges().join(QStringLiteral(" · ")));
  m_computerDisplay->setText(item.displayName);
  m_computerX->setValue(item.originX);
  m_computerY->setValue(item.originY);
  m_computerX->setEnabled(!server);
  m_computerY->setEnabled(!server);
  m_computerSize->setText(QStringLiteral("%1 × %2").arg(item.width).arg(item.height));
  m_computerZ->setValue(item.z);
  m_computerLocked->setChecked(item.locked);
  m_computerLocked->setEnabled(!server);
  m_computerDisabled->setChecked(item.disabled);
  m_computerDisabled->setEnabled(!server);
  m_computerEdges->setText(item.switchEdges.isEmpty() ? tr("None") : item.switchEdges);
}

void ScreenPropertyPanel::showRegisteredPhone(const deskflow::gui::RegisteredPhoneItem &item)
{
  m_editingPhone = true;
  m_stack->setCurrentIndex(2);
  m_phoneName->setText(item.label);
  m_phoneSerial->setText(QStringLiteral("%1 · %2").arg(item.serial, item.model));
  m_phoneTransport->setText(item.transport.isEmpty() ? tr("Unknown") : item.transport);
  m_phoneBattery->setText(item.battery < 0 ? tr("Unknown") : QStringLiteral("%1%").arg(item.battery));
  const int hideIndex = m_phoneHideMode->findData(item.hideMode);
  m_phoneHideMode->setCurrentIndex(hideIndex < 0 ? 1 : hideIndex);
  m_phoneDelay->setValue(qMax(1, item.autoHideDelayMs / 1000));
  m_phoneX->setEnabled(item.isPlaced);
  m_phoneY->setEnabled(item.isPlaced);
  m_phoneX->setValue(item.originX);
  m_phoneY->setValue(item.originY);
  m_phoneSize->setText(QStringLiteral("%1 × %2").arg(item.width).arg(item.height));
  m_phoneApps->setText(QString::number(item.pinnedApps));
  QString edges = item.hotEdges.isEmpty() ? tr("None") : item.hotEdges;
  if (!item.passThroughTarget.isEmpty()) {
    edges += tr(" (Pass-through: %1)").arg(item.passThroughTarget);
  }
  m_phoneEdges->setText(edges);
}

void ScreenPropertyPanel::showDiscoveredPhone(const deskflow::gui::DiscoveredPhoneItem &item)
{
  m_editingPhone = false;
  m_stack->setCurrentIndex(3);
  m_discovered->setText(
      tr("Discovered serial: %1\nModel: %2\nTransport: %3\nReady to register. Use Register & place in layout.")
          .arg(item.serial, item.model, item.transport)
  );
}

void ScreenPropertyPanel::showUnplaced(const deskflow::gui::UnplacedComputerItem &item)
{
  m_editingPhone = false;
  m_stack->setCurrentIndex(4);
  m_unplaced->setText(
      tr("%1 is not in the layout.\n%2\nUse Place in layout to add it.").arg(item.computerName, item.subtitle())
  );
}

void ScreenPropertyPanel::setValidationMessage(const QString &message)
{
  auto *label = m_editingPhone ? m_phoneError : m_computerError;
  if (m_stack->currentIndex() == 0) {
    label = m_globalError;
  }
  if (message.isEmpty()) {
    m_computerError->hide();
    m_phoneError->hide();
    m_globalError->hide();
    return;
  }
  label->setText(message);
  label->show();
}

void ScreenPropertyPanel::setGlobalPhoneSettings(
    const QString &adb, const QString &scrcpy, const QString &clipboardShortcut
)
{
  m_syncing = true;
  if (!m_adb->hasFocus()) {
    m_adb->setText(adb);
  }
  if (!m_scrcpy->hasFocus()) {
    m_scrcpy->setText(scrcpy);
  }
  if (!m_clipboard->hasFocus()) {
    m_clipboard->setText(clipboardShortcut);
  }
  m_syncing = false;
}

void ScreenPropertyPanel::setShowPhoneHotEdges(bool show)
{
  const QSignalBlocker blocker(m_showHotEdges);
  m_showHotEdges->setChecked(show);
}

int ScreenPropertyPanel::originX() const
{
  return m_editingPhone ? m_phoneX->value() : m_computerX->value();
}

int ScreenPropertyPanel::originY() const
{
  return m_editingPhone ? m_phoneY->value() : m_computerY->value();
}

int ScreenPropertyPanel::zOrder() const
{
  return m_computerZ->value();
}

QString ScreenPropertyPanel::editedName() const
{
  return m_phoneName->text();
}

void ScreenPropertyPanel::setCommitSuppressed(bool suppressed)
{
  m_suppressCommit = suppressed;
}

void ScreenPropertyPanel::finishEditingWithoutCommit()
{
  const bool wasSuppressed = m_suppressCommit;
  m_suppressCommit = true;
  m_computerX->interpretText();
  m_computerY->interpretText();
  m_computerZ->interpretText();
  m_phoneX->interpretText();
  m_phoneY->interpretText();
  m_suppressCommit = wasSuppressed;
}

bool ScreenPropertyPanel::applyOriginFromFields(bool commit)
{
  const int x = originX();
  const int y = originY();
  const auto xCheck = deskflow::gui::LayoutPropertyValidator::origin(x);
  const auto yCheck = deskflow::gui::LayoutPropertyValidator::origin(y);
  if (!xCheck.ok || !yCheck.ok) {
    setValidationMessage(!xCheck.ok ? xCheck.message : yCheck.message);
    return false;
  }
  setValidationMessage({});
  if (commit) {
    Q_EMIT originEdited(x, y);
  } else {
    Q_EMIT originPreviewed(x, y);
  }
  return true;
}

bool ScreenPropertyPanel::applyZOrderFromFields(bool commit)
{
  const int value = m_computerZ->value();
  const auto check = deskflow::gui::LayoutPropertyValidator::zOrder(value);
  if (!check.ok) {
    setValidationMessage(check.message);
    return false;
  }
  setValidationMessage({});
  if (commit) {
    Q_EMIT zOrderEdited(value);
  } else {
    Q_EMIT zOrderPreviewed(value);
  }
  return true;
}

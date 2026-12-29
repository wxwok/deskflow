/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "LayoutWorkspaceTests.h"

#include "common/Settings.h"
#include "gui/config/ServerConfig.h"
#include "gui/dialogs/MonitorLayoutDialog.h"
#include "gui/layout/LayoutPropertyValidator.h"
#include "gui/layout/LayoutUndoStack.h"
#include "gui/layout/LayoutWorkspaceModel.h"
#include "gui/phone/PhoneController.h"
#include "gui/phone/PhoneStore.h"
#include "gui/widgets/MonitorLayoutWidget.h"
#include "gui/widgets/ScreenActionPanel.h"
#include "gui/widgets/ScreenListPanel.h"
#include "gui/widgets/ScreenPropertyPanel.h"

#include "gui/phone/HotEdgeBar.h"
#include "gui/phone/PhoneEdgeIndicator.h"
#include <QApplication>
#include <QCheckBox>
#include <QEnterEvent>
#include <QFont>
#include <QFormLayout>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QSettings>
#include <QStackedWidget>

#include "common/PhoneEdgeLink.h"
#include "gui/phone/PhoneBezelProtocol.h"
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QListWidget>
#include <QProcess>
#include <QScopeGuard>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTimer>
#include <memory>
#include <optional>

using deskflow::gui::LayoutPropertyValidator;
using deskflow::gui::LayoutSelection;
using deskflow::gui::LayoutUndoSnapshot;
using deskflow::gui::LayoutUndoStack;
using deskflow::gui::LayoutWorkspaceModel;
using deskflow::gui::PhoneWorkspaceDevice;
using deskflow::gui::ScreenListFilter;

namespace {

QList<LayoutComputer> twoComputerLayout()
{
  LayoutComputer work;
  work.name = QStringLiteral("work");
  work.monitors.append({QStringLiteral("work"), 0, 0, 1920, 1080});
  LayoutComputer client;
  client.name = QStringLiteral("client");
  client.originX = 1920;
  client.monitors.append({QStringLiteral("client"), 0, 0, 2736, 1824});
  return {work, client};
}

} // namespace

void LayoutWorkspaceTests::initTestCase()
{
  QDir dir;
  QVERIFY(dir.mkpath(QStringLiteral("tmp/layout-workspace")));
  const auto settings = QStringLiteral("tmp/layout-workspace/Deskflow.conf");
  QFile::remove(settings);
  Settings::setSettingsFile(settings);
  Settings::setStateFile(QStringLiteral("tmp/layout-workspace/Deskflow.state"));
}

void LayoutWorkspaceTests::validatorRejectsOutOfRangeOriginsAndSizes()
{
  QVERIFY(LayoutPropertyValidator::origin(0).ok);
  QVERIFY(LayoutPropertyValidator::origin(-50000).ok);
  QVERIFY(LayoutPropertyValidator::origin(50000).ok);
  QVERIFY(!LayoutPropertyValidator::origin(-50001).ok);
  QVERIFY(!LayoutPropertyValidator::origin(50001).ok);
  QVERIFY(LayoutPropertyValidator::size(100).ok);
  QVERIFY(LayoutPropertyValidator::size(16384).ok);
  QVERIFY(!LayoutPropertyValidator::size(99).ok);
  QVERIFY(!LayoutPropertyValidator::size(16385).ok);
  QVERIFY(LayoutPropertyValidator::zOrder(0).ok);
  QVERIFY(!LayoutPropertyValidator::zOrder(1001).ok);
  QVERIFY(LayoutPropertyValidator::autoHideSeconds(3).ok);
  QVERIFY(!LayoutPropertyValidator::autoHideSeconds(0).ok);
  QVERIFY(!LayoutPropertyValidator::autoHideSeconds(61).ok);
}

void LayoutWorkspaceTests::validatorRejectsBadNamesAndPaths()
{
  QVERIFY(LayoutPropertyValidator::computerName(QStringLiteral("work")).ok);
  QVERIFY(!LayoutPropertyValidator::computerName(QString()).ok);
  QVERIFY(!LayoutPropertyValidator::computerName(QStringLiteral("bad name")).ok);
  QVERIFY(!LayoutPropertyValidator::phoneName(QStringLiteral("Flip\nPhone"), true).ok);
  QVERIFY(LayoutPropertyValidator::phoneName(QString(), true).ok);
  QVERIFY(!LayoutPropertyValidator::phoneName(QString(), false).ok);
  QVERIFY(LayoutPropertyValidator::executablePath(QString(), true).ok);
  QVERIFY(!LayoutPropertyValidator::executablePath(QStringLiteral("/no/such/adb"), true).ok);

  QTemporaryFile file;
  QVERIFY(file.open());
  QVERIFY(!LayoutPropertyValidator::executablePath(file.fileName(), true).ok);
}

void LayoutWorkspaceTests::modelIncludesUnplacedMonitorsAndUnregisteredPhones()
{
  LayoutWorkspaceModel model;
  deskflow::ClientPresence waiting;
  waiting.name = QStringLiteral("laptop");
  waiting.connected = true;
  waiting.reported = true;
  PhoneWorkspaceDevice registered;
  registered.id = QStringLiteral("PHONE1");
  registered.label = QStringLiteral("Flip");
  registered.registered = true;
  registered.online = true;
  registered.placed = false;
  PhoneWorkspaceDevice discovered;
  discovered.id = QStringLiteral("PHONE2");
  discovered.label = QStringLiteral("Pixel");
  discovered.registered = false;
  discovered.online = true;
  discovered.transport = QStringLiteral("USB");

  model.rebuild(
      twoComputerLayout(), QStringLiteral("work"), {QStringLiteral("client")}, {waiting}, {registered, discovered}
  );

  QVERIFY(model.find(LayoutSelection::computer(QStringLiteral("work"))) != nullptr);
  QVERIFY(model.find(LayoutSelection::unplacedComputer(QStringLiteral("laptop"))) != nullptr);
  QVERIFY(model.find(LayoutSelection::registeredPhone(QStringLiteral("PHONE1"))) != nullptr);
  QVERIFY(model.find(LayoutSelection::discoveredPhone(QStringLiteral("PHONE2"))) != nullptr);

  const auto unplaced = model.filtered(QString(), ScreenListFilter::Unplaced);
  QVERIFY(unplaced.size() >= 2);
  const auto phones = model.filtered(QString(), ScreenListFilter::Phones);
  QCOMPARE(phones.size(), 2);
  const auto overview = model.overview();
  QCOMPARE(overview.unplaced, 2);
  QCOMPARE(overview.unregistered, 1);
}

void LayoutWorkspaceTests::undoRedoRestoresPropertyAndMoveSnapshots()
{
  LayoutUndoStack stack;
  LayoutUndoSnapshot first;
  first.layout = twoComputerLayout();
  stack.reset(first);

  LayoutUndoSnapshot moved = first;
  moved.layout[1].originX = 2100;
  stack.push(moved);
  QVERIFY(stack.canUndo());
  QCOMPARE(stack.undo().layout.at(1).originX, 1920);
  QVERIFY(stack.canRedo());
  QCOMPARE(stack.redo().layout.at(1).originX, 2100);

  LayoutUndoSnapshot disabled = moved;
  disabled.disabledComputers.append(QStringLiteral("client"));
  stack.push(disabled);
  QCOMPARE(stack.undo().disabledComputers.size(), 0);
}

void LayoutWorkspaceTests::listInspectorAndCanvasStayInSync()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(Settings::Server::ExternalConfig, false);

  ServerConfig config;
  config.setUseMonitorLayout(true);
  config.setMonitorLayout(twoComputerLayout());

  MonitorLayoutDialog dialog(config);
  auto *layout = dialog.layoutWidget();
  QVERIFY(layout != nullptr);
  dialog.show();
  dialog.resize(1400, 960);
  QApplication::processEvents();

  QVERIFY(layout->screenListPanel() != nullptr);
  QVERIFY(layout->screenPropertyPanel() != nullptr);
  QVERIFY(layout->screenActionPanel() != nullptr);

  layout->selectItem(LayoutSelection::computer(QStringLiteral("client")), false);
  QApplication::processEvents();
  QCOMPARE(layout->currentSelection().id(), QStringLiteral("client"));
  QCOMPARE(layout->screenListPanel()->selection().id(), QStringLiteral("client"));

  auto *x = layout->screenPropertyPanel()->findChild<QSpinBox *>(QStringLiteral("property-origin-x"));
  QVERIFY(x != nullptr);
  QCOMPARE(x->value(), 1920);
  x->setValue(2000);
  Q_EMIT x->editingFinished();
  QApplication::processEvents();
  int origin = -1;
  for (const auto &computer : layout->layout()) {
    if (computer.name == QLatin1String("client")) {
      origin = computer.originX;
    }
  }
  QCOMPARE(origin, 2000);
  QVERIFY(layout->canUndoLayout());
  layout->undoLayout();
  QApplication::processEvents();
  for (const auto &computer : layout->layout()) {
    if (computer.name == QLatin1String("client")) {
      origin = computer.originX;
    }
  }
  QCOMPARE(origin, 1920);
  layout->redoLayout();
  QApplication::processEvents();
  for (const auto &computer : layout->layout()) {
    if (computer.name == QLatin1String("client")) {
      origin = computer.originX;
    }
  }
  QCOMPARE(origin, 2000);

  const QPoint start = layout->placedComputerCenter(QStringLiteral("client"));
  QVERIFY(layout->rect().contains(start));
  QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, start);
  QApplication::processEvents();
  QCOMPARE(layout->currentSelection().id(), QStringLiteral("client"));
  QCOMPARE(layout->screenListPanel()->selection().id(), QStringLiteral("client"));
}

void LayoutWorkspaceTests::propertyAndActionPanelsScrollAndListKeepsScrollPosition()
{
  ScreenPropertyPanel properties;
  properties.resize(240, 120);
  properties.show();
  QApplication::processEvents();
  auto *propertyScroll = properties.findChild<QScrollArea *>(QStringLiteral("screen-property-scroll"));
  QVERIFY(propertyScroll != nullptr);
  QCOMPARE(propertyScroll->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);
  QVERIFY(propertyScroll->verticalScrollBar()->maximum() >= 0);

  ScreenActionPanel actions;
  actions.resize(240, 80);
  actions.show();
  QApplication::processEvents();
  auto *actionScroll = actions.findChild<QScrollArea *>(QStringLiteral("screen-action-scroll"));
  QVERIFY(actionScroll != nullptr);
  QCOMPARE(actionScroll->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff);

  LayoutWorkspaceModel model;
  QList<PhoneWorkspaceDevice> phones;
  for (int index = 0; index < 24; ++index) {
    PhoneWorkspaceDevice phone;
    phone.id = QStringLiteral("phone-%1").arg(index);
    phone.label = phone.id;
    phone.registered = true;
    phone.online = true;
    phones.append(phone);
  }
  model.rebuild(twoComputerLayout(), QStringLiteral("work"), {QStringLiteral("client")}, {}, phones);
  ScreenListPanel list;
  list.resize(220, 160);
  list.setModel(&model);
  list.show();
  QApplication::processEvents();
  auto *widget = list.findChild<QListWidget *>(QStringLiteral("screen-list"));
  QVERIFY(widget != nullptr);
  QVERIFY(widget->verticalScrollBar()->maximum() > 0);
  widget->verticalScrollBar()->setValue(widget->verticalScrollBar()->maximum());
  const int kept = widget->verticalScrollBar()->value();
  QVERIFY(kept > 0);
  list.refresh();
  QApplication::processEvents();
  QCOMPARE(widget->verticalScrollBar()->value(), kept);
}

void LayoutWorkspaceTests::newlyBoundLayoutReceivesPhonesAfterAnEarlierRefresh()
{
  Settings::setValue(Settings::Gui::AndroidPhones, true);
  deskflow::phone::PhoneRecord record;
  record.id = QStringLiteral("R3CM4006YGJ");
  record.label = QStringLiteral("S10");
  record.placed = true;
  deskflow::phone::PhoneStore store(Settings::store());
  store.save(record);

  ServerConfig config;
  deskflow::phone::PhoneController controller(config);
  MonitorLayoutWidget first(config);
  controller.bind(&first);
  QVERIFY(!first.phoneDevices().isEmpty());

  MonitorLayoutWidget second(config);
  controller.bind(&second);
  QVERIFY(!second.phoneDevices().isEmpty());
  QCOMPARE(second.phoneDevices().front().id, QStringLiteral("R3CM4006YGJ"));
}

void LayoutWorkspaceTests::screenListDelegateKeepsSelectionVisible()
{
  LayoutWorkspaceModel model;
  QList<PhoneWorkspaceDevice> phones;
  PhoneWorkspaceDevice phone;
  phone.id = QStringLiteral("R3CM4006YGJ");
  phone.label = QStringLiteral("S10");
  phone.registered = true;
  phone.online = true;
  phones.append(phone);
  model.rebuild(twoComputerLayout(), QStringLiteral("work"), {QStringLiteral("client")}, {}, phones);

  ScreenListPanel list;
  list.resize(240, 320);
  list.setModel(&model);
  list.show();
  QApplication::processEvents();
  auto *widget = list.findChild<QListWidget *>(QStringLiteral("screen-list"));
  QVERIFY(widget != nullptr);
  QVERIFY(widget->itemDelegate() != nullptr);
  list.setSelection(LayoutSelection::registeredPhone(QStringLiteral("R3CM4006YGJ")));
  QApplication::processEvents();
  QVERIFY(widget->currentItem() != nullptr);
  QVERIFY(widget->currentItem()->isSelected());
  widget->viewport()->repaint();
}

void LayoutWorkspaceTests::draggingComputersSnapToPlacedPhones()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(Settings::Server::ExternalConfig, false);

  LayoutComputer work;
  work.name = QStringLiteral("work");
  work.monitors.append({QStringLiteral("work"), 0, 0, 800, 600});
  LayoutComputer client;
  client.name = QStringLiteral("client");
  client.originX = 800;
  client.monitors.append({QStringLiteral("client"), 0, 0, 400, 300});

  ServerConfig config;
  config.setUseMonitorLayout(true);
  config.setMonitorLayout({work, client});

  deskflow::phone::PhoneLayoutItem phone;
  phone.id = QStringLiteral("S10");
  phone.label = QStringLiteral("S10");
  phone.placed = true;
  phone.online = true;
  phone.originX = 1210;
  phone.originY = 0;
  phone.width = 200;
  phone.height = 400;

  MonitorLayoutWidget widget(config);
  widget.resize(1400, 900);
  widget.setPhoneLayouts({phone});
  widget.show();
  QApplication::processEvents();

  const QPoint start = widget.placedComputerCenter(QStringLiteral("client"));
  QVERIFY(widget.rect().contains(start));
  QTest::mouseEvent(QTest::MousePress, &widget, Qt::LeftButton, Qt::NoModifier, start);
  QTest::mouseEvent(QTest::MouseMove, &widget, Qt::LeftButton, Qt::NoModifier, start + QPoint(8, 0));
  QApplication::processEvents();
  QVERIFY(widget.snapGuideCount() > 0);
  int clientOrigin = -1;
  for (const auto &computer : widget.layout()) {
    if (computer.name == QLatin1String("client")) {
      clientOrigin = computer.originX;
    }
  }
  QCOMPARE(clientOrigin + 400, phone.originX);
  QTest::mouseEvent(QTest::MouseRelease, &widget, Qt::LeftButton, Qt::NoModifier, start + QPoint(8, 0));

  client.separated = true;
  client.originX = 800;
  client.monitors[0].hasPlace = true;
  client.monitors[0].placeX = 800;
  client.monitors[0].placeY = 0;
  config.setMonitorLayout({work, client});
  widget.reloadFromConfig();
  widget.setPhoneLayouts({phone});
  QApplication::processEvents();

  const QRect monitor = widget.placedMonitorRect(QStringLiteral("client"));
  QVERIFY(monitor.isValid());
  const QPoint monitorStart = monitor.center();
  QTest::mouseEvent(QTest::MousePress, &widget, Qt::LeftButton, Qt::NoModifier, monitorStart);
  QTest::mouseEvent(QTest::MouseMove, &widget, Qt::LeftButton, Qt::NoModifier, monitorStart + QPoint(8, 0));
  QApplication::processEvents();
  QVERIFY(widget.snapGuideCount() > 0);
  int placeX = -1;
  for (const auto &computer : widget.layout()) {
    if (computer.name == QLatin1String("client")) {
      placeX = computer.monitors.first().placeX;
    }
  }
  QCOMPARE(placeX + 400, phone.originX);
  QTest::mouseEvent(QTest::MouseRelease, &widget, Qt::LeftButton, Qt::NoModifier, monitorStart + QPoint(8, 0));

  phone.placed = false;
  client.separated = false;
  client.originX = 800;
  config.setMonitorLayout({work, client});
  widget.reloadFromConfig();
  widget.setPhoneLayouts({phone});
  QApplication::processEvents();
  const QPoint unplacedStart = widget.placedComputerCenter(QStringLiteral("client"));
  QTest::mouseEvent(QTest::MousePress, &widget, Qt::LeftButton, Qt::NoModifier, unplacedStart);
  QTest::mouseEvent(QTest::MouseMove, &widget, Qt::LeftButton, Qt::NoModifier, unplacedStart + QPoint(8, 0));
  QApplication::processEvents();
  int unplacedOrigin = -1;
  for (const auto &computer : widget.layout()) {
    if (computer.name == QLatin1String("client")) {
      unplacedOrigin = computer.originX;
    }
  }
  QVERIFY(unplacedOrigin + 400 != phone.originX);
  QTest::mouseEvent(QTest::MouseRelease, &widget, Qt::LeftButton, Qt::NoModifier, unplacedStart + QPoint(8, 0));
}

void LayoutWorkspaceTests::placedPhoneTouchingAClientDrawsAContactEdge()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(Settings::Server::ExternalConfig, false);

  LayoutComputer work;
  work.name = QStringLiteral("work");
  work.monitors.append({QStringLiteral("work"), 0, 0, 1920, 1080});
  LayoutComputer client;
  client.name = QStringLiteral("workwin");
  client.originX = 4709;
  client.originY = 1920;
  client.monitors.append({QStringLiteral("DELL"), 0, 0, 1920, 1080});

  ServerConfig config;
  config.setUseMonitorLayout(true);
  config.setMonitorLayout({work, client});

  deskflow::phone::PhoneLayoutItem phone;
  phone.id = QStringLiteral("Flip5");
  phone.label = QStringLiteral("Flip5");
  phone.placed = true;
  phone.online = true;
  phone.originX = 3629;
  phone.originY = 1920;
  phone.width = 1080;
  phone.height = 2640;

  MonitorLayoutWidget widget(config);
  widget.setPhoneLayouts({phone});

  const auto touching = widget.contactEdges();
  bool found = false;
  for (const auto &segment : touching) {
    if (segment.vertical && segment.position == 4709 && segment.begin == 1920 && segment.end == 3000) {
      found = true;
    }
  }
  QVERIFY(found);

  phone.placed = false;
  widget.setPhoneLayouts({phone});
  for (const auto &segment : widget.contactEdges()) {
    QVERIFY(!(segment.vertical && segment.position == 4709 && segment.begin >= 1920 && segment.end <= 3000));
  }
}

void LayoutWorkspaceTests::dragPreviewAndMousePressDoNotCommitUntilRelease()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(Settings::Server::ExternalConfig, false);

  LayoutComputer work;
  work.name = QStringLiteral("work");
  work.monitors.append({QStringLiteral("work"), 0, 0, 800, 600});
  LayoutComputer client;
  client.name = QStringLiteral("client");
  client.originX = 800;
  client.monitors.append({QStringLiteral("client"), 0, 0, 400, 300});

  ServerConfig config;
  config.setUseMonitorLayout(true);
  config.setMonitorLayout({work, client});

  MonitorLayoutWidget widget(config);
  widget.resize(1400, 900);
  widget.show();
  QApplication::processEvents();
  widget.selectItem(LayoutSelection::computer(QStringLiteral("client")), false);
  QApplication::processEvents();

  QSignalSpy commits(&widget, &MonitorLayoutWidget::layoutChanged);
  auto *x = widget.screenPropertyPanel()->findChild<QSpinBox *>(QStringLiteral("property-origin-x"));
  QVERIFY(x != nullptr);
  x->setFocus();
  x->stepBy(10);
  QApplication::processEvents();
  QCOMPARE(commits.count(), 0);
  int previewOrigin = -1;
  for (const auto &computer : widget.layout()) {
    if (computer.name == QLatin1String("client")) {
      previewOrigin = computer.originX;
    }
  }
  QCOMPARE(previewOrigin, 810);

  const QPoint start = widget.placedComputerCenter(QStringLiteral("client"));
  QVERIFY(widget.rect().contains(start));
  QTest::mouseEvent(QTest::MousePress, &widget, Qt::LeftButton, Qt::NoModifier, start);
  QApplication::processEvents();
  QCOMPARE(commits.count(), 0);

  QTest::mouseEvent(QTest::MouseMove, &widget, Qt::LeftButton, Qt::NoModifier, start + QPoint(12, 0));
  QApplication::processEvents();
  QCOMPARE(commits.count(), 0);
  int draggedOrigin = -1;
  for (const auto &computer : widget.layout()) {
    if (computer.name == QLatin1String("client")) {
      draggedOrigin = computer.originX;
    }
  }
  QVERIFY(draggedOrigin != 800);

  QTest::mouseEvent(QTest::MouseRelease, &widget, Qt::LeftButton, Qt::NoModifier, start + QPoint(12, 0));
  QApplication::processEvents();
  QCOMPARE(commits.count(), 1);
}

void LayoutWorkspaceTests::propertyValuesUseFullWidthBelowLabels()
{
  LayoutWorkspaceModel model;
  PhoneWorkspaceDevice phone;
  phone.id = QStringLiteral("PHONE1");
  phone.label = QStringLiteral("A phone with a long display name");
  phone.registered = true;
  phone.online = true;
  model.rebuild(twoComputerLayout(), QStringLiteral("work"), {QStringLiteral("client")}, {}, {phone});

  ScreenPropertyPanel panel;
  // The minimal platform uses a large fixed font; use a desktop-like size for this narrow-panel check.
  QFont font = panel.font();
  font.setPixelSize(6);
  panel.setFont(font);
  panel.resize(220, 400);
  panel.show();
  const QString longPath = QStringLiteral("/home/xuewen/Apps/Android development tools/very-long-directory/adb");
  panel.setGlobalPhoneSettings(longPath, QStringLiteral("/opt/scrcpy/scrcpy"), QStringLiteral("Ctrl+Alt+Shift+E"));
  auto *scroll = panel.findChild<QScrollArea *>(QStringLiteral("screen-property-scroll"));
  QVERIFY(scroll != nullptr);
  auto *stack = panel.findChild<QStackedWidget *>();
  QVERIFY(stack != nullptr);

  for (int page = 0; page < 3; ++page) {
    if (page == 0) {
      panel.showItem(nullptr, false);
    } else if (page == 1) {
      auto *computer = dynamic_cast<deskflow::gui::ComputerDisplayItem *>(
          const_cast<deskflow::gui::LayoutItem *>(model.find(LayoutSelection::computer(QStringLiteral("client"))))
      );
      QVERIFY(computer != nullptr);
      computer->displayName =
          QStringLiteral("External display with a very long descriptive monitor name and resolution");
      panel.showItem(computer, false);
    } else {
      const auto *item = model.find(LayoutSelection::registeredPhone(QStringLiteral("PHONE1")));
      QVERIFY(item != nullptr);
      panel.showItem(item, false);
    }
    QApplication::processEvents();
    QApplication::processEvents();
    auto *current = stack->currentWidget();
    QFormLayout *form = nullptr;
    for (auto *candidate : panel.findChildren<QFormLayout *>()) {
      auto *first = candidate->itemAt(0, QFormLayout::FieldRole);
      if (first != nullptr && first->widget() != nullptr && current->isAncestorOf(first->widget())) {
        form = candidate;
      }
    }
    QVERIFY(form != nullptr);
    QCOMPARE(form->rowWrapPolicy(), QFormLayout::WrapAllRows);
    QCOMPARE(form->fieldGrowthPolicy(), QFormLayout::AllNonFixedFieldsGrow);

    int checked = 0;
    for (int row = 0; row < form->rowCount(); ++row) {
      auto *labelItem = form->itemAt(row, QFormLayout::LabelRole);
      auto *fieldItem = form->itemAt(row, QFormLayout::FieldRole);
      if (labelItem == nullptr || fieldItem == nullptr || labelItem->widget() == nullptr ||
          fieldItem->widget() == nullptr) {
        continue;
      }
      auto *label = labelItem->widget();
      auto *field = fieldItem->widget();
      const QRect lr(label->mapTo(scroll->widget(), QPoint(0, 0)), label->size());
      const QRect fr(field->mapTo(scroll->widget(), QPoint(0, 0)), field->size());
      const QString context = QStringLiteral("page %1 row %2: label %3,%4 %5x%6 field %7,%8 %9x%10")
                                  .arg(page)
                                  .arg(row)
                                  .arg(lr.x())
                                  .arg(lr.y())
                                  .arg(lr.width())
                                  .arg(lr.height())
                                  .arg(fr.x())
                                  .arg(fr.y())
                                  .arg(fr.width())
                                  .arg(fr.height());
      QVERIFY2(fr.top() > lr.bottom(), qPrintable(context));
      QVERIFY2(qAbs(fr.left() - lr.left()) <= 2, qPrintable(context));
      QVERIFY2(fr.width() >= form->geometry().width() - 2, qPrintable(context));
      QVERIFY2(fr.right() < scroll->viewport()->width(), qPrintable(context));
      ++checked;
    }
    QCOMPARE(checked, page == 0 ? 4 : (page == 1 ? 8 : 11));
    QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
    QVERIFY(!scroll->horizontalScrollBar()->isVisible());
    QVERIFY(scroll->widget()->width() <= scroll->viewport()->width());
  }
  auto *adb = panel.findChild<QLineEdit *>(QStringLiteral("adb-executable"));
  QVERIFY(adb != nullptr);
  QCOMPARE(adb->text(), longPath);
  QCOMPARE(adb->toolTip(), longPath);
}

void LayoutWorkspaceTests::globalHotEdgeVisibilityPersistsAndUpdatesRuntime()
{
  using namespace deskflow::phone;
  const auto key = Settings::Gui::ShowPhoneHotEdges;
  Settings::setValue(key, QVariant());
  QVERIFY(Settings::value(key).toBool());
  QVERIFY(Settings::validKeys().contains(key));
  const auto previousPhones = Settings::value(Settings::Gui::AndroidPhones);
  Settings::setValue(Settings::Gui::AndroidPhones, true);

  ServerConfig config;
  PhoneController controller(config);
  controller.m_bezelHelperFailed = true;
  MonitorLayoutWidget widget(config);
  controller.bind(&widget);
  widget.selectItem(LayoutSelection::none(), false);

  auto *panel = widget.screenPropertyPanel();
  auto *check = panel->findChild<QCheckBox *>(QStringLiteral("show-phone-hot-edges"));
  QVERIFY(check != nullptr);
  QVERIFY(check->isChecked());

  HotEdge edge;
  edge.phoneId = QStringLiteral("VISIBILITY-TEST");
  edge.side = ScreenEdge::Left;
  edge.alongBegin = 20;
  edge.alongEnd = 300;
  edge.edgePosition = 0;
  edge.monitorWidth = 1920;
  edge.monitorHeight = 1080;
  controller.m_armedEdges = {edge};
  auto *sensor = new HotEdgeBar(edge.phoneId);
  sensor->place(QRect(0, 20, 8, 280));
  sensor->show();
  controller.m_edges.append(sensor);
  controller.syncPersistentEdgeBars();

  QCOMPARE(controller.m_localEdgeBars.size(), 1);
  QVERIFY((*controller.m_localEdgeBars.cbegin())->isVisible());
  const auto portal = controller.m_portalPayload;

  // Clicking the global checkbox immediately hides the indicators of a hidden idle phone.
  check->click();
  QVERIFY(!check->isChecked());
  QVERIFY(!Settings::value(key).toBool());
  {
    QSettings disk(Settings::settingsFile(), QSettings::IniFormat);
    QVERIFY(disk.contains(key));
    QCOMPARE(disk.value(key).toBool(), false);
  }
  QVERIFY(controller.m_localEdgeBars.isEmpty());
  QCOMPARE(controller.m_armedEdges.size(), 1);
  QCOMPARE(controller.m_portalPayload, portal);

  for (const auto &mode : {QStringLiteral("dwell"), QStringLiteral("loading"), QStringLiteral("idle")}) {
    controller.onPhoneIndicator(edge.phoneId, static_cast<int>(edge.side), mode);
    if (mode == QLatin1String("idle")) {
      QVERIFY(controller.m_localEdgeBars.isEmpty());
    } else {
      QCOMPARE(controller.m_localEdgeBars.size(), 1);
      QVERIFY((*controller.m_localEdgeBars.cbegin())->isVisible());
      QVERIFY((*controller.m_localEdgeBars.cbegin())->animating());
    }
    QCOMPARE(controller.m_edgeBars.mode(edge.phoneId, static_cast<int>(edge.side)), mode);
  }

  // The non-portal input sensor remains active, but draws nothing.
  QSignalSpy entered(sensor, &HotEdgeBar::entered);
  const QPointF local(1, 20);
  QEnterEvent enter(local, local, local);
  QApplication::sendEvent(sensor, &enter);
  QCOMPARE(entered.count(), 1);
  QVERIFY(sensor->isVisible());
  const auto paintedPixels = [sensor]() {
    QImage image(sensor->size(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    sensor->render(&image, QPoint(), QRegion(), QWidget::RenderFlag(0));
    int count = 0;
    for (int y = 0; y < image.height(); ++y) {
      for (int x = 0; x < image.width(); ++x) {
        if (qAlpha(image.pixel(x, y)) != 0) {
          ++count;
        }
      }
    }
    return count;
  };
  QCOMPARE(paintedPixels(), 0);

  const auto file = Settings::settingsFile();
  Settings::store().sync();
  QVERIFY(!Settings::value(key).toBool());
  {
    MonitorLayoutWidget reopened(config);
    reopened.selectItem(LayoutSelection::none(), false);
    auto *again = reopened.screenPropertyPanel()->findChild<QCheckBox *>(QStringLiteral("show-phone-hot-edges"));
    QVERIFY(again != nullptr);
    QVERIFY(!again->isChecked());
  }

  controller.onPhoneIndicator(edge.phoneId, static_cast<int>(edge.side), QStringLiteral("loading"));
  check->click();
  QVERIFY(check->isChecked());
  QVERIFY(Settings::value(key).toBool());
  {
    QSettings disk(file, QSettings::IniFormat);
    QCOMPARE(disk.value(key).toBool(), true);
  }
  QCOMPARE(controller.m_localEdgeBars.size(), 1);
  auto *indicator = *controller.m_localEdgeBars.cbegin();
  QVERIFY(indicator->isVisible());
  QVERIFY(indicator->animating());
  QVERIFY(paintedPixels() > 0);
  QCOMPARE(controller.m_portalPayload, portal);

  // External setting changes are reflected without triggering another write.
  QSignalSpy toggled(panel, &ScreenPropertyPanel::showPhoneHotEdgesToggled);
  Settings::setValue(key, false);
  QVERIFY(!check->isChecked());
  QCOMPARE(toggled.count(), 0);
  // Still loading, so the indicator remains until the phone is hidden.
  QCOMPARE(controller.m_localEdgeBars.size(), 1);
  QVERIFY((*controller.m_localEdgeBars.cbegin())->animating());
  controller.conceal(edge.phoneId);
  QVERIFY(controller.m_localEdgeBars.isEmpty());
  QCOMPARE(controller.m_portalPayload, portal);

  Settings::setValue(key, QVariant());
  QVERIFY(check->isChecked());
  Settings::setValue(Settings::Gui::AndroidPhones, previousPhones);
}

void LayoutWorkspaceTests::hotEdgesFollowEachPhonesState_data()
{
  QTest::addColumn<bool>("helper");
  QTest::addColumn<bool>("showAll");
  QTest::newRow("local-always") << false << true;
  QTest::newRow("local-on-demand") << false << false;
  QTest::newRow("wayland-helper-always") << true << true;
  QTest::newRow("wayland-helper-on-demand") << true << false;
}

void LayoutWorkspaceTests::hotEdgesFollowEachPhonesState()
{
  using namespace deskflow::phone;
  QFETCH(bool, helper);
  QFETCH(bool, showAll);
#if !defined(Q_OS_UNIX)
  if (helper) {
    QSKIP("Helper transport test uses /bin/cat");
  }
#endif
  const auto previousPhones = Settings::value(Settings::Gui::AndroidPhones);
  auto restore = qScopeGuard([previousPhones]() {
    Settings::setValue(Settings::Gui::ShowPhoneHotEdges, QVariant());
    Settings::setValue(Settings::Gui::AndroidPhones, previousPhones);
  });
  Settings::setValue(Settings::Gui::AndroidPhones, true);
  Settings::setValue(Settings::Gui::ShowPhoneHotEdges, showAll);
  ServerConfig config;
  // Use only injected devices; the initial discovery poll must not overwrite them.
  Settings::setValue(Settings::Gui::AndroidPhones, false);
  auto controller = std::make_unique<PhoneController>(config);
  Settings::setValue(Settings::Gui::AndroidPhones, true);
  controller->m_bezelHelperFailed = !helper;
#if defined(Q_OS_UNIX)
  if (helper) {
    auto *process = new QProcess(controller.get());
    process->start(QStringLiteral("/bin/cat"));
    QVERIFY(process->waitForStarted(2000));
    controller->m_bezelHelper = process;
    controller->m_bezelHelperReady = true;
    controller->m_testUseBezelHelper = true;
  }
#endif

  const QString a = QStringLiteral("EDGE-A");
  const QString b = QStringLiteral("EDGE-B");
  QTest::qWait(100);
  QTRY_VERIFY(!controller->m_busy);
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(Settings::Server::ExternalConfig, false);
  LayoutComputer work;
  work.name = QStringLiteral("work");
  work.monitors.append({QStringLiteral("work"), 0, 0, 1920, 1080});
  config.setUseMonitorLayout(true);
  work.monitors.append({QStringLiteral("upper"), -3000, -1080, 3000, 1080});
  config.setMonitorLayout({work});
  for (const auto &id : {a, b}) {
    PhoneRecord record;
    record.id = id;
    record.placed = true;
    // Each phone touches both the top and one side of the monitor.
    record.originX = id == a ? -1080 : 1920;
    record.originY = id == a ? 0 : 0;
    record.width = 1080;
    record.height = 1080;
    PhoneStore(Settings::store()).save(record);
    ResolvedDevice device;
    device.id = id;
    device.online = true;
    device.scrcpySerial = id;
    controller->m_devices.append(device);
  }
  auto removePhones = qScopeGuard([&]() {
    PhoneStore(Settings::store()).remove(a);
    PhoneStore(Settings::store()).remove(b);
  });
  controller->refreshEdges();
  const auto portal = controller->m_portalPayload;
  QHash<QString, QString> helperBars;
  QByteArray pending;

  // Each assertion drains the Wayland helper's command stream.
  const auto displayed = [&]() -> QHash<QString, QString> {
    if (!helper) {
      QHash<QString, QString> local;
      for (auto it = controller->m_localEdgeBars.cbegin(); it != controller->m_localEdgeBars.cend(); ++it) {
        if (it.value()->isVisible()) {
          local.insert(it.key(), it.value()->mode());
        }
      }
      return local;
    }
    auto *process = controller->m_bezelHelper;
    const QByteArray marker = QByteArrayLiteral("{\"testMarker\":true}\n");
    process->write(marker);
    QElapsedTimer timer;
    timer.start();
    while (!pending.contains(marker) && timer.elapsed() < 2000) {
      if (process->waitForReadyRead(50) || process->bytesAvailable() > 0) {
        pending += process->readAllStandardOutput();
      }
    }
    while (pending.contains('\n')) {
      const int end = pending.indexOf('\n');
      const auto line = pending.left(end + 1);
      pending.remove(0, end + 1);
      if (line == marker) {
        break;
      }
      const auto command = decodeBezelHelperCommand(line);
      if (!command.has_value()) {
        return {{QStringLiteral("invalid-command"), QString::fromUtf8(line)}};
      }
      const auto key = phoneEdgeBarKey(command->phoneId, command->side);
      if (command->cmd == QLatin1String("edge-indicator-show")) {
        helperBars.insert(key, command->indicatorMode);
      } else if (command->cmd == QLatin1String("edge-indicator-hide")) {
        if (command->phoneId.isEmpty()) {
          helperBars.clear();
        } else {
          helperBars.remove(key);
        }
      }
    }
    return helperBars;
  };

  const auto check = [&](bool activeA, const QString &modeA) {
    const auto bars = displayed();
    QHash<QString, QString> expected;
    int countA = 0;
    int countB = 0;
    for (const auto &edge : controller->m_armedEdges) {
      countA += edge.phoneId == a ? 1 : 0;
      countB += edge.phoneId == b ? 1 : 0;
      const bool active = edge.phoneId == a && activeA;
      if (showAll || active) {
        const auto mode = edge.phoneId == a && edge.side == ScreenEdge::Left ? modeA : QStringLiteral("idle");
        expected.insert(phoneEdgeBarKey(edge.phoneId, static_cast<int>(edge.side)), mode);
      }
    }
    if (countA != 2 || countB != 1 || bars != expected) {
      qWarning() << "expected edges" << expected << "actual edges" << bars << "counts" << countA << countB;
      return false;
    }
    return true;
  };

  controller->syncPersistentEdgeBars();
  QVERIFY(check(false, QStringLiteral("idle")));
  controller->onPhoneIndicator(a, static_cast<int>(ScreenEdge::Left), QStringLiteral("dwell"));
  QVERIFY(check(true, QStringLiteral("dwell")));

  // Leaving the edge before opening returns this phone to its idle appearance.
  controller->onPhoneIndicator(a, static_cast<int>(ScreenEdge::Left), QString());
  QVERIFY(check(false, QStringLiteral("idle")));

  controller->onPhoneIndicator(a, static_cast<int>(ScreenEdge::Left), QStringLiteral("dwell"));
  controller->onPhoneIndicator(a, static_cast<int>(ScreenEdge::Left), QStringLiteral("loading"));
  QVERIFY(check(true, QStringLiteral("loading")));
  controller->runtimeFor(a).state.phase = SessionPhase::Visible;
  controller->syncPersistentEdgeBars();
  QVERIFY(check(true, QStringLiteral("loading")));
  controller->finishConnection(a);
  QVERIFY(check(true, QStringLiteral("idle")));

  // A repeated visual refresh keeps all edges of the visible phone.
  controller->syncPersistentEdgeBars();
  QVERIFY(check(true, QStringLiteral("idle")));

  // Hiding through the Wayland helper removes them immediately in on-demand mode.
  BezelHelperEvent hide;
  hide.event = QStringLiteral("action");
  hide.phoneId = a;
  hide.action = QStringLiteral("hide");
  controller->handleBezelHelperEvent(hide);
  QCOMPARE(controller->m_runtimes.value(a).state.phase, SessionPhase::Idle);
  QVERIFY(check(false, QStringLiteral("idle")));

  // Hiding during connection also clears a partially loaded phone.
  controller->runtimeFor(a).state.phase = SessionPhase::Visible;
  controller->showEdgeIndicator(a, static_cast<int>(ScreenEdge::Left), QStringLiteral("loading"));
  QVERIFY(check(true, QStringLiteral("loading")));
  controller->conceal(a);
  QVERIFY(check(false, QStringLiteral("idle")));

  // Switching the global option while visible never hides the active phone.
  controller->runtimeFor(a).state.phase = SessionPhase::Visible;
  controller->syncPersistentEdgeBars();
  Settings::setValue(Settings::Gui::ShowPhoneHotEdges, !showAll);
  QCOMPARE(displayed().size(), !showAll ? 3 : 2);
  Settings::setValue(Settings::Gui::ShowPhoneHotEdges, showAll);
  QVERIFY(check(true, QStringLiteral("idle")));
  QCOMPARE(controller->m_armedEdges.size(), 3);
  QCOMPARE(controller->m_portalPayload, portal);

  // A stuck hover expires and disappears in on-demand mode.
  controller->conceal(a);
  controller->showEdgeIndicator(a, static_cast<int>(ScreenEdge::Left), QStringLiteral("dwell"));
  int dwell = phoneEdgeSafetyTimeoutMs(QStringLiteral("dwell"));
  if (!helper && !showAll) {
    QTRY_VERIFY_WITH_TIMEOUT(controller->m_localEdgeBars.isEmpty(), dwell + 2000);
  }
  if (controller->m_bezelHelper != nullptr) {
#if defined(Q_OS_UNIX)
    controller->m_bezelHelper->kill();
    controller->m_bezelHelper->waitForFinished(1000);
#endif
    controller->m_bezelHelper = nullptr;
    controller->m_bezelHelperReady = false;
    controller->m_testUseBezelHelper = false;
    controller->m_bezelHelperFailed = true;
  }
  controller.reset();
}

void LayoutWorkspaceTests::hiddenPhonesStopScrcpyAndReopenOnDemand_data()
{
  QTest::addColumn<bool>("wireless");
  QTest::newRow("usb") << false;
  QTest::newRow("wireless") << true;
}

void LayoutWorkspaceTests::hiddenPhonesStopScrcpyAndReopenOnDemand()
{
#if !defined(Q_OS_UNIX)
  QSKIP("Uses Unix test processes");
#else
  using namespace deskflow::phone;
  QFETCH(bool, wireless);
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString logPath = dir.filePath(QStringLiteral("commands.log"));
  const QString scrcpy = dir.filePath(QStringLiteral("scrcpy"));
  const QString adb = dir.filePath(QStringLiteral("adb"));
  const auto writeScript = [](const QString &path, const QByteArray &body) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
      return false;
    }
    file.write("#!/bin/sh\n" + body);
    file.close();
    return file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
  };
  const QByteArray quotedLog = "'" + logPath.toUtf8() + "'";
  QVERIFY(writeScript(adb, "echo \"adb $*\" >> " + quotedLog + "\nexit 0\n"));
  QVERIFY(writeScript(
      scrcpy, "echo \"scrcpy $*\" >> " + quotedLog +
                  "\nfor arg in \"$@\"; do\n if [ \"$arg\" = \"--list-displays\" ]; then exit 0; fi\ndone\n"
                  "if [ -e '" +
                  dir.filePath(QStringLiteral("ignore-term")).toUtf8() +
                  "' ]; then trap '' TERM; fi\nexec /bin/sleep 300\n"
  ));

  const QStringList keys{
      Settings::Gui::AndroidPhones, Settings::Gui::AdbExecutable, Settings::Gui::ScrcpyExecutable,
      Settings::Gui::ShowPhoneHotEdges
  };
  QHash<QString, QVariant> saved;
  for (const auto &key : keys) {
    saved.insert(key, Settings::value(key));
  }
  Settings::setValue(Settings::Gui::AndroidPhones, true);
  Settings::setValue(Settings::Gui::AdbExecutable, adb);
  Settings::setValue(Settings::Gui::ScrcpyExecutable, scrcpy);
  Settings::setValue(Settings::Gui::ShowPhoneHotEdges, false);
  const QString id = wireless ? QStringLiteral("TESTWIRELESS") : QStringLiteral("TESTUSB");
  const QString second = QStringLiteral("TESTOTHER");
  const QString serial = wireless ? QStringLiteral("s9-test:5555") : id;
  PhoneStore store(Settings::store());
  auto restore = qScopeGuard([&]() {
    PhoneStore cleanup(Settings::store());
    cleanup.remove(id);
    cleanup.remove(second);
    for (const auto &key : keys) {
      Settings::setValue(key, saved.value(key));
    }
  });
  for (const auto &phone : {id, second}) {
    PhoneRecord record;
    record.id = phone;
    record.placed = true;
    record.originX = -1080;
    record.originY = 0;
    record.width = 1080;
    record.height = 1920;
    store.save(record);
  }

  ServerConfig config;
  // Use only injected devices; the initial discovery poll must not overwrite them.
  Settings::setValue(Settings::Gui::AndroidPhones, false);
  auto controller = std::make_unique<PhoneController>(config);
  Settings::setValue(Settings::Gui::AndroidPhones, true);
  controller->m_pollTimer->stop();
  controller->m_leaveTimer->stop();
  controller->m_geometryTimer->stop();
  controller->m_bezelHelperFailed = true;
  controller->m_control.hideWindow = true;
  controller->m_control.findWindow = false;
  controller->m_control.warpPointer = false;

  const auto log = [&]() {
    QFile file(logPath);
    if (!file.open(QIODevice::ReadOnly)) {
      return QString();
    }
    return QString::fromUtf8(file.readAll());
  };
  // Let the constructor's initial discovery finish before injecting the test devices.
  QTRY_VERIFY(!controller->m_busy);
  for (const auto &phone : {id, second}) {
    ResolvedDevice device;
    device.id = phone;
    device.online = true;
    device.usb = phone != id || !wireless;
    device.wireless = !device.usb;
    device.scrcpySerial = phone == id ? serial : phone;
    controller->m_devices.append(device);
  }

  QVERIFY(!controller->sessionConfig().prewarmHidden);
  QVERIFY(!controller->sessionConfig().hideKeepsProcess);
  controller->syncRuntimes();
  controller->syncRuntimes();
  QTest::qWait(100);
  for (const auto &phone : {id, second}) {
    QCOMPARE(controller->runtimeFor(phone).state.phase, SessionPhase::Idle);
    QVERIFY(controller->runtimeFor(phone).process == nullptr);
  }
  controller->refreshPhoneGeometry();
  QTest::qWait(100);
  QVERIFY(!log().contains(QStringLiteral("scrcpy")));
  QVERIFY(!log().contains(QStringLiteral("dumpsys")));

  const QRect monitor(0, 0, 1920, 1080);
  const auto open = [&](const QString &phone) {
    controller->enterPhone(phone, 0.5, monitor, ScreenEdge::Left, QPoint(0, 500));
  };
  open(id);
  open(second);
  QTRY_VERIFY(
      controller->runtimeFor(id).process != nullptr && controller->runtimeFor(id).process->state() == QProcess::Running
  );
  QTRY_VERIFY(
      controller->runtimeFor(second).process != nullptr &&
      controller->runtimeFor(second).process->state() == QProcess::Running
  );
  QPointer<QProcess> first = controller->runtimeFor(id).process;
  QPointer<QProcess> other = controller->runtimeFor(second).process;
  QVERIFY(first->arguments().contains(serial));
  QVERIFY(!first->arguments().contains(QStringLiteral("--no-audio")));
  QTRY_VERIFY(log().contains(QStringLiteral("scrcpy -s ") + serial + QStringLiteral(" --list-displays")));

  // Preparing the hot edges lets us verify the published hidden state.
  HotEdge edge;
  edge.phoneId = id;
  edge.side = ScreenEdge::Left;
  edge.alongBegin = 0;
  edge.alongEnd = 500;
  edge.monitorWidth = 1920;
  edge.monitorHeight = 1080;
  const QRect originalGeometry = controller->runtimeFor(id).dock.video;
  QVERIFY(originalGeometry.width() > 1);
  QVERIFY(originalGeometry.height() > 1);

  controller->conceal(id);
  QCOMPARE(controller->runtimeFor(id).state.phase, SessionPhase::Idle);
  QVERIFY(!controller->runtimeFor(id).phoneMapped);
  QTRY_VERIFY(controller->runtimeFor(id).process == nullptr);
  QVERIFY(first.isNull() || first->state() == QProcess::NotRunning);
  QVERIFY(other && other->state() == QProcess::Running);
  QCOMPARE(controller->runtimeFor(second).state.phase, SessionPhase::Visible);
  controller->publishPortalEdges({edge});
  deskflow::PhonePortalEdge hiddenEdge;
  hiddenEdge.phoneId = edge.phoneId;
  hiddenEdge.side = static_cast<int>(edge.side);
  hiddenEdge.begin = edge.alongBegin;
  hiddenEdge.end = edge.alongEnd;
  hiddenEdge.position = edge.edgePosition;
  hiddenEdge.visible = false;
  QCOMPARE(controller->m_portalPayload, deskflow::encodePhoneEdges({hiddenEdge}));

  // Hide the other phone through the helper, then ensure polling stays quiet.
  BezelHelperEvent hide;
  hide.event = QStringLiteral("action");
  hide.phoneId = second;
  hide.action = QStringLiteral("hide");
  controller->handleBezelHelperEvent(hide);
  QTRY_VERIFY(controller->runtimeFor(second).process == nullptr);
  QTRY_VERIFY(!controller->m_geometryBusy);
  {
    QFile file(logPath);
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  }
  controller->syncRuntimes();
  controller->refreshPhoneGeometry();
  QTest::qWait(150);
  QCOMPARE(log(), QString());
  QVERIFY(store.phone(id).has_value());
  QCOMPARE(store.phone(id)->width, 1080);
  QVERIFY(store.phone(id)->placed);

  // Invalid dock geometry must never launch scrcpy.
  DockGeometry invalid;
  invalid.video = QRect();
  controller->runtimeFor(id).state.phase = SessionPhase::Visible;
  controller->spawn(id, true, &invalid);
  QVERIFY(controller->runtimeFor(id).process == nullptr);
  QCOMPARE(controller->runtimeFor(id).state.phase, SessionPhase::Failed);
  // Failed geometry remains retryable from the hot edge.
  open(id);
  QTRY_VERIFY(
      controller->runtimeFor(id).process != nullptr && controller->runtimeFor(id).process->state() == QProcess::Running
  );
  QPointer<QProcess> reopened = controller->runtimeFor(id).process;

  // Reopen before the previous process has reported its exit: never adopt the dying one.
  controller->conceal(id);
  open(id);
  QTRY_VERIFY(
      controller->runtimeFor(id).process != nullptr && controller->runtimeFor(id).process != reopened &&
      controller->runtimeFor(id).process->state() == QProcess::Running
  );
  QCOMPARE(controller->runtimeFor(id).state.phase, SessionPhase::Visible);
  controller->conceal(id);
  QTRY_VERIFY(controller->runtimeFor(id).process == nullptr);

  // Cancel a queued reopening by hiding again.
  open(id);
  QTRY_VERIFY(
      controller->runtimeFor(id).process != nullptr && controller->runtimeFor(id).process->state() == QProcess::Running
  );
  controller->conceal(id);
  open(id);
  controller->conceal(id);
  QTest::qWait(200);
  QVERIFY(controller->runtimeFor(id).process == nullptr);
  QCOMPARE(controller->runtimeFor(id).state.phase, SessionPhase::Idle);

  // A process ignoring SIGTERM is forcibly stopped after the fallback timeout.
  {
    QFile file(dir.filePath(QStringLiteral("ignore-term")));
    QVERIFY(file.open(QIODevice::WriteOnly));
  }
  open(id);
  QTRY_VERIFY(
      controller->runtimeFor(id).process != nullptr && controller->runtimeFor(id).process->state() == QProcess::Running
  );
  QTest::qWait(150);
  controller->conceal(id);
  QTRY_VERIFY_WITH_TIMEOUT(controller->runtimeFor(id).process == nullptr, 3000);

  // The eight-second connection watchdog stops a session whose window never appeared.
  QFile::remove(dir.filePath(QStringLiteral("ignore-term")));
  if (!wireless) {
    open(id);
    QTRY_VERIFY(controller->runtimeFor(id).process != nullptr);
    controller->m_control.findWindow = true;
    controller->startLaunchWatchdog(id);
    controller->m_control.findWindow = false;
    QTest::qWait(100);
    QVERIFY(controller->runtimeFor(id).process != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(
        controller->runtimeFor(id).state.phase == SessionPhase::Idle && controller->runtimeFor(id).process == nullptr,
        10000
    );
  }

  // Trigger the real portal and local hot-edge entry points. Opening rebuilds both edge lists,
  // so neither entry point may retain a reference into the old list.
  {
    LayoutComputer work;
    work.name = QStringLiteral("work");
    work.monitors.append({QStringLiteral("work"), 0, 0, 1920, 1080});
    Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
    Settings::setValue(Settings::Server::ExternalConfig, false);
    config.setUseMonitorLayout(true);
    config.setMonitorLayout({work});
    controller->m_cachedLayout.clear();
    for (int cycle = 0; cycle < 4; ++cycle) {
      controller->refreshEdges();
      std::optional<HotEdge> target;
      for (const auto &candidate : controller->m_armedEdges) {
        if (candidate.phoneId == id && candidate.side == ScreenEdge::Left) {
          target = candidate;
        }
      }
      QVERIFY(target.has_value());
      QVERIFY(!controller->m_presenting.contains(id));
      if (cycle % 2 == 0) {
        const QString portalId(id.constData(), id.size());
        controller->onPortalEdge(
            portalId, target->edgePosition, (target->alongBegin + target->alongEnd) / 2, static_cast<int>(target->side)
        );
      } else {
        HotEdgeBar *local = nullptr;
        for (auto *bar : controller->m_edges) {
          if (bar->phoneId() == id) {
            local = bar;
            break;
          }
        }
        QVERIFY(local != nullptr);
        Q_EMIT local->entered(id, 0.5);
      }
      QTRY_VERIFY(
          controller->runtimeFor(id).process != nullptr &&
          controller->runtimeFor(id).process->state() == QProcess::Running
      );
      QCOMPARE(controller->runtimeFor(id).state.phase, SessionPhase::Visible);
      QVERIFY(!controller->m_presenting.contains(id));
      QVERIFY(controller->m_presenting.isEmpty());
      QCOMPARE(controller->m_runtimes.size(), 2);
      controller->conceal(id);
      QTRY_VERIFY(controller->runtimeFor(id).process == nullptr);
      QVERIFY(controller->m_renderedEdgeBars.isEmpty());
    }
  }

#if defined(Q_OS_LINUX)
  // A cold-started scrcpy window must not be remapped before scrcpy has received video.
  if (!QStandardPaths::findExecutable(QStringLiteral("stdbuf")).isEmpty()) {
    const QByteArray oldPath = qgetenv("PATH");
    auto restorePath = qScopeGuard([oldPath]() { qputenv("PATH", oldPath); });
    const QString xlog = dir.filePath(QStringLiteral("xdotool.log"));
    const QString readyGate = dir.filePath(QStringLiteral("video-ready"));
    QVERIFY(writeScript(
        dir.filePath(QStringLiteral("xdotool")), "echo \"$*\" >> '" + xlog.toUtf8() +
                                                     "'\n"
                                                     "if [ \"$1\" = \"search\" ]; then echo 12345; fi\nexit 0\n"
    ));
    QVERIFY(writeScript(
        scrcpy, "if [ \"$1\" = \"-s\" ] && [ \"$3\" = \"--list-displays\" ]; then exit 0; fi\n"
                "while [ ! -e '" +
                    readyGate.toUtf8() +
                    "' ]; do /bin/sleep 0.02; done\n"
                    "echo 'INFO: Texture (VA-API): 1080x2280'\nexec /bin/sleep 300\n"
    ));
    qputenv("PATH", dir.path().toUtf8() + ":" + oldPath);
    controller->m_control.findWindow = true;
    auto disableWindows = qScopeGuard([&]() { controller->m_control.findWindow = false; });
    const auto xcommands = [&]() {
      QFile f(xlog);
      return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    };
    open(id);
    QTRY_VERIFY(
        controller->runtimeFor(id).process != nullptr &&
        controller->runtimeFor(id).process->state() == QProcess::Running
    );
    QTest::qWait(400);
    QVERIFY(!xcommands().contains(QStringLiteral("windowmove")));
    QVERIFY(!controller->runtimeFor(id).windowReady);
    {
      QFile gate(readyGate);
      QVERIFY(gate.open(QIODevice::WriteOnly));
    }
    QTRY_VERIFY2(controller->runtimeFor(id).windowReady, qPrintable(xcommands()));
    QVERIFY(xcommands().contains(QStringLiteral("windowmove")));
    QCOMPARE(controller->runtimeFor(id).state.phase, SessionPhase::Visible);
    controller->conceal(id);
    QTRY_VERIFY(controller->runtimeFor(id).process == nullptr);
    controller->m_control.findWindow = false;
    QVERIFY(writeScript(scrcpy, "exec /bin/sleep 300\n"));
  }
#endif

  // Individual mute settings remain effective.
  auto record = store.phone(id).value();
  record.audioMuted = true;
  store.save(record);
  open(id);
  QTRY_VERIFY2(controller->runtimeFor(id).process != nullptr, qPrintable(controller->m_status));
  QVERIFY(controller->runtimeFor(id).process->arguments().contains(QStringLiteral("--no-audio")));
  controller.reset();
#endif
}

void LayoutWorkspaceTests::wirelessPhoneAdoptsExistingSessionAndStopsItWhenHidden()
{
#if !defined(Q_OS_LINUX)
  QSKIP("Adoption reads the Linux process table");
#else
  using namespace deskflow::phone;
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString scrcpy = dir.filePath(QStringLiteral("scrcpy"));
  QVERIFY(QFile::copy(QStringLiteral("/bin/sleep"), scrcpy));
  const QString id = QStringLiteral("ADOPTTEST");
  const QString serial = QStringLiteral("adopt-test:5555");

  // A shell keeps the distinctive arguments; use python to retain argv without replacing it.
  QProcess existing;
  const QString python = QStandardPaths::findExecutable(QStringLiteral("python3"));
  if (python.isEmpty()) {
    QSKIP("python3 is required");
  }
  existing.start(
      python, {QStringLiteral("-c"), QStringLiteral("import time; time.sleep(300)"), scrcpy, QStringLiteral("-s"),
               serial, QStringLiteral("--window-title=") + scrcpyWindowTitle(id)}
  );
  QVERIFY(existing.waitForStarted(2000));
  auto cleanup = qScopeGuard([&]() {
    existing.kill();
    existing.waitForFinished(1000);
  });

  const auto previous = Settings::value(Settings::Gui::AndroidPhones);
  Settings::setValue(Settings::Gui::AndroidPhones, false);
  ServerConfig config;
  PhoneController controller(config);
  controller.m_bezelHelperFailed = true;
  controller.m_control.findWindow = false;
  auto &runtime = controller.runtimeFor(id);
  runtime.scrcpySerial = serial;
  runtime.state.phase = SessionPhase::Visible;
  DockGeometry dock;
  dock.video = QRect(10, 10, 300, 600);
  runtime.dock = dock;
  QTRY_COMPARE(controller.findRunningScrcpy(serial, id), existing.processId());
  controller.spawn(id, true, &dock);
  QCOMPARE(controller.runtimeFor(id).adoptedPid, existing.processId());
  QVERIFY(controller.runtimeFor(id).process == nullptr);
  controller.conceal(id);
  QVERIFY(existing.waitForFinished(3000) || existing.state() == QProcess::NotRunning);
  QTRY_COMPARE(controller.runtimeFor(id).adoptedPid, qint64(0));
  QCOMPARE(controller.runtimeFor(id).state.phase, SessionPhase::Idle);
  Settings::setValue(Settings::Gui::AndroidPhones, previous);
#endif
}

QTEST_MAIN(LayoutWorkspaceTests)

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

#include <QDir>
#include <QFile>
#include <QListWidget>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTemporaryFile>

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

  // Clicking the global checkbox hides idle, hover and loading indicators immediately.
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
    QVERIFY(controller.m_localEdgeBars.isEmpty());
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
  QVERIFY(controller.m_localEdgeBars.isEmpty());

  Settings::setValue(key, QVariant());
  QVERIFY(check->isChecked());
  Settings::setValue(Settings::Gui::AndroidPhones, previousPhones);
}

QTEST_MAIN(LayoutWorkspaceTests)

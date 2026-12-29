/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "LayoutClientsTests.h"

#include "common/Settings.h"
#include "deskflow/MonitorGeometry.h"
#include "gui/config/LayoutClients.h"
#include "gui/config/ServerConfig.h"
#include "gui/dialogs/ServerConfigDialog.h"
#include "gui/phone/PhoneController.h"
#include "gui/phone/PhoneTypes.h"
#include "gui/widgets/MonitorLayoutWidget.h"

#include <QApplication>

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QMouseEvent>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTest>
#include <QTranslator>
#include <cmath>

namespace {

void showFixedLayout(ServerConfigDialog &dialog)
{
  dialog.show();
  dialog.setWindowState(Qt::WindowNoState);
  dialog.resize(1400, 960);
  QApplication::processEvents();
}

QList<LayoutComputer> twoComputerLayout()
{
  LayoutComputer work;
  work.name = QStringLiteral("work");
  work.monitors.append({QStringLiteral("work"), 0, 0, 1920, 1080});
  LayoutComputer sp7;
  sp7.name = QStringLiteral("sp7");
  sp7.originX = 1920;
  sp7.monitors.append({QStringLiteral("sp7"), 0, 0, 2736, 1824});
  return {work, sp7};
}

QPushButton *saveButton(QWidget *dialog)
{
  const auto *box = dialog->findChild<QDialogButtonBox *>();
  return box == nullptr ? nullptr : box->button(QDialogButtonBox::Save);
}

bool dragPlacedComputer(QWidget *dialog, MonitorLayoutWidget *layout, const QString &name, const QPoint &delta)
{
  auto *tabs = dialog->findChild<QTabWidget *>();
  if (tabs == nullptr || layout == nullptr) {
    return false;
  }
  tabs->setCurrentWidget(layout);
  dialog->show();
  dialog->setWindowState(Qt::WindowNoState);
  dialog->resize(1400, 960);
  QApplication::processEvents();
  const QPoint start = layout->placedComputerCenter(name);
  if (!layout->rect().contains(start)) {
    return false;
  }
  const QPoint end = start + delta;
  QTest::mouseEvent(QTest::MousePress, layout, Qt::LeftButton, Qt::AltModifier, start);
  QTest::mouseEvent(QTest::MouseMove, layout, Qt::LeftButton, Qt::AltModifier, end);
  QTest::mouseEvent(QTest::MouseRelease, layout, Qt::LeftButton, Qt::AltModifier, end);
  QApplication::processEvents();
  return true;
}

int originXOf(const QList<LayoutComputer> &layout, const QString &name)
{
  for (const auto &computer : layout) {
    if (computer.name == name) {
      return computer.originX;
    }
  }
  return -1;
}

} // namespace

void LayoutClientsTests::initTestCase()
{
  QDir dir;
  QVERIFY(dir.mkpath(m_settingsPath));
  QFile::remove(m_settingsFile);
  Settings::setSettingsFile(m_settingsFile);
  Settings::setStateFile(m_stateFile);
}

void LayoutClientsTests::discoveryDiff()
{
  const auto found = deskflow::unplacedClients(
      {QStringLiteral("sp7"), QStringLiteral("sur3"), QStringLiteral("SP7")},
      {QStringLiteral("sp7"), QStringLiteral("dream"), QStringLiteral("work")},
      {QStringLiteral("sur3"), QStringLiteral("Work")}
  );
  QCOMPARE(found.size(), 2);
  QCOMPARE(found.at(0).name, QStringLiteral("dream"));
  QVERIFY(!found.at(0).connected);
  QVERIFY(found.at(0).reported);
  QCOMPARE(found.at(1).name, QStringLiteral("sp7"));
  QVERIFY(found.at(1).connected);
  QVERIFY(found.at(1).reported);
}

void LayoutClientsTests::internalAddAndDisableRoundTrip()
{
  ServerConfig config;
  const QList<LayoutMonitor> monitors{{QStringLiteral("sp7"), 0, 0, 2736, 1824}};
  const auto added =
      deskflow::addComputerToActiveLayout(false, QString(), &config, {}, QStringLiteral("sp7"), monitors);
  QVERIFY(added.ok);
  QCOMPARE(added.layout.size(), 1);
  QCOMPARE(added.layout.at(0).name, QStringLiteral("sp7"));
  QCOMPARE(added.layout.at(0).originX, 0);
  QCOMPARE(added.layout.at(0).monitors.at(0).width, 2736);
  QVERIFY(Settings::knownComputers().contains(QStringLiteral("sp7")));
  QVERIFY(!deskflow::isComputerDisabled(QStringLiteral("sp7")));

  ServerConfig loaded;
  QCOMPARE(loaded.monitorLayout().size(), 1);
  QCOMPARE(loaded.monitorLayout().at(0).name, QStringLiteral("sp7"));
  QCOMPARE(loaded.monitorLayout().at(0).monitors.at(0).height, 1824);
  QCOMPARE(loaded.monitorLayout().at(0).originX, 0);

  deskflow::setComputerDisabled(QStringLiteral("sp7"), true);
  QVERIFY(deskflow::isComputerDisabled(QStringLiteral("sp7")));
  QVERIFY(deskflow::isComputerDisabled(QStringLiteral("SP7")));
  ServerConfig stillThere;
  QCOMPARE(stillThere.monitorLayout().size(), 1);
  QCOMPARE(stillThere.monitorLayout().at(0).name, QStringLiteral("sp7"));
  QCOMPARE(stillThere.monitorLayout().at(0).originX, 0);
  QCOMPARE(stillThere.monitorLayout().at(0).monitors.at(0).width, 2736);

  deskflow::setComputerDisabled(QStringLiteral("sp7"), false);
  QVERIFY(!deskflow::isComputerDisabled(QStringLiteral("sp7")));
  QVERIFY(Settings::knownComputers().contains(QStringLiteral("sp7")));
  ServerConfig enabledAgain;
  QCOMPARE(enabledAgain.monitorLayout().at(0).name, QStringLiteral("sp7"));
}

void LayoutClientsTests::externalAddKeepsOneLayout()
{
  ServerConfig before;
  const auto beforeLayout = before.monitorLayout();

  const auto path = QStringLiteral("%1/server.conf").arg(m_settingsPath);
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  const auto original = QStringLiteral("section: links\n\twork:\n\t\tright = sur3\nend\n\nsection: options\nend\n");
  QCOMPARE(file.write(original.toUtf8()), static_cast<qint64>(original.toUtf8().size()));
  file.close();

  Settings::setValue(Settings::Computer::Name.arg(QStringLiteral("work")), QStringLiteral("work"));
  Settings::proxy().setValue(Settings::Computer::Name.arg(QStringLiteral("work")), QStringLiteral("work"));

  LayoutComputer work;
  work.name = QStringLiteral("work");
  work.monitors.append({QStringLiteral("eDP-1"), 0, 0, 1920, 1080});
  const QList<LayoutMonitor> sp7Monitors{{QStringLiteral("sp7"), 0, 0, 2736, 1824}};
  const auto added =
      deskflow::addComputerToActiveLayout(true, path, nullptr, {work}, QStringLiteral("sp7"), sp7Monitors);
  QVERIFY(added.ok);
  QCOMPARE(added.layout.size(), 2);
  QCOMPARE(added.layout.at(1).name, QStringLiteral("sp7"));
  QCOMPARE(added.layout.at(1).originX, 1920);

  QFile written(path);
  QVERIFY(written.open(QIODevice::ReadOnly));
  const auto text = QString::fromUtf8(written.readAll());
  written.close();
  QCOMPARE(text.count(QStringLiteral("section: layout")), 1);
  QVERIFY(text.contains(QStringLiteral("section: links")));
  QVERIFY(text.contains(QStringLiteral("right = sur3")));
  QVERIFY(text.contains(QStringLiteral("section: options")));
  QVERIFY(text.contains(QStringLiteral("sp7:")));
  QVERIFY(text.contains(QStringLiteral("2736, 1824")));
  QVERIFY(text.contains(QStringLiteral("work:")));
  QVERIFY(Settings::knownComputers().contains(QStringLiteral("sp7")));

  QFile backup(added.backupPath);
  QVERIFY(backup.open(QIODevice::ReadOnly));
  const auto backed = QString::fromUtf8(backup.readAll());
  backup.close();
  QCOMPARE(backed, original);

  const QList<LayoutMonitor> dreamMonitors{{QStringLiteral("dream"), 0, 0, 1920, 1080}};
  const auto again =
      deskflow::addComputerToActiveLayout(true, path, nullptr, added.layout, QStringLiteral("dream"), dreamMonitors);
  QVERIFY(again.ok);
  QFile second(path);
  QVERIFY(second.open(QIODevice::ReadOnly));
  const auto text2 = QString::fromUtf8(second.readAll());
  second.close();
  QCOMPARE(text2.count(QStringLiteral("section: layout")), 1);
  QVERIFY(text2.contains(QStringLiteral("dream:")));
  QVERIFY(text2.contains(QStringLiteral("sp7:")));
  QVERIFY(text2.contains(QStringLiteral("right = sur3")));
  QVERIFY(Settings::knownComputers().contains(QStringLiteral("dream")));

  ServerConfig after;
  QCOMPARE(after.monitorLayout(), beforeLayout);

  const auto rejected =
      deskflow::addComputerToActiveLayout(true, path, nullptr, again.layout, QStringLiteral("not a name"), {});
  QVERIFY(!rejected.ok);
  QCOMPARE(rejected.error, deskflow::LayoutWriteError::InvalidName);
}

void LayoutClientsTests::hotkeyTargetsFollowTheComputerTable()
{
  deskflow::setComputerDisabled(QStringLiteral("sp7"), true);
  const auto targets = deskflow::hotkeyTargetNames();
  QVERIFY(targets.contains(QStringLiteral("work")));
  QVERIFY(targets.contains(QStringLiteral("dream")));
  QVERIFY(!targets.contains(QStringLiteral("sp7")));
  deskflow::setComputerDisabled(QStringLiteral("sp7"), false);
  QVERIFY(deskflow::hotkeyTargetNames().contains(QStringLiteral("sp7")));
}

void LayoutClientsTests::movingOneComputerEnablesSave()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(Settings::Server::ExternalConfig, false);
  const auto placed = twoComputerLayout();

  ServerConfig internal;
  internal.setUseMonitorLayout(true);
  internal.setMonitorLayout(placed);
  internal.addClient(QStringLiteral("sp7"));
  const auto internalBefore = internal.monitorLayout();
  {
    ServerConfigDialog dialog(nullptr, internal);
    auto *layout = dialog.findChild<MonitorLayoutWidget *>();
    auto *save = saveButton(&dialog);
    QVERIFY(layout != nullptr);
    QVERIFY(save != nullptr);
    QVERIFY(!save->isEnabled());
    QVERIFY(dragPlacedComputer(&dialog, layout, QStringLiteral("sp7"), QPoint(160, 120)));
    QVERIFY(save->isEnabled());
    QVERIFY(originXOf(layout->layout(), QStringLiteral("sp7")) != 1920);
    QCOMPARE(internal.monitorLayout(), internalBefore);
    const auto movedX = originXOf(layout->layout(), QStringLiteral("sp7"));
    QTest::mouseClick(save, Qt::LeftButton);
    QCOMPARE(originXOf(internal.monitorLayout(), QStringLiteral("sp7")), movedX);
  }

  const auto path = QStringLiteral("%1/move-server.conf").arg(m_settingsPath);
  const auto original = QStringLiteral(
      "section: links\nend\n\nsection: layout\n"
      "\twork:\n\t\torigin = 0, 0\n\t\tmonitor = work, 0, 0, 1920, 1080\n"
      "\tsp7:\n\t\torigin = 1920, 0\n\t\tmonitor = sp7, 0, 0, 2736, 1824\n"
      "end\n"
  );
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  QCOMPARE(file.write(original.toUtf8()), static_cast<qint64>(original.toUtf8().size()));
  file.close();

  Settings::setValue(Settings::Server::ExternalConfig, true);
  Settings::setValue(Settings::Server::ExternalConfigFile, path);
  ServerConfig external;
  external.addClient(QStringLiteral("sp7"));
  const auto externalInternalLayout = external.monitorLayout();
  {
    ServerConfigDialog dialog(nullptr, external);
    auto *layout = dialog.findChild<MonitorLayoutWidget *>();
    auto *save = saveButton(&dialog);
    QVERIFY(layout != nullptr);
    QVERIFY(save != nullptr);
    QVERIFY(!save->isEnabled());
    QVERIFY(dragPlacedComputer(&dialog, layout, QStringLiteral("sp7"), QPoint(160, 120)));
    QVERIFY(save->isEnabled());
    QVERIFY(layout->hasPendingLayoutWrite());
    QVERIFY(originXOf(layout->layout(), QStringLiteral("sp7")) != 1920);
    QCOMPARE(external.monitorLayout(), externalInternalLayout);

    QFile untouched(path);
    QVERIFY(untouched.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(untouched.readAll()), original);
    untouched.close();

    QTest::mouseClick(save, Qt::LeftButton);
    QVERIFY(!layout->hasPendingLayoutWrite());
  }

  QFile written(path);
  QVERIFY(written.open(QIODevice::ReadOnly));
  const auto text = QString::fromUtf8(written.readAll());
  written.close();
  QCOMPARE(text.count(QStringLiteral("section: layout")), 1);
  QVERIFY(text.contains(QStringLiteral("section: links")));
  QVERIFY(!text.contains(QStringLiteral("origin = 1920, 0")));
  QVERIFY(text.contains(QStringLiteral("sp7:")));
  ServerConfig stillInternal;
  QCOMPARE(stillInternal.monitorLayout(), externalInternalLayout);

  Settings::setValue(Settings::Server::ExternalConfig, false);
}

void LayoutClientsTests::stackingOrderAndSave()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(Settings::Server::ExternalConfig, false);

  ServerConfig apart;
  apart.setUseMonitorLayout(true);
  apart.setMonitorLayout(twoComputerLayout());
  apart.addClient(QStringLiteral("sp7"));
  {
    ServerConfigDialog dialog(nullptr, apart);
    auto *layout = dialog.findChild<MonitorLayoutWidget *>();
    auto *tabs = dialog.findChild<QTabWidget *>();
    auto *front = dialog.findChild<QPushButton *>(QStringLiteral("stack-front"));
    QVERIFY(layout != nullptr);
    QVERIFY(tabs != nullptr);
    QVERIFY(front != nullptr);
    tabs->setCurrentWidget(layout);
    showFixedLayout(dialog);
    const QPoint sp7 = layout->placedComputerCenter(QStringLiteral("sp7"));
    QVERIFY(layout->rect().contains(sp7));
    QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, sp7);
    QVERIFY(!front->isEnabled());
    QVERIFY(!dialog.findChild<QPushButton *>(QStringLiteral("stack-back"))->isEnabled());
  }

  LayoutComputer work;
  work.name = QStringLiteral("work");
  work.z = 0;
  work.monitors.append({QStringLiteral("work"), 0, 0, 800, 600});
  LayoutComputer sp7;
  sp7.name = QStringLiteral("sp7");
  sp7.z = 1;
  sp7.monitors.append({QStringLiteral("sp7"), 0, 0, 800, 600});
  ServerConfig stacked;
  stacked.setUseMonitorLayout(true);
  stacked.setMonitorLayout({work, sp7});
  stacked.addClient(QStringLiteral("sp7"));
  const auto before = stacked.monitorLayout();
  {
    ServerConfigDialog dialog(nullptr, stacked);
    auto *layout = dialog.findChild<MonitorLayoutWidget *>();
    auto *tabs = dialog.findChild<QTabWidget *>();
    auto *front = dialog.findChild<QPushButton *>(QStringLiteral("stack-front"));
    auto *back = dialog.findChild<QPushButton *>(QStringLiteral("stack-back"));
    auto *save = saveButton(&dialog);
    QVERIFY(layout != nullptr);
    QVERIFY(front != nullptr);
    QVERIFY(back != nullptr);
    QVERIFY(save != nullptr);
    tabs->setCurrentWidget(layout);
    showFixedLayout(dialog);
    QVERIFY(!save->isEnabled());
    layout->update();
    QApplication::processEvents();
    const QRect sp7Chip = layout->stackRosterChip(QStringLiteral("sp7"));
    const QRect workChip = layout->stackRosterChip(QStringLiteral("work"));
    QVERIFY(sp7Chip.isValid());
    QVERIFY(workChip.isValid());
    QVERIFY(sp7Chip.top() < workChip.top());
    QVERIFY(layout->rect().contains(workChip.center()));
    QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, workChip.center());
    QApplication::processEvents();
    QVERIFY(front->isEnabled());
    const QPoint center = layout->placedComputerCenter(QStringLiteral("sp7"));
    QVERIFY(layout->rect().contains(center));
    QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, center);
    QApplication::processEvents();
    QVERIFY(front->isEnabled() == false);
    QVERIFY(back->isEnabled());
    QTest::mouseClick(back, Qt::LeftButton);
    QApplication::processEvents();
    int sp7Z = -1;
    int workZ = -1;
    for (const auto &computer : layout->layout()) {
      if (computer.name == QStringLiteral("sp7")) {
        sp7Z = computer.z;
      }
      if (computer.name == QStringLiteral("work")) {
        workZ = computer.z;
      }
    }
    QVERIFY(sp7Z < workZ);
    QVERIFY(save->isEnabled());
    QCOMPARE(stacked.monitorLayout(), before);
    QTest::mouseClick(save, Qt::LeftButton);
    QVERIFY(stacked.monitorLayout() != before);
  }

  const auto path = QStringLiteral("%1/stack-server.conf").arg(m_settingsPath);
  const auto original = QStringLiteral(
      "section: links\nend\n\nsection: layout\n"
      "\twork:\n\t\torigin = 0, 0\n\t\tz = 0\n\t\tmonitor = work, 0, 0, 800, 600\n"
      "\tsp7:\n\t\torigin = 0, 0\n\t\tz = 2\n\t\tmonitor = sp7, 0, 0, 800, 600\n"
      "end\n"
  );
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  QCOMPARE(file.write(original.toUtf8()), static_cast<qint64>(original.toUtf8().size()));
  file.close();
  Settings::setValue(Settings::Server::ExternalConfig, true);
  Settings::setValue(Settings::Server::ExternalConfigFile, path);
  ServerConfig external;
  external.addClient(QStringLiteral("sp7"));
  const auto internalSnapshot = external.monitorLayout();
  {
    ServerConfigDialog dialog(nullptr, external);
    auto *layout = dialog.findChild<MonitorLayoutWidget *>();
    auto *tabs = dialog.findChild<QTabWidget *>();
    auto *back = dialog.findChild<QPushButton *>(QStringLiteral("stack-back"));
    auto *save = saveButton(&dialog);
    QVERIFY(layout != nullptr);
    QVERIFY(back != nullptr);
    tabs->setCurrentWidget(layout);
    showFixedLayout(dialog);
    QVERIFY(!save->isEnabled());
    const QPoint center = layout->placedComputerCenter(QStringLiteral("sp7"));
    QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, center);
    QVERIFY(back->isEnabled());
    QTest::mouseClick(back, Qt::LeftButton);
    QVERIFY(layout->hasPendingLayoutWrite());
    QVERIFY(save->isEnabled());
    QFile untouched(path);
    QVERIFY(untouched.open(QIODevice::ReadOnly));
    QCOMPARE(QString::fromUtf8(untouched.readAll()), original);
    untouched.close();
    QCOMPARE(external.monitorLayout(), internalSnapshot);
    QTest::mouseClick(save, Qt::LeftButton);
    QVERIFY(!layout->hasPendingLayoutWrite());
  }
  QFile written(path);
  QVERIFY(written.open(QIODevice::ReadOnly));
  const auto text = QString::fromUtf8(written.readAll());
  written.close();
  QCOMPARE(text.count(QStringLiteral("section: layout")), 1);
  QVERIFY(text.contains(QStringLiteral("section: links")));
  QVERIFY(text.contains(QStringLiteral("z = 0")));
  QVERIFY(text.contains(QStringLiteral("z = 1")));
  QVERIFY(!text.contains(QStringLiteral("z = 2")));
  ServerConfig stillInternal;
  QCOMPARE(stillInternal.monitorLayout(), internalSnapshot);
  Settings::setValue(Settings::Server::ExternalConfig, false);
}

void LayoutClientsTests::serverDialogOpensMaximized()
{
  ServerConfig config;
  ServerConfigDialog dialog(nullptr, config);
  QVERIFY(dialog.windowState().testFlag(Qt::WindowMaximized));
  dialog.show();
  QApplication::processEvents();
  QVERIFY(dialog.isMaximized());
}

void sendMove(QWidget *widget, const QPoint &pos)
{
  QMouseEvent move(
      QEvent::MouseMove, QPointF(pos), widget->mapToGlobal(pos), Qt::NoButton, Qt::NoButton, Qt::NoModifier
  );
  QApplication::sendEvent(widget, &move);
  QApplication::processEvents();
}

void LayoutClientsTests::stackHoverStaysOnTheFrame()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  QList<LayoutComputer> stacked;
  LayoutComputer sp7;
  sp7.name = QStringLiteral("sp7");
  sp7.z = 2;
  sp7.monitors.append({QStringLiteral("sp7"), 0, 0, 3840, 2160});
  LayoutComputer sur3;
  sur3.name = QStringLiteral("sur3");
  sur3.z = 1;
  sur3.monitors.append({QStringLiteral("sur3"), 0, 0, 2560, 1440});
  LayoutComputer dream;
  dream.name = QStringLiteral("dream");
  dream.z = 0;
  dream.monitors.append({QStringLiteral("dream"), 0, 0, 1920, 1080});
  stacked.append(sp7);
  stacked.append(sur3);
  stacked.append(dream);
  ServerConfig config;
  config.setMonitorLayout(stacked);
  config.setUseMonitorLayout(true);
  MonitorLayoutWidget widget(config);
  widget.resize(1600, 960);
  widget.show();
  QApplication::processEvents();

  const QRect screen = widget.placedMonitorRect(QStringLiteral("sp7"));
  QVERIFY(screen.width() > 400);
  QVERIFY(screen.height() > 240);
  // Below the computer name. The larger layout font makes the title reach the old (16, 16) sample.
  const QPoint corner = screen.topLeft() + QPoint(16, (std::max)(48, screen.height() / 4));
  const QPoint other = screen.topRight() + QPoint(-16, 40);
  QVERIFY(screen.contains(corner));
  QVERIFY(screen.contains(other));

  QImage idle(widget.size(), QImage::Format_ARGB32_Premultiplied);
  idle.fill(Qt::white);
  widget.render(&idle);
  const QColor idleFrame = idle.pixelColor(corner);

  sendMove(&widget, corner);
  const QRect front = widget.stackFanCard(QStringLiteral("sp7"));
  const QRect middle = widget.stackFanCard(QStringLiteral("sur3"));
  const QRect back = widget.stackFanCard(QStringLiteral("dream"));
  QVERIFY(front.isValid());
  QVERIFY(middle.isValid());
  QVERIFY(back.isValid());
  const QPoint fanCenter = front.united(middle).united(back).center();
  QVERIFY(std::abs(fanCenter.x() - screen.center().x()) <= 2);
  QVERIFY(std::abs(fanCenter.y() - screen.center().y()) <= 2);
  QVERIFY(std::hypot(fanCenter.x() - corner.x(), fanCenter.y() - corner.y()) > 80.0);

  sendMove(&widget, other);
  QCOMPARE(widget.stackFanCard(QStringLiteral("sp7")), front);
  QCOMPARE(widget.stackFanCard(QStringLiteral("sur3")), middle);
  QCOMPARE(widget.stackFanCard(QStringLiteral("dream")), back);

  QImage hovered(widget.size(), QImage::Format_ARGB32_Premultiplied);
  hovered.fill(Qt::white);
  widget.render(&hovered);
  const QColor hoverFrame = hovered.pixelColor(corner);
  const int drift = std::abs(idleFrame.red() - hoverFrame.red()) + std::abs(idleFrame.green() - hoverFrame.green()) +
                    std::abs(idleFrame.blue() - hoverFrame.blue());
  QVERIFY(drift < 24);
  QVERIFY(hoverFrame.lightness() < 180);
}

void LayoutClientsTests::renderPreview()
{
  const auto directory = qEnvironmentVariable("DESKFLOW_LAYOUT_PREVIEW");
  if (directory.isEmpty()) {
    return;
  }
  QDir().mkpath(directory);

  QTranslator translator;
  const auto qm = qEnvironmentVariable("DESKFLOW_LAYOUT_PREVIEW_QM");
  if (!qm.isEmpty()) {
    QVERIFY(translator.load(qm));
    QApplication::installTranslator(&translator);
  }

  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(QStringLiteral("internalConfig/reportedGeometry/sp7"), QStringLiteral("sp7,0,0,2736,1824"));
  Settings::setValue(Settings::InternalConfig::ConnectedClients, QStringList{QStringLiteral("sp7")});
  Settings::proxy().setValue(
      QStringLiteral("internalConfig/reportedGeometry/sp7"), QStringLiteral("sp7,0,0,2736,1824")
  );
  Settings::proxy().setValue(Settings::InternalConfig::ConnectedClients, QStringList{QStringLiteral("sp7")});
  deskflow::setComputerDisabled(QStringLiteral("dream"), true);

  ServerConfig config;
  QList<LayoutComputer> layout;
  LayoutComputer work;
  work.name = QStringLiteral("work");
  work.monitors.append({QStringLiteral("HDMI-1"), 0, 0, 1080, 1920});
  work.monitors.append({QStringLiteral("eDP-1"), 1080, 0, 1920, 1080});
  layout.append(work);
  LayoutComputer sur3;
  sur3.name = QStringLiteral("sur3");
  sur3.originX = -2160;
  sur3.monitors.append({QStringLiteral("sur3"), 0, 0, 2160, 1440});
  layout.append(sur3);
  LayoutComputer dream;
  dream.name = QStringLiteral("dream");
  dream.originX = 3000;
  dream.monitors.append({QStringLiteral("dream"), 0, 0, 1920, 1080});
  layout.append(dream);
  config.setMonitorLayout(layout);
  config.setUseMonitorLayout(true);

  MonitorLayoutWidget widget(config);
  widget.resize(1600, 960);
  widget.show();
  QApplication::processEvents();
  QImage image(widget.size(), QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::white);
  widget.render(&image);
  QVERIFY(!image.isNull());
  const auto fileName =
      qm.isEmpty() ? QStringLiteral("monitor-layout-discovery.png") : QStringLiteral("monitor-layout-discovery-zh.png");
  QVERIFY(image.save(QStringLiteral("%1/%2").arg(directory, fileName)));

  if (!qm.isEmpty()) {
    return;
  }
  QList<LayoutComputer> stacked;
  LayoutComputer sp7;
  sp7.name = QStringLiteral("sp7");
  sp7.z = 2;
  sp7.monitors.append({QStringLiteral("sp7"), 0, 0, 3840, 2160});
  LayoutComputer sur3Stack;
  sur3Stack.name = QStringLiteral("sur3");
  sur3Stack.z = 1;
  sur3Stack.monitors.append({QStringLiteral("sur3"), 0, 0, 2560, 1440});
  LayoutComputer dreamStack;
  dreamStack.name = QStringLiteral("dream");
  dreamStack.z = 0;
  dreamStack.monitors.append({QStringLiteral("dream"), 0, 0, 1920, 1080});
  stacked.append(sp7);
  stacked.append(sur3Stack);
  stacked.append(dreamStack);
  ServerConfig stackConfig;
  stackConfig.setMonitorLayout(stacked);
  stackConfig.setUseMonitorLayout(true);
  MonitorLayoutWidget stackWidget(stackConfig);
  stackWidget.resize(1600, 960);
  stackWidget.show();
  QApplication::processEvents();
  QImage idle(stackWidget.size(), QImage::Format_ARGB32_Premultiplied);
  idle.fill(Qt::white);
  stackWidget.render(&idle);
  QVERIFY(idle.save(QStringLiteral("%1/stack-idle.png").arg(directory)));

  const QRect screen = stackWidget.placedMonitorRect(QStringLiteral("sp7"));
  const QPoint hover = screen.topLeft() + QPoint(24, 24);
  sendMove(&stackWidget, hover);
  QImage fanned(stackWidget.size(), QImage::Format_ARGB32_Premultiplied);
  fanned.fill(Qt::white);
  stackWidget.render(&fanned);
  QVERIFY(fanned.save(QStringLiteral("%1/stack-hover.png").arg(directory)));
}

void LayoutClientsTests::separateModeRoundTrip()
{
  const auto text = QStringLiteral(
      "section: layout\n"
      "\twork:\n"
      "\t\torigin = 0, 0\n"
      "\t\tmonitor = work, 0, 0, 2000, 800\n"
      "\tclient:\n"
      "\t\torigin = 0, 0\n"
      "\t\tmode = separate\n"
      "\t\tmonitor = panelA, 0, 0, 800, 600\n"
      "\t\tmonitor = panelB, 800, 0, 800, 600\n"
      "\t\tplace = panelA, -800, 100\n"
      "\t\tplace = panelB, 2000, 200\n"
      "end\n"
  );
  const auto parsed = deskflow::parseLayoutSection(text);
  QCOMPARE(parsed.size(), 2);
  QVERIFY(!parsed.at(0).separated);
  QVERIFY(!parsed.at(0).monitors.at(0).hasPlace);
  QVERIFY(parsed.at(1).separated);
  QVERIFY(parsed.at(1).monitors.at(0).hasPlace);
  QCOMPARE(parsed.at(1).monitors.at(0).placeX, -800);
  QCOMPARE(parsed.at(1).monitors.at(0).placeY, 100);
  QCOMPARE(parsed.at(1).monitors.at(1).placeX, 2000);
  QCOMPARE(parsed.at(1).monitors.at(1).placeY, 200);
  QCOMPARE(layoutMonitorRect(parsed.at(1), parsed.at(1).monitors.at(0)), QRect(-800, 100, 800, 600));
  QCOMPARE(layoutMonitorRect(parsed.at(1), parsed.at(1).monitors.at(1)), QRect(2000, 200, 800, 600));

  const auto legacy = deskflow::parseLayoutSection(
      QStringLiteral("section: layout\n\tclient:\n\t\torigin = 5, 6\n\t\tmonitor = a, 0, 0, 10, 10\nend\n")
  );
  QCOMPARE(legacy.size(), 1);
  QVERIFY(!legacy.at(0).separated);
  QVERIFY(!legacy.at(0).monitors.at(0).hasPlace);
  QCOMPARE(layoutMonitorRect(legacy.at(0), legacy.at(0).monitors.at(0)), QRect(5, 6, 10, 10));

  const auto written = deskflow::replaceLayoutSection(text, parsed);
  const auto again = deskflow::parseLayoutSection(written);
  QCOMPARE(again, parsed);
  QVERIFY(written.contains(QStringLiteral("mode = separate")));
  QVERIFY(written.contains(QStringLiteral("place = panelA, -800, 100")));
  QVERIFY(!written.contains(QStringLiteral("mode = group")));

  // Switching the flag off restores the operating-system arrangement and keeps the places.
  auto grouped = parsed;
  grouped[1].separated = false;
  QCOMPARE(layoutMonitorRect(grouped.at(1), grouped.at(1).monitors.at(0)), QRect(0, 0, 800, 600));
  QCOMPARE(layoutMonitorRect(grouped.at(1), grouped.at(1).monitors.at(1)), QRect(800, 0, 800, 600));
  QVERIFY(grouped.at(1).monitors.at(0).hasPlace);
  grouped[1].separated = true;
  QCOMPARE(layoutMonitorRect(grouped.at(1), grouped.at(1).monitors.at(0)), QRect(-800, 100, 800, 600));

  ServerConfig config;
  config.setUseMonitorLayout(true);
  config.setMonitorLayout(parsed);
  deskflow::saveInternalMonitorLayout(config);
  ServerConfig loaded;
  QCOMPARE(loaded.useMonitorLayout(), true);
  QCOMPARE(loaded.monitorLayout(), parsed);
  QVERIFY(loaded.monitorLayout().at(1).separated);
  QCOMPARE(loaded.monitorLayout().at(1).monitors.at(1).placeY, 200);
}

void LayoutClientsTests::separateToggleAndSnapControl()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::proxy().setValue(Settings::Core::ComputerName, QStringLiteral("work"));

  LayoutComputer work;
  work.name = QStringLiteral("work");
  work.monitors.append({QStringLiteral("work"), 0, 0, 200, 100});
  LayoutComputer client;
  client.name = QStringLiteral("client");
  client.originX = 200;
  client.monitors.append({QStringLiteral("a"), 0, 0, 80, 60});
  client.monitors.append({QStringLiteral("b"), 80, 0, 80, 60});

  ServerConfig config;
  config.setUseMonitorLayout(true);
  config.setMonitorLayout({work, client});
  MonitorLayoutWidget widget(config);
  widget.resize(1500, 900);
  widget.show();
  QApplication::processEvents();

  QVERIFY(widget.findChild<QCheckBox *>(QStringLiteral("place-separately")) == nullptr);
  QVERIFY(!widget.lockIconRect(QStringLiteral("work"), 0).isValid());
  QVERIFY(widget.lockIconToolTip(QStringLiteral("work")).isEmpty());

  const QRect lockedIcon = widget.lockIconRect(QStringLiteral("client"), 0);
  QVERIFY(lockedIcon.isValid());
  QVERIFY(widget.rect().contains(lockedIcon.center()));
  QCOMPARE(
      widget.lockIconToolTip(QStringLiteral("client")),
      QStringLiteral("Screens are locked together. Click to unlock and drag each screen on its own.")
  );

  // A point on the screen but outside the icon selects the client and does not unlock it.
  const QPoint clientPoint = widget.placedComputerCenter(QStringLiteral("client"));
  QVERIFY(widget.rect().contains(clientPoint));
  QVERIFY(!lockedIcon.contains(clientPoint));
  QTest::mouseClick(&widget, Qt::LeftButton, Qt::NoModifier, clientPoint);
  QApplication::processEvents();
  QVERIFY(!widget.layout().at(1).separated);

  const int originBefore = widget.layout().at(1).originX;
  // Selecting the client rewrites the origin row, which can change the controls
  // height and move the painted lock. Click the icon where it is now.
  const QRect iconAfterSelect = widget.lockIconRect(QStringLiteral("client"), 0);
  QVERIFY(iconAfterSelect.isValid());
  QVERIFY(widget.rect().contains(iconAfterSelect.center()));
  QTest::mouseClick(&widget, Qt::LeftButton, Qt::NoModifier, iconAfterSelect.center());
  QApplication::processEvents();

  const auto separated = widget.layout();
  QCOMPARE(separated.size(), 2);
  QVERIFY(separated.at(1).separated);
  QCOMPARE(separated.at(1).originX, originBefore);
  QVERIFY(separated.at(1).monitors.at(0).hasPlace);
  QCOMPARE(separated.at(1).monitors.at(0).placeX, 200);
  QCOMPARE(separated.at(1).monitors.at(0).placeY, 0);
  QCOMPARE(separated.at(1).monitors.at(1).placeX, 280);
  QCOMPARE(separated.at(1).monitors.at(1).placeY, 0);
  QCOMPARE(
      widget.lockIconToolTip(QStringLiteral("client")),
      QStringLiteral("Screens are unlocked. Click to lock them back into this client's own arrangement.")
  );

  QSpinBox *originX = nullptr;
  for (auto *box : widget.findChildren<QSpinBox *>()) {
    if (box->prefix() == QStringLiteral("X ")) {
      originX = box;
    }
  }
  QVERIFY(originX != nullptr);
  QVERIFY(originX->isEnabled());
  originX->setValue(-40);
  QApplication::processEvents();
  QCOMPARE(widget.layout().at(1).monitors.at(0).placeX, -40);
  QCOMPARE(widget.layout().at(1).originX, 200);

  const QRect unlockedIcon = widget.lockIconRect(QStringLiteral("client"), 0);
  QVERIFY(unlockedIcon.isValid());
  QTest::mouseClick(&widget, Qt::LeftButton, Qt::NoModifier, unlockedIcon.center());
  QApplication::processEvents();
  QVERIFY(!widget.layout().at(1).separated);
  QCOMPARE(layoutMonitorRect(widget.layout().at(1), widget.layout().at(1).monitors.at(0)), QRect(200, 0, 80, 60));
  QCOMPARE(layoutMonitorRect(widget.layout().at(1), widget.layout().at(1).monitors.at(1)), QRect(280, 0, 80, 60));
  QVERIFY(widget.layout().at(1).monitors.at(0).hasPlace);
  QCOMPARE(widget.layout().at(1).monitors.at(0).placeX, -40);
  QCOMPARE(
      widget.lockIconToolTip(QStringLiteral("client")),
      QStringLiteral("Screens are locked together. Click to unlock and drag each screen on its own.")
  );

  const QRect relockedIcon = widget.lockIconRect(QStringLiteral("client"), 0);
  QTest::mouseClick(&widget, Qt::LeftButton, Qt::NoModifier, relockedIcon.center());
  QApplication::processEvents();
  QVERIFY(widget.layout().at(1).separated);
  QCOMPARE(layoutMonitorRect(widget.layout().at(1), widget.layout().at(1).monitors.at(0)), QRect(-40, 0, 80, 60));
  // The second press of a double-click must not lock the screens again.
  const QRect separatedIcon = widget.lockIconRect(QStringLiteral("client"), 0);
  QVERIFY(separatedIcon.isValid());
  QTest::mouseDClick(&widget, Qt::LeftButton, Qt::NoModifier, separatedIcon.center());
  QApplication::processEvents();
  QVERIFY(widget.layout().at(1).separated);
  QCOMPARE(widget.layout().at(1).monitors.at(1).placeX, 280);

  auto *snap = widget.findChild<QSpinBox *>(QStringLiteral("snap-screen-pixels"));
  QVERIFY(snap != nullptr);
  QCOMPARE(snap->value(), deskflow::kDefaultSnapScreenPixels);
  snap->setValue(4);
  QCOMPARE(Settings::value(Settings::InternalConfig::SnapScreenPixels).toInt(), 4);
  QCOMPARE(deskflow::snapThresholdForScale(4, 1.0), 4);
  snap->setValue(deskflow::kDefaultSnapScreenPixels);

  auto *font = widget.findChild<QSpinBox *>(QStringLiteral("layout-font-size"));
  QVERIFY(font != nullptr);
  QCOMPARE(font->value(), 14);
  QCOMPARE(widget.layoutFontPointSize(), 14);
  font->setValue(18);
  QCOMPARE(widget.layoutFontPointSize(), 18);
  QCOMPARE(Settings::value(Settings::InternalConfig::LayoutFontSize).toInt(), 18);
  MonitorLayoutWidget restored(config);
  QCOMPARE(restored.layoutFontPointSize(), 18);
  font->setValue(14);
  QCOMPARE(Settings::value(Settings::InternalConfig::LayoutFontSize).toInt(), 14);
}

void LayoutClientsTests::reportedGeometryKeepsPlaces()
{
  const LayoutMonitor saved{QStringLiteral("panelA"), 0, 0, 800, 600, true, -800, 100};
  const LayoutMonitor reported{QStringLiteral("panelA"), 10, 20, 801, 601};
  const auto merged = deskflow::mergeReportedMonitors({saved}, {reported});
  QCOMPARE(merged.size(), 1);
  QCOMPARE(merged.at(0).x, 10);
  QCOMPARE(merged.at(0).y, 20);
  QCOMPARE(merged.at(0).width, 801);
  QCOMPARE(merged.at(0).height, 601);
  QVERIFY(merged.at(0).hasPlace);
  QCOMPARE(merged.at(0).placeX, -800);
  QCOMPARE(merged.at(0).placeY, 100);

  const auto fresh = deskflow::mergeReportedMonitors({}, {reported});
  QVERIFY(!fresh.at(0).hasPlace);
}

void LayoutClientsTests::placeholderReportedGeometryIsIgnored()
{
  QVERIFY(deskflow::parseMonitorBody(QStringLiteral(",0,0,1,1")).isEmpty());
  QVERIFY(deskflow::isPlaceholderMonitorBody(QStringLiteral(",0,0,1,1")));
  QVERIFY(deskflow::isPlaceholderMonitor(deskflow::MonitorRect{"", 0, 0, 1, 1}));
  QVERIFY(!deskflow::hasUsableMonitors({deskflow::MonitorRect{"", 0, 0, 1, 1}}));

  const QString valid = QStringLiteral(
      "output-4,0,0,1080,1920;output-3,1080,192,3072,1728;output-2,1709,1920,1920,1080;output-1,4152,840,1920,1080"
  );
  QCOMPARE(deskflow::parseMonitorBody(valid).size(), 4);
  QCOMPARE(deskflow::usableReportedGeometryBody(QStringLiteral(",0,0,1,1"), valid), valid);
  QCOMPARE(deskflow::usableReportedGeometryBody(valid, QStringLiteral(",0,0,1,1")), valid);

  Settings::setValue(QStringLiteral("internalConfig/reportedGeometry/work"), valid);
  const auto kept = deskflow::usableReportedGeometryBody(
      QStringLiteral(",0,0,1,1"), Settings::value(QStringLiteral("internalConfig/reportedGeometry/work")).toString()
  );
  QCOMPARE(kept, valid);
  if (!deskflow::isPlaceholderMonitorBody(QStringLiteral(",0,0,1,1"))) {
    Settings::setValue(QStringLiteral("internalConfig/reportedGeometry/work"), QStringLiteral(",0,0,1,1"));
  }
  QCOMPARE(Settings::value(QStringLiteral("internalConfig/reportedGeometry/work")).toString(), valid);
  Settings::setValue(QStringLiteral("internalConfig/reportedGeometry/work"), QString());
}

void LayoutClientsTests::externalConfigLoaderIgnoresStaleInternalLayout()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(Settings::Server::ExternalConfig, true);
  const auto externalPath = QStringLiteral("%1/deskflow-server.conf").arg(m_settingsPath);
  Settings::setValue(Settings::Server::ExternalConfigFile, externalPath);
  Settings::setValue(
      QStringLiteral("internalConfig/reportedGeometry/work"),
      QStringLiteral(
          "output-4,0,0,1080,1920;output-3,1080,192,3072,1728;output-2,1709,1920,1920,1080;output-1,4152,840,1920,1080"
      )
  );

  QFile external(externalPath);
  QVERIFY(external.open(QIODevice::WriteOnly | QIODevice::Truncate));
  external.write(
      "section: layout\n"
      "\twork:\n"
      "\t\torigin = 0, 0\n"
      "\t\tmonitor = output-4, 0, 0, 1080, 1920\n"
      "\t\tmonitor = output-3, 1080, 192, 3072, 1728\n"
      "\t\tmonitor = output-2, 1709, 1920, 1920, 1080\n"
      "\t\tmonitor = output-1, 4152, 840, 1920, 1080\n"
      "\tdream:\n"
      "\t\torigin = 6072, 840\n"
      "\t\tmonitor = dream, 0, 0, 1920, 1080\n"
      "end\n"
  );
  external.close();

  ServerConfig config;
  LayoutComputer staleWork;
  staleWork.name = QStringLiteral("work");
  staleWork.monitors.append({QStringLiteral("output-3"), 1080, 192, 3072, 1728});
  staleWork.monitors.append({QStringLiteral("output-1"), 4152, 564, 1920, 1080});
  LayoutComputer staleDream;
  staleDream.name = QStringLiteral("dream");
  staleDream.originX = 4155;
  staleDream.originY = -516;
  staleDream.monitors.append({QStringLiteral("dream"), 0, 0, 1920, 1080});
  config.setMonitorLayout({staleWork, staleDream});

  const auto loaded = deskflow::loadActiveMonitorLayout(config);
  QVERIFY(loaded.ok);
  QCOMPARE(loaded.layout.size(), 2);
  const LayoutComputer *work = nullptr;
  const LayoutComputer *dream = nullptr;
  for (const auto &computer : loaded.layout) {
    if (computer.name == QLatin1String("work")) {
      work = &computer;
    } else if (computer.name == QLatin1String("dream")) {
      dream = &computer;
    }
  }
  QVERIFY(work != nullptr);
  QVERIFY(dream != nullptr);
  QCOMPARE(dream->originX, 6072);
  QCOMPARE(dream->originY, 840);
  const LayoutMonitor *dell = nullptr;
  for (const auto &monitor : work->monitors) {
    if (monitor.name == QLatin1String("output-1")) {
      dell = &monitor;
    }
  }
  QVERIFY(dell != nullptr);
  QCOMPARE(dell->y, 840);

  QList<deskflow::phone::LayoutScreen> screens;
  for (const auto &computer : loaded.layout) {
    const bool local = computer.name.compare(QStringLiteral("work"), Qt::CaseInsensitive) == 0;
    for (const auto &monitor : computer.monitors) {
      auto screen = deskflow::phone::layoutScreenFromMonitor(
          computer.name, local, computer.originX, computer.originY, monitor.name,
          QRect(monitor.x, monitor.y, monitor.width, monitor.height), layoutMonitorRect(computer, monitor)
      );
      screen.online = true;
      screens.append(screen);
    }
  }
  deskflow::phone::PhoneLayoutItem phone;
  phone.id = QStringLiteral("R5CWB21DYYX");
  phone.placed = true;
  phone.online = true;
  phone.originX = 4152;
  phone.originY = -1440;
  phone.width = 1080;
  phone.height = 2280;
  const auto edges = deskflow::phone::hotEdges(screens, {phone});
  const deskflow::phone::HotEdge *samsungRight = nullptr;
  const deskflow::phone::HotEdge *dellTop = nullptr;
  for (const auto &edge : edges) {
    if (edge.monitorName == QLatin1String("output-3") && edge.side == deskflow::phone::ScreenEdge::Right) {
      samsungRight = &edge;
    }
    if (edge.monitorName == QLatin1String("output-1") && edge.side == deskflow::phone::ScreenEdge::Top) {
      dellTop = &edge;
    }
  }
  QVERIFY(samsungRight != nullptr);
  QCOMPARE(samsungRight->alongBegin, 192);
  QCOMPARE(samsungRight->alongEnd, 840);
  QVERIFY(dellTop != nullptr);
  QCOMPARE(dellTop->edgePosition, 840);
  QCOMPARE(dellTop->alongBegin, 4152);
  QCOMPARE(dellTop->alongEnd, 5232);

  MonitorLayoutWidget widget(config);
  deskflow::phone::PhoneController controller(config);
  controller.bind(&widget);
  widget.close();
  const auto afterClose = deskflow::loadActiveMonitorLayout(config);
  QVERIFY(afterClose.ok);
  QCOMPARE(afterClose.layout.size(), 2);

  QFile::remove(externalPath);
  const auto failed = deskflow::loadActiveMonitorLayout(config);
  QVERIFY(!failed.ok);
  Settings::setValue(Settings::Server::ExternalConfig, false);
  Settings::setValue(Settings::Server::ExternalConfigFile, QString());
  Settings::setValue(QStringLiteral("internalConfig/reportedGeometry/work"), QString());
}

QTEST_MAIN(LayoutClientsTests)

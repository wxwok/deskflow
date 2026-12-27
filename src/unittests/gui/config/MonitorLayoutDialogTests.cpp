/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "MonitorLayoutDialogTests.h"

#include "common/Settings.h"
#include "gui/config/ServerConfig.h"
#include "gui/dialogs/MonitorLayoutDialog.h"
#include "gui/widgets/MonitorLayoutWidget.h"

#include "gui/phone/PhoneTypes.h"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QSignalSpy>
#include <QSpinBox>
#include <QTabWidget>
#include <QTest>
#include <QToolButton>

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

QList<LayoutComputer> twoScreenClientLayout()
{
  auto layout = twoComputerLayout();
  layout[1].monitors = {
      {QStringLiteral("a"), 0, 0, 80, 60},
      {QStringLiteral("b"), 80, 0, 80, 60},
  };
  return layout;
}

void showDialog(MonitorLayoutDialog &dialog)
{
  dialog.show();
  dialog.setWindowState(Qt::WindowNoState);
  dialog.resize(1200, 900);
  QApplication::processEvents();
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

bool dragPlacedComputer(
    MonitorLayoutDialog &dialog, MonitorLayoutWidget *layout, const QString &name, const QPoint &delta
)
{
  if (layout == nullptr) {
    return false;
  }
  showDialog(dialog);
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

} // namespace

void MonitorLayoutDialogTests::initTestCase()
{
  QDir dir;
  QVERIFY(dir.mkpath(m_settingsPath));
  QFile::remove(m_settingsFile);
  Settings::setSettingsFile(m_settingsFile);
  Settings::setStateFile(m_stateFile);
}

void MonitorLayoutDialogTests::standaloneWindowShowsMasterLayoutPage()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(Settings::Server::ExternalConfig, false);

  ServerConfig config;
  config.setUseMonitorLayout(true);
  config.setMonitorLayout(twoScreenClientLayout());

  MonitorLayoutDialog dialog(config);
  QCOMPARE(dialog.windowTitle(), QStringLiteral("Monitor layout"));
  QVERIFY(dialog.findChild<QTabWidget *>() == nullptr);

  auto *layout = dialog.layoutWidget();
  QVERIFY(layout != nullptr);
  showDialog(dialog);

  QVERIFY(layout->findChild<QCheckBox *>(QStringLiteral("place-separately")) == nullptr);
  QVERIFY(layout->findChild<QSpinBox *>(QStringLiteral("snap-screen-pixels")) != nullptr);
  QVERIFY(layout->findChild<QSpinBox *>(QStringLiteral("layout-font-size")) != nullptr);
  QCOMPARE(layout->layoutFontPointSize(), 14);

  QVERIFY(!layout->lockIconRect(QStringLiteral("work"), 0).isValid());
  const QRect lockedIcon = layout->lockIconRect(QStringLiteral("client"), 0);
  QVERIFY(lockedIcon.isValid());
  QCOMPARE(
      layout->lockIconToolTip(QStringLiteral("client")),
      QStringLiteral("Screens are locked together. Click to unlock and drag each screen on its own.")
  );
}

void MonitorLayoutDialogTests::movingAComputerSavesTheInternalLayout()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(Settings::Server::ExternalConfig, false);

  ServerConfig config;
  config.setUseMonitorLayout(true);
  config.setMonitorLayout(twoComputerLayout());
  const int originBefore = originXOf(config.monitorLayout(), QStringLiteral("client"));

  MonitorLayoutDialog dialog(config);
  auto *layout = dialog.layoutWidget();
  QVERIFY(layout != nullptr);
  QVERIFY(dragPlacedComputer(dialog, layout, QStringLiteral("client"), QPoint(160, 120)));
  QVERIFY(originXOf(layout->layout(), QStringLiteral("client")) != originBefore);
  QCOMPARE(
      originXOf(config.monitorLayout(), QStringLiteral("client")), originXOf(layout->layout(), QStringLiteral("client"))
  );

  ServerConfig loaded;
  QCOMPARE(
      originXOf(loaded.monitorLayout(), QStringLiteral("client")), originXOf(layout->layout(), QStringLiteral("client"))
  );
}

void MonitorLayoutDialogTests::unlockingAClientSavesSeparatePlaces()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(Settings::Server::ExternalConfig, false);

  ServerConfig config;
  config.setUseMonitorLayout(true);
  config.setMonitorLayout(twoScreenClientLayout());

  MonitorLayoutDialog dialog(config);
  auto *layout = dialog.layoutWidget();
  QVERIFY(layout != nullptr);
  showDialog(dialog);

  const QRect lockedIcon = layout->lockIconRect(QStringLiteral("client"), 0);
  QVERIFY(lockedIcon.isValid());
  const QRect clientRect = layout->placedMonitorRect(QStringLiteral("client"));
  QVERIFY(clientRect.isValid());
  const QPoint clientPoint = clientRect.topLeft() + QPoint(8, 8);
  QVERIFY(layout->rect().contains(clientPoint));
  QVERIFY(!lockedIcon.contains(clientPoint));
  QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, clientPoint);
  QApplication::processEvents();
  QVERIFY(!layout->layout().at(1).separated);

  const QRect iconAfterSelect = layout->lockIconRect(QStringLiteral("client"), 0);
  QVERIFY(iconAfterSelect.isValid());
  QTest::mouseClick(layout, Qt::LeftButton, Qt::NoModifier, iconAfterSelect.center());
  QApplication::processEvents();

  QVERIFY(layout->layout().at(1).separated);
  QVERIFY(config.monitorLayout().at(1).separated);
  QVERIFY(config.monitorLayout().at(1).monitors.at(0).hasPlace);

  ServerConfig loaded;
  QVERIFY(loaded.monitorLayout().at(1).separated);
  QVERIFY(loaded.monitorLayout().at(1).monitors.at(0).hasPlace);
  QCOMPARE(
      layout->lockIconToolTip(QStringLiteral("client")),
      QStringLiteral("Screens are unlocked. Click to lock them back into this client's own arrangement.")
  );
}

void MonitorLayoutDialogTests::externalMoveWritesTheConfigFile()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  const auto path = QStringLiteral("%1/server.conf").arg(m_settingsPath);
  const auto original = QStringLiteral(
      "section: links\nend\n\nsection: layout\n"
      "\twork:\n\t\torigin = 0, 0\n\t\tmonitor = work, 0, 0, 1920, 1080\n"
      "\tclient:\n\t\torigin = 1920, 0\n\t\tmonitor = client, 0, 0, 2736, 1824\n"
      "end\n"
  );
  QFile file(path);
  QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
  QCOMPARE(file.write(original.toUtf8()), static_cast<qint64>(original.toUtf8().size()));
  file.close();

  Settings::setValue(Settings::Server::ExternalConfig, true);
  Settings::setValue(Settings::Server::ExternalConfigFile, path);

  ServerConfig config;
  MonitorLayoutDialog dialog(config);
  auto *layout = dialog.layoutWidget();
  QVERIFY(layout != nullptr);
  QVERIFY(dragPlacedComputer(dialog, layout, QStringLiteral("client"), QPoint(160, 120)));
  QVERIFY(!layout->hasPendingLayoutWrite());

  QFile written(path);
  QVERIFY(written.open(QIODevice::ReadOnly));
  const auto text = QString::fromUtf8(written.readAll());
  written.close();
  QVERIFY(text.contains(QStringLiteral("section: layout")));
  QVERIFY(!text.contains(QStringLiteral("origin = 1920, 0")));

  Settings::setValue(Settings::Server::ExternalConfig, false);
}

void MonitorLayoutDialogTests::draggingAPhoneCommitsOnlyOnRelease()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(Settings::Server::ExternalConfig, false);

  ServerConfig config;
  config.setUseMonitorLayout(true);
  config.setMonitorLayout(twoComputerLayout());

  MonitorLayoutDialog dialog(config);
  auto *layout = dialog.layoutWidget();
  QVERIFY(layout != nullptr);

  deskflow::phone::PhoneLayoutItem phone;
  phone.id = QStringLiteral("ABC123");
  phone.label = QStringLiteral("Flip");
  phone.placed = true;
  phone.online = true;
  phone.originX = 400;
  phone.originY = 1400;
  phone.width = 400;
  phone.height = 800;
  layout->setPhoneLayouts({phone});
  showDialog(dialog);

  const QRect painted = layout->placedPhoneRect(QStringLiteral("ABC123"));
  QVERIFY(painted.isValid());
  const QPoint start = painted.center();
  QVERIFY(layout->rect().contains(start));

  QSignalSpy moved(layout, &MonitorLayoutWidget::phoneMoved);
  QTest::mouseEvent(QTest::MousePress, layout, Qt::LeftButton, Qt::AltModifier, start);
  QTest::mouseEvent(QTest::MouseMove, layout, Qt::LeftButton, Qt::AltModifier, start + QPoint(24, 16));
  QTest::mouseEvent(QTest::MouseMove, layout, Qt::LeftButton, Qt::AltModifier, start + QPoint(48, 28));
  QApplication::processEvents();
  QCOMPARE(moved.count(), 0);

  QTest::mouseEvent(QTest::MouseRelease, layout, Qt::LeftButton, Qt::AltModifier, start + QPoint(48, 28));
  QApplication::processEvents();
  QCOMPARE(moved.count(), 1);
}

void MonitorLayoutDialogTests::layoutHelpAndEmptyClientListStayCollapsed()
{
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(Settings::Server::ExternalConfig, false);

  ServerConfig config;
  config.setUseMonitorLayout(true);
  config.setMonitorLayout(twoComputerLayout());

  MonitorLayoutDialog dialog(config);
  auto *layout = dialog.layoutWidget();
  QVERIFY(layout != nullptr);
  showDialog(dialog);

  auto *help = layout->findChild<QToolButton *>(QStringLiteral("layout-help"));
  QVERIFY(help != nullptr);
  QVERIFY(!help->isChecked());
  bool hintVisible = false;
  for (auto *label : layout->findChildren<QLabel *>()) {
    if (label->isVisible() && label->text().contains(QStringLiteral("Drag a computer"))) {
      hintVisible = true;
    }
    QVERIFY(label->text() != QStringLiteral("No clients are waiting to be added."));
    QVERIFY(!(label->isVisible() && label->text() == QStringLiteral("Clients not in the layout")));
  }
  QVERIFY(!hintVisible);

  help->click();
  QApplication::processEvents();
  QVERIFY(help->isChecked());
  hintVisible = false;
  for (auto *label : layout->findChildren<QLabel *>()) {
    if (label->isVisible() && label->text().contains(QStringLiteral("Drag a computer"))) {
      hintVisible = true;
    }
  }
  QVERIFY(hintVisible);
}

QTEST_MAIN(MonitorLayoutDialogTests)

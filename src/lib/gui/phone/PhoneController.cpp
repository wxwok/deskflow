/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/phone/PhoneController.h"

#include "common/PhoneEdgeLink.h"
#include "common/Settings.h"
#include "dialogs/MonitorLayoutDialog.h"
#include "gui/config/LayoutClients.h"
#include "gui/config/ServerConfig.h"
#include "gui/core/CoreProcess.h"
#include "gui/layout/LayoutWorkspaceModel.h"
#include "gui/phone/ClipboardEditor.h"
#include "gui/phone/HotEdgeBar.h"
#include "gui/phone/PairingDialog.h"
#include "gui/phone/PhoneBezel.h"
#include "gui/phone/PhoneBezelProtocol.h"
#include "gui/phone/PhoneEdgeIndicator.h"
#include "gui/phone/PhoneStore.h"
#include "gui/phone/PhoneWindowFocus.h"
#include "gui/phone/PinnedAppsDialog.h"
#include "gui/widgets/MonitorLayoutWidget.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCoreApplication>
#include <QCursor>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <QShortcut>
#include <QStandardPaths>
#include <QStyleHints>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>

#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
#include <QDBusInterface>
#include <QDBusReply>
#endif
#if defined(Q_OS_UNIX)
#include <signal.h>
#endif

namespace deskflow::phone {

namespace {

QProcessEnvironment toolEnvironment()
{
  auto environment = QProcessEnvironment::systemEnvironment();
  for (const auto &name : proxyVariablesToDrop()) {
    environment.remove(name);
  }
  if (scrcpyPrefersXwayland(QGuiApplication::platformName(), environment.value(QStringLiteral("DISPLAY")))) {
    environment.insert(QStringLiteral("SDL_VIDEODRIVER"), QStringLiteral("x11"));
  }
  return environment;
}

QString briefOutput(const QString &text)
{
  const auto trimmed = text.trimmed();
  if (trimmed.size() <= 180) {
    return trimmed;
  }
  return trimmed.left(177) + QStringLiteral("...");
}

QRect sensorRect(const DockGeometry &dock)
{
  constexpr int thick = 12;
  const auto combined = dock.combined.isValid() ? dock.combined : dock.video.united(dock.bezel);
  switch (dock.side) {
  case ScreenEdge::Left:
    return {combined.right() + 1, combined.top() - thick, thick, combined.height() + 2 * thick};
  case ScreenEdge::Right:
    return {combined.left() - thick, combined.top() - thick, thick, combined.height() + 2 * thick};
  case ScreenEdge::Top:
    return {combined.left() - thick, combined.bottom() + 1, combined.width() + 2 * thick, thick};
  case ScreenEdge::Bottom:
    return {combined.left() - thick, combined.top() - thick, combined.width() + 2 * thick, thick};
  }
  return {};
}

QRect edgeBarRect(const HotEdge &edge)
{
  constexpr int thick = 4;
  const int span = std::max(1, edge.alongEnd - edge.alongBegin);
  switch (edge.side) {
  case ScreenEdge::Left:
    return {edge.edgePosition, edge.alongBegin, thick, span};
  case ScreenEdge::Right:
    return {edge.edgePosition - thick + 1, edge.alongBegin, thick, span};
  case ScreenEdge::Top:
    return {edge.alongBegin, edge.edgePosition, span, thick};
  case ScreenEdge::Bottom:
    return {edge.alongBegin, edge.edgePosition - thick + 1, span, thick};
  }
  return {};
}

QString readProcessTable()
{
#ifdef Q_OS_LINUX
  QStringList rows;
  const QDir proc(QStringLiteral("/proc"));
  const auto entries = proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
  for (const auto &entry : entries) {
    bool pidOk = false;
    entry.toLongLong(&pidOk);
    if (!pidOk) {
      continue;
    }
    QFile command(QStringLiteral("/proc/%1/cmdline").arg(entry));
    if (!command.open(QIODevice::ReadOnly)) {
      continue;
    }
    auto bytes = command.readAll();
    bytes.replace('\0', ' ');
    rows.append(entry + QLatin1Char(' ') + QString::fromLocal8Bit(bytes));
  }
  return rows.join(QLatin1Char('\n'));
#else
  return {};
#endif
}

QString resolvedProgram(const QString &configured, const QString &name, const QStringList &wellKnown)
{
  QStringList usableKnown;
  for (const auto &candidate : wellKnown) {
    const QFileInfo info(candidate);
    if (info.isFile() && info.isExecutable()) {
      usableKnown.append(candidate);
    }
  }
  const QFileInfo configuredInfo(configured.trimmed());
  const bool configuredOk = !configured.trimmed().isEmpty() && configuredInfo.isFile() && configuredInfo.isExecutable();
  const auto choice = chooseExecutable(configured, configuredOk, QStandardPaths::findExecutable(name), usableKnown);
  return choice.path;
}

} // namespace

QString readGsettings(const QString &key)
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
  QProcess process;
  process.start(
      QStringLiteral("gsettings"), {QStringLiteral("get"), QStringLiteral("org.gnome.desktop.interface"), key}
  );
  if (!process.waitForFinished(400)) {
    process.kill();
    return {};
  }
  return QString::fromUtf8(process.readAllStandardOutput()).trimmed().remove(QLatin1Char('\''));
#else
  Q_UNUSED(key);
  return {};
#endif
}

uint readPortalColorScheme()
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_MACOS)
  QDBusInterface settings(
      QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
      QStringLiteral("org.freedesktop.portal.Settings")
  );
  if (!settings.isValid()) {
    return 0;
  }
  const QDBusReply<QDBusVariant> reply = settings.call(
      QStringLiteral("Read"), QStringLiteral("org.freedesktop.appearance"), QStringLiteral("color-scheme")
  );
  if (!reply.isValid()) {
    return 0;
  }
  const QVariant value = reply.value().variant();
  if (value.canConvert<QDBusVariant>()) {
    return value.value<QDBusVariant>().variant().toUInt();
  }
  return value.toUInt();
#else
  return 0;
#endif
}

bool desktopPrefersDark()
{
  static qint64 cachedAt = 0;
  static bool cached = false;
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (cachedAt != 0 && now - cachedAt < 5000) {
    return cached;
  }
  cached = phoneDesktopPrefersDark(
      QGuiApplication::styleHints()->colorScheme(), readPortalColorScheme(),
      readGsettings(QStringLiteral("color-scheme")), readGsettings(QStringLiteral("gtk-theme"))
  );
  cachedAt = now;
  return cached;
}

PhoneController::PhoneController(ServerConfig &config, QObject *parent) : QObject(parent), m_config(config)
{
  m_control = windowControlForPlatform(
      QGuiApplication::platformName(), qEnvironmentVariable("XDG_SESSION_TYPE"),
      qEnvironmentVariable("WAYLAND_DISPLAY"), !QStandardPaths::findExecutable(QStringLiteral("xdotool")).isEmpty(),
#if defined(Q_OS_UNIX)
      true,
#else
      false,
#endif
      !qEnvironmentVariable("DISPLAY").trimmed().isEmpty()
  );
  m_pollTimer = new QTimer(this);
  m_pollTimer->setInterval(2000);
  connect(m_pollTimer, &QTimer::timeout, this, &PhoneController::poll);
  m_leaveTimer = new QTimer(this);
  m_leaveTimer->setInterval(50);
  connect(m_leaveTimer, &QTimer::timeout, this, &PhoneController::watchLeave);
  m_geometryTimer = new QTimer(this);
  m_geometryTimer->setInterval(1000);
  connect(m_geometryTimer, &QTimer::timeout, this, &PhoneController::refreshPhoneGeometry);
  m_layoutWatcher = new QFileSystemWatcher(this);
  connect(m_layoutWatcher, &QFileSystemWatcher::fileChanged, this, [this](const QString &) {
    watchActiveLayout();
    refreshEdges();
    refreshPanels();
  });
  connect(Settings::instance(), &Settings::settingsChanged, this, [this](const QString &key) {
    if (key == Settings::Gui::ShowPhoneHotEdges) {
      // Only redraw the indicators; keep the input edges and the portal session unchanged.
      syncPersistentEdgeBars();
    }
  });
  watchActiveLayout();
  loadEndpointMap();
  const auto shortcut = Settings::value(Settings::Gui::PhoneClipboardShortcut).toString();
  auto *keys = new QShortcut(QKeySequence(shortcut), parent);
  keys->setContext(Qt::ApplicationShortcut);
  connect(keys, &QShortcut::activated, this, [this]() { openClipboardEditor(); });
  if (featureEnabled()) {
    m_pollTimer->start();
    m_leaveTimer->start();
    m_geometryTimer->start();
    poll();
  }
}

PhoneController::~PhoneController()
{
  m_destroying = true;
  const auto ids = m_runtimes.keys();
  for (const auto &id : ids) {
    stopOwned(id);
  }
  stopBezelHelper();
  qDeleteAll(m_edges);
  m_edges.clear();
  clearLocalEdgeBars();
}

QRect PhoneController::workAreaForMonitor(const QRect &monitor) const
{
  for (auto *screen : QGuiApplication::screens()) {
    if (screen == nullptr || !screen->geometry().intersects(monitor)) {
      continue;
    }
    const QRect work = screen->availableGeometry().intersected(monitor.isValid() ? monitor : screen->geometry());
    if (work.isValid()) {
      return work;
    }
  }
  return monitor;
}

void PhoneController::refreshXwaylandMonitors() const
{
  if (!scrcpyPrefersXwayland(QGuiApplication::platformName(), qEnvironmentVariable("DISPLAY"))) {
    m_xwaylandMonitors.clear();
    m_xwaylandMonitorsAt = 0;
    return;
  }
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (!m_xwaylandMonitors.isEmpty() && now - m_xwaylandMonitorsAt < 1000) {
    return;
  }
  QProcess process;
  process.setProcessEnvironment(toolEnvironment());
  process.start(QStringLiteral("xrandr"), {QStringLiteral("--current")});
  if (!process.waitForFinished(400)) {
    process.kill();
    process.waitForFinished(100);
    return;
  }
  const auto parsed = parseXrandrMonitorGeometries(QString::fromUtf8(process.readAllStandardOutput()));
  if (!parsed.isEmpty()) {
    m_xwaylandMonitors = parsed;
    m_xwaylandMonitorsAt = now;
  }
}

QRect PhoneController::mapDockRectToWindowSystem(const QRect &logical) const
{
  if (!scrcpyPrefersXwayland(QGuiApplication::platformName(), qEnvironmentVariable("DISPLAY"))) {
    return logical;
  }
  QList<QRect> logicalMonitors;
  QList<qreal> ratios;
  for (auto *screen : QGuiApplication::screens()) {
    if (screen == nullptr) {
      continue;
    }
    logicalMonitors.append(screen->geometry());
    ratios.append(screen->devicePixelRatio());
  }
  const qreal scale = xwaylandScaleForPixelRatios(ratios);
  refreshXwaylandMonitors();
  QList<QRect> xwayland = m_xwaylandMonitors;
  if (xwayland.isEmpty()) {
    xwayland = xwaylandMonitorsFromLogical(logicalMonitors, scale);
  }
  return mapLogicalRectToXwaylandDesktop(logical, logicalMonitors, xwayland, scale);
}

void PhoneController::logDockPlacement(const QString &id, const DockGeometry &dock) const
{
  const QRect video = mapDockRectToWindowSystem(dock.video);
  const QRect bezel = mapDockRectToWindowSystem(dock.bezel);
  qInfo(
      "phone %s dock logical video %d,%d %dx%d bezel %d,%d %dx%d window video %d,%d %dx%d bezel %d,%d %dx%d",
      qPrintable(id), dock.video.x(), dock.video.y(), dock.video.width(), dock.video.height(), dock.bezel.x(),
      dock.bezel.y(), dock.bezel.width(), dock.bezel.height(), video.x(), video.y(), video.width(), video.height(),
      bezel.x(), bezel.y(), bezel.width(), bezel.height()
  );
}

BezelHelperCommand PhoneController::bezelHelperCommand(const QString &id, const QString &cmd) const
{
  BezelHelperCommand command;
  command.cmd = cmd;
  command.phoneId = id;
  const auto runtime = m_runtimes.value(id);
  command.geometry = mapDockRectToWindowSystem(runtime.dock.bezel);
  command.video = mapDockRectToWindowSystem(runtime.dock.video);
  command.side = static_cast<int>(runtime.side);
  command.phoneTitle = scrcpyWindowMatch(id);
  const bool dark = desktopPrefersDark();
  command.colorScheme = dark ? QStringLiteral("dark") : QStringLiteral("light");
  const QPalette palette = phoneBezelPalette(dark, QApplication::palette());
  command.windowColor = palette.color(QPalette::Window).name();
  command.windowTextColor = palette.color(QPalette::WindowText).name();
  command.buttonColor = palette.color(QPalette::Button).name();
  command.buttonTextColor = palette.color(QPalette::ButtonText).name();
  command.midColor = palette.color(QPalette::Mid).name();
  command.batteryCharging = runtime.batteryCharging;
  command.hideMode = runtime.hideMode;
  command.autoHideDelayMs = runtime.autoHideDelayMs;
  command.popupOpen = runtime.popupCount > 0 || runtime.optionsOpen;
  command.pinned = runtime.state.pinned;
  command.muted = false;
  command.battery = runtime.battery;
  PhoneStore store(Settings::store());
  const auto record = store.phone(id);
  if (record.has_value()) {
    command.title = phoneDisplayName(*record);
    command.muted = record->audioMuted;
    command.apps = record->apps;
    command.pinned = record->pinned || runtime.state.pinned;
  } else {
    command.title = id;
  }
  return command;
}

bool PhoneController::ensureBezelHelper()
{
  if (m_testUseBezelHelper) {
    return true;
  }
  if (m_bezelHelperFailed) {
    return false;
  }
  if (!phoneBezelHelperWanted(QGuiApplication::platformName(), qEnvironmentVariable("DISPLAY"))) {
    return false;
  }
  if (m_bezelHelper != nullptr && m_bezelHelper->state() != QProcess::NotRunning) {
    return true;
  }
  m_bezelHelperStopping = false;
  auto *process = new QProcess(this);
  auto environment = QProcessEnvironment::systemEnvironment();
  environment.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("xcb"));
  process->setProcessEnvironment(environment);
  process->setProgram(QCoreApplication::applicationFilePath());
  process->setArguments({QStringLiteral("--phone-bezel-helper")});
  process->setProcessChannelMode(QProcess::SeparateChannels);
  m_bezelHelper = process;
  m_bezelHelperReady = false;
  m_bezelHelperPending.clear();
  connect(process, &QProcess::readyReadStandardOutput, this, [this, process]() {
    if (m_bezelHelper != process) {
      return;
    }
    m_bezelHelperPending.append(process->readAllStandardOutput());
    while (true) {
      const int newline = m_bezelHelperPending.indexOf('\n');
      if (newline < 0) {
        break;
      }
      const auto line = m_bezelHelperPending.left(newline);
      m_bezelHelperPending.remove(0, newline + 1);
      const auto event = decodeBezelHelperEvent(line);
      if (event.has_value()) {
        handleBezelHelperEvent(*event);
      }
    }
  });
  connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
    if (m_bezelHelper != process || error != QProcess::FailedToStart) {
      return;
    }
    qWarning("phone bezel helper failed to start; use Controls");
    m_bezelHelperFailed = phoneBezelHelperShouldGiveUp(true, m_bezelHelperCrashes);
    m_bezelHelperReady = false;
  });
  connect(process, &QProcess::finished, this, [this, process](int, QProcess::ExitStatus) {
    if (m_bezelHelper != process) {
      return;
    }
    m_bezelHelperReady = false;
    m_bezelHelper = nullptr;
    process->deleteLater();
    if (m_bezelHelperStopping) {
      return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    m_bezelHelperCrashes = phoneBezelHelperCrashCount(m_bezelHelperCrashes, m_bezelHelperCrashAt, now);
    m_bezelHelperCrashAt = now;
    if (phoneBezelHelperShouldGiveUp(false, m_bezelHelperCrashes)) {
      qWarning("phone bezel helper exited; use Controls");
      m_bezelHelperFailed = true;
      return;
    }
    qWarning("phone bezel helper exited; restarting");
    QTimer::singleShot(0, this, [this]() { restartBezelHelperIfNeeded(); });
  });
  process->start();
  if (!process->waitForStarted(1500)) {
    qWarning("phone bezel helper did not start; use Controls");
    m_bezelHelperFailed = phoneBezelHelperShouldGiveUp(true, m_bezelHelperCrashes);
    process->kill();
    return false;
  }
  qInfo("phone bezel helper started");
  return true;
}

void PhoneController::sendBezelHelper(const BezelHelperCommand &command)
{
  if (command.cmd.startsWith(QLatin1String("edge-indicator-"))) {
    const auto line = encodeBezelHelperCommand(command);
    if (!m_bezelHelperReady) {
      m_bezelHelperQueue.append(line);
      return;
    }
    if (m_bezelHelper == nullptr || m_bezelHelper->state() == QProcess::NotRunning) {
      return;
    }
    m_bezelHelper->write(line);
    return;
  }
  auto &runtime = runtimeFor(command.phoneId);
  if (command.cmd == QLatin1String("hide")) {
    runtime.helperBezelShown = false;
  } else if (command.cmd == QLatin1String("show")) {
    runtime.helperBezelShown = true;
  } else if (command.cmd == QLatin1String("update")) {
    if (!runtime.helperBezelShown) {
      runtime.lastHelperCommand = command;
      return;
    }
    if (sameBezelHelperPayload(command, runtime.lastHelperCommand)) {
      return;
    }
  }
  runtime.lastHelperCommand = command;
  const auto line = encodeBezelHelperCommand(command);
  if (!m_bezelHelperReady) {
    m_bezelHelperQueue.append(line);
    return;
  }
  if (m_bezelHelper == nullptr || m_bezelHelper->state() == QProcess::NotRunning) {
    return;
  }
  m_bezelHelper->write(line);
}

void PhoneController::handleBezelHelperEvent(const BezelHelperEvent &event)
{
  if (event.event == QLatin1String("ready")) {
    m_bezelHelperReady = true;
    m_bezelHelperCrashes = 0;
    m_bezelHelperCrashAt = 0;
    const auto queued = m_bezelHelperQueue;
    m_bezelHelperQueue.clear();
    for (const auto &line : queued) {
      if (m_bezelHelper != nullptr) {
        m_bezelHelper->write(line);
      }
    }
    return;
  }
  if (event.event != QLatin1String("action") || event.phoneId.isEmpty()) {
    return;
  }
  if (event.action == QLatin1String("pin")) {
    PhoneStore store(Settings::store());
    auto record = store.phone(event.phoneId);
    auto &runtime = runtimeFor(event.phoneId);
    const QString oldMode = runtime.hideMode;
    PhoneRecord mode = record.value_or(PhoneRecord{});
    mode.hideMode = runtime.hideMode;
    mode.hideModeBeforePin = runtime.hideModeBeforePin;
    mode.pinned = runtime.state.pinned;
    mode = applyPhonePinButton(mode, event.flag);
    runtime.state.pinned = mode.pinned;
    runtime.hideMode = mode.hideMode;
    runtime.hideModeBeforePin = mode.hideModeBeforePin;
    if (record.has_value()) {
      record->pinned = mode.pinned;
      record->hideMode = mode.hideMode;
      record->hideModeBeforePin = mode.hideModeBeforePin;
      store.save(*record);
    }
    applyPhoneWindowAbove(event.phoneId);
    noteHideModeChange(event.phoneId, oldMode);
    if (m_bezelHelperReady) {
      sendBezelHelper(bezelHelperCommand(event.phoneId, QStringLiteral("update")));
    }
    return;
  }
  if (event.action == QLatin1String("options")) {
    auto &runtime = runtimeFor(event.phoneId);
    const QString oldMode = runtime.hideMode;
    PhoneRecord mode;
    mode.hideMode = runtime.hideMode;
    mode.hideModeBeforePin = runtime.hideModeBeforePin;
    mode.pinned = runtime.state.pinned;
    mode.autoHideDelayMs = runtime.autoHideDelayMs;
    mode = applyPhoneHideModeChoice(mode, event.hideMode, event.autoHideDelayMs);
    runtime.hideMode = mode.hideMode;
    runtime.autoHideDelayMs = mode.autoHideDelayMs;
    runtime.state.pinned = mode.pinned;
    runtime.hideModeBeforePin = mode.hideModeBeforePin;
    PhoneStore store(Settings::store());
    auto record = store.phone(event.phoneId);
    if (record.has_value()) {
      record->hideMode = mode.hideMode;
      record->hideModeBeforePin = mode.hideModeBeforePin;
      record->autoHideDelayMs = mode.autoHideDelayMs;
      record->pinned = mode.pinned;
      store.save(*record);
    }
    applyPhoneWindowAbove(event.phoneId);
    noteHideModeChange(event.phoneId, oldMode);
    if (m_bezelHelperReady) {
      sendBezelHelper(bezelHelperCommand(event.phoneId, QStringLiteral("update")));
    }
    return;
  }
  if (event.action == QLatin1String("options_open")) {
    auto &runtime = runtimeFor(event.phoneId);
    runtime.optionsOpen = event.flag;
    if (event.flag) {
      runtime.popupClosedAt = 0;
    } else {
      runtime.popupClosedAt = QDateTime::currentMSecsSinceEpoch();
      runtime.bezelShownAt = runtime.popupClosedAt;
      restorePhoneFocus(event.phoneId);
    }
    if (m_bezelHelperReady) {
      sendBezelHelper(bezelHelperCommand(event.phoneId, QStringLiteral("update")));
    }
    return;
  }
  if (event.action == QLatin1String("focus_phone")) {
    restorePhoneFocus(event.phoneId);
    return;
  }
  if (event.action == QLatin1String("blur")) {
    auto &runtime = runtimeFor(event.phoneId);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (runtime.optionsOpen || runtime.popupCount > 0 || phoneFocusRestoreGraceActive(now, runtime.popupClosedAt)) {
      return;
    }
    if (phoneHideModeHidesOnFocusLoss(runtime.hideMode) && runtime.state.phase == SessionPhase::Visible) {
      conceal(event.phoneId);
    } else if (phoneHideModeHidesOnPointerLeave(runtime.hideMode) && runtime.state.phase == SessionPhase::Visible) {
      conceal(event.phoneId);
    }
    return;
  }
  if (event.action == QLatin1String("key")) {
    const auto key = phoneKeyFromName(event.key);
    if (key.has_value()) {
      sendKey(event.phoneId, *key);
    }
    return;
  }
  if (event.action == QLatin1String("clipboard")) {
    openClipboardEditor(event.phoneId);
    return;
  }
  if (event.action == QLatin1String("paste")) {
    executeClipboard(event.phoneId, ClipboardIntent::SendAndPaste, QGuiApplication::clipboard()->text());
    return;
  }
  if (event.action == QLatin1String("hide")) {
    applyStep(
        event.phoneId, reduceSession(runtimeFor(event.phoneId).state, sessionConfig(), SessionEvent::HideRequested),
        false, nullptr
    );
    return;
  }
  if (event.action == QLatin1String("mute")) {
    toggleMute(event.phoneId, event.flag);
    return;
  }
  if (event.action == QLatin1String("apps")) {
    openPinnedApps(event.phoneId, nullptr);
    return;
  }
  if (event.action == QLatin1String("launch")) {
    launchApp(event.phoneId, event.packageName);
    return;
  }
  if (event.action == QLatin1String("drop")) {
    const auto serial = runtimeFor(event.phoneId).scrcpySerial;
    for (const auto &path : event.paths) {
      const auto command = pushFileCommand(serial, path);
      if (!command.args.isEmpty()) {
        runToolAsync(adbProgram(), command.args, 20000, [this](int code, const QString &output) {
          if (code != 0) {
            noteStatus(tr("A file could not be copied to the phone. %1").arg(briefOutput(output)));
          }
        });
      }
    }
  }
}

void PhoneController::stopBezelHelper()
{
  if (m_bezelHelper == nullptr) {
    return;
  }
  m_bezelHelperStopping = true;
  BezelHelperCommand quit;
  quit.cmd = QStringLiteral("quit");
  if (m_bezelHelper->state() != QProcess::NotRunning) {
    m_bezelHelper->write(encodeBezelHelperCommand(quit));
    m_bezelHelper->closeWriteChannel();
    if (!m_bezelHelper->waitForFinished(500)) {
      m_bezelHelper->kill();
      m_bezelHelper->waitForFinished(500);
    }
  }
  m_bezelHelper->deleteLater();
  m_bezelHelper = nullptr;
  m_bezelHelperReady = false;
}

void PhoneController::beginPhonePopup(const QString &id)
{
  if (id.isEmpty()) {
    return;
  }
  auto &runtime = runtimeFor(id);
  ++runtime.popupCount;
  runtime.popupClosedAt = 0;
  if (m_bezelHelperReady) {
    sendBezelHelper(bezelHelperCommand(id, QStringLiteral("update")));
  }
}

void PhoneController::endPhonePopup(const QString &id)
{
  if (id.isEmpty() || !m_runtimes.contains(id)) {
    return;
  }
  auto &runtime = runtimeFor(id);
  runtime.popupCount = std::max(0, runtime.popupCount - 1);
  if (runtime.popupCount > 0 || runtime.optionsOpen) {
    if (m_bezelHelperReady) {
      sendBezelHelper(bezelHelperCommand(id, QStringLiteral("update")));
    }
    return;
  }
  runtime.popupClosedAt = QDateTime::currentMSecsSinceEpoch();
  runtime.bezelShownAt = runtime.popupClosedAt;
  restorePhoneFocus(id);
  if (m_bezelHelperReady) {
    sendBezelHelper(bezelHelperCommand(id, QStringLiteral("update")));
  }
}

void PhoneController::restorePhoneFocus(const QString &id)
{
  if (id.isEmpty() || !m_runtimes.contains(id)) {
    return;
  }
  auto &runtime = runtimeFor(id);
  if (runtime.state.phase != SessionPhase::Visible) {
    return;
  }
  runtime.popupClosedAt = QDateTime::currentMSecsSinceEpoch();
  runtime.bezelShownAt = runtime.popupClosedAt;
  if (!m_control.findWindow) {
    return;
  }
  runToolAsync(
      QStringLiteral("xdotool"),
      {QStringLiteral("search"), QStringLiteral("--name"), scrcpyWindowMatch(id), QStringLiteral("windowraise"),
       QStringLiteral("windowactivate")},
      1500, [](int, const QString &) {}
  );
}

void PhoneController::noteHideModeChange(const QString &id, const QString &oldMode)
{
  auto &runtime = runtimeFor(id);
  refreshEdges();
  if (!phoneHideModeLeftPin(oldMode, runtime.hideMode)) {
    return;
  }
  if (runtime.state.phase != SessionPhase::Visible && !runtime.phoneMapped) {
    return;
  }
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  runtime.popupClosedAt = now;
  runtime.bezelShownAt = now;
  restorePhoneFocus(id);
}

void PhoneController::reshowHelperBezel(const QString &id)
{
  if (id.isEmpty() || !m_runtimes.contains(id) || !m_bezelHelperReady) {
    return;
  }
  const auto runtime = m_runtimes.value(id);
  if (runtime.state.phase != SessionPhase::Visible) {
    return;
  }
  sendBezelHelper(bezelHelperCommand(id, QStringLiteral("show")));
}

void PhoneController::applyPhoneWindowAbove(const QString &id)
{
  if (id.isEmpty() || !m_runtimes.contains(id)) {
    return;
  }
  const auto runtime = m_runtimes.value(id);
  const bool above = runtime.state.pinned || phoneHideModeKeepsVisible(runtime.hideMode);
  setDesktopWindowAboveByTitle(scrcpyWindowMatch(id), above);
}

void PhoneController::restartBezelHelperIfNeeded()
{
  if (m_bezelHelperFailed || m_bezelHelperStopping) {
    return;
  }
  bool visible = false;
  for (auto it = m_runtimes.cbegin(); it != m_runtimes.cend(); ++it) {
    if (it->state.phase == SessionPhase::Visible) {
      visible = true;
      break;
    }
  }
  if (!visible || !ensureBezelHelper()) {
    return;
  }
  for (auto it = m_runtimes.cbegin(); it != m_runtimes.cend(); ++it) {
    if (it->state.phase == SessionPhase::Visible) {
      sendBezelHelper(bezelHelperCommand(it.key(), QStringLiteral("show")));
    }
  }
  syncPersistentEdgeBars();
}

bool PhoneController::featureEnabled() const
{
  return Settings::value(Settings::Gui::AndroidPhones).toBool();
}

SessionConfig PhoneController::sessionConfig() const
{
  SessionConfig config;
  // Hidden phones neither stream nor stay prewarmed. Each opening starts a new session.
  config.prewarmHidden = false;
  config.hideKeepsProcess = false;
  return config;
}

QString PhoneController::adbProgram() const
{
  return resolvedProgram(Settings::value(Settings::Gui::AdbExecutable).toString(), QStringLiteral("adb"), {});
}

QString PhoneController::scrcpyProgram() const
{
  return resolvedProgram(
      Settings::value(Settings::Gui::ScrcpyExecutable).toString(), QStringLiteral("scrcpy"),
      {QStringLiteral("/opt/scrcpy-v5.0.1/scrcpy")}
  );
}

void PhoneController::bind(MonitorLayoutWidget *widget)
{
  if (widget == nullptr) {
    return;
  }
  for (const auto &panel : m_panels) {
    if (panel.widget == widget) {
      return;
    }
  }
  Panel panel;
  panel.widget = widget;
  m_panels.append(panel);
  connect(widget, &QObject::destroyed, this, [this, widget]() {
    m_panels.erase(
        std::remove_if(
            m_panels.begin(), m_panels.end(), [widget](const Panel &panel) { return panel.widget == widget; }
        ),
        m_panels.end()
    );
    refreshEdges();
    refreshPanels();
  });
  connect(widget, &MonitorLayoutWidget::layoutChanged, this, &PhoneController::refreshEdges);
  connect(widget, &MonitorLayoutWidget::participationChanged, this, &PhoneController::refreshEdges);
  connect(widget, &MonitorLayoutWidget::renamePhoneRequested, this, &PhoneController::renamePhone);
  connect(widget, &MonitorLayoutWidget::phoneMoved, this, [this](const QString &id, int originX, int originY) {
    PhoneStore store(Settings::store());
    auto record = store.phone(id);
    if (!record.has_value()) {
      return;
    }
    record->originX = originX;
    record->originY = originY;
    record->placed = true;
    store.save(*record);
    refreshEdges();
  });
  connect(widget, &MonitorLayoutWidget::unregisterPhoneRequested, this, [this](const QString &id) {
    unregisterPhone(id);
  });
  connect(widget, &MonitorLayoutWidget::registerPhoneRequested, this, &PhoneController::registerPhone);
  connect(widget, &MonitorLayoutWidget::placePhoneRequested, this, [this](const QString &id) {
    PhoneStore store(Settings::store());
    auto record = store.phone(id);
    if (!record.has_value()) {
      return;
    }
    if (!record->placed) {
      const auto origin = placeBelowExisting(currentRects(), record->width, record->height);
      record->originX = origin.x;
      record->originY = origin.y;
      record->placed = true;
      store.save(*record);
    }
    refreshPanels();
    refreshEdges();
  });
  connect(widget, &MonitorLayoutWidget::removePhoneFromLayoutRequested, this, [this](const QString &id) {
    PhoneStore store(Settings::store());
    auto record = store.phone(id);
    if (!record.has_value()) {
      return;
    }
    record->placed = false;
    store.save(*record);
    conceal(id);
    refreshPanels();
    refreshEdges();
  });
  connect(widget, &MonitorLayoutWidget::showHidePhoneRequested, this, [this](const QString &id) {
    auto &runtime = runtimeFor(id);
    if (runtime.state.phase == SessionPhase::Visible || runtime.phoneMapped) {
      conceal(id);
      return;
    }
    for (const auto &edge : m_armedEdges) {
      if (edge.phoneId != id) {
        continue;
      }
      const QRect monitor(edge.monitorX, edge.monitorY, edge.monitorWidth, edge.monitorHeight);
      const QPoint trigger = (edge.side == ScreenEdge::Left || edge.side == ScreenEdge::Right)
                                 ? QPoint(edge.edgePosition, (edge.alongBegin + edge.alongEnd) / 2)
                                 : QPoint((edge.alongBegin + edge.alongEnd) / 2, edge.edgePosition);
      enterPhone(id, 0.5, monitor, edge.side, trigger);
      return;
    }
    noteStatus(tr("Drag the phone onto a free edge of this computer before showing its window."));
  });
  connect(widget, &MonitorLayoutWidget::openPhoneControlsRequested, this, [this](const QString &id) {
    auto &runtime = runtimeFor(id);
    runtime.controlsOpened = true;
    if (runtime.state.phase == SessionPhase::Visible && ensureBezelHelper()) {
      sendBezelHelper(bezelHelperCommand(id, QStringLiteral("show")));
      return;
    }
    if (runtime.state.phase == SessionPhase::Visible && runtime.bezel != nullptr) {
      runtime.bezel->show();
      runtime.bezel->raise();
      runtime.bezel->activateWindow();
      return;
    }
    for (const auto &edge : m_armedEdges) {
      if (edge.phoneId != id) {
        continue;
      }
      const QRect monitor(edge.monitorX, edge.monitorY, edge.monitorWidth, edge.monitorHeight);
      const QPoint trigger = (edge.side == ScreenEdge::Left || edge.side == ScreenEdge::Right)
                                 ? QPoint(edge.edgePosition, (edge.alongBegin + edge.alongEnd) / 2)
                                 : QPoint((edge.alongBegin + edge.alongEnd) / 2, edge.edgePosition);
      enterPhone(id, 0.5, monitor, edge.side, trigger);
      return;
    }
    noteStatus(tr("Drag the phone onto a free edge of this computer before opening its controls."));
  });
  connect(widget, &MonitorLayoutWidget::openPhoneAppsRequested, this, [this, widget](const QString &id) {
    openPinnedApps(id, widget);
  });
  connect(widget, &MonitorLayoutWidget::openPhoneClipboardRequested, this, [this](const QString &id) {
    openClipboardEditor(id);
  });
  connect(widget, &MonitorLayoutWidget::pinPhoneRequested, this, [this](const QString &id) {
    PhoneStore store(Settings::store());
    auto record = store.phone(id);
    if (!record.has_value()) {
      return;
    }
    *record = applyPhonePinButton(*record, !record->pinned);
    store.save(*record);
    runtimeFor(id).hideMode = record->hideMode;
    refreshPanels();
    refreshEdges();
  });
  connect(widget, &MonitorLayoutWidget::phoneRenamed, this, [this](const QString &id, const QString &name) {
    PhoneStore store(Settings::store());
    auto record = store.phone(id);
    if (!record.has_value()) {
      return;
    }
    *record = applyPhoneRename(*record, name);
    store.save(*record);
    if (auto *bezel = runtimeFor(id).bezel) {
      bezel->setDisplayName(phoneDisplayName(*record));
    }
    refreshPanels();
    refreshEdges();
  });
  connect(
      widget, &MonitorLayoutWidget::phoneHideModeChanged, this,
      [this](const QString &id, const QString &mode, int delayMs) {
        PhoneStore store(Settings::store());
        auto record = store.phone(id);
        if (!record.has_value()) {
          return;
        }
        const auto oldMode = record->hideMode;
        *record = applyPhoneHideModeChoice(*record, mode, delayMs);
        store.save(*record);
        runtimeFor(id).hideMode = record->hideMode;
        runtimeFor(id).autoHideDelayMs = record->autoHideDelayMs;
        noteHideModeChange(id, oldMode);
        refreshPanels();
        refreshEdges();
      }
  );
  connect(widget, &MonitorLayoutWidget::androidPhonesToggled, this, [this](bool checked) {
    Settings::setValue(Settings::Gui::AndroidPhones, checked);
    if (checked) {
      m_pollTimer->setInterval(2000);
      m_pollTimer->start();
      m_leaveTimer->start();
      m_geometryTimer->start();
      poll();
    } else {
      m_pollTimer->stop();
      m_leaveTimer->stop();
      m_geometryTimer->stop();
      const auto ids = m_runtimes.keys();
      for (const auto &id : ids) {
        stopOwned(id);
      }
      qDeleteAll(m_edges);
      m_edges.clear();
      hideEdgeIndicator();
      for (const auto &panel : m_panels) {
        if (panel.widget != nullptr) {
          panel.widget->setPhoneLayouts({});
        }
      }
      noteStatus(tr("Android phone screens are off. Existing computers are unchanged."));
    }
    for (auto &panel : m_panels) {
      panel.signature.clear();
      if (panel.widget != nullptr && !checked) {
        panel.widget->setPhoneDevices({});
      }
    }
    refreshPanels();
  });
  connect(widget, &MonitorLayoutWidget::pairWirelessRequested, this, [this, widget]() {
    PairingDialog dialog(widget);
    if (dialog.exec() != QDialog::Accepted) {
      return;
    }
    const auto planned = dialog.plan();
    if (!planned.ok) {
      return;
    }
    const auto program = adbProgram();
    if (program.isEmpty()) {
      noteStatus(tr("adb was not found."));
      return;
    }
    noteStatus(tr("Pairing wireless debugging…"));
    runToolAsync(program, planned.pairArgs, 8000, [this, program, planned](int code, const QString &output) {
      if (code != 0) {
        noteStatus(tr("Wireless pairing failed. Check the LAN address and the code. The code was not saved. %1")
                       .arg(briefOutput(output)));
        return;
      }
      runToolAsync(program, planned.connectArgs, 8000, [this](int connectCode, const QString &connectOutput) {
        noteStatus(
            connectCode == 0
                ? tr("Wireless debugging connected.")
                : tr("Paired, but connecting failed. Check the connect port. %1").arg(briefOutput(connectOutput))
        );
        poll();
      });
    });
  });
  ensurePanel(widget);
  refreshPanels();
  refreshEdges();
}

void PhoneController::openMonitorLayout(QWidget *parent)
{
  if (m_layoutDialog == nullptr) {
    m_layoutDialog = new MonitorLayoutDialog(m_config, parent);
    m_layoutDialog->setAttribute(Qt::WA_DeleteOnClose);
    bind(m_layoutDialog->layoutWidget());
    connect(m_layoutDialog, &QObject::destroyed, this, [this]() { m_layoutDialog = nullptr; });
  }
  m_layoutDialog->show();
  m_layoutDialog->raise();
  m_layoutDialog->activateWindow();
}

void PhoneController::ensurePanel(MonitorLayoutWidget *widget)
{
  if (widget == nullptr) {
    return;
  }
  widget->phonePanel();
  if (auto *enabled = widget->findChild<QCheckBox *>(QStringLiteral("android-phones-enabled"))) {
    enabled->setChecked(featureEnabled());
  }
}

void PhoneController::watchActiveLayout() const
{
  if (m_layoutWatcher == nullptr) {
    return;
  }
  const QString path = m_config.useExternalConfig() ? m_config.configFile() : QString();
  if (path != m_watchedLayoutFile) {
    if (!m_watchedLayoutFile.isEmpty()) {
      m_layoutWatcher->removePath(m_watchedLayoutFile);
    }
    m_watchedLayoutFile = path;
    m_watchedLayoutMtime = 0;
    if (!path.isEmpty() && QFileInfo::exists(path)) {
      m_layoutWatcher->addPath(path);
    }
  } else if (!path.isEmpty() && !m_layoutWatcher->files().contains(path) && QFileInfo::exists(path)) {
    m_layoutWatcher->addPath(path);
  }
}

QList<LayoutComputer> PhoneController::currentLayout() const
{
  for (const auto &panel : m_panels) {
    if (panel.widget != nullptr) {
      return panel.widget->layout();
    }
  }
  watchActiveLayout();
  const QFileInfo info(m_config.configFile());
  const qint64 mtime = info.exists() ? info.lastModified().toMSecsSinceEpoch() : 0;
  const auto loaded = deskflow::loadActiveMonitorLayout(m_config);
  if (loaded.ok && !loaded.layout.isEmpty()) {
    m_cachedLayout = loaded.layout;
    m_watchedLayoutMtime = mtime;
    return loaded.layout;
  }
  if (!m_cachedLayout.isEmpty()) {
    return m_cachedLayout;
  }
  return loaded.layout;
}

QList<LayoutScreen> PhoneController::currentScreens() const
{
  const QList<LayoutComputer> layout = currentLayout();
  QList<LayoutScreen> screens;
  const auto server = m_config.getServerName();
  const auto connected = deskflow::connectedComputerNames();
  for (const auto &computer : layout) {
    const bool local = computer.name.compare(server, Qt::CaseInsensitive) == 0;
    const bool disabled = !local && deskflow::isComputerDisabled(computer.name);
    const bool online = local || connected.contains(computer.name, Qt::CaseInsensitive);
    for (const auto &monitor : computer.monitors) {
      auto screen = layoutScreenFromMonitor(
          computer.name, local, computer.originX, computer.originY, monitor.name,
          QRect(monitor.x, monitor.y, monitor.width, monitor.height), layoutMonitorRect(computer, monitor)
      );
      screen.online = online;
      screen.disabled = disabled;
      screens.append(screen);
    }
  }
  return screens;
}

QList<PhoneLayoutItem> PhoneController::currentPhones() const
{
  PhoneStore store(Settings::store());
  QList<PhoneLayoutItem> phones;
  for (const auto &record : store.phones()) {
    if (!record.placed) {
      continue;
    }
    bool online = false;
    for (const auto &device : m_devices) {
      if (device.id == record.id && device.online) {
        online = true;
      }
    }
    if (!online) {
      continue;
    }
    PhoneLayoutItem item;
    item.id = record.id;
    item.label = phoneDisplayName(record);
    item.placed = true;
    item.online = true;
    item.originX = record.originX;
    item.originY = record.originY;
    item.width = record.width;
    item.height = record.height;
    phones.append(item);
  }
  return phones;
}

QList<PhoneBridge> PhoneController::currentBridges() const
{
  return phoneBridges(currentScreens(), currentPhones());
}

bool PhoneController::shiftHeldForEdge() const
{
  return QGuiApplication::queryKeyboardModifiers().testFlag(Qt::ShiftModifier);
}

QList<QRect> PhoneController::currentRects() const
{
  QList<QRect> rects;
  for (const auto &screen : currentScreens()) {
    rects.append(layoutScreenRect(screen));
  }
  return rects;
}

PhoneController::Runtime &PhoneController::runtimeFor(const QString &id)
{
  return m_runtimes[id];
}

void PhoneController::noteStatus(const QString &text)
{
  m_status = text;
  for (const auto &panel : m_panels) {
    if (panel.widget != nullptr) {
      panel.widget->setPhoneStatus(text);
    }
  }
}

QString PhoneController::noticeText(const QString &code) const
{
  if (code == QLatin1String("prewarm-failed")) {
    return tr("The phone window could not be kept hidden, so it was closed. The desktop pointer was not captured.");
  }
  if (code == QLatin1String("cannot-focus-phone-window")) {
    return tr(
        "The text is on the phone clipboard. This desktop cannot focus the scrcpy window to paste it. Press Alt+V in "
        "the phone window."
    );
  }
  if (code == QLatin1String("not-plain-text")) {
    return tr("Only plain text can be sent to the phone.");
  }
  return code;
}

QString PhoneController::limitationText() const
{
  switch (m_control.limit) {
  case WindowLimit::Wayland:
    return tr(
        "Wayland cannot show, hide, raise, or warp scrcpy, and cannot send keys into it. "
        "The phone window is started when the pointer reaches the edge. "
        "Phone controls open as a titled window you can drag, because this desktop cannot place a frameless bar. "
        "Screen off, keyboard layout, and paste need Alt+O, Alt+K, and Alt+V in the scrcpy window."
    );
  case WindowLimit::NoXdotool:
    return tr(
        "xdotool is not installed, so Deskflow cannot hide, raise, or control the scrcpy window. "
        "Install xdotool on X11, or use the scrcpy shortcuts inside the phone window."
    );
  case WindowLimit::UnsupportedOs:
    return tr(
        "Hiding and raising the scrcpy window is not available on this system. "
        "The official scrcpy window is still started at the edge."
    );
  case WindowLimit::None:
    break;
  }
  return {};
}

void PhoneController::runToolAsync(
    const QString &program, const QStringList &args, int timeoutMs,
    const std::function<void(int exitCode, const QString &output)> &done
)
{
  if (program.isEmpty()) {
    done(-1, {});
    return;
  }
  auto *process = new QProcess(this);
  process->setProcessEnvironment(toolEnvironment());
  auto *watchdog = new QTimer(process);
  watchdog->setSingleShot(true);
  connect(watchdog, &QTimer::timeout, process, [process]() {
    if (process->state() != QProcess::NotRunning) {
      process->kill();
    }
  });
  connect(process, &QProcess::finished, this, [process, done](int exitCode, QProcess::ExitStatus) {
    if (process->property("handled").toBool()) {
      return;
    }
    process->setProperty("handled", true);
    auto text = QString::fromUtf8(process->readAllStandardOutput());
    if (text.trimmed().isEmpty()) {
      text = QString::fromUtf8(process->readAllStandardError());
    }
    process->deleteLater();
    done(exitCode, text);
  });
  connect(process, &QProcess::errorOccurred, this, [process, done](QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart || process->property("handled").toBool()) {
      return;
    }
    process->setProperty("handled", true);
    process->deleteLater();
    done(-1, QStringLiteral("failed to start"));
  });
  process->start(program, args);
  watchdog->start(std::max(200, timeoutMs));
}

void PhoneController::loadEndpointMap()
{
  PhoneStore store(Settings::store());
  for (const auto &record : store.phones()) {
    if (!record.wirelessEndpoint.isEmpty()) {
      m_serialByEndpoint.insert(record.wirelessEndpoint, record.id);
    }
  }
}

void PhoneController::saveEndpoint(const QString &endpoint, const QString &id)
{
  if (endpoint.isEmpty() || id.isEmpty()) {
    return;
  }
  m_serialByEndpoint.insert(endpoint, id);
  PhoneStore store(Settings::store());
  auto record = store.phone(id);
  if (!record.has_value()) {
    return;
  }
  record->wirelessEndpoint = endpoint;
  store.save(*record);
}

void PhoneController::poll()
{
  if (!featureEnabled() || m_busy) {
    return;
  }
  const auto program = adbProgram();
  if (program.isEmpty()) {
    if (!m_adbMissingNoted) {
      noteStatus(tr("adb was not found. Set its path in Monitor layout, or install adb on PATH."));
      m_adbMissingNoted = true;
    }
    m_pollTimer->setInterval(15000);
    return;
  }
  m_adbMissingNoted = false;
  m_pollTimer->setInterval(2000);
  m_busy = true;
  auto *process = new QProcess(this);
  m_pollProcess = process;
  process->setProcessEnvironment(toolEnvironment());
  connect(process, &QProcess::finished, this, [this, process](int, QProcess::ExitStatus) {
    finishPoll(process, false);
  });
  connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart) {
      return;
    }
    finishPoll(process, false);
    noteStatus(tr("adb could not be started."));
  });
  QTimer::singleShot(4000, process, [this, process]() {
    if (m_pollProcess == process && process->state() != QProcess::NotRunning) {
      process->kill();
      finishPoll(process, true);
    }
  });
  process->start(program, {QStringLiteral("devices"), QStringLiteral("-l")});
}

void PhoneController::finishPoll(QProcess *process, bool timedOut)
{
  if (process == nullptr || process->property("handled").toBool()) {
    return;
  }
  process->setProperty("handled", true);
  const auto text = QString::fromUtf8(process->readAllStandardOutput());
  process->deleteLater();
  if (m_pollProcess == process) {
    m_pollProcess = nullptr;
  }
  m_busy = false;
  if (timedOut) {
    noteStatus(tr("adb devices timed out. Discovery will try again."));
    return;
  }
  acceptDevices(text);
}

void PhoneController::rememberSerials()
{
  const auto program = adbProgram();
  for (const auto &device : m_devices) {
    const bool wirelessId = device.id.contains(QLatin1Char(':')) || device.id.contains(QLatin1String("adb-"));
    if (!wirelessId || m_serialByEndpoint.contains(device.id) || m_serialByEndpoint.contains(device.scrcpySerial)) {
      continue;
    }
    const auto serialArg = device.scrcpySerial.isEmpty() ? device.id : device.scrcpySerial;
    runToolAsync(
        program,
        {QStringLiteral("-s"), serialArg, QStringLiteral("shell"), QStringLiteral("getprop"),
         QStringLiteral("ro.serialno")},
        2000,
        [this, device](int, const QString &output) {
          const auto serial = output.trimmed();
          static const QRegularExpression hardwareSerial(QStringLiteral("^[A-Za-z0-9]{4,32}$"));
          if (hardwareSerial.match(serial).hasMatch()) {
            saveEndpoint(device.id, serial);
            if (!device.scrcpySerial.isEmpty()) {
              saveEndpoint(device.scrcpySerial, serial);
            }
            poll();
            return;
          }
          PhoneStore store(Settings::store());
          QString matched;
          int matches = 0;
          for (const auto &record : store.phones()) {
            if (record.wirelessEndpoint == device.id || record.wirelessEndpoint == device.scrcpySerial) {
              matched = record.id;
              ++matches;
            } else if (!device.model.isEmpty() && record.model == device.model &&
                       !record.id.contains(QLatin1Char(':'))) {
              matched = record.id;
              ++matches;
            }
          }
          if (matches == 1) {
            saveEndpoint(device.id, matched);
            poll();
          }
        }
    );
  }
}

void PhoneController::acceptDevices(const QString &text)
{
  m_devices = resolveDevices(text, m_serialByEndpoint);
  rememberSerials();
  if (!m_serialByEndpoint.isEmpty()) {
    m_devices = resolveDevices(text, m_serialByEndpoint);
  }
  PhoneStore identityStore(Settings::store());
  for (auto it = m_serialByEndpoint.cbegin(); it != m_serialByEndpoint.cend(); ++it) {
    auto moved = identityStore.phone(it.key());
    if (!moved.has_value() || it.key() == it.value()) {
      continue;
    }
    if (identityStore.phone(it.value()).has_value()) {
      identityStore.remove(it.key());
    } else {
      moved->id = it.value();
      identityStore.remove(it.key());
      identityStore.save(*moved);
    }
    if (m_runtimes.contains(it.key())) {
      m_runtimes.insert(it.value(), m_runtimes.take(it.key()));
    }
  }
  ++m_pollGeneration;
  if (m_pollGeneration % 3 == 0) {
    refreshPhoneGeometry();
  }
  syncRuntimes();
  refreshPanels();
  refreshEdges();
}

bool PhoneController::phoneIsActive(const QString &id) const
{
  const auto it = m_runtimes.constFind(id);
  return it != m_runtimes.cend() && it->state.phase == SessionPhase::Visible && !it->stopping;
}

void PhoneController::refreshPhoneGeometry()
{
  if (!featureEnabled() || m_geometryBusy) {
    return;
  }
  m_geometryRefreshPending = false;
  PhoneStore store(Settings::store());
  const auto program = adbProgram();
  const auto scrcpy = scrcpyProgram();
  struct Job
  {
    QString id;
    QString serial;
  };
  QList<Job> jobs;
  for (const auto &record : store.phones()) {
    for (const auto &candidate : m_devices) {
      if (candidate.id == record.id && candidate.online && !candidate.scrcpySerial.isEmpty() &&
          phoneIsActive(record.id)) {
        jobs.append(Job{record.id, candidate.scrcpySerial});
        break;
      }
    }
  }
  if (jobs.isEmpty()) {
    return;
  }
  m_geometryBusy = true;
  auto remaining = std::make_shared<int>(jobs.size());
  for (const auto &job : jobs) {
    runToolAsync(
        program,
        {QStringLiteral("-s"), job.serial, QStringLiteral("shell"), QStringLiteral("dumpsys"),
         QStringLiteral("battery")},
        2000,
        [this, job, remaining, program, scrcpy](int, const QString &batteryText) {
          if (!phoneIsActive(job.id)) {
            if (--(*remaining) <= 0) {
              m_geometryBusy = false;
              refreshPanels();
              refreshEdges();
              if (m_geometryRefreshPending) {
                refreshPhoneGeometry();
              }
            }
            return;
          }
          const auto battery = parseBatteryPercent(batteryText);
          runtimeFor(job.id).battery = battery;
          runtimeFor(job.id).batteryCharging = parseBatteryCharging(batteryText);
          if (auto *bezel = runtimeFor(job.id).bezel) {
            bezel->setBattery(battery, runtimeFor(job.id).batteryCharging);
          }
          if (m_bezelHelperReady && runtimeFor(job.id).helperBezelShown) {
            sendBezelHelper(bezelHelperCommand(job.id, QStringLiteral("update")));
          }
          runToolAsync(
              program,
              {QStringLiteral("-s"), job.serial, QStringLiteral("shell"), QStringLiteral("wm"), QStringLiteral("size")},
              2000,
              [this, job, remaining, scrcpy](int, const QString &sizeText) {
                const auto finish = [this, remaining]() {
                  if (--(*remaining) <= 0) {
                    m_geometryBusy = false;
                    refreshPanels();
                    refreshEdges();
                    if (m_geometryRefreshPending) {
                      refreshPhoneGeometry();
                    }
                  }
                };
                if (!phoneIsActive(job.id)) {
                  finish();
                  return;
                }
                const auto applyDisplay = [this, job, finish](const QString &displayText, const QSize &wmSize) {
                  PhoneStore store(Settings::store());
                  auto record = store.phone(job.id);
                  if (!record.has_value()) {
                    finish();
                    return;
                  }
                  const auto size = wmSize.isValid() ? wmSize : QSize(record->width, record->height);
                  const auto updated =
                      applySizeInPlace(record->originX, record->originY, record->width, record->height, size);
                  bool changed = updated.changed;
                  record->width = updated.width;
                  record->height = updated.height;
                  const auto displays = parseListDisplays(displayText);
                  const auto logical = selectLogicalDisplay(displays);
                  const int previousDisplay = record->displayId;
                  if (logical.id >= 0 && logical.id != record->displayId) {
                    record->displayId = logical.id;
                    changed = true;
                  }
                  if (logical.width > 0 && logical.height > 0 &&
                      (logical.width != record->width || logical.height != record->height)) {
                    const auto fromDisplay = applySizeInPlace(
                        record->originX, record->originY, record->width, record->height,
                        QSize(logical.width, logical.height)
                    );
                    record->width = fromDisplay.width;
                    record->height = fromDisplay.height;
                    changed = changed || fromDisplay.changed;
                  }
                  if (changed) {
                    store.save(*record);
                    auto &runtime = runtimeFor(job.id);
                    runtime.displayId = record->displayId;
                    if (shouldRestartForDisplay(previousDisplay, record->displayId, runtime.spawnedByUs) &&
                        runtime.process != nullptr) {
                      restartOwned(job.id, runtime.state.phase == SessionPhase::Visible);
                    } else if (runtime.state.phase == SessionPhase::Visible && runtime.monitor.isValid()) {
                      runtime.dock = placePhoneDock(
                          runtime.monitor, workAreaForMonitor(runtime.monitor), runtime.side, record->width,
                          record->height, runtime.trigger, 148
                      );
                      present(job.id);
                    }
                  }
                  finish();
                };
                if (scrcpy.isEmpty()) {
                  applyDisplay({}, parseWmSize(sizeText));
                  return;
                }
                runToolAsync(
                    scrcpy, {QStringLiteral("-s"), job.serial, QStringLiteral("--list-displays")}, 4000,
                    [applyDisplay, sizeText](int, const QString &displayText) {
                      applyDisplay(displayText, parseWmSize(sizeText));
                    }
                );
              }
          );
        }
    );
  }
}

void PhoneController::syncRuntimes()
{
  PhoneStore store(Settings::store());
  const auto config = sessionConfig();
  for (const auto &record : store.phones()) {
    const ResolvedDevice *device = nullptr;
    for (const auto &candidate : m_devices) {
      if (candidate.id == record.id) {
        device = &candidate;
        break;
      }
    }
    const bool online = device != nullptr && device->online;
    const auto serial = device == nullptr ? QString() : device->scrcpySerial;
    auto &runtime = runtimeFor(record.id);
    runtime.hideMode = record.hideMode;
    runtime.hideModeBeforePin = record.hideModeBeforePin;
    runtime.autoHideDelayMs = record.autoHideDelayMs;
    runtime.state.pinned = phoneHideModeKeepsVisible(record.hideMode);
    resetDeadSession(record.id);
    if (online && shouldRestartOwnedScrcpy(runtime.scrcpySerial, serial, runtime.spawnedByUs)) {
      runtime.scrcpySerial = serial;
      restartOwned(record.id, runtime.state.phase == SessionPhase::Visible);
      runtimeFor(record.id).wasOnline = online;
      continue;
    }
    runtime.scrcpySerial = serial;
    runtime.displayId = record.displayId;
    if (runtime.stopping) {
      runtimeFor(record.id).wasOnline = online;
      continue;
    }
    if (online && !runtime.wasOnline) {
      applyStep(record.id, reduceSession(runtime.state, config, SessionEvent::DeviceOnline), false, nullptr);
    } else if (!online && runtime.wasOnline) {
      applyStep(record.id, reduceSession(runtime.state, config, SessionEvent::DeviceOffline), false, nullptr);
    }
    runtimeFor(record.id).wasOnline = online;
  }
}

void PhoneController::applyStep(const QString &id, const SessionStep &step, bool show, const DockGeometry *dock)
{
  auto &runtime = runtimeFor(id);
  runtime.state = step.state;
  if (!step.notice.isEmpty()) {
    noteStatus(noticeText(step.notice));
  }
  switch (step.action) {
  case SessionAction::SpawnHidden:
    spawn(id, false, nullptr);
    break;
  case SessionAction::SpawnVisible:
    spawn(id, true, dock);
    break;
  case SessionAction::Show:
    if (dock != nullptr) {
      runtime.dock = *dock;
    }
    present(id);
    break;
  case SessionAction::Hide:
    conceal(id);
    break;
  case SessionAction::Stop:
    conceal(id);
    break;
  case SessionAction::Notify:
  case SessionAction::None:
    if (show) {
      present(id);
    } else {
      syncPersistentEdgeBars();
    }
    break;
  }
}

qint64 PhoneController::findRunningScrcpy(const QString &serial, const QString &phoneId) const
{
  for (const auto &running : parseScrcpyProcessList(readProcessTable())) {
    if (shouldAdoptRunningScrcpy(running.args, serial, phoneId) && scrcpyProcessAlive(running.pid)) {
      return running.pid;
    }
  }
  return 0;
}

bool PhoneController::scrcpyRuntimeAlive(const Runtime &runtime) const
{
  if (runtime.process != nullptr) {
    return runtime.process->state() != QProcess::NotRunning;
  }
  if (runtime.adoptedPid > 0) {
    return scrcpyProcessAlive(runtime.adoptedPid);
  }
  return false;
}

void PhoneController::resetDeadSession(const QString &id)
{
  auto &runtime = runtimeFor(id);
  if (runtime.stopping) {
    return;
  }
  const bool tracked = runtime.process != nullptr || runtime.adoptedPid > 0 || runtime.spawnedByUs;
  if (!tracked) {
    return;
  }
  if (scrcpyRuntimeAlive(runtime)) {
    return;
  }
  qInfo("phone %s scrcpy is gone; resetting the session to idle", qPrintable(id));
  runtime.process = nullptr;
  runtime.adoptedPid = 0;
  runtime.spawnedByUs = false;
  runtime.state = resetDeadScrcpySession(runtime.state, false);
  conceal(id);
}

void PhoneController::spawn(const QString &id, bool show, const DockGeometry *dock)
{
  if (!show) {
    return;
  }
  resetDeadSession(id);
  auto &runtime = runtimeFor(id);
  const bool alive = runtime.process != nullptr && runtime.process->state() != QProcess::NotRunning;
  if (ownedProcessBlocksSpawn(alive, runtime.stopping)) {
    if (show) {
      present(id);
    }
    return;
  }
  if (runtime.stopping) {
    runtime.restartAfterStop = true;
    runtime.restartShow = show;
    return;
  }
  const auto serial = runtime.scrcpySerial;
  if (const auto existing = findRunningScrcpy(serial, id); existing > 0) {
    runtime.adoptedPid = existing;
    runtime.spawnedByUs = false;
    runtime.state = reduceSession(runtime.state, sessionConfig(), SessionEvent::Adopted).state;
    qInfo("phone %s adopted running scrcpy pid %lld", qPrintable(id), static_cast<long long>(existing));
    if (show) {
      startLaunchWatchdog(id);
      present(id);
    }
    noteStatus(tr("Using the scrcpy window that is already open for this phone."));
    return;
  }
  const auto program = scrcpyProgram();
  if (program.isEmpty()) {
    runtime.state.phase = SessionPhase::Failed;
    noteStatus(tr("scrcpy was not found. Set its path in Monitor layout. The desktop pointer was not captured."));
    settleEdgeIndicator(id);
    return;
  }
  PhoneStore store(Settings::store());
  const auto record = store.phone(id);
  ScrcpyRequest request;
  request.serial = serial;
  request.phoneId = id;
  request.windowTitle = scrcpyWindowTitle(id, record.has_value() ? phoneDisplayName(*record) : id);
  request.displayId = record.has_value() ? record->displayId : -1;
  request.audio = !(record.has_value() && record->audioMuted);
  request.placeWindow = true;
  if (show && dock != nullptr) {
    const QRect placed = sanitizedPhoneDockRect(mapDockRectToWindowSystem(dock->video));
    if (!placed.isValid()) {
      qWarning("phone %s dock geometry is unusable; not spawning scrcpy", qPrintable(id));
      runtime.state.phase = SessionPhase::Failed;
      settleEdgeIndicator(id);
      return;
    }
    request.x = placed.x();
    request.y = placed.y();
    request.width = placed.width();
    request.height = placed.height();
    runtime.dock = *dock;
    logDockPlacement(id, *dock);
  } else {
    const QRect hidden = runtime.dock.video.isValid()
                             ? sanitizedPhoneDockRect(mapDockRectToWindowSystem(runtime.dock.video))
                             : hiddenScrcpyPlacement(runtime.monitor);
    const QRect placed = hidden.isValid() ? hidden : hiddenScrcpyPlacement(runtime.monitor);
    request.x = placed.x();
    request.y = placed.y();
    request.width = placed.width();
    request.height = placed.height();
  }
  auto *process = new QProcess(this);
  process->setProcessEnvironment(toolEnvironment());
  process->setProgram(program);
  process->setArguments(scrcpyArguments(request));
#if defined(Q_OS_LINUX)
  // scrcpy creates its X window before receiving video. Remapping or resizing it before the
  // first frame can crash scrcpy with a division by zero.
  if (m_control.findWindow) {
    const QString stdbuf = QStandardPaths::findExecutable(QStringLiteral("stdbuf"));
    if (!stdbuf.isEmpty()) {
      QStringList args{QStringLiteral("-oL"), QStringLiteral("-eL"), program};
      args.append(scrcpyArguments(request));
      process->setProgram(stdbuf);
      process->setArguments(args);
      process->setProperty("deskflowWaitForVideo", true);
      process->setProperty("deskflowVideoReady", false);
      const auto capture = [process](bool error) {
        const QByteArray data = error ? process->readAllStandardError() : process->readAllStandardOutput();
        const char *bufferKey = error ? "deskflowErrorBuffer" : "deskflowOutputBuffer";
        QByteArray buffer = process->property(bufferKey).toByteArray() + data;
        static const QRegularExpression texture(
            QStringLiteral(R"(INFO: Texture(?: \([^\r\n]*\))?: [1-9][0-9]*x[1-9][0-9]*)")
        );
        if (texture.match(QString::fromUtf8(buffer)).hasMatch()) {
          process->setProperty("deskflowVideoReady", true);
        }
        process->setProperty(bufferKey, buffer.right(1024));
        if (error) {
          const QByteArray previous = process->property("deskflowErrorOutput").toByteArray();
          process->setProperty("deskflowErrorOutput", (previous + data).right(8192));
        }
      };
      connect(process, &QProcess::readyReadStandardOutput, this, [capture]() { capture(false); });
      connect(process, &QProcess::readyReadStandardError, this, [capture]() { capture(true); });
    }
  }
#endif
  runtime.process = process;
  runtime.spawnedByUs = true;
  runtime.adoptedPid = 0;
  connect(process, &QProcess::finished, this, [this, id, process](int exitCode, QProcess::ExitStatus status) {
    auto &runtime = runtimeFor(id);
    if (runtime.process == process) {
      const auto stderrText =
          QString::fromUtf8(process->property("deskflowErrorOutput").toByteArray() + process->readAllStandardError())
              .trimmed();
      if (runtime.stopping) {
        qInfo("phone %s hidden scrcpy stopped", qPrintable(id));
      } else {
        qWarning(
            "phone %s scrcpy exited: code %d status %s%s%s", qPrintable(id), exitCode,
            status == QProcess::CrashExit ? "crash" : "normal",
            stderrText.isEmpty() ? "" : " stderr: ", qPrintable(stderrText)
        );
      }
      settleEdgeIndicator(id);
      runtime.prewarmHideGeneration += 1;
      const bool restart = runtime.restartAfterStop;
      const bool showAgain = runtime.restartShow;
      runtime.process = nullptr;
      runtime.spawnedByUs = false;
      runtime.stopping = false;
      runtime.restartAfterStop = false;
      if (restart) {
        runtime.state.phase = showAgain ? SessionPhase::Visible : SessionPhase::Idle;
        if (showAgain) {
          showEdgeIndicator(id, static_cast<int>(runtime.side), QStringLiteral("loading"));
          spawn(id, true, &runtimeFor(id).dock);
          if (!phoneIsActive(id)) {
            settleEdgeIndicator(id);
          }
        }
      } else if (runtime.state.phase != SessionPhase::Idle && runtime.state.phase != SessionPhase::Failed) {
        runtime.state.phase = SessionPhase::Idle;
        conceal(id);
        noteStatus(tr("scrcpy closed."));
      }
    }
    process->deleteLater();
  });
  connect(process, &QProcess::errorOccurred, this, [this, id, process](QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart) {
      return;
    }
    auto &runtime = runtimeFor(id);
    if (runtime.process == process) {
      qWarning("phone %s scrcpy failed to start", qPrintable(id));
      settleEdgeIndicator(id);
      runtime.process = nullptr;
      runtime.spawnedByUs = false;
      runtime.stopping = false;
      runtime.restartAfterStop = false;
      runtime.state.phase = SessionPhase::Idle;
      conceal(id);
    }
  });
  qInfo("phone %s starting scrcpy", qPrintable(id));
  startLaunchWatchdog(id);
  process->start();
  if (show) {
    present(id);
  } else {
    auto &hiddenRuntime = runtimeFor(id);
    hiddenRuntime.prewarmHideStartedAt = QDateTime::currentMSecsSinceEpoch();
    hiddenRuntime.prewarmHideGeneration += 1;
    hideHiddenScrcpy(id, hiddenRuntime.prewarmHideGeneration);
  }
}

void PhoneController::hideHiddenScrcpy(const QString &id, int generation)
{
  auto &runtime = runtimeFor(id);
  if (runtime.prewarmHideGeneration != generation) {
    return;
  }
  const bool presentRequested =
      runtime.state.phase != SessionPhase::Prewarming && runtime.state.phase != SessionPhase::HiddenReady;
  if (prewarmHideStep(scrcpyRuntimeAlive(runtime), presentRequested, false, 0) == PrewarmHideStep::Abort) {
    return;
  }
  const QRect hidden = runtime.dock.video.isValid()
                           ? sanitizedPhoneDockRect(mapDockRectToWindowSystem(runtime.dock.video))
                           : hiddenScrcpyPlacement(runtime.monitor);
  moveForeignWindow(
      scrcpyWindowMatch(id), hidden.isValid() ? hidden : hiddenScrcpyPlacement(runtime.monitor), false,
      [this, id, generation](bool hiddenOk) {
        auto &runtime = runtimeFor(id);
        if (runtime.prewarmHideGeneration != generation) {
          return;
        }
        const bool presentRequested =
            runtime.state.phase != SessionPhase::Prewarming && runtime.state.phase != SessionPhase::HiddenReady;
        const int elapsedMs = runtime.prewarmHideStartedAt > 0
                                  ? static_cast<int>(QDateTime::currentMSecsSinceEpoch() - runtime.prewarmHideStartedAt)
                                  : 0;
        const auto step = prewarmHideStep(scrcpyRuntimeAlive(runtime), presentRequested, hiddenOk, elapsedMs);
        if (step == PrewarmHideStep::Abort) {
          return;
        }
        if (hiddenOk && runtime.state.phase == SessionPhase::Prewarming) {
          runtime.state = reduceSession(runtime.state, sessionConfig(), SessionEvent::PrewarmOk).state;
        }
        if (elapsedMs >= 15000) {
          if (runtime.state.phase == SessionPhase::Prewarming) {
            runtime.state = reduceSession(runtime.state, sessionConfig(), SessionEvent::PrewarmOk).state;
          }
          return;
        }
        QTimer::singleShot(80, this, [this, id, generation]() { hideHiddenScrcpy(id, generation); });
      },
      true
  );
}

void PhoneController::retryPresentMove(const QString &id, int attempt)
{
  auto &runtime = runtimeFor(id);
  if (runtime.state.phase != SessionPhase::Visible || runtime.stopping) {
    return;
  }
  const QRect placed = sanitizedPhoneDockRect(mapDockRectToWindowSystem(runtime.dock.video));
  if (!placed.isValid()) {
    return;
  }
  const int generation = runtime.launchGeneration;
  const int retryGeneration = runtime.retryGeneration;
  moveForeignWindow(scrcpyWindowMatch(id), placed, true, [this, id, attempt, generation, retryGeneration](bool moved) {
    auto &current = runtimeFor(id);
    if (current.state.phase != SessionPhase::Visible || current.stopping || current.launchGeneration != generation ||
        current.retryGeneration != retryGeneration) {
      return;
    }
    if (moved) {
      applyPhoneWindowAbove(id);
      reshowHelperBezel(id);
      finishConnection(id);
      return;
    }
    // A cold start needs longer than showing a previously hidden, prewarmed window.
    if (presentMoveShouldRetry(false, attempt + 1, 100)) {
      QTimer::singleShot(80, this, [this, id, attempt, generation, retryGeneration]() {
        const auto &next = runtimeFor(id);
        if (next.launchGeneration == generation && next.retryGeneration == retryGeneration) {
          retryPresentMove(id, attempt + 1);
        }
      });
    }
  });
}

void PhoneController::moveForeignWindow(
    const QString &title, const QRect &geometry, bool show, const std::function<void(bool ok)> &done, bool onlyVisible
)
{
  if (!m_control.findWindow) {
    if (done) {
      done(false);
    }
    return;
  }
  runToolAsync(
      QStringLiteral("xdotool"), xdotoolSearchWindowArgs(title, onlyVisible && !show), 1500,
      [this, geometry, show, done, title](int, const QString &listed) {
        const auto id = listed.trimmed().split(QLatin1Char('\n'), Qt::SkipEmptyParts).value(0);
        if (id.isEmpty()) {
          if (done) {
            done(false);
          }
          return;
        }
        if (show) {
          for (auto it = m_runtimes.cbegin(); it != m_runtimes.cend(); ++it) {
            const bool waitingForVideo = it->process != nullptr &&
                                         it->process->property("deskflowWaitForVideo").toBool() &&
                                         !it->process->property("deskflowVideoReady").toBool();
            if (scrcpyWindowMatch(it.key()) == title &&
                (it->state.phase != SessionPhase::Visible || it->stopping || waitingForVideo)) {
              if (done) {
                done(false);
              }
              return;
            }
          }
        }
        if (!show) {
          runToolAsync(
              QStringLiteral("xdotool"), {QStringLiteral("windowunmap"), id}, 1500,
              [done](int code, const QString &) {
                if (done) {
                  done(code == 0);
                }
              }
          );
          return;
        }
        runToolAsync(
            QStringLiteral("xdotool"),
            {QStringLiteral("windowunmap"), id, QStringLiteral("windowmap"), id, QStringLiteral("windowmove"), id,
             QString::number(geometry.x()), QString::number(geometry.y()), QStringLiteral("windowsize"), id,
             QString::number(geometry.width()), QString::number(geometry.height()), QStringLiteral("windowraise"), id,
             QStringLiteral("windowactivate"), id},
            2000,
            [done](int code, const QString &) {
              if (done) {
                done(code == 0);
              }
            }
        );
      }
  );
}

void PhoneController::injectKeys(const QString &title, const QString &combo, const std::function<void(bool ok)> &done)
{
  if (!m_control.injectKeys) {
    if (done) {
      done(false);
    }
    return;
  }
  runToolAsync(
      QStringLiteral("xdotool"),
      {QStringLiteral("search"), QStringLiteral("--name"), title, QStringLiteral("windowactivate"),
       QStringLiteral("--sync"), QStringLiteral("key"), QStringLiteral("--clearmodifiers"), combo},
      2000,
      [done](int code, const QString &) {
        if (done) {
          done(code == 0);
        }
      }
  );
}

void PhoneController::positionForeign(const QString &id)
{
  auto &runtime = runtimeFor(id);
  const quintptr window = findDesktopWindowByTitle(scrcpyWindowMatch(id));
  const quintptr active = activeDesktopWindow();
  const bool mapped = runtime.phoneMapped && (window == 0 || desktopWindowMapped(window));
  const bool phoneActive = active != 0 && desktopWindowTitleContains(active, scrcpyWindowMatch(id));
  const bool bezelActive =
      runtime.bezel != nullptr && runtime.bezel->isVisible() && static_cast<quintptr>(runtime.bezel->winId()) == active;
  if (!phonePresentNeedsRemap(mapped, phoneActive, bezelActive, phoneHideModeKeepsVisible(runtime.hideMode))) {
    runtime.phoneMapped = true;
    applyPhoneWindowAbove(id);
    finishConnection(id);
    return;
  }
  const QRect placed = sanitizedPhoneDockRect(mapDockRectToWindowSystem(runtime.dock.video));
  if (!placed.isValid()) {
    return;
  }
  const int generation = runtime.launchGeneration;
  const int retryGeneration = ++runtime.retryGeneration;
  moveForeignWindow(scrcpyWindowMatch(id), placed, true, [this, id, generation, retryGeneration](bool moved) {
    auto &current = runtimeFor(id);
    if (current.state.phase != SessionPhase::Visible || current.stopping || current.launchGeneration != generation ||
        current.retryGeneration != retryGeneration) {
      return;
    }
    if (!moved) {
      retryPresentMove(id, 1);
      return;
    }
    applyPhoneWindowAbove(id);
    reshowHelperBezel(id);
    finishConnection(id);
  });
  runtime.phoneMapped = true;
  if (m_control.warpPointer) {
    runToolAsync(
        QStringLiteral("xdotool"),
        {QStringLiteral("mousemove"), QString::number(runtime.dock.pointer.x()),
         QString::number(runtime.dock.pointer.y())},
        1000, [](int, const QString &) {}
    );
  }
}

void PhoneController::present(const QString &id)
{
  if (m_presenting.contains(id)) {
    return;
  }
  m_presenting.insert(id);
  runtimeFor(id).prewarmHideGeneration += 1;
  resetDeadSession(id);
  auto &runtime = runtimeFor(id);
  runtime.dock.video = sanitizedPhoneDockRect(runtime.dock.video);
  if (runtime.dock.bezel.width() > 0 && runtime.dock.bezel.height() > 0) {
    const QRect bezel = sanitizedPhoneDockRect(runtime.dock.bezel);
    if (bezel.isValid()) {
      runtime.dock.bezel = bezel;
    }
  }
  if (!runtime.dock.video.isValid()) {
    m_presenting.remove(id);
    settleEdgeIndicator(id);
    return;
  }
  if (!scrcpyRuntimeAlive(runtime) && runtime.state.phase != SessionPhase::Failed) {
    qInfo("phone %s present found no scrcpy process; spawning again", qPrintable(id));
    m_presenting.remove(id);
    spawn(id, true, &runtimeFor(id).dock);
    return;
  }
  if (runtime.bezel == nullptr) {
    const bool userPlaced = deskflow::usesPortalPhoneEdges(QGuiApplication::platformName());
    runtime.bezel = new PhoneBezel(id, userPlaced);
    if (!userPlaced) {
      runtime.sensor = new PhoneExitSensor();
    }
    connect(
        runtime.bezel, &PhoneBezel::hideOptionsChanged, this,
        [this](const QString &phoneId, const QString &mode, int delayMs) {
          BezelHelperEvent event;
          event.phoneId = phoneId;
          event.action = QStringLiteral("options");
          event.hideMode = mode;
          event.autoHideDelayMs = delayMs;
          event.event = QStringLiteral("action");
          handleBezelHelperEvent(event);
        }
    );
    connect(runtime.bezel, &PhoneBezel::optionsOpenChanged, this, [this](const QString &phoneId, bool open) {
      auto &runtime = runtimeFor(phoneId);
      runtime.optionsOpen = open;
      if (!open) {
        runtime.popupClosedAt = QDateTime::currentMSecsSinceEpoch();
        runtime.bezelShownAt = runtime.popupClosedAt;
        restorePhoneFocus(phoneId);
      }
    });
    connect(runtime.bezel, &PhoneBezel::pinToggled, this, [this](const QString &phoneId, bool pinned) {
      auto &runtime = runtimeFor(phoneId);
      const QString oldMode = runtime.hideMode;
      PhoneRecord mode;
      mode.hideMode = runtime.hideMode;
      mode.hideModeBeforePin = runtime.hideModeBeforePin;
      mode.pinned = runtime.state.pinned;
      mode = applyPhonePinButton(mode, pinned);
      runtime.state.pinned = mode.pinned;
      runtime.hideMode = mode.hideMode;
      runtime.hideModeBeforePin = mode.hideModeBeforePin;
      PhoneStore modeStore(Settings::store());
      auto modeRecord = modeStore.phone(phoneId);
      if (modeRecord.has_value()) {
        modeRecord->pinned = mode.pinned;
        modeRecord->hideMode = mode.hideMode;
        modeRecord->hideModeBeforePin = mode.hideModeBeforePin;
        modeStore.save(*modeRecord);
      }
      applyPhoneWindowAbove(phoneId);
      noteHideModeChange(phoneId, oldMode);
      if (m_bezelHelperReady) {
        sendBezelHelper(bezelHelperCommand(phoneId, QStringLiteral("update")));
      }
    });
    connect(runtime.bezel, &PhoneBezel::keyRequested, this, [this](const QString &phoneId, PhoneKey key) {
      sendKey(phoneId, key);
    });
    connect(runtime.bezel, &PhoneBezel::clipboardRequested, this, [this](const QString &phoneId) {
      openClipboardEditor(phoneId);
    });
    connect(runtime.bezel, &PhoneBezel::pasteRequested, this, [this](const QString &phoneId) {
      const auto text = QGuiApplication::clipboard()->text();
      executeClipboard(phoneId, ClipboardIntent::SendAndPaste, text);
    });
    connect(runtime.bezel, &PhoneBezel::hideRequested, this, [this](const QString &phoneId) {
      applyStep(
          phoneId, reduceSession(runtimeFor(phoneId).state, sessionConfig(), SessionEvent::HideRequested), false,
          nullptr
      );
    });
    connect(runtime.bezel, &PhoneBezel::muteToggled, this, [this](const QString &phoneId, bool muted) {
      toggleMute(phoneId, muted);
    });
    connect(runtime.bezel, &PhoneBezel::appsRequested, this, [this](const QString &phoneId) {
      openPinnedApps(phoneId, runtimeFor(phoneId).bezel);
    });
    connect(
        runtime.bezel, &PhoneBezel::appLaunchRequested, this,
        [this](const QString &phoneId, const QString &packageName) { launchApp(phoneId, packageName); }
    );
    connect(runtime.bezel, &PhoneBezel::filesDropped, this, [this](const QString &phoneId, const QStringList &paths) {
      const auto serial = runtimeFor(phoneId).scrcpySerial;
      for (const auto &path : paths) {
        const auto command = pushFileCommand(serial, path);
        if (!command.args.isEmpty()) {
          runToolAsync(adbProgram(), command.args, 20000, [this](int code, const QString &output) {
            if (code != 0) {
              noteStatus(tr("A file could not be copied to the phone. %1").arg(briefOutput(output)));
            }
          });
        }
      }
      noteStatus(tr("Files were copied to Download on the phone. Dropping on the picture uses scrcpy itself."));
    });
  }
  PhoneStore store(Settings::store());
  const auto record = store.phone(id);
  runtime.bezel->setDisplayName(record.has_value() ? phoneDisplayName(*record) : id);
  runtime.bezel->setHideMode(runtime.hideMode, runtime.autoHideDelayMs);
  runtime.bezel->setPinned(runtime.state.pinned);
  runtime.bezel->setMuted(record.has_value() && record->audioMuted);
  runtime.bezel->setBattery(runtime.battery, runtime.batteryCharging);
  if (record.has_value()) {
    runtime.bezel->setApps(record->apps);
  }
  runtime.bezel->applyTheme(phoneBezelPalette(desktopPrefersDark(), QApplication::palette()));
  const QRect work = workAreaForMonitor(runtime.monitor);
  runtime.bezel->setMaximumBezelHeight(std::min(runtime.dock.video.height(), work.height()));
  runtime.dock = fitBezelToContent(runtime.dock, runtime.bezel->compactSize(), work);
  runtime.bezelShownAt = QDateTime::currentMSecsSinceEpoch();
  const bool helperShown = ensureBezelHelper();
  if (helperShown) {
    runtime.bezel->hide();
    sendBezelHelper(bezelHelperCommand(id, QStringLiteral("show")));
    logDockPlacement(id, runtime.dock);
  } else if (runtime.bezel->userPlaced()) {
    if (phoneBezelShouldShow(true, runtime.controlsOpened, false)) {
      runtime.bezel->show();
      runtime.bezel->raise();
    } else {
      runtime.bezel->hide();
    }
  } else {
    runtime.bezel->setGeometry(runtime.dock.bezel);
    runtime.bezel->show();
    if (runtime.sensor != nullptr) {
      runtime.sensor->setGeometry(sensorRect(runtime.dock));
      runtime.sensor->show();
    }
  }
  positionForeign(id);
  refreshEdges();
  QTimer::singleShot(phonePassThroughGraceMs(), this, [this] { refreshEdges(); });
  showKeyboardHint(id);
  m_presenting.remove(id);
}

void PhoneController::conceal(const QString &id)
{
  if (m_runtimes.contains(id)) {
    // A hide requested by the user cancels any queued reopening.
    m_runtimes[id].restartAfterStop = false;
    m_runtimes[id].restartShow = false;
  }
  stopOwned(id);
}

void PhoneController::stopSessionProcess(const QString &id)
{
  auto &runtime = runtimeFor(id);
  if (runtime.spawnedByUs && runtime.process != nullptr && runtime.process->state() != QProcess::NotRunning) {
    if (!runtime.stopping) {
      runtime.stopping = true;
      auto *process = runtime.process;
      qInfo("phone %s stopping scrcpy", qPrintable(id));
      process->terminate();
      QPointer<QProcess> guarded(process);
      QTimer::singleShot(m_destroying ? 0 : 1000, process, [guarded]() {
        if (guarded && guarded->state() != QProcess::NotRunning) {
          guarded->kill();
        }
      });
      if (m_destroying) {
        if (!process->waitForFinished(200)) {
          process->kill();
          process->waitForFinished(200);
        }
      }
    }
    return;
  }
#if defined(Q_OS_UNIX)
  if (runtime.adoptedPid > 0) {
    if (runtime.stopping) {
      return;
    }
    const qint64 pid = runtime.adoptedPid;
    bool managed = false;
    for (const auto &running : parseScrcpyProcessList(readProcessTable())) {
      if (running.pid == pid && scrcpyCommandIsDeskflowManaged(running.args, id)) {
        managed = true;
        break;
      }
    }
    if (managed && scrcpyProcessAlive(pid)) {
      runtime.stopping = true;
      ::kill(static_cast<pid_t>(pid), SIGTERM);
      auto *timer = new QTimer(this);
      const qint64 started = QDateTime::currentMSecsSinceEpoch();
      connect(timer, &QTimer::timeout, this, [this, id, pid, timer, started]() {
        const auto it = m_runtimes.constFind(id);
        if (it == m_runtimes.cend() || it->adoptedPid != pid) {
          timer->stop();
          timer->deleteLater();
          return;
        }
        if (scrcpyProcessAlive(pid)) {
          if (QDateTime::currentMSecsSinceEpoch() - started >= 1000) {
            ::kill(static_cast<pid_t>(pid), SIGKILL);
          }
          return;
        }
        timer->stop();
        timer->deleteLater();
        auto &current = runtimeFor(id);
        current.adoptedPid = 0;
        current.stopping = false;
        current.spawnedByUs = false;
        const bool restart = current.restartAfterStop && current.restartShow;
        current.restartAfterStop = false;
        if (restart) {
          current.state.phase = SessionPhase::Visible;
          spawn(id, true, &current.dock);
        }
      });
      timer->start(50);
      return;
    }
    runtime.adoptedPid = 0;
  }
#endif
  runtime.stopping = false;
  runtime.spawnedByUs = false;
}

void PhoneController::stopOwned(const QString &id)
{
  auto &runtime = runtimeFor(id);
  runtime.launchGeneration += 1;
  runtime.windowReady = false;
  runtime.state = phoneSessionAfterHide(runtime.state, sessionConfig());
  if (runtime.bezel != nullptr) {
    runtime.bezel->hide();
  }
  if (m_bezelHelper != nullptr && !m_bezelHelperFailed) {
    sendBezelHelper(bezelHelperCommand(id, QStringLiteral("hide")));
  }
  runtime.controlsOpened = false;
  if (runtime.sensor != nullptr) {
    runtime.sensor->hide();
  }
  runtime.prewarmHideGeneration += 1;

  // Terminating the session closes its window without a delayed unmap that could affect a reopened session.
  stopSessionProcess(id);

  if (runtime.bezel != nullptr) {
    disconnect(runtime.bezel, nullptr, this, nullptr);
    if (m_destroying) {
      delete runtime.bezel;
    } else {
      runtime.bezel->deleteLater();
    }
  }
  if (runtime.sensor != nullptr) {
    if (m_destroying) {
      delete runtime.sensor;
    } else {
      runtime.sensor->deleteLater();
    }
  }
  runtime.bezel = nullptr;
  runtime.sensor = nullptr;
  runtime.phoneMapped = false;
  runtime.pointerOutsideMs = 0;
  runtime.state.phase = SessionPhase::Idle;
  runtime.leave = {};
  runtime.bezelHot = false;
  runtime.chromeSeen = false;
  runtime.optionsOpen = false;
  if (!m_destroying) {
    m_edgeSafety.clear(id, -1);
    m_edgeBars.settle(id, -1);
    syncPersistentEdgeBars();
    refreshEdges();
  }
}

void PhoneController::restartOwned(const QString &id, bool show)
{
  if (!show) {
    conceal(id);
    return;
  }
  auto &runtime = runtimeFor(id);
  const auto dock = runtime.dock;
  const auto monitor = runtime.monitor;
  const auto fraction = runtime.fraction;
  const auto side = runtime.side;
  const auto trigger = runtime.trigger;
  runtime.restartAfterStop = true;
  runtime.restartShow = show;
  stopOwned(id);
  auto &restarted = runtimeFor(id);
  restarted.dock = dock;
  restarted.monitor = monitor;
  restarted.fraction = fraction;
  restarted.side = side;
  restarted.trigger = trigger;
  restarted.restartAfterStop = true;
  restarted.restartShow = show;
  restarted.state.phase = SessionPhase::Visible;
  showEdgeIndicator(id, static_cast<int>(side), QStringLiteral("loading"));
  if (!runtimeFor(id).stopping) {
    runtimeFor(id).restartAfterStop = false;
    spawn(id, true, &runtimeFor(id).dock);
  }
}

void PhoneController::startLaunchWatchdog(const QString &id)
{
  auto &runtime = runtimeFor(id);
  const int generation = ++runtime.launchGeneration;
  runtime.windowReady = false;
  runtime.launchStartedAt = QDateTime::currentMSecsSinceEpoch();
  if (!m_control.findWindow) {
    return;
  }
  QTimer::singleShot(phoneEdgeSafetyTimeoutMs(QStringLiteral("loading")), this, [this, id, generation]() {
    auto it = m_runtimes.find(id);
    if (it == m_runtimes.end() || it->launchGeneration != generation || it->state.phase != SessionPhase::Visible ||
        it->windowReady) {
      return;
    }
    qWarning("phone %s window did not appear within 8 seconds; stopping scrcpy", qPrintable(id));
    conceal(id);
    noteStatus(tr("The phone window did not open in time. Use its hot edge to try again."));
  });
}

void PhoneController::finishConnection(const QString &id)
{
  auto &runtime = runtimeFor(id);
  if (!runtime.windowReady && runtime.launchStartedAt > 0) {
    qInfo(
        "phone %s window positioned %lld ms after starting scrcpy", qPrintable(id),
        static_cast<long long>(QDateTime::currentMSecsSinceEpoch() - runtime.launchStartedAt)
    );
  }
  runtime.windowReady = true;
  settleEdgeIndicator(id);
}

void PhoneController::passThroughPhone(const QString &id, const QPoint &trigger, bool concealPhone)
{
  if (m_core != nullptr) {
    m_core->sendPhoneSwitch(deskflow::encodePhonePass(id, trigger.x(), trigger.y()));
  }
  if (concealPhone) {
    conceal(id);
  }
}

void PhoneController::handlePhoneEdgeHit(
    const QString &phoneId, double fraction, const QRect &monitor, ScreenEdge side, const QPoint &trigger,
    bool shiftHeld
)
{
  // Keep the identifier alive: opening or hiding a phone rebuilds the portal edges and local edge bars.
  const QString id = phoneId;
  auto &runtime = runtimeFor(id);
  const bool visible = phoneEdgeReportsVisible(runtime.phoneMapped, m_presenting.contains(id));
  const bool pinned = phoneHideModeKeepsVisible(runtime.hideMode);
  const bool hasBridge = phoneBridgeFor(currentBridges(), id).has_value();
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  PhoneEdgeHit hit;
  hit.phoneVisible = visible;
  hit.pinned = pinned;
  hit.shiftHeld = shiftHeld;
  hit.hasBridge = hasBridge;
  hit.graceActive = phonePassThroughGraceActive(now, runtime.bezelShownAt);
  const auto decision = decidePhoneEdgeHit(hit);
  if (decision.intent == PhoneEdgeIntent::Ignore) {
    return;
  }
  if (decision.intent == PhoneEdgeIntent::PassThrough) {
    settleEdgeIndicator(id, static_cast<int>(side));
    passThroughPhone(id, trigger, decision.concealPhone);
    return;
  }
  showEdgeIndicator(id, static_cast<int>(side), QStringLiteral("loading"));
  enterPhone(id, fraction, monitor, side, trigger);
}

void PhoneController::enterPhone(
    const QString &id, double fraction, const QRect &monitor, ScreenEdge side, const QPoint &trigger
)
{
  PhoneStore store(Settings::store());
  const auto record = store.phone(id);
  if (!record.has_value() || !record->placed) {
    settleEdgeIndicator(id);
    return;
  }
  resetDeadSession(id);
  auto &runtime = runtimeFor(id);
  const bool hasBridge = phoneBridgeFor(currentBridges(), id).has_value();
  if (!phoneHotEdgeStaysArmed(runtime.phoneMapped, runtime.hideMode, hasBridge) &&
      phonePinnedSessionIgnoresHotEdge(runtime.phoneMapped, runtime.hideMode)) {
    settleEdgeIndicator(id);
    return;
  }
  if (!runtime.wasOnline || runtime.scrcpySerial.isEmpty()) {
    noteStatus(tr("That phone is offline, so the edge does nothing. It is not marked Disabled."));
    settleEdgeIndicator(id);
    return;
  }
  runtime.fraction = fraction;
  runtime.side = side;
  runtime.monitor = monitor;
  runtime.trigger = trigger;
  const QPoint hit = m_control.warpPointer ? QCursor::pos() : trigger;
  runtime.trigger = hit;
  auto dock = placePhoneDock(monitor, workAreaForMonitor(monitor), side, record->width, record->height, hit, 148);
  dock.video = sanitizedPhoneDockRect(dock.video);
  dock.bezel = sanitizedPhoneDockRect(dock.bezel);
  if (!dock.video.isValid()) {
    qWarning("phone %s dock geometry is unusable", qPrintable(id));
    settleEdgeIndicator(id);
    return;
  }
  runtime.dock = dock;
  logDockPlacement(id, dock);
  const bool opening = runtime.state.phase != SessionPhase::Visible;
  const auto step = reduceSession(runtime.state, sessionConfig(), SessionEvent::EdgeEntered);
  if (opening) {
    showEdgeIndicator(id, static_cast<int>(side), QStringLiteral("loading"));
  }
  applyStep(id, step, true, &dock);
  if (opening && phoneIsActive(id)) {
    if (m_geometryBusy) {
      m_geometryRefreshPending = true;
    } else {
      refreshPhoneGeometry();
    }
  }
}

void PhoneController::watchBezelFocus()
{
  if (!m_bezelHelperFailed &&
      (m_bezelHelper != nullptr ||
       phoneBezelHelperWanted(QGuiApplication::platformName(), qEnvironmentVariable("DISPLAY")))) {
    return;
  }
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  const quintptr active = activeDesktopWindow();
  const auto ids = m_runtimes.keys();
  for (const auto &id : ids) {
    auto &runtime = m_runtimes[id];
    if (runtime.state.phase != SessionPhase::Visible || runtime.bezel == nullptr || runtime.bezel->userPlaced()) {
      continue;
    }
    const bool restoreGrace = phoneFocusRestoreGraceActive(now, runtime.popupClosedAt);
    const bool grace = now - runtime.bezelShownAt < phoneShowGraceMs() || restoreGrace;
    const bool phoneActive = active != 0 && desktopWindowTitleContains(active, scrcpyWindowMatch(id));
    const bool optionsActive =
        runtime.optionsOpen || runtime.popupCount > 0 || (runtime.bezel != nullptr && runtime.bezel->optionsOpen());
    const QRect video = mapDockRectToWindowSystem(runtime.dock.video);
    const QRect bezelRect = mapDockRectToWindowSystem(runtime.dock.bezel);
    QRect optionsRect;
    if (optionsActive && runtime.bezel->optionsFrameGeometry().isValid()) {
      optionsRect = mapDockRectToWindowSystem(runtime.bezel->optionsFrameGeometry());
    }
    const quintptr bezelWin = runtime.bezel->isVisible() ? static_cast<quintptr>(runtime.bezel->winId()) : 0;
    const auto sample = sampleBezelDesktop(bezelWin, runtime.bezel->optionsWinId(), bezelRect, optionsRect, active);
    const bool interaction = phoneBezelInteractionActive(
        sample.pointerInBezel, sample.pointerInOptions, sample.buttonPressedOnBezel, sample.bezelOrChildFocused,
        sample.activeWindowIsBezelOrChild, optionsActive
    );
    const bool bezelActive = interaction || (runtime.bezel->isVisible() && bezelWin == active);
    if (optionsActive && !runtime.bezel->isVisible()) {
      runtime.bezel->setGeometry(runtime.dock.bezel);
      runtime.bezel->show();
      runtime.bezel->raise();
    }
    if (phoneHideModeKeepsVisible(runtime.hideMode) ||
        (phoneHideModeHidesOnPointerLeave(runtime.hideMode) && !optionsActive) ||
        phoneBezelKeepsFocus(grace, bezelActive, phoneActive || optionsActive)) {
      if (phoneHideModeHidesOnPointerLeave(runtime.hideMode)) {
        const QPoint pointer = desktopPointerPosition();
        const bool inside = video.contains(pointer) || sample.pointerInBezel || sample.pointerInOptions ||
                            bezelRect.contains(pointer) || (optionsRect.isValid() && optionsRect.contains(pointer)) ||
                            restoreGrace;
        if (advancePhonePointerLeave(inside, optionsActive, runtime.autoHideDelayMs, 50, runtime.pointerOutsideMs)) {
          const auto again =
              sampleBezelDesktop(bezelWin, runtime.bezel->optionsWinId(), bezelRect, optionsRect, active);
          const QPoint latest = desktopPointerPosition();
          const bool stillInside =
              video.contains(latest) || again.pointerInBezel || again.pointerInOptions || runtime.bezel->optionsOpen();
          if (!stillInside) {
            conceal(id);
          }
        }
      }
      if (!runtime.bezel->isVisible() && (phoneActive || interaction)) {
        runtime.bezelShownAt = now;
        runtime.bezel->setGeometry(runtime.dock.bezel);
        runtime.bezel->show();
        runtime.bezel->raise();
      }
      continue;
    }
    const auto again = sampleBezelDesktop(
        runtime.bezel->isVisible() ? static_cast<quintptr>(runtime.bezel->winId()) : 0, runtime.bezel->optionsWinId(),
        bezelRect, optionsRect, activeDesktopWindow()
    );
    if (phoneBezelInteractionActive(
            again.pointerInBezel, again.pointerInOptions, again.buttonPressedOnBezel, again.bezelOrChildFocused,
            again.activeWindowIsBezelOrChild, runtime.bezel->optionsOpen()
        ) ||
        runtime.popupCount > 0 ||
        phoneFocusRestoreGraceActive(QDateTime::currentMSecsSinceEpoch(), runtime.popupClosedAt)) {
      continue;
    }
    conceal(id);
  }
}

void PhoneController::watchLeave()
{
  if (!featureEnabled()) {
    return;
  }
  watchBezelFocus();
  const auto ids = m_runtimes.keys();
  for (const auto &id : ids) {
    auto &runtime = m_runtimes[id];
    if (runtime.state.phase != SessionPhase::Visible || runtime.bezel == nullptr) {
      continue;
    }
    if (runtime.bezel->userPlaced()) {
      continue;
    }
    bool inside = false;
    if (m_control.warpPointer) {
      QRect edge;
      for (const auto *bar : m_edges) {
        if (bar->phoneId() == id) {
          edge = edge.united(bar->geometry());
        }
      }
      inside =
          combinedContains(runtime.dock.video, runtime.dock.bezel, edge, QCursor::pos(), runtime.bezel->dragActive());
    } else {
      WaylandPointer pointer;
      pointer.onBezel = runtime.bezel->underMouse();
      pointer.onSensor = runtime.sensor != nullptr && runtime.sensor->underMouse();
      pointer.drag = runtime.bezel->dragActive();
      pointer.bezelHot = runtime.bezelHot;
      for (const auto *bar : m_edges) {
        if (bar->phoneId() == id && bar->underMouse()) {
          pointer.onEdge = true;
        }
      }
      const bool onChrome = pointer.onBezel || pointer.onSensor || pointer.onEdge;
      if (onChrome) {
        runtime.chromeSeen = true;
      }
      pointer.lostChrome = false;
      const auto judged = waylandPointerInside(pointer);
      inside = judged.inside;
      runtime.bezelHot = judged.bezelHot;
    }
    LeaveSample sample;
    sample.pinned = runtime.state.pinned;
    sample.insideCombined = inside;
    sample.hysteresisMs = 280;
    const auto leave = advanceLeave(runtime.leave, sample, m_leaveTimer->interval());
    runtime.leave = leave.tracker;
    if (leave.effect == LeaveEffect::Hide) {
      applyStep(id, reduceSession(runtime.state, sessionConfig(), SessionEvent::HideRequested), false, nullptr);
    }
  }
}

void PhoneController::sendKey(const QString &id, PhoneKey key)
{
  const auto serial = runtimeFor(id).scrcpySerial;
  const auto plan = planKey(key, m_control.injectKeys, serial);
  if (plan.inject) {
    injectKeys(scrcpyWindowMatch(id), plan.xdotoolKey, [this](bool ok) {
      if (!ok) {
        noteStatus(tr("Could not send the shortcut to scrcpy."));
      }
    });
    return;
  }
  if (plan.unsupportedWithoutInject) {
    noteStatus(tr("Press the matching scrcpy shortcut in the phone window. This desktop cannot send it."));
    return;
  }
  if (!plan.adb.args.isEmpty()) {
    runToolAsync(adbProgram(), plan.adb.args, 2000, [](int, const QString &) {});
  }
}

void PhoneController::executeClipboard(const QString &id, ClipboardIntent intent, const QString &text)
{
  if (!clipboardTextFits(text)) {
    noteStatus(tr("That text is too long to send to the phone clipboard."));
    return;
  }
  const bool canPaste = m_control.injectKeys && m_control.activateWindow;
  const auto plan = planClipboard(intent, text, canPaste);
  const auto serial = runtimeFor(id).scrcpySerial;
  for (const auto &step : plan.steps) {
    switch (step.op) {
    case ClipOp::SetComputerClipboard:
      QGuiApplication::clipboard()->setText(step.text);
      break;
    case ClipOp::SetDeviceClipboard: {
      const auto command = writeClipboardCommand(serial, step.text);
      if (command.args.isEmpty()) {
        noteStatus(tr("That text is too long to send to the phone clipboard."));
        break;
      }
      runToolAsync(adbProgram(), command.args, 3000, [this](int code, const QString &output) {
        if (code != 0) {
          noteStatus(tr("The phone clipboard could not be written. %1").arg(briefOutput(output)));
        }
      });
      break;
    }
    case ClipOp::FocusWindow:
      moveForeignWindow(scrcpyWindowMatch(id), runtimeFor(id).dock.video, true);
      break;
    case ClipOp::InjectPaste:
      injectKeys(scrcpyWindowMatch(id), QStringLiteral("alt+v"));
      break;
    case ClipOp::Error:
      noteStatus(noticeText(step.detail));
      break;
    }
  }
}

void PhoneController::openClipboardEditor(const QString &phoneId)
{
  QString id = phoneId;
  if (id.isEmpty()) {
    PhoneStore store(Settings::store());
    const auto records = store.phones();
    for (auto it = m_runtimes.cbegin(); it != m_runtimes.cend(); ++it) {
      if (it->state.phase == SessionPhase::Visible) {
        id = it.key();
        break;
      }
    }
    if (id.isEmpty() && !records.isEmpty()) {
      id = records.first().id;
    }
  }
  if (id.isEmpty()) {
    noteStatus(tr("Register a phone before opening the clipboard editor."));
    return;
  }
  m_editorPhone = id;
  if (!m_editorPopupHeld) {
    beginPhonePopup(id);
    m_editorPopupHeld = true;
  }
  if (m_editor == nullptr) {
    m_editor = new ClipboardEditor(qobject_cast<QWidget *>(parent()));
    m_editor->setAttribute(Qt::WA_DeleteOnClose);
    connect(m_editor, &QObject::destroyed, this, [this]() {
      m_editor = nullptr;
      if (m_editorPopupHeld) {
        m_editorPopupHeld = false;
        endPhonePopup(m_editorPhone);
      }
    });
    connect(m_editor, &QDialog::finished, this, [this](int) {
      if (m_editorPopupHeld) {
        m_editorPopupHeld = false;
        endPhonePopup(m_editorPhone);
      }
    });
    connect(m_editor, &ClipboardEditor::loadRequested, this, [this]() {
      if (m_editor == nullptr) {
        return;
      }
      runToolAsync(
          adbProgram(), readClipboardCommand(runtimeFor(m_editorPhone).scrcpySerial).args, 3000,
          [this](int code, const QString &text) {
            if (m_editor == nullptr) {
              return;
            }
            if (code != 0) {
              noteStatus(tr("The phone clipboard could not be read. scrcpy has no read command; Android cmd clipboard "
                            "get-text "
                            "failed. %1")
                             .arg(briefOutput(text)));
              return;
            }
            m_editor->setPhoneText(text.trimmed());
          }
      );
    });
    connect(m_editor, &ClipboardEditor::sendRequested, this, [this](const QString &text) {
      executeClipboard(m_editorPhone, ClipboardIntent::Send, text);
    });
    connect(m_editor, &ClipboardEditor::sendPasteRequested, this, [this](const QString &text) {
      if (m_editor != nullptr) {
        m_editor->hide();
      }
      if (m_editorPopupHeld) {
        m_editorPopupHeld = false;
        endPhonePopup(m_editorPhone);
      }
      executeClipboard(m_editorPhone, ClipboardIntent::SendAndPaste, text);
    });
  }
  m_editor->show();
  m_editor->raise();
  m_editor->activateWindow();
}

void PhoneController::openPinnedApps(const QString &phoneId, QWidget *dialogParent)
{
  const auto serial = runtimeFor(phoneId).scrcpySerial;
  beginPhonePopup(phoneId);
  const auto finish = [this, phoneId, dialogParent](const QList<PhoneApp> &apps, const QString &error) {
    PhoneStore store(Settings::store());
    auto record = store.phone(phoneId);
    QList<PhoneApp> pinned = record.has_value() ? record->apps : QList<PhoneApp>{};
    const auto upgraded = upgradePinnedAppLabels(pinned, apps);
    if (record.has_value() && upgraded != pinned) {
      record->apps = upgraded;
      store.save(*record);
      pinned = upgraded;
      if (auto *bezel = runtimeFor(phoneId).bezel) {
        bezel->setApps(pinned);
      }
      if (m_bezelHelperReady) {
        sendBezelHelper(bezelHelperCommand(phoneId, QStringLiteral("update")));
      }
    }
    PinnedAppsDialog dialog(apps, pinned, dialogParent, error);
    const int accepted = dialog.exec();
    endPhonePopup(phoneId);
    if (accepted != QDialog::Accepted) {
      return;
    }
    store.setApps(phoneId, dialog.selected());
    if (auto *bezel = runtimeFor(phoneId).bezel) {
      bezel->setApps(dialog.selected());
    }
    if (m_bezelHelperReady) {
      sendBezelHelper(bezelHelperCommand(phoneId, QStringLiteral("update")));
    }
  };
  runToolAsync(
      scrcpyProgram(), {QStringLiteral("-s"), serial, QStringLiteral("--list-apps")}, 6000,
      [this, phoneId, serial, finish](int code, const QString &listed) {
        const auto apps = parseScrcpyApps(listed);
        if (code == 0 && !apps.isEmpty()) {
          finish(apps, {});
          return;
        }
        runToolAsync(
            adbProgram(),
            {QStringLiteral("-s"), serial, QStringLiteral("shell"), QStringLiteral("pm"), QStringLiteral("list"),
             QStringLiteral("packages"), QStringLiteral("-3")},
            4000,
            [this, finish](int fallbackCode, const QString &fallbackListed) {
              const auto fallbackApps = parseLauncherPackages(fallbackListed);
              QString error;
              if (fallbackCode != 0) {
                error = tr("The phone app list could not be read. %1").arg(briefOutput(fallbackListed));
                noteStatus(error);
              } else if (fallbackApps.isEmpty()) {
                error = tr("The phone returned no launchable third-party apps.");
              }
              finish(fallbackApps, error);
            }
        );
      }
  );
}

void PhoneController::launchApp(const QString &id, const QString &packageName)
{
  auto &runtime = runtimeFor(id);
  const bool hidden = runtime.state.phase != SessionPhase::Visible;
  if (hidden && runtime.monitor.isValid()) {
    enterPhone(id, runtime.fraction, runtime.monitor, runtime.side, runtime.trigger);
  }
  const auto plan = planAppLaunch(runtime.scrcpySerial, packageName, hidden);
  if (plan.command.args.isEmpty()) {
    noteStatus(tr("That app cannot be launched."));
    return;
  }
  runToolAsync(adbProgram(), plan.command.args, 4000, [this](int code, const QString &output) {
    if (code != 0) {
      noteStatus(tr("That app could not be launched. %1").arg(briefOutput(output)));
    }
  });
}

void PhoneController::toggleMute(const QString &id, bool muted)
{
  PhoneStore store(Settings::store());
  auto record = store.phone(id);
  if (record.has_value()) {
    record->audioMuted = muted;
    store.save(*record);
  }
  runToolAsync(
      QStringLiteral("pactl"), {QStringLiteral("list"), QStringLiteral("sink-inputs")}, 2000,
      [this, muted](int code, const QString &listed) {
        if (code != 0) {
          noteStatus(
              tr("scrcpy has no mute shortcut. Mute applies with --no-audio the next time its window opens, "
                 "or now if PulseAudio pactl can see the stream.")
          );
          return;
        }
        for (const auto &input : parsePactlSinkInputs(listed)) {
          if (input.application.contains(QLatin1String("scrcpy"), Qt::CaseInsensitive)) {
            runToolAsync(
                QStringLiteral("pactl"),
                {QStringLiteral("set-sink-input-mute"), QString::number(input.id),
                 muted ? QStringLiteral("1") : QStringLiteral("0")},
                2000, [](int, const QString &) {}
            );
          }
        }
      }
  );
}

void PhoneController::registerPhone(const QString &id)
{
  const ResolvedDevice *device = nullptr;
  for (const auto &candidate : m_devices) {
    if (candidate.id == id) {
      device = &candidate;
      break;
    }
  }
  PhoneStore store(Settings::store());
  auto record = store.phone(id).value_or(PhoneRecord{});
  record.id = id;
  if (device != nullptr) {
    record = followPhoneModel(record, device->model.isEmpty() ? device->label : device->model);
    if (!device->usb && !device->scrcpySerial.isEmpty()) {
      record.wirelessEndpoint = device->scrcpySerial;
      m_serialByEndpoint.insert(device->scrcpySerial, id);
    }
  }
  if (record.width < 1) {
    record.width = 1080;
  }
  if (record.height < 1) {
    record.height = 2640;
  }
  if (!record.placed) {
    const auto origin = placeBelowExisting(currentRects(), record.width, record.height);
    record.originX = origin.x;
    record.originY = origin.y;
    record.placed = true;
  }
  store.save(record);
  noteStatus(tr(
      "The phone was placed below the current screens. Drag it onto a free edge. It does not move the other computers."
  ));
  refreshPanels();
  refreshEdges();
  syncRuntimes();
}

void PhoneController::renamePhone(const QString &id)
{
  PhoneStore store(Settings::store());
  auto record = store.phone(id);
  if (!record.has_value()) {
    return;
  }
  bool ok = false;
  const auto requested = QInputDialog::getText(
      nullptr, tr("Rename phone"), tr("Name, or leave empty to use the model"), QLineEdit::Normal,
      record->customLabel ? record->label : QString(), &ok
  );
  if (!ok) {
    return;
  }
  *record = applyPhoneRename(*record, requested);
  store.save(*record);
  if (auto *bezel = runtimeFor(id).bezel) {
    bezel->setDisplayName(phoneDisplayName(*record));
  }
  auto &runtime = runtimeFor(id);
  if (runtime.spawnedByUs && runtime.process != nullptr && runtime.process->state() != QProcess::NotRunning) {
    restartOwned(id, runtime.state.phase == SessionPhase::Visible);
  }
  refreshPanels();
  refreshEdges();
}

void PhoneController::unregisterPhone(const QString &id)
{
  stopOwned(id);
  m_runtimes.remove(id);
  PhoneStore store(Settings::store());
  store.remove(id);
  refreshPanels();
  refreshEdges();
}

void PhoneController::showKeyboardHint(const QString &id)
{
  PhoneStore store(Settings::store());
  auto record = store.phone(id);
  if (!record.has_value() || record->keyboardHintSeen) {
    return;
  }
  record->keyboardHintSeen = true;
  store.save(*record);
  auto *box = new QMessageBox(m_bezelHelperReady ? nullptr : runtimeFor(id).bezel);
  box->setAttribute(Qt::WA_DeleteOnClose);
  box->setWindowTitle(tr("Phone keyboard"));
  box->setIcon(QMessageBox::Information);
  box->setText(tr("For Chinese, use the phone input method and switch the computer input method to English."));
  box->setInformativeText(
      tr("The phone window is started with --keyboard=uhid. Physical keyboard layout is scrcpy Alt+K.")
  );
  box->setModal(false);
  beginPhonePopup(id);
  connect(box, &QMessageBox::finished, this, [this, id](int) { endPhonePopup(id); });
  box->show();
}

void PhoneController::refreshPanels()
{
  PhoneStore store(Settings::store());
  const auto records = store.phones();
  QList<PhoneLayoutItem> placed;
  QList<deskflow::gui::PhoneWorkspaceDevice> devices;
  const auto screens = currentScreens();
  const auto bridges = phoneBridges(screens, currentPhones());
  const auto edges = hotEdges(screens, currentPhones());

  auto transportOf = [](const ResolvedDevice &device) {
    if (device.usb) {
      return QStringLiteral("USB");
    }
    if (device.wireless) {
      return QStringLiteral("Wi-Fi");
    }
    return device.stateDetail;
  };

  for (const auto &record : records) {
    bool online = false;
    QString transport;
    QString serial = record.id;
    for (const auto &device : m_devices) {
      if (device.id == record.id) {
        online = device.online;
        transport = transportOf(device);
        serial = device.scrcpySerial.isEmpty() ? device.id : device.scrcpySerial;
      }
    }
    if (record.placed && featureEnabled()) {
      PhoneLayoutItem item;
      item.id = record.id;
      item.label = phoneDisplayName(record);
      item.placed = true;
      item.online = online;
      item.originX = record.originX;
      item.originY = record.originY;
      item.width = record.width;
      item.height = record.height;
      placed.append(item);
    }
    if (!featureEnabled()) {
      continue;
    }
    deskflow::gui::PhoneWorkspaceDevice row;
    row.id = record.id;
    row.label = phoneDisplayName(record);
    row.model = record.model;
    row.serial = serial;
    row.transport = transport.isEmpty() ? tr("Offline") : transport;
    row.registered = true;
    row.online = online;
    row.placed = record.placed;
    row.pinned = record.pinned;
    row.hideMode = record.hideMode;
    row.autoHideDelayMs = record.autoHideDelayMs;
    row.battery = runtimeFor(record.id).battery;
    row.originX = record.originX;
    row.originY = record.originY;
    row.width = record.width;
    row.height = record.height;
    row.pinnedApps = record.apps.size();
    QStringList edgeNames;
    for (const auto &edge : edges) {
      if (edge.phoneId != record.id) {
        continue;
      }
      switch (edge.side) {
      case ScreenEdge::Left:
        edgeNames.append(tr("Left"));
        break;
      case ScreenEdge::Right:
        edgeNames.append(tr("Right"));
        break;
      case ScreenEdge::Top:
        edgeNames.append(tr("Top"));
        break;
      case ScreenEdge::Bottom:
        edgeNames.append(tr("Bottom"));
        break;
      }
    }
    edgeNames.removeDuplicates();
    row.hotEdges = edgeNames.join(QStringLiteral(" ↔ "));
    if (const auto bridge = phoneBridgeFor(bridges, record.id); bridge.has_value()) {
      row.passThroughTarget = bridge->computerB;
    }
    devices.append(row);
  }

  if (featureEnabled()) {
    for (const auto &device : m_devices) {
      bool registered = false;
      for (const auto &record : records) {
        if (record.id == device.id) {
          registered = true;
          break;
        }
      }
      if (registered) {
        continue;
      }
      deskflow::gui::PhoneWorkspaceDevice row;
      row.id = device.id;
      row.label = device.label;
      row.model = device.model;
      row.serial = device.scrcpySerial.isEmpty() ? device.id : device.scrcpySerial;
      row.transport = transportOf(device);
      row.stateDetail =
          device.online ? row.transport
                        : (device.stateDetail == QLatin1String("unauthorized") ? tr("Unauthorized") : tr("Offline"));
      row.registered = false;
      row.online = device.online;
      devices.append(row);
    }
  }

  QString signature = featureEnabled() ? QStringLiteral("on") : QStringLiteral("off");
  for (const auto &item : placed) {
    signature += QStringLiteral("|p:%1:%2:%3:%4:%5:%6")
                     .arg(item.id)
                     .arg(item.originX)
                     .arg(item.originY)
                     .arg(item.width)
                     .arg(item.height)
                     .arg(item.online ? 1 : 0);
  }
  for (const auto &row : devices) {
    signature += QStringLiteral("|d:%1:%2:%3:%4:%5:%6:%7:%8:%9")
                     .arg(row.id, row.label, row.transport, row.stateDetail)
                     .arg(row.online ? 1 : 0)
                     .arg(row.placed ? 1 : 0)
                     .arg(row.pinned ? 1 : 0)
                     .arg(row.battery)
                     .arg(row.pinnedApps);
  }
  for (auto &panel : m_panels) {
    if (panel.widget == nullptr || panel.signature == signature) {
      continue;
    }
    panel.signature = signature;
    panel.widget->setPhoneLayouts(featureEnabled() ? placed : QList<PhoneLayoutItem>{});
    panel.widget->setPhoneDevices(featureEnabled() ? devices : QList<deskflow::gui::PhoneWorkspaceDevice>{});
    ensurePanel(panel.widget);
  }
}

void PhoneController::bindCore(deskflow::gui::CoreProcess *core)
{
  m_core = core;
  if (m_core == nullptr) {
    return;
  }
  connect(m_core, &deskflow::gui::CoreProcess::phoneEdgeActivated, this, &PhoneController::onPortalEdge);
  connect(m_core, &deskflow::gui::CoreProcess::phonePassThrough, this, &PhoneController::onPhonePassThrough);
  connect(
      m_core, &deskflow::gui::CoreProcess::phoneIndicatorChanged, this,
      [this](const QString &phoneId, int side, const QString &mode) { onPhoneIndicator(phoneId, side, mode); }
  );
  connect(m_core, &deskflow::gui::CoreProcess::coreIpcConnected, this, [this] {
    if (m_core != nullptr) {
      m_core->sendPhoneEdges(m_portalPayload);
      m_core->sendPhoneLayout(m_phoneLayoutPayload);
    }
  });
  connect(m_core, &deskflow::gui::CoreProcess::connectedClientsChanged, this, [this](const QStringList &) {
    refreshEdges();
    for (const auto &panel : m_panels) {
      if (panel.widget != nullptr) {
        panel.widget->update();
      }
    }
  });
  connect(m_core, &deskflow::gui::CoreProcess::monitorGeometryChanged, this, [this](const QString &, const QString &) {
    refreshEdges();
    refreshPanels();
  });
  refreshEdges();
}

void PhoneController::publishPhoneLayout(const QList<PhoneLayoutItem> &phones)
{
  std::vector<deskflow::PhoneLayoutRect> layout;
  layout.reserve(static_cast<size_t>(phones.size()));
  for (const auto &phone : phones) {
    if (!phone.placed || !phone.online) {
      continue;
    }
    layout.push_back({phone.id, phone.originX, phone.originY, phone.width, phone.height});
  }
  m_phoneLayoutPayload = deskflow::encodePhoneLayout(layout);
  if (m_core != nullptr) {
    m_core->sendPhoneLayout(m_phoneLayoutPayload);
  }
}

void PhoneController::publishPortalEdges(const QList<HotEdge> &edges)
{
  const auto bridges = currentBridges();
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  std::vector<deskflow::PhonePortalEdge> portal;
  portal.reserve(static_cast<size_t>(edges.size()));
  for (const auto &edge : edges) {
    deskflow::PhonePortalEdge item;
    item.phoneId = edge.phoneId;
    item.side = static_cast<int>(edge.side);
    item.position = edge.edgePosition;
    item.begin = edge.alongBegin;
    item.end = edge.alongEnd;
    if (const auto bridge = phoneBridgeFor(bridges, edge.phoneId); bridge.has_value()) {
      item.bridgeTarget = bridge->computerB;
    }
    const auto runtime = m_runtimes.value(edge.phoneId);
    const bool visible = phoneEdgeReportsVisible(runtime.phoneMapped, m_presenting.contains(edge.phoneId));
    item.visible = visible && !phonePassThroughGraceActive(now, runtime.bezelShownAt);
    item.pinned = phoneHideModeKeepsVisible(runtime.hideMode);
    portal.push_back(item);
  }
  m_portalPayload = deskflow::encodePhoneEdges(portal);
  if (m_core != nullptr) {
    m_core->sendPhoneEdges(m_portalPayload);
  }
}

void PhoneController::onPortalEdge(const QString &phoneId, int x, int y, int side)
{
  if (!featureEnabled()) {
    return;
  }
  for (const auto &edge : m_armedEdges) {
    if (edge.phoneId != phoneId || static_cast<int>(edge.side) != side) {
      continue;
    }
    const QPoint local(x, y);
    const QRect monitor(edge.monitorX, edge.monitorY, edge.monitorWidth, edge.monitorHeight);
    handlePhoneEdgeHit(
        edge.phoneId, alongFraction(edge, local), monitor, edge.side, local, PhoneEdgeHub::instance().shiftHeld()
    );
    return;
  }
}

void PhoneController::clearLocalEdgeBars()
{
  for (auto *indicator : m_localEdgeBars) {
    if (indicator != nullptr) {
      indicator->hideIndicator();
      indicator->deleteLater();
    }
  }
  m_localEdgeBars.clear();
}

void PhoneController::hideEdgeIndicator()
{
  m_edgeSafety.clearAll();
  m_edgeBars.clear();
  m_renderedEdgeBars.clear();
  clearLocalEdgeBars();
  if (!ensureBezelHelper()) {
    return;
  }
  BezelHelperCommand command;
  command.cmd = QStringLiteral("edge-indicator-hide");
  sendBezelHelper(command);
}

void PhoneController::settleEdgeIndicator(const QString &phoneId, int side)
{
  m_edgeSafety.clear(phoneId, side);
  m_edgeBars.settle(phoneId, side);
  syncPersistentEdgeBars();
}

void PhoneController::armEdgeSafetyTimer(const QString &phoneId, int side, const QString &mode)
{
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  const int generation = m_edgeSafety.arm(phoneId, side, mode, now);
  const int timeout = phoneEdgeSafetyTimeoutMs(mode);
  if (generation <= 0 || timeout <= 0) {
    return;
  }
  auto check = std::make_shared<std::function<void()>>();
  std::weak_ptr<std::function<void()>> weak = check;
  *check = [this, phoneId, side, generation, weak]() {
    if (m_edgeSafety.generation(phoneId, side) != generation) {
      return;
    }
    const qint64 current = QDateTime::currentMSecsSinceEpoch();
    const auto expired = m_edgeSafety.takeExpired(current);
    for (const auto &bar : expired) {
      qWarning(
          "phone %s edge %d stayed in %s too long; returning the bar to idle", qPrintable(bar.phoneId), bar.side,
          qPrintable(bar.mode)
      );
      settleEdgeIndicator(bar.phoneId, bar.side);
    }
    // The event timer can fire slightly before the wall-clock deadline.
    if (m_edgeSafety.generation(phoneId, side) == generation) {
      if (auto again = weak.lock()) {
        const qint64 remaining = m_edgeSafety.deadline(phoneId, side) - current;
        const int delay = static_cast<int>(std::clamp<qint64>(remaining, 1, 8000));
        QTimer::singleShot(delay, Qt::PreciseTimer, this, [again]() { (*again)(); });
      }
    }
  };
  QTimer::singleShot(timeout, Qt::PreciseTimer, this, [check]() { (*check)(); });
}

void PhoneController::showEdgeIndicator(const QString &phoneId, int side, const QString &mode)
{
  if (mode.isEmpty() || mode == QLatin1String("idle")) {
    settleEdgeIndicator(phoneId, side);
    return;
  }
  m_edgeBars.setMode(phoneId, side, mode);
  armEdgeSafetyTimer(phoneId, side, mode);
  syncPersistentEdgeBars();
}

void PhoneController::syncPersistentEdgeBars()
{
  if (!featureEnabled()) {
    hideEdgeIndicator();
    return;
  }
  QList<PhoneEdgeBar> edges;
  auto visualEdges = m_armedEdges;
  visualEdges.append(m_pinnedVisualEdges);
  QSet<QString> active;
  for (const auto &bar : m_edgeBars.bars()) {
    if (bar.mode == QLatin1String("dwell") || bar.mode == QLatin1String("loading")) {
      active.insert(bar.phoneId);
    }
  }
  for (const auto &edge : visualEdges) {
    PhoneEdgeBar bar;
    bar.phoneId = edge.phoneId;
    bar.side = static_cast<int>(edge.side);
    bar.mode = QStringLiteral("idle");
    bar.geometry =
        mapDockRectToWindowSystem(phoneEdgeIndicatorRect(bar.side, edge.edgePosition, edge.alongBegin, edge.alongEnd));
    edges.append(bar);
  }
  m_edgeBars.sync(edges);
  const bool showAll = Settings::value(Settings::Gui::ShowPhoneHotEdges).toBool();
  const auto shown = [this, showAll, &active](const QString &id) {
    const auto it = m_runtimes.constFind(id);
    const auto phase = it == m_runtimes.cend() ? SessionPhase::Idle : it->state.phase;
    return phoneHotEdgesShown(showAll, phase, active.contains(id));
  };
  for (auto *bar : m_edges) {
    if (bar != nullptr) {
      bar->setDrawingEnabled(shown(bar->phoneId()));
    }
  }

  QList<PhoneEdgeBar> visible;
  for (const auto &bar : m_edgeBars.bars()) {
    if (shown(bar.phoneId)) {
      visible.append(bar);
    }
  }
  QHash<QString, PhoneEdgeBar> live;
  bool helper = false;
  if (showAll || !visible.isEmpty()) {
    helper = ensureBezelHelper();
  } else {
    helper = m_bezelHelper != nullptr && m_bezelHelper->state() != QProcess::NotRunning && !m_bezelHelperFailed;
    helper = helper || m_testUseBezelHelper;
  }
  for (const auto &bar : visible) {
    const QString key = phoneEdgeBarKey(bar.phoneId, bar.side);
    live.insert(key, bar);
    if (helper) {
      BezelHelperCommand command;
      command.cmd = QStringLiteral("edge-indicator-show");
      command.phoneId = bar.phoneId;
      command.side = bar.side;
      command.indicatorMode = bar.mode;
      command.geometry = bar.geometry;
      sendBezelHelper(command);
      if (auto *indicator = m_localEdgeBars.take(key)) {
        indicator->hideIndicator();
        indicator->deleteLater();
      }
      continue;
    }
    auto *indicator = m_localEdgeBars.value(key, nullptr);
    if (indicator == nullptr) {
      indicator = new PhoneEdgeIndicator();
      m_localEdgeBars.insert(key, indicator);
    }
    indicator->showIndicator(bar.geometry, bar.side, bar.mode);
  }
  for (auto it = m_renderedEdgeBars.cbegin(); it != m_renderedEdgeBars.cend(); ++it) {
    if (live.contains(it.key())) {
      continue;
    }
    if (m_bezelHelper != nullptr && m_bezelHelper->state() != QProcess::NotRunning) {
      BezelHelperCommand command;
      command.cmd = QStringLiteral("edge-indicator-hide");
      command.phoneId = it->phoneId;
      command.side = it->side;
      sendBezelHelper(command);
    }
    if (auto *indicator = m_localEdgeBars.take(it.key())) {
      indicator->hideIndicator();
      indicator->deleteLater();
    }
  }
  m_renderedEdgeBars = live;
}

void PhoneController::onPhoneIndicator(const QString &phoneId, int side, const QString &mode)
{
  if (mode.isEmpty()) {
    settleEdgeIndicator(phoneId, side);
    return;
  }
  showEdgeIndicator(phoneId, side, mode);
}

void PhoneController::onPhonePassThrough(const QString &phoneId)
{
  settleEdgeIndicator(phoneId);
  auto &runtime = runtimeFor(phoneId);
  if (phoneHideModeKeepsVisible(runtime.hideMode)) {
    return;
  }
  if (phoneEdgeReportsVisible(runtime.phoneMapped, m_presenting.contains(phoneId))) {
    conceal(phoneId);
  }
}

void PhoneController::refreshEdges()
{
  watchActiveLayout();
  if (!featureEnabled()) {
    qDeleteAll(m_edges);
    m_edges.clear();
    m_edgeSignature.clear();
    m_armedEdges.clear();
    m_pinnedVisualEdges.clear();
    hideEdgeIndicator();
    publishPortalEdges({});
    publishPhoneLayout({});
    return;
  }
  PhoneStore store(Settings::store());
  QList<PhoneLayoutItem> phones;
  QList<PhoneLayoutItem> pinnedVisualPhones;
  bool placedOffline = false;
  bool placedWithoutEdge = false;
  for (const auto &record : store.phones()) {
    if (!record.placed) {
      continue;
    }
    bool online = false;
    for (const auto &device : m_devices) {
      if (device.id == record.id && device.online) {
        online = true;
      }
    }
    if (!online) {
      placedOffline = true;
      continue;
    }
    const auto runtime = m_runtimes.value(record.id);
    const bool hasBridge = phoneBridgeFor(phoneBridges(currentScreens(), currentPhones()), record.id).has_value();
    const bool armedInput = phoneHotEdgeStaysArmed(runtime.phoneMapped, runtime.hideMode, hasBridge);
    PhoneLayoutItem item;
    item.id = record.id;
    item.label = phoneDisplayName(record);
    item.placed = true;
    item.online = true;
    item.originX = record.originX;
    item.originY = record.originY;
    item.width = record.width;
    item.height = record.height;
    if (armedInput) {
      phones.append(item);
    } else if (runtime.state.phase == SessionPhase::Visible) {
      // Keep showing a pinned phone's edge positions without rearming its input barriers.
      pinnedVisualPhones.append(item);
    }
  }
  m_pinnedVisualEdges =
      pinnedVisualPhones.isEmpty() ? QList<HotEdge>() : hotEdges(currentScreens(), pinnedVisualPhones);
  const auto edges = hotEdges(currentScreens(), phones);
  m_armedEdges = edges;
  syncPersistentEdgeBars();
  publishPhoneLayout(currentPhones());
  const bool portalEdges = deskflow::usesPortalPhoneEdges(QGuiApplication::platformName());
  if (portalEdges) {
    qDeleteAll(m_edges);
    m_edges.clear();
    publishPortalEdges(edges);
  } else {
    publishPortalEdges({});
  }
  const auto signature = hotEdgeSignature(edges);
  QSet<QString> armed;
  for (const auto &edge : edges) {
    armed.insert(edge.phoneId);
  }
  if (portalEdges || (signature == m_edgeSignature && m_edges.size() == edges.size())) {
    for (const auto &phone : phones) {
      if (!armed.contains(phone.id)) {
        placedWithoutEdge = true;
      }
    }
    if (m_status.isEmpty()) {
      if (placedWithoutEdge) {
        noteStatus(
            tr("Drag the phone onto a free edge of this computer. Edges already used by another computer stay theirs.")
        );
      } else if (placedOffline) {
        noteStatus(tr("A phone is offline. Reconnect USB or wireless debugging. It is not marked Disabled."));
      }
    }
    if (portalEdges) {
      m_edgeSignature = signature;
    }
    return;
  }
  qDeleteAll(m_edges);
  m_edges.clear();
  m_edgeSignature = signature;
  for (const auto &edge : edges) {
    auto *bar = new HotEdgeBar(edge.phoneId);
    bar->setDrawingEnabled(Settings::value(Settings::Gui::ShowPhoneHotEdges).toBool());
    bar->place(edgeBarRect(edge));
    bar->show();
    m_edges.append(bar);
    connect(bar, &HotEdgeBar::entered, this, [this, edge](const QString &, double fraction) {
      QPoint local(edge.edgePosition, edge.alongBegin);
      const int span = std::max(1, edge.alongEnd - edge.alongBegin);
      const int along = edge.alongBegin + static_cast<int>(std::lround(fraction * (span - 1)));
      if (edge.side == ScreenEdge::Left || edge.side == ScreenEdge::Right) {
        local = QPoint(edge.edgePosition, along);
      } else {
        local = QPoint(along, edge.edgePosition);
      }
      const QRect monitor(edge.monitorX, edge.monitorY, edge.monitorWidth, edge.monitorHeight);
      handlePhoneEdgeHit(edge.phoneId, alongFraction(edge, local), monitor, edge.side, local, shiftHeldForEdge());
    });
  }
  for (const auto &phone : phones) {
    if (!armed.contains(phone.id)) {
      placedWithoutEdge = true;
    }
  }
  if (m_status.isEmpty()) {
    if (placedWithoutEdge) {
      noteStatus(
          tr("Drag the phone onto a free edge of this computer. Edges already used by another computer stay theirs.")
      );
    } else if (placedOffline) {
      noteStatus(tr("A phone is offline. Reconnect USB or wireless debugging. It is not marked Disabled."));
    }
  }
}

} // namespace deskflow::phone

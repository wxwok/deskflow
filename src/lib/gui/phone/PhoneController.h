/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "gui/phone/PhoneTypes.h"

#include "gui/config/ServerConfig.h"
#include "gui/phone/PhoneBezelProtocol.h"
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSet>

#include <QByteArray>
#include <QList>
#include <QPoint>
#include <QRect>

#include <functional>

class LayoutWorkspaceTests;
class MonitorLayoutDialog;
class MonitorLayoutWidget;
class QFileSystemWatcher;
class QProcess;
class QTimer;
class QWidget;
class ServerConfig;

namespace deskflow::gui {
class CoreProcess;
}

namespace deskflow::phone {

class ClipboardEditor;
class HotEdgeBar;
class PhoneBezel;
class PhoneEdgeIndicator;
class PhoneExitSensor;

//! Discovers phones, registers them on the monitor layout, and docks official scrcpy.
class PhoneController : public QObject
{
  Q_OBJECT
  friend class ::LayoutWorkspaceTests;

public:
  PhoneController(ServerConfig &config, QObject *parent = nullptr);
  ~PhoneController() override;

  void bind(MonitorLayoutWidget *widget);
  void bindCore(deskflow::gui::CoreProcess *core);
  void openMonitorLayout(QWidget *parent);
  void openClipboardEditor(const QString &phoneId = {});

private:
  struct Runtime
  {
    SessionState state;
    QString scrcpySerial;
    bool wasOnline = false;
    bool spawnedByUs = false;
    bool stopping = false;
    bool restartAfterStop = false;
    bool restartShow = false;
    int displayId = -1;
    qint64 adoptedPid = 0;
    QProcess *process = nullptr;
    PhoneBezel *bezel = nullptr;
    PhoneExitSensor *sensor = nullptr;
    DockGeometry dock;
    QRect monitor;
    QPoint trigger;
    ScreenEdge side = ScreenEdge::Left;
    double fraction = 0.5;
    LeaveTracker leave;
    bool bezelHot = false;
    bool controlsOpened = false;
    bool chromeSeen = false;
    int battery = -1;
    bool batteryCharging = false;
    bool phoneMapped = false;
    bool windowReady = false;
    int launchGeneration = 0;
    qint64 launchStartedAt = 0;
    int retryGeneration = 0;
    bool optionsOpen = false;
    int popupCount = 0;
    qint64 popupClosedAt = 0;
    QString hideMode = QStringLiteral("focus_loss");
    QString hideModeBeforePin = QStringLiteral("focus_loss");
    int autoHideDelayMs = 3000;
    int pointerOutsideMs = 0;
    qint64 bezelShownAt = 0;
    qint64 prewarmHideStartedAt = 0;
    int prewarmHideGeneration = 0;
    bool helperBezelShown = false;
    BezelHelperCommand lastHelperCommand;
  };

  struct Panel
  {
    QPointer<MonitorLayoutWidget> widget;
    QString signature;
  };

  bool featureEnabled() const;
  SessionConfig sessionConfig() const;
  QString adbProgram() const;
  QString scrcpyProgram() const;
  QList<LayoutComputer> currentLayout() const;
  QList<LayoutScreen> currentScreens() const;
  void watchActiveLayout() const;
  QList<PhoneLayoutItem> currentPhones() const;
  QList<PhoneBridge> currentBridges() const;
  bool shiftHeldForEdge() const;
  void handlePhoneEdgeHit(
      const QString &id, double fraction, const QRect &monitor, ScreenEdge side, const QPoint &trigger, bool shiftHeld
  );
  void passThroughPhone(const QString &id, const QPoint &trigger, bool concealPhone);
  QList<QRect> currentRects() const;
  Runtime &runtimeFor(const QString &id);
  void ensurePanel(MonitorLayoutWidget *widget);
  void refreshPanels();
  void refreshEdges();
  void publishPortalEdges(const QList<HotEdge> &edges);
  void onPortalEdge(const QString &phoneId, int x, int y, int side);
  void onPhonePassThrough(const QString &phoneId);
  void onPhoneIndicator(const QString &phoneId, int side, const QString &mode);
  void showEdgeIndicator(const QString &phoneId, int side, const QString &mode);
  void settleEdgeIndicator(const QString &phoneId, int side = -1);
  void hideEdgeIndicator();
  void syncPersistentEdgeBars();
  void armEdgeSafetyTimer(const QString &phoneId, int side, const QString &mode);
  void refreshXwaylandMonitors() const;
  void clearLocalEdgeBars();
  void publishPhoneLayout(const QList<PhoneLayoutItem> &phones);
  void noteStatus(const QString &text);
  void poll();
  void finishPoll(QProcess *process, bool timedOut);
  void acceptDevices(const QString &text);
  void rememberSerials();
  void refreshPhoneGeometry();
  void syncRuntimes();
  void applyStep(const QString &id, const SessionStep &step, bool show, const DockGeometry *dock);
  void spawn(const QString &id, bool show, const DockGeometry *dock);
  void present(const QString &id);
  void conceal(const QString &id);
  void stopOwned(const QString &id);
  void restartOwned(const QString &id, bool show);
  void stopSessionProcess(const QString &id);
  void startLaunchWatchdog(const QString &id);
  void finishConnection(const QString &id);
  bool phoneIsActive(const QString &id) const;
  void enterPhone(const QString &id, double fraction, const QRect &monitor, ScreenEdge side, const QPoint &trigger);
  QRect workAreaForMonitor(const QRect &monitor) const;
  QRect mapDockRectToWindowSystem(const QRect &logical) const;
  void logDockPlacement(const QString &id, const DockGeometry &dock) const;
  bool ensureBezelHelper();
  void sendBezelHelper(const BezelHelperCommand &command);
  void handleBezelHelperEvent(const BezelHelperEvent &event);
  void stopBezelHelper();
  BezelHelperCommand bezelHelperCommand(const QString &id, const QString &cmd) const;
  void beginPhonePopup(const QString &id);
  void endPhonePopup(const QString &id);
  void restorePhoneFocus(const QString &id);
  void restartBezelHelperIfNeeded();
  void applyPhoneWindowAbove(const QString &id);
  void noteHideModeChange(const QString &id, const QString &oldMode);
  void reshowHelperBezel(const QString &id);
  void watchLeave();
  void watchBezelFocus();
  void sendKey(const QString &id, PhoneKey key);
  void executeClipboard(const QString &id, ClipboardIntent intent, const QString &text);
  void launchApp(const QString &id, const QString &packageName);
  void openPinnedApps(const QString &phoneId, QWidget *dialogParent);
  void toggleMute(const QString &id, bool muted);
  void registerPhone(const QString &id);
  void unregisterPhone(const QString &id);
  void renamePhone(const QString &id);
  bool scrcpyRuntimeAlive(const Runtime &runtime) const;
  void resetDeadSession(const QString &id);
  void showKeyboardHint(const QString &id);
  QString noticeText(const QString &code) const;
  QString limitationText() const;
  qint64 findRunningScrcpy(const QString &serial, const QString &phoneId) const;
  void hideHiddenScrcpy(const QString &id, int generation);
  void retryPresentMove(const QString &id, int attempt);
  void runToolAsync(
      const QString &program, const QStringList &args, int timeoutMs,
      const std::function<void(int exitCode, const QString &output)> &done
  );
  void moveForeignWindow(
      const QString &title, const QRect &geometry, bool show, const std::function<void(bool ok)> &done = {},
      bool onlyVisible = false
  );
  void injectKeys(const QString &title, const QString &combo, const std::function<void(bool ok)> &done = {});
  void positionForeign(const QString &id);
  void loadEndpointMap();
  void saveEndpoint(const QString &endpoint, const QString &id);

  ServerConfig &m_config;
  deskflow::gui::CoreProcess *m_core = nullptr;
  WindowControl m_control;
  QList<HotEdge> m_armedEdges;
  QList<HotEdge> m_pinnedVisualEdges;
  QString m_portalPayload;
  QString m_phoneLayoutPayload;
  QList<ResolvedDevice> m_devices;
  QHash<QString, QString> m_serialByEndpoint;
  QHash<QString, Runtime> m_runtimes;
  QList<Panel> m_panels;
  QList<HotEdgeBar *> m_edges;
  QString m_edgeSignature;
  PhoneEdgeBarBook m_edgeBars;
  PhoneEdgeSafetyWatch m_edgeSafety;
  QHash<QString, PhoneEdgeIndicator *> m_localEdgeBars;
  QHash<QString, PhoneEdgeBar> m_renderedEdgeBars;
  bool m_testUseBezelHelper = false;
  bool m_destroying = false;
  bool m_geometryRefreshPending = false;
  mutable QList<QRect> m_xwaylandMonitors;
  mutable qint64 m_xwaylandMonitorsAt = 0;
  mutable QList<LayoutComputer> m_cachedLayout;
  mutable QFileSystemWatcher *m_layoutWatcher = nullptr;
  mutable QString m_watchedLayoutFile;
  mutable qint64 m_watchedLayoutMtime = 0;
  QTimer *m_pollTimer = nullptr;
  QTimer *m_leaveTimer = nullptr;
  QTimer *m_geometryTimer = nullptr;
  QPointer<QProcess> m_pollProcess;
  QProcess *m_bezelHelper = nullptr;
  QByteArray m_bezelHelperPending;
  QList<QByteArray> m_bezelHelperQueue;
  bool m_bezelHelperReady = false;
  bool m_bezelHelperFailed = false;
  bool m_bezelHelperStopping = false;
  int m_bezelHelperCrashes = 0;
  qint64 m_bezelHelperCrashAt = 0;
  bool m_editorPopupHeld = false;
  QPointer<MonitorLayoutDialog> m_layoutDialog;
  QPointer<ClipboardEditor> m_editor;
  QString m_editorPhone;
  bool m_busy = false;
  bool m_geometryBusy = false;
  bool m_adbMissingNoted = false;
  int m_pollGeneration = 0;
  QString m_status;
  QSet<QString> m_presenting;
};

} // namespace deskflow::phone

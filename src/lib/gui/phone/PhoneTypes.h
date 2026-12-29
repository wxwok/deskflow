/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QHash>
#include <QList>
#include <QPalette>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>
#include <QStringList>
#include <Qt>

#include <optional>

namespace deskflow::phone {

//! Which side of a computer monitor faces the phone.
enum class ScreenEdge
{
  Left,
  Right,
  Top,
  Bottom
};

enum class SessionPhase
{
  Idle,
  Prewarming,
  HiddenReady,
  Visible,
  Failed
};

enum class SessionEvent
{
  DeviceOnline,
  DeviceOffline,
  PrewarmOk,
  PrewarmFailed,
  EdgeEntered,
  HideRequested,
  Adopted
};

enum class SessionAction
{
  None,
  SpawnHidden,
  SpawnVisible,
  Show,
  Hide,
  Stop,
  Notify
};

enum class ClipboardIntent
{
  Send,
  SendAndPaste
};

enum class ClipOp
{
  SetComputerClipboard,
  SetDeviceClipboard,
  FocusWindow,
  InjectPaste,
  Error
};

enum class ExecutableSource
{
  Configured,
  Path,
  WellKnown,
  Missing
};

enum class WindowLimit
{
  None,
  Wayland,
  NoXdotool,
  UnsupportedOs
};

enum class LeaveEffect
{
  Stay,
  Hide
};

//! One row of `adb devices -l`.
struct AdbDeviceLine
{
  QString serial;
  QString state;
  bool usb = false;
  QString model;
  QString product;
};

//! One physical phone after USB and wireless endpoints are folded together.
struct ResolvedDevice
{
  QString id;
  QString label;
  QString model;
  bool online = false;
  bool usb = false;
  bool wireless = false;
  //! Serial passed to `scrcpy -s` and `adb -s`. USB wins when both are up.
  QString scrcpySerial;
  QString stateDetail;

  bool operator==(const ResolvedDevice &) const = default;
};

struct PhoneApp
{
  QString packageName;
  QString label;

  bool operator==(const PhoneApp &) const = default;
};

//! Saved registration. Disconnect never turns this into a Disabled computer.
struct PhoneRecord
{
  QString id;
  QString label;
  QString model;
  //! True after the user renamed the phone. Polling must not replace that name.
  bool customLabel = false;
  //! Last wireless adb endpoint, used when `getprop ro.serialno` cannot be read.
  QString wirelessEndpoint;
  bool placed = false;
  int originX = 0;
  int originY = 0;
  int width = 1080;
  int height = 2640;
  int displayId = -1;
  bool pinned = false;
  //! pin, focus_loss, or pointer_leave. Pin is the same state as pinned.
  QString hideMode = QStringLiteral("focus_loss");
  //! Last mode that was not Pin, restored when the Pin button is turned off.
  QString hideModeBeforePin = QStringLiteral("focus_loss");
  int autoHideDelayMs = 3000;
  bool keyboardHintSeen = false;
  bool audioMuted = false;
  QList<PhoneApp> apps;

  bool operator==(const PhoneRecord &) const = default;
};

struct PhoneLayoutItem
{
  QString id;
  QString label;
  bool placed = false;
  bool online = false;
  int originX = 0;
  int originY = 0;
  int width = 1080;
  int height = 2640;
};

struct PhoneRosterEntry
{
  QString id;
  QString label;
  QString detail;
  bool registered = false;
  bool online = false;
};

struct LayoutScreen
{
  QString computer;
  QString monitorName;
  bool server = false;
  //! Connected clients and the local server are online. Offline computers stay in the layout.
  bool online = true;
  //! Disabled computers stay placed, but they do not take pointer-switch edges.
  bool disabled = false;
  int originX = 0;
  int originY = 0;
  //! Operating-system monitor rectangle, used to dock the scrcpy window.
  QRect local;
  //! Shared-desktop rectangle from layoutMonitorRect(), including separated places.
  int layoutX = 0;
  int layoutY = 0;
  bool hasLayout = false;
};

struct HotEdge
{
  QString phoneId;
  QString monitorName;
  ScreenEdge side = ScreenEdge::Left;
  //! Overlap of the phone and this monitor edge, in this computer's screen pixels.
  int alongBegin = 0;
  int alongEnd = 0;
  int edgePosition = 0;
  int monitorX = 0;
  int monitorY = 0;
  int monitorWidth = 0;
  int monitorHeight = 0;
  int serverOriginX = 0;
  int serverOriginY = 0;
  int layoutX = 0;
  int layoutY = 0;
  int phoneOriginX = 0;
  int phoneOriginY = 0;
  int phoneWidth = 0;
  int phoneHeight = 0;
};

struct EdgeHit
{
  QString phoneId;
  ScreenEdge side = ScreenEdge::Left;
  double alongFraction = 0.0;
};

//! Two online computers that only meet through a placed phone.
struct PhoneBridge
{
  QString phoneId;
  QString computerA;
  QString computerB;
  ScreenEdge sideOnA = ScreenEdge::Right;
  ScreenEdge sideOnB = ScreenEdge::Left;
  int overlapBegin = 0;
  int overlapEnd = 0;
};

enum class PhoneEdgeIntent
{
  Popup,
  PassThrough,
  Ignore
};

struct PhoneEdgeDecision
{
  PhoneEdgeIntent intent = PhoneEdgeIntent::Popup;
  //! Hide an unpinned phone after switching to the far computer.
  bool concealPhone = false;
  bool keepPhoneVisible = false;
};

struct PhoneEdgeHit
{
  bool phoneVisible = false;
  bool pinned = false;
  bool shiftHeld = false;
  bool hasBridge = false;
  bool graceActive = false;
};

struct DockGeometry
{
  QRect video;
  QRect bezel;
  QRect combined;
  QPoint pointer;
  ScreenEdge side = ScreenEdge::Left;
};

struct SessionConfig
{
  bool prewarmHidden = false;
  bool hideKeepsProcess = false;
};

struct SessionState
{
  SessionPhase phase = SessionPhase::Idle;
  bool pinned = false;

  bool operator==(const SessionState &) const = default;
};

struct SessionStep
{
  SessionState state;
  SessionAction action = SessionAction::None;
  //! Always false. A failed prewarm must not capture the desktop pointer.
  bool pointerFrozen = false;
  QString notice;
};

struct ClipStep
{
  ClipOp op = ClipOp::Error;
  QString text;
  QString detail;

  bool operator==(const ClipStep &) const = default;
};

struct ClipPlan
{
  QList<ClipStep> steps;
  bool pastes = false;
};

struct AdbCommand
{
  QStringList args;

  bool operator==(const AdbCommand &) const = default;
};

struct PairPlan
{
  bool ok = false;
  QString error;
  QStringList pairArgs;
  QStringList connectArgs;
};

struct LaunchPlan
{
  bool showWindowFirst = false;
  AdbCommand command;
};

struct ScrcpyRequest
{
  QString serial;
  QString phoneId;
  QString windowTitle;
  int displayId = -1;
  bool placeWindow = false;
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
  bool audio = true;
};

struct PhoneDisplay
{
  int id = -1;
  int width = 0;
  int height = 0;
  bool current = false;

  bool operator==(const PhoneDisplay &) const = default;
};

struct ExecutableChoice
{
  ExecutableSource source = ExecutableSource::Missing;
  QString path;
};

struct WindowControl
{
  bool findWindow = false;
  bool hideWindow = false;
  bool activateWindow = false;
  bool warpPointer = false;
  bool injectKeys = false;
  WindowLimit limit = WindowLimit::UnsupportedOs;
};

struct LeaveTracker
{
  bool outside = false;
  int outsideMs = 0;

  bool operator==(const LeaveTracker &) const = default;
};

struct LeaveSample
{
  bool pinned = false;
  bool insideCombined = false;
  int hysteresisMs = 280;
};

struct LeaveResult
{
  LeaveEffect effect = LeaveEffect::Stay;
  LeaveTracker tracker;
};

//! Wayland cannot see the pointer over scrcpy, so only the exit sensor counts as leaving.
struct WaylandPointer
{
  bool onEdge = false;
  bool onBezel = false;
  bool onSensor = false;
  bool drag = false;
  bool bezelHot = false;
  //! True after the pointer has been seen on our chrome and then on none of it.
  bool lostChrome = false;
};

struct WaylandInside
{
  bool inside = false;
  bool bezelHot = false;
};

struct LinkDecision
{
  bool online = false;
  //! Disconnects are Offline. This stays false so nothing writes computer_* / disabled.
  bool writeDisabled = false;
};

struct PlacedOrigin
{
  int x = 0;
  int y = 0;
};

struct SizeUpdate
{
  int originX = 0;
  int originY = 0;
  int width = 0;
  int height = 0;
  bool changed = false;
};

struct RunningScrcpy
{
  qint64 pid = 0;
  QString args;
};

struct SinkInput
{
  int id = -1;
  QString application;
};

//! Official scrcpy shortcuts the bezel mirrors. Values that scrcpy only accepts as keys stay key-only.
enum class PhoneKey
{
  Back,
  Home,
  Recents,
  Power,
  ScreenOff,
  ScreenOn,
  VolumeUp,
  VolumeDown,
  Notifications,
  KeyboardLayout,
  Paste
};

struct KeyPlan
{
  bool inject = false;
  QString xdotoolKey;
  AdbCommand adb;
  bool unsupportedWithoutInject = false;
};

QList<AdbDeviceLine> parseAdbDevices(const QString &text);
QList<ResolvedDevice>
resolveDevices(const QString &adbDevicesText, const QHash<QString, QString> &serialByEndpoint = {});
LinkDecision decideLink(bool usbReady, bool wirelessReady);
bool isPrivateLanHost(const QString &host);
QString adbHostPort(const QString &host, int port);
PairPlan planWirelessPair(const QString &host, int pairPort, const QString &code, int connectPort);

QList<PhoneDisplay> parseListDisplays(const QString &text);
PhoneDisplay selectLogicalDisplay(const QList<PhoneDisplay> &displays);
QSize parseWmSize(const QString &text);
SizeUpdate applySizeInPlace(int originX, int originY, int width, int height, const QSize &next);
int parseBatteryPercent(const QString &dumpsys);
QList<PhoneApp> parseLauncherPackages(const QString &text);
//! Parse `scrcpy --list-apps` lines into display labels and package names.
QList<PhoneApp> parseScrcpyApps(const QString &text);
//! Replace saved package-name labels with display names from a fresh app list.
QList<PhoneApp> upgradePinnedAppLabels(QList<PhoneApp> pinned, const QList<PhoneApp> &available);

PlacedOrigin placeBelowExisting(const QList<QRect> &existing, int width, int height, int gap = 240);
QRect layoutScreenRect(const LayoutScreen &screen);
LayoutScreen layoutScreenFromMonitor(
    const QString &computer, bool server, int originX, int originY, const QString &monitorName, const QRect &osLocal,
    const QRect &layoutRect
);
QList<HotEdge> hotEdges(const QList<LayoutScreen> &screens, const QList<PhoneLayoutItem> &phones);
QString hotEdgeSignature(const QList<HotEdge> &edges);
//! Phones that sit between the local server and one online, enabled computer.
QList<PhoneBridge> phoneBridges(const QList<LayoutScreen> &screens, const QList<PhoneLayoutItem> &phones);
std::optional<PhoneBridge> phoneBridgeFor(const QList<PhoneBridge> &bridges, const QString &phoneId);
//! First hit pops the phone. A later hit, or Shift, crosses to the far computer.
PhoneEdgeDecision decidePhoneEdgeHit(const PhoneEdgeHit &hit);
//! True when a portal edge should treat the phone window as currently shown.
bool phoneEdgeReportsVisible(bool phoneMapped, bool presenting);
//! Hide a visible or prewarming session so the next edge hit can open the phone again.
SessionState phoneSessionAfterHide(SessionState state, const SessionConfig &config);
//! After the phone pops up, ignore a second pass-through on the same swipe.
int phonePassThroughGraceMs();
bool phonePassThroughGraceActive(qint64 nowMs, qint64 shownAtMs, int graceMs = phonePassThroughGraceMs());
std::optional<EdgeHit> hitTestEdge(const HotEdge &edge, const QPoint &localPointer, int zone);
double alongFraction(const HotEdge &edge, const QPoint &localPointer);

//! Logical thickness of a persistent hot-edge bar.
int phoneHotEdgeBarThickness();
//! Space reserved on the triggered edge so the docked phone never covers the bar.
int phoneHotEdgeReservePx();
//! Shrink a monitor or work area on one edge by the reserved hot-edge strip.
QRect insetRectForHotEdge(const QRect &area, ScreenEdge side, int reservePx = -1);
DockGeometry dockOnMonitor(
    const QRect &monitor, ScreenEdge side, int phoneWidth, int phoneHeight, double alongFraction, int bezelThickness,
    double maxAlongFraction = 0.90, int hotEdgeReservePx = -1
);
DockGeometry alignPointer(DockGeometry dock, const QPoint &cursor, const QRect &monitor);
//! Slide the dock along its edge so the picture sits under the trigger, then clamp to the work area.
DockGeometry alignDockToTrigger(DockGeometry dock, const QPoint &trigger, const QRect &available);
DockGeometry placePhoneDock(
    const QRect &monitor, const QRect &available, ScreenEdge side, int phoneWidth, int phoneHeight,
    const QPoint &trigger, int bezelThickness
);
bool combinedContains(
    const QRect &video, const QRect &bezel, const QRect &edgeBar, const QPoint &point, bool dragActive
);

SessionStep reduceSession(const SessionState &state, const SessionConfig &config, SessionEvent event);
LeaveResult advanceLeave(const LeaveTracker &tracker, const LeaveSample &sample, int dtMs);
WaylandInside waylandPointerInside(const WaylandPointer &pointer);

bool isPlainText(const QString &text);
ClipPlan planClipboard(ClipboardIntent intent, const QString &text, bool canFocusAndPaste);
AdbCommand readClipboardCommand(const QString &serial);
constexpr int kMaxClipboardChars = 32768;
bool clipboardTextFits(const QString &text);
AdbCommand writeClipboardCommand(const QString &serial, const QString &text);
LaunchPlan planAppLaunch(const QString &serial, const QString &packageName, bool windowHidden);
AdbCommand pushFileCommand(const QString &serial, const QString &localPath);
QStringList scrcpyArguments(const ScrcpyRequest &request);
//! On Wayland, ask SDL to use XWayland so scrcpy can honor --window-x/--window-y.
bool scrcpyPrefersXwayland(const QString &platformName, const QString &display);
//! Map a Wayland logical dock rectangle into the XWayland pixel rectangle for the same monitor.
QRect mapLogicalRectToXwayland(const QRect &logicalRect, const QRect &logicalScreen, const QRect &xwaylandScreen);
//! Global XWayland scale: the largest ceil(devicePixelRatio) among the Wayland screens.
qreal xwaylandScaleForPixelRatios(const QList<qreal> &pixelRatios);
//! Scale one logical rectangle by the uniform XWayland desktop scale.
QRect scaleLogicalRectToXwayland(const QRect &logical, qreal scale);
//! Build fallback XWayland monitor rectangles from Wayland logical monitors.
QList<QRect> xwaylandMonitorsFromLogical(const QList<QRect> &logicalMonitors, qreal scale);
//! Parse `xrandr --current` or `xrandr --listmonitors` output into XWayland pixel rectangles.
QList<QRect> parseXrandrMonitorGeometries(const QString &xrandrOutput);
//! Match a logical monitor to the XWayland output that occupies the same desktop slot.
QRect matchXwaylandMonitor(const QRect &logicalMonitor, const QList<QRect> &xwaylandMonitors, qreal scale);
//! Map a logical rectangle through the mixed-DPI Wayland → XWayland desktop.
QRect mapLogicalRectToXwaylandDesktop(
    const QRect &logicalRect, const QList<QRect> &logicalMonitors, const QList<QRect> &xwaylandMonitors, qreal scale
);

//! One persistent hot-edge bar, keyed by phone and side.
struct PhoneEdgeBar
{
  QString phoneId;
  int side = 0;
  QString mode = QStringLiteral("idle");
  QRect geometry;
};

//! Tracks independent per-edge bars and their idle/dwell/loading modes.
class PhoneEdgeBarBook
{
public:
  void sync(const QList<PhoneEdgeBar> &edges);
  void setMode(const QString &phoneId, int side, const QString &mode);
  void settle(const QString &phoneId, int side = -1);
  void clear();
  bool contains(const QString &phoneId, int side) const;
  QString mode(const QString &phoneId, int side) const;
  QList<PhoneEdgeBar> bars() const;

private:
  QList<PhoneEdgeBar> m_bars;
};

QString phoneEdgeBarKey(const QString &phoneId, int side);
//! Show every indicator by default, or only the indicators of an active phone.
bool phoneHotEdgesShown(bool showAll, SessionPhase phase, bool edgeActive);
//! Safety timeout that returns a stuck dwell or loading bar to idle.
int phoneEdgeSafetyTimeoutMs(const QString &mode);

//! Generation-tagged dwell/loading watchdog. Re-arming the same mode keeps the original deadline.
class PhoneEdgeSafetyWatch
{
public:
  int arm(const QString &phoneId, int side, const QString &mode, qint64 nowMs);
  void clear(const QString &phoneId, int side = -1);
  void clearAll();
  bool armed(const QString &phoneId, int side) const;
  int generation(const QString &phoneId, int side) const;
  qint64 deadline(const QString &phoneId, int side) const;
  QList<PhoneEdgeBar> takeExpired(qint64 nowMs);

private:
  struct Entry
  {
    QString phoneId;
    int side = 0;
    QString mode;
    int generation = 0;
    qint64 deadlineMs = 0;
  };

  QList<Entry> m_entries;
  int m_generation = 0;
};
bool phoneBezelAutoShows(const QString &platformName);
bool phoneBezelShouldShow(bool sessionVisible, bool userOpened, bool autoShow);
//! Native Wayland can host the toolbar in an XWayland helper when DISPLAY is set.
bool phoneBezelHelperWanted(const QString &platformName, const QString &display);

//! One Qt XCB screen. topLeft is the native X11 origin Qt reports, logicalSize is QScreen::geometry().size().
struct XcbScreenScale
{
  QPoint topLeft;
  QSize logicalSize;
  qreal devicePixelRatio = 1.0;
};

//! Native X11 rectangle covered by a Qt XCB screen.
QRect xcbNativeScreenRect(const XcbScreenScale &screen);
//! Convert an XWayland native rectangle into the logical geometry Qt XCB expects.
QRect mapXwaylandNativeRectToQtLogical(const QRect &nativeRect, const QList<XcbScreenScale> &screens);
//! Screen index chosen for that native rectangle, or -1 when no screen was given.
int xcbScreenIndexForNativeRect(const QRect &nativeRect, const QList<XcbScreenScale> &screens);
//! Short battery label for the compact bezel, such as 85% or --%.
QString phoneBatteryLabel(int percent);
//! Shrink the bezel to the control size, keep it on the phone's top edge, and stay flush to the picture.
DockGeometry fitBezelToContent(DockGeometry dock, const QSize &content, const QRect &available);
//! After the show grace period, keep the bezel only while the bezel or the phone window is active.
bool phoneBezelKeepsFocus(bool graceActive, bool bezelActive, bool phoneActive);
//! True when a hot-edge hit must unmap and map the phone again.
bool phonePresentNeedsRemap(bool mapped, bool phoneActive, bool bezelActive, bool pinned);
QString normalizePhoneHideMode(const QString &mode);
bool phoneHideModeKeepsVisible(const QString &mode);
bool phoneHideModeHidesOnFocusLoss(const QString &mode);
bool phoneHideModeHidesOnPointerLeave(const QString &mode);
int clampPhoneAutoHideDelayMs(int delayMs);
//! Advance the pointer-leave countdown. Returns true when the phone should hide.
bool advancePhonePointerLeave(bool pointerInside, bool optionsOpen, int delayMs, int dtMs, int &outsideMs);
bool phoneFocusLossShouldHide(
    const QString &mode, bool graceActive, bool phoneActive, bool bezelActive, bool optionsActive
);
//! True when the pointer, a pressed button, or focus is still on the bezel or its Options dialog.
bool phoneBezelInteractionActive(
    bool pointerInBezel, bool pointerInOptions, bool buttonPressedOnBezel, bool bezelOrChildFocused,
    bool activeWindowIsBezelOrChild, bool optionsOpen
);
//! True while a phone or bezel popup is open, including main-GUI dialogs the X11 helper cannot see.
bool phonePopupKeepsFocus(bool popupOpen);
//! True during the short window after a popup closes, while focus is restored to scrcpy.
bool phoneFocusRestoreGraceActive(qint64 nowMs, qint64 closedAtMs, int graceMs = 800);
//! Unexpected helper exits inside this window count toward giving up.
int phoneBezelHelperCrashCount(int previousCount, qint64 previousCrashAtMs, qint64 nowMs, int windowMs = 10000);
//! Give up restarting only after a start failure or repeated rapid crashes.
bool phoneBezelHelperShouldGiveUp(bool failedToStart, int crashCount, int limit = 3);
//! Pin keeps the previous non-pin hide mode so Unpin can restore it.
PhoneRecord applyPhonePinButton(PhoneRecord record, bool pinned);
//! Options writes pin, focus_loss, or pointer_leave and keeps hideModeBeforePin in sync.
PhoneRecord applyPhoneHideModeChoice(PhoneRecord record, const QString &mode, int autoHideDelayMs);
//! A helper update must re-show a bezel that setWindowFlag hid.
bool phoneHelperUpdateKeepsBezelVisible(bool showCommand, bool wasVisible);
//! An update command must never show a currently hidden bezel.
bool phoneHelperUpdateMayShowBezel(bool showCommand, bool currentlyVisible);
//! A visible pinned phone does not arm its hot edge.
bool phonePinnedSessionIgnoresHotEdge(bool phoneMapped, const QString &hideMode);
//! Keep a pinned phone edge armed when a bridged computer sits behind it.
bool phoneHotEdgeStaysArmed(bool phoneMapped, const QString &hideMode, bool hasBridge);
//! Leaving Pin while the phone is shown needs a focus-restore grace window.
bool phoneHideModeLeftPin(const QString &oldMode, const QString &newMode);
//! Initial show grace while scrcpy is still being mapped.
int phoneShowGraceMs();
//! The helper reports blur and lets the controller hide the bezel with scrcpy.
bool phoneHelperHidesBezelOnBlur();
//! A ignored blur may be sent again after this interval.
bool phoneBlurMayResend(qint64 nowMs, qint64 lastSentAtMs, int throttleMs = 400);
QString scrcpyWindowMatch(const QString &phoneId);
QString scrcpyWindowTitle(const QString &phoneId);
QString scrcpyWindowTitle(const QString &phoneId, const QString &displayName);
QString phoneDisplayName(const PhoneRecord &record);
PhoneRecord applyPhoneRename(PhoneRecord record, const QString &requested);
PhoneRecord followPhoneModel(PhoneRecord record, const QString &model);
bool scrcpyCommandIsSession(const QString &args);
bool scrcpyProcessAlive(qint64 pid);
SessionState resetDeadScrcpySession(const SessionState &state, bool processAlive);
KeyPlan planKey(PhoneKey key, bool canInject, const QString &serial);

ExecutableChoice chooseExecutable(
    const QString &configured, bool configuredUsable, const QString &pathHit, const QStringList &wellKnown
);
bool sessionIsWayland(const QString &platformName, const QString &sessionType, const QString &waylandDisplay);
WindowControl windowControlFor(const QString &sessionType, bool xdotoolFound, bool unixLike);
WindowControl windowControlForPlatform(
    const QString &platformName, const QString &sessionType, const QString &waylandDisplay, bool xdotoolFound,
    bool unixLike, bool hasX11Display = false
);
//! True when the desktop is in dark mode. Qt's own scheme is trusted only when it already says Dark.
bool phoneDesktopPrefersDark(
    Qt::ColorScheme qtScheme, uint portalColorScheme, const QString &gnomeColorScheme, const QString &gtkTheme
);
//! A light supplied palette is replaced when dark mode is active.
QPalette phoneBezelPalette(bool dark, const QPalette &supplied);
bool phonePaletteLooksLight(const QPalette &palette);
bool parseBatteryCharging(const QString &dumpsys);
bool shouldRestartOwnedScrcpy(const QString &runningSerial, const QString &nextSerial, bool spawnedByUs);
bool shouldRestartForDisplay(int runningDisplayId, int nextDisplayId, bool spawnedByUs);
bool ownedProcessBlocksSpawn(bool processAlive, bool stopping);
QList<RunningScrcpy> parseScrcpyProcessList(const QString &text);
bool scrcpyCommandOwnsSerial(const QString &args, const QString &serial);
//! True when this scrcpy command line is a Deskflow-managed phone window.
bool scrcpyCommandIsDeskflowManaged(const QString &args, const QString &phoneId);
//! Adopt only a live Deskflow scrcpy for this phone. Foreign windows stay untouched.
bool shouldAdoptRunningScrcpy(const QString &args, const QString &serial, const QString &phoneId);
//! Hidden prewarm placement that stays on the target monitor instead of -32000,-32000.
QRect hiddenScrcpyPlacement(const QRect &monitor);
//! Clamp a dock rectangle so a corrupt size cannot allocate a huge window buffer.
QRect sanitizedPhoneDockRect(const QRect &rect);
//! Continue polling to hide a newly mapped prewarm window.
bool prewarmHideShouldRetry(bool hidden, bool presentRequested, int elapsedMs, int timeoutMs = 15000);
//! xdotool search arguments. Prewarm hide uses --onlyvisible so an unmapped
//! window is not treated as already hidden.
QStringList xdotoolSearchWindowArgs(const QString &title, bool onlyVisible);
enum class PrewarmHideStep
{
  Retry,
  UnmapVisible,
  FinishReady,
  Abort
};
//! One tick of a per-phone prewarm hide watch. Visible windows are unmapped and
//! the watch continues until timeout, present, or process exit.
PrewarmHideStep prewarmHideStep(
    bool processAlive, bool presentRequested, bool visibleWindowFound, int elapsedMs, int timeoutMs = 15000
);
//! Retry mapping the phone onto its dock after the first move races with map.
bool presentMoveShouldRetry(bool moved, int attempt, int maxAttempts = 8);
QList<SinkInput> parsePactlSinkInputs(const QString &text);
QStringList proxyVariablesToDrop();

//! Storage key for a serial. Not a default serial.
QString storageKeyForId(const QString &id);

} // namespace deskflow::phone

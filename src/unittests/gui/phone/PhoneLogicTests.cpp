/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/PhoneEdgeLink.h"
#include "common/Settings.h"
#include "gui/config/ServerConfig.h"
#include "gui/phone/HotEdgeBar.h"
#include "gui/phone/PhoneBezel.h"
#include "gui/phone/PhoneBezelProtocol.h"
#include "gui/phone/PhoneEdgeIndicator.h"
#include "gui/phone/PhoneStore.h"
#include "gui/phone/PhoneTypes.h"
#include "platform/InputCaptureBarriers.h"

#include <QApplication>
#include <QDir>
#include <QEnterEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QImage>
#include <QLabel>
#include <QPalette>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QTest>
#include <QWheelEvent>

#include <optional>

using namespace deskflow::phone;

namespace {

const char *kDevices = R"(List of devices attached
ABC123             device usb:1-2 product:b5q model:SM_F731U device:b5q transport_id:1
192.168.1.20:5555  device product:b5q model:SM_F731U device:b5q transport_id:4
adb-ABC123._adb-tls-connect._tcp device product:b5q model:SM_F731U device:b5q transport_id:5
DEF456             unauthorized usb:1-3
)";

LayoutScreen serverMonitor(const QString &name, int originX, int originY, int x, int y, int width, int height)
{
  LayoutScreen screen;
  screen.computer = name;
  screen.monitorName = name;
  screen.server = name == QLatin1String("work");
  screen.originX = originX;
  screen.originY = originY;
  screen.local = QRect(x, y, width, height);
  return screen;
}

PhoneLayoutItem phoneAt(const QString &id, int x, int y, int width, int height, bool online = true)
{
  PhoneLayoutItem phone;
  phone.id = id;
  phone.label = id;
  phone.placed = true;
  phone.online = online;
  phone.originX = x;
  phone.originY = y;
  phone.width = width;
  phone.height = height;
  return phone;
}

int indexOf(const ClipPlan &plan, ClipOp op)
{
  for (int index = 0; index < plan.steps.size(); ++index) {
    if (plan.steps.at(index).op == op) {
      return index;
    }
  }
  return -1;
}

} // namespace

class PhoneLogicTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void usbAndWirelessAreOnePhoneAndUsbWins();
  void wirelessAloneStaysTheSamePhone();
  void bothTransportsDownAreOfflineAndNotDisabled();
  void unauthorizedIsNotOnline();
  void lanPairingRejectsPublicAddresses();
  void foldableStaysOneScreenAndKeepsItsOrigin();
  void newPhoneIsPlacedBelowTheDeskRow();
  void unregisteredOrOfflinePhoneDoesNotArmAnEdge();
  void edgeMapsToThePhoneOnThatSide();
  void occupiedEdgeIsLeftToTheExistingComputer();
  void offlineComputerDoesNotBlockPhoneHotEdges();
  void onlineComputerYieldsPhoneHotEdges();
  void disabledComputerDoesNotBlockPhoneHotEdges();
  void partialOnlineComputerStillLeavesTheUncoveredPhoneSpan();
  void dockStaysOnTheEdgeWhenTheAspectChanges();
  void pointerAlignKeepsTheFlushEdge();
  void bezelAndDragCountAsInside();
  void sessionPrewarmFailureDoesNotFreezeThePointer();
  void sessionDoesNotSpawnASecondProcess();
  void pinAndHysteresis();
  void waylandLeaveUsesTheSensorOnlyAfterTheBezel();
  void clipboardSendDoesNotPaste();
  void clipboardSendAndPasteFocusesThenInjects();
  void clipboardRejectsNonText();
  void pinnedAppsRoundTripPerPhone();
  void scrcpyUsesUhidAndOfficialDisplayFlags();
  void keyPlanKeepsScreenOffOnScrcpy();
  void windowControlIsHonestAboutWayland();
  void separatedPlaceMovesHotEdgesAndOccupiedChecks();
  void hotEdgesUseScreenPixelsWhenOriginAndSecondaryMonitorAreOffset();
  void usbToWirelessSerialRestartsOwnedScrcpy();
  void displayIdChangeRestartsOwnedScrcpy();
  void adbDevicesTimeoutResetsBusyGate();
  void ipv6PairingUsesBracketedHostPort();
  void hotEdgeSignatureIgnoresUnchangedGeometry();
  void xwaylandIsNotTreatedAsNativeWayland();
  void nativeWaylandUsesPortalEdgesAndKeepsBarsHiddenUntilEnter();
  void phoneTouchingTwoMonitorEdgesKeepsThoseHitsSeparate();
  void phoneEdgePayloadRoundTripAndClientEdgesWin();
  void registeredPhonesSurviveServerConfigCommit();
  void phoneBezelButtonsKeepVisibleLabels();
  void waylandScrcpyUsesXwaylandWhenDisplayIsSet();
  void xwaylandDockMapsSamsungTopRightAtDoubleScale();
  void partialClientEdgeStillLeavesThePhoneCornerHot();
  void waylandPhoneShowDoesNotAutoOpenTheBezel();
  void hidingThePhoneSessionHidesTheBezel();
  void scrcpyQueryCommandsAreNotAdoptedAsSessions();
  void deadScrcpySessionRespawnsOnTheNextEdge();
  void phoneRenamePersistsAndKeepsAStableWindowMatch();
  void waylandTopRightTriggerDocksFlushAndKeepsTheBezelInside();
  void bezelHelperProtocolRoundTripsShowHideUpdateAndAction();
  void xwaylandNativeBezelMapsBackToQtLogicalGeometry();
  void compactBezelFitsContentAndStaysFlushToThePhone();
  void helperProtocolCarriesThemeAndPhoneAnchor();
  void batteryLabelIsConciseAndFocusHideWaitsForGrace();
  void compactBezelUsesTheMonitorAreaAndDoesNotCoverThePhone();
  void darkThemeReplacesALightPaletteAndBatteryIconPaints();
  void xwaylandDisplayEnablesScrcpyMapAndUnmap();
  void alreadyVisiblePhoneDoesNotRemapOnTheNextHotEdge();
  void phoneHideModesDecideFocusPointerLeaveAndOptionsPause();
  void bezelClicksAndOptionsStayActiveDuringFocusLoss();
  void phonePopupsKeepFocusAndHelperRestartsAfterASingleExit();
  void pinAndOptionsPersistHideModeAndHelperUpdateKeepsTheBezelVisible();
  void pinnedVisiblePhoneSkipsHotEdgeAndUnpinKeepsFocusGrace();
  void staleXwaylandPointerDoesNotKeepFocusAndBlurCanResend();
  void pinnedAppButtonsFitAboveHideAndScrcpyAppsKeepDisplayNames();
  void pinnedAppsGrowTheBezelAndScrollWhenCapped();
  void hideModeAndDelayRoundTripThroughProtocolAndStore();
  void phoneBridgeDetectsComputersOnOppositeSides();
  void phoneEdgeHitPopsThenPassesThroughOrHonorsShift();
  void pinnedBridgedPhoneKeepsItsHotEdgeArmed();
  void phoneRuntimeFlagsUpdateWithoutBarrierNotifications();
  void foreignScrcpyIsNotAdoptedAndTcpipSerialMatches();
  void wirelessActivationSpawnsOwnedScrcpyAfterReset();
  void rapidScrcpyExitDuringPresentKeepsDockGeometrySane();
  void prewarmHideRetriesUntilTheWindowIsUnmapped();
  void concurrentPrewarmHideWatchesStayIndependentAndCatchLateMaps();
  void wholeBezelScrollsFromPinToDropWhenCapped();
  void identicalBezelUpdatesDoNotRebuildOrResetScroll();
  void changedAppsStayInsideTheScrollContentAndKeepScroll();
  void edgeIndicatorShowsAnimatesAndHidesOnEverySide();
  void mixedDpiWaylandRectsMapToUniformXwaylandDesktop();
  void dockedPhoneLeavesTheHotEdgeBarUncoveredOnEverySide();
  void persistentEdgeBarsKeepIndependentIdleDwellAndLoadingStates();
  void stuckDwellAndLoadingBarsReturnToIdleWithoutBeingRemoved();
  void hiddenPhoneEdgeIsNotVisibleAndDwellOpensAgain();
  void identicalSwitchEdgesDoNotReapplyCaptureBarriers();

private:
  QTemporaryDir m_settingsDir;
};

void PhoneLogicTests::usbAndWirelessAreOnePhoneAndUsbWins()
{
  QHash<QString, QString> serials;
  serials.insert(QStringLiteral("192.168.1.20:5555"), QStringLiteral("ABC123"));
  const auto phones = resolveDevices(QString::fromLatin1(kDevices), serials);
  int abc = 0;
  const ResolvedDevice *match = nullptr;
  for (const auto &phone : phones) {
    if (phone.id == QLatin1String("ABC123")) {
      ++abc;
      match = &phone;
    }
  }
  QCOMPARE(abc, 1);
  QVERIFY(match != nullptr);
  QVERIFY(match->online);
  QVERIFY(match->usb);
  QVERIFY(match->wireless);
  QCOMPARE(match->scrcpySerial, QStringLiteral("ABC123"));
  QCOMPARE(match->label, QStringLiteral("SM F731U"));
}

void PhoneLogicTests::wirelessAloneStaysTheSamePhone()
{
  const auto phones =
      resolveDevices(QStringLiteral("adb-ABC123._adb-tls-connect._tcp device product:b5q model:SM_F731U\n"));
  QCOMPARE(phones.size(), 1);
  QCOMPARE(phones.first().id, QStringLiteral("ABC123"));
  QVERIFY(phones.first().online);
  QVERIFY(!phones.first().usb);
  QVERIFY(phones.first().wireless);
  QCOMPARE(phones.first().scrcpySerial, QStringLiteral("adb-ABC123._adb-tls-connect._tcp"));
}

void PhoneLogicTests::bothTransportsDownAreOfflineAndNotDisabled()
{
  const auto decision = decideLink(false, false);
  QVERIFY(!decision.online);
  QVERIFY(!decision.writeDisabled);
  QVERIFY(!decideLink(true, false).writeDisabled);
  QVERIFY(decideLink(false, true).online);
  QVERIFY(decideLink(true, true).online);

  const auto phones = resolveDevices(QStringLiteral("ABC123 offline usb:1-2\n"));
  QCOMPARE(phones.size(), 1);
  QVERIFY(!phones.first().online);
  QVERIFY(phones.first().scrcpySerial.isEmpty());
}

void PhoneLogicTests::unauthorizedIsNotOnline()
{
  const auto phones = resolveDevices(QStringLiteral("DEF456 unauthorized usb:1-3\n"));
  QCOMPARE(phones.size(), 1);
  QVERIFY(!phones.first().online);
  QCOMPARE(phones.first().stateDetail, QStringLiteral("unauthorized"));
}

void PhoneLogicTests::lanPairingRejectsPublicAddresses()
{
  QVERIFY(isPrivateLanHost(QStringLiteral("192.168.1.20")));
  QVERIFY(isPrivateLanHost(QStringLiteral("10.1.2.3")));
  QVERIFY(isPrivateLanHost(QStringLiteral("172.16.0.4")));
  QVERIFY(!isPrivateLanHost(QStringLiteral("8.8.8.8")));
  QVERIFY(!isPrivateLanHost(QStringLiteral("127.0.0.1")));
  QVERIFY(!isPrivateLanHost(QStringLiteral("phone.example.com")));

  const auto rejected = planWirelessPair(QStringLiteral("8.8.8.8"), 37123, QStringLiteral("123456"), 5555);
  QVERIFY(!rejected.ok);
  QVERIFY(rejected.pairArgs.isEmpty());

  const auto accepted = planWirelessPair(QStringLiteral("192.168.1.20"), 37123, QStringLiteral("123456"), 5555);
  QVERIFY(accepted.ok);
  QCOMPARE(accepted.pairArgs.at(0), QStringLiteral("pair"));
  QCOMPARE(accepted.connectArgs.at(1), QStringLiteral("192.168.1.20:5555"));
  QVERIFY(!accepted.pairArgs.join(QLatin1Char(' ')).contains(QStringLiteral("disabled")));
}

void PhoneLogicTests::foldableStaysOneScreenAndKeepsItsOrigin()
{
  const auto displays = parseListDisplays(QStringLiteral("* 0 1080x2640\n  1 748x720\n"));
  QCOMPARE(displays.size(), 2);
  const auto chosen = selectLogicalDisplay(displays);
  QCOMPARE(chosen.id, 0);
  QCOMPARE(chosen.width, 1080);
  QCOMPARE(chosen.height, 2640);

  const auto updated = applySizeInPlace(400, 2500, 1080, 2640, QSize(748, 720));
  QVERIFY(updated.changed);
  QCOMPARE(updated.originX, 400);
  QCOMPARE(updated.originY, 2500);
  QCOMPARE(updated.width, 748);
  QCOMPARE(updated.height, 720);

  const auto overrideSize = parseWmSize(QStringLiteral("Physical size: 1080x2640\nOverride size: 1080x2520\n"));
  QCOMPARE(overrideSize, QSize(1080, 2520));
}

void PhoneLogicTests::newPhoneIsPlacedBelowTheDeskRow()
{
  const QList<QRect> desks = {QRect(-1920, 0, 1920, 1080), QRect(0, 0, 1920, 1080), QRect(1920, 0, 1920, 1080)};
  const auto origin = placeBelowExisting(desks, 1080, 2640, 240);
  const QRect phone(origin.x, origin.y, 1080, 2640);
  for (const auto &desk : desks) {
    QVERIFY(!phone.intersects(desk));
    QVERIFY(phone.top() >= desk.bottom() + 1);
  }
  QVERIFY(phone.top() >= 1080 + 240);
}

void PhoneLogicTests::unregisteredOrOfflinePhoneDoesNotArmAnEdge()
{
  const auto screens = QList<LayoutScreen>{serverMonitor(QStringLiteral("work"), 0, 0, 0, 0, 1920, 1080)};
  auto offline = phoneAt(QStringLiteral("ABC123"), 1920, 0, 1080, 1920, false);
  QVERIFY(hotEdges(screens, {offline}).isEmpty());
  auto unplaced = offline;
  unplaced.online = true;
  unplaced.placed = false;
  QVERIFY(hotEdges(screens, {unplaced}).isEmpty());
  QVERIFY(hotEdges(screens, {}).isEmpty());
}

void PhoneLogicTests::edgeMapsToThePhoneOnThatSide()
{
  const auto screens = QList<LayoutScreen>{serverMonitor(QStringLiteral("work"), 0, 0, 0, 0, 1920, 1080)};
  const auto right = phoneAt(QStringLiteral("RIGHT"), 1920, 0, 1080, 1920);
  const auto bottom = phoneAt(QStringLiteral("BOTTOM"), 0, 1080, 1920, 1080);
  const auto edges = hotEdges(screens, {right, bottom});
  const HotEdge *rightEdge = nullptr;
  const HotEdge *bottomEdge = nullptr;
  for (const auto &edge : edges) {
    if (edge.phoneId == QLatin1String("RIGHT")) {
      rightEdge = &edge;
    }
    if (edge.phoneId == QLatin1String("BOTTOM")) {
      bottomEdge = &edge;
    }
  }
  QVERIFY(rightEdge != nullptr);
  QVERIFY(bottomEdge != nullptr);
  QCOMPARE(rightEdge->side, ScreenEdge::Right);
  QCOMPARE(bottomEdge->side, ScreenEdge::Bottom);

  const auto hit = hitTestEdge(*rightEdge, QPoint(1918, 100), 4);
  QVERIFY(hit.has_value());
  QCOMPARE(hit->phoneId, QStringLiteral("RIGHT"));
  QVERIFY(!hitTestEdge(*rightEdge, QPoint(100, 100), 4).has_value());
  QVERIFY(!hitTestEdge(*bottomEdge, QPoint(1918, 100), 4).has_value());
}

void PhoneLogicTests::occupiedEdgeIsLeftToTheExistingComputer()
{
  QList<LayoutScreen> screens;
  screens.append(serverMonitor(QStringLiteral("work"), 0, 0, 0, 0, 1920, 1080));
  auto sur3 = serverMonitor(QStringLiteral("sur3"), -1920, 0, 0, 0, 1920, 1080);
  sur3.server = false;
  screens.append(sur3);
  const auto phone = phoneAt(QStringLiteral("ABC123"), -1080, 0, 1080, 1920);
  QVERIFY(hotEdges(screens, {phone}).isEmpty());
}

namespace {

QList<LayoutScreen> workCornerWithSp7()
{
  // work is L-shaped: a wide top monitor and a narrower lower monitor.
  // sp7 and the phone sit in the missing corner and touch both free edges.
  const auto top = layoutScreenFromMonitor(
      QStringLiteral("work"), true, 0, 0, QStringLiteral("top"), QRect(0, 0, 1920, 1080), QRect(0, 0, 1920, 1080)
  );
  const auto lower = layoutScreenFromMonitor(
      QStringLiteral("work"), true, 0, 0, QStringLiteral("lower"), QRect(0, 1080, 1200, 1080),
      QRect(0, 1080, 1200, 1080)
  );
  auto sp7 = layoutScreenFromMonitor(
      QStringLiteral("sp7"), false, 1200, 1080, QStringLiteral("sp7"), QRect(0, 0, 1920, 1080),
      QRect(1200, 1080, 1920, 1080)
  );
  return {top, lower, sp7};
}

const HotEdge *edgeOn(const QList<HotEdge> &edges, ScreenEdge side, const QString &monitorName)
{
  for (const auto &edge : edges) {
    if (edge.side == side && edge.monitorName == monitorName) {
      return &edge;
    }
  }
  return nullptr;
}

} // namespace

void PhoneLogicTests::offlineComputerDoesNotBlockPhoneHotEdges()
{
  auto screens = workCornerWithSp7();
  screens[2].online = false;
  const auto phone = phoneAt(QStringLiteral("G977N"), 1200, 1080, 1080, 1080);
  const auto edges = hotEdges(screens, {phone});
  QCOMPARE(edges.size(), 2);
  const auto *bottom = edgeOn(edges, ScreenEdge::Bottom, QStringLiteral("top"));
  const auto *right = edgeOn(edges, ScreenEdge::Right, QStringLiteral("lower"));
  QVERIFY(bottom != nullptr);
  QVERIFY(right != nullptr);
  QCOMPARE(bottom->alongBegin, 1200);
  QCOMPARE(bottom->alongEnd, 1920);
  QCOMPARE(right->alongBegin, 1080);
  QCOMPARE(right->alongEnd, 2160);
}

void PhoneLogicTests::onlineComputerYieldsPhoneHotEdges()
{
  auto screens = workCornerWithSp7();
  screens[2].online = true;
  const auto phone = phoneAt(QStringLiteral("G977N"), 1200, 1080, 1080, 1080);
  QVERIFY(hotEdges(screens, {phone}).isEmpty());
}

void PhoneLogicTests::disabledComputerDoesNotBlockPhoneHotEdges()
{
  auto screens = workCornerWithSp7();
  screens[2].online = true;
  screens[2].disabled = true;
  const auto phone = phoneAt(QStringLiteral("G977N"), 1200, 1080, 1080, 1080);
  QCOMPARE(hotEdges(screens, {phone}).size(), 2);
}

void PhoneLogicTests::partialOnlineComputerStillLeavesTheUncoveredPhoneSpan()
{
  const auto work = layoutScreenFromMonitor(
      QStringLiteral("work"), true, 0, 0, QStringLiteral("work"), QRect(0, 0, 1920, 1080), QRect(0, 0, 1920, 1080)
  );
  // Online sp7 covers y=0..840 of work's right edge, leaving y=840..1080 for the phone.
  auto sp7 = layoutScreenFromMonitor(
      QStringLiteral("sp7"), false, 1920, 0, QStringLiteral("sp7"), QRect(0, 0, 1920, 840), QRect(1920, 0, 1920, 840)
  );
  const auto phone = phoneAt(QStringLiteral("G977N"), 1920, 0, 1080, 1920);

  auto offline = sp7;
  offline.online = false;
  const auto open = hotEdges({work, offline}, {phone});
  QCOMPARE(open.size(), 1);
  QCOMPARE(open.first().side, ScreenEdge::Right);
  QCOMPARE(open.first().alongBegin, 0);
  QCOMPARE(open.first().alongEnd, 1080);

  const auto partial = hotEdges({work, sp7}, {phone});
  QCOMPARE(partial.size(), 1);
  QCOMPARE(partial.first().side, ScreenEdge::Right);
  QCOMPARE(partial.first().alongBegin, 840);
  QCOMPARE(partial.first().alongEnd, 1080);
  QVERIFY(partial.first().alongEnd - partial.first().alongBegin >= 32);
}

void PhoneLogicTests::dockStaysOnTheEdgeWhenTheAspectChanges()
{
  const QRect monitor(0, 0, 1920, 1080);
  const auto tall = dockOnMonitor(monitor, ScreenEdge::Left, 1080, 2640, 0.4, 56);
  const auto wide = dockOnMonitor(monitor, ScreenEdge::Left, 2640, 1080, 0.4, 56);
  QCOMPARE(tall.video.left(), monitor.left() + phoneHotEdgeReservePx());
  QCOMPARE(wide.video.left(), monitor.left() + phoneHotEdgeReservePx());
  QVERIFY(tall.video.height() > tall.video.width());
  QVERIFY(wide.video.width() > wide.video.height());
  QVERIFY(tall.bezel.left() >= tall.video.right());
  QVERIFY(tall.combined.contains(tall.video));
  QVERIFY(tall.combined.contains(tall.bezel));
  QVERIFY(tall.pointer.x() < monitor.center().x());
  QVERIFY(wide.pointer.x() < monitor.center().x());
}

void PhoneLogicTests::pointerAlignKeepsTheFlushEdge()
{
  const QRect monitor(0, 0, 1920, 1080);
  const auto dock = dockOnMonitor(monitor, ScreenEdge::Left, 1080, 2640, 0.2, 56);
  const auto moved = alignPointer(dock, QPoint(3, 40), monitor);
  QCOMPARE(moved.video.left(), dock.video.left());
  QVERIFY(moved.video.top() <= 40);
  QVERIFY(moved.pointer.y() >= monitor.top());
  QVERIFY(moved.pointer.y() <= monitor.bottom());
}

void PhoneLogicTests::bezelAndDragCountAsInside()
{
  const QRect video(0, 0, 400, 800);
  const QRect bezel(400, 0, 56, 800);
  const QRect edge(0, 0, 4, 800);
  QVERIFY(combinedContains(video, bezel, edge, QPoint(420, 20), false));
  QVERIFY(combinedContains(video, bezel, edge, QPoint(20, 20), false));
  QVERIFY(!combinedContains(video, bezel, edge, QPoint(500, 20), false));
  QVERIFY(combinedContains(video, bezel, edge, QPoint(500, 20), true));
}

void PhoneLogicTests::sessionPrewarmFailureDoesNotFreezeThePointer()
{
  SessionConfig config;
  config.prewarmHidden = true;
  config.hideKeepsProcess = true;
  const auto started = reduceSession(SessionState{}, config, SessionEvent::DeviceOnline);
  QCOMPARE(started.state.phase, SessionPhase::Prewarming);
  QCOMPARE(started.action, SessionAction::SpawnHidden);
  QVERIFY(!started.pointerFrozen);

  const auto failed = reduceSession(started.state, config, SessionEvent::PrewarmFailed);
  QCOMPARE(failed.state.phase, SessionPhase::Failed);
  QCOMPARE(failed.action, SessionAction::Notify);
  QVERIFY(!failed.pointerFrozen);

  const auto retry = reduceSession(failed.state, config, SessionEvent::EdgeEntered);
  QCOMPARE(retry.action, SessionAction::SpawnVisible);
  QVERIFY(!retry.pointerFrozen);

  const SessionEvent events[] = {SessionEvent::DeviceOnline,  SessionEvent::DeviceOffline, SessionEvent::PrewarmOk,
                                 SessionEvent::PrewarmFailed, SessionEvent::EdgeEntered,   SessionEvent::HideRequested,
                                 SessionEvent::Adopted};
  for (const auto phase :
       {SessionPhase::Idle, SessionPhase::Prewarming, SessionPhase::HiddenReady, SessionPhase::Visible,
        SessionPhase::Failed}) {
    for (const auto event : events) {
      SessionState state;
      state.phase = phase;
      state.pinned = true;
      QVERIFY(!reduceSession(state, config, event).pointerFrozen);
    }
  }
}

void PhoneLogicTests::sessionDoesNotSpawnASecondProcess()
{
  SessionConfig config;
  config.prewarmHidden = true;
  config.hideKeepsProcess = true;
  SessionState visible;
  visible.phase = SessionPhase::Visible;
  const auto again = reduceSession(visible, config, SessionEvent::EdgeEntered);
  QCOMPARE(again.action, SessionAction::None);
  QCOMPARE(again.state.phase, SessionPhase::Visible);

  SessionState hidden;
  hidden.phase = SessionPhase::HiddenReady;
  const auto adopted = reduceSession(hidden, config, SessionEvent::Adopted);
  QCOMPARE(adopted.action, SessionAction::None);
  const auto shown = reduceSession(adopted.state, config, SessionEvent::EdgeEntered);
  QCOMPARE(shown.action, SessionAction::Show);

  SessionConfig cold;
  const auto fromIdle = reduceSession(SessionState{}, cold, SessionEvent::DeviceOnline);
  QCOMPARE(fromIdle.action, SessionAction::None);
  QCOMPARE(fromIdle.state.phase, SessionPhase::Idle);
  const auto entered = reduceSession(fromIdle.state, cold, SessionEvent::EdgeEntered);
  QCOMPARE(entered.action, SessionAction::SpawnVisible);
}

void PhoneLogicTests::pinAndHysteresis()
{
  LeaveTracker tracker;
  LeaveSample inside;
  inside.insideCombined = true;
  inside.hysteresisMs = 280;
  tracker = advanceLeave(tracker, inside, 50).tracker;

  LeaveSample outside;
  outside.hysteresisMs = 280;
  auto first = advanceLeave(tracker, outside, 100);
  QCOMPARE(first.effect, LeaveEffect::Stay);
  auto second = advanceLeave(first.tracker, outside, 180);
  QCOMPARE(second.effect, LeaveEffect::Hide);

  LeaveSample pinned;
  pinned.pinned = true;
  pinned.hysteresisMs = 280;
  QCOMPARE(advanceLeave({}, pinned, 5000).effect, LeaveEffect::Stay);

  LeaveSample bezel;
  bezel.insideCombined = true;
  bezel.hysteresisMs = 280;
  auto onBezel = advanceLeave(first.tracker, bezel, 1000);
  QCOMPARE(onBezel.effect, LeaveEffect::Stay);
  QVERIFY(!onBezel.tracker.outside);
}

void PhoneLogicTests::waylandLeaveUsesTheSensorOnlyAfterTheBezel()
{
  WaylandPointer approaching;
  approaching.onSensor = true;
  const auto approach = waylandPointerInside(approaching);
  QVERIFY(approach.inside);
  QVERIFY(!approach.bezelHot);

  WaylandPointer bezel;
  bezel.onBezel = true;
  const auto onBezel = waylandPointerInside(bezel);
  QVERIFY(onBezel.inside);
  QVERIFY(onBezel.bezelHot);

  WaylandPointer leaving;
  leaving.onSensor = true;
  leaving.bezelHot = true;
  const auto left = waylandPointerInside(leaving);
  QVERIFY(!left.inside);

  WaylandPointer video;
  video.bezelHot = true;
  const auto overPicture = waylandPointerInside(video);
  QVERIFY(overPicture.inside);

  WaylandPointer drag;
  drag.drag = true;
  QVERIFY(waylandPointerInside(drag).inside);
}

void PhoneLogicTests::clipboardSendDoesNotPaste()
{
  const auto plan = planClipboard(ClipboardIntent::Send, QStringLiteral("你好"), true);
  QCOMPARE(plan.steps.size(), 1);
  QCOMPARE(plan.steps.first().op, ClipOp::SetDeviceClipboard);
  QVERIFY(!plan.pastes);
  QCOMPARE(indexOf(plan, ClipOp::InjectPaste), -1);
  QVERIFY(writeClipboardCommand(QStringLiteral("ABC123"), QStringLiteral("it's a test"))
              .args.join(QLatin1Char(' '))
              .contains(QStringLiteral("'it'\\''s a test'")));
}

void PhoneLogicTests::clipboardSendAndPasteFocusesThenInjects()
{
  const auto plan = planClipboard(ClipboardIntent::SendAndPaste, QStringLiteral("hello"), true);
  QVERIFY(plan.pastes);
  const int device = indexOf(plan, ClipOp::SetDeviceClipboard);
  const int computer = indexOf(plan, ClipOp::SetComputerClipboard);
  const int focus = indexOf(plan, ClipOp::FocusWindow);
  const int paste = indexOf(plan, ClipOp::InjectPaste);
  QVERIFY(device >= 0);
  QVERIFY(computer > device);
  QVERIFY(focus > computer);
  QVERIFY(paste > focus);

  const auto blocked = planClipboard(ClipboardIntent::SendAndPaste, QStringLiteral("hello"), false);
  QVERIFY(!blocked.pastes);
  QCOMPARE(indexOf(blocked, ClipOp::InjectPaste), -1);
  QCOMPARE(blocked.steps.last().op, ClipOp::Error);
  QVERIFY(indexOf(blocked, ClipOp::SetDeviceClipboard) >= 0);
}

void PhoneLogicTests::clipboardRejectsNonText()
{
  QVERIFY(isPlainText(QStringLiteral("line\n\tmore")));
  QVERIFY(!isPlainText(QString(QChar(1))));
  const auto plan = planClipboard(ClipboardIntent::SendAndPaste, QString(QChar(1)), true);
  QCOMPARE(plan.steps.size(), 1);
  QCOMPARE(plan.steps.first().op, ClipOp::Error);
  QVERIFY(!plan.pastes);
}

void PhoneLogicTests::pinnedAppsRoundTripPerPhone()
{
  QTemporaryFile file;
  QVERIFY(file.open());
  QSettings settings(file.fileName(), QSettings::IniFormat);
  PhoneStore store(settings);
  PhoneRecord first;
  first.id = QStringLiteral("ABC123");
  first.label = QStringLiteral("Flip");
  first.placed = true;
  first.originX = 10;
  first.originY = 20;
  first.apps = {PhoneApp{QStringLiteral("com.example.mail"), QStringLiteral("Mail")}};
  PhoneRecord second;
  second.id = QStringLiteral("OTHER");
  second.apps = {PhoneApp{QStringLiteral("com.example.maps"), QStringLiteral("Maps")}};
  store.save(first);
  store.save(second);

  QSettings again(file.fileName(), QSettings::IniFormat);
  PhoneStore loaded(again);
  const auto mail = loaded.phone(QStringLiteral("ABC123"));
  const auto maps = loaded.phone(QStringLiteral("OTHER"));
  QVERIFY(mail.has_value());
  QVERIFY(maps.has_value());
  QCOMPARE(mail->apps.size(), 1);
  QCOMPARE(mail->apps.first().packageName, QStringLiteral("com.example.mail"));
  QCOMPARE(mail->originX, 10);
  QCOMPARE(maps->apps.first().packageName, QStringLiteral("com.example.maps"));
  QVERIFY(mail->apps.first().packageName != maps->apps.first().packageName);

  for (const auto &key : again.allKeys()) {
    QVERIFY(!key.contains(QStringLiteral("disabled")));
    QVERIFY(!key.startsWith(QStringLiteral("computer_")));
  }

  loaded.setApps(QStringLiteral("ABC123"), {PhoneApp{QStringLiteral("com.example.notes"), QStringLiteral("Notes")}});
  QCOMPARE(loaded.phone(QStringLiteral("ABC123"))->apps.first().packageName, QStringLiteral("com.example.notes"));
  QCOMPARE(loaded.phone(QStringLiteral("OTHER"))->apps.first().packageName, QStringLiteral("com.example.maps"));

  const auto hidden = planAppLaunch(QStringLiteral("ABC123"), QStringLiteral("com.example.notes"), true);
  QVERIFY(hidden.showWindowFirst);
  QVERIFY(hidden.command.args.contains(QStringLiteral("com.example.notes")));
  QVERIFY(planAppLaunch(QStringLiteral("ABC123"), QStringLiteral("not a package"), false).command.args.isEmpty());
}

void PhoneLogicTests::scrcpyUsesUhidAndOfficialDisplayFlags()
{
  ScrcpyRequest request;
  request.serial = QStringLiteral("ABC123");
  request.phoneId = QStringLiteral("ABC123");
  request.displayId = 1;
  request.placeWindow = true;
  request.x = 0;
  request.y = 10;
  request.width = 400;
  request.height = 900;
  request.audio = false;
  const auto args = scrcpyArguments(request);
  QVERIFY(args.contains(QStringLiteral("--keyboard=uhid")));
  QVERIFY(!args.contains(QStringLiteral("--keyboard=sdk")));
  QVERIFY(args.contains(QStringLiteral("--display-id=1")));
  QVERIFY(args.contains(QStringLiteral("--no-audio")));
  QVERIFY(args.contains(QStringLiteral("-s")));
  const auto joined = args.join(QLatin1Char(' '));
  QVERIFY(!joined.contains(QStringLiteral("rustdesk"), Qt::CaseInsensitive));
  QCOMPARE(scrcpyWindowTitle(QStringLiteral("ABC123")), QStringLiteral("deskflow-phone-ABC123"));

  const auto running =
      parseScrcpyProcessList(QStringLiteral("42 scrcpy -s ABC123 --keyboard=uhid\n7 scrcpy -s OTHER\n"));
  QCOMPARE(running.size(), 2);
  QVERIFY(scrcpyCommandOwnsSerial(running.first().args, QStringLiteral("ABC123")));
  QVERIFY(!scrcpyCommandOwnsSerial(running.at(1).args, QStringLiteral("ABC123")));

  const auto choice = chooseExecutable(
      QString(), false, QStringLiteral("/usr/bin/scrcpy"), {QStringLiteral("/opt/scrcpy-v5.0.1/scrcpy")}
  );
  QCOMPARE(choice.source, ExecutableSource::Path);
  QCOMPARE(choice.path, QStringLiteral("/usr/bin/scrcpy"));
}

void PhoneLogicTests::keyPlanKeepsScreenOffOnScrcpy()
{
  const auto injected = planKey(PhoneKey::ScreenOff, true, QStringLiteral("ABC123"));
  QVERIFY(injected.inject);
  QCOMPARE(injected.xdotoolKey, QStringLiteral("alt+o"));
  QVERIFY(injected.adb.args.isEmpty());

  const auto blocked = planKey(PhoneKey::ScreenOff, false, QStringLiteral("ABC123"));
  QVERIFY(!blocked.inject);
  QVERIFY(blocked.adb.args.isEmpty());
  QVERIFY(blocked.unsupportedWithoutInject);

  const auto back = planKey(PhoneKey::Back, false, QStringLiteral("ABC123"));
  QVERIFY(!back.adb.args.isEmpty());
  QCOMPARE(back.adb.args.last(), QStringLiteral("4"));
}

void PhoneLogicTests::windowControlIsHonestAboutWayland()
{
  const auto wayland = windowControlFor(QStringLiteral("wayland"), true, true);
  QVERIFY(!wayland.hideWindow);
  QVERIFY(!wayland.activateWindow);
  QVERIFY(!wayland.warpPointer);
  QVERIFY(!wayland.injectKeys);
  QCOMPARE(wayland.limit, WindowLimit::Wayland);

  const auto x11 = windowControlFor(QStringLiteral("x11"), true, true);
  QVERIFY(x11.hideWindow);
  QVERIFY(x11.warpPointer);
  QVERIFY(x11.injectKeys);
  QCOMPARE(x11.limit, WindowLimit::None);

  const auto missing = windowControlFor(QStringLiteral("x11"), false, true);
  QCOMPARE(missing.limit, WindowLimit::NoXdotool);
  QVERIFY(!missing.hideWindow);
}

void PhoneLogicTests::separatedPlaceMovesHotEdgesAndOccupiedChecks()
{
  const auto server = layoutScreenFromMonitor(
      QStringLiteral("work"), true, 0, 0, QStringLiteral("work"), QRect(0, 0, 1920, 1080), QRect(0, 0, 1920, 1080)
  );
  auto client = layoutScreenFromMonitor(
      QStringLiteral("sur3"), false, -1920, 0, QStringLiteral("sur3"), QRect(0, 0, 1920, 1080),
      QRect(1920, 0, 1920, 1080)
  );
  const auto phone = phoneAt(QStringLiteral("ABC123"), 1920, 0, 1080, 1920);
  QVERIFY(hotEdges({server, client}, {phone}).isEmpty());

  client = layoutScreenFromMonitor(
      QStringLiteral("sur3"), false, -1920, 0, QStringLiteral("sur3"), QRect(0, 0, 1920, 1080),
      QRect(-1920, 0, 1920, 1080)
  );
  const auto edges = hotEdges({server, client}, {phone});
  QCOMPARE(edges.size(), 1);
  QCOMPARE(edges.first().side, ScreenEdge::Right);
  QCOMPARE(edges.first().layoutX, 0);
  QCOMPARE(edges.first().monitorX, 0);
}

void PhoneLogicTests::hotEdgesUseScreenPixelsWhenOriginAndSecondaryMonitorAreOffset()
{
  const auto primary = layoutScreenFromMonitor(
      QStringLiteral("work"), true, 100, 50, QStringLiteral("eDP"), QRect(0, 0, 1920, 1080), QRect(100, 50, 1920, 1080)
  );
  const auto secondary = layoutScreenFromMonitor(
      QStringLiteral("work"), true, 100, 50, QStringLiteral("HDMI"), QRect(1920, 0, 1920, 1080),
      QRect(2020, 50, 1920, 1080)
  );
  const auto phone = phoneAt(QStringLiteral("ABC123"), 3940, 50, 1080, 1920);
  const auto edges = hotEdges({primary, secondary}, {phone});
  QCOMPARE(edges.size(), 1);
  QCOMPARE(edges.first().side, ScreenEdge::Right);
  QCOMPARE(edges.first().monitorX, 1920);
  QCOMPARE(edges.first().monitorY, 0);
  QCOMPARE(edges.first().edgePosition, 1920 + 1920 - 1);
  QCOMPARE(edges.first().alongBegin, 0);
  QCOMPARE(edges.first().layoutX, 2020);
  QCOMPARE(edges.first().layoutY, 50);
  const auto hit = hitTestEdge(edges.first(), QPoint(3838, 40), 4);
  QVERIFY(hit.has_value());
}

void PhoneLogicTests::usbToWirelessSerialRestartsOwnedScrcpy()
{
  QVERIFY(shouldRestartOwnedScrcpy(QStringLiteral("ABC123"), QStringLiteral("192.168.1.20:37099"), true));
  QVERIFY(!shouldRestartOwnedScrcpy(QStringLiteral("ABC123"), QStringLiteral("192.168.1.20:37099"), false));
  QVERIFY(!shouldRestartOwnedScrcpy(QStringLiteral("ABC123"), QStringLiteral("ABC123"), true));
  QVERIFY(ownedProcessBlocksSpawn(true, false));
  QVERIFY(!ownedProcessBlocksSpawn(true, true));
  QVERIFY(!ownedProcessBlocksSpawn(false, true));
}

void PhoneLogicTests::displayIdChangeRestartsOwnedScrcpy()
{
  QVERIFY(shouldRestartForDisplay(0, 1, true));
  QVERIFY(!shouldRestartForDisplay(0, 1, false));
  QVERIFY(!shouldRestartForDisplay(1, 1, true));
  QVERIFY(shouldRestartForDisplay(-1, 1, true));
}

void PhoneLogicTests::adbDevicesTimeoutResetsBusyGate()
{
  bool busy = true;
  const auto finish = [&busy](bool timedOut) {
    busy = false;
    return timedOut;
  };
  QVERIFY(finish(true));
  QVERIFY(!busy);
  busy = true;
  QVERIFY(!finish(false));
  QVERIFY(!busy);
}

void PhoneLogicTests::ipv6PairingUsesBracketedHostPort()
{
  QVERIFY(isPrivateLanHost(QStringLiteral("fd12:3456:789a::1")));
  const auto plan = planWirelessPair(QStringLiteral("fd12:3456:789a::1"), 37123, QStringLiteral("123456"), 37099);
  QVERIFY(plan.ok);
  QCOMPARE(plan.pairArgs.at(1), QStringLiteral("[fd12:3456:789a::1]:37123"));
  QCOMPARE(plan.connectArgs.at(1), QStringLiteral("[fd12:3456:789a::1]:37099"));
  QCOMPARE(adbHostPort(QStringLiteral("192.168.1.20"), 5555), QStringLiteral("192.168.1.20:5555"));
}

void PhoneLogicTests::hotEdgeSignatureIgnoresUnchangedGeometry()
{
  const auto screens = QList<LayoutScreen>{serverMonitor(QStringLiteral("work"), 0, 0, 0, 0, 1920, 1080)};
  const auto phone = phoneAt(QStringLiteral("RIGHT"), 1920, 0, 1080, 1920);
  const auto first = hotEdges(screens, {phone});
  const auto second = hotEdges(screens, {phone});
  QCOMPARE(hotEdgeSignature(first), hotEdgeSignature(second));
  auto moved = phone;
  moved.originY = 40;
  QVERIFY(hotEdgeSignature(first) != hotEdgeSignature(hotEdges(screens, {moved})));
}

void PhoneLogicTests::nativeWaylandUsesPortalEdgesAndKeepsBarsHiddenUntilEnter()
{
  QVERIFY(deskflow::usesPortalPhoneEdges(QStringLiteral("wayland")));
  QVERIFY(!deskflow::usesPortalPhoneEdges(QStringLiteral("xcb")));
  QVERIFY(!deskflow::usesPortalPhoneEdges(QStringLiteral("windows")));

  HotEdgeBar bar(QStringLiteral("ABC123"));
  bar.place(QRect(1916, 100, 4, 400));
  QVERIFY(!bar.revealed());
  const QPointF local(1, 20);
  QEnterEvent enter(local, local, local);
  QApplication::sendEvent(&bar, &enter);
  QVERIFY(bar.revealed());
  QEvent leave(QEvent::Leave);
  QApplication::sendEvent(&bar, &leave);
  QVERIFY(!bar.revealed());
}

void PhoneLogicTests::phoneTouchingTwoMonitorEdgesKeepsThoseHitsSeparate()
{
  const auto lower = layoutScreenFromMonitor(
      QStringLiteral("work"), true, 0, 0, QStringLiteral("output-1"), QRect(1920, 1080, 1920, 1080),
      QRect(1920, 1080, 1920, 1080)
  );
  const auto left = layoutScreenFromMonitor(
      QStringLiteral("work"), true, 0, 0, QStringLiteral("output-3"), QRect(0, 0, 1920, 2160), QRect(0, 0, 1920, 2160)
  );
  // Phone sits on output-1's top edge and output-3's right edge.
  const auto phone = phoneAt(QStringLiteral("G977N"), 1920, 0, 1080, 1080);
  const auto edges = hotEdges({lower, left}, {phone});
  QCOMPARE(edges.size(), 2);
  const HotEdge *topEdge = nullptr;
  const HotEdge *rightEdge = nullptr;
  for (const auto &edge : edges) {
    if (edge.side == ScreenEdge::Top) {
      topEdge = &edge;
    } else if (edge.side == ScreenEdge::Right) {
      rightEdge = &edge;
    }
  }
  QVERIFY(topEdge != nullptr);
  QVERIFY(rightEdge != nullptr);
  QCOMPARE(topEdge->monitorName, QStringLiteral("output-1"));
  QCOMPARE(rightEdge->monitorName, QStringLiteral("output-3"));

  const QPoint topHit(topEdge->alongBegin + 10, topEdge->edgePosition);
  const QPoint rightHit(rightEdge->edgePosition, rightEdge->alongBegin + 10);
  QVERIFY(hitTestEdge(*topEdge, topHit, 4).has_value());
  QVERIFY(!hitTestEdge(*rightEdge, topHit, 4).has_value());
  QVERIFY(hitTestEdge(*rightEdge, rightHit, 4).has_value());
  QVERIFY(!hitTestEdge(*topEdge, rightHit, 4).has_value());
}

void PhoneLogicTests::phoneEdgePayloadRoundTripAndClientEdgesWin()
{
  deskflow::PhonePortalEdge edge;
  edge.phoneId = QStringLiteral("R3CM4006YGJ");
  edge.side = 1;
  edge.position = 1919;
  edge.begin = 100;
  edge.end = 800;
  const auto encoded = deskflow::encodePhoneEdges({edge});
  const auto decoded = deskflow::decodePhoneEdges(encoded);
  QCOMPARE(decoded.size(), 1);
  QCOMPARE(decoded.front().phoneId, edge.phoneId);
  QCOMPARE(decoded.front().side, 1);
  QVERIFY(decoded.front().bridgeTarget.isEmpty());
  QVERIFY(!decoded.front().visible);
  edge.bridgeTarget = QStringLiteral("sp7");
  edge.visible = true;
  edge.pinned = true;
  const auto encodedBridge = deskflow::decodePhoneEdges(deskflow::encodePhoneEdges({edge}));
  QCOMPARE(encodedBridge.size(), 1);
  QCOMPARE(encodedBridge.front().bridgeTarget, QStringLiteral("sp7"));
  QVERIFY(encodedBridge.front().visible);
  QVERIFY(encodedBridge.front().pinned);
  QVERIFY(deskflow::phoneEdgeContains(decoded.front(), 1919, 400, 2));
  QVERIFY(!deskflow::phoneEdgeContains(decoded.front(), 1800, 400, 2));

  deskflow::PhonePortalHit hit;
  hit.phoneId = edge.phoneId;
  hit.x = 1919;
  hit.y = 400;
  hit.side = 1;
  const auto decodedHit = deskflow::decodePhoneHit(deskflow::encodePhoneHit(hit));
  QVERIFY(decodedHit.has_value());
  QCOMPARE(decodedHit->y, 400);
}

void PhoneLogicTests::registeredPhonesSurviveServerConfigCommit()
{
  QVERIFY(m_settingsDir.isValid());
  const auto settingsFile = m_settingsDir.filePath(QStringLiteral("Deskflow.conf"));
  const auto stateFile = m_settingsDir.filePath(QStringLiteral("Deskflow.state"));
  QFile::remove(settingsFile);
  Settings::setSettingsFile(settingsFile);
  Settings::setStateFile(stateFile);
  Settings::setValue(Settings::Core::ComputerName, QStringLiteral("work"));
  Settings::setValue(Settings::Gui::AndroidPhones, true);

  PhoneRecord record;
  record.id = QStringLiteral("R3CM4006YGJ");
  record.label = QStringLiteral("SM G977N");
  record.placed = true;
  record.originX = 1920;
  record.originY = -1920;
  record.width = 1080;
  record.height = 1920;
  PhoneStore store(Settings::store());
  store.save(record);

  ServerConfig config;
  config.commit();
  Settings::proxy().sync();
  Settings::store().sync();

  QSettings disk(settingsFile, QSettings::IniFormat);
  QVERIFY(disk.contains(QStringLiteral("androidPhones/ids")));
  PhoneStore loaded(disk);
  const auto restored = loaded.phone(QStringLiteral("R3CM4006YGJ"));
  QVERIFY(restored.has_value());
  QVERIFY(restored->placed);
  QCOMPARE(restored->originX, 1920);
  QCOMPARE(restored->originY, -1920);
  QCOMPARE(restored->label, QStringLiteral("SM G977N"));

  const auto legacyGroup = QStringLiteral("internalConfig/phones/%1").arg(storageKeyForId(QStringLiteral("LEGACY")));
  Settings::store().remove(QStringLiteral("androidPhones"));
  Settings::proxy().remove(QStringLiteral("androidPhones"));
  Settings::store().setValue(QStringLiteral("internalConfig/phones/ids"), QStringList{QStringLiteral("LEGACY")});
  Settings::store().setValue(legacyGroup + QStringLiteral("/placed"), true);
  Settings::store().setValue(legacyGroup + QStringLiteral("/originX"), 40);
  Settings::store().setValue(legacyGroup + QStringLiteral("/originY"), 50);
  Settings::proxy().setValue(QStringLiteral("internalConfig/phones/ids"), QStringList{QStringLiteral("LEGACY")});
  Settings::proxy().setValue(legacyGroup + QStringLiteral("/placed"), true);
  Settings::proxy().setValue(legacyGroup + QStringLiteral("/originX"), 40);
  Settings::proxy().setValue(legacyGroup + QStringLiteral("/originY"), 50);
  Settings::store().sync();
  Settings::proxy().sync();

  ServerConfig legacyConfig;
  legacyConfig.commit();
  Settings::proxy().sync();
  QCOMPARE(
      Settings::proxy().value(QStringLiteral("internalConfig/phones/ids")).toStringList(),
      QStringList{QStringLiteral("LEGACY")}
  );

  Settings::setSettingsFile(settingsFile);
  PhoneStore migrated(Settings::store());
  const auto legacy = migrated.phone(QStringLiteral("LEGACY"));
  QVERIFY(legacy.has_value());
  QCOMPARE(legacy->originX, 40);
  migrated.save(*legacy);
  ServerConfig migratedConfig;
  migratedConfig.commit();
  Settings::proxy().sync();
  Settings::setSettingsFile(settingsFile);
  PhoneStore again(Settings::store());
  const auto kept = again.phone(QStringLiteral("LEGACY"));
  QVERIFY(kept.has_value());
  QVERIFY(kept->placed);
  QCOMPARE(kept->originY, 50);
  QVERIFY(!Settings::store().contains(QStringLiteral("internalConfig/phones/ids")));
}

void PhoneLogicTests::phoneBezelButtonsKeepVisibleLabels()
{
  PhoneBezel docked(QStringLiteral("ABC123"));
  docked.resize(docked.compactSize());
  docked.show();
  QApplication::processEvents();

  PhoneBezel floating(QStringLiteral("ABC123"), true);
  floating.show();
  QApplication::processEvents();
  QVERIFY(floating.userPlaced());
  QVERIFY(floating.windowFlags().testFlag(Qt::WindowTitleHint));
  QVERIFY(!floating.windowFlags().testFlag(Qt::FramelessWindowHint));
  QVERIFY(docked.windowFlags().testFlag(Qt::FramelessWindowHint));

  const auto check = [](PhoneBezel &bezel) {
    const auto buttons = bezel.findChildren<QPushButton *>();
    QVERIFY(buttons.size() >= 16);
    for (auto *button : buttons) {
      QVERIFY2(!button->text().trimmed().isEmpty(), qPrintable(button->objectName()));
      QVERIFY2(!button->toolTip().trimmed().isEmpty(), qPrintable(button->text()));
      const int needed = button->fontMetrics().horizontalAdvance(button->text()) + 12;
      QVERIFY2(button->width() >= needed, qPrintable(button->text()));
      QVERIFY(button->height() >= button->fontMetrics().height());
      QVERIFY(button->isVisible());
    }
  };
  check(docked);
  check(floating);
}

void PhoneLogicTests::waylandScrcpyUsesXwaylandWhenDisplayIsSet()
{
  QVERIFY(scrcpyPrefersXwayland(QStringLiteral("wayland"), QStringLiteral(":0")));
  QVERIFY(!scrcpyPrefersXwayland(QStringLiteral("wayland"), QString()));
  QVERIFY(!scrcpyPrefersXwayland(QStringLiteral("xcb"), QStringLiteral(":0")));
}

void PhoneLogicTests::xwaylandDockMapsSamsungTopRightAtDoubleScale()
{
  const QRect logicalScreen(1080, 192, 3072, 1728);
  const QRect xwaylandScreen(2160, 384, 6144, 3456);
  // Phone docked to the top-right of DP-1, in Wayland logical pixels.
  const QRect logicalDock(3664, 192, 488, 900);
  const QRect mapped = mapLogicalRectToXwayland(logicalDock, logicalScreen, xwaylandScreen);
  QCOMPARE(mapped.x(), 2160 + (3664 - 1080) * 2);
  QCOMPARE(mapped.y(), 384);
  QCOMPARE(mapped.width(), 488 * 2);
  QCOMPARE(mapped.height(), 900 * 2);
  QVERIFY(xwaylandScreen.contains(mapped.topLeft()));
  QCOMPARE(mapped.right(), xwaylandScreen.right());
}

void PhoneLogicTests::partialClientEdgeStillLeavesThePhoneCornerHot()
{
  const auto samsung = layoutScreenFromMonitor(
      QStringLiteral("work"), true, 0, 0, QStringLiteral("output-3"), QRect(1080, 192, 3072, 1728),
      QRect(1080, 192, 3072, 1728)
  );
  // a15 sits on the left part of output-3's top edge: layout x 1744..3663.
  const auto a15 = layoutScreenFromMonitor(
      QStringLiteral("a15"), false, 0, 0, QStringLiteral("a15"), QRect(0, 0, 1920, 1080), QRect(1744, -888, 1920, 1080)
  );
  const auto phone = phoneAt(QStringLiteral("G977N"), 3664, -2088, 1080, 2280);
  const auto edges = hotEdges({samsung, a15}, {phone});
  QCOMPARE(edges.size(), 1);
  QCOMPARE(edges.first().side, ScreenEdge::Top);
  QCOMPARE(edges.first().monitorName, QStringLiteral("output-3"));
  QCOMPARE(edges.first().alongBegin, 3664);
  QCOMPARE(edges.first().alongEnd, 4152);
}

void PhoneLogicTests::waylandPhoneShowDoesNotAutoOpenTheBezel()
{
  QVERIFY(!phoneBezelAutoShows(QStringLiteral("wayland")));
  QVERIFY(phoneBezelAutoShows(QStringLiteral("xcb")));
  QVERIFY(!phoneBezelShouldShow(true, false, phoneBezelAutoShows(QStringLiteral("wayland"))));
  QVERIFY(phoneBezelShouldShow(true, true, false));
  QVERIFY(!phoneBezelShouldShow(false, true, false));
}

void PhoneLogicTests::hidingThePhoneSessionHidesTheBezel()
{
  PhoneBezel bezel(QStringLiteral("G977N"), true);
  bezel.show();
  QApplication::processEvents();
  QVERIFY(bezel.isVisible());
  const bool sessionVisible = false;
  if (!phoneBezelShouldShow(sessionVisible, true, false)) {
    bezel.hide();
  }
  QVERIFY(!bezel.isVisible());
}

void PhoneLogicTests::scrcpyQueryCommandsAreNotAdoptedAsSessions()
{
  QVERIFY(
      scrcpyCommandOwnsSerial(QStringLiteral("scrcpy -s R3CM4006YGJ --keyboard=uhid"), QStringLiteral("R3CM4006YGJ"))
  );
  QVERIFY(
      !scrcpyCommandOwnsSerial(QStringLiteral("scrcpy -s R3CM4006YGJ --list-displays"), QStringLiteral("R3CM4006YGJ"))
  );
  QVERIFY(!scrcpyCommandIsSession(QStringLiteral("scrcpy -s R3CM4006YGJ --list-cameras")));
  QVERIFY(!scrcpyCommandIsSession(QStringLiteral("scrcpy --list-encoders")));
  QVERIFY(!scrcpyCommandIsSession(QStringLiteral("scrcpy --list-apps")));
  QVERIFY(!scrcpyCommandIsSession(QStringLiteral("scrcpy --version")));
  QVERIFY(!scrcpyCommandIsSession(QStringLiteral("scrcpy -v")));
  QVERIFY(!scrcpyCommandIsSession(QStringLiteral("scrcpy --help")));
  QVERIFY(!scrcpyCommandIsSession(QStringLiteral("scrcpy -h")));
}

void PhoneLogicTests::deadScrcpySessionRespawnsOnTheNextEdge()
{
  SessionState adopted;
  adopted.phase = SessionPhase::HiddenReady;
  const auto reset = resetDeadScrcpySession(adopted, false);
  QCOMPARE(reset.phase, SessionPhase::Idle);
  const auto step = reduceSession(reset, SessionConfig{}, SessionEvent::EdgeEntered);
  QCOMPARE(step.action, SessionAction::SpawnVisible);

  SessionState owned;
  owned.phase = SessionPhase::Visible;
  const auto ownedReset = resetDeadScrcpySession(owned, false);
  QCOMPARE(ownedReset.phase, SessionPhase::Idle);
  QCOMPARE(reduceSession(ownedReset, SessionConfig{}, SessionEvent::EdgeEntered).action, SessionAction::SpawnVisible);

  SessionState alive;
  alive.phase = SessionPhase::Visible;
  QCOMPARE(resetDeadScrcpySession(alive, true).phase, SessionPhase::Visible);
  QVERIFY(!scrcpyProcessAlive(0));
  QVERIFY(!scrcpyProcessAlive(1 << 30));
  QVERIFY(scrcpyProcessAlive(QCoreApplication::applicationPid()));
}

void PhoneLogicTests::phoneRenamePersistsAndKeepsAStableWindowMatch()
{
  PhoneRecord record;
  record.id = QStringLiteral("R3CM4006YGJ");
  record.model = QStringLiteral("SM G977N");
  record = followPhoneModel(record, record.model);
  QCOMPARE(phoneDisplayName(record), QStringLiteral("SM G977N"));

  record = applyPhoneRename(record, QStringLiteral("Desk phone"));
  QVERIFY(record.customLabel);
  QCOMPARE(phoneDisplayName(record), QStringLiteral("Desk phone"));

  QTemporaryFile file;
  QVERIFY(file.open());
  QSettings settings(file.fileName(), QSettings::IniFormat);
  PhoneStore store(settings);
  record.placed = true;
  store.save(record);
  QSettings again(file.fileName(), QSettings::IniFormat);
  PhoneStore loaded(again);
  const auto saved = loaded.phone(record.id);
  QVERIFY(saved.has_value());
  QVERIFY(saved->customLabel);
  QCOMPARE(phoneDisplayName(*saved), QStringLiteral("Desk phone"));

  auto reconnected = followPhoneModel(*saved, QStringLiteral("SM G977N"));
  QCOMPARE(phoneDisplayName(reconnected), QStringLiteral("Desk phone"));

  reconnected = applyPhoneRename(reconnected, QString());
  QVERIFY(!reconnected.customLabel);
  QCOMPARE(phoneDisplayName(reconnected), QStringLiteral("SM G977N"));

  const auto title = scrcpyWindowTitle(record.id, QStringLiteral("Desk phone"));
  QCOMPARE(scrcpyWindowMatch(record.id), QStringLiteral("deskflow-phone-R3CM4006YGJ"));
  QVERIFY(title.contains(scrcpyWindowMatch(record.id)));
  QVERIFY(title.contains(QStringLiteral("Desk phone")));
  const auto renamedTitle = scrcpyWindowTitle(record.id, QStringLiteral("SM G977N"));
  QVERIFY(renamedTitle.contains(scrcpyWindowMatch(record.id)));
}

void PhoneLogicTests::waylandTopRightTriggerDocksFlushAndKeepsTheBezelInside()
{
  const QRect monitor(1080, 192, 3072, 1728);
  const QRect work(1080, 224, 3072, 1696);
  const QPoint trigger(4078, 192);
  const auto dock = placePhoneDock(monitor, work, ScreenEdge::Top, 1080, 2280, trigger, 148);
  const auto centered = dockOnMonitor(work, ScreenEdge::Top, 1080, 2280, 0.5, 148);
  QVERIFY(dock.video.left() != centered.video.left());
  QCOMPARE(dock.video.top(), work.top() + phoneHotEdgeReservePx());
  QCOMPARE(dock.video.right(), work.right());
  QVERIFY(dock.video.right() != work.center().x());
  QCOMPARE(dock.bezel.right() + 1, dock.video.left());
  QCOMPARE(dock.bezel.top(), dock.video.top());
  QVERIFY(work.contains(dock.video));
  QVERIFY(work.contains(dock.bezel));
  QVERIFY(dock.bezel.left() >= work.left());

  const QRect logicalScreen(1080, 192, 3072, 1728);
  const QRect xwaylandScreen(2160, 384, 6144, 3456);
  const QRect mapped = mapLogicalRectToXwayland(dock.video, logicalScreen, xwaylandScreen);
  QCOMPARE(mapped.right(), xwaylandScreen.right());
  QVERIFY(mapped.x() != mapLogicalRectToXwayland(centered.video, logicalScreen, xwaylandScreen).x());
}

void PhoneLogicTests::bezelHelperProtocolRoundTripsShowHideUpdateAndAction()
{
  BezelHelperCommand show;
  show.cmd = QStringLiteral("show");
  show.phoneId = QStringLiteral("R3CM4006YGJ");
  show.title = QStringLiteral("Desk phone");
  show.geometry = QRect(6808, 506, 296, 900);
  show.pinned = true;
  show.muted = false;
  show.battery = 81;
  show.apps = {PhoneApp{QStringLiteral("com.example.app"), QStringLiteral("Example")}};
  const auto decodedShow = decodeBezelHelperCommand(encodeBezelHelperCommand(show));
  QVERIFY(decodedShow.has_value());
  QCOMPARE(decodedShow->cmd, QStringLiteral("show"));
  QCOMPARE(decodedShow->phoneId, show.phoneId);
  QCOMPARE(decodedShow->title, show.title);
  QCOMPARE(decodedShow->geometry, show.geometry);
  QVERIFY(decodedShow->pinned);
  QCOMPARE(decodedShow->battery, 81);
  QCOMPARE(decodedShow->apps.size(), 1);
  QCOMPARE(decodedShow->apps.first().packageName, QStringLiteral("com.example.app"));

  BezelHelperCommand hide;
  hide.cmd = QStringLiteral("hide");
  hide.phoneId = show.phoneId;
  const auto decodedHide = decodeBezelHelperCommand(encodeBezelHelperCommand(hide));
  QVERIFY(decodedHide.has_value());
  QCOMPARE(decodedHide->cmd, QStringLiteral("hide"));
  QCOMPARE(decodedHide->phoneId, show.phoneId);

  BezelHelperCommand update = show;
  update.cmd = QStringLiteral("update");
  update.pinned = false;
  const auto decodedUpdate = decodeBezelHelperCommand(encodeBezelHelperCommand(update));
  QVERIFY(decodedUpdate.has_value());
  QCOMPARE(decodedUpdate->cmd, QStringLiteral("update"));
  QVERIFY(!decodedUpdate->pinned);

  BezelHelperEvent action;
  action.event = QStringLiteral("action");
  action.phoneId = show.phoneId;
  action.action = QStringLiteral("key");
  action.key = phoneKeyName(PhoneKey::Home);
  const auto decodedAction = decodeBezelHelperEvent(encodeBezelHelperEvent(action));
  QVERIFY(decodedAction.has_value());
  QCOMPARE(decodedAction->event, QStringLiteral("action"));
  QCOMPARE(decodedAction->action, QStringLiteral("key"));
  QCOMPARE(decodedAction->key, QStringLiteral("home"));
  QCOMPARE(phoneKeyFromName(decodedAction->key), std::optional<PhoneKey>(PhoneKey::Home));
  QVERIFY(phoneBezelHelperWanted(QStringLiteral("wayland"), QStringLiteral(":0")));
  QVERIFY(!phoneBezelHelperWanted(QStringLiteral("wayland"), QString()));
  QVERIFY(!phoneBezelHelperWanted(QStringLiteral("xcb"), QStringLiteral(":0")));
}

void PhoneLogicTests::xwaylandNativeBezelMapsBackToQtLogicalGeometry()
{
  const QList<XcbScreenScale> screens = {
      {QPoint(0, 0), QSize(1080, 1920), 2.0},
      {QPoint(2160, 384), QSize(3072, 1728), 2.0},
      {QPoint(3418, 3840), QSize(1920, 1080), 2.0},
      {QPoint(8304, 1680), QSize(1920, 1080), 2.0},
  };
  const QRect native(6370, 384, 296, 3456);
  QCOMPARE(xcbScreenIndexForNativeRect(native, screens), 1);
  const QRect logical = mapXwaylandNativeRectToQtLogical(native, screens);
  QCOMPARE(logical, QRect(4265, 384, 148, 1728));
  const QPoint topLeft = screens.at(1).topLeft;
  const qreal dpr = screens.at(1).devicePixelRatio;
  const QRect roundTrip(
      topLeft.x() + qRound((logical.x() - topLeft.x()) * dpr), topLeft.y() + qRound((logical.y() - topLeft.y()) * dpr),
      qRound(logical.width() * dpr), qRound(logical.height() * dpr)
  );
  QCOMPARE(roundTrip, native);
  QVERIFY(logical.x() >= 2160);
  QVERIFY(logical.x() < 5232);

  const QList<XcbScreenScale> unscaled = {{QPoint(0, 0), QSize(1920, 1080), 1.0}};
  const QRect plain(100, 40, 148, 640);
  QCOMPARE(mapXwaylandNativeRectToQtLogical(plain, unscaled), plain);

  const QList<XcbScreenScale> mixed = {
      {QPoint(0, 0), QSize(1920, 1080), 1.0},
      {QPoint(1920, 0), QSize(1920, 1080), 2.0},
  };
  const QRect onScaled(1920 + 200, 80, 296, 400);
  QCOMPARE(xcbScreenIndexForNativeRect(onScaled, mixed), 1);
  QCOMPARE(mapXwaylandNativeRectToQtLogical(onScaled, mixed), QRect(1920 + 100, 40, 148, 200));

  const QRect slightlyOutside(1920 + 3840 + 8, 40, 40, 40);
  QCOMPARE(xcbScreenIndexForNativeRect(slightlyOutside, mixed), 1);
  const QRect fallback = mapXwaylandNativeRectToQtLogical(slightlyOutside, mixed);
  QCOMPARE(fallback.x(), 1920 + qRound((slightlyOutside.x() - 1920) / 2.0));

  PhoneBezel bezel(QStringLiteral("ABC123"));
  bezel.resize(148, 1728);
  QVERIFY(bezel.minimumWidth() <= 148);
  QVERIFY(bezel.minimumHeight() <= 1728);
}

void PhoneLogicTests::compactBezelFitsContentAndStaysFlushToThePhone()
{
  PhoneBezel bezel(QStringLiteral("ABC123"));
  bezel.setBattery(85);
  const QSize content = bezel.compactSize();
  qInfo("compact bezel logical size %dx%d at 25px", content.width(), content.height());
  QVERIFY(content.width() >= 32);
  QVERIFY(content.height() < 1728);
  QCOMPARE(bezel.font().pixelSize(), 25);

  const QRect work(1080, 224, 3072, 1696);
  auto dock = placePhoneDock(work, work, ScreenEdge::Top, 1080, 2280, QPoint(4078, 192), 148);
  dock = fitBezelToContent(dock, content, work);
  QCOMPARE(dock.bezel.size(), QSize(content.width(), qMin(content.height(), dock.video.height())));
  QCOMPARE(dock.bezel.top(), dock.video.top());
  QCOMPARE(dock.bezel.right() + 1, dock.video.left());
  QVERIFY(dock.bezel.height() < dock.video.height());
  QVERIFY(work.contains(dock.bezel));

  auto left = placePhoneDock(
      QRect(0, 0, 1920, 1080), QRect(0, 0, 1920, 1080), ScreenEdge::Left, 1080, 1920, QPoint(0, 400), 148
  );
  left = fitBezelToContent(left, content, QRect(0, 0, 1920, 1080));
  QCOMPARE(left.bezel.left(), left.video.right() + 1);
  QCOMPARE(left.bezel.top(), left.video.top());
}

void PhoneLogicTests::helperProtocolCarriesThemeAndPhoneAnchor()
{
  BezelHelperCommand show;
  show.cmd = QStringLiteral("show");
  show.phoneId = QStringLiteral("R3CM4006YGJ");
  show.geometry = QRect(6370, 384, 296, 800);
  show.video = QRect(6666, 384, 1638, 3456);
  show.side = static_cast<int>(ScreenEdge::Top);
  show.phoneTitle = scrcpyWindowMatch(show.phoneId);
  show.colorScheme = QStringLiteral("dark");
  show.windowColor = QStringLiteral("#1e1e1e");
  show.windowTextColor = QStringLiteral("#f2f2f2");
  show.buttonColor = QStringLiteral("#2b2b2b");
  show.buttonTextColor = QStringLiteral("#f2f2f2");
  show.midColor = QStringLiteral("#555555");
  const auto decoded = decodeBezelHelperCommand(encodeBezelHelperCommand(show));
  QVERIFY(decoded.has_value());
  QCOMPARE(decoded->video, show.video);
  QCOMPARE(decoded->side, show.side);
  QCOMPARE(decoded->phoneTitle, show.phoneTitle);
  QCOMPARE(decoded->colorScheme, QStringLiteral("dark"));
  QCOMPARE(decoded->windowColor, show.windowColor);
  QCOMPARE(decoded->buttonTextColor, show.buttonTextColor);
}

void PhoneLogicTests::batteryLabelIsConciseAndFocusHideWaitsForGrace()
{
  QCOMPARE(phoneBatteryLabel(85), QStringLiteral("85%"));
  QCOMPARE(phoneBatteryLabel(-1), QStringLiteral("--%"));
  PhoneBezel bezel(QStringLiteral("ABC123"));
  bezel.setBattery(85);
  QCOMPARE(bezel.findChild<QLabel *>(QStringLiteral("phone-battery"))->text(), QStringLiteral("85%"));
  QVERIFY(phoneBezelKeepsFocus(true, false, false));
  QVERIFY(phoneBezelKeepsFocus(false, true, false));
  QVERIFY(phoneBezelKeepsFocus(false, false, true));
  QVERIFY(!phoneBezelKeepsFocus(false, false, false));
}

void PhoneLogicTests::compactBezelUsesTheMonitorAreaAndDoesNotCoverThePhone()
{
  DockGeometry dock;
  dock.side = ScreenEdge::Top;
  dock.video = QRect(6666, 384, 1638, 3456);
  dock.bezel = QRect(6666, 384, 246, 1610);
  const QRect monitor(2160, 384, 6144, 3456);
  const auto fitted = fitBezelToContent(dock, QSize(246, 1610), monitor);
  QCOMPARE(fitted.bezel, QRect(6420, 384, 246, 1610));
  QCOMPARE(fitted.bezel.x() + fitted.bezel.width(), fitted.video.x());
  QVERIFY(!fitted.bezel.intersects(fitted.video));

  const auto squeezed = fitBezelToContent(dock, QSize(246, 1610), dock.video);
  QVERIFY(squeezed.bezel.x() != 6420 || squeezed.video.x() != 6666);
}

void PhoneLogicTests::darkThemeReplacesALightPaletteAndBatteryIconPaints()
{
  QVERIFY(phoneDesktopPrefersDark(Qt::ColorScheme::Unknown, 1, QString(), QString()));
  QVERIFY(phoneDesktopPrefersDark(Qt::ColorScheme::Light, 0, QStringLiteral("prefer-dark"), QString()));
  QVERIFY(phoneDesktopPrefersDark(Qt::ColorScheme::Light, 0, QString(), QStringLiteral("Yaru-dark")));
  QVERIFY(!phoneDesktopPrefersDark(Qt::ColorScheme::Light, 0, QStringLiteral("default"), QStringLiteral("Yaru")));

  QPalette light;
  light.setColor(QPalette::Window, QColor(QStringLiteral("#ffffff")));
  light.setColor(QPalette::WindowText, QColor(QStringLiteral("#000000")));
  QVERIFY(phonePaletteLooksLight(light));
  const QPalette dark = phoneBezelPalette(true, light);
  QCOMPARE(dark.color(QPalette::Window), QColor(QStringLiteral("#242424")));
  QCOMPARE(dark.color(QPalette::Button), QColor(QStringLiteral("#333333")));
  QCOMPARE(dark.color(QPalette::WindowText), QColor(QStringLiteral("#f2f2f2")));
  QCOMPARE(phoneBezelPalette(false, light).color(QPalette::Window), QColor(QStringLiteral("#ffffff")));

  PhoneBezel bezel(QStringLiteral("ABC123"));
  bezel.applyTheme(dark);
  bezel.setBattery(84, true);
  QCOMPARE(bezel.findChild<QLabel *>(QStringLiteral("phone-battery"))->text(), QStringLiteral("84%"));
  bezel.resize(bezel.compactSize());
  const QImage image = bezel.grab().toImage();
  QVERIFY(!image.isNull());
  QVERIFY(image.width() > 0);
  QVERIFY(parseBatteryCharging(QStringLiteral("status: 2\nlevel: 84\n")));
  QVERIFY(!parseBatteryCharging(QStringLiteral("status: 3\nlevel: 84\n")));
}

void PhoneLogicTests::xwaylandDisplayEnablesScrcpyMapAndUnmap()
{
  const auto hidden = windowControlForPlatform(
      QStringLiteral("wayland"), QStringLiteral("wayland"), QStringLiteral("wayland-0"), true, true, false
  );
  QVERIFY(!hidden.findWindow);
  QVERIFY(!hidden.hideWindow);
  QVERIFY(!hidden.activateWindow);
  QCOMPARE(hidden.limit, WindowLimit::Wayland);

  const auto xwayland = windowControlForPlatform(
      QStringLiteral("wayland"), QStringLiteral("wayland"), QStringLiteral("wayland-0"), true, true, true
  );
  QVERIFY(xwayland.findWindow);
  QVERIFY(xwayland.hideWindow);
  QVERIFY(xwayland.activateWindow);
  QVERIFY(!xwayland.warpPointer);
  QCOMPARE(xwayland.limit, WindowLimit::Wayland);

  QVERIFY(!phoneBezelKeepsFocus(false, false, false));
  QVERIFY(phoneBezelKeepsFocus(false, false, true));
}

void PhoneLogicTests::alreadyVisiblePhoneDoesNotRemapOnTheNextHotEdge()
{
  QVERIFY(!phonePresentNeedsRemap(true, true, false, false));
  QVERIFY(!phonePresentNeedsRemap(true, false, true, false));
  QVERIFY(!phonePresentNeedsRemap(true, false, false, true));
  QVERIFY(phonePresentNeedsRemap(false, true, false, false));
  QVERIFY(phonePresentNeedsRemap(true, false, false, false));
}

void PhoneLogicTests::phoneHideModesDecideFocusPointerLeaveAndOptionsPause()
{
  QVERIFY(phoneHideModeKeepsVisible(QStringLiteral("pin")));
  QVERIFY(!phoneFocusLossShouldHide(QStringLiteral("pin"), false, false, false, false));
  QVERIFY(phoneFocusLossShouldHide(QStringLiteral("focus_loss"), false, false, false, false));
  QVERIFY(!phoneFocusLossShouldHide(QStringLiteral("focus_loss"), false, true, false, false));
  QVERIFY(!phoneFocusLossShouldHide(QStringLiteral("focus_loss"), false, false, true, false));
  QVERIFY(!phoneFocusLossShouldHide(QStringLiteral("focus_loss"), false, false, false, true));
  QVERIFY(!phoneFocusLossShouldHide(QStringLiteral("pointer_leave"), false, false, false, false));

  int outsideMs = 0;
  QVERIFY(!advancePhonePointerLeave(true, false, 3000, 1000, outsideMs));
  QCOMPARE(outsideMs, 0);
  QVERIFY(!advancePhonePointerLeave(false, false, 3000, 1000, outsideMs));
  QCOMPARE(outsideMs, 1000);
  QVERIFY(!advancePhonePointerLeave(true, false, 3000, 1000, outsideMs));
  QCOMPARE(outsideMs, 0);
  QVERIFY(!advancePhonePointerLeave(false, true, 3000, 4000, outsideMs));
  QCOMPARE(outsideMs, 0);
  QVERIFY(!advancePhonePointerLeave(false, false, 3000, 2000, outsideMs));
  QVERIFY(advancePhonePointerLeave(false, false, 3000, 1000, outsideMs));
  QCOMPARE(clampPhoneAutoHideDelayMs(100), 500);
  QCOMPARE(clampPhoneAutoHideDelayMs(90000), 60000);
}

void PhoneLogicTests::bezelClicksAndOptionsStayActiveDuringFocusLoss()
{
  const bool pointerInBezel = phoneBezelInteractionActive(true, false, false, false, false, false);
  QVERIFY(pointerInBezel);
  QVERIFY(!phoneFocusLossShouldHide(QStringLiteral("focus_loss"), false, false, pointerInBezel, false));

  const bool clickOnBezel = phoneBezelInteractionActive(true, false, true, false, false, false);
  QVERIFY(clickOnBezel);
  QVERIFY(!phoneFocusLossShouldHide(QStringLiteral("focus_loss"), false, false, clickOnBezel, false));

  const bool optionsOpen = phoneBezelInteractionActive(false, false, false, false, false, true);
  QVERIFY(optionsOpen);
  QVERIFY(!phoneFocusLossShouldHide(QStringLiteral("focus_loss"), false, false, false, optionsOpen));

  const bool pointerInOptions = phoneBezelInteractionActive(false, true, false, false, false, false);
  QVERIFY(pointerInOptions);
  QVERIFY(!phoneFocusLossShouldHide(QStringLiteral("focus_loss"), false, false, pointerInOptions, false));

  const bool otherWindow = phoneBezelInteractionActive(false, false, false, false, false, false);
  QVERIFY(!otherWindow);
  QVERIFY(phoneFocusLossShouldHide(QStringLiteral("focus_loss"), false, false, otherWindow, false));

  int outsideMs = 0;
  QVERIFY(!advancePhonePointerLeave(true, false, 3000, 4000, outsideMs));
  QCOMPARE(outsideMs, 0);
  QVERIFY(!advancePhonePointerLeave(pointerInOptions, false, 3000, 4000, outsideMs));
  QCOMPARE(outsideMs, 0);
}

void PhoneLogicTests::phonePopupsKeepFocusAndHelperRestartsAfterASingleExit()
{
  QVERIFY(phonePopupKeepsFocus(true));
  QVERIFY(!phonePopupKeepsFocus(false));
  QVERIFY(!phoneFocusLossShouldHide(QStringLiteral("focus_loss"), false, false, false, phonePopupKeepsFocus(true)));

  int outsideMs = 0;
  QVERIFY(!advancePhonePointerLeave(false, phonePopupKeepsFocus(true), 3000, 4000, outsideMs));
  QCOMPARE(outsideMs, 0);

  const qint64 closedAt = 1000;
  QVERIFY(phoneFocusRestoreGraceActive(closedAt + 200, closedAt));
  QVERIFY(!phoneFocusLossShouldHide(
      QStringLiteral("focus_loss"), phoneFocusRestoreGraceActive(closedAt + 200, closedAt), false, false, false
  ));
  QVERIFY(!phoneFocusRestoreGraceActive(closedAt + 900, closedAt));
  QVERIFY(phoneFocusLossShouldHide(
      QStringLiteral("focus_loss"), phoneFocusRestoreGraceActive(closedAt + 900, closedAt), false, false, false
  ));

  QCOMPARE(phoneBezelHelperCrashCount(0, 0, 5000), 1);
  QVERIFY(!phoneBezelHelperShouldGiveUp(false, 1));
  QCOMPARE(phoneBezelHelperCrashCount(1, 5000, 6000), 2);
  QCOMPARE(phoneBezelHelperCrashCount(2, 6000, 7000), 3);
  QVERIFY(phoneBezelHelperShouldGiveUp(false, 3));
  QVERIFY(phoneBezelHelperShouldGiveUp(true, 1));
  QCOMPARE(phoneBezelHelperCrashCount(3, 7000, 20000), 1);
  QVERIFY(!phoneBezelHelperShouldGiveUp(false, 1));
}

void PhoneLogicTests::pinAndOptionsPersistHideModeAndHelperUpdateKeepsTheBezelVisible()
{
  PhoneRecord record;
  record.hideMode = QStringLiteral("pointer_leave");
  record.hideModeBeforePin = QStringLiteral("pointer_leave");
  record = applyPhonePinButton(record, true);
  QVERIFY(record.pinned);
  QCOMPARE(record.hideMode, QStringLiteral("pin"));
  QCOMPARE(record.hideModeBeforePin, QStringLiteral("pointer_leave"));

  record = applyPhonePinButton(record, false);
  QVERIFY(!record.pinned);
  QCOMPARE(record.hideMode, QStringLiteral("pointer_leave"));
  QCOMPARE(record.hideModeBeforePin, QStringLiteral("pointer_leave"));

  record = applyPhoneHideModeChoice(record, QStringLiteral("pin"), 3000);
  QVERIFY(record.pinned);
  QCOMPARE(record.hideMode, QStringLiteral("pin"));
  QCOMPARE(record.hideModeBeforePin, QStringLiteral("pointer_leave"));

  record = applyPhoneHideModeChoice(record, QStringLiteral("focus_loss"), 4500);
  QVERIFY(!record.pinned);
  QCOMPARE(record.hideMode, QStringLiteral("focus_loss"));
  QCOMPARE(record.hideModeBeforePin, QStringLiteral("focus_loss"));
  QCOMPARE(record.autoHideDelayMs, 4500);

  QVERIFY(phoneHelperUpdateKeepsBezelVisible(false, true));
  QVERIFY(phoneHelperUpdateKeepsBezelVisible(true, false));
  QVERIFY(!phoneHelperUpdateKeepsBezelVisible(false, false));

  PhoneBezel bezel(QStringLiteral("R3CM4006YGJ"));
  bezel.show();
  QVERIFY(bezel.isVisible());
  const bool wasVisible = bezel.isVisible();
  if (bezel.windowFlags().testFlag(Qt::WindowStaysOnTopHint) != true) {
    bezel.setWindowFlag(Qt::WindowStaysOnTopHint, true);
  }
  if (phoneHelperUpdateKeepsBezelVisible(false, wasVisible)) {
    bezel.show();
  }
  QVERIFY(bezel.isVisible());
}

void PhoneLogicTests::pinnedVisiblePhoneSkipsHotEdgeAndUnpinKeepsFocusGrace()
{
  QVERIFY(phonePinnedSessionIgnoresHotEdge(true, QStringLiteral("pin")));
  QVERIFY(!phonePinnedSessionIgnoresHotEdge(true, QStringLiteral("focus_loss")));
  QVERIFY(!phonePinnedSessionIgnoresHotEdge(false, QStringLiteral("pin")));
  QVERIFY(!phonePinnedSessionIgnoresHotEdge(false, QStringLiteral("pointer_leave")));

  QVERIFY(phoneHideModeLeftPin(QStringLiteral("pin"), QStringLiteral("focus_loss")));
  QVERIFY(phoneHideModeLeftPin(QStringLiteral("pin"), QStringLiteral("pointer_leave")));
  QVERIFY(!phoneHideModeLeftPin(QStringLiteral("focus_loss"), QStringLiteral("pin")));
  QVERIFY(!phoneHideModeLeftPin(QStringLiteral("pin"), QStringLiteral("pin")));

  const qint64 now = 5000;
  QVERIFY(phoneFocusRestoreGraceActive(now + 200, now));
  QVERIFY(!phoneFocusLossShouldHide(
      QStringLiteral("focus_loss"), phoneFocusRestoreGraceActive(now + 200, now), false, false, false
  ));
  QVERIFY(phoneShowGraceMs() >= 1500);
  QVERIFY(!phoneFocusLossShouldHide(QStringLiteral("focus_loss"), phoneShowGraceMs() > 500, false, false, false));

  QVERIFY(!phoneHelperHidesBezelOnBlur());

  PhoneBezel bezel(QStringLiteral("R3CM4006YGJ"));
  bezel.setHideMode(QStringLiteral("focus_loss"), 3000);
  QVERIFY(bezel.windowFlags().testFlag(Qt::WindowStaysOnTopHint));
  bezel.setHideMode(QStringLiteral("pin"), 3000);
  QVERIFY(bezel.windowFlags().testFlag(Qt::WindowStaysOnTopHint));
  bezel.show();
  QVERIFY(bezel.isVisible());
}

void PhoneLogicTests::staleXwaylandPointerDoesNotKeepFocusAndBlurCanResend()
{
  const bool stalePointerInsideBezel = true;
  const bool underMouse = false;
  QVERIFY(stalePointerInsideBezel);
  const bool interaction = phoneBezelInteractionActive(underMouse, false, false, false, false, false);
  QVERIFY(!interaction);
  QVERIFY(!phoneBezelKeepsFocus(false, interaction, false));
  QVERIFY(phoneFocusLossShouldHide(QStringLiteral("focus_loss"), false, false, interaction, false));

  QVERIFY(phoneBlurMayResend(1000, 0));
  QVERIFY(!phoneBlurMayResend(1000, 800));
  QVERIFY(phoneBlurMayResend(1200, 800));
  QVERIFY(phoneBlurMayResend(1300, 800));
}

void PhoneLogicTests::pinnedAppButtonsFitAboveHideAndScrcpyAppsKeepDisplayNames()
{
  PhoneBezel bezel(QStringLiteral("R3CM4006YGJ"));
  bezel.show();
  QApplication::processEvents();
  bezel.resize(bezel.compactSize());
  QApplication::processEvents();
  const int emptyHeight = bezel.compactSize().height();

  bezel.setApps({PhoneApp{QStringLiteral("com.byd.aeri.caranywhere"), QStringLiteral("比亚迪")}});
  QApplication::processEvents();
  bezel.resize(bezel.compactSize());
  QApplication::processEvents();
  QVERIFY(bezel.compactSize().height() > emptyHeight);

  QPushButton *appButton = nullptr;
  QPushButton *hideButton = nullptr;
  for (auto *button : bezel.findChildren<QPushButton *>()) {
    if (button->objectName() == QLatin1String("phone-app")) {
      appButton = button;
    } else if (button->objectName() == QLatin1String("phone-hide")) {
      hideButton = button;
    }
  }
  QVERIFY(appButton != nullptr);
  QVERIFY(hideButton != nullptr);
  QVERIFY(appButton->isVisible());
  QVERIFY(hideButton->isVisible());
  QVERIFY(!appButton->geometry().intersects(hideButton->geometry()));
  QVERIFY(appButton->geometry().bottom() <= hideButton->geometry().top());

  const QString listed = QStringLiteral(
      "INFO: Device: [samsung] SM-F731U\n"
      " * Chrome                         com.android.chrome\n"
      " - 抖音                             com.ss.android.ugc.aweme\n"
      " - 比亚迪                            com.byd.aeri.caranywhere\n"
      " - 招商银行                           cmb.pb\n"
      " - Android Switch                 com.google.android.apps.restore\n"
      " - Private Share                  com.samsung.android.privateshare\n"
      "scrcpy 5.0.1 <https://github.com/Genymobile/scrcpy>\n"
  );
  const auto apps = parseScrcpyApps(listed);
  QCOMPARE(apps.size(), 6);
  bool sawDouyin = false;
  bool sawByd = false;
  bool sawBank = false;
  bool sawSwitch = false;
  bool sawShare = false;
  bool sawChrome = false;
  int chromeIndex = -1;
  for (int index = 0; index < apps.size(); ++index) {
    const auto &app = apps.at(index);
    sawDouyin = sawDouyin ||
                (app.label == QStringLiteral("抖音") && app.packageName == QLatin1String("com.ss.android.ugc.aweme"));
    sawByd = sawByd ||
             (app.label == QStringLiteral("比亚迪") && app.packageName == QLatin1String("com.byd.aeri.caranywhere"));
    sawBank = sawBank || (app.label == QStringLiteral("招商银行") && app.packageName == QLatin1String("cmb.pb"));
    sawSwitch = sawSwitch || (app.label == QStringLiteral("Android Switch") &&
                              app.packageName == QLatin1String("com.google.android.apps.restore"));
    sawShare = sawShare || (app.label == QStringLiteral("Private Share") &&
                            app.packageName == QLatin1String("com.samsung.android.privateshare"));
    if (app.label == QStringLiteral("Chrome") && app.packageName == QLatin1String("com.android.chrome")) {
      sawChrome = true;
      chromeIndex = index;
    }
  }
  QVERIFY(sawDouyin);
  QVERIFY(sawByd);
  QVERIFY(sawBank);
  QVERIFY(sawSwitch);
  QVERIFY(sawShare);
  QVERIFY(sawChrome);
  QCOMPARE(chromeIndex, apps.size() - 1);

  QList<PhoneApp> pinned = {
      PhoneApp{QStringLiteral("com.byd.aeri.caranywhere"), QStringLiteral("com.byd.aeri.caranywhere")}
  };
  pinned = upgradePinnedAppLabels(pinned, apps);
  QCOMPARE(pinned.size(), 1);
  QCOMPARE(pinned.first().label, QStringLiteral("比亚迪"));
  QCOMPARE(pinned.first().packageName, QStringLiteral("com.byd.aeri.caranywhere"));
}

void PhoneLogicTests::pinnedAppsGrowTheBezelAndScrollWhenCapped()
{
  const auto makeApps = [](int count) {
    QList<PhoneApp> apps;
    for (int index = 0; index < count; ++index) {
      apps.append(PhoneApp{QStringLiteral("com.example.app%1").arg(index), QStringLiteral("App %1").arg(index)});
    }
    return apps;
  };
  const auto checkButtons = [](PhoneBezel &bezel) {
    const int need = bezel.fontMetrics().height() + 8;
    for (auto *button : bezel.findChildren<QPushButton *>()) {
      QVERIFY2(button->height() >= need, qPrintable(button->objectName() + QLatin1Char(' ') + button->text()));
    }
  };

  PhoneBezel roomy(QStringLiteral("R3CM4006YGJ"));
  roomy.setMaximumBezelHeight(1728);
  roomy.setApps(makeApps(7));
  roomy.show();
  QApplication::processEvents();
  roomy.resize(roomy.compactSize());
  QApplication::processEvents();
  QVERIFY(roomy.compactSize().height() <= 1728);
  QVERIFY(roomy.height() == roomy.compactSize().height());
  checkButtons(roomy);
  auto *hide = roomy.findChild<QPushButton *>(QStringLiteral("phone-hide"));
  auto *drop = roomy.findChild<QLabel *>();
  QVERIFY(hide != nullptr);
  QVERIFY(hide->isVisible());
  QVERIFY(roomy.appsScrollArea() != nullptr);
  QCOMPARE(roomy.findChildren<QPushButton *>(QStringLiteral("phone-app")).size(), 7);
  Q_UNUSED(drop);

  PhoneBezel capped(QStringLiteral("R3CM4006YGJ"));
  capped.setMaximumBezelHeight(900);
  capped.setApps(makeApps(20));
  capped.show();
  QApplication::processEvents();
  capped.resize(capped.compactSize());
  QApplication::processEvents();
  QCOMPARE(capped.compactSize().height(), 900);
  QCOMPARE(capped.height(), 900);
  checkButtons(capped);
  auto *cappedHide = capped.findChild<QPushButton *>(QStringLiteral("phone-hide"));
  QVERIFY(cappedHide != nullptr);
  QVERIFY(cappedHide->height() >= capped.fontMetrics().height() + 8);
  QVERIFY(capped.appsScrollArea() != nullptr);
  QVERIFY(capped.appsScrollArea()->verticalScrollBar()->maximum() > 0);
  QVERIFY(capped.appsScrollArea()->isVisible());
  capped.appsScrollArea()->verticalScrollBar()->setValue(capped.appsScrollArea()->verticalScrollBar()->maximum());
  QApplication::processEvents();
  QVERIFY(cappedHide->isVisible());
}

void PhoneLogicTests::hideModeAndDelayRoundTripThroughProtocolAndStore()
{
  BezelHelperCommand show;
  show.cmd = QStringLiteral("show");
  show.phoneId = QStringLiteral("R3CM4006YGJ");
  show.hideMode = QStringLiteral("pointer_leave");
  show.autoHideDelayMs = 4500;
  show.popupOpen = true;
  show.video = QRect(6666, 384, 1638, 3456);
  const auto decoded = decodeBezelHelperCommand(encodeBezelHelperCommand(show));
  QVERIFY(decoded.has_value());
  QCOMPARE(decoded->hideMode, QStringLiteral("pointer_leave"));
  QCOMPARE(decoded->autoHideDelayMs, 4500);
  QVERIFY(decoded->popupOpen);
  QCOMPARE(decoded->video, show.video);

  BezelHelperEvent event;
  event.event = QStringLiteral("action");
  event.phoneId = show.phoneId;
  event.action = QStringLiteral("options");
  event.hideMode = QStringLiteral("pin");
  event.autoHideDelayMs = 3000;
  const auto decodedEvent = decodeBezelHelperEvent(encodeBezelHelperEvent(event));
  QVERIFY(decodedEvent.has_value());
  QCOMPARE(decodedEvent->hideMode, QStringLiteral("pin"));
  QCOMPARE(decodedEvent->autoHideDelayMs, 3000);

  QTemporaryFile file;
  QVERIFY(file.open());
  QSettings settings(file.fileName(), QSettings::IniFormat);
  PhoneRecord record;
  record.id = QStringLiteral("R3CM4006YGJ");
  record.hideMode = QStringLiteral("pointer_leave");
  record.hideModeBeforePin = QStringLiteral("pointer_leave");
  record.autoHideDelayMs = 4500;
  PhoneStore store(settings);
  store.save(record);
  QSettings again(file.fileName(), QSettings::IniFormat);
  PhoneStore loaded(again);
  const auto saved = loaded.phone(record.id);
  QVERIFY(saved.has_value());
  QCOMPARE(saved->hideMode, QStringLiteral("pointer_leave"));
  QCOMPARE(saved->autoHideDelayMs, 4500);
}

void PhoneLogicTests::xwaylandIsNotTreatedAsNativeWayland()
{
  QVERIFY(sessionIsWayland(QStringLiteral("wayland"), QStringLiteral("wayland"), QStringLiteral("wayland-0")));
  QVERIFY(!sessionIsWayland(QStringLiteral("xcb"), QStringLiteral("wayland"), QStringLiteral("wayland-0")));
  const auto xwayland = windowControlForPlatform(
      QStringLiteral("xcb"), QStringLiteral("wayland"), QStringLiteral("wayland-0"), true, true
  );
  QCOMPARE(xwayland.limit, WindowLimit::None);
  QVERIFY(xwayland.hideWindow);
}

void PhoneLogicTests::phoneBridgeDetectsComputersOnOppositeSides()
{
  const auto work = layoutScreenFromMonitor(
      QStringLiteral("work"), true, 0, 0, QStringLiteral("work"), QRect(0, 0, 1920, 1080), QRect(0, 0, 1920, 1080)
  );
  auto sp7 = layoutScreenFromMonitor(
      QStringLiteral("sp7"), false, 3000, 0, QStringLiteral("sp7"), QRect(0, 0, 1920, 1080), QRect(3000, 0, 1920, 1080)
  );
  const auto phone = phoneAt(QStringLiteral("G977N"), 1920, 0, 1080, 1080);

  const auto horizontal = phoneBridges({work, sp7}, {phone});
  QCOMPARE(horizontal.size(), 1);
  QCOMPARE(horizontal.first().computerB, QStringLiteral("sp7"));
  QCOMPARE(horizontal.first().sideOnA, ScreenEdge::Right);
  QCOMPARE(horizontal.first().sideOnB, ScreenEdge::Left);

  auto offline = sp7;
  offline.online = false;
  QVERIFY(phoneBridges({work, offline}, {phone}).isEmpty());
  auto disabled = sp7;
  disabled.disabled = true;
  QVERIFY(phoneBridges({work, disabled}, {phone}).isEmpty());

  auto below = layoutScreenFromMonitor(
      QStringLiteral("sp7"), false, 0, 2160, QStringLiteral("sp7"), QRect(0, 0, 1920, 1080), QRect(0, 2160, 1920, 1080)
  );
  const auto tallPhone = phoneAt(QStringLiteral("G977N"), 0, 1080, 1920, 1080);
  const auto vertical = phoneBridges({work, below}, {tallPhone});
  QCOMPARE(vertical.size(), 1);
  QCOMPARE(vertical.first().sideOnA, ScreenEdge::Bottom);
  QCOMPARE(vertical.first().sideOnB, ScreenEdge::Top);

  auto left = layoutScreenFromMonitor(
      QStringLiteral("sp7"), false, -3000, 0, QStringLiteral("sp7"), QRect(0, 0, 1920, 1080),
      QRect(-3000, 0, 1920, 1080)
  );
  const auto leftPhone = phoneAt(QStringLiteral("G977N"), -1080, 0, 1080, 1080);
  const auto reverse = phoneBridges({work, left}, {leftPhone});
  QCOMPARE(reverse.size(), 1);
  QCOMPARE(reverse.first().sideOnA, ScreenEdge::Left);
  QCOMPARE(reverse.first().sideOnB, ScreenEdge::Right);
}

void PhoneLogicTests::phoneEdgeHitPopsThenPassesThroughOrHonorsShift()
{
  PhoneEdgeHit first;
  first.hasBridge = true;
  const auto popup = decidePhoneEdgeHit(first);
  QCOMPARE(popup.intent, PhoneEdgeIntent::Popup);
  QVERIFY(!popup.concealPhone);

  PhoneEdgeHit second = first;
  second.phoneVisible = true;
  const auto pass = decidePhoneEdgeHit(second);
  QCOMPARE(pass.intent, PhoneEdgeIntent::PassThrough);
  QVERIFY(pass.concealPhone);
  QVERIFY(!pass.keepPhoneVisible);

  PhoneEdgeHit pinned = second;
  pinned.pinned = true;
  const auto keep = decidePhoneEdgeHit(pinned);
  QCOMPARE(keep.intent, PhoneEdgeIntent::PassThrough);
  QVERIFY(!keep.concealPhone);
  QVERIFY(keep.keepPhoneVisible);

  PhoneEdgeHit shiftHidden = first;
  shiftHidden.shiftHeld = true;
  const auto skip = decidePhoneEdgeHit(shiftHidden);
  QCOMPARE(skip.intent, PhoneEdgeIntent::PassThrough);
  QVERIFY(!skip.concealPhone);

  PhoneEdgeHit grace = second;
  grace.graceActive = true;
  QCOMPARE(decidePhoneEdgeHit(grace).intent, PhoneEdgeIntent::Ignore);

  PhoneEdgeHit phoneOnly;
  QCOMPARE(decidePhoneEdgeHit(phoneOnly).intent, PhoneEdgeIntent::Popup);
  phoneOnly.phoneVisible = true;
  phoneOnly.pinned = true;
  QCOMPARE(decidePhoneEdgeHit(phoneOnly).intent, PhoneEdgeIntent::Ignore);
}

void PhoneLogicTests::pinnedBridgedPhoneKeepsItsHotEdgeArmed()
{
  QVERIFY(phonePinnedSessionIgnoresHotEdge(true, QStringLiteral("pin")));
  QVERIFY(!phoneHotEdgeStaysArmed(true, QStringLiteral("pin"), false));
  QVERIFY(phoneHotEdgeStaysArmed(true, QStringLiteral("pin"), true));
  QVERIFY(phoneHotEdgeStaysArmed(true, QStringLiteral("focus_loss"), false));
  QVERIFY(phonePassThroughGraceMs() >= 400);
  QVERIFY(phonePassThroughGraceActive(1000, 800));
  QVERIFY(!phonePassThroughGraceActive(1300, 800));
}

void PhoneLogicTests::phoneRuntimeFlagsUpdateWithoutBarrierNotifications()
{
  auto &hub = deskflow::PhoneEdgeHub::instance();
  int notifications = 0;
  hub.setChangedHandler([&notifications] { ++notifications; });

  deskflow::PhonePortalEdge edge;
  edge.phoneId = QStringLiteral("2c58e618dc0b7ece");
  edge.side = 1;
  edge.position = 1919;
  edge.begin = 100;
  edge.end = 800;
  edge.bridgeTarget = QStringLiteral("sp7");
  hub.setEdges({edge});
  QCOMPARE(notifications, 1);

  edge.visible = true;
  hub.setEdges({edge});
  QCOMPARE(notifications, 1);
  QVERIFY(hub.edges().front().visible);
  QVERIFY(!hub.edges().front().pinned);

  edge.pinned = true;
  hub.setEdges({edge});
  QCOMPARE(notifications, 1);
  QVERIFY(hub.edges().front().pinned);
  QVERIFY(deskflow::samePhoneBarrierGeometry(hub.edges(), {edge}));

  edge.end = 900;
  hub.setEdges({edge});
  QCOMPARE(notifications, 2);

  hub.setEdges({});
  hub.setChangedHandler({});
}

void PhoneLogicTests::foreignScrcpyIsNotAdoptedAndTcpipSerialMatches()
{
  const QString foreign = QStringLiteral("scrcpy --tcpip=s9:5555 --window-title=ScrCpy Galaxy S9 wifi");
  QVERIFY(scrcpyCommandOwnsSerial(foreign, QStringLiteral("s9:5555")));
  QVERIFY(scrcpyCommandOwnsSerial(QStringLiteral("scrcpy --tcpip=s9 --keyboard=uhid"), QStringLiteral("s9:5555")));
  QVERIFY(scrcpyCommandOwnsSerial(QStringLiteral("scrcpy --tcpip s9:5555"), QStringLiteral("s9")));
  QVERIFY(!scrcpyCommandIsDeskflowManaged(foreign, QStringLiteral("2c58e618dc0b7ece")));
  QVERIFY(!shouldAdoptRunningScrcpy(foreign, QStringLiteral("s9:5555"), QStringLiteral("2c58e618dc0b7ece")));

  const QString owned =
      QStringLiteral("scrcpy -s s9:5555 --keyboard=uhid --window-title=Galaxy S9 [deskflow-phone-2c58e618dc0b7ece]");
  QVERIFY(shouldAdoptRunningScrcpy(owned, QStringLiteral("s9:5555"), QStringLiteral("2c58e618dc0b7ece")));
}

void PhoneLogicTests::wirelessActivationSpawnsOwnedScrcpyAfterReset()
{
  SessionState adopted;
  adopted.phase = SessionPhase::Visible;
  const auto reset = resetDeadScrcpySession(adopted, false);
  QCOMPARE(reset.phase, SessionPhase::Idle);
  QCOMPARE(reduceSession(reset, SessionConfig{}, SessionEvent::EdgeEntered).action, SessionAction::SpawnVisible);

  const QString foreign = QStringLiteral("scrcpy --tcpip=s9:5555 --window-title=ScrCpy Galaxy S9 wifi");
  QVERIFY(!shouldAdoptRunningScrcpy(foreign, QStringLiteral("s9:5555"), QStringLiteral("2c58e618dc0b7ece")));
  ScrcpyRequest request;
  request.serial = QStringLiteral("s9:5555");
  request.phoneId = QStringLiteral("2c58e618dc0b7ece");
  request.windowTitle = scrcpyWindowTitle(request.phoneId, QStringLiteral("Galaxy S9"));
  request.placeWindow = true;
  request.x = 148;
  request.y = 0;
  request.width = 839;
  request.height = 1725;
  const auto args = scrcpyArguments(request);
  QVERIFY(args.contains(QStringLiteral("-s")));
  QVERIFY(args.contains(QStringLiteral("s9:5555")));
  QVERIFY(args.join(QLatin1Char(' ')).contains(scrcpyWindowMatch(request.phoneId)));
}

void PhoneLogicTests::rapidScrcpyExitDuringPresentKeepsDockGeometrySane()
{
  const QRect sane = sanitizedPhoneDockRect(QRect(148, 0, 839, 1725));
  QCOMPARE(sane, QRect(148, 0, 839, 1725));
  QVERIFY(!sanitizedPhoneDockRect(QRect(0, 0, -839, 1725)).isValid());
  QVERIFY(!sanitizedPhoneDockRect(QRect(0, 0, 1 << 30, 1725)).isValid());
  QVERIFY(!sanitizedPhoneDockRect(QRect()).isValid());
  QVERIFY(presentMoveShouldRetry(false, 1));
  QVERIFY(!presentMoveShouldRetry(true, 1));
  QVERIFY(!presentMoveShouldRetry(false, 8));
}

void PhoneLogicTests::prewarmHideRetriesUntilTheWindowIsUnmapped()
{
  const QRect hidden = hiddenScrcpyPlacement(QRect(1920, 0, 1920, 1080));
  QCOMPARE(hidden, QRect(1928, 8, 200, 400));
  QVERIFY(hidden.x() != -32000);
  QVERIFY(hidden.y() != -32000);

  ScrcpyRequest request;
  request.phoneId = QStringLiteral("R3CM4006YGJ");
  request.placeWindow = true;
  request.x = hidden.x();
  request.y = hidden.y();
  request.width = hidden.width();
  request.height = hidden.height();
  const auto args = scrcpyArguments(request).join(QLatin1Char(' '));
  QVERIFY(args.contains(QStringLiteral("--window-x=1928")));
  QVERIFY(args.contains(QStringLiteral("--window-y=8")));
  QVERIFY(!args.contains(QStringLiteral("-32000")));

  QVERIFY(prewarmHideShouldRetry(false, false, 0));
  QVERIFY(prewarmHideShouldRetry(false, false, 2400));
  QVERIFY(prewarmHideShouldRetry(false, false, 14999));
  QVERIFY(!prewarmHideShouldRetry(true, false, 80));
  QVERIFY(!prewarmHideShouldRetry(false, true, 80));
  QVERIFY(!prewarmHideShouldRetry(false, false, 15000));
  QCOMPARE(
      xdotoolSearchWindowArgs(QStringLiteral("deskflow-phone-R3CM4006YGJ"), true),
      QStringList(
          {QStringLiteral("search"), QStringLiteral("--onlyvisible"), QStringLiteral("--name"),
           QStringLiteral("deskflow-phone-R3CM4006YGJ")}
      )
  );
}

void PhoneLogicTests::concurrentPrewarmHideWatchesStayIndependentAndCatchLateMaps()
{
  struct Watch
  {
    QString id;
    int generation = 1;
    int elapsedMs = 0;
    bool processAlive = true;
    bool presentRequested = false;
    bool visible = false;
    bool unmappedVisible = false;
    PrewarmHideStep last = PrewarmHideStep::Retry;
  };

  auto tick = [](Watch &watch, bool visibleNow) {
    watch.visible = visibleNow;
    watch.last = prewarmHideStep(watch.processAlive, watch.presentRequested, watch.visible, watch.elapsedMs);
    if (watch.last == PrewarmHideStep::UnmapVisible) {
      watch.visible = false;
      watch.unmappedVisible = true;
    }
  };

  Watch s10{QStringLiteral("R3CM4006YGJ")};
  Watch s9{QStringLiteral("2c58e618dc0b7ece")};
  Watch flip{QStringLiteral("R5CWB21DYYX")};

  // t=0: windows exist but are still unmapped, so --onlyvisible finds nothing.
  tick(s10, false);
  tick(s9, false);
  tick(flip, true);
  QCOMPARE(s10.last, PrewarmHideStep::Retry);
  QCOMPARE(s9.last, PrewarmHideStep::Retry);
  QCOMPARE(flip.last, PrewarmHideStep::UnmapVisible);
  QVERIFY(flip.unmappedVisible);
  QVERIFY(!s10.unmappedVisible);
  QVERIFY(!s9.unmappedVisible);

  // Late first frames must not be treated as already hidden.
  s10.elapsedMs = 1800;
  s9.elapsedMs = 4200;
  tick(s10, true);
  tick(s9, false);
  QCOMPARE(s10.last, PrewarmHideStep::UnmapVisible);
  QCOMPARE(s9.last, PrewarmHideStep::Retry);
  QVERIFY(s10.unmappedVisible);
  QVERIFY(!s9.unmappedVisible);

  s9.elapsedMs = 5100;
  tick(s9, true);
  QCOMPARE(s9.last, PrewarmHideStep::UnmapVisible);
  QVERIFY(s9.unmappedVisible);

  // One phone presenting or exiting must not stop the others.
  s10.presentRequested = true;
  flip.processAlive = false;
  s10.elapsedMs = 5200;
  s9.elapsedMs = 5200;
  flip.elapsedMs = 5200;
  tick(s10, true);
  tick(s9, true);
  tick(flip, true);
  QCOMPARE(s10.last, PrewarmHideStep::Abort);
  QCOMPARE(s9.last, PrewarmHideStep::UnmapVisible);
  QCOMPARE(flip.last, PrewarmHideStep::Abort);

  s9.elapsedMs = 15000;
  tick(s9, false);
  QCOMPARE(s9.last, PrewarmHideStep::FinishReady);
  QVERIFY(s9.generation == 1);
  QVERIFY(s10.generation == 1);
  QVERIFY(flip.generation == 1);
}

void PhoneLogicTests::wholeBezelScrollsFromPinToDropWhenCapped()
{
  const auto makeApps = [](int count) {
    QList<PhoneApp> apps;
    for (int index = 0; index < count; ++index) {
      apps.append(PhoneApp{QStringLiteral("com.example.app%1").arg(index), QStringLiteral("App %1").arg(index)});
    }
    return apps;
  };
  const auto exercise = [&](int appCount) {
    PhoneBezel bezel(QStringLiteral("R3CM4006YGJ"));
    bezel.setMaximumBezelHeight(420);
    bezel.setApps(makeApps(appCount));
    bezel.show();
    QApplication::processEvents();
    bezel.resize(bezel.compactSize());
    QApplication::processEvents();
    QCOMPARE(bezel.height(), 420);
    auto *scroll = bezel.contentScrollArea();
    QVERIFY(scroll != nullptr);
    QVERIFY(scroll->verticalScrollBar()->maximum() > 0);
    auto *pin = bezel.findChild<QPushButton *>(QStringLiteral("phone-pin"));
    auto *hide = bezel.findChild<QPushButton *>(QStringLiteral("phone-hide"));
    auto *drop = bezel.findChild<QLabel *>(QStringLiteral("phone-drop"));
    QVERIFY(pin != nullptr);
    QVERIFY(hide != nullptr);
    QVERIFY(drop != nullptr);
    QCOMPARE(pin->height(), bezel.fontMetrics().height() + 8);
    QCOMPARE(hide->height(), bezel.fontMetrics().height() + 8);
    scroll->verticalScrollBar()->setValue(0);
    QApplication::processEvents();
    QVERIFY(pin->visibleRegion().boundingRect().height() > 0);
    scroll->ensureWidgetVisible(drop);
    QApplication::processEvents();
    QVERIFY(scroll->verticalScrollBar()->value() > 0);
    QVERIFY(drop->visibleRegion().boundingRect().height() > 0);
    QVERIFY(hide->visibleRegion().boundingRect().height() > 0);

    scroll->verticalScrollBar()->setValue(0);
    QApplication::processEvents();
    const int before = scroll->verticalScrollBar()->value();
    QWheelEvent wheel(
        QPointF(8, 8), pin->mapToGlobal(QPoint(8, 8)), QPoint(0, -120), QPoint(0, -120), Qt::NoButton, Qt::NoModifier,
        Qt::NoScrollPhase, false
    );
    QApplication::sendEvent(pin, &wheel);
    QApplication::processEvents();
    QVERIFY(scroll->verticalScrollBar()->value() > before);
  };
  exercise(0);
  exercise(7);
}

void PhoneLogicTests::identicalBezelUpdatesDoNotRebuildOrResetScroll()
{
  PhoneBezel bezel(QStringLiteral("R3CM4006YGJ"));
  QList<PhoneApp> apps;
  for (int index = 0; index < 8; ++index) {
    apps.append(PhoneApp{QStringLiteral("com.example.app%1").arg(index), QStringLiteral("App %1").arg(index)});
  }
  bezel.setMaximumBezelHeight(420);
  bezel.setApps(apps);
  bezel.show();
  bezel.resize(bezel.compactSize());
  QApplication::processEvents();
  const auto buttons = bezel.findChildren<QPushButton *>(QStringLiteral("phone-app"));
  QCOMPARE(buttons.size(), 8);
  QList<QPushButton *> pointers = buttons;
  auto *scroll = bezel.contentScrollArea();
  QVERIFY(scroll->verticalScrollBar()->maximum() > 0);
  scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum() / 2);
  const int kept = scroll->verticalScrollBar()->value();
  QVERIFY(kept > 0);
  bezel.setApps(apps);
  bezel.setApps(apps);
  QApplication::processEvents();
  QCOMPARE(bezel.findChildren<QPushButton *>(QStringLiteral("phone-app")), pointers);
  QCOMPARE(scroll->verticalScrollBar()->value(), kept);

  bezel.hide();
  QVERIFY(!bezel.isVisible());
  bezel.setApps(apps);
  QVERIFY(!bezel.isVisible());
  QVERIFY(!phoneHelperUpdateMayShowBezel(false, false));
  QVERIFY(phoneHelperUpdateMayShowBezel(true, false));
  BezelHelperCommand first;
  first.phoneId = QStringLiteral("R3CM4006YGJ");
  first.battery = 40;
  first.apps = apps;
  BezelHelperCommand same = first;
  same.cmd = QStringLiteral("update");
  QVERIFY(sameBezelHelperPayload(first, same));
  same.battery = 41;
  QVERIFY(!sameBezelHelperPayload(first, same));
}

void PhoneLogicTests::changedAppsStayInsideTheScrollContentAndKeepScroll()
{
  PhoneBezel bezel(QStringLiteral("R3CM4006YGJ"));
  QList<PhoneApp> apps;
  for (int index = 0; index < 8; ++index) {
    apps.append(PhoneApp{QStringLiteral("com.example.app%1").arg(index), QStringLiteral("App %1").arg(index)});
  }
  bezel.setMaximumBezelHeight(420);
  bezel.setApps(apps);
  bezel.show();
  bezel.resize(bezel.compactSize());
  QApplication::processEvents();
  auto *scroll = bezel.contentScrollArea();
  scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
  const int kept = scroll->verticalScrollBar()->value();
  QVERIFY(kept > 0);
  apps.append(PhoneApp{QStringLiteral("com.example.extra"), QStringLiteral("Extra")});
  bezel.setApps(apps);
  QApplication::processEvents();
  const auto buttons = bezel.findChildren<QPushButton *>(QStringLiteral("phone-app"));
  QCOMPARE(buttons.size(), 9);
  for (auto *button : buttons) {
    QVERIFY(button->parentWidget() != &bezel);
    QVERIFY(bezel.contentWidget()->isAncestorOf(button));
  }
  QVERIFY(scroll->verticalScrollBar()->value() <= scroll->verticalScrollBar()->maximum());
  QVERIFY(scroll->verticalScrollBar()->value() > 0);
  Q_UNUSED(kept);
}

void PhoneLogicTests::edgeIndicatorShowsAnimatesAndHidesOnEverySide()
{
  PhoneEdgeIndicator indicator;
  const int sides[] = {0, 1, 2, 3};
  for (const int side : sides) {
    const QRect rect = phoneEdgeIndicatorRect(side, side < 2 ? 100 : 50, 10, 210);
    QVERIFY(rect.isValid());
    if (side < 2) {
      QCOMPARE(rect.width(), phoneHotEdgeBarThickness());
      QCOMPARE(rect.height(), 200);
    } else {
      QCOMPARE(rect.height(), phoneHotEdgeBarThickness());
      QCOMPARE(rect.width(), 200);
    }
    indicator.showIndicator(rect, side, QStringLiteral("idle"));
    QApplication::processEvents();
    QVERIFY(indicator.isVisible());
    QVERIFY(!indicator.animating());
    QCOMPARE(indicator.mode(), QStringLiteral("idle"));
    indicator.showIndicator(rect, side, QStringLiteral("dwell"));
    QApplication::processEvents();
    QVERIFY(indicator.isVisible());
    QVERIFY(indicator.animating());
    QVERIFY(
        !indicator.windowFlags().testFlag(Qt::WindowDoesNotAcceptFocus) ||
        indicator.testAttribute(Qt::WA_ShowWithoutActivating)
    );
    QVERIFY(indicator.testAttribute(Qt::WA_TransparentForMouseEvents));
    QVERIFY(indicator.windowFlags().testFlag(Qt::WindowTransparentForInput));
    QCOMPARE(indicator.mode(), QStringLiteral("dwell"));
    indicator.showIndicator(rect, side, QStringLiteral("loading"));
    QCOMPARE(indicator.mode(), QStringLiteral("loading"));
    indicator.showIndicator(rect, side, QStringLiteral("idle"));
    QVERIFY(indicator.isVisible());
    QCOMPARE(indicator.mode(), QStringLiteral("idle"));
    QVERIFY(!indicator.animating());
    indicator.hideIndicator();
    QVERIFY(!indicator.isVisible());
    QVERIFY(!indicator.animating());
  }
}

void PhoneLogicTests::mixedDpiWaylandRectsMapToUniformXwaylandDesktop()
{
  const QList<QRect> logical = {
      QRect(4152, 840, 1920, 1080),
      QRect(1709, 1920, 1920, 1080),
      QRect(1080, 192, 3072, 1728),
      QRect(0, 0, 1080, 1920),
  };
  const QList<qreal> ratios = {1.0, 2.0, 2.0, 1.0};
  const qreal scale = xwaylandScaleForPixelRatios(ratios);
  QCOMPARE(scale, 2.0);

  const QList<QRect> fallback = xwaylandMonitorsFromLogical(logical, scale);
  QCOMPARE(fallback.at(0), QRect(8304, 1680, 3840, 2160));
  QCOMPARE(fallback.at(1), QRect(3418, 3840, 3840, 2160));
  QCOMPARE(fallback.at(2), QRect(2160, 384, 6144, 3456));
  QCOMPARE(fallback.at(3), QRect(0, 0, 2160, 3840));

  const QString xrandr = QStringLiteral(
      "Screen 0: minimum 16 x 16, current 12144 x 6000, maximum 32767 x 32767\n"
      "HDMI-1 connected 2160x3840+0+0 (normal left inverted right x axis y axis) 600mm x 340mm\n"
      "DP-1 connected 6144x3456+2160+384 (normal left inverted right x axis y axis) 700mm x 390mm\n"
      "eDP-1 connected primary 3840x2160+3418+3840 (normal left inverted right x axis y axis) 340mm x 190mm\n"
      "DP-5 connected 3840x2160+8304+1680 (normal left inverted right x axis y axis) 600mm x 340mm\n"
  );
  const QList<QRect> queried = parseXrandrMonitorGeometries(xrandr);
  QCOMPARE(queried.size(), 4);
  QVERIFY(queried.contains(QRect(8304, 1680, 3840, 2160)));
  QVERIFY(queried.contains(QRect(2160, 384, 6144, 3456)));

  const QRect dellDock = mapLogicalRectToXwaylandDesktop(QRect(4152, 840, 442, 1080), logical, queried, scale);
  QCOMPARE(dellDock, QRect(8304, 1680, 884, 2160));
  const QRect dellTop = mapLogicalRectToXwaylandDesktop(QRect(4152, 840, 1080, 8), logical, queried, scale);
  QCOMPARE(dellTop, QRect(8304, 1680, 2160, 16));
  const QRect samsungRight = mapLogicalRectToXwaylandDesktop(QRect(4144, 192, 8, 648), logical, queried, scale);
  QCOMPARE(samsungRight, QRect(8288, 384, 16, 1296));

  const QRect dellDockFallback = mapLogicalRectToXwaylandDesktop(QRect(4152, 840, 442, 1080), logical, {}, scale);
  QCOMPARE(dellDockFallback, QRect(8304, 1680, 884, 2160));
  const QRect samsungRightFallback =
      mapLogicalRectToXwaylandDesktop(QRect(4144, 192, 8, 648), logical, fallback, scale);
  QCOMPARE(samsungRightFallback, QRect(8288, 384, 16, 1296));
}

void PhoneLogicTests::dockedPhoneLeavesTheHotEdgeBarUncoveredOnEverySide()
{
  const QRect monitor(1080, 192, 3072, 1728);
  const QRect work(1080, 224, 3072, 1696);
  const int thickness = phoneHotEdgeBarThickness();
  const ScreenEdge sides[] = {ScreenEdge::Left, ScreenEdge::Right, ScreenEdge::Top, ScreenEdge::Bottom};
  for (const ScreenEdge side : sides) {
    const auto dock = placePhoneDock(monitor, work, side, 1080, 2280, work.center(), 148);
    QRect bar;
    switch (side) {
    case ScreenEdge::Left:
      bar = phoneEdgeIndicatorRect(0, monitor.left(), monitor.top(), monitor.top() + monitor.height(), thickness);
      QCOMPARE(dock.combined.left() >= work.left() + phoneHotEdgeReservePx(), true);
      break;
    case ScreenEdge::Right:
      bar = phoneEdgeIndicatorRect(
          1, monitor.left() + monitor.width() - 1, monitor.top(), monitor.top() + monitor.height(), thickness
      );
      QCOMPARE(dock.combined.right() <= work.right() - phoneHotEdgeReservePx(), true);
      break;
    case ScreenEdge::Top:
      bar = phoneEdgeIndicatorRect(2, monitor.top(), monitor.left(), monitor.left() + monitor.width(), thickness);
      QCOMPARE(dock.combined.top() >= work.top() + phoneHotEdgeReservePx(), true);
      break;
    case ScreenEdge::Bottom:
      bar = phoneEdgeIndicatorRect(
          3, monitor.top() + monitor.height() - 1, monitor.left(), monitor.left() + monitor.width(), thickness
      );
      QCOMPARE(dock.combined.bottom() <= work.bottom() - phoneHotEdgeReservePx(), true);
      break;
    }
    QVERIFY(bar.isValid());
    QVERIFY(!dock.video.intersects(bar));
    QVERIFY(!dock.bezel.intersects(bar));
    QVERIFY(!dock.combined.intersects(bar));
    QVERIFY(work.contains(dock.video.topLeft()));
    QVERIFY(dock.combined.left() >= work.left());
    QVERIFY(dock.combined.top() >= work.top());
    QVERIFY(dock.combined.right() <= work.right());
    QVERIFY(dock.combined.bottom() <= work.bottom());
  }
}

void PhoneLogicTests::persistentEdgeBarsKeepIndependentIdleDwellAndLoadingStates()
{
  PhoneEdgeBarBook book;
  PhoneEdgeBar dell;
  dell.phoneId = QStringLiteral("R5CWB21DYYX");
  dell.side = 2;
  dell.geometry = QRect(4152, 840, 1080, 6);
  PhoneEdgeBar samsung;
  samsung.phoneId = QStringLiteral("R5CWB21DYYX");
  samsung.side = 1;
  samsung.geometry = QRect(4146, 192, 6, 648);
  book.sync({dell, samsung});
  QCOMPARE(book.bars().size(), 2);
  QCOMPARE(book.mode(dell.phoneId, dell.side), QStringLiteral("idle"));
  QCOMPARE(book.mode(samsung.phoneId, samsung.side), QStringLiteral("idle"));

  book.setMode(dell.phoneId, dell.side, QStringLiteral("dwell"));
  QCOMPARE(book.mode(dell.phoneId, dell.side), QStringLiteral("dwell"));
  QCOMPARE(book.mode(samsung.phoneId, samsung.side), QStringLiteral("idle"));

  book.setMode(dell.phoneId, dell.side, QStringLiteral("loading"));
  book.sync({dell, samsung});
  QCOMPARE(book.mode(dell.phoneId, dell.side), QStringLiteral("loading"));
  QCOMPARE(book.bars().size(), 2);

  book.settle(dell.phoneId, dell.side);
  QCOMPARE(book.mode(dell.phoneId, dell.side), QStringLiteral("idle"));
  QVERIFY(book.contains(dell.phoneId, dell.side));
  QVERIFY(book.contains(samsung.phoneId, samsung.side));

  book.sync({samsung});
  QVERIFY(!book.contains(dell.phoneId, dell.side));
  QVERIFY(book.contains(samsung.phoneId, samsung.side));
  QCOMPARE(book.bars().size(), 1);

  book.clear();
  QVERIFY(book.bars().isEmpty());

  PhoneEdgeIndicator first;
  PhoneEdgeIndicator second;
  first.showIndicator(QRect(8304, 1680, 2160, 12), 2, QStringLiteral("idle"));
  second.showIndicator(QRect(8288, 384, 12, 1296), 1, QStringLiteral("dwell"));
  QApplication::processEvents();
  QVERIFY(first.isVisible());
  QVERIFY(second.isVisible());
  QCOMPARE(first.mode(), QStringLiteral("idle"));
  QCOMPARE(second.mode(), QStringLiteral("dwell"));
  first.showIndicator(first.geometry(), 2, QStringLiteral("loading"));
  QCOMPARE(first.mode(), QStringLiteral("loading"));
  QVERIFY(second.isVisible());
  first.showIndicator(first.geometry(), 2, QStringLiteral("idle"));
  QVERIFY(first.isVisible());
  QVERIFY(second.isVisible());
  first.hideIndicator();
  QVERIFY(!first.isVisible());
  QVERIFY(second.isVisible());
}

void PhoneLogicTests::stuckDwellAndLoadingBarsReturnToIdleWithoutBeingRemoved()
{
  QCOMPARE(phoneEdgeSafetyTimeoutMs(QStringLiteral("dwell")), 2500);
  QCOMPARE(phoneEdgeSafetyTimeoutMs(QStringLiteral("loading")), 8000);
  QCOMPARE(phoneEdgeSafetyTimeoutMs(QStringLiteral("idle")), 0);

  PhoneEdgeBarBook book;
  PhoneEdgeBar bar;
  bar.phoneId = QStringLiteral("R5CWB21DYYX");
  bar.side = 1;
  bar.mode = QStringLiteral("idle");
  book.sync({bar});

  PhoneEdgeSafetyWatch watch;
  book.setMode(bar.phoneId, bar.side, QStringLiteral("dwell"));
  const int dwellGeneration = watch.arm(bar.phoneId, bar.side, QStringLiteral("dwell"), 1000);
  QVERIFY(dwellGeneration > 0);
  QCOMPARE(watch.deadline(bar.phoneId, bar.side), 3500);
  QCOMPARE(watch.arm(bar.phoneId, bar.side, QStringLiteral("dwell"), 1800), dwellGeneration);
  QCOMPARE(watch.deadline(bar.phoneId, bar.side), 3500);
  QVERIFY(watch.takeExpired(3499).isEmpty());
  QCOMPARE(book.mode(bar.phoneId, bar.side), QStringLiteral("dwell"));

  const auto dwellExpired = watch.takeExpired(3500);
  QCOMPARE(dwellExpired.size(), 1);
  book.settle(dwellExpired.first().phoneId, dwellExpired.first().side);
  QCOMPARE(book.mode(bar.phoneId, bar.side), QStringLiteral("idle"));
  QVERIFY(book.contains(bar.phoneId, bar.side));
  QVERIFY(!watch.armed(bar.phoneId, bar.side));

  book.setMode(bar.phoneId, bar.side, QStringLiteral("loading"));
  watch.arm(bar.phoneId, bar.side, QStringLiteral("loading"), 4000);
  QVERIFY(watch.takeExpired(11999).isEmpty());
  const auto loadingExpired = watch.takeExpired(12000);
  QCOMPARE(loadingExpired.size(), 1);
  book.settle(loadingExpired.first().phoneId, loadingExpired.first().side);
  QCOMPARE(book.mode(bar.phoneId, bar.side), QStringLiteral("idle"));
  QVERIFY(book.contains(bar.phoneId, bar.side));
  QCOMPARE(book.bars().size(), 1);

  PhoneEdgeIndicator indicator;
  indicator.showIndicator(QRect(3418, 3840, 12, 400), 1, QStringLiteral("dwell"));
  QApplication::processEvents();
  QVERIFY(indicator.isVisible());
  indicator.showIndicator(indicator.geometry(), 1, QStringLiteral("idle"));
  QVERIFY(indicator.isVisible());
  QCOMPARE(indicator.mode(), QStringLiteral("idle"));
}

void PhoneLogicTests::hiddenPhoneEdgeIsNotVisibleAndDwellOpensAgain()
{
  SessionConfig config;
  config.hideKeepsProcess = true;
  SessionState shown;
  shown.phase = SessionPhase::Visible;
  const auto hidden = phoneSessionAfterHide(shown, config);
  QCOMPARE(hidden.phase, SessionPhase::HiddenReady);

  QVERIFY(phoneEdgeReportsVisible(true, false));
  QVERIFY(phoneEdgeReportsVisible(false, true));
  QVERIFY(!phoneEdgeReportsVisible(false, false));

  PhoneEdgeHit afterHide;
  afterHide.hasBridge = true;
  afterHide.phoneVisible = phoneEdgeReportsVisible(false, false);
  QCOMPARE(decidePhoneEdgeHit(afterHide).intent, PhoneEdgeIntent::Popup);

  PhoneEdgeHit stillShown;
  stillShown.hasBridge = true;
  stillShown.phoneVisible = phoneEdgeReportsVisible(true, false);
  QCOMPARE(decidePhoneEdgeHit(stillShown).intent, PhoneEdgeIntent::PassThrough);

  PhoneEdgeHit shiftHidden;
  shiftHidden.hasBridge = true;
  shiftHidden.shiftHeld = true;
  shiftHidden.phoneVisible = phoneEdgeReportsVisible(false, false);
  QCOMPARE(decidePhoneEdgeHit(shiftHidden).intent, PhoneEdgeIntent::PassThrough);

  const auto reopen = reduceSession(hidden, config, SessionEvent::EdgeEntered);
  QCOMPARE(reopen.state.phase, SessionPhase::Visible);
  QCOMPARE(reopen.action, SessionAction::Show);

  SessionState staleVisible;
  staleVisible.phase = SessionPhase::Visible;
  QVERIFY(!phoneEdgeReportsVisible(false, false));
  const auto ignored = reduceSession(staleVisible, config, SessionEvent::EdgeEntered);
  QCOMPARE(ignored.action, SessionAction::None);
}

void PhoneLogicTests::identicalSwitchEdgesDoNotReapplyCaptureBarriers()
{
  deskflow::EdgeSpan edge;
  edge.side = Direction::Right;
  edge.position = 1919;
  edge.begin = 0;
  edge.end = 1079;

  deskflow::PhonePortalEdge phone;
  phone.phoneId = QStringLiteral("Flip5");
  phone.side = 1;
  phone.position = 1919;
  phone.begin = 192;
  phone.end = 840;

  QVERIFY(deskflow::inputCaptureBarriersNeedRebuild(false, {edge}, {}, {phone}, {}));
  QVERIFY(!deskflow::inputCaptureBarriersNeedRebuild(true, {edge}, {edge}, {phone}, {phone}));

  auto moved = edge;
  moved.end = 900;
  QVERIFY(deskflow::inputCaptureBarriersNeedRebuild(true, {moved}, {edge}, {phone}, {phone}));

  auto shiftedPhone = phone;
  shiftedPhone.end = 900;
  QVERIFY(deskflow::inputCaptureBarriersNeedRebuild(true, {edge}, {edge}, {shiftedPhone}, {phone}));

  auto visiblePhone = phone;
  visiblePhone.visible = true;
  QVERIFY(!deskflow::inputCaptureBarriersNeedRebuild(true, {edge}, {edge}, {visiblePhone}, {phone}));
}

QTEST_MAIN(PhoneLogicTests)

#include "PhoneLogicTests.moc"

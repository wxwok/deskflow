/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/PhoneEdgeDwell.h"

#include <QTest>

using deskflow::PhoneEdgeDwellAction;
using deskflow::PhoneEdgeDwellDecision;
using deskflow::PhoneEdgeDwellSession;

namespace {

void assertTerminalSnapshot(const PhoneEdgeDwellSession &session, const PhoneEdgeDwellDecision &decision, int side)
{
  QVERIFY(!session.pending());
  QCOMPARE(decision.phoneId, std::string("phone-s10"));
  QCOMPARE(decision.side, side);
  QCOMPARE(session.lastDecision().phoneId, std::string("phone-s10"));
  QCOMPARE(session.lastDecision().side, side);
  QCOMPARE(session.lastDecision().action, decision.action);
}

} // namespace

class PhoneEdgeDwellTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void fastSwipePassesThrough();
  void mediumPushPassesThrough();
  void stationaryDwellOpensPhone();
  void gentleNudgeOpensPhone();
  void retreatTangentialAndClickCancel();
  void shiftPassesThroughImmediately();
  void staleDeactivationDoesNotCancelNewerPending();
  void terminalActionsKeepPhoneIdAndSideAfterClear();
};

void PhoneEdgeDwellTests::fastSwipePassesThrough()
{
  PhoneEdgeDwellSession session;
  session.begin(7, "phone", 1, 100, 800, 1919, 400, 1000);
  QCOMPARE(session.onMotion(80, 2, 1080).action, PhoneEdgeDwellAction::PassThrough);
  QVERIFY(!session.pending());
}

void PhoneEdgeDwellTests::mediumPushPassesThrough()
{
  PhoneEdgeDwellSession session;
  session.begin(8, "phone", 1, 100, 800, 1919, 400, 0);
  QCOMPARE(session.onMotion(40, 0, 80).action, PhoneEdgeDwellAction::None);
  QCOMPARE(session.onMotion(90, 0, 220).action, PhoneEdgeDwellAction::PassThrough);
}

void PhoneEdgeDwellTests::stationaryDwellOpensPhone()
{
  PhoneEdgeDwellSession session;
  session.begin(9, "phone", 0, 0, 500, 0, 200, 0);
  QCOMPARE(session.onTick(120).action, PhoneEdgeDwellAction::ShowDwell);
  QVERIFY(session.pending());
  QCOMPARE(session.onTick(450).action, PhoneEdgeDwellAction::OpenPhone);
  QVERIFY(!session.pending());
}

void PhoneEdgeDwellTests::gentleNudgeOpensPhone()
{
  PhoneEdgeDwellSession session;
  session.begin(10, "phone", 2, 0, 400, 100, 0, 0);
  QCOMPARE(session.onMotion(1, -8, 40).action, PhoneEdgeDwellAction::None);
  QCOMPARE(session.onTick(120).action, PhoneEdgeDwellAction::ShowDwell);
  QCOMPARE(session.onTick(450).action, PhoneEdgeDwellAction::OpenPhone);
}

void PhoneEdgeDwellTests::retreatTangentialAndClickCancel()
{
  PhoneEdgeDwellSession retreat;
  retreat.begin(11, "phone", 1, 100, 800, 1919, 400, 0);
  QCOMPARE(retreat.onMotion(-12, 0, 30).action, PhoneEdgeDwellAction::Cancel);

  PhoneEdgeDwellSession slide;
  slide.begin(12, "phone", 1, 100, 200, 1919, 150, 0);
  QCOMPARE(slide.onMotion(0, 70, 30).action, PhoneEdgeDwellAction::Cancel);

  PhoneEdgeDwellSession click;
  click.begin(13, "phone", 3, 0, 400, 100, 1079, 0);
  QCOMPARE(click.onCancelInput().action, PhoneEdgeDwellAction::Cancel);
}

void PhoneEdgeDwellTests::shiftPassesThroughImmediately()
{
  PhoneEdgeDwellSession session;
  session.begin(14, "phone", 1, 100, 800, 1919, 400, 0);
  QCOMPARE(session.onShift().action, PhoneEdgeDwellAction::PassThrough);
}

void PhoneEdgeDwellTests::staleDeactivationDoesNotCancelNewerPending()
{
  PhoneEdgeDwellSession session;
  session.begin(20, "phone", 1, 100, 800, 1919, 400, 0);
  QCOMPARE(session.onDeactivated(19).action, PhoneEdgeDwellAction::None);
  QVERIFY(session.pending());
  QCOMPARE(session.activationId(), 20u);
  QCOMPARE(session.onDeactivated(20).action, PhoneEdgeDwellAction::Cancel);
}

void PhoneEdgeDwellTests::terminalActionsKeepPhoneIdAndSideAfterClear()
{
  PhoneEdgeDwellSession open;
  open.begin(21, "phone-s10", 0, 1920, 3000, 1709, 2400, 0);
  QCOMPARE(open.onTick(120).action, PhoneEdgeDwellAction::ShowDwell);
  QCOMPARE(open.onTick(120).phoneId, std::string("phone-s10"));
  const auto opened = open.onTick(450);
  QCOMPARE(opened.action, PhoneEdgeDwellAction::OpenPhone);
  assertTerminalSnapshot(open, opened, 0);
  QCOMPARE(opened.x, 1709);
  QCOMPARE(opened.y, 2400);
  QCOMPARE(opened.alongBegin, 1920);
  QCOMPARE(opened.alongEnd, 3000);
  QCOMPARE(opened.activationId, 21u);

  PhoneEdgeDwellSession swipe;
  swipe.begin(22, "phone-s10", 1, 1920, 3000, 3628, 2400, 1000);
  const auto passed = swipe.onMotion(80, 2, 1080);
  QCOMPARE(passed.action, PhoneEdgeDwellAction::PassThrough);
  assertTerminalSnapshot(swipe, passed, 1);

  PhoneEdgeDwellSession shift;
  shift.begin(23, "phone-s10", 1, 1920, 3000, 3628, 2400, 0);
  const auto shifted = shift.onShift();
  QCOMPARE(shifted.action, PhoneEdgeDwellAction::PassThrough);
  assertTerminalSnapshot(shift, shifted, 1);

  PhoneEdgeDwellSession retreat;
  retreat.begin(24, "phone-s10", 0, 1920, 3000, 1709, 2400, 0);
  const auto cancelled = retreat.onMotion(12, 0, 30);
  QCOMPARE(cancelled.action, PhoneEdgeDwellAction::Cancel);
  assertTerminalSnapshot(retreat, cancelled, 0);

  PhoneEdgeDwellSession click;
  click.begin(25, "phone-s10", 0, 1920, 3000, 1709, 2400, 0);
  const auto clicked = click.onCancelInput();
  QCOMPARE(clicked.action, PhoneEdgeDwellAction::Cancel);
  assertTerminalSnapshot(click, clicked, 0);

  PhoneEdgeDwellSession escape;
  escape.begin(26, "phone-s10", 1, 1920, 3000, 3628, 2400, 0);
  const auto escaped = escape.onDeactivated(26);
  QCOMPARE(escaped.action, PhoneEdgeDwellAction::Cancel);
  assertTerminalSnapshot(escape, escaped, 1);
}

QTEST_MAIN(PhoneEdgeDwellTests)
#include "PhoneEdgeDwellTests.moc"

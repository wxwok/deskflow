/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/PhoneEdgeDwell.h"

#include <QTest>

using deskflow::PhoneEdgeDwellAction;
using deskflow::PhoneEdgeDwellSession;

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
};

void PhoneEdgeDwellTests::fastSwipePassesThrough()
{
  PhoneEdgeDwellSession session;
  session.begin(7, "phone", 1, 100, 800, 1919, 400, 1000);
  QCOMPARE(session.onMotion(80, 2, 1080), PhoneEdgeDwellAction::PassThrough);
  QVERIFY(!session.pending());
}

void PhoneEdgeDwellTests::mediumPushPassesThrough()
{
  PhoneEdgeDwellSession session;
  session.begin(8, "phone", 1, 100, 800, 1919, 400, 0);
  QCOMPARE(session.onMotion(40, 0, 80), PhoneEdgeDwellAction::None);
  QCOMPARE(session.onMotion(90, 0, 220), PhoneEdgeDwellAction::PassThrough);
}

void PhoneEdgeDwellTests::stationaryDwellOpensPhone()
{
  PhoneEdgeDwellSession session;
  session.begin(9, "phone", 0, 0, 500, 0, 200, 0);
  QCOMPARE(session.onTick(120), PhoneEdgeDwellAction::ShowDwell);
  QVERIFY(session.pending());
  QCOMPARE(session.onTick(450), PhoneEdgeDwellAction::OpenPhone);
  QVERIFY(!session.pending());
}

void PhoneEdgeDwellTests::gentleNudgeOpensPhone()
{
  PhoneEdgeDwellSession session;
  session.begin(10, "phone", 2, 0, 400, 100, 0, 0);
  QCOMPARE(session.onMotion(1, -8, 40), PhoneEdgeDwellAction::None);
  QCOMPARE(session.onTick(120), PhoneEdgeDwellAction::ShowDwell);
  QCOMPARE(session.onTick(450), PhoneEdgeDwellAction::OpenPhone);
}

void PhoneEdgeDwellTests::retreatTangentialAndClickCancel()
{
  PhoneEdgeDwellSession retreat;
  retreat.begin(11, "phone", 1, 100, 800, 1919, 400, 0);
  QCOMPARE(retreat.onMotion(-12, 0, 30), PhoneEdgeDwellAction::Cancel);

  PhoneEdgeDwellSession slide;
  slide.begin(12, "phone", 1, 100, 200, 1919, 150, 0);
  QCOMPARE(slide.onMotion(0, 70, 30), PhoneEdgeDwellAction::Cancel);

  PhoneEdgeDwellSession click;
  click.begin(13, "phone", 3, 0, 400, 100, 1079, 0);
  QCOMPARE(click.onCancelInput(), PhoneEdgeDwellAction::Cancel);
}

void PhoneEdgeDwellTests::shiftPassesThroughImmediately()
{
  PhoneEdgeDwellSession session;
  session.begin(14, "phone", 1, 100, 800, 1919, 400, 0);
  QCOMPARE(session.onShift(), PhoneEdgeDwellAction::PassThrough);
}

void PhoneEdgeDwellTests::staleDeactivationDoesNotCancelNewerPending()
{
  PhoneEdgeDwellSession session;
  session.begin(20, "phone", 1, 100, 800, 1919, 400, 0);
  QCOMPARE(session.onDeactivated(19), PhoneEdgeDwellAction::None);
  QVERIFY(session.pending());
  QCOMPARE(session.activationId(), 20u);
  QCOMPARE(session.onDeactivated(20), PhoneEdgeDwellAction::Cancel);
}

QTEST_MAIN(PhoneEdgeDwellTests)
#include "PhoneEdgeDwellTests.moc"

/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QTest>

class LayoutWorkspaceTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void initTestCase();
  void propertyValuesUseFullWidthBelowLabels();
  void globalHotEdgeVisibilityPersistsAndUpdatesRuntime();
  void hotEdgesFollowEachPhonesState_data();
  void hotEdgesFollowEachPhonesState();
  void hiddenPhonesStopScrcpyAndReopenOnDemand_data();
  void hiddenPhonesStopScrcpyAndReopenOnDemand();
  void wirelessPhoneAdoptsExistingSessionAndStopsItWhenHidden();
  void validatorRejectsOutOfRangeOriginsAndSizes();
  void validatorRejectsBadNamesAndPaths();
  void modelIncludesUnplacedMonitorsAndUnregisteredPhones();
  void undoRedoRestoresPropertyAndMoveSnapshots();
  void listInspectorAndCanvasStayInSync();
  void propertyAndActionPanelsScrollAndListKeepsScrollPosition();
  void newlyBoundLayoutReceivesPhonesAfterAnEarlierRefresh();
  void screenListDelegateKeepsSelectionVisible();
  void draggingComputersSnapToPlacedPhones();
  void placedPhoneTouchingAClientDrawsAContactEdge();
  void dragPreviewAndMousePressDoNotCommitUntilRelease();
};

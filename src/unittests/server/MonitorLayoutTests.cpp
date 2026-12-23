/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "MonitorLayoutTests.h"

#include "arch/Arch.h"
#include "base/Log.h"
#include "common/Settings.h"
#include "deskflow/MonitorSnap.h"
#include "platform/InputCaptureRecovery.h"
#include "server/Config.h"
#include "server/MonitorLayout.h"

#include <QDir>
#include <QFile>

#include <map>
#include <sstream>

using namespace deskflow::server;

namespace {

deskflow::MonitorRect monitor(const char *name, int32_t x, int32_t y, int32_t width, int32_t height)
{
  return {name, x, y, width, height};
}

MonitorLayout userLayout()
{
  MonitorLayout layout;
  layout.setComputer(
      "work", 0, 0,
      {
          monitor("HDMI-1", 0, 0, 1080, 1920),
          monitor("DP-1", 1080, 0, 3840, 2160),
          monitor("eDP-1", 1080, 2160, 3840, 2160),
          monitor("DP-5", 4920, 459, 1920, 1080),
      }
  );
  layout.setComputer("sur3", -1080, 1920, {monitor("sur3", 0, 0, 2160, 1440)});
  layout.setComputer(
      "workwin", 4920, 1539,
      {
          monitor("laptop", 0, 0, 1920, 1080),
          monitor("VX2263", 1920, 0, 1920, 1080),
          monitor("Samsung", 3840, 0, 3840, 2160),
      }
  );
  layout.setComputer("dream", 12600, 1539, {monitor("dream", 0, 0, 1920, 1080)});
  return layout;
}

std::optional<deskflow::MonitorCrossing> hit(const MonitorLayout &layout, const char *computer, int32_t x, int32_t y)
{
  std::optional<deskflow::MonitorCrossing> horizontal;
  std::optional<deskflow::MonitorCrossing> vertical;
  layout.hitEdges(computer, x, y, 1, horizontal, vertical);
  if (horizontal.has_value()) {
    return horizontal;
  }
  return vertical;
}

} // namespace

void MonitorLayoutTests::initTestCase()
{
  QDir dir;
  QVERIFY(dir.mkpath(m_settingsPath));
  QFile::remove(m_settingsFile);
  Settings::setSettingsFile(m_settingsFile);
  Settings::setStateFile(m_stateFile);
}

void MonitorLayoutTests::edgeAdjacency()
{
  const auto layout = userLayout();

  const auto hdmiDown = hit(layout, "work", 100, 1919);
  QVERIFY(hdmiDown.has_value());
  QVERIFY(hdmiDown->computer == "sur3");
  QCOMPARE(hdmiDown->travel, Direction::Bottom);
  QCOMPARE(hdmiDown->x, 100 - -1080);
  QCOMPARE(hdmiDown->y, 0);

  const auto edpLeft = hit(layout, "work", 1080, 2500);
  QVERIFY(edpLeft.has_value());
  QVERIFY(edpLeft->computer == "sur3");
  QCOMPARE(edpLeft->travel, Direction::Left);

  QVERIFY(!hit(layout, "work", 1080, 4000).has_value());

  // The strip of DP-1 beside sur3 and below HDMI is a real shared edge.
  const auto dp1Left = hit(layout, "work", 1080, 2000);
  QVERIFY(dp1Left.has_value());
  QVERIFY(dp1Left->computer == "sur3");

  const auto edpRight = hit(layout, "work", 4919, 2200);
  QVERIFY(edpRight.has_value());
  QVERIFY(edpRight->computer == "workwin");
  QCOMPARE(edpRight->travel, Direction::Right);
  QCOMPARE(edpRight->y, 2200 - 1539);

  QVERIFY(!hit(layout, "work", 4919, 3000).has_value());

  const auto dp5Down = hit(layout, "work", 5000, 1538);
  QVERIFY(dp5Down.has_value());
  QVERIFY(dp5Down->computer == "workwin");
  QCOMPARE(dp5Down->travel, Direction::Bottom);
  QCOMPARE(dp5Down->x, 5000 - 4920);
  QCOMPARE(dp5Down->y, 0);

  QVERIFY(!hit(layout, "work", 4919, 800).has_value());

  const auto samsungRight = hit(layout, "workwin", 3840 + 3840 - 1, 100);
  QVERIFY(samsungRight.has_value());
  QVERIFY(samsungRight->computer == "dream");
  QCOMPARE(samsungRight->x, 0);

  QVERIFY(!hit(layout, "workwin", 3840 + 3840 - 1, 2000).has_value());

  const auto sur3Up = hit(layout, "sur3", 1080, 0);
  QVERIFY(sur3Up.has_value());
  QVERIFY(sur3Up->computer == "work");
  QCOMPARE(sur3Up->travel, Direction::Top);
  QCOMPARE(sur3Up->x, 0);
  QCOMPARE(sur3Up->y, 1919);

  QVERIFY(!hit(layout, "sur3", 0, 0).has_value());
}

void MonitorLayoutTests::travelMapping()
{
  const auto layout = userLayout();
  int32_t clampX = 0;
  int32_t clampY = 0;

  const auto intoSur3 = layout.travel("work", 540, 1919, 540, 1930, clampX, clampY);
  QVERIFY(intoSur3.has_value());
  QVERIFY(intoSur3->computer == "sur3");
  QCOMPARE(intoSur3->x, 540 - -1080);
  QCOMPARE(intoSur3->y, 10);

  const auto internalMove = layout.travel("work", 4910, 800, 4930, 800, clampX, clampY);
  QVERIFY(!internalMove.has_value());
  QCOMPARE(clampX, 4930);
  QCOMPARE(clampY, 800);

  const auto intoLaptop = layout.travel("work", 4919, 2200, 5000, 2200, clampX, clampY);
  QVERIFY(intoLaptop.has_value());
  QVERIFY(intoLaptop->computer == "workwin");
  QCOMPARE(intoLaptop->x, 80);
  QCOMPARE(intoLaptop->y, 2200 - 1539);

  const auto blocked = layout.travel("sur3", 0, 100, -30, 100, clampX, clampY);
  QVERIFY(!blocked.has_value());
  QCOMPARE(clampX, 0);
  QCOMPARE(clampY, 100);
}

void MonitorLayoutTests::configRoundTrip()
{
  const char *text = R"(section: layout
	work:
		origin = 0, 0
		monitor = HDMI-1, 0, 0, 1080, 1920
		monitor = DP-1, 1080, 0, 3840, 2160
		monitor = eDP-1, 1080, 2160, 3840, 2160
		monitor = DP-5, 4920, 459, 1920, 1080
	sur3:
		origin = -1080, 1920
		monitor = sur3, 0, 0, 2160, 1440
	workwin:
		origin = 4920, 1539
		monitor = laptop, 0, 0, 1920, 1080
		monitor = VX2263, 1920, 0, 1920, 1080
		monitor = Samsung, 3840, 0, 3840, 2160
	dream:
		origin = 12600, 1539
		monitor = dream, 0, 0, 1920, 1080
end
)";

  std::stringstream input(text);
  Config parsed(nullptr);
  input >> parsed;
  QVERIFY(parsed.hasMonitorLayout());
  QVERIFY(parsed.isComputer("dream"));
  const auto workwin = parsed.monitorPlacements().find("workwin");
  QVERIFY(workwin != parsed.monitorPlacements().end());
  QCOMPARE(workwin->second.originX, 4920);
  QCOMPARE(workwin->second.originY, 1539);
  QCOMPARE(static_cast<int>(workwin->second.monitors.size()), 3);
  QVERIFY(workwin->second.monitors[2].name == "Samsung");

  std::stringstream output;
  output << parsed;
  QVERIFY(output.str().find("section: layout") != std::string::npos);
  QVERIFY(output.str().find("origin = 12600, 1539") != std::string::npos);

  std::stringstream second(text);
  Config again(nullptr);
  second >> again;
  QVERIFY(again == parsed);
}

deskflow::SnapRect placed(int group, int32_t x, int32_t y, int32_t width, int32_t height)
{
  return {x, y, width, height, group};
}

void MonitorLayoutTests::snapAdjacencyAndAlignment()
{
  const std::vector<deskflow::SnapRect> still = {placed(0, 0, 0, 100, 100)};
  const int32_t threshold = 15;

  // Opposite edges meet, and the tops line up, on independent axes.
  const auto both = deskflow::snapMonitorPlacement({placed(1, 90, 12, 50, 40)}, still, threshold, true);
  QCOMPARE(both.dx, 10);
  QCOMPARE(both.dy, -12);
  QVERIFY(both.snappedX);
  QVERIFY(both.snappedY);
  QCOMPARE(static_cast<int>(both.guides.size()), 2);

  // Farther than the threshold on every edge: stay put.
  const auto beyond = deskflow::snapMonitorPlacement({placed(1, 130, 0, 50, 40)}, still, threshold, true);
  QCOMPARE(beyond.dx, 0);
  QCOMPARE(beyond.dy, 0);
  QVERIFY(!beyond.snappedX);
  QVERIFY(!beyond.snappedY);

  // Two horizontal candidates: the nearer edge wins.
  const std::vector<deskflow::SnapRect> pair = {placed(0, 0, 0, 100, 100), placed(0, 160, 0, 100, 100)};
  const auto nearest = deskflow::snapMonitorPlacement({placed(1, 90, 0, 40, 100)}, pair, 40, true);
  QCOMPARE(nearest.dx, 10);
  QCOMPARE(nearest.dy, 0);

  // A second monitor in the dragged group supplies the edge that is in range.
  const auto grouped = deskflow::snapMonitorPlacement(
      {placed(1, 50, 0, 100, 100), placed(1, 150, 0, 100, 100)}, {placed(0, 0, 0, 40, 100)}, threshold, true
  );
  QCOMPARE(grouped.dx, -10);
  QCOMPARE(grouped.dy, 0);

  // Already touching horizontally, so only the parallel top edges move.
  const auto flush = deskflow::snapMonitorPlacement({placed(1, 100, 14, 80, 40)}, still, threshold, true);
  QCOMPARE(flush.dx, 0);
  QCOMPARE(flush.dy, -14);
  QVERIFY(flush.snappedX);
  QVERIFY(flush.snappedY);

  // Exact entry (snapping off) keeps a position that does not overlap.
  const auto exact = deskflow::snapMonitorPlacement({placed(1, 100, 14, 80, 40)}, still, threshold, false);
  QCOMPARE(exact.dx, 0);
  QCOMPARE(exact.dy, 0);
  QVERIFY(exact.guides.empty());
}

void MonitorLayoutTests::snapAllowsOverlap()
{
  const std::vector<deskflow::SnapRect> still = {placed(0, 0, 0, 1000, 1000)};

  // Inside, and no edge is within the threshold: the overlap stays.
  const auto kept = deskflow::snapMonitorPlacement({placed(1, 10, 10, 100, 100)}, still, 5, true);
  QCOMPARE(kept.dx, 0);
  QCOMPARE(kept.dy, 0);
  QVERIFY(!kept.snappedX);
  QVERIFY(kept.guides.empty());

  // Aligning both edges stays buried inside. That is a stack, so the snap is kept.
  const std::vector<deskflow::SnapRect> host = {placed(0, 0, 0, 200, 200)};
  const auto aligned = deskflow::snapMonitorPlacement({placed(1, 5, 5, 100, 100)}, host, 15, true);
  QCOMPARE(aligned.dx, -5);
  QCOMPARE(aligned.dy, -5);
  QVERIFY(aligned.snappedX);
  QVERIFY(aligned.snappedY);

  // An edge that is close enough still snaps out to a touch.
  const auto pulled = deskflow::snapMonitorPlacement({placed(1, 190, 50, 100, 100)}, host, 15, true);
  QCOMPARE(pulled.dx, 10);
  QCOMPARE(pulled.dy, 0);
  QVERIFY(pulled.snappedX);

  // Snapping off keeps the overlap instead of pushing it apart.
  const auto free = deskflow::snapMonitorPlacement({placed(1, 10, 10, 100, 100)}, still, 15, false);
  QCOMPARE(free.dx, 0);
  QCOMPARE(free.dy, 0);
}

void MonitorLayoutTests::switchEdgeSegments()
{
  const auto touch = deskflow::switchEdgeSegments({placed(0, 0, 0, 100, 100), placed(1, 100, 40, 80, 30)});
  QCOMPARE(static_cast<int>(touch.size()), 1);
  QVERIFY(touch[0].vertical);
  QCOMPARE(touch[0].position, 100);
  QCOMPARE(touch[0].begin, 40);
  QCOMPARE(touch[0].end, 70);

  const auto gap = deskflow::switchEdgeSegments({placed(0, 0, 0, 100, 100), placed(1, 110, 40, 80, 30)});
  QVERIFY(gap.empty());

  // The same computer continues the top of the edge, so only the rest switches.
  const auto blocked =
      deskflow::switchEdgeSegments({placed(0, 0, 0, 100, 200), placed(0, 100, 0, 40, 80), placed(1, 100, 0, 50, 200)});
  QCOMPARE(static_cast<int>(blocked.size()), 1);
  QVERIFY(blocked[0].vertical);
  QCOMPARE(blocked[0].position, 100);
  QCOMPARE(blocked[0].begin, 80);
  QCOMPARE(blocked[0].end, 200);

  const auto bottom = deskflow::switchEdgeSegments({placed(0, 0, 0, 100, 100), placed(1, 10, 100, 30, 40)});
  QCOMPARE(static_cast<int>(bottom.size()), 1);
  QVERIFY(!bottom[0].vertical);
  QCOMPARE(bottom[0].position, 100);
  QCOMPARE(bottom[0].begin, 10);
  QCOMPARE(bottom[0].end, 40);
}

void MonitorLayoutTests::abuttingExitPrefersEdgeTravelOverStack()
{
  // Mirrors work output-3 (portrait) above a stacked sp7 that also touches
  // output-4's left edge. Leaving sp7 upward must use edge travel (Top), not
  // stackTarget's NoDirection — otherwise primary ReleaseAt skips the portal
  // inset and bounces back to sp7's top-right.
  MonitorLayout layout;
  layout.setComputer(
      "work", 0, 0,
      {
          monitor("output-3", 0, 0, 1080, 1920),
          monitor("output-1", 1080, 0, 3840, 2160),
          monitor("output-4", 1080, 2160, 3840, 2160),
      },
      true, 0
  );
  layout.setComputer("sp7", -1656, 1920, {monitor("Surface Panel", 0, 0, 2736, 1824)}, true, 1);

  int32_t clampX = 0;
  int32_t clampY = 0;

  // Near sp7's right edge (entered from output-4), move up onto output-3.
  const auto fromRight = layout.travel("sp7", 2700, 40, 2700, -20, clampX, clampY);
  QVERIFY(fromRight.has_value());
  QVERIFY(fromRight->computer == "work");
  QCOMPARE(fromRight->travel, Direction::Top);
  QCOMPARE(fromRight->x, 1044);
  QVERIFY(fromRight->y <= 1919);
  QVERIFY(fromRight->y >= 1900); // overshoot insets a few pixels, not NoDirection mid-screen

  // Centre-top return (entered from output-3) still lands on output-3 via Top.
  const auto fromTop = layout.travel("sp7", 2000, 30, 2000, -10, clampX, clampY);
  QVERIFY(fromTop.has_value());
  QVERIFY(fromTop->computer == "work");
  QCOMPARE(fromTop->travel, Direction::Top);
  QCOMPARE(fromTop->x, 344);

  // Overlap drop-off (no shared edge) must still use stackTarget.
  MonitorLayout stacked;
  stacked.setComputer("work", 0, 0, {monitor("work", 0, 0, 1920, 1080)}, true, 0);
  stacked.setComputer("sur3", 100, 100, {monitor("sur3", 0, 0, 800, 600)}, true, 1);
  stacked.setComputer("sp7", 100, 100, {monitor("sp7", 0, 0, 400, 300)}, true, 2);
  const auto dropped = stacked.travel("sp7", 200, 100, 400, 100, clampX, clampY);
  QVERIFY(dropped.has_value());
  QVERIFY(dropped->computer == "sur3");
  QCOMPARE(dropped->travel, Direction::NoDirection);
}

void MonitorLayoutTests::stackTopReceivesTheOverlap()
{
  MonitorLayout layout;
  layout.setComputer("work", 0, 0, {monitor("work", 0, 0, 1920, 1080)}, true, 0);
  layout.setComputer("sur3", 100, 100, {monitor("sur3", 0, 0, 800, 600)}, true, 1);
  layout.setComputer("sp7", 100, 100, {monitor("sp7", 0, 0, 400, 300)}, true, 2);

  const auto covered = layout.stackTarget("work", 150, 150);
  QVERIFY(covered.has_value());
  QVERIFY(covered->computer == "sp7");
  QCOMPARE(covered->x, 50);
  QCOMPARE(covered->y, 50);

  // The part of work that nothing covers is still work.
  QVERIFY(!layout.stackTarget("work", 10, 10).has_value());

  int32_t clampX = 0;
  int32_t clampY = 0;
  const auto entered = layout.travel("work", 10, 10, 150, 150, clampX, clampY);
  QVERIFY(entered.has_value());
  QVERIFY(entered->computer == "sp7");

  // Stepping off sp7 lands on sur3, which is still above work. sp7 does not keep the pointer.
  const auto dropped = layout.travel("sp7", 200, 100, 400, 100, clampX, clampY);
  QVERIFY(dropped.has_value());
  QVERIFY(dropped->computer == "sur3");
  QCOMPARE(dropped->x, 400);
  QCOMPARE(dropped->y, 100);

  // A disabled front computer is not a target. The next one down receives the point.
  layout.setComputer("sp7", 100, 100, {monitor("sp7", 0, 0, 400, 300)}, false, 2);
  const auto skipped = layout.stackTarget("work", 150, 150);
  QVERIFY(skipped.has_value());
  QVERIFY(skipped->computer == "sur3");

  // Raising work above the stack gives the overlap back to work.
  layout.setComputer("work", 0, 0, {monitor("work", 0, 0, 1920, 1080)}, true, 5);
  QVERIFY(!layout.stackTarget("work", 150, 150).has_value());
  const auto under = layout.stackTarget("sur3", 50, 50);
  QVERIFY(under.has_value());
  QVERIFY(under->computer == "work");
}

void MonitorLayoutTests::stackFailoverDropsAndRestores()
{
  MonitorLayout layout;
  layout.setComputer("work", 0, 0, {monitor("work", 0, 0, 1920, 1080)}, true, 0);
  layout.setComputer("sur3", 100, 100, {monitor("sur3", 0, 0, 800, 600)}, true, 1);
  layout.setComputer("sp7", 100, 100, {monitor("sp7", 0, 0, 400, 300)}, true, 2);

  const int32_t globalX = 150;
  const int32_t globalY = 150;
  using enum deskflow::StackAvailability;
  auto decide = [&](const std::map<std::string, deskflow::StackAvailability> &states) {
    std::vector<deskflow::StackCandidate> candidates;
    for (const auto &member : layout.stackMembersAt(globalX, globalY)) {
      deskflow::StackCandidate candidate;
      candidate.name = member.name;
      candidate.z = member.z;
      candidate.order = member.order;
      candidate.x = member.x;
      candidate.y = member.y;
      const auto state = states.find(member.name);
      candidate.availability = state == states.end() ? Missing : state->second;
      candidates.push_back(std::move(candidate));
    }
    return deskflow::chooseActiveStackLayer(std::move(candidates));
  };

  // There is no pinned layer. The highest available computer receives the point.
  const auto top = decide({{"work", Available}, {"sur3", Available}, {"sp7", Available}});
  QVERIFY(top.active == "sp7");
  QCOMPARE(top.x, 50);
  QCOMPARE(top.y, 50);
  QVERIFY(top.skipped.empty());

  // The front computer drops, is missing, or cannot be reached. The next layer takes the point.
  const auto dropped = decide({{"work", Available}, {"sur3", Available}, {"sp7", Disconnected}});
  const auto missingFront = decide({{"work", Available}, {"sur3", Available}, {"sp7", Missing}});
  QVERIFY(missingFront.active == "sur3");
  const auto unreachableFront = decide({{"work", Available}, {"sur3", Available}, {"sp7", Unreachable}});
  QVERIFY(unreachableFront.active == "sur3");
  QVERIFY(dropped.active == "sur3");
  QCOMPARE(dropped.x, 50);
  QCOMPARE(dropped.y, 50);
  QCOMPARE(static_cast<int>(dropped.skipped.size()), 1);
  QVERIFY(dropped.skipped.front().name == "sp7");
  QCOMPARE(static_cast<int>(dropped.skipped.front().availability), static_cast<int>(Disconnected));
  const auto dropLog = deskflow::describeStackActivation("\"sp7\" disconnected", "sp7", dropped);
  const std::string dropExpected =
      "\"sp7\" disconnected, skip \"sp7\" (disconnected), activate \"sur3\" at 50,50 (was \"sp7\")";
  QCOMPARE(dropLog, dropExpected);

  // The middle computer drops as well. The bottom layer is the one that remains.
  const auto droppedAgain = decide({{"work", Available}, {"sur3", Disconnected}, {"sp7", Disconnected}});
  QVERIFY(droppedAgain.active == "work");
  QCOMPARE(droppedAgain.x, 150);
  QCOMPARE(droppedAgain.y, 150);
  QCOMPARE(static_cast<int>(droppedAgain.skipped.size()), 2);
  const auto secondLog = deskflow::describeStackActivation("\"sur3\" disconnected", "sur3", droppedAgain);
  const std::string secondExpected =
      "\"sur3\" disconnected, skip \"sp7\" (disconnected), skip \"sur3\" (disconnected), "
      "activate \"work\" at 150,150 (was \"sur3\")";
  QCOMPARE(secondLog, secondExpected);

  // Every layer is unavailable. The caller falls back to the primary computer.
  const auto none = decide({{"work", Disconnected}, {"sur3", Unreachable}, {"sp7", Missing}});
  QVERIFY(none.active.empty());
  QCOMPARE(static_cast<int>(none.skipped.size()), 3);
  const auto noneLog = deskflow::describeStackActivation("\"work\" disconnected", "work", none);
  const std::string noneExpected = "\"work\" disconnected, skip \"sp7\" (missing), skip \"sur3\" (unreachable), "
                                   "skip \"work\" (disconnected), no available layer; fall back from \"work\"";
  QCOMPARE(noneLog, noneExpected);

  // The front computer connects again and takes the pointer back, even while the middle stays down.
  const auto restored = decide({{"work", Available}, {"sur3", Disconnected}, {"sp7", Available}});
  QVERIFY(restored.active == "sp7");
  QCOMPARE(restored.x, 50);
  QCOMPARE(restored.y, 50);
  QVERIFY(restored.skipped.empty());
  const auto backLog = deskflow::describeStackActivation("\"sp7\" connected", "work", restored);
  QCOMPARE(backLog, std::string("\"sp7\" connected, activate \"sp7\" at 50,50 (was \"work\")"));

  // Equal z: the later placement is in front. If that one drops, the earlier one is used.
  deskflow::StackCandidate earlier{"sur3", 4, 0, Available, 8, 9};
  deskflow::StackCandidate later{"sp7", 4, 1, Available, 6, 7};
  const auto tied = deskflow::chooseActiveStackLayer({earlier, later});
  QVERIFY(tied.active == "sp7");
  QCOMPARE(tied.x, 6);
  later.availability = Disconnected;
  const auto tieDropped = deskflow::chooseActiveStackLayer({earlier, later});
  QVERIFY(tieDropped.active == "sur3");
  QCOMPARE(tieDropped.x, 8);
  later.availability = Available;
  const auto tieRestored = deskflow::chooseActiveStackLayer({later, earlier});
  QVERIFY(tieRestored.active == "sp7");
}

void MonitorLayoutTests::stackFailoverOutsideTheLiveLayout()
{
  // sp7 has dropped out of the live layout. Its saved placement still covers the point.
  MonitorLayout layout;
  layout.setComputer("work", 0, 0, {monitor("work", 0, 0, 1920, 1080)}, true, 0);
  layout.setComputer("sur3", 100, 100, {monitor("sur3", 0, 0, 800, 600)}, true, 1);

  const auto saved = monitor("sp7", 0, 0, 400, 300);
  std::vector<deskflow::StackCandidate> candidates;
  for (const auto &member : layout.stackMembersAt(150, 150)) {
    candidates.push_back(
        {member.name, member.z, member.order, deskflow::StackAvailability::Available, member.x, member.y}
    );
  }
  QVERIFY(
      deskflow::appendStackCandidate(
          candidates, "sp7", 2, -1, deskflow::StackAvailability::Disconnected, 100, 100, {saved}, 150, 150
      )
  );
  QVERIFY(!deskflow::appendStackCandidate(
      candidates, "SP7", 2, -2, deskflow::StackAvailability::Available, 100, 100, {saved}, 150, 150
  ));
  QVERIFY(!deskflow::appendStackCandidate(
      candidates, "dream", 3, -3, deskflow::StackAvailability::Missing, 1000, 1000, {monitor("dream", 0, 0, 10, 10)},
      150, 150
  ));

  const auto dropped = deskflow::chooseActiveStackLayer(candidates);
  QVERIFY(dropped.active == "sur3");
  QCOMPARE(dropped.x, 50);
  QCOMPARE(dropped.y, 50);
  QCOMPARE(static_cast<int>(dropped.skipped.size()), 1);
  QVERIFY(dropped.skipped.front().name == "sp7");

  // sur3 drops too, and is also only present as a saved placement.
  MonitorLayout bottom;
  bottom.setComputer("work", 0, 0, {monitor("work", 0, 0, 1920, 1080)}, true, 0);
  std::vector<deskflow::StackCandidate> remaining;
  for (const auto &member : bottom.stackMembersAt(150, 150)) {
    remaining.push_back(
        {member.name, member.z, member.order, deskflow::StackAvailability::Available, member.x, member.y}
    );
  }
  QVERIFY(
      deskflow::appendStackCandidate(
          remaining, "sur3", 1, -1, deskflow::StackAvailability::Disconnected, 100, 100,
          {monitor("sur3", 0, 0, 800, 600)}, 150, 150
      )
  );
  QVERIFY(
      deskflow::appendStackCandidate(
          remaining, "sp7", 2, -2, deskflow::StackAvailability::Disconnected, 100, 100, {saved}, 150, 150
      )
  );
  const auto droppedAgain = deskflow::chooseActiveStackLayer(remaining);
  QVERIFY(droppedAgain.active == "work");
  QCOMPARE(droppedAgain.x, 150);
  QCOMPARE(droppedAgain.y, 150);
  QCOMPARE(static_cast<int>(droppedAgain.skipped.size()), 2);

  // sp7 is back in the live layout and available, so it is the front layer again.
  layout.setComputer("sp7", 100, 100, {saved}, true, 2);
  std::vector<deskflow::StackCandidate> restored;
  for (const auto &member : layout.stackMembersAt(150, 150)) {
    auto availability = deskflow::StackAvailability::Available;
    if (member.name == "sur3") {
      availability = deskflow::StackAvailability::Disconnected;
    }
    restored.push_back({member.name, member.z, member.order, availability, member.x, member.y});
  }
  const auto back = deskflow::chooseActiveStackLayer(std::move(restored));
  QVERIFY(back.active == "sp7");
  QCOMPARE(back.x, 50);
  QCOMPARE(back.y, 50);

  int32_t localX = 0;
  int32_t localY = 0;
  QVERIFY(deskflow::stackPointOnPlacement(100, 100, {saved}, 150, 150, localX, localY));
  QCOMPARE(localX, 50);
  QCOMPARE(localY, 50);
  QVERIFY(!deskflow::stackPointOnPlacement(100, 100, {saved}, 10, 10, localX, localY));
}

void MonitorLayoutTests::layoutZOrderRoundTrip()
{
  const char *text = R"(section: layout
	work:
		origin = 0, 0
		z = 0
		monitor = work, 0, 0, 1920, 1080
	sp7:
		origin = 0, 0
		z = 3
		monitor = sp7, 0, 0, 800, 600
end
)";
  std::stringstream input(text);
  Config parsed(nullptr);
  input >> parsed;
  const auto sp7 = parsed.monitorPlacements().find("sp7");
  QVERIFY(sp7 != parsed.monitorPlacements().end());
  QCOMPARE(sp7->second.z, 3);
  QCOMPARE(parsed.monitorPlacements().find("work")->second.z, 0);

  std::stringstream output;
  output << parsed;
  QVERIFY(output.str().find("z = 3") != std::string::npos);

  const char *legacy = R"(section: layout
	work:
		origin = 1, 2
		monitor = work, 0, 0, 100, 80
end
)";
  std::stringstream oldInput(legacy);
  Config oldConfig(nullptr);
  oldInput >> oldConfig;
  QCOMPARE(oldConfig.monitorPlacements().find("work")->second.z, 0);
  QCOMPARE(oldConfig.monitorPlacements().find("work")->second.originX, 1);
}

void MonitorLayoutTests::disabledComputerIsNotASwitchTarget()
{
  MonitorLayout layout;
  layout.setComputer("work", 0, 0, {monitor("work", 0, 0, 1920, 1080)}, true);
  layout.setComputer("sp7", 1920, 0, {monitor("sp7", 0, 0, 2736, 1824)}, false);
  QVERIFY(layout.contains("sp7"));
  QVERIFY(!hit(layout, "work", 1919, 100).has_value());
  QVERIFY(layout.switchEdges("work").empty());

  layout.setComputer("sp7", 1920, 0, {monitor("sp7", 0, 0, 2736, 1824)}, true);
  const auto crossed = hit(layout, "work", 1919, 100);
  QVERIFY(crossed.has_value());
  QVERIFY(crossed->computer == "sp7");
  QVERIFY(!layout.switchEdges("work").empty());
}

void MonitorLayoutTests::unknownOrDisabledSwitchIsSkipped()
{
  // Options parsing builds a listen address, and release builds still call Log::getInstance().
  static Arch arch;
#if defined(Q_OS_WIN)
  arch.init();
#else
  (void)arch;
#endif
  static Log log(true);

  Settings::setValue(Settings::Computer::Name.arg(QStringLiteral("work")), QStringLiteral("work"));
  Settings::setValue(Settings::Computer::Name.arg(QStringLiteral("sp7")), QStringLiteral("sp7"));
  Settings::setValue(Settings::Computer::Disabled.arg(QStringLiteral("sp7")), true);
  Settings::proxy().setValue(Settings::Computer::Name.arg(QStringLiteral("work")), QStringLiteral("work"));
  Settings::proxy().setValue(Settings::Computer::Name.arg(QStringLiteral("sp7")), QStringLiteral("sp7"));
  Settings::proxy().setValue(Settings::Computer::Disabled.arg(QStringLiteral("sp7")), true);

  const char *text = R"(section: links
	work:
		right = sp7
	sp7:
		left = work
end
section: layout
	work:
		origin = 0, 0
		monitor = work, 0, 0, 1920, 1080
	sp7:
		origin = 1920, 0
		monitor = sp7, 0, 0, 2736, 1824
end
section: options
	keystroke(F1) = switchToScreen(sp7)
	keystroke(F2) = switchToScreen(missing)
	keystroke(F3) = switchToScreen(work)
end
)";

  std::stringstream input(text);
  Config parsed(nullptr);
  input >> parsed;

  QVERIFY(parsed.isComputer("sp7"));
  QVERIFY(parsed.isComputer("work"));
  QVERIFY(parsed.isComputerDisabled("sp7"));
  QVERIFY(!parsed.isComputerDisabled("work"));
  QVERIFY(!parsed.isComputer("missing"));
  QCOMPARE(parsed.getNeighbor("work", Direction::Right, 0.5f, nullptr), std::string());
  QCOMPARE(parsed.getNeighbor("sp7", Direction::Left, 0.5f, nullptr), std::string());
  QVERIFY(parsed.monitorPlacements().find("sp7") != parsed.monitorPlacements().end());
  QCOMPARE(parsed.monitorPlacements().find("sp7")->second.originX, 1920);
  QCOMPARE(parsed.getInputFilter()->getNumRules(), 1u);
  const auto rule = parsed.getInputFilter()->getRule(0).format();
  QVERIFY(rule.find("switchToScreen(work)") != std::string::npos);
  QVERIFY(rule.find("sp7") == std::string::npos);
  QVERIFY(rule.find("missing") == std::string::npos);
}

QTEST_MAIN(MonitorLayoutTests)

namespace {

MonitorLayout a15WithT400OnRight()
{
  MonitorLayout layout;
  layout.setComputer("a15", 0, 0, {monitor("output-2", 0, 0, 1920, 1080), monitor("output-1", 1920, 0, 1920, 1080)});
  layout.setComputer("t400", 3840, 94, {monitor("LVDS-1", 0, 0, 1440, 900)});
  return layout;
}

// work as the server: lower 1920x1080 monitor at 1709,1920 with a15 to its right.
MonitorLayout workLayout()
{
  MonitorLayout layout;
  layout.setComputer(
      "work", 0, 0,
      {
          monitor("output-1", 4152, 840, 1920, 1080),
          monitor("output-2", 1709, 1920, 1920, 1080),
          monitor("output-3", 1080, 192, 3072, 1728),
          monitor("output-4", 0, 0, 1080, 1920),
      }
  );
  layout.setComputer(
      "a15", 3629, 1920,
      {monitor("a", 0, 0, 1920, 1080), monitor("b", 1920, 0, 1920, 1080), monitor("c", 3840, 0, 3840, 2160)}
  );
  layout.setComputer("sur3", -1440, -240, {monitor("eDP-1", 0, 0, 1440, 2160)});
  layout.setComputer("sp7", -1027, 1920, {monitor("Surface Panel", 0, 0, 2736, 1824)});
  return layout;
}

} // namespace

void MonitorLayoutTests::switchEdgesMarkInnerEdges()
{
  const auto a15 = a15WithT400OnRight();
  const auto a15Edges = a15.switchEdges("a15");
  QCOMPARE(static_cast<int>(a15Edges.size()), 1);
  QVERIFY(a15Edges[0].side == Direction::Right);
  QCOMPARE(a15Edges[0].position, 3839);
  QVERIFY(!a15Edges[0].inner);

  const auto work = workLayout();
  bool sawLowerRight = false;
  bool sawLeft = false;
  for (const auto &edge : work.switchEdges("work")) {
    qInfo(
        "work switch edge side=%d position=%d along=%d..%d inner=%d", static_cast<int>(edge.side), edge.position,
        edge.begin, edge.end, edge.inner ? 1 : 0
    );
    if (edge.side == Direction::Right && edge.position == 3628) {
      sawLowerRight = true;
      QVERIFY(edge.inner);
    }
    if (edge.side == Direction::Left && edge.position == 0) {
      sawLeft = true;
      QVERIFY(!edge.inner);
    }
  }
  QVERIFY(sawLowerRight);
  QVERIFY(sawLeft);
}

void MonitorLayoutTests::returnOnOuterEdgeStaysNextToEdge()
{
  const auto layout = a15WithT400OnRight();
  const std::vector<deskflow::MonitorRect> monitors = {
      monitor("output-2", 0, 0, 1920, 1080), monitor("output-1", 1920, 0, 1920, 1080)
  };
  const auto edges = layout.switchEdges("a15");

  // t400 -> a15: the pointer travels left and arrives on a15's right edge.
  for (const int32_t y : {618, 581, 558, 560}) {
    int32_t x = 3839;
    int32_t ry = y;
    deskflow::insetLayoutRelease(monitors, edges, Direction::Left, 1, x, ry);
    qInfo("a15 return from t400: y=%d -> %d,%d", y, x, ry);
    QCOMPARE(x, 3838);
    QCOMPARE(ry, y);
  }

  // Ordinary outer left, top and bottom edges.
  struct Case
  {
    const char *name;
    int32_t originX;
    int32_t originY;
    Direction travel;
    int32_t x;
    int32_t y;
    int32_t expectX;
    int32_t expectY;
  };
  const Case cases[] = {
      {"left", -1440, 0, Direction::Right, 0, 500, 1, 500},
      {"top", 0, -900, Direction::Bottom, 2500, 0, 2500, 1},
      {"bottom", 0, 1080, Direction::Top, 2500, 1079, 2500, 1078},
  };
  for (const auto &c : cases) {
    MonitorLayout l;
    l.setComputer("a15", 0, 0, monitors);
    const bool vertical = c.originY != 0;
    l.setComputer("nb", c.originX, c.originY, {monitor("nb", 0, 0, vertical ? 3840 : 1440, vertical ? 900 : 1080)});
    const auto e = l.switchEdges("a15");
    QVERIFY(!e.empty());
    for (const auto &edge : e) {
      QVERIFY(!edge.inner);
    }
    int32_t x = c.x;
    int32_t y = c.y;
    deskflow::insetLayoutRelease(monitors, e, c.travel, 1, x, y);
    qInfo("a15 outer %s return: %d,%d -> %d,%d", c.name, c.x, c.y, x, y);
    QCOMPARE(x, c.expectX);
    QCOMPARE(y, c.expectY);
  }
}

void MonitorLayoutTests::returnOnInnerEdgeKeepsHalfMonitorInset()
{
  const auto work = workLayout();
  std::vector<deskflow::MonitorRect> monitors;
  for (const auto &p : work.computers()) {
    if (p.name == "work") {
      monitors = p.monitors;
    }
  }
  const auto edges = work.switchEdges("work");

  // a15 -> work onto the right edge of the lower monitor (3628,1920..2999).
  for (const int32_t y : {2984, 2609, 2223}) {
    int32_t x = 3628;
    int32_t ry = y;
    deskflow::insetLayoutRelease(monitors, edges, Direction::Left, 1, x, ry);
    qInfo("work return from a15 on inner right edge: y=%d -> %d,%d", y, x, ry);
    QCOMPARE(x, 2669); // 3628 - (1920 - 1) / 2
    QCOMPARE(ry, y);
  }

  // Concave bottom: a monitor whose bottom is inside the bounding box.
  MonitorLayout l;
  const std::vector<deskflow::MonitorRect> stepped = {
      monitor("tall", 0, 0, 1920, 2160), monitor("short", 1920, 0, 1920, 1080)
  };
  l.setComputer("srv", 0, 0, stepped);
  l.setComputer("below", 1920, 1080, {monitor("below", 0, 0, 1920, 1080)});
  const auto all = l.switchEdges("srv");
  std::vector<deskflow::EdgeSpan> e;
  for (const auto &edge : all) {
    if (edge.side == Direction::Bottom) {
      e.push_back(edge);
    }
  }
  QCOMPARE(static_cast<int>(e.size()), 1);
  QCOMPARE(e[0].position, 1079);
  QVERIFY(e[0].inner);
  int32_t x = 2500;
  int32_t y = 1079;
  deskflow::insetLayoutRelease(stepped, e, Direction::Top, 1, x, y);
  qInfo("concave bottom return: 2500,1079 -> %d,%d", x, y);
  QCOMPARE(y, 1079 - (1080 - 1) / 2);
  QCOMPARE(x, 2500);
}

void MonitorLayoutTests::portalNudgeOnOuterEdgeStaysNextToEdge()
{
  // Portal zone of a15's right monitor: 1920x1080@1920,0, right barrier at 3840.
  const auto a15 = a15WithT400OnRight();
  const auto edges = a15.switchEdges("a15");
  QCOMPARE(static_cast<int>(edges.size()), 1);
  const deskflow::ReleaseSwitchEdge zone{deskflow::ReleaseSwitchEdge::Side::Right, 1920, 0, 3839, 1079};
  double y = 618.0;
  double x = 3838.0;
  deskflow::nudgeReleaseAwayFromSwitchEdges(x, y, &zone, 1, edges[0].inner ? 960 : 1);
  qInfo("portal release a15: -> %.1f,%.1f", x, y);
  QCOMPARE(x, 3838.0);

  // Old behaviour for comparison: margin 960 lands at the half monitor.
  double ox = 3838.0;
  deskflow::nudgeReleaseAwayFromSwitchEdges(ox, y, &zone, 1, 960);
  QCOMPARE(ox, 3839.0 - (3839 - 1920) / 2.0);

  // work inner right edge of the lower monitor keeps the half-monitor push.
  const auto work = workLayout();
  bool inner = false;
  for (const auto &edge : work.switchEdges("work")) {
    if (edge.side == Direction::Right && edge.position == 3628) {
      inner = edge.inner;
    }
  }
  QVERIFY(inner);
  const deskflow::ReleaseSwitchEdge lower{deskflow::ReleaseSwitchEdge::Side::Right, 1709, 1920, 3628, 2999};
  double wx = 3627.0;
  double wy = 2609.0;
  deskflow::nudgeReleaseAwayFromSwitchEdges(wx, wy, &lower, 1, inner ? 960 : 1);
  qInfo("portal release work inner: -> %.1f,%.1f", wx, wy);
  QCOMPARE(wx, 3628.0 - (3628 - 1709) / 2.0);
}

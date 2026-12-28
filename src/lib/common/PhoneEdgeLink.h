/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QString>
#include <QStringList>

#include <functional>
#include <mutex>
#include <optional>
#include <vector>

namespace deskflow {

//! One phone hot edge in this computer's own pixel coordinates.
struct PhonePortalEdge
{
  QString phoneId;
  //! 0 left, 1 right, 2 top, 3 bottom. Not the Deskflow Direction enum.
  int side = 0;
  int position = 0;
  int begin = 0;
  int end = 0;
};

struct PhonePortalHit
{
  QString phoneId;
  int side = 0;
  int x = 0;
  int y = 0;
};

QString encodePhoneEdges(const std::vector<PhonePortalEdge> &edges);
std::vector<PhonePortalEdge> decodePhoneEdges(const QString &payload);
QString encodePhoneHit(const PhonePortalHit &hit);
std::optional<PhonePortalHit> decodePhoneHit(const QString &payload);

//! True when \p x, \p y lies on \p edge, within \p tolerance pixels of the edge line.
bool phoneEdgeContains(const PhonePortalEdge &edge, int x, int y, int tolerance);

//! Native Wayland cannot place a top-level hint on a screen edge. Those sessions
//! use the core input-capture barriers instead of a HotEdgeBar window.
bool usesPortalPhoneEdges(const QString &platformName);

//! Process-wide phone edges shared by the GUI IPC path and portal input capture.
class PhoneEdgeHub
{
public:
  static PhoneEdgeHub &instance();

  void setEdges(std::vector<PhonePortalEdge> edges);
  std::vector<PhonePortalEdge> edges() const;
  void setChangedHandler(std::function<void()> handler);
  void setHitHandler(std::function<void(const PhonePortalHit &)> handler);
  void notifyHit(const PhonePortalHit &hit);

private:
  PhoneEdgeHub() = default;

  mutable std::mutex m_mutex;
  std::vector<PhonePortalEdge> m_edges;
  std::function<void()> m_changed;
  std::function<void(const PhonePortalHit &)> m_hit;
};

} // namespace deskflow

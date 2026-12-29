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
  //! Online computer on the far side of the phone, or empty when the edge is phone-only.
  QString bridgeTarget;
  //! True when the phone picture is already showing and a second hit may pass through.
  bool visible = false;
  bool pinned = false;
};

struct PhonePortalHit
{
  QString phoneId;
  int side = 0;
  int x = 0;
  int y = 0;
};

//! Placed online phone in shared-desktop pixels, used to bridge two computers.
struct PhoneLayoutRect
{
  QString phoneId;
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;
};

QString encodePhoneEdges(const std::vector<PhonePortalEdge> &edges);
std::vector<PhonePortalEdge> decodePhoneEdges(const QString &payload);
QString encodePhoneHit(const PhonePortalHit &hit);
std::optional<PhonePortalHit> decodePhoneHit(const QString &payload);
QString encodePhoneLayout(const std::vector<PhoneLayoutRect> &phones);
std::vector<PhoneLayoutRect> decodePhoneLayout(const QString &payload);
QString encodePhonePass(const QString &phoneId, int x, int y);
bool decodePhonePass(const QString &payload, QString &phoneId, int &x, int &y);

//! True when \p x, \p y lies on \p edge, within \p tolerance pixels of the edge line.
bool phoneEdgeContains(const PhonePortalEdge &edge, int x, int y, int tolerance);

//! Barrier coordinates and pass-through existence. Runtime visible/pinned flags are excluded.
bool samePhoneBarrierGeometry(const std::vector<PhonePortalEdge> &left, const std::vector<PhonePortalEdge> &right);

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
  void setPhones(std::vector<PhoneLayoutRect> phones);
  std::vector<PhoneLayoutRect> phones() const;
  void setChangedHandler(std::function<void()> handler);
  void addChangedHandler(std::function<void()> handler);
  void setHitHandler(std::function<void(const PhonePortalHit &)> handler);
  void notifyHit(const PhonePortalHit &hit);
  void setPassHandler(std::function<void(int, int)> handler);
  void notifyPass(int x, int y);
  void setPassPhoneHandler(std::function<void(const QString &, int, int)> handler);
  void notifyPass(const QString &phoneId, int x, int y);
  void setIndicatorHandler(std::function<void(const QString &, int, const QString &)> handler);
  void notifyIndicator(const QString &phoneId, int side, const QString &mode);
  void setShiftQuery(std::function<bool()> query);
  bool shiftHeld() const;

private:
  PhoneEdgeHub() = default;
  void notifyChanged();

  mutable std::mutex m_mutex;
  std::vector<PhonePortalEdge> m_edges;
  std::vector<PhoneLayoutRect> m_phones;
  std::function<void()> m_changed;
  std::vector<std::function<void()>> m_extraChanged;
  std::function<void(const PhonePortalHit &)> m_hit;
  std::function<void(int, int)> m_pass;
  std::function<void(const QString &, int, int)> m_passPhone;
  std::function<void(const QString &, int, const QString &)> m_indicator;
  std::function<bool()> m_shiftQuery;
};

} // namespace deskflow

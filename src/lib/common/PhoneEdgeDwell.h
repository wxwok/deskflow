/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <cstdint>
#include <string>

namespace deskflow {

enum class PhoneEdgeDwellAction
{
  None,
  ShowDwell,
  PassThrough,
  OpenPhone,
  Cancel
};

//! Pure dwell/velocity classifier for a bridged phone hot edge.
class PhoneEdgeDwellSession
{
public:
  static constexpr int kDwellIndicatorMs = 120;
  static constexpr int kDwellOpenMs = 450;
  static constexpr int kFastWindowMs = 150;
  static constexpr int kFastTravel = 60;
  static constexpr int kFastSpeed = 500;
  static constexpr int kMediumTravel = 120;
  static constexpr int kRetreat = 12;
  static constexpr int kTangentialSlack = 8;
  static constexpr int kSafetyMs = 2000;

  void begin(
      std::uint32_t activationId, std::string phoneId, int side, int alongBegin, int alongEnd, int x, int y,
      std::int64_t nowMs
  );
  void clear();

  bool pending() const
  {
    return m_pending;
  }
  std::uint32_t activationId() const
  {
    return m_activationId;
  }
  const std::string &phoneId() const
  {
    return m_phoneId;
  }
  int side() const
  {
    return m_side;
  }
  int x() const
  {
    return m_x;
  }
  int y() const
  {
    return m_y;
  }

  PhoneEdgeDwellAction onMotion(double dx, double dy, std::int64_t nowMs);
  PhoneEdgeDwellAction onTick(std::int64_t nowMs);
  PhoneEdgeDwellAction onShift();
  PhoneEdgeDwellAction onCancelInput();
  PhoneEdgeDwellAction onDeactivated(std::uint32_t activationId);

private:
  double outwardDelta(double dx, double dy) const;
  double tangentialDelta(double dx, double dy) const;
  PhoneEdgeDwellAction finish(PhoneEdgeDwellAction action);

  bool m_pending = false;
  bool m_dwellShown = false;
  std::uint32_t m_activationId = 0;
  std::string m_phoneId;
  int m_side = 0;
  int m_alongBegin = 0;
  int m_alongEnd = 0;
  int m_x = 0;
  int m_y = 0;
  double m_along = 0;
  double m_offset = 0;
  double m_outward = 0;
  double m_tangential = 0;
  std::int64_t m_startedMs = 0;
};

} // namespace deskflow

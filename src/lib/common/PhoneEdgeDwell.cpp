/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/PhoneEdgeDwell.h"

#include <cmath>

namespace deskflow {

void PhoneEdgeDwellSession::begin(
    std::uint32_t activationId, std::string phoneId, int side, int alongBegin, int alongEnd, int x, int y,
    std::int64_t nowMs
)
{
  m_pending = true;
  m_dwellShown = false;
  m_activationId = activationId;
  m_phoneId = std::move(phoneId);
  m_side = side;
  m_alongBegin = alongBegin;
  m_alongEnd = alongEnd;
  m_x = x;
  m_y = y;
  m_along = (side == 0 || side == 1) ? y : x;
  m_offset = 0;
  m_outward = 0;
  m_tangential = 0;
  m_startedMs = nowMs;
  m_lastDecision = snapshot(PhoneEdgeDwellAction::None);
}

void PhoneEdgeDwellSession::clear()
{
  m_pending = false;
  m_dwellShown = false;
  m_activationId = 0;
  m_phoneId.clear();
}

double PhoneEdgeDwellSession::outwardDelta(double dx, double dy) const
{
  if (m_side == 0) {
    return -dx;
  }
  if (m_side == 1) {
    return dx;
  }
  if (m_side == 2) {
    return -dy;
  }
  return dy;
}

double PhoneEdgeDwellSession::tangentialDelta(double dx, double dy) const
{
  return (m_side == 0 || m_side == 1) ? dy : dx;
}

PhoneEdgeDwellDecision PhoneEdgeDwellSession::snapshot(PhoneEdgeDwellAction action) const
{
  PhoneEdgeDwellDecision decision;
  decision.action = action;
  decision.activationId = m_activationId;
  decision.phoneId = m_phoneId;
  decision.side = m_side;
  decision.alongBegin = m_alongBegin;
  decision.alongEnd = m_alongEnd;
  decision.x = m_x;
  decision.y = m_y;
  return decision;
}

PhoneEdgeDwellDecision PhoneEdgeDwellSession::none() const
{
  return snapshot(PhoneEdgeDwellAction::None);
}

PhoneEdgeDwellDecision PhoneEdgeDwellSession::finish(PhoneEdgeDwellAction action)
{
  m_lastDecision = snapshot(action);
  if (action != PhoneEdgeDwellAction::ShowDwell && action != PhoneEdgeDwellAction::None) {
    clear();
  }
  return m_lastDecision;
}

PhoneEdgeDwellDecision PhoneEdgeDwellSession::onMotion(double dx, double dy, std::int64_t nowMs)
{
  if (!m_pending) {
    return none();
  }
  if (!std::isfinite(dx) || !std::isfinite(dy)) {
    return none();
  }
  const double outward = outwardDelta(dx, dy);
  const double tangential = tangentialDelta(dx, dy);
  m_along += tangential;
  m_tangential += std::abs(tangential);
  if (outward > 0) {
    m_outward += outward;
    m_offset += outward;
  } else if (outward < 0) {
    m_offset += outward;
  }
  if (m_offset <= -kRetreat) {
    return finish(PhoneEdgeDwellAction::Cancel);
  }
  if (m_along < m_alongBegin - kTangentialSlack || m_along > m_alongEnd + kTangentialSlack) {
    return finish(PhoneEdgeDwellAction::Cancel);
  }
  const auto elapsed = nowMs - m_startedMs;
  if (elapsed <= kFastWindowMs && m_outward >= kFastTravel && elapsed > 0) {
    const double speed = m_outward * 1000.0 / static_cast<double>(elapsed);
    if (speed >= kFastSpeed && m_outward > m_tangential) {
      return finish(PhoneEdgeDwellAction::PassThrough);
    }
  }
  if (elapsed > kFastWindowMs && elapsed < kDwellOpenMs && m_outward >= kMediumTravel) {
    return finish(PhoneEdgeDwellAction::PassThrough);
  }
  return onTick(nowMs);
}

PhoneEdgeDwellDecision PhoneEdgeDwellSession::onTick(std::int64_t nowMs)
{
  if (!m_pending) {
    return none();
  }
  const auto elapsed = nowMs - m_startedMs;
  if (elapsed >= kSafetyMs) {
    return finish(PhoneEdgeDwellAction::Cancel);
  }
  if (elapsed >= kDwellOpenMs) {
    return finish(PhoneEdgeDwellAction::OpenPhone);
  }
  if (!m_dwellShown && elapsed >= kDwellIndicatorMs) {
    m_dwellShown = true;
    return finish(PhoneEdgeDwellAction::ShowDwell);
  }
  return none();
}

PhoneEdgeDwellDecision PhoneEdgeDwellSession::onShift()
{
  if (!m_pending) {
    return none();
  }
  return finish(PhoneEdgeDwellAction::PassThrough);
}

PhoneEdgeDwellDecision PhoneEdgeDwellSession::onCancelInput()
{
  if (!m_pending) {
    return none();
  }
  return finish(PhoneEdgeDwellAction::Cancel);
}

PhoneEdgeDwellDecision PhoneEdgeDwellSession::onDeactivated(std::uint32_t activationId)
{
  if (!m_pending || activationId != m_activationId) {
    return none();
  }
  return finish(PhoneEdgeDwellAction::Cancel);
}

} // namespace deskflow

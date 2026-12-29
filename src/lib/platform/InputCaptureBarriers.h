/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "common/PhoneEdgeLink.h"
#include "deskflow/MonitorGeometry.h"

#include <vector>

namespace deskflow {

inline bool sameSwitchEdges(const std::vector<EdgeSpan> &left, const std::vector<EdgeSpan> &right)
{
  if (left.size() != right.size()) {
    return false;
  }
  for (size_t index = 0; index < left.size(); ++index) {
    const auto &a = left[index];
    const auto &b = right[index];
    if (a.side != b.side || a.position != b.position || a.begin != b.begin || a.end != b.end || a.inner != b.inner) {
      return false;
    }
  }
  return true;
}

//! True when Wayland input-capture barriers must be applied again.
/*!
An enabled GNOME session rejects SetPointerBarriers and recreates the capture
session, which shows the Share authorization dialog. Republishing the same
switch-edge and phone-edge geometry must therefore leave the live barriers alone.
*/
inline bool inputCaptureBarriersNeedRebuild(
    bool applied, const std::vector<EdgeSpan> &requestedSwitch, const std::vector<EdgeSpan> &appliedSwitch,
    const std::vector<PhonePortalEdge> &requestedPhones, const std::vector<PhonePortalEdge> &appliedPhones
)
{
  if (!applied) {
    return true;
  }
  return !sameSwitchEdges(requestedSwitch, appliedSwitch) || !samePhoneBarrierGeometry(requestedPhones, appliedPhones);
}

} // namespace deskflow

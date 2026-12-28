/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/PhoneEdgeLink.h"

#include <cstdlib>

namespace deskflow {

namespace {

bool sideIsVertical(int side)
{
  return side == 0 || side == 1;
}

} // namespace

QString encodePhoneEdges(const std::vector<PhonePortalEdge> &edges)
{
  QStringList parts;
  for (const auto &edge : edges) {
    if (edge.phoneId.isEmpty() || edge.side < 0 || edge.side > 3 || edge.end < edge.begin) {
      continue;
    }
    auto id = edge.phoneId;
    id.replace(QLatin1Char(','), QLatin1Char('_'));
    id.replace(QLatin1Char(';'), QLatin1Char('_'));
    id.replace(QLatin1Char('='), QLatin1Char('_'));
    parts.append(
        QStringLiteral("%1,%2,%3,%4,%5").arg(id).arg(edge.side).arg(edge.position).arg(edge.begin).arg(edge.end)
    );
  }
  return parts.join(QLatin1Char(';'));
}

std::vector<PhonePortalEdge> decodePhoneEdges(const QString &payload)
{
  std::vector<PhonePortalEdge> edges;
  if (payload.trimmed().isEmpty()) {
    return edges;
  }
  const auto rows = payload.split(QLatin1Char(';'), Qt::SkipEmptyParts);
  for (const auto &row : rows) {
    const auto fields = row.split(QLatin1Char(','));
    if (fields.size() != 5) {
      continue;
    }
    bool sideOk = false;
    bool positionOk = false;
    bool beginOk = false;
    bool endOk = false;
    PhonePortalEdge edge;
    edge.phoneId = fields.at(0).trimmed();
    edge.side = fields.at(1).toInt(&sideOk);
    edge.position = fields.at(2).toInt(&positionOk);
    edge.begin = fields.at(3).toInt(&beginOk);
    edge.end = fields.at(4).toInt(&endOk);
    if (edge.phoneId.isEmpty() || !sideOk || !positionOk || !beginOk || !endOk || edge.side < 0 || edge.side > 3 ||
        edge.end < edge.begin) {
      continue;
    }
    edges.push_back(edge);
  }
  return edges;
}

QString encodePhoneHit(const PhonePortalHit &hit)
{
  auto id = hit.phoneId;
  id.replace(QLatin1Char(','), QLatin1Char('_'));
  id.replace(QLatin1Char('='), QLatin1Char('_'));
  return QStringLiteral("%1,%2,%3,%4").arg(id).arg(hit.x).arg(hit.y).arg(hit.side);
}

std::optional<PhonePortalHit> decodePhoneHit(const QString &payload)
{
  const auto fields = payload.split(QLatin1Char(','));
  if (fields.size() != 4) {
    return std::nullopt;
  }
  bool xOk = false;
  bool yOk = false;
  bool sideOk = false;
  PhonePortalHit hit;
  hit.phoneId = fields.at(0).trimmed();
  hit.x = fields.at(1).toInt(&xOk);
  hit.y = fields.at(2).toInt(&yOk);
  hit.side = fields.at(3).toInt(&sideOk);
  if (hit.phoneId.isEmpty() || !xOk || !yOk || !sideOk || hit.side < 0 || hit.side > 3) {
    return std::nullopt;
  }
  return hit;
}

bool phoneEdgeContains(const PhonePortalEdge &edge, int x, int y, int tolerance)
{
  if (edge.end < edge.begin || tolerance < 0) {
    return false;
  }
  if (sideIsVertical(edge.side)) {
    return std::abs(x - edge.position) <= tolerance && y >= edge.begin && y <= edge.end;
  }
  return std::abs(y - edge.position) <= tolerance && x >= edge.begin && x <= edge.end;
}

bool usesPortalPhoneEdges(const QString &platformName)
{
  return platformName.trimmed().toLower().startsWith(QLatin1String("wayland"));
}

PhoneEdgeHub &PhoneEdgeHub::instance()
{
  static PhoneEdgeHub hub;
  return hub;
}

void PhoneEdgeHub::setEdges(std::vector<PhonePortalEdge> edges)
{
  std::function<void()> changed;
  {
    std::lock_guard lock(m_mutex);
    if (edges.size() == m_edges.size()) {
      bool same = true;
      for (size_t index = 0; index < edges.size(); ++index) {
        const auto &left = edges[index];
        const auto &right = m_edges[index];
        if (left.phoneId != right.phoneId || left.side != right.side || left.position != right.position ||
            left.begin != right.begin || left.end != right.end) {
          same = false;
          break;
        }
      }
      if (same) {
        return;
      }
    }
    m_edges = std::move(edges);
    changed = m_changed;
  }
  if (changed) {
    changed();
  }
}

std::vector<PhonePortalEdge> PhoneEdgeHub::edges() const
{
  std::lock_guard lock(m_mutex);
  return m_edges;
}

void PhoneEdgeHub::setChangedHandler(std::function<void()> handler)
{
  std::lock_guard lock(m_mutex);
  m_changed = std::move(handler);
}

void PhoneEdgeHub::setHitHandler(std::function<void(const PhonePortalHit &)> handler)
{
  std::lock_guard lock(m_mutex);
  m_hit = std::move(handler);
}

void PhoneEdgeHub::notifyHit(const PhonePortalHit &hit)
{
  std::function<void(const PhonePortalHit &)> handler;
  {
    std::lock_guard lock(m_mutex);
    handler = m_hit;
  }
  if (handler) {
    handler(hit);
  }
}

} // namespace deskflow

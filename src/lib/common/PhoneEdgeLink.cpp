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

QString sanitizeToken(QString value)
{
  value.replace(QLatin1Char(','), QLatin1Char('_'));
  value.replace(QLatin1Char(';'), QLatin1Char('_'));
  value.replace(QLatin1Char('='), QLatin1Char('_'));
  return value;
}

bool sameBarrierGeometry(const PhonePortalEdge &left, const PhonePortalEdge &right)
{
  return left.phoneId == right.phoneId && left.side == right.side && left.position == right.position &&
         left.begin == right.begin && left.end == right.end &&
         left.bridgeTarget.isEmpty() == right.bridgeTarget.isEmpty();
}

bool sameRuntimeState(const PhonePortalEdge &left, const PhonePortalEdge &right)
{
  return left.visible == right.visible && left.pinned == right.pinned && left.bridgeTarget == right.bridgeTarget;
}

bool samePhones(const std::vector<PhoneLayoutRect> &left, const std::vector<PhoneLayoutRect> &right)
{
  if (left.size() != right.size()) {
    return false;
  }
  for (size_t index = 0; index < left.size(); ++index) {
    const auto &a = left[index];
    const auto &b = right[index];
    if (a.phoneId != b.phoneId || a.x != b.x || a.y != b.y || a.width != b.width || a.height != b.height) {
      return false;
    }
  }
  return true;
}

} // namespace

QString encodePhoneEdges(const std::vector<PhonePortalEdge> &edges)
{
  QStringList parts;
  for (const auto &edge : edges) {
    if (edge.phoneId.isEmpty() || edge.side < 0 || edge.side > 3 || edge.end < edge.begin) {
      continue;
    }
    parts.append(QStringLiteral("%1,%2,%3,%4,%5,%6,%7,%8")
                     .arg(sanitizeToken(edge.phoneId))
                     .arg(edge.side)
                     .arg(edge.position)
                     .arg(edge.begin)
                     .arg(edge.end)
                     .arg(sanitizeToken(edge.bridgeTarget))
                     .arg(edge.visible ? 1 : 0)
                     .arg(edge.pinned ? 1 : 0));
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
    if (fields.size() != 5 && fields.size() != 8) {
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
    if (fields.size() == 8) {
      edge.bridgeTarget = fields.at(5).trimmed();
      edge.visible = fields.at(6).toInt() != 0;
      edge.pinned = fields.at(7).toInt() != 0;
    }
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
  return QStringLiteral("%1,%2,%3,%4").arg(sanitizeToken(hit.phoneId)).arg(hit.x).arg(hit.y).arg(hit.side);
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

QString encodePhoneLayout(const std::vector<PhoneLayoutRect> &phones)
{
  QStringList parts;
  for (const auto &phone : phones) {
    if (phone.phoneId.isEmpty() || phone.width < 1 || phone.height < 1) {
      continue;
    }
    parts.append(QStringLiteral("%1,%2,%3,%4,%5")
                     .arg(sanitizeToken(phone.phoneId))
                     .arg(phone.x)
                     .arg(phone.y)
                     .arg(phone.width)
                     .arg(phone.height));
  }
  return parts.join(QLatin1Char(';'));
}

std::vector<PhoneLayoutRect> decodePhoneLayout(const QString &payload)
{
  std::vector<PhoneLayoutRect> phones;
  if (payload.trimmed().isEmpty()) {
    return phones;
  }
  const auto rows = payload.split(QLatin1Char(';'), Qt::SkipEmptyParts);
  for (const auto &row : rows) {
    const auto fields = row.split(QLatin1Char(','));
    if (fields.size() != 5) {
      continue;
    }
    bool xOk = false;
    bool yOk = false;
    bool wOk = false;
    bool hOk = false;
    PhoneLayoutRect phone;
    phone.phoneId = fields.at(0).trimmed();
    phone.x = fields.at(1).toInt(&xOk);
    phone.y = fields.at(2).toInt(&yOk);
    phone.width = fields.at(3).toInt(&wOk);
    phone.height = fields.at(4).toInt(&hOk);
    if (phone.phoneId.isEmpty() || !xOk || !yOk || !wOk || !hOk || phone.width < 1 || phone.height < 1) {
      continue;
    }
    phones.push_back(phone);
  }
  return phones;
}

QString encodePhonePass(const QString &phoneId, int x, int y)
{
  return QStringLiteral("%1,%2,%3").arg(sanitizeToken(phoneId)).arg(x).arg(y);
}

bool decodePhonePass(const QString &payload, QString &phoneId, int &x, int &y)
{
  const auto fields = payload.split(QLatin1Char(','));
  if (fields.size() != 3) {
    return false;
  }
  bool xOk = false;
  bool yOk = false;
  phoneId = fields.at(0).trimmed();
  x = fields.at(1).toInt(&xOk);
  y = fields.at(2).toInt(&yOk);
  return !phoneId.isEmpty() && xOk && yOk;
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

bool samePhoneBarrierGeometry(const std::vector<PhonePortalEdge> &left, const std::vector<PhonePortalEdge> &right)
{
  if (left.size() != right.size()) {
    return false;
  }
  for (size_t index = 0; index < left.size(); ++index) {
    if (!sameBarrierGeometry(left[index], right[index])) {
      return false;
    }
  }
  return true;
}

PhoneEdgeHub &PhoneEdgeHub::instance()
{
  static PhoneEdgeHub hub;
  return hub;
}

void PhoneEdgeHub::notifyChanged()
{
  std::function<void()> changed;
  std::vector<std::function<void()>> extra;
  {
    std::lock_guard lock(m_mutex);
    changed = m_changed;
    extra = m_extraChanged;
  }
  if (changed) {
    changed();
  }
  for (const auto &handler : extra) {
    if (handler) {
      handler();
    }
  }
}

void PhoneEdgeHub::setEdges(std::vector<PhonePortalEdge> edges)
{
  bool geometryChanged = false;
  {
    std::lock_guard lock(m_mutex);
    geometryChanged = !samePhoneBarrierGeometry(edges, m_edges);
    if (!geometryChanged) {
      bool runtimeChanged = edges.size() != m_edges.size();
      if (!runtimeChanged) {
        for (size_t index = 0; index < edges.size(); ++index) {
          if (!sameRuntimeState(edges[index], m_edges[index])) {
            runtimeChanged = true;
            break;
          }
        }
      }
      if (!runtimeChanged) {
        return;
      }
    }
    m_edges = std::move(edges);
  }
  if (geometryChanged) {
    notifyChanged();
  }
}

std::vector<PhonePortalEdge> PhoneEdgeHub::edges() const
{
  std::lock_guard lock(m_mutex);
  return m_edges;
}

void PhoneEdgeHub::setPhones(std::vector<PhoneLayoutRect> phones)
{
  {
    std::lock_guard lock(m_mutex);
    if (samePhones(phones, m_phones)) {
      return;
    }
    m_phones = std::move(phones);
  }
  notifyChanged();
}

std::vector<PhoneLayoutRect> PhoneEdgeHub::phones() const
{
  std::lock_guard lock(m_mutex);
  return m_phones;
}

void PhoneEdgeHub::setChangedHandler(std::function<void()> handler)
{
  std::lock_guard lock(m_mutex);
  m_changed = std::move(handler);
}

void PhoneEdgeHub::addChangedHandler(std::function<void()> handler)
{
  std::lock_guard lock(m_mutex);
  m_extraChanged.push_back(std::move(handler));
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

void PhoneEdgeHub::setPassHandler(std::function<void(int, int)> handler)
{
  std::lock_guard lock(m_mutex);
  m_pass = std::move(handler);
}

void PhoneEdgeHub::notifyPass(int x, int y)
{
  notifyPass({}, x, y);
}

void PhoneEdgeHub::setPassPhoneHandler(std::function<void(const QString &, int, int)> handler)
{
  std::lock_guard lock(m_mutex);
  m_passPhone = std::move(handler);
}

void PhoneEdgeHub::notifyPass(const QString &phoneId, int x, int y)
{
  std::function<void(int, int)> handler;
  std::function<void(const QString &, int, int)> phoneHandler;
  {
    std::lock_guard lock(m_mutex);
    handler = m_pass;
    phoneHandler = m_passPhone;
  }
  if (phoneHandler) {
    phoneHandler(phoneId, x, y);
  } else if (handler) {
    handler(x, y);
  }
}

void PhoneEdgeHub::setIndicatorHandler(std::function<void(const QString &, int, const QString &)> handler)
{
  std::lock_guard lock(m_mutex);
  m_indicator = std::move(handler);
}

void PhoneEdgeHub::notifyIndicator(const QString &phoneId, int side, const QString &mode)
{
  std::function<void(const QString &, int, const QString &)> handler;
  {
    std::lock_guard lock(m_mutex);
    handler = m_indicator;
  }
  if (handler) {
    handler(phoneId, side, mode);
  }
}

void PhoneEdgeHub::setShiftQuery(std::function<bool()> query)
{
  std::lock_guard lock(m_mutex);
  m_shiftQuery = std::move(query);
}

bool PhoneEdgeHub::shiftHeld() const
{
  std::function<bool()> query;
  {
    std::lock_guard lock(m_mutex);
    query = m_shiftQuery;
  }
  return query ? query() : false;
}

} // namespace deskflow

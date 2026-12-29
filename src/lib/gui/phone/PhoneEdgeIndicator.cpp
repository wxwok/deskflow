/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/phone/PhoneEdgeIndicator.h"

#include <QPainter>
#include <QTimer>

#include <algorithm>

namespace deskflow::phone {

PhoneEdgeIndicator::PhoneEdgeIndicator(QWidget *parent) : QWidget(parent)
{
  setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus);
  setAttribute(Qt::WA_ShowWithoutActivating, true);
  setAttribute(Qt::WA_TransparentForMouseEvents, true);
  setAttribute(Qt::WA_TranslucentBackground, true);
  setFocusPolicy(Qt::NoFocus);
  m_timer = new QTimer(this);
  m_timer->setInterval(33);
  connect(m_timer, &QTimer::timeout, this, [this]() {
    m_phase = (m_phase + 1) % 60;
    update();
  });
}

void PhoneEdgeIndicator::showIndicator(const QRect &geometry, int side, const QString &mode)
{
  m_side = side;
  m_mode = mode;
  if (geometry.isValid()) {
    setGeometry(geometry);
  }
  show();
  raise();
  if (!m_timer->isActive()) {
    m_timer->start();
  }
}

void PhoneEdgeIndicator::hideIndicator()
{
  m_timer->stop();
  hide();
}

bool PhoneEdgeIndicator::animating() const
{
  return m_timer != nullptr && m_timer->isActive() && isVisible();
}

void PhoneEdgeIndicator::paintEvent(QPaintEvent *)
{
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);
  const bool loading = m_mode == QLatin1String("loading");
  const int pulse = loading ? (m_phase < 30 ? m_phase : 60 - m_phase) : std::min(m_phase, 30);
  const int alpha = loading ? 90 + pulse * 5 : 50 + pulse * 3;
  QColor fill = loading ? QColor(255, 140, 40, std::min(255, alpha)) : QColor(80, 170, 255, std::min(220, alpha));
  painter.fillRect(rect(), fill);
  const int span = (m_side == 0 || m_side == 1) ? height() : width();
  const int travel = std::max(8, span / 4);
  const int pos = span <= 0 ? 0 : (m_phase * std::max(1, span)) / 60;
  painter.fillRect(
      (m_side == 0 || m_side == 1) ? QRect(0, pos, width(), travel) : QRect(pos, 0, travel, height()),
      QColor(255, 255, 255, loading ? 180 : 120)
  );
}

QRect phoneEdgeIndicatorRect(int side, int edgePosition, int alongBegin, int alongEnd, int thickness)
{
  const int along = std::max(1, alongEnd - alongBegin);
  const int thick = std::max(1, thickness);
  if (side == 0) {
    return {edgePosition, alongBegin, thick, along};
  }
  if (side == 1) {
    return {edgePosition - thick + 1, alongBegin, thick, along};
  }
  if (side == 2) {
    return {alongBegin, edgePosition, along, thick};
  }
  return {alongBegin, edgePosition - thick + 1, along, thick};
}

} // namespace deskflow::phone

/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/phone/PhoneEdgeIndicator.h"

#include "gui/phone/PhoneTypes.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>

#include <algorithm>

namespace deskflow::phone {

PhoneEdgeIndicator::PhoneEdgeIndicator(QWidget *parent) : QWidget(parent)
{
  setObjectName(QStringLiteral("phone-edge-indicator"));
  setWindowFlags(
      Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::WindowDoesNotAcceptFocus |
      Qt::WindowTransparentForInput | Qt::X11BypassWindowManagerHint
  );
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
  m_mode = mode.isEmpty() ? QStringLiteral("idle") : mode;
  if (geometry.isValid()) {
    setGeometry(geometry);
  }
  show();
  raise();
  const bool animate = m_mode == QLatin1String("dwell") || m_mode == QLatin1String("loading");
  if (animate) {
    if (!m_timer->isActive()) {
      m_timer->start();
    }
  } else {
    m_timer->stop();
    m_phase = 0;
  }
  update();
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
  const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
  const qreal radius = std::min(bounds.width(), bounds.height()) / 2.0;
  QPainterPath capsule;
  capsule.addRoundedRect(bounds, radius, radius);

  const bool loading = m_mode == QLatin1String("loading");
  const bool dwell = m_mode == QLatin1String("dwell");
  const int pulse = (m_phase < 30 ? m_phase : 60 - m_phase);
  QColor glow;
  QColor start;
  QColor end;
  if (loading) {
    glow = QColor(255, 150, 50, 70 + pulse * 3);
    start = QColor(255, 120, 40, 210);
    end = QColor(255, 210, 90, 230);
  } else if (dwell) {
    glow = QColor(255, 176, 64, 80 + pulse * 2);
    start = QColor(255, 150, 50, 200);
    end = QColor(255, 210, 120, 220);
  } else {
    glow = QColor(40, 190, 190, 55);
    start = QColor(50, 190, 195, 120);
    end = QColor(90, 220, 210, 150);
  }

  painter.fillPath(capsule, glow);
  QLinearGradient gradient(
      (m_side == 0 || m_side == 1) ? QPointF(bounds.left(), bounds.top()) : QPointF(bounds.left(), bounds.center().y()),
      (m_side == 0 || m_side == 1) ? QPointF(bounds.left(), bounds.bottom())
                                   : QPointF(bounds.right(), bounds.center().y())
  );
  gradient.setColorAt(0.0, start);
  gradient.setColorAt(1.0, end);
  painter.fillPath(capsule, gradient);

  if (dwell || loading) {
    const int span = (m_side == 0 || m_side == 1) ? height() : width();
    const int travel = std::max(8, span / 4);
    const int pos = span <= 0 ? 0 : (m_phase * std::max(1, span)) / 60;
    QPainterPath highlight;
    const QRectF scan =
        (m_side == 0 || m_side == 1) ? QRectF(0, pos, width(), travel) : QRectF(pos, 0, travel, height());
    highlight.addRoundedRect(scan.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    painter.fillPath(highlight.intersected(capsule), QColor(255, 255, 255, loading ? 170 : 120));
  }
}

QRect phoneEdgeIndicatorRect(int side, int edgePosition, int alongBegin, int alongEnd, int thickness)
{
  const int along = std::max(1, alongEnd - alongBegin);
  const int thick = std::max(1, thickness > 0 ? thickness : phoneHotEdgeBarThickness());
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

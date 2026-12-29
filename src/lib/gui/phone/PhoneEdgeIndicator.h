/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QRect>
#include <QString>
#include <QWidget>

class QTimer;

namespace deskflow::phone {

//! Borderless hot-edge bar used while a phone is dwelling or connecting.
class PhoneEdgeIndicator : public QWidget
{
  Q_OBJECT

public:
  explicit PhoneEdgeIndicator(QWidget *parent = nullptr);

  void showIndicator(const QRect &geometry, int side, const QString &mode);
  void hideIndicator();
  QString mode() const
  {
    return m_mode;
  }
  int side() const
  {
    return m_side;
  }
  bool animating() const;

protected:
  void paintEvent(QPaintEvent *event) override;

private:
  QTimer *m_timer = nullptr;
  QString m_mode;
  int m_side = 0;
  int m_phase = 0;
};

//! 8px bar along a hot-edge segment. Side is 0 left, 1 right, 2 top, 3 bottom.
QRect phoneEdgeIndicatorRect(int side, int edgePosition, int alongBegin, int alongEnd, int thickness = 8);

} // namespace deskflow::phone

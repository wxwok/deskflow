/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "deskflow/MonitorSnap.h"
#include "gui/config/LayoutClients.h"
#include "gui/config/ServerConfig.h"
#include "gui/phone/PhoneTypes.h"

#include <QList>
#include <QPoint>
#include <QRect>
#include <QSet>
#include <QWidget>

#include <cstdint>
#include <vector>

class QCheckBox;
class QLabel;
class QPainter;
class QPushButton;
class QSpinBox;
class QToolButton;
class QVBoxLayout;

//! Drag computers so their monitors share one virtual desktop.
class MonitorLayoutWidget : public QWidget
{
  Q_OBJECT

public:
  explicit MonitorLayoutWidget(ServerConfig &config, QWidget *parent = nullptr);

  void reloadFromConfig();
  void reloadDiscovery();
  void setPhoneLayouts(const QList<deskflow::phone::PhoneLayoutItem> &phones);
  void setPhoneStatus(const QString &status);
  QWidget *phonePanel();
  void applyReportedGeometry(const QString &computer, const QString &body);
  const QList<LayoutComputer> &layout() const
  {
    return m_layout;
  }

  //! True when an external section: layout has moved and Save has not written it yet.
  bool hasPendingLayoutWrite() const
  {
    return m_pendingLayoutWrite;
  }

  //! Write a pending external layout. No-op when there is nothing pending.
  bool commitPendingLayout();

  //! Widget-space center of a placed computer's first monitor. Null when it is not placed.
  QPoint placedComputerCenter(const QString &name) const;

  //! Idle roster row for a stacked computer, in widget coordinates. Invalid when it is not shown.
  QRect stackRosterChip(const QString &name) const;

  //! Widget rectangle of a placed computer's largest monitor. Invalid when it is not placed.
  QRect placedMonitorRect(const QString &name) const;

  //! Widget rectangle of a placed phone. Invalid when that phone is not on the canvas.
  QRect placedPhoneRect(const QString &id) const;

  //! Hover card for a stacked computer. Invalid unless that stack is fanned open.
  QRect stackFanCard(const QString &name) const;

  //! Lock icon on one monitor of a client that can be grouped or separated. Invalid when that client has no icon.
  QRect lockIconRect(const QString &computer, int monitorIndex) const;

  //! Hover text for that client's lock icon. Empty when the client has no icon.
  QString lockIconToolTip(const QString &computer) const;

  //! Point size used by the Monitor layout page. Other pages are unchanged.
  int layoutFontPointSize() const
  {
    return m_fontSize;
  }

Q_SIGNALS:
  void layoutChanged();
  //! The internal monitor layout was committed to the general config and the caller's ServerConfig.
  void authoritativeLayoutChanged();
  //! A placed computer was enabled or disabled. Phone edges follow switch participation.
  void participationChanged();
  void phoneMoved(const QString &id, int originX, int originY);
  void unregisterPhoneRequested(const QString &id);
  void renamePhoneRequested(const QString &id);

protected:
  void paintEvent(QPaintEvent *event) override;
  void mousePressEvent(QMouseEvent *event) override;
  void mouseDoubleClickEvent(QMouseEvent *event) override;
  void mouseMoveEvent(QMouseEvent *event) override;
  void mouseReleaseEvent(QMouseEvent *event) override;
  void keyPressEvent(QKeyEvent *event) override;
  void leaveEvent(QEvent *event) override;
  bool eventFilter(QObject *watched, QEvent *event) override;
  bool event(QEvent *event) override;

private:
  struct Transform
  {
    double scale = 1.0;
    double originX = 0.0;
    double originY = 0.0;
  };

  LayoutMonitor defaultMonitor(const QString &name) const;
  Transform viewTransform() const;
  int computerAt(const QPointF &widgetPoint, bool includeServer) const;
  int snapThreshold(const Transform &transform) const;
  void moveComputer(int index, int originX, int originY, bool enableSnap);
  void moveMonitor(int computerIndex, int monitorIndex, int placeX, int placeY, bool enableSnap);
  int monitorIndexAt(int computerIndex, const QPointF &widgetPoint) const;
  bool showsLockIcon(int computerIndex) const;
  QRect paintedMonitorRect(int computerIndex, int monitorIndex) const;
  int lockIconComputerAt(const QPointF &widgetPoint) const;
  void toggleSeparate(int computerIndex);
  void applyLayoutFont();
  void syncOriginFields();
  void nudge(int dx, int dy, bool enableSnap);
  void store();
  void reloadReported();
  QList<LayoutMonitor> parseMonitors(const QString &body) const;
  void ensureGridComputers();
  void updateHint();
  void refreshDiscovery();
  void refreshParticipation();
  void addDiscovered(const QString &name);
  void toggleParticipation();
  QString participationError(deskflow::LayoutWriteError error) const;
  enum class StackMove
  {
    Front,
    Up,
    Down,
    Back
  };
  QList<int> overlapGroup(int index) const;
  QList<int> stackOrder(const QList<int> &group) const;
  QList<int> paintOrder() const;
  bool fullyCovered(int index) const;
  void raiseIfOverlapping(int index);
  void restack(StackMove move);
  void updateStackButtons();
  void showStackMenu(const QPoint &globalPos);
  void updateFan(const QPointF &widgetPoint);
  QRect fanCardRect(int index) const;
  void paintFanCard(QPainter *painter, int index) const;
  void paintStackNames(QPainter *painter, const Transform &transform);
  bool isExternal() const;
  std::vector<deskflow::SnapRect> rectsFor(int index, int originX, int originY) const;
  QPointF mapLayout(const Transform &transform, int32_t x, int32_t y) const;
  QRect paintRect(const Transform &transform, const QRect &layoutRect) const;
  int phoneAt(const QPointF &widgetPoint) const;
  void moveSelectedPhone(int originX, int originY, bool enableSnap, bool commit);
  void commitPhoneMove();
  void paintPhones(QPainter *painter, const Transform &transform) const;
  void paintPhoneHotEdges(QPainter *painter, const Transform &transform) const;
  void ensurePhoneChrome();

  ServerConfig &m_config;
  QList<LayoutComputer> m_layout;
  QList<LayoutComputer> m_committedLayout;
  bool m_pendingLayoutWrite = false;
  QSet<QString> m_reported;
  QString m_serverName;
  QWidget *m_controls = nullptr;
  QCheckBox *m_enabled = nullptr;
  QSpinBox *m_snap = nullptr;
  QSpinBox *m_fontSizeBox = nullptr;
  int m_snapPixels = deskflow::kDefaultSnapScreenPixels;
  int m_fontSize = 14;
  QLabel *m_hint = nullptr;
  QToolButton *m_help = nullptr;
  QLabel *m_discoveryLabel = nullptr;
  QLabel *m_status = nullptr;
  QLabel *m_phoneStatus = nullptr;
  QWidget *m_phonePanel = nullptr;
  QWidget *m_discoveryHost = nullptr;
  QVBoxLayout *m_discoveryLayout = nullptr;
  QPushButton *m_participation = nullptr;
  QPushButton *m_stackFront = nullptr;
  QPushButton *m_stackUp = nullptr;
  QPushButton *m_stackDown = nullptr;
  QPushButton *m_stackBack = nullptr;
  QLabel *m_originLabel = nullptr;
  struct NameChip
  {
    int index = -1;
    QRect rect;
  };
  QList<NameChip> m_nameChips;
  //! A computer in the stack currently fanned open, or -1. Cards stay on that screen.
  int m_fanGroup = -1;
  bool m_reloading = false;
  QSpinBox *m_originX = nullptr;
  QSpinBox *m_originY = nullptr;
  int m_dragIndex = -1;
  int m_dragMonitor = -1;
  int m_selected = -1;
  int m_selectedMonitor = -1;
  QList<deskflow::phone::PhoneLayoutItem> m_phones;
  QString m_selectedPhone;
  int m_phoneDrag = -1;
  double m_phoneFreeX = 0.0;
  double m_phoneFreeY = 0.0;
  double m_freeX = 0.0;
  double m_freeY = 0.0;
  QPointF m_dragLast;
  bool m_updatingOrigin = false;
  std::vector<deskflow::SnapGuide> m_guides;
};

/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "deskflow/MonitorSnap.h"
#include "gui/config/LayoutClients.h"
#include "gui/config/ServerConfig.h"
#include "gui/layout/LayoutSelection.h"
#include "gui/layout/LayoutUndoStack.h"
#include "gui/layout/LayoutWorkspaceModel.h"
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
class QSplitter;
class QTimer;
class QToolButton;
class QVBoxLayout;
class ScreenActionPanel;
class ScreenListPanel;
class ScreenPropertyPanel;

//! Drag computers so their monitors share one virtual desktop.
class MonitorLayoutWidget : public QWidget
{
  Q_OBJECT

public:
  explicit MonitorLayoutWidget(ServerConfig &config, QWidget *parent = nullptr);

  void reloadFromConfig();
  void reloadDiscovery();
  void setPhoneLayouts(const QList<deskflow::phone::PhoneLayoutItem> &phones);
  void setPhoneDevices(const QList<deskflow::gui::PhoneWorkspaceDevice> &devices);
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

  //! Snap guides from the current computer or monitor drag.
  int snapGuideCount() const
  {
    return static_cast<int>(m_guides.size());
  }

  //! Persistent contact edges between computers and placed phones.
  std::vector<deskflow::SwitchSegment> contactEdges() const;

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

  deskflow::gui::LayoutSelection currentSelection() const
  {
    return m_selection;
  }

  ScreenListPanel *screenListPanel() const
  {
    return m_screenList;
  }

  ScreenPropertyPanel *screenPropertyPanel() const
  {
    return m_propertyPanel;
  }

  ScreenActionPanel *screenActionPanel() const
  {
    return m_actionPanel;
  }

  void selectItem(const deskflow::gui::LayoutSelection &selection, bool focusCanvas);
  void undoLayout();
  void redoLayout();
  bool canUndoLayout() const;
  bool canRedoLayout() const;
  void fitAllScreens();
  void focusSelection(bool pulse);
  QList<deskflow::gui::PhoneWorkspaceDevice> phoneDevices() const
  {
    return m_phoneDevices;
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
  void selectionChanged(const deskflow::gui::LayoutSelection &selection);
  void registerPhoneRequested(const QString &id);
  void placePhoneRequested(const QString &id);
  void removePhoneFromLayoutRequested(const QString &id);
  void showHidePhoneRequested(const QString &id);
  void openPhoneControlsRequested(const QString &id);
  void openPhoneAppsRequested(const QString &id);
  void openPhoneClipboardRequested(const QString &id);
  void pinPhoneRequested(const QString &id);
  void phoneRenamed(const QString &id, const QString &name);
  void phoneHideModeChanged(const QString &id, const QString &mode, int delayMs);
  void androidPhonesToggled(bool enabled);
  void pairWirelessRequested();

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
  void resizeEvent(QResizeEvent *event) override;
  void showEvent(QShowEvent *event) override;

private:
  struct Transform
  {
    double scale = 1.0;
    double originX = 0.0;
    double originY = 0.0;
  };

  LayoutMonitor defaultMonitor(const QString &name) const;
  Transform viewTransform() const;
  QRect canvasRect() const;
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
  void applyPropertyOrigin(int x, int y, bool commit);
  void applyPropertyZOrder(int z, bool commit);
  void finishPropertyEditingWithoutCommit();
  void commitPendingPropertyEdit();
  std::vector<deskflow::SnapRect> contactRects() const;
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
  void paintPulse(QPainter *painter, const Transform &transform) const;
  void ensurePhoneChrome();
  void setupWorkspace();
  void restoreSplitterSizes();
  void persistSplitterSizes();
  void rebuildWorkspaceModel();
  void refreshWorkspace();
  void applyCanvasSelection();
  void emitSelectionChanged();
  deskflow::gui::LayoutUndoSnapshot captureSnapshot(const QString &label) const;
  void applySnapshot(const deskflow::gui::LayoutUndoSnapshot &snapshot);
  void recordUndo(const QString &label);
  void beginGesture();
  void endGesture(const QString &label);
  QString switchEdgesSummary(const QString &computer) const;
  QString hoverEdgeToolTip(const QPoint &widgetPoint) const;
  void snapSelectionToNeighbor();
  int computerIndexByName(const QString &name) const;
  bool canvasContains(const QPointF &widgetPoint) const;

  ServerConfig &m_config;
  QList<LayoutComputer> m_layout;
  QList<LayoutComputer> m_committedLayout;
  bool m_pendingLayoutWrite = false;
  QSet<QString> m_reported;
  QString m_serverName;
  QWidget *m_controls = nullptr;
  QCheckBox *m_enabled = nullptr;
  QCheckBox *m_androidEnabled = nullptr;
  QPushButton *m_pairWireless = nullptr;
  QPushButton *m_undoButton = nullptr;
  QPushButton *m_redoButton = nullptr;
  QPushButton *m_fitAll = nullptr;
  QSpinBox *m_snap = nullptr;
  QSpinBox *m_fontSizeBox = nullptr;
  int m_snapPixels = deskflow::kDefaultSnapScreenPixels;
  int m_fontSize = 14;
  QLabel *m_hint = nullptr;
  QToolButton *m_help = nullptr;
  QLabel *m_status = nullptr;
  QLabel *m_phoneStatus = nullptr;
  QWidget *m_phonePanel = nullptr;
  QSplitter *m_splitter = nullptr;
  QSplitter *m_inspectorSplitter = nullptr;
  QWidget *m_canvasHost = nullptr;
  ScreenListPanel *m_screenList = nullptr;
  ScreenPropertyPanel *m_propertyPanel = nullptr;
  ScreenActionPanel *m_actionPanel = nullptr;
  deskflow::gui::LayoutWorkspaceModel m_model;
  deskflow::gui::LayoutSelection m_selection;
  deskflow::gui::LayoutUndoStack m_undo;
  deskflow::gui::LayoutUndoSnapshot m_gestureStart;
  bool m_gestureOpen = false;
  bool m_applyingUndo = false;
  QList<deskflow::gui::PhoneWorkspaceDevice> m_phoneDevices;
  struct NameChip
  {
    int index = -1;
    QRect rect;
  };
  QList<NameChip> m_nameChips;
  //! A computer in the stack currently fanned open, or -1. Cards stay on that screen.
  int m_fanGroup = -1;
  bool m_reloading = false;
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
  bool m_syncingWorkspace = false;
  bool m_suppressPropertyCommit = false;
  bool m_propertyEditPending = false;
  QString m_pendingPropertyPhone;
  double m_viewPanX = 0.0;
  double m_viewPanY = 0.0;
  QTimer *m_pulseTimer = nullptr;
  int m_pulseTicks = 0;
  std::vector<deskflow::SnapGuide> m_guides;
};

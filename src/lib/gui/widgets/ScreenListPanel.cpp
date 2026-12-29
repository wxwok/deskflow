/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "gui/widgets/ScreenListPanel.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QScrollBar>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace {

constexpr int kSelectionRole = Qt::UserRole;
constexpr int kKindRole = Qt::UserRole + 1;
constexpr int kMonitorRole = Qt::UserRole + 2;

QString groupTitle(deskflow::gui::LayoutItemKind kind)
{
  switch (kind) {
  case deskflow::gui::LayoutItemKind::ComputerDisplay:
    return QObject::tr("Displays");
  case deskflow::gui::LayoutItemKind::UnplacedComputer:
    return QObject::tr("Unplaced computers");
  case deskflow::gui::LayoutItemKind::RegisteredPhone:
    return QObject::tr("Android phones");
  case deskflow::gui::LayoutItemKind::DiscoveredPhone:
    return QObject::tr("Unregistered phones");
  case deskflow::gui::LayoutItemKind::None:
    break;
  }
  return {};
}

class ScreenListDelegate : public QStyledItemDelegate
{
public:
  using QStyledItemDelegate::QStyledItemDelegate;

  void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
  {
    QStyleOptionViewItem styled = option;
    initStyleOption(&styled, index);
    const bool header = !(index.flags() & Qt::ItemIsSelectable);
    const QPalette &palette = styled.palette;
    QColor background = palette.color(QPalette::Base);
    if (header) {
      background = palette.color(QPalette::AlternateBase);
    } else if (styled.state & QStyle::State_Selected) {
      background = palette.color(QPalette::Highlight);
    } else if (styled.state & QStyle::State_MouseOver) {
      background = palette.color(QPalette::Midlight);
    } else if (groupIndex(index) % 2 == 1) {
      background = palette.color(QPalette::AlternateBase);
    }
    painter->save();
    painter->fillRect(styled.rect, background);
    painter->setPen(palette.color(QPalette::Mid));
    painter->drawLine(styled.rect.bottomLeft(), styled.rect.bottomRight());
    styled.rect.adjust(8, 4, -8, -4);
    styled.backgroundBrush = Qt::NoBrush;
    if (styled.state & QStyle::State_Selected) {
      painter->setPen(palette.color(QPalette::HighlightedText));
    }
    QStyledItemDelegate::paint(painter, styled, index);
    painter->restore();
  }

  QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
  {
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    size.setHeight(size.height() + 8);
    return size;
  }

private:
  static int groupIndex(const QModelIndex &index)
  {
    int count = 0;
    for (int row = index.row() - 1; row >= 0; --row) {
      const QModelIndex previous = index.sibling(row, 0);
      if (!(previous.flags() & Qt::ItemIsSelectable)) {
        break;
      }
      ++count;
    }
    return count;
  }
};

} // namespace

ScreenListPanel::ScreenListPanel(QWidget *parent) : QWidget(parent)
{
  setObjectName(QStringLiteral("screen-list-panel"));
  auto *layout = new QVBoxLayout(this);
  layout->setContentsMargins(8, 8, 8, 8);
  auto *heading = new QLabel(tr("Screens and devices"), this);
  heading->setObjectName(QStringLiteral("screen-list-heading"));
  m_search = new QLineEdit(this);
  m_search->setObjectName(QStringLiteral("screen-list-search"));
  m_search->setPlaceholderText(tr("Search"));
  m_search->setClearButtonEnabled(true);
  m_filter = new QComboBox(this);
  m_filter->setObjectName(QStringLiteral("screen-list-filter"));
  m_filter->addItem(tr("All"), static_cast<int>(deskflow::gui::ScreenListFilter::All));
  m_filter->addItem(tr("Online"), static_cast<int>(deskflow::gui::ScreenListFilter::Online));
  m_filter->addItem(tr("Offline"), static_cast<int>(deskflow::gui::ScreenListFilter::Offline));
  m_filter->addItem(tr("Unplaced"), static_cast<int>(deskflow::gui::ScreenListFilter::Unplaced));
  m_filter->addItem(tr("Phones"), static_cast<int>(deskflow::gui::ScreenListFilter::Phones));
  m_list = new QListWidget(this);
  m_list->setObjectName(QStringLiteral("screen-list"));
  m_list->setSelectionMode(QAbstractItemView::SingleSelection);
  m_list->setUniformItemSizes(false);
  m_list->setMouseTracking(true);
  m_list->setItemDelegate(new ScreenListDelegate(m_list));
  m_list->setAlternatingRowColors(false);
  layout->addWidget(heading);
  layout->addWidget(m_search);
  layout->addWidget(m_filter);
  layout->addWidget(m_list, 1);

  connect(m_search, &QLineEdit::textChanged, this, [this](const QString &) { rebuild(); });
  connect(m_filter, &QComboBox::currentIndexChanged, this, [this](int) { rebuild(); });
  connect(m_list, &QListWidget::currentItemChanged, this, [this](QListWidgetItem *current, QListWidgetItem *) {
    if (m_syncing || current == nullptr || !(current->flags() & Qt::ItemIsSelectable)) {
      return;
    }
    const auto kind = static_cast<deskflow::gui::LayoutItemKind>(current->data(kKindRole).toInt());
    const auto id = current->data(kSelectionRole).toString();
    const int monitor = current->data(kMonitorRole).toInt();
    deskflow::gui::LayoutSelection selection;
    switch (kind) {
    case deskflow::gui::LayoutItemKind::ComputerDisplay:
      selection = deskflow::gui::LayoutSelection::computer(id, monitor);
      break;
    case deskflow::gui::LayoutItemKind::UnplacedComputer:
      selection = deskflow::gui::LayoutSelection::unplacedComputer(id);
      break;
    case deskflow::gui::LayoutItemKind::RegisteredPhone:
      selection = deskflow::gui::LayoutSelection::registeredPhone(id);
      break;
    case deskflow::gui::LayoutItemKind::DiscoveredPhone:
      selection = deskflow::gui::LayoutSelection::discoveredPhone(id);
      break;
    case deskflow::gui::LayoutItemKind::None:
      break;
    }
    m_selection = selection;
    Q_EMIT selectionChosen(selection);
  });
}

void ScreenListPanel::setModel(const deskflow::gui::LayoutWorkspaceModel *model)
{
  m_model = model;
  rebuild();
}

void ScreenListPanel::setSelection(const deskflow::gui::LayoutSelection &selection)
{
  m_selection = selection;
  m_syncing = true;
  if (auto *item = itemFor(selection)) {
    m_list->setCurrentItem(item);
    m_list->scrollToItem(item);
  } else {
    m_list->clearSelection();
    m_list->setCurrentItem(nullptr);
  }
  m_syncing = false;
}

deskflow::gui::LayoutSelection ScreenListPanel::selection() const
{
  return m_selection;
}

void ScreenListPanel::refresh()
{
  rebuild();
}

void ScreenListPanel::rebuild()
{
  m_syncing = true;
  const int scrollValue = m_list->verticalScrollBar() != nullptr ? m_list->verticalScrollBar()->value() : 0;
  m_list->clear();
  if (m_model == nullptr) {
    m_syncing = false;
    return;
  }
  const auto filter = static_cast<deskflow::gui::ScreenListFilter>(m_filter->currentData().toInt());
  const auto rows = m_model->filtered(m_search->text(), filter);
  deskflow::gui::LayoutItemKind lastKind = deskflow::gui::LayoutItemKind::None;
  for (const auto *item : rows) {
    if (item->kind() != lastKind) {
      auto *header = new QListWidgetItem(groupTitle(item->kind()), m_list);
      header->setFlags(Qt::NoItemFlags);
      header->setData(kKindRole, static_cast<int>(deskflow::gui::LayoutItemKind::None));
      lastKind = item->kind();
    }
    const auto badges = item->badges().join(QStringLiteral(" · "));
    auto *row = new QListWidgetItem(QStringLiteral("%1\n%2\n%3").arg(item->title(), item->subtitle(), badges), m_list);
    row->setData(kSelectionRole, item->id());
    row->setData(kKindRole, static_cast<int>(item->kind()));
    int monitor = -1;
    if (item->kind() == deskflow::gui::LayoutItemKind::ComputerDisplay) {
      monitor = static_cast<const deskflow::gui::ComputerDisplayItem *>(item)->split
                    ? static_cast<const deskflow::gui::ComputerDisplayItem *>(item)->monitorIndex
                    : -1;
    }
    row->setData(kMonitorRole, monitor);
    row->setToolTip(QStringLiteral("%1\n%2").arg(item->title(), badges));
  }
  if (auto *current = itemFor(m_selection)) {
    m_list->setCurrentItem(current);
  }
  if (m_list->verticalScrollBar() != nullptr) {
    m_list->verticalScrollBar()->setValue(scrollValue);
  }
  m_syncing = false;
}

void ScreenListPanel::applyFilter()
{
  rebuild();
}

QListWidgetItem *ScreenListPanel::itemFor(const deskflow::gui::LayoutSelection &selection) const
{
  if (selection.isEmpty()) {
    return nullptr;
  }
  for (int index = 0; index < m_list->count(); ++index) {
    auto *item = m_list->item(index);
    if (!(item->flags() & Qt::ItemIsSelectable)) {
      continue;
    }
    const auto kind = static_cast<deskflow::gui::LayoutItemKind>(item->data(kKindRole).toInt());
    if (kind != selection.kind()) {
      continue;
    }
    if (item->data(kSelectionRole).toString().compare(selection.id(), Qt::CaseInsensitive) != 0) {
      continue;
    }
    if (selection.isComputer() && selection.monitorIndex() >= 0 &&
        item->data(kMonitorRole).toInt() != selection.monitorIndex()) {
      continue;
    }
    return item;
  }
  return nullptr;
}

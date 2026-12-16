// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtWidgets/QTableView>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QAccessibleWidget>
#include <QtCore/QPointer>
#include <QtCore/QCoreApplication>
#include <QtCore/QHash>

namespace MeetingUI {

// Qt 5 Windows exposes a writable, empty ValuePattern for ordinary table
// cells even when the view and model both reject edits. Limit the adapter
// to telemetry's flat, read-only models.
#if defined(Q_OS_WIN) && QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
class TelemetryReadOnlyView final : public QTableView {
public:
    using QTableView::QTableView;
};

class TelemetryAccessibleCell final : public QAccessibleInterface,
        public QAccessibleTableCellInterface, public QAccessibleActionInterface {
    QPointer<QTableView> view_;
    QPersistentModelIndex index_;
public:
    TelemetryAccessibleCell(QTableView *view, QModelIndex index) : view_(view), index_(index) {}
    bool isValid() const override {
        return view_ && index_.isValid() && index_.model()==view_->model();
    }
    QObject *object() const override { return nullptr; }
    QAccessibleInterface *parent() const override {
        return view_ ? QAccessible::queryAccessibleInterface(view_) : nullptr;
    }
    QAccessibleInterface *child(int) const override { return nullptr; }
    QAccessibleInterface *childAt(int, int) const override { return nullptr; }
    int childCount() const override { return 0; }
    int indexOfChild(const QAccessibleInterface *) const override { return -1; }
    QAccessible::Role role() const override { return QAccessible::Cell; }
    QString text(QAccessible::Text type) const override {
        if (!isValid()) return {};
        if (type==QAccessible::Value) return index_.data().toString();
        if (type==QAccessible::Name) {
            // Narrator can skip the micro sign and announce seconds instead.
            // Keep UIA Value identical to the visual cell for inspection.
            auto label=index_.data().toString();
            if (!label.contains(QStringLiteral(" µs"))) return label;
            label.replace(QStringLiteral(" µs/frame"),QCoreApplication::translate("MeetingUI", " microseconds per frame"));
            label.replace(QStringLiteral(" µs/packet"),QCoreApplication::translate("MeetingUI", " microseconds per packet"));
            label.replace(QStringLiteral(" µs/sample"),QCoreApplication::translate("MeetingUI", " microseconds per sample"));
            label.replace(QStringLiteral(" µs/output"),QCoreApplication::translate("MeetingUI", " microseconds per output"));
            label.replace(QStringLiteral(" µs"),QCoreApplication::translate("MeetingUI", " microseconds"));
            return label;
        }
        if (type==QAccessible::Description)
            return index_.model()->headerData(index_.column(), Qt::Horizontal).toString();
        if (type==QAccessible::Help) return index_.data(Qt::ToolTipRole).toString();
        return {};
    }
    void setText(QAccessible::Text, const QString &) override {}
    QRect rect() const override {
        if (!isValid() || !view_->isVisible()) return {};
        const auto *viewport=view_->viewport();
        const auto r=view_->visualRect(index_).intersected(viewport->rect());
        return r.isEmpty() ? QRect() : QRect(viewport->mapToGlobal(r.topLeft()), r.size());
    }
    QAccessible::State state() const override {
        QAccessible::State s;
        s.readOnly=true;
        if (!isValid()) { s.invalid=true; return s; }
        s.invisible=!view_->isVisible() || view_->isRowHidden(rowIndex()) || view_->isColumnHidden(columnIndex());
        s.offscreen=rect().isEmpty();
        s.disabled=!view_->isEnabled();
        s.selectable=view_->selectionMode()!=QAbstractItemView::NoSelection;
        s.selected=isSelected();
        s.focusable=!s.disabled && !s.invisible && view_->focusPolicy()!=Qt::NoFocus;
        s.focused=view_->hasFocus() && view_->currentIndex()==index_;
        return s;
    }
    void *interface_cast(QAccessible::InterfaceType type) override {
        if (type==QAccessible::TableCellInterface) return static_cast<QAccessibleTableCellInterface *>(this);
        if (type==QAccessible::ActionInterface) return static_cast<QAccessibleActionInterface *>(this);
        return nullptr;
    }
    bool isSelected() const override {
        return isValid() && view_->selectionModel() && view_->selectionModel()->isSelected(index_);
    }
    QList<QAccessibleInterface *> columnHeaderCells() const override {
        if (!isValid()) return {};
        auto *header=QAccessible::queryAccessibleInterface(view_->horizontalHeader());
        auto *cell=header && columnIndex()<header->childCount() ? header->child(columnIndex()) : nullptr;
        return cell ? QList<QAccessibleInterface *>{cell} : QList<QAccessibleInterface *>{};
    }
    QList<QAccessibleInterface *> rowHeaderCells() const override { return {}; }
    int columnIndex() const override { return index_.column(); }
    int rowIndex() const override { return index_.row(); }
    int columnExtent() const override { return 1; }
    int rowExtent() const override { return 1; }
    QAccessibleInterface *table() const override { return parent(); }
    QStringList actionNames() const override {
        return state().focusable ? QStringList{setFocusAction()} : QStringList{};
    }
    void doAction(const QString &action) override {
        if (action!=setFocusAction() || !state().focusable) return;
        view_->setCurrentIndex(index_);
        if (isValid()) view_->setFocus();
    }
    QStringList keyBindingsForAction(const QString &) const override { return {}; }
};

class TelemetryAccessibleGrid final : public QAccessibleWidget, public QAccessibleTableInterface {
    QPointer<QTableView> view_;
    mutable QHash<QPersistentModelIndex,QAccessible::Id> cells_;
    void clearCells() {
        const auto ids=cells_.values();
        cells_.clear();
        for (auto id : ids) QAccessible::deleteAccessibleInterface(id);
    }
    QItemSelectionModel *selection() const { return view_ ? view_->selectionModel() : nullptr; }
public:
    explicit TelemetryAccessibleGrid(QTableView *view)
        : QAccessibleWidget(view,QAccessible::Table), view_(view) {}
    ~TelemetryAccessibleGrid() override { clearCells(); }
    void *interface_cast(QAccessible::InterfaceType type) override {
        if (type==QAccessible::TableInterface) return static_cast<QAccessibleTableInterface *>(this);
        return QAccessibleWidget::interface_cast(type);
    }
    int rowCount() const override { return view_ && view_->model() ? view_->model()->rowCount() : 0; }
    int columnCount() const override { return view_ && view_->model() ? view_->model()->columnCount() : 0; }
    int childCount() const override { return rowCount()*columnCount(); }
    QAccessibleInterface *cellAt(int row,int column) const override {
        if (row<0 || row>=rowCount() || column<0 || column>=columnCount()) return nullptr;
        const QPersistentModelIndex index=view_->model()->index(row,column);
        if (!index.isValid()) return nullptr;
        const auto id=cells_.value(index);
        if (id) return QAccessible::accessibleInterface(id);
        auto *cell=new TelemetryAccessibleCell(view_,index);
        cells_.insert(index,QAccessible::registerAccessibleInterface(cell));
        return cell;
    }
    QAccessibleInterface *child(int n) const override {
        const int cols=columnCount();
        return cols && n>=0 ? cellAt(n/cols,n%cols) : nullptr;
    }
    int indexOfChild(const QAccessibleInterface *item) const override {
        if (!item || item->parent()!=this) return -1;
        auto *cell=const_cast<QAccessibleInterface *>(item)->tableCellInterface();
        return cell && item->isValid() ? cell->rowIndex()*columnCount()+cell->columnIndex() : -1;
    }
    QAccessibleInterface *childAt(int x,int y) const override {
        if (!view_) return nullptr;
        const auto index=view_->indexAt(view_->viewport()->mapFromGlobal({x,y}));
        return cellAt(index.row(),index.column());
    }
    QAccessibleInterface *focusChild() const override {
        if (!view_ || !view_->hasFocus()) return nullptr;
        const auto index=view_->currentIndex();
        return cellAt(index.row(),index.column());
    }
    QAccessibleInterface *caption() const override { return nullptr; }
    QAccessibleInterface *summary() const override { return nullptr; }
    QString columnDescription(int column) const override {
        return column>=0 && column<columnCount() ? view_->model()->headerData(column,Qt::Horizontal).toString() : QString();
    }
    QString rowDescription(int row) const override {
        return row>=0 && row<rowCount() ? view_->model()->index(row,0).data().toString() : QString();
    }
    QList<QAccessibleInterface *> selectedCells() const override {
        QList<QAccessibleInterface *> result;
        if (selection()) for (const auto &i : selection()->selectedIndexes())
            result.append(cellAt(i.row(),i.column()));
        return result;
    }
    int selectedCellCount() const override { return selection() ? selection()->selectedIndexes().size() : 0; }
    QList<int> selectedRows() const override {
        QList<int> rows;
        if (selection()) for (const auto &i : selection()->selectedRows()) rows.append(i.row());
        return rows;
    }
    QList<int> selectedColumns() const override {
        QList<int> cols;
        if (selection()) for (const auto &i : selection()->selectedColumns()) cols.append(i.column());
        return cols;
    }
    int selectedColumnCount() const override { return selectedColumns().size(); }
    int selectedRowCount() const override { return selectedRows().size(); }
    bool isColumnSelected(int c) const override { return selection() && selection()->isColumnSelected(c,{}); }
    bool isRowSelected(int r) const override { return selection() && selection()->isRowSelected(r,{}); }
    bool selectRow(int r) override {
        if (!selection() || r<0 || r>=rowCount() || view_->isRowHidden(r)) return false;
        view_->selectRow(r);
        return isRowSelected(r);
    }
    bool selectColumn(int) override { return false; }
    bool unselectRow(int r) override {
        if (!isRowSelected(r)) return false;
        selection()->select(view_->model()->index(r,0),QItemSelectionModel::Deselect|QItemSelectionModel::Rows);
        return !isRowSelected(r);
    }
    bool unselectColumn(int) override { return false; }
    void modelChange(QAccessibleTableModelChangeEvent *event) override {
        if (event && event->modelChangeType()!=QAccessibleTableModelChangeEvent::DataChanged) clearCells();
    }
};
#endif

inline QTableView *MakeAccessibleTelemetryView(QWidget *parent) {
#if defined(Q_OS_WIN) && QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    static const bool installed=[] {
        QAccessible::installFactory([](const QString &,QObject *object)->QAccessibleInterface * {
            if (auto *view=dynamic_cast<TelemetryReadOnlyView *>(object)) return new TelemetryAccessibleGrid(view);
            return nullptr;
        });
        return true;
    }();
    Q_UNUSED(installed);
    return new TelemetryReadOnlyView(parent);
#else
    return new QTableView(parent);
#endif
}
} // namespace MeetingUI

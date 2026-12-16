// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "app_theme.h"
#include <QtCore/QCoreApplication>
#include <QtCore/QAbstractListModel>
#include <QtCore/QAbstractTableModel>
#include <QtCore/QModelIndex>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariant>
#include <QtCore/QVector>
#include <QtGui/QColor>
#include <QtGui/QFontMetrics>
#include <QtGui/QPainter>
#include <QtWidgets/QStyle>
#include <QtWidgets/QStyleOptionViewItem>
#include <QtWidgets/QStyledItemDelegate>

#include <algorithm>
#include <cstddef>
#include <utility>
#include <vector>

namespace MeetingUI {

struct TelemetryTableCell {
	QString text;
	QString toolTip;
	QVariant userData;
};

inline bool operator==(const TelemetryTableCell &lhs, const TelemetryTableCell &rhs) {
	return lhs.text == rhs.text && lhs.toolTip == rhs.toolTip && lhs.userData == rhs.userData;
}

inline bool operator!=(const TelemetryTableCell &lhs, const TelemetryTableCell &rhs) {
	return !(lhs == rhs);
}

class TelemetryTableModel final : public QAbstractTableModel {
public:
	explicit TelemetryTableModel(QObject *parent = nullptr)
		: QAbstractTableModel(parent) {}

	void setHeaders(const QStringList &headers) {
		if (headers_ == headers) {
			return;
		}
		if (headers_.size() == headers.size()) {
			headers_ = headers;
			if (!headers_.isEmpty()) {
				emit headerDataChanged(Qt::Horizontal, 0, headers_.size() - 1);
			}
			return;
		}
		beginResetModel();
		headers_ = headers;
		const int cols = headers_.size();
		for (auto &row : rows_) {
			row.resize(static_cast<std::size_t>(cols));
		}
		endResetModel();
	}

	void appendRow(const QStringList &values, const QStringList &toolTips = {}) {
		int cols = headers_.size();
		if (cols == 0 && !values.isEmpty()) {
			beginInsertColumns(QModelIndex(), 0, values.size() - 1);
			headers_.reserve(values.size());
			for (int col = 0; col < values.size(); ++col) {
				headers_.append(QString());
			}
			endInsertColumns();
			cols = headers_.size();
		}
		std::vector<TelemetryTableCell> rowCells(static_cast<std::size_t>(cols));
		for (int col = 0; col < cols; ++col) {
			if (col < values.size()) {
				rowCells[static_cast<std::size_t>(col)].text = values.at(col);
			}
			if (col < toolTips.size()) {
				rowCells[static_cast<std::size_t>(col)].toolTip = toolTips.at(col);
			}
		}
		const int row = static_cast<int>(rows_.size());
		beginInsertRows(QModelIndex(), row, row);
		rows_.push_back(std::move(rowCells));
		endInsertRows();
	}

	void setRowCount(int count) {
		if (count < 0) {
			count = 0;
		}
		const int current = static_cast<int>(rows_.size());
		if (count == current) {
			return;
		}
		if (count < current) {
			beginRemoveRows(QModelIndex(), count, current - 1);
			rows_.resize(static_cast<std::size_t>(count));
			endRemoveRows();
			return;
		}
		const int cols = columnCount();
		beginInsertRows(QModelIndex(), current, count - 1);
		rows_.resize(
			static_cast<std::size_t>(count),
			std::vector<TelemetryTableCell>(static_cast<std::size_t>(cols)));
		endInsertRows();
	}

	void setCell(int row, int col, const QString &text, const QString &toolTip = {}) {
		if (row < 0 || row >= rowCount() || col < 0 || col >= columnCount()) {
			return;
		}
		auto &cell = rows_[static_cast<std::size_t>(row)][static_cast<std::size_t>(col)];
		QVector<int> roles;
		if (cell.text != text) {
			cell.text = text;
			roles.push_back(Qt::DisplayRole);
			roles.push_back(Qt::EditRole);
		}
		if (cell.toolTip != toolTip) {
			cell.toolTip = toolTip;
			roles.push_back(Qt::ToolTipRole);
		}
		if (!roles.isEmpty()) {
			const QModelIndex idx = index(row, col);
			emit dataChanged(idx, idx, roles);
		}
	}

	void setCellUserData(int row, int col, const QVariant &userData) {
		if (row < 0 || row >= rowCount() || col < 0 || col >= columnCount()) {
			return;
		}
		auto &cell = rows_[static_cast<std::size_t>(row)][static_cast<std::size_t>(col)];
		if (cell.userData == userData) {
			return;
		}
		cell.userData = userData;
		const QModelIndex idx = index(row, col);
		emit dataChanged(idx, idx, {Qt::UserRole});
	}

	void setRows(std::vector<std::vector<TelemetryTableCell>> rows) {
		int cols = headers_.size();
		if (cols == 0 && !rows.empty()) {
			int maxCols = 0;
			for (const auto &row : rows) {
				maxCols = std::max(maxCols, static_cast<int>(row.size()));
			}
			if (maxCols > 0) {
				beginInsertColumns(QModelIndex(), 0, maxCols - 1);
				headers_.reserve(maxCols);
				for (int col = 0; col < maxCols; ++col) {
					headers_.append(QString());
				}
				endInsertColumns();
				cols = maxCols;
			}
		}
		for (auto &row : rows) {
			row.resize(static_cast<std::size_t>(cols));
		}

		const int oldCount = static_cast<int>(rows_.size());
		const int newCount = static_cast<int>(rows.size());
		const int common = std::min(oldCount, newCount);

		for (int row = 0; row < common; ++row) {
			auto &existingRow = rows_[static_cast<std::size_t>(row)];
			const auto &incomingRow = rows[static_cast<std::size_t>(row)];
			int minChangedCol = cols;
			int maxChangedCol = -1;
			bool textChanged = false;
			bool tipChanged = false;
			bool userDataChanged = false;
			for (int col = 0; col < cols; ++col) {
				const auto &prev = existingRow[static_cast<std::size_t>(col)];
				const auto &next = incomingRow[static_cast<std::size_t>(col)];
				if (prev != next) {
					minChangedCol = std::min(minChangedCol, col);
					maxChangedCol = std::max(maxChangedCol, col);
					textChanged = textChanged || (prev.text != next.text);
					tipChanged = tipChanged || (prev.toolTip != next.toolTip);
					userDataChanged = userDataChanged || (prev.userData != next.userData);
				}
			}
			if (maxChangedCol >= minChangedCol) {
				existingRow = incomingRow;
				QVector<int> roles;
				if (textChanged) {
					roles.push_back(Qt::DisplayRole);
					roles.push_back(Qt::EditRole);
				}
				if (tipChanged) {
					roles.push_back(Qt::ToolTipRole);
				}
				if (userDataChanged) {
					roles.push_back(Qt::UserRole);
				}
				emit dataChanged(index(row, minChangedCol), index(row, maxChangedCol), roles);
			}
		}

		if (newCount < oldCount) {
			beginRemoveRows(QModelIndex(), newCount, oldCount - 1);
			rows_.resize(static_cast<std::size_t>(newCount));
			endRemoveRows();
		} else if (newCount > oldCount) {
			beginInsertRows(QModelIndex(), oldCount, newCount - 1);
			rows_.reserve(static_cast<std::size_t>(newCount));
			for (int row = oldCount; row < newCount; ++row) {
				rows_.push_back(std::move(rows[static_cast<std::size_t>(row)]));
			}
			endInsertRows();
		}
	}

	void clear() {
		setRowCount(0);
	}

	int rowCount(const QModelIndex &parent = QModelIndex()) const override {
		return parent.isValid() ? 0 : static_cast<int>(rows_.size());
	}

	int columnCount(const QModelIndex &parent = QModelIndex()) const override {
		return parent.isValid() ? 0 : headers_.size();
	}

	QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override {
		if (!index.isValid() || index.row() < 0 || index.row() >= rowCount()
			|| index.column() < 0 || index.column() >= columnCount()) {
			return {};
		}
		const auto &cell = rows_[static_cast<std::size_t>(index.row())][static_cast<std::size_t>(index.column())];
		switch (role) {
		case Qt::DisplayRole:
		case Qt::EditRole:
			return cell.text;
		case Qt::ToolTipRole:
			return cell.toolTip.isEmpty() ? QVariant() : QVariant(cell.toolTip);
		case Qt::UserRole:
			return cell.userData;
		default:
			return {};
		}
	}

	QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override {
		if (orientation == Qt::Horizontal && role == Qt::DisplayRole
			&& section >= 0 && section < headers_.size()) {
			return headers_.at(section);
		}
		return QAbstractTableModel::headerData(section, orientation, role);
	}

private:
	QStringList headers_;
	std::vector<std::vector<TelemetryTableCell>> rows_;
};

class TelemetryTableItemDelegate final : public QStyledItemDelegate {
public:
	explicit TelemetryTableItemDelegate(QObject *parent = nullptr)
		: QStyledItemDelegate(parent) {}

	QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override {
		QStyleOptionViewItem opt = option;
		initStyleOption(&opt, index);
		const QSize base = QStyledItemDelegate::sizeHint(opt, index);
		const QFontMetrics fm(opt.font);
		const QSize textSize = fm.size(0, opt.text);
		const int minW = textSize.width() + kPadX * 2 + 6;
		const int minH = std::max(28, textSize.height() + kPadY * 2);
		return QSize(std::max(base.width(), minW), std::max(base.height(), minH));
	}

	void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
		QStyleOptionViewItem opt = option;
		initStyleOption(&opt, index);

		painter->save();
		painter->setRenderHint(QPainter::TextAntialiasing, true);

		const bool selected = opt.state.testFlag(QStyle::State_Selected);
		const bool hovered = opt.state.testFlag(QStyle::State_MouseOver);
		const bool alternate = opt.features.testFlag(QStyleOptionViewItem::Alternate);
		const bool disabled = !opt.state.testFlag(QStyle::State_Enabled);
		const QPalette::ColorGroup cg = disabled ? QPalette::Disabled : QPalette::Active;

		QColor bg = alternate
			? opt.palette.color(cg, QPalette::AlternateBase)
			: opt.palette.color(cg, QPalette::Base);
		if (selected) {
			bg = opt.palette.color(cg, QPalette::Highlight);
		} else if (hovered) {
			const QColor highlight = opt.palette.color(cg, QPalette::Highlight);
			if (highlight.isValid() && bg.isValid()) {
				bg = QColor(
					(bg.red() * 65 + highlight.red() * 35) / 100,
					(bg.green() * 65 + highlight.green() * 35) / 100,
					(bg.blue() * 65 + highlight.blue() * 35) / 100,
					bg.alpha());
			}
		}
		if (bg.isValid()) {
			painter->fillRect(opt.rect, bg);
		}

		const QColor fg = selected
			? opt.palette.color(cg, QPalette::HighlightedText)
			: opt.palette.color(cg, QPalette::Text);
		painter->setFont(opt.font);
		painter->setPen(fg);

		const QRect textRect = opt.rect.adjusted(kPadX, kPadY, -kPadX, -kPadY);
		if (textRect.isValid() && !opt.text.isEmpty()) {
			// Mark measurement availability only. A valid sample is not a QoE verdict.
			const bool availability = !disabled && !selected && !hovered
				&& index.model()->headerData(index.column(), Qt::Horizontal).toString()
					== QCoreApplication::translate("MeetingUI", "Availability");
			QColor accent;
			if (availability) {
				if (opt.text == QCoreApplication::translate("TelemetryDisplay", "VALID"))
					accent = AppTheme::color(AppTheme::ColorRole::Success);
				else if (opt.text == QCoreApplication::translate("TelemetryDisplay", "WARMING_UP"))
					accent = AppTheme::color(AppTheme::ColorRole::Warning);
				else if (opt.text == QCoreApplication::translate("TelemetryDisplay", "INVALID"))
					accent = AppTheme::color(AppTheme::ColorRole::Danger);
			}
			if (accent.isValid()) {
				painter->setRenderHint(QPainter::Antialiasing);
				QRect pill = textRect.adjusted(-5, -2, 5, 2);
				pill.setWidth(std::min(pill.width(), opt.fontMetrics.horizontalAdvance(opt.text) + 10));
				painter->setPen(accent);
				accent.setAlpha(28);
				painter->setBrush(accent);
				painter->drawRoundedRect(pill, 7, 7);
				painter->setPen(fg);
			}
			if (opt.state.testFlag(QStyle::State_HasFocus)) {
				painter->setBrush(Qt::NoBrush);
				painter->setPen(selected ? fg : opt.palette.color(cg, QPalette::Highlight));
				painter->drawRect(opt.rect.adjusted(1, 1, -2, -2));
				painter->setPen(fg);
			}
			if (opt.text.contains(QLatin1Char('\n'))) {
				painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, opt.text);
			} else {
				const QFontMetrics fm(opt.font);
				const QString elided = fm.elidedText(opt.text, Qt::ElideRight, std::max(0, textRect.width()));
				painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, elided);
			}
		}

		painter->restore();
	}

private:
	static constexpr int kPadX = 8;
	static constexpr int kPadY = 5;
};

struct TelemetryReportEntry {
	QString displayText;
	QString recordId;
	qint64 createdUtcMs = 0;
	qint64 sizeBytes = 0;
};

inline bool operator==(const TelemetryReportEntry &lhs, const TelemetryReportEntry &rhs) {
	return lhs.displayText == rhs.displayText
		&& lhs.recordId == rhs.recordId
		&& lhs.createdUtcMs == rhs.createdUtcMs
		&& lhs.sizeBytes == rhs.sizeBytes;
}

inline bool operator!=(const TelemetryReportEntry &lhs, const TelemetryReportEntry &rhs) {
	return !(lhs == rhs);
}

class TelemetryReportListModel final : public QAbstractListModel {
public:
	enum Role {
		RecordIdRole = Qt::UserRole,
		CreatedUtcMsRole = Qt::UserRole + 1,
		SizeBytesRole = Qt::UserRole + 2,
	};

	explicit TelemetryReportListModel(QObject *parent = nullptr)
		: QAbstractListModel(parent) {}

	void setEntries(std::vector<TelemetryReportEntry> entries) {
		const int oldCount = static_cast<int>(entries_.size());
		const int newCount = static_cast<int>(entries.size());
		const int common = std::min(oldCount, newCount);

		for (int row = 0; row < common; ++row) {
			if (entries_[static_cast<std::size_t>(row)] != entries[static_cast<std::size_t>(row)]) {
				entries_[static_cast<std::size_t>(row)] = entries[static_cast<std::size_t>(row)];
				const QModelIndex idx = index(row, 0);
				emit dataChanged(idx, idx, {Qt::DisplayRole, RecordIdRole, CreatedUtcMsRole, SizeBytesRole});
			}
		}

		if (newCount < oldCount) {
			beginRemoveRows(QModelIndex(), newCount, oldCount - 1);
			entries_.resize(static_cast<std::size_t>(newCount));
			endRemoveRows();
		} else if (newCount > oldCount) {
			beginInsertRows(QModelIndex(), oldCount, newCount - 1);
			entries_.reserve(static_cast<std::size_t>(newCount));
			for (int row = oldCount; row < newCount; ++row) {
				entries_.push_back(std::move(entries[static_cast<std::size_t>(row)]));
			}
			endInsertRows();
		}
	}

	bool removeRowAt(int row) {
		if (row < 0 || row >= rowCount()) {
			return false;
		}
		beginRemoveRows(QModelIndex(), row, row);
		entries_.erase(entries_.begin() + row);
		endRemoveRows();
		return true;
	}

	bool removeByRecordId(const QString &recordId) {
		const int row = rowOfRecordId(recordId);
		return row >= 0 ? removeRowAt(row) : false;
	}

	int rowOfRecordId(const QString &recordId) const {
		for (std::size_t i = 0; i < entries_.size(); ++i) {
			if (entries_[i].recordId == recordId) {
				return static_cast<int>(i);
			}
		}
		return -1;
	}

	const TelemetryReportEntry *entryAt(int row) const {
		if (row < 0 || row >= rowCount()) {
			return nullptr;
		}
		return &entries_[static_cast<std::size_t>(row)];
	}

	int rowCount(const QModelIndex &parent = QModelIndex()) const override {
		return parent.isValid() ? 0 : static_cast<int>(entries_.size());
	}

	QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override {
		if (!index.isValid() || index.row() < 0 || index.row() >= rowCount() || index.column() != 0) {
			return {};
		}
		const auto &entry = entries_[static_cast<std::size_t>(index.row())];
		switch (role) {
		case Qt::DisplayRole:
		case Qt::EditRole:
			return entry.displayText;
		case Qt::ToolTipRole:
			return entry.displayText;
		case RecordIdRole:
			return entry.recordId;
		case CreatedUtcMsRole:
			return QVariant::fromValue<qlonglong>(entry.createdUtcMs);
		case SizeBytesRole:
			return static_cast<qulonglong>(entry.sizeBytes);
		default:
			return {};
		}
	}

private:
	std::vector<TelemetryReportEntry> entries_;
};

class TelemetryReportItemDelegate final : public QStyledItemDelegate {
public:
	explicit TelemetryReportItemDelegate(QObject *parent = nullptr)
		: QStyledItemDelegate(parent) {}

	QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override {
		QStyleOptionViewItem opt = option;
		initStyleOption(&opt, index);
		const QSize base = QStyledItemDelegate::sizeHint(opt, index);
		const QFontMetrics fm(opt.font);
		const int minW = fm.horizontalAdvance(opt.text) + kPadX * 2 + 8;
		const int minH = std::max(32, fm.height() + kPadY * 2);
		return QSize(std::max(base.width(), minW), std::max(base.height(), minH));
	}

	void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
		QStyleOptionViewItem opt = option;
		initStyleOption(&opt, index);

		painter->save();
		painter->setRenderHint(QPainter::Antialiasing, true);
		painter->setRenderHint(QPainter::TextAntialiasing, true);

		const bool selected = opt.state.testFlag(QStyle::State_Selected);
		const bool hovered = opt.state.testFlag(QStyle::State_MouseOver);
		const bool disabled = !opt.state.testFlag(QStyle::State_Enabled);
		const QPalette::ColorGroup cg = disabled ? QPalette::Disabled : QPalette::Active;

		const QColor baseBg = opt.palette.color(cg, QPalette::Base);
		if (baseBg.isValid()) {
			painter->fillRect(opt.rect, baseBg);
		}

		const QColor highlight = opt.palette.color(cg, QPalette::Highlight);
		if (selected || hovered) {
			QColor pillBg = highlight;
			if (!selected && highlight.isValid() && baseBg.isValid()) {
				pillBg = QColor(
					(baseBg.red() * 55 + highlight.red() * 45) / 100,
					(baseBg.green() * 55 + highlight.green() * 45) / 100,
					(baseBg.blue() * 55 + highlight.blue() * 45) / 100,
					baseBg.alpha());
			}
			const QRectF pillRect = QRectF(opt.rect.adjusted(2, 1, -2, -1));
			painter->setPen(Qt::NoPen);
			painter->setBrush(pillBg);
			painter->drawRoundedRect(pillRect, 5.0, 5.0);
		}

		const QColor fg = selected
			? opt.palette.color(cg, QPalette::HighlightedText)
			: opt.palette.color(cg, QPalette::Text);
		painter->setFont(opt.font);
		painter->setPen(fg);

		const QRect textRect = opt.rect.adjusted(kPadX, kPadY, -kPadX, -kPadY);
		if (textRect.isValid() && !opt.text.isEmpty()) {
			const QFontMetrics fm(opt.font);
			const QString elided = fm.elidedText(opt.text, Qt::ElideRight, std::max(0, textRect.width()));
			painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, elided);
		}

		painter->restore();
	}

private:
	static constexpr int kPadX = 10;
	static constexpr int kPadY = 6;
};

} // namespace MeetingUI

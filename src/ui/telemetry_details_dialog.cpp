// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/qt_path.h"
#include "src/platform/uia_window_cleanup.h"
#include "src/core/session_shutdown_service.h"
#include "src/ui/telemetry_dialogs.h"
#include "src/ui/frame_trace_table.h"
#include "src/ui/whiteboard/accessible_combo_box.h"
#include "src/ui/telemetry_chart_widgets.h"
#include "src/core/telemetry_safe_summary.h"
#include <QtCore/QJsonDocument>
#include <QtCore/QSaveFile>
#include <QtWidgets/QLineEdit>
#include <QtGui/QClipboard>
#include "src/ui/telemetry_mvd_models.h"
#include "src/ui/detail/meeting_room_helpers.h"
#include "src/ui/app_theme.h"
#include "src/ui/style/design_tokens.h"
#include "src/telemetry/telemetry_report.h"
#include "directory_icon_provider.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QItemSelectionModel>
#include <QtCore/QPointer>
#include <QtCore/QSettings>
#include <QtGui/QPainter>
#include <QtWidgets/QApplication>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QDateTimeEdit>
#include <QtWidgets/QDialog>
#include <QtWidgets/QDialogButtonBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QHeaderView>
#include <QtWidgets/QLabel>
#include <QtWidgets/QListView>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QProgressDialog>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QScrollArea>
#include <QtWidgets/QStyle>
#include <QtWidgets/QTabWidget>
#include <QtWidgets/QTableView>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace MeetingUI {
namespace {
void SaveSummary(QWidget *parent, const QByteArray &bytes, QLabel *status) {
    auto *picker = new QFileDialog(parent, QCoreApplication::translate("MeetingUI", "Save safe snapshot"));
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->setWindowModality(Qt::WindowModal);
    picker->setOption(QFileDialog::DontUseNativeDialog);
    picker->setAcceptMode(QFileDialog::AcceptSave);
    picker->setDefaultSuffix(QStringLiteral("json"));
    picker->setNameFilter(QStringLiteral("JSON (*.json)"));
    picker->selectFile(QStringLiteral("telemetry-summary.json"));
    AppTheme::setTone(*picker, AppTheme::Tone::Dark);
    AppTheme::setStyleVariant(*picker, "standard-dialog");
    AppTheme::styleChoiceControls(*picker, AppTheme::Tone::Dark);
    AppTheme::makeDialogAdaptive(*picker, {760, 520});
    QPointer<QFileDialog> pickerGuard(picker);
    QPointer<QLabel> statusGuard(status);
    QObject::connect(picker, &QDialog::finished, picker,
        [pickerGuard, statusGuard, bytes](int result) {
            if (result == QDialog::Accepted && pickerGuard && !pickerGuard->selectedFiles().isEmpty()) {
                QSaveFile output(pickerGuard->selectedFiles().front());
                const bool ok = output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.commit();
                if (statusGuard) {
                    statusGuard->setText(ok
                        ? QCoreApplication::translate("MeetingUI", "Snapshot saved")
                        : QCoreApplication::translate("MeetingUI", "Could not save snapshot"));
                    Platform::NotifyUiaStatus(statusGuard, statusGuard->text());
                }
            }
            if (pickerGuard) {
                Platform::DisconnectUiaForWidgetTree(pickerGuard);
                pickerGuard->deleteLater();
            }
        });
    picker->open();
}

QTableView *MakeTelemetryTable(QWidget *parent, const QStringList &headers) {
	auto *table = CreateTelemetryTableView(parent);
	auto *model = new TelemetryTableModel(table);
	model->setHeaders(headers);
	table->setModel(model);
	table->setItemDelegate(new TelemetryTableItemDelegate(table));
	table->setMouseTracking(true);
	table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
	table->horizontalHeader()->setStretchLastSection(true);
	table->verticalHeader()->setVisible(false);
	table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	table->setSelectionBehavior(QAbstractItemView::SelectRows);
	table->setAlternatingRowColors(true);
    table->setShowGrid(false);
    table->verticalHeader()->setDefaultSectionSize(34);
    table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	return table;
}

void AddTelemetryRow(QTableView *table, const QStringList &values) {
	if (!table) return;
	auto *model = static_cast<TelemetryTableModel *>(table->model());
	if (!model) return;
	model->appendRow(values, values);
}

QString TelemetryValue(const QVariantMap &snapshot, const char *key, const char *unit = "") {
	const auto value = snapshot.value(QString::fromLatin1(key));
	if (!value.isValid() || value.isNull()) return QStringLiteral("--");
	if ((value.type() == QVariant::Int || value.type() == QVariant::LongLong) &&
		value.toLongLong() < 0) {
		return QStringLiteral("--");
	}
	if (value.type()==QVariant::Double && (!std::isfinite(value.toDouble()) || value.toDouble()<0))
        return QStringLiteral("--");
    auto result = value.type()==QVariant::Double ? QString::number(value.toDouble(),'f',2) : value.toString();
	if (*unit && result != QStringLiteral("--")) {
		result += QStringLiteral(" ") + QString::fromLatin1(unit);
	}
	return result;
}

QString TelemetryValueWithFallback(const QVariantMap &snapshot, const char *primaryKey, const char *fallbackKey, const char *unit = "") {
	const auto val = snapshot.value(QString::fromLatin1(primaryKey));
	if (val.isValid() && !val.isNull()) {
		if (!((val.type() == QVariant::Int || val.type() == QVariant::LongLong) && val.toLongLong() < 0)) {
			return TelemetryValue(snapshot, primaryKey, unit);
		}
	}
	return TelemetryValue(snapshot, fallbackKey, unit);
}

QString TelemetryRatioPercent(const QVariantMap &snapshot, const char *key) {
	const auto value = snapshot.value(QString::fromLatin1(key), -1.0).toDouble();
	return value < 0.0
		? QStringLiteral("--")
		: QString::number(value * 100.0, 'f', 2) + QStringLiteral(" %");
}

QString TelemetryRateMbps(const QVariantMap &snapshot, const char *key) {
	const auto value = snapshot.value(QString::fromLatin1(key), -1.0).toDouble();
	return value < 0.0
		? QStringLiteral("--")
		: QString::number(value / 1'000'000.0, 'f', 2) + QStringLiteral(" Mbps");
}

QString TelemetryRateKbps(const QVariantMap &snapshot, const char *key) {
	const auto value = snapshot.value(QString::fromLatin1(key), -1.0).toDouble();
	return value < 0.0
		? QStringLiteral("--")
		: QString::number(value / 1'000.0, 'f', 1) + QStringLiteral(" kbps");
}

QString TelemetrySignedDouble(const QVariantMap &snapshot, const char *key, const char *unit = "") {
	const auto value = snapshot.value(QString::fromLatin1(key));
	if (!value.isValid() || value.isNull()) return QStringLiteral("--");
	if (!std::isfinite(value.toDouble())) return QStringLiteral("--");
    auto result = QString::number(value.toDouble(), 'f', 1);
	if (*unit) {
		result += QStringLiteral(" ") + QString::fromLatin1(unit);
	}
	return result;
}

QString TelemetryDisplayVariant(const QVariant &value) {
	if (!value.isValid() || value.isNull()) return QStringLiteral("--");
	if (value.type() == QVariant::Int || value.type() == QVariant::LongLong) {
		return value.toLongLong() < 0 ? QStringLiteral("--") : value.toString();
	}
	if (value.type() == QVariant::Double) {
		return !std::isfinite(value.toDouble()) || value.toDouble() < 0.0
            ? QStringLiteral("--") : QString::number(value.toDouble(),'g',6);
	}
	return LocalizeTelemetryDisplayText(value.toString());
}

QString TelemetryDisplayList(const QVariantMap &snapshot, const char *key) {
	const auto raw = snapshot.value(QString::fromLatin1(key)).toString();
	if (raw.isEmpty()) return QStringLiteral("--");
	auto values = raw.split(QLatin1Char(','), Qt::SkipEmptyParts);
	for (auto &value : values) value = LocalizeTelemetryDisplayText(value.trimmed());
	return values.join(QStringLiteral(", "));
}

#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
QString LinuxVideoEncoderDisplay(const QVariantMap &snapshot) {
	QStringList values;
	const auto backendName = [](const QString &backend) {
		if (backend == QStringLiteral("nvenc")) return QStringLiteral("NVIDIA NVENC");
		if (backend == QStringLiteral("qsv")) return QStringLiteral("Intel QSV");
		if (backend == QStringLiteral("vaapi")) return QStringLiteral("VAAPI");
		if (backend == QStringLiteral("amf")) return QStringLiteral("AMD AMF");
		if (backend == QStringLiteral("openh264")) return QStringLiteral("OpenH264");
		if (backend == QStringLiteral("libvpx")) return QStringLiteral("libvpx");
		if (backend == QStringLiteral("x265")) return QStringLiteral("x265");
		if (backend == QStringLiteral("auto")) return QCoreApplication::translate("MeetingUI", "Auto");
		if (backend == QStringLiteral("software")) return QCoreApplication::translate("MeetingUI", "Software");
		return QCoreApplication::translate("MeetingUI", "Unverified");
	};
	for (const auto &value : snapshot.value(QStringLiteral("linuxVideoEncoders")).toList()) {
		const auto encoder = value.toMap();
		const auto state = encoder.value(QStringLiteral("state")).toString();
		QString status;
		if (state == QStringLiteral("hardware_active")) status = QCoreApplication::translate("MeetingUI", "Hardware encoding active");
		else if (state == QStringLiteral("software_active")) status = QCoreApplication::translate("MeetingUI", "Software encoding active");
		else if (state == QStringLiteral("software_fallback")) status = QCoreApplication::translate("MeetingUI", "Software fallback active");
		else if (state == QStringLiteral("awaiting_output")) status = QCoreApplication::translate("MeetingUI", "Waiting for encoded output");
		else if (state == QStringLiteral("backend_mismatch")) status = QCoreApplication::translate("MeetingUI", "Observed encoder differs from selection");
		else if (state == QStringLiteral("mixed_output")) status = QCoreApplication::translate("MeetingUI", "Encoding streams use different backends");
		else if (state == QStringLiteral("partial_output")) status = QCoreApplication::translate("MeetingUI", "Some encoding streams are awaiting output");
		else status = QCoreApplication::translate("MeetingUI", "Encoder output unverified");
		const auto source_kind = encoder.value(QStringLiteral("source")).toString();
		const auto source = source_kind == QStringLiteral("camera")
			? QCoreApplication::translate("MeetingUI", "Camera") :
			(source_kind == QStringLiteral("screen") ? QCoreApplication::translate("MeetingUI", "Screen sharing") :
				QCoreApplication::translate("MeetingUI", "Video"));
		values.push_back(QCoreApplication::translate("MeetingUI", "%1: %2; selected %3; observed %4")
			.arg(source, status, backendName(encoder.value(QStringLiteral("requestedBackend")).toString()),
				backendName(encoder.value(QStringLiteral("encoder")).toString())));
	}
	if (snapshot.value(QStringLiteral("linuxVideoEncodersOverflow")).toBool()) {
		values.push_back(QCoreApplication::translate("MeetingUI", "Additional encoder states unavailable"));
	}
	return values.isEmpty() ? QStringLiteral("--") : values.join(QStringLiteral("; "));
}
#endif

bool IsSafeTelemetryDisplayEntry(const QString &key, const QVariant &value) {
	const auto normalizedKey = key.toCaseFolded();
	static const auto sensitiveKeyParts = std::array{
		QStringLiteral("url"), QStringLiteral("token"), QStringLiteral("ice"),
		QStringLiteral("sdp"), QStringLiteral("path"), QStringLiteral("identity"),
		QStringLiteral("password"), QStringLiteral("secret"),
		QStringLiteral("credential")};
	for (const auto &part : sensitiveKeyParts) {
		if (normalizedKey.contains(part)) return false;
	}
	const auto text = value.toString().trimmed();
	const auto folded = text.toCaseFolded();
	if (folded.contains(QStringLiteral("://")) ||
		folded.startsWith(QStringLiteral("candidate:")) ||
		folded.startsWith(QStringLiteral("v=0")) ||
		folded.contains(QStringLiteral("bearer "))) {
		return false;
	}
	return text.size() < 3 || text[1] != QLatin1Char(':') ||
		(text[2] != QLatin1Char('\\') && text[2] != QLatin1Char('/'));
}

} // namespace

void ShowTelemetryExport(QWidget *parent, std::shared_ptr<livekit::telemetry::TelemetryHistoryStore> store,
                         std::string record_id,
                         std::int64_t first_utc_ms,
                         std::int64_t last_utc_ms,
                         std::string frame_trace_snapshot_json) {
	if (!store) return;
	auto icons = std::make_shared<DirectoryIconProvider>(*QApplication::style());
	auto *dialog = new QFileDialog(parent, QCoreApplication::translate("MeetingUI", "Export telemetry report"));
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->setWindowModality(Qt::WindowModal);
	dialog->setObjectName(QStringLiteral("telemetryExportDirectory"));
	dialog->setOption(QFileDialog::DontUseNativeDialog);
	dialog->setOption(QFileDialog::ShowDirsOnly);
	dialog->setFileMode(QFileDialog::Directory);
	dialog->setIconProvider(icons.get());
	QObject::connect(dialog, &QObject::destroyed, [icons] {});
	if (auto *buttons = dialog->findChild<QDialogButtonBox *>()) {
		if (auto *accept = buttons->button(QDialogButtonBox::Open))
			accept->setObjectName(QStringLiteral("telemetryExportAccept"));
		if (auto *cancel = buttons->button(QDialogButtonBox::Cancel))
			cancel->setObjectName(QStringLiteral("telemetryExportCancel"));
	}
	AppTheme::setTone(*dialog, AppTheme::Tone::Light);
	AppTheme::setStyleVariant(*dialog, "standard-dialog");
	AppTheme::styleChoiceControls(*dialog, AppTheme::Tone::Light);
	AppTheme::makeDialogAdaptive(*dialog, {760, 520});
	const QPointer<QWidget> guard(parent);
	const QPointer<QFileDialog> dialogGuard(dialog);
	QObject::connect(dialog, &QDialog::finished, dialog,
		[guard, dialogGuard, store = std::move(store), record_id = std::move(record_id),
		 first_utc_ms, last_utc_ms,
		 frame_trace_snapshot_json = std::move(frame_trace_snapshot_json)](int result) mutable {
			const bool accepted = (result == QDialog::Accepted && dialogGuard && !dialogGuard->selectedFiles().isEmpty());
			const QString directory = accepted ? dialogGuard->selectedFiles().front() : QString();
			if (dialogGuard) {
				Platform::DisconnectUiaForWidgetTree(dialogGuard);
				dialogGuard->deleteLater();
			}
			if (!accepted || !guard || !store) return;
			auto cancelled = std::make_shared<std::atomic_bool>(false);
			auto *progress = new QProgressDialog(
				QCoreApplication::translate("MeetingUI", "Exporting telemetry report..."),
				QCoreApplication::translate("MeetingUI", "Cancel"), 0, 0, guard);
			progress->setAttribute(Qt::WA_DeleteOnClose);
			progress->setWindowModality(Qt::WindowModal);
			progress->setMinimumDuration(0);
			progress->show();
			const QPointer<QProgressDialog> progressGuard(progress);
			QObject::connect(progress, &QProgressDialog::canceled, progress,
				[cancelled] { cancelled->store(true, std::memory_order_release); });
			const auto destination = cohavora::platform::PathFromQString(directory);
			const auto dispatcher = OpenMeeting::detail::QtDispatchEndpoint::Create();
			auto completion = [dispatcher, guard, progressGuard](livekit::telemetry::TelemetryExportResult exportResult) {
				if (dispatcher) dispatcher->Post([guard, progressGuard, exportResult = std::move(exportResult)] {
					if (progressGuard) progressGuard->close();
					if (!guard) return;
					auto *message = new QMessageBox(guard);
					message->setAttribute(Qt::WA_DeleteOnClose);
					message->setWindowModality(Qt::WindowModal);
					message->setObjectName(QStringLiteral("meetingTelemetryExportResult"));
					message->setWindowTitle(QCoreApplication::translate(
						"MeetingUI", "Telemetry export"));
					message->setIcon(exportResult.success
						? QMessageBox::Information : QMessageBox::Warning);
					message->setText(exportResult.success
						? QCoreApplication::translate("MeetingUI", "Report exported")
						: QCoreApplication::translate("MeetingUI", "Export failed: %1")
							.arg(QString::fromStdString(exportResult.reason)));
					if (exportResult.success) {
						message->setInformativeText(cohavora::platform::QStringFromPath(exportResult.report_directory));
					}
					AppTheme::setTone(*message, AppTheme::Tone::Dark);
					message->setStandardButtons(QMessageBox::Ok);
					if (auto *dismiss = message->button(QMessageBox::Ok))
						dismiss->setObjectName(QStringLiteral("meetingTelemetryExportDismiss"));
					const QPointer<QMessageBox> msgGuard(message);
					QObject::connect(message, &QMessageBox::finished, message, [msgGuard](int) {
						if (msgGuard) {
							Platform::DisconnectUiaForWidgetTree(msgGuard);
							msgGuard->deleteLater();
						}
					});
					message->open();
				});
			};
			if (record_id.empty())
				store->ExportCurrent(destination, std::move(completion), cancelled);
			else
				store->ExportReport(std::move(record_id), destination,
					std::move(completion), cancelled, first_utc_ms, last_utc_ms,
					std::move(frame_trace_snapshot_json));
		});
	dialog->open();
}

namespace {
QString PipelineText(const char *key) {
    return QCoreApplication::translate("MeetingUI", key);
}

double PipelineNumber(const QVariant &v) {
    if (v.isNull()) return -1;
    switch (v.type()) {
    case QVariant::UInt: case QVariant::Int: case QVariant::ULongLong:
    case QVariant::LongLong: case QVariant::Double: {
        bool ok = false;
        const auto n = v.toDouble(&ok);
        return ok && std::isfinite(n) && n >= 0 ? n : -1;
    }
    default: return -1;
    }
}

QString PipelineStatus(const QString &reason) {
    if (reason == "ok") return PipelineText("Valid");
    if (reason == "warming_up") return PipelineText("Waiting for next window");
    if (reason == "no_samples") return PipelineText("No valid samples");
    if (reason == "counter_reset") return PipelineText("Counters reset");
    if (reason == "unsupported") return PipelineText("Unsupported by backend");
    if (reason == "expired") return PipelineText("Expired");
    if (reason == "not_applicable") return PipelineText("Not applicable");
    if (reason == "remote_window_unknown") return PipelineText("Remote window unknown");
    if (reason == "not_reported" || reason.isEmpty()) return PipelineText("Not reported");
    return PipelineText("Invalid sample");
}

QString FormatPipelineValue(double value, QString unit) {
    if (value < 1 && value > 0 && unit != "ms/packet" && unit.startsWith("ms")) {
        unit.replace(0, 2, QStringLiteral("µs"));
        value *= 1000;
    }
    return QString::number(value, 'g', 7) + QLatin1Char(' ') + unit;
}
} // namespace

std::vector<QStringList> PipelineLatencyTableRows(const QVariantMap &projection) {
    std::vector<QStringList> rows;
    const auto missing = QStringLiteral("--");
    const auto unknown = PipelineText("Unknown");
    const auto invalid = PipelineText("Invalid sample");
    const auto unreported = PipelineText("Not reported");
    const auto enabled = projection.value("enabled");
    const auto age = PipelineNumber(projection.value("ageMs"));
    const auto lifetime = std::chrono::duration_cast<std::chrono::milliseconds>(
        livekit::telemetry::kPipelineLifetime).count();
    const auto samples = projection.value("rows").toList();
    const auto snapshotRevision = QStringLiteral("r%1").arg(projection.value("revision").toString());
    const auto notice = [&](const QString &status) {
        rows.push_back({PipelineText("Pipeline latency"), missing, status, {}, {}, {}, {}});
    };
    if (projection.isEmpty()) notice(PipelineText("Waiting for session samples"));
    else if (projection.value("invalid").toBool() || enabled.type() != QVariant::Bool) notice(invalid);
    else if (!enabled.toBool()) notice(PipelineText("Sampling disabled"));
    else if (samples.empty()) notice(PipelineText("Waiting for video samples"));
    bool audioShown = false;
    for (const auto &entry : samples) {
        if (enabled.type() != QVariant::Bool || !enabled.toBool() || projection.value("invalid").toBool()) break;
        const auto sample = entry.toMap();
        const auto metrics = sample.value("metrics").toMap();
        if (!sample.contains("metrics")) { notice(PipelineText("Unsupported")); continue; }
        const auto room = sample.value("kind") == "room_audio";
        const auto index = PipelineNumber(sample.value("trackIndex"));
        const auto revision = PipelineNumber(sample.value("revision"));
        if (metrics.empty() || age < 0 || revision < 1 || (!room &&
                (sample.value("local").type() != QVariant::Bool || index < 1 || std::floor(index) != index))) {
            notice(invalid);
            continue;
        }
        const bool local = sample.value("local").toBool();
        const auto track = PipelineText(local ? "Local video" : "Remote video") + QStringLiteral(" #%1").arg(index);
        const auto remoteAge = PipelineNumber(sample.value("remoteAgeMs"));
        const auto add = [&](const char *label, const char *key, bool remote = false, bool audio = false) {
            const auto metric = metrics.value(QString::fromLatin1(key)).toMap();
            const auto value = PipelineNumber(metric.value("value"));
            const auto count = PipelineNumber(metric.value("sampleCount"));
            const auto start = PipelineNumber(metric.value("windowStartUs"));
            const auto end = PipelineNumber(metric.value("windowEndUs"));
            const auto resolution = PipelineNumber(metric.value("resolutionUs"));
            const auto unit = metric.value("unit").toString();
            const auto availability = metric.value("availability").toString();
            const auto reason = metric.value("reason").toString();
            const auto source = metric.value("source").toString();
            const bool link = metric.value("scope") == "link";
            const bool safeSource = !source.isEmpty() && source.size() <= 96 && IsSafeTelemetryDisplayEntry("source", source);
            auto status = PipelineStatus(reason);
            auto text = missing;
            const bool remoteUnknown = remote && reason == "remote_window_unknown";
            if (availability == "stale" || age > lifetime ||
                    (remote && remoteAge >= 0 && remoteAge + age > lifetime)) {
                status = PipelineText("Expired");
            } else if (availability == "valid") {
                const bool single = reason == "single_packet";
                const bool coarse = reason == "quantized_zero";
                if (value < 0 || !safeSource || PipelineNumber(metric.value("revision")) != revision ||
                        metric.value("metric") != QString::fromLatin1(key) ||
                        !(unit == "ms" || unit == "ms/frame" || unit == "ms/packet" ||
                          unit == "ms/sample" || unit == "ms/output" || unit == "µs") ||
                        (!link && !remoteUnknown &&
                        (count < 1 || std::floor(count) != count || start < 0 || end < start)) ||
                        (remote && remoteAge < 0) || (single && value != 0) ||
                        (coarse && (value != 0 || resolution <= 0)) ||
                        !(reason == "ok" || single || coarse || remoteUnknown)) {
                    status = invalid;
                } else if (single) {
                    text = PipelineText("0 µs (single packet)");
                    status = PipelineText("Valid");
                } else {
                    text = FormatPipelineValue(value, unit);
                    if (coarse) status = PipelineText("Reported zero, clock resolution %1")
                        .arg(FormatPipelineValue(resolution / 1000.0, QStringLiteral("ms")));
                }
            } else if (reason == "ok" || reason == "remote_window_unknown" ||
                    (availability == "invalid" && reason != "counter_reset")) {
                status = invalid;
            }
            QString window = !remoteUnknown && start >= 0 && end >= start
                ? QStringLiteral("%1–%2 ms").arg(start / 1000., 0, 'f', 3).arg(end / 1000., 0, 'f', 3)
                : unknown;
            window += QStringLiteral(" · r%1").arg(revision, 0, 'f', 0);
            if (remote && remoteAge >= 0) window += PipelineText(" · Received %1 ms ago").arg(remoteAge + age);
            const auto scope = audio ? PipelineText("Room") : link ? PipelineText("Link") : track;
            rows.push_back({PipelineText(label), text, status, scope,
                count >= 0 && !remoteUnknown ? QString::number(count, 'f', 0) : unknown, window,
                safeSource ? source : unreported});
        };
        if (!room) {
            add("Capture preprocessing", "captureMs", !local);
            add("Encode", "encodeMs", !local);
            add("Send queue per packet", "sendQueueMs", !local);
            add(local ? "Publisher link RTT" : "Subscriber link RTT", "linkRttMs");
            if (!local) {
                add("Network estimate (both RTTs)", "networkRttEstimateMs", true);
                add("Multi-packet assembly", "assemblyMs");
                add("Jitter buffer", "jitterBufferMs");
                add("Decode", "decodeMs");
                add("Decode delivery to first submit", "renderMs");
                add("Track draw and submit", "renderDrawMs");
            }
        }
        if (!audioShown && metrics.contains("audioPlayoutMs")) {
            add("Room audio playout", "audioPlayoutMs", false, true);
            audioShown = true;
        }
    }
    const auto count = PipelineNumber(projection.value("presentCount"));
    const auto total = PipelineNumber(projection.value("presentUs"));
    if (count > 0) {
        rows.push_back({PipelineText("Present blocking time"), total >= 0
            ? FormatPipelineValue(total, QStringLiteral("µs")) : missing, total >= 0 ? PipelineText("Valid") : invalid,
            PipelineText("Canvas"), QString::number(count, 'f', 0), PipelineText("Session total") +
            QStringLiteral(" · ") + snapshotRevision, QStringLiteral("render.stage.present_block.total")});
    }
    return rows;
}

QTableView *MakePipelineLatencyTable(QWidget *parent) {
    auto *table = MakeTelemetryTable(parent, {PipelineText("Metric"), PipelineText("Value"),
        PipelineText("Availability / reason"), PipelineText("Scope"), PipelineText("Samples"),
        PipelineText("Window / revision"), PipelineText("Source")});
    table->setAccessibleName(PipelineText("Pipeline latency"));
    table->setAccessibleDescription(PipelineText("Independent measurements. Windows may overlap. Do not sum."));
    table->setSelectionBehavior(QAbstractItemView::SelectItems);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setTabKeyNavigation(false);
    table->setWordWrap(false);
    table->horizontalHeader()->setStretchLastSection(false);
    return table;
}

void ShowPipelineLatency(QTableView *table, const QVariantMap &projection) {
    std::vector<std::vector<TelemetryTableCell>> cells;
    for (const auto &row : PipelineLatencyTableRows(projection)) {
        auto &line = cells.emplace_back();
        for (const auto &value : row) line.push_back({value, value, {}});
    }
    const bool layoutChanged = table->model()->rowCount() != static_cast<int>(cells.size());
    static_cast<TelemetryTableModel *>(table->model())->setRows(std::move(cells));
    if (layoutChanged) table->resizeColumnsToContents();
}

QDialog *OpenTelemetryDetailsDialog(
	QWidget *parent,
	const QVariantMap &snapshot,
	const QString &frameTraceJson,
	const QString &activeSessionId) {
	auto *dialog = new QDialog(parent);
	dialog->setObjectName(QStringLiteral("telemetryDetailsDialog"));
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	AppTheme::configureModelessWindow(*dialog);
	dialog->setWindowFlag(Qt::WindowMinimizeButtonHint, false);
	dialog->setWindowTitle(QCoreApplication::translate("MeetingUI", "Meeting telemetry"));
	dialog->resize(900, 640);
	dialog->setMinimumSize(680, 480);
	AppTheme::setTone(*dialog, AppTheme::Tone::Dark);
    AppTheme::setStyleVariant(*dialog,"telemetry-panel");

	auto *layout = new QVBoxLayout(dialog);
	layout->setContentsMargins(16, 16, 16, 16);
	layout->setSpacing(12);
	auto *headline=new QFrame(dialog);
    headline->setObjectName(QStringLiteral("telemetryHealth"));
    Style::setSurfaceRole(*headline, Style::SurfaceRole::Banner);
    auto *head=new QHBoxLayout(headline);
    auto *title=new QLabel(QCoreApplication::translate("MeetingUI", "Snapshot"),headline);
    title->setObjectName(QStringLiteral("telemetryBadge"));
    Style::setSurfaceRole(*title, Style::SurfaceRole::Banner);
    Style::setSizeVariant(*title, Style::SizeVariant::Compact);
    Style::setTypographyRole(*title, Style::TypographyRole::Caption);
    head->addWidget(title);
    auto *summary=new QLabel(QCoreApplication::translate("MeetingUI", "Session %1    Admission %2    Reconnects %3    Path switches %4")
        .arg(TelemetryValue(snapshot,"sessionDurationMs","ms"),TelemetryValue(snapshot,"admissionToUsableMs","ms"),
            TelemetryValue(snapshot,"reconnectEpisodes"),snapshot.value("mediaPathAvailability")=="VALID"
                ? TelemetryValue(snapshot,"mediaPathSwitches") : QStringLiteral("--")),headline);
    summary->setObjectName(QStringLiteral("telemetryLiveSummary"));
    summary->setWordWrap(true);
    Style::setTypographyRole(*summary, Style::TypographyRole::Body);
    head->addWidget(summary,1);
    layout->addWidget(headline);
    auto *tabs = new QTabWidget(dialog);
	tabs->setObjectName(QStringLiteral("telemetryTabs"));
	layout->addWidget(tabs, 1);

	const auto addSummaryPage = [&](const QString &objectName, const QString &title,
			const std::vector<std::array<QString, 4>> &rows) {
		auto *table = MakeTelemetryTable(tabs, {
			QCoreApplication::translate("MeetingUI", "Metric"),
			QCoreApplication::translate("MeetingUI", "Value"),
			QCoreApplication::translate("MeetingUI", "Availability"),
			QCoreApplication::translate("MeetingUI", "Reason / boundary")});
		table->setObjectName(objectName);
		for (const auto &row : rows) AddTelemetryRow(table, {row[0], row[1], row[2], row[3]});
		table->setAccessibleName(title);
        tabs->addTab(table, title);
        if (objectName == QStringLiteral("telemetryOverview")) tabs->setCurrentWidget(table);
	};

    if (snapshot.contains(QStringLiteral("statsSamplingEnabled")) &&
        !snapshot.value(QStringLiteral("statsSamplingEnabled")).toBool()) {
        auto *notice = new QLabel(QCoreApplication::translate("MeetingUI",
            "WebRTC sampling was off at capture. Network and media statistics are unavailable."), dialog);
        notice->setWordWrap(true);
        layout->insertWidget(1, notice);
    }
    if (snapshot.contains(QStringLiteral("pipelineLatency"))) {
        auto *table = MakePipelineLatencyTable(tabs);
        table->setObjectName(QStringLiteral("telemetrySnapshotPipeline"));
        ShowPipelineLatency(table, snapshot.value(QStringLiteral("pipelineLatency")).toMap());
        tabs->addTab(table, table->accessibleName());
    }

    std::string sanitizedFrameTraceDump;
    if (!frameTraceJson.isEmpty()) {
        const auto sanitizedFt = livekit::telemetry::frame_trace::SanitizeFrameTraceSnapshotJson(
            frameTraceJson.toStdString());
        if (sanitizedFt.is_object() &&
            !livekit::telemetry::frame_trace::IsFrameTraceSnapshotIdle(sanitizedFt)) {
            sanitizedFrameTraceDump = sanitizedFt.dump();
            auto *ftScroll = new QScrollArea(tabs);
            ftScroll->setWidgetResizable(true);
            ftScroll->setFrameShape(QFrame::NoFrame);
            ftScroll->setObjectName(QStringLiteral("telemetrySnapshotFrameTrace"));
            ftScroll->viewport()->setAutoFillBackground(false);
            Style::setSurfaceRole(*ftScroll->viewport(), Style::SurfaceRole::ContentTransparent);
            auto *ftContent = new QWidget(ftScroll);
            ftContent->setAutoFillBackground(false);
            Style::setSurfaceRole(*ftContent, Style::SurfaceRole::ContentTransparent);
            auto *ftLayout = new QVBoxLayout(ftContent);
            ftLayout->setSpacing(10);

            auto initialView = BuildFrameTraceView(sanitizedFrameTraceDump);
            auto *ftTrackCombo = createElidedAccessibleComboBox(ftContent);
            ftTrackCombo->setObjectName(QStringLiteral("telemetrySnapshotFrameTraceTrack"));
            ftTrackCombo->setAccessibleName(QCoreApplication::translate("MeetingUI", "Frame trace target track"));
            AppTheme::setStyleVariant(*ftTrackCombo, "compact-choice");
            for (const auto &sid : initialView.trackSids) {
                ftTrackCombo->addItem(sid, sid);
            }
            ftTrackCombo->setCurrentIndex(std::max<int>(0, static_cast<int>(initialView.trackSids.indexOf(initialView.selectedTrackSid))));
            ftTrackCombo->setVisible(initialView.trackSids.size() > 1);
            ftLayout->addWidget(ftTrackCombo);

            auto *ftBanner = new QLabel(initialView.bannerText, ftContent);
            ftBanner->setObjectName(QStringLiteral("telemetrySnapshotFrameTraceBanner"));
            ftBanner->setWordWrap(true);
            ftLayout->addWidget(ftBanner);

            auto *ftMeta = new QLabel(initialView.metaText, ftContent);
            ftMeta->setObjectName(QStringLiteral("telemetrySnapshotFrameTraceMeta"));
            ftMeta->setWordWrap(true);
            ftMeta->setTextInteractionFlags(Qt::TextSelectableByMouse);
            ftLayout->addWidget(ftMeta);

            auto *ftTable = MakeFrameTraceTable(ftContent);
            ftTable->setObjectName(QStringLiteral("telemetrySnapshotFrameTraceTable"));
            ftTable->setMinimumHeight(320);
            ShowFrameTraceTable(ftTable, initialView.stageRows, true);
            ftLayout->addWidget(ftTable, 1);

            auto *ftNote = new QLabel(FrameTraceUnavailableNote(), ftContent);
            ftNote->setWordWrap(true);
            ftLayout->addWidget(ftNote);

            QObject::connect(ftTrackCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
                ftScroll, [ftTrackCombo, ftBanner, ftMeta, ftTable, sanitizedFrameTraceDump](int) {
                    const auto updated = BuildFrameTraceView(
                        sanitizedFrameTraceDump, ftTrackCombo->currentData().toString());
                    ftBanner->setText(updated.bannerText);
                    ftMeta->setText(updated.metaText);
                    ShowFrameTraceTable(ftTable, updated.stageRows, true);
                });

            ftScroll->setWidget(ftContent);
            tabs->addTab(ftScroll, QCoreApplication::translate("MeetingUI", "Frame Trace"));
        }
    }

	addSummaryPage(QStringLiteral("telemetryOverview"), QCoreApplication::translate("MeetingUI", "Overview"), {
		{QCoreApplication::translate("MeetingUI", "Session"),
		 TelemetryValue(snapshot, "sessionGeneration"),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("availability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("reason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Coverage"),
		 QString::number(snapshot.value(QStringLiteral("coverage")).toDouble() * 100.0, 'f', 1) + QStringLiteral(" %"),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("availability")).toString()), QString()},
		{QCoreApplication::translate("MeetingUI", "Session / usable duration"),
		 TelemetryValue(snapshot, "sessionDurationMs", "ms") + QStringLiteral(" / ") +
		 TelemetryValue(snapshot, "usableDurationMs", "ms"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("usableDurationAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("usableDurationReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Admission to usable meeting"),
		 TelemetryValue(snapshot, "admissionToUsableMs", "ms"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("admissionToUsableAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("admissionToUsableReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Schema / definition"),
		 QStringLiteral("%1 / %2").arg(
			snapshot.value(QStringLiteral("schemaVersion")).toString(),
			snapshot.value(QStringLiteral("definitionVersion")).toString()),
		 LocalizeTelemetryDisplayText(QStringLiteral("VALID")),
		 LocalizeTelemetryDisplayText(QStringLiteral("local-safe-snapshot"))},
		{QCoreApplication::translate("MeetingUI", "First decoded video"),
		 TelemetryValueWithFallback(snapshot, "firstSubscribeToFirstDecodedMs", "lastSubscribeToFirstDecodedMs", "ms"),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("firstVideoAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("firstVideoMeasurementPoint")).toString())},
		{QCoreApplication::translate("MeetingUI", "First visible render"),
		 QCoreApplication::translate("MeetingUI", "admission %1 / subscription %2")
			 .arg(TelemetryValueWithFallback(snapshot, "firstAdmissionToFirstRenderMs", "lastAdmissionToFirstRenderMs", "ms"),
				  TelemetryValueWithFallback(snapshot, "firstSubscribeToFirstRenderMs", "lastSubscribeToFirstRenderMs", "ms")),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("renderFirstFrameAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("renderMeasurementPoint")).toString())},
		{QCoreApplication::translate("MeetingUI", "First remote PCM"),
		 TelemetryValueWithFallback(snapshot, "firstSubscribeToFirstPcmMs", "lastSubscribeToFirstPcmMs", "ms"),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("firstAudioAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("firstAudioMeasurementPoint")).toString())},
		{QCoreApplication::translate("MeetingUI", "Active operations"),
		 TelemetryValue(snapshot, "operationsInflight"),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("availability")).toString()), QString()},
	});

	addSummaryPage(QStringLiteral("telemetryMediaQoe"), QCoreApplication::translate("MeetingUI", "Media QoE"), {
		{QCoreApplication::translate("MeetingUI", "Local publish media"),
		 TelemetryValue(snapshot, "localPublishNoMedia"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("localPublishMediaAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("localPublishMediaReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Publish to injection / encode / send"),
		 TelemetryValue(snapshot, "lastPublishToVideoInjectionMs", "ms") + QStringLiteral(" / ") +
		 TelemetryValue(snapshot, "lastPublishToVideoEncodeMs", "ms") + QStringLiteral(" / ") +
		 TelemetryValue(snapshot, "lastPublishToRtpSendMs", "ms"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("localRtpSendAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("localRtpSendReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Subscribed media delivery"),
		 QCoreApplication::translate("MeetingUI", "%1 delivered / %2 expected; %3 timeout")
			 .arg(TelemetryValue(snapshot, "deliveredRemoteSubscriptions"),
				  TelemetryValue(snapshot, "expectedRemoteSubscriptions"),
				  TelemetryValue(snapshot, "remoteSubscriptionNoMedia")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("subscriptionMediaAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("subscriptionMediaReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Native video freezes"),
		 TelemetryValue(snapshot, "nativeVideoFreezeCount"),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("nativeVideoFreezeAvailability")).toString()),
		 TelemetryValue(snapshot, "nativeVideoFreezeDurationMs", "ms")},
		{QCoreApplication::translate("MeetingUI", "Video quality limitation"),
		 TelemetryDisplayList(snapshot, "videoQualityLimitationCurrent"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("videoQualityLimitationAvailability")).toString()),
		 QCoreApplication::translate("MeetingUI", "CPU %1 ms / bandwidth %2 ms")
			 .arg(TelemetryValue(snapshot, "windowVideoQualityCpuDurationMs"),
				  TelemetryValue(snapshot, "windowVideoQualityBandwidthDurationMs"))},
		{QCoreApplication::translate("MeetingUI", "Video pipeline frames"),
		 QCoreApplication::translate("MeetingUI", "receive %1 / decode %2 / drop %3; encode %4 / send %5")
			 .arg(TelemetryValue(snapshot, "windowInboundVideoFramesReceived"),
				  TelemetryValue(snapshot, "windowInboundVideoFramesDecoded"),
				  TelemetryValue(snapshot, "windowInboundVideoFramesDropped"),
				  TelemetryValue(snapshot, "windowOutboundVideoFramesEncoded"),
				  TelemetryValue(snapshot, "windowOutboundVideoFramesSent")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("videoPipelineAvailability")).toString()),
		 QCoreApplication::translate("MeetingUI", "Inbound drop %1")
			 .arg(TelemetryRatioPercent(snapshot, "inboundVideoFrameDropRatio"))},
		{QCoreApplication::translate("MeetingUI", "Video source / FPS delta"),
		 QCoreApplication::translate("MeetingUI", "%1x%2 @ %3 fps; delta %4")
			 .arg(TelemetryValue(snapshot, "videoSourceWidth"),
				  TelemetryValue(snapshot, "videoSourceHeight"),
				  TelemetryValue(snapshot, "videoSourceFps"),
				  TelemetrySignedDouble(snapshot, "videoSourceVsEncodedFpsDelta", "fps")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("videoSourceAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("videoSourceReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Video codec / implementation / layers"),
		 TelemetryDisplayList(snapshot, "inboundVideoCodecs") + QStringLiteral(" / ") +
			 TelemetryDisplayList(snapshot, "outboundVideoCodecs"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("videoCodecAvailability")).toString()),
		 QCoreApplication::translate("MeetingUI", "decoder %1; encoder %2; layers %3")
			 .arg(TelemetryDisplayList(snapshot, "decoderImplementations"),
				  TelemetryDisplayList(snapshot, "encoderImplementations"),
				  TelemetryDisplayList(snapshot, "outboundVideoLayers"))},
		{QCoreApplication::translate("MeetingUI", "Video publish requested / effective / observed"),
		 TelemetryDisplayList(snapshot, "videoPublishRequestedCodecs") + QStringLiteral(" / ") +
			 TelemetryDisplayList(snapshot, "videoPublishEffectiveCodecs") + QStringLiteral(" / ") +
			 TelemetryDisplayList(snapshot, "videoPublishObservedCodecs"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("videoPublishPlanAvailability")).toString()),
		 QCoreApplication::translate("MeetingUI", "source %1; mode %2; fallback %3")
			 .arg(TelemetryDisplayList(snapshot, "videoPublishSources"),
				  TelemetryDisplayList(snapshot, "videoPublishModes"),
				  TelemetryDisplayList(snapshot, "videoPublishFallbackReasons"))},
#if defined(COHAVORA_HAS_LINUX_HW_ENCODERS)
		{QCoreApplication::translate("MeetingUI", "Linux video encoder"),
		 LinuxVideoEncoderDisplay(snapshot), QString(),
		 QCoreApplication::translate("MeetingUI", "Status follows encoded frames from the current publication.")},
#endif
        {QCoreApplication::translate("MeetingUI", "Video send queue"),
         TelemetryValue(snapshot, "videoSendQueueMsPerPacket", "ms/packet"), QString(), QString()},
        {QCoreApplication::translate("MeetingUI", "Video packet assembly"),
         TelemetryValue(snapshot, "videoAssemblyMsPerFrame", "ms/frame"), QString(), QString()},
        {QCoreApplication::translate("MeetingUI", "Video jitter buffer"),
         TelemetryValue(snapshot, "videoJitterBufferMsPerFrame", "ms/frame"), QString(), QString()},
		{QCoreApplication::translate("MeetingUI", "Video processing average"),
		 QCoreApplication::translate("MeetingUI", "decode %1 ms/frame / encode %2 ms/frame")
			 .arg(TelemetryValue(snapshot, "videoDecodeMsPerFrame"),
				  TelemetryValue(snapshot, "videoEncodeMsPerFrame")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("videoProcessingAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("videoProcessingReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Visible render stalls"),
		 TelemetryValue(snapshot, "renderStallCount"),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("renderStallAvailability")).toString()),
		 TelemetryValue(snapshot, "renderStallDurationMs", "ms") + QStringLiteral(" / ") +
		 snapshot.value(QStringLiteral("renderStallAlgorithm")).toString()},
		{QCoreApplication::translate("MeetingUI", "Render CPU stages"),
		 QCoreApplication::translate("MeetingUI", "convert %1 / upload %2 / draw %3 / present block %4")
			 .arg(TelemetryValue(snapshot, "renderConvertMaxUs", "us"),
				  TelemetryValue(snapshot, "renderUploadMaxUs", "us"),
				  TelemetryValue(snapshot, "renderDrawMaxUs", "us"),
				  TelemetryValue(snapshot, "renderPresentBlockMaxUs", "us")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("renderStageAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("renderGpuExecutionReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Render cadence / frame age"),
		 QCoreApplication::translate("MeetingUI", "%1 fps; P50/P95/P99 %2 / %3 / %4 ms; age %5 / %6 ms")
			 .arg(TelemetryValue(snapshot, "renderSubmitFps"),
				  TelemetryValue(snapshot, "renderIntervalP50Ms"),
				  TelemetryValue(snapshot, "renderIntervalP95Ms"),
				  TelemetryValue(snapshot, "renderIntervalP99Ms"),
				  TelemetryValue(snapshot, "renderAverageFrameAgeMs"),
				  TelemetryValue(snapshot, "renderMaximumFrameAgeMs")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("renderFrameAgeAvailability")).toString()),
		 QCoreApplication::translate("MeetingUI", "target %1 ms; visible %2, hidden %3, minimized %4")
			 .arg(TelemetryValue(snapshot, "renderTargetIntervalMs"),
				  TelemetryValue(snapshot, "renderExpectedBindings"),
				  TelemetryValue(snapshot, "renderHiddenBindings"),
				  TelemetryValue(snapshot, "renderMinimizedBindings"))},
		{QCoreApplication::translate("MeetingUI", "Render backend / router drops"),
		 TelemetryDisplayList(snapshot, "renderRequestedBackend") + QStringLiteral(" -> ") +
			 TelemetryDisplayList(snapshot, "renderActualBackend"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("renderPipelineAvailability")).toString()),
		 QCoreApplication::translate("MeetingUI", "replace %1; capacity %2; invalid %3; conversion %4; fallback %5")
			 .arg(TelemetryValue(snapshot, "renderRouterReplaced"),
				  TelemetryValue(snapshot, "renderRouterDroppedCapacity"),
				  TelemetryValue(snapshot, "renderRouterDroppedInvalid"),
				  TelemetryValue(snapshot, "renderQtConversionFailures"),
				  TelemetryDisplayList(snapshot, "renderFallbackReason"))},
		{QCoreApplication::translate("MeetingUI", "Audio concealment"),
		 TelemetryRatioPercent(snapshot, "audioConcealedRatio"),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("audioConcealmentAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("audioConcealmentReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Jitter buffer delay"),
		 TelemetryValue(snapshot, "audioJitterBufferDelayMs", "ms"),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("audioJitterBufferAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("audioJitterBufferReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Audio source / ERL / ERLE"),
		 QCoreApplication::translate("MeetingUI", "level %1 / ERL %2 / ERLE %3")
			 .arg(TelemetryValue(snapshot, "audioSourceLevel"),
				  TelemetrySignedDouble(snapshot, "audioSourceEchoReturnLossDb", "dB"),
				  TelemetrySignedDouble(snapshot, "audioSourceEchoReturnLossEnhancementDb", "dB")),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("audioSourceAvailability")).toString()) +
			 QStringLiteral(" / ") +
			 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("audioEchoAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("audioEchoReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Reconnect video / audio / render"),
		 TelemetryValue(snapshot, "lastReconnectStableVideoMs", "ms") + QStringLiteral(" / ") +
		 TelemetryValue(snapshot, "lastReconnectStableAudioMs", "ms") + QStringLiteral(" / ") +
		 TelemetryValue(snapshot, "lastReconnectStableRenderMs", "ms"),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("reconnectRenderAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("reconnectRenderReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Reconnect episode density"),
		 QCoreApplication::translate("MeetingUI", "%1 episodes / %2 per hour")
			 .arg(TelemetryValue(snapshot, "reconnectEpisodes"),
				  TelemetryValue(snapshot, "reconnectEpisodesPerHour")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("reconnectDensityAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("reconnectDensityReason")).toString())},
	});

	addSummaryPage(QStringLiteral("telemetryNetworkDevices"), QCoreApplication::translate("MeetingUI", "Network and devices"), {
		{QCoreApplication::translate("MeetingUI", "RTP media bitrate inbound / outbound"),
		 TelemetryRateMbps(snapshot, "inboundRtpBitrateBps") +
			 QStringLiteral(" / ") +
			 TelemetryRateMbps(snapshot, "outboundRtpBitrateBps"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("inboundRtpTrafficAvailability")).toString()) +
			 QStringLiteral(" / ") + LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("outboundRtpTrafficAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("inboundRtpTrafficReason")).toString()) +
			 QStringLiteral(" / ") + LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("outboundRtpTrafficReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Inbound RTP loss / jitter"),
		 TelemetryRatioPercent(snapshot, "inboundPacketLossRatio") +
			 QStringLiteral(" / ") + TelemetryValue(snapshot, "inboundJitterMaxMs", "ms"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("inboundPacketLossAvailability")).toString()) +
			 QStringLiteral(" / ") + LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("inboundJitterAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("inboundPacketLossReason")).toString()) +
			 QStringLiteral(" / ") + LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("inboundJitterReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Remote RTCP RTT / loss"),
		 TelemetryValue(snapshot, "remoteRtcpCurrentRttMaxMs", "ms") +
			 QStringLiteral(" / ") +
			 TelemetryValue(snapshot, "remoteRtcpWindowAverageRttMs", "ms") +
			 QStringLiteral(" / ") +
			 TelemetryRatioPercent(snapshot, "remoteRtcpFractionLostMax"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("remoteRtcpAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("remoteRtcpReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Remote outbound RTCP (SR)"),
		 QCoreApplication::translate("MeetingUI", "%1 / %2 / SR %3")
			 .arg(TelemetryValue(snapshot, "remoteOutboundRtcpRttMaxMs", "ms"),
				  TelemetryValue(snapshot, "remoteOutboundRtcpWindowAverageRttMs", "ms"),
				  TelemetryValue(snapshot, "remoteOutboundRtcpReportsSent")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("remoteOutboundRtcpAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("remoteOutboundRtcpReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Retransmission inbound / outbound"),
		 TelemetryRatioPercent(snapshot, "inboundRetransmittedPacketRatio") +
			 QStringLiteral(" / ") +
			 TelemetryRatioPercent(snapshot, "outboundRetransmittedPacketRatio"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("networkRecoveryAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("networkRetransmitRatioDenominator")).toString())},
		{QCoreApplication::translate("MeetingUI", "FEC / NACK / PLI / FIR window"),
		 QStringLiteral("%1 / %2 / %3 / %4").arg(
			 TelemetryValue(snapshot, "windowInboundFecPackets"),
			 TelemetryValue(snapshot, "windowInboundNackCount"),
			 TelemetryValue(snapshot, "windowInboundPliCount"),
			 TelemetryValue(snapshot, "windowInboundFirCount")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("networkRecoveryAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("networkRecoveryReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Selected media path"),
		 QStringLiteral("%1 / %2 / %3").arg(
			 TelemetryDisplayList(snapshot, "localCandidateTypes"),
			 TelemetryDisplayList(snapshot, "localNetworkTypes"),
			 TelemetryDisplayList(snapshot, "mediaProtocols")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("mediaPathAvailability")).toString()),
		 QCoreApplication::translate("MeetingUI", "switches %1; signaling transport excluded")
			 .arg(TelemetryValue(snapshot, "mediaPathSwitches"))},
		{QCoreApplication::translate("MeetingUI", "TURN relay / TCP mode"),
		 TelemetryDisplayList(snapshot, "relayProtocols") + QStringLiteral(" / ") +
			 TelemetryDisplayList(snapshot, "tcpTypes"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("mediaPathAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("mediaPathReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Selected path RTT / available bandwidth"),
		 TelemetryValue(snapshot, "mediaPathRttMaxMs", "ms") + QStringLiteral(" / ") +
			 TelemetryRateMbps(snapshot, "mediaAvailableOutgoingBitrateBps") +
			 QStringLiteral(" / ") +
			 TelemetryRateMbps(snapshot, "mediaAvailableIncomingBitrateBps"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("mediaPathRttAvailability")).toString()) +
			 QStringLiteral(" / ") + LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("mediaBandwidthAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("mediaPathRttReason")).toString()) +
			 QStringLiteral(" / ") + LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("mediaBandwidthReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Transport traffic window"),
		 QCoreApplication::translate("MeetingUI", "send %1 B / receive %2 B; %3 / %4 packets")
			 .arg(TelemetryValue(snapshot, "windowTransportBytesSent"),
				  TelemetryValue(snapshot, "windowTransportBytesReceived"),
				  TelemetryValue(snapshot, "windowTransportPacketsSent"),
				  TelemetryValue(snapshot, "windowTransportPacketsReceived")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("transportTrafficAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("transportTrafficReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Transport DTLS / connectivity / role"),
		 TelemetryDisplayList(snapshot, "transportDtlsStates") + QStringLiteral(" / ") +
			 TelemetryDisplayList(snapshot, "transportConnectivityStates") +
			 QStringLiteral(" / ") + TelemetryDisplayList(snapshot, "transportRoles"),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("transportStateAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("transportStateReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Data channels"),
		 QCoreApplication::translate("MeetingUI", "%1/%2 open (%3) [%4]")
			 .arg(TelemetryValue(snapshot, "dataChannelOpenCount"),
				  TelemetryValue(snapshot, "dataChannelCount"),
				  TelemetryDisplayList(snapshot, "dataChannelLabels"),
				  TelemetryDisplayList(snapshot, "dataChannelStates")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("dataChannelAvailability")).toString()),
		 QCoreApplication::translate("MeetingUI", "TX %1 (%2 B) / RX %3 (%4 B) / %5 msg/s")
			 .arg(TelemetryRateKbps(snapshot, "dataChannelTxBitrateBps"),
				  TelemetryValue(snapshot, "windowDataChannelBytesSent"),
				  TelemetryRateKbps(snapshot, "dataChannelRxBitrateBps"),
				  TelemetryValue(snapshot, "windowDataChannelBytesReceived"),
				  TelemetryValue(snapshot, "dataChannelMessageRate"))},
		{QCoreApplication::translate("MeetingUI", "Local device continuity"),
		 QCoreApplication::translate("MeetingUI", "%1 active / %2 expected; %3 stops, %4 ms")
			 .arg(TelemetryValue(snapshot, "activeLocalDeviceStreams"),
				  TelemetryValue(snapshot, "expectedLocalDeviceStreams"),
				  TelemetryValue(snapshot, "localDeviceUnexpectedStops"),
				  TelemetryValue(snapshot, "localDeviceInterruptionDurationMs")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("localDeviceContinuityAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("localDeviceContinuityReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Device format / video clock reset"),
		 QStringLiteral("%1 / %2").arg(
			 TelemetryValue(snapshot, "localDeviceFormatChanges"),
			 TelemetryValue(snapshot, "localDeviceClockResets")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("localDeviceContinuityAvailability")).toString()),
		 snapshot.value(QStringLiteral("localDeviceContinuityAlgorithm")).toString()},
		{QCoreApplication::translate("MeetingUI", "Native device open / OS hotplug"),
		 QStringLiteral("%1 / %2").arg(
			 LocalizeTelemetryDisplayText(snapshot.value(
				 QStringLiteral("deviceOpenAvailability")).toString()),
			 LocalizeTelemetryDisplayText(snapshot.value(
				 QStringLiteral("deviceHotplugAvailability")).toString())),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("deviceStateAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("deviceOpenReason")).toString()) + QStringLiteral(" / ") +
			 LocalizeTelemetryDisplayText(snapshot.value(
				 QStringLiteral("deviceHotplugReason")).toString())},
		{QCoreApplication::translate("MeetingUI", "Requested / effective local media"),
		 QCoreApplication::translate("MeetingUI", "microphone %1/%2; camera %3/%4")
			 .arg(TelemetryValue(snapshot, "microphoneRequested"),
				  TelemetryValue(snapshot, "microphoneEffective"),
				  TelemetryValue(snapshot, "cameraRequested"),
				  TelemetryValue(snapshot, "cameraEffective")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("deviceStateAvailability")).toString()),
		 QCoreApplication::translate("MeetingUI", "%1x%2 / %3 Hz / %4 channels")
			 .arg(TelemetryValue(snapshot, "actualCaptureWidth"),
				  TelemetryValue(snapshot, "actualCaptureHeight"),
				  TelemetryValue(snapshot, "actualCaptureSampleRate"),
				  TelemetryValue(snapshot, "actualCaptureChannels"))},
		{QCoreApplication::translate("MeetingUI", "Camera pipeline frames"),
		 QCoreApplication::translate("MeetingUI", "source %1; RTC input %2 / output %3 / dropped %4")
			 .arg(snapshot.value(QStringLiteral("cameraSourceAvailability")).toString() == QStringLiteral("VALID")
				  ? TelemetryValue(snapshot, "cameraSourceFrames") : QStringLiteral("--"),
				  snapshot.value(QStringLiteral("cameraRtcAvailability")).toString() == QStringLiteral("VALID")
				  ? TelemetryValue(snapshot, "cameraRtcInputFrames") : QStringLiteral("--"),
				  snapshot.value(QStringLiteral("cameraRtcAvailability")).toString() == QStringLiteral("VALID")
				  ? TelemetryValue(snapshot, "cameraRtcOutputFrames") : QStringLiteral("--"),
				  snapshot.value(QStringLiteral("cameraRtcAvailability")).toString() == QStringLiteral("VALID")
				  ? TelemetryValue(snapshot, "cameraRtcDroppedFrames") : QStringLiteral("--")),
		 LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("cameraSourceAvailability")).toString()) +
			 QStringLiteral(" / ") + LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("cameraRtcAvailability")).toString()),
		 QCoreApplication::translate("MeetingUI", "room %1 / publication %2; active %3")
			 .arg(TelemetryValue(snapshot, "cameraRoomGeneration"),
				  TelemetryValue(snapshot, "cameraPublicationEpoch"),
				  TelemetryValue(snapshot, "cameraPipelineActive"))},
		{QCoreApplication::translate("MeetingUI", "Device switch outcomes"),
		 QCoreApplication::translate("MeetingUI", "%1 attempts / %2 success / %3 failure / %4 timeout")
			 .arg(TelemetryValue(snapshot, "deviceSwitchAttempts"),
				  TelemetryValue(snapshot, "deviceSwitchSuccesses"),
				  TelemetryValue(snapshot, "deviceSwitchFailures"),
				  TelemetryValue(snapshot, "deviceSwitchTimeouts")),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("deviceFailureAvailability")).toString()),
		 LocalizeTelemetryDisplayText(snapshot.value(
			 QStringLiteral("deviceFailureReason")).toString())},
	});

	auto *operations = MakeTelemetryTable(tabs, {
		QCoreApplication::translate("MeetingUI", "Operation"),
		QCoreApplication::translate("MeetingUI", "Started / terminal"),
		QCoreApplication::translate("MeetingUI", "Success / failure / timeout / cancelled"),
        QCoreApplication::translate("MeetingUI", "Degraded / in progress"),
		QCoreApplication::translate("MeetingUI", "Last duration")});
	for (const auto &value : snapshot.value(QStringLiteral("operationSummaries")).toList()) {
		const auto item = value.toMap();
		AddTelemetryRow(operations, {
			LocalizeTelemetryDisplayText(item.value(QStringLiteral("kind")).toString()),
			QStringLiteral("%1 / %2").arg(item.value(QStringLiteral("started")).toString(),
				item.value(QStringLiteral("terminal")).toString()),
			QStringLiteral("%1 / %2 / %3 / %4").arg(
				item.value(QStringLiteral("success")).toString(),
				item.value(QStringLiteral("failure")).toString(),
				item.value(QStringLiteral("timeout")).toString(),
				item.value(QStringLiteral("cancelled")).toString()),
			QStringLiteral("%1 / %2").arg(TelemetryValue(item,"degradedSuccess"),TelemetryValue(item,"inflight")),
            TelemetryValue(item, "lastDurationMs", "ms")});
	}
	operations->setObjectName(QStringLiteral("telemetryOperations"));
	tabs->addTab(operations, QCoreApplication::translate("MeetingUI", "Operations"));

	auto *productChains = MakeTelemetryTable(tabs, {
		QCoreApplication::translate("MeetingUI", "Metric ID"),
		QCoreApplication::translate("MeetingUI", "Product-chain status"),
		QCoreApplication::translate("MeetingUI", "Reason / boundary")});
	for (const auto &value : snapshot.value(QStringLiteral("metricProductChains")).toList()) {
		const auto item = value.toMap();
		AddTelemetryRow(productChains, {
			item.value(QStringLiteral("metricId")).toString(),
			LocalizeTelemetryDisplayText(item.value(QStringLiteral("status")).toString()),
			LocalizeTelemetryDisplayText(item.value(QStringLiteral("reason")).toString())});
	}
	productChains->setObjectName(QStringLiteral("telemetryProductChains"));
	tabs->addTab(productChains,
		QCoreApplication::translate("MeetingUI", "Capability boundaries"));

	auto *resourcePage = new QWidget(tabs);
	auto *resourceLayout = new QVBoxLayout(resourcePage);
	const auto store = livekit::telemetry::InstalledTelemetryHistoryStore();
    auto records=store ? store->CurrentRecords() : std::vector<livekit::telemetry::SafeTelemetryRecordPtr>{};
    const auto generation=snapshot.value("sessionGeneration").toULongLong();
    const auto revision=snapshot.value("revision").toULongLong();
    std::erase_if(records,[&](const auto &record){
        return !record || (generation && record->snapshot.session_generation!=generation)
            || (revision && record->snapshot.revision>revision);
    });
    auto *trend=new QWidget(resourcePage);
    trend->setObjectName(QStringLiteral("telemetryTrend"));
    trend->setAccessibleName(QCoreApplication::translate("MeetingUI", "CPU and private memory trend"));
    auto *plots=new QHBoxLayout(trend);
    plots->setContentsMargins(0,0,0,0);
    TelemetryPanelModel model;
    if (!records.empty()) {
        model.BindSession({records.back()->anonymous_session_id,records.back()->snapshot.session_generation});
        model.Reconcile(records);
    }
    const auto frame=model.BuildFrame(300,records.empty()?TelemetryClock::now():records.back()->snapshot.generated_at);
    for (auto id:{MetricId::Cpu,MetricId::PrivateMemory}) {
        auto *chart=new TelemetryTimeSeriesWidget(trend);
        auto data=std::make_shared<ChartFrame>();
        data->begin=frame->begin; data->end=frame->end; data->timeOrigin=frame->timeOrigin;
        data->series.push_back(frame->series[static_cast<size_t>(id)]);
        chart->SetFrame(data);
        plots->addWidget(chart,1);
    }
    resourceLayout->addWidget(trend);
	auto *resources = MakeTelemetryTable(resourcePage, {
		QCoreApplication::translate("MeetingUI", "Metric"),
		QCoreApplication::translate("MeetingUI", "Current"),
		QCoreApplication::translate("MeetingUI", "Window"),
		QCoreApplication::translate("MeetingUI", "Availability")});
	AddTelemetryRow(resources, {QCoreApplication::translate("MeetingUI", "Process CPU"),
		TelemetryValue(snapshot, "processCpuPercent", "%"), QString(),
		LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("cpuAvailability")).toString())});
	AddTelemetryRow(resources, {QCoreApplication::translate("MeetingUI", "Private memory"),
		snapshot.value(QStringLiteral("memoryAvailability")).toString() == QStringLiteral("VALID")
			? QString::number(snapshot.value(QStringLiteral("privateBytes")).toULongLong() / 1048576.0, 'f', 1) + QStringLiteral(" MiB")
			: QStringLiteral("--"),
		snapshot.value("resourceTrendSamples").toULongLong() == 0 ||
            snapshot.value("memoryAvailability") != "VALID" ? QStringLiteral("--") :
        QStringLiteral("%1 - %2 MiB").arg(
			snapshot.value(QStringLiteral("minimumPrivateBytes")).toULongLong() / 1048576.0, 0, 'f', 1).arg(
			snapshot.value(QStringLiteral("maximumPrivateBytes")).toULongLong() / 1048576.0, 0, 'f', 1),
		LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("memoryAvailability")).toString())});
	AddTelemetryRow(resources, {QCoreApplication::translate("MeetingUI", "Threads / handles"),
		QStringLiteral("%1 / %2").arg(
			snapshot.value(QStringLiteral("processThreadCount")).toString(),
			snapshot.value(QStringLiteral("processHandleCount")).toString()),
		QCoreApplication::translate("MeetingUI", "samples=%1, coverage=%2%").arg(
			snapshot.value(QStringLiteral("resourceTrendSamples")).toString(),
			QString::number(snapshot.value(QStringLiteral("resourceTrendCoverage")).toDouble() * 100.0, 'f', 1)),
		LocalizeTelemetryDisplayText(snapshot.value(QStringLiteral("resourceTrendAvailability")).toString())});
	AddTelemetryRow(resources, {QCoreApplication::translate("MeetingUI", "Internal bindings / local streams / router slots"),
		QStringLiteral("%1 / %2 / %3").arg(
			TelemetryValue(snapshot, "activeNativeBindings"),
			TelemetryValue(snapshot, "activeLocalMediaStreams"),
			TelemetryValue(snapshot, "activeRouterSlots")),
		QString(), LocalizeTelemetryDisplayText(snapshot.value(
			QStringLiteral("internalResourceAvailability")).toString())});
	AddTelemetryRow(resources, {QCoreApplication::translate("MeetingUI", "Router submitted / replaced / capacity drops"),
		QStringLiteral("%1 / %2 / %3").arg(
			TelemetryValue(snapshot, "routerFramesSubmitted"),
			TelemetryValue(snapshot, "routerFramesReplaced"),
			TelemetryValue(snapshot, "routerCapacityDrops")),
		QString(), LocalizeTelemetryDisplayText(snapshot.value(
			QStringLiteral("routerQueueAvailability")).toString())});
	AddTelemetryRow(resources, {QCoreApplication::translate("MeetingUI", "Export queue / post-stop return"),
		LocalizeTelemetryDisplayText(snapshot.value(
			QStringLiteral("exportQueueAvailability")).toString()) + QStringLiteral(" / ") +
			LocalizeTelemetryDisplayText(snapshot.value(
				QStringLiteral("resourceReturnAvailability")).toString()),
		QString(), LocalizeTelemetryDisplayText(snapshot.value(
			QStringLiteral("resourceReturnReason")).toString())});
	AddTelemetryRow(resources, {QCoreApplication::translate("MeetingUI", "Typed anomaly density"),
		QCoreApplication::translate("MeetingUI", "%1 events / %2 per hour")
			.arg(TelemetryValue(snapshot, "stabilityAnomalies"),
				 TelemetryValue(snapshot, "stabilityAnomaliesPerHour")),
		QCoreApplication::translate("MeetingUI", "operation %1 / sampler %2 / device %3 / media %4")
			.arg(TelemetryValue(snapshot, "stabilityOperationFailures"),
				 TelemetryValue(snapshot, "stabilitySamplerInterruptions"),
				 TelemetryValue(snapshot, "stabilityDeviceStops"),
				 TelemetryValue(snapshot, "stabilityMediaFailures")),
		LocalizeTelemetryDisplayText(snapshot.value(
			QStringLiteral("stabilityAnomalyDensityAvailability")).toString())});
	resourceLayout->addWidget(resources, 1);
	resources->setObjectName(QStringLiteral("telemetryResources"));
	tabs->addTab(resourcePage, QCoreApplication::translate("MeetingUI", "Resources"));

	auto *timeline = MakeTelemetryTable(tabs, {
		QCoreApplication::translate("MeetingUI", "Time"),
		QCoreApplication::translate("MeetingUI", "Revision"),
		QCoreApplication::translate("MeetingUI", "Status"),
		QCoreApplication::translate("MeetingUI", "Video / audio / render"),
        QCoreApplication::translate("MeetingUI", "Changes since previous sample")});
	if (store) {
        const livekit::telemetry::Snapshot *previous=nullptr;
        for (const auto &record : records) {
            const auto &s=record->snapshot;
            QStringList events;
            if (previous && previous->session_generation==s.session_generation) {
                if (s.reconnect_episodes>previous->reconnect_episodes) events<<QCoreApplication::translate("MeetingUI", "Reconnect");
                if (s.media_path_switches>previous->media_path_switches) events<<QCoreApplication::translate("MeetingUI", "ICE path changed");
                if (s.render_backend_fallbacks>previous->render_backend_fallbacks) events<<QCoreApplication::translate("MeetingUI", "Renderer fallback");
                if (s.render_stall_count>previous->render_stall_count) events<<QCoreApplication::translate("MeetingUI", "Render stalled");
                if (s.stats_sampling_enabled && previous->stats_sampling_enabled &&
                    s.last_sample_at>previous->last_sample_at) {
                    if (!s.decoder_implementations.empty() && !previous->decoder_implementations.empty()
                        && s.decoder_implementations!=previous->decoder_implementations) events<<QCoreApplication::translate("MeetingUI", "Decoder changed");
                    if (!s.encoder_implementations.empty() && !previous->encoder_implementations.empty()
                        && s.encoder_implementations!=previous->encoder_implementations) events<<QCoreApplication::translate("MeetingUI", "Encoder changed");
                    if (s.inbound_video_width && previous->inbound_video_width &&
                        (s.inbound_video_width!=previous->inbound_video_width || s.inbound_video_height!=previous->inbound_video_height))
                        events<<QCoreApplication::translate("MeetingUI", "Receive resolution changed");
                }
            }
            previous=&s;
			AddTelemetryRow(timeline, {
				QDateTime::fromMSecsSinceEpoch(record->source_utc_ms ? record->source_utc_ms : record->captured_utc_ms).toString(QStringLiteral("HH:mm:ss")),
				QString::number(s.revision),
				LocalizeTelemetryDisplayText(QString::fromLatin1(
					livekit::telemetry::AvailabilityName(s.availability))),
				QStringLiteral("%1 / %2 / %3").arg(
					LocalizeTelemetryDisplayText(QString::fromLatin1(livekit::telemetry::AvailabilityName(s.remote_video_first_frame_availability))),
					LocalizeTelemetryDisplayText(QString::fromLatin1(livekit::telemetry::AvailabilityName(s.audio_quality_availability))),
					LocalizeTelemetryDisplayText(QString::fromLatin1(livekit::telemetry::AvailabilityName(s.render_stall_availability)))),events.join(QStringLiteral(" · "))});
		}
	}
	timeline->setObjectName(QStringLiteral("telemetryTimeline"));
	tabs->addTab(timeline, QCoreApplication::translate("MeetingUI", "Timeline"));

	auto *all = MakeTelemetryTable(tabs, {
		QCoreApplication::translate("MeetingUI", "Field"),
		QCoreApplication::translate("MeetingUI", "Value")});
	auto *allModel = static_cast<TelemetryTableModel *>(all->model());
	for (auto it = snapshot.cbegin(); it != snapshot.cend(); ++it) {
		if (it.value().type() == QVariant::List || it.value().type() == QVariant::Map) continue;
		if (!IsSafeTelemetryDisplayEntry(it.key(), it.value())) continue;
		const auto localizedField = LocalizeTelemetryFieldName(it.key());
		const bool signedDoubleMetric =
			it.key() == QStringLiteral("audioSourceEchoReturnLossDb") ||
			it.key() == QStringLiteral("audioSourceEchoReturnLossEnhancementDb") ||
			it.key() == QStringLiteral("videoSourceVsEncodedFpsDelta");
		const auto displayVal = signedDoubleMetric
			? TelemetrySignedDouble(snapshot, it.key().toLatin1().constData())
			: TelemetryDisplayVariant(it.value());
		allModel->appendRow(
			{localizedField, displayVal},
			{QCoreApplication::translate("MeetingUI", "Internal field: %1").arg(it.key()), displayVal});
		allModel->setCellUserData(allModel->rowCount() - 1, 0, it.key());
	}
	all->setObjectName(QStringLiteral("telemetryAllMetrics"));
	auto *raw=new QWidget(tabs);
    auto *rawLayout=new QVBoxLayout(raw);
    auto *search=new QLineEdit(raw);
    search->setObjectName(QStringLiteral("telemetryMetricSearch"));
    search->setPlaceholderText(QCoreApplication::translate("MeetingUI", "Search metrics or field names"));
    search->setAccessibleName(search->placeholderText());
    QObject::connect(search,&QLineEdit::textChanged,all,[all](const QString &query){
        const auto needle=query.trimmed();
        for (int row=0;row<all->model()->rowCount();++row) {
            const auto idx=all->model()->index(row,0);
            all->setRowHidden(row,!idx.data().toString().contains(needle,Qt::CaseInsensitive)
                && !idx.data(Qt::ToolTipRole).toString().contains(needle,Qt::CaseInsensitive));
        }
    });
    rawLayout->addWidget(search);
    rawLayout->addWidget(all,1);
    tabs->addTab(raw, QCoreApplication::translate("MeetingUI", "All metrics"));

	auto *historyPage = new QWidget(tabs);
	auto *historyLayout = new QVBoxLayout(historyPage);
	const auto status = store ? store->Status() : nullptr;
	auto *historyEnabled = new QCheckBox(
		QCoreApplication::translate("MeetingUI", "Keep local telemetry history"), historyPage);
	historyEnabled->setObjectName(QStringLiteral("telemetryHistoryEnabled"));
	historyEnabled->setChecked(status && status->history_enabled);
	historyEnabled->setEnabled(store != nullptr);
	historyLayout->addWidget(historyEnabled);
	auto *historyStatus = new QLabel(status
		? QCoreApplication::translate(
			"MeetingUI", "%1 / %2 / MET-06 drops=%3, write failures=%4").arg(
			LocalizeTelemetryDisplayText(QString::fromLatin1(
				livekit::telemetry::AvailabilityName(status->availability))),
			LocalizeTelemetryDisplayText(QString::fromStdString(status->reason)),
			QString::number(status->queue_drops),
			QString::number(status->write_failures))
		: QStringLiteral("%1 / %2").arg(
			LocalizeTelemetryDisplayText(QStringLiteral("UNSUPPORTED")),
			LocalizeTelemetryDisplayText(QStringLiteral("history_store_not_installed"))), historyPage);
	historyStatus->setWordWrap(true);
	historyLayout->addWidget(historyStatus);
	auto *reports = new QListView(historyPage);
	reports->setObjectName(QStringLiteral("telemetryReports"));
	auto *reportsModel = new TelemetryReportListModel(reports);
	if (status) {
		std::vector<TelemetryReportEntry> entries;
		entries.reserve(status->reports.size());
		for (const auto &entry : status->reports) {
			entries.push_back({
				QCoreApplication::translate("MeetingUI", "%1  %2 KiB  records=%3").arg(
					QDateTime::fromMSecsSinceEpoch(entry.created_utc_ms).toString(Qt::ISODate),
					QString::number(entry.size_bytes / 1024),
					QString::number(entry.record_count)),
				QString::fromStdString(entry.record_id),
				entry.created_utc_ms,
				static_cast<qint64>(entry.size_bytes),
			});
		}
		reportsModel->setEntries(std::move(entries));
	}
	reports->setModel(reportsModel);
	reports->setItemDelegate(new TelemetryReportItemDelegate(reports));
	reports->setMouseTracking(true);
	reports->setUniformItemSizes(true);
	reports->setSelectionMode(QAbstractItemView::SingleSelection);
	historyLayout->addWidget(reports, 1);
	auto *rangeRow = new QHBoxLayout();
	auto *limitRange = new QCheckBox(
		QCoreApplication::translate("MeetingUI", "Time range"), historyPage);
	limitRange->setObjectName(QStringLiteral("telemetryRangeEnabled"));
	auto *rangeStart = new QDateTimeEdit(historyPage);
	auto *rangeEnd = new QDateTimeEdit(historyPage);
	rangeStart->setObjectName(QStringLiteral("telemetryRangeStart"));
	rangeEnd->setObjectName(QStringLiteral("telemetryRangeEnd"));
	for (auto *edit : {rangeStart, rangeEnd}) {
		edit->setDisplayFormat(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
		edit->setTimeSpec(Qt::UTC);
		edit->setCalendarPopup(true);
        edit->setDateTime(QDateTime::currentDateTimeUtc().addSecs(edit==rangeStart?-3600:0));
        edit->setAccessibleName(edit==rangeStart ? QCoreApplication::translate("MeetingUI", "UTC start") : QCoreApplication::translate("MeetingUI", "UTC end"));
		edit->setEnabled(false);
	}
	rangeRow->addWidget(limitRange);
	rangeRow->addWidget(new QLabel(
		QCoreApplication::translate("MeetingUI", "UTC from"), historyPage));
	rangeRow->addWidget(rangeStart);
	rangeRow->addWidget(new QLabel(
		QCoreApplication::translate("MeetingUI", "to"), historyPage));
	rangeRow->addWidget(rangeEnd);
	historyLayout->addLayout(rangeRow);
	auto *selectionStatus = new QLabel(historyPage);
	selectionStatus->setWordWrap(true);
	historyLayout->addWidget(selectionStatus);
	QObject::connect(limitRange, &QCheckBox::toggled, dialog,
		[rangeStart, rangeEnd](bool enabled) {
			rangeStart->setEnabled(enabled);
			rangeEnd->setEnabled(enabled);
		});
	const auto activeReportIndex = [reports]() -> QModelIndex {
		if (const auto *sm = reports->selectionModel()) {
			const auto selected = sm->selectedRows();
			if (!selected.isEmpty() && selected.front().isValid()) {
				return selected.front();
			}
		}
		return reports->currentIndex();
	};
	auto *historyButtons = new QHBoxLayout();
	auto *exportButton = new QPushButton(
		dialog->style()->standardIcon(QStyle::SP_DialogSaveButton),
		QCoreApplication::translate("MeetingUI", "Export"), historyPage);
	exportButton->setObjectName(QStringLiteral("telemetryExport"));
	Style::setControlRole(*exportButton, Style::ControlRole::Secondary);
	exportButton->setEnabled(activeReportIndex().isValid());
	auto *clearButton = new QPushButton(
		dialog->style()->standardIcon(QStyle::SP_TrashIcon),
		QCoreApplication::translate("MeetingUI", "Clear selected"), historyPage);
	clearButton->setObjectName(QStringLiteral("telemetryClearSelected"));
	Style::setControlRole(*clearButton, Style::ControlRole::Secondary);
	clearButton->setEnabled(activeReportIndex().isValid());
	historyButtons->addWidget(exportButton);
	historyButtons->addWidget(clearButton);
	historyButtons->addStretch();
	historyLayout->addLayout(historyButtons);
	tabs->addTab(historyPage, QCoreApplication::translate("MeetingUI", "Reports"));

	const auto updateSelectionUi = [clearButton, exportButton, rangeStart, rangeEnd, selectionStatus](const QModelIndex &current) {
		clearButton->setEnabled(current.isValid());
		exportButton->setEnabled(current.isValid());
		if (!current.isValid()) {
			selectionStatus->clear();
			return;
		}
		const auto end = QDateTime::fromMSecsSinceEpoch(
			current.data(TelemetryReportListModel::CreatedUtcMsRole).toLongLong(), Qt::UTC);
		rangeEnd->setDateTime(end);
		rangeStart->setDateTime(end.addSecs(-3600));
		selectionStatus->setText(QCoreApplication::translate(
			"MeetingUI", "Estimated %1 KiB; %2").arg(
			QString::number(current.data(TelemetryReportListModel::SizeBytesRole)
				.toULongLong() / 1024),
				QCoreApplication::translate("MeetingUI",
				"Includes metrics, events and available stability evidence")));
	};
	if (auto *sm = reports->selectionModel()) {
		QObject::connect(sm, &QItemSelectionModel::currentChanged, dialog,
			[updateSelectionUi, activeReportIndex](const QModelIndex &, const QModelIndex &) {
				updateSelectionUi(activeReportIndex());
			});
		QObject::connect(sm, &QItemSelectionModel::selectionChanged, dialog,
			[sm, updateSelectionUi, activeReportIndex](const QItemSelection &, const QItemSelection &) {
				const auto selected = sm->selectedRows();
				if (!selected.isEmpty() && selected.front().isValid() &&
					sm->currentIndex() != selected.front()) {
					sm->setCurrentIndex(selected.front(), QItemSelectionModel::NoUpdate);
					return;
				}
				updateSelectionUi(activeReportIndex());
			});
	}
	BindTelemetryHistorySwitch(historyEnabled, historyStatus, store, [reportsModel, clearButton, exportButton] {
		reportsModel->setEntries({});
		clearButton->setEnabled(false);
		exportButton->setEnabled(false);
	});
	const std::string activeV2RecordId = activeSessionId.isEmpty()
		? std::string{}
		: ("cohavora-telemetry-v2-" + activeSessionId.toStdString());
	QObject::connect(exportButton, &QPushButton::clicked, dialog,
		[store, dialog, activeReportIndex, limitRange, rangeStart, rangeEnd, activeV2RecordId, sanitizedFrameTraceDump] {
			const auto current = activeReportIndex();
			if (!current.isValid()) return;
			const auto first = limitRange->isChecked()
				? rangeStart->dateTime().toMSecsSinceEpoch() : 0;
			const auto last = limitRange->isChecked()
				? rangeEnd->dateTime().toMSecsSinceEpoch() : 0;
			if (first > last) {
				auto *warn = new QMessageBox(
					QMessageBox::Warning,
					QCoreApplication::translate("MeetingUI", "Telemetry export"),
					QCoreApplication::translate("MeetingUI", "Invalid time range"),
					QMessageBox::Ok,
					dialog);
				warn->setAttribute(Qt::WA_DeleteOnClose);
				warn->setWindowModality(Qt::WindowModal);
				AppTheme::setTone(*warn, AppTheme::Tone::Dark);
				warn->open();
				return;
			}
			const auto selectedId = current.data(TelemetryReportListModel::RecordIdRole).toString().toStdString();
			const std::string attachedFt =
				(!activeV2RecordId.empty() && selectedId == activeV2RecordId)
					? sanitizedFrameTraceDump
					: std::string{};
			ShowTelemetryExport(dialog, store, selectedId, first, last, attachedFt);
		});
	QObject::connect(clearButton, &QPushButton::clicked, dialog,
		[store, reports, reportsModel, clearButton, updateSelectionUi, activeReportIndex] {
			const auto current = activeReportIndex();
			if (!store || !current.isValid()) return;
			const auto idStr = current.data(TelemetryReportListModel::RecordIdRole).toString();
			if (idStr.isEmpty()) return;
			const auto id = idStr.toStdString();
			clearButton->setEnabled(false);
			const QPointer<QListView> listGuard(reports);
			const QPointer<QPushButton> clearGuard(clearButton);
			const auto dispatcher = OpenMeeting::detail::QtDispatchEndpoint::Create();
			store->ClearReport(id, [dispatcher, listGuard, reportsModel, clearGuard, updateSelectionUi, idStr](bool removed, std::string) {
				if (dispatcher) dispatcher->Post([listGuard, reportsModel, clearGuard, updateSelectionUi, idStr, removed] {
					if (!listGuard) return;
					const auto activeIdx = [&]() -> QModelIndex {
						if (const auto *sm = listGuard->selectionModel()) {
							const auto sel = sm->selectedRows();
							if (!sel.isEmpty() && sel.front().isValid()) return sel.front();
						}
						return listGuard->currentIndex();
					};
					if (!removed) {
						if (clearGuard) clearGuard->setEnabled(activeIdx().isValid());
						return;
					}
					const int oldRow = reportsModel->rowOfRecordId(idStr);
					if (oldRow >= 0) {
						reportsModel->removeRowAt(oldRow);
						const int remaining = reportsModel->rowCount();
						if (remaining > 0) {
							const int nextRow = std::min(oldRow, remaining - 1);
							const QModelIndex nextIdx = reportsModel->index(nextRow, 0);
							if (auto *sm = listGuard->selectionModel()) {
								sm->setCurrentIndex(nextIdx, QItemSelectionModel::ClearAndSelect);
							} else {
								listGuard->setCurrentIndex(nextIdx);
							}
						}
					}
					updateSelectionUi(activeIdx());
				});
			});
		});

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
	buttons->setObjectName(QStringLiteral("telemetryDetailsButtons"));
	buttons->button(QDialogButtonBox::Close)->setIcon(QIcon());
	QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
	auto *actions=new QHBoxLayout;
    auto *copy=new QPushButton(QCoreApplication::translate("MeetingUI", "Copy safe summary"),dialog);
    auto *save=new QPushButton(QCoreApplication::translate("MeetingUI", "Save JSON"),dialog);
    copy->setObjectName(QStringLiteral("telemetrySnapshotCopy"));
    save->setObjectName(QStringLiteral("telemetrySnapshotSave"));
    Style::setControlRole(*copy, Style::ControlRole::Secondary);
    Style::setControlRole(*save, Style::ControlRole::Secondary);
    auto *feedback=new QLabel(dialog);
    const auto safe=OpenMeeting::SafeTelemetrySummary(snapshot);
    copy->setEnabled(!safe.isEmpty());
    save->setEnabled(!safe.isEmpty());
    QObject::connect(copy,&QPushButton::clicked,dialog,[feedback,safe] {
        QApplication::clipboard()->setText(QString::fromUtf8(QJsonDocument(safe).toJson(QJsonDocument::Compact)));
        feedback->setText(QCoreApplication::translate("MeetingUI", "Safe JSON copied"));
        Platform::NotifyUiaStatus(feedback,feedback->text());
    });
    QObject::connect(save,&QPushButton::clicked,dialog,[dialog,feedback,safe] {
        SaveSummary(dialog,QJsonDocument(safe).toJson(),feedback);
    });
    actions->addWidget(copy); actions->addWidget(save); actions->addWidget(feedback,1);
    actions->addWidget(buttons);
    layout->addLayout(actions);
    AppTheme::styleChoiceControls(*dialog,AppTheme::Tone::Dark);
	AppTheme::makeDialogAdaptive(*dialog, QSize(1100, 740));
	dialog->show();
	dialog->raise();
	dialog->activateWindow();
	return dialog;
}

} // namespace MeetingUI

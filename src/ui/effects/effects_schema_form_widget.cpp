// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/effects/effects_schema_form_widget.h"
#include "src/ui/style/design_tokens.h"
#include "src/ui/whiteboard/accessible_combo_box.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QScopedValueRollback>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QHBoxLayout>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLayoutItem>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QSlider>
#include <QtWidgets/QSpinBox>
#include <QtWidgets/QStyle>
#include <QtWidgets/QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <utility>

namespace MeetingUI {
namespace Theme = MeetingUI::AppTheme;

namespace {

QJsonValue lookupPath(const QJsonObject &obj, const QString &path) {
    if (obj.contains(path)) {
        return obj.value(path);
    }
    const QStringList parts = path.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        return {};
    }
    QJsonValue cur(obj);
    for (const QString &part : parts) {
        if (!cur.isObject()) {
            return {};
        }
        const QJsonObject curObj = cur.toObject();
        if (!curObj.contains(part)) {
            return {};
        }
        cur = curObj.value(part);
    }
    return cur;
}

void insertPath(QJsonObject &obj, const QString &path, const QJsonValue &value) {
    const QStringList parts = path.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    if (parts.size() <= 1) {
        obj.insert(path, value);
        return;
    }
    QString head = parts.first();
    QJsonObject child = obj.value(head).toObject();
    insertPath(child, parts.mid(1).join(QLatin1Char('.')), value);
    obj.insert(head, child);
}

} // namespace

EffectsSchemaFormWidget::EffectsSchemaFormWidget(QWidget *parent)
    : QWidget(parent) {
    _tone = Theme::effectiveTheme() == Theme::Theme::Dark
        ? Theme::Tone::Dark
        : Theme::Tone::Light;

    _rootLayout = new QVBoxLayout(this);
    _rootLayout->setContentsMargins(0, 0, 0, 0);
    _rootLayout->setSpacing(8);

    _headerLabel = new QLabel(this);
    Style::setTypographyRole(*_headerLabel, Style::TypographyRole::BodyMedium);
    _headerLabel->hide();
    _rootLayout->addWidget(_headerLabel);

    _emptyLabel = new QLabel(
        QCoreApplication::translate("MeetingUI", "No configurable parameters for the selected plugin."),
        this);
    Style::setTypographyRole(*_emptyLabel, Style::TypographyRole::Caption);
    Style::setSemanticState(*_emptyLabel, Style::SemanticState::Muted);
    _emptyLabel->setWordWrap(true);
    _rootLayout->addWidget(_emptyLabel);
}

QString EffectsSchemaFormWidget::localizedSchemaTitle(const QString &rawTitle) {
    const QString trimmed = rawTitle.trimmed();
    if (trimmed.isEmpty()) {
        return {};
    }
    if (trimmed == QLatin1String("AI Audio Denoise")) {
        return QCoreApplication::translate("MeetingUI", "AI Audio Denoise");
    }
    const QByteArray utf8 = trimmed.toUtf8();
    return QCoreApplication::translate("MeetingUI", utf8.constData());
}

QString EffectsSchemaFormWidget::localizedPropertyLabel(
        const QString &key,
        const QString &explicitTitle,
        const QString &labelKey) {
    const QString titleTrimmed = explicitTitle.trimmed();
    if (!titleTrimmed.isEmpty()) {
        const QByteArray utf8 = titleTrimmed.toUtf8();
        return QCoreApplication::translate("MeetingUI", utf8.constData());
    }
    const QString normalizedKey = (!labelKey.trimmed().isEmpty() ? labelKey : key).trimmed().toLower();
    if (normalizedKey == QLatin1String("engine")) {
        return QCoreApplication::translate("MeetingUI", "Denoise Engine");
    }
    if (normalizedKey == QLatin1String("strength")) {
        return QCoreApplication::translate("MeetingUI", "Denoise Strength");
    }
    if (normalizedKey == QLatin1String("voice_preservation")) {
        return QCoreApplication::translate("MeetingUI", "Voice Preservation");
    }
    const QString friendly = friendlyLabelForKey(!labelKey.trimmed().isEmpty() ? labelKey : key);
    if (friendly.isEmpty()) {
        return {};
    }
    const QByteArray utf8 = friendly.toUtf8();
    return QCoreApplication::translate("MeetingUI", utf8.constData());
}

QString EffectsSchemaFormWidget::localizedEnumLabel(
        const QString &valStr,
        const QString &explicitLabel,
        const QString &labelKey) {
    const QString explicitTrimmed = explicitLabel.trimmed();
    if (!explicitTrimmed.isEmpty()) {
        const QByteArray utf8 = explicitTrimmed.toUtf8();
        return QCoreApplication::translate("MeetingUI", utf8.constData());
    }
    const QString normalized = (!labelKey.trimmed().isEmpty() ? labelKey : valStr).trimmed().toLower();
    if (normalized == QLatin1String("auto")) {
        return QCoreApplication::translate("MeetingUI", "Auto");
    }
    if (normalized == QLatin1String("rnnoise")) {
        return QCoreApplication::translate("MeetingUI", "RNNoise (Lightweight)");
    }
    if (normalized == QLatin1String("gtcrn")) {
        return QCoreApplication::translate("MeetingUI", "GTCRN (AI Enhanced)");
    }
    const QString friendly = friendlyLabelForKey(!labelKey.trimmed().isEmpty() ? labelKey : valStr);
    if (friendly.isEmpty()) {
        return valStr;
    }
    const QByteArray utf8 = friendly.toUtf8();
    return QCoreApplication::translate("MeetingUI", utf8.constData());
}

QString EffectsSchemaFormWidget::friendlyLabelForKey(const QString &keyOrLabelKey) {
    QString raw = keyOrLabelKey.trimmed();
    if (raw.isEmpty()) {
        return {};
    }
    const int lastDot = raw.lastIndexOf(QLatin1Char('.'));
    if (lastDot >= 0 && lastDot + 1 < raw.size()) {
        raw = raw.mid(lastDot + 1);
    }
    raw.replace(QLatin1Char('_'), QLatin1Char(' '));
    QString out;
    out.reserve(raw.size());
    bool capNext = true;
    for (QChar ch : raw) {
        if (ch == QLatin1Char(' ')) {
            out.append(ch);
            capNext = true;
        } else if (capNext) {
            out.append(ch.toUpper());
            capNext = false;
        } else {
            out.append(ch);
        }
    }
    return out;
}

bool EffectsSchemaFormWidget::setSchemaJson(const QString &schemaJson, const QString &initialValuesJson) {
    const QJsonDocument doc = QJsonDocument::fromJson(schemaJson.toUtf8());
    if (!doc.isObject() && !doc.isArray()) {
        clearSchema();
        return false;
    }

    _schemaJson = schemaJson;
    _schemaTitle.clear();
    _nestedPaths = false;
    _fields.clear();

    auto parsePropertyObj = [this](const QString &fallbackKey, const QJsonObject &prop) {
        FieldBinding f;
        f.key = prop.value(QStringLiteral("key")).toString(fallbackKey).trimmed();
        if (f.key.isEmpty()) {
            return;
        }
        f.path = prop.value(QStringLiteral("path")).toString(f.key).trimmed();
        if (f.path.contains(QLatin1Char('.'))) {
            _nestedPaths = true;
        }

        f.explicitTitle = prop.value(QStringLiteral("title")).toString().trimmed();
        f.labelKey = prop.value(QStringLiteral("label_key")).toString().trimmed();
        f.labelText = localizedPropertyLabel(f.key, f.explicitTitle, f.labelKey);
        f.rawDescription = prop.value(QStringLiteral("description")).toString().trimmed();
        if (!f.rawDescription.isEmpty()) {
            const QByteArray descUtf8 = f.rawDescription.toUtf8();
            f.description = QCoreApplication::translate("MeetingUI", descUtf8.constData());
        }
        f.defaultVal = prop.value(QStringLiteral("default"));
        f.currentVal = f.defaultVal;
        f.fileFilter = prop.value(QStringLiteral("filter")).toString(QStringLiteral("Images (*.png *.jpg *.jpeg *.webp)"));

        if (prop.contains(QStringLiteral("visible_when")) && prop.value(QStringLiteral("visible_when")).isObject()) {
            const QJsonObject vw = prop.value(QStringLiteral("visible_when")).toObject();
            f.visibleWhenPath = vw.value(QStringLiteral("path")).toString();
            f.visibleWhenEquals = vw.value(QStringLiteral("equals")).toVariant().toString();
        }

        const QString typeStr = prop.value(QStringLiteral("type")).toString().toLower();
        const bool hasEnumArr = prop.contains(QStringLiteral("enum")) && prop.value(QStringLiteral("enum")).isArray();
        const bool hasOptionsArr = prop.contains(QStringLiteral("options")) && prop.value(QStringLiteral("options")).isArray();

        if (typeStr == QLatin1String("enum") || hasEnumArr || hasOptionsArr) {
            f.kind = FieldKind::Enum;
            if (hasOptionsArr) {
                for (const QJsonValue &ov : prop.value(QStringLiteral("options")).toArray()) {
                    if (ov.isObject()) {
                        const QJsonObject oo = ov.toObject();
                        const QString valStr = oo.value(QStringLiteral("value")).toVariant().toString();
                        const QString expLbl = oo.contains(QStringLiteral("label"))
                            ? oo.value(QStringLiteral("label")).toString()
                            : QString();
                        const QString optKey = oo.value(QStringLiteral("label_key")).toString();
                        f.options.push_back(EnumOption{
                            valStr,
                            expLbl,
                            optKey,
                            localizedEnumLabel(valStr, expLbl, optKey),
                        });
                    } else {
                        const QString valStr = ov.toVariant().toString();
                        f.options.push_back(EnumOption{
                            valStr,
                            QString(),
                            QString(),
                            localizedEnumLabel(valStr, QString(), QString()),
                        });
                    }
                }
            } else if (hasEnumArr) {
                for (const QJsonValue &ev : prop.value(QStringLiteral("enum")).toArray()) {
                    const QString valStr = ev.toVariant().toString();
                    f.options.push_back(EnumOption{
                        valStr,
                        QString(),
                        QString(),
                        localizedEnumLabel(valStr, QString(), QString()),
                    });
                }
            }
            if (f.currentVal.isUndefined() || f.currentVal.isNull()) {
                if (!f.options.empty()) {
                    f.currentVal = f.options.front().value;
                }
            }
        } else if (typeStr == QLatin1String("boolean") || typeStr == QLatin1String("bool")) {
            f.kind = FieldKind::Boolean;
            if (!f.currentVal.isBool()) {
                f.currentVal = false;
            }
        } else if (typeStr == QLatin1String("integer") || typeStr == QLatin1String("int")) {
            f.kind = FieldKind::Integer;
            f.minVal = prop.contains(QStringLiteral("minimum"))
                ? prop.value(QStringLiteral("minimum")).toDouble(0.0)
                : prop.value(QStringLiteral("min")).toDouble(0.0);
            f.maxVal = prop.contains(QStringLiteral("maximum"))
                ? prop.value(QStringLiteral("maximum")).toDouble(100.0)
                : prop.value(QStringLiteral("max")).toDouble(100.0);
            if (f.maxVal < f.minVal) {
                std::swap(f.minVal, f.maxVal);
            }
            f.stepVal = std::max(1.0, prop.value(QStringLiteral("step")).toDouble(1.0));
            if (!f.currentVal.isDouble()) {
                f.currentVal = static_cast<int>(std::lround(f.minVal));
            }
        } else if (typeStr == QLatin1String("number") || typeStr == QLatin1String("float")) {
            f.kind = FieldKind::Number;
            f.minVal = prop.contains(QStringLiteral("minimum"))
                ? prop.value(QStringLiteral("minimum")).toDouble(0.0)
                : prop.value(QStringLiteral("min")).toDouble(0.0);
            f.maxVal = prop.contains(QStringLiteral("maximum"))
                ? prop.value(QStringLiteral("maximum")).toDouble(1.0)
                : prop.value(QStringLiteral("max")).toDouble(1.0);
            if (f.maxVal <= f.minVal) {
                f.maxVal = f.minVal + 1.0;
            }
            f.stepVal = prop.value(QStringLiteral("step")).toDouble(0.01);
            if (f.stepVal <= 0.0) {
                f.stepVal = (f.maxVal - f.minVal) / 100.0;
            }
            if (!f.currentVal.isDouble()) {
                f.currentVal = f.minVal;
            }
        } else if (typeStr == QLatin1String("file_path")) {
            f.kind = FieldKind::FilePath;
            if (!f.currentVal.isString()) {
                f.currentVal = QString();
            }
        } else {
            f.kind = FieldKind::String;
            if (!f.currentVal.isString()) {
                f.currentVal = f.currentVal.toVariant().toString();
            }
        }

        _fields.push_back(std::move(f));
    };

    if (doc.isObject()) {
        const QJsonObject root = doc.object();
        _schemaTitle = root.value(QStringLiteral("title")).toString().trimmed();

        if (root.contains(QStringLiteral("groups")) && root.value(QStringLiteral("groups")).isArray()) {
            const QJsonArray groups = root.value(QStringLiteral("groups")).toArray();
            for (const QJsonValue &gv : groups) {
                if (!gv.isObject()) {
                    continue;
                }
                const QJsonArray props = gv.toObject().value(QStringLiteral("properties")).toArray();
                for (const QJsonValue &pv : props) {
                    if (pv.isObject()) {
                        parsePropertyObj({}, pv.toObject());
                    }
                }
            }
        } else if (root.contains(QStringLiteral("properties"))) {
            const QJsonValue propsVal = root.value(QStringLiteral("properties"));
            if (propsVal.isObject()) {
                const QJsonObject propsObj = propsVal.toObject();
                for (auto it = propsObj.constBegin(); it != propsObj.constEnd(); ++it) {
                    if (it.value().isObject()) {
                        parsePropertyObj(it.key(), it.value().toObject());
                    }
                }
            } else if (propsVal.isArray()) {
                for (const QJsonValue &pv : propsVal.toArray()) {
                    if (pv.isObject()) {
                        parsePropertyObj({}, pv.toObject());
                    }
                }
            }
        }
    } else if (doc.isArray()) {
        for (const QJsonValue &pv : doc.array()) {
            if (pv.isObject()) {
                parsePropertyObj({}, pv.toObject());
            }
        }
    }

    if (!initialValuesJson.trimmed().isEmpty()) {
        _pendingValuesJson = initialValuesJson;
    } else {
        _pendingValuesJson.clear();
    }

    rebuildFormUi();
    if (!_pendingValuesJson.isEmpty()) {
        setValuesJson(_pendingValuesJson);
        _pendingValuesJson.clear();
    }
    return true;
}

void EffectsSchemaFormWidget::resetToDefaults() {
    for (auto &field : _fields) {
        field.currentVal = field.defaultVal;
        if (field.kind == FieldKind::Enum &&
            (field.currentVal.isUndefined() || field.currentVal.isNull()) &&
            !field.options.empty()) {
            field.currentVal = field.options.front().value;
        } else if (field.kind == FieldKind::Boolean && !field.currentVal.isBool()) {
            field.currentVal = false;
        } else if (field.kind == FieldKind::Integer && !field.currentVal.isDouble()) {
            field.currentVal = static_cast<int>(std::lround(field.minVal));
        } else if (field.kind == FieldKind::Number && !field.currentVal.isDouble()) {
            field.currentVal = field.minVal;
        } else if (field.kind == FieldKind::FilePath && !field.currentVal.isString()) {
            field.currentVal = QString();
        } else if (field.kind == FieldKind::String && !field.currentVal.isString()) {
            field.currentVal = field.currentVal.toVariant().toString();
        }
    }
    applyValuesToControls();
    updateConditionalVisibility();
}

void EffectsSchemaFormWidget::clearSchema() {
    _schemaJson.clear();
    _schemaTitle.clear();
    _pendingValuesJson.clear();
    _fields.clear();
    rebuildFormUi();
}

void EffectsSchemaFormWidget::rebuildFormUi() {
    // Delete old field row widgets safely while keeping _headerLabel & _emptyLabel.
    for (int i = _rootLayout->count() - 1; i >= 0; --i) {
        QLayoutItem *item = _rootLayout->itemAt(i);
        QWidget *w = item ? item->widget() : nullptr;
        if (w && w != _headerLabel && w != _emptyLabel) {
            delete _rootLayout->takeAt(i);
            w->hide();
            w->deleteLater();
        }
    }

    if (_headerVisible && !_schemaTitle.isEmpty()) {
        _headerLabel->setText(localizedSchemaTitle(_schemaTitle));
        _headerLabel->show();
    } else {
        _headerLabel->hide();
    }

    _emptyLabel->setVisible(_fields.empty());

    for (std::size_t idx = 0; idx < _fields.size(); ++idx) {
        auto &field = _fields[idx];
        auto *row = new QWidget(this);
        auto *rowLayout = new QVBoxLayout(row);
        rowLayout->setContentsMargins(0, 2, 0, 2);
        rowLayout->setSpacing(4);
        field.rowWidget = row;

        if (field.kind == FieldKind::Boolean) {
            auto *cb = new QCheckBox(field.labelText, row);
            Style::setTypographyRole(*cb, Style::TypographyRole::Caption);
            if (!field.description.isEmpty()) {
                cb->setToolTip(field.description);
            }
            field.checkBox = cb;
            rowLayout->addWidget(cb);
            connect(cb, &QCheckBox::toggled, this, [this, idx](bool checked) {
                if (_updatingControls || idx >= _fields.size()) {
                    return;
                }
                _fields[idx].currentVal = checked;
                updateConditionalVisibility();
                emitCurrentValues(_fields[idx].path, checked);
            });
        } else if (field.kind == FieldKind::Number) {
            auto *top = new QHBoxLayout();
            top->setContentsMargins(0, 0, 0, 0);
            auto *lbl = new QLabel(field.labelText, row);
            Style::setTypographyRole(*lbl, Style::TypographyRole::Caption);
            auto *valLbl = new QLabel(row);
            Style::setTypographyRole(*valLbl, Style::TypographyRole::Caption);
            valLbl->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            top->addWidget(lbl, 1);
            top->addWidget(valLbl);
            rowLayout->addLayout(top);

            auto *slider = new QSlider(Qt::Horizontal, row);
            const int totalSteps = std::max(
                1,
                static_cast<int>(std::lround((field.maxVal - field.minVal) / field.stepVal)));
            slider->setRange(0, totalSteps);
            if (!field.description.isEmpty()) {
                slider->setToolTip(field.description);
            }
            rowLayout->addWidget(slider);

            field.titleLabel = lbl;
            field.valueLabel = valLbl;
            field.slider = slider;

            connect(slider, &QSlider::valueChanged, this, [this, idx](int stepPos) {
                if (idx >= _fields.size()) {
                    return;
                }
                auto &f = _fields[idx];
                const double val = std::clamp(
                    f.minVal + static_cast<double>(stepPos) * f.stepVal,
                    f.minVal,
                    f.maxVal);
                if (f.valueLabel) {
                    f.valueLabel->setText(QString::number(val, 'f', 2));
                }
                if (_updatingControls) {
                    return;
                }
                f.currentVal = val;
                emitCurrentValues(f.path, val);
            });
        } else if (field.kind == FieldKind::Integer) {
            auto *rowH = new QHBoxLayout();
            rowH->setContentsMargins(0, 0, 0, 0);
            auto *lbl = new QLabel(field.labelText, row);
            Style::setTypographyRole(*lbl, Style::TypographyRole::Caption);
            auto *spin = new QSpinBox(row);
            Style::setTypographyRole(*spin, Style::TypographyRole::Caption);
            Style::setSizeVariant(*spin, Style::SizeVariant::Compact);
            spin->setRange(static_cast<int>(std::lround(field.minVal)), static_cast<int>(std::lround(field.maxVal)));
            spin->setSingleStep(static_cast<int>(std::lround(field.stepVal)));
            if (!field.description.isEmpty()) {
                spin->setToolTip(field.description);
            }
            rowH->addWidget(lbl, 1);
            rowH->addWidget(spin);
            rowLayout->addLayout(rowH);

            field.titleLabel = lbl;
            field.spinBox = spin;

            connect(spin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this, idx](int val) {
                if (_updatingControls || idx >= _fields.size()) {
                    return;
                }
                _fields[idx].currentVal = val;
                updateConditionalVisibility();
                emitCurrentValues(_fields[idx].path, val);
            });
        } else if (field.kind == FieldKind::Enum) {
            auto *rowH = new QHBoxLayout();
            rowH->setContentsMargins(0, 0, 0, 0);
            auto *lbl = new QLabel(field.labelText, row);
            Style::setTypographyRole(*lbl, Style::TypographyRole::Caption);
            auto *combo = createAccessibleComboBox(row);
            combo->setAccessibleName(field.labelText);
            for (const auto &opt : field.options) {
                combo->addItem(opt.label, opt.value);
            }
            if (!field.description.isEmpty()) {
                combo->setToolTip(field.description);
            }
            rowH->addWidget(lbl, 1);
            rowH->addWidget(combo, 1);
            rowLayout->addLayout(rowH);

            field.titleLabel = lbl;
            field.comboBox = combo;

            connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, idx](int comboIdx) {
                if (_updatingControls || idx >= _fields.size() || comboIdx < 0) {
                    return;
                }
                auto &f = _fields[idx];
                const QString val = f.comboBox->itemData(comboIdx).toString();
                f.currentVal = val;
                updateConditionalVisibility();
                emitCurrentValues(f.path, val);
            });
        } else {
            auto *lbl = new QLabel(field.labelText, row);
            Style::setTypographyRole(*lbl, Style::TypographyRole::Caption);
            rowLayout->addWidget(lbl);

            auto *editRow = new QHBoxLayout();
            editRow->setContentsMargins(0, 0, 0, 0);
            editRow->setSpacing(6);
            auto *edit = new QLineEdit(row);
            Style::setTypographyRole(*edit, Style::TypographyRole::Caption);
            Style::setSizeVariant(*edit, Style::SizeVariant::Compact);
            if (!field.description.isEmpty()) {
                edit->setToolTip(field.description);
            }
            editRow->addWidget(edit, 1);
            field.titleLabel = lbl;
            field.lineEdit = edit;

            if (field.kind == FieldKind::FilePath) {
                auto *browseBtn = new QPushButton(
                    QCoreApplication::translate("MeetingUI", "Browse..."),
                    row);
                browseBtn->setObjectName(QStringLiteral("secondaryButton"));
                Style::setControlRole(*browseBtn, Style::ControlRole::Secondary);
                Style::setSizeVariant(*browseBtn, Style::SizeVariant::Compact);
                Style::setTypographyRole(*browseBtn, Style::TypographyRole::Caption);
                editRow->addWidget(browseBtn);
                field.browseButton = browseBtn;
                connect(browseBtn, &QPushButton::clicked, this, [this, idx]() {
                    if (idx >= _fields.size()) {
                        return;
                    }
                    if (auto *existing = findChild<QFileDialog *>(QStringLiteral("effectsSchemaFieldFileDialog"))) {
                        existing->raise();
                        existing->activateWindow();
                        return;
                    }
                    const auto tone = Theme::effectiveTheme() == Theme::Theme::Dark ? Theme::Tone::Dark : Theme::Tone::Light;
                    auto *dlg = new QFileDialog(
                        this,
                        QCoreApplication::translate("MeetingUI", "Select File"));
                    dlg->setObjectName(QStringLiteral("effectsSchemaFieldFileDialog"));
                    dlg->setAttribute(Qt::WA_DeleteOnClose);
                    dlg->setWindowModality(Qt::WindowModal);
                    dlg->setOption(QFileDialog::DontUseNativeDialog);
                    dlg->setAcceptMode(QFileDialog::AcceptOpen);
                    dlg->setFileMode(QFileDialog::ExistingFile);
                    if (!_fields[idx].fileFilter.isEmpty()) {
                        dlg->setNameFilter(_fields[idx].fileFilter);
                    }
                    if (_fields[idx].lineEdit && !_fields[idx].lineEdit->text().isEmpty()) {
                        dlg->selectFile(_fields[idx].lineEdit->text());
                    }
                    Theme::setTone(*dlg, tone);
                    Theme::styleChoiceControls(*dlg, tone);
                    QPointer<EffectsSchemaFormWidget> self(this);
                    QPointer<QFileDialog> dlgGuard(dlg);
                    QPointer<QLineEdit> targetEdit(_fields[idx].lineEdit);
                    connect(dlg, &QDialog::finished, this, [self, dlgGuard, targetEdit](int result) {
                        if (!self || !dlgGuard || !targetEdit || result != QDialog::Accepted) return;
                        const QStringList files = dlgGuard->selectedFiles();
                        if (!files.isEmpty() && !files.front().isEmpty()) {
                            targetEdit->setText(files.front());
                        }
                    });
                    dlg->open();
                });
            }
            rowLayout->addLayout(editRow);

            connect(edit, &QLineEdit::textChanged, this, [this, idx](const QString &text) {
                if (_updatingControls || idx >= _fields.size()) {
                    return;
                }
                _fields[idx].currentVal = text;
                updateConditionalVisibility();
                emitCurrentValues(_fields[idx].path, text);
            });
        }

        _rootLayout->addWidget(row);
    }

    applyValuesToControls();
    applyToneToControls();
    updateConditionalVisibility();
}

void EffectsSchemaFormWidget::applyValuesToControls() {
    QScopedValueRollback<bool> guard(_updatingControls, true);
    for (auto &field : _fields) {
        if (field.kind == FieldKind::Boolean && field.checkBox) {
            field.checkBox->setChecked(field.currentVal.toBool(false));
        } else if (field.kind == FieldKind::Number && field.slider) {
            const double val = std::clamp(field.currentVal.toDouble(field.minVal), field.minVal, field.maxVal);
            const int step = static_cast<int>(std::lround((val - field.minVal) / field.stepVal));
            field.slider->setValue(step);
            if (field.valueLabel) {
                field.valueLabel->setText(QString::number(val, 'f', 2));
            }
        } else if (field.kind == FieldKind::Integer && field.spinBox) {
            field.spinBox->setValue(field.currentVal.toInt(static_cast<int>(std::lround(field.minVal))));
        } else if (field.kind == FieldKind::Enum && field.comboBox) {
            const QString target = field.currentVal.toVariant().toString();
            const int found = field.comboBox->findData(target);
            if (found >= 0) {
                field.comboBox->setCurrentIndex(found);
            }
        } else if (field.lineEdit) {
            field.lineEdit->setText(field.currentVal.toString());
        }
    }
}

void EffectsSchemaFormWidget::setValuesJson(const QString &valuesJson) {
    const QJsonDocument doc = QJsonDocument::fromJson(valuesJson.toUtf8());
    if (!doc.isObject()) {
        return;
    }
    const QJsonObject obj = doc.object();
    for (auto &field : _fields) {
        QJsonValue v = lookupPath(obj, field.path);
        if (v.isUndefined()) {
            v = lookupPath(obj, field.key);
        }
        if (!v.isUndefined() && !v.isNull()) {
            field.currentVal = v;
        }
    }
    applyValuesToControls();
    updateConditionalVisibility();
}

QString EffectsSchemaFormWidget::valuesJson() const {
    QJsonObject root;
    for (const auto &field : _fields) {
        const QString targetKey = _nestedPaths ? field.path : field.key;
        insertPath(root, targetKey, field.currentVal);
    }
    return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

QJsonValue EffectsSchemaFormWidget::readFieldValueByPath(const QString &pathOrKey) const {
    for (const auto &field : _fields) {
        if (field.path == pathOrKey || field.key == pathOrKey) {
            return field.currentVal;
        }
    }
    return {};
}

void EffectsSchemaFormWidget::updateConditionalVisibility() {
    if (!isVisible()) {
        _pendingUiRefresh = true;
        return;
    }
    for (const auto &field : _fields) {
        if (!field.rowWidget) {
            continue;
        }
        if (field.visibleWhenPath.isEmpty()) {
            field.rowWidget->setVisible(true);
            continue;
        }
        const QString actual = readFieldValueByPath(field.visibleWhenPath).toVariant().toString();
        field.rowWidget->setVisible(actual == field.visibleWhenEquals);
    }
}

void EffectsSchemaFormWidget::emitCurrentValues(const QString &changedPath, const QVariant &changedValue) {
    emit propertyChanged(changedPath, changedValue);
    emit valuesChanged(valuesJson());
}

void EffectsSchemaFormWidget::setHeaderVisible(bool visible) {
    if (_headerVisible == visible) {
        return;
    }
    _headerVisible = visible;
    if (_headerLabel) {
        if (_headerVisible && !_schemaTitle.isEmpty()) {
            _headerLabel->setText(localizedSchemaTitle(_schemaTitle));
            _headerLabel->show();
        } else {
            _headerLabel->hide();
        }
    }
}

void EffectsSchemaFormWidget::setTone(AppTheme::Tone tone) {
    _tone = tone;
    if (!isVisible()) {
        _pendingUiRefresh = true;
        return;
    }
    applyToneToControls();
}

void EffectsSchemaFormWidget::applyToneToControls() {
    if (!isVisible()) {
        _pendingUiRefresh = true;
        return;
    }
    Theme::setTone(*this, _tone);
    Theme::styleChoiceControls(*this, _tone);

    if (_emptyLabel) {
        Style::setSemanticState(*_emptyLabel, Style::SemanticState::Muted);
        if (auto *s = _emptyLabel->style()) {
            s->unpolish(_emptyLabel);
            s->polish(_emptyLabel);
        }
        _emptyLabel->update();
    }

    for (const auto &field : _fields) {
        if (field.comboBox) {
            Theme::styleChoiceControls(*field.comboBox, _tone);
        }
    }
    update();
}

void EffectsSchemaFormWidget::retranslateUi() {
    if (_headerLabel) {
        if (_headerVisible && !_schemaTitle.isEmpty()) {
            _headerLabel->setText(localizedSchemaTitle(_schemaTitle));
        }
    }
    if (_emptyLabel) {
        _emptyLabel->setText(
            QCoreApplication::translate("MeetingUI", "No configurable parameters for the selected plugin."));
    }
    for (auto &field : _fields) {
        field.labelText = localizedPropertyLabel(field.key, field.explicitTitle, field.labelKey);
        if (!field.rawDescription.isEmpty()) {
            const QByteArray descUtf8 = field.rawDescription.toUtf8();
            field.description = QCoreApplication::translate("MeetingUI", descUtf8.constData());
        } else {
            field.description.clear();
        }
        if (field.checkBox) {
            field.checkBox->setText(field.labelText);
            if (!field.description.isEmpty()) {
                field.checkBox->setToolTip(field.description);
            }
        }
        if (field.titleLabel) {
            field.titleLabel->setText(field.labelText);
        }
        if (field.slider && !field.description.isEmpty()) {
            field.slider->setToolTip(field.description);
        }
        if (field.spinBox && !field.description.isEmpty()) {
            field.spinBox->setToolTip(field.description);
        }
        if (field.lineEdit && !field.description.isEmpty()) {
            field.lineEdit->setToolTip(field.description);
        }
        if (field.browseButton) {
            field.browseButton->setText(QCoreApplication::translate("MeetingUI", "Browse..."));
        }
        if (field.comboBox) {
            field.comboBox->setAccessibleName(field.labelText);
            for (int i = 0; i < static_cast<int>(field.options.size()) && i < field.comboBox->count(); ++i) {
                auto &opt = field.options[static_cast<std::size_t>(i)];
                opt.label = localizedEnumLabel(opt.value, opt.explicitLabel, opt.labelKey);
                field.comboBox->setItemText(i, opt.label);
            }
            if (!field.description.isEmpty()) {
                field.comboBox->setToolTip(field.description);
            }
        }
    }
}

void EffectsSchemaFormWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if (_pendingUiRefresh) {
        _pendingUiRefresh = false;
        retranslateUi();
        applyToneToControls();
        updateConditionalVisibility();
    }
}

void EffectsSchemaFormWidget::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event && event->type() == QEvent::LanguageChange) {
        if (!isVisible()) {
            _pendingUiRefresh = true;
            return;
        }
        retranslateUi();
    }
}

} // namespace MeetingUI

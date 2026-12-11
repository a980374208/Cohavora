// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/ui/app_theme.h"

#include <QtCore/QJsonValue>
#include <QtCore/QString>
#include <QtCore/QVariant>
#include <QtWidgets/QWidget>

#include <functional>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QSpinBox;
class QVBoxLayout;

namespace MeetingUI {

class EffectsSchemaFormWidget final : public QWidget {
    Q_OBJECT
public:
    explicit EffectsSchemaFormWidget(QWidget *parent = nullptr);
    ~EffectsSchemaFormWidget() override = default;

    // Parses either standard JSON Schema ("type":"object","properties":{...})
    // or VideoEffectController::ExportPropertiesSchemaJson() ("groups":[...]).
    bool setSchemaJson(const QString &schemaJson, const QString &initialValuesJson = {});
    QString schemaJson() const { return _schemaJson; }

    void setValuesJson(const QString &valuesJson);
    QString valuesJson() const;

    void resetToDefaults();
    void clearSchema();
    bool hasProperties() const { return !_fields.empty(); }

    void setHeaderVisible(bool visible);
    bool isHeaderVisible() const noexcept { return _headerVisible; }

    void setTone(AppTheme::Tone tone);
    void retranslateUi();

signals:
    void valuesChanged(const QString &valuesJson);
    void propertyChanged(const QString &pathOrKey, const QVariant &value);

protected:
    void showEvent(QShowEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    enum class FieldKind {
        Number,
        Integer,
        Boolean,
        Enum,
        String,
        FilePath,
    };

    struct EnumOption {
        QString value;
        QString explicitLabel;
        QString labelKey;
        QString label;
    };

    struct FieldBinding {
        QString key;
        QString path;
        QString explicitTitle;
        QString labelKey;
        QString rawDescription;
        QString labelText;
        QString description;
        FieldKind kind = FieldKind::String;
        double minVal = 0.0;
        double maxVal = 1.0;
        double stepVal = 0.01;
        QJsonValue defaultVal;
        QJsonValue currentVal;
        std::vector<EnumOption> options;
        QString fileFilter;
        QString visibleWhenPath;
        QString visibleWhenEquals;

        QWidget *rowWidget = nullptr;
        QLabel *titleLabel = nullptr;
        QLabel *valueLabel = nullptr;
        QSlider *slider = nullptr;
        QSpinBox *spinBox = nullptr;
        QCheckBox *checkBox = nullptr;
        QComboBox *comboBox = nullptr;
        QLineEdit *lineEdit = nullptr;
        QPushButton *browseButton = nullptr;
    };

    void rebuildFormUi();
    void applyValuesToControls();
    void updateConditionalVisibility();
    QJsonValue readFieldValueByPath(const QString &pathOrKey) const;
    void emitCurrentValues(const QString &changedPath, const QVariant &changedValue);
    void applyToneToControls();
    static QString localizedSchemaTitle(const QString &rawTitle);
    static QString localizedPropertyLabel(
        const QString &key,
        const QString &explicitTitle,
        const QString &labelKey);
    static QString localizedEnumLabel(
        const QString &valStr,
        const QString &explicitLabel,
        const QString &labelKey);
    static QString friendlyLabelForKey(const QString &keyOrLabelKey);

    QString _schemaJson;
    QString _schemaTitle;
    QString _pendingValuesJson;
    bool _nestedPaths = false;
    bool _headerVisible = true;
    bool _updatingControls = false;
    bool _pendingUiRefresh = false;
    AppTheme::Tone _tone = AppTheme::Tone::Light;

    QVBoxLayout *_rootLayout = nullptr;
    QLabel *_headerLabel = nullptr;
    QLabel *_emptyLabel = nullptr;
    std::vector<FieldBinding> _fields;
};

} // namespace MeetingUI

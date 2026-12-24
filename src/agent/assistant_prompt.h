// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QString>

// Suppress tools only for complete, context-independent utterances.
inline bool assistantLocalOnlyPrompt(const QString &prompt) {
    QString text = prompt.trimmed().toLower();
    while (!text.isEmpty() && (text.back().isSpace() || QStringLiteral(".。?？!！~～").contains(text.back()))) {
        text.chop(1);
    }
    for (const auto &phrase : {
            QStringLiteral("你好"), QStringLiteral("您好"),
            QStringLiteral("早上好"), QStringLiteral("上午好"),
            QStringLiteral("下午好"), QStringLiteral("晚上好"),
            QStringLiteral("hi"), QStringLiteral("hello"),
            QStringLiteral("几点"), QStringLiteral("几点了"),
            QStringLiteral("现在几点"), QStringLiteral("现在几点了"),
            QStringLiteral("今天几号"),
            QStringLiteral("今天星期几"), QStringLiteral("今天星期几呀"),
            QStringLiteral("今天周几"), QStringLiteral("今天周几呀"),
            QStringLiteral("what time is it"), QStringLiteral("what time is it now"),
            QStringLiteral("what's the time"), QStringLiteral("whats the time"),
            QStringLiteral("what day is it"), QStringLiteral("what day is it today"),
            QStringLiteral("what's the date"), QStringLiteral("what's the date today")}) {
        if (text == phrase) return true;
    }
    return false;
}

#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QLocale>
#include <QtCore/QMetaType>
#include <QtCore/QString>
#include <QtCore/QCoreApplication>

#include <cstdint>

namespace OpenMeeting {

enum class ChatMessageType {
    Text,
    Image,
    File
};

enum class MessageSendStatus {
    Sending,   // 发送中 / 上传中
    Sent,      // 发送成功 / 已送达 / 接收完成
    Failed,    // 失败
    Receiving  // 接收中 / 下载中
};

/**
 * @brief 会议聊天消息值对象（供持久化、MVD 模型、委托绘制与详情回顾共用）。
 */
struct ChatMessageItem {
    QString id;
    QString senderIdentity;
    QString senderName;
    ChatMessageType type = ChatMessageType::Text;
    QString text;           // 文本内容或图片/文件的附带描述
    QString fileName;       // 文件名 (例如 screenshot.png, report.pdf)
    qint64 fileSize = 0;    // 文件大小 (字节)
    QByteArray fileData;    // 图片或文件的二进制数据（不持久化到 JSON 历史）
    QString localFilePath;  // 若为本地发出的文件，保留本地路径以便直接打开
    qint64 timestamp = 0;   // 毫秒时间戳
    qint64 seq = 0;         // 全局单调递增时序序号
    bool isMine = false;
    MessageSendStatus status = MessageSendStatus::Sent;
    int progress = 100;     // 传输进度 0~100
    QString errorMessage;   // 失败错误信息

    // 阶段 2A：私聊与撤回元数据
    bool isPrivate = false;
    QString recipientIdentity;
    QString recipientName;
    bool isRecalled = false;
    qint64 recalledAt = 0;
    QString recalledByName;
};

inline QString formatChatFileSize(qint64 bytes) {
    if (bytes < 1024) {
        return QCoreApplication::translate("MeetingUI", "%1 B").arg(QLocale().toString(bytes));
    }
    const double kb = bytes / 1024.0;
    if (kb < 1024.0) {
        return QCoreApplication::translate("MeetingUI", "%1 KB").arg(QLocale().toString(kb, 'f', 1));
    }
    const double mb = kb / 1024.0;
    return QCoreApplication::translate("MeetingUI", "%1 MB").arg(QLocale().toString(mb, 'f', 1));
}

} // namespace OpenMeeting

Q_DECLARE_METATYPE(OpenMeeting::ChatMessageItem)

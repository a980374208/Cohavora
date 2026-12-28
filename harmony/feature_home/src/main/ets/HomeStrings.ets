// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';

const HOME_ZH: Map<string, string> = new Map<string, string>();
const HOME_EN: Map<string, string> = new Map<string, string>();

function addHomeStr(key: string, zh: string, en: string): void {
  HOME_ZH.set(key, zh);
  HOME_EN.set(key, en);
}

addHomeStr('hero_badge', 'Cohavora 协作空间', 'Cohavora Workspace');
addHomeStr('hero_tagline', '随时随地开启高清安全协作', 'Secure HD Collaboration Anywhere');
addHomeStr('e2ee_ready', 'E2EE 就绪', 'E2EE Ready');
addHomeStr('quick_meeting', '快速会议', 'Quick Meeting');
addHomeStr('join_meeting', '加入会议', 'Join Meeting');
addHomeStr('pill_schedule', '预约会议', 'Schedule');
addHomeStr('pill_wireless_share', '无线共享', 'Wireless Share');
addHomeStr('pill_ai_minutes', 'AI 纪要', 'AI Minutes');
addHomeStr('active_meeting_badge', '会议进行中', 'Active Meeting');
addHomeStr('return_meeting_btn', '回到会议', 'Return');
addHomeStr('copied_code_toast', '已复制 ID：{0}', 'Copied ID: {0}');
addHomeStr('copied_invite_toast', '已复制会议邀请信息', 'Copied meeting invite');
addHomeStr('refresh_btn', '刷新', 'Refresh');
addHomeStr('upcoming_header', '今日与近期日程 ({0})', 'Upcoming Schedule ({0})');
addHomeStr('new_schedule_link', '+ 新建预约', '+ Schedule');
addHomeStr('empty_schedule_title', '暂无日程会议', 'No Scheduled Meetings');
addHomeStr('empty_schedule_hint', '可点击上方「快速会议」或「预约会议」创建新日程', 'Tap Quick Meeting or Schedule above to start or plan a meeting.');
addHomeStr('history_header', '最近会议与纪要 ({0})', 'Recent History & Minutes ({0})');
addHomeStr('empty_history_title', '暂无历史会议记录', 'No Recent Meeting Records');
addHomeStr('empty_history_hint', '参会结束并生成本地录制或 AI 纪要后将展示在这里', 'Completed meetings with recordings or AI minutes will appear here.');
addHomeStr('status_live', '进行中', 'Live');
addHomeStr('status_unsupported', '不支持', 'Unsupported');
addHomeStr('status_scheduled', '已预约', 'Scheduled');
addHomeStr('status_ended', '已结束', 'Ended');
addHomeStr('status_cancelled', '已取消', 'Cancelled');
addHomeStr('btn_enter', '进入', 'Enter');
addHomeStr('btn_join_now', '立即入会', 'Join Now');
addHomeStr('btn_cancel', '取消', 'Cancel');
addHomeStr('btn_confirm_cancel', '确认取消', 'Confirm Cancel');
addHomeStr('btn_keep', '暂不', 'Keep');
addHomeStr('duration_min', '{0} 分钟', '{0} min');
addHomeStr('host_prefix', '主持：{0}', 'Host: {0}');
addHomeStr('participants_count', '{0} 人参会', '{0} participants');
addHomeStr('has_transcript', '含转写', 'Transcript');
addHomeStr('has_recording', '含录制', 'Recording');
addHomeStr('join_sheet_title', '加入会议', 'Join Meeting');
addHomeStr('meeting_code_label', '会议号', 'Meeting ID');
addHomeStr('meeting_code_placeholder', '请输入 9 位会议号（如 842910365）', 'Enter meeting code (e.g. 842910365)');
addHomeStr('join_pwd_label', '会议密码（可选）', 'Meeting Password (Optional)');
addHomeStr('join_pwd_placeholder', '无密码请留空', 'Leave blank if none');
addHomeStr('join_mic_on', '入会时开启麦克风', 'Turn on microphone on join');
addHomeStr('join_cam_on', '入会时开启摄像头', 'Turn on camera on join');
addHomeStr('join_e2ee', '端到端加密 (E2EE)', 'End-to-End Encryption (E2EE)');
addHomeStr('join_e2ee_key_label', '会议共享密钥', 'Shared E2EE Passphrase');
addHomeStr('join_e2ee_key_placeholder', '1 至 4096 位可打印 ASCII 字符', '1 to 4096 printable ASCII characters');
addHomeStr('join_submit_btn', '立即加入会议', 'Join Now');
addHomeStr('join_direct_toggle_collapsed', '高级 LiveKit 直连（URL + Token）▾', 'Advanced LiveKit Connection (URL + Token) ▾');
addHomeStr('join_direct_toggle_expanded', '高级 LiveKit 直连（URL + Token）▴', 'Advanced LiveKit Connection (URL + Token) ▴');
addHomeStr('join_direct_url_label', 'LiveKit 服务器地址', 'LiveKit Server URL');
addHomeStr('join_direct_url_placeholder', '例如 ws://127.0.0.1:7880 或 wss://...', 'e.g. ws://127.0.0.1:7880 or wss://...');
addHomeStr('join_direct_token_label', '自定义 LiveKit Token', 'Custom LiveKit Token');
addHomeStr('join_direct_token_placeholder', '填写后将直接连接 LiveKit 入会', 'Enter LiveKit JWT for direct connection');
addHomeStr('err_invalid_code', '请输入有效的会议号', 'Please enter a valid meeting code.');
addHomeStr('err_direct_url_empty', '请输入 LiveKit 服务器地址（ws:// 或 wss://）', 'Please enter a LiveKit Server URL (ws:// or wss://).');
addHomeStr('err_offline_guest_requires_token', '离线直连访客模式：请填写下方 LiveKit 服务器地址与 Token 直连入会，或待业务服恢复后重新以访客登录', 'Offline guest mode: enter a LiveKit Server URL and Token below, or reconnect when the business server is reachable.');
addHomeStr('guest_schedule_requires_account', '访客模式支持加入会议与发起快速会议，预约会议请登录正式账号', 'Guest mode supports joining meetings and starting Quick Meetings. Sign in with an account to schedule.');
addHomeStr('err_e2ee_key_invalid', '会议共享密钥须为 1 至 4096 个可打印 ASCII 字符', 'E2EE key must be 1 to 4096 printable ASCII characters.');
addHomeStr('schedule_sheet_title', '预约会议', 'Schedule Meeting');
addHomeStr('schedule_default_title', 'Cohavora 协同评审会', 'Cohavora Sync Meeting');
addHomeStr('schedule_topic_label', '会议主题', 'Meeting Topic');
addHomeStr('schedule_custom', '自定义', 'Custom');
addHomeStr('schedule_delay_label', '多少分钟后开始', 'Starts In (Minutes)');
addHomeStr('schedule_duration_label', '会议时长 (分钟)', 'Duration (Minutes)');
addHomeStr('delay_15m', '15 分钟后', 'In 15m');
addHomeStr('delay_30m', '30 分钟后', 'In 30m');
addHomeStr('delay_1h', '1 小时后', 'In 1h');
addHomeStr('delay_2h', '2 小时后', 'In 2h');
addHomeStr('dur_30m', '30 分钟', '30m');
addHomeStr('dur_45m', '45 分钟', '45m');
addHomeStr('dur_60m', '60 分钟', '60m');
addHomeStr('dur_90m', '90 分钟', '90m');
addHomeStr('schedule_pwd_label', '入会密码（留空不设）', 'Password (Optional)');
addHomeStr('schedule_e2ee_on', '启用端到端加密 (E2EE)', 'Enable End-to-End Encryption (E2EE)');
addHomeStr('schedule_e2ee_locked_sub', '预约创建后加密属性已锁定，暂不支持修改', 'Encryption is locked after creation and cannot be changed when editing');
addHomeStr('schedule_e2ee_unknown_sub', '加密状态待服务端确认，编辑预约暂不支持变更加密属性', 'Encryption status is unconfirmed by server and cannot be changed when editing');
addHomeStr('schedule_submit_btn', '提交预约', 'Create Scheduled Meeting');
addHomeStr('err_topic_empty', '请输入会议主题', 'Please enter a meeting topic.');
addHomeStr('detail_time_label', '开始时间', 'Start Time');
addHomeStr('detail_duration_label', '预计时长', 'Duration');
addHomeStr('detail_host_label', '主持人', 'Host');
addHomeStr('detail_copy_invite', '复制邀请', 'Copy Invite');
addHomeStr('detail_cancel_prompt', '确认取消该日程会议？', 'Cancel this scheduled meeting?');
addHomeStr('record_detail_title', '会议记录与 AI 纪要', 'Meeting Record & AI Minutes');
addHomeStr('record_no_summary', '暂无 AI 摘要文本，可在 AI 纪要页面重新提取。', 'No summary available yet. Open AI Minutes to generate one.');
addHomeStr('record_open_minutes_btn', '查看完整 AI 纪要', 'Open AI Minutes');
addHomeStr('scheduled_pwd_title', '输入入会密码', 'Meeting Password Required');
addHomeStr('scheduled_pwd_hint', '该日程会议已设置入会密码，请输入后进入', 'This meeting requires a password to join.');
addHomeStr('err_scheduled_pwd_empty', '请输入会议密码', 'Please enter the meeting password.');
addHomeStr('err_media_permission_denied', '未授予麦克风或摄像头权限，将以静音/关闭摄像头入会', 'Mic or camera permission denied; joining muted.');
addHomeStr('schedule_repeat_label', '周期重复规则', 'Recurrence');
addHomeStr('repeat_none', '不重复', 'One-time');
addHomeStr('repeat_daily', '每天', 'Daily');
addHomeStr('repeat_weekly', '每周', 'Weekly');
addHomeStr('repeat_monthly', '每月', 'Monthly');
addHomeStr('schedule_invitees_label', '邀请联系人 ({0})', 'Invitees ({0})');
addHomeStr('schedule_invitees_empty', '暂无同步联系人，可先在通讯录中添加好友', 'No synced contacts available yet.');
addHomeStr('schedule_edit_title', '修改预约会议', 'Edit Scheduled Meeting');
addHomeStr('schedule_update_submit', '保存修改', 'Save Changes');
addHomeStr('detail_edit_btn', '编辑', 'Edit');
addHomeStr('detail_pwd_label', '会议密码', 'Password');
addHomeStr('detail_e2ee_label', '端到端加密', 'Encryption');
addHomeStr('detail_e2ee_on', '已启用', 'Enabled');
addHomeStr('detail_e2ee_off', '未启用', 'Disabled');
addHomeStr('detail_e2ee_unknown', '待服务端确认', 'Unconfirmed');
addHomeStr('detail_repeat_label', '重复频率', 'Recurrence');
addHomeStr('detail_invitees_label', '受邀成员', 'Invitees');
addHomeStr('detail_invitees_count', '{0} 位受邀人', '{0} invitees');
addHomeStr('profile_edit_title', '编辑个人资料', 'Edit Profile');
addHomeStr('profile_nickname_label', '显示昵称', 'Display Name');
addHomeStr('profile_email_label', '电子邮箱', 'Email');
addHomeStr('profile_phone_label', '手机号码', 'Phone');
addHomeStr('profile_signature_label', '个性签名', 'Signature');
addHomeStr('profile_save_btn', '保存资料', 'Save Profile');
addHomeStr('profile_saved_toast', '个人资料已更新', 'Profile updated');
addHomeStr('profile_save_failed', '个人资料更新失败', 'Failed to update profile');
addHomeStr('copilot_btn', 'AI 助手', 'AI Copilot');
addHomeStr('copilot_sheet_title', 'AI 会议助手', 'AI Copilot');
addHomeStr('copilot_empty_hint', '可查询日程、联系人、组织架构与客户端设置，或下达需确认的入会与调度指令。', 'Ask about schedules, contacts, org directory, settings, or confirm actions to run.');
addHomeStr('copilot_input_placeholder', '输入指令或问题...', 'Ask Copilot anything...');
addHomeStr('copilot_send_btn', '发送', 'Send');
addHomeStr('copilot_cancel_btn', '中断', 'Stop');
addHomeStr('copilot_clear_btn', '清空', 'Clear');
addHomeStr('copilot_user_label', '我', 'You');
addHomeStr('copilot_assistant_label', 'AI 助手', 'Copilot');
addHomeStr('copilot_error_label', '提示', 'Notice');
addHomeStr('copilot_confirm_btn', '确认执行', 'Confirm');
addHomeStr('copilot_reject_btn', '拒绝', 'Reject');
addHomeStr('copilot_status_pending', '待确认', 'Pending');
addHomeStr('copilot_status_executed', '已执行', 'Executed');
addHomeStr('copilot_status_rejected', '已拒绝', 'Rejected');
addHomeStr('copilot_status_failed', '失败', 'Failed');
addHomeStr('minutes_history_title', 'AI 会议纪要历史', 'AI Minutes History');
addHomeStr('minutes_history_empty', '暂无本地保存的会议纪要（最多保留最近 20 份）', 'No saved meeting minutes yet (keeps latest 20).');
addHomeStr('minutes_export_btn', '导出 Markdown', 'Export .md');
addHomeStr('minutes_delete_btn', '删除', 'Delete');
addHomeStr('minutes_back_list', '返回列表', 'Back to List');
addHomeStr('minutes_ai_settings_btn', 'AI 模型设置', 'AI Settings');
addHomeStr('minutes_summary_sec', '会议摘要', 'Summary');
addHomeStr('minutes_keypoints_sec', '核心要点', 'Key Points');
addHomeStr('minutes_decisions_sec', '关键结论', 'Key Decisions');
addHomeStr('minutes_actions_sec', '待办事项', 'Action Items');
addHomeStr('wireless_share_sheet_title', '无线屏幕共享', 'Wireless Screen Share');
addHomeStr('wireless_share_sheet_subtitle', '默认关闭摄像头加入或创建会议，连接成功后将自动拉起系统屏幕共享授权。', 'Join or start a meeting with camera off and automatically launch screen sharing once connected.');
addHomeStr('wireless_share_join_section', '加入已有会议共享', 'Join Existing Meeting to Share');
addHomeStr('wireless_share_join_btn', '加入并共享屏幕', 'Join & Share Screen');
addHomeStr('wireless_share_quick_section', '即时无线投屏会议', 'Instant Wireless Share Meeting');
addHomeStr('wireless_share_quick_subtitle', '立即创建新会议室，连接就绪后自动弹出屏幕采集选择框。', 'Start an instant room right away and open the screen share prompt as soon as connected.');
addHomeStr('wireless_share_quick_e2ee_hint', '当前已开启默认端到端加密但尚未保存共享密钥，请先前往设置配置密钥后再发起即时加密投屏。', 'Default E2EE is enabled without a saved shared key. Configure a key in Settings first before starting an instant encrypted room.');
addHomeStr('wireless_share_quick_btn', '发起即时共享会议', 'Start Instant Share Meeting');
addHomeStr('e2ee_key_optional_hint', '会议共享密钥（留空沿用已配置密钥）', 'Shared E2EE key (leave blank to reuse saved)');
addHomeStr('err_e2ee_key_required', '已开启端到端加密，请输入会议共享密钥', 'E2EE is enabled; please enter the shared key.');
addHomeStr('assistant_card_title', 'AI 助手', 'AI Copilot');
addHomeStr('assistant_card_subtitle', '会前查日程、查设备、查更新、调偏好或一键入会', 'Check schedule, devices, updates, settings, or join before a meeting');
addHomeStr('assistant_status_pending', '待确认 ({0})', 'Confirm ({0})');
addHomeStr('assistant_status_busy', '处理中', 'Busy');
addHomeStr('assistant_status_msgs', '{0} 条对话', '{0} msgs');
addHomeStr('assistant_status_open', '打开', 'Open');
addHomeStr('assistant_paused_in_meeting', '当前正在会议中，会前大厅 AI 助手已暂停。请返回会议界面使用会中 AI 助手。', 'You are currently in a meeting, so the lobby AI Copilot is paused. Please return to the meeting to use the in-meeting Copilot.');
addHomeStr('copilot_lobby_title', '大厅 AI 助手', 'Lobby AI Copilot');
addHomeStr('copilot_status_confirmed', '已确认', 'Confirmed');
addHomeStr('multi_device_banner', '当前已有 {0} 台设备同时在线 · 查看', '{0} devices signed in · View');
addHomeStr('sessions_sheet_title', '已登录设备管理', 'Signed-in Devices');
addHomeStr('sessions_sheet_subtitle', '可查看已登录设备在线状态，并支持远程踢出指定设备', 'View online status and sign out other signed-in devices');
addHomeStr('sessions_refresh', '刷新列表', 'Refresh');
addHomeStr('sessions_current_badge', '当前设备', 'Current Device');
addHomeStr('sessions_sign_out_btn', '踢出下线', 'Sign Out');
addHomeStr('sessions_empty', '暂无其他在线设备记录。', 'No active device records found.');
addHomeStr('sessions_loading', '正在加载在线设备…', 'Loading signed-in devices…');
addHomeStr('sessions_status_online', '在线', 'Online');
addHomeStr('sessions_status_offline', '离线', 'Offline');
addHomeStr('sessions_meta', '{0} · {1} · 最近活跃 {2}', '{0} · {1} · Last active {2}');
addHomeStr('sessions_unknown_device', '未知设备', 'Unknown Device');

export class HomeStrings {
  public static tr(key: string, langCode: string = AppStrings.currentLanguageCode()): string {
    return AppStrings.getFromModule('home', key, HOME_ZH, HOME_EN, langCode);
  }

  public static fmt(
    key: string,
    langCode: string,
    ...args: Array<string | number>
  ): string {
    let text: string = HomeStrings.tr(key, langCode);
    for (let i: number = 0; i < args.length; i++) {
      const placeholder: string = `{${i}}`;
      text = text.split(placeholder).join(args[i].toString());
    }
    return text;
  }
}

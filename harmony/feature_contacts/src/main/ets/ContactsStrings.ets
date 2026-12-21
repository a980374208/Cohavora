// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppStrings } from 'core_model';

const CONTACTS_ZH: Map<string, string> = new Map<string, string>();
const CONTACTS_EN: Map<string, string> = new Map<string, string>();

function addContactsStr(key: string, zh: string, en: string): void {
  CONTACTS_ZH.set(key, zh);
  CONTACTS_EN.set(key, en);
}

addContactsStr('title', '通讯录', 'Contacts');
addContactsStr('refresh_btn', '刷新', 'Refresh');
addContactsStr('add_btn', '+ 添加', '+ Add');
addContactsStr('search_placeholder', '搜索姓名、账号、工号、部门或职位', 'Search name, account, employee ID, department, or title');
addContactsStr('requests_title', '新的联系人请求', 'Friend Requests');
addContactsStr('requests_pending', '{0} 条待处理申请', '{0} pending request(s)');
addContactsStr('requests_all_done', '全部申请已处理', 'All requests handled');
addContactsStr('req_accept', '同意', 'Accept');
addContactsStr('req_reject', '拒绝', 'Reject');
addContactsStr('req_accepted', '已添加', 'Added');
addContactsStr('req_rejected', '已拒绝', 'Declined');
addContactsStr('starred_section', '星标常用联系人', 'Starred Contacts');
addContactsStr('tab_contacts', '联系人与群组', 'Contacts & Groups');
addContactsStr('tab_org_tree', '企业组织架构', 'Organization');
addContactsStr('contacts_header', '常用联系人 ({0})', 'Contacts ({0})');
addContactsStr('groups_header', '协作群组 ({0})', 'Groups ({0})');
addContactsStr('ungrouped_group', '未分组', 'Ungrouped');
addContactsStr('group_members', '{0} 位成员', '{0} members');
addContactsStr('org_expand_all', '全部展开', 'Expand All');
addContactsStr('org_collapse_all', '全部收起', 'Collapse All');
addContactsStr('org_members_count', '{0} 人', '{0}');
addContactsStr('empty_contacts', '暂无匹配联系人', 'No matching contacts');
addContactsStr('empty_org', '暂无可见企业组织架构', 'No organization tree available');
addContactsStr('default_dept', '企业成员', 'Member');
addContactsStr('default_title', '同事', 'Colleague');
addContactsStr('presence_online', '在线', 'Online');
addContactsStr('presence_in_meeting', '会议中', 'In Meeting');
addContactsStr('presence_busy', '忙碌', 'Busy');
addContactsStr('presence_offline', '离线', 'Offline');
addContactsStr('presence_unknown', '未知', 'Unknown');
addContactsStr('detail_empty_hint', '选择左侧联系人或组织成员查看详情', 'Select a contact or member to view details');
addContactsStr('detail_user_id', '账号', 'Account');
addContactsStr('detail_department', '所属部门', 'Department');
addContactsStr('detail_position', '岗位职位', 'Position');
addContactsStr('detail_email', '企业邮箱', 'Email');
addContactsStr('detail_phone', '联系电话', 'Phone');
addContactsStr('detail_remark_label', '联系人备注', 'Remark / Alias');
addContactsStr('detail_remark_placeholder', '留空恢复默认昵称', 'Leave blank for default name');
addContactsStr('detail_save_remark', '保存备注', 'Save Remark');
addContactsStr('detail_star', '设为星标', 'Star');
addContactsStr('detail_unstar', '取消星标', 'Unstar');
addContactsStr('detail_voice_call', '语音呼叫', 'Audio Call');
addContactsStr('detail_video_call', '视频呼叫', 'Video Call');
addContactsStr('detail_invite_meeting', '邀请入会', 'Invite to Meeting');
addContactsStr('detail_add_friend', '发送好友申请', 'Send Friend Request');
addContactsStr('detail_greeting_label', '验证消息', 'Verification Message');
addContactsStr('detail_default_greeting', '您好，我是同事，请求添加联系人', 'Hi, colleague requesting to connect');
addContactsStr('add_sheet_title', '添加联系人', 'Add Contact');
addContactsStr('add_target_label', '对方账号 / 邮箱 / 工号', 'Account / Email / Employee No.');
addContactsStr('add_target_placeholder', '请输入对方账号、邮箱或工号', 'Enter account, email, or employee no.');
addContactsStr('add_submit_btn', '发送好友申请', 'Send Request');
addContactsStr('add_err_empty', '请输入对方账号、邮箱或工号', 'Please enter a target account, email, or employee no.');
addContactsStr('detail_personal_meeting_id', '个人会议号', 'Personal Meeting ID');
addContactsStr('detail_signature', '个性签名', 'Signature');
addContactsStr('detail_remove_btn', '删除联系人', 'Remove Contact');
addContactsStr('detail_remove_confirm', '确认删除好友？', 'Confirm Remove');
addContactsStr('detail_groups_label', '所属分组', 'Contact Groups');
addContactsStr('groups_manage_btn', '管理分组', 'Manage Groups');
addContactsStr('groups_create_label', '新建分组名称', 'New Group Name');
addContactsStr('groups_create_placeholder', '请输入分组名称', 'Enter group name');
addContactsStr('groups_create_btn', '创建分组', 'Create Group');
addContactsStr('groups_delete_btn', '删除', 'Delete');
addContactsStr('directory_remote_header', '全员目录搜索结果 ({0})', 'Directory Search Results ({0})');
addContactsStr('directory_searching', '正在搜索企业通讯录...', 'Searching enterprise directory...');
addContactsStr('org_loading_members', '正在加载部门成员...', 'Loading department members...');
addContactsStr('org_load_more', '加载更多成员', 'Load More Members');
addContactsStr('org_restricted', '无权限查看该部门成员明细', 'Restricted department: view permission denied');

export class ContactsStrings {
  public static tr(key: string, langCode: string = AppStrings.currentLanguageCode()): string {
    const dict: Map<string, string> = langCode === 'en' ? CONTACTS_EN : CONTACTS_ZH;
    const val: string | undefined = dict.get(key);
    if (val !== undefined) {
      return val;
    }
    const fallback: string | undefined = CONTACTS_EN.get(key);
    return fallback !== undefined ? fallback : key;
  }

  public static fmt(
    key: string,
    langCode: string,
    ...args: Array<string | number>
  ): string {
    let text: string = ContactsStrings.tr(key, langCode);
    for (let i: number = 0; i < args.length; i++) {
      const placeholder: string = `{${i}}`;
      text = text.split(placeholder).join(args[i].toString());
    }
    return text;
  }

  public static presenceLabel(status: string, langCode: string): string {
    if (status === 'online') {
      return ContactsStrings.tr('presence_online', langCode);
    }
    if (status === 'in_meeting') {
      return ContactsStrings.tr('presence_in_meeting', langCode);
    }
    if (status === 'busy') {
      return ContactsStrings.tr('presence_busy', langCode);
    }
    if (status === 'offline') {
      return ContactsStrings.tr('presence_offline', langCode);
    }
    return ContactsStrings.tr('presence_unknown', langCode);
  }
}

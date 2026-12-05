// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

(function (root) {
  'use strict';

  var NS = root.CohavoraProto = root.CohavoraProto || {};

  var SCHEMES = [
    {
      id: 'scheme-a',
      code: 'A',
      name: '青岚原生',
      shortName: '方案 A · 青岚 M3',
      tagline: '青绿主色 · 圆角卡片与底部工具栏',
      themeClass: 'theme-a',
      palette: ['#0D7A67', '#29A69B', '#EFF6F3', '#D7EFE8', '#14231F'],
      bullets: [
        '主界面采用 2×2 Expressive Tonal 色彩分层大卡 + M3 药丸选中态底栏',
        '会中采用 2×2 圆角视频卡 + 双层悬浮圆角操控 Dock，单手拇指热区友好',
        '白板与批注采用底部悬浮横向可滑动工具胶囊，贴合 Android 15 手势规范'
      ],
      composeNote: '可用 Material 3 的卡片、导航栏和底部弹层实现。'
    },
    {
      id: 'scheme-b',
      code: 'B',
      name: '极简商务',
      shortName: '方案 B · 极简商务',
      tagline: '桌面同款蓝色 · 紧凑布局',
      themeClass: 'theme-b',
      palette: ['#0969DA', '#F5F7FA', '#FFFFFF', '#DFE3E8', '#121820'],
      bullets: [
        '首页先显示近期会议，可直接入会或查看预约，个人会议室与四项操作排在日程下方',
        '会中默认聚焦演讲者大图 + 底部缩略条 + 贴底 5 键商务栏，信息一眼直达',
        '白板复刻桌面端左侧竖排工具轨，批注采用紧贴底部的双行高效率工具面板'
      ],
      composeNote: '以桌面端的蓝色、菜单命名与功能顺序为基准，方便已有用户迁移。'
    },
    {
      id: 'scheme-c',
      code: 'C',
      name: '沉浸暗夜',
      shortName: '方案 C · 沉浸暗夜',
      tagline: '深色舞台 · 悬浮导航与画中画',
      themeClass: 'theme-c',
      palette: ['#0D1117', '#161B24', '#58B4FF', '#2DD4BF', '#F0F6FC'],
      bullets: [
        '主界面采用超大极光渐变 Hero 入会卡 + 悬浮毛玻璃胶囊导航岛，视觉极具张力',
        '会中全出血无边框大画面 + 右上角画中画自拍 + 灵动顶部状态岛，屏占比最大化',
        '白板支持黑板/白纸一键切换，批注可一键收起为悬浮发光圆形批注球'
      ],
      composeNote: '适合长时间暗光参会与旗舰 OLED 屏幕，需在 Compose 中辅以 RenderEffect 模糊/渐变表面降级兼容。'
    }
  ];

  var SCREENS = [
    {
      id: 'login', label: '登录', desc: '账号、注册与访客入会',
      layouts: { A: '优先恢复上次账号', B: '账号表单优先 · 下方可恢复会话', C: '访客优先 · 输入会议号即可加入' }
    },
    {
      id: 'home', label: '主界面', desc: '发起会议与查看近期日程',
      layouts: { A: '四项操作分成两行大卡片', B: '近期会议优先 · 快捷操作排在日程下方', C: '个人会议室优先 · 开会与入会并列' }
    },
    {
      id: 'meeting', label: '会中', desc: '四人宫格、演讲者与画中画', landscapeRecommended: true,
      layouts: { A: '四人宫格 · 双层控制栏', B: '演讲者大图 · 成员缩略条', C: '主画面铺满舞台 · 右上角本机小窗' }
    },
    {
      id: 'contacts', label: '通讯录', desc: '查找同事与浏览组织架构',
      layouts: { A: '分组列表，点进名片呼叫', B: '联系人行内直接语音或视频呼叫', C: '星标头像带置于分组列表上方' }
    },
    {
      id: 'share', label: '共享', desc: '观看共享与本机投屏', landscapeRecommended: true,
      layouts: { A: '圆角底栏集中观看操作', B: '贴底控制栏留出演示区', C: '深色舞台搭配悬浮控制栏' }
    },
    {
      id: 'whiteboard', label: '白板', desc: '多页画布与绘图工具', landscapeRecommended: true,
      layouts: { A: '白纸画布 · 底部工具盘', B: '白纸画布 · 左侧工具栏', C: '黑板与白纸切换 · 底部工具盘' }
    },
    {
      id: 'annotation', label: '批注', desc: '圈画共享内容与穿透操作', landscapeRecommended: true,
      layouts: { A: '工具与色板浮在原稿上方', B: '双行工具栏固定在原稿下方', C: '浮动工具可收起到右下角' }
    },
    {
      id: 'settings', label: '设置', desc: '外观、设备与入会偏好',
      layouts: { A: '分组长页 · 顶部可筛选', B: '分类目录 · 点进独立详情', C: '入会设备快捷开关 · 下方按分类调整' }
    }
  ];

  var USER = {
    name: '林晨',
    initials: '林',
    email: 'linchen@cohavora.io',
    role: '客户端架构师',
    dept: '移动客户端组',
    pmi: '842 910 365',
    serverUrl: 'https://meet.cohavora.io',
    regUrl: 'https://auth.cohavora.io'
  };

  var MEETINGS = [
    {
      id: 'm1',
      title: '移动端设计评审',
      code: '842 910 365',
      time: '15:30 - 16:30',
      host: '周明',
      count: 6,
      status: 'live',
      statusText: '进行中',
      e2ee: true
    },
    {
      id: 'm2',
      title: '白板协作体验走查',
      code: '519 204 881',
      time: '16:45 - 17:30',
      host: '苏瑶',
      count: 4,
      status: 'upcoming',
      statusText: '即将开始',
      e2ee: true
    },
    {
      id: 'm3',
      title: '音视频体验复盘',
      code: '306 774 129',
      time: '明日 10:00',
      host: '林晨',
      count: 8,
      status: 'scheduled',
      statusText: '已预约',
      e2ee: false
    }
  ];

  var PARTICIPANTS = [
    { id: 'p1', name: '林晨 (我)', short: '林', role: '主持人', dept: '移动客户端组', muted: false, camOn: true, speaking: false, hand: false, color: '#0D7A67', device: 'Android' },
    { id: 'p2', name: '周明', short: '周', role: '正在共享', dept: '音视频内核组', muted: false, camOn: true, speaking: true, hand: false, color: '#0969DA', device: 'Windows' },
    { id: 'p3', name: '苏瑶', short: '苏', role: '联席主持', dept: '产品设计部', muted: false, camOn: true, speaking: false, hand: false, color: '#7C3AED', device: 'macOS' },
    { id: 'p4', name: '陈浩', short: '陈', role: '参会者', dept: '音视频内核组', muted: true, camOn: false, speaking: false, hand: true, color: '#D97706', device: 'Linux' },
    { id: 'p5', name: '高远', short: '高', role: '参会者', dept: '移动客户端组', muted: true, camOn: true, speaking: false, hand: false, color: '#0891B2', device: 'Android' },
    { id: 'p6', name: '王宁', short: '王', role: '参会者', dept: '服务端架构组', muted: true, camOn: false, speaking: false, hand: false, color: '#DC2626', device: 'Windows' }
  ];

  var CHAT_MESSAGES = [
    { id: 'c1', sender: '周明', time: '16:02', text: '我把这次评审的演示稿打开了，大家可以直接在共享画面上批注。', self: false },
    { id: 'c2', sender: '苏瑶', time: '16:04', text: '我把三套移动端 UI 原型链接发群里了，重点看下横屏白板工具栏。', self: false },
    { id: 'c3', sender: '林晨', time: '16:06', text: '收到，等会切共享看批注的穿透点击手感。', self: true }
  ];

  var COPILOT_SUMMARY = {
    highlights: [
      '确认 Android 端优先采用 Compose + SurfaceView 承载解码视频流，避免纹理拷贝。',
      '白板与批注共用统一坐标系（规范化 16:9 逻辑画布），支持撤销与主机锁定。',
      '系统音频共享基于 Android 10+ AudioPlaybackCapture，需提供清晰权限引导。'
    ],
    todos: [
      { owner: '林晨', task: '完成 Android UI 选型定稿并搭好 Navigation 骨架' },
      { owner: '周明', task: '补充 MediaCodec 硬编回退检测日志埋点' }
    ]
  };

  var CONTACT_REQUESTS = [
    { id: 'req1', name: '赵宇轩', short: '赵', dept: '后端信令组 · 高级工程师', note: '请求添加联系人：对齐 Room RPC 状态码', color: '#0891B2' },
    { id: 'req2', name: '陆清岚', short: '陆', dept: 'QA 自动化组 · 测试主管', note: '请求添加联系人：Android 真机弱网验收', color: '#9333EA' }
  ];

  var CONTACTS_LIST = [
    { id: 'u1', name: '周明', short: '周', dept: '音视频内核组', title: 'Tech Lead', status: 'meeting', statusText: '会议中', group: 'core', star: true, pmi: '612 408 991', email: 'zhouming@cohavora.io', color: '#0969DA' },
    { id: 'u2', name: '苏瑶', short: '苏', dept: '产品设计部', title: '首席交互设计师', status: 'online', statusText: '在线', group: 'core', star: true, pmi: '734 118 205', email: 'suyao@cohavora.io', color: '#7C3AED' },
    { id: 'u3', name: '陈浩', short: '陈', dept: '音视频内核组', title: 'RTC 专家', status: 'online', statusText: '在线', group: 'core', star: false, pmi: '390 882 140', email: 'chenhao@cohavora.io', color: '#D97706' },
    { id: 'u4', name: '高远', short: '高', dept: '移动客户端组', title: 'Android 资深开发', status: 'busy', statusText: '忙碌 · 代码评审', group: 'core', star: true, pmi: '455 720 318', email: 'gaoyuan@cohavora.io', color: '#0891B2' },
    { id: 'u5', name: '王宁', short: '王', dept: '服务端架构组', title: '信令架构师', status: 'online', statusText: '在线', group: 'collab', star: false, pmi: '908 312 640', email: 'wangning@cohavora.io', color: '#DC2626' },
    { id: 'u6', name: '沈墨', short: '沈', dept: '声学算法外部顾问', title: 'AEC/ANS 顾问', status: 'offline', statusText: '离线 · 2小时前', group: 'partner', star: false, pmi: '218 665 409', email: 'shenmo@partner.dev', color: '#475569' }
  ];

  var CONTACT_GROUPS = [
    { id: 'star', label: '星标常用联系人', filter: function (u) { return u.star; } },
    { id: 'core', label: '客户端与内核核心组', filter: function (u) { return u.group === 'core'; } },
    { id: 'collab', label: '服务端与外部协作', filter: function (u) { return u.group === 'collab' || u.group === 'partner'; } }
  ];

  var ORG_DEPTS = [
    { id: 'd1', name: '音视频内核组', path: 'Cohavora 研发中心 / 音视频内核组', members: ['u1', 'u3'] },
    { id: 'd2', name: '移动客户端组', path: 'Cohavora 研发中心 / 移动客户端组', members: ['u4'] },
    { id: 'd3', name: '产品设计部', path: 'Cohavora 研发中心 / 产品设计部', members: ['u2'] },
    { id: 'd4', name: '服务端架构组', path: 'Cohavora 研发中心 / 服务端架构组', members: ['u5'] }
  ];

  var WB_TOOLS = [
    { id: 'pen', label: '画笔', icon: 'pen' },
    { id: 'highlighter', label: '荧光', icon: 'highlighter' },
    { id: 'line', label: '直线', icon: 'line' },
    { id: 'rect', label: '矩形', icon: 'rect' },
    { id: 'ellipse', label: '椭圆', icon: 'ellipse' },
    { id: 'arrow', label: '箭头', icon: 'arrow' },
    { id: 'text', label: '文字', icon: 'text' },
    { id: 'eraser', label: '橡皮', icon: 'eraser' },
    { id: 'laser', label: '激光', icon: 'laser' },
    { id: 'pan', label: '平移', icon: 'pan' }
  ];

  var ANNO_TOOLS = WB_TOOLS.slice(0, 9);

  var INK_COLORS = [
    { id: '#1F2329', name: '墨黑' },
    { id: '#E11D48', name: '朱红' },
    { id: '#0969DA', name: '商务蓝' },
    { id: '#0D7A67', name: '青绿' },
    { id: '#D97706', name: '琥珀' },
    { id: '#7C3AED', name: '紫罗兰' }
  ];

  var SETTINGS_TABS = [
    { id: 'all', label: '全部' },
    { id: 'general', label: '常规', icon: 'settings', detail: '外观、入会习惯与屏幕常亮' },
    { id: 'video', label: '视频', icon: 'cam', detail: '摄像头预览、镜像与编码' },
    { id: 'audio', label: '音频', icon: 'mic', detail: '声音输出与麦克风测试' },
    { id: 'security', label: '安全', icon: 'shield', detail: '会议加密与共享隐私' },
    { id: 'copilot', label: 'AI 助手', icon: 'copilot', detail: '字幕、翻译与会后纪要' },
    { id: 'about', label: '关于', icon: 'signal', detail: '版本信息与网络诊断' }
  ];

  NS.Data = {
    SCHEMES: SCHEMES,
    SCREENS: SCREENS,
    USER: USER,
    MEETINGS: MEETINGS,
    PARTICIPANTS: PARTICIPANTS,
    CHAT_MESSAGES: CHAT_MESSAGES,
    COPILOT_SUMMARY: COPILOT_SUMMARY,
    CONTACT_REQUESTS: CONTACT_REQUESTS,
    CONTACTS_LIST: CONTACTS_LIST,
    CONTACT_GROUPS: CONTACT_GROUPS,
    ORG_DEPTS: ORG_DEPTS,
    WB_TOOLS: WB_TOOLS,
    ANNO_TOOLS: ANNO_TOOLS,
    INK_COLORS: INK_COLORS,
    SETTINGS_TABS: SETTINGS_TABS,
    getScheme: function (id) {
      for (var i = 0; i < SCHEMES.length; i++) {
        if (SCHEMES[i].id === id) return SCHEMES[i];
      }
      return SCHEMES[0];
    },
    getScreen: function (id) {
      for (var i = 0; i < SCREENS.length; i++) {
        if (SCREENS[i].id === id) return SCREENS[i];
      }
      return SCREENS[0];
    }
  };
})(window);

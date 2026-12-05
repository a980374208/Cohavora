// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

(function (root) {
  'use strict';

  var NS = root.CohavoraProto = root.CohavoraProto || {};

  var COHAVORA_LOGO =
    '<g transform="translate(25 0)">' +
      '<path d="M190 32 H120 C78 32 47 50 26 82 Q23 87 28 90 L56 108 Q61 111 65 105 C78 84 96 74 121 74 H190 Q198 74 198 66 V40 Q198 32 190 32 Z" fill="#137A77"/>' +
      '<path d="M15 109 Q11 107 9 112 C6 123 6 133 9 144 Q11 149 15 147 L47 135 Q55 132 55 128 Q55 124 47 121 Z" fill="#29A69B"/>' +
      '<path d="M190 224 H120 C78 224 47 206 26 174 Q23 169 28 166 L56 148 Q61 145 65 151 C78 172 96 182 121 182 H190 Q198 182 198 190 V216 Q198 224 190 224 Z" fill="#137A77"/>' +
    '</g>';

  var PATHS = {
    // Navigation and general
    meeting: '<rect x="3" y="4" width="18" height="16" rx="3"/><path d="M8 2v4M16 2v4M3 9h18M9 14h6"/>',
    calendar: '<rect x="3" y="5" width="18" height="16" rx="2.5"/><path d="M7 3v4M17 3v4M3 10h18M8 14h2M12 14h4"/>',
    contacts: '<path d="M16 21v-2a4 4 0 0 0-4-4H6a4 4 0 0 0-4 4v2"/><circle cx="9" cy="7" r="3.5"/><path d="M22 21v-2a4 4 0 0 0-3-3.87M16 3.13a3.5 3.5 0 0 1 0 6.74"/>',
    copilot: '<path d="M12 2l2.2 6.2L20.5 10.5l-6.3 2.3L12 19l-2.2-6.2L3.5 10.5l6.3-2.3z"/><circle cx="19" cy="5" r="1.2" fill="currentColor" stroke="none"/>',
    settings: '<circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9a1.65 1.65 0 0 0 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"/>',
    search: '<circle cx="11" cy="11" r="7"/><path d="M20 20l-3.5-3.5"/>',
    plus: '<path d="M12 5v14M5 12h14"/>',
    back: '<path d="M15 18l-6-6 6-6"/>',
    more: '<circle cx="5" cy="12" r="1.6" fill="currentColor" stroke="none"/><circle cx="12" cy="12" r="1.6" fill="currentColor" stroke="none"/><circle cx="19" cy="12" r="1.6" fill="currentColor" stroke="none"/>',
    close: '<path d="M18 6L6 18M6 6l12 12"/>',
    lock: '<rect x="5" y="11" width="14" height="9" rx="2"/><path d="M8 11V7a4 4 0 0 1 8 0v4"/>',
    unlock: '<rect x="5" y="11" width="14" height="9" rx="2"/><path d="M8 11V7a4 4 0 0 1 7.7-1.5"/>',
    shield: '<path d="M12 2.5L4 6v5.5c0 5.2 3.4 9.5 8 10.5 4.6-1 8-5.3 8-10.5V6l-8-3.5z"/><path d="M9 12l2 2 4-4"/>',
    eye: '<path d="M2 12s3.8-6.5 10-6.5S22 12 22 12s-3.8 6.5-10 6.5S2 12 2 12z"/><circle cx="12" cy="12" r="2.8"/>',
    eyeOff: '<path d="M17.9 17.9A10.7 10.7 0 0 1 12 18.5C5.8 18.5 2 12 2 12a17.6 17.6 0 0 1 4.2-4.7M9.9 5.7A9.6 9.6 0 0 1 12 5.5c6.2 0 10 6.5 10 6.5a17.6 17.6 0 0 1-2.5 3.3M3 3l18 18"/>',
    copy: '<rect x="9" y="9" width="11" height="11" rx="2"/><path d="M5 15H4a2 2 0 0 1-2-2V4a2 2 0 0 1 2-2h9a2 2 0 0 1 2 2v1"/>',
    shareLink: '<circle cx="18" cy="5" r="2.5"/><circle cx="6" cy="12" r="2.5"/><circle cx="18" cy="19" r="2.5"/><path d="M8.3 13.3l7.4 4.4M15.7 6.3l-7.4 4.4"/>',
    edit: '<path d="M12 20h9"/><path d="M16.5 3.5a2.1 2.1 0 0 1 3 3L7 19l-4 1 1-4L16.5 3.5z"/>',
    star: '<polygon points="12 2.5 14.9 8.5 21.5 9.4 16.7 14 17.9 20.5 12 17.4 6.1 20.5 7.3 14 2.5 9.4 9.1 8.5 12 2.5"/>',
    starFill: '<polygon points="12 2.5 14.9 8.5 21.5 9.4 16.7 14 17.9 20.5 12 17.4 6.1 20.5 7.3 14 2.5 9.4 9.1 8.5 12 2.5" fill="currentColor"/>',
    chevronDown: '<path d="M6 9l6 6 6-6"/>',
    chevronUp: '<path d="M18 15l-6-6-6 6"/>',
    chevronRight: '<path d="M9 18l6-6-6-6"/>',
    chevronLeft: '<path d="M15 18l-6-6 6-6"/>',
    check: '<path d="M5 12.5l4.5 4.5L19 7"/>',
    send: '<path d="M22 2L11 13"/><polygon points="22 2 15 22 11 13 2 9 22 2"/>',
    bolt: '<polygon points="13 2 4 14 11 14 10 22 20 10 13 10 13 2"/>',
    bell: '<path d="M18 8a6 6 0 0 0-12 0c0 7-3 8.5-3 8.5h18s-3-1.5-3-8.5"/><path d="M13.7 20a2 2 0 0 1-3.4 0"/>',
    server: '<rect x="3" y="4" width="18" height="6" rx="2"/><rect x="3" y="14" width="18" height="6" rx="2"/><circle cx="7" cy="7" r="1" fill="currentColor" stroke="none"/><circle cx="7" cy="17" r="1" fill="currentColor" stroke="none"/>',
    fingerprint: '<path d="M12 11a2 2 0 0 1 2 2c0 2-.5 4-1.5 5.5"/><path d="M8 13a4 4 0 0 1 8 0c0 3-1 5-2 7"/><path d="M5 12a7 7 0 0 1 14 0c0 2.5-.5 4.5-1 6.5"/><path d="M12 4a8 8 0 0 0-7.7 6"/>',
    globe: '<circle cx="12" cy="12" r="9"/><path d="M3.6 9h16.8M3.6 15h16.8M12 3a13 13 0 0 1 0 18M12 3a13 13 0 0 0 0 18"/>',
    info: '<circle cx="12" cy="12" r="9"/><path d="M12 16v-4"/><circle cx="12" cy="8" r="1" fill="currentColor" stroke="none"/>',
    moon: '<path d="M20 14.5A8.5 8.5 0 0 1 9.5 4 8.5 8.5 0 1 0 20 14.5z"/>',
    sun: '<circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M2 12h2M20 12h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/>',
    // In-meeting controls
    mic: '<rect x="9" y="2.5" width="6" height="11" rx="3"/><path d="M5 10.5a7 7 0 0 0 14 0M12 17.5v4M8.5 21.5h7"/>',
    micOff: '<rect x="9" y="2.5" width="6" height="11" rx="3"/><path d="M5 10.5a7 7 0 0 0 11.4 5.4M19 10.5c0 1-.2 1.9-.6 2.7M12 17.5v4M8.5 21.5h7M3 3l18 18"/>',
    cam: '<rect x="2.5" y="6" width="13.5" height="12" rx="2.5"/><path d="M16 10.2l5.5-3.2v10L16 13.8z"/>',
    camOff: '<rect x="2.5" y="6" width="13.5" height="12" rx="2.5"/><path d="M16 10.2l5.5-3.2v10L16 13.8zM2.5 3.5l19 17"/>',
    speaker: '<polygon points="11 5 6 9 2.5 9 2.5 15 6 15 11 19 11 5"/><path d="M15.5 8.5a5 5 0 0 1 0 7M18.5 5.8a9 9 0 0 1 0 12.4"/>',
    flipCam: '<path d="M3 7h4l2-2.5h6L17 7h4v12H3V7z"/><path d="M9.5 12.5a3 3 0 0 1 5-1.5M14.5 14a3 3 0 0 1-5 1.5"/>',
    shareScreen: '<rect x="2.5" y="4" width="19" height="13" rx="2.5"/><path d="M8 21h8M12 17v4M12 13V8M9 10.5L12 7.5l3 3"/>',
    participants: '<circle cx="9" cy="8" r="3"/><path d="M3 19v-1.5a4.5 4.5 0 0 1 4.5-4.5h3a4.5 4.5 0 0 1 4.5 4.5V19"/><circle cx="17" cy="9" r="2.3"/><path d="M17.5 13.5a3.8 3.8 0 0 1 3.5 3.8V19"/>',
    chat: '<path d="M21 12a8 8 0 0 1-8 8H5l-2.5 2V12a8 8 0 1 1 18.5 0z"/><path d="M8 11h8M8 14.5h5"/>',
    whiteboard: '<rect x="3" y="4" width="18" height="13" rx="2"/><path d="M7 17l-1.5 4M17 17l1.5 4M7 12c2-3 4-3 5.5 0s3.5 2 4.5-1"/>',
    annotate: '<path d="M12 19l7-7 3 3-7 7H12v-3z"/><path d="M18 13l-1.5-7.5L2 2l3.5 14.5L13 18l5-5z"/><path d="M2 2l7.5 7.5"/>',
    captions: '<rect x="2.5" y="5" width="19" height="14" rx="2.5"/><path d="M10.5 10.5a2 2 0 1 0 0 3M17 10.5a2 2 0 1 0 0 3"/>',
    hand: '<path d="M18 11V6.5a1.5 1.5 0 0 0-3 0V11M15 10V4.5a1.5 1.5 0 0 0-3 0V11M12 10.5V5.5a1.5 1.5 0 0 0-3 0V13l-2.1-2.1a1.5 1.5 0 0 0-2.1 2.1l3.9 5A5 5 0 0 0 12.6 20H15a4 4 0 0 0 4-4v-5a1.5 1.5 0 0 0-3 0z"/>',
    record: '<circle cx="12" cy="12" r="8"/><circle cx="12" cy="12" r="3.5" fill="currentColor"/>',
    hangup: '<path d="M3 14.5c2.7-2.2 5.7-3.3 9-3.3s6.3 1.1 9 3.3l-2.2 3.2c-.5.7-1.4.9-2.1.5l-2.4-1.3a1.6 1.6 0 0 1-.8-1.4v-1c-1-.2-2-.2-3 0v1c0 .6-.3 1.1-.8 1.4l-2.4 1.3c-.7.4-1.6.2-2.1-.5L3 14.5z"/>',
    phone: '<path d="M22 16.9v3a2 2 0 0 1-2.2 2 19.8 19.8 0 0 1-8.6-3.1 19.5 19.5 0 0 1-6-6 19.8 19.8 0 0 1-3.1-8.7A2 2 0 0 1 4.1 2h3a2 2 0 0 1 2 1.7c.1 1 .4 2 .7 2.8a2 2 0 0 1-.4 2.1L8.1 9.9a16 16 0 0 0 6 6l1.3-1.3a2 2 0 0 1 2.1-.4c.9.3 1.8.6 2.8.7A2 2 0 0 1 22 16.9z"/>',
    grid: '<rect x="3" y="3" width="7.5" height="7.5" rx="1.5"/><rect x="13.5" y="3" width="7.5" height="7.5" rx="1.5"/><rect x="3" y="13.5" width="7.5" height="7.5" rx="1.5"/><rect x="13.5" y="13.5" width="7.5" height="7.5" rx="1.5"/>',
    speakerLayout: '<rect x="3" y="3" width="18" height="12" rx="2"/><rect x="3" y="17.5" width="5" height="3.5" rx="1"/><rect x="9.5" y="17.5" width="5" height="3.5" rx="1"/><rect x="16" y="17.5" width="5" height="3.5" rx="1"/>',
    fullscreen: '<path d="M4 9V4h5M20 9V4h-5M4 15v5h5M20 15v5h-5"/>',
    // 10 whiteboard tools and 9 annotation tools
    pen: '<path d="M16.5 3.5a2.1 2.1 0 0 1 3 3L7 19l-4 1 1-4L16.5 3.5z"/>',
    highlighter: '<path d="M9 11l-6 6v3h9l3-3"/><path d="M22 12l-4.6 4.6a2 2 0 0 1-2.8 0l-5.2-5.2a2 2 0 0 1 0-2.8L14 4"/>',
    line: '<path d="M5 19L19 5"/><circle cx="5" cy="19" r="1.5" fill="currentColor" stroke="none"/><circle cx="19" cy="5" r="1.5" fill="currentColor" stroke="none"/>',
    rect: '<rect x="4" y="5" width="16" height="14" rx="2"/>',
    ellipse: '<ellipse cx="12" cy="12" rx="8.5" ry="6"/>',
    arrow: '<path d="M5 19L19 5M11 5h8v8"/>',
    text: '<path d="M5 6V4h14v2M12 4v16M9 20h6"/>',
    eraser: '<path d="M20 20H9L4.3 15.3a2 2 0 0 1 0-2.8l8.8-8.8a2 2 0 0 1 2.8 0l4.8 4.8a2 2 0 0 1 0 2.8L12 20"/><path d="M7.5 10.5l6 6"/>',
    laser: '<circle cx="16" cy="8" r="2.2" fill="currentColor"/><path d="M4 20l9-9M16 3v1.5M21 8h-1.5M19.5 4.5l-1 1M19.5 11.5l-1-1"/>',
    pan: '<path d="M18 11V6a1.5 1.5 0 0 0-3 0v4M15 9V4a1.5 1.5 0 0 0-3 0v6M12 9V5.5a1.5 1.5 0 0 0-3 0V13l-2-2a1.5 1.5 0 0 0-2.1 2.1L9 19a5 5 0 0 0 4 2h2a4 4 0 0 0 4-4v-6a1.5 1.5 0 0 0-3 0z"/>',
    undo: '<path d="M9 14L4 9l5-5"/><path d="M4 9h10.5a5.5 5.5 0 0 1 0 11H11"/>',
    redo: '<path d="M15 14l5-5-5-5"/><path d="M20 9H9.5a5.5 5.5 0 0 0 0 11H13"/>',
    trash: '<path d="M4 7h16M10 11v6M14 11v6M6 7l1 13a2 2 0 0 0 2 2h6a2 2 0 0 0 2-2l1-13M9 7V4a1 1 0 0 1 1-1h4a1 1 0 0 1 1 1v3"/>',
    image: '<rect x="3" y="4" width="18" height="16" rx="2"/><circle cx="8.5" cy="9.5" r="1.5" fill="currentColor" stroke="none"/><path d="M21 15l-5-5L5 20"/>',
    download: '<path d="M12 4v11M8 11l4 4 4-4M4 19h16"/>',
    pointer: '<path d="M5 3l14 7-6 2.2L10.8 18 5 3z"/>',
    collapse: '<path d="M4 14h6v6M20 10h-6V4M14 10l6-6M10 14l-6 6"/>',
    pause: '<rect x="6" y="5" width="4" height="14" rx="1"/><rect x="14" y="5" width="4" height="14" rx="1"/>',
    play: '<polygon points="7 4 19 12 7 20 7 4" fill="currentColor"/>',
    portrait: '<rect x="7" y="2.5" width="10" height="19" rx="2.5"/><path d="M10.5 18.5h3"/>',
    landscape: '<rect x="2.5" y="7" width="19" height="10" rx="2.5"/><path d="M18.5 10.5v3"/>',
    compare: '<rect x="2.5" y="4" width="5.5" height="16" rx="1.5"/><rect x="9.25" y="4" width="5.5" height="16" rx="1.5"/><rect x="16" y="4" width="5.5" height="16" rx="1.5"/>',
    gallery: '<rect x="3" y="3" width="7.5" height="7.5" rx="1.5"/><rect x="13.5" y="3" width="7.5" height="7.5" rx="1.5"/><rect x="3" y="13.5" width="7.5" height="7.5" rx="1.5"/><rect x="13.5" y="13.5" width="7.5" height="7.5" rx="1.5"/>',
    touch: '<rect x="6" y="2.5" width="12" height="19" rx="2.5"/><circle cx="12" cy="12" r="2.2"/>',
    // System status bar
    signal: '<rect x="2" y="14" width="3" height="6" rx="0.8" fill="currentColor" stroke="none"/><rect x="7" y="11" width="3" height="9" rx="0.8" fill="currentColor" stroke="none"/><rect x="12" y="7" width="3" height="13" rx="0.8" fill="currentColor" stroke="none"/><rect x="17" y="3" width="3" height="17" rx="0.8" fill="currentColor" stroke="none" opacity="0.45"/>',
    wifi: '<path d="M2 8.5a15 15 0 0 1 20 0M5.5 12a10 10 0 0 1 13 0M9 15.5a5 5 0 0 1 6 0"/><circle cx="12" cy="19" r="1.2" fill="currentColor" stroke="none"/>',
    battery: '<rect x="2" y="7" width="17" height="10" rx="2"/><rect x="4" y="9" width="12" height="6" rx="1" fill="currentColor" stroke="none"/><path d="M21 10v4"/>'
  };

  function icon(name, size, extraClass) {
    var sz = size || 18;
    var cls = extraClass ? ' class="svg-ico ' + extraClass + '"' : ' class="svg-ico"';
    if (name === 'cohavora') {
      return '<svg xmlns="http://www.w3.org/2000/svg" width="' + sz + '" height="' + sz + '" viewBox="0 0 256 256"' + cls + ' aria-hidden="true">' + COHAVORA_LOGO + '</svg>';
    }
    var body = PATHS[name] || PATHS.info;
    return '<svg xmlns="http://www.w3.org/2000/svg" width="' + sz + '" height="' + sz + '" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.85" stroke-linecap="round" stroke-linejoin="round"' + cls + ' aria-hidden="true">' + body + '</svg>';
  }

  NS.Icons = {
    icon: icon,
    has: function (name) { return name === 'cohavora' || !!PATHS[name]; }
  };
})(window);

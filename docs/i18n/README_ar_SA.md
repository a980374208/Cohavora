<div align="center">

# Cohavora

**عميل مؤتمرات الفيديو متعدد المنصات ونواة الاتصال في الوقت الفعلي بلغة C++20 الأصلية وWebRTC**

مُصمَّم لخادمي **LiveKit** و**[cohavora-server](https://github.com/a980374208/cohavora-server)** المستضافَين ذاتيًا — بدون تضخم Electron، ومع نواة موحَّدة بلغة C++20 الخالصة، وتسريع عتادي متكامل من الطرف إلى الطرف، وتشفير E2EE آمن بالإغلاق عند الفشل افتراضيًا، ومساعد تعاون مدمج بالذكاء الاصطناعي.

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![الإصدارات](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![الترخيص: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![المنصات](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#المنصات-والإصدارات-المبنية-مسبقا)

[البدء السريع](#البدء-السريع-في-3-خطوات) · [المقارنة](#مقارنة-cohavora-مع-عملاء-الويب-وelectron-والعملاء-التجاريين) · [أبرز المزايا](#أبرز-المزايا) · [المعمارية](#معمارية-النواة-المشتركة) · [المنصات والإصدارات](#المنصات-والإصدارات-المبنية-مسبقا) · [البناء](#البناء-من-المصدر) · [الوثائق والأدوات](#الوثائق-والأدوات-والترخيص) · [المساهمة](#المساهمة)

</div>

---

## العرض التوضيحي ومعاينات المنصات المتعددة

https://github.com/user-attachments/assets/6aff8962-56ee-42f7-82fc-5b1481c3d747

![مساحة عمل Cohavora متعددة المنصات مع سمات زجاجية وAI Copilot ونسخ صوتي مباشر عبر ASR](../assets/preview-workspace.jpg)
*معاينة مساحة العمل متعددة المنصات: السمة الزجاجية الداكنة على Android، والسمة الزجاجية النجمية على سطح مكتب Windows مع AI Copilot والنسخ الفوري للكلام، والشاشة الرئيسية على HarmonyOS NEXT.*

![عرض معرض Cohavora لأكثر من 100 بث مع القياس عن بُعد المباشر عبر Android وWindows وHarmonyOS NEXT](../assets/preview-meeting-telemetry.jpg)
*معاينة الاجتماع المباشر والقياس عن بُعد عبر المنصات المتعددة: Android وWindows (معرض يضم 103 مشاركين + Meeting Telemetry Live) وHarmonyOS NEXT.*

---

## البدء السريع في 3 خطوات

1. **تنزيل الحزم المبنية مسبقًا** من **[الإصدارات](https://github.com/a980374208/Cohavora/releases)** (ملف `.exe` لنظام Windows x64، وملفات `.deb` و`.tar.xz` لنظام Ubuntu 22.04+ / 24.04، وملف `.apk` لنظام Android arm64، وملف `.hap` لنظام HarmonyOS NEXT arm64، حيث يُرفق كل منها بملف `<artifact>-sha256sums.txt`)، أو [البناء من المصدر](#البناء-من-المصدر).
2. **تجهيز LiveKit (مستضاف ذاتيًا أو سحابي)**: يمكنك اختياريًا نشر LiveKit + الواجهة الخلفية للأعمال باستخدام Docker Compose عبر [cohavora-server](https://github.com/a980374208/cohavora-server) ([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)).
3. **الانضمام خلال 30 ثانية**: شغّل Cohavora ← **دخول الضيف** ← **الانضمام إلى اجتماع** ← وسّع **اتصال LiveKit المتقدم** ← الصق رابط `wss://...` ورمز JWT للغرفة ([الدليل](../guides/BUILD.md#joining-your-first-meeting))؛ أو سجّل الدخول إلى `cohavora-server` للوصول إلى حسابات المؤسسة، وجهات اتصال الهيكل التنظيمي، والاجتماعات المجدولة (بكلمة مرور)، ومكالمات الدفع الثنائية 1-على-1، وتشفير الغرفة الإلزامي E2EE.

---

## مقارنة Cohavora مع عملاء الويب وElectron والعملاء التجاريين

| البُعد | **Cohavora** | **عملاء المتصفح / Electron** (مثل Jitsi Web / التطبيقات المغلَّفة) | **خدمات SaaS التجارية** (مثل Zoom / Teams) |
| --- | --- | --- | --- |
| **بيئة التشغيل والذاكرة** | **C++20 + Qt** أصلية (بدون Chromium) · ~87 MiB من الذاكرة الخاصة عند الخمول/الاستقرار على Win11 (~815 MiB و~1.8% CPU في معرض يضم أكثر من 100 بث) | يُضمّن أو يعمل داخل محرك متصفح كامل (يتطلب عادةً استهلاكًا أعلى من RAM وCPU) | عميل احتكاري؛ يختلف استهلاك الموارد حسب المنصة |
| **حجم المثبّت / الملف التنفيذي** | مثبّت Inno Setup لنظام Windows x64 بحجم ~21.5 MiB (`lzma2/ultra64`؛ ملف ثابت واحد `Cohavora.exe` بحجم ~68 MiB) | حزم Electron كبيرة غالبًا عند شحنها كتطبيقات سطح مكتب | متفاوت |
| **الاستضافة الذاتية والخصوصية** | **LiveKit وCohavora Server مستضافان ذاتيًا**، وتشفير E2EE آمن بالإغلاق عند الفشل (`FrameCryptor`)، بدون سحابة مزوّد مفروضة | يعتمد على المنتج (يدعم Jitsi الاستضافة الذاتية) | مستضاف سحابيًا في الغالب ومرتبط بمزوّد واحد |
| **المساعد المدمج والتعاون** | ترجمة نصية متدفقة عبر ASR، وAI Copilot، ولوح أبيض، وتحكم عن بُعد، وتسجيل محلي بصيغة WAV | عادةً عبر إضافات أو بوتات خارجية | غالبًا إضافات مدفوعة أو باقات مؤسسية |
| **النواة المشتركة متعددة المنصات** | نواة C++20 واحدة عبر **Windows / Linux / Android / HarmonyOS** (مع حجز هياكل Apple) | مشاركة عبر واجهة الويب | قواعد شيفرة منفصلة للتطبيقات الأصلية والويب |

> [!NOTE]
> **القيود المعروفة حاليًا**
> - **Windows**: تُوزَّع حاليًا مثبتات مجتمعية غير موقَّعة (`Cohavora-<version>-windows-x64-unsigned-Setup.exe`، مبنية على GitHub Actions العامة؛ تحقَّق من ملف `-sha256sums.txt` الخاص بها قبل التشغيل) بينما لا تزال موافقة توقيع Authenticode من **SignPath Foundation** قيد الانتظار؛ وتفرض التحديثات التلقائية داخل التطبيق التحقق عبر `WinVerifyTrust` وسيتم تفعيلها بمجرد إتاحة التوقيع العام.
> - **Ubuntu 22.04+ / 24.04**: تُبنى حزم `.deb` / `.tar.xz` ذات الواجهة الكاملة عبر CI مع Qt 6.11.0 الثابتة؛ ولا يزال العمل جاريًا على ضبط اختبارات الثبات الطويل على Linux، وحقن الإدخال عن بُعد من جانب الطرف المُتحكَّم فيه (بوضع الإغلاق عند الفشل) وتعيين لوحة مفاتيح المتحكم عبر XCB، ودعم `E2EE Required` على Linux.
> - **macOS وiOS**: يحتويان حاليًا فقط على نواة C++20 خالصة / واجهة ABI مزدوجة من C11 وهياكل مضيف (`samples/ios_kernel_host/`)؛ ولا تتوفر بعد واجهة عميل كاملة أو تكييف للأجهزة.

---

## أبرز المزايا

- **🚀 أداء أصلي (بدون Electron)**: C++20 + **Qt 6.11** ثابتة على Windows وUbuntu 22.04+/24.04 (سمات زجاجية ديناميكية لكامل النافذة عبر QRhi/QSB، وشفافية لوحات من 40% إلى 100%، ومُصيِّرات DX11 / OpenGL مرتبطة ثابتًا، ونوافذ DWM بدون إطار على Windows، وخيار احتياطي لـ Qt 5.15 على Linux)، و**Jetpack Compose** على Android، و**ArkTS / ArkUI** على HarmonyOS NEXT.
- **🧠 نواة C++20 موحَّدة وواجهة C11 ABI مزدوجة (v4 / v1)**: تتولى `cohavora_kernel_rtc` + `cohavora_business_core` إدارة جلسات WebRTC/LiveKit، وجدولة `Session Strand`، وتصنيف إعادة الاتصال/قطع الاتصال، وتشفير E2EE، وحالة اللوح الأبيض/التحكم عن بُعد، وصلاحيات الإشراف، وCopilot/ASR، والتحقق من التحديثات — وتُتاح عبر **واجهتي C11 ABI مزدوجتين** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1) وJNI وHarmonyOS NAPI بدون أي تكرار لآلات الحالة على مستوى المنصات.
- **🎥 وسائط بأولوية العتاد، ونسخ صفري، ومؤثرات صوت وفيديو بالذكاء الاصطناعي**: إصدارات مخصصة لـ [مُرمِّزات WebRTC العتادية](https://github.com/a980374208/webrtc_hardEncoder) (NVENC / Intel QSV / AMD AMF / الترميزات الأصلية على Android وHarmonyOS)، وحوكمة موحدة لنشر الفيديو رباعي الأبعاد وميزانية الترميز العتادي المتزامن، ومسار D3D11 مشترك بدون نسخ على Windows (WGC/MF وD3D11VA لـ H.264/H.265/VP9/AV1 مع بديل SVC)، وتقييد معدل إطارات مشاركة الشاشة الثابتة عبر المنصات (`Active → 3 fps → 1 fps`)، وتقليل الضوضاء بنموذج **GTCRN** المكمَّم INT8، ومؤثرات فيديو على GPU مزوَّدة بقاطع حماية للأعطال (عزل مُحسَّن للشخص، وتجميل/تشكيل MediaPipe V2، ودرع الخصوصية للخلفية الافتراضية بإغلاق آمن عند الفشل، ومعاينة حية منقسمة الشاشة على الجوال).
- **🤖 تعاون أصلي بالذكاء الاصطناعي وسمات مخصصة**: ترجمة نصية عائمة متدفقة عبر ASR وترجمة فورية (OpenAI Realtime وDashScope وVolcengine SAUC وخيار العمل دون اتصال عبر **Sherpa-ONNX** / **Vosk**)، ومساعد AI Copilot متعدد الوسائط مع استدعاء الأدوات داخل الاجتماع واقتراحات متابعة مشتركة، ومحاضر اجتماعات آلية، ولوح أبيض متجهي متعدد الصفحات، وشرح وتعليق مشترك، وتحكم عن بُعد، وتعليقات عائمة (danmaku)/استطلاعات، وتسجيل محلي بصيغة WAV بتردد 48 kHz بلغة C++ الخالصة، وسمات زجاجية ديناميكية موحدة مع [مصمم سمات الويب](../../web/theme_designer/README.md) العامل دون اتصال.
- **🛡️ أمان الإغلاق عند الفشل وتحديثات موثَّقة**: تشفير غرفة E2EE افتراضي آمن بالإغلاق عند الفشل (`FrameCryptor`)، ونقاط نهاية HTTPS فقط افتراضيًا، وتشفير الأرشيف المحلي `COHARCH2` (`AES-256-GCM` + مخزن مفاتيح النظام OS Keystore)، وصلاحيات إشراف موحدة عبر المنصات، وفرض الإضافات الموقَّعة، وتحصين افتراضي للملفات التنفيذية، وبيانات تحديث موقَّعة عبر Ed25519 في النواة المشتركة مع علامات مائية لمنع الرجوع لإصدارات أقدم عبر جميع منصات الإصدار الأربع.
- **🔌 LiveKit مستقل أو حزمة مؤسسية متكاملة**: اتصل مباشرة بأي غرفة LiveKit خلال 30 ثانية عبر وضع الضيف، أو اربطه مع [cohavora-server](https://github.com/a980374208/cohavora-server) للحصول على الحسابات، وجهات اتصال الهيكل التنظيمي، والاجتماعات المجدولة (مع كلمات مرور الاجتماعات)، ومكالمات الإيقاظ بالدفع 1-على-1 (FCM / MiPush)، وتشفير E2EE الإلزامي.

<details>
<summary><strong>تعمّق في المعمارية والوسائط والأمان</strong></summary>

- **عقود النواة وABI**: عروض Direct-Buffer السريعة بدون نسخ باستخدام `#pragma pack(push, 8)`، وأحداث FlatBuffers `CHV4`، وProtobuf `LITE_RUNTIME` + Arena، و`yyjson`، و`PFFFT`، و`mimalloc` اختياريًا، وبوابات العقود الثابتة (`verifyNoKotlinKernelFallbacks` و`verify_client_contracts.py`)، ودالة `ClassifyRoomDisconnect` المشتركة.
- **واجهة سطح المكتب ومسار الوسائط**: مربعات حوار `WindowModal` غير معطِّلة، وإعدادات أحادية النسخة غير مقيدة، وعرض أسماء اللغات بلغاتها الأصلية في محددات اللغة، ومشاركة شاشة تستثني النافذة نفسها مع دعم الشاشات المُدارة على Windows، ومسارات صوت نظام مستقلة، ودلالات وجه مزدوجة من 478 نقطة في MediaPipe V2، وتمويه خالٍ من الهالات، وحزم نماذج `mmap` عند الطلب موقَّعة بـ Ed25519، وفهرس مكاني STR R-Tree للوح الأبيض، وتحكيم أولوية الإدخال المحلي في التحكم عن بُعد وتصفية مفاتيح النظام ذات الامتيازات على Windows، وتنسيق `.cohatheme` / `cohatheme1:`.
- **الخطوط الحمراء للأمان**: مفتاح اختياري لتصحيح أخطاء HTTP عند تسجيل الدخول (معطَّل افتراضيًا؛ ويُزال قسريًا مع متغيرات التجاوز `LIVEKIT_UIA_*` في وضع `Release`)، وسجل اجتماعات مشفر اختياري (معطَّل افتراضيًا)، وتفويض جلسة صريح لأدوات قراءة الحساب في Copilot، وفحص تواقيع الإضافات (Authenticode على Windows / Team ID على macOS / الإغلاق عند الفشل على أنظمة POSIX غير macOS)، وحماية `InternalIntentAuth` على Android وحماية الانضمام التلقائي عبر Want الخارجي على HarmonyOS، ومنع الفتح المباشر للمرفقات الخطرة، وتنقيح الأسرار في السجلات وقت الترجمة وفي JSON، وتحصين الملفات التنفيذية افتراضيًا (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`).
- **التحقق من التحديثات**: تواقيع بيانات `UpdateService` بـ Ed25519 + علامات مائية لمنع الرجوع لإصدارات أقدم، والتحقق عبر `WinVerifyTrust` + تثبيت الناشر `"SignPath Foundation"` على Windows، والتحقق من حزم DEB على Ubuntu 22.04 / 24.04، وAPK على Android، والتحقق الصارم قبل النشر المستمر لحزم HAP على HarmonyOS.

</details>

---

## معمارية النواة المشتركة

تعزل Cohavora جميع منطق الاتصال في الوقت الفعلي ومنطق أعمال الاجتماعات داخل **نواة C++20 خالصة ومستقلة عن واجهة المستخدم** (`cohavora_kernel_rtc` + `cohavora_business_core`)، وتكشف **واجهتي C11 ABI مزدوجتين** مستقرتين (`cohavora_kernel_c` v4 + `cohavora_business_c` v1، بالإضافة إلى `cohavora_media_effect_c`) إلى جانب جسرَي `cohavora_kernel_jni` و`cohavora_ohos_napi`. تتولى تطبيقات المنصات فقط تصيير الواجهة الأصلية والتقاط/عرض وسائط نظام التشغيل دون تكرار البروتوكولات أو آلات حالة الجلسة.

```mermaid
flowchart LR
    A["ردود نداء الشبكة وWebRTC"] --> B["Session Strand (تسلسلي)"]
    B --> C["نواة C++20 (cohavora_kernel_rtc + business_core)"]
    C --> D["C++ مباشر / لقطات غير قابلة للتغيير"]
    D --> E["عملاء Qt لـ Windows / Ubuntu"]
    C --> F["Dual C11 ABI (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / هياكل المضيف"]
```

- **بناء SDK للنواة الخالصة المستقلة**: مرّر `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` (عبر الإعدادات المسبقة `kernel-*` لوضعي Dev وRelease) لبناء نواة C++20 الخالصة ومكتبات C11 ABI المزدوجة بدون Qt؛ ويعطّل هذا الوضع أمثلة CLI حتى لو طُلبت.
- **أمثلة CLI**: قم بالتهيئة باستخدام `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON`، ثم ابنِ `simple_room` / `simple_rpc` (و`cohavora_media_broadcaster` على Windows). يفعّل الإعداد المسبق للتهيئة `windows-x64` الأمثلة افتراضيًا بينما يستهدف الإعداد المسبق للبناء الخاص به `cohavora_app` فقط.
- **نقاط الدخول الرئيسية**: [C11 Kernel ABI v4](../../src/kernel_c/cohavora_kernel_c.h) · [C11 Business ABI v1](../../src/business_c/cohavora_business_c.h) · [واجهة C لمؤثرات الوسائط](../../src/kernel_c/cohavora_media_effect_c.h) · [منسق الاجتماع](../../src/core/meeting_coordinator.cpp) · [جسر JNI](../../src/kernel_jni/) · [جسر HarmonyOS NAPI](../../src/kernel_ohos_napi/) · [الإعدادات المسبقة لبناء النواة](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## المنصات والإصدارات المبنية مسبقًا

| المنصة | الحالة | ربط النواة وحزمة الواجهة | قدرات الوسائط والنظام الأصلية | دليل البناء |
| --- | --- | --- | --- | --- |
| **Windows x64** | **مكيَّف (سطح مكتب كامل)** | C++20 مباشر + Qt 6.11.0 ثابتة (سمات زجاجية QRhi/QSB، ونافذة DWM بدون إطار، وMVD) | مصيِّرات DX11 / OpenGL مدمجة، وفك ترميز D3D11VA بدون نسخ (H.264/H.265/VP9/AV1)، وNVENC/QSV/AMF، ومشاركة شاشة WGC/D3D11 بدون نسخ (مع تقييد الإطارات الثابتة)، وصوت النظام، والتحكم عن بُعد، ومؤثرات ONNX Runtime وGTCRN | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **مكيَّف (سطح مكتب كامل)** | C++20 مباشر + Qt 6.11.0 ثابتة (النسخة المبنية مسبقًا الافتراضية، Wayland + XCB؛ خيار Qt 5.15.18 القديم) (`ubuntu-x64` / `ubuntu-meeting`) | كاميرا V4L2، وWayland PipeWire ScreenCast + التقاط X11 أصلي احتياطي (`XShm`/`XComposite`/`XRandR`، تقييد الإطارات الثابتة)، ومراقبة صوت النظام عبر PulseAudio، ومخزن بيانات اعتماد Secret Service، ودعم اختياري لـ VAAPI/NVENC/QSV | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **مكيَّف (جوال كامل)** | `libcohavora_kernel_jni.so` (JNI ← واجهة C11 ABI المزدوجة v4/v1) + Jetpack Compose (API 24–35، محاذاة صفحة 16 KB) + وحدات اختيارية `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` | صوت منخفض الكمون عبر AAudio، وH.264 أصلي ومشاركة شاشة Surface بدون نسخ، ووضع صورة داخل صورة (PiP)، ومشاركة صوت النظام، وإيقاظ عبر FCM/MiPush، وسمة زجاجية لكامل النافذة، ومؤثرات حية MediaPipe V2 وانقسام الشاشة، ولوح أبيض وAI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **مكيَّف (متعدد الوحدات)** | `libcohavora_ohos_napi.so` (NAPI ← واجهة C11 ABI المزدوجة v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`، إعداد إصدار STL ثابت) | مسار `OHAudio` و`AVCodec` و`OH_NativeBuffer` / `native_vsync` بدون نسخ (`arm64-v8a` / `x86_64`)، ووضع PiP (`typeNode XComponent`)، ومؤثرات حية MindSpore Lite وانقسام الشاشة، وسمة زجاجية لكامل النافذة، وشرح/لوح أبيض، ومُحدِّث HAP محدود النطاق | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **هيكل أولي فقط (غير مكيَّف بعد)** | إعدادات النواة الخالصة (Dev وRelease) + واجهة C11 ABI المزدوجة (`CohavoraKernelC` / `CohavoraBusinessC`) وهيكل مضيف ObjC++ (`samples/ios_kernel_host/`) | ملفات Swift modulemaps، وأطراف عقود VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent`، وخطافات Metal وCoreML+Vision — **لا تتوفر بعد واجهة عميل كاملة أو تكييف للأجهزة** | [ملاحظات الهيكل](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### حزم الإصدار المبنية مسبقًا ومجاميع التحقق

| المنصة | أصول الإصدار | التحقق والملاحظات | سير العمل |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe` (تمرير مزدوج عبر SignPath) أو `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | ملف `*-sha256sums.txt` لكل حزمة؛ تتوفر نسخة ZIP محمولة محليًا عبر `cpack` | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` وحزمة `.tar.xz` مجردة من الرموز | مبنية على خط أساس `ubuntu:22.04` (`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`)، ورموز تصحيح `.ddeb` منفصلة، وأرشيف VAAPI اختياري بترخيص LGPL + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` موقَّع | ملف `*-sha256sums.txt`؛ تُحفظ حزمة `.aab` لـ Google Play ضمن مخرجات سير عمل Actions | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | `Cohavora-<version>-ohos-arm64-release.hap` (`com.cohavora.app`) موقَّع | ملف `*-sha256sums.txt`؛ تُحفظ حزمة `.app` الموقَّعة لـ AppGallery ضمن مخرجات سير عمل Actions | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## البناء من المصدر

- **دليل البناء الكامل**: [docs/guides/BUILD.md](../guides/BUILD.md) — يتطلب **CMake >= 3.28**؛ ويستخدم [CMakePresets.json](../../CMakePresets.json) (بما في ذلك إعدادات PGO لـ Windows MSVC ‏`windows-x64-pgo-gen` / `windows-x64-pgo-use` وإعدادات النواة `kernel-*` لوضعي Dev وRelease عبر المنصات) أو السكربتات المساعدة ([build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh)) التي تجلب أرشيفات WebRTC / Qt 6.11.0 الثابتة / `h265-runtime` الاختيارية المتحقَّق منها بـ SHA-256 من **[إصدارات cohavora-archive](https://github.com/a980374208/cohavora-archive/releases)**.
- **اختصارات المنصات**: [النواة المشتركة](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **الإعداد على Windows بمساعدة الذكاء الاصطناعي**: انسخ [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) إلى وكيل برمجة يملك وصولًا للطرفية لفحص VS / CMake / vcpkg وإتمام خطوات البناء تلقائيًا.

---

## الوثائق والأدوات والترخيص

- **[التحزيم وبيانات التحديث الموقَّعة](../guides/PACKAGING.md)** — ضوابط مسودة الإصدار (Draft-Release) على GitHub Actions للمنصات الأربع، وأوضاع التوقيع الثنائي التمرير عبر SignPath والمجتمعي غير الموقَّع، وتحزيم DEB / `.tar.xz` / APK / AAB / HAP، وبيانات التحديث الموقَّعة بـ Ed25519.
- **[سياسة توقيع الشيفرة](../CODE_SIGNING_POLICY.md)** — توقيع شيفرة مجاني مقدَّم من [SignPath.io](https://signpath.io/)، وشهادة صادرة عن [SignPath Foundation](https://signpath.org/).
- **[مصمم سمات الويب](../../web/theme_designer/README.md)** — استوديو سمات ديناميكية مستقل يعمل دون اتصال عبر WebGL 1/2 وأداة تحزيم `.cohatheme` / `cohatheme1:` (مع تحقق اختياري عبر Emscripten WASM).
- **[لوحة مؤشرات الأداء](../../web/perf_score_dashboard/README.md)** — لوحة مؤشرات أداء مستقلة خالية من الاعتماديات عبر الاسترجاع المحلي بمعيار PassMark ثنائي المرساة لعملاء Cohavora لسطح المكتب (تتحكم في مجسات الأداء الصندوق الأبيض المعطَّلة افتراضيًا، وإسناد CPU لـ 8 أدوار، وإعادة التشغيل دون اتصال، ومقارنة A/B).
- **[الاعتماديات مفتوحة المصدر وإشعارات الأطراف الثالثة](../THIRD_PARTY_NOTICES.md)** — القائمة الكاملة لمكونات الأطراف الثالثة وملاحظات الامتثال لتوزيع الملفات الثنائية.
- **[الترخيص](../../LICENSE)** — الشيفرة المصدرية الخاصة بـ Cohavora مرخَّصة بموجب **ترخيص Apache 2.0**.

---

## المساهمة

هل عثرت على مشكلة بسيطة أو خطأ في التوافق بين المنصات أو تحسين مفيد؟ لا تتردد في [فتح طلب سحب](https://github.com/a980374208/Cohavora/pulls) أو [إبلاغ عن مشكلة](https://github.com/a980374208/Cohavora/issues)!

- **الإصلاحات الصغيرة وتحسينات تجربة المستخدم**: انسخ المستودع وافتح طلب سحب مباشرةً (احرص على تغيير مركَّز واحد لكل طلب سحب)؛ كما نرحب بطلبات السحب المختبرة والمُعدّة بمساعدة الذكاء الاصطناعي على حد سواء.
- **الميزات الكبيرة أو تغييرات المنصات المتعددة / ABI**: يُرجى فتح مشكلة (Issue) أولًا للتنسيق حول التوجه وتجنب إعادة العمل (خصوصًا عند المساس بواجهتي C11 ABI المزدوجتين أو عقود النواة المشتركة).
- **قبل الدمج**: تأكد من اجتياز البناء والاختبارات ذات الصلة لمنصتك المستهدفة (مثل `ctest --preset windows-x64`، و`ctest --preset ubuntu-x64`، و`verifyNoKotlinKernelFallbacks` على Android، و`python build/checks/verify_client_contracts.py` لفحوصات العقود عبر المنصات لـ ABI / i18n / مزامنة الإصدارات / OHOS / Android)؛ لا يلزم رفع رقم الإصدار يدويًا، وتُحفظ نسبة العمل للمؤلف الأصلي عند الدمج.
- **الإرشادات التفصيلية وحدود المشروع** (النواة كمرجع وحيد للحقيقة، والخطوط الحمراء لـ E2EE/الأمان، وقواعد واجهة MVD وABI) موثَّقة في [CONTRIBUTING.md](../CONTRIBUTING.md).

---

## سجل النجوم

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>

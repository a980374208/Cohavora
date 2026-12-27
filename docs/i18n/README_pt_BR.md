<div align="center">

# Cohavora

**Cliente Nativo Multiplataforma de Videoconferência em C++20 & WebRTC e Núcleo de Comunicação em Tempo Real**

Desenvolvido para **LiveKit** auto-hospedado e **[cohavora-server](https://github.com/a980374208/cohavora-server)** — zero peso do Electron, núcleo unificado em C++20 puro, aceleração de hardware de ponta a ponta, E2EE fail-closed por padrão e assistente de colaboração com IA integrado.

[English](../../README.md) · [简体中文](../README_zh_CN.md) · [繁體中文](README_zh_TW.md) · [日本語](README_ja_JP.md) · [Deutsch](README_de_DE.md) · [Español](README_es_ES.md) · [Français](README_fr_FR.md) · [Italiano](README_it_IT.md) · [한국어](README_ko_KR.md)<br/>
[Português (Brasil)](README_pt_BR.md) · [Русский](README_ru_RU.md) · [Türkçe](README_tr_TR.md) · [Polski](README_pl_PL.md) · [Čeština](README_cs_CZ.md) · [العربية](README_ar_SA.md) · [Tiếng Việt](README_vi_VN.md) · [Bahasa Indonesia](README_id_ID.md)

[![Releases](https://img.shields.io/github/v/release/a980374208/Cohavora?include_prereleases&label=Release&color=0969da)](https://github.com/a980374208/Cohavora/releases)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](../../LICENSE)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)](CMakeLists.txt)
[![LiveKit](https://img.shields.io/badge/Media-LiveKit%20%2F%20WebRTC-6C5CE7)](https://livekit.io)
[![Platforms](https://img.shields.io/badge/Platforms-Win%20%7C%20Linux%20%7C%20Android%20%7C%20HarmonyOS-2ea44f)](#plataformas-e-versões-pré-compiladas)

[Início Rápido](#início-rápido-em-3-etapas) · [Comparação](#cohavora-vs-clientes-web--electron--comerciais) · [Destaques](#principais-destaques) · [Arquitetura](#arquitetura-de-núcleo-compartilhado) · [Plataformas e Versões](#plataformas-e-versões-pré-compiladas) · [Compilação](#compilação-a-partir-do-código-fonte) · [Documentação e Ferramentas](#documentação-ferramentas-e-licença) · [Contribuir](#como-contribuir)

</div>

---

## Demonstração e Prévias Multiplataforma

https://github.com/user-attachments/assets/6aff8962-56ee-42f7-82fc-5b1481c3d747

![Espaço de trabalho multiplataforma do Cohavora com temas em vidro, AI Copilot e legendas ASR ao vivo](../assets/preview-workspace.jpg)
*Prévia do espaço de trabalho multiplataforma: tema de vidro escuro no Android, tema de vidro luz estelar no desktop Windows com AI Copilot e transcrição de voz ao vivo, e tela inicial do HarmonyOS NEXT.*

![Visualização em galeria de mais de 100 streams do Cohavora com telemetria ao vivo no Android, Windows e HarmonyOS NEXT](../assets/preview-meeting-telemetry.jpg)
*Prévia ao vivo de reunião multiplataforma e telemetria: Android, Windows (galeria com 103 participantes + Meeting Telemetry Live) e HarmonyOS NEXT.*

---

## Início Rápido em 3 Etapas

1. **Baixe os pacotes pré-compilados** em **[Releases](https://github.com/a980374208/Cohavora/releases)** (Windows x64 `.exe`, Ubuntu 22.04+ / 24.04 `.deb` e `.tar.xz`, Android arm64 `.apk`, HarmonyOS NEXT arm64 `.hap`, cada um acompanhado de `<artifact>-sha256sums.txt`), ou [compile a partir do código-fonte](#compilação-a-partir-do-código-fonte).
2. **Prepare o LiveKit (auto-hospedado ou na nuvem)**: opcionalmente, implante o LiveKit + o backend de negócios com Docker Compose via [cohavora-server](https://github.com/a980374208/cohavora-server) ([`deployments/docker-compose.yml`](https://github.com/a980374208/cohavora-server/blob/main/deployments/docker-compose.yml)).
3. **Entre em 30 segundos**: Abra o Cohavora → **Acesso como Convidado** → **Entrar na Reunião** → expanda **Conexão LiveKit Avançada** → cole sua URL `wss://...` e o JWT da sala ([guia](../guides/BUILD.md#joining-your-first-meeting)); ou faça login no `cohavora-server` para contas corporativas, contatos da árvore organizacional, reuniões agendadas (com senha), chamadas push 1-para-1 e E2EE obrigatório por sala.

---

## Cohavora vs. Clientes Web / Electron / Comerciais

| Dimensão | **Cohavora** | **Clientes Web / Electron** (ex.: Jitsi Web / apps empacotados) | **SaaS Comercial** (ex.: Zoom / Teams) |
| --- | --- | --- | --- |
| **Runtime e Memória** | **C++20 + Qt** nativo (sem Chromium) · ~87 MiB de memória privada ociosa/estabilizada no Win11 (~815 MiB e ~1.8% de CPU em galeria com 100+ streams) | Empacota ou roda dentro de um motor de navegador completo (normalmente maior sobrecarga de RAM e CPU) | Cliente proprietário; o uso de recursos varia conforme a plataforma |
| **Tamanho do Instalador / Binário** | Instalador Inno Setup para Windows x64 de ~21.5 MiB (`lzma2/ultra64`; `Cohavora.exe` estático de arquivo único com ~68 MiB) | Frequentemente pacotes Electron grandes quando distribuídos como apps desktop | Varia |
| **Auto-hospedagem e Privacidade** | **LiveKit e Cohavora Server auto-hospedados**, E2EE fail-closed (`FrameCryptor`), sem nuvem de fornecedor obrigatória | Depende do produto (o Jitsi suporta auto-hospedagem) | Majoritariamente hospedado em nuvem, preso ao fornecedor |
| **Assistente Integrado e Colaboração** | Legendas ASR em streaming, AI Copilot, quadro branco, controle remoto, gravação local em WAV | Geralmente requer plugins ou bots externos | Frequentemente complementos pagos / planos corporativos |
| **Núcleo Compartilhado Multiplataforma** | Núcleo único em C++20 para **Windows / Linux / Android / HarmonyOS** (esqueletos Apple reservados) | Compartilhado via Web UI | Bases de código nativas/web separadas |

> [!NOTE]
> **Limitações conhecidas atuais**
> - **Windows**: Atualmente distribui instaladores comunitários não assinados (`Cohavora-<version>-windows-x64-unsigned-Setup.exe`, compilados no GitHub Actions público; verifique o `-sha256sums.txt` correspondente antes de executar) enquanto a aprovação Authenticode da **SignPath Foundation** está pendente; atualizações automáticas no app impõem `WinVerifyTrust` e serão ativadas assim que a assinatura pública for habilitada.
> - **Ubuntu 22.04+ / 24.04**: Pacotes `.deb` / `.tar.xz` com interface completa são compilados via CI com Qt 6.11.0 estático; ajustes de estabilidade prolongada no Linux, injeção de entrada remota no lado controlado (fail-closed), mapeamento de teclado do controlador XCB e `E2EE Required` no Linux seguem em desenvolvimento.
> - **macOS e iOS**: Atualmente contêm apenas o núcleo em C++20 puro / ABI C11 dupla e esqueletos de host (`samples/ios_kernel_host/`); ainda não há interface completa de cliente nem adaptação para dispositivos.

---

## Principais Destaques

- **🚀 Desempenho Nativo (Zero Electron)**: C++20 + **Qt 6.11** estático no Windows e Ubuntu 22.04+/24.04 (temas de vidro dinâmico em janela inteira QRhi/QSB, opacidade de painel de 40%–100%, renderizadores DX11 / OpenGL vinculados estaticamente, janelas sem borda DWM no Windows, fallback opcional para Qt 5.15 no Linux), **Jetpack Compose** no Android e **ArkTS / ArkUI** no HarmonyOS NEXT.
- **🧠 Núcleo Único em C++20 e ABI C11 Dupla (v4 / v1)**: `cohavora_kernel_rtc` + `cohavora_business_core` gerenciam sessões WebRTC/LiveKit, despacho em `Session Strand`, classificação de reconexão/desconexão, E2EE, estado de quadro branco/controle remoto, autoridade de moderação, Copilot/ASR e verificação de atualizações — expostos via **ABIs C11 Duplas** (`cohavora_kernel_c` v4 + `cohavora_business_c` v1), JNI e HarmonyOS NAPI sem máquinas de estado duplicadas por plataforma.
- **🎥 Mídia com Prioridade em Hardware, Zero-Copy e Efeitos A/V com IA**: [Compilações personalizadas de codificador de hardware WebRTC](https://github.com/a980374208/webrtc_hardEncoder) (NVENC / Intel QSV / AMD AMF / codecs nativos de Android e HarmonyOS), publicação de vídeo 4D unificada e governança de orçamento de codificação simultânea em hardware, pipeline zero-copy D3D11 compartilhado no Windows (WGC/MF, D3D11VA H.264/H.265/VP9/AV1 com fallback SVC), limitação de taxa multiplataforma para quadros estáticos no compartilhamento de tela (`Active → 3 fps → 1 fps`), redução de ruído **GTCRN** quantizada em INT8 e efeitos de vídeo em GPU com disjuntor de falhas (segmentação de retrato aprimorada, embelezamento/remodelação MediaPipe V2, Escudo de Privacidade de Fundo Virtual fail-closed e prévia ao vivo em tela dividida no celular).
- **🤖 Colaboração Nativa com IA e Temas Personalizados**: Legendas flutuantes ASR em streaming e tradução ao vivo (OpenAI Realtime, DashScope, Volcengine SAUC, além de **Sherpa-ONNX** / **Vosk** offline opcionais), AI Copilot multimodal com chamada de ferramentas durante a reunião e sugestões compartilhadas de acompanhamento, atas automatizadas de reunião, quadro branco vetorial multipágina, anotação compartilhada, controle remoto, danmaku/enquetes, gravação local em WAV de 48 kHz em C++ puro e temas de vidro dinâmico unificados com um [Web Theme Designer](../../web/theme_designer/README.md) offline.
- **🛡️ Segurança Fail-Closed e Atualizações Verificadas**: E2EE por sala fail-closed por padrão (`FrameCryptor`), endpoints somente HTTPS por padrão, criptografia de arquivo local `COHARCH2` (`AES-256-GCM` + Keystore do SO), autoridade de moderação multiplataforma unificada, imposição de plugins assinados, proteção binária padrão e manifestos de atualização assinados com Ed25519 no núcleo compartilhado com marcas d'água anti-rollback nas 4 plataformas de lançamento.
- **🔌 LiveKit Independente ou Suíte Corporativa Completa**: Conecte-se diretamente a qualquer sala LiveKit em 30 segundos via modo convidado, ou integre com o [cohavora-server](https://github.com/a980374208/cohavora-server) para contas, contatos em árvore organizacional, reuniões agendadas (com senha de reunião), chamadas 1-para-1 com despertar por push (FCM / MiPush) e E2EE imposto.

<details>
<summary><strong>Aprofundamento em Arquitetura, Mídia e Segurança</strong></summary>

- **Contratos de Núcleo e ABI**: Visões quentes Direct-Buffer zero-copy com `#pragma pack(push, 8)`, eventos FlatBuffers `CHV4`, Protobuf `LITE_RUNTIME` + Arena, `yyjson`, `PFFFT`, `mimalloc` opcional, portões estáticos de contrato (`verifyNoKotlinKernelFallbacks`, `verify_client_contracts.py`) e `ClassifyRoomDisconnect` compartilhado.
- **UI Desktop e Pipeline de Mídia**: Diálogos `WindowModal` não bloqueantes, configurações não modais de instância única, endônimos nativos nos seletores de idioma, compartilhamento de tela com autoexclusão para monitores rotacionados no Windows, trilhas independentes de áudio do sistema, semântica facial dupla de 478 pontos no MediaPipe V2, desfoque sem halo, pacotes de modelo `mmap` sob demanda assinados com Ed25519, índice espacial R-Tree STR no quadro branco, arbitragem de prioridade de entrada local no controle remoto e filtragem de teclas privilegiadas do sistema no Windows, além do formato `.cohatheme` / `cohatheme1:`.
- **Linhas Vermelhas de Segurança**: Alternância opcional (opt-in) de depuração HTTP no login (desativada por padrão; removida à força junto com substituições `LIVEKIT_UIA_*` em `Release`), histórico de reuniões criptografado opt-in (desativado por padrão), autorização explícita de sessão para ferramentas de leitura de conta do Copilot, verificação de assinatura de plugins (Windows Authenticode / macOS Team ID / fail-closed em POSIX fora do macOS), proteções `InternalIntentAuth` no Android e de entrada automática por Want externo no HarmonyOS, bloqueio de abertura direta de anexos perigosos, redação de segredos em logs em tempo de compilação e JSON, e proteção binária padrão (`CFG` / `CET` / `ASLR` / `NX` / `RELRO` / `FORTIFY_SOURCE`).
- **Verificação de Atualizações**: Assinaturas de manifesto Ed25519 no `UpdateService` + marcas d'água anti-rollback, `WinVerifyTrust` no Windows + fixação de publicador `"SignPath Foundation"`, DEB para Ubuntu 22.04 / 24.04, APK Android e verificação estrita pré-CD de HAP no HarmonyOS.

</details>

---

## Arquitetura de Núcleo Compartilhado

O Cohavora isola toda a comunicação em tempo real e a lógica de negócios de reunião em um **núcleo em C++20 puro agnóstico à UI** (`cohavora_kernel_rtc` + `cohavora_business_core`), expondo **ABIs C11 duplas** estáveis (`cohavora_kernel_c` v4 + `cohavora_business_c` v1, além de `cohavora_media_effect_c`) juntamente com as pontes `cohavora_kernel_jni` e `cohavora_ohos_napi`. Os clientes de plataforma cuidam apenas da renderização nativa da UI e da captura/apresentação de mídia do SO, sem duplicar máquinas de estado de protocolo ou sessão.

```mermaid
flowchart LR
    A["Callbacks de Rede e WebRTC"] --> B["Session Strand (Serializado)"]
    B --> C["Núcleo C++20 (cohavora_kernel_rtc + business_core)"]
    C --> D["C++ Direto / Snapshots Imutáveis"]
    D --> E["Clientes Qt Windows / Ubuntu"]
    C --> F["ABI C11 Dupla (v4 / v1) / JNI / NAPI"]
    F --> G["Android / HarmonyOS / Esqueletos de Host"]
```

- **Compilação independente do SDK de núcleo puro**: Passe `-DCOHAVORA_BUILD_KERNEL_ONLY=ON` (via presets Dev & Release `kernel-*`) para compilar o núcleo em C++20 puro e as bibliotecas da ABI C11 dupla sem Qt; esse modo desativa os exemplos CLI mesmo se solicitados.
- **Exemplos CLI**: Configure com `-DCOHAVORA_BUILD_KERNEL_ONLY=OFF -DCOHAVORA_BUILD_SAMPLES=ON` e depois compile `simple_room` / `simple_rpc` (e `cohavora_media_broadcaster` no Windows). O preset de configuração `windows-x64` habilita exemplos por padrão, enquanto seu preset de compilação tem como alvo apenas `cohavora_app`.
- **Pontos de entrada principais**: [ABI C11 do Núcleo v4](../../src/kernel_c/cohavora_kernel_c.h) · [ABI C11 de Negócios v1](../../src/business_c/cohavora_business_c.h) · [ABI C de Efeitos de Mídia](../../src/kernel_c/cohavora_media_effect_c.h) · [Coordenador de Reunião](../../src/core/meeting_coordinator.cpp) · [Ponte JNI](../../src/kernel_jni/) · [Ponte NAPI do HarmonyOS](../../src/kernel_ohos_napi/) · [Presets de Compilação do Núcleo](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios)

---

## Plataformas e Versões Pré-compiladas

| Plataforma | Status | Vinculação ao Núcleo e Stack de UI | Mídia e Recursos Nativos | Guia de Compilação |
| --- | --- | --- | --- | --- |
| **Windows x64** | **Adaptado (Desktop Completo)** | C++20 direto + Qt 6.11.0 estático (temas de vidro QRhi/QSB, sem bordas DWM, MVD) | Renderizadores integrados DX11 / OpenGL, decodificação zero-copy D3D11VA (H.264/H.265/VP9/AV1), NVENC/QSV/AMF, compartilhamento de tela zero-copy WGC/D3D11 (limitação de quadros estáticos), áudio do sistema, controle remoto, efeitos ONNX Runtime e GTCRN | [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) |
| **Ubuntu 22.04+ / 24.04 x64** | **Adaptado (Desktop Completo)** | C++20 direto + Qt 6.11.0 estático (padrão pré-compilado, Wayland + XCB; Qt 5.15.18 legado opcional) (`ubuntu-x64` / `ubuntu-meeting`) | Câmera V4L2, captura de tela Wayland PipeWire + fallback nativo X11 (`XShm`/`XComposite`/`XRandR`, limitação de quadros estáticos), monitor de áudio do sistema PulseAudio, armazenamento de credenciais Secret Service, VAAPI/NVENC/QSV opcionais | [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) |
| **Android (`arm64-v8a`)** | **Adaptado (Mobile Completo)** | `libcohavora_kernel_jni.so` (JNI → ABI C11 Dupla v4/v1) + Jetpack Compose (API 24–35, alinhado a páginas de 16 KB) + `:plugin-ai-litert` / `:plugin-ai-qnn` / `:plugin-asr` opcionais | Áudio de baixa latência AAudio, H.264 nativo e compartilhamento de tela zero-copy via Surface, PiP, compartilhamento de áudio do sistema, despertar por FCM/MiPush, tema de vidro em janela inteira, MediaPipe V2 e efeitos ao vivo em tela dividida, quadro branco e AI Copilot | [Android](../guides/BUILD.md#android-client--jni-kernel-build) |
| **HarmonyOS NEXT** | **Adaptado (Multimódulo)** | `libcohavora_ohos_napi.so` (NAPI → ABI C11 Dupla v4/v1) + ArkTS / ArkUI (`API 20 / 6.0.0(20)`, preset de release com STL estática) | Pipeline zero-copy `OHAudio`, `AVCodec`, `OH_NativeBuffer` / `native_vsync` (`arm64-v8a` / `x86_64`), PiP (`typeNode XComponent`), MindSpore Lite e efeitos ao vivo em tela dividida, tema de vidro em janela inteira, anotação/quadro branco, atualizador de HAP limitado | [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build) |
| **macOS / iOS (`arm64`)** | **Somente Esqueleto (Ainda Não Adaptado)** | Presets de núcleo puro (Dev & Release) + ABI C11 Dupla (`CohavoraKernelC` / `CohavoraBusinessC`) e esqueleto de host ObjC++ (`samples/ios_kernel_host/`) | Modulemaps Swift, stubs de contrato VideoToolbox / `CVPixelBuffer` + `MTLSharedEvent`, hooks Metal e CoreML+Vision — **ainda sem UI completa de cliente nem adaptação para dispositivos** | [Notas do Esqueleto](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) |

### Artefatos Pré-compilados de Lançamento e Checksums

| Plataforma | Artefatos de Lançamento | Verificação e Notas | Workflow |
| --- | --- | --- | --- |
| **Windows x64** | `Cohavora-<version>-windows-x64-Setup.exe` (duas passagens SignPath) ou `Cohavora-<version>-windows-x64-unsigned-Setup.exe` | `*-sha256sums.txt` por artefato; ZIP portátil disponível localmente via `cpack` | [`windows-release-signpath.yml`](../../.github/workflows/windows-release-signpath.yml) |
| **Ubuntu 22.04+ / 24.04 amd64** | `Cohavora-<version>-Ubuntu22.04-amd64.deb` e `.tar.xz` stripped | Compilado na linha de base `ubuntu:22.04` (`GLIBC <= 2.35` / `GLIBCXX <= 3.4.30`), símbolos de depuração `.ddeb` separados, arquivo opcional LGPL VAAPI + `*-sha256sums.txt` | [`linux-release.yml`](../../.github/workflows/linux-release.yml) |
| **Android `arm64-v8a`** | `Cohavora-<version>-android-arm64-release.apk` / `directRelease.apk` assinados | `*-sha256sums.txt`; `.aab` do Google Play preservado nos artefatos do workflow Actions | [`android-release.yml`](../../.github/workflows/android-release.yml) |
| **HarmonyOS NEXT `arm64-v8a`** | `Cohavora-<version>-ohos-arm64-release.hap` assinado (`com.cohavora.app`) | `*-sha256sums.txt`; `.app` assinado da AppGallery preservado nos artefatos do workflow Actions | [`harmony-release.yml`](../../.github/workflows/harmony-release.yml) |

---

## Compilação a partir do Código-Fonte

- **Guia Completo de Compilação**: [docs/guides/BUILD.md](../guides/BUILD.md) — requer **CMake >= 3.28**; utiliza [CMakePresets.json](../../CMakePresets.json) (incluindo PGO MSVC no Windows `windows-x64-pgo-gen` / `windows-x64-pgo-use` e presets multiplataforma Dev & Release `kernel-*`) ou scripts auxiliares ([build/configure.bat](../../build/configure.bat) / [build/configure.sh](../../build/configure.sh)) que baixam arquivos WebRTC / Qt 6.11.0 estático / `h265-runtime` opcional verificados por SHA-256 em **[Releases de cohavora-archive](https://github.com/a980374208/cohavora-archive/releases)**.
- **Atalhos por Plataforma**: [Núcleo Compartilhado](../guides/BUILD.md#cross-platform-pure-c-kernel--apple-macos--ios) · [Windows](../guides/BUILD.md#windows-desktop-builds-vs-2026--clion--ninja) · [Linux (Ubuntu)](../guides/BUILD.md#ubuntu-2404-x64-source-builds) · [Android](../guides/BUILD.md#android-client--jni-kernel-build) · [HarmonyOS NEXT](../guides/BUILD.md#harmonyos-next-client--napi-kernel-build)
- **Configuração no Windows Assistida por IA**: Copie [build/prompts/windows-build-assistant.txt](../../build/prompts/windows-build-assistant.txt) para um agente de codificação com acesso ao terminal para inspecionar VS / CMake / vcpkg e conduzir a compilação automaticamente.

---

## Documentação, Ferramentas e Licença

- **[Empacotamento e Manifestos de Atualização Assinados](../guides/PACKAGING.md)** — Diretrizes de Draft-Release no GitHub Actions para 4 plataformas, modos SignPath de duas passagens e comunitário não assinado, empacotamento DEB / `.tar.xz` / APK / AAB / HAP e manifestos de atualização assinados com Ed25519.
- **[Política de Assinatura de Código](../CODE_SIGNING_POLICY.md)** — Assinatura de código gratuita fornecida por [SignPath.io](https://signpath.io/), certificado pela [SignPath Foundation](https://signpath.org/).
- **[Web Theme Designer](../../web/theme_designer/README.md)** — Estúdio offline independente de temas dinâmicos WebGL 1/2 e empacotador `.cohatheme` / `cohatheme1:` (validação opcional com Emscripten WASM).
- **[Perf Score Dashboard](../../web/perf_score_dashboard/README.md)** — Painel de desempenho independente de loopback sem dependências com âncora dupla PassMark para clientes desktop Cohavora (controla sondas de desempenho whitebox desativadas por padrão, atribuição de CPU em 8 papéis, replay offline e comparação A/B).
- **[Dependências de Código Aberto e Avisos de Terceiros](../THIRD_PARTY_NOTICES.md)** — Lista completa de componentes de terceiros e notas de conformidade para distribuição binária.
- **[Licença](../../LICENSE)** — O código-fonte próprio do Cohavora é licenciado sob a **Licença Apache 2.0**.

---

## Como Contribuir

Encontrou uma aresta áspera, erro de compatibilidade de plataforma ou melhoria útil? Sinta-se à vontade para [abrir um PR](https://github.com/a980374208/Cohavora/pulls) ou [registrar uma Issue](https://github.com/a980374208/Cohavora/issues)!

- **Pequenas Correções e Polimento de UX**: Faça um fork e abra um PR diretamente (busque uma alteração focada por PR); PRs testados e assistidos por IA também são bem-vindos.
- **Recursos Maiores ou Alterações Multiplataforma / de ABI**: Por favor, abra uma Issue primeiro para alinhar a direção e evitar retrabalho (especialmente ao mexer nas ABIs C11 duplas ou nos contratos do núcleo compartilhado).
- **Antes de Fazer Merge**: Passe na compilação e nos testes relevantes para a sua plataforma-alvo (por exemplo, `ctest --preset windows-x64`, `ctest --preset ubuntu-x64`, `verifyNoKotlinKernelFallbacks` no Android e `python build/checks/verify_client_contracts.py` para verificações multiplataforma de ABI / i18n / sincronização de versão / contratos OHOS / Android); não é necessário incrementar a versão manualmente, e a atribuição do autor original é preservada no merge.
- **Diretrizes Detalhadas e Limites do Projeto** (núcleo como fonte única de verdade, linhas vermelhas de E2EE/segurança, regras de UI MVD e ABI) estão documentados em [CONTRIBUTING.md](../CONTRIBUTING.md).

---

## Histórico de Stars

<a href="https://www.star-history.com/#a980374208/Cohavora&Date">
 <picture>
   <source media="(prefers-color-scheme: dark)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date&theme=dark" />
   <source media="(prefers-color-scheme: light)" srcset="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
   <img alt="Star History Chart" src="https://api.star-history.com/svg?repos=a980374208/Cohavora&type=Date" />
 </picture>
</a>

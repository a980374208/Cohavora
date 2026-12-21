// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "effect.h"
#if defined(COHAVORA_FX_HAS_WEBP) || defined(COHAVORA_FX_HAS_ZLIB) || \
    __has_include("src/visual_effects/theme_package.h")
#include "theme_package.h"
#define COHAVORA_FX_RHI_HAS_THEME_PKG 1
#else
#define COHAVORA_FX_RHI_HAS_THEME_PKG 0
namespace Cohavora::Effects {
struct ThemePackage;
}
#endif

#include <QtCore/QFile>
#include <QtCore/QVector>
#include <QtGui/QImage>
#include <QtGui/QMatrix4x4>
#include <rhi/qrhi.h>
#include <rhi/qshader.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

namespace Cohavora::Effects {

class RhiRenderer {
  static constexpr size_t kMaxCustomTexSlots = 2;
  static constexpr quint32 kMaxPassSlots = 40;

  enum class ProgramKind : uint8_t { Core = 0, CustomQuad = 1, CustomParticle = 2 };

  enum class RhiBlend : uint8_t {
    Opaque = 0,
    AlphaNormal = 1,
    AlphaAdditive = 2,
    PremulNormal = 3,
    PremulAdditive = 4,
    PremulScreen = 5,
    PremulMultiply = 6,
    Count = 7
  };

  struct alignas(16) CoreUbo {
    float clipCorr[16];
    float base[4];
    float accent[4];
    float lightColor[4];
    float pointer[4];
    float sizeInfo[4];
    float action[4];
    float viewport[4];
    float cornerClip[4];
    float origin[4];
    float style[4];
    float customBg[4];
    float customGradA[4];
    float customGradB[4];
    float customFx[4];
    float customFxColor[4];
    float trail[Motion::kMaxTrailPoints * 4];
  };

  struct alignas(16) CustomQuadUbo {
    float clipCorr[16];
    float localSize[4];
    float layerKind[4];
    float origin[4];
    float viewport[4];
    float cornerClip[4];
    float time[4];
    float colorStart[4];
    float colorEnd[4];
    float transform[4];
    float layerFx[4];
    float bezier01[4];
    float bezier23[4];
    float stops[6 * 4];
    float trail[Motion::kMaxTrailPoints * 4];
  };

  struct alignas(16) CustomParticleUbo {
    float clipCorr[16];
    float localSize[4];
    float origin[4];
    float viewport[4];
    float cornerClip[4];
    float time[4];
    float paramsA[4];
    float paramsB[4];
    float react[4];
    float bezier01[4];
    float bezier23[4];
    float colorStart[4];
    float colorEnd[4];
    float trail[Motion::kMaxTrailPoints * 4];
  };

  struct CustomTexSlot {
    std::unique_ptr<QRhiTexture> tex;
    std::unique_ptr<QRhiShaderResourceBindings> coreSrb;
    std::unique_ptr<QRhiShaderResourceBindings> quadSrb;
    int w = 0;
    int h = 0;
    std::array<uint8_t, 32> sha256{};
    uint64_t lastUsed = 0;
    bool valid = false;
  };

  struct CustomState {
    bool active = false;
    bool hasImageAsset = false;
    bool texUploadFailed = false;
    std::array<uint8_t, 32> failedTexSha{};
    std::array<uint8_t, 32> sha256{};
    Color bgColor{0.016f, 0.067f, 0.125f};
    Color gradStart{0.031f, 0.090f, 0.180f};
    Color gradEnd{0.157f, 0.200f, 0.388f};
    float gradOpacity = 0.f;
    float gradAngleRad = 2.268928f;
    Color fxRgb{0.337f, 0.706f, 0.914f};
    float imageOpacity = 1.f;
    float fxSpeed = 1.f;
    float fxSize = 1.f;
    float fxGlow = 0.65f;
    float fxReaction = 1.f;
    float timelineDurationSec = 8.f;
    bool timelineLoop = true;
#if COHAVORA_FX_RHI_HAS_THEME_PKG
    std::vector<LayerSpec> layers;
#endif
  };

  struct DrawCmd {
    QRhiGraphicsPipeline *pipeline = nullptr;
    QRhiShaderResourceBindings *srb = nullptr;
    quint32 uboOffset = 0;
    quint32 firstVertex = 0;
    quint32 vertexCount = 0;
  };

  QRhi *rhi_ = nullptr;
  QShader coreVs_, coreFs_;
  QShader quadVs_, quadFs_;
  QShader partVs_, partFs_;

  std::unique_ptr<QRhiBuffer> vbuf_;
  std::unique_ptr<QRhiBuffer> coreUboBuf_;
  std::unique_ptr<QRhiBuffer> quadUboBuf_;
  std::unique_ptr<QRhiBuffer> partUboBuf_;
  std::unique_ptr<QRhiSampler> sampler_;
  std::unique_ptr<QRhiTexture> dummyTex_;
  std::unique_ptr<QRhiShaderResourceBindings> coreDummySrb_;
  std::unique_ptr<QRhiShaderResourceBindings> quadDummySrb_;
  std::unique_ptr<QRhiShaderResourceBindings> partSrb_;

  std::array<std::unique_ptr<QRhiGraphicsPipeline>, size_t(RhiBlend::Count)> corePipes_;
  std::array<std::unique_ptr<QRhiGraphicsPipeline>, size_t(RhiBlend::Count)> quadPipes_;
  std::array<std::unique_ptr<QRhiGraphicsPipeline>, size_t(RhiBlend::Count)> partPipes_;

  std::unique_ptr<QRhiRenderPassDescriptor> lastRpDesc_;
  int lastSampleCount_ = 0;

  quint32 coreStride_ = 0;
  quint32 quadStride_ = 0;
  quint32 partStride_ = 0;
  int curvesOffset_ = 0;
  int particlesOffset_ = 0;
  int starsOffset_ = 0;
  bool vbufUploaded_ = false;
  bool dummyUploaded_ = false;
  bool hasMultiLayer_ = false;
  bool initialized_ = false;

  std::array<CustomTexSlot, kMaxCustomTexSlots> customTexSlots_{};
  uint64_t customTexSeq_ = 0;
  CustomState custom_{};
  std::unique_ptr<QImage> pendingUploadImage_;
  CustomTexSlot *pendingUploadSlot_ = nullptr;

  static QShader loadQsb(const char *resourcePath) {
    QFile f(QString::fromLatin1(resourcePath));
    if (!f.open(QIODevice::ReadOnly))
      return {};
    return QShader::fromSerialized(f.readAll());
  }

  static bool isNonZeroHash(const std::array<uint8_t, 32> &h) {
    return std::any_of(h.begin(), h.end(), [](uint8_t b) { return b != 0; });
  }

  static void writeVec4(float dst[4], float x, float y, float z, float w) noexcept {
    dst[0] = x;
    dst[1] = y;
    dst[2] = z;
    dst[3] = w;
  }

  static void writeColor4(float dst[4], Color c, float a) noexcept {
    dst[0] = c.r;
    dst[1] = c.g;
    dst[2] = c.b;
    dst[3] = a;
  }

  static QRhiGraphicsPipeline::TargetBlend makeTargetBlend(RhiBlend b) noexcept {
    QRhiGraphicsPipeline::TargetBlend tb;
    switch (b) {
    case RhiBlend::Opaque:
      tb.enable = false;
      break;
    case RhiBlend::AlphaNormal:
      tb.enable = true;
      tb.srcColor = QRhiGraphicsPipeline::SrcAlpha;
      tb.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
      tb.srcAlpha = QRhiGraphicsPipeline::One;
      tb.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
      break;
    case RhiBlend::AlphaAdditive:
      tb.enable = true;
      tb.srcColor = QRhiGraphicsPipeline::SrcAlpha;
      tb.dstColor = QRhiGraphicsPipeline::One;
      tb.srcAlpha = QRhiGraphicsPipeline::One;
      tb.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
      break;
    case RhiBlend::PremulAdditive:
      tb.enable = true;
      tb.srcColor = QRhiGraphicsPipeline::One;
      tb.dstColor = QRhiGraphicsPipeline::One;
      tb.srcAlpha = QRhiGraphicsPipeline::One;
      tb.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
      break;
    case RhiBlend::PremulScreen:
      tb.enable = true;
      tb.srcColor = QRhiGraphicsPipeline::One;
      tb.dstColor = QRhiGraphicsPipeline::OneMinusSrcColor;
      tb.srcAlpha = QRhiGraphicsPipeline::One;
      tb.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
      break;
    case RhiBlend::PremulMultiply:
      tb.enable = true;
      tb.srcColor = QRhiGraphicsPipeline::DstColor;
      tb.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
      tb.srcAlpha = QRhiGraphicsPipeline::One;
      tb.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
      break;
    case RhiBlend::PremulNormal:
    default:
      tb.enable = true;
      tb.srcColor = QRhiGraphicsPipeline::One;
      tb.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
      tb.srcAlpha = QRhiGraphicsPipeline::One;
      tb.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
      break;
    }
    return tb;
  }

  static RhiBlend blendForPremul(BlendMode bm) noexcept {
    switch (bm) {
    case BlendMode::Additive:
      return RhiBlend::PremulAdditive;
    case BlendMode::Screen:
      return RhiBlend::PremulScreen;
    case BlendMode::Multiply:
      return RhiBlend::PremulMultiply;
    case BlendMode::Normal:
    default:
      return RhiBlend::PremulNormal;
    }
  }

  CustomTexSlot *findCustomTexSlot(const std::array<uint8_t, 32> &sha) {
    if (!isNonZeroHash(sha))
      return nullptr;
    for (auto &slot : customTexSlots_) {
      if (slot.valid && slot.tex && slot.sha256 == sha)
        return &slot;
    }
    return nullptr;
  }

  const CustomTexSlot *findCustomTexSlotConst(
      const std::array<uint8_t, 32> &sha) const {
    if (!isNonZeroHash(sha))
      return nullptr;
    for (const auto &slot : customTexSlots_) {
      if (slot.valid && slot.tex && slot.sha256 == sha)
        return &slot;
    }
    return nullptr;
  }

  void clearCustomTexSlot(CustomTexSlot &slot) {
    if (pendingUploadSlot_ == &slot) {
      pendingUploadSlot_ = nullptr;
      pendingUploadImage_.reset();
    }
    slot.coreSrb.reset();
    slot.quadSrb.reset();
    slot.tex.reset();
    slot.w = 0;
    slot.h = 0;
    slot.sha256 = {};
    slot.lastUsed = 0;
    slot.valid = false;
  }

  void resetPipelines() {
    for (auto &p : corePipes_) p.reset();
    for (auto &p : quadPipes_) p.reset();
    for (auto &p : partPipes_) p.reset();
    lastRpDesc_.reset();
    lastSampleCount_ = 0;
  }

  QRhiGraphicsPipeline *ensurePipeline(ProgramKind kind, RhiBlend blend,
                                       QRhiRenderPassDescriptor *rpDesc,
                                       int sampleCount) {
    auto &table = (kind == ProgramKind::Core)
                      ? corePipes_
                      : (kind == ProgramKind::CustomQuad ? quadPipes_ : partPipes_);
    auto &slot = table[size_t(blend)];
    if (slot)
      return slot.get();

    const QShader &vs = (kind == ProgramKind::Core)
                            ? coreVs_
                            : (kind == ProgramKind::CustomQuad ? quadVs_ : partVs_);
    const QShader &fs = (kind == ProgramKind::Core)
                            ? coreFs_
                            : (kind == ProgramKind::CustomQuad ? quadFs_ : partFs_);
    QRhiShaderResourceBindings *layoutSrb =
        (kind == ProgramKind::Core)
            ? coreDummySrb_.get()
            : (kind == ProgramKind::CustomQuad ? quadDummySrb_.get() : partSrb_.get());
    if (!vs.isValid() || !fs.isValid() || !layoutSrb || !rpDesc)
      return nullptr;

    std::unique_ptr<QRhiGraphicsPipeline> ps(rhi_->newGraphicsPipeline());
    ps->setTopology(QRhiGraphicsPipeline::Triangles);
    ps->setCullMode(QRhiGraphicsPipeline::None);
    ps->setDepthTest(false);
    ps->setDepthWrite(false);
    ps->setSampleCount(sampleCount);
    ps->setTargetBlends({makeTargetBlend(blend)});
    ps->setShaderStages({
        {QRhiShaderStage::Vertex, vs},
        {QRhiShaderStage::Fragment, fs},
    });

    QRhiVertexInputLayout inputLayout;
    inputLayout.setBindings({{sizeof(Vertex)}});
    inputLayout.setAttributes({
        {0, 0, QRhiVertexInputAttribute::Float4, 0},
        {0, 1, QRhiVertexInputAttribute::Float2, quint32(offsetof(Vertex, u))},
    });
    ps->setVertexInputLayout(inputLayout);
    ps->setShaderResourceBindings(layoutSrb);
    ps->setRenderPassDescriptor(rpDesc);
    if (!ps->create())
      return nullptr;
    slot = std::move(ps);
    return slot.get();
  }

  std::unique_ptr<QRhiShaderResourceBindings> createTexSrb(
      QRhiBuffer *uboBuf, quint32 uboSize, QRhiTexture *tex) {
    std::unique_ptr<QRhiShaderResourceBindings> srb(rhi_->newShaderResourceBindings());
    const auto stages = QRhiShaderResourceBinding::VertexStage |
                        QRhiShaderResourceBinding::FragmentStage;
    srb->setBindings({
        QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0, stages, uboBuf, uboSize),
        QRhiShaderResourceBinding::sampledTexture(
            1, QRhiShaderResourceBinding::FragmentStage, tex, sampler_.get()),
    });
    if (!srb->create())
      return nullptr;
    return srb;
  }

public:
  bool initialize(QRhi *rhi) {
    if (!rhi)
      return false;
    if (initialized_ && rhi_ == rhi)
      return true;
    release();
    rhi_ = rhi;

    coreVs_ = loadQsb(":/cohavora/qsb/effect_core.vert.qsb");
    coreFs_ = loadQsb(":/cohavora/qsb/effect_core.frag.qsb");
    if (!coreVs_.isValid() || !coreFs_.isValid())
      return false;

    quadVs_ = loadQsb(":/cohavora/qsb/effect_custom_quad.vert.qsb");
    quadFs_ = loadQsb(":/cohavora/qsb/effect_custom_quad.frag.qsb");
    partVs_ = loadQsb(":/cohavora/qsb/effect_custom_particle.vert.qsb");
    partFs_ = loadQsb(":/cohavora/qsb/effect_custom_particle.frag.qsb");
    hasMultiLayer_ = quadVs_.isValid() && quadFs_.isValid() &&
                     partVs_.isValid() && partFs_.isValid();

    Mesh mesh;
    curvesOffset_ = mesh.curves;
    particlesOffset_ = mesh.particles;
    starsOffset_ = mesh.stars;

    const quint32 vbBytes = quint32(mesh.vertices.size() * sizeof(Vertex));
    vbuf_.reset(rhi_->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, vbBytes));
    if (!vbuf_->create())
      return false;
    pendingMeshVertices_ = std::move(mesh.vertices);
    vbufUploaded_ = false;

    coreStride_ = rhi_->ubufAligned(sizeof(CoreUbo));
    quadStride_ = rhi_->ubufAligned(sizeof(CustomQuadUbo));
    partStride_ = rhi_->ubufAligned(sizeof(CustomParticleUbo));

    coreUboBuf_.reset(rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                      coreStride_ * kMaxPassSlots));
    if (!coreUboBuf_->create())
      return false;

    sampler_.reset(rhi_->newSampler(QRhiSampler::Linear, QRhiSampler::Linear,
                                    QRhiSampler::None, QRhiSampler::ClampToEdge,
                                    QRhiSampler::ClampToEdge));
    if (!sampler_->create())
      return false;

    dummyTex_.reset(rhi_->newTexture(QRhiTexture::RGBA8, QSize(1, 1), 1));
    if (!dummyTex_->create())
      return false;
    dummyUploaded_ = false;

    coreDummySrb_ = createTexSrb(coreUboBuf_.get(), sizeof(CoreUbo), dummyTex_.get());
    if (!coreDummySrb_)
      return false;

    if (hasMultiLayer_) {
      quadUboBuf_.reset(rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                        quadStride_ * kMaxPassSlots));
      partUboBuf_.reset(rhi_->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer,
                                        partStride_ * kMaxPassSlots));
      if (!quadUboBuf_->create() || !partUboBuf_->create()) {
        hasMultiLayer_ = false;
      } else {
        quadDummySrb_ = createTexSrb(quadUboBuf_.get(), sizeof(CustomQuadUbo), dummyTex_.get());
        partSrb_.reset(rhi_->newShaderResourceBindings());
        const auto stages = QRhiShaderResourceBinding::VertexStage |
                            QRhiShaderResourceBinding::FragmentStage;
        partSrb_->setBindings({
            QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(
                0, stages, partUboBuf_.get(), sizeof(CustomParticleUbo)),
        });
        if (!quadDummySrb_ || !partSrb_->create())
          hasMultiLayer_ = false;
      }
    }

    initialized_ = true;
    return true;
  }

  void release() {
    resetPipelines();
    for (auto &slot : customTexSlots_)
      clearCustomTexSlot(slot);
    pendingUploadImage_.reset();
    pendingUploadSlot_ = nullptr;
    pendingMeshVertices_.clear();
    partSrb_.reset();
    quadDummySrb_.reset();
    coreDummySrb_.reset();
    dummyTex_.reset();
    sampler_.reset();
    partUboBuf_.reset();
    quadUboBuf_.reset();
    coreUboBuf_.reset();
    vbuf_.reset();
    rhi_ = nullptr;
    initialized_ = false;
    hasMultiLayer_ = false;
    vbufUploaded_ = false;
    dummyUploaded_ = false;
    custom_ = CustomState{};
  }

  bool hasCustomMultiLayerPipeline() const noexcept { return hasMultiLayer_; }

  bool needsCustomTextureReupload(const ThemePackage *pkg) const noexcept {
#if COHAVORA_FX_RHI_HAS_THEME_PKG
    if (!pkg || pkg->bgDesktopWebp.empty())
      return false;
    if (!initialized_)
      return true;
    if (custom_.texUploadFailed && custom_.failedTexSha == pkg->sha256)
      return false;
    return findCustomTexSlotConst(pkg->sha256) == nullptr;
#else
    (void)pkg;
    return false;
#endif
  }

  void setCustomPackage(const ThemePackage *pkg) {
#if COHAVORA_FX_RHI_HAS_THEME_PKG
    if (!pkg) {
      custom_ = CustomState{};
      return;
    }
    if (!initialized_ || !rhi_)
      return;
    const bool nonZeroSha = isNonZeroHash(pkg->sha256);
    const bool needTexUpload =
        !pkg->bgDesktopWebp.empty() &&
        !(custom_.texUploadFailed && custom_.failedTexSha == pkg->sha256) &&
        (findCustomTexSlot(pkg->sha256) == nullptr);
    if (custom_.active && nonZeroSha && custom_.sha256 == pkg->sha256 &&
        !needTexUpload) {
      if (auto *slot = findCustomTexSlot(pkg->sha256))
        slot->lastUsed = ++customTexSeq_;
      return;
    }

    custom_ = CustomState{};
    custom_.bgColor = Color::rgb(pkg->backgroundRgb);
    custom_.gradStart = custom_.bgColor;
    custom_.gradEnd = custom_.bgColor;
    custom_.fxRgb = Color::rgb(0xFF56B4E9u);
    custom_.sha256 = pkg->sha256;
    custom_.hasImageAsset = !pkg->bgDesktopWebp.empty();
    custom_.timelineDurationSec = std::clamp(
        pkg->timeline.durationSec, kMinTimelineDurationSec, kMaxTimelineDurationSec);
    custom_.timelineLoop = pkg->timeline.loop;
    custom_.active = true;

    const size_t layerCount = (std::min)(pkg->layers.size(), size_t(kMaxLayers));
    custom_.layers.reserve(layerCount);
    bool hasGrad = false, hasImg = false, hasFx = false;
    for (size_t i = 0; i < layerCount; ++i) {
      const auto &layer = pkg->layers[i];
      custom_.layers.push_back(layer);
      if (!layer.visible)
        continue;
      if (layer.type == LayerType::Gradient && !hasGrad) {
        hasGrad = true;
        custom_.gradStart = Color::rgb(layer.colorStart);
        custom_.gradEnd = Color::rgb(layer.colorEnd);
        custom_.gradOpacity = std::clamp(layer.opacity, 0.f, 1.f);
        custom_.gradAngleRad = layer.angle * 3.14159265f / 180.f;
      } else if (layer.type == LayerType::Image && !hasImg) {
        hasImg = true;
        custom_.imageOpacity = std::clamp(layer.opacity, 0.f, 1.f);
      } else if (!hasFx && layer.type != LayerType::Gradient &&
                 layer.type != LayerType::Image) {
        hasFx = true;
        custom_.fxRgb = Color::rgb(layer.colorStart);
        custom_.fxSpeed = std::clamp(layer.speed, 0.05f, 5.f);
        custom_.fxSize = std::clamp(layer.size / 3.f, 0.35f, 4.f);
        custom_.fxGlow = std::clamp(layer.glow, 0.f, 2.f);
        custom_.fxReaction = float(int(layer.reaction));
      }
    }

    if (!pkg->bgDesktopWebp.empty()) {
      if (auto *existing = findCustomTexSlot(pkg->sha256)) {
        existing->lastUsed = ++customTexSeq_;
      } else {
        CustomTexSlot *target = &customTexSlots_[0];
        for (auto &slot : customTexSlots_) {
          if (!slot.valid || !slot.tex) {
            target = &slot;
            break;
          }
          if (slot.lastUsed < target->lastUsed)
            target = &slot;
        }
        clearCustomTexSlot(*target);
        std::vector<uint8_t> rgba;
        int tw = 0, th = 0;
        if (decodeWebpToRgbaBounded(pkg->bgDesktopWebp.data(),
                                    pkg->bgDesktopWebp.size(), 2560, 1440,
                                    rgba, tw, th) &&
            tw > 0 && th > 0 &&
            rgba.size() == size_t(tw) * size_t(th) * 4u) {
          target->tex.reset(rhi_->newTexture(QRhiTexture::RGBA8, QSize(tw, th), 1));
          if (target->tex && target->tex->create()) {
            target->coreSrb = createTexSrb(coreUboBuf_.get(), sizeof(CoreUbo), target->tex.get());
            if (hasMultiLayer_ && quadUboBuf_) {
              target->quadSrb = createTexSrb(quadUboBuf_.get(), sizeof(CustomQuadUbo), target->tex.get());
            }
            if (target->coreSrb) {
              QImage img(tw, th, QImage::Format_RGBA8888);
              if (img.isNull()) {
                clearCustomTexSlot(*target);
                custom_.texUploadFailed = true;
                custom_.failedTexSha = pkg->sha256;
              } else {
                for (int row = 0; row < th; ++row) {
                  std::memcpy(img.scanLine(row), rgba.data() + size_t(row) * size_t(tw) * 4u,
                              size_t(tw) * 4u);
                }
                pendingUploadImage_ = std::make_unique<QImage>(std::move(img));
                pendingUploadSlot_ = target;
                target->w = tw;
                target->h = th;
                target->sha256 = pkg->sha256;
                target->lastUsed = ++customTexSeq_;
                target->valid = true;
                custom_.texUploadFailed = false;
                custom_.failedTexSha = {};
              }
            } else {
              clearCustomTexSlot(*target);
              custom_.texUploadFailed = true;
              custom_.failedTexSha = pkg->sha256;
            }
          } else {
            clearCustomTexSlot(*target);
            custom_.texUploadFailed = true;
            custom_.failedTexSha = pkg->sha256;
          }
        } else {
          custom_.texUploadFailed = true;
          custom_.failedTexSha = pkg->sha256;
        }
        std::vector<uint8_t>{}.swap(rgba);
      }
    }
#else
    (void)pkg;
#endif
  }

  void drawWithOptions(QRhi *rhi, QRhiCommandBuffer *cb, QRhiRenderTarget *rt,
                       int sampleCount, const Frame &f, const Palette &palette,
                       float w, float h, float time, const DrawOptions &opts) {
    if (!initialized_ || !rhi || rhi != rhi_ || !cb || !rt || w < 1.f || h < 1.f)
      return;

    QRhiRenderPassDescriptor *rpDesc = rt->renderPassDescriptor();
    if (!rpDesc)
      return;
    if (lastSampleCount_ != sampleCount || !lastRpDesc_ ||
        !lastRpDesc_->isCompatible(rpDesc)) {
      resetPipelines();
      lastRpDesc_.reset(rpDesc->newCompatibleRenderPassDescriptor());
      lastSampleCount_ = sampleCount;
    }

    QRhiResourceUpdateBatch *u = rhi_->nextResourceUpdateBatch();
    if (!vbufUploaded_ && !pendingMeshVertices_.empty()) {
      u->uploadStaticBuffer(vbuf_.get(), 0,
                            quint32(pendingMeshVertices_.size() * sizeof(Vertex)),
                            pendingMeshVertices_.data());
      vbufUploaded_ = true;
      std::vector<Vertex>{}.swap(pendingMeshVertices_);
    }
    if (!dummyUploaded_) {
      QImage px(1, 1, QImage::Format_RGBA8888);
      if (!px.isNull()) {
        px.fill(Qt::transparent);
        u->uploadTexture(dummyTex_.get(), px);
        dummyUploaded_ = true;
      }
    }
    if (pendingUploadImage_ && pendingUploadSlot_ && pendingUploadSlot_->tex) {
      if (!pendingUploadImage_->isNull()) {
        u->uploadTexture(pendingUploadSlot_->tex.get(), *pendingUploadImage_);
      }
      pendingUploadImage_.reset();
      pendingUploadSlot_ = nullptr;
    }

    const QMatrix4x4 clipCorrMat = rhi_->clipSpaceCorrMatrix();
    const float yUpFb = rhi_->isYUpInFramebuffer() ? 1.f : 0.f;
    const float baseScale = f.quality == Quality::High     ? 1.f
                            : f.quality == Quality::Medium ? .65f
                            : f.quality == Quality::Low    ? .35f
                                                           : 0.f;
    const float scale = baseScale * std::clamp(f.recoveryBlend, 0.f, 1.f);
    const float dpr = (std::max)(0.5f, opts.dpr);
    const float totalW = opts.origin.totalW > 0.f ? opts.origin.totalW : w;
    const float totalH = opts.origin.totalH > 0.f ? opts.origin.totalH : h;
    const float intensity = std::clamp(opts.globalIntensity, 0.f, 2.f);
    const float reachScale = std::clamp(opts.trailReachScale, 0.1f, 4.f);
    const float effStrength =
        f.quality == Quality::Disabled ? 0.f : profile(f.scene, f.mobile).strength * intensity;

    std::array<float, Motion::kMaxTrailPoints * 4> trailData{};
    const int nTrail = (opts.trail && opts.trailCount > 0)
                           ? (std::min)(opts.trailCount, Motion::kMaxTrailPoints)
                           : 0;
    for (int i = 0; i < nTrail; ++i) {
      trailData[size_t(i) * 4 + 0] = opts.trail[i].x;
      trailData[size_t(i) * 4 + 1] = opts.trail[i].y;
      trailData[size_t(i) * 4 + 2] = opts.trail[i].age;
      trailData[size_t(i) * 4 + 3] = opts.trail[i].strength;
    }

    CustomTexSlot *texSlot =
        custom_.active ? findCustomTexSlot(custom_.sha256) : nullptr;
    if (texSlot)
      texSlot->lastUsed = ++customTexSeq_;

    std::array<DrawCmd, 96> cmds{};
    size_t cmdCount = 0;
    quint32 coreSlotIdx = 0;
    quint32 quadSlotIdx = 0;
    quint32 partSlotIdx = 0;

    auto pushCmd = [&](QRhiGraphicsPipeline *pipe, QRhiShaderResourceBindings *srb,
                       quint32 offset, quint32 firstV, quint32 countV) {
      if (pipe && srb && countV > 0 && cmdCount < cmds.size()) {
        cmds[cmdCount++] = DrawCmd{pipe, srb, offset, firstV, countV};
      }
    };

    auto stageCorePass = [&](const Frame &cf, const Palette &pal, float tSec,
                             float pReachScale, float pScale, float pStrength,
                             const float *pTrail, bool overlayBackground,
                             int exactParticleCountOverride, bool hasBlendOverride,
                             BlendMode blendOverride, const CustomTexSlot *slot,
                             bool hasOverlayColors = false, Color overlayStart = {},
                             Color overlayEnd = {},
                             float overlayReactionOverride = -1.f) -> int {
      if (coreSlotIdx >= kMaxPassSlots)
        return 0;
      Frame eff = cf;
      if (int(eff.mode) == 2)
        eff.mode = Mode::Nebula;
      const bool useTex =
          !overlayBackground && eff.mode == Mode::Custom && slot && slot->valid &&
          slot->tex && slot->coreSrb;

      CoreUbo ubo{};
      std::memcpy(ubo.clipCorr, clipCorrMat.constData(), sizeof(ubo.clipCorr));
      writeColor4(ubo.base, pal.surface, pal.dark);
      writeColor4(ubo.accent, pal.accent, pStrength);
      writeColor4(ubo.lightColor, pal.light, 0.f);
      writeVec4(ubo.pointer, cf.x, cf.y, cf.influence, tSec);
      writeVec4(ubo.sizeInfo, w, h, cf.mobile ? 1.f : 0.f, float(cf.scene));
      const float pulse =
          eff.state == State::Completed ? (std::max)(0.f, 1.f - eff.elapsed / .8f) : 0.f;
      writeVec4(ubo.action, eff.state == State::Processing ? 1.f : 0.f, pulse, 0.f, 0.f);
      writeVec4(ubo.viewport, std::round(w * dpr), std::round(h * dpr), yUpFb, 0.f);
      writeVec4(ubo.cornerClip, opts.corners.topLeft * dpr, opts.corners.topRight * dpr,
                opts.corners.bottomRight * dpr, opts.corners.bottomLeft * dpr);
      writeVec4(ubo.origin, opts.origin.offsetX, opts.origin.offsetY, totalW, totalH);
      writeVec4(ubo.style, float(eff.mode), intensity, pReachScale,
                (overlayBackground || useTex) ? 1.f : 0.f);

      if (overlayBackground) {
        const float texAspect =
            (slot && slot->h > 0) ? float(slot->w) / float(slot->h) : 1.f;
        writeColor4(ubo.customBg, custom_.active ? custom_.bgColor : pal.surface, texAspect);
        writeColor4(ubo.customGradA, overlayStart, hasOverlayColors ? 1.f : 0.f);
        writeColor4(ubo.customGradB, overlayEnd, 0.f);
        const float effReact = overlayReactionOverride >= 0.f ? overlayReactionOverride
                                                              : custom_.fxReaction;
        writeVec4(ubo.customFx, custom_.fxSpeed, custom_.fxSize, custom_.fxGlow, effReact);
        writeColor4(ubo.customFxColor, hasOverlayColors ? overlayStart : custom_.fxRgb,
                    custom_.imageOpacity);
      } else if (custom_.active) {
        const float texAspect =
            (slot && slot->h > 0) ? float(slot->w) / float(slot->h) : 1.f;
        writeColor4(ubo.customBg, custom_.bgColor, texAspect);
        writeColor4(ubo.customGradA, custom_.gradStart, custom_.gradOpacity);
        writeColor4(ubo.customGradB, custom_.gradEnd, custom_.gradAngleRad);
        writeVec4(ubo.customFx, custom_.fxSpeed, custom_.fxSize, custom_.fxGlow,
                  custom_.fxReaction);
        writeColor4(ubo.customFxColor, custom_.fxRgb, custom_.imageOpacity);
      } else {
        writeColor4(ubo.customBg, pal.surface, 1.f);
        writeColor4(ubo.customGradA, pal.surface, 0.35f);
        writeColor4(ubo.customGradB, pal.accent, 2.268928f);
        writeVec4(ubo.customFx, 1.f, 1.f, 0.65f, 1.f);
        writeColor4(ubo.customFxColor, pal.accent, 1.f);
      }
      std::memcpy(ubo.trail, pTrail, sizeof(ubo.trail));

      const quint32 uboOff = coreSlotIdx++ * coreStride_;
      u->updateDynamicBuffer(coreUboBuf_.get(), uboOff, sizeof(CoreUbo), &ubo);
      QRhiShaderResourceBindings *srb = useTex ? slot->coreSrb.get() : coreDummySrb_.get();

      const RhiBlend bgBlend = overlayBackground
                                   ? blendForPremul(hasBlendOverride ? blendOverride
                                                                     : BlendMode::Normal)
                                   : RhiBlend::Opaque;
      pushCmd(ensurePipeline(ProgramKind::Core, bgBlend, rpDesc, sampleCount),
              srb, uboOff, 0, 6);

      const auto p = profile(eff.scene, eff.mobile);
      const bool isDark = pal.dark > 0.5f;
      int drawnParticlesOut = 0;
      if (eff.mode != Mode::Simple && pScale > 0.f && eff.quality != Quality::Disabled) {
        int curveBudget = 0;
        int baseParticleBudget = 0;
        int starBudget = 0;
        if (eff.mode == Mode::Nebula) {
          curveBudget = (std::min)(
              p.curves,
              eff.scene == Scene::RoomPerimeter ? 64 : (eff.mobile ? 48 : 96));
          baseParticleBudget = (std::min)(p.particles, eff.mobile ? 780 : 1650);
          starBudget = (std::min)(p.stars, 8);
        } else if (eff.mode == Mode::Tide) {
          curveBudget = 0;
          baseParticleBudget = (std::min)(p.particles, eff.mobile ? 1100 : 6000);
          starBudget = 5;
        } else if (eff.mode == Mode::Aurora) {
          curveBudget = 0;
          baseParticleBudget = (std::min)(p.particles, 440);
          starBudget = 0;
        } else if (eff.mode == Mode::Bokeh) {
          curveBudget = 0;
          baseParticleBudget = (std::min)(p.particles, 45);
          starBudget = 0;
        } else if (eff.mode == Mode::Contours) {
          curveBudget = (std::min)(p.curves, 65);
          baseParticleBudget = 0;
          starBudget = 0;
        } else {
          int origCurves = p.curves;
          int origParticles = p.particles;
          if (eff.scene == Scene::FullWindow) {
            origCurves = eff.mobile ? 12 : 32;
            origParticles = eff.mobile ? 420 : 1800;
          } else if (eff.scene == Scene::FullSidebar && !eff.mobile) {
            origCurves = 20;
            origParticles = 720;
          } else if (eff.scene == Scene::RoomPerimeter && !eff.mobile) {
            origCurves = 20;
            origParticles = 520;
          }
          curveBudget = (std::min)(origCurves, 32);
          baseParticleBudget = (std::min)(origParticles, 1800);
          starBudget = std::clamp(p.stars, 0, 8);
        }
        const int particleCount =
            exactParticleCountOverride >= 0
                ? std::clamp(exactParticleCountOverride, 0, Mesh::maxParticles)
                : std::clamp(int(baseParticleBudget * pScale), 0, Mesh::maxParticles);
        const quint32 drawCurves =
            quint32(std::clamp(int(curveBudget * pScale), 0, Mesh::maxCurves) *
                    Mesh::segments * 6);
        const quint32 drawParticles = quint32(particleCount * 6);
        const quint32 drawStars = quint32(std::clamp(starBudget, 0, 8) * 6);
        drawnParticlesOut = particleCount;

        RhiBlend fgBlend = RhiBlend::AlphaNormal;
        if (hasBlendOverride) {
          if (overlayBackground || int(eff.mode) >= int(Mode::Tide)) {
            fgBlend = blendForPremul(blendOverride);
          } else {
            fgBlend = (blendOverride == BlendMode::Additive)
                          ? RhiBlend::AlphaAdditive
                          : RhiBlend::AlphaNormal;
          }
        } else {
          if (eff.mode == Mode::Tide && isDark) {
            fgBlend = RhiBlend::PremulAdditive;
          } else if (eff.mode == Mode::Bokeh && isDark) {
            fgBlend = RhiBlend::PremulScreen;
          } else if (int(eff.mode) >= int(Mode::Tide)) {
            fgBlend = RhiBlend::PremulNormal;
          } else {
            fgBlend = RhiBlend::AlphaNormal;
          }
        }
        QRhiGraphicsPipeline *fgPipe =
            ensurePipeline(ProgramKind::Core, fgBlend, rpDesc, sampleCount);
        if (drawCurves > 0)
          pushCmd(fgPipe, srb, uboOff, quint32(curvesOffset_), drawCurves);
        if (drawParticles > 0)
          pushCmd(fgPipe, srb, uboOff, quint32(particlesOffset_), drawParticles);
        if (drawStars > 0)
          pushCmd(fgPipe, srb, uboOff, quint32(starsOffset_), drawStars);
      }
      return drawnParticlesOut;
    };

    Frame effFrame = f;
    if (int(effFrame.mode) == 2)
      effFrame.mode = Mode::Nebula;

#if COHAVORA_FX_RHI_HAS_THEME_PKG
    if (effFrame.mode == Mode::Custom && custom_.active && hasMultiLayer_ &&
        effFrame.quality != Quality::Disabled) {
      auto stageCustomQuad = [&](float kind, const LayerSpec *layer,
                                 const EvaluatedLayerParams *ev,
                                 const CustomTexSlot *slot) {
        if (quadSlotIdx >= kMaxPassSlots)
          return;
        CustomQuadUbo ubo{};
        std::memcpy(ubo.clipCorr, clipCorrMat.constData(), sizeof(ubo.clipCorr));
        writeVec4(ubo.localSize, w, h, dpr, 0.f);
        writeVec4(ubo.origin, opts.origin.offsetX, opts.origin.offsetY, totalW, totalH);
        writeVec4(ubo.viewport, std::round(w * dpr), std::round(h * dpr), yUpFb, 0.f);
        writeVec4(ubo.cornerClip, opts.corners.topLeft * dpr, opts.corners.topRight * dpr,
                  opts.corners.bottomRight * dpr, opts.corners.bottomLeft * dpr);

        RhiBlend blend = RhiBlend::Opaque;
        bool bindImg = false;
        if (!layer) {
          writeVec4(ubo.layerKind, 0.f, 1.f, 1.f, 0.f);
          writeColor4(ubo.colorStart, custom_.bgColor, 1.f);
        } else {
          const Color cStart = Color::rgb(layer->colorStart);
          const Color cEnd = Color::rgb(layer->colorEnd);
          const float opacity = std::clamp(ev ? ev->opacity : layer->opacity, 0.f, 1.f);
          const float angle = ev ? ev->angle : layer->angle;
          const float layerScale = std::max(0.05f, ev ? ev->scale : layer->scale);
          const float offsetX = ev ? ev->offsetX : layer->offsetX;
          const float offsetY = ev ? ev->offsetY : layer->offsetY;
          const float size = std::max(0.5f, ev ? ev->size : layer->size);
          const float glow = std::clamp(ev ? ev->glow : layer->glow, 0.f, 2.f);
          const auto &bp = ev ? ev->bezierPoints : layer->bezierPoints;
          const float texAspect =
              (slot && slot->h > 0) ? float(slot->w) / float(slot->h) : 1.f;
          const int stopCount =
              (kind > 0.5f && kind < 1.5f)
                  ? int((std::min)(layer->gradientStops.size(), size_t(kMaxGradientStops)))
                  : 0;
          blend = blendForPremul(layer->blend);
          writeVec4(ubo.layerKind, kind, opacity, texAspect, float(stopCount));
          writeVec4(ubo.time, time, std::clamp(layer->speed, 0.05f, 5.f), size, glow);
          writeColor4(ubo.colorStart, cStart, opacity);
          writeColor4(ubo.colorEnd, cEnd, angle * 3.14159265f / 180.f);
          for (int si = 0; si < stopCount && si < 6; ++si) {
            const Color sc = Color::rgb(layer->gradientStops[size_t(si)].color);
            ubo.stops[size_t(si) * 4 + 0] = sc.r;
            ubo.stops[size_t(si) * 4 + 1] = sc.g;
            ubo.stops[size_t(si) * 4 + 2] = sc.b;
            ubo.stops[size_t(si) * 4 + 3] =
                std::clamp(layer->gradientStops[size_t(si)].pos / 100.f, 0.f, 1.f);
          }
          writeVec4(ubo.transform, layerScale, offsetX, offsetY,
                    std::max(0.f, layer->blurAmount));
          writeVec4(ubo.layerFx, std::max(0.02f, layer->spread),
                    std::max(0.1f, layer->density), float(int(layer->reaction)),
                    std::max(12.f, layer->radius));
          writeVec4(ubo.bezier01, bp[0] / 100.f, bp[1] / 100.f, bp[2] / 100.f,
                    bp[3] / 100.f);
          writeVec4(ubo.bezier23, bp[4] / 100.f, bp[5] / 100.f, bp[6] / 100.f,
                    bp[7] / 100.f);
          std::memcpy(ubo.trail, trailData.data(), sizeof(ubo.trail));
          bindImg = (kind > 1.5f && kind < 2.5f && slot && slot->valid &&
                     slot->tex && slot->quadSrb);
        }

        const quint32 uboOff = quadSlotIdx++ * quadStride_;
        u->updateDynamicBuffer(quadUboBuf_.get(), uboOff, sizeof(CustomQuadUbo), &ubo);
        QRhiShaderResourceBindings *srb =
            bindImg ? slot->quadSrb.get() : quadDummySrb_.get();
        pushCmd(ensurePipeline(ProgramKind::CustomQuad, blend, rpDesc, sampleCount),
                srb, uboOff, 0, 6);
      };

      stageCustomQuad(0.f, nullptr, nullptr, nullptr);
      int remainingParticles = f.mobile ? kMaxParticlesMobile : kMaxParticlesDesktop;
      const size_t nLayers = (std::min)(custom_.layers.size(), size_t(kMaxLayers));
      for (size_t i = 0; i < nLayers; ++i) {
        const auto &layer = custom_.layers[i];
        if (!layer.visible)
          continue;
        const EvaluatedLayerParams ev = evaluateLayerAtTime(
            layer, time, custom_.timelineDurationSec, custom_.timelineLoop);
        switch (layer.type) {
        case LayerType::Gradient:
          stageCustomQuad(1.f, &layer, &ev, nullptr);
          break;
        case LayerType::Image:
          if (texSlot && texSlot->valid && texSlot->tex)
            stageCustomQuad(2.f, &layer, &ev, texSlot);
          break;
        case LayerType::Ribbon:
          stageCustomQuad(3.f, &layer, &ev, nullptr);
          break;
        case LayerType::Path:
          stageCustomQuad(4.f, &layer, &ev, nullptr);
          break;
        case LayerType::Particles: {
          if (partSlotIdx >= kMaxPassSlots)
            break;
          const int maxForDevice =
              f.mobile ? kMaxParticlesMobile : kMaxParticlesDesktop;
          const int desired =
              std::clamp(int(std::max(0, layer.count) * std::max(0.f, scale)),
                         0, maxForDevice);
          const int count =
              std::clamp(desired, 0, (std::min)(remainingParticles, maxForDevice));
          if (count <= 0)
            break;
          CustomParticleUbo ubo{};
          std::memcpy(ubo.clipCorr, clipCorrMat.constData(), sizeof(ubo.clipCorr));
          writeVec4(ubo.localSize, w, h, dpr, 0.f);
          writeVec4(ubo.origin, opts.origin.offsetX, opts.origin.offsetY, totalW, totalH);
          writeVec4(ubo.viewport, std::round(w * dpr), std::round(h * dpr), yUpFb, 0.f);
          writeVec4(ubo.cornerClip, opts.corners.topLeft * dpr, opts.corners.topRight * dpr,
                    opts.corners.bottomRight * dpr, opts.corners.bottomLeft * dpr);
          writeVec4(ubo.time, time, std::clamp(layer.speed, 0.02f, 5.f),
                    std::max(0.5f, ev.size), std::clamp(ev.glow, 0.f, 2.f));
          writeVec4(ubo.paramsA, std::max(0.02f, layer.spread),
                    std::max(0.1f, layer.density), std::max(0.05f, ev.scale), reachScale);
          writeVec4(ubo.paramsB, ev.offsetX, ev.offsetY, float(int(layer.motion)),
                    float(int(layer.shape)));
          writeVec4(ubo.react, float(int(layer.reaction)), std::max(12.f, layer.radius),
                    std::max(0.f, layer.strength), 1.f);
          writeVec4(ubo.bezier01, ev.bezierPoints[0] / 100.f, ev.bezierPoints[1] / 100.f,
                    ev.bezierPoints[2] / 100.f, ev.bezierPoints[3] / 100.f);
          writeVec4(ubo.bezier23, ev.bezierPoints[4] / 100.f, ev.bezierPoints[5] / 100.f,
                    ev.bezierPoints[6] / 100.f, ev.bezierPoints[7] / 100.f);
          writeColor4(ubo.colorStart, Color::rgb(layer.colorStart),
                      std::clamp(ev.opacity, 0.f, 1.f));
          writeColor4(ubo.colorEnd, Color::rgb(layer.colorEnd), float(int(layer.shape)));
          std::memcpy(ubo.trail, trailData.data(), sizeof(ubo.trail));

          const quint32 uboOff = partSlotIdx++ * partStride_;
          u->updateDynamicBuffer(partUboBuf_.get(), uboOff, sizeof(CustomParticleUbo), &ubo);
          pushCmd(ensurePipeline(ProgramKind::CustomParticle, blendForPremul(layer.blend),
                                 rpDesc, sampleCount),
                  partSrb_.get(), uboOff, quint32(particlesOffset_), quint32(count * 6));
          remainingParticles = (std::max)(0, remainingParticles - count);
          break;
        }
        case LayerType::Nebula:
        case LayerType::Tide:
        case LayerType::Aurora:
        case LayerType::Orbit:
        case LayerType::Bokeh:
        case LayerType::Contours: {
          Mode subMode = Mode::Nebula;
          if (layer.type == LayerType::Tide) subMode = Mode::Tide;
          else if (layer.type == LayerType::Aurora) subMode = Mode::Aurora;
          else if (layer.type == LayerType::Orbit) subMode = Mode::Orbit;
          else if (layer.type == LayerType::Bokeh) subMode = Mode::Bokeh;
          else if (layer.type == LayerType::Contours) subMode = Mode::Contours;
          const bool allowReact = (layer.reaction != PointerReaction::None);
          const float reactStr = allowReact ? std::clamp(layer.strength, 0.f, 2.f) : 0.f;
          Frame subFrame = effFrame;
          subFrame.mode = subMode;
          subFrame.influence = allowReact ? (effFrame.influence * reactStr) : 0.f;
          std::array<float, Motion::kMaxTrailPoints * 4> layerTrail{};
          if (allowReact) {
            layerTrail = trailData;
            for (int ti = 0; ti < Motion::kMaxTrailPoints; ++ti)
              layerTrail[size_t(ti) * 4 + 3] *= reactStr;
          }
          const float layerReachScale =
              reachScale * std::clamp(layer.radius / 156.f, 0.25f, 3.f);
          const Palette subPal =
              Palette::resolve(custom_.bgColor, Color::rgb(layer.colorStart));
          const int exactParticles = computeLayerParticleCount(
              subMode, effFrame.scene, effFrame.mobile, scale, ev.scale,
              layer.count, remainingParticles);
          const float subStrength = std::clamp(ev.opacity, 0.f, 1.f) * intensity;
          const float subScale = std::clamp(ev.scale, 0.1f, 2.f) * scale;
          const int drawn = stageCorePass(
              subFrame, subPal, time * std::clamp(layer.speed, 0.05f, 5.f),
              layerReachScale, subScale, subStrength, layerTrail.data(), true,
              exactParticles, true, layer.blend, nullptr, true,
              Color::rgb(layer.colorStart), Color::rgb(layer.colorEnd),
              float(int(layer.reaction)));
          remainingParticles = (std::max)(0, remainingParticles - drawn);
          break;
        }
        }
      }
    } else
#endif
    {
      stageCorePass(effFrame, palette, time, reachScale, scale, effStrength,
                    trailData.data(), false, -1, false, BlendMode::Normal, texSlot);
    }

    const QSize pxSize = rt->pixelSize();
    cb->beginPass(rt, QColor(0, 0, 0, 0), {1.0f, 0}, u);
    cb->setViewport(QRhiViewport(0.f, 0.f, float(pxSize.width()), float(pxSize.height())));
    const QRhiCommandBuffer::VertexInput vtxBinding(vbuf_.get(), 0);
    for (size_t i = 0; i < cmdCount; ++i) {
      const auto &cmd = cmds[i];
      cb->setGraphicsPipeline(cmd.pipeline);
      const QRhiCommandBuffer::DynamicOffset dynOff(0, cmd.uboOffset);
      cb->setShaderResources(cmd.srb, 1, &dynOff);
      cb->setVertexInput(0, 1, &vtxBinding);
      cb->draw(cmd.vertexCount, 1, cmd.firstVertex, 0);
    }
    cb->endPass();
  }

private:
  std::vector<Vertex> pendingMeshVertices_;
};

} // namespace Cohavora::Effects

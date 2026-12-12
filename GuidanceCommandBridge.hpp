#pragma once

// clang-format off
/* === MODULE MANIFEST V2 ===
module_description: 把 guidance_light 观测映射成 VISION 指令并发布到 shared_command
depends:
  - verdancy-org/GuidanceLightTypes
=== END MANIFEST === */
// clang-format on

#include <atomic>
#include <cstdint>

#include "GuidanceLightTypes.hpp"
#include "libxr.hpp"

/// @brief Map `guidance_light` observations onto `shared_command`.
///
/// 这一层只做映射：观测里的矩形在**采集帧像素**里，指令要的是以画面中心为原点的归一化
/// 误差。谁生产观测、谁消费指令都与它无关，所以它是一段可替换的图边，而不是藏在 `main`
/// 里的接线。
/// This is mapping only: the observation's rectangle is in captured-frame pixels, while
/// the command carries a normalized error around the frame centre.  Who produces the
/// observation and who consumes the command is not its business, so it belongs to the
/// module graph instead of hiding in `main`.
class GuidanceCommandBridge final
{
 public:
  struct Config
  {
    /// Source frame size the detection rectangle is expressed in.
    ///
    /// 这是 VPSS 工作图的尺寸，也就是传感器读出窗口（640x320）。它必须和
    /// `CVICamera::working_*` 一致：框在这个坐标系里，归一化误差也由它除。
    /// This is the VPSS working image, i.e. the sensor readout window (640x320).
    /// It must match `CVICamera::working_*`: the box is expressed here and the
    /// normalized error divides by it.
    int source_width{640};
    int source_height{320};
    /// 相机相对车体的安装角，单位度：把图像顺时针转这么多度即"正装"。
    ///
    /// 换安装角度不用改算法，改这个数就行；0/90/180/270 以外的值没有意义，构造时
    /// 会被断言拦下。
    /// Camera mounting angle in degrees relative to the body: rotating the image
    /// clockwise by this much makes it upright.  A different mount needs a different
    /// number here, not a different algorithm.
    int rotation_deg{0};
  };

  using TopicConfig = Guidance::TopicConfig;

  explicit GuidanceCommandBridge(
      Config config,
      TopicConfig detection = {GUIDANCE_LIGHT_TOPIC, GUIDANCE_LIGHT_DOMAIN},
      TopicConfig command = {GUIDANCE_COMMAND_TOPIC, GUIDANCE_LIGHT_DOMAIN})
      : config_(config),
        detection_domain_(detection.domain),
        detection_topic_(LibXR::Topic::FindOrCreate<GuidanceLightObservation>(
            detection.name, &detection_domain_)),
        command_domain_(command.domain),
        command_topic_(LibXR::Topic::FindOrCreate<GuidanceCommand>(command.name,
                                                                   &command_domain_))
  {
    ASSERT(config_.source_width > 0 && config_.source_height > 0);
    // 只有直角安装才有定义；写成 45 之类的值多半是笔误，别让它悄悄变成"不转"。
    // Only quarter turns are defined; anything else is almost certainly a typo and
    // must not quietly behave like "no rotation".
    ASSERT(config_.rotation_deg == 0 || config_.rotation_deg == 90 ||
           config_.rotation_deg == 180 || config_.rotation_deg == 270);
    callback_ = LibXR::Topic::Callback::Create(OnDetection, this);
    detection_topic_.RegisterCallback(callback_);
  }

  GuidanceCommandBridge(const GuidanceCommandBridge&) = delete;
  GuidanceCommandBridge& operator=(const GuidanceCommandBridge&) = delete;

  void OnMonitor()
  {
    XR_LOG_INFO("[guidance-command] %llu commands\n",
                static_cast<unsigned long long>(published_.load()));
  }

 private:
  static void OnDetection(
      bool in_isr, GuidanceCommandBridge* self,
      const LibXR::Topic::MessageView<GuidanceLightObservation>& message)
  {
    if (in_isr || message.data == nullptr)
    {
      return;
    }
    GuidanceCommand command = MakeVisionCommand(
        *message.data,
        static_cast<std::uint16_t>(
            self->seq_.fetch_add(1u, std::memory_order_relaxed) + 1u),
        self->config_.source_width, self->config_.source_height,
        self->config_.rotation_deg);
    self->command_topic_.Publish(command);
    self->published_.fetch_add(1u, std::memory_order_relaxed);
  }

  Config config_;
  LibXR::Topic::Domain detection_domain_;
  LibXR::Topic detection_topic_;
  LibXR::Topic::Domain command_domain_;
  LibXR::Topic command_topic_;
  LibXR::Topic::Callback callback_{};
  std::atomic<std::uint16_t> seq_{0};
  std::atomic<std::uint64_t> published_{0u};
};

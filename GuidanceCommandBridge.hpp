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
  using TopicConfig = Guidance::TopicConfig;

  explicit GuidanceCommandBridge(TopicConfig detection = {GUIDANCE_LIGHT_TOPIC,
                                                          GUIDANCE_LIGHT_DOMAIN},
                                 TopicConfig command = {GUIDANCE_COMMAND_TOPIC,
                                                        GUIDANCE_LIGHT_DOMAIN})
      : detection_domain_(detection.domain),
        detection_topic_(LibXR::Topic::FindOrCreate<GuidanceLightObservation>(
            detection.name, &detection_domain_)),
        command_domain_(command.domain),
        command_topic_(
            LibXR::Topic::FindOrCreate<GuidanceCommand>(command.name, &command_domain_))
  {
    callback_ = LibXR::Topic::Callback::Create(OnDetection, this);
    detection_topic_.RegisterCallback(callback_);
  }

  GuidanceCommandBridge(const GuidanceCommandBridge&) = delete;
  GuidanceCommandBridge& operator=(const GuidanceCommandBridge&) = delete;

  void OnMonitor()
  {
    XR_LOG_INFO("[guidance-command] %llu commands, %llu rejected\n",
                static_cast<unsigned long long>(published_.load()),
                static_cast<unsigned long long>(rejected_.load()));
  }

 private:
  static void OnDetection(
      bool in_isr, GuidanceCommandBridge* self,
      const LibXR::Topic::MessageView<GuidanceLightObservation>& message)
  {
    if (in_isr || message.data == nullptr)
    {
      if (self != nullptr)
      {
        self->rejected_.fetch_add(1u, std::memory_order_relaxed);
      }
      return;
    }
    auto command = TryMakeVisionCommand(
        *message.data,
        static_cast<std::uint16_t>(self->seq_.fetch_add(1u, std::memory_order_relaxed) +
                                   1u));
    if (!command)
    {
      self->rejected_.fetch_add(1u, std::memory_order_relaxed);
      return;
    }
    self->command_topic_.Publish(*command);
    self->published_.fetch_add(1u, std::memory_order_relaxed);
  }

  LibXR::Topic::Domain detection_domain_;
  LibXR::Topic detection_topic_;
  LibXR::Topic::Domain command_domain_;
  LibXR::Topic command_topic_;
  LibXR::Topic::Callback callback_{};
  std::atomic<std::uint16_t> seq_{0};
  std::atomic<std::uint64_t> published_{0u};
  std::atomic<std::uint64_t> rejected_{0u};
};

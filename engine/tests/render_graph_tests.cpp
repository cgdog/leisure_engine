#include <leisure/render/post_process_history.h>
#include <leisure/render/post_processing.h>
#include <leisure/render/render_graph.h>
#include <leisure/rhi/rhi_command_buffer.h>
#include <leisure/rhi/rhi_device.h>

#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

namespace leisure {
namespace {

using PassSetup = std::function<void(RenderGraphPassBuilder &)>;

constexpr TextureHandle TestTextureHandle(uint32_t index) {
  return TextureHandle::FromParts(index, 1);
}

constexpr BufferHandle TestBufferHandle(uint32_t index) {
  return BufferHandle::FromParts(index, 1);
}

void AddTrackedPass(RenderGraph *graph, const std::string &name,
                    std::vector<std::string> *executed, PassSetup setup = {}) {
  graph->AddPass(
      name,
      [setup = std::move(setup)](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        if (setup) {
          setup(builder);
        }
      },
      [name, executed](const RenderGraphContext &) {
        executed->push_back(name);
        return true;
      });
}

class RecordingCommandBuffer final : public IRHICommandBuffer {
public:
  RHIBackend GetBackend() const noexcept override {
    return RHIBackend::Vulkan;
  }

  explicit RecordingCommandBuffer(std::vector<std::string> *events)
      : events_(events) {}

  bool Begin(const RHICommandBufferBeginInfo &) override { return true; }
  RHICommandBufferLevel GetLevel() const override {
    return RHICommandBufferLevel::Primary;
  }
  bool End() override { return true; }
  bool Clear(const float[4]) override { return true; }
  bool BeginDebugLabel(std::string_view label) override {
    if (events_) {
      events_->push_back("begin:" + std::string(label));
    }
    return true;
  }
  bool EndDebugLabel() override {
    if (events_) {
      events_->push_back("end");
    }
    return true;
  }
  bool BeginSwapchainRendering(IRHISwapchain *, uint32_t, const float[4], bool,
                               RHIRenderingContents) override {
    return true;
  }
  bool BeginSwapchainRendering(IRHISwapchain *, uint32_t,
                               const RHIAttachmentOps &, bool,
                               const RHIAttachmentOps &,
                               RHIRenderingContents) override {
    return true;
  }
  bool EndSwapchainRendering(IRHISwapchain *, uint32_t) override {
    return true;
  }
  bool ExecuteSecondaryCommandBuffers(
      const std::vector<IRHICommandBuffer *> &) override {
    return true;
  }
  void SetSwapchainDepthAttachment(IRHISwapchain *, bool) override {}
  bool BindPipeline(IRHIPipeline *) override { return true; }
  bool BindVertexBuffer(uint32_t, IRHIBuffer *, uint64_t) override {
    return true;
  }
  bool BindIndexBuffer(IRHIBuffer *, uint64_t) override { return true; }
  bool SetViewport(float, float, float, float, float, float) override {
    return true;
  }
  bool SetScissor(int32_t, int32_t, uint32_t, uint32_t) override {
    return true;
  }
  bool SetTransientShaderData(IRHIPipeline *, uint32_t, uint32_t, uint32_t,
                              const void *) override {
    return true;
  }
  bool Draw(uint32_t, uint32_t, uint32_t, uint32_t) override { return true; }
  bool DrawIndexed(uint32_t, uint32_t, uint32_t, int32_t, uint32_t) override {
    return true;
  }
  bool BindBindGroup(IRHIPipeline *, IRHIBindGroup *, uint32_t) override {
    return true;
  }
  bool Dispatch(uint32_t, uint32_t, uint32_t) override { return true; }
  bool ComputeMemoryBarrier() override { return true; }
  bool ResourceBarrier(const std::vector<RHITextureBarrier> &,
                       const std::vector<RHIBufferBarrier> &,
                       const std::vector<RHIBackbufferBarrier> &) override {
    return true;
  }
  bool ResetTimestampQueries(IRHITimestampQueryPool *, uint32_t first_query,
                             uint32_t query_count) override {
    if (events_) {
      events_->push_back("reset-timestamps:" + std::to_string(first_query) +
                         ":" + std::to_string(query_count));
    }
    return true;
  }
  bool WriteTimestamp(IRHITimestampQueryPool *, uint32_t query_index) override {
    if (events_) {
      events_->push_back("timestamp:" + std::to_string(query_index));
    }
    return true;
  }
  bool ResolveTimestampQueries(IRHITimestampQueryPool *, uint32_t first_query,
                               uint32_t query_count) override {
    if (events_) {
      events_->push_back("resolve-timestamps:" +
                         std::to_string(first_query) + ":" +
                         std::to_string(query_count));
    }
    return true;
  }
  bool BeginDepthRendering(IRHITexture *, uint32_t, uint32_t, uint32_t,
                            float, RHIRenderingContents) override {
    return true;
  }
  bool BeginDepthRendering(IRHITexture *, uint32_t, uint32_t, uint32_t,
                            const RHIAttachmentOps &,
                            RHIRenderingContents) override {
    return true;
  }
  bool EndDepthRendering(IRHITexture *, uint32_t) override { return true; }
  bool BeginTextureRendering(IRHITexture *, IRHITexture *, uint32_t, uint32_t,
                              const float[4], float,
                              RHIRenderingContents) override {
    return true;
  }
  bool BeginTextureRendering(IRHITexture *, IRHITexture *, uint32_t, uint32_t,
                              const RHIAttachmentOps &,
                              const RHIAttachmentOps &,
                              RHIRenderingContents) override {
    return true;
  }
  bool BeginTextureRendering(const std::vector<IRHITexture *> &, IRHITexture *,
                              uint32_t, uint32_t, const float[4],
                              float, RHIRenderingContents) override {
    return true;
  }
  bool BeginTextureRendering(const std::vector<IRHITexture *> &, IRHITexture *,
                              uint32_t, uint32_t, const RHIAttachmentOps &,
                              const RHIAttachmentOps &,
                              RHIRenderingContents) override {
    return true;
  }
  bool EndTextureRendering(IRHITexture *, IRHITexture *) override {
    return true;
  }
  bool EndTextureRendering(const std::vector<IRHITexture *> &,
                           IRHITexture *) override {
    return true;
  }
  void Reset() override {}

private:
  std::vector<std::string> *events_ = nullptr;
};

class FakeTimestampQueryPool final : public IRHITimestampQueryPool {
public:
  RHIBackend GetBackend() const noexcept override {
    return RHIBackend::Vulkan;
  }

  explicit FakeTimestampQueryPool(uint32_t query_count)
      : query_count_(query_count) {}

  uint32_t GetQueryCount() const override { return query_count_; }
  double GetTimestampPeriodNanoseconds() const override { return 1.0; }
  bool GetResults(std::vector<uint64_t> *out_ticks, uint32_t first_query = 0,
                  uint32_t query_count = 0) override {
    if (!out_ticks || first_query >= query_count_) {
      return false;
    }
    const uint32_t resolved_count =
        query_count == 0 ? query_count_ - first_query : query_count;
    if (resolved_count == 0 || first_query + resolved_count > query_count_) {
      return false;
    }
    out_ticks->clear();
    out_ticks->reserve(resolved_count);
    for (uint32_t i = 0; i < resolved_count; ++i) {
      out_ticks->push_back(first_query + i);
    }
    return true;
  }

private:
  uint32_t query_count_ = 0;
};

} // namespace

TEST(RenderGraphOptionalCapture, RecoversBeforeRecordingAndKeepsUnrelatedOutputs) {
  RenderGraph graph;
  const auto optional = graph.CreateTexture({.width = 9, .height = 9});
  const auto required = graph.CreateTexture({.width = 3, .height = 3});
  int recorded_required = 0, recorded_capture = 0, unreleased = 0, failed = 0;
  graph.AddPass(
      "ordinary",
      [&](RenderGraphPassBuilder &b) {
        b.SetSideEffect();
        b.WriteColor(required, RenderGraphAttachmentOps::DontCareStore());
      },
      [&](const RenderGraphContext &) {
        ++recorded_required;
        return true;
      });
  graph.AddPass(
      "shutter",
      [&](RenderGraphPassBuilder &b) {
        b.SetOptionalSideEffect();
        b.WriteColor(optional, RenderGraphAttachmentOps::DontCareStore());
      },
      [&](const RenderGraphContext &) {
        ++recorded_capture;
        return true;
      });
  ASSERT_TRUE(graph.Execute({.allocate_transient_texture =
                                 [&](const RenderTextureDesc &desc, uint32_t index) {
                                   if (desc.width == 9) {
                                     ++failed;
                                     return INVALID_TEXTURE;
                                   }
                                   ++unreleased;
                                   return TestTextureHandle(100 + index);
                                 },
                             .release_transient_texture = [&](TextureHandle) { --unreleased; }}));
  EXPECT_EQ(failed, 1);
  EXPECT_EQ(unreleased, 1);
  EXPECT_EQ(recorded_required, 1);
  EXPECT_EQ(recorded_capture, 0);
}

TEST(RenderGraphOptionalCapture, DoesNotReplayAfterPassRecordingFailed) {
  RenderGraph graph;
  int attempts = 0;
  graph.AddPass(
      "failed recording", [](RenderGraphPassBuilder &b) { b.SetOptionalSideEffect(); },
      [&](const RenderGraphContext &) {
        ++attempts;
        return false;
      });
  EXPECT_FALSE(graph.Execute({}));
  EXPECT_EQ(attempts, 1);
}

TEST(RenderGraphTest, ExecutePreservesStableOrderForIndependentPasses) {
  RenderGraph graph;
  std::vector<std::string> executed;

  AddTrackedPass(&graph, "first", &executed);
  AddTrackedPass(&graph, "second", &executed);
  AddTrackedPass(&graph, "third", &executed);

  EXPECT_TRUE(graph.Execute({}));
  EXPECT_EQ(executed, (std::vector<std::string>{"first", "second", "third"}));
}

TEST(RenderGraphTest, ExecuteHonorsWriterBeforeLaterReader) {
  constexpr TextureHandle kColor = TestTextureHandle(42);
  RenderGraph graph;
  std::vector<std::string> executed;

  AddTrackedPass(
      &graph, "write color", &executed,
      [kColor](RenderGraphPassBuilder &builder) { builder.WriteColor(kColor); });
  AddTrackedPass(&graph, "independent", &executed);
  AddTrackedPass(&graph, "read color", &executed,
                 [kColor](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(kColor);
                 });

  EXPECT_TRUE(graph.Execute({}));
  EXPECT_EQ(executed, (std::vector<std::string>{"write color", "independent",
                                                "read color"}));
}

TEST(RenderGraphTest, CompileReportsPassOrderAndTextureLifetimeSpans) {
  constexpr TextureHandle kColor = TestTextureHandle(42);
  RenderGraph graph;
  std::vector<std::string> executed;

  AddTrackedPass(
      &graph, "write color", &executed,
      [kColor](RenderGraphPassBuilder &builder) { builder.WriteColor(kColor); });
  AddTrackedPass(&graph, "independent", &executed);
  AddTrackedPass(&graph, "read color", &executed,
                 [kColor](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(kColor);
                 });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.passes.size(), 3u);
  EXPECT_EQ(compiled.passes[0].name, "write color");
  EXPECT_EQ(compiled.passes[0].profiling_label, "write color");
  EXPECT_EQ(compiled.passes[0].pass_index, 0u);
  EXPECT_EQ(compiled.passes[1].name, "independent");
  EXPECT_EQ(compiled.passes[1].profiling_label, "independent");
  EXPECT_EQ(compiled.passes[1].pass_index, 1u);
  EXPECT_EQ(compiled.passes[2].name, "read color");
  EXPECT_EQ(compiled.passes[2].profiling_label, "read color");
  EXPECT_EQ(compiled.passes[2].pass_index, 2u);

  ASSERT_EQ(compiled.resource_lifetimes.size(), 1u);
  const RenderGraphResourceLifetime &lifetime =
      compiled.resource_lifetimes.front();
  EXPECT_EQ(lifetime.resource, RenderGraphResource::Texture(kColor));
  EXPECT_EQ(lifetime.first_use_order, 0u);
  EXPECT_EQ(lifetime.last_use_order, 2u);
  EXPECT_EQ(lifetime.write_count, 1u);
  EXPECT_EQ(lifetime.read_count, 1u);
  EXPECT_EQ(lifetime.initial_state, RenderGraphResourceState::ColorAttachment);
  EXPECT_EQ(lifetime.final_state, RenderGraphResourceState::SampledTextureRead);

  ASSERT_EQ(compiled.resource_transitions.size(), 1u);
  const RenderGraphResourceTransition &transition =
      compiled.resource_transitions.front();
  EXPECT_EQ(transition.resource, RenderGraphResource::Texture(kColor));
  EXPECT_EQ(transition.from_order, 0u);
  EXPECT_EQ(transition.to_order, 2u);
  EXPECT_EQ(transition.before_access,
            RenderGraphTextureAccess::ColorAttachment);
  EXPECT_EQ(transition.after_access, RenderGraphTextureAccess::SampledRead);

  ASSERT_EQ(compiled.resource_barriers.size(), 1u);
  const RenderGraphResourceBarrier &barrier =
      compiled.resource_barriers.front();
  EXPECT_EQ(barrier.resource, RenderGraphResource::Texture(kColor));
  EXPECT_EQ(barrier.from_order, 0u);
  EXPECT_EQ(barrier.to_order, 2u);
  EXPECT_EQ(barrier.before_state, RenderGraphResourceState::ColorAttachment);
  EXPECT_EQ(barrier.after_state, RenderGraphResourceState::SampledTextureRead);
}

TEST(RenderGraphTest, CompileAndExecuteExposeProfilingLabels) {
  RenderGraph graph;
  std::vector<std::string> observed_labels;

  graph.AddPass(
      "shadow graph pass",
      [](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.SetProfilingLabel("Shadow/CSM Depth");
      },
      [&observed_labels](const RenderGraphContext &context) {
        observed_labels.push_back(context.profiling_label);
        return true;
      });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.passes.size(), 1u);
  EXPECT_EQ(compiled.passes[0].name, "shadow graph pass");
  EXPECT_EQ(compiled.passes[0].profiling_label, "Shadow/CSM Depth");
  EXPECT_NE(compiled.DebugDump().find("profiling_label=\"Shadow/CSM Depth\""),
            std::string::npos);

  EXPECT_TRUE(graph.Execute({}));
  EXPECT_EQ(observed_labels, (std::vector<std::string>{"Shadow/CSM Depth"}));
}

TEST(RenderGraphTest, ExecuteRecordsProfileSamplesWithLabels) {
  constexpr TextureHandle kColor = TestTextureHandle(42);
  RenderGraph graph;
  std::vector<RenderGraphProfileSample> samples;

  graph.AddPass(
      "gbuffer pass",
      [kColor](RenderGraphPassBuilder &builder) {
        builder.SetProfilingLabel("Render/GBuffer");
        builder.WriteColor(kColor);
      },
      [](const RenderGraphContext &) { return true; });
  graph.AddPass(
      "lighting pass",
      [kColor](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.SetProfilingLabel("Render/Lighting");
        builder.ReadSampledTexture(kColor);
      },
      [](const RenderGraphContext &) { return true; });

  EXPECT_TRUE(graph.Execute({
      .record_profile_sample =
          [&samples](const RenderGraphProfileSample &sample) {
            samples.push_back(sample);
          },
  }));

  ASSERT_EQ(samples.size(), 2u);
  EXPECT_EQ(samples[0].pass_name, "gbuffer pass");
  EXPECT_EQ(samples[0].profiling_label, "Render/GBuffer");
  EXPECT_EQ(samples[0].pass_order, 0u);
  EXPECT_EQ(samples[0].pass_index, 0u);
  EXPECT_GE(samples[0].cpu_time_ms, 0.0);
  EXPECT_EQ(samples[1].pass_name, "lighting pass");
  EXPECT_EQ(samples[1].profiling_label, "Render/Lighting");
  EXPECT_EQ(samples[1].pass_order, 1u);
  EXPECT_EQ(samples[1].pass_index, 1u);
  EXPECT_GE(samples[1].cpu_time_ms, 0.0);
}

TEST(RenderGraphTest, ExecuteRecordsProfileSampleForFailedPass) {
  RenderGraph graph;
  std::vector<RenderGraphProfileSample> samples;

  graph.AddPass(
      "failing pass",
      [](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.SetProfilingLabel("Diagnostics/FailingPass");
      },
      [](const RenderGraphContext &) { return false; });

  EXPECT_FALSE(graph.Execute({
      .record_profile_sample =
          [&samples](const RenderGraphProfileSample &sample) {
            samples.push_back(sample);
          },
  }));

  ASSERT_EQ(samples.size(), 1u);
  EXPECT_EQ(samples[0].pass_name, "failing pass");
  EXPECT_EQ(samples[0].profiling_label, "Diagnostics/FailingPass");
  EXPECT_EQ(samples[0].pass_order, 0u);
  EXPECT_EQ(samples[0].pass_index, 0u);
  EXPECT_GE(samples[0].cpu_time_ms, 0.0);
}

TEST(RenderGraphTest, ExecuteWrapsPassesInDebugLabels) {
  RenderGraph graph;
  std::vector<std::string> events;
  RecordingCommandBuffer command_buffer(&events);

  graph.AddPass(
      "shadow pass",
      [](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.SetProfilingLabel("GPU/Shadow");
      },
      [&events](const RenderGraphContext &) {
        events.push_back("execute:shadow");
        return true;
      });
  graph.AddPass(
      "lighting pass",
      [](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.SetProfilingLabel("GPU/Lighting");
      },
      [&events](const RenderGraphContext &) {
        events.push_back("execute:lighting");
        return true;
      });

  EXPECT_TRUE(graph.Execute({.command_buffer = &command_buffer}));

  EXPECT_EQ(events, (std::vector<std::string>{
                        "begin:GPU/Shadow", "execute:shadow", "end",
                        "begin:GPU/Lighting", "execute:lighting", "end"}));
}

TEST(RenderGraphTest, ExecuteClosesDebugLabelForFailedPass) {
  RenderGraph graph;
  std::vector<std::string> events;
  RecordingCommandBuffer command_buffer(&events);

  graph.AddPass(
      "failing pass",
      [](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.SetProfilingLabel("GPU/Failing");
      },
      [&events](const RenderGraphContext &) {
        events.push_back("execute:failing");
        return false;
      });

  EXPECT_FALSE(graph.Execute({.command_buffer = &command_buffer}));

  EXPECT_EQ(events, (std::vector<std::string>{"begin:GPU/Failing",
                                              "execute:failing", "end"}));
}

TEST(RenderGraphTest, ExecuteWritesGpuTimestampQueriesAroundPasses) {
  RenderGraph graph;
  std::vector<std::string> events;
  std::vector<RenderGraphGpuTimestampSample> samples;
  RecordingCommandBuffer command_buffer(&events);
  FakeTimestampQueryPool query_pool(4);

  graph.AddPass(
      "shadow pass",
      [](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.SetProfilingLabel("GPU/Shadow");
      },
      [&events](const RenderGraphContext &) {
        events.push_back("execute:shadow");
        return true;
      });
  graph.AddPass(
      "lighting pass",
      [](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.SetProfilingLabel("GPU/Lighting");
      },
      [&events](const RenderGraphContext &) {
        events.push_back("execute:lighting");
        return true;
      });

  EXPECT_TRUE(graph.Execute({
      .command_buffer = &command_buffer,
      .timestamp_query_pool = &query_pool,
      .record_gpu_timestamp_sample =
          [&samples](const RenderGraphGpuTimestampSample &sample) {
            samples.push_back(sample);
          },
  }));

  EXPECT_EQ(events,
            (std::vector<std::string>{
                "reset-timestamps:0:4", "begin:GPU/Shadow", "timestamp:0",
                "execute:shadow", "timestamp:1", "end", "begin:GPU/Lighting",
                "timestamp:2", "execute:lighting", "timestamp:3", "end",
                "resolve-timestamps:0:4"}));
  ASSERT_EQ(samples.size(), 2u);
  EXPECT_EQ(samples[0].pass_name, "shadow pass");
  EXPECT_EQ(samples[0].profiling_label, "GPU/Shadow");
  EXPECT_EQ(samples[0].pass_order, 0u);
  EXPECT_EQ(samples[0].pass_index, 0u);
  EXPECT_EQ(samples[0].begin_query_index, 0u);
  EXPECT_EQ(samples[0].end_query_index, 1u);
  EXPECT_EQ(samples[1].pass_name, "lighting pass");
  EXPECT_EQ(samples[1].profiling_label, "GPU/Lighting");
  EXPECT_EQ(samples[1].pass_order, 1u);
  EXPECT_EQ(samples[1].pass_index, 1u);
  EXPECT_EQ(samples[1].begin_query_index, 2u);
  EXPECT_EQ(samples[1].end_query_index, 3u);
}

TEST(RenderGraphTest, ExecuteRecordsGpuTimestampSampleForFailedPass) {
  RenderGraph graph;
  std::vector<std::string> events;
  std::vector<RenderGraphGpuTimestampSample> samples;
  RecordingCommandBuffer command_buffer(&events);
  FakeTimestampQueryPool query_pool(2);

  graph.AddPass(
      "failing pass",
      [](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.SetProfilingLabel("GPU/Failing");
      },
      [&events](const RenderGraphContext &) {
        events.push_back("execute:failing");
        return false;
      });

  EXPECT_FALSE(graph.Execute({
      .command_buffer = &command_buffer,
      .timestamp_query_pool = &query_pool,
      .record_gpu_timestamp_sample =
          [&samples](const RenderGraphGpuTimestampSample &sample) {
            samples.push_back(sample);
          },
  }));

  EXPECT_EQ(events, (std::vector<std::string>{"reset-timestamps:0:2",
                                              "begin:GPU/Failing",
                                              "timestamp:0", "execute:failing",
                                              "timestamp:1", "end"}));
  ASSERT_EQ(samples.size(), 1u);
  EXPECT_EQ(samples[0].pass_name, "failing pass");
  EXPECT_EQ(samples[0].profiling_label, "GPU/Failing");
  EXPECT_EQ(samples[0].begin_query_index, 0u);
  EXPECT_EQ(samples[0].end_query_index, 1u);
}

TEST(RenderGraphTest, CompileReportsTransientTextureDescriptorAndLifetime) {
  RenderGraph graph;
  std::vector<std::string> executed;

  RenderTextureDesc desc;
  desc.width = 640;
  desc.height = 360;
  desc.format = RHIFormat::R8G8B8A8_UNORM;
  desc.sampled = true;
  desc.filter = RHISamplerFilter::Nearest;
  desc.address_mode = RHISamplerAddressMode::Repeat;

  RenderGraphTextureHandle color = graph.CreateTexture(desc);
  const RenderGraphTextureHandle declaration = color;
  ASSERT_TRUE(color.IsValid());

  AddTrackedPass(&graph, "write transient", &executed,
                 [&color](RenderGraphPassBuilder &builder) {
                   color = builder.WriteColor(color).texture;
                 });
  AddTrackedPass(&graph, "read transient", &executed,
                 [color](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(color);
                 });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.transient_textures.size(), 1u);
  const RenderGraphTransientTexture &transient =
      compiled.transient_textures.front();
  EXPECT_EQ(transient.handle, declaration);
  EXPECT_EQ(transient.resource,
            RenderGraphResource::TransientTexture(declaration));
  EXPECT_EQ(transient.desc.width, 640u);
  EXPECT_EQ(transient.desc.height, 360u);
  EXPECT_EQ(transient.desc.format, RHIFormat::R8G8B8A8_UNORM);
  EXPECT_TRUE(transient.desc.sampled);
  EXPECT_EQ(transient.desc.filter, RHISamplerFilter::Nearest);
  EXPECT_EQ(transient.desc.address_mode, RHISamplerAddressMode::Repeat);
  EXPECT_TRUE(compiled.imported_textures.empty());

  ASSERT_EQ(compiled.resource_lifetimes.size(), 1u);
  const RenderGraphResourceLifetime &lifetime =
      compiled.resource_lifetimes.front();
  EXPECT_EQ(lifetime.resource, RenderGraphResource::TransientTexture(color));
  EXPECT_EQ(lifetime.first_use_order, 0u);
  EXPECT_EQ(lifetime.last_use_order, 1u);
  EXPECT_EQ(lifetime.write_count, 1u);
  EXPECT_EQ(lifetime.read_count, 1u);
  EXPECT_EQ(lifetime.initial_state, RenderGraphResourceState::ColorAttachment);
  EXPECT_EQ(lifetime.final_state, RenderGraphResourceState::SampledTextureRead);

  ASSERT_EQ(compiled.resource_transitions.size(), 1u);
  EXPECT_EQ(compiled.resource_transitions.front().resource,
            RenderGraphResource::TransientTexture(color));
  EXPECT_EQ(compiled.resource_transitions.front().before_access,
            RenderGraphTextureAccess::ColorAttachment);
  EXPECT_EQ(compiled.resource_transitions.front().after_access,
            RenderGraphTextureAccess::SampledRead);

  ASSERT_EQ(compiled.resource_barriers.size(), 1u);
  EXPECT_EQ(compiled.resource_barriers.front().resource,
            RenderGraphResource::TransientTexture(color));
  EXPECT_EQ(compiled.resource_barriers.front().before_state,
            RenderGraphResourceState::ColorAttachment);
  EXPECT_EQ(compiled.resource_barriers.front().after_state,
            RenderGraphResourceState::SampledTextureRead);
}

TEST(RenderGraphTest, CompileReportsImportedTextureUsesOnce) {
  constexpr TextureHandle kColor = TestTextureHandle(42);
  constexpr TextureHandle kHistory = TestTextureHandle(7);
  RenderGraph graph;
  std::vector<std::string> executed;
  RenderTextureDesc history_desc;
  history_desc.width = 128;
  history_desc.height = 64;
  history_desc.format = RHIFormat::R16G16B16A16_SFLOAT;
  history_desc.sampled = true;

  graph.ImportTexture(
      kHistory,
      {
          .texture = history_desc,
          .initial_state = RenderGraphResourceState::SampledTextureRead,
          .final_state = RenderGraphResourceState::SampledTextureRead,
      });

  AddTrackedPass(
      &graph, "write color", &executed,
      [kColor](RenderGraphPassBuilder &builder) { builder.WriteColor(kColor); });
  AddTrackedPass(&graph, "read color", &executed,
                 [kColor](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(kColor);
                 });
  AddTrackedPass(&graph, "read history", &executed,
                 [kHistory](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(kHistory);
                 });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  EXPECT_TRUE(compiled.transient_textures.empty());
  ASSERT_EQ(compiled.imported_textures.size(), 2u);
  EXPECT_EQ(compiled.imported_textures[0].texture, kColor);
  EXPECT_EQ(compiled.imported_textures[0].resource,
            RenderGraphResource::Texture(kColor));
  EXPECT_FALSE(compiled.imported_textures[0].has_desc);
  EXPECT_EQ(compiled.imported_textures[1].texture, kHistory);
  EXPECT_EQ(compiled.imported_textures[1].resource,
            RenderGraphResource::Texture(kHistory));
  EXPECT_TRUE(compiled.imported_textures[1].has_desc);
  EXPECT_EQ(compiled.imported_textures[1].desc.width, 128u);
  EXPECT_EQ(compiled.imported_textures[1].desc.height, 64u);
  EXPECT_EQ(compiled.imported_textures[1].desc.format,
            RHIFormat::R16G16B16A16_SFLOAT);
}

TEST(RenderGraphTest, CompileReportsAttachmentLoadStoreClearOps) {
  RenderGraph graph;
  std::vector<std::string> executed;

  RenderTextureDesc color_desc;
  color_desc.width = 320;
  color_desc.height = 180;
  color_desc.format = RHIFormat::R8G8B8A8_UNORM;
  RenderGraphTextureHandle color = graph.CreateTexture(color_desc);

  RenderTextureDesc depth_desc;
  depth_desc.width = 320;
  depth_desc.height = 180;
  depth_desc.format = RHIFormat::D32_SFLOAT;
  depth_desc.sampled = false;
  RenderGraphTextureHandle depth = graph.CreateTexture(depth_desc);

  RenderGraphAttachmentOps color_ops = RenderGraphAttachmentOps::ClearStore(
      RenderGraphClearValue::Color(0.25f, 0.5f, 0.75f, 1.0f));
  RenderGraphAttachmentOps depth_ops;
  depth_ops.load_op = RenderGraphLoadOp::Clear;
  depth_ops.store_op = RenderGraphStoreOp::DontCare;
  depth_ops.clear_value = RenderGraphClearValue::Depth(0.125f, 3);
  const RenderGraphAttachmentOps backbuffer_ops =
      RenderGraphAttachmentOps::LoadStore();

  AddTrackedPass(&graph, "attachments", &executed,
                 [&color, &depth, color_ops, depth_ops,
                  backbuffer_ops](RenderGraphPassBuilder &builder) {
                   color = builder.WriteColor(color, color_ops).texture;
                   depth = builder.WriteDepth(depth, depth_ops).texture;
                   builder.WriteBackbuffer(backbuffer_ops);
                 });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.attachment_uses.size(), 3u);

  const RenderGraphAttachmentUse &color_use = compiled.attachment_uses[0];
  EXPECT_EQ(color_use.resource, RenderGraphResource::TransientTexture(color));
  EXPECT_EQ(color_use.pass_order, 0u);
  EXPECT_EQ(color_use.pass_index, 0u);
  EXPECT_EQ(color_use.access, RenderGraphTextureAccess::ColorAttachment);
  EXPECT_EQ(color_use.ops.load_op, RenderGraphLoadOp::Clear);
  EXPECT_EQ(color_use.ops.store_op, RenderGraphStoreOp::Store);
  EXPECT_FLOAT_EQ(color_use.ops.clear_value.color[0], 0.25f);
  EXPECT_FLOAT_EQ(color_use.ops.clear_value.color[1], 0.5f);
  EXPECT_FLOAT_EQ(color_use.ops.clear_value.color[2], 0.75f);
  EXPECT_FLOAT_EQ(color_use.ops.clear_value.color[3], 1.0f);

  const RenderGraphAttachmentUse &depth_use = compiled.attachment_uses[1];
  EXPECT_EQ(depth_use.resource, RenderGraphResource::TransientTexture(depth));
  EXPECT_EQ(depth_use.access, RenderGraphTextureAccess::DepthWrite);
  EXPECT_EQ(depth_use.ops.load_op, RenderGraphLoadOp::Clear);
  EXPECT_EQ(depth_use.ops.store_op, RenderGraphStoreOp::DontCare);
  EXPECT_FLOAT_EQ(depth_use.ops.clear_value.depth, 0.125f);
  EXPECT_EQ(depth_use.ops.clear_value.stencil, 3u);

  const RenderGraphAttachmentUse &backbuffer_use = compiled.attachment_uses[2];
  EXPECT_EQ(backbuffer_use.resource, RenderGraphResource::Backbuffer());
  EXPECT_EQ(backbuffer_use.access, RenderGraphTextureAccess::ColorAttachment);
  EXPECT_EQ(backbuffer_use.ops.load_op, RenderGraphLoadOp::Load);
  EXPECT_EQ(backbuffer_use.ops.store_op, RenderGraphStoreOp::Store);
}

TEST(RenderGraphTest, ReadOnlyDepthPreservesVersionAndProducerBeforeLaterWrites) {
  RenderGraph graph;
  RenderTextureDesc desc;desc.width=64;desc.height=64;desc.format=RHIFormat::D32_SFLOAT;
  const auto allocation=graph.CreateTexture(desc);
  RenderGraphTextureView written,read;
  std::vector<std::string> order;
  AddTrackedPass(&graph,"opaque",&order,[&](auto &b){written=b.WriteDepth(allocation,RenderGraphAttachmentOps::ClearDepthStore(1));});
  AddTrackedPass(&graph,"gaussians",&order,[&](auto &b){read=b.ReadDepthAttachment(written);});
  AddTrackedPass(&graph,"transparent",&order,[&](auto &b){b.WriteDepth(read,RenderGraphAttachmentOps::LoadStore());});
  EXPECT_EQ(read.texture,written.texture);
  const auto compiled=graph.Compile();ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.attachment_uses.size(),3u);
  EXPECT_EQ(compiled.attachment_uses[1].access,RenderGraphTextureAccess::DepthRead);
  EXPECT_EQ(compiled.attachment_uses[1].ops.load_op,RenderGraphLoadOp::Load);
  EXPECT_EQ(compiled.attachment_uses[1].ops.store_op,RenderGraphStoreOp::Store);
  EXPECT_TRUE(graph.Execute({}));
  EXPECT_EQ(order,(std::vector<std::string>{"opaque","gaussians","transparent"}));
}

TEST(RenderGraphTest, ExecuteContextExposesCurrentPassAttachmentOps) {
  RenderGraph graph;
  std::vector<RenderGraphLoadOp> observed_loads;
  std::vector<uint32_t> observed_orders;
  constexpr TextureHandle kColor = TestTextureHandle(42);

  graph.AddPass(
      "clear color",
      [kColor](RenderGraphPassBuilder &builder) {
        builder.WriteColor(kColor, RenderGraphAttachmentOps::ClearColorStore(
                                       0.1f, 0.2f, 0.3f, 1.0f));
      },
      [&observed_loads, &observed_orders,
       kColor](const RenderGraphContext &context) {
        const RenderGraphAttachmentOps ops =
            context.GetAttachmentOps(RenderGraphResource::Texture(kColor),
                                     RenderGraphTextureAccess::ColorAttachment);
        observed_loads.push_back(ops.load_op);
        observed_orders.push_back(context.pass_order);
        return true;
      });
  graph.AddPass(
      "load color",
      [kColor](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.WriteColor(kColor, RenderGraphAttachmentOps::LoadStore());
      },
      [&observed_loads, &observed_orders,
       kColor](const RenderGraphContext &context) {
        const RenderGraphAttachmentOps ops =
            context.GetAttachmentOps(RenderGraphResource::Texture(kColor),
                                     RenderGraphTextureAccess::ColorAttachment);
        observed_loads.push_back(ops.load_op);
        observed_orders.push_back(context.pass_order);
        return true;
      });

  EXPECT_TRUE(graph.Execute({}));
  EXPECT_EQ(observed_loads,
            (std::vector<RenderGraphLoadOp>{RenderGraphLoadOp::Clear,
                                            RenderGraphLoadOp::Load}));
  EXPECT_EQ(observed_orders, (std::vector<uint32_t>{0u, 1u}));
}

TEST(RenderGraphTest, CompileReportsTransientBufferDescriptorAndLifetime) {
  RenderGraph graph;
  std::vector<std::string> executed;

  RenderGraphBufferDesc desc;
  desc.size = 4096;
  desc.usage = RHIBufferUsage::Storage | RHIBufferUsage::Uniform;
  RenderGraphBufferHandle buffer = graph.CreateBuffer(desc);
  const RenderGraphBufferHandle declaration = buffer;
  ASSERT_TRUE(buffer.IsValid());

  AddTrackedPass(&graph, "write buffer", &executed,
                 [&buffer](RenderGraphPassBuilder &builder) {
                   buffer = builder.WriteStorageBuffer(buffer).buffer;
                 });
  AddTrackedPass(&graph, "read buffer", &executed,
                 [buffer](RenderGraphPassBuilder &builder) {
                   builder.ReadStorageBuffer(buffer);
                 });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.transient_buffers.size(), 1u);
  const RenderGraphTransientBuffer &transient =
      compiled.transient_buffers.front();
  EXPECT_EQ(transient.handle, declaration);
  EXPECT_EQ(transient.resource,
            RenderGraphResource::TransientBuffer(declaration));
  EXPECT_EQ(transient.desc.size, 4096u);
  EXPECT_EQ(
      static_cast<uint32_t>(transient.desc.usage),
      static_cast<uint32_t>(RHIBufferUsage::Storage | RHIBufferUsage::Uniform));
  EXPECT_TRUE(compiled.imported_buffers.empty());

  ASSERT_EQ(compiled.resource_lifetimes.size(), 1u);
  const RenderGraphResourceLifetime &lifetime =
      compiled.resource_lifetimes.front();
  EXPECT_EQ(lifetime.resource, RenderGraphResource::TransientBuffer(buffer));
  EXPECT_EQ(lifetime.first_use_order, 0u);
  EXPECT_EQ(lifetime.last_use_order, 1u);
  EXPECT_EQ(lifetime.write_count, 1u);
  EXPECT_EQ(lifetime.read_count, 1u);
  EXPECT_EQ(lifetime.initial_state,
            RenderGraphResourceState::StorageBufferWrite);
  EXPECT_EQ(lifetime.final_state, RenderGraphResourceState::StorageBufferRead);

  ASSERT_EQ(compiled.resource_transitions.size(), 1u);
  const RenderGraphResourceTransition &transition =
      compiled.resource_transitions.front();
  EXPECT_EQ(transition.resource, RenderGraphResource::TransientBuffer(buffer));
  EXPECT_EQ(transition.from_order, 0u);
  EXPECT_EQ(transition.to_order, 1u);
  EXPECT_EQ(transition.before_buffer_access,
            RenderGraphBufferAccess::StorageWrite);
  EXPECT_EQ(transition.after_buffer_access,
            RenderGraphBufferAccess::StorageRead);

  ASSERT_EQ(compiled.resource_barriers.size(), 1u);
  const RenderGraphResourceBarrier &barrier =
      compiled.resource_barriers.front();
  EXPECT_EQ(barrier.resource, RenderGraphResource::TransientBuffer(buffer));
  EXPECT_EQ(barrier.before_state, RenderGraphResourceState::StorageBufferWrite);
  EXPECT_EQ(barrier.after_state, RenderGraphResourceState::StorageBufferRead);
  EXPECT_TRUE(compiled.attachment_uses.empty());
}

TEST(RenderGraphTest, CompileBuildsBarrierPlanFromLifetimesAndBarriers) {
  RenderGraph graph;
  std::vector<std::string> executed;

  RenderTextureDesc color_desc;
  color_desc.width = 64;
  color_desc.height = 64;
  RenderGraphTextureHandle color = graph.CreateTexture(color_desc);

  RenderGraphBufferDesc buffer_desc;
  buffer_desc.size = 512;
  RenderGraphBufferHandle buffer = graph.CreateBuffer(buffer_desc);

  AddTrackedPass(&graph, "write resources", &executed,
                 [&color, &buffer](RenderGraphPassBuilder &builder) {
                   color = builder.WriteColor(color).texture;
                   buffer = builder.WriteStorageBuffer(buffer).buffer;
                 });
  AddTrackedPass(&graph, "read resources", &executed,
                 [color, buffer](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(color);
                   builder.ReadStorageBuffer(buffer);
                 });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.barrier_plan.resource_states.size(), 2u);
  EXPECT_EQ(compiled.barrier_plan.resource_states[0].resource,
            RenderGraphResource::TransientTexture(color));
  EXPECT_EQ(compiled.barrier_plan.resource_states[0].first_use_order, 0u);
  EXPECT_EQ(compiled.barrier_plan.resource_states[0].last_use_order, 1u);
  EXPECT_EQ(compiled.barrier_plan.resource_states[0].initial_state,
            RenderGraphResourceState::ColorAttachment);
  EXPECT_EQ(compiled.barrier_plan.resource_states[0].final_state,
            RenderGraphResourceState::SampledTextureRead);
  EXPECT_EQ(compiled.barrier_plan.resource_states[1].resource,
            RenderGraphResource::TransientBuffer(buffer));
  EXPECT_EQ(compiled.barrier_plan.resource_states[1].initial_state,
            RenderGraphResourceState::StorageBufferWrite);
  EXPECT_EQ(compiled.barrier_plan.resource_states[1].final_state,
            RenderGraphResourceState::StorageBufferRead);

  ASSERT_EQ(compiled.barrier_plan.pass_barriers.size(), 2u);
  EXPECT_EQ(compiled.barrier_plan.pass_barriers[0].resource,
            RenderGraphResource::TransientTexture(color));
  EXPECT_EQ(compiled.barrier_plan.pass_barriers[0].before_state,
            RenderGraphResourceState::ColorAttachment);
  EXPECT_EQ(compiled.barrier_plan.pass_barriers[0].after_state,
            RenderGraphResourceState::SampledTextureRead);
  EXPECT_EQ(compiled.barrier_plan.pass_barriers[1].resource,
            RenderGraphResource::TransientBuffer(buffer));
  EXPECT_EQ(compiled.barrier_plan.pass_barriers[1].before_state,
            RenderGraphResourceState::StorageBufferWrite);
  EXPECT_EQ(compiled.barrier_plan.pass_barriers[1].after_state,
            RenderGraphResourceState::StorageBufferRead);

  ASSERT_EQ(compiled.barrier_plan.pass_barrier_batches.size(), 1u);
  const RenderGraphBarrierBatch &batch =
      compiled.barrier_plan.pass_barrier_batches.front();
  EXPECT_EQ(batch.before_pass_order, 1u);
  EXPECT_EQ(batch.before_pass_index, 1u);
  EXPECT_EQ(batch.before_pass_name, "read resources");
  ASSERT_EQ(batch.barriers.size(), 2u);
  EXPECT_EQ(batch.barriers[0].resource,
            RenderGraphResource::TransientTexture(color));
  EXPECT_EQ(batch.barriers[1].resource,
            RenderGraphResource::TransientBuffer(buffer));
}

TEST(RenderGraphTest, CompileBuildsAliasingPlanForNonOverlappingTransients) {
  RenderGraph graph;
  std::vector<std::string> executed;

  RenderTextureDesc texture_desc;
  texture_desc.width = 128;
  texture_desc.height = 64;
  texture_desc.format = RHIFormat::R8G8B8A8_UNORM;
  RenderGraphTextureHandle texture_a = graph.CreateTexture(texture_desc);
  RenderGraphTextureHandle texture_b = graph.CreateTexture(texture_desc);

  RenderGraphBufferDesc buffer_desc;
  buffer_desc.size = 256;
  buffer_desc.usage = RHIBufferUsage::Storage;
  RenderGraphBufferHandle buffer_a = graph.CreateBuffer(buffer_desc);
  RenderGraphBufferHandle buffer_b = graph.CreateBuffer(buffer_desc);

  AddTrackedPass(&graph, "write texture a", &executed,
                 [&texture_a](RenderGraphPassBuilder &builder) {
                   texture_a = builder.WriteColor(texture_a).texture;
                 });
  AddTrackedPass(&graph, "read texture a", &executed,
                 [texture_a](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(texture_a);
                 });
  AddTrackedPass(&graph, "write texture b", &executed,
                 [&texture_b](RenderGraphPassBuilder &builder) {
                   texture_b = builder.WriteColor(texture_b).texture;
                 });
  AddTrackedPass(&graph, "read texture b", &executed,
                 [texture_b](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(texture_b);
                 });
  AddTrackedPass(&graph, "write buffer a", &executed,
                 [&buffer_a](RenderGraphPassBuilder &builder) {
                   buffer_a = builder.WriteStorageBuffer(buffer_a).buffer;
                 });
  AddTrackedPass(&graph, "read buffer a", &executed,
                 [buffer_a](RenderGraphPassBuilder &builder) {
                   builder.ReadStorageBuffer(buffer_a);
                 });
  AddTrackedPass(&graph, "write buffer b", &executed,
                 [&buffer_b](RenderGraphPassBuilder &builder) {
                   buffer_b = builder.WriteStorageBuffer(buffer_b).buffer;
                 });
  AddTrackedPass(&graph, "read buffer b", &executed,
                 [buffer_b](RenderGraphPassBuilder &builder) {
                   builder.ReadStorageBuffer(buffer_b);
                 });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.aliasing_plan.allocations.size(), 2u);
  const RenderGraphTransientAllocation &texture_allocation =
      compiled.aliasing_plan.allocations[0];
  EXPECT_EQ(texture_allocation.allocation_index, 0u);
  EXPECT_EQ(texture_allocation.resource_type,
            RenderGraphResourceType::TransientTexture);
  EXPECT_EQ(texture_allocation.first_use_order, 0u);
  EXPECT_EQ(texture_allocation.last_use_order, 3u);
  ASSERT_EQ(texture_allocation.resources.size(), 2u);
  EXPECT_EQ(texture_allocation.resources[0],
            RenderGraphResource::TransientTexture(texture_a));
  EXPECT_EQ(texture_allocation.resources[1],
            RenderGraphResource::TransientTexture(texture_b));

  const RenderGraphTransientAllocation &buffer_allocation =
      compiled.aliasing_plan.allocations[1];
  EXPECT_EQ(buffer_allocation.allocation_index, 1u);
  EXPECT_EQ(buffer_allocation.resource_type,
            RenderGraphResourceType::TransientBuffer);
  EXPECT_EQ(buffer_allocation.first_use_order, 4u);
  EXPECT_EQ(buffer_allocation.last_use_order, 7u);
  ASSERT_EQ(buffer_allocation.resources.size(), 2u);
  EXPECT_EQ(buffer_allocation.resources[0],
            RenderGraphResource::TransientBuffer(buffer_a));
  EXPECT_EQ(buffer_allocation.resources[1],
            RenderGraphResource::TransientBuffer(buffer_b));

  ASSERT_EQ(compiled.aliasing_plan.resource_allocations.size(), 4u);
  EXPECT_EQ(compiled.aliasing_plan.resource_allocations[0].allocation_index,
            0u);
  EXPECT_FALSE(compiled.aliasing_plan.resource_allocations[0]
                   .aliases_existing_allocation);
  EXPECT_EQ(compiled.aliasing_plan.resource_allocations[1].allocation_index,
            0u);
  EXPECT_TRUE(compiled.aliasing_plan.resource_allocations[1]
                  .aliases_existing_allocation);
  EXPECT_EQ(compiled.aliasing_plan.resource_allocations[2].allocation_index,
            1u);
  EXPECT_FALSE(compiled.aliasing_plan.resource_allocations[2]
                   .aliases_existing_allocation);
  EXPECT_EQ(compiled.aliasing_plan.resource_allocations[3].allocation_index,
            1u);
  EXPECT_TRUE(compiled.aliasing_plan.resource_allocations[3]
                  .aliases_existing_allocation);
}

TEST(RenderGraphTest, ExecuteAllocatesAndResolvesTransientResources) {
  RenderGraph graph;
  RenderTextureDesc texture_desc;
  texture_desc.width = 128;
  texture_desc.height = 64;
  texture_desc.format = RHIFormat::R8G8B8A8_UNORM;
  RenderGraphTextureHandle texture_a = graph.CreateTexture(texture_desc);
  RenderGraphTextureHandle texture_b = graph.CreateTexture(texture_desc);

  RenderGraphBufferDesc buffer_desc;
  buffer_desc.size = 256;
  buffer_desc.usage = RHIBufferUsage::Storage;
  RenderGraphBufferHandle buffer_a = graph.CreateBuffer(buffer_desc);
  RenderGraphBufferHandle buffer_b = graph.CreateBuffer(buffer_desc);

  std::vector<TextureHandle> resolved_textures;
  std::vector<BufferHandle> resolved_buffers;
  auto observe_texture =
      [&resolved_textures](RenderGraphTextureHandle handle,
                           const RenderGraphContext &context) {
        resolved_textures.push_back(context.ResolveTexture(handle));
        return true;
      };
  auto observe_buffer = [&resolved_buffers](RenderGraphBufferHandle handle,
                                            const RenderGraphContext &context) {
    resolved_buffers.push_back(context.ResolveBuffer(handle));
    return true;
  };

  struct TexturePassData {
    RenderGraphTextureHandle texture;
  };
  struct BufferPassData {
    RenderGraphBufferHandle buffer;
  };
  texture_a = graph
                  .AddPass<TexturePassData>(
                      "write texture a",
                      [texture_a](RenderGraphPassBuilder &builder,
                                  TexturePassData &data) {
                        data.texture = builder.WriteColor(texture_a).texture;
                      },
                      [observe_texture](const TexturePassData &data,
                                        const RenderGraphContext &context) {
                        return observe_texture(data.texture, context);
                      })
                  .texture;
  graph.AddPass(
      "read texture a",
      [texture_a](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.ReadSampledTexture(texture_a);
      },
      [texture_a, observe_texture](const RenderGraphContext &context) {
        return observe_texture(texture_a, context);
      });
  texture_b = graph
                  .AddPass<TexturePassData>(
                      "write texture b",
                      [texture_b](RenderGraphPassBuilder &builder,
                                  TexturePassData &data) {
                        data.texture = builder.WriteColor(texture_b).texture;
                      },
                      [observe_texture](const TexturePassData &data,
                                        const RenderGraphContext &context) {
                        return observe_texture(data.texture, context);
                      })
                  .texture;
  graph.AddPass(
      "read texture b",
      [texture_b](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.ReadSampledTexture(texture_b);
      },
      [texture_b, observe_texture](const RenderGraphContext &context) {
        return observe_texture(texture_b, context);
      });
  buffer_a = graph
                 .AddPass<BufferPassData>(
                     "write buffer a",
                     [buffer_a](RenderGraphPassBuilder &builder,
                                BufferPassData &data) {
                       data.buffer =
                           builder.WriteStorageBuffer(buffer_a).buffer;
                     },
                     [observe_buffer](const BufferPassData &data,
                                      const RenderGraphContext &context) {
                       return observe_buffer(data.buffer, context);
                     })
                 .buffer;
  graph.AddPass(
      "read buffer a",
      [buffer_a](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.ReadStorageBuffer(buffer_a);
      },
      [buffer_a, observe_buffer](const RenderGraphContext &context) {
        return observe_buffer(buffer_a, context);
      });
  buffer_b = graph
                 .AddPass<BufferPassData>(
                     "write buffer b",
                     [buffer_b](RenderGraphPassBuilder &builder,
                                BufferPassData &data) {
                       data.buffer =
                           builder.WriteStorageBuffer(buffer_b).buffer;
                     },
                     [observe_buffer](const BufferPassData &data,
                                      const RenderGraphContext &context) {
                       return observe_buffer(data.buffer, context);
                     })
                 .buffer;
  graph.ExportTexture(texture_a);
  graph.ExportTexture(texture_b);
  graph.ExportBuffer(buffer_a);
  graph.ExportBuffer(buffer_b);
  graph.AddPass(
      "read buffer b",
      [buffer_b](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.ReadStorageBuffer(buffer_b);
      },
      [buffer_b, observe_buffer](const RenderGraphContext &context) {
        return observe_buffer(buffer_b, context);
      });

  std::vector<uint32_t> texture_allocations;
  std::vector<uint32_t> buffer_allocations;
  std::vector<RenderGraphResource> barrier_resources;

  EXPECT_TRUE(graph.Execute({
      .emit_barriers =
          [&barrier_resources](const RenderGraphBarrierBatch &batch) {
            for (const RenderGraphResourceBarrier &barrier : batch.barriers) {
              barrier_resources.push_back(barrier.resource);
            }
            return true;
          },
      .allocate_transient_texture =
          [&texture_allocations](const RenderTextureDesc &,
                                 uint32_t allocation_index) {
            texture_allocations.push_back(allocation_index);
            return TestTextureHandle(1000 + allocation_index);
          },
      .allocate_transient_buffer =
          [&buffer_allocations](const RenderGraphBufferDesc &,
                                uint32_t allocation_index) {
            buffer_allocations.push_back(allocation_index);
            return TestBufferHandle(2000 + allocation_index);
          },
  }));

  ASSERT_EQ(texture_allocations.size(), 1u);
  ASSERT_EQ(buffer_allocations.size(), 1u);
  EXPECT_EQ(texture_allocations.front(), 0u);
  EXPECT_EQ(buffer_allocations.front(), 1u);
  EXPECT_EQ(resolved_textures,
            (std::vector<TextureHandle>{TestTextureHandle(1000),
                                        TestTextureHandle(1000),
                                        TestTextureHandle(1000),
                                        TestTextureHandle(1000)}));
  EXPECT_EQ(resolved_buffers,
            (std::vector<BufferHandle>{TestBufferHandle(2001),
                                       TestBufferHandle(2001),
                                       TestBufferHandle(2001),
                                       TestBufferHandle(2001)}));
  ASSERT_EQ(barrier_resources.size(), 4u);
  EXPECT_EQ(barrier_resources[0],
            RenderGraphResource::Texture(TestTextureHandle(1000)));
  EXPECT_EQ(barrier_resources[1],
            RenderGraphResource::Texture(TestTextureHandle(1000)));
  EXPECT_EQ(barrier_resources[2],
            RenderGraphResource::Buffer(TestBufferHandle(2001)));
  EXPECT_EQ(barrier_resources[3],
            RenderGraphResource::Buffer(TestBufferHandle(2001)));
}

TEST(RenderGraphTest, CompileDoesNotAliasOverlappingTransientLifetimes) {
  RenderGraph graph;
  std::vector<std::string> executed;

  RenderTextureDesc texture_desc;
  texture_desc.width = 64;
  texture_desc.height = 64;
  RenderGraphTextureHandle texture_a = graph.CreateTexture(texture_desc);
  RenderGraphTextureHandle texture_b = graph.CreateTexture(texture_desc);

  AddTrackedPass(&graph, "write texture a", &executed,
                 [&texture_a](RenderGraphPassBuilder &builder) {
                   texture_a = builder.WriteColor(texture_a).texture;
                 });
  AddTrackedPass(&graph, "write texture b", &executed,
                 [&texture_b](RenderGraphPassBuilder &builder) {
                   texture_b = builder.WriteColor(texture_b).texture;
                 });
  AddTrackedPass(&graph, "read texture a", &executed,
                 [texture_a](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(texture_a);
                 });
  AddTrackedPass(&graph, "read texture b", &executed,
                 [texture_b](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(texture_b);
                 });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.aliasing_plan.allocations.size(), 2u);
  EXPECT_EQ(compiled.aliasing_plan.allocations[0].resources.size(), 1u);
  EXPECT_EQ(compiled.aliasing_plan.allocations[1].resources.size(), 1u);
  ASSERT_EQ(compiled.aliasing_plan.resource_allocations.size(), 2u);
  EXPECT_FALSE(compiled.aliasing_plan.resource_allocations[0]
                   .aliases_existing_allocation);
  EXPECT_FALSE(compiled.aliasing_plan.resource_allocations[1]
                   .aliases_existing_allocation);
  EXPECT_NE(compiled.aliasing_plan.resource_allocations[0].allocation_index,
            compiled.aliasing_plan.resource_allocations[1].allocation_index);
}

TEST(RenderGraphTest, CompileReportsImportedBufferUsesOnce) {
  constexpr BufferHandle kOutput = TestBufferHandle(99);
  constexpr BufferHandle kHistory = TestBufferHandle(11);
  RenderGraph graph;
  std::vector<std::string> executed;

  RenderGraphBufferDesc history_desc;
  history_desc.size = 1024;
  history_desc.usage = RHIBufferUsage::Storage;
  graph.ImportBuffer(
      kHistory,
      {
          .buffer = history_desc,
          .initial_state = RenderGraphResourceState::StorageBufferRead,
          .final_state = RenderGraphResourceState::StorageBufferRead,
      });

  AddTrackedPass(&graph, "write output", &executed,
                 [kOutput](RenderGraphPassBuilder &builder) {
                   builder.WriteStorageBuffer(kOutput);
                 });
  AddTrackedPass(&graph, "read output", &executed,
                 [kOutput](RenderGraphPassBuilder &builder) {
                   builder.ReadStorageBuffer(kOutput);
                 });
  AddTrackedPass(&graph, "read history", &executed,
                 [kHistory](RenderGraphPassBuilder &builder) {
                   builder.ReadStorageBuffer(kHistory);
                 });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  EXPECT_TRUE(compiled.transient_buffers.empty());
  ASSERT_EQ(compiled.imported_buffers.size(), 2u);
  EXPECT_EQ(compiled.imported_buffers[0].buffer, kOutput);
  EXPECT_EQ(compiled.imported_buffers[0].resource,
            RenderGraphResource::Buffer(kOutput));
  EXPECT_FALSE(compiled.imported_buffers[0].has_desc);
  EXPECT_EQ(compiled.imported_buffers[1].buffer, kHistory);
  EXPECT_EQ(compiled.imported_buffers[1].resource,
            RenderGraphResource::Buffer(kHistory));
  EXPECT_TRUE(compiled.imported_buffers[1].has_desc);
  EXPECT_EQ(compiled.imported_buffers[1].desc.size, 1024u);
  EXPECT_EQ(compiled.imported_buffers[1].desc.usage, RHIBufferUsage::Storage);
}

TEST(RenderGraphTest, DebugDumpIncludesCompiledGraphSections) {
  RenderGraph graph;
  std::vector<std::string> executed;

  RenderTextureDesc color_desc;
  color_desc.width = 64;
  color_desc.height = 32;
  color_desc.format = RHIFormat::R8G8B8A8_UNORM;
  RenderGraphTextureHandle color = graph.CreateTexture(color_desc);

  RenderGraphBufferDesc buffer_desc;
  buffer_desc.size = 256;
  buffer_desc.usage = RHIBufferUsage::Storage;
  RenderGraphBufferHandle buffer = graph.CreateBuffer(buffer_desc);

  const RenderGraphAttachmentOps clear_ops =
      RenderGraphAttachmentOps::ClearStore(
          RenderGraphClearValue::Color(1.0f, 0.5f, 0.25f, 1.0f));

  AddTrackedPass(&graph, "write resources", &executed,
                 [&color, &buffer, clear_ops](RenderGraphPassBuilder &builder) {
                   color = builder.WriteColor(color, clear_ops).texture;
                   buffer = builder.WriteStorageBuffer(buffer).buffer;
                 });
  AddTrackedPass(&graph, "read resources", &executed,
                 [color, buffer](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(color);
                   builder.ReadStorageBuffer(buffer);
                 });

  const std::string dump = graph.Compile().DebugDump();

  EXPECT_NE(dump.find("RenderGraphCompileResult valid=true"),
            std::string::npos);
  EXPECT_NE(dump.find("passes (2):"), std::string::npos);
  EXPECT_NE(dump.find("name=\"write resources\""), std::string::npos);
  EXPECT_NE(dump.find("profiling_label=\"write resources\""),
            std::string::npos);
  EXPECT_NE(dump.find("TransientTexture(1:v0) size=64x32"), std::string::npos);
  EXPECT_NE(dump.find("TransientBuffer(1:v0) size=256"), std::string::npos);
  EXPECT_NE(dump.find("resource_lifetimes (2):"), std::string::npos);
  EXPECT_NE(dump.find("initial=ColorAttachment final=SampledTextureRead"),
            std::string::npos);
  EXPECT_NE(dump.find("StorageBufferWrite->StorageBufferRead"),
            std::string::npos);
  EXPECT_NE(dump.find("resource_barriers (2):"), std::string::npos);
  EXPECT_NE(dump.find("barrier_plan resources (2):"), std::string::npos);
  EXPECT_NE(dump.find("barrier_plan entry_barriers (0):"), std::string::npos);
  EXPECT_NE(dump.find("barrier_plan barriers (2):"), std::string::npos);
  EXPECT_NE(dump.find("barrier_plan exit_barriers (0):"), std::string::npos);
  EXPECT_NE(dump.find("barrier_plan batches (1):"), std::string::npos);
  EXPECT_NE(dump.find("before_order=1 before_pass=1 "
                      "name=\"read resources\" barriers=2"),
            std::string::npos);
  EXPECT_NE(dump.find("aliasing_plan allocations (2):"), std::string::npos);
  EXPECT_NE(dump.find("[0] type=TransientTexture"), std::string::npos);
  EXPECT_NE(dump.find("[1] type=TransientBuffer"), std::string::npos);
  EXPECT_NE(dump.find("aliasing_plan resource_allocations (2):"),
            std::string::npos);
  EXPECT_NE(dump.find("attachment_uses (1):"), std::string::npos);
  EXPECT_NE(dump.find("load=Clear store=Store"), std::string::npos);
}

TEST(RenderGraphTest, ExecuteEmitsBarrierBatchesBeforeTargetPass) {
  RenderGraph graph;
  std::vector<std::string> events;

  RenderTextureDesc color_desc;
  RenderGraphTextureHandle color = graph.CreateTexture(color_desc);

  graph.AddPass(
      "write color",
      [&color](RenderGraphPassBuilder &builder) {
        color = builder.WriteColor(color).texture;
      },
      [&events](const RenderGraphContext &) {
        events.push_back("write color");
        return true;
      });
  graph.AddPass(
      "read color",
      [color](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.ReadSampledTexture(color);
      },
      [&events](const RenderGraphContext &) {
        events.push_back("read color");
        return true;
      });

  EXPECT_TRUE(graph.Execute({
      .emit_barriers =
          [&events](const RenderGraphBarrierBatch &batch) {
            events.push_back("barriers before " + batch.before_pass_name);
            EXPECT_EQ(batch.before_pass_order, 1u);
            EXPECT_EQ(batch.barriers.size(), 1u);
            if (batch.barriers.size() != 1u) {
              return false;
            }
            EXPECT_EQ(batch.barriers.front().before_state,
                      RenderGraphResourceState::ColorAttachment);
            EXPECT_EQ(batch.barriers.front().after_state,
                      RenderGraphResourceState::SampledTextureRead);
            return true;
          },
  }));
  EXPECT_EQ(events,
            (std::vector<std::string>{
                "write color", "barriers before read color", "read color"}));
}

TEST(RenderGraphTest, ExecuteEmitsBackbufferEntryAndExitBarriers) {
  RenderGraph graph;
  std::vector<std::string> events;

  graph.AddPass(
      "main scene",
      [](RenderGraphPassBuilder &builder) { builder.WriteBackbuffer(); },
      [&events](const RenderGraphContext &) {
        events.push_back("main scene");
        return true;
      });

  EXPECT_TRUE(graph.Execute({
      .emit_barriers =
          [&events](const RenderGraphBarrierBatch &batch) {
            EXPECT_EQ(batch.barriers.size(), 1u);
            if (batch.barriers.size() != 1u) {
              return false;
            }
            const RenderGraphResourceBarrier &barrier = batch.barriers.front();
            EXPECT_EQ(barrier.resource, RenderGraphResource::Backbuffer());
            if (batch.timing == RenderGraphBarrierBatchTiming::BeforePass) {
              events.push_back("entry " + batch.before_pass_name);
              EXPECT_EQ(barrier.before_state,
                        RenderGraphResourceState::Present);
              EXPECT_EQ(barrier.after_state,
                        RenderGraphResourceState::ColorAttachment);
            } else {
              events.push_back("exit " + batch.before_pass_name);
              EXPECT_EQ(barrier.before_state,
                        RenderGraphResourceState::ColorAttachment);
              EXPECT_EQ(barrier.after_state, RenderGraphResourceState::Present);
            }
            return true;
          },
  }));
  EXPECT_EQ(events, (std::vector<std::string>{"entry main scene", "main scene",
                                              "exit main scene"}));
}

TEST(RenderGraphTest, ExecuteStopsWhenBarrierEmissionFails) {
  RenderGraph graph;
  std::vector<std::string> events;

  RenderTextureDesc color_desc;
  RenderGraphTextureHandle color = graph.CreateTexture(color_desc);

  graph.AddPass(
      "write color",
      [&color](RenderGraphPassBuilder &builder) {
        color = builder.WriteColor(color).texture;
      },
      [&events](const RenderGraphContext &) {
        events.push_back("write color");
        return true;
      });
  graph.AddPass(
      "read color",
      [color](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.ReadSampledTexture(color);
      },
      [&events](const RenderGraphContext &) {
        events.push_back("read color");
        return true;
      });

  EXPECT_FALSE(graph.Execute({
      .emit_barriers =
          [&events](const RenderGraphBarrierBatch &batch) {
            events.push_back("failed barriers before " +
                             batch.before_pass_name);
            return false;
          },
  }));
  EXPECT_EQ(events, (std::vector<std::string>{
                        "write color", "failed barriers before read color"}));
}

TEST(RenderGraphTest, ExecuteHonorsEarlierReaderBeforeLaterWriter) {
  constexpr TextureHandle kHistory = TestTextureHandle(7);
  RenderGraph graph;
  std::vector<std::string> executed;

  AddTrackedPass(&graph, "read history", &executed,
                 [kHistory](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(kHistory);
                 });
  AddTrackedPass(
      &graph, "write history", &executed,
      [kHistory](RenderGraphPassBuilder &builder) {
        builder.WriteColor(kHistory);
      });

  EXPECT_TRUE(graph.Execute({}));
  EXPECT_EQ(executed,
            (std::vector<std::string>{"read history", "write history"}));
}

TEST(RenderGraphTest, CompileReportsReadBeforeWriteTransition) {
  constexpr TextureHandle kHistory = TestTextureHandle(7);
  RenderGraph graph;
  std::vector<std::string> executed;

  AddTrackedPass(&graph, "read history", &executed,
                 [kHistory](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(kHistory);
                 });
  AddTrackedPass(
      &graph, "write history", &executed,
      [kHistory](RenderGraphPassBuilder &builder) {
        builder.WriteColor(kHistory);
      });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.resource_transitions.size(), 1u);
  const RenderGraphResourceTransition &transition =
      compiled.resource_transitions.front();
  EXPECT_EQ(transition.resource, RenderGraphResource::Texture(kHistory));
  EXPECT_EQ(transition.from_order, 0u);
  EXPECT_EQ(transition.to_order, 1u);
  EXPECT_EQ(transition.before_access, RenderGraphTextureAccess::SampledRead);
  EXPECT_EQ(transition.after_access, RenderGraphTextureAccess::ColorAttachment);

  ASSERT_EQ(compiled.resource_barriers.size(), 1u);
  const RenderGraphResourceBarrier &barrier =
      compiled.resource_barriers.front();
  EXPECT_EQ(barrier.resource, RenderGraphResource::Texture(kHistory));
  EXPECT_EQ(barrier.from_order, 0u);
  EXPECT_EQ(barrier.to_order, 1u);
  EXPECT_EQ(barrier.before_state, RenderGraphResourceState::SampledTextureRead);
  EXPECT_EQ(barrier.after_state, RenderGraphResourceState::ColorAttachment);
}

TEST(RenderGraphTest, CompileDoesNotReportReadOnlyTransitions) {
  constexpr TextureHandle kHistory = TestTextureHandle(7);
  RenderGraph graph;
  std::vector<std::string> executed;

  AddTrackedPass(&graph, "read history a", &executed,
                 [kHistory](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(kHistory);
                 });
  AddTrackedPass(&graph, "read history b", &executed,
                 [kHistory](RenderGraphPassBuilder &builder) {
                   builder.ReadSampledTexture(kHistory);
                 });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  EXPECT_TRUE(compiled.resource_transitions.empty());
  EXPECT_TRUE(compiled.resource_barriers.empty());
  EXPECT_TRUE(compiled.attachment_uses.empty());
}

TEST(RenderGraphTest, ExecuteSerializesBackbufferWriters) {
  RenderGraph graph;
  std::vector<std::string> executed;

  AddTrackedPass(
      &graph, "main scene", &executed,
      [](RenderGraphPassBuilder &builder) { builder.WriteBackbuffer(); });
  AddTrackedPass(
      &graph, "overlay", &executed,
      [](RenderGraphPassBuilder &builder) { builder.WriteBackbuffer(); });
  AddTrackedPass(
      &graph, "tool ui", &executed,
      [](RenderGraphPassBuilder &builder) { builder.WriteBackbuffer(); });

  EXPECT_TRUE(graph.Execute({}));
  EXPECT_EQ(executed,
            (std::vector<std::string>{"main scene", "overlay", "tool ui"}));
}

TEST(RenderGraphTest, CompileTracksBackbufferLifetime) {
  RenderGraph graph;
  std::vector<std::string> executed;

  AddTrackedPass(
      &graph, "main scene", &executed,
      [](RenderGraphPassBuilder &builder) { builder.WriteBackbuffer(); });
  AddTrackedPass(
      &graph, "overlay", &executed,
      [](RenderGraphPassBuilder &builder) { builder.WriteBackbuffer(); });
  AddTrackedPass(
      &graph, "tool ui", &executed,
      [](RenderGraphPassBuilder &builder) { builder.WriteBackbuffer(); });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.resource_lifetimes.size(), 1u);
  const RenderGraphResourceLifetime &lifetime =
      compiled.resource_lifetimes.front();
  EXPECT_EQ(lifetime.resource, RenderGraphResource::Backbuffer());
  EXPECT_EQ(lifetime.first_use_order, 0u);
  EXPECT_EQ(lifetime.last_use_order, 2u);
  EXPECT_EQ(lifetime.write_count, 3u);
  EXPECT_EQ(lifetime.read_count, 0u);
  EXPECT_EQ(lifetime.initial_state, RenderGraphResourceState::Present);
  EXPECT_EQ(lifetime.final_state, RenderGraphResourceState::Present);
  EXPECT_EQ(lifetime.first_use_state,
            RenderGraphResourceState::ColorAttachment);
  EXPECT_EQ(lifetime.last_use_state, RenderGraphResourceState::ColorAttachment);

  ASSERT_EQ(compiled.barrier_plan.entry_barriers.size(), 1u);
  EXPECT_EQ(compiled.barrier_plan.entry_barriers[0].resource,
            RenderGraphResource::Backbuffer());
  EXPECT_EQ(compiled.barrier_plan.entry_barriers[0].from_order, 0u);
  EXPECT_EQ(compiled.barrier_plan.entry_barriers[0].to_order, 0u);
  EXPECT_EQ(compiled.barrier_plan.entry_barriers[0].before_state,
            RenderGraphResourceState::Present);
  EXPECT_EQ(compiled.barrier_plan.entry_barriers[0].after_state,
            RenderGraphResourceState::ColorAttachment);

  ASSERT_EQ(compiled.resource_transitions.size(), 2u);
  EXPECT_EQ(compiled.resource_transitions[0].resource,
            RenderGraphResource::Backbuffer());
  EXPECT_EQ(compiled.resource_transitions[0].from_order, 0u);
  EXPECT_EQ(compiled.resource_transitions[0].to_order, 1u);
  EXPECT_EQ(compiled.resource_transitions[0].before_access,
            RenderGraphTextureAccess::ColorAttachment);
  EXPECT_EQ(compiled.resource_transitions[0].after_access,
            RenderGraphTextureAccess::ColorAttachment);
  EXPECT_EQ(compiled.resource_transitions[1].resource,
            RenderGraphResource::Backbuffer());
  EXPECT_EQ(compiled.resource_transitions[1].from_order, 1u);
  EXPECT_EQ(compiled.resource_transitions[1].to_order, 2u);
  EXPECT_EQ(compiled.resource_transitions[1].before_access,
            RenderGraphTextureAccess::ColorAttachment);
  EXPECT_EQ(compiled.resource_transitions[1].after_access,
            RenderGraphTextureAccess::ColorAttachment);

  ASSERT_EQ(compiled.resource_barriers.size(), 2u);
  EXPECT_EQ(compiled.resource_barriers[0].resource,
            RenderGraphResource::Backbuffer());
  EXPECT_EQ(compiled.resource_barriers[0].from_order, 0u);
  EXPECT_EQ(compiled.resource_barriers[0].to_order, 1u);
  EXPECT_EQ(compiled.resource_barriers[0].before_state,
            RenderGraphResourceState::ColorAttachment);
  EXPECT_EQ(compiled.resource_barriers[0].after_state,
            RenderGraphResourceState::ColorAttachment);
  EXPECT_EQ(compiled.resource_barriers[1].resource,
            RenderGraphResource::Backbuffer());
  EXPECT_EQ(compiled.resource_barriers[1].from_order, 1u);
  EXPECT_EQ(compiled.resource_barriers[1].to_order, 2u);
  EXPECT_EQ(compiled.resource_barriers[1].before_state,
            RenderGraphResourceState::ColorAttachment);
  EXPECT_EQ(compiled.resource_barriers[1].after_state,
            RenderGraphResourceState::ColorAttachment);

  ASSERT_EQ(compiled.barrier_plan.exit_barriers.size(), 1u);
  EXPECT_EQ(compiled.barrier_plan.exit_barriers[0].resource,
            RenderGraphResource::Backbuffer());
  EXPECT_EQ(compiled.barrier_plan.exit_barriers[0].from_order, 2u);
  EXPECT_EQ(compiled.barrier_plan.exit_barriers[0].to_order, 2u);
  EXPECT_EQ(compiled.barrier_plan.exit_barriers[0].before_state,
            RenderGraphResourceState::ColorAttachment);
  EXPECT_EQ(compiled.barrier_plan.exit_barriers[0].after_state,
            RenderGraphResourceState::Present);
}

TEST(RenderGraphTest, ExecuteStopsOnPassFailure) {
  RenderGraph graph;
  std::vector<std::string> executed;

  AddTrackedPass(&graph, "before", &executed);
  graph.AddPass(
      "fail", [](RenderGraphPassBuilder &builder) { builder.SetSideEffect(); },
      [&executed](const RenderGraphContext &) {
        executed.push_back("fail");
        return false;
      });
  AddTrackedPass(&graph, "after", &executed);

  EXPECT_FALSE(graph.Execute({}));
  EXPECT_EQ(executed, (std::vector<std::string>{"before", "fail"}));
}

TEST(RenderGraphTest, CompileRejectsInvalidTransientTextureDescription) {
  RenderGraph graph;
  RenderTextureDesc desc;
  desc.width = 0;
  const RenderGraphTextureHandle texture = graph.CreateTexture(desc);
  ASSERT_TRUE(texture.IsValid());

  const RenderGraphCompileResult compiled = graph.Compile();

  EXPECT_FALSE(compiled.valid);
  ASSERT_EQ(compiled.diagnostics.size(), 1u);
  EXPECT_EQ(compiled.diagnostics[0].severity,
            RenderGraphDiagnosticSeverity::Error);
  EXPECT_EQ(compiled.diagnostics[0].code,
            RenderGraphDiagnosticCode::InvalidTextureDescription);
  EXPECT_EQ(compiled.diagnostics[0].resource,
            RenderGraphResource::TransientTexture(texture));
  EXPECT_EQ(compiled.diagnostics[0].pass_index, UINT32_MAX);
}

TEST(RenderGraphTest, CompileRejectsTransientReadBeforeWrite) {
  RenderGraph graph;
  const RenderGraphTextureHandle texture =
      graph.CreateTexture(RenderTextureDesc{});
  graph.AddPass(
      "invalid read",
      [texture](RenderGraphPassBuilder &builder) {
        builder.ReadSampledTexture(texture);
      },
      [](const RenderGraphContext &) { return true; });

  const RenderGraphCompileResult compiled = graph.Compile();

  EXPECT_FALSE(compiled.valid);
  ASSERT_EQ(compiled.diagnostics.size(), 1u);
  EXPECT_EQ(compiled.diagnostics[0].code,
            RenderGraphDiagnosticCode::TransientReadBeforeWrite);
  EXPECT_EQ(compiled.diagnostics[0].pass_index, 0u);
}

TEST(RenderGraphTest, CompileRejectsLoadOfUndefinedTransientAttachment) {
  RenderGraph graph;
  const RenderGraphTextureHandle texture =
      graph.CreateTexture(RenderTextureDesc{});
  graph.AddPass(
      "invalid load",
      [texture](RenderGraphPassBuilder &builder) {
        builder.WriteColor(texture, RenderGraphAttachmentOps::LoadStore());
      },
      [](const RenderGraphContext &) { return true; });

  const RenderGraphCompileResult compiled = graph.Compile();

  EXPECT_FALSE(compiled.valid);
  ASSERT_EQ(compiled.diagnostics.size(), 1u);
  EXPECT_EQ(compiled.diagnostics[0].code,
            RenderGraphDiagnosticCode::InvalidAttachmentLoad);
  EXPECT_EQ(compiled.diagnostics[0].pass_index, 0u);
}

TEST(RenderGraphTest, TransientAttachmentLoadConsumesPreviousVersion) {
  RenderGraph graph;
  const RenderGraphTextureHandle texture =
      graph.CreateTexture(RenderTextureDesc{});
  RenderGraphTextureView cleared;
  graph.AddPass(
      "clear",
      [texture, &cleared](RenderGraphPassBuilder &builder) {
        cleared = builder.WriteColor(
            texture, RenderGraphAttachmentOps::ClearColorStore(0, 0, 0, 1));
      },
      [](const RenderGraphContext &) { return true; });
  RenderGraphTextureView loaded;
  graph.AddPass(
      "load",
      [&cleared, &loaded](RenderGraphPassBuilder &builder) {
        loaded = builder.WriteColor(cleared,
                                    RenderGraphAttachmentOps::LoadStore());
      },
      [](const RenderGraphContext &) { return true; });
  graph.ExportTexture(loaded);

  const RenderGraphCompileResult compiled = graph.Compile();
  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.passes.size(), 2u);
  EXPECT_EQ(compiled.passes[0].name, "clear");
  EXPECT_EQ(compiled.passes[1].name, "load");
}

TEST(RenderGraphTest,
     TransientAttachmentLoadKeepsPredecessorPhysicalAllocation) {
  RenderGraph graph;
  RenderTextureDesc desc;
  desc.width = 320;
  desc.height = 180;
  desc.format = RHIFormat::R16G16B16A16_SFLOAT;
  const RenderGraphTextureHandle decoy = graph.CreateTexture(desc);
  const RenderGraphTextureHandle color = graph.CreateTexture(desc);

  RenderGraphTextureView decoy_cleared;
  graph.AddPass(
      "clear decoy",
      [decoy, &decoy_cleared](RenderGraphPassBuilder &builder) {
        decoy_cleared = builder.WriteColor(
            decoy, RenderGraphAttachmentOps::ClearColorStore(1, 0, 0, 1));
      },
      [](const RenderGraphContext &) { return true; });

  RenderGraphTextureView color_cleared;
  graph.AddPass(
      "clear color",
      [color, &color_cleared](RenderGraphPassBuilder &builder) {
        color_cleared = builder.WriteColor(
            color, RenderGraphAttachmentOps::ClearColorStore(0, 1, 0, 1));
      },
      [](const RenderGraphContext &) { return true; });

  graph.AddPass(
      "keep decoy live",
      [decoy_cleared](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.ReadSampledTexture(decoy_cleared);
      },
      [](const RenderGraphContext &) { return true; });

  RenderGraphTextureView color_loaded;
  graph.AddPass(
      "load color",
      [&color_cleared, &color_loaded](RenderGraphPassBuilder &builder) {
        color_loaded = builder.WriteColor(
            color_cleared, RenderGraphAttachmentOps::LoadStore());
      },
      [](const RenderGraphContext &) { return true; });
  graph.ExportTexture(color_loaded);

  const RenderGraphCompileResult compiled = graph.Compile();
  ASSERT_TRUE(compiled.valid) << compiled.DebugDump();

  const auto allocation_for = [&compiled](RenderGraphTextureView view) {
    const auto mapping = std::find_if(
        compiled.aliasing_plan.resource_allocations.begin(),
        compiled.aliasing_plan.resource_allocations.end(),
        [view](const RenderGraphTransientResourceAllocation &candidate) {
          return candidate.resource ==
                 RenderGraphResource::TransientTexture(view.texture);
        });
    EXPECT_NE(mapping, compiled.aliasing_plan.resource_allocations.end());
    return mapping == compiled.aliasing_plan.resource_allocations.end()
               ? UINT32_MAX
               : mapping->allocation_index;
  };

  EXPECT_NE(allocation_for(decoy_cleared), allocation_for(color_cleared));
  EXPECT_EQ(allocation_for(color_cleared), allocation_for(color_loaded));
}

TEST(RenderGraphTest, CompileRejectsAttachmentFormatMismatch) {
  RenderGraph graph;
  RenderTextureDesc depth_desc;
  depth_desc.format = RHIFormat::D32_SFLOAT;
  const RenderGraphTextureHandle depth = graph.CreateTexture(depth_desc);
  graph.AddPass(
      "depth as color",
      [depth](RenderGraphPassBuilder &builder) {
        builder.WriteColor(depth, RenderGraphAttachmentOps::DontCareStore());
      },
      [](const RenderGraphContext &) { return true; });

  const RenderGraphCompileResult compiled = graph.Compile();

  EXPECT_FALSE(compiled.valid);
  ASSERT_EQ(compiled.diagnostics.size(), 1u);
  EXPECT_EQ(compiled.diagnostics[0].code,
            RenderGraphDiagnosticCode::InvalidAttachmentFormat);
}

TEST(RenderGraphTest, CompileUsesExplicitImportedTextureStateContract) {
  constexpr TextureHandle kImported = TestTextureHandle(91);
  RenderGraph graph;
  graph.ImportTexture(
      kImported, {
                     .texture = RenderTextureDesc{},
                     .initial_state = RenderGraphResourceState::ColorAttachment,
                     .final_state = RenderGraphResourceState::Present,
                 });
  graph.AddPass(
      "sample imported",
      [kImported](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.ReadSampledTexture(kImported);
      },
      [](const RenderGraphContext &) { return true; });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.imported_textures.size(), 1u);
  EXPECT_TRUE(compiled.imported_textures[0].has_state_contract);
  EXPECT_EQ(compiled.imported_textures[0].initial_state,
            RenderGraphResourceState::ColorAttachment);
  EXPECT_EQ(compiled.imported_textures[0].final_state,
            RenderGraphResourceState::Present);
  ASSERT_EQ(compiled.barrier_plan.entry_barriers.size(), 1u);
  EXPECT_EQ(compiled.barrier_plan.entry_barriers[0].before_state,
            RenderGraphResourceState::ColorAttachment);
  EXPECT_EQ(compiled.barrier_plan.entry_barriers[0].after_state,
            RenderGraphResourceState::SampledTextureRead);
  ASSERT_EQ(compiled.barrier_plan.exit_barriers.size(), 1u);
  EXPECT_EQ(compiled.barrier_plan.exit_barriers[0].before_state,
            RenderGraphResourceState::SampledTextureRead);
  EXPECT_EQ(compiled.barrier_plan.exit_barriers[0].after_state,
            RenderGraphResourceState::Present);
}

TEST(RenderGraphTest, CompileRejectsUnknownImportedResourceState) {
  constexpr BufferHandle kImported = TestBufferHandle(37);
  RenderGraph graph;
  graph.ImportBuffer(
      kImported, {
                     .buffer = RenderGraphBufferDesc{.size = 64},
                     .initial_state = RenderGraphResourceState::Unknown,
                     .final_state = RenderGraphResourceState::StorageBufferRead,
                 });

  const RenderGraphCompileResult compiled = graph.Compile();

  EXPECT_FALSE(compiled.valid);
  ASSERT_EQ(compiled.diagnostics.size(), 1u);
  EXPECT_EQ(compiled.diagnostics[0].code,
            RenderGraphDiagnosticCode::InvalidImportState);
  EXPECT_EQ(compiled.diagnostics[0].resource,
            RenderGraphResource::Buffer(kImported));
}

TEST(RenderGraphTest, TypedPassDataCarriesVersionedTextureToExecution) {
  RenderGraph graph;
  RenderGraphTextureHandle texture = graph.CreateTexture(RenderTextureDesc{});
  EXPECT_EQ(texture.version, 0u);

  struct PassData {
    RenderGraphTextureHandle output;
  };
  RenderGraphTextureHandle executed_output;
  const PassData pass = graph.AddPass<PassData>(
      "versioned write",
      [texture](RenderGraphPassBuilder &builder, PassData &data) {
        data.output =
            builder
                .WriteColor(texture, RenderGraphAttachmentOps::DontCareStore())
                .texture;
      },
      [&executed_output](const PassData &data, const RenderGraphContext &) {
        executed_output = data.output;
        return true;
      });
  texture = pass.output;
  EXPECT_EQ(texture.version, 1u);

  graph.AddPass(
      "versioned read",
      [texture](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.ReadSampledTexture(texture);
      },
      [](const RenderGraphContext &) { return true; });

  const RenderGraphCompileResult compiled = graph.Compile();
  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.resource_lifetimes.size(), 1u);
  EXPECT_EQ(compiled.resource_lifetimes[0].resource,
            RenderGraphResource::TransientTexture(texture));
  EXPECT_TRUE(graph.Execute({}));
  EXPECT_EQ(executed_output, texture);
}

TEST(RenderGraphTest, CompileRejectsWriteFromStaleTextureVersion) {
  RenderGraph graph;
  const RenderGraphTextureHandle declaration =
      graph.CreateTexture(RenderTextureDesc{});
  RenderGraphTextureHandle latest = declaration;
  graph.AddPass(
      "first write",
      [&latest](RenderGraphPassBuilder &builder) {
        latest = builder.WriteColor(latest).texture;
      },
      [](const RenderGraphContext &) { return true; });
  ASSERT_EQ(latest.version, 1u);
  graph.AddPass(
      "stale write",
      [declaration](RenderGraphPassBuilder &builder) {
        EXPECT_FALSE(builder.WriteColor(declaration).IsValid());
      },
      [](const RenderGraphContext &) { return true; });

  const RenderGraphCompileResult compiled = graph.Compile();

  EXPECT_FALSE(compiled.valid);
  ASSERT_EQ(compiled.diagnostics.size(), 1u);
  EXPECT_EQ(compiled.diagnostics[0].code,
            RenderGraphDiagnosticCode::StaleResourceVersion);
  EXPECT_EQ(compiled.diagnostics[0].pass_index, 1u);
  EXPECT_EQ(compiled.diagnostics[0].resource,
            RenderGraphResource::TransientTexture(declaration));
}

TEST(RenderGraphTest, CompileCullsPassesOutsideEveryGraphRoot) {
  RenderGraph graph;
  std::vector<std::string> executed;
  RenderGraphTextureHandle unused = graph.CreateTexture(RenderTextureDesc{});
  graph.AddPass(
      "unused producer",
      [&unused](RenderGraphPassBuilder &builder) {
        unused = builder.WriteColor(unused).texture;
      },
      [&executed](const RenderGraphContext &) {
        executed.push_back("unused producer");
        return true;
      });
  graph.AddPass(
      "unused consumer",
      [unused](RenderGraphPassBuilder &builder) {
        builder.ReadSampledTexture(unused);
      },
      [&executed](const RenderGraphContext &) {
        executed.push_back("unused consumer");
        return true;
      });
  graph.AddPass(
      "present root",
      [](RenderGraphPassBuilder &builder) { builder.WriteBackbuffer(); },
      [&executed](const RenderGraphContext &) {
        executed.push_back("present root");
        return true;
      });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.passes.size(), 1u);
  EXPECT_EQ(compiled.passes[0].name, "present root");
  ASSERT_EQ(compiled.culled_passes.size(), 2u);
  EXPECT_EQ(compiled.culled_passes[0].name, "unused producer");
  EXPECT_EQ(compiled.culled_passes[1].name, "unused consumer");
  EXPECT_NE(compiled.DebugDump().find("culled_passes (2):"), std::string::npos);
  EXPECT_TRUE(graph.Execute({}));
  EXPECT_EQ(executed, (std::vector<std::string>{"present root"}));
}

TEST(RenderGraphTest, ExportKeepsCompleteProducerChain) {
  RenderGraph graph;
  RenderGraphTextureHandle source = graph.CreateTexture(RenderTextureDesc{});
  RenderGraphTextureHandle output = graph.CreateTexture(RenderTextureDesc{});
  source = graph.AddPass<RenderGraphTextureHandle>(
      "source",
      [source](RenderGraphPassBuilder &builder,
               RenderGraphTextureHandle &data) {
        data = builder.WriteColor(source).texture;
      },
      [](const RenderGraphTextureHandle &, const RenderGraphContext &) {
        return true;
      });
  output = graph.AddPass<RenderGraphTextureHandle>(
      "transform",
      [source, output](RenderGraphPassBuilder &builder,
                       RenderGraphTextureHandle &data) {
        builder.ReadSampledTexture(source);
        data = builder.WriteColor(output).texture;
      },
      [](const RenderGraphTextureHandle &, const RenderGraphContext &) {
        return true;
      });
  graph.ExportTexture(output);

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.passes.size(), 2u);
  EXPECT_EQ(compiled.passes[0].name, "source");
  EXPECT_EQ(compiled.passes[1].name, "transform");
  EXPECT_TRUE(compiled.culled_passes.empty());
}

TEST(RenderGraphTest, SideEffectPassIsACompilationRoot) {
  RenderGraph graph;
  graph.AddPass(
      "readback callback",
      [](RenderGraphPassBuilder &builder) { builder.SetSideEffect(); },
      [](const RenderGraphContext &) { return true; });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.passes.size(), 1u);
  EXPECT_EQ(compiled.passes[0].name, "readback callback");
  EXPECT_TRUE(compiled.culled_passes.empty());
}

TEST(RenderGraphTest, CompileRejectsExportWithoutProducer) {
  RenderGraph graph;
  const RenderGraphTextureHandle declaration =
      graph.CreateTexture(RenderTextureDesc{});
  graph.ExportTexture(declaration);

  const RenderGraphCompileResult compiled = graph.Compile();

  EXPECT_FALSE(compiled.valid);
  ASSERT_EQ(compiled.diagnostics.size(), 1u);
  EXPECT_EQ(compiled.diagnostics[0].code,
            RenderGraphDiagnosticCode::InvalidExport);
  EXPECT_EQ(compiled.diagnostics[0].resource,
            RenderGraphResource::TransientTexture(declaration));
}

TEST(RenderGraphTest, SampledViewCarriesDeclaredSubresourceIntoBarrier) {
  RenderGraph graph;
  RenderTextureDesc desc;
  desc.width = 64;
  desc.height = 64;
  desc.mip_levels = 4;
  RenderGraphTextureHandle texture = graph.CreateTexture(desc);
  texture = graph.AddPass<RenderGraphTextureHandle>(
      "produce texture",
      [texture](RenderGraphPassBuilder &builder,
                RenderGraphTextureHandle &output) {
        output = builder.WriteColor(texture).texture;
      },
      [](const RenderGraphTextureHandle &, const RenderGraphContext &) {
        return true;
      });

  struct SamplePassData {
    RenderGraphTextureView source;
  };
  const RenderGraphTextureSubresourceRange range = {
      .base_mip = 2,
      .mip_count = 1,
      .base_layer = 0,
      .layer_count = 1,
      .aspect = RenderGraphTextureAspect::Color,
  };
  graph.AddPass<SamplePassData>(
      "sample mip",
      [texture, range](RenderGraphPassBuilder &builder, SamplePassData &data) {
        builder.SetSideEffect();
        data.source = builder.ReadSampledTexture(texture, range);
      },
      [range](const SamplePassData &data, const RenderGraphContext &) {
        return data.source.IsValid() && data.source.range == range &&
               data.source.access == RenderGraphTextureAccess::SampledRead;
      });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.resource_barriers.size(), 1u);
  EXPECT_EQ(compiled.resource_barriers.front().texture_range, range);
  EXPECT_TRUE(graph.Execute({}));
}

TEST(RenderGraphTest, CompileRejectsTextureViewOutsideDescription) {
  RenderGraph graph;
  RenderTextureDesc desc;
  desc.mip_levels = 2;
  RenderGraphTextureHandle texture = graph.CreateTexture(desc);
  texture = graph.AddPass<RenderGraphTextureHandle>(
      "produce texture",
      [texture](RenderGraphPassBuilder &builder,
                RenderGraphTextureHandle &output) {
        output = builder.WriteColor(texture).texture;
      },
      [](const RenderGraphTextureHandle &, const RenderGraphContext &) {
        return true;
      });
  graph.AddPass(
      "invalid view",
      [texture](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.ReadSampledTexture(
            texture, {.base_mip = 2, .mip_count = 1, .layer_count = 1});
      },
      [](const RenderGraphContext &) { return true; });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_FALSE(compiled.valid);
  ASSERT_EQ(compiled.diagnostics.size(), 1u);
  EXPECT_EQ(compiled.diagnostics.front().code,
            RenderGraphDiagnosticCode::InvalidSubresourceRange);
}

TEST(RenderGraphTest, StorageBufferViewCarriesByteRangeIntoBarrier) {
  RenderGraph graph;
  RenderGraphBufferHandle buffer = graph.CreateBuffer({.size = 256});
  buffer = graph.AddPass<RenderGraphBufferHandle>(
      "write buffer",
      [buffer](RenderGraphPassBuilder &builder,
               RenderGraphBufferHandle &output) {
        output = builder.WriteStorageBuffer(buffer, {.offset = 64, .size = 128})
                     .buffer;
      },
      [](const RenderGraphBufferHandle &, const RenderGraphContext &) {
        return true;
      });
  struct ReadData {
    RenderGraphBufferView view;
  };
  const RenderGraphBufferRange range = {.offset = 96, .size = 32};
  graph.AddPass<ReadData>(
      "read buffer",
      [buffer, range](RenderGraphPassBuilder &builder, ReadData &data) {
        builder.SetSideEffect();
        data.view = builder.ReadStorageBuffer(buffer, range);
      },
      [range](const ReadData &data, const RenderGraphContext &) {
        return data.view.IsValid() && data.view.range == range;
      });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.resource_barriers.size(), 1u);
  EXPECT_EQ(compiled.resource_barriers.front().buffer_range, range);
  EXPECT_TRUE(graph.Execute({}));
}

TEST(RenderGraphTest, CompileRejectsBufferViewOutsideDescription) {
  RenderGraph graph;
  RenderGraphBufferHandle buffer = graph.CreateBuffer({.size = 64});
  buffer = graph.AddPass<RenderGraphBufferHandle>(
      "write buffer",
      [buffer](RenderGraphPassBuilder &builder,
               RenderGraphBufferHandle &output) {
        output = builder.WriteStorageBuffer(buffer).buffer;
      },
      [](const RenderGraphBufferHandle &, const RenderGraphContext &) {
        return true;
      });
  graph.AddPass(
      "invalid buffer view",
      [buffer](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.ReadStorageBuffer(buffer, {.offset = 48, .size = 32});
      },
      [](const RenderGraphContext &) { return true; });

  const RenderGraphCompileResult compiled = graph.Compile();

  ASSERT_FALSE(compiled.valid);
  ASSERT_EQ(compiled.diagnostics.size(), 1u);
  EXPECT_EQ(compiled.diagnostics.front().code,
            RenderGraphDiagnosticCode::InvalidSubresourceRange);
}

TEST(RenderGraphTest, PostProcessEffectOrderHonorsBeforeAndAfterEdges) {
  std::vector<PostProcessEffectMetadata> effects = {
      {.id = "color",
       .domain = PostProcessDomain::BeforeToneMap,
       .run_after = {"bloom"}},
      {.id = "vignette", .domain = PostProcessDomain::BeforeToneMap},
      {.id = "bloom",
       .domain = PostProcessDomain::BeforeToneMap,
       .run_before = {"vignette"}},
  };
  std::vector<size_t> order;
  std::string error;

  ASSERT_TRUE(BuildPostProcessEffectOrder(
      effects, PostProcessDomain::BeforeToneMap, &order, &error));
  ASSERT_EQ(order.size(), 3u);
  EXPECT_EQ(effects[order[0]].id, "bloom");
  EXPECT_EQ(effects[order[1]].id, "color");
  EXPECT_EQ(effects[order[2]].id, "vignette");
  EXPECT_TRUE(error.empty());
}

TEST(RenderGraphTest, PostProcessTransparentBoundariesAreSortedAndUnique) {
  const std::vector<PostProcessEffectMetadata> effects = {
      {.id = "ordinary", .domain = PostProcessDomain::HDR},
      {.id = "glass_medium",
       .domain = PostProcessDomain::HDR,
       .placement = PostProcessPlacement::BeforeTransparentPriority,
       .transparent_priority = 100},
      {.id = "water_medium",
       .domain = PostProcessDomain::HDR,
       .placement = PostProcessPlacement::BeforeTransparentPriority,
       .transparent_priority = 50},
      {.id = "water_scatter",
       .domain = PostProcessDomain::HDR,
       .placement = PostProcessPlacement::BeforeTransparentPriority,
       .transparent_priority = 50},
  };

  EXPECT_EQ(BuildPostProcessTransparentBoundaryPriorities(effects),
            (std::vector<int32_t>{50, 100}));
}

TEST(RenderGraphTest, BloomPyramidBuildsMonotonicMipDescriptions) {
  RenderTextureDesc base;
  base.format = RHIFormat::R16G16B16A16_SFLOAT;
  const auto levels =
      BuildBloomPyramidDescriptions(base, 1920, 1080, 0.5f, 5);
  ASSERT_EQ(levels.size(), 5u);
  EXPECT_EQ(levels[0].width, 960u);
  EXPECT_EQ(levels[0].height, 540u);
  EXPECT_EQ(levels[1].width, 480u);
  EXPECT_EQ(levels[1].height, 270u);
  EXPECT_EQ(levels[4].width, 60u);
  EXPECT_EQ(levels[4].height, 33u);
  for (size_t level = 1; level < levels.size(); ++level) {
    EXPECT_LE(levels[level].width, levels[level - 1].width);
    EXPECT_LE(levels[level].height, levels[level - 1].height);
    EXPECT_EQ(levels[level].format, base.format);
  }
}

TEST(RenderGraphTest, BloomPyramidStopsAtOnePixelAndRejectsEmptyInput) {
  RenderTextureDesc base;
  const auto levels = BuildBloomPyramidDescriptions(base, 3, 2, 1.0f, 12);
  ASSERT_EQ(levels.size(), 2u);
  EXPECT_EQ(levels.back().width, 1u);
  EXPECT_EQ(levels.back().height, 1u);
  EXPECT_TRUE(BuildBloomPyramidDescriptions(base, 0, 8, 1.0f, 4).empty());
  EXPECT_TRUE(BuildBloomPyramidDescriptions(base, 8, 8, 1.0f, 0).empty());
}

TEST(RenderGraphTest, PostProcessEffectOrderRejectsDependencyCycle) {
  std::vector<PostProcessEffectMetadata> effects = {
      {.id = "a", .run_after = {"b"}},
      {.id = "b", .run_after = {"a"}},
  };
  std::vector<size_t> order;
  std::string error;

  EXPECT_FALSE(BuildPostProcessEffectOrder(
      effects, PostProcessDomain::BeforeToneMap, &order, &error));
  EXPECT_TRUE(order.empty());
  EXPECT_FALSE(error.empty());
}

TEST(RenderGraphTest, HistoryRegistrySwapsAndInvalidatesPerViewPairs) {
  uint32_t next_texture = 100;
  std::vector<TextureHandle> destroyed;
  PostProcessHistoryRegistry history;
  ASSERT_TRUE(history.Initialize(
      [&](const RenderTextureDesc &) {
        return TestTextureHandle(next_texture++);
      },
      [&](TextureHandle texture) { destroyed.push_back(texture); }));
  RenderTextureDesc desc;
  desc.width = 320;
  desc.height = 180;
  const PostProcessHistoryKey key = {
      .view_id = 7, .effect_id = "taa", .slot = "color"};

  RenderGraph first_graph;
  const PostProcessHistoryPair first = history.Acquire(first_graph, key, desc);
  ASSERT_TRUE(first.IsValid());
  EXPECT_FALSE(first.read_valid);
  EXPECT_NE(first.read, first.write);
  first_graph.AddPass(
      "write history",
      [write = first.write](RenderGraphPassBuilder &builder) {
        builder.WriteColor(write, RenderGraphAttachmentOps::DontCareStore());
      },
      [](const RenderGraphContext &) { return true; });
  EXPECT_TRUE(history.ScheduleCommit(first_graph, key));
  ASSERT_TRUE(first_graph.Execute({}));

  RenderGraph second_graph;
  const PostProcessHistoryPair second =
      history.Acquire(second_graph, key, desc);
  EXPECT_TRUE(second.read_valid);
  EXPECT_EQ(second.read, first.write);
  EXPECT_EQ(second.write, first.read);
  EXPECT_TRUE(history.Invalidate(key));

  RenderGraph third_graph;
  EXPECT_FALSE(history.Acquire(third_graph, key, desc).read_valid);
  EXPECT_EQ(history.RemoveView(7), 1u);
  EXPECT_EQ(history.Size(), 0u);
  EXPECT_EQ(destroyed.size(), 2u);
}

TEST(RenderGraphTest, ImportedTextureViewFlowsThroughPassAndResolve) {
  RenderGraph graph;
  RenderGraphTextureImportDesc desc;
  desc.texture.width = 32;
  desc.texture.height = 32;
  desc.initial_state = RenderGraphResourceState::SampledTextureRead;
  desc.final_state = RenderGraphResourceState::SampledTextureRead;
  const RenderGraphTextureView imported =
      graph.ImportTexture(TestTextureHandle(77), desc);
  ASSERT_TRUE(imported.IsImported());

  struct ImportedPassData {
    RenderGraphTextureView source;
  };
  graph.AddPass<ImportedPassData>(
      "read imported view",
      [imported](RenderGraphPassBuilder &builder, ImportedPassData &data) {
        builder.SetSideEffect();
        data.source = builder.ReadSampledTexture(imported);
      },
      [](const ImportedPassData &data, const RenderGraphContext &context) {
        return data.source.IsImported() &&
               context.ResolveTexture(data.source) == TestTextureHandle(77);
      });

  const RenderGraphCompileResult compiled = graph.Compile();
  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.imported_textures.size(), 1u);
  EXPECT_TRUE(graph.Execute({}));
}

TEST(RenderGraphTest, ImportedBufferViewPreservesDeclaredByteRange) {
  RenderGraph graph;
  RenderGraphBufferImportDesc desc;
  desc.buffer.size = 128;
  desc.initial_state = RenderGraphResourceState::StorageBufferRead;
  desc.final_state = RenderGraphResourceState::StorageBufferRead;
  RenderGraphBufferView imported =
      graph.ImportBuffer(TestBufferHandle(88), desc);
  imported.range = {.offset = 16, .size = 48};
  ASSERT_TRUE(imported.IsImported());
  graph.AddPass(
      "write imported buffer range",
      [imported](RenderGraphPassBuilder &builder) {
        builder.SetSideEffect();
        builder.WriteStorageBuffer(imported);
      },
      [](const RenderGraphContext &) { return true; });

  const RenderGraphCompileResult compiled = graph.Compile();
  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.resource_lifetimes.size(), 1u);
  EXPECT_EQ(compiled.resource_lifetimes.front().resource.buffer,
            TestBufferHandle(88));
}

TEST(RenderGraphTest, PassParametersRetainGraphViewsUntilPassResolution) {
  PassParameters parameters;
  RenderGraphTextureView texture;
  texture.imported_texture = TestTextureHandle(91);
  texture.range = {.base_mip = 1, .mip_count = 1};
  RenderGraphBufferView buffer;
  buffer.imported_buffer = TestBufferHandle(92);
  buffer.range = {.offset = 32, .size = 64};

  parameters.SetTexture(leisure::ParameterId::Literal("history"), texture);
  parameters.SetBuffer(leisure::ParameterId::Literal("histogram"), buffer);

  constexpr ParameterId kHistory = ParameterId::Literal("history");
  constexpr ParameterId kHistogram = ParameterId::Literal("histogram");
  ASSERT_EQ(parameters.GetGraphTexturesById().size(), 1u);
  ASSERT_EQ(parameters.GetGraphBuffersById().size(), 1u);
  EXPECT_EQ(parameters.GetGraphTexturesById().at(kHistory), texture);
  EXPECT_EQ(parameters.GetGraphBuffersById().at(kHistogram), buffer);
  EXPECT_EQ(parameters.GetTexture("history"), INVALID_TEXTURE);
  EXPECT_EQ(parameters.GetBuffers().count("histogram"), 0u);
}

TEST(RenderGraphTest, HistoryRegistryRecreatesOnDescriptionChange) {
  uint32_t next_texture = 200;
  std::vector<TextureHandle> destroyed;
  PostProcessHistoryRegistry history;
  ASSERT_TRUE(history.Initialize(
      [&](const RenderTextureDesc &) {
        return TestTextureHandle(next_texture++);
      },
      [&](TextureHandle texture) { destroyed.push_back(texture); }));
  const PostProcessHistoryKey key = {.view_id = 1, .effect_id = "exposure"};
  RenderTextureDesc desc;
  RenderGraph graph;
  const PostProcessHistoryPair before = history.Acquire(graph, key, desc);
  ASSERT_TRUE(before.IsValid());
  ASSERT_TRUE(history.Commit(key));

  desc.width = 2;
  RenderGraph resized_graph;
  const PostProcessHistoryPair after =
      history.Acquire(resized_graph, key, desc);
  ASSERT_TRUE(after.IsValid());
  EXPECT_FALSE(after.read_valid);
  EXPECT_NE(after.read, before.read);
  EXPECT_NE(after.write, before.write);
  EXPECT_EQ(destroyed.size(), 2u);
}

TEST(RenderGraphTest, FailedTemporalWriteCannotMakeAnUninitializedHistoryReadable) {
  uint32_t next_texture=300;
  PostProcessHistoryRegistry history;
  ASSERT_TRUE(history.Initialize([&](const RenderTextureDesc&){return TestTextureHandle(next_texture++);},
                                  [](TextureHandle){}));
  const PostProcessHistoryKey key{.view_id=9,.effect_id="clouds"};
  RenderGraph graph;
  RenderTextureDesc desc;
  const auto pair=history.Acquire(graph,key,desc);
  ASSERT_TRUE(pair.IsValid());
  graph.AddPass("failed cloud integration",[write=pair.write](RenderGraphPassBuilder& builder){
      builder.WriteColor(write,RenderGraphAttachmentOps::DontCareStore());
    },[](const RenderGraphContext&){return false;});
  ASSERT_TRUE(history.ScheduleCommit(graph,key));
  EXPECT_FALSE(graph.Execute({}));
  RenderGraph retry;
  EXPECT_FALSE(history.Acquire(retry,key,desc).read_valid);
}

TEST(RenderGraphTest, ClearRemovesAllPasses) {
  RenderGraph graph;
  std::vector<std::string> executed;
  RenderTextureDesc desc;
  const RenderGraphTextureHandle before_clear = graph.CreateTexture(desc);
  RenderGraphBufferDesc buffer_desc;
  const RenderGraphBufferHandle before_buffer_clear =
      graph.CreateBuffer(buffer_desc);
  ASSERT_TRUE(before_buffer_clear.IsValid());

  AddTrackedPass(&graph, "before clear", &executed,
                 [before_clear](RenderGraphPassBuilder &builder) {
                   builder.WriteColor(before_clear);
                 });
  graph.Clear();

  EXPECT_TRUE(graph.Empty());
  const RenderGraphCompileResult compiled = graph.Compile();
  ASSERT_TRUE(compiled.valid);
  EXPECT_TRUE(compiled.transient_textures.empty());
  EXPECT_TRUE(compiled.imported_textures.empty());
  EXPECT_TRUE(compiled.transient_buffers.empty());
  EXPECT_TRUE(compiled.imported_buffers.empty());
  EXPECT_TRUE(compiled.resource_lifetimes.empty());
  EXPECT_TRUE(compiled.attachment_uses.empty());
  EXPECT_TRUE(compiled.aliasing_plan.allocations.empty());
  EXPECT_TRUE(compiled.aliasing_plan.resource_allocations.empty());
  EXPECT_TRUE(graph.Execute({}));
  EXPECT_TRUE(executed.empty());

  const RenderGraphTextureHandle after_clear = graph.CreateTexture(desc);
  EXPECT_EQ(after_clear.id, 1u);
  const RenderGraphBufferHandle after_buffer_clear =
      graph.CreateBuffer(buffer_desc);
  EXPECT_EQ(after_buffer_clear.id, 1u);
}

TEST(RenderGraphTest, CompilerAndExecutorAreIndependentServices) {
  RenderGraph graph;
  bool executed = false;
  graph.AddPass(
      "service boundary",
      [](RenderGraphPassBuilder &builder) { builder.SetSideEffect(); },
      [&](const RenderGraphContext &) {
        executed = true;
        return true;
      });

  RenderGraphCompiler compiler;
  const RenderGraphCompileResult compiled = compiler.Compile(graph);
  ASSERT_TRUE(compiled.valid);
  ASSERT_EQ(compiled.passes.size(), 1u);

  RenderGraphExecutor executor;
  EXPECT_TRUE(executor.Execute(graph, {}));
  EXPECT_TRUE(executed);
}

} // namespace leisure

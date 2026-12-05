#include <leisure/core/engine.h>
#include <leisure/core/window.h>
#include <leisure/rhi/rhi_swapchain.h>

#include "../src/core/platform/desktop/framebuffer_transparency_transaction.h"
#include "../src/core/platform/desktop/mouse_passthrough_verification.h"
#include "../src/core/platform/desktop/startup_topmost_lease.h"
#include "../src/core/platform/desktop/window_reveal_cloak_transaction.h"
#include "../src/core/platform/desktop/window_reveal_external_cover_transaction.h"
#include "../src/core/startup_trace.h"
#include "../src/core/session_display_policy.h"
#include "../src/core/external_cover_handoff_policy.h"
#include "../src/core/window_reveal_startup_policy.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <utility>
#include <cstring>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#endif

namespace leisure {
namespace {

TEST(SessionDisplayNotificationTest, ExactDwordStatusAndUnalignedPayload) {
    for (const auto [raw, expected] : {
             std::pair{uint32_t{0}, SessionDisplayState::Off},
             std::pair{uint32_t{1}, SessionDisplayState::On},
             std::pair{uint32_t{2}, SessionDisplayState::Dimmed}}) {
        unsigned char bytes[sizeof(raw) + 1]{};
        std::memcpy(bytes + 1, &raw, sizeof(raw));
        EXPECT_EQ(detail::DecodeSessionDisplayNotification(bytes + 1, sizeof(raw)), expected);
    }
}

TEST(SessionDisplayNotificationTest, InvalidPayloadNeverCreatesOff) {
    const uint32_t off = 0;
    EXPECT_FALSE(detail::DecodeSessionDisplayNotification(nullptr, sizeof(off)));
    EXPECT_FALSE(detail::DecodeSessionDisplayNotification(&off, 0));
    EXPECT_FALSE(detail::DecodeSessionDisplayNotification(&off, sizeof(off) - 1));
    EXPECT_FALSE(detail::DecodeSessionDisplayNotification(&off, sizeof(off) + 1));
    for (uint32_t raw : {3u, 0xffffffffu}) {
        EXPECT_FALSE(detail::DecodeSessionDisplayNotification(&raw, sizeof(raw)));
    }
}

TEST(WindowNativeHandleTest, DefaultHandleIsInvalid) {
    const WindowNativeHandle handle;

    EXPECT_EQ(handle.type, WindowNativeHandleType::Unknown);
    EXPECT_EQ(handle.handle, nullptr);
    EXPECT_FALSE(handle.IsValid());
}

TEST(WindowNativeHandleTest, TypedNonNullHandleIsValid) {
    int sentinel = 0;
    const WindowNativeHandle handle{
        .type = WindowNativeHandleType::GLFW,
        .handle = &sentinel,
    };

    EXPECT_TRUE(handle.IsValid());
}

TEST(WindowNativeHandleTest, UnknownHandleTypeIsInvalidEvenWhenNonNull) {
    int sentinel = 0;
    const WindowNativeHandle handle{
        .type = WindowNativeHandleType::Unknown,
        .handle = &sentinel,
    };

    EXPECT_FALSE(handle.IsValid());
}

TEST(StartupTraceTest, DisabledChannelDoesNotCreateAFile) {
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        "leisure_disabled_startup_trace.csv";
    std::error_code error;
    std::filesystem::remove(path, error);
    detail::ResetStartupTraceForTesting();
    detail::WriteStartupTrace("disabled.event");
    EXPECT_FALSE(std::filesystem::exists(path));
}

TEST(StartupTraceTest, ExplicitChannelWritesQpcHeaderAndEvent) {
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        "leisure_startup_trace_test.csv";
    std::error_code error;
    std::filesystem::remove(path, error);
    ASSERT_TRUE(detail::ConfigureStartupTrace(path));
    detail::WriteStartupTrace("test.event", "value=1");
    detail::ResetStartupTraceForTesting();
    std::ifstream input(path);
    const std::string contents((std::istreambuf_iterator<char>(input)),
                               std::istreambuf_iterator<char>());
    EXPECT_NE(contents.find("qpc,qpc_frequency,event,details"),
              std::string::npos);
    EXPECT_NE(contents.find(",test.event,value=1"), std::string::npos);
    std::filesystem::remove(path, error);
}

TEST(ExternalCoverHandoffPolicyTest,
     OnlyVerifiedCoverRestorePermitsEngineToHideMain) {
    EXPECT_EQ(detail::ResolveExternalCoverHandoffAction(
                  FirstPresentHandoffResult::Completed),
              detail::ExternalCoverHandoffAction::Complete);
    EXPECT_EQ(detail::ResolveExternalCoverHandoffAction(
                  FirstPresentHandoffResult::CoverRestored),
              detail::ExternalCoverHandoffAction::
                  CancelMainAfterVerifiedCoverRestore);
    EXPECT_EQ(detail::ResolveExternalCoverHandoffAction(
                  FirstPresentHandoffResult::MainPreserved),
              detail::ExternalCoverHandoffAction::PreserveMainAndShutdown);
    EXPECT_EQ(detail::ResolveExternalCoverHandoffAction(
                  FirstPresentHandoffResult::Failed),
              detail::ExternalCoverHandoffAction::PreserveMainAndShutdown);
}

TEST(WindowDesktopContractTest, ValueTypesPreserveVirtualDesktopCoordinates) {
    const WindowBounds bounds{
        .x = -1920,
        .y = 120,
        .width = 420,
        .height = 260,
    };
    const DisplayInfo display{
        .id = R"(\\.\DISPLAY2)",
        .name = "Secondary",
        .bounds = {-1920, 0, 1920, 1080},
        .work_area = {-1920, 0, 1920, 1040},
        .content_scale_x = 1.5f,
        .content_scale_y = 1.5f,
        .primary = false,
    };
    const SystemPowerStatus power{
        .external_power = false,
        .battery_present = true,
        .battery_percent = 18,
        .battery_saver = true,
        .low_battery = true,
    };

    EXPECT_EQ(bounds.x, -1920);
    EXPECT_EQ(display.work_area.height, 1040);
    EXPECT_FLOAT_EQ(display.content_scale_x, 1.5f);
    EXPECT_EQ(power.battery_percent, 18);
    EXPECT_TRUE(power.low_battery);
}

TEST(WindowDesktopContractTest, TrayMenuCarriesStableCommandsAndSeparators) {
    TrayIconConfig tray;
    EXPECT_TRUE(tray.hide_window_on_close);
    tray.visible = true;
    tray.primary_command_id = 41;
    tray.menu_items = {
        {.id = 41, .label = "Show fish"},
        {.type = TrayMenuItemType::Separator},
        {.id = 99, .label = "Exit", .enabled = false, .checked = true},
    };

    EXPECT_EQ(tray.menu_items.size(), 3u);
    EXPECT_EQ(tray.menu_items.front().id, 41u);
    EXPECT_EQ(tray.menu_items[1].type, TrayMenuItemType::Separator);
    EXPECT_FALSE(tray.menu_items.back().enabled);
    EXPECT_TRUE(tray.menu_items.back().checked);
}

TEST(WindowMousePassthroughTest, NativeStateConfirmsRequestedState) {
    bool native_state = false;
    std::vector<bool> requested_states;

    const bool result = detail::ApplyMousePassthroughWithNativeVerification(
        true,
        [&]() -> std::optional<bool> { return native_state; },
        [&](bool requested) {
            requested_states.push_back(requested);
            native_state = requested;
        });

    EXPECT_TRUE(result);
    EXPECT_TRUE(native_state);
    ASSERT_EQ(requested_states.size(), 1u);
    EXPECT_TRUE(requested_states[0]);
}

TEST(WindowMousePassthroughTest,
     IgnoredNativeChangeReturnsFalseAndAttemptsRollback) {
    bool native_state = false;
    std::vector<bool> requested_states;

    const bool result = detail::ApplyMousePassthroughWithNativeVerification(
        true,
        [&]() -> std::optional<bool> { return native_state; },
        [&](bool requested) {
            requested_states.push_back(requested);
            if (requested_states.size() > 1u) native_state = requested;
        });

    EXPECT_FALSE(result);
    EXPECT_FALSE(native_state);
    ASSERT_EQ(requested_states.size(), 2u);
    EXPECT_TRUE(requested_states[0]);
    EXPECT_FALSE(requested_states[1]);
}

TEST(WindowMousePassthroughTest, UnreadableNativeStateRejectsWithoutMutation) {
    int apply_count = 0;

    const bool result = detail::ApplyMousePassthroughWithNativeVerification(
        true,
        []() -> std::optional<bool> { return std::nullopt; },
        [&](bool) { ++apply_count; });

    EXPECT_FALSE(result);
    EXPECT_EQ(apply_count, 0);
}

TEST(WindowFramebufferTransparencyTest,
     EnableCommitsOnlyAfterNativeSuccess) {
    bool committed = false;
    std::vector<bool> native_requests;

    const bool result = detail::ApplyFramebufferTransparencyTransaction(
        true, committed, [&](bool enabled) {
            native_requests.push_back(enabled);
            return true;
        });

    EXPECT_TRUE(result);
    EXPECT_TRUE(committed);
    ASSERT_EQ(native_requests.size(), 1u);
    EXPECT_TRUE(native_requests.front());
}

TEST(WindowFramebufferTransparencyTest,
     DisableCommitsOnlyAfterNativeSuccess) {
    bool committed = true;
    std::vector<bool> native_requests;

    const bool result = detail::ApplyFramebufferTransparencyTransaction(
        false, committed, [&](bool enabled) {
            native_requests.push_back(enabled);
            return true;
        });

    EXPECT_TRUE(result);
    EXPECT_FALSE(committed);
    ASSERT_EQ(native_requests.size(), 1u);
    EXPECT_FALSE(native_requests.front());
}

TEST(WindowFramebufferTransparencyTest,
     NativeFailureDoesNotCommitRequestedState) {
    bool committed = false;
    int native_apply_count = 0;

    const bool result = detail::ApplyFramebufferTransparencyTransaction(
        true, committed, [&](bool) {
            ++native_apply_count;
            return false;
        });

    EXPECT_FALSE(result);
    EXPECT_FALSE(committed);
    EXPECT_EQ(native_apply_count, 1);
}

TEST(WindowFramebufferTransparencyTest,
     ReassertAlwaysAppliesTheCommittedState) {
    bool requested = true;

    EXPECT_TRUE(detail::ReassertFramebufferTransparencyPolicy(
        false, [&](bool enabled) {
            requested = enabled;
            return true;
        }));
    EXPECT_FALSE(requested);
}

class StartupTopmostLeaseHarness {
public:
    detail::StartupTopmostLeaseState state;
    bool native_topmost = false;
    bool owned_foreground = false;
    bool fail_demotion_flush = false;
    int focus_requests = 0;
    std::vector<std::string> events;

    detail::StartupTopmostLeaseOperations Operations() {
        return {
            [this](bool enabled) {
                events.emplace_back(enabled ? "promote" : "demote");
                native_topmost = enabled;
                return true;
            },
            [this]() -> std::optional<bool> { return native_topmost; },
            [this]() {
                events.emplace_back(native_topmost ? "flush-topmost"
                                                   : "flush-normal");
                return !(fail_demotion_flush && !native_topmost);
            },
            [this]() { return owned_foreground; },
            [this]() {
                ++focus_requests;
                events.emplace_back("focus-request");
            },
        };
    }
};

TEST(WindowStartupTopmostLeaseTest,
     DeniedFocusRetainsLeaseUntilOwnedForegroundAppears) {
    StartupTopmostLeaseHarness harness;
    auto operations = harness.Operations();

    ASSERT_TRUE(detail::AdoptStartupTopmostLease(
        harness.state, true,
        detail::StartupTopmostLeaseLifecycle::Visible, operations));
    EXPECT_FALSE(harness.state.logical_always_on_top);
    EXPECT_TRUE(harness.state.lease_active);
    EXPECT_TRUE(harness.native_topmost);
    EXPECT_EQ(harness.focus_requests, 1);

    // Event-pump maintenance has no timeout and never repeats the activation
    // attempt while the old foreground owner remains in place.
    ASSERT_TRUE(detail::MaintainStartupTopmostLease(
        harness.state, detail::StartupTopmostLeaseLifecycle::Visible,
        operations));
    ASSERT_TRUE(detail::MaintainStartupTopmostLease(
        harness.state, detail::StartupTopmostLeaseLifecycle::Visible,
        operations));
    EXPECT_TRUE(harness.state.lease_active);
    EXPECT_TRUE(harness.native_topmost);
    EXPECT_EQ(harness.focus_requests, 1);

    harness.owned_foreground = true;
    ASSERT_TRUE(detail::MaintainStartupTopmostLease(
        harness.state, detail::StartupTopmostLeaseLifecycle::Visible,
        operations));
    EXPECT_FALSE(harness.state.lease_active);
    EXPECT_FALSE(harness.native_topmost);
    EXPECT_FALSE(harness.state.logical_always_on_top);
}

TEST(WindowStartupTopmostLeaseTest,
     NeverActivateNeverRequestsFocusAndHideReleasesLease) {
    StartupTopmostLeaseHarness harness;
    auto operations = harness.Operations();

    ASSERT_TRUE(detail::AdoptStartupTopmostLease(
        harness.state, false,
        detail::StartupTopmostLeaseLifecycle::Visible, operations));
    EXPECT_TRUE(harness.state.lease_active);
    EXPECT_TRUE(harness.native_topmost);
    EXPECT_EQ(harness.focus_requests, 0);

    ASSERT_TRUE(detail::MaintainStartupTopmostLease(
        harness.state, detail::StartupTopmostLeaseLifecycle::Hidden,
        operations));
    EXPECT_FALSE(harness.state.lease_active);
    EXPECT_FALSE(harness.native_topmost);
    EXPECT_EQ(harness.focus_requests, 0);
}

TEST(WindowStartupTopmostLeaseTest,
     LogicalAlwaysOnTopTakesOwnershipOfEffectiveTopmost) {
    StartupTopmostLeaseHarness harness;
    auto operations = harness.Operations();
    ASSERT_TRUE(detail::AdoptStartupTopmostLease(
        harness.state, false,
        detail::StartupTopmostLeaseLifecycle::Visible, operations));

    ASSERT_TRUE(detail::SetStartupLogicalAlwaysOnTop(
        harness.state, true, operations));
    EXPECT_TRUE(harness.state.logical_always_on_top);
    EXPECT_FALSE(harness.state.lease_active);
    EXPECT_TRUE(harness.native_topmost);

    ASSERT_TRUE(detail::SetStartupLogicalAlwaysOnTop(
        harness.state, false, operations));
    EXPECT_FALSE(harness.state.logical_always_on_top);
    EXPECT_FALSE(harness.state.lease_active);
    EXPECT_FALSE(harness.native_topmost);
}

TEST(WindowStartupTopmostLeaseTest,
     FailedDemotionFlushRepromotesAndKeepsLease) {
    StartupTopmostLeaseHarness harness;
    harness.native_topmost = true;
    harness.owned_foreground = true;
    harness.fail_demotion_flush = true;
    harness.state.lease_active = true;
    auto operations = harness.Operations();

    EXPECT_FALSE(detail::MaintainStartupTopmostLease(
        harness.state, detail::StartupTopmostLeaseLifecycle::Visible,
        operations));
    EXPECT_TRUE(harness.state.lease_active);
    EXPECT_TRUE(harness.native_topmost);
    EXPECT_EQ(harness.events,
              (std::vector<std::string>{"demote", "flush-normal",
                                        "promote", "flush-topmost"}));

    harness.fail_demotion_flush = false;
    ASSERT_TRUE(detail::MaintainStartupTopmostLease(
        harness.state, detail::StartupTopmostLeaseLifecycle::Visible,
        operations));
    EXPECT_FALSE(harness.state.lease_active);
    EXPECT_FALSE(harness.native_topmost);
}

TEST(WindowStartupTopmostLeaseTest,
     DesktopMinimizeAndShutdownAreExplicitReleaseTransitions) {
    for (const auto lifecycle : {
             detail::StartupTopmostLeaseLifecycle::DesktopTransition,
             detail::StartupTopmostLeaseLifecycle::Minimized,
             detail::StartupTopmostLeaseLifecycle::Shutdown}) {
        StartupTopmostLeaseHarness harness;
        auto operations = harness.Operations();
        ASSERT_TRUE(detail::AdoptStartupTopmostLease(
            harness.state, false,
            detail::StartupTopmostLeaseLifecycle::Visible, operations));
        ASSERT_TRUE(detail::MaintainStartupTopmostLease(
            harness.state, lifecycle, operations));
        EXPECT_FALSE(harness.state.lease_active);
        EXPECT_FALSE(harness.native_topmost);
    }
}

TEST(WindowRevealCloakTest, PrepareArmCommitKeepsNativeWindowShown) {
    uint32_t cloak_reasons = 0;
    bool native_visible = false;
    detail::WindowRevealCloakState state;
    auto operations = detail::WindowRevealCloakOperations{
        [&]() -> std::optional<uint32_t> { return cloak_reasons; },
        [&](bool enabled) {
            if (enabled) {
                cloak_reasons |= detail::kDwmCloakedByApplication;
            } else {
                cloak_reasons &= ~detail::kDwmCloakedByApplication;
            }
            return true;
        },
        [&]() { native_visible = true; return true; },
        [&]() { native_visible = false; return true; },
        [&]() { return native_visible; },
        []() { return true; },
    };

    const auto prepare = detail::PrepareFirstPresentRevealCloak(
        state, operations);
    EXPECT_TRUE(prepare.succeeded);
    EXPECT_TRUE(state.owns_app_cloak);
    EXPECT_TRUE(state.prepared);
    EXPECT_TRUE(native_visible);
    EXPECT_NE(cloak_reasons & detail::kDwmCloakedByApplication, 0u);

    const auto arm = detail::ArmFirstPresentRevealCloak(state, operations);
    EXPECT_TRUE(arm.succeeded);
    EXPECT_FALSE(state.owns_app_cloak);
    EXPECT_TRUE(state.prepared);
    EXPECT_TRUE(state.exposure_armed);
    EXPECT_TRUE(native_visible);
    EXPECT_EQ(cloak_reasons & detail::kDwmCloakedByApplication, 0u);

    const auto commit = detail::CommitFirstPresentRevealCloak(
        state, operations);
    EXPECT_TRUE(commit.succeeded);
    EXPECT_FALSE(state.owns_app_cloak);
    EXPECT_FALSE(state.prepared);
    EXPECT_FALSE(state.exposure_armed);
    EXPECT_TRUE(native_visible);
}

TEST(WindowRevealCloakTest, CancelHidesBeforeClearingApplicationCloak) {
    uint32_t cloak_reasons = 0;
    bool native_visible = false;
    std::vector<std::string> events;
    detail::WindowRevealCloakState state;
    auto operations = detail::WindowRevealCloakOperations{
        [&]() -> std::optional<uint32_t> { return cloak_reasons; },
        [&](bool enabled) {
            events.emplace_back(enabled ? "cloak" : "uncloak");
            if (enabled) {
                cloak_reasons |= detail::kDwmCloakedByApplication;
            } else {
                cloak_reasons &= ~detail::kDwmCloakedByApplication;
            }
            return true;
        },
        [&]() { native_visible = true; return true; },
        [&]() { events.emplace_back("hide"); native_visible = false; return true; },
        [&]() { return native_visible; },
        [&]() { events.emplace_back("flush"); return true; },
    };

    ASSERT_TRUE(detail::PrepareFirstPresentRevealCloak(
        state, operations).succeeded);
    events.clear();
    const auto cancel = detail::CancelFirstPresentRevealCloak(
        state, operations);

    EXPECT_TRUE(cancel.succeeded);
    EXPECT_FALSE(native_visible);
    EXPECT_EQ(cloak_reasons & detail::kDwmCloakedByApplication, 0u);
    ASSERT_GE(events.size(), 3u);
    EXPECT_EQ(events.front(), "hide");
    EXPECT_EQ(events.back(), "uncloak");
}

TEST(WindowRevealCloakTest,
     ArmedFailureEstablishesCleanupCloakBeforeShellRollback) {
    uint32_t cloak_reasons = 0;
    bool native_visible = false;
    std::vector<std::string> events;
    detail::WindowRevealCloakState state;
    auto operations = detail::WindowRevealCloakOperations{
        [&]() -> std::optional<uint32_t> { return cloak_reasons; },
        [&](bool enabled) {
            events.emplace_back(enabled ? "cloak" : "uncloak");
            cloak_reasons = enabled
                ? detail::kDwmCloakedByApplication : 0u;
            return true;
        },
        [&]() { native_visible = true; return true; },
        [&]() { events.emplace_back("hide"); native_visible = false; return true; },
        [&]() { return native_visible; },
        [&]() { events.emplace_back("flush"); return true; },
    };

    ASSERT_TRUE(detail::PrepareFirstPresentRevealCloak(
        state, operations).succeeded);
    ASSERT_TRUE(detail::ArmFirstPresentRevealCloak(
        state, operations).succeeded);
    ASSERT_EQ(cloak_reasons, 0u);
    events.clear();

    const auto ensure = detail::EnsureFirstPresentRevealCleanupCloak(
        state, operations);
    ASSERT_TRUE(ensure.succeeded);
    ASSERT_FALSE(events.empty());
    EXPECT_EQ(events.front(), "cloak");
    EXPECT_NE(cloak_reasons & detail::kDwmCloakedByApplication, 0u);
    EXPECT_TRUE(native_visible);

    // This represents a force-show-capable desktop/tray rollback performed by
    // the platform wrapper only after the verified cleanup barrier exists.
    events.emplace_back("shell-rollback");
    const auto cancel = detail::CancelFirstPresentRevealCloak(
        state, operations);
    EXPECT_TRUE(cancel.succeeded);
    EXPECT_FALSE(native_visible);
    EXPECT_EQ(cloak_reasons, 0u);
    const auto shell = std::find(events.begin(), events.end(),
                                 "shell-rollback");
    const auto hide = std::find(events.begin(), events.end(), "hide");
    EXPECT_NE(shell, events.end());
    EXPECT_NE(hide, events.end());
    EXPECT_LT(shell, hide);
}

TEST(WindowRevealCloakTest, FailedNativeShowCleansUpWithoutExposure) {
    uint32_t cloak_reasons = 0;
    bool native_visible = false;
    detail::WindowRevealCloakState state;
    auto operations = detail::WindowRevealCloakOperations{
        [&]() -> std::optional<uint32_t> { return cloak_reasons; },
        [&](bool enabled) {
            cloak_reasons = enabled ? detail::kDwmCloakedByApplication : 0u;
            return true;
        },
        []() { return false; },
        [&]() { native_visible = false; return true; },
        [&]() { return native_visible; },
        []() { return true; },
    };

    const auto result = detail::PrepareFirstPresentRevealCloak(
        state, operations);
    EXPECT_FALSE(result.succeeded);
    EXPECT_TRUE(result.cleanup_attempted);
    EXPECT_TRUE(result.cleanup_succeeded);
    EXPECT_FALSE(native_visible);
    EXPECT_EQ(cloak_reasons, 0u);
    EXPECT_FALSE(state.owns_app_cloak);
}

TEST(WindowRevealCloakTest, FailedRevealRecloaksAndHides) {
    uint32_t cloak_reasons = 0;
    bool native_visible = false;
    bool inject_shell_cloak_after_uncloak = false;
    detail::WindowRevealCloakState state;
    auto operations = detail::WindowRevealCloakOperations{
        [&]() -> std::optional<uint32_t> { return cloak_reasons; },
        [&](bool enabled) {
            cloak_reasons = enabled ? detail::kDwmCloakedByApplication : 0u;
            if (!enabled && inject_shell_cloak_after_uncloak) {
                cloak_reasons = 0x00000002u;
            }
            return true;
        },
        [&]() { native_visible = true; return true; },
        [&]() { native_visible = false; return true; },
        [&]() { return native_visible; },
        []() { return true; },
    };

    ASSERT_TRUE(detail::PrepareFirstPresentRevealCloak(
        state, operations).succeeded);
    inject_shell_cloak_after_uncloak = true;
    const auto arm = detail::ArmFirstPresentRevealCloak(state, operations);
    EXPECT_FALSE(arm.succeeded);
    EXPECT_EQ(arm.error,
              detail::WindowRevealCloakError::ArmVerificationFailed);

    inject_shell_cloak_after_uncloak = false;
    ASSERT_TRUE(detail::CancelFirstPresentRevealCloak(
        state, operations).succeeded);
    ASSERT_TRUE(detail::PrepareFirstPresentRevealCloak(
        state, operations).succeeded);
    ASSERT_TRUE(detail::ArmFirstPresentRevealCloak(
        state, operations).succeeded);
    cloak_reasons = 0x00000002u;
    const auto result = detail::CommitFirstPresentRevealCloak(
        state, operations);
    EXPECT_FALSE(result.succeeded);
    EXPECT_TRUE(result.cleanup_attempted);
    EXPECT_TRUE(result.cleanup_succeeded);
    EXPECT_FALSE(native_visible);
    EXPECT_TRUE(state.owns_app_cloak);
    EXPECT_TRUE(state.prepared);
    EXPECT_NE(cloak_reasons & detail::kDwmCloakedByApplication, 0u);

    cloak_reasons &= ~0x00000002u;
    const auto cancel = detail::CancelFirstPresentRevealCloak(
        state, operations);
    EXPECT_TRUE(cancel.succeeded);
    EXPECT_FALSE(native_visible);
    EXPECT_EQ(cloak_reasons & detail::kDwmCloakedByApplication, 0u);
}

TEST(WindowRevealExternalCoverTest, ArmShowsOnlyAfterHiddenPreparation) {
    bool native_visible = false;
    std::vector<std::string> events;
    detail::WindowRevealExternalCoverState state;
    auto operations = detail::WindowRevealExternalCoverOperations{
        [&]() {
            events.emplace_back("arm-show");
            native_visible = true;
            return true;
        },
        [&]() {
            events.emplace_back("materialize");
            return true;
        },
        [&]() {
            events.emplace_back("hide");
            native_visible = false;
            return true;
        },
        [&]() { return native_visible; },
        [&]() {
            events.emplace_back("flush");
            return true;
        },
    };

    ASSERT_TRUE(detail::PrepareExternalCoverReveal(state, operations).
                    succeeded);
    EXPECT_FALSE(native_visible);
    events.clear();
    ASSERT_TRUE(detail::ArmExternalCoverReveal(state, operations).succeeded);
    EXPECT_TRUE(native_visible);
    EXPECT_EQ(events, (std::vector<std::string>{"arm-show", "materialize",
                                                 "flush"}));
    ASSERT_TRUE(detail::CommitExternalCoverReveal(state, operations).
                    succeeded);
    EXPECT_TRUE(native_visible);
    EXPECT_FALSE(state.prepared);
    EXPECT_FALSE(state.visible_under_cover);
}

TEST(WindowRevealExternalCoverTest, FailedVisiblePresentRestagesHidden) {
    bool native_visible = false;
    detail::WindowRevealExternalCoverState state;
    auto operations = detail::WindowRevealExternalCoverOperations{
        [&]() {
            native_visible = true;
            return true;
        },
        []() { return true; },
        [&]() {
            native_visible = false;
            return true;
        },
        [&]() { return native_visible; },
        []() { return true; },
    };

    ASSERT_TRUE(detail::PrepareExternalCoverReveal(state, operations).
                    succeeded);
    ASSERT_TRUE(detail::ArmExternalCoverReveal(state, operations).succeeded);
    EXPECT_EQ(detail::ResolveExternalCoverAfterPresent(true, false),
              detail::ExternalCoverPresentAction::RestageHidden);
    ASSERT_TRUE(detail::CancelExternalCoverReveal(state, operations).
                    succeeded);
    EXPECT_FALSE(native_visible);
    ASSERT_TRUE(detail::PrepareExternalCoverReveal(state, operations).
                    succeeded);
}

TEST(WindowRevealExternalCoverTest,
     ArmMaterializesBeforeFlushAndThenVerifiesVisibility) {
    bool native_visible = false;
    std::vector<std::string> events;
    detail::WindowRevealExternalCoverState state;
    auto operations = detail::WindowRevealExternalCoverOperations{
        [&]() {
            events.emplace_back("show");
            native_visible = true;
            return true;
        },
        [&]() {
            events.emplace_back("materialize");
            return true;
        },
        [&]() {
            events.emplace_back("hide");
            native_visible = false;
            return true;
        },
        [&]() {
            events.emplace_back("readback");
            return native_visible;
        },
        [&]() {
            events.emplace_back("flush");
            return true;
        },
    };

    ASSERT_TRUE(detail::PrepareExternalCoverReveal(state, operations).
                    succeeded);
    events.clear();
    ASSERT_TRUE(detail::ArmExternalCoverReveal(state, operations).succeeded);
    EXPECT_EQ(events, (std::vector<std::string>{
                          "readback", "show", "materialize", "flush",
                          "readback"}));
}

TEST(WindowRevealExternalCoverTest,
     EveryArmFailureRollsBackHideReadbackFlushReadbackAndStaysRetryable) {
    enum class Failure { Show, Materialize, Flush, Readback };
    for (const Failure failure : {Failure::Show, Failure::Materialize,
                                  Failure::Flush, Failure::Readback}) {
        bool native_visible = false;
        int flush_calls = 0;
        bool fail_visible_readback_once = failure == Failure::Readback;
        std::vector<std::string> events;
        detail::WindowRevealExternalCoverState state;
        auto operations = detail::WindowRevealExternalCoverOperations{
            [&]() {
                events.emplace_back("show");
                native_visible = failure != Failure::Show;
                return failure != Failure::Show;
            },
            [&]() {
                events.emplace_back("materialize");
                return failure != Failure::Materialize;
            },
            [&]() {
                events.emplace_back("hide");
                native_visible = false;
                return true;
            },
            [&]() {
                events.emplace_back("readback");
                if (native_visible && fail_visible_readback_once) {
                    fail_visible_readback_once = false;
                    return false;
                }
                return native_visible;
            },
            [&]() {
                events.emplace_back("flush");
                ++flush_calls;
                return failure != Failure::Flush || flush_calls > 1;
            },
        };

        ASSERT_TRUE(detail::PrepareExternalCoverReveal(state, operations).
                        succeeded);
        events.clear();
        const auto result =
            detail::ArmExternalCoverReveal(state, operations);
        EXPECT_FALSE(result.succeeded);
        EXPECT_TRUE(detail::IsWindowRevealExternalCoverArmRetryable(result));
        EXPECT_TRUE(state.prepared);
        EXPECT_FALSE(state.visible_under_cover);
        EXPECT_FALSE(native_visible);
        const std::vector<std::string> rollback_tail = {
            "hide", "readback", "flush", "readback"};
        ASSERT_GE(events.size(), rollback_tail.size());
        EXPECT_TRUE(std::equal(rollback_tail.begin(), rollback_tail.end(),
                              events.end() - rollback_tail.size()));
    }
}

TEST(WindowRevealExternalCoverTest,
     RollbackFlushFailureIsFatalAndCancelRetriesFlushWhileHidden) {
    bool native_visible = false;
    bool allow_flush = false;
    std::vector<std::string> events;
    detail::WindowRevealExternalCoverState state;
    auto operations = detail::WindowRevealExternalCoverOperations{
        [&]() {
            events.emplace_back("show");
            native_visible = true;
            return true;
        },
        [&]() {
            events.emplace_back("materialize");
            return false;
        },
        [&]() {
            events.emplace_back("hide");
            native_visible = false;
            return true;
        },
        [&]() {
            events.emplace_back("readback");
            return native_visible;
        },
        [&]() {
            events.emplace_back("flush");
            return allow_flush;
        },
    };

    ASSERT_TRUE(detail::PrepareExternalCoverReveal(state, operations).
                    succeeded);
    events.clear();
    const auto arm = detail::ArmExternalCoverReveal(state, operations);
    EXPECT_EQ(arm.error, detail::WindowRevealExternalCoverError::
                             RollbackCompositorFlushFailed);
    EXPECT_FALSE(detail::IsWindowRevealExternalCoverArmRetryable(arm));
    EXPECT_EQ(events, (std::vector<std::string>{
                          "readback", "show", "materialize", "hide",
                          "readback", "flush"}));
    EXPECT_TRUE(state.prepared);
    EXPECT_FALSE(state.visible_under_cover);

    events.clear();
    const auto failed_cancel =
        detail::CancelExternalCoverReveal(state, operations);
    EXPECT_EQ(failed_cancel.error,
              detail::WindowRevealExternalCoverError::
                  CompositorFlushFailed);
    EXPECT_EQ(events,
              (std::vector<std::string>{"readback", "flush"}));
    EXPECT_TRUE(state.prepared);

    allow_flush = true;
    events.clear();
    ASSERT_TRUE(detail::CancelExternalCoverReveal(state, operations).
                    succeeded);
    EXPECT_EQ(events, (std::vector<std::string>{
                          "readback", "flush", "readback"}));
    EXPECT_FALSE(state.prepared);
}

TEST(WindowRevealExternalCoverTest,
     RollbackHiddenReadbackFailureIsFatalAndKeepsPreparedState) {
    bool native_visible = false;
    detail::WindowRevealExternalCoverState state;
    auto operations = detail::WindowRevealExternalCoverOperations{
        [&]() {
            native_visible = true;
            return true;
        },
        []() { return false; },
        [&]() {
            // Simulate a native hide call that returned but did not change
            // compositor-visible native state.
            return true;
        },
        [&]() { return native_visible; },
        []() { return true; },
    };

    ASSERT_TRUE(detail::PrepareExternalCoverReveal(state, operations).
                    succeeded);
    const auto arm = detail::ArmExternalCoverReveal(state, operations);
    EXPECT_EQ(arm.error, detail::WindowRevealExternalCoverError::
                             RollbackVisibilityVerificationFailed);
    EXPECT_FALSE(detail::IsWindowRevealExternalCoverArmRetryable(arm));
    EXPECT_TRUE(state.prepared);
    EXPECT_FALSE(state.visible_under_cover);
}

TEST(WindowRevealExternalCoverTest,
     RollbackPostFlushReadbackFailureIsFatalAndKeepsPreparedState) {
    bool native_visible = false;
    detail::WindowRevealExternalCoverState state;
    auto operations = detail::WindowRevealExternalCoverOperations{
        [&]() {
            native_visible = true;
            return true;
        },
        []() { return false; },
        [&]() {
            native_visible = false;
            return true;
        },
        [&]() { return native_visible; },
        [&]() {
            native_visible = true;
            return true;
        },
    };

    ASSERT_TRUE(detail::PrepareExternalCoverReveal(state, operations).
                    succeeded);
    const auto arm = detail::ArmExternalCoverReveal(state, operations);
    EXPECT_EQ(arm.error, detail::WindowRevealExternalCoverError::
                             RollbackVisibilityVerificationFailed);
    EXPECT_FALSE(detail::IsWindowRevealExternalCoverArmRetryable(arm));
    EXPECT_TRUE(state.prepared);
    EXPECT_FALSE(state.visible_under_cover);
}

TEST(WindowRevealExternalCoverTest,
     CancelPostFlushReadbackFailureKeepsPreparedStateForRetry) {
    bool native_visible = false;
    bool resurface_after_flush = true;
    detail::WindowRevealExternalCoverState state{.prepared = true};
    auto operations = detail::WindowRevealExternalCoverOperations{
        []() { return true; },
        []() { return true; },
        [&]() {
            native_visible = false;
            return true;
        },
        [&]() { return native_visible; },
        [&]() {
            native_visible = resurface_after_flush;
            return true;
        },
    };

    const auto failed = detail::CancelExternalCoverReveal(state, operations);
    EXPECT_EQ(failed.error, detail::WindowRevealExternalCoverError::
                                VisibilityVerificationFailed);
    EXPECT_TRUE(state.prepared);

    resurface_after_flush = false;
    ASSERT_TRUE(detail::CancelExternalCoverReveal(state, operations).
                    succeeded);
    EXPECT_FALSE(state.prepared);
}

TEST(WindowRevealExternalCoverTest,
     HandoffUsesFrameRenderedStrictlyAfterArm) {
    std::vector<std::string> events = {
        "warmup-render", "warmup-submit", "warmup-fence",
        "warmup-present",
    };
    ASSERT_EQ(detail::ResolveExternalCoverAfterPresent(false, true),
              detail::ExternalCoverPresentAction::ArmForNextFrame);
    events.emplace_back("arm");
    events.emplace_back("render");
    events.emplace_back("submit");
    events.emplace_back("fence");
    events.emplace_back("present");
    ASSERT_EQ(detail::ResolveExternalCoverAfterPresent(true, true),
              detail::ExternalCoverPresentAction::Handoff);
    events.emplace_back("handoff");

    const auto index_of = [&](const char* name) {
        return std::find(events.begin(), events.end(), name);
    };
    const auto arm = index_of("arm");
    const auto render = index_of("render");
    const auto submit = index_of("submit");
    const auto fence = index_of("fence");
    const auto present = index_of("present");
    const auto handoff = index_of("handoff");
    ASSERT_NE(arm, events.end());
    ASSERT_NE(handoff, events.end());
    EXPECT_LT(arm, render);
    EXPECT_LT(render, submit);
    EXPECT_LT(submit, fence);
    EXPECT_LT(fence, present);
    EXPECT_LT(present, handoff);
}

#if defined(_WIN32)
constexpr wchar_t kTrayOwnerClassName[] =
    L"LeisureEngineTrayMenuOwnerWindowV1";

HWND RootOwnerOrSelf(HWND window) {
    if (!window) return nullptr;
    HWND root = GetAncestor(window, GA_ROOTOWNER);
    return root ? root : window;
}

BOOL CALLBACK FindTrayOwnerWindow(HWND window, LPARAM result) {
    wchar_t class_name[96]{};
    if (GetClassNameW(window, class_name, 96) > 0 &&
        std::wstring_view(class_name) == kTrayOwnerClassName) {
        *reinterpret_cast<HWND*>(result) = window;
        return FALSE;
    }
    return TRUE;
}

HWND FindCurrentThreadTrayOwner() {
    HWND result = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), FindTrayOwnerWindow,
                      reinterpret_cast<LPARAM>(&result));
    return result;
}

class ScopedDesktopTestWindow {
public:
    explicit ScopedDesktopTestWindow(HWND handle, HWND render_child = nullptr,
                                     HWND recovery_parent = nullptr)
        : handle_(handle), render_child_(render_child),
          recovery_parent_(recovery_parent) {}

    ~ScopedDesktopTestWindow() {
        if (!IsWindow(handle_)) return;
        // An ASSERT may exit a test before automatic recovery. Destroying the
        // injected host while it still parents GLFW would destroy the render
        // HWND too, leaving GLFW with a stale native handle during teardown.
        if (IsWindow(render_child_) && GetParent(render_child_) == handle_) {
            ShowWindow(render_child_, SW_HIDE);
            SetParent(render_child_, IsWindow(recovery_parent_)
                                         ? recovery_parent_ : nullptr);
            if (GetParent(render_child_) == handle_) return;
        }
        DestroyWindow(handle_);
    }

    ScopedDesktopTestWindow(const ScopedDesktopTestWindow&) = delete;
    ScopedDesktopTestWindow& operator=(const ScopedDesktopTestWindow&) = delete;

    HWND Get() const { return handle_; }

private:
    HWND handle_ = nullptr;
    HWND render_child_ = nullptr;
    HWND recovery_parent_ = nullptr;
};

HWND CreateHiddenDesktopFaultHost() {
    return CreateWindowExW(
        WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC",
        L"Leisure desktop recovery test host", WS_POPUP, 0, 0, 160, 120,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
}

template <typename Predicate>
bool PumpWindowUntil(IWindow& window, Predicate ready) {
    const ULONGLONG deadline = GetTickCount64() + 2500;
    do {
        if (!window.Update()) return false;
        if (ready()) return true;
        Sleep(25);
    } while (GetTickCount64() < deadline);
    return false;
}

bool DesktopChildFillsHost(HWND child, HWND host) {
    if (GetParent(child) != host) return false;
    RECT host_client{};
    RECT child_rect{};
    if (!GetClientRect(host, &host_client) ||
        !GetWindowRect(child, &child_rect)) return false;
    POINT host_origin{};
    if (!ClientToScreen(host, &host_origin)) return false;
    return child_rect.left == host_origin.x &&
           child_rect.top == host_origin.y &&
           child_rect.right - child_rect.left ==
               host_client.right - host_client.left &&
           child_rect.bottom - child_rect.top ==
               host_client.bottom - host_client.top;
}

TEST(WindowDesktopRecoveryNativeTest,
     PrimaryDisplayCoverageRepairsGeometryAndPreservesExplicitHide) {
    WindowConfig config;
    config.title = "Leisure primary desktop coverage native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.decorated = false;
    config.activation_policy = WindowActivationPolicy::NeverActivate;
    auto window = CreatePlatformWindow(config);
    ASSERT_TRUE(window && window->Initialize());
    EXPECT_EQ(window->GetDesktopBackgroundExtent(), DesktopBackgroundExtent::VirtualDesktop);
    ASSERT_TRUE(window->SetDesktopBackgroundExtent(DesktopBackgroundExtent::PrimaryDisplay));
    const auto normal_bounds = window->GetBounds();
    HWND hwnd = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(hwnd, nullptr);
    const HWND foreground = GetForegroundWindow();
    if (!window->SetDesktopIntegration(DesktopIntegrationMode::DesktopBackground))
        GTEST_SKIP() << "Windows shell exposed no usable primary-display host";
    EXPECT_FALSE(window->SetDesktopBackgroundExtent(DesktopBackgroundExtent::VirtualDesktop));
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    ASSERT_TRUE(GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &info));
    const auto covers_primary = [&]() {
        RECT current{};
        return GetWindowRect(hwnd, &current) && EqualRect(&current, &info.rcMonitor);
    };
    EXPECT_TRUE(covers_primary());
    ASSERT_TRUE(window->SetVisible(false));
    ASSERT_TRUE(SetWindowPos(hwnd, nullptr, 17, 29, 64, 48,
                            SWP_NOACTIVATE | SWP_NOZORDER));
    ASSERT_TRUE(PumpWindowUntil(*window, covers_primary));
    EXPECT_EQ(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE, 0);
    EXPECT_EQ(GetForegroundWindow(), foreground);
    ASSERT_TRUE(window->SetDesktopIntegration(DesktopIntegrationMode::Normal));
    EXPECT_EQ(window->GetBounds(), normal_bounds);
    EXPECT_EQ(GetForegroundWindow(), foreground);
    window->SetVisible(false);
}

TEST(WindowDesktopRecoveryNativeTest,
     HiddenParentRecoversVisibleChildAndPreservesNormalSnapshot) {
    WindowConfig config;
    config.title = "Leisure hidden desktop parent recovery native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.decorated = false;
    config.activation_policy = WindowActivationPolicy::NeverActivate;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    HWND hwnd = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(hwnd, nullptr);
    ASSERT_TRUE(window->SetVisible(true));
    const auto normal_bounds = window->GetBounds();
    ASSERT_TRUE(normal_bounds.has_value());
    const HWND normal_parent = GetParent(hwnd);
    const LONG_PTR normal_style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    const LONG_PTR normal_ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    const HWND foreground_before = GetForegroundWindow();
    if (!window->SetDesktopIntegration(
            DesktopIntegrationMode::DesktopBackground)) {
        GTEST_SKIP() << "Windows shell exposed no usable desktop host";
    }
    HWND desktop_host = GetParent(hwnd);
    ASSERT_NE(desktop_host, nullptr);
    ASSERT_TRUE(IsWindowVisible(desktop_host));

    ScopedDesktopTestWindow fault_host(
        CreateHiddenDesktopFaultHost(), hwnd, desktop_host);
    ASSERT_NE(fault_host.Get(), nullptr);
    ASSERT_EQ(SetParent(hwnd, fault_host.Get()), desktop_host);
    ASSERT_EQ(GetParent(hwnd), fault_host.Get());
    ASSERT_NE(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE, 0);
    // This is the reported failure: the child still requests visibility, but
    // a hidden desktop ancestor suppresses the effective visibility query.
    ASSERT_FALSE(IsWindowVisible(hwnd));
    ASSERT_FALSE(window->IsVisible());

    ASSERT_TRUE(PumpWindowUntil(*window, [&]() {
        return DesktopChildFillsHost(hwnd, desktop_host) &&
               IsWindowVisible(hwnd);
    }));
    EXPECT_EQ(window->GetDesktopIntegration(),
              DesktopIntegrationMode::DesktopBackground);
    EXPECT_NE(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE, 0);
    EXPECT_TRUE(window->IsVisible());
    EXPECT_EQ(GetForegroundWindow(), foreground_before);

    ASSERT_TRUE(window->SetDesktopIntegration(DesktopIntegrationMode::Normal));
    EXPECT_EQ(GetParent(hwnd), normal_parent);
    EXPECT_EQ(window->GetBounds(), normal_bounds);
    EXPECT_EQ(GetWindowLongPtrW(hwnd, GWL_STYLE), normal_style);
    EXPECT_EQ(GetWindowLongPtrW(hwnd, GWL_EXSTYLE), normal_ex_style);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    EXPECT_TRUE(window->SetVisible(false));
}

TEST(WindowDesktopRecoveryNativeTest,
     ExplicitlyHiddenChildStaysHiddenAfterHostRecovery) {
    WindowConfig config;
    config.title = "Leisure hidden child desktop recovery native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.decorated = false;
    config.activation_policy = WindowActivationPolicy::NeverActivate;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    HWND hwnd = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(hwnd, nullptr);
    if (!window->SetDesktopIntegration(
            DesktopIntegrationMode::DesktopBackground)) {
        GTEST_SKIP() << "Windows shell exposed no usable desktop host";
    }
    ASSERT_TRUE(window->SetVisible(false));
    HWND desktop_host = GetParent(hwnd);
    ASSERT_NE(desktop_host, nullptr);
    const HWND foreground_before = GetForegroundWindow();
    ScopedDesktopTestWindow fault_host(
        CreateHiddenDesktopFaultHost(), hwnd, desktop_host);
    ASSERT_NE(fault_host.Get(), nullptr);
    ASSERT_EQ(SetParent(hwnd, fault_host.Get()), desktop_host);
    ASSERT_EQ(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE, 0);

    ASSERT_TRUE(PumpWindowUntil(*window, [&]() {
        return DesktopChildFillsHost(hwnd, desktop_host);
    }));
    EXPECT_EQ(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE, 0);
    EXPECT_FALSE(IsWindowVisible(hwnd));
    EXPECT_FALSE(window->IsVisible());
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    EXPECT_EQ(window->GetDesktopIntegration(),
              DesktopIntegrationMode::DesktopBackground);
}

TEST(WindowDesktopRecoveryNativeTest,
     RepairsDesktopChildGeometryAndSiblingOrderWithoutActivation) {
    WindowConfig config;
    config.title = "Leisure desktop child bounds recovery native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.decorated = false;
    config.activation_policy = WindowActivationPolicy::NeverActivate;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    HWND hwnd = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(hwnd, nullptr);
    if (!window->SetDesktopIntegration(
            DesktopIntegrationMode::DesktopBackground)) {
        GTEST_SKIP() << "Windows shell exposed no usable desktop host";
    }
    ASSERT_TRUE(window->SetVisible(false));
    HWND desktop_host = GetParent(hwnd);
    ASSERT_NE(desktop_host, nullptr);
    wchar_t host_class[96]{};
    ASSERT_GT(GetClassNameW(desktop_host, host_class, 96), 0);
    const bool belongs_at_top = std::wstring_view(host_class) == L"WorkerW";
    const UINT obstructing_direction = belongs_at_top ? GW_HWNDPREV
                                                     : GW_HWNDNEXT;
    const HWND foreground_before = GetForegroundWindow();
    ASSERT_TRUE(SetWindowPos(hwnd, nullptr, 17, 23, 47, 31,
                             SWP_NOACTIVATE | SWP_NOZORDER));
    ASSERT_FALSE(DesktopChildFillsHost(hwnd, desktop_host));
    ASSERT_TRUE(PumpWindowUntil(*window, [&]() {
        return DesktopChildFillsHost(hwnd, desktop_host);
    }));
    EXPECT_EQ(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE, 0);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);

    // Keep geometry healthy for this second fault so a geometry-only health
    // check cannot accidentally satisfy the sibling-order regression.
    ScopedDesktopTestWindow sibling(CreateWindowExW(
        WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC",
        L"Leisure desktop recovery test sibling", WS_CHILD | WS_VISIBLE,
        0, 0, 1, 1, desktop_host, nullptr, GetModuleHandleW(nullptr), nullptr));
    ASSERT_NE(sibling.Get(), nullptr);
    ASSERT_TRUE(SetWindowPos(
        hwnd, belongs_at_top ? HWND_BOTTOM : HWND_TOP, 0, 0, 0, 0,
        SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE));
    ASSERT_TRUE(DesktopChildFillsHost(hwnd, desktop_host));
    ASSERT_NE(GetWindow(hwnd, obstructing_direction), nullptr);

    ASSERT_TRUE(PumpWindowUntil(*window, [&]() {
        return DesktopChildFillsHost(hwnd, desktop_host) &&
               GetWindow(hwnd, obstructing_direction) == nullptr;
    }));
    EXPECT_EQ(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE, 0);
    EXPECT_FALSE(window->IsVisible());
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
}

TEST(WindowDesktopRecoveryNativeTest,
     TaskbarCreatedOnIndependentTrayOwnerDefersRecoveryToUpdate) {
    WindowConfig config;
    config.title = "Leisure tray desktop recovery native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.decorated = false;
    config.activation_policy = WindowActivationPolicy::NeverActivate;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    HWND hwnd = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(hwnd, nullptr);
    TrayIconConfig tray;
    tray.visible = true;
    tray.tooltip = "Leisure desktop recovery native smoke";
    ASSERT_TRUE(window->SetTrayIcon(tray));
    HWND tray_owner = FindCurrentThreadTrayOwner();
    ASSERT_NE(tray_owner, nullptr);
    ASSERT_NE(tray_owner, hwnd);
    ASSERT_FALSE(IsWindowVisible(tray_owner));
    if (!window->SetDesktopIntegration(
            DesktopIntegrationMode::DesktopBackground)) {
        GTEST_SKIP() << "Windows shell exposed no usable desktop host";
    }
    ASSERT_TRUE(window->SetVisible(true));
    ASSERT_TRUE(window->Update());
    HWND desktop_host = GetParent(hwnd);
    ASSERT_NE(desktop_host, nullptr);
    const HWND foreground_before = GetForegroundWindow();
    ScopedDesktopTestWindow fault_host(
        CreateHiddenDesktopFaultHost(), hwnd, desktop_host);
    ASSERT_NE(fault_host.Get(), nullptr);
    ASSERT_EQ(SetParent(hwnd, fault_host.Get()), desktop_host);
    ASSERT_FALSE(IsWindowVisible(hwnd));

    const UINT taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    ASSERT_NE(taskbar_created, 0u);
    SendMessageW(tray_owner, taskbar_created, 0, 0);
    // Shell notification dispatch must not reparent recursively inside a
    // native callback; Update consumes the invalidation on the event thread.
    ASSERT_EQ(GetParent(hwnd), fault_host.Get());
    ASSERT_TRUE(window->Update());
    EXPECT_TRUE(DesktopChildFillsHost(hwnd, desktop_host));
    EXPECT_TRUE(IsWindowVisible(hwnd));
    EXPECT_NE(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_VISIBLE, 0);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    EXPECT_EQ(FindCurrentThreadTrayOwner(), tray_owner);
    EXPECT_FALSE(IsWindowVisible(tray_owner));
    EXPECT_TRUE(window->SetTrayIcon({}));
    EXPECT_TRUE(window->SetVisible(false));
}

TEST(WindowFramebufferTransparencyNativeTest,
     HiddenCapableWindowAppliesOpaquePolicyAndRoundTrips) {
    WindowConfig config;
    config.title = "Leisure framebuffer transparency native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.transparent = false;
    config.transparent_framebuffer = true;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    // Initialization succeeds only after the GLFW-enabled full-window blur
    // has been explicitly disabled to match the logical opaque state.
    ASSERT_TRUE(window->Initialize());
    ASSERT_FALSE(window->IsVisible());
    EXPECT_FALSE(window->IsTransparent());

    HWND hwnd = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(hwnd, nullptr);
    EXPECT_TRUE(window->SetTransparent(true));
    EXPECT_TRUE(window->IsTransparent());
    SendMessageW(hwnd, WM_DWMCOMPOSITIONCHANGED, 0, 0);
    EXPECT_FALSE(window->ShouldClose());

    EXPECT_TRUE(window->SetTransparent(false));
    EXPECT_FALSE(window->IsTransparent());
    SendMessageW(hwnd, WM_DWMCOLORIZATIONCOLORCHANGED, 0, 0);
    EXPECT_FALSE(window->ShouldClose());
}

TEST(WindowTrayOwnerNativeTest,
     ClosePolicyPreservesLegacyHideAndAllowsSaveVeto) {
    WindowConfig config;
    config.title = "Leisure tray close policy native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.activation_policy = WindowActivationPolicy::NeverActivate;
    auto window = CreatePlatformWindow(config);
    ASSERT_TRUE(window && window->Initialize());
    HWND render_window = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(render_window, nullptr);

    int close_calls = 0;
    bool save_succeeded = false;
    window->SetCloseCallback([&]() {
        ++close_calls;
        return save_succeeded;
    });
    TrayIconConfig tray;
    EXPECT_TRUE(tray.hide_window_on_close);
    tray.visible = true;
    tray.tooltip = "Leisure close policy validation";
    tray.hide_window_on_close = false;
    ASSERT_TRUE(window->SetTrayIcon(tray));
    ASSERT_TRUE(window->SetVisible(true));

    // A failed save keeps both the window and event loop available.
    SendMessageW(render_window, WM_CLOSE, 0, 0);
    EXPECT_EQ(close_calls, 1);
    EXPECT_FALSE(window->ShouldClose());
    EXPECT_TRUE(window->IsVisible());

    // The default tray policy hides without invoking the close callback.
    tray.hide_window_on_close = true;
    ASSERT_TRUE(window->SetTrayIcon(tray));
    SendMessageW(render_window, WM_CLOSE, 0, 0);
    EXPECT_EQ(close_calls, 1);
    EXPECT_FALSE(window->ShouldClose());
    EXPECT_FALSE(window->IsVisible());

    // Returning to ordinary editing can later accept the same close request.
    tray.hide_window_on_close = false;
    ASSERT_TRUE(window->SetTrayIcon(tray));
    ASSERT_TRUE(window->SetVisible(true));
    save_succeeded = true;
    SendMessageW(render_window, WM_CLOSE, 0, 0);
    EXPECT_EQ(close_calls, 2);
    EXPECT_TRUE(window->ShouldClose());
    EXPECT_TRUE(window->SetTrayIcon({}));
}

TEST(WindowTrayOwnerNativeTest,
     RefreshRepublishesOnlyItsOwnIconAfterSilentShellRemoval) {
    WindowConfig config;
    config.title = "Leisure silent tray removal native smoke";
    config.visible = false;
    config.activation_policy = WindowActivationPolicy::NeverActivate;
    auto window = CreatePlatformWindow(config);
    ASSERT_TRUE(window && window->Initialize());
    TrayIconConfig tray;
    tray.visible = true;
    tray.tooltip = "Leisure tray recovery validation";
    ASSERT_TRUE(window->SetTrayIcon(tray));
    const HWND owner = FindCurrentThreadTrayOwner();
    ASSERT_NE(owner, nullptr);
    const HWND foreground = GetForegroundWindow();
    NOTIFYICONDATAW icon{};
    icon.cbSize = sizeof(icon);
    icon.hWnd = owner;
    icon.uID = 1;
    // Remove only the icon created by this test, without a TaskbarCreated
    // broadcast. The next production refresh must repair its missing entry.
    ASSERT_TRUE(Shell_NotifyIconW(NIM_DELETE, &icon));
    EXPECT_TRUE(window->SetTrayIcon(tray));
    EXPECT_TRUE(Shell_NotifyIconW(NIM_MODIFY, &icon));
    EXPECT_EQ(FindCurrentThreadTrayOwner(), owner);
    EXPECT_FALSE(IsWindowVisible(owner));
    EXPECT_EQ(GetForegroundWindow(), foreground);
    EXPECT_TRUE(window->SetTrayIcon({}));
}

TEST(WindowTrayOwnerNativeTest,
     RightClickDispatchUsesIndependentHiddenOwnerAndRestoresForeground) {
    WindowConfig config;
    config.title = "Leisure independent tray owner native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.activation_policy = WindowActivationPolicy::NeverActivate;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    HWND render_window = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(render_window, nullptr);

    std::optional<uint32_t> dispatched_command;
    TrayIconConfig tray;
    tray.visible = true;
    tray.tooltip = "Leisure tray owner native smoke";
    tray.menu_items = {
        {.id = 41, .label = "Recover interaction"},
        {.type = TrayMenuItemType::Separator},
        {.id = 99, .label = "Exit"},
    };
    tray.command_callback = [&](uint32_t command) {
        dispatched_command = command;
    };
    ASSERT_TRUE(window->SetTrayIcon(tray));

    HWND tray_owner = FindCurrentThreadTrayOwner();
    ASSERT_NE(tray_owner, nullptr);
    EXPECT_NE(tray_owner, render_window);
    EXPECT_FALSE(IsWindowVisible(tray_owner));
    EXPECT_EQ(RootOwnerOrSelf(tray_owner), tray_owner);
    const LONG_PTR owner_style =
        GetWindowLongPtrW(tray_owner, GWL_EXSTYLE);
    EXPECT_NE(owner_style & WS_EX_TOOLWINDOW, 0);
    EXPECT_NE(owner_style & WS_EX_NOACTIVATE, 0);

    const HWND foreground_root_before =
        RootOwnerOrSelf(GetForegroundWindow());
    ASSERT_NE(foreground_root_before, nullptr);
    ASSERT_NE(foreground_root_before, RootOwnerOrSelf(render_window));
    ASSERT_EQ(_putenv_s("LEISURE_TEST_WINDOWS_TRAY_MENU_COMMAND_ID", "41"),
              0);
    constexpr UINT kTrayCallbackMessage = WM_APP + 0x36u;
    SendMessageW(tray_owner, kTrayCallbackMessage, 1, WM_RBUTTONUP);
    (void)_putenv_s("LEISURE_TEST_WINDOWS_TRAY_MENU_COMMAND_ID", "");

    ASSERT_TRUE(dispatched_command.has_value());
    EXPECT_EQ(*dispatched_command, 41u);
    EXPECT_EQ(RootOwnerOrSelf(GetForegroundWindow()),
              foreground_root_before);
    EXPECT_NE(RootOwnerOrSelf(GetForegroundWindow()),
              RootOwnerOrSelf(render_window));
    EXPECT_TRUE(window->SetTrayIcon({}));
    EXPECT_FALSE(IsWindow(tray_owner));
}

TEST(WindowRevealCloakNativeTest,
     HiddenOwnedWindowStagesUnderAppCloakThenReveals) {
    WindowConfig config;
    config.title = "Leisure first-present reveal native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    ASSERT_FALSE(window->IsVisible());

    HWND hwnd = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(hwnd, nullptr);
    const HWND foreground_before = GetForegroundWindow();
    ASSERT_TRUE(window->PrepareFirstPresentReveal());
    EXPECT_TRUE(IsWindowVisible(hwnd));
    RECT staged_bounds{};
    ASSERT_TRUE(GetWindowRect(hwnd, &staged_bounds));
    const POINT staged_center{
        .x = (staged_bounds.left + staged_bounds.right) / 2,
        .y = (staged_bounds.top + staged_bounds.bottom) / 2,
    };
    EXPECT_NE(WindowFromPoint(staged_center), hwnd);
    DWORD cloak_reasons = 0;
    ASSERT_TRUE(SUCCEEDED(DwmGetWindowAttribute(
        hwnd, DWMWA_CLOAKED, &cloak_reasons, sizeof(cloak_reasons))));
    EXPECT_NE(cloak_reasons & DWM_CLOAKED_APP, 0u);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    EXPECT_EQ(window->ArmFirstPresentReveal(),
              FirstPresentRevealArmResult::Succeeded);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    EXPECT_TRUE(window->RevealAfterFirstPresent());
    EXPECT_TRUE(window->IsVisible());
    EXPECT_TRUE(IsWindowVisible(hwnd));
    ASSERT_TRUE(SUCCEEDED(DwmGetWindowAttribute(
        hwnd, DWMWA_CLOAKED, &cloak_reasons, sizeof(cloak_reasons))));
    EXPECT_EQ(cloak_reasons & DWM_CLOAKED_APP, 0u);
    EXPECT_TRUE(window->SetVisible(false));
    EXPECT_FALSE(IsWindowVisible(hwnd));
}

TEST(WindowRevealCloakNativeTest, CancelHidesAndClearsAppCloak) {
    WindowConfig config;
    config.title = "Leisure canceled first-present reveal native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.activation_policy = WindowActivationPolicy::NeverActivate;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    HWND hwnd = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(hwnd, nullptr);
    ASSERT_TRUE(window->PrepareFirstPresentReveal());
    EXPECT_TRUE(IsWindowVisible(hwnd));
    EXPECT_TRUE(window->CancelFirstPresentReveal());
    EXPECT_FALSE(IsWindowVisible(hwnd));
    DWORD cloak_reasons = 0;
    ASSERT_TRUE(SUCCEEDED(DwmGetWindowAttribute(
        hwnd, DWMWA_CLOAKED, &cloak_reasons, sizeof(cloak_reasons))));
    EXPECT_EQ(cloak_reasons & DWM_CLOAKED_APP, 0u);
}

TEST(WindowRevealCloakNativeTest,
     DesktopBackgroundCancelPreservesForegroundWindow) {
    WindowConfig config;
    config.title = "Leisure desktop cancel first-present reveal native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    ASSERT_TRUE(window->PrepareFirstPresentReveal());
    const HWND foreground_before = GetForegroundWindow();
    if (!window->SetDesktopIntegration(
            DesktopIntegrationMode::DesktopBackground)) {
        ASSERT_TRUE(window->CancelFirstPresentReveal());
        GTEST_SKIP() << "Windows shell exposed no usable desktop host";
    }
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    ASSERT_TRUE(window->CancelFirstPresentReveal());
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    EXPECT_FALSE(window->IsVisible());
    EXPECT_EQ(window->GetDesktopIntegration(),
              DesktopIntegrationMode::Normal);
}

TEST(WindowRevealCloakNativeTest,
     NeverActivateRevealPreservesPassiveWindowStyle) {
    WindowConfig config;
    config.title = "Leisure passive first-present reveal native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.activation_policy = WindowActivationPolicy::NeverActivate;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    HWND hwnd = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(hwnd, nullptr);
    ASSERT_NE(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE, 0);

    const HWND foreground_before = GetForegroundWindow();
    ASSERT_TRUE(window->PrepareFirstPresentReveal());
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    EXPECT_EQ(window->ArmFirstPresentReveal(),
              FirstPresentRevealArmResult::Succeeded);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    EXPECT_TRUE(window->RevealAfterFirstPresent());
    EXPECT_TRUE(IsWindowVisible(hwnd));
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    EXPECT_NE(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_NOACTIVATE, 0);

    EXPECT_TRUE(window->SetVisible(false));
}

TEST(WindowRevealExternalCoverNativeTest,
     OpaqueCapableUndecoratedArmMaterializesExactClientThenCancels) {
    WindowConfig config;
    config.title = "Leisure external cover materialize native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.decorated = false;
    config.transparent = false;
    config.transparent_framebuffer = true;
    config.activation_policy = WindowActivationPolicy::NeverActivate;
    config.first_present_reveal_mode =
        FirstPresentRevealMode::ExternalOpaqueCover;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    HWND hwnd = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(hwnd, nullptr);
    ASSERT_FALSE(window->IsTransparent());
    ASSERT_FALSE(window->IsDecorated());
    const auto expected_bounds = window->GetBounds();
    ASSERT_TRUE(expected_bounds.has_value());
    HWND cover = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC",
        L"Leisure test external cover", WS_POPUP, expected_bounds->x,
        expected_bounds->y, expected_bounds->width, expected_bounds->height,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    ASSERT_NE(cover, nullptr);
    ASSERT_TRUE(SetWindowPos(
        cover, HWND_TOPMOST, expected_bounds->x, expected_bounds->y,
        expected_bounds->width, expected_bounds->height,
        SWP_NOACTIVATE | SWP_SHOWWINDOW));
    ASSERT_TRUE(SUCCEEDED(DwmFlush()));
    const HWND foreground_before = GetForegroundWindow();

    ASSERT_TRUE(window->PrepareFirstPresentReveal());
    EXPECT_FALSE(IsWindowVisible(hwnd));
    ASSERT_EQ(window->ArmFirstPresentReveal(),
              FirstPresentRevealArmResult::Succeeded);
    EXPECT_TRUE(IsWindowVisible(hwnd));
    EXPECT_FALSE(IsIconic(hwnd));
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    EXPECT_EQ(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST, 0);
    EXPECT_EQ(GetAncestor(hwnd, GA_ROOT), hwnd);
    DWORD cloak_reasons = 0;
    ASSERT_TRUE(SUCCEEDED(DwmGetWindowAttribute(
        hwnd, DWMWA_CLOAKED, &cloak_reasons, sizeof(cloak_reasons))));
    EXPECT_EQ(cloak_reasons & DWM_CLOAKED_APP, 0u);
    RECT client{};
    ASSERT_TRUE(GetClientRect(hwnd, &client));
    POINT top_left{client.left, client.top};
    POINT bottom_right{client.right, client.bottom};
    ASSERT_TRUE(ClientToScreen(hwnd, &top_left));
    ASSERT_TRUE(ClientToScreen(hwnd, &bottom_right));
    EXPECT_EQ(top_left.x, expected_bounds->x);
    EXPECT_EQ(top_left.y, expected_bounds->y);
    EXPECT_EQ(bottom_right.x - top_left.x, expected_bounds->width);
    EXPECT_EQ(bottom_right.y - top_left.y, expected_bounds->height);
    // The main remains an owned top-level root while the independent cover
    // retains the native topmost contract. WindowFromPoint is intentionally
    // not asserted here because unrelated system topmost surfaces can overlap
    // a unit-test rectangle; the frozen desktop-capture helper verifies the
    // physical root-at-center relationship in the product gate.
    EXPECT_EQ(GetAncestor(hwnd, GA_ROOT), hwnd);
    EXPECT_NE(GetWindowLongPtrW(cover, GWL_EXSTYLE) & WS_EX_TOPMOST, 0);

    SendMessageW(hwnd, WM_DWMCOMPOSITIONCHANGED, 0, 0);
    EXPECT_FALSE(window->ShouldClose());
    EXPECT_FALSE(window->IsTransparent());
    EXPECT_TRUE(IsWindowVisible(hwnd));
    ASSERT_TRUE(SUCCEEDED(DwmGetWindowAttribute(
        hwnd, DWMWA_CLOAKED, &cloak_reasons, sizeof(cloak_reasons))));
    EXPECT_EQ(cloak_reasons & DWM_CLOAKED_APP, 0u);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    EXPECT_TRUE(window->CancelFirstPresentReveal());
    EXPECT_FALSE(IsWindowVisible(hwnd));
    EXPECT_TRUE(DestroyWindow(cover));
}

TEST(WindowRevealExternalCoverNativeTest,
     NormalPolicyArmAndCommitDoNotTakeForeground) {
    WindowConfig config;
    config.title = "Leisure normal external cover reveal native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.decorated = false;
    config.activation_policy = WindowActivationPolicy::Normal;
    config.first_present_reveal_mode =
        FirstPresentRevealMode::ExternalOpaqueCover;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    HWND hwnd = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(hwnd, nullptr);
    const HWND foreground_before = GetForegroundWindow();

    ASSERT_TRUE(window->PrepareFirstPresentReveal());
    EXPECT_FALSE(IsWindowVisible(hwnd));
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    ASSERT_EQ(window->ArmFirstPresentReveal(),
              FirstPresentRevealArmResult::Succeeded);
    EXPECT_TRUE(IsWindowVisible(hwnd));
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    DWORD cloak_reasons = 0;
    ASSERT_TRUE(SUCCEEDED(DwmGetWindowAttribute(
        hwnd, DWMWA_CLOAKED, &cloak_reasons, sizeof(cloak_reasons))));
    EXPECT_EQ(cloak_reasons & DWM_CLOAKED_APP, 0u);
    ASSERT_TRUE(window->RevealAfterFirstPresent());
    EXPECT_TRUE(IsWindowVisible(hwnd));
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    EXPECT_TRUE(window->SetVisible(false));
}

TEST(WindowStartupTopmostLeaseNativeTest,
     PassiveLeaseSeparatesLogicalAndEffectiveTopmostUntilHide) {
    WindowConfig config;
    config.title = "Leisure startup topmost lease native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.decorated = false;
    config.activation_policy = WindowActivationPolicy::NeverActivate;
    config.first_present_reveal_mode =
        FirstPresentRevealMode::ExternalOpaqueCover;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    HWND hwnd = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(hwnd, nullptr);
    const HWND foreground_before = GetForegroundWindow();

    ASSERT_TRUE(window->PrepareFirstPresentReveal());
    ASSERT_EQ(window->ArmFirstPresentReveal(),
              FirstPresentRevealArmResult::Succeeded);
    ASSERT_TRUE(window->RevealAfterFirstPresent());
    ASSERT_TRUE(SetWindowPos(
        hwnd, HWND_TOPMOST, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW));
    ASSERT_TRUE(SUCCEEDED(DwmFlush()));
    ASSERT_NE(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST, 0);

    EXPECT_FALSE(window->IsAlwaysOnTop());
    ASSERT_TRUE(window->AdoptStartupTopmostLease());
    EXPECT_TRUE(window->HasStartupTopmostLease());
    EXPECT_FALSE(window->IsAlwaysOnTop());
    EXPECT_NE(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST, 0);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);

    // Polling is the same path used while Engine is render-suspended.
    ASSERT_TRUE(window->Update());
    EXPECT_TRUE(window->HasStartupTopmostLease());
    EXPECT_NE(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST, 0);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);

    ASSERT_TRUE(window->SetAlwaysOnTop(true));
    EXPECT_TRUE(window->IsAlwaysOnTop());
    EXPECT_FALSE(window->HasStartupTopmostLease());
    EXPECT_NE(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST, 0);
    ASSERT_TRUE(window->SetAlwaysOnTop(false));
    EXPECT_FALSE(window->IsAlwaysOnTop());
    EXPECT_EQ(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST, 0);

    ASSERT_TRUE(SetWindowPos(
        hwnd, HWND_TOPMOST, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW));
    ASSERT_TRUE(window->AdoptStartupTopmostLease());
    ASSERT_TRUE(window->SetVisible(false));
    EXPECT_FALSE(window->HasStartupTopmostLease());
    EXPECT_FALSE(window->IsVisible());
    EXPECT_EQ(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST, 0);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
}

TEST(WindowStartupTopmostLeaseNativeTest,
     RequestCloseReleasesPassiveLeaseWithoutActivation) {
    WindowConfig config;
    config.title = "Leisure startup lease shutdown native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.activation_policy = WindowActivationPolicy::NeverActivate;
    config.first_present_reveal_mode =
        FirstPresentRevealMode::ExternalOpaqueCover;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    HWND hwnd = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(hwnd, nullptr);
    const HWND foreground_before = GetForegroundWindow();
    ASSERT_TRUE(window->PrepareFirstPresentReveal());
    ASSERT_EQ(window->ArmFirstPresentReveal(),
              FirstPresentRevealArmResult::Succeeded);
    ASSERT_TRUE(window->RevealAfterFirstPresent());
    ASSERT_TRUE(SetWindowPos(
        hwnd, HWND_TOPMOST, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW));
    ASSERT_TRUE(window->AdoptStartupTopmostLease());

    window->RequestClose();
    EXPECT_TRUE(window->ShouldClose());
    EXPECT_FALSE(window->HasStartupTopmostLease());
    EXPECT_EQ(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST, 0);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
}

TEST(WindowStartupTopmostLeaseNativeTest,
     DesktopRoundTripDoesNotRestoreTemporaryLeaseTopmost) {
    const HWND progman = FindWindowW(L"Progman", nullptr);
    RECT desktop_client{};
    if (!progman || !IsWindowVisible(progman) ||
        !GetClientRect(progman, &desktop_client) ||
        desktop_client.right <= desktop_client.left ||
        desktop_client.bottom <= desktop_client.top) {
        GTEST_SKIP() << "Windows shell has no visible non-empty Progman host";
    }

    WindowConfig config;
    config.title = "Leisure startup lease desktop snapshot native smoke";
    config.width = 96;
    config.height = 64;
    config.visible = false;
    config.decorated = false;
    config.activation_policy = WindowActivationPolicy::NeverActivate;
    config.first_present_reveal_mode =
        FirstPresentRevealMode::ExternalOpaqueCover;

    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    HWND hwnd = FindWindowA(nullptr, config.title.c_str());
    ASSERT_NE(hwnd, nullptr);
    const HWND foreground_before = GetForegroundWindow();
    ASSERT_TRUE(window->PrepareFirstPresentReveal());
    ASSERT_EQ(window->ArmFirstPresentReveal(),
              FirstPresentRevealArmResult::Succeeded);
    ASSERT_TRUE(window->RevealAfterFirstPresent());
    const auto normal_bounds = window->GetBounds();
    ASSERT_TRUE(normal_bounds.has_value());
    const HWND normal_parent = GetParent(hwnd);
    const LONG_PTR normal_style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    const LONG_PTR normal_ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    ASSERT_EQ(normal_ex_style & WS_EX_TOPMOST, 0);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);

    // Prove that the real shell host works before adding a temporary topmost
    // lease. A failed attachment on this desktop is a regression, not a skip.
    ASSERT_TRUE(window->SetDesktopIntegration(
        DesktopIntegrationMode::DesktopBackground));
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    ASSERT_TRUE(window->SetDesktopIntegration(DesktopIntegrationMode::Normal));
    ASSERT_EQ(window->GetBounds(), normal_bounds);
    ASSERT_EQ(GetParent(hwnd), normal_parent);
    ASSERT_EQ(GetWindowLongPtrW(hwnd, GWL_STYLE), normal_style);
    ASSERT_EQ(GetWindowLongPtrW(hwnd, GWL_EXSTYLE), normal_ex_style);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);

    ASSERT_TRUE(SetWindowPos(
        hwnd, HWND_TOPMOST, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW));
    ASSERT_TRUE(SUCCEEDED(DwmFlush()));
    ASSERT_TRUE(window->AdoptStartupTopmostLease());
    ASSERT_TRUE(window->HasStartupTopmostLease());
    ASSERT_FALSE(window->IsAlwaysOnTop());

    ASSERT_TRUE(window->SetDesktopIntegration(
        DesktopIntegrationMode::DesktopBackground));
    EXPECT_FALSE(window->HasStartupTopmostLease());
    EXPECT_FALSE(window->IsAlwaysOnTop());
    EXPECT_NE(GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD, 0);
    EXPECT_EQ(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST, 0);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    ASSERT_TRUE(window->SetDesktopIntegration(
        DesktopIntegrationMode::Normal));
    EXPECT_FALSE(window->HasStartupTopmostLease());
    EXPECT_FALSE(window->IsAlwaysOnTop());
    EXPECT_EQ(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST, 0);
    EXPECT_EQ(window->GetBounds(), normal_bounds);
    EXPECT_EQ(GetParent(hwnd), normal_parent);
    EXPECT_EQ(GetWindowLongPtrW(hwnd, GWL_STYLE), normal_style);
    EXPECT_EQ(GetWindowLongPtrW(hwnd, GWL_EXSTYLE), normal_ex_style);
    EXPECT_EQ(GetForegroundWindow(), foreground_before);
    EXPECT_TRUE(window->SetVisible(false));
}

#endif

TEST(RHINativeSurfaceTest, DefaultSurfaceIsInvalid) {
    const RHINativeSurface surface;

    EXPECT_EQ(surface.type, RHINativeSurfaceType::Unknown);
    EXPECT_EQ(surface.handle, nullptr);
    EXPECT_FALSE(surface.IsValid());
}

TEST(RHINativeSurfaceTest, TypedNonNullSurfaceIsValid) {
    int sentinel = 0;
    const RHINativeSurface surface{
        .type = RHINativeSurfaceType::GLFW,
        .handle = &sentinel,
    };

    EXPECT_TRUE(surface.IsValid());
}

TEST(RHINativeSurfaceTest, UnknownSurfaceTypeIsInvalidEvenWhenNonNull) {
    int sentinel = 0;
    const RHINativeSurface surface{
        .type = RHINativeSurfaceType::Unknown,
        .handle = &sentinel,
    };

    EXPECT_FALSE(surface.IsValid());
}

TEST(WindowConfigTest, OwnedWindowsAreVisibleByDefault) {
    const WindowConfig config;
    EXPECT_TRUE(config.visible);
}

TEST(EngineConfigTest, FirstPresentRevealIsOptIn) {
    const EngineConfig config;
    EXPECT_TRUE(config.window_initially_visible);
    EXPECT_FALSE(config.window_reveal_after_first_present);
    EXPECT_EQ(config.window_first_present_reveal_mode,
              FirstPresentRevealMode::PlatformDefault);
}

TEST(EngineWindowRevealPolicyTest, OwnedWindowStartsHiddenWhenRevealRequested) {
    const auto state = detail::ResolveWindowRevealStartup(
        true, true, false, true);

    EXPECT_FALSE(state.create_visible);
    EXPECT_TRUE(state.reveal_pending);
    EXPECT_TRUE(state.defer_window_mode);
    EXPECT_TRUE(state.defer_desktop_integration);
    EXPECT_TRUE(state.defer_tray_icon);
}

TEST(EngineWindowRevealPolicyTest, FailedPresentKeepsOwnedWindowHidden) {
    EXPECT_EQ(detail::ResolveWindowRevealAfterPresent(true, false),
              detail::WindowRevealPresentAction::KeepHidden);
}

TEST(EngineWindowRevealPolicyTest, SuccessfulPresentRevealsOwnedWindow) {
    EXPECT_EQ(detail::ResolveWindowRevealAfterPresent(true, true),
              detail::WindowRevealPresentAction::Reveal);
}

TEST(EngineWindowRevealPolicyTest, ShutdownRequestKeepsOwnedWindowHidden) {
    EXPECT_EQ(detail::ResolveWindowRevealAfterPresent(true, true, true),
              detail::WindowRevealPresentAction::KeepHidden);
}

TEST(EngineWindowRevealPolicyTest, ExternalSurfaceIgnoresRevealRequest) {
    const auto state = detail::ResolveWindowRevealStartup(
        true, true, true, true);

    EXPECT_TRUE(state.create_visible);
    EXPECT_FALSE(state.reveal_pending);
    EXPECT_FALSE(state.defer_window_mode);
    EXPECT_FALSE(state.defer_desktop_integration);
    EXPECT_FALSE(state.defer_tray_icon);
    EXPECT_FALSE(detail::ResolveExternalCoverStaging(
        state.reveal_pending, true));
    EXPECT_EQ(detail::ResolveWindowRevealAfterPresent(
                  state.reveal_pending, true),
              detail::WindowRevealPresentAction::None);
}

TEST(EngineWindowRevealPolicyTest,
     ExternalCoverStagingIsEffectiveOnlyForPendingOwnedReveal) {
    EXPECT_TRUE(detail::ResolveExternalCoverStaging(true, true));
    EXPECT_FALSE(detail::ResolveExternalCoverStaging(false, true));
    EXPECT_FALSE(detail::ResolveExternalCoverStaging(true, false));
}

TEST(EngineWindowRevealPolicyTest,
     ExternalCoverHandoffRequiresRenderAfterArm) {
    EXPECT_FALSE(detail::ResolveExternalCoverVisibleFrameReady(false, false));
    EXPECT_FALSE(detail::ResolveExternalCoverVisibleFrameReady(true, false));
    EXPECT_FALSE(detail::ResolveExternalCoverVisibleFrameReady(false, true));
    EXPECT_TRUE(detail::ResolveExternalCoverVisibleFrameReady(true, true));
}

TEST(EngineWindowRevealPolicyTest, ExplicitlyHiddenWindowStaysHiddenWithoutReveal) {
    const auto state = detail::ResolveWindowRevealStartup(
        false, false, false, true);

    EXPECT_FALSE(state.create_visible);
    EXPECT_FALSE(state.reveal_pending);
    EXPECT_FALSE(state.defer_window_mode);
    EXPECT_FALSE(state.defer_desktop_integration);
    EXPECT_FALSE(state.defer_tray_icon);
}

TEST(EngineWindowRevealPolicyTest,
     NonWindowsStartupPreservesShellConfiguration) {
    const auto state = detail::ResolveWindowRevealStartup(
        true, true, false, false);

    EXPECT_FALSE(state.create_visible);
    EXPECT_TRUE(state.reveal_pending);
    EXPECT_TRUE(state.defer_window_mode);
    EXPECT_FALSE(state.defer_desktop_integration);
    EXPECT_FALSE(state.defer_tray_icon);
}

TEST(EngineWindowRevealPolicyTest, NoPendingRevealNeedsNoPresentAction) {
    EXPECT_EQ(detail::ResolveWindowRevealAfterPresent(false, true),
              detail::WindowRevealPresentAction::None);
    EXPECT_EQ(detail::ResolveWindowRevealAfterPresent(false, false),
              detail::WindowRevealPresentAction::None);
}

TEST(EngineWindowRevealPolicyTest, FailedVisibilityAttemptKeepsRevealPending) {
    EXPECT_TRUE(detail::ResolveWindowRevealPendingAfterAttempt(
        true, true, false));
    EXPECT_TRUE(detail::ResolveWindowRevealPendingAfterAttempt(
        true, false, false));
}

TEST(EngineWindowRevealPolicyTest, SuccessfulVisibilityAttemptIsOneShot) {
    const bool pending = detail::ResolveWindowRevealPendingAfterAttempt(
        true, true, true);

    EXPECT_FALSE(pending);
    EXPECT_EQ(detail::ResolveWindowRevealAfterPresent(pending, true),
              detail::WindowRevealPresentAction::None);
}

TEST(WindowClipboardContractTest, UninitializedOwnedWindowRejectsClipboardAccess) {
    // This contract test never initializes a native window and never touches
    // the user's clipboard. Real OS copy/paste is a separate interactive gate.
    std::unique_ptr<IWindow> window = CreatePlatformWindow(WindowConfig{});
    ASSERT_NE(window, nullptr);
    EXPECT_EQ(window->GetClipboardText(), std::nullopt);
    EXPECT_FALSE(window->SetClipboardText("uninitialized"));
}

TEST(ExternalSurfaceWindowTest, PreservesHostHandleAndPublishesResize) {
    int sentinel = 0;
    WindowConfig config;
    config.width = 640;
    config.height = 360;
    config.external_surface_type = WindowNativeHandleType::MacOSMetalLayer;
    config.external_surface = &sentinel;
    std::unique_ptr<IWindow> window = CreatePlatformWindow(config);
    ASSERT_NE(window, nullptr);
    ASSERT_TRUE(window->Initialize());
    EXPECT_FALSE(window->IsMinimized());
    EXPECT_EQ(window->GetActivationPolicy(),
              WindowActivationPolicy::Normal);
    EXPECT_EQ(window->GetBounds(), std::nullopt);
    EXPECT_TRUE(window->GetDisplays().empty());
    EXPECT_EQ(window->GetClipboardText(), std::nullopt);
    EXPECT_FALSE(window->SetClipboardText("host-owned clipboard"));
    EXPECT_EQ(window->QueryUserAttentionState(), std::nullopt);
    EXPECT_EQ(window->QuerySystemPowerStatus(), std::nullopt);
    EXPECT_EQ(window->QuerySessionDisplayState(), std::nullopt);
    EXPECT_EQ(window->GetDesktopBackgroundExtent(), DesktopBackgroundExtent::VirtualDesktop);
    EXPECT_FALSE(window->SetDesktopBackgroundExtent(DesktopBackgroundExtent::PrimaryDisplay));
    EXPECT_EQ(window->GetNativeHandle().type,
              WindowNativeHandleType::MacOSMetalLayer);
    EXPECT_EQ(window->GetNativeHandle().handle, &sentinel);
    // External-surface hosts own their native input-method integration. The
    // generic calls must remain safe no-ops so retained UI can use one window
    // contract across desktop and embedded surfaces.
    window->SetTextInputArea(TextInputArea{
        .x = 12,
        .y = 24,
        .width = 180,
        .height = 28,
        .cursor_offset = 40,
    });
    window->SetTextInputActive(true);
    window->SetTextInputArea(std::nullopt);
    window->SetTextInputActive(false);
    int callback_width = 0;
    int callback_height = 0;
    window->SetResizeCallback([&](int width, int height) {
        callback_width = width;
        callback_height = height;
    });
    EXPECT_TRUE(window->SetExternalSurfaceSize(500, 250, 1000, 500));
    EXPECT_EQ(window->GetContentWidth(), 500);
    EXPECT_EQ(window->GetFramebufferWidth(), 1000);
    EXPECT_EQ(callback_width, 1000);
    EXPECT_EQ(callback_height, 500);
}

TEST(EngineWindowModeTest, UninitializedEngineRejectsRuntimeModeChanges) {
    Engine engine;

    EXPECT_EQ(engine.GetWindowMode(), WindowMode::Windowed);
    EXPECT_FALSE(engine.IsFullscreen());
    EXPECT_FALSE(engine.SetFullscreen(true));
    EXPECT_FALSE(engine.SetWindowMode(WindowMode::BorderlessFullscreen));
}

} // namespace
} // namespace leisure

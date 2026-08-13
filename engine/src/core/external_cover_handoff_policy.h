#pragma once

#include <leisure/core/window.h>

namespace leisure::detail {

enum class ExternalCoverHandoffAction {
    Complete,
    CancelMainAfterVerifiedCoverRestore,
    PreserveMainAndShutdown,
};

constexpr ExternalCoverHandoffAction ResolveExternalCoverHandoffAction(
    FirstPresentHandoffResult result) {
    switch (result) {
        case FirstPresentHandoffResult::Completed:
            return ExternalCoverHandoffAction::Complete;
        case FirstPresentHandoffResult::CoverRestored:
            return ExternalCoverHandoffAction::
                CancelMainAfterVerifiedCoverRestore;
        case FirstPresentHandoffResult::MainPreserved:
        case FirstPresentHandoffResult::Failed:
            return ExternalCoverHandoffAction::PreserveMainAndShutdown;
    }
    return ExternalCoverHandoffAction::PreserveMainAndShutdown;
}

}  // namespace leisure::detail

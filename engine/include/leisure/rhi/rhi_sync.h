#pragma once

#include <cstdint>

#include "leisure/rhi/rhi_object.h"

namespace leisure {
    /** Monotonic GPU timeline visible to both queue submissions and the CPU. */
    class IRHITimelineFence : public IRHIObject {
    public:
        virtual ~IRHITimelineFence() = default;

        /** Returns the greatest value completed by the GPU. */
        virtual uint64_t GetCompletedValue() const = 0;

        /** Waits until completed value reaches value or timeout expires. */
        virtual bool Wait(uint64_t value, uint64_t timeout = UINT64_MAX) = 0;

    protected:
        IRHITimelineFence() = default;
    };
}

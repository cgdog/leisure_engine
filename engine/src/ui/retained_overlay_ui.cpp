#include <leisure/ui/overlay_ui.h>

#include <utility>

namespace leisure {

OverlayUI::OverlayUI()
    : retained_(std::make_unique<UiContext>()) {
}

OverlayUI::~OverlayUI() = default;

UiContext& OverlayUI::Retained() {
    return *retained_;
}

const UiContext& OverlayUI::Retained() const {
    return *retained_;
}

UiDrawList& OverlayUI::RetainedDrawList() {
    return retained_draw_list_;
}

const UiDrawList& OverlayUI::RetainedDrawList() const {
    return retained_draw_list_;
}

void OverlayUI::SetRetainedDrawCallback(RetainedDrawCallback callback) {
    retained_draw_callback_ = std::move(callback);
}

bool OverlayUI::WantsPointerCapture() const {
    return retained_->WantsPointerCapture();
}

bool OverlayUI::WantsKeyboardCapture() const {
    return retained_->WantsKeyboardCapture();
}

void OverlayUI::BeginRetainedFrame(Vec2 display_size, float dpi_scale) {
    retained_->SetViewportSize(display_size);
    retained_->SetDpiScale(dpi_scale);
    retained_->BeginFrame(0.0f);
    retained_draw_list_.Clear();
}

void OverlayUI::ProcessRetainedInput(const UiInputFrame& input) {
    retained_->ProcessInput(input);
}

void OverlayUI::BuildRetainedDrawList(float dt) {
    retained_->Update(dt);
    retained_->BuildDrawList(retained_draw_list_);
    if (retained_draw_callback_) {
        retained_draw_callback_(*retained_, retained_draw_list_);
    }
    retained_->EndFrame();
}

}  // namespace leisure

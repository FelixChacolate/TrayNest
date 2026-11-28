#include "ui/d2d_context.hpp"
#include "ui/language.hpp"

#include <cstring>

namespace traynest::ui {

bool D2dContext::Initialize(HWND hwnd) {
  hwnd_ = hwnd;
  if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &factory_))) {
    return false;
  }
  if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                 reinterpret_cast<IUnknown**>(&writeFactory_)))) {
    return false;
  }
  RECT rc{};
  GetClientRect(hwnd, &rc);
  D2D1_SIZE_U size{DWORD(rc.right - rc.left), DWORD(rc.bottom - rc.top)};
  const bool created = SUCCEEDED(factory_->CreateHwndRenderTarget(
      D2D1::RenderTargetProperties(), D2D1::HwndRenderTargetProperties(hwnd, size), &target_));
  if (created) {
    SetDpi(GetDpiForWindow(hwnd));
  }
  return created;
}

void D2dContext::SetDpi(UINT dpi) {
  if (target_ != nullptr && dpi != 0) {
    target_->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
  }
}

void D2dContext::Resize(UINT width, UINT height) {
  if (target_ != nullptr && width > 0 && height > 0) {
    target_->Resize(D2D1_SIZE_U{width, height});
  }
}

void D2dContext::Shutdown() {
  if (target_) {
    target_->Release();
    target_ = nullptr;
  }
  if (factory_) {
    factory_->Release();
    factory_ = nullptr;
  }
  if (writeFactory_) {
    writeFactory_->Release();
    writeFactory_ = nullptr;
  }
}

void D2dContext::DrawText(const wchar_t* text, float x, float y, float w, float h, float fontSize,
                          float r, float g, float b, float a, bool bold) {
  if (target_ == nullptr || writeFactory_ == nullptr || text == nullptr) {
    return;
  }
  IDWriteTextFormat* format = nullptr;
  const wchar_t* family = L"Segoe UI";
  if (FAILED(writeFactory_->CreateTextFormat(family, nullptr, bold ? DWRITE_FONT_WEIGHT_SEMI_BOLD
                                                                   : DWRITE_FONT_WEIGHT_NORMAL,
                                             DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                             fontSize, TextLocale(), &format))) {
    return;
  }
  format->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
  format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
  ID2D1SolidColorBrush* brush = nullptr;
  target_->CreateSolidColorBrush(D2D1::ColorF(r, g, b, a), &brush);
  const D2D1_RECT_F layout{x, y, x + w, y + h};
  if (brush) {
    target_->DrawTextW(text, static_cast<UINT32>(wcslen(text)), format, layout, brush,
                       D2D1_DRAW_TEXT_OPTIONS_CLIP);
    brush->Release();
  }
  format->Release();
}

void D2dContext::BeginDraw() {
  if (target_) {
    target_->BeginDraw();
  }
}

void D2dContext::EndDraw() {
  if (target_) {
    if (target_->EndDraw() == D2DERR_RECREATE_TARGET) {
      HWND window = hwnd_;
      Shutdown();
      if (Initialize(window)) {
        InvalidateRect(window, nullptr, FALSE);
      }
    }
  }
}

void D2dContext::Clear(float r, float g, float b, float a) {
  if (target_) {
    target_->Clear(D2D1::ColorF(r, g, b, a));
  }
}

}  // namespace traynest::ui
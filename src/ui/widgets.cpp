#include "ui/widgets.hpp"

#include "ui/language.hpp"

namespace traynest::ui {

void DrawSidebarPill(D2dContext& ctx, float x, float y, float w, float h, float r, float g, float b,
                     float a) {
  ID2D1HwndRenderTarget* target = ctx.Target();
  if (target == nullptr) {
    return;
  }
  ID2D1SolidColorBrush* brush = nullptr;
  if (FAILED(target->CreateSolidColorBrush(D2D1::ColorF(r, g, b, a), &brush))) {
    return;
  }
  const D2D1_ROUNDED_RECT pill{{x, y, x + w, y + h}, 6.0f, 6.0f};
  target->FillRoundedRectangle(pill, brush);
  brush->Release();
}

void DrawSectionDivider(D2dContext& ctx, float x, float y, float w, float r, float g, float b,
                        float a) {
  ID2D1HwndRenderTarget* target = ctx.Target();
  if (target == nullptr) {
    return;
  }
  ID2D1SolidColorBrush* brush = nullptr;
  if (FAILED(target->CreateSolidColorBrush(D2D1::ColorF(r, g, b, a), &brush))) {
    return;
  }
  target->DrawLine({x, y}, {x + w, y}, brush, 1.0f);
  brush->Release();
}

void DrawOverviewAppCard(D2dContext& ctx, float x, float y, float w, float h,
                         const wchar_t* title, const wchar_t* subtitle, bool hovered,
                         bool pressed, const wchar_t* actionLabel) {
  const float bgR = hovered ? 0.96f : 1.0f;
  const float bgG = hovered ? 0.97f : 1.0f;
  const float bgB = hovered ? 0.99f : 1.0f;
  DrawSidebarPill(ctx, x, y, w, h, bgR, bgG, bgB, 0.98f);

  const float accentR = pressed ? 0.20f : 0.23f;
  const float accentG = pressed ? 0.45f : 0.51f;
  const float accentB = pressed ? 0.85f : 1.0f;
  const float btnW = 116.0f;
  const float btnH = 32.0f;
  const float btnX = x + w - btnW - 12.0f;
  const float btnY = y + (h - btnH) * 0.5f;
  DrawSidebarPill(ctx, btnX, btnY, btnW, btnH, accentR, accentG, accentB, hovered ? 1.0f : 0.88f);
  ctx.DrawText(actionLabel != nullptr ? actionLabel : Tr(L"开启收纳", L"Enable"), btnX + 12.0f, btnY + 6.0f, btnW - 24.0f, btnH - 6.0f, 13.0f, 1.0f,
               1.0f, 1.0f, true);

  const float textR = 0.10f;
  const float textG = 0.12f;
  const float textB = 0.18f;
  ctx.DrawText(title != nullptr ? title : L"", x + 14.0f, y + 10.0f, w - btnW - 28.0f, 22.0f, 14.0f,
               textR, textG, textB, 1.0f, true);
  if (subtitle != nullptr && subtitle[0] != L'\0') {
    ctx.DrawText(subtitle, x + 14.0f, y + 30.0f, w - btnW - 28.0f, 18.0f, 12.0f,
                 0.45f, 0.48f, 0.52f, 0.95f, false);
  }
}

}  // namespace traynest::ui
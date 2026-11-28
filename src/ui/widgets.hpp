#pragma once

#include "ui/d2d_context.hpp"

namespace traynest::ui {

void DrawSidebarPill(D2dContext& ctx, float x, float y, float w, float h, float r, float g, float b,
                     float a);
void DrawSectionDivider(D2dContext& ctx, float x, float y, float w, float r, float g, float b,
                        float a);
void DrawOverviewAppCard(D2dContext& ctx, float x, float y, float w, float h,
                         const wchar_t* title, const wchar_t* subtitle, bool hovered,
                         bool pressed, const wchar_t* actionLabel);

}  // namespace traynest::ui
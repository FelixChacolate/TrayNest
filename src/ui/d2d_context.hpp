#pragma once

#include <d2d1.h>
#include <dwrite.h>
#include <windows.h>

namespace traynest::ui {

class D2dContext {
 public:
  bool Initialize(HWND hwnd);
  void Shutdown();
  void SetDpi(UINT dpi);
  void Resize(UINT width, UINT height);
  void BeginDraw();
  void EndDraw();
  void Clear(float r, float g, float b, float a);
  void DrawText(const wchar_t* text, float x, float y, float w, float h, float fontSize,
                float r, float g, float b, float a, bool bold = false);

  ID2D1HwndRenderTarget* Target() const { return target_; }

 private:
  ID2D1Factory* factory_ = nullptr;
  ID2D1HwndRenderTarget* target_ = nullptr;
  IDWriteFactory* writeFactory_ = nullptr;
  HWND hwnd_ = nullptr;
};

}  // namespace traynest::ui
#pragma once
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <string>

namespace rackart {
void fill(Gdiplus::Graphics&, int x, int y, int w, int h, DWORD rgb);
void label(Gdiplus::Graphics&, const std::wstring&, int x, int y, int w, int h, int size, DWORD rgb,
           bool centered = false, bool bold = false);
} // namespace rackart

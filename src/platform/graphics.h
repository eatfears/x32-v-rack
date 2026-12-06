#pragma once
#ifdef _WIN32
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#else
#include "macos/graphics.h"
#endif

// Retain the native image of a finished raster cache until the bitmap is replaced.
inline void cacheRasterImage(Gdiplus::Bitmap& bitmap) {
#ifndef _WIN32
    bitmap.cacheImage();
#endif
}

#pragma once
#include "rack_layout.h"
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <memory>

namespace rackart {
DWORD mixColor(DWORD from, DWORD to, float amount);
int earAt(bool rear, bool bodyZoom, int x, int y);
std::unique_ptr<Gdiplus::TextureBrush> surfaceGrain(Gdiplus::Bitmap &materials);
void drawPlate(Gdiplus::Graphics &, bool rear, Gdiplus::TextureBrush &, Gdiplus::Bitmap &brand, Gdiplus::Bitmap &model);
void levelRing(Gdiplus::Graphics &, Gdiplus::Bitmap &, const Control &, float db, float brightness);
void knob(Gdiplus::Graphics &, Gdiplus::Bitmap &, const Control &, float angle, float depth, bool pointer);
void keyLight(Gdiplus::Graphics &, Gdiplus::TextureBrush &, const Control &, DWORD tint, float light, float depth);
void lamp(Gdiplus::Graphics &, float x, float y, float w, float h, DWORD tint, float light);
void rearLed(Gdiplus::Graphics &, Vertex center, bool on);
void analogCord(Gdiplus::Graphics &, int port, x32::PlugFinish finish);
void drawUsbDrive(Gdiplus::Graphics &);
void digitalConnection(Gdiplus::Graphics &, int port, bool connected, DWORD color, bool hasSignal);
void drawInputLatch(Gdiplus::Graphics &, Jack, bool pressed);
bool overAcInput(int x, int y, bool connected);
void drawAcCable(Gdiplus::Graphics &);
void menuKey(Gdiplus::Graphics &, Gdiplus::TextureBrush &, const Control &, bool on, float brightness, float depth);
void navigationKey(Gdiplus::Graphics &, int id, float depth);
void powerKey(Gdiplus::Graphics &, Gdiplus::TextureBrush &, float depth);
void channelDisplay(Gdiplus::Graphics &, const std::wstring &, float contrast);
} // namespace rackart

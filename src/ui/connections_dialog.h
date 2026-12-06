#pragma once
#include "app/settings.h"
#include "platform/native.h"
#include <functional>

class PhysicalAudio;
int inputPortForSource(int source);
int fileSlotForPort(int port);
void restoreInputFiles(const decltype(Settings::files)& files, x32::Inputs& inputs, x32::Connections& cables);
bool ejectInputFiles(int port, decltype(Settings::files)& files, x32::Inputs& inputs,
                    const std::function<void()>& stopAudio);
bool editConnections(HWND parent, PhysicalAudio& audio, int port, decltype(Settings::files)& files,
                     x32::Inputs& inputs, const std::function<void()>& stopAudio);

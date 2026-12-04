#pragma once
#include "app/settings.h"
#include "platform/native.h"

class PhysicalAudio;
int inputPortForSource(int source);
int fileSlotForPort(int port);
void restoreInputFiles(const decltype(Settings::files)& files, x32::Inputs& inputs);
bool editConnections(HWND parent, PhysicalAudio& audio, int port, decltype(Settings::files)& files, x32::Inputs& inputs);

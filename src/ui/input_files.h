#pragma once
#include "connections_dialog.h"
using ClipPair = std::array<x32::Clip, 2>;
ClipPair readInput(int slot, const std::filesystem::path &);
void assignInput(x32::Inputs &, int slot, ClipPair);

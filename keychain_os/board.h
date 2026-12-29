#pragma once
#include <Arduino_GFX_Library.h>

extern Arduino_CO5300 screen;
bool beginBoard();
int batteryMillivolts();
// 1 valid contact, 0 released, -1 unreliable sample.
int touchSample(int &x, int &y);
// Retained for the isolated practice sketch.
bool touchDown(int &x, int &y);

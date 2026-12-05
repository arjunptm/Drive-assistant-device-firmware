#pragma once
#include <Arduino_GFX_Library.h>

extern Arduino_CO5300 screen;
bool beginBoard();
// Returns true once on the start of a contact.
bool touchDown(int &x, int &y);

#pragma once
#include <Arduino.h>

#include "frame.h"

struct LinkView : LiveData {
  bool enrolled, enrolling, connected;
  int32_t comparison;
  uint32_t generation;
};
bool startLink();
LinkView snapshot();
void setClock(uint32_t seconds);
void openEnrollment();
void confirmComparison(uint32_t generation, bool accept);
void forgetPhone();
void sendControl(char command);

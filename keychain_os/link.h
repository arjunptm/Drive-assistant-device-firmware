#pragma once
#include <Arduino.h>

#include "frame.h"

// Local stages only. Preserve the last attempt across disconnect.
struct LinkTrace {
  int encryption = -1, keyBytes = -1, disconnect = -1;
  bool subscription = false, clockWrite = false;
  const char *stop = "-";
};
struct LinkView : LiveData {
  LinkTrace trace;
  bool enrolled, enrolling, connected;
  uint32_t generation;
};
bool startLink();
LinkView snapshot();
void setClock(uint32_t seconds);
void openEnrollment();
void forgetPhone();
void sendControl(char command);

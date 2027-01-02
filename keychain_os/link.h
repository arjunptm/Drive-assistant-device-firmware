#pragma once
#include <Arduino.h>

#include "frame.h"
#include "media.h"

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
  uint32_t mediaVersion=0, controlVersion=0;
  unsigned mediaEnabled=0;
  uint32_t artId = 0, navRevision = 0, linkEpoch = 0;
};
bool startLink();
LinkView snapshot();
// Borrowed by the UI until the frame has been composed.
uint8_t *copyArtwork(const LinkView &view);
void setClock(uint32_t seconds);
void openEnrollment();
void cancelEnrollment();
void forgetPhone();
bool copyMedia(const LinkView &,media::View &,media::Tile &,media::Clock &);
void sendControl(char command,uint32_t controlVersion);

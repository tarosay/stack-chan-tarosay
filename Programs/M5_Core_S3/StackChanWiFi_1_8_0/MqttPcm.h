#pragma once
#include "PcmStream.h"
namespace netpcm {
void begin();
void poll();
const char* status();
extern Stream stream;
extern Storage* buffer;
}

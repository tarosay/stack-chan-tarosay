#pragma once
#include <Arduino.h>
#include <freertos/semphr.h>
// CoreS3: microSD and LCD share SPI. Never wait for audio while holding this lock.
namespace bus {
inline SemaphoreHandle_t mutex=nullptr;
struct Guard {
  Guard(){if (mutex) xSemaphoreTakeRecursive(mutex,portMAX_DELAY);}
  ~Guard(){if (mutex) xSemaphoreGiveRecursive(mutex);}
  Guard(const Guard&)=delete;
  Guard& operator=(const Guard&)=delete;
};
}

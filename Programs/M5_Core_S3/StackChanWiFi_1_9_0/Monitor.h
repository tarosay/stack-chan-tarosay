#pragma once
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>

namespace meter {
constexpr unsigned internal=MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT;
constexpr unsigned external=MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT;
struct Pool {
  uint32_t free,minFree,largest;
  static Pool read(unsigned caps) {
    multi_heap_info_t h{};
    heap_caps_get_info(&h,caps);
    return {uint32_t(h.total_free_bytes),uint32_t(h.minimum_free_bytes),uint32_t(h.largest_free_block)};
  }
};
struct Snapshot {
  Pool ram,ps;
  static Snapshot read(){return {Pool::read(internal),Pool::read(external)};}
};
inline Snapshot base{};
inline TaskHandle_t mainTask=nullptr,audioTask=nullptr;
inline void log(const char* phase,Snapshot s=Snapshot::read()) {
  Serial.printf("[MEM] %s free=%u min=%u largest=%u PSRAM=%u PSmin=%u PSlargest=%u"
                " usedInt=%+ld usedPS=%+ld loopLow=%u audioLow=%u\n",
      phase,unsigned(s.ram.free),unsigned(s.ram.minFree),unsigned(s.ram.largest),
      unsigned(s.ps.free),unsigned(s.ps.minFree),unsigned(s.ps.largest),
      base.ram.free?long(base.ram.free)-long(s.ram.free):0L,
      base.ps.free?long(base.ps.free)-long(s.ps.free):0L,
      mainTask?unsigned(uxTaskGetStackHighWaterMark(mainTask)):0,
      audioTask?unsigned(uxTaskGetStackHighWaterMark(audioTask)):0);
}
inline void baseline() {
  mainTask=xTaskGetCurrentTaskHandle();
  const auto* slot=esp_ota_get_running_partition();
  unsigned used=ESP.getSketchSize(),total=slot?slot->size:0;
  Serial.printf("[FLASH] chip=%u image=%u partition=%u remaining=%u PSRAMtotal=%u\n",
      unsigned(ESP.getFlashChipSize()),used,total,total>=used?total-used:0,unsigned(ESP.getPsramSize()));
  base=Snapshot::read();
  log("wifi-base",base);
}
}

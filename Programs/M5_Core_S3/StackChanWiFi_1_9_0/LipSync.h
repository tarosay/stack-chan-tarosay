#pragma once
#include <stdint.h>
#include <math.h>
#ifdef ARDUINO_ARCH_ESP32
#include <Arduino.h>
#else
#include <mutex>
#endif

// One producer (audio task), one display reader. Only timestamps and 8-bit
// openings cross tasks. No audio buffer pointer is retained by the face.
class LipSync {
  struct Point {uint32_t at; uint8_t value;};
  static constexpr unsigned capacity=72; // 2 x 2304 samples @ 8 kHz = 576 ms
  Point points[capacity]{};
  unsigned next=0, valid=0;
#ifdef ARDUINO_ARCH_ESP32
  portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
  void lock(){portENTER_CRITICAL(&mux);}
  void unlock(){portEXIT_CRITICAL(&mux);}
#else
  std::mutex mux;
  void lock(){mux.lock();}
  void unlock(){mux.unlock();}
#endif
  // Only the producer touches these fields.
  uint32_t rate=0, startUs=0, phase=0, samples=0, windowAt=0;
  uint64_t squares=0,frames=0;
  float smooth=0;
  uint32_t silent=0,windows=0,peak=0,restCount=0;
  bool running=false;
  void restart(uint32_t now) {
    clear();
    startUs=windowAt=now;
    frames=phase=samples=squares=0;
    smooth=0; silent=0; running=true;
  }
  void emit() {
    // Compute dBFS from mean square. 64-bit sum prevents overflow at full scale.
    const float mean=float(squares)/samples;
    float db=mean>0?10.f*log10f(mean/(32768.f*32768.f)):-100.f;
    const float norm=db<=-48.f?0.f:db>=-8.f?1.f:(db+48.f)/40.f;
    const float target=norm*(0.25f+0.75f*norm);  // keep loud vowels expressive
    silent=target==0?silent+1:0;
    smooth+=(target-smooth)*(target>smooth?0.39346934f:0.15351828f);
    if (silent>=8) smooth=0;
    const uint8_t v=uint8_t(255.f*smooth+0.5f);
    ++windows; if (!v) ++restCount; if (v>peak) peak=v;
    lock();
    points[next]={windowAt,v};
    next=(next+1)%capacity;
    if (valid<capacity) ++valid;
    unlock();
    windowAt=startUs+uint32_t(frames*1000000ULL/rate);
    samples=0; squares=0;
  }
public:
  // Positive values delay the face. Start at zero, then calibrate on hardware.
  static constexpr int32_t delayUs=0;
  void clear() {
    lock();next=valid=0;unlock();
  }
  void begin(uint32_t hz) {
    clear();rate=hz;running=false; windows=peak=restCount=0;
  }
  // Feed only after playRaw succeeds. Scheduled times follow sample count
  // rather than the time when the SD block happened to be read.
  void accept(const int16_t* p,uint32_t n,uint32_t now,bool empty,bool last) {
    if (!running || empty) restart(now);
    for (uint32_t i=0;i<n;++i) {
      const int32_t x=p[i];
      squares+=uint32_t(x*x);
      ++samples; ++frames;
      phase+=100;
      if (phase>=rate) {phase-=rate;emit();}
    }
    if (last && samples) emit();
  }
  float opening(uint32_t now) {
    now-=delayUs;
    uint8_t result=0;
    lock();
    for (unsigned k=0;k<valid;++k) {
      const Point& p=points[(next+capacity-1-k)%capacity];
      int32_t age=int32_t(now-p.at);  // wraps safely across micros() rollover
      if (age<0) continue;
      if (age<30000) result=p.value;
      break;
    }
    unlock();
    return result/255.f;
  }
  uint32_t count() const {return windows;}
  uint32_t maxOpen() const {return peak;}
  uint32_t closed() const {return restCount;}
};

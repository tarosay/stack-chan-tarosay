#include <algorithm>
#include "WavPlayer.h"
#include "LipSync.h"
#include "FaceView.h"
#include "WavFormat.h"
#include "Monitor.h"
#include "SharedBus.h"
#include "Screen.h"
#include <SD.h>
#include <SPI.h>
#include <atomic>
#include <memory>
#include "MqttPcm.h"
#include "MqttConfig.h"
#include "Mp3Stream.h"

namespace player {
namespace {
constexpr unsigned blockSize=4608, blocks=3, channel=0;
constexpr unsigned maxFiles=48, pathLen=192;
using Path=char[pathLen];
Path* files=nullptr; // PSRAM, one-based indices in UI, zero is the generated WAV.
unsigned count=0,indexNow=0;
uint8_t* pcm=nullptr;
uint8_t volume=212;
bool mounted=false, available=false, detail=false;
unsigned started=0;
LipSync lip;
bool faceReady=false,faceVisible=false;
std::atomic<bool> failed{false},remote{false};
netpcm::Format rxFormat{};

std::atomic<unsigned> repeats{0};
std::atomic<bool> active{false},cancel{false},dirty{true};
std::atomic<const char*> status{"Ready"};
std::atomic<uint32_t> totalMs{0},positionMs{0},rate{0},channels{0};
float mouth() {return active && !cancel && volume ? lip.opening(micros()):0.f;}
const char* selected(){return indexNow?files[indexNow-1]:"DEMO / 3 notes";}
bool isMp3(const char* name) {
  auto n=strlen(name);
  return n>4 && !strcasecmp(name+n-4,".mp3");
}
const char* formatName(){if (remote) return rxFormat.mp3?"MP3":"PCM";return isMp3(selected())?"MP3":"WAV";}
void note(const char* s){
  status=s; dirty=true;
  Serial.printf("[%s] %s\n",formatName(),s);
}
void resetProgress() {
  totalMs=0; positionMs=0; rate=0; channels=0; dirty=true;
}

void scanCard() {
  if (active) return;
  count=indexNow=0; resetProgress();
  meter::log("before-SD");
  if (!files) files=(Path*)heap_caps_malloc(maxFiles*sizeof(Path),meter::external);
  if (!files) {note("No PSRAM for SD list");return;}
  bus::Guard lock;
  if (mounted) {SD.end();mounted=false;}
  // CoreS3 (not the Arduino variant's generic SS pin).
  SPI.begin(36,35,37,4);
  mounted=SD.begin(4,SPI,20000000);
  meter::log("after-SD");
  if (!mounted) {note("No SD / DEMO ready");return;}
  auto root=SD.open("/");
  if (!root || !root.isDirectory()) {note("SD root error");return;}
  unsigned voice=0,voiceMp3=0;
  while (count<maxFiles) {
    auto f=root.openNextFile();
    if (!f) break;
    const char* name=f.name();
    if (name && *name=='/') ++name;
    size_t n=name?strlen(name):0;
    if (!f.isDirectory() && n>4 && *name!='.' && (isMp3(name) || !strcasecmp(name+n-4,".wav"))) {
      if (n+2>pathLen) Serial.println("[SD] skipping long name");
      else {
        snprintf(files[count],pathLen,"/%s",name);
        ++count;
        if (!strcasecmp(name,"voice.mp3")) voiceMp3=count;
        if (!strcasecmp(name,"voice.wav")) voice=count;
        if (!strcasecmp(name,"test.wav")) indexNow=count;
        Serial.printf("[SD] %u %s\n",count,files[count-1]);
      }
    }
    f.close();
  }
  root.close();
  if (voiceMp3) indexNow=voiceMp3;
  else if (voice) indexNow=voice;
  if (!indexNow && count) indexNow=1;
  note(count?"SD ready":"No audio / DEMO ready");
  meter::log("SD-list");
}

// Created and destroyed on the audio task, with the UI locked out of the
// shared bus only during SD access. Neither memory nor SD is copied to pcm twice.
struct Input {
  fs::File file;
  uint8_t* demo=nullptr;
  uint32_t size=0;
  const char* open() {
    if (!indexNow) {
      demo=(uint8_t*)heap_caps_malloc(wav::demoSize,meter::external);
      if (!demo) return "Demo PSRAM error";
      size=wav::demoSize;
      wav::makeDemo(demo);
    } else {
      bus::Guard lock;
      file=SD.open(selected(),FILE_READ);
      if (!file) return "SD open failed";
      size=file.size();
    }
    return nullptr;
  }
  bool readAt(uint32_t off,uint8_t* dst,size_t n) {
    if (off>size || n>size-off) return false;
    if (demo) {memcpy(dst,demo+off,n);return true;}
    bus::Guard lock;
    if (file.position()!=off && !file.seek(off)) return false;
    return file.read(dst,n)==n;
  }
  ~Input() {
    if (demo) heap_caps_free(demo);
    if (file) {bus::Guard lock;file.close();}
  }
};

// Only this task queues channel 0. Both formats use the same three internal
// buffers. Two may be in use by M5Unified while we fill the third.
struct Output {
  uint32_t hz=0,seq=0,gaps=0;
  uint64_t sent=0;
  uint32_t latest=0,previous=0;
  meter::Snapshot atStart{};
  void start(unsigned sampleRate,unsigned ch,unsigned ms) {
    hz=sampleRate;rate=hz;channels=ch;totalMs=ms;
    lip.begin(hz);
    note("Playing");
  }
  int16_t* buffer() {return reinterpret_cast<int16_t*>(pcm+(seq%blocks)*blockSize);}
  const char* submit(unsigned n,bool last) {
    auto* p=buffer();
    uint32_t wait=millis();
    while (M5.Speaker.isPlaying(channel)>=2) {
      if (cancel) return "Stopped";
      if (millis()-wait>2500) return "Speaker timeout";
      vTaskDelay(1);
    }
    if (cancel) return "Stopped";
    const bool empty=!M5.Speaker.isPlaying(channel);
    if (seq && empty) ++gaps;
    if (!M5.Speaker.playRaw(p,n,hz,false,1,channel)) return "Speaker queue error";
    lip.accept(p,n,micros(),empty,last);
    if (++seq==1) {
      atStart=meter::Snapshot::read();
      if (remote && rxFormat.mp3) netpcm::stream.started();
    }
    previous=latest;latest=n;sent+=n;
    auto q=M5.Speaker.isPlaying(channel);
    uint32_t queued=(q?latest:0)+(q>=2?previous:0);
    positionMs=uint32_t((sent-queued)*1000/hz);
    return nullptr;
  }
  const char* drain() {
    uint32_t wait=millis();
    while (M5.Speaker.isPlaying(channel)) {
      if (remote && netpcm::stream.fault.load()) return netpcm::stream.fault.load();
      if (cancel) return "Stopped";
      if (millis()-wait>2500) return "Drain timeout";
      vTaskDelay(1);
    }
    totalMs=uint32_t(sent*1000/hz);
    positionMs=totalMs.load();
    Serial.printf("[LIP] windows=%u peak=%u/255 closed=%u resets=%u\n",
        unsigned(lip.count()),unsigned(lip.maxOpen()),unsigned(lip.closed()),unsigned(gaps));
    meter::log("first-PCM(snapshot)",atStart);
    return nullptr;
  }
};

const char* runWav(Input& src) {
  wav::Format fmt{};
  if (auto err=wav::parse(src,src.size,fmt)) return err;
  meter::log("source-open");
  Serial.printf("[WAV] %u Hz ch=%u PCM16 offset=%u bytes=%u duration=%u ms\n",
    unsigned(fmt.hz),fmt.channels,unsigned(fmt.offset),unsigned(fmt.bytes),unsigned(fmt.duration(fmt.bytes)));
  if (fmt.channels==2) Serial.println("[WAV] stereo input -> LEFT only / mono");
  Output out;
  out.start(fmt.hz,fmt.channels,fmt.duration(fmt.bytes));
  uint32_t done=0,slowest=0;
  while (done<fmt.bytes) {
    if (cancel) return "Stopped";
    const uint32_t n=std::min<uint32_t>(blockSize,fmt.bytes-done);
    auto* samples=out.buffer();
    uint32_t t=micros();
    if (!src.readAt(fmt.offset+done,reinterpret_cast<uint8_t*>(samples),n)) return "SD read failed";
    slowest=std::max(slowest,uint32_t(micros()-t));
    const uint32_t frames=n/fmt.frame();
    if (fmt.channels==2)
      for (uint32_t i=0;i<frames;++i) samples[i]=samples[2*i];
    done+=n;
    if (auto err=out.submit(frames,done==fmt.bytes)) return err;
  }
  if (auto err=out.drain()) return err;
  Serial.printf("[WAV] blocks=%u queueEmpty=%u maxRead_us=%u\n",
    unsigned(out.seq),unsigned(out.gaps),unsigned(slowest));
  return nullptr;
}

struct ReleaseStream {
  void operator()(mp3::Stream* p) const {p->~Stream();heap_caps_free(p);}
};
template<class Source> const char* runMp3(Source& src) {
  meter::log("source-open");
  void* mem=heap_caps_malloc(sizeof(mp3::Stream),meter::external);
  if (!mem) return "No MP3 PSRAM";
  std::unique_ptr<mp3::Stream,ReleaseStream> stream(new(mem) mp3::Stream{});
  auto& mp=*stream;
  meter::log("mp3-ready");
  Serial.printf("[MP3] file=%u workPS=%u input=%u decoder=%u scratch=%u framePCM=%u\n",
      unsigned(src.size),unsigned(sizeof(mp)),unsigned(sizeof(mp.input)),unsigned(sizeof(mp.decoder)),
      unsigned(sizeof(mp.scratch)),unsigned(sizeof(mp.pcm)));
  if (auto err=mp.open(src)) return err;
  Output out;
  constexpr unsigned limit=blockSize/sizeof(int16_t);
  unsigned filled=0;
  uint32_t fillBegin=micros(),maxFill=0;
  while (!mp.finished()) {
    if (remote && netpcm::stream.fault.load()) return netpcm::stream.fault.load();
    unsigned n;
    if (auto err=mp.next(src,cancel,n)) return err;
    if (!n) continue;
    if (!out.hz) {
      Serial.printf("[MP3] %u Hz ch=%u -> %s / mono duration~%u ms\n",
          unsigned(mp.hz),unsigned(mp.channels),mp.channels==2?"LEFT":"PCM16",unsigned(mp.duration));
      out.start(mp.hz,mp.channels,mp.duration);
    }
    for (unsigned off=0;off<n;) {
      unsigned part=std::min(n-off,limit-filled);
      memcpy(out.buffer()+filled,mp.pcm+off,part*sizeof(int16_t));
      off+=part;filled+=part;
      if (filled==limit) {
        // Exclude first-block startup/logging and waiting for a speaker slot.
        if (out.seq) maxFill=std::max(maxFill,uint32_t(micros()-fillBegin));
        if (auto err=out.submit(filled,mp.finished() && off==n)) return err;
        filled=0;fillBegin=micros();
      }
    }
  }
  if (!mp.samples) return "No MP3 audio";
  if (filled) {if (auto err=out.submit(filled,true)) return err;}
  if (auto err=out.drain()) return err;
  Serial.printf("[MP3] frames=%u samples=%llu blocks=%u queueEmpty=%u maxRead_us=%u maxDecode_us=%u maxFill_us=%u\n",
      unsigned(mp.frames),(unsigned long long)mp.samples,unsigned(out.seq),unsigned(out.gaps),
      unsigned(mp.maxRead),unsigned(mp.maxDecode),unsigned(maxFill));
  return nullptr;
}

struct MemoryInput {
  const uint8_t* data;
  uint32_t size;
  bool readAt(uint32_t off,uint8_t* dest,size_t len) {
    if (off>size || len>size-off) return false;
    memcpy(dest,data+off,len);return true;
  }
};
const char* runRemote() {
  if (rxFormat.mp3) {
    uint32_t t=millis();
    while (!cancel) {
      if (auto err=netpcm::stream.fault.load()) return err;
      if (auto* data=netpcm::stream.mp3Data(*netpcm::buffer,millis())) {
        MemoryInput src{data,rxFormat.bytes};
        Serial.printf("[MP3] MQTT received=%u wait_ms=%u\n",unsigned(src.size),unsigned(millis()-t));
        return runMp3(src);
      }
      vTaskDelay(1);
    }
    return "Stopped";
  }
  Output out;
  uint32_t done=0,waitAt=millis(),longest=0;
  auto f=rxFormat;
  Serial.printf("[PCM] %u Hz ch=%u bytes=%u chunk=%u%s\n",unsigned(f.hz),unsigned(f.ch),
      unsigned(f.bytes),unsigned(f.chunk),f.ch==2?" LEFT only":"");
  Serial.printf("[PCM] mode=%s target=%u B\n",f.bufferAll?"FULL":"STREAM",unsigned(f.startBytes()));
  while (done<f.bytes) {
    if (cancel) return "Stopped";
    if (auto err=netpcm::stream.fault.load()) return err;
    auto* dst=out.buffer();
    unsigned n=netpcm::stream.pull(*netpcm::buffer,reinterpret_cast<uint8_t*>(dst),millis());
    if (!n) {vTaskDelay(1);continue;}
    if (!done) {
      Serial.printf("[PCM] prebuffer_ms=%u\n",unsigned(millis()-waitAt));
      meter::log("pcm-prebuffer");
      out.start(f.hz,f.ch,uint32_t(uint64_t(f.bytes)*1000/(f.hz*2*f.ch)));
    } else longest=std::max<uint32_t>(longest,millis()-waitAt);
    unsigned frames=n/(2*f.ch);
    if (f.ch==2) for (unsigned i=0;i<frames;++i) dst[i]=dst[2*i];
    done+=n;
    if (auto err=out.submit(frames,done==f.bytes)) return err;
    waitAt=millis();
  }
  auto err=out.drain();
  Serial.printf("[PCM] blocks=%u queueEmpty=%u maxWait_ms=%u\n",
      unsigned(out.seq),unsigned(out.gaps),unsigned(longest));
  return err;
}

const char* run() {
  if (cancel) return "Stopped";
  Input src;
  if (auto err=src.open()) return err;
  return isMp3(selected())?runMp3(src):runWav(src);
}

void worker(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
    const char* result=nullptr;
    const unsigned runs=repeats.load();
    for (unsigned i=1;i<=runs;++i) {
      if (runs>1) Serial.printf("[REPEAT] %u/%u\n",i,runs);
      result=remote?runRemote():run();
      lip.clear();
      if (result || i==runs) break;
      meter::log("between-plays");
      for (int j=0;j<25 && !cancel;++j) vTaskDelay(pdMS_TO_TICKS(10));
      if (cancel) {result="Stopped"; break;}
      positionMs=0;
    }
    if (result) {
      M5.Speaker.stop(channel);
      uint32_t t=millis();
      while (M5.Speaker.isPlaying(channel) && millis()-t<2500) vTaskDelay(1);
    }
    if (result && !cancel) failed=true;
    note(result?result:"Done");
    if (remote) {
      auto stats=netpcm::stream.close(result);
      Serial.printf("[RX] bytes=%u packets=%u duplicates=%u peak=%u/%u\n",
        unsigned(stats.bytes),unsigned(stats.packets),unsigned(stats.duplicates),unsigned(stats.peak),rxFormat.mp3?std::max<unsigned>(netpcm::ringBytes,rxFormat.bytes):netpcm::ringBytes);
      remote=false;resetProgress();
    }
    meter::log("after-play");
    active=false; dirty=true;
  }
}

void play(unsigned times=1) {
  if (active) return;
  if (!available) {note("Audio init failed");return;}
  if (M5.Speaker.isPlaying(channel)) {note("Speaker busy");return;}
  resetProgress();
  cancel=false; failed=false; repeats=times;
  Serial.printf("[%s] #%u %s\n",formatName(),++started,selected());
  meter::log("before-play");
  note("Opening");
  active=true;
  xTaskNotifyGive(meter::audioTask);
}
void command(char key) {
  switch (key) {
    case 'p': play();break;
    case 't': play(10); break;
    case 's': if (active) cancel=true; break;
    case 'r': scanCard();break;
    case 'd':
    case 'n':
      if (!active) {
        indexNow=key=='d'?0:(indexNow+1)%(count+1);
        resetProgress(); note("Ready");Serial.printf("[%s] %s\n",formatName(),selected());
      }
      break;
    case '+':case '-':
      volume=uint8_t(std::max(0,std::min(255,int(volume)+(key=='+'?12:-12))));
      M5.Speaker.setVolume(volume); dirty=true;
      Serial.printf("[VOL] %u\n",volume);break;
    case 'f': if (faceReady) {faceVisible=!faceVisible; dirty=true;} break;
    case 'm': meter::log("manual"); break;
  }
}

using namespace screen;
void button(int x,int y,int w,const char* s,bool primary=false,bool enabled=true) {
  M5.Display.fillRoundRect(x,y,w,38,7,primary?mint:pane);
  text(x+(w-int(strlen(s))*12)/2,y+11,s,primary?bg:(enabled?white:dim));
}
void draw(bool full) {
  auto mem=meter::Snapshot::read();
  const bool busy=active;
  const uint32_t pos=positionMs,dur=totalMs;
  auto& d=M5.Display;
  char b[52];
  bus::Guard lock;
  d.startWrite();
  if (full) {
    title("AUDIO 1.9.0");
    d.fillRoundRect(163,2,73,26,6,faceReady?mint:pane);
    text(176,7,"FACE",faceReady?bg:dim);
    text(263,7,"< IP",mint);
    d.fillRect(0,32,320,116,bg);
    safeLabel(b,remote?(rxFormat.mp3?"MQTT / MP3":"MQTT / PCM16"):selected(),26);
    text(10,37,b,white);
    snprintf(b,sizeof b,"%s   %u/%u",status.load(),indexNow,count);
    text(10,60,b,busy?mint:amber,1);
    snprintf(b,sizeof b,"VOL %3u",volume);
    text(261,60,b,white,1);
    if (rate) snprintf(b,sizeof b,"%u Hz  /  %s  /  %s",unsigned(rate.load()),(remote?rxFormat.mp3:isMp3(selected()))?"MP3":"PCM16",channels==1?"MONO":"LEFT -> MONO");
    else snprintf(b,sizeof b,"0 = DEMO     SCAN = WAV + MP3");
    text(10,78,b,dim,1);
    button(8,151,122,busy?"STOP":"PLAY",true);
    button(137,151,85,"NEXT",false,!busy);
    button(229,151,83,"SCAN",false,!busy);
    button(8,196,85,"-",false);
    button(100,196,120,detail?"BACK":"MEM",detail);
    button(227,196,85,"+",false);
  }
  if (detail) {
    d.fillRect(0,32,320,116,bg);
    text(10,38,"MEMORY / bytes",mint);
    text(12,64,"POOL         FREE       MIN     LARGEST",dim,1);
    snprintf(b,sizeof b,"INT     %9u %9u  %9u",unsigned(mem.ram.free),unsigned(mem.ram.minFree),unsigned(mem.ram.largest));
    text(12,80,b,white,1);
    snprintf(b,sizeof b,"PSRAM   %9u %9u  %9u",unsigned(mem.ps.free),unsigned(mem.ps.minFree),unsigned(mem.ps.largest));
    text(12,96,b,white,1);
    snprintf(b,sizeof b,"STACK LOW   loop %u    audio %u",
      meter::mainTask?unsigned(uxTaskGetStackHighWaterMark(meter::mainTask)):0,
      meter::audioTask?unsigned(uxTaskGetStackHighWaterMark(meter::audioTask)):0);
    text(12,114,b,dim,1);
    snprintf(b,sizeof b,"%s     VOL %u",status.load(),volume);
    text(12,132,b,amber,1);
    d.endWrite();
    return;
  }
  d.fillRect(10,96,300,48,bg);
  const uint32_t length=dur?uint32_t(uint64_t(300)*std::min(pos,dur)/dur):0;
  d.fillRect(10,96,300,4,pane);
  if (length) d.fillRect(10,96,length,4,mint);
  snprintf(b,sizeof b,"%02lu:%02lu / %02lu:%02lu   INT free %u KiB",
       (unsigned long)(pos/60000),(unsigned long)(pos/1000%60),
       (unsigned long)(dur/60000),(unsigned long)(dur/1000%60),unsigned(mem.ram.free/1024));
  text(10,109,b,white,1);
  snprintf(b,sizeof b,"INT max %u KiB     PSRAM free %u KiB",
       unsigned(mem.ram.largest/1024),unsigned(mem.ps.free/1024));
  text(10,127,b,dim,1);
  d.fillRect(10,139,300,10,bg);
  snprintf(b,sizeof b,"MQTT %s  %.28s",netpcm::status(),mqttConfig::deviceId);
  text(10,139,b,mint,1);
  d.endWrite();
}
} // namespace

bool busy(){return active.load();}
bool takeRemote() {
  if (!netpcm::buffer) return false;
  bool occupied=active || !available || M5.Speaker.isPlaying(channel);
  if (!netpcm::stream.take(rxFormat,millis(),occupied)) return false;
  resetProgress();
  cancel=false;failed=false;remote=true;repeats=1;active=true;
  if (faceReady && !detail) faceVisible=true;
  meter::log("before-play");note("Buffering");
  xTaskNotifyGive(meter::audioTask);
  return true;
}
void begin() {
  meter::baseline();
  bus::mutex=xSemaphoreCreateRecursiveMutex();
  if (!bus::mutex) {note("SPI lock failed");return;}
  if (!M5.Speaker.begin()) {note("Speaker init failed");return;}
  M5.Speaker.setVolume(volume);
  meter::log("speaker");
  pcm=(uint8_t*)heap_caps_malloc(blockSize*blocks,meter::internal);
  if (!pcm) {note("PCM buffer failed");return;}
  meter::log("3x4608-PCM");
  if (xTaskCreatePinnedToCore(worker,"audioTask",6144,nullptr,3,&meter::audioTask,1)!=pdPASS) {
    heap_caps_free(pcm);pcm=nullptr;meter::audioTask=nullptr;note("Task init failed");return;
  }
  available=true;
  meter::log("audio-ready");
  faceReady=faceview::begin();
  if (!faceReady) note("Face memory error");
  Serial.println("[KEY] p:play t:10x s:stop d:demo r:scan SD n:next +/-:volume m:memory f:face");
}
void show(){
  dirty=false;
  if (faceVisible) faceview::refresh(mouth(),active,true);
  else draw(true);
}
bool tap(int x,int y) {
  if (faceVisible) {
    if (y<44) {
      if (x<94) {faceVisible=false; dirty=true;}
      else if (x>=226) command(active?'s':'p');
    } else {
      faceview::select(x,y);dirty=true;
    }
    return false;
  }
  if (y<32 && x>=243) return true;
  if (y<32 && x>=155 && x<243) {command('f');return false;}
  if (y>=151 && y<189) {
    if (x>=8 && x<130) {
      if (active) command('s');
      else {
        if (faceReady && !detail) faceVisible=true;
        command('p');
      }
    }
    if (x>=137 && x<222) command('n');
    if (x>=229 && x<312) command('r');
  }
  if (y>=196 && y<234) {
    if (x>=8 && x<93) command('-');
    if (x>=100 && x<220) {detail=!detail; dirty=true; if (detail) command('m');}
    if (x>=227 && x<312) command('+');
  }
  return false;
}
void poll(bool visible) {
  static uint32_t last=0,logTime=0;
  if (!active) logTime=millis();
  else if (millis()-logTime>=5000) {logTime=millis();meter::log("playing");}
  for (int i=0;i<16 && Serial.available();i++) command(Serial.read());
  if (failed.exchange(false)) {faceVisible=false;detail=false;dirty=true;}
  if (visible) {
    const bool full=dirty.exchange(false);
    if (faceVisible) {
      faceview::refresh(mouth(),active,full);
      return;
    }
    if (full || millis()-last>=400) {draw(full);last=millis();}
  }
}
}

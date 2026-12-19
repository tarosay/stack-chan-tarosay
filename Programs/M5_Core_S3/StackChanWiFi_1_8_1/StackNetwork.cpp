#include "MqttPcm.h"
#include "MqttConfig.h"
#include "WavPlayer.h"
#include "StackNetwork.h"
#include "Portal.h"
#include "Screen.h"
#include "Menu.h"
#include <Preferences.h>
#include <atomic>
#include <esp_attr.h>
#include <esp_random.h>
#include <esp_system.h>
#include <esp_wifi.h>

namespace StackNetwork {
namespace {
using namespace sc;
using namespace screen;
constexpr uint32_t JOIN_MS=20000;
constexpr bool ENABLE_DNS_FALLBACK=true;  // DNSを自動設定だけにする場合は false
constexpr char NS[]="sc_wifi";
constexpr char KEY[]="profiles_v1";
// 内部RAMの未初期化領域を利用。ソフトウェア再起動直後の一度だけ取り出す。
__NOINIT_ATTR Candidate handoff;
std::atomic<int> lastReason{0};
std::atomic<bool> associated{false};
bool inApp=false, wasSaved=false, pressed=false;
uint32_t pressedAt=0, lostSince=0;
IPAddress shownIP;

void onWifi(WiFiEvent_t event, WiFiEventInfo_t info) {
  if (event==ARDUINO_EVENT_WIFI_STA_CONNECTED) {
    lastReason=0;
    associated=true;
  }
  if (event==ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    lastReason=info.wifi_sta_disconnected.reason;
    associated=false;
  }
}
bool ready() {
  return WiFi.status()==WL_CONNECTED && uint32_t(WiFi.localIP())!=0;
}
bool load(Saved& saved) {
  Preferences prefs;
  if (!prefs.begin(NS,false)) return false;
  if (!prefs.isKey(KEY)) return true;
  return prefs.getBytesLength(KEY)==sizeof saved &&
         prefs.getBytes(KEY,&saved,sizeof saved)==sizeof saved && validList(saved);
}
bool save(const Saved& saved) {
  Preferences prefs;
  return prefs.begin(NS,false) && prefs.putBytes(KEY,&saved,sizeof saved)==sizeof saved;
}
void fatal(const char* problem) {
  Serial.println(problem);
  {bus::Guard lock;
  title("WI-FI  /  ERROR",amber); text(10,65,problem,amber);
  text(10,122,"Tap to restart");}
  delay(500);
  for (;;) {
    M5.update();
    if (M5.Touch.getDetail().wasPressed()) ESP.restart();
    delay(15);
  }
}

// スキャン結果の本体は scanDelete() で解放されるため、必要な値だけコピー。
// SSIDごとに一時的に保持し、NVS には書かない。
struct AccessPoint {
  uint8_t channel=0;
  uint8_t bssid[6]={};
  int8_t rssi=-128;
  bool seen=false;

  void consider(const wifi_ap_record_t& ap) {
    seen=true;
    // パスワード方式の対象に限って宛先を指定する。他の方式は通常の選択に任せる。
    if (ap.authmode!=WIFI_AUTH_WPA2_PSK && ap.authmode!=WIFI_AUTH_WPA_WPA2_PSK &&
        ap.authmode!=WIFI_AUTH_WPA3_PSK && ap.authmode!=WIFI_AUTH_WPA2_WPA3_PSK) return;
    if (ap.primary<1 || ap.primary>14 || (channel && ap.rssi<=rssi)) return;
    channel=ap.primary;
    rssi=ap.rssi;
    memcpy(bssid,ap.bssid,sizeof bssid);
  }
};

const char* authText(wifi_auth_mode_t mode) {
  switch (mode) {
    case WIFI_AUTH_OPEN: return "OPEN";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA";
    case WIFI_AUTH_WPA2_PSK: return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
    case WIFI_AUTH_WPA3_PSK: return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "Enterprise";
    default: return "Other";
  }
}
const char* cipherText(wifi_cipher_type_t type) {
  switch (type) {
    case WIFI_CIPHER_TYPE_NONE: return "NONE";
    case WIFI_CIPHER_TYPE_TKIP: return "TKIP";
    case WIFI_CIPHER_TYPE_CCMP: return "CCMP";
    case WIFI_CIPHER_TYPE_TKIP_CCMP: return "TKIP/CCMP";
    case WIFI_CIPHER_TYPE_GCMP: return "GCMP";
    case WIFI_CIPHER_TYPE_GCMP256: return "GCMP256";
    default: return "Other";
  }
}
void logCandidate(const char* name,const wifi_ap_record_t& ap) {
  const auto* b=ap.bssid;
  Serial.printf("[APSCAN] %s CH=%d RSSI=%d BSSID=%02X:%02X:%02X:%02X:%02X:%02X "
                "auth=%s(%d) pair=%s(%d) group=%s(%d)\n",name,int(ap.primary),int(ap.rssi),
                b[0],b[1],b[2],b[3],b[4],b[5],authText(ap.authmode),int(ap.authmode),
                cipherText(ap.pairwise_cipher),int(ap.pairwise_cipher),
                cipherText(ap.group_cipher),int(ap.group_cipher));
}

// 初回は登録済み全件と新規候補を同時に検索。再試行時は対象の1件だけを照合。
bool scan(const Saved* saved,Nearby* nearby,AccessPoint* found,
          const char* target,AccessPoint& extra,Terminal& term, const uint8_t* avoid=nullptr) {
  AccessPoint alternate{};
  term.log(saved?"Scanning 2.4 GHz...":"Rescanning 2.4 GHz...",mint);
  extra=AccessPoint{};
  int n=WiFi.scanNetworks(false,true);
  bool complete=n>=0;
  for (int i=0;i<n;++i) {
    auto* ap=static_cast<wifi_ap_record_t*>(WiFi.getScanInfoByIndex(i));
    if (!ap) { complete=false; continue; }
    const char* name=reinterpret_cast<const char*>(ap->ssid);
    if (!validText(name,33,1)) continue;
    if (nearby) nearby->add(name,ap->rssi);
    const bool match=target && !strcmp(name,target);
    int k=saved?lookup(*saved,name):-1;
    if (match || k>=0) logCandidate(name,*ap);
    if (match) {
      extra.consider(*ap);
      if (avoid && memcmp(avoid,ap->bssid,6)!=0) alternate.consider(*ap);
    }
    if (k>=0) found[k].consider(*ap);
  }
  if (alternate.channel) extra=alternate;
  WiFi.scanDelete();
  if (saved) {
    for (int i=0;i<saved->count;++i) {
      if (!found[i].seen) continue;
      term.log(String("Found ")+saved->entry[i].ssid,mint);
      if (found[i].channel)
        term.log(String("CH ")+int(found[i].channel)+"  "+int(found[i].rssi)+" dBm",dim);
    }
  }
  if (complete) term.log(String("AP count ")+n,dim);
  else term.log("Scan incomplete",amber);
  return complete;
}

constexpr unsigned MAX_TRIES=3;
constexpr uint32_t RETRY_GRACE_MS=5000;
bool retryable(int reason) {
  return reason==WIFI_REASON_NO_AP_FOUND || reason==WIFI_REASON_AUTH_EXPIRE ||
         reason==WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY;
}

bool join(const Credential& c,Terminal& term,AccessPoint ap) {
  bool securityMismatch=false;
  for (unsigned attempt=1;attempt<=MAX_TRIES;++attempt) {
    bool automatic=false;
    if (attempt>1) {
      term.log("Retry in 1s",amber);
      delay(1000);
      // 毎回全チャンネルを再検索する。未検出時も前回のBSSIDは使わない。
      const AccessPoint previous=ap;
      scan(nullptr,nullptr,nullptr,c.ssid,ap,term,previous.channel?previous.bssid:nullptr);
      const bool different=ap.channel && previous.channel &&
                           memcmp(previous.bssid,ap.bssid,6)!=0;
      // 210 後に代替がないときと最終回だけは宛先を固定しない。
      automatic=attempt==MAX_TRIES || (securityMismatch && !different) || !ap.channel;
      if (!ap.seen) term.log("AP not seen / try SSID",amber);
      if (automatic) ap.channel=0;
      else if (different) term.log("Try another BSSID",mint);
    }
    char msg[40];
    snprintf(msg,sizeof msg,"Join %u/%u ",attempt,MAX_TRIES);
    term.log(String(msg)+c.ssid);
    if (ap.channel) {
      const auto* b=ap.bssid;
      snprintf(msg,sizeof msg,"CH %u  %d dBm",unsigned(ap.channel),int(ap.rssi));
      term.log(msg,dim);
      snprintf(msg,sizeof msg,"BSSID %02X:%02X:%02X:%02X:%02X:%02X",
               b[0],b[1],b[2],b[3],b[4],b[5]);
      term.log(msg,dim);
    } else term.log(automatic?"SSID / ALL CHANNELS":"SSID only",dim);
    associated=false;
    lastReason=0;
    WiFi.setScanMethod(automatic?WIFI_ALL_CHANNEL_SCAN:WIFI_FAST_SCAN);
    WiFi.begin(c.ssid,c.key,ap.channel,ap.channel?ap.bssid:nullptr);
    const uint32_t started=millis();
    bool sawLink=false, waiting=false;
    uint32_t failedAt=0;
    while (millis()-started<JOIN_MS) {
      const bool linked=associated.load();
      if (linked && !sawLink) {
        term.log("WiFi OK / DHCP...",mint); sawLink=true;
      }
      if (ready() && WiFi.SSID()==c.ssid) {
        term.log(String("IP  ")+WiFi.localIP().toString(),mint);
        term.log(String("GW  ")+WiFi.gatewayIP().toString());
        Serial.printf("[JOIN] success %u/%u CH=%d\n",attempt,MAX_TRIES,int(WiFi.channel()));
        Serial.printf("[JOIN] connected BSSID=%s\n",WiFi.BSSIDstr().c_str());
        return true;
      }
      // Arduino側の初回自動再接続に猶予を与える。リンク成立後は DHCP を通常通り待つ。
      if (!linked && retryable(lastReason.load())) {
        if (!waiting) { failedAt=millis(); waiting=true; }
        if (millis()-failedAt>=RETRY_GRACE_MS) break;
      } else waiting=false;
      M5.update(); delay(25);
    }
    // disconnect() のイベントで理由が上書きされる前に記録する。
    const bool linked=associated.load();
    const int reason=lastReason.load();
    securityMismatch=reason==WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY;
    const bool again=!linked && retryable(reason) && attempt<MAX_TRIES &&
                     !(securityMismatch && automatic);
    const char* status=linked?"DHCP timeout":
        securityMismatch?"SECURITY MISMATCH":
        reason==WIFI_REASON_NO_AP_FOUND?"NO_AP_FOUND":
        reason==WIFI_REASON_AUTH_EXPIRE?"AUTH_EXPIRE":
        reason?"WiFi failed":"WiFi timeout";
    term.log(status,amber);
    if (reason) term.log(String("Disconnect reason ")+reason,amber);
    Serial.printf("[JOIN] failed %u/%u reason=%d elapsed=%lu ms retry=%s\n",
                  attempt,MAX_TRIES,reason,(unsigned long)(millis()-started),again?"yes":"no");
    WiFi.disconnect(false,false,800);
    if (!again) {delay(250); break;}
  }
  return false;
}
void dns(Terminal* log) {
  IPAddress a=WiFi.dnsIP(0), b=WiFi.dnsIP(1);
  Serial.printf("[DNS] primary=%s secondary=%s\n",a.toString().c_str(),b.toString().c_str());
  if (ENABLE_DNS_FALLBACK && a==IPAddress(0,0,0,0) && b==IPAddress(0,0,0,0)) {
    const IPAddress google(8,8,8,8);
    bool ok=WiFi.STA.dnsIP(0,google) && WiFi.dnsIP(0)==google;
    const char* msg=ok?"DNS fallback 8.8.8.8":"DNS fallback failed";
    if (log) log->log(msg,ok?mint:amber); else Serial.println(msg);
  } else if (log) {
    log->log(String("DNS ")+(a==IPAddress(0,0,0,0)?b:a).toString());
  }
}
const char* shownMqtt=nullptr;
void mqttLabel() {
  shownMqtt=netpcm::status();
  char line[52];
  snprintf(line,sizeof line,"MQTT %s  %.28s",shownMqtt,mqttConfig::deviceId);
  bus::Guard lock;
  M5.Display.fillRect(0,156,320,12,bg);
  center(158,line,mint,1);
}
void connectScreen() {
  shownIP=WiFi.localIP();
  address(wasSaved);mqttLabel();
}
void returnScreen() {
  if (inApp) player::show();
  else connectScreen();
}

// 一覧を閉じてからスキャンと接続を始め、管理用の領域を先に解放する。
menu::Result manage(char (&target)[33]) {
  using menu::Result;
  Saved saved{};
  if (!load(saved)) fatal("NVS read failed");
  int active=lookup(saved,WiFi.SSID().c_str());
  Serial.printf("[MENU] saved=%u\n",unsigned(saved.count));
  for (int i=0;i<saved.count;++i)
    Serial.printf("[MENU] #%d %s%s\n",i+1,saved.entry[i].ssid,active==i?" (active)":"");
  menu::Model m;
  Result result=Result::Redraw;
  uint32_t drawn=0;
  bool armed=false;
  while (ready()) {
    if (result==Result::Redraw) {
      menu::draw(m,saved,active);
      drawn=millis();
      armed=false;
    }
    result=Result::Ignore;
    delay(12);
    M5.update();
    auto t=M5.Touch.getDetail();
    // 長押し解除と連打を無視。確認画面では描画後500ms以降の新しいタップだけ受け付ける。
    if (t.wasPressed()) armed=millis()-drawn>=(m.page==menu::Page::Confirm?500u:120u);
    if (!t.wasReleased()) continue;
    bool click=armed && t.wasClicked();
    armed=false;
    if (!click || !ready()) continue;
    result=m.tap(t.base_x,t.base_y,saved.count);
    if (result==Result::Ignore || result==Result::Redraw) continue;
    if (result==Result::Switch) {
      if (active==m.index) result=Result::Back;
      else {
        memcpy(target,saved.entry[m.index].ssid,sizeof target);
        Serial.printf("[MENU] switch -> %s\n",target);
      }
    } else if (result==Result::Erase) {
      const bool current=m.index==active;
      if (removeAt(saved,m.index) && save(saved)) {
        if (current) wasSaved=false;
        Serial.printf("[MENU] removed #%d / saved=%u\n",m.index+1,unsigned(saved.count));
        menu::notice(jp::deleted,mint,current && ready());
      } else {
        Serial.println("[MENU] NVS write failed");
        menu::notice(jp::failed,amber);
      }
      result=Result::Back;
    }
    break;
  }
  wipe(&saved,sizeof saved);
  return ready()?result:Result::Back;
}
void setupMode(const Saved& saved,const Nearby& nearby,Terminal& term,bool failed) {
  term.log("Start setup AP",amber);
  if (!WiFi.mode(WIFI_AP)) fatal("AP mode failed");
  char ap[24], pass[13]={};
  // スマホに残った古いパスワードによる自動再接続を避けるため、SSIDも毎回変える。
  snprintf(ap,sizeof ap,"SC-SET-%04X",unsigned(esp_random() & 0xffffu));
  constexpr char symbols[]="ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  for (unsigned i=0;i<12;++i) pass[i]=symbols[esp_random()%32];
  if (!WiFi.softAP(ap,pass,6,0,1,false,WIFI_AUTH_WPA2_PSK,WIFI_CIPHER_TYPE_CCMP) ||
      WiFi.softAPIP()!=IPAddress(192,168,4,1)) fatal("AP start failed");
  if (!openPortal(saved,nearby)) fatal("HTTP start failed");
  term.log(String("AP ")+ap);
  term.log("http://192.168.4.1/");
  heap("setup server on");
  delay(600);
  uint8_t clients=WiFi.softAPgetStationNum();
  setupAP(ap,pass,failed,clients!=0);
  Serial.printf("[AP] clients=%u  QR=%s\n",unsigned(clients),clients?"URL":"WiFi");
  for (;;) {
    M5.update();
    uint8_t now=WiFi.softAPgetStationNum();
    if (clients!=now) {
      clients=now;
      Serial.printf("[AP] clients=%u  QR=%s\n",unsigned(now),now?"URL":"WiFi");
      setupAP(ap,pass,failed,now!=0);
    }
    auto t=M5.Touch.getDetail();
    if (submitted() || (t.wasClicked() && t.y>=197)) break;
    delay(15);
  }
  wipe(pass,sizeof pass);
  if (submitted()) {
    {bus::Guard lock;
    title("WI-FI  /  SETUP"); center(97,"Received",mint);
    center(135,"Restarting CoreS3",white);}
    delay(1400);
  }
  Credential c{};
  bool have=closePortal(c);
  if (have) stage(handoff,c);
  wipe(&c,sizeof c);
  heap("setup server off");
  Serial.println(have?"[AP] New candidate / restart":"[AP] Retry saved / restart");
  Serial.flush();
  ESP.restart();
}

// 画面の待ち受け中だけ必要なデータをローカルに配置。
// 接続後は一覧、端末ログ、HTTPサーバーのタスク・ソケットを残さない。
void run(bool manual, Credential* candidate, const char* target=nullptr) {
  Terminal term;
  term.start();
  Saved saved{};
  if (!load(saved)) fatal("NVS read failed");
  term.log(String("Saved ")+saved.count+" / max "+LIMIT);
  if (!WiFi.mode(WIFI_STA)) fatal("STA start failed");
  WiFi.setAutoReconnect(false);
  const int previous=target ? lookup(saved,WiFi.SSID().c_str()) : -1;
  const int requested=target ? lookup(saved,target) : -1;
  if (!target && (manual || WiFi.STA.connected())) WiFi.disconnect(false,false,1000);
  delay(250);
  heap("STA");
  Nearby nearby{};
  AccessPoint found[LIMIT]{}, trial{};
  bool complete=scan(&saved,&nearby,found,candidate?candidate->ssid:nullptr,trial,term);
  if (target && (requested<0 || !found[requested].seen)) {
    Serial.println("[MENU] target not found or scan incomplete");
    wipe(&saved,sizeof saved);
    menu::notice(jp::missing,amber,ready());
    if (ready()) returnScreen();
    return;
  }
  const Credential* winner=nullptr;
  if (candidate) {
    term.log("Try new settings",mint);
    if (join(*candidate,term,trial)) winner=candidate;
    else {
      wipe(candidate,sizeof *candidate);
      term.log("Not saved / re-enter",amber);
      delay(1600);
    }
  } else if (!manual) {
    if (target) {
      // 選択したSSIDを検出した後に初めて切断する。失敗時は直前の登録先を優先。
      WiFi.disconnect(false,false,1000);
      delay(250);
      if (join(saved.entry[requested],term,found[requested])) winner=&saved.entry[requested];
      else if (previous>=0 && previous!=requested) {
        term.log("Switch failed / restore",amber);
        if (join(saved.entry[previous],term,found[previous])) winner=&saved.entry[previous];
      }
    }
    for (int i=0;!winner && i<saved.count;++i) {
      if (i==requested || i==previous) continue;
      auto& c=saved.entry[i];
      if (complete && !found[i].seen) {
        term.log(String("Skip ")+c.ssid,dim);
        continue;
      }
      if (join(c,term,found[i])) {winner=&c; break;}
    }
  }
  if (!winner) {
    setupMode(saved,nearby,term,candidate!=nullptr);
    return;
  }
  wasSaved=true;
  if (promote(saved,*winner)) {
    wasSaved=save(saved);
    term.log(wasSaved?"Saved to NVS":"NVS write failed",wasSaved?mint:amber);
  } else term.log("NVS unchanged",dim);
  wipe(&saved,sizeof saved);
  if (candidate) wipe(candidate,sizeof *candidate);
  dns(&term);
  term.log("WiFi ready",mint);
  delay(1050);
  inApp=pressed=false;
  lostSince=0;
  connectScreen();
  heap("online");
  Serial.printf("[STACK] loop minimum free=%u bytes\n",unsigned(uxTaskGetStackHighWaterMark(nullptr)));
}
} // namespace

void begin() {
  auto cfg=M5.config();
  M5.begin(cfg);
  Serial.begin(115200);
  if (M5.Display.width()<M5.Display.height()) M5.Display.setRotation(1);
  M5.Display.setBrightness(145);
  M5.Display.setTextWrap(false);
  WiFi.persistent(false);
  WiFi.onEvent(onWifi);
  delay(500);
  Serial.println("[BOOT] StackChan WiFi 1.8.1");
  Credential candidate{};
  bool trial=consume(handoff,esp_reset_reason()==ESP_RST_SW,candidate);
  run(false,trial?&candidate:nullptr);
  wipe(&candidate,sizeof candidate);
}
void update() {
  M5.update();
  if (!ready()) {
    if (!lostSince) lostSince=millis();
    if (millis()-lostSince>=3000) {
      Serial.printf("Lost WiFi / last reason=%d\n",lastReason.load());
      run(false,nullptr);
    }
    pressed=false;
    delay(15); return;
  }
  if (lostSince || shownIP!=WiFi.localIP()) {
    lostSince=0; dns(nullptr);
    shownIP=WiFi.localIP();
    if (!inApp) connectScreen();
  }
  auto t=M5.Touch.getDetail();
  if (t.wasPressed()) {pressed=true; pressedAt=millis();}
  if (pressed && t.isPressed() && millis()-pressedAt>=2000) {
    pressed=false;
    char target[33]={};
    auto action=manage(target);
    if (action==menu::Result::Add) run(true,nullptr);
    else if (action==menu::Result::Switch) run(false,nullptr,target);
    else if (ready()) returnScreen();
  } else if (pressed && t.wasReleased()) {
    pressed=false;
    if (millis()-pressedAt < 700) {
      if (!inApp) {inApp=true; player::show();Serial.println("[MODE] AUDIO");}
      else if (player::tap(t.base_x,t.base_y)) {inApp=false; connectScreen();}
    }
  }
  netpcm::poll();
  if (player::takeRemote()) inApp=true;
  if (!inApp && shownMqtt!=netpcm::status()) mqttLabel();
  player::poll(inApp && ready());
  delay(10);
}
}

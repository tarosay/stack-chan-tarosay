#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <mqtt_client.h>
#include <freertos/queue.h>
#include "Monitor.h"
#include "MqttConfig.h"
#include "MqttPcm.h"
#include "WavPlayer.h"

namespace netpcm {
Stream stream;
Storage* buffer=nullptr;
namespace {
namespace cfg=mqttConfig;
static_assert(sizeof(cfg::deviceId)>1 && sizeof(cfg::deviceId)<=33,"Device ID must be 1..32 bytes");
std::atomic<const char*> state{"OFF"};
esp_mqtt_client_handle_t client=nullptr;
WiFiUDP udp;
bool searching=false;
unsigned probes=0;
uint32_t sent=0;
char prefix[56],ctrl[68],pcm[68],audioPrefix[56],audioCtrl[68],audioData[68];
struct Reply {char sid[maxSid+1];const char* type;const char* detail;};
QueueHandle_t replies=nullptr;
std::atomic<bool> online{false};
unsigned prefixLen=0;
int ctrlId=-1,pcmId=-1,acId=-1,adId=-1,ack=0;
uint32_t taskLow=UINT32_MAX;

// Fragment assembly is confined to the ESP-MQTT task. Only the first
// fragment is guaranteed to carry a topic. Never retain event pointers.
struct Packet {
  char sid[maxSid+1]{};
  bool control=false,audio=false;
  unsigned size=0,used=0;
  void receive(esp_mqtt_event_handle_t e) {
    if (e->current_data_offset==0) {
      size=used=0;
      if (e->retain || e->total_data_len<=0 || e->total_data_len>int(maxChunk+8) ||
          !e->topic || e->topic_len<=int(prefixLen)) return;
      audio=!memcmp(e->topic,audioPrefix,prefixLen);
      if (!audio && memcmp(e->topic,prefix,prefixLen)) return;
      const char* start=e->topic+prefixLen;
      unsigned len=e->topic_len-prefixLen;
      auto* slash=static_cast<const char*>(memchr(start,'/',len));
      if (!slash || slash==start || slash-start>maxSid) return;
      unsigned idLen=slash-start;
      if (len-idLen==5 && !memcmp(slash,"/ctrl",5)) control=true;
      else if (audio && len-idLen==5 && !memcmp(slash,"/data",5)) control=false;
      else if (!audio && len-idLen==4 && !memcmp(slash,"/pcm",4)) control=false;
      else return;
      if (audio) for (unsigned i=0;i<idLen;++i)
        if (!isalnum((unsigned char)start[i]) && start[i]!='-' && start[i]!='_') return;
      if (control && e->total_data_len>1024) return;
      memcpy(sid,start,idLen);sid[idLen]=0;size=e->total_data_len;
    }
    if (!size || e->total_data_len!=int(size) || int(used)!=e->current_data_offset ||
        !e->data || e->data_len<=0 || unsigned(e->data_len)>size-used) {size=0;return;}
    auto* p=buffer->packet;
    memcpy(p+used,e->data,e->data_len);used+=e->data_len;
    if (used!=size) return;
    size=0;
    const char* msg=nullptr;
    if (control) {
      p[used]=0;
      // The sender uses a flat JSON object. Reject deep JSON before cJSON
      // can recurse on the small MQTT task stack.
      bool quoted=false,escape=false;
      unsigned depth=0;
      for (unsigned i=0;i<used;++i) {
        char c=char(p[i]);
        if (!c) return;
        if (escape) {escape=false;continue;}
        if (quoted && c=='\\') {escape=true;continue;}
        if (c=='"') quoted=!quoted;
        if (quoted) continue;
        if ((c=='{' || c=='[') && ++depth>3) return;
        if (c=='}' || c==']') {if (!depth) return;--depth;}
      }
      auto* json=cJSON_ParseWithOpts((const char*)p,nullptr,1);
      if (json) {
        msg=stream.control(sid,json,millis(),player::busy(),audio);
        cJSON_Delete(json);
      } else msg="Bad JSON";
    } else msg=stream.push(*buffer,sid,p,used,millis(),audio);
    if (msg) Serial.printf("[RX] %s sid=%s\n",msg,sid);
    if (control || msg) {
      taskLow=std::min<uint32_t>(taskLow,uxTaskGetStackHighWaterMark(nullptr));
      if (control) Serial.printf("[MQTT] mqttLow=%u\n",unsigned(taskLow));
    }
  }
} packet;

void event(void*,esp_event_base_t,int32_t id,void* data) {
  auto* e=static_cast<esp_mqtt_event_handle_t>(data);
  switch (id) {
    case MQTT_EVENT_CONNECTED:
      ack=0;state="SUB";
      ctrlId=esp_mqtt_client_subscribe_single(e->client,ctrl,1);
      pcmId=esp_mqtt_client_subscribe_single(e->client,pcm,0);
      acId=esp_mqtt_client_subscribe_single(e->client,audioCtrl,1);
      adId=esp_mqtt_client_subscribe_single(e->client,audioData,1);
      if (ctrlId<0 || pcmId<0 || acId<0 || adId<0) {state="SUB ERROR";Serial.println("[MQTT] subscribe failed");}
      break;
    case MQTT_EVENT_SUBSCRIBED:
      if (e->data_len>0 && e->data && uint8_t(e->data[0])>=128) {
        state="DENIED";Serial.println("[MQTT] subscription denied");break;
      }
      if (e->msg_id==ctrlId) ack|=1;
      if (e->msg_id==pcmId) ack|=2;
      if (e->msg_id==acId) ack|=4;
      if (e->msg_id==adId) ack|=8;
      if (ack==15) {
        online=true;
        Serial.printf("[MQTT] MP3 %s %s (QoS1)\n",audioCtrl,audioData);
        state="READY";
        Serial.printf("[MQTT] READY %s (QoS1) %s (QoS0)\n",ctrl,pcm);
        meter::log("mqtt-ready");
      }
      break;
    case MQTT_EVENT_DATA: packet.receive(e);break;
    case MQTT_EVENT_DISCONNECTED:
      online=false;state="RETRY";packet.size=0;stream.disconnected();
      if (ack) Serial.println("[MQTT] disconnected");
      ack=0;break;
    case MQTT_EVENT_ERROR: state="ERROR";break;
    default:break;
  }
}
void connectTo(const char* host,uint16_t port) {
  searching=false;udp.stop();
  state="CONNECT";
  esp_mqtt_client_config_t c{};
  c.broker.address.hostname=host;
  c.broker.address.port=port;
  c.broker.address.transport=MQTT_TRANSPORT_OVER_TCP;
  c.session.protocol_ver=MQTT_PROTOCOL_V_3_1_1;
  c.session.keepalive=30;
  c.network.reconnect_timeout_ms=5000;
  c.network.timeout_ms=3500;
  c.task.stack_size=6144;
  c.buffer.size=1024;c.buffer.out_size=512;
  if (cfg::username[0]) {
    c.credentials.username=cfg::username;
    c.credentials.authentication.password=cfg::password;
  }
  Serial.printf("[MQTT] host=%s port=%u id=%s\n",host,port,cfg::deviceId);
  client=esp_mqtt_client_init(&c);
  if (!client || esp_mqtt_client_register_event(client,MQTT_EVENT_ANY,event,nullptr)!=ESP_OK ||
      esp_mqtt_client_start(client)!=ESP_OK) {
    if (client) esp_mqtt_client_destroy(client);
    client=nullptr;state="INIT ERROR";Serial.println("[MQTT] init failed");return;
  }
  meter::log("mqtt-start");
}
} // namespace

// Defer all status traffic until after the MQTT callback and audio processing.
void notify(const char* id,const char* type,const char* detail) {
  if (!replies) return;
  Reply r{};strlcpy(r.sid,id,sizeof r.sid);r.type=type;r.detail=detail;
  xQueueSend(replies,&r,0);
}
static void publishStatus(){
  if (!online || !client || !replies) return;
  Reply r;
  for (int i=0;i<4 && xQueueReceive(replies,&r,0)==pdPASS;++i) {
    char topic[136],body[200];
    snprintf(topic,sizeof topic,"%s%s/status",audioPrefix,r.sid);
    snprintf(body,sizeof body,"{\"sid\":\"%s\",\"type\":\"%s\",\"detail\":\"%s\"}",
        r.sid,r.type,r.detail?r.detail:"");
    esp_mqtt_client_enqueue(client,topic,body,0,0,0,true);
  }
}
const char* status(){return state.load();}
void begin() {
  if (!cfg::enabled) return;
  if (strpbrk(cfg::deviceId,"/+#")) {state="BAD ID";return;}
  meter::log("before-mqtt");
  void* mem=heap_caps_malloc(sizeof(Storage),meter::external);
  if (!mem) {state="NO PSRAM";Serial.println("[MQTT] no PSRAM");return;}
  replies=xQueueCreate(8,sizeof(Reply));
  if (!replies) {heap_caps_free(mem);state="NO QUEUE";return;}
  buffer=new(mem) Storage;
  snprintf(audioPrefix,sizeof audioPrefix,"device/%s/audio/",cfg::deviceId);
  snprintf(audioCtrl,sizeof audioCtrl,"%s+/ctrl",audioPrefix);
  snprintf(audioData,sizeof audioData,"%s+/data",audioPrefix);
  prefixLen=snprintf(prefix,sizeof prefix,"device/%s/pcm16/",cfg::deviceId);
  snprintf(ctrl,sizeof ctrl,"%s+/ctrl",prefix);snprintf(pcm,sizeof pcm,"%s+/pcm",prefix);
  Serial.printf("[MQTT] ring=%u packet=%u PSRAM=%u\n",ringBytes,unsigned(sizeof buffer->packet),unsigned(sizeof(Storage)));
  meter::log("mqtt-buffers");
  if (cfg::discovery && !cfg::username[0] && !cfg::password[0] && udp.begin(0)) {
    state="SEARCH";searching=true;
  } else connectTo(cfg::host,cfg::port);
}
void poll() {
  publishStatus();
  if (!searching || WiFi.status()!=WL_CONNECTED) return;
  if (udp.parsePacket()>0) {
    char r[96];int n=udp.read((uint8_t*)r,sizeof r-1);
    if (n>0) {
      while (n && (r[n-1]=='\r' || r[n-1]=='\n' || r[n-1]==' ')) --n;
      r[n]=0;
      if (!strncmp(r,"MQTT:",5)) {
        char* tail=nullptr;
        long port=strtol(r+5,&tail,10);
        if (port>0 && port<=65535 && *tail==':' && !strcmp(tail+1,cfg::deviceId)) {
          String addr=udp.remoteIP().toString();
          connectTo(addr.c_str(),uint16_t(port));return;
        }
      }
    }
  }
  if (probes && millis()-sent<800) return;
  if (probes==3) {connectTo(cfg::host,cfg::port);return;}
  ++probes;sent=millis();
  IPAddress bcast(uint32_t(WiFi.localIP())|~uint32_t(WiFi.subnetMask()));
  if (udp.beginPacket(bcast,cfg::discoveryPort)) {
    udp.printf("DISCOVER_MQTT_V1:%s",cfg::deviceId);
    udp.endPacket();
  }
}
}

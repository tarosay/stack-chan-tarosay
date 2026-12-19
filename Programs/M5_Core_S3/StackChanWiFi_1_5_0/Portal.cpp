#include "Portal.h"
#include "SetupPage.h"
#include <Arduino.h>
#include <esp_http_server.h>
#include <esp_random.h>
#include <atomic>

namespace sc {
namespace {
httpd_handle_t server=nullptr;
const Saved* known=nullptr;
const Nearby* hints=nullptr;
Credential accepted{};
std::atomic<bool> done{false};
char nonce[33];

esp_err_t chunk(httpd_req_t* r, const char* s) {
  return httpd_resp_send_chunk(r,s,strlen(s));
}
void headers(httpd_req_t* r) {
  httpd_resp_set_type(r,"text/html; charset=utf-8");
  httpd_resp_set_hdr(r,"Cache-Control","no-store");
  httpd_resp_set_hdr(r,"Referrer-Policy","no-referrer");
  httpd_resp_set_hdr(r,"X-Frame-Options","DENY");
  httpd_resp_set_hdr(r,"Content-Security-Policy","default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; form-action 'self'; base-uri 'none'; frame-ancestors 'none'");
}
bool localHost(httpd_req_t* r) {
  char host[32];
  return httpd_req_get_hdr_value_str(r,"Host",host,sizeof host)==ESP_OK &&
    (!strcmp(host,"192.168.4.1") || !strcmp(host,"192.168.4.1:80"));
}
esp_err_t home(httpd_req_t* r) {
  if (!localHost(r)) return httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"Open http://192.168.4.1/");
  headers(r);
  if (done.load()) return httpd_resp_sendstr(r,pageDone);
  if (chunk(r,pageStart)||chunk(r,nonce)||chunk(r,pageInputs)) return ESP_FAIL;
  for (unsigned i=0;i<hints->count;++i) {
    const auto& item=hints->items[i];
    String name=item.name;
    name.replace("&","&amp;"); name.replace("<","&lt;"); name.replace(">","&gt;");
    name.replace("\"","&quot;"); name.replace("'","&#39;");
    const int level=item.rssi>=-60?3:(item.rssi>=-75?2:1);
    char suffix[112];
    snprintf(suffix,sizeof suffix,
        "</bdi><i class='s%d' role='img' aria-label='%d dBm'></i></label>",level,int(item.rssi));
    if (chunk(r,"<label class='net'><input type='radio' name='ssid' required value='") ||
        chunk(r,name.c_str()) || chunk(r,"'><bdi>") || chunk(r,name.c_str()) || chunk(r,suffix))
      return ESP_FAIL;
  }
  if (chunk(r,pagePassword)) return ESP_FAIL;
  if (known->count==LIMIT && chunk(r,pageFull)) return ESP_FAIL;
  if (chunk(r,pageEnd)) return ESP_FAIL;
  return httpd_resp_send_chunk(r,nullptr,0);
}
esp_err_t post(httpd_req_t* r) {
  char body[385]={}, type[80]={};
  if (!localHost(r) || done.load() || !r->content_len || r->content_len >= sizeof body ||
      httpd_req_get_hdr_value_str(r,"Content-Type",type,sizeof type)!=ESP_OK ||
      strncmp(type,"application/x-www-form-urlencoded",33)) {
    httpd_resp_send_err(r,HTTPD_400_BAD_REQUEST,"Invalid request");
    return ESP_FAIL;
  }
  size_t n=0;
  uint32_t start=millis();
  while (n<r->content_len) {
    int k=httpd_req_recv(r,body+n,r->content_len-n);
    if (k<=0 || millis()-start>5000) {wipe(body,sizeof body); return ESP_FAIL;}
    n+=k;
  }
  Credential temp{};
  auto status=memchr(body,0,n) ? FormResult::Bad : parse(body,nonce,*known,temp);
  wipe(body,sizeof body);
  headers(r);
  if (status!=FormResult::Accepted) {
    wipe(&temp,sizeof temp);
    httpd_resp_set_status(r,"400 Bad Request");
    return httpd_resp_sendstr(r,status==FormResult::Full ?
      "<meta charset=utf-8>5件登録済みです。新規追加には入れ替えの確認が必要です。<a href='/'>入力画面へ</a>" :
      "<meta charset=utf-8>SSID（1〜32バイト）とパスワード（8〜63バイト）を確認してください。<a href='/'>入力画面へ</a>");
  }
  accepted=temp;
  wipe(&temp,sizeof temp);
  esp_err_t res=httpd_resp_sendstr(r,pageDone);
  done.store(true);
  return res;
}
}
bool openPortal(const Saved& saved,const Nearby& nearby) {
  known=&saved; hints=&nearby; done.store(false);
  for (int i=0;i<4;++i) snprintf(nonce+8*i,9,"%08lx",(unsigned long)esp_random());
  httpd_config_t cfg=HTTPD_DEFAULT_CONFIG();
  cfg.max_open_sockets=3;
  cfg.max_uri_handlers=2;
  cfg.stack_size=6144;
  cfg.lru_purge_enable=true;
  cfg.max_req_hdr_len=2048;
  cfg.recv_wait_timeout=3;
  cfg.send_wait_timeout=3;
  if (httpd_start(&server,&cfg)!=ESP_OK) {server=nullptr;return false;}
  httpd_uri_t root{}, join{};
  root.uri="/"; root.method=HTTP_GET; root.handler=home;
  join.uri="/join"; join.method=HTTP_POST; join.handler=post;
  if (httpd_register_uri_handler(server,&root)!=ESP_OK ||
      httpd_register_uri_handler(server,&join)!=ESP_OK) {
    httpd_stop(server);server=nullptr;return false;
  }
  return true;
}
bool submitted(){return done.load();}
bool closePortal(Credential& c) {
  if (server && httpd_stop(server)!=ESP_OK) { ESP.restart(); }
  server=nullptr;
  bool have=done.exchange(false);
  if (have) c=accepted;
  wipe(&accepted,sizeof accepted);
  wipe(nonce,sizeof nonce);
  known=nullptr; hints=nullptr;
  return have;
}
}

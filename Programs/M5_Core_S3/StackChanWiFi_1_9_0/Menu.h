#pragma once
#include "WifiData.h"
#include "Screen.h"

namespace menu {
using namespace screen;
constexpr uint16_t coral=0xFBEF, selected=0x124A;
enum class Page { Home, Choose, Forget, Confirm };
enum class Result { Ignore, Redraw, Back, Switch, Add, Erase };

struct Box {
  int x,y,w,h;
  bool hit(int px,int py) const {
    return px>=x && px<x+w && py>=y && py<y+h;
  }
  void fill(uint16_t color) const { M5.Display.fillRoundRect(x,y,w,h,7,color); }
  void button(const jp::Label& s,uint16_t ink=white,uint16_t base=pane) const {
    fill(base);
    label(x+w/2,y+h/2,s,ink);
  }
};
constexpr Box back{234,3,78,34}, cancel{8,171,148,57}, confirm{164,171,148,57};
inline Box homeRow(int i) { return {8,42+49*i,304,44}; }
inline Box listRow(int i) { return {8,42+39*i,304,35}; }

struct Model {
  Page page=Page::Home;
  int index=-1;
  Result tap(int x,int y,int count) {
    if (page==Page::Home) {
      if (homeRow(0).hit(x,y)) page=Page::Choose;
      else if (homeRow(1).hit(x,y)) return Result::Add;
      else if (homeRow(2).hit(x,y)) page=Page::Forget;
      else if (homeRow(3).hit(x,y)) return Result::Back;
      else return Result::Ignore;
      return Result::Redraw;
    }
    if (page==Page::Confirm) {
      if (confirm.hit(x,y) && index>=0 && index<count) return Result::Erase;
      if (!cancel.hit(x,y)) return Result::Ignore;
      page=Page::Forget;
      index=-1;
      return Result::Redraw;
    }
    if (back.hit(x,y)) { page=Page::Home; return Result::Redraw; }
    for (int i=0;i<count;++i) {
      if (!listRow(i).hit(x,y)) continue;
      index=i;
      if (page==Page::Choose) return Result::Switch;
      page=Page::Confirm;
      return Result::Redraw;
    }
    return Result::Ignore;
  }
};

inline void draw(const Model& model,const sc::Saved& saved,int current) {
  bus::Guard lock;
  auto& d=M5.Display;
  d.startWrite();
  d.fillScreen(bg);
  char buf[33];
  if (model.page==Page::Home) {
    d.fillCircle(17,20,4,mint);
    label(96,20,jp::title,mint);
    snprintf(buf,sizeof buf,"%u / %u",unsigned(saved.count),sc::LIMIT);
    text(246,12,buf,dim);
    homeRow(0).button(jp::change,bg,mint);
    homeRow(1).button(jp::add);
    homeRow(2).button(jp::remove,coral);
    homeRow(3).button(jp::back,dim);
    // 最初の3項目に進む印を表示
    for (int i=0;i<3;++i) {
      int cy=homeRow(i).y+22;
      d.drawLine(286,cy-5,291,cy,i?dim:bg);
      d.drawLine(291,cy,286,cy+5,i?dim:bg);
    }
  } else if (model.page==Page::Confirm) {
    label(160,29,jp::ask,coral);
    d.fillRoundRect(8,61,304,57,7,pane);
    safeLabel(buf,saved.entry[model.index].ssid,sizeof buf);
    const int size=strlen(buf)<=23?2:1;
    center(90-4*size,buf,white,size);
    snprintf(buf,sizeof buf,"#%d",model.index+1);
    text(15,66,buf,dim,1);
    if (current==model.index) label(160,143,jp::keep,mint);
    cancel.button(jp::cancel);
    confirm.button(jp::confirm,bg,coral);
  } else {
    bool choosing=model.page==Page::Choose;
    const auto& caption=choosing?jp::choose:jp::forget;
    label(13+caption.w/2,20,caption,choosing?mint:coral);
    back.button(jp::back);
    if (!saved.count) label(160,123,jp::empty,dim);
    for (int i=0;i<saved.count;++i) {
      auto row=listRow(i);
      row.fill(i==current?selected:pane);
      int cy=row.y+17;
      snprintf(buf,sizeof buf,"%d",i+1);
      text(17,cy-7,buf,dim);
      safeLabel(buf,saved.entry[i].ssid,sizeof buf);
      const int size=strlen(buf)<=17?2:1;
      text(39,cy-4*size,buf,white,size);
      if (current==i) label(280,cy,jp::active,mint);
    }
  }
  d.endWrite();
}
inline void notice(const jp::Label& msg,uint16_t color,bool keep=false) {
  {
  bus::Guard lock;
  M5.Display.fillScreen(bg);
  label(160,keep?97:120,msg,color);
  if (keep) label(160,143,jp::stay,mint);
  }
  delay(1350);
}
} // namespace menu

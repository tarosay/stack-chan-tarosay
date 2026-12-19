#pragma once
namespace player {
void begin();
void poll(bool visible);
void show();
bool tap(int x,int y); // true returns to IP
 
bool busy();
bool takeRemote();
}

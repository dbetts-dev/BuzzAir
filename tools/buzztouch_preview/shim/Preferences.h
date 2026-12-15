#pragma once
#include <cstdint>
struct Preferences { bool begin(const char*,bool){return true;}
 uint8_t getUChar(const char*,uint8_t d){return d;} bool getBool(const char*,bool d){return d;} int8_t getChar(const char*,int8_t d){return d;} uint16_t getUShort(const char*,uint16_t d){return d;}
 bool isKey(const char*){return false;} float getFloat(const char*,float d){return d;} void putFloat(const char*,float){}
 void putUChar(const char*,uint8_t){} void putUShort(const char*,uint16_t){} void putBool(const char*,bool){} void putChar(const char*,int8_t){} };

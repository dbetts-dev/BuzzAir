#pragma once
#include <cstdint>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <algorithm>
#include <utility>
using std::max; using std::min;
extern uint32_t fake_ms;
inline uint32_t millis(){return fake_ms;}
inline uint32_t micros(){return fake_ms*1000u;}
inline void delay(uint32_t){}
inline void pinMode(int,int){}
inline void digitalWrite(int,int){}
inline uint32_t analogReadMilliVolts(int){return 1960;}
inline void analogWrite(int,int){}
#define OUTPUT 1
#define HIGH 1
template<class T> T constrain(T v,T a,T b){return v<a?a:(v>b?b:v);}
struct String : std::string { String(){} String(const char*s):std::string(s){} String(int v):std::string(std::to_string(v)){} String(const std::string&s):std::string(s){} };
struct SerialShim { template<class... A> void printf(const char*f, A... a){ ::printf(f, a...); } void println(const char*s){ ::puts(s); } };
inline SerialShim Serial;

// Scripted party game for tools/buzztouch_preview/build.sh: drives the
// real game and screen code and saves each screen.
#define BUZZTOUCH_FW "preview"
#include "ui.cpp"
#include "podium.h"
#include <vector>
uint32_t fake_ms = 100000;
std::vector<std::string> sent;
void hive_send(const char*l){ sent.push_back(l); }
bool hive_heard(uint32_t){ return true; }
bool hive_updating(){ return false; }
static void dump(const char*name){
  int w=tft.width(),h=tft.height(); FILE*f=fopen(name,"wb"); fprintf(f,"P6 %d %d 255\n",w,h);
  for(int y=0;y<h;y++)for(int x=0;x<w;x++){ auto c=tft.readPixelValue(x,y); uint8_t r=(c)&0xff,g=(c>>8)&0xff,b=(c>>16)&0xff; fputc(r,f);fputc(g,f);fputc(b,f);} fclose(f);
}
static void run(int ms){ for(int i=0;i<ms/20;i++){ fake_ms+=20; game_loop(); ui_loop(); } }
static void hive(const char*j){ JsonDocument d; deserializeJson(d,j); game_on_hive(d); }
int main(){
  ui_begin(); game_begin();
  hive("{\"buzzair\":\"status\",\"fw\":\"1.0.0\",\"channel\":11,\"controllers\":["
   "{\"id\":\"1\",\"health\":\"alive\",\"rssi\":-48,\"battery_mv\":4080},{\"id\":\"2\",\"health\":\"alive\",\"rssi\":-55},"
   "{\"id\":\"3\",\"health\":\"alive\",\"rssi\":-61},{\"id\":\"4\",\"health\":\"alive\",\"rssi\":-40},{\"id\":\"5\",\"health\":\"stale\",\"rssi\":-80},"
   "{\"id\":\"6\",\"health\":\"alive\",\"rssi\":-50},{\"id\":\"7\",\"health\":\"alive\",\"rssi\":-52},{\"id\":\"8\",\"health\":\"offline\",\"rssi\":-90},"
   "{\"id\":\"9\",\"health\":\"alive\",\"rssi\":-44},{\"id\":\"10\",\"health\":\"alive\",\"rssi\":-47}]}");
  run(200); dump("0_home.ppm"); { Btn b{0,0,0,0,A_PARTY,0}; act(b); }
  for (const char* id: {"1","2","4","6","9"}) { char b[40]; snprintf(b,40,"{\"controllerId\":\"%s\"}",id); hive(b); }
  run(800); dump("1_lobby.ppm");
  game_start(); game.p[4].score=3; game.p[9].score=2; game.p[1].score=1; game.p[2].score=-1; run(800); dump("2_ready.ppm");
  game_arm(); run(1300); dump("3_armed.ppm");
  hive("{\"controllerId\":\"4\"}"); hive("{\"controllerId\":\"9\"}"); hive("{\"controllerId\":\"1\"}");
  hive("{\"buzzair\":\"window\",\"presses\":[{\"id\":\"4\",\"delta_us\":0},{\"id\":\"9\",\"delta_us\":3800}]}");
  run(100); fake_ms+=400; hive("{\"controllerId\":\"6\"}"); run(4000); dump("4_locked.ppm");
  game_wrong(); run(100); dump("5_wrong.ppm");
  run(1700); dump("6_steal.ppm");
  hive("{\"controllerId\":\"9\"}"); run(100); game_correct(); run(100); dump("7_correct.ppm");
  run(1700); game_end(); run(100); dump("8_over.ppm");
  game_resume(); run(100); modal_id=0; { Btn b{0,0,0,0,A_ROW,0}; act(b);} dump("9_modal.ppm");
  ui_open_setup(); tap_x=120; tap_y=240; { Btn b{0,0,0,0,A_T_PAD,0}; act(b);} dump("10_setup.ppm");
  setup_open=false; game_new(); run(100);
  { Btn b{0,0,0,0,A_REMOTE,0}; act(b);} run(300); dump("11_remote_controllers.ppm");
  { Btn b{0,0,0,0,A_R_SHOW,0}; act(b);}
  { JsonDocument d; deserializeJson(d,"{\"buzzair\":\"show_started\",\"effect\":\"rainbow\",\"show_id\":3,\"controllers\":9,\"secs\":60}"); ui_on_hive(d); }
  { Btn b{0,0,0,0,A_R_TAB,1}; act(b);} run(300); dump("12_remote_shows.ppm");
  { JsonDocument d; deserializeJson(d,"{\"buzzair\":\"health\",\"id\":\"8\",\"state\":\"offline\"}"); ui_on_hive(d); }
  { Btn b{0,0,0,0,A_R_TAB,2}; act(b);} run(300); dump("13_remote_hive.ppm");
  home=true; remote=false; first=true; run(100);
  { Btn b{0,0,0,0,A_PODIUM,0}; act(b);}
  auto pod=[](const char*j){ JsonDocument d; deserializeJson(d,j); podium_on_hive(d); };
  strcpy(game.hive_fw,"1.3.0"); run(300); dump("14_podium_waiting.ppm");
  pod("{\"type\":\"WINDOW_STATE\",\"payload\":{\"windowState\":\"ARMED\",\"isSteal\":false,\"failedControllers\":[]}}"); run(300); dump("15_podium_armed.ppm");
  pod("{\"controllerId\":\"6\"}"); pod("{\"controllerId\":\"2\"}");
  pod("{\"buzzair\":\"window\",\"presses\":[{\"id\":\"6\",\"delta_us\":0},{\"id\":\"2\",\"delta_us\":2400}]}");
  pod("{\"type\":\"BUZZ_ACCEPTED\",\"payload\":{\"controllerId\":\"6\"},\"teamColor\":[255,95,95]}");
  pod("{\"type\":\"CLOCK_START\",\"payload\":{\"durationMs\":10000}}"); pod("{\"controllerId\":\"9\"}"); run(3000); dump("16_podium_locked.ppm");
  pod("{\"type\":\"WINDOW_STATE\",\"payload\":{\"windowState\":\"ARMED\",\"isSteal\":true,\"failedControllers\":[\"6\"]}}"); run(300); dump("17_podium_steal.ppm");
  for(auto&s:sent) printf("%s\n",s.c_str());
}

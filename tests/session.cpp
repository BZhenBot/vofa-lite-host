#include "core.hpp"
#include <iostream>
#include <fstream>
#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#include <termios.h>
#include <unistd.h>
#include <cstdlib>
#endif
using namespace vofa;
static void check(bool v){if(!v)throw std::runtime_error("Session check failed");}
static Json obj(const std::string& text="{}"){return Json::parse(text);}
static Json call(Host& h,const std::string& path,const Json& j=Json(),bool post=false){return h.api(post?"POST":"GET","/api/"+path,j.type==Json::Null?Json::object():j,{});}
static void wait(Host& h,int count){for(int i=0;i<200;++i){if(call(h,"state").at("stats").at("total_frames").n>=count)return;std::this_thread::sleep_for(std::chrono::milliseconds(10));}throw std::runtime_error("Session timeout");}
int main(){auto dir=std::filesystem::current_path()/("session-test-"+std::to_string(Clock::now().time_since_epoch().count()));try{std::filesystem::create_directories(dir);{Host h(dir/"config.json");Json c=Json::object();c["save_dir"]=(dir/"recordings").string();c["filename_prefix"]="test-";call(h,"config",c,true);
 for(auto proto:{"justfloat","firewater"}){Json r=Json::object();r["custom_name"]=proto;auto file=call(h,"record/start",r,true).at("file_path").str();Json connection=Json::object();connection["port"]="DEMO";connection["protocol"]=proto;connection["baudrate"]=921600;call(h,"connect",connection,true);wait(h,12);auto state=call(h,"state");check(state.at("connected").b&&state.at("stats").at("channel_count").n==11&&state.at("stats").at("bad_frames").n==0);auto stopped=call(h,"record/stop",obj(),true);check(stopped.at("frames_written").n>=12&&stopped.at("bytes_written").n==std::filesystem::file_size(file));std::ifstream stream(file);std::string header,row;std::getline(stream,header);std::getline(stream,row);check(header=="frame,elapsed_s,time_local,ch0,ch1,ch2,ch3,ch4,ch5,ch6,ch7,ch8,ch9,ch10");check(row.rfind("1,",0)==0);auto second=call(h,"record/start",r,true);check(second.at("filename").str()==std::string(proto)+"_001.csv");call(h,"disconnect",obj(),true);check(!call(h,"state").at("recording").b);}
#ifndef _WIN32
 int master=posix_openpt(O_RDWR|O_NOCTTY);
 if(master>=0){
  check(grantpt(master)==0&&unlockpt(master)==0);
  std::string device=ptsname(master);
  int slave=::open(device.c_str(),O_RDWR|O_NOCTTY);
  check(slave>=0);
  termios stale{};
  check(tcgetattr(slave,&stale)==0);
  constexpr tcflag_t input_flags=IXOFF|INPCK;
  constexpr tcflag_t control_flags=PARODD|CSTOPB;
  stale.c_iflag=input_flags;
  stale.c_lflag=0;
  stale.c_cflag|=control_flags;
  check(tcsetattr(slave,TCSANOW,&stale)==0);
  check(tcgetattr(slave,&stale)==0);
  check((stale.c_iflag&input_flags)==input_flags);
  check((stale.c_cflag&control_flags)==control_flags);

  const std::string garbage="samples:99\n";
  check(::write(master,garbage.data(),garbage.size())==static_cast<ssize_t>(garbage.size()));
  pollfd pending{slave,POLLIN,0};
  check(poll(&pending,1,1000)==1&&(pending.revents&POLLIN));

  Serial serial;
  serial.open(device,123456);
  termios configured{};
  check(tcgetattr(slave,&configured)==0);
  check(configured.c_iflag==0&&configured.c_oflag==0&&configured.c_lflag==0);
  check(!(configured.c_cflag&(control_flags|PARENB)));
  char data[32];
  check(serial.read(data,sizeof data)==0);
  pollfd output{master,POLLIN,0};
  check(poll(&output,1,0)==0);
  serial.close();
  ::close(slave);

  Json connection=obj();
  connection["port"]=device;
  connection["baudrate"]=123456;
  connection["protocol"]="firewater";
  call(h,"connect",connection,true);
  std::string input="bad\nsamples:1,nan,-inf\r\n";
  check(::write(master,input.data(),input.size())==static_cast<ssize_t>(input.size()));
  wait(h,1);
  auto state=call(h,"state");
  check(state.at("stats").at("bad_frames").n==1);
  check(state.at("latest").at("values").dump()=="[1,null,null]");
  call(h,"disconnect",obj(),true);
  ::close(master);
 }
#endif
 }{Host h(dir/"config.json");check(call(h,"config").at("config").at("filename_prefix").str()=="test-");}
 std::filesystem::remove_all(dir);std::cout<<"session tests passed\n";return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';std::filesystem::remove_all(dir);return 1;}}

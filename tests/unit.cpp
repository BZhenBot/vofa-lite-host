#include "core.hpp"
#include <iostream>
#include <fstream>
#include <cstring>
#include <limits>
using namespace vofa;
static void check(bool value){if(!value)throw std::runtime_error("Check failed");}
static void rejects(const std::function<void()>& fn){bool failed=false;try{fn();}catch(const std::exception&){failed=true;}check(failed);}
int main(){try{
 for(auto s:{"{}","[1,true,null,\"x\"]","{\"unicode\":\"\\uD83D\\uDE00\"}"})check(Json::parse(Json::parse(s).dump()).dump()==Json::parse(s).dump());
 for(auto s:{"","01","{\"a\":1,}","[1,]","1e","\"\\uD800\"","NaN","true false"})rejects([&]{Json::parse(s);});
 check(Json(std::numeric_limits<double>::infinity()).dump()=="null");
 std::string wire;for(float f:{1.25f,-2.0f,std::numeric_limits<float>::quiet_NaN()}){uint32_t n;std::memcpy(&n,&f,4);for(int b=0;b<4;++b)wire+=char(n>>(8*b));}wire.append("\0\0\x80\x7f",4);
 for(size_t split=0;split<=wire.size();++split){Parser p("justfloat");int count=0;auto cb=[&](const std::vector<float>& v){check(v.size()==3&&v[0]==1.25f&&v[1]==-2&&std::isnan(v[2]));++count;};p.feed(wire.data(),split,cb);p.feed(wire.data()+split,wire.size()-split,cb);check(count==1&&p.bad==0);}
 Parser p("justfloat");int count=0;auto cb=[&](const std::vector<float>&){++count;};
 std::string invalid(100000,'x');
 const char tail[]="\0\0\x80\x7f";
 constexpr size_t max_justfloat_frame_bytes = 256 * 4 + 4;
 p.feed(invalid.data(),max_justfloat_frame_bytes,cb);check(p.bad==0&&count==0);
 p.feed(invalid.data()+max_justfloat_frame_bytes,1,cb);check(p.bad==1&&count==0);
 p.feed(invalid.data()+max_justfloat_frame_bytes+1,invalid.size()-max_justfloat_frame_bytes-1,cb);check(p.bad==1&&count==0);
 p.feed(tail,4,cb);check(p.bad==1&&count==0);
 p.feed(wire.data(),wire.size(),cb);check(p.bad==1&&count==1);
 p.feed(invalid.data(),max_justfloat_frame_bytes+1,cb);check(p.bad==2&&count==1);
 Parser maximum("justfloat");
 int wide_frames = 0;
 for (size_t channels : {70, 256}) {
  std::string frame(channels * 4, '\0');
  frame.append(tail, 4);
  maximum.feed(frame.data(), frame.size() - 1, [&](const std::vector<float>&) { check(false); });
  maximum.feed(frame.data() + frame.size() - 1, 1, [&](const std::vector<float>& values) {
   check(values.size() == channels && values.back() == 0);
   ++wide_frames;
  });
 }
 check(wide_frames == 2 && maximum.bad == 0);
 std::string oversized(257 * 4, '\0');
 oversized.append(tail, 4);
 maximum.feed(oversized.data(), oversized.size(), [&](const std::vector<float>&) { check(false); });
 check(maximum.bad == 1);
 Parser fw("firewater");count=0;std::string lines="samples:1, -2, nan\r\n3,4\ninvalid\n1,\n";for(char c:lines)fw.feed(&c,1,[&](const std::vector<float>& v){check(v.size()>=2);++count;});check(count==2&&fw.bad==2);std::string longline(20000,'1');longline+="\n1\n";fw.feed(longline.data(),longline.size(),[&](const std::vector<float>&){++count;});check(count==3&&fw.bad==3);
 Parser wide_fw("firewater");
 wide_frames = 0;
 for (size_t channels : {70, 256, 257, 256}) {
  std::string frame = "samples:1";
  for (size_t i = 1; i < channels; ++i) frame += ",1";
  frame += '\n';
  wide_fw.feed(frame.data(), frame.size(), [&](const std::vector<float>& values) {
   check(channels <= 256 && values.size() == channels && values.back() == 1);
   ++wide_frames;
  });
 }
 check(wide_frames == 3 && wide_fw.bad == 1);
 auto dir=std::filesystem::current_path()/("unit-data-"+std::to_string(Clock::now().time_since_epoch().count()));std::filesystem::create_directories(dir);
 Recorder a,b;a.begin(dir.string(),"","example",{"a,b","quoted\""});b.begin(dir.string(),"","example",{});check(a.path!=b.path);a.row(1,.5,"12:00:00.000",{1,std::numeric_limits<float>::infinity()});a.row(2,1,"12:00:00.500",{2,3,4});a.stop();b.stop();check(a.frames==2&&a.bytes==std::filesystem::file_size(a.path));std::ifstream f(a.path);std::string csv((std::istreambuf_iterator<char>(f)),{});check(csv.find("\"a,b\",\"quoted\"\"\"")!=std::string::npos);check(csv.find("1,0.500000,12:00:00.000,1,\n")!=std::string::npos);rejects([&]{next_filename(dir.string(),"../","name");});
 {Host h(dir/"config.json");Json patch=Json::object();patch["filename_prefix"]="test-";h.api("POST","/api/config",patch,{});}{Host h(dir/"config.json");check(h.api("GET","/api/config",Json::object(),{}).at("config").at("filename_prefix").str()=="test-");}
 {
  Host h(dir / "config.json");
  Json request = Json::object();
  request["save_dir"] = dir.string();
  request["custom_name"] = "wide";
  request["channel_names"] = Json::array();
  auto& names = request["channel_names"].a;
  for (size_t i = 0; i < 256; ++i) names.emplace_back("channel" + std::to_string(i));
  const auto file = h.api("POST", "/api/record/start", request, {}).at("file_path").str();
  check(std::filesystem::exists(file));
  h.api("POST", "/api/record/stop", Json::object(), {});
  names.emplace_back("extra");
  rejects([&] { h.api("POST", "/api/record/start", request, {}); });
 }
 std::filesystem::remove_all(dir);std::cout<<"unit tests passed\n";return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}

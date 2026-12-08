#include "core.hpp"
#include <fstream>
#include <cstring>
#include <ctime>
#include <cerrno>
#include <system_error>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>
#else
#include <unistd.h>
#include <fcntl.h>
#endif
namespace vofa {
constexpr size_t MAX_CHANNELS = 256;
constexpr size_t JUSTFLOAT_MAX_PAYLOAD = MAX_CHANNELS * 4;
void Parser::feed(const char* data,size_t size,const std::function<void(const std::vector<float>&)>& emit){
 for(size_t i=0;i<size;++i){char c=data[i];if(protocol=="justfloat"){
  buffer+=c;if(buffer.size()>=4&&buffer.compare(buffer.size()-4,4,std::string("\0\0\x80\x7f",4))==0){size_t n=buffer.size()-4;if(!overflow&&n>0&&n<=JUSTFLOAT_MAX_PAYLOAD&&n%4==0){std::vector<float> v;for(size_t k=0;k<n;k+=4){uint32_t bits=0;for(int b=0;b<4;++b)bits|=uint32_t(static_cast<unsigned char>(buffer[k+b]))<<(8*b);float f;std::memcpy(&f,&bits,4);v.push_back(f);}emit(v);}else if(!overflow)++bad;buffer.clear();overflow=false;}else if(buffer.size()>JUSTFLOAT_MAX_PAYLOAD+4){
   buffer.erase(0,buffer.size()-3);
   if(!overflow){overflow=true;++bad;}
  }
 }else{if(c=='\n'){if(overflow){++bad;}else{std::string line=buffer;auto colon=line.find(':');if(colon!=std::string::npos)line.erase(0,colon+1);std::vector<float> v;size_t p=0;bool valid=!line.empty();while(valid){auto end=line.find(',',p);std::string token=line.substr(p,end==std::string::npos?end:end-p);char* tail=nullptr;float value=std::strtof(token.c_str(),&tail);if(tail==token.c_str())valid=false;while(*tail==' '||*tail=='\t'||*tail=='\r')++tail;if(*tail||v.size()==MAX_CHANNELS)valid=false;if(!valid)break;v.push_back(value);if(end==std::string::npos)break;p=end+1;}if(valid&&!v.empty())emit(v);else ++bad;}buffer.clear();overflow=false;}else if(!overflow){if(buffer.size()==16384){buffer.clear();overflow=true;}else buffer+=c;}}}
}
static std::tm local_time(std::time_t t){std::tm tm{};
#ifdef _WIN32
 localtime_s(&tm,&t);
#else
 localtime_r(&t,&tm);
#endif
 return tm;}
std::string date_string(){auto tm=local_time(std::time(nullptr));char b[32];std::strftime(b,sizeof b,"%Y-%m-%d",&tm);return b;}
std::string time_string(){auto now=std::chrono::system_clock::now();auto tm=local_time(std::chrono::system_clock::to_time_t(now));char b[32];std::strftime(b,sizeof b,"%H:%M:%S",&tm);char ms[8];std::snprintf(ms,sizeof ms,".%03d",int(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count()%1000));return std::string(b)+ms;}
static void safe_name(const std::string& name){if(name.find_first_of("/\\:")!=std::string::npos||name.find('\0')!=std::string::npos||name=="."||name=="..")throw std::runtime_error("Filename must not contain a path");}
std::filesystem::path next_filename(const std::string& dir,const std::string& prefix,const std::string& custom,unsigned start){safe_name(prefix);safe_name(custom);std::string base=custom.empty()?prefix+date_string():custom;if(base.size()>=4&&base.substr(base.size()-4)==".csv")base.resize(base.size()-4);auto folder=std::filesystem::absolute(dir);for(unsigned n=start;;++n){std::ostringstream suffix;if(n)suffix<<'_'<<std::setw(3)<<std::setfill('0')<<n;auto p=folder/(base+suffix.str()+".csv");if(!std::filesystem::exists(p))return p;}}
static void ensure_dir(const std::string& dir){if(dir.empty())throw std::runtime_error("Empty save directory");std::filesystem::create_directories(dir);if(!std::filesystem::is_directory(dir))throw std::runtime_error("Not a directory");}
Recorder::~Recorder(){if(file)std::fclose(file);}
void Recorder::begin(const std::string& dir,const std::string& prefix,const std::string& custom,const std::vector<std::string>& columns){if(file)throw std::runtime_error("Already recording");ensure_dir(dir);unsigned n=0;for(;;){auto p=next_filename(dir,prefix,custom,n++);
#ifdef _WIN32
 int fd=_open(p.string().c_str(),_O_WRONLY|_O_CREAT|_O_EXCL|_O_BINARY|_O_NOINHERIT,_S_IREAD|_S_IWRITE);
#else
 int fd=::open(p.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0666);
#endif
 if(fd<0){if(errno==EEXIST)continue;throw std::runtime_error("Cannot create recording: "+std::string(std::strerror(errno)));}
#ifdef _WIN32
 file=_fdopen(fd,"wb");if(!file)_close(fd);
#else
 file=fdopen(fd,"wb");if(!file)::close(fd);
#endif
 if(!file)throw std::runtime_error("Cannot open recording stream");
 path=p.string();break;}
 setvbuf(file,buffer.data(),_IOFBF,buffer.size());names=columns;header=false;frames=bytes=0;start=flushed=Clock::now();}
void Recorder::write(const std::string& s){if(std::fwrite(s.data(),1,s.size(),file)!=s.size())throw std::runtime_error("CSV write failed");bytes+=s.size();}
static std::string csv_quote(const std::string& s){if(s.find_first_of(",\"\r\n")==std::string::npos)return s;std::string r="\"";for(char c:s){r+=c;if(c=='"')r+='"';}return r+'"';}
void Recorder::row(uint64_t frame,double elapsed,const std::string& time,const std::vector<float>& values){if(!file)return;if(!header){std::string h="frame,elapsed_s,time_local";for(size_t i=0;i<values.size();++i)h+=","+csv_quote(i<names.size()?names[i]:"ch"+std::to_string(i));write(h+"\n");header=true;}std::ostringstream r;r.imbue(std::locale::classic());r<<frame<<','<<std::fixed<<std::setprecision(6)<<elapsed<<','<<time;for(float v:values){r<<',';if(std::isfinite(v))r<<std::defaultfloat<<std::setprecision(7)<<v;}r<<'\n';write(r.str());++frames;flush();}
void Recorder::flush(){if(file&&Clock::now()-flushed>=std::chrono::seconds(1)){if(std::fflush(file))throw std::runtime_error("CSV flush failed");flushed=Clock::now();}}
void Recorder::stop(){if(file){FILE*f=file;file=nullptr;bool error=std::fflush(f)!=0;if(std::fclose(f)!=0)error=true;if(error)throw std::runtime_error("CSV close failed");}}
double Recorder::elapsed()const{return active()?std::chrono::duration<double>(Clock::now()-start).count():0;}
Json Host::validated(const Json& base,const Json& patch){if(patch.type!=Json::Object)throw std::runtime_error("Expected JSON object");Json c=base;for(auto& kv:patch.o){if(!base.has(kv.first))continue;if(kv.first=="baudrate")kv.second.integer();else kv.second.str();c[kv.first]=kv.second;}if(c.at("port").str().empty())throw std::runtime_error("Port is empty");auto p=c.at("protocol").str();if(p!="justfloat"&&p!="firewater")throw std::runtime_error("Invalid protocol");safe_name(c.at("filename_prefix").str());return c;}
void Host::persist(const Json& c){auto tmp=config_path;tmp+=".tmp";{std::ofstream f(tmp,std::ios::binary|std::ios::trunc);if(!f||!(f<<c.dump()<<'\n')||!f.flush())throw std::runtime_error("Cannot save config");}
#ifdef _WIN32
 if(!MoveFileExA(tmp.string().c_str(),config_path.string().c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))throw std::runtime_error("Cannot replace config");
#else
 std::filesystem::rename(tmp,config_path);
#endif
}
Host::Host(std::filesystem::path p):config_path(std::move(p)){config=Json::object();config["save_dir"]=std::filesystem::absolute("recordings").string();config["port"]="DEMO";config["baudrate"]=921600;config["protocol"]="justfloat";config["filename_prefix"]="";config["channel_preset"]="auto";if(std::filesystem::exists(config_path)){std::ifstream f(config_path);std::string s((std::istreambuf_iterator<char>(f)),{});config=validated(config,Json::parse(s));}port=config.at("port").str();protocol=config.at("protocol").str();baud=config.at("baudrate").integer();}
Host::~Host(){try{disconnect();}catch(...){} }
void Host::consume(const std::vector<float>& v){++total;double elapsed=std::chrono::duration<double>(Clock::now()-started).count();auto time=time_string();latest=Json::object();latest["frame"]=double(total);latest["elapsed_s"]=elapsed;latest["time_local"]=time;latest["values"]=Json::array();for(float f:v)latest["values"].a.emplace_back(double(f));try{recorder.row(total,elapsed,time,v);}catch(const std::exception&e){last_error=e.what();try{recorder.stop();}catch(const std::exception&){} }}
void Host::disconnect(){running=false;if(reader.joinable())reader.join();serial.close();std::lock_guard<std::mutex> lock(mutex);connected=false;recorder.stop();}
void Host::connect(const Json& request){Json c=validated(config,request);{std::lock_guard<std::mutex> lock(mutex);if(connected)throw std::runtime_error("Already connected");}if(reader.joinable())reader.join();auto p=c.at("port").str();auto proto=c.at("protocol").str();int speed=c.at("baudrate").integer();if(p!="DEMO")serial.open(p,speed);try{persist(c);}catch(...){serial.close();throw;}config=c;{std::lock_guard<std::mutex> lock(mutex);port=p;protocol=proto;baud=speed;total=bad=received=0;latest=Json::object();last_error.clear();started=Clock::now();ended=started;connected=true;}running=true;
 try{reader=std::thread([this,p,proto]{Parser parser(proto);auto next=Clock::now();uint64_t tick=0;try{while(running){char buffer[4096];std::string generated;int count=0;if(p=="DEMO"){std::vector<float> values={.01f,float(std::sin(tick*.01)),0,1.25f,-.32f,.11f,float(tick*.01),.22f,.22f,48.5f,49.1f};++tick;if(proto=="justfloat"){for(float f:values){uint32_t bits;std::memcpy(&bits,&f,4);for(int b=0;b<4;++b)generated+=char((bits>>(8*b))&255);}generated.append("\0\0\x80\x7f",4);}else{std::ostringstream out;out.imbue(std::locale::classic());out<<"samples:";for(size_t i=0;i<values.size();++i){if(i)out<<',';out<<values[i];}out<<'\n';generated=out.str();}count=int(generated.size());}else count=serial.read(buffer,sizeof buffer);{std::lock_guard<std::mutex> lock(mutex);received+=count;parser.feed(p=="DEMO"?generated.data():buffer,size_t(count),[this](const std::vector<float>& v){consume(v);});bad=parser.bad;recorder.flush();}if(p=="DEMO"){next+=std::chrono::milliseconds(10);std::this_thread::sleep_until(next);}}}catch(const std::exception&e){std::lock_guard<std::mutex> lock(mutex);last_error=e.what();try{recorder.stop();}catch(const std::exception&){} }std::lock_guard<std::mutex> lock(mutex);ended=Clock::now();connected=false;running=false;});}catch(...){running=false;connected=false;serial.close();throw;}}
static std::string optional(const Json& j,const std::string& key,const std::string& def){return j.has(key)?j.at(key).str():def;}
Json Host::api(const std::string& method,const std::string& path,const Json& j,const std::map<std::string,std::string>& query){Json r=Json::object();r["ok"]=true;
 if(path=="/api/connect"&&method=="POST"){connect(j);return r;}if(path=="/api/disconnect"&&method=="POST"){disconnect();return r;}
 if(path=="/api/dialog/select-folder"&&method=="POST"){auto p=select_folder();if(p.empty()){r["ok"]=false;r["cancelled"]=true;r["error"]="已取消选择或当前环境不支持系统文件夹弹窗，请直接输入路径。";}else r["path"]=p;return r;}
 std::lock_guard<std::mutex> lock(mutex);
 if(path=="/api/config"&&(method=="GET"||method=="POST")){if(method=="POST"){Json c=validated(config,j);if(j.has("save_dir")&&!j.at("save_dir").str().empty()){ensure_dir(c.at("save_dir").str());Recorder probe;probe.begin(c.at("save_dir").str(),".vofa-write-test-","",{});probe.stop();std::filesystem::remove(probe.path);c["save_dir"]=std::filesystem::absolute(c.at("save_dir").str()).string();}persist(c);config=c;}r["config"]=config;return r;}
 if(path=="/api/ports"&&method=="GET"){r["ports"]=ports();return r;}
 if(path=="/api/preview-filename"&&method=="GET"){auto q=[&](const std::string& k,const std::string& def){auto i=query.find(k);return i==query.end()?def:i->second;};auto dir=q("save_dir",config.at("save_dir").str());auto p=next_filename(dir,q("prefix",config.at("filename_prefix").str()),q("custom_name",""));r["save_dir"]=p.parent_path().string();r["filename"]=p.filename().string();r["full_path"]=p.string();return r;}
 if(path=="/api/record/start"&&method=="POST"){std::vector<std::string> names;if(j.has("channel_names")){auto& a=j.at("channel_names");if(a.type!=Json::Array||a.a.size()>MAX_CHANNELS)throw std::runtime_error("Invalid channel_names");for(auto&n:a.a)names.push_back(n.str());}recorder.begin(optional(j,"save_dir",config.at("save_dir").str()),optional(j,"prefix",config.at("filename_prefix").str()),optional(j,"custom_name",""),names);r["filename"]=std::filesystem::path(recorder.path).filename().string();r["file_path"]=recorder.path;return r;}
 if(path=="/api/record/stop"&&method=="POST"){recorder.stop();r["file_path"]=recorder.path;r["frames_written"]=double(recorder.frames);r["bytes_written"]=double(recorder.bytes);return r;}
 if(path=="/api/state"&&method=="GET"){double elapsed=std::chrono::duration<double>((connected?Clock::now():ended)-started).count();r["connected"]=connected;r["port"]=port;r["baudrate"]=baud;r["protocol"]=protocol;r["recording"]=recorder.active();r["record_file"]=recorder.path;r["record_frames"]=double(recorder.frames);r["record_bytes"]=double(recorder.bytes);r["record_elapsed_s"]=recorder.elapsed();Json s=Json::object();s["fps"]=elapsed>0?total/elapsed:0;s["bytes_per_sec"]=elapsed>0?received/elapsed:0;s["total_frames"]=double(total);s["bad_frames"]=double(bad);s["channel_count"]=latest.has("values")?int(latest.at("values").a.size()):0;s["elapsed_s"]=elapsed;r["stats"]=s;r["latest"]=latest;r["last_error"]=last_error;return r;}
 throw std::runtime_error("Unknown endpoint or method");}
}

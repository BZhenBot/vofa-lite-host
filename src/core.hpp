#pragma once
#include "json.hpp"
#include <functional>
#include <filesystem>
#include <mutex>
#include <thread>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <array>
namespace vofa {
using Clock=std::chrono::steady_clock;
class Parser {
 std::string protocol,buffer; bool overflow=false;
public:
 uint64_t bad=0;
 explicit Parser(std::string p):protocol(std::move(p)){}
 void feed(const char*,size_t,const std::function<void(const std::vector<float>&)>&);
};
class Serial {
#ifdef _WIN32
 void* handle=reinterpret_cast<void*>(-1);
#else
 int fd=-1;
#endif
public:
 ~Serial();void open(const std::string&,int);int read(char*,size_t);void close();
};
Json ports();std::string select_folder();void launch_browser(const std::string&);std::filesystem::path executable_dir();
std::string date_string();std::string time_string();
std::filesystem::path next_filename(const std::string&,const std::string&,const std::string&,unsigned start=0);
class Recorder {
 FILE* file=nullptr;std::array<char,65536> buffer{};std::vector<std::string> names;bool header=false;Clock::time_point start{},flushed{};
 void write(const std::string&);
public:
 std::string path;uint64_t frames=0,bytes=0;~Recorder();bool active()const{return file!=nullptr;}double elapsed()const;
 void begin(const std::string&,const std::string&,const std::string&,const std::vector<std::string>&);void row(uint64_t,double,const std::string&,const std::vector<float>&);void flush();void stop();
};
class Host {
 std::mutex mutex;Json config;std::filesystem::path config_path;Serial serial;Recorder recorder;std::thread reader;std::atomic<bool> running{false};
 bool connected=false;std::string port,protocol="justfloat",last_error;int baud=921600;uint64_t total=0,bad=0,received=0;Clock::time_point started=Clock::now(),ended=started;Json latest=Json::object();
 Json validated(const Json&,const Json&);void persist(const Json&);void connect(const Json&);void disconnect();void consume(const std::vector<float>&);
public:
 explicit Host(std::filesystem::path);~Host();Json api(const std::string&,const std::string&,const Json&,const std::map<std::string,std::string>&);
};
void serve(Host&,const std::string&,int,const std::filesystem::path&,bool);
}

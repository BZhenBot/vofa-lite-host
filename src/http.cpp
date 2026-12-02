#include "core.hpp"
#include "embedded_web.hpp"
#include <fstream>
#include <iostream>
#include <algorithm>
#include <cctype>
#include <csignal>
#ifdef _WIN32
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#endif
namespace vofa {
#ifdef _WIN32
using Socket=SOCKET;static constexpr Socket invalid=INVALID_SOCKET;
static void close_socket(Socket s){closesocket(s);}
#else
using Socket=int;static constexpr Socket invalid=-1;
static void close_socket(Socket s){::close(s);}
#endif
struct SocketGuard {Socket s;~SocketGuard(){if(s!=invalid)close_socket(s);}};
static volatile std::sig_atomic_t stopped=0;
static void stop_signal(int){stopped=1;}
static void send_all(Socket s,const std::string& data){size_t pos=0;while(pos<data.size()){int n=send(s,data.data()+pos,int(std::min<size_t>(data.size()-pos,65536)),0);if(n<=0)return;pos+=size_t(n);}}
static std::string decode(const std::string& text){std::string out;auto hex=[](char c)->int{if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;throw std::runtime_error("Invalid URL escape");};for(size_t i=0;i<text.size();++i){if(text[i]=='%'){if(i+2>=text.size())throw std::runtime_error("Invalid URL escape");int n=hex(text[i+1])*16+hex(text[i+2]);if(n==0)throw std::runtime_error("NUL in URL");out+=char(n);i+=2;}else out+=text[i]=='+'?' ':text[i];}return out;}
static void response(Socket s,int status,const std::string& body,const std::string& type,bool api){std::string reason=status==200?"OK":status==404?"Not Found":"Bad Request";send_all(s,"HTTP/1.1 "+std::to_string(status)+" "+reason+"\r\nContent-Type: "+type+"\r\n"+(api?"Cache-Control: no-store\r\n":"")+"Content-Length: "+std::to_string(body.size())+"\r\nConnection: close\r\nX-Content-Type-Options: nosniff\r\n\r\n"+body);}
static void client(Socket socket,Host& host,const std::optional<std::filesystem::path>& web){bool api=true;try{std::string request;char buf[4096];size_t end;while((end=request.find("\r\n\r\n"))==std::string::npos){if(request.size()>16384)throw std::runtime_error("Headers too large");int n=recv(socket,buf,sizeof buf,0);if(n<=0)throw std::runtime_error("Incomplete request");request.append(buf,size_t(n));}std::istringstream lines(request.substr(0,end));std::string method,target,version;lines>>method>>target>>version;if(version!="HTTP/1.1"&&version!="HTTP/1.0")throw std::runtime_error("Invalid HTTP version");std::string line;std::getline(lines,line);size_t length=0;bool seen=false;while(std::getline(lines,line)){if(!line.empty()&&line.back()=='\r')line.pop_back();auto colon=line.find(':');if(colon==std::string::npos)throw std::runtime_error("Invalid header");std::string name=line.substr(0,colon);std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return char(std::tolower(c));});auto value=line.substr(colon+1);if(name=="transfer-encoding")throw std::runtime_error("Transfer encoding unsupported");if(name=="content-length"){if(seen)throw std::runtime_error("Duplicate content length");seen=true;size_t first=value.find_first_not_of(" \t");if(first==std::string::npos)throw std::runtime_error("Invalid content length");value.erase(0,first);if(value.find_first_not_of("0123456789")!=std::string::npos||value.size()>7)throw std::runtime_error("Invalid content length");length=std::stoul(value);if(length>65536)throw std::runtime_error("Body too large");}}
 size_t body_start=end+4;while(request.size()-body_start<length){int n=recv(socket,buf,int(std::min(sizeof buf,length-(request.size()-body_start))),0);if(n<=0)throw std::runtime_error("Incomplete body");request.append(buf,size_t(n));}auto question=target.find('?');auto path=decode(target.substr(0,question));api=path.rfind("/api/",0)==0;std::map<std::string,std::string> query;if(question!=std::string::npos){size_t p=question+1;while(p<target.size()){auto e=target.find('&',p);auto pair=target.substr(p,e==std::string::npos?e:e-p);auto eq=pair.find('=');query[decode(pair.substr(0,eq))]=eq==std::string::npos?"":decode(pair.substr(eq+1));if(e==std::string::npos)break;p=e+1;}}
 if(api){Json body=length?Json::parse(request.substr(body_start,length)):Json::object();if(body.type!=Json::Object)throw std::runtime_error("Expected JSON object");auto r=host.api(method,path,body,query);response(socket,200,r.dump(),"application/json; charset=utf-8",true);}else{
  using namespace embedded_web;
  struct Asset {
   const char* route;
   const char* type;
   const unsigned char* data;
   size_t size;
  };
  static constexpr Asset assets[] = {
   {"/index.html", "text/html; charset=utf-8", index_html, sizeof index_html - 1},
   {"/app.css", "text/css; charset=utf-8", app_css, sizeof app_css - 1},
   {"/app.js", "application/javascript; charset=utf-8", app_js, sizeof app_js - 1},
  };
  const std::string route = path == "/" ? "/index.html" : path;
  if(method == "GET"){
   for(const auto& asset : assets){
    if(route != asset.route)continue;
    std::string body;
    if(web){
     std::ifstream file(*web / (asset.route + 1), std::ios::binary);
     if(!file)break;
     body.assign(std::istreambuf_iterator<char>(file), {});
    }else{
     body.assign(reinterpret_cast<const char*>(asset.data), asset.size);
    }
    response(socket, 200, body, asset.type, false);
    return;
   }
  }
  response(socket, 404, "Not found", "text/plain; charset=utf-8", false);
 }
 }catch(const std::exception&e){Json r=Json::object();r["ok"]=false;r["error"]=e.what();response(socket,400,r.dump(),"application/json; charset=utf-8",api);}}
void serve(Host& host,const std::string& address,int port,const std::optional<std::filesystem::path>& web,bool browser){
#ifdef _WIN32
 WSADATA data;if(WSAStartup(MAKEWORD(2,2),&data))throw std::runtime_error("WSAStartup failed");struct Cleanup{~Cleanup(){WSACleanup();}} cleanup;
#else
 std::signal(SIGPIPE,SIG_IGN);
#endif
 stopped=0;std::signal(SIGINT,stop_signal);std::signal(SIGTERM,stop_signal);bool ipv6=address.find(':')!=std::string::npos;SocketGuard server{socket(ipv6?AF_INET6:AF_INET,SOCK_STREAM,0)};if(server.s==invalid)throw std::runtime_error("Cannot create socket");int reuse=1;
#ifndef _WIN32
 if(fcntl(server.s,F_SETFD,FD_CLOEXEC)<0)throw std::runtime_error("Cannot protect socket inheritance");
#endif

#ifndef _WIN32
 setsockopt(server.s,SOL_SOCKET,SO_REUSEADDR,reinterpret_cast<const char*>(&reuse),sizeof reuse);
#else
 setsockopt(server.s,SOL_SOCKET,SO_EXCLUSIVEADDRUSE,reinterpret_cast<const char*>(&reuse),sizeof reuse);
#endif
 sockaddr_storage storage{};size_t addr_size=0;if(ipv6){auto& addr=*reinterpret_cast<sockaddr_in6*>(&storage);addr.sin6_family=AF_INET6;addr.sin6_port=htons(static_cast<unsigned short>(port));if(inet_pton(AF_INET6,address.c_str(),&addr.sin6_addr)!=1)throw std::runtime_error("Invalid IPv6 host address");addr_size=sizeof addr;}else{auto& addr=*reinterpret_cast<sockaddr_in*>(&storage);addr.sin_family=AF_INET;addr.sin_port=htons(static_cast<unsigned short>(port));if(inet_pton(AF_INET,address.c_str(),&addr.sin_addr)!=1)throw std::runtime_error("Invalid IPv4 host address");addr_size=sizeof addr;}if(bind(server.s,reinterpret_cast<sockaddr*>(&storage),int(addr_size))||listen(server.s,16))throw std::runtime_error("Cannot bind/listen on HTTP address");std::string url="http://"+(ipv6?"["+address+"]":address)+":"+std::to_string(port);std::cout<<url<<std::endl;if(browser)launch_browser(url);
 while(!stopped){fd_set readset;FD_ZERO(&readset);FD_SET(server.s,&readset);timeval tv{0,200000};int ready=select(int(server.s+1),&readset,nullptr,nullptr,&tv);if(ready<=0)continue;SocketGuard peer{accept(server.s,nullptr,nullptr)};if(peer.s==invalid)continue;
#ifndef _WIN32
 if(fcntl(peer.s,F_SETFD,FD_CLOEXEC)<0)continue;
#endif

#ifdef _WIN32
 DWORD timeout=2000;setsockopt(peer.s,SOL_SOCKET,SO_RCVTIMEO,reinterpret_cast<const char*>(&timeout),sizeof timeout);setsockopt(peer.s,SOL_SOCKET,SO_SNDTIMEO,reinterpret_cast<const char*>(&timeout),sizeof timeout);
#else
 timeval timeout{2,0};setsockopt(peer.s,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);setsockopt(peer.s,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout);
#endif
 client(peer.s,host,web);}
}
}

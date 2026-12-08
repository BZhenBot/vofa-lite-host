#include "core.hpp"
#include <cerrno>
#include <cstring>
#include <set>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#else
#include <unistd.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <poll.h>
#include <termios.h>
#include <sys/wait.h>
#ifdef __APPLE__
#include <IOKit/serial/ioss.h>
#endif
#endif
namespace vofa {
Serial::~Serial(){close();}
void Serial::close(){
#ifdef _WIN32
 if(handle!=INVALID_HANDLE_VALUE){CloseHandle(handle);handle=INVALID_HANDLE_VALUE;}
#else
 if(fd>=0){::close(fd);fd=-1;}
#endif
}
void Serial::open(const std::string& path,int baud){
 close();
#ifdef _WIN32
 std::string name=path;
 if(name.rfind("\\\\.\\",0)!=0)name="\\\\.\\"+name;
 handle=CreateFileA(name.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
 if(handle==INVALID_HANDLE_VALUE&&GetLastError()==ERROR_ACCESS_DENIED)
  handle=CreateFileA(name.c_str(),GENERIC_READ,0,nullptr,OPEN_EXISTING,0,nullptr);
 if(handle==INVALID_HANDLE_VALUE)throw std::runtime_error("Cannot open serial port");
 try{
  SetupComm(handle,65536,4096);
  DCB d{};
  d.DCBlength=sizeof d;
  if(!GetCommState(handle,&d))throw std::runtime_error("GetCommState failed");
  d.ByteSize=8;
  d.Parity=NOPARITY;
  d.StopBits=ONESTOPBIT;
  d.fBinary=TRUE;
  d.fParity=FALSE;
  d.fNull=FALSE;
  d.fDtrControl=DTR_CONTROL_ENABLE;
  d.fRtsControl=RTS_CONTROL_ENABLE;
  d.fDsrSensitivity=FALSE;
  d.fAbortOnError=FALSE;
  d.fOutxCtsFlow=FALSE;
  d.fOutxDsrFlow=FALSE;
  d.fOutX=FALSE;
  d.fInX=FALSE;
  // Change the driver's cached baud so it must apply the target again.
  d.BaudRate=baud==9600?CBR_19200:CBR_9600;
  SetCommState(handle,&d);
  d.BaudRate=baud;
  if(!SetCommState(handle,&d))throw std::runtime_error("SetCommState failed");
  EscapeCommFunction(handle,SETDTR);
  EscapeCommFunction(handle,SETRTS);
  PurgeComm(handle,PURGE_RXCLEAR|PURGE_TXCLEAR|PURGE_RXABORT|PURGE_TXABORT);
  DWORD errors=0;
  ClearCommError(handle,&errors,nullptr);
  COMMTIMEOUTS t{};
  t.ReadIntervalTimeout=MAXDWORD;
  t.ReadTotalTimeoutConstant=50;
  if(!SetCommTimeouts(handle,&t))throw std::runtime_error("SetCommTimeouts failed");
 }catch(...){close();throw;}
#else
 constexpr int flags=O_NOCTTY|O_NONBLOCK|O_CLOEXEC;
 fd=::open(path.c_str(),O_RDWR|flags);
 if(fd<0&&(errno==EACCES||errno==EROFS))fd=::open(path.c_str(),O_RDONLY|flags);
 if(fd<0)throw std::runtime_error("Cannot open serial port: "+std::string(std::strerror(errno)));
 try{
  if(flock(fd,LOCK_EX|LOCK_NB))throw std::runtime_error("Serial port is locked");
  termios t{};
  if(tcgetattr(fd,&t))throw std::runtime_error("Not a serial port");
  cfmakeraw(&t);
  t.c_iflag=t.c_oflag=t.c_lflag=0;
  t.c_cflag&=~(CSIZE|PARENB|PARODD|CSTOPB);
#ifdef CRTSCTS
  t.c_cflag&=~CRTSCTS;
#endif
#ifdef CIBAUD
  t.c_cflag&=~CIBAUD;
#endif
  t.c_cflag|=CS8|CREAD|CLOCAL;
  t.c_cc[VMIN]=0;
  t.c_cc[VTIME]=0;
  // TCION can send VSTART even when software flow control is disabled.
  t.c_cc[VSTART]=_POSIX_VDISABLE;
  t.c_cc[VSTOP]=_POSIX_VDISABLE;
  speed_t speed=B38400;
  bool standard=true;
  switch(baud){
   case 1200:speed=B1200;break;
   case 2400:speed=B2400;break;
   case 4800:speed=B4800;break;
   case 9600:speed=B9600;break;
   case 19200:speed=B19200;break;
   case 38400:speed=B38400;break;
   case 57600:speed=B57600;break;
   case 115200:speed=B115200;break;
#ifdef B230400
   case 230400:speed=B230400;break;
#endif
#ifdef B460800
   case 460800:speed=B460800;break;
#endif
#ifdef B921600
   case 921600:speed=B921600;break;
#endif
#ifdef B1000000
   case 1000000:speed=B1000000;break;
#endif
#ifdef B1500000
   case 1500000:speed=B1500000;break;
#endif
#ifdef B2000000
   case 2000000:speed=B2000000;break;
#endif
#ifdef B3000000
   case 3000000:speed=B3000000;break;
#endif
   default:standard=false;
  }
  int modem=TIOCM_DTR|TIOCM_RTS;
  ioctl(fd,TIOCMBIS,&modem);
  // Wake the adapter before changing the baud cached by the CDC driver.
  termios bounce=t;
  speed_t bounce_speed=baud==9600?B19200:B9600;
  if(cfsetispeed(&bounce,bounce_speed)||cfsetospeed(&bounce,bounce_speed)||
     tcsetattr(fd,TCSANOW,&bounce))
   throw std::runtime_error("Cannot set intermediate baud rate");
  if(cfsetispeed(&t,speed)||cfsetospeed(&t,speed)||tcsetattr(fd,TCSAFLUSH,&t))
   throw std::runtime_error("Cannot configure serial port");
#ifdef __APPLE__
  if(!standard){
   speed_t custom=static_cast<speed_t>(baud);
   if(ioctl(fd,IOSSIOSPEED,&custom))throw std::runtime_error("Cannot set baud rate");
  }
#elif defined(__linux__)
  if(!standard){
   // Linux UAPI termios2 layout, separate from libc's termios definition.
   struct KernelTermios2 {
    unsigned int iflag,oflag,cflag,lflag;
    unsigned char line,cc[19];
    unsigned int ispeed,ospeed;
   } k{};
   if(ioctl(fd,_IOR('T',0x2A,KernelTermios2),&k))
    throw std::runtime_error("Custom baud rate unavailable");
   // Keep the raw settings applied above and replace the output baud with BOTHER.
   k.cflag=(k.cflag&~0010017u)|0010000u;
   k.ispeed=k.ospeed=static_cast<unsigned>(baud);
   if(ioctl(fd,_IOW('T',0x2D,KernelTermios2),&k)) // TCSETSF2
    throw std::runtime_error("Cannot set custom baud rate");
  }
#else
  if(!standard)throw std::runtime_error("Unsupported baud rate");
#endif
  ioctl(fd,TIOCMBIS,&modem);
  if(tcflush(fd,TCIOFLUSH))throw std::runtime_error("Cannot flush serial port");
  tcflow(fd,TCION);
 }catch(...){close();throw;}
#endif
}
int Serial::read(char* data,size_t size){
#ifdef _WIN32
 DWORD count=0;if(!ReadFile(handle,data,static_cast<DWORD>(size),&count,nullptr))throw std::runtime_error("Serial read failed");return int(count);
#else
 pollfd p{fd,POLLIN,0};int rc=poll(&p,1,50);if(rc<0){if(errno==EINTR)return 0;throw std::runtime_error("Serial poll failed");}if(rc==0)return 0;if(p.revents&(POLLERR|POLLNVAL))throw std::runtime_error("Serial device error");ssize_t n=::read(fd,data,size);if(n<0&&(errno==EAGAIN||errno==EINTR))return 0;if(n<=0)throw std::runtime_error("Serial device disconnected");return int(n);
#endif
}
Json ports(){Json result=Json::array();auto add=[&](const std::string& name,const std::string& description){Json p=Json::object();p["device"]=name;p["description"]=description;result.a.push_back(p);};add("DEMO","内置模拟数据源 (100 Hz SRT 11ch)");std::set<std::string> names;
#ifdef _WIN32
 HKEY key;if(RegOpenKeyExA(HKEY_LOCAL_MACHINE,"HARDWARE\\DEVICEMAP\\SERIALCOMM",0,KEY_READ,&key)==ERROR_SUCCESS){for(DWORD i=0;;++i){char name[256],data[512];DWORD nl=sizeof name,dl=sizeof data,type=0;auto rc=RegEnumValueA(key,i,name,&nl,nullptr,&type,reinterpret_cast<BYTE*>(data),&dl);if(rc==ERROR_NO_MORE_ITEMS)break;if(rc==ERROR_SUCCESS&&type==REG_SZ&&dl>0){data[sizeof(data)-1]=0;names.insert(data);}}RegCloseKey(key);}
#else
 std::error_code ec;for(auto& entry:std::filesystem::directory_iterator("/dev",ec)){auto n=entry.path().filename().string();
#ifdef __APPLE__
 bool match=n.rfind("cu.",0)==0;
#else
 bool match=n.rfind("ttyUSB",0)==0||n.rfind("ttyACM",0)==0||n.rfind("ttyS",0)==0;
#endif
 if(match)names.insert(entry.path().string());}
#ifndef __APPLE__
 for(auto& entry:std::filesystem::directory_iterator("/dev/serial/by-id",ec))names.insert(entry.path().string());
#endif
#endif
 for(auto& n:names)add(n,"Serial Port");
 return result;}
#ifndef _WIN32
static std::string run_picker(const char* program,const std::vector<std::string>& args){int pipes[2];if(pipe(pipes))return {};std::vector<char*> argv;argv.push_back(const_cast<char*>(program));for(auto& a:args)argv.push_back(const_cast<char*>(a.c_str()));argv.push_back(nullptr);pid_t pid=fork();if(pid<0){::close(pipes[0]);::close(pipes[1]);return {};}if(pid==0){dup2(pipes[1],STDOUT_FILENO);int devnull=::open("/dev/null",O_WRONLY);if(devnull>=0)dup2(devnull,STDERR_FILENO);::close(pipes[0]);::close(pipes[1]);execvp(program,argv.data());_exit(127);}::close(pipes[1]);std::string out;char buf[512];ssize_t n;while((n=::read(pipes[0],buf,sizeof buf))>0){if(out.size()+size_t(n)<=65536)out.append(buf,size_t(n));}::close(pipes[0]);int status=0;while(waitpid(pid,&status,0)<0&&errno==EINTR){}if(!WIFEXITED(status)||WEXITSTATUS(status)!=0)return {};while(!out.empty()&&(out.back()=='\n'||out.back()=='\r'))out.pop_back();return out;}
#endif
std::string select_folder(){
#ifdef _WIN32
 HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);BROWSEINFOA info{};info.lpszTitle="Select recording folder";info.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;auto pid=SHBrowseForFolderA(&info);char path[MAX_PATH]{};if(pid){SHGetPathFromIDListA(pid,path);CoTaskMemFree(pid);}if(SUCCEEDED(hr))CoUninitialize();return path;
#elif defined(__APPLE__)
 return run_picker("osascript",{"-e","POSIX path of (choose folder with prompt \"选择默认保存文件夹\")"});
#else
 if(!std::getenv("DISPLAY")&&!std::getenv("WAYLAND_DISPLAY"))return {};
 auto path=run_picker("zenity",{"--file-selection","--directory"});if(path.empty())path=run_picker("kdialog",{"--getexistingdirectory"});return path;
#endif
}
void launch_browser(const std::string& url){
#ifdef _WIN32
 ShellExecuteA(nullptr,"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
#else
 pid_t pid=fork();if(pid==0){pid_t child=fork();if(child==0){int fd=::open("/dev/null",O_RDWR);if(fd>=0){dup2(fd,0);dup2(fd,1);dup2(fd,2);}
#ifdef __APPLE__
 execlp("open","open",url.c_str(),static_cast<char*>(nullptr));
#else
 execlp("xdg-open","xdg-open",url.c_str(),static_cast<char*>(nullptr));
#endif
 _exit(127);}_exit(0);}if(pid>0){int status;while(waitpid(pid,&status,0)<0&&errno==EINTR){}}
#endif
}
}

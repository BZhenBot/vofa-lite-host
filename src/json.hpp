#pragma once
#include <map>
#include <vector>
#include <string>
#include <stdexcept>
#include <cmath>
#include <sstream>
#include <iomanip>
#include <cstdlib>
#include <cctype>
namespace vofa {
struct Json {
 enum Type {Null, Boolean, Number, String, Array, Object} type=Null;
 bool b=false; double n=0; std::string s; std::vector<Json> a; std::map<std::string,Json> o;
 Json()=default; Json(bool v):type(Boolean),b(v){} Json(double v):type(Number),n(v){} Json(int v):Json(double(v)){} Json(const char*v):Json(std::string(v)){} Json(std::string v):type(String),s(std::move(v)){}
 static Json object(){Json j;j.type=Object;return j;} static Json array(){Json j;j.type=Array;return j;}
 Json& operator[](const std::string& k){if(type==Null)type=Object;return o[k];}
 const Json& at(const std::string& k)const{auto i=o.find(k);if(i==o.end())throw std::runtime_error("Missing field: "+k);return i->second;}
 bool has(const std::string& k)const{return o.count(k)!=0;}
 std::string str()const{if(type!=String)throw std::runtime_error("Expected string");return s;}
 int integer()const{if(type!=Number||!std::isfinite(n)||n<1||n>2147483647||std::floor(n)!=n)throw std::runtime_error("Expected positive integer");return int(n);}
 std::string dump()const{
  switch(type){case Null:return "null";case Boolean:return b?"true":"false";case Number:{if(!std::isfinite(n))return "null";std::ostringstream t;t.imbue(std::locale::classic());t<<std::setprecision(17)<<n;return t.str();}case String:{std::string r="\"";for(unsigned char c:s){switch(c){case '"':r+="\\\"";break;case '\\':r+="\\\\";break;case '\n':r+="\\n";break;case '\r':r+="\\r";break;case '\t':r+="\\t";break;default:if(c<32){const char*h="0123456789abcdef";r+="\\u00";r+=h[c>>4];r+=h[c&15];}else r+=char(c);}}return r+'"';}case Array:{std::string r="[";for(auto&v:a){if(r.size()>1)r+=',';r+=v.dump();}return r+"]";}case Object:{std::string r="{";for(auto&v:o){if(r.size()>1)r+=',';r+=Json(v.first).dump()+":"+v.second.dump();}return r+"}";}}return "null";
 }
 static Json parse(const std::string& text){
  struct Parser {const std::string&t;size_t p=0;void ws(){while(p<t.size()&&(t[p]==' '||t[p]=='\n'||t[p]=='\r'||t[p]=='\t'))++p;} char get(){if(p==t.size())throw std::runtime_error("Truncated JSON");return t[p++];}void expect(char c){if(get()!=c)throw std::runtime_error("Invalid JSON");}
  unsigned hex(){unsigned v=0;for(int i=0;i<4;++i){char c=get();v*=16;if(c>='0'&&c<='9')v+=c-'0';else if(c>='a'&&c<='f')v+=c-'a'+10;else if(c>='A'&&c<='F')v+=c-'A'+10;else throw std::runtime_error("Invalid unicode escape");}return v;}
  std::string string(){expect('"');std::string r;for(;;){unsigned char c=get();if(c=='"')return r;if(c<32)throw std::runtime_error("Invalid string");if(c!='\\'){r+=char(c);continue;}char e=get();switch(e){case '"':case '\\':case '/':r+=e;break;case 'b':r+='\b';break;case 'f':r+='\f';break;case 'n':r+='\n';break;case 'r':r+='\r';break;case 't':r+='\t';break;case 'u':{unsigned u=hex();if(u>=0xd800&&u<=0xdbff){expect('\\');expect('u');unsigned l=hex();if(l<0xdc00||l>0xdfff)throw std::runtime_error("Invalid surrogate");u=0x10000+((u-0xd800)<<10)+(l-0xdc00);}else if(u>=0xdc00&&u<=0xdfff)throw std::runtime_error("Invalid surrogate");if(u<128)r+=char(u);else if(u<2048){r+=char(0xc0|(u>>6));r+=char(0x80|(u&63));}else if(u<65536){r+=char(0xe0|(u>>12));r+=char(0x80|((u>>6)&63));r+=char(0x80|(u&63));}else{r+=char(0xf0|(u>>18));r+=char(0x80|((u>>12)&63));r+=char(0x80|((u>>6)&63));r+=char(0x80|(u&63));}break;}default:throw std::runtime_error("Invalid escape");}}}
  Json value(int depth=0){if(depth>32)throw std::runtime_error("JSON nesting too deep");ws();if(p==t.size())throw std::runtime_error("Empty JSON");char c=t[p];if(c=='"')return Json(string());if(c=='{'||c=='['){++p;Json j=c=='{'?Json::object():Json::array();ws();char end=c=='{'?'}':']';if(p<t.size()&&t[p]==end){++p;return j;}for(;;){ws();if(c=='{'){std::string k=string();ws();expect(':');j.o[k]=value(depth+1);}else j.a.push_back(value(depth+1));ws();char e=get();if(e==end)return j;if(e!=',')throw std::runtime_error("Invalid JSON separator");}}
  for(auto token:{std::string("true"),std::string("false"),std::string("null")})if(t.compare(p,token.size(),token)==0){p+=token.size();return token=="null"?Json():Json(token=="true");}
  size_t start=p;if(t[p]=='-')++p;if(p==t.size())throw std::runtime_error("Invalid number");if(t[p]=='0')++p;else{if(t[p]<'1'||t[p]>'9')throw std::runtime_error("Invalid number");while(p<t.size()&&t[p]>='0'&&t[p]<='9')++p;}if(p<t.size()&&t[p]=='.'){++p;size_t q=p;while(p<t.size()&&isdigit(static_cast<unsigned char>(t[p])))++p;if(q==p)throw std::runtime_error("Invalid fraction");}if(p<t.size()&&(t[p]=='e'||t[p]=='E')){++p;if(p<t.size()&&(t[p]=='+'||t[p]=='-'))++p;size_t q=p;while(p<t.size()&&isdigit(static_cast<unsigned char>(t[p])))++p;if(q==p)throw std::runtime_error("Invalid exponent");}double n=std::stod(t.substr(start,p-start));if(!std::isfinite(n))throw std::runtime_error("Number out of range");return Json(n);
  }} parser{text};Json j=parser.value();parser.ws();if(parser.p!=text.size())throw std::runtime_error("Trailing JSON data");return j;
 }
};
}

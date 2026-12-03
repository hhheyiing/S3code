#pragma once
#include <string>
#include <ctype.h>
#include <stdint.h>
// 0 = wait, 1 = complete, negative = HTTP error. Checked before WebServer allocates a body.
inline int inspectHttpRequest(const char* data, size_t size) {
  std::string request(data,size);
  if(request.find(char(0))!=std::string::npos)return -400;
  size_t end=request.find("\r\n\r\n");
  if (end==std::string::npos) return size>=3072 ? -431 : 0;
  if (end+4>3072) return -431;
  size_t line=request.find("\r\n"), space=request.find(' '), second=request.find(' ',space+1);
  if (line==std::string::npos || space==std::string::npos || second==std::string::npos || second>line) return -400;
  std::string method=request.substr(0,space);
  if (method!="GET" && method!="POST") return -405;
  if (second-space>161) return -414;
  size_t length=0; bool haveLength=false, json=false, haveHost=false;
  for (size_t pos=line+2;pos<end;) {
    size_t next=request.find("\r\n",pos), colon=request.find(':',pos);
    if (colon==std::string::npos || colon>=next) return -400;
    std::string key=request.substr(pos,colon-pos), value=request.substr(colon+1,next-colon-1);
    for(char& c:key)c=tolower(static_cast<unsigned char>(c));
    while(!value.empty() && (value.front()==' ' || value.front()=='\t'))value.erase(0,1);
    while(!value.empty() && (value.back()==' ' || value.back()=='\t'))value.pop_back();
    if(key=="host"){if(haveHost || value.empty())return -400;haveHost=true;}
    if(key=="transfer-encoding")return -400;
    if(key=="content-length") {
      if(haveLength || value.empty())return -400;
      haveLength=true;
      for(char c:value){ if(c<'0'||c>'9')return -400;length=length*10+c-'0';if(length>1024)return -413; }
    }
    if(key=="content-type")json=value=="application/json";
    pos=next+2;
  }
  if(!haveHost)return -400;
  if(method=="POST" && (!haveLength || !json))return -415;
  if(method=="GET" && length)return -400;
  return size>=end+4+length ? 1 : 0;
}

// Consume fragments rather than peeking them. Shared by all HTTP pending slots.
class HttpRequestBuffer {
  char bytes[4096];
  size_t used=0;
 public:
  void clear(){used=0;}
  char* writePointer(){return bytes+used;}
  size_t remaining() const {return sizeof(bytes)-used;}
  size_t size() const {return used;}
  const char* data() const {return bytes;}
  void commit(size_t count){used+=count<=remaining()?count:remaining();}
  int inspect() const {
    int result=inspectHttpRequest(bytes,used);
    return !result && !remaining() ? -413 : result;
  }
};

#pragma once
// Requests to the scripted server of WiFiClientSecure.h.

#include "WiFiClientSecure.h"

#define HTTPC_ERROR_CONNECTION_REFUSED (-1)
#define HTTPC_ERROR_CONNECTION_LOST    (-5)

class HTTPClient {
 public:
  void setTimeout(uint16_t) {}
  void setUserAgent(const String&) {}
  void useHTTP10(bool) {}
  void setReuse(bool reuse) { _reuse = reuse; }
  void addHeader(const String&, const String&) {}

  bool begin(WiFiClientSecure& client, const String& url) {
    _client = &client;
    _url    = url.std_str();
    return true;
  }

  int GET() {
    using namespace sim_net;
    requests.push_back(_url);
    if (replies.empty()) return HTTPC_ERROR_CONNECTION_REFUSED;
    const Reply r = replies.front();
    replies.pop_front();
    if (r.status < 0) {
      _client->stop();
      return r.status;
    }
    if (!_client->connected()) _client->open();
    _length = r.length == -2 ? (long)r.body.size() : r.length;
    incoming += r.body;      // appended: bytes left over from before come first
    cut   = r.cut;
    stall = r.stall;
    return r.status;
  }
  int getSize() const { return (int)_length; }

  void end() {
    if (!_reuse) _client->stop();
  }

 private:
  WiFiClientSecure* _client = nullptr;
  std::string       _url;
  long              _length = -1;
  bool              _reuse  = true;
};

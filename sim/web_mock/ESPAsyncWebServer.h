#pragma once
// Host stand-in for the part of ESPAsyncWebServer that web_admin.cpp uses, so
// the real request handlers and page writers run on a PC. See server.cpp.

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "Arduino.h"

enum WebRequestMethod { HTTP_GET = 1, HTTP_POST = 2 };
#define RESPONSE_TRY_AGAIN 0xFFFFFFFFu

struct Value {
  String v;
  const String& value() const { return v; }
};

struct AsyncWebServerResponse {
  int code = 200;
  std::string type, body;
  std::vector<std::pair<std::string, std::string>> headers;
  std::function<size_t(uint8_t*, size_t, size_t)> filler;
  void addHeader(const char* n, const char* v) { headers.emplace_back(n, v); }
  void setCode(int c) { code = c; }
};

struct AsyncWebServerRequest {
  std::string method, path, body;
  std::map<std::string, Value> query, form, headers;   // header names lowercased
  String hostName;
  AsyncWebServerResponse* response = nullptr;
  ~AsyncWebServerRequest() { delete response; }

  static std::string lower(const char* s) {
    std::string r = s;
    for (auto& c : r) c = (char)tolower((unsigned char)c);
    return r;
  }
  bool hasHeader(const char* n) const { return headers.count(lower(n)); }
  const Value* getHeader(const char* n) const { return &headers.at(lower(n)); }
  bool hasParam(const char* n, bool post = false) const { return (post ? form : query).count(n); }
  const Value* getParam(const char* n, bool post = false) const { return &(post ? form : query).at(n); }
  const String& host() const { return hostName; }

  AsyncWebServerResponse* beginResponse(int code, const char* type, const char* text) {
    auto* r = new AsyncWebServerResponse;
    r->code = code; r->type = type; r->body = text;
    return r;
  }
  AsyncWebServerResponse* beginResponse(int code, const char* type, const uint8_t* d, size_t n) {
    auto* r = beginResponse(code, type, "");
    r->body.assign(reinterpret_cast<const char*>(d), n);
    return r;
  }
  AsyncWebServerResponse* beginChunkedResponse(const char* type,
      std::function<size_t(uint8_t*, size_t, size_t)> f) {
    auto* r = beginResponse(200, type, "");
    r->filler = std::move(f);
    return r;
  }
  void send(AsyncWebServerResponse* r) { response = r; }
  void send(int code, const char* type, const char* text) { send(beginResponse(code, type, text)); }
  void send(int code, const char* type, const String& text) { send(code, type, text.c_str()); }
};

using Handler = std::function<void(AsyncWebServerRequest*)>;

struct AsyncWebHandler {
  virtual ~AsyncWebHandler() = default;
  virtual bool handle(AsyncWebServerRequest*) = 0;
};

struct AsyncWebServer {
  struct Route { std::string uri; int method; Handler fn; };
  std::vector<Route> routes;
  std::vector<AsyncWebHandler*> handlers;
  Handler notFound;
  static inline AsyncWebServer* instance = nullptr;

  explicit AsyncWebServer(int) { instance = this; }
  void on(const char* uri, int method, Handler fn) { routes.push_back({uri, method, std::move(fn)}); }
  void addHandler(AsyncWebHandler* h) { handlers.push_back(h); }
  void onNotFound(Handler fn) { notFound = std::move(fn); }
  void begin() {}

  void dispatch(AsyncWebServerRequest* req) {
    const int m = req->method == "POST" ? HTTP_POST : HTTP_GET;
    for (auto& r : routes)
      if (r.method == m && r.uri == req->path) { r.fn(req); return; }
    for (auto* h : handlers)
      if (h->handle(req)) return;
    notFound(req);
  }
};

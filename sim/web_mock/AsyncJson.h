#pragma once
#include <ArduinoJson.h>
#include "ESPAsyncWebServer.h"

class AsyncCallbackJsonWebHandler : public AsyncWebHandler {
 public:
  using Fn = std::function<void(AsyncWebServerRequest*, JsonVariant&)>;
  AsyncCallbackJsonWebHandler(const char* uri, Fn fn) : uri_(uri), fn_(std::move(fn)) {}
  void setMethod(int m) { method_ = m; }
  void setMaxContentLength(int n) { max_ = n; }
  bool handle(AsyncWebServerRequest* req) override {
    const Value* type = req->hasHeader("Content-Type") ? req->getHeader("Content-Type") : nullptr;
    if (req->path != uri_ || req->method != "POST" || !type || type->v != "application/json")
      return false;
    if ((int)req->body.size() > max_) { req->send(413, "text/plain", ""); return true; }
    JsonDocument doc;
    if (deserializeJson(doc, req->body)) { req->send(400, "text/plain", ""); return true; }
    JsonVariant v = doc.as<JsonVariant>();
    fn_(req, v);
    return true;
  }

 private:
  std::string uri_;
  Fn fn_;
  int method_ = HTTP_POST, max_ = 16384;
};

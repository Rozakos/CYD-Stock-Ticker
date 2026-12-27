// The firmware's web admin on a PC: the real web_admin.cpp behind a tiny
// one-request-at-a-time HTTP server. Settings go to ./sim_data/.
//
//   ./web_mock PORT [SYMBOLS_CSV]     BATT_PIN_MV=1950 fakes the sense pin
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "Arduino.h"
#include "ESPAsyncWebServer.h"
#include "LittleFS.h"
#include "net/quote_store.h"
#include "net/web_admin.h"
#include "power/battery.h"
#include "settings/settings_store.h"

namespace {

std::string url_decode(const std::string& s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '+') out += ' ';
    else if (s[i] == '%' && i + 2 < s.size()) {
      out += (char)std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
      i += 2;
    } else out += s[i];
  }
  return out;
}

void parse_pairs(const std::string& s, std::map<std::string, Value>& out) {
  size_t at = 0;
  while (at < s.size()) {
    size_t end = s.find('&', at);
    if (end == std::string::npos) end = s.size();
    const std::string pair = s.substr(at, end - at);
    const size_t eq = pair.find('=');
    if (eq != std::string::npos)
      out.emplace(url_decode(pair.substr(0, eq)), Value{String(url_decode(pair.substr(eq + 1)))});
    at = end + 1;
  }
}

void serve(int fd) {
  std::string in;
  char buf[4096];
  size_t head = std::string::npos, length = 0;
  while (true) {
    if (head == std::string::npos && (head = in.find("\r\n\r\n")) != std::string::npos) {
      const std::string lower = AsyncWebServerRequest::lower(in.substr(0, head).c_str());
      const size_t at = lower.find("\r\ncontent-length:");
      if (at != std::string::npos) length = std::strtoul(lower.c_str() + at + 17, nullptr, 10);
    }
    if (head != std::string::npos && in.size() >= head + 4 + length) break;
    const ssize_t n = read(fd, buf, sizeof(buf));
    if (n <= 0 || in.size() > 65536) return;
    in.append(buf, n);
  }

  AsyncWebServerRequest req;
  const size_t eol = in.find("\r\n");
  const std::string first = in.substr(0, eol);
  const size_t a = first.find(' '), b = first.rfind(' ');
  req.method = first.substr(0, a);
  std::string target = first.substr(a + 1, b - a - 1);
  const size_t q = target.find('?');
  req.path = target.substr(0, q);
  if (q != std::string::npos) parse_pairs(target.substr(q + 1), req.query);
  for (size_t at = eol + 2; at < head;) {
    size_t end = in.find("\r\n", at);
    const std::string line = in.substr(at, end - at);
    const size_t colon = line.find(':');
    if (colon != std::string::npos) {
      std::string value = line.substr(colon + 1);
      value.erase(0, value.find_first_not_of(' '));
      req.headers[AsyncWebServerRequest::lower(line.substr(0, colon).c_str())] = Value{String(value)};
    }
    at = end + 2;
  }
  if (req.hasHeader("Host")) req.hostName = req.getHeader("Host")->v;
  req.body = in.substr(head + 4, length);
  if (req.hasHeader("Content-Type") &&
      req.getHeader("Content-Type")->v == "application/x-www-form-urlencoded")
    parse_pairs(req.body, req.form);

  battery::poll(true, millis());
  AsyncWebServer::instance->dispatch(&req);
  AsyncWebServerResponse* r = req.response;
  if (!r) return;
  if (r->filler) {
    // Same small windows as TCP on the board, to exercise the chunk writer.
    uint8_t chunk[1436];
    size_t n;
    while ((n = r->filler(chunk, sizeof(chunk), r->body.size())) > 0)
      r->body.append(reinterpret_cast<char*>(chunk), n);
  }
  std::string out = "HTTP/1.1 " + std::to_string(r->code) + " X\r\nContent-Type: " + r->type +
                    "\r\nContent-Length: " + std::to_string(r->body.size()) +
                    "\r\nConnection: close\r\n";
  for (auto& h : r->headers) out += h.first + ": " + h.second + "\r\n";
  out += "\r\n" + r->body;
  for (size_t sent = 0; sent < out.size();) {
    const ssize_t n = write(fd, out.data() + sent, out.size() - sent);
    if (n <= 0) return;
    sent += n;
  }
}

}  // namespace

int main(int argc, char** argv) {
  std::signal(SIGPIPE, SIG_IGN);
  LittleFS.begin();
  SettingsStore settings;
  QuoteStore store;
  settings.begin("demo-token-1234");
  store.begin();
  if (argc > 2) settings.update(settings.apiKey(), settings.refreshSeconds(), argv[2]);

  std::vector<Quote> quotes;
  int i = 0;
  for (const auto& s : settings.symbols()) {
    Quote q;
    q.symbol = s;
    q.last = 101.5f + 37.3f * i;
    q.changePct = (i % 3 == 1) ? -1.27f : 0.84f + 0.1f * i;
    q.fresh = true;
    quotes.push_back(q);
    ++i;
  }
  // MOCK_AGE=600 makes the prices that old, MOCK_NODATA=1 gives none,
  // MOCK_PROBLEM and MOCK_EXT=1 (after hours) do what they say.
  if (std::getenv("MOCK_EXT") && !quotes.empty()) {
    for (auto& q : quotes) {
      q.session = Session::Post;
      q.extPrice = q.last * 1.004f;
      q.extChangePct = 0.4f;
    }
  }
  const char* age = std::getenv("MOCK_AGE");
  store.setSymbols(settings.symbols());
  if (!std::getenv("MOCK_NODATA")) {
    for (const Quote& q : quotes) store.setQuote(q);
    store.quotesDone(std::time(nullptr) - (age ? std::atol(age) : 0));
  }
  if (const char* why = std::getenv("MOCK_PROBLEM")) store.setProblem(why);
  web_admin::begin(&settings, &store);

  const int server = socket(AF_INET, SOCK_STREAM, 0);
  int yes = 1;
  setsockopt(server, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  addr.sin_port = htons(argc > 1 ? std::atoi(argv[1]) : 8931);
  if (bind(server, (sockaddr*)&addr, sizeof(addr)) || listen(server, 16)) {
    std::perror("web_mock");
    return 1;
  }
  std::puts("ready");
  std::fflush(stdout);
  while (true) {
    const int fd = accept(server, nullptr, nullptr);
    if (fd < 0) continue;
    timeval tv{2, 0};   // browsers open spare connections that stay silent
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    serve(fd);
    close(fd);
  }
}

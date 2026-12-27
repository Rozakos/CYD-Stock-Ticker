#pragma once
// The connection to a price server that answers from a script (fetch_check).

#include <algorithm>
#include <deque>
#include <string>
#include <vector>

#include "Arduino.h"
#include "WiFi.h"

namespace sim_net {

struct Reply {
  int         status = 200;               // negative: no answer at all
  std::string body;
  long        length = -2;                // Content-Length; -2 the real one, -1 none sent
  size_t      cut    = std::string::npos; // the connection breaks after this many bytes
  size_t      stall  = std::string::npos; // nothing more comes after this many bytes
};

inline std::deque<Reply>        replies;          // one per request
inline std::vector<std::string> requests;         // the addresses asked for
inline size_t                   packet   = 1400;  // most bytes that are there at once
inline int                      connects = 0;
inline int                      tlsError = 0;     // why connecting fails

// What is on its way to the board.
inline std::string incoming;
inline size_t      cut = std::string::npos, stall = std::string::npos;

}  // namespace sim_net

class WiFiClientSecure {
 public:
  void setCACert(const char*) {}
  void setInsecure() {}
  void setHandshakeTimeout(unsigned long) {}
  int  lastError(char*, size_t) { return sim_net::tlsError; }

  int available() {
    if (!_up) return 0;
    if (sim_net::cut == 0) stop();
    if (!_up || sim_net::stall == 0) return 0;
    return (int)std::min({sim_net::incoming.size(), sim_net::packet, sim_net::cut, sim_net::stall});
  }
  int read(uint8_t* out, size_t n) {
    n = std::min(n, (size_t)available());
    if (!n) return -1;
    std::copy_n(sim_net::incoming.begin(), n, out);
    sim_net::incoming.erase(0, n);
    if (sim_net::cut != std::string::npos) sim_net::cut -= n;
    if (sim_net::stall != std::string::npos) sim_net::stall -= n;
    return (int)n;
  }
  bool connected() { available(); return _up; }
  void stop() { _up = false; sim_net::incoming.clear(); }
  void open() { _up = true; ++sim_net::connects; sim_net::incoming.clear(); }

 private:
  bool _up = false;
};

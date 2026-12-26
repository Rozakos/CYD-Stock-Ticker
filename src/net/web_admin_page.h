#pragma once

// The web admin's pages. Written piece by piece to any writer with print(), so
// the firmware can send them in chunks without a page-sized buffer.

#include <Arduino.h>

#include <vector>

#include "../config.h"
#include "../settings/settings_store.h"
#include "../util/web_auth.h"
#include "../util/web_checks.h"

#ifndef PROGMEM
#define PROGMEM
#endif

#ifndef F
#define F(x) x
#endif

namespace web_admin_page {

// Everything a page shows, copied once per request: the chunked sender renders
// the page several times and the content must not change between chunks.
struct PageModel {
  std::vector<String> symbols;
  std::vector<float>  shares;
  uint32_t      refresh = 60;
  bool          hasToken = false;
  String        tokenTail;
  bool          passwordSet = false;
  PowerSettings power;
  bool          batteryValid = false;
  bool          batteryLow = false;
  int           batteryPercent = 0;
  int           batteryMv = 0;
  String        message;        // message code from the last form
  String        messageSymbol;  // already checked with valid_symbol
};

inline void load_model(PageModel& m, const SettingsStore& settings) {
  m.symbols = settings.symbols();
  m.shares.clear();
  for (const auto& s : m.symbols) m.shares.push_back(settings.shares(s));
  m.refresh = settings.refreshSeconds();
  const String key = settings.apiKey();
  m.hasToken = key.length() > 0;
  m.tokenTail = key.length() > 4 ? key.substring(key.length() - 4) : key;
  m.passwordSet = settings.webPassword().length() > 0;
  m.power = settings.power();
}

// The logo is the original artwork and sits on a white card in both themes.
inline const char PAGE_HEAD_P[] PROGMEM =
  "<!DOCTYPE html><html lang=en><head><meta charset=utf-8>"
  "<meta name=viewport content='width=device-width,initial-scale=1'>"
  "<meta name=color-scheme content='light dark'>"
  "<title>Rozakos Industries - Stock Ticker</title>"
  "<link rel=icon href='/favicon.png?v=1'><style>"
  ":root{--bg:#f4f5f7;--card:#fff;--border:#d5d8de;--text:#1c2128;--muted:#5b6470;"
  "--action:#a5211e;--up:#12753a;--dn:#b3261e;--okbg:#e6f4ea;--errbg:#fdecea}"
  "@media(prefers-color-scheme:dark){:root{--bg:#0d1117;--card:#161b22;"
  "--border:#343b45;--text:#e6edf3;--muted:#9aa4b0;--up:#4ade80;--dn:#f87171;"
  "--okbg:#10281a;--errbg:#331313}}"
  "*{box-sizing:border-box}"
  "body{font:16px/1.4 system-ui,-apple-system,sans-serif;max-width:560px;margin:0 auto;"
  "padding:12px;background:var(--bg);color:var(--text)}"
  ".brand{background:#fff;border-radius:12px;padding:12px;text-align:center;"
  "border:1px solid var(--border)}"
  ".brand img{width:100%;max-width:300px;height:auto;display:block;margin:0 auto}"
  "h1{font-size:20px;margin:14px 0 8px}h2{font-size:16px;margin:24px 0 8px}"
  "input,select,button{font:inherit;min-height:44px;padding:8px 10px;border-radius:8px;"
  "border:1px solid var(--border);background:var(--card);color:var(--text);min-width:0}"
  "button{background:var(--action);border-color:var(--action);color:#fff;font-weight:600;"
  "cursor:pointer;min-width:44px}"
  "button.alt{background:var(--card);color:var(--text);border-color:var(--border)}"
  ":focus-visible{outline:2px solid var(--action);outline-offset:2px}"
  "label{display:block;margin:12px 0 4px;font-size:14px;color:var(--muted)}"
  "label.check{display:flex;gap:10px;align-items:center;min-height:44px;color:var(--text);"
  "font-size:16px}label.check input{width:24px;height:24px;min-height:0;margin:0}"
  ".wide input:not([type=checkbox]),.wide select,.wide button{width:100%}"
  ".wide button{margin-top:14px}"
  ".row{display:flex;gap:8px}.row input{flex:1;text-transform:uppercase}"
  "input::placeholder{text-transform:none}"
  "ul{list-style:none;padding:0;margin:0}"
  "li{background:var(--card);border:1px solid var(--border);border-radius:12px;"
  "padding:8px 10px;margin-bottom:8px}"
  "li.drag{border-color:var(--action);box-shadow:0 4px 14px #0006}"
  ".top{display:flex;align-items:center;gap:8px;min-height:44px}"
  ".top b{font-size:18px}.q{margin-left:auto;text-align:right;"
  "font-variant-numeric:tabular-nums}.q small{display:block}"
  ".up{color:var(--up)}.dn{color:var(--dn)}.old{opacity:.5}"
  ".handle{display:none;width:44px;height:44px;margin-left:-8px;align-items:center;"
  "justify-content:center;cursor:grab;touch-action:none;user-select:none;"
  "-webkit-user-select:none;color:var(--muted);font-size:22px}"
  ".js .handle{display:flex}"
  "li form{display:flex;gap:6px;align-items:center}"
  "li form input[name=qty]{width:0;flex:1}"
  "li:first-child [value=up],li:last-child [value=down]{opacity:.3}"
  ".msg{padding:12px;border-radius:8px;margin:12px 0;border:1px solid var(--up);"
  "background:var(--okbg)}.msg.err{border-color:var(--dn);background:var(--errbg)}"
  ".hint{font-size:13px;color:var(--muted);margin:6px 0}"
  "details{margin-top:16px}summary{font-weight:600;min-height:44px;padding:10px 0;"
  "cursor:pointer}"
  "footer{margin-top:28px;border-top:1px solid var(--border);padding-top:12px;"
  "text-align:center;font-size:13px;color:var(--muted)}"
  "footer a{color:inherit;display:inline-block;padding:10px 6px}"
  "</style></head><body>"
  "<header class=brand><img src='/logo.png?v=1' width=455 height=116 "
  "alt='Rozakos Industries - Build your ideas'></header><main>";

inline const char PAGE_FOOT_P[] PROGMEM =
  "</main><footer><div>Stock Ticker &middot; &copy; Rozakos Industries</div>"
  "<a href='mailto:info@rozakos.com'>info@rozakos.com</a>"
  "<a href='tel:+306975590339'>+30 697 559 0339</a>"
  "</footer></body></html>";

// Live prices, drag to reorder and in-place up/down. Everything on the page
// works without this. Data goes into the page with textContent only.
inline const char SCRIPT_P[] PROGMEM =
  "<script>(function(){"
  "var list=document.getElementById('list'),note=document.getElementById('note'),"
  "bat=document.getElementById('bat'),last=0,timer,busy;"
  "document.documentElement.className='js';"
  "function rows(){return [].slice.call(list.querySelectorAll('li[data-s]'))}"
  "function order(){return rows().map(function(r){return r.dataset.s})}"
  "function put(q){rows().forEach(function(r){if(r.dataset.s!==q.symbol)return;"
  "var p=r.querySelector('.p'),c=r.querySelector('.c'),x=q.ext_price!=null,"
  "v=x?q.ext_price:q.price,d=x?q.ext_change_pct:q.change_pct;"
  "p.textContent=v==null?'-':Number(v).toFixed(2);"
  "c.textContent=d==null?'':(d>=0?'+':'')+Number(d).toFixed(2)+'%';"
  "c.className='c '+(d>=0?'up':'dn');"
  "r.querySelector('.q').classList.toggle('old',!q.fresh)})}"
  "function poll(){if(busy||document.hidden)return;busy=1;last=Date.now();"
  "fetch('/api/state',{cache:'no-store'}).then(function(r){return r.json()})"
  ".then(function(d){d.quotes.forEach(put);var b=d.battery;if(bat&&b){"
  "bat.textContent=b.percent==null?'Battery: no reading':'Battery: about '+b.percent+'%'"
  "+(b.low?' - low, charge it':'');bat.className=b.low?'msg err':'hint'}})"
  ".catch(function(){rows().forEach(function(r){r.querySelector('.q').classList.add('old')})})"
  ".then(function(){busy=0;plan()})}"
  "function plan(){clearTimeout(timer);if(document.hidden)return;"
  "timer=setTimeout(poll,Math.max(0,last+15000-Date.now()))}"
  "document.addEventListener('visibilitychange',plan);plan();"
  "var saving,again;"
  "function save(){if(saving){again=1;return}saving=1;note.textContent='Saving order...';"
  "fetch('/api/settings',{method:'POST',headers:{'Content-Type':'application/json'},"
  "body:JSON.stringify({symbols:order()})}).then(function(r){"
  "if(!r.ok)throw 0;note.textContent='Order saved.'})"
  ".catch(function(){note.textContent='Order not saved. Reloading...';"
  "setTimeout(function(){location.reload()},1500)})"
  ".then(function(){saving=0;if(again){again=0;save()}})}"
  "list.addEventListener('click',function(e){var b=e.target.closest('button[name=dir]');"
  "if(!b)return;e.preventDefault();var li=b.closest('li'),"
  "o=b.value==='up'?li.previousElementSibling:li.nextElementSibling;if(!o)return;"
  "list.insertBefore(li,b.value==='up'?o:o.nextSibling);b.focus();save()});"
  "var item,before,y,raf;"
  "function place(){var r=rows().filter(function(n){return n!==item}),i=0;"
  "while(i<r.length){var box=r[i].getBoundingClientRect();"
  "if(y<box.top+box.height/2)break;i++}"
  "var ref=r[i]||null;if(item.nextElementSibling!==ref)list.insertBefore(item,ref)}"
  "function scroll(){if(!item)return;var d=y<60?-8:y>innerHeight-60?8:0;"
  "if(d){scrollBy(0,d);place()}raf=requestAnimationFrame(scroll)}"
  "list.addEventListener('pointerdown',function(e){var h=e.target.closest('.handle');"
  "if(!h||e.button)return;e.preventDefault();item=h.closest('li');before=order().join();"
  "y=e.clientY;item.classList.add('drag');raf=requestAnimationFrame(scroll)});"
  "addEventListener('pointermove',function(e){if(!item)return;y=e.clientY;place()});"
  "function drop(){if(!item)return;item.classList.remove('drag');item=null;"
  "cancelAnimationFrame(raf);if(order().join()!==before)save()}"
  "addEventListener('pointerup',drop);addEventListener('pointercancel',drop)"
  "})()</script>";

inline const char DATALIST_HTML[] PROGMEM =
  "<datalist id=symbols>"
  "<option value=AAPL><option value=MSFT><option value=GOOG><option value=GOOGL>"
  "<option value=AMZN><option value=META><option value=NFLX><option value=TSLA>"
  "<option value=NVDA><option value=AMD><option value=INTC><option value=TSM>"
  "<option value=AVGO><option value=QCOM><option value=MU><option value=ASML>"
  "<option value=AMAT><option value=ARM><option value=MRVL><option value=ORCL>"
  "<option value=CRM><option value=ADBE><option value=NOW><option value=PANW>"
  "<option value=SNOW><option value=CRWD><option value=PLTR><option value=SHOP>"
  "<option value=IBM><option value=CSCO><option value=UBER><option value=ABNB>"
  "<option value=SPOT><option value=JPM><option value=BAC><option value=WFC>"
  "<option value=GS><option value=MS><option value=V><option value=MA>"
  "<option value=AXP><option value=PYPL><option value=COIN><option value=F>"
  "<option value=GM><option value=RIVN><option value=LCID><option value=WMT>"
  "<option value=COST><option value=TGT><option value=HD><option value=NKE>"
  "<option value=SBUX><option value=MCD><option value=DIS><option value=KO>"
  "<option value=PEP><option value=PG><option value=JNJ><option value=PFE>"
  "<option value=MRK><option value=LLY><option value=UNH><option value=ABBV>"
  "<option value=T><option value=VZ><option value=TMUS><option value=BA>"
  "<option value=CAT><option value=GE><option value=XOM><option value=CVX>"
  "<option value=SPY><option value=QQQ><option value=VOO><option value=VTI>"
  "<option value=IWM><option value=DIA><option value=GLD><option value=ARKK>"
  "<option value=SOXX><option value=SMH><option value=BABA><option value=BIDU>"
  "<option value=JD><option value=PDD><option value=MSTR>"
  "</datalist>";

inline String html_escape(const String& s) {
  String out;
  out.reserve(s.length());
  for (size_t i = 0; i < s.length(); ++i) {
    char c = s[i];
    switch (c) {
      case '&': out += F("&amp;"); break;
      case '<': out += F("&lt;"); break;
      case '>': out += F("&gt;"); break;
      case '"': out += F("&quot;"); break;
      case '\'': out += F("&#39;"); break;
      default: out += c; break;
    }
  }
  return out;
}

inline String symbols_csv(const std::vector<String>& syms) {
  String out;
  for (size_t i = 0; i < syms.size(); ++i) {
    if (i) out += ',';
    out += syms[i];
  }
  return out;
}

inline String symbols_csv(const SettingsStore& settings) {
  return symbols_csv(settings.symbols());
}


struct Message {
  const char* code;
  bool        error;
  const char* text;   // %s is replaced by the symbol
};

inline const Message* find_message(const String& code) {
  static const Message all[] = {
    {"added",     false, "%s added."},
    {"removed",   false, "%s removed."},
    {"moved",     false, "Order saved."},
    {"shares",    false, "Shares saved."},
    {"saved",     false, "Settings saved."},
    {"pwset",     false, "Password set."},
    {"pwremoved", false, "Password removed."},
    {"badsym",    true,  "That is not a valid symbol. Use letters, digits, . - or ^, up to 12 characters."},
    {"dup",       true,  "%s is already in your list."},
    {"full",      true,  "The list is full (16 stocks). Remove one before you add another."},
    {"badrefresh",true,  "Not saved. Refresh time must be a whole number of seconds from 15 to 3600."},
    {"badqty",    true,  "Shares not saved. Enter a number, or leave it empty for none."},
    {"badpower",  true,  "Not saved. Please choose values from the lists."},
    {"calbad",    true,  "Saved, but not the calibration. Enter the voltage you measured, like 3.95. It must be close to the reading."},
    {"calnone",   true,  "Saved, but not the calibration: there is no battery reading yet. Check the wire, wait a few seconds and try again."},
    {"pwshort",   true,  "Password not saved. Use 4 to 64 characters."},
    {"pwmatch",   true,  "Password not saved. The two new passwords are not the same."},
    {"pwwrong",   true,  "Wrong password."},
    {"locked",    true,  "Too many wrong tries. Wait 30 seconds."},
  };
  for (const auto& m : all)
    if (code == m.code) return &m;
  return nullptr;
}

template <typename Writer>
void write_message(Writer& out, const PageModel& m) {
  const Message* msg = find_message(m.message);
  if (!msg) return;
  out.print(msg->error ? F("<div class='msg err' role=alert>") : F("<div class=msg role=status>"));
  String text = msg->text;
  const int at = text.indexOf("%s");
  if (at >= 0) {
    text = text.substring(0, at) +
           (m.messageSymbol.length() ? html_escape(m.messageSymbol) : String("That symbol")) +
           text.substring(at + 2);
  }
  out.print(text);
  out.print(F("</div>"));
}

template <typename Writer>
void write_login_page(Writer& out, const PageModel& m) {
  out.print(PAGE_HEAD_P);
  out.print(F("<h1>Password</h1>"));
  write_message(out, m);
  out.print(F("<form class=wide method=post action=/login>"
              "<label for=pw>Password of this stock ticker</label>"
              "<input id=pw name=password type=password required autofocus maxlength=64 "
              "autocomplete=current-password>"
              "<button>Log in</button></form>"
              "<p class=hint>Forgot it? On the ticker's screen tap the gear, then "
              "&quot;Remove password&quot;.</p>"));
  out.print(PAGE_FOOT_P);
}

template <typename Writer>
void write_option(Writer& out, int value, int selected, const char* text) {
  out.print(F("<option value="));
  out.print(String(value));
  if (value == selected) out.print(F(" selected"));
  out.print(F(">"));
  out.print(text);
  out.print(F("</option>"));
}

template <typename Writer>
void write_row(Writer& out, const String& symbol, float qty) {
  const String s = html_escape(symbol);
  out.print(F("<li data-s='"));
  out.print(s);
  out.print(F("'><div class=top><span class=handle aria-hidden=true title='Drag to reorder'>&#8801;</span><b>"));
  out.print(s);
  out.print(F("</b><span class=q><span class=p></span><small class=c></small></span></div>"
              "<form method=post action=/shares><input type=hidden name=symbol value='"));
  out.print(s);
  out.print(F("'><input name=qty type=number step=any min=0 inputmode=decimal placeholder=Shares "
              "aria-label='Shares of "));
  out.print(s);
  out.print(F("' value='"));
  if (qty > 0.0f) out.print(String(qty, 2));
  out.print(F("'><button class=alt>Set</button>"
              "<button class=alt formaction=/move formnovalidate name=dir value=up aria-label='Move "));
  out.print(s);
  out.print(F(" up'>&uarr;</button>"
              "<button class=alt formaction=/move formnovalidate name=dir value=down aria-label='Move "));
  out.print(s);
  out.print(F(" down'>&darr;</button>"
              "<button formaction=/delete formnovalidate aria-label='Remove "));
  out.print(s);
  out.print(F("'>&times;</button></form></li>"));
}

template <typename Writer>
void write_battery_line(Writer& out, const PageModel& m) {
  if (!m.power.battery) return;
  out.print(m.batteryValid && m.batteryLow ? F("<div id=bat class='msg err'>")
                                           : F("<div id=bat class=hint>"));
  if (!m.batteryValid) {
    out.print(F("Battery: no reading"));
  } else {
    out.print(F("Battery: about "));
    out.print(String(m.batteryPercent));
    out.print(F("%"));
    if (m.batteryLow) out.print(F(" - low, charge it"));
  }
  out.print(F("</div>"));
}

template <typename Writer>
void write_settings_page(Writer& out, const PageModel& m) {
  out.print(PAGE_HEAD_P);
  write_message(out, m);
  if (!m.hasToken) {
    out.print(F("<div class='msg err'>No API token set. Add it under Data settings.</div>"));
  }
  write_battery_line(out, m);

  out.print(F("<h1>Stocks</h1>"
              "<form class=row method=post action=/add>"
              "<input name=symbol placeholder='Symbol, like AMD' aria-label='Symbol to add' "
              "maxlength=12 required list=symbols autocapitalize=characters autocomplete=off>"
              "<button>Add</button></form><p class=hint>"));
  out.print(String((unsigned)m.symbols.size()));
  out.print(F(" of "));
  out.print(String((unsigned)webcheck::kMaxSymbols));
  out.print(F(" stocks. Beyond about 5, some show a letter instead of a logo. "
              "Stocks pinned on the ticker stay on top there.</p>"
              "<p class=hint id=note role=status></p><ul id=list>"));
  if (m.symbols.empty()) {
    out.print(F("<li>No stocks yet. Add one above.</li>"));
  }
  for (size_t i = 0; i < m.symbols.size(); ++i) {
    write_row(out, m.symbols[i], i < m.shares.size() ? m.shares[i] : 0.0f);
  }
  out.print(F("</ul>"));
  out.print(DATALIST_HTML);

  out.print(F("<details><summary>Data settings</summary>"
              "<form class=wide method=post action=/settings>"
              "<label for=ref>Refresh time in seconds (15 to 3600)</label>"
              "<input id=ref name=refresh_s type=number min=15 max=3600 required value='"));
  out.print(String(m.refresh));
  // The stored token is never sent back to the browser; only whether one is set.
  out.print(F("'><label for=key>API token</label>"
              "<input id=key name=api_key type=password autocomplete=new-password placeholder='"));
  if (m.hasToken) {
    out.print(F("set, ends in "));
    out.print(html_escape(m.tokenTail));
  } else {
    out.print(F("paste your token here"));
  }
  out.print(F("'><p class=hint>Leave empty to keep the token. Enter - to clear it.</p>"
              "<button>Save data settings</button></form></details>"));

  out.print(F("<details><summary>Battery and screen</summary>"
              "<form class=wide method=post action=/power>"
              "<label class=check><input type=checkbox name=bat value=1"));
  if (m.power.battery) out.print(F(" checked"));
  out.print(F("> Battery monitor</label>"
              "<p class=hint>Needs the sense wire, see docs/battery-sense.md.</p>"
              "<label for=ds>Dim the screen when not touched</label><select id=ds name=dim_s>"));
  write_option(out, -1, m.power.dimAfter, "Default: 1 min on battery, else never");
  write_option(out, 0, m.power.dimAfter, "Never");
  write_option(out, 30, m.power.dimAfter, "After 30 seconds");
  write_option(out, 60, m.power.dimAfter, "After 1 minute");
  write_option(out, 300, m.power.dimAfter, "After 5 minutes");
  write_option(out, 900, m.power.dimAfter, "After 15 minutes");
  out.print(F("</select><label for=dl>Brightness when dimmed</label><select id=dl name=dim_level>"));
  write_option(out, 0, m.power.dimLevel, "Screen off");
  write_option(out, 5, m.power.dimLevel, "5%");
  write_option(out, 10, m.power.dimLevel, "10%");
  write_option(out, 25, m.power.dimLevel, "25%");
  write_option(out, 50, m.power.dimLevel, "50%");
  out.print(F("</select><label for=cv>Calibration: battery volts you measure now</label>"
              "<input id=cv name=cal_v inputmode=decimal placeholder='like 3.95'>"
              "<p class=hint>"));
  if (m.power.battery && m.batteryValid) {
    out.print(F("The ticker reads about "));
    out.print(String(m.batteryMv / 1000.0f, 2));
    out.print(F(" V. "));
  }
  out.print(F("Leave empty to keep the calibration. Enter 0 to reset it. "
              "The percent is an estimate, and reads high while charging.</p>"
              "<button>Save battery and screen</button></form></details>"));

  out.print(F("<details><summary>Password: "));
  out.print(m.passwordSet ? F("on") : F("off"));
  out.print(F("</summary><form class=wide method=post action=/password>"));
  if (m.passwordSet) {
    out.print(F("<label for=p0>Current password</label>"
                "<input id=p0 name=current type=password maxlength=64 required "
                "autocomplete=current-password>"));
  }
  out.print(F("<label for=p1>New password (4 to 64 characters)</label>"
              "<input id=p1 name=new type=password minlength=4 maxlength=64 "
              "autocomplete=new-password>"
              "<label for=p2>New password again</label>"
              "<input id=p2 name=repeat type=password minlength=4 maxlength=64 "
              "autocomplete=new-password><button name=action value=set>"));
  out.print(m.passwordSet ? F("Change password") : F("Set password"));
  out.print(F("</button>"));
  if (m.passwordSet) {
    out.print(F("<button class=alt name=action value=remove formnovalidate>Remove password</button>"));
  }
  out.print(F("</form><p class=hint>This page is plain HTTP on your home network: the password "
              "keeps others out of the page, but is not encrypted on the way. If you forget it, "
              "remove it on the ticker's screen.</p>"));
  if (m.passwordSet) {
    out.print(F("<form class=wide method=post action=/logout><button class=alt>Log out</button></form>"));
  }
  out.print(F("</details>"));
  out.print(SCRIPT_P);
  out.print(PAGE_FOOT_P);
}

}  // namespace web_admin_page

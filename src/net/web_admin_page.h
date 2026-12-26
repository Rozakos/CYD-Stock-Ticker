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
  std::vector<uint8_t> pinned;  // pinned to the top on the ticker's screen
  String        message;        // message code from the last form
  String        messageSymbol;  // already checked with valid_symbol
  int           undoIndex = -1; // where the removed stock can go back, -1 = no undo
};

inline void load_model(PageModel& m, const SettingsStore& settings) {
  m.symbols = settings.symbols();
  m.shares.clear();
  m.pinned.clear();
  for (const auto& s : m.symbols) {
    m.shares.push_back(settings.shares(s));
    m.pinned.push_back(settings.isFavourite(s) ? 1 : 0);
  }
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
  ":root{--bg:#f4f5f7;--card:#fff;--line:#d5d8de;--text:#1c2128;--muted:#505a66;"
  "--action:#a5211e;--up:#0f6b34;--dn:#a8201a;--warn:#7a4d00;--okbg:#e6f4ea;--errbg:#fdecea;"
  "--warnbg:#fff3d6;--focus:#1558d6}"
  "@media(prefers-color-scheme:dark){:root{--bg:#0d1117;--card:#161b22;"
  "--line:#3d444e;--text:#e6edf3;--muted:#a2acb8;--up:#4ade80;--dn:#ff8a84;--warn:#fbbf24;"
  "--okbg:#10281a;--errbg:#331313;--warnbg:#2e2305;--focus:#79a8ff}}"
  "*{box-sizing:border-box}[hidden]{display:none!important}"
  "body{font:16px/1.35 system-ui,-apple-system,sans-serif;max-width:560px;margin:0 auto;"
  "padding:10px 12px;background:var(--bg);color:var(--text)}"
  ".brand{background:#fff;border:1px solid var(--line);border-radius:10px;padding:6px;"
  "max-width:230px;margin:0 auto}.brand img{display:block;width:100%;height:auto}"
  "h1{font-size:18px;margin:12px 0 8px}"
  "input,select,button{font:inherit;min-height:44px;padding:8px 10px;border-radius:8px;"
  "border:1px solid var(--line);background:var(--card);color:var(--text);min-width:44px}"
  "button{cursor:pointer;font-weight:600}"
  "button.main{background:var(--action);border-color:var(--action);color:#fff}"
  ":focus-visible{outline:3px solid var(--focus);outline-offset:1px}"
  ".status{display:flex;flex-wrap:wrap;gap:6px 10px;justify-content:center;align-items:center;"
  "margin:8px 0 0;font-size:14px;color:var(--muted)}"
  ".chip{border:1px solid var(--line);border-radius:20px;padding:2px 10px;background:var(--card);"
  "color:var(--text)}.chip.low{color:var(--dn);border-color:var(--dn)}"
  "#warn,.msg{padding:10px 12px;border-radius:8px;margin:8px 0;border:1px solid var(--up);"
  "background:var(--okbg)}.msg.err{border-color:var(--dn);background:var(--errbg)}"
  "#warn{border-color:var(--warn);background:var(--warnbg)}"
  ".msg{display:flex;gap:10px;align-items:center;justify-content:space-between}"
  ".msg form{border:0;padding:0;margin:0}#tot.old *{color:var(--muted)}"
  "#tot{text-align:center;margin:8px 0 0}#tot b{font-size:22px}"
  ".row{display:flex;gap:8px}.row input{flex:1;width:0;text-transform:uppercase}"
  "input::placeholder{text-transform:none}"
  ".hint{font-size:13px;color:var(--muted);margin:6px 0}"
  "ul{list-style:none;padding:0;margin:0}"
  "li,.card{background:var(--card);border:1px solid var(--line);border-radius:10px;"
  "margin-bottom:6px;scroll-margin-top:10px}"
  "li{position:relative;padding:0 8px}li.drag{border-color:var(--action);box-shadow:0 4px 14px #0006}"
  "li.empty,li.gone{padding:8px 10px}li.gone .msg{margin:0}"
  ".top{display:flex;align-items:center;gap:8px;min-height:52px;padding:3px 56px 3px 0}"
  ".name{min-width:0;overflow-wrap:anywhere}.name b{font-size:17px}"
  ".name small,.q small{display:block;font-size:12px;color:var(--muted)}"
  ".q{margin-left:auto;text-align:right;white-space:nowrap;font-variant-numeric:tabular-nums}"
  ".p{display:block;font-weight:600}.c{font-size:14px}.up{color:var(--up)}.dn{color:var(--dn)}"
  ".old .p,.old .c,.old .x{color:var(--muted);font-style:italic}"
  ".handle{display:none;width:32px;height:52px;margin-left:-6px;align-items:center;"
  "justify-content:center;cursor:grab;touch-action:none;user-select:none;"
  "-webkit-user-select:none;color:var(--muted);font-size:22px;flex:none}.js .handle{display:flex}"
  "li>details>summary{position:absolute;top:4px;right:4px;width:52px;height:44px;list-style:none;"
  "display:flex;align-items:center;justify-content:center;cursor:pointer;font-size:14px;"
  "border:1px solid var(--line);border-radius:8px}"
  "li>details>summary::-webkit-details-marker{display:none}"
  "li>details[open]>summary{background:var(--bg);font-weight:700}"
  "li form{display:flex;flex-wrap:wrap;gap:6px;padding:6px 0 8px;border-top:1px solid var(--line)}"
  "li form label{width:100%;font-size:13px;color:var(--muted)}"
  "li form input[name=qty]{width:0;flex:1}li form .rm{margin-left:auto}"
  "li:first-child [value=up],li:last-child [value=down]{opacity:.35}"
  ".card>summary{padding:8px 12px;min-height:52px;cursor:pointer}"
  ".card>summary small{display:block;margin-left:18px;font-size:13px;color:var(--muted)}"
  ".card>div{padding:0 12px 12px}"
  ".card label{display:block;margin:10px 0 4px;font-size:14px;color:var(--muted)}"
  ".card input:not([type=checkbox]),.card select,.card button{width:100%}"
  ".card button{margin-top:12px}"
  ".card label.check{display:flex;gap:10px;align-items:center;min-height:44px;color:var(--text);"
  "font-size:16px;margin:0}label.check input{width:24px;height:24px;min-height:0;min-width:0;margin:0}"
  ".pw{display:flex;gap:6px}.pw input{flex:1}.card .pw button{width:64px;margin:0}"
  "footer{margin-top:20px;border-top:1px solid var(--line);padding-top:8px;"
  "text-align:center;font-size:13px;color:var(--muted)}"
  "footer a{color:inherit;display:inline-block;padding:13px 8px}"
  "@media(min-width:900px){body{max-width:980px}.cols{display:grid;"
  "grid-template-columns:minmax(0,1fr) 360px;gap:20px;align-items:start}}"
  "@media(prefers-reduced-motion:reduce){*{transition:none!important;animation:none!important;"
  "scroll-behavior:auto!important}}"
  "</style></head><body>"
  "<header class=brand><img src='/logo.png?v=1' width=455 height=116 "
  "alt='Rozakos Industries - Build your ideas'></header><main>";

inline const char PAGE_FOOT_P[] PROGMEM =
  "</main><footer><div>Stock Ticker &middot; &copy; Rozakos Industries</div>"
  "<a href='mailto:info@rozakos.com'>info@rozakos.com</a>"
  "<a href='tel:+306975590339'>+30 697 559 0339</a>"
  "</footer></body></html>";

// Show buttons for password fields. Also used by the login page.
inline const char SHOW_SCRIPT_P[] PROGMEM =
  "<script>[].forEach.call(document.querySelectorAll('input[type=password]'),function(i){"
  "var w=document.createElement('span'),b=document.createElement('button');"
  "w.className='pw';i.parentNode.insertBefore(w,i);w.appendChild(i);b.type='button';"
  "b.textContent='Show';b.setAttribute('aria-pressed','false');"
  "b.setAttribute('aria-label','Show '+(i.getAttribute('data-l')||'password'));"
  "b.onclick=function(){var s=i.type==='password';i.type=s?'text':'password';"
  "b.textContent=s?'Hide':'Show';b.setAttribute('aria-pressed',s)};w.appendChild(b)})</script>";

// Live prices, status line, holdings, drag to reorder and in-place up/down.
// All forms work without this. Data goes into the page with textContent only.
// A total is only shown when every held symbol trades in US dollars by its
// name (US ticker, A/B share class or -USD pair): the data has no currency.
inline const char SCRIPT_P[] PROGMEM =
  "<script>(function(){"
  "function $(i){return document.getElementById(i)}"
  "var list=$('list'),note=$('note'),mk=$('mk'),upd=$('upd'),bat=$('bat'),warn=$('warn'),"
  "tot=$('tot'),last=0,got=0,d=null,off=0,timer,busy;"
  "document.documentElement.className='js';"
  "function rows(){return [].slice.call(list.querySelectorAll('li[data-s]'))}"
  "function order(){return rows().map(function(r){return r.dataset.s})}"
  "function usd(s){return /^([A-Z]{1,5}([.-][AB])?|[A-Z0-9]{2,8}-USD)$/.test(s)}"
  "function num(v){return v.toLocaleString('en-US',{minimumFractionDigits:2,maximumFractionDigits:2})}"
  "function pct(v){return (v>=0?'\\u25b2 +':'\\u25bc ')+v.toFixed(2)+'%'}"
  "function ago(s){return s<60?s+' s':s<3600?Math.floor(s/60)+' min':Math.floor(s/3600)+' h'}"
  "function set(e,t){if(e.textContent!==t)e.textContent=t}"
  "function paint(){var q={},sum=0,prev=0,held=0,bad='';d.quotes.forEach(function(x){q[x.symbol]=x});"
  "rows().forEach(function(r){var s=r.dataset.s,x=q[s],n=Number(r.dataset.n)||0,"
  "have=x&&x.price!=null,e=have&&x.ext_price!=null,c=r.querySelector('.c'),h=r.querySelector('.h');"
  "set(r.querySelector('.p'),have?num(x.price):'no data');"
  "set(c,have&&x.change_pct!=null?pct(x.change_pct):'');"
  "c.className='c '+(have&&x.change_pct<0?'dn':'up');"
  "set(r.querySelector('.x'),e?(d.market_state==='PRE'?'pre ':'after ')+num(x.ext_price)+"
  "(x.ext_change_pct!=null?' '+pct(x.ext_change_pct):''):'');"
  "if(h){var v=have?n*(e?x.ext_price:x.price):0;"
  "set(h,n+' sh'+(have?' \\u00b7 '+(usd(s)?'$':'')+num(v):''));held++;"
  "if(!usd(s))bad=bad||'currency of '+s+' unknown';else if(!have)bad=bad||'no price for '+s;"
  "else{sum+=v;prev+=n*x.price/(1+(x.change_pct||0)/100)}}});"
  "tot.hidden=!held;if(held){tot.textContent='';"
  "if(bad){set(tot,'No total: '+bad+'.');tot.className='hint'}else{"
  "var day=prev?(sum-prev)/prev*100:0,b=document.createElement('b'),k=document.createElement('span');"
  "b.textContent='$'+num(sum);k.textContent=' '+pct(day)+' today';k.className=day<0?'dn':'up';"
  "tot.append('Your stocks ',b,k);tot.className=''}}"
  "var m={PRE:'Pre-market',REGULAR:'Market open',POST:'After hours',CLOSED:'Market closed'}"
  "[d.market_state];mk.hidden=!m;set(mk,m||'');"
  "var y=d.battery;bat.hidden=!y;if(y){set(bat,y.percent==null?'Battery: no reading':"
  "'Battery ~'+y.percent+'%'+(y.low?' low':''));bat.className=y.low?'chip low':'chip'}}"
  "function status(){var a=d&&d.age!=null?d.age+Math.round((Date.now()-got)/1000):null,w='';"
  "var old=off||(a!=null&&a>2*d.refresh_s+5),why=d&&d.problem?' ('+d.problem+')':'';"
  "if(off)w='No connection to the ticker.'+(a!=null?' These prices are '+ago(a)+' old.':'');"
  "else if(d&&d.age==null)w='No prices yet'+why+'.';"
  "else if(old)w='Old prices: last update '+ago(a)+' ago'+why+'.';"
  "warn.hidden=!w;set(warn,w);set(upd,!w&&a!=null?'Updated '+ago(a)+' ago':'');"
  "list.classList.toggle('old',!!old);tot.classList.toggle('old',!!old);"
  "mk.hidden=!!old||!mk.textContent;if(off)bat.hidden=true;else if(d)bat.hidden=!d.battery}"
  "function poll(){if(busy||document.hidden)return;busy=1;last=Date.now();"
  "var c=window.AbortController&&new AbortController(),t=c&&setTimeout(function(){c.abort()},8000);"
  "fetch('/api/state',{cache:'no-store',signal:c&&c.signal})"
  ".then(function(r){if(!r.ok)throw 0;return r.json()})"
  ".then(function(j){d=j;got=Date.now();off=0;paint()})"
  ".catch(function(){off=1})"
  ".then(function(){clearTimeout(t);busy=0;status();plan()})}"
  "function plan(){clearTimeout(timer);if(document.hidden)return;"
  "timer=setTimeout(poll,Math.max(0,last+15000-Date.now()))}"
  "document.addEventListener('visibilitychange',plan);plan();setInterval(function(){if(d||off)status()},1000);"
  "var saving,again;"
  "function save(){if(saving){again=1;return}saving=1;set(note,'Saving order...');"
  "fetch('/api/settings',{method:'POST',headers:{'Content-Type':'application/json'},"
  "body:JSON.stringify({symbols:order()})}).then(function(r){"
  "if(!r.ok)throw 0;set(note,'Order saved.')})"
  ".catch(function(){set(note,'Order not saved. Reloading...');"
  "setTimeout(function(){location.reload()},1500)})"
  ".then(function(){saving=0;if(again){again=0;save()}})}"
  "list.addEventListener('click',function(e){var b=e.target.closest('button[name=dir]');"
  "if(!b)return;e.preventDefault();var r=rows(),li=b.closest('li'),"
  "o=r[r.indexOf(li)+(b.value==='up'?-1:1)];if(!o)return;"
  "list.insertBefore(li,b.value==='up'?o:o.nextSibling);b.focus();save()});"
  "var item,before,y,raf;"
  "function place(){var r=rows().filter(function(n){return n!==item}),i=0;"
  "while(i<r.length){var box=r[i].getBoundingClientRect();"
  "if(y<box.top+box.height/2)break;i++}"
  "var ref=r[i]||null;if(item.nextElementSibling!==ref)list.insertBefore(item,ref)}"
  "function scroll(){if(!item)return;var v=y<60?-8:y>innerHeight-60?8:0;"
  "if(v){scrollBy(0,v);place()}raf=requestAnimationFrame(scroll)}"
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


// where: a = add form, r = the stock's row, u = the removed row, d = data card,
// p = battery and screen card, w = password card.
struct Message {
  const char* code;
  char        where;
  bool        error;
  const char* text;   // %s is replaced by the symbol
};

inline const Message* find_message(const String& code) {
  static const Message all[] = {
    {"added",     'a', false, "%s added."},
    {"restored",  'r', false, "%s is back."},
    {"removed",   'u', false, "%s removed."},
    {"moved",     'r', false, "%s moved."},
    {"shares",    'r', false, "Shares of %s saved."},
    {"saved",     'd', false, "Settings saved."},
    {"powersaved",'p', false, "Settings saved."},
    {"pwset",     'w', false, "Password set."},
    {"pwremoved", 'w', false, "Password removed."},
    {"badsym",    'a', true,  "That is not a valid symbol. Use letters, digits, . - or ^, up to 12 characters."},
    {"dup",       'a', true,  "%s is already in your list."},
    {"full",      'a', true,  "The list is full (16 stocks). Remove one before you add another."},
    {"badrefresh",'d', true,  "Not saved. Refresh time must be a whole number of seconds from 15 to 3600."},
    {"badqty",    'r', true,  "Shares of %s not saved. Enter a number, or leave it empty for none."},
    {"badpower",  'p', true,  "Not saved. Please choose values from the lists."},
    {"calbad",    'p', true,  "Saved, but not the calibration. Enter the voltage you measured, like 3.95. It must be close to the reading."},
    {"calnone",   'p', true,  "Saved, but not the calibration: there is no battery reading yet. Check the wire, wait a few seconds and try again."},
    {"pwshort",   'w', true,  "Password not saved. Use 4 to 64 characters."},
    {"pwmatch",   'w', true,  "Password not saved. The two new passwords are not the same."},
    {"pwwrong",   'w', true,  "Wrong password."},
    {"locked",    'w', true,  "Too many wrong tries. Wait 30 seconds."},
  };
  for (const auto& m : all)
    if (code == m.code) return &m;
  return nullptr;
}

inline int index_of(const PageModel& m, const String& symbol) {
  for (size_t i = 0; i < m.symbols.size(); ++i)
    if (m.symbols[i] == symbol) return (int)i;
  return -1;
}

// Where the message of the last form belongs on this page, 0 if there is none.
// A row message whose stock is gone moves to the add form.
inline char message_place(const PageModel& m) {
  const Message* msg = find_message(m.message);
  if (!msg) return 0;
  if (msg->where == 'r' && index_of(m, m.messageSymbol) < 0) return 'a';
  return msg->where;
}

template <typename Writer>
void write_message(Writer& out, const PageModel& m) {
  const Message* msg = find_message(m.message);
  if (!msg) return;
  out.print(msg->error ? F("<div class='msg err' role=alert data-m><span>")
                       : F("<div class=msg role=status data-m><span>"));
  String text = msg->text;
  const int at = text.indexOf("%s");
  if (at >= 0) {
    text = text.substring(0, at) +
           (m.messageSymbol.length() ? html_escape(m.messageSymbol) : String("That stock")) +
           text.substring(at + 2);
  }
  out.print(text);
  out.print(F("</span>"));
  if (msg->where == 'u' && m.undoIndex >= 0) {
    out.print(F("<form method=post action=/undo><button>Undo</button></form>"));
  }
  out.print(F("</div>"));
}

template <typename Writer>
void write_login_page(Writer& out, const PageModel& m) {
  out.print(PAGE_HEAD_P);
  out.print(F("<h1>Password</h1>"));
  write_message(out, m);
  out.print(F("<form class=card method=post action=/login><div>"
              "<input type=text name=username value=stock-ticker autocomplete=username hidden>"
              "<label for=pw>Password of this stock ticker</label>"
              "<input id=pw name=password type=password required autofocus maxlength=64 "
              "autocomplete=current-password>"
              "<button class=main>Log in</button></div></form>"
              "<p class=hint>Forgot it? On the ticker's screen tap the gear, then "
              "&quot;Remove password&quot;.</p>"));
  out.print(SHOW_SCRIPT_P);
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
void write_row(Writer& out, const PageModel& m, size_t i) {
  const String s = html_escape(m.symbols[i]);
  const float qty = i < m.shares.size() ? m.shares[i] : 0.0f;
  const bool here = message_place(m) == 'r' && m.messageSymbol == m.symbols[i];
  out.print(F("<li id='s-"));
  out.print(s);
  out.print(F("' data-s='"));
  out.print(s);
  if (qty > 0.0f) {
    out.print(F("' data-n='"));
    out.print(String(qty, 2));
  }
  out.print(F("'><div class=top><span class=handle aria-hidden=true title='Drag to reorder'>&#8801;</span>"
              "<span class=name><b>"));
  out.print(s);
  out.print(F("</b>"));
  if (qty > 0.0f) {
    out.print(F("<small class=h>"));
    out.print(String(qty, 2));
    out.print(F(" sh</small>"));
  }
  out.print(F("</span><span class=q><span class=p></span><span class=c></span>"
              "<small class=x></small></span></div>"));
  if (here) write_message(out, m);
  out.print(here ? F("<details open>") : F("<details>"));
  out.print(F("<summary aria-label='Edit "));
  out.print(s);
  out.print(F("'>Edit</summary><form method=post action=/shares>"
              "<input type=hidden name=symbol value='"));
  out.print(s);
  out.print(F("'><label for='q"));
  out.print(s);
  out.print(F("'>Shares you own</label><input id='q"));
  out.print(s);
  out.print(F("' name=qty type=number step=any min=0 inputmode=decimal value='"));
  if (qty > 0.0f) out.print(String(qty, 2));
  out.print(F("'><button>Set</button>"
              "<button formaction=/move formnovalidate name=dir value=up aria-label='Move "));
  out.print(s);
  out.print(F(" up'>&uarr;</button>"
              "<button formaction=/move formnovalidate name=dir value=down aria-label='Move "));
  out.print(s);
  out.print(F(" down'>&darr;</button>"
              "<button class=rm formaction=/delete formnovalidate aria-label='Remove "));
  out.print(s);
  out.print(F("'>Remove</button>"));
  if (i < m.pinned.size() && m.pinned[i]) {
    out.print(F("<label>Pinned on the ticker, so it stays on top of its screen.</label>"));
  }
  out.print(F("</form></details></li>"));
}

template <typename Writer>
void write_card_start(Writer& out, const char* id, bool open, const char* title) {
  out.print(F("<details class=card id="));
  out.print(id);
  if (open) out.print(F(" open"));
  out.print(F("><summary><b>"));
  out.print(title);
  out.print(F("</b><small>"));
}

template <typename Writer>
void write_settings_page(Writer& out, const PageModel& m) {
  const char place = message_place(m);
  out.print(PAGE_HEAD_P);

  // Status line: filled by the script, except the battery.
  out.print(F("<div class=status><span id=mk class=chip hidden></span><span id=upd></span>"
              "<span id=bat"));
  if (!m.power.battery) {
    out.print(F(" hidden></span>"));
  } else if (!m.batteryValid) {
    out.print(F(" class=chip>Battery: no reading</span>"));
  } else {
    out.print(m.batteryLow ? F(" class='chip low'>Battery ~") : F(" class=chip>Battery ~"));
    out.print(String(m.batteryPercent));
    out.print(m.batteryLow ? F("% low</span>") : F("%</span>"));
  }
  out.print(F("</div><div id=warn role=status hidden></div><div id=tot hidden></div>"
              "<noscript><p class=hint>Live prices need JavaScript.</p></noscript>"));
  if (!m.hasToken) {
    out.print(F("<div class='msg err'><span>No API token yet. Add it under Data.</span></div>"));
  }

  out.print(F("<div class=cols><section><h1>Stocks</h1>"
              "<form class=row id=add method=post action=/add>"
              "<input name=symbol placeholder='Symbol, like AMD' aria-label='Symbol to add' "
              "maxlength=12 required list=symbols autocapitalize=characters autocomplete=off>"
              "<button class=main>Add</button></form>"));
  if (place == 'a') write_message(out, m);
  out.print(F("<p class=hint>"));
  out.print(String((unsigned)m.symbols.size()));
  out.print(F(" of "));
  out.print(String((unsigned)webcheck::kMaxSymbols));
  out.print(F(" stocks</p><p class=hint id=note role=status></p><ul id=list>"));
  if (m.symbols.empty()) {
    out.print(F("<li class=empty>No stocks yet. Add one above.</li>"));
  }
  // The "removed" message, with Undo, stands where the row was.
  for (size_t i = 0; i <= m.symbols.size(); ++i) {
    if (place == 'u') {
      const size_t at = m.undoIndex < 0 || (size_t)m.undoIndex > m.symbols.size()
                            ? 0 : (size_t)m.undoIndex;
      if (i == at) {
        out.print(F("<li class=gone id=undo>"));
        write_message(out, m);
        out.print(F("</li>"));
      }
    }
    if (i < m.symbols.size()) write_row(out, m, i);
  }
  out.print(F("</ul>"));
  if (m.symbols.size() > 5) {
    out.print(F("<p class=hint>The ticker has memory for about 5 logos; other stocks show "
                "a letter there.</p>"));
  }
  out.print(DATALIST_HTML);
  out.print(F("</section><section><h1>Settings</h1>"));

  write_card_start(out, "data", place == 'd' || !m.hasToken, "Data");
  out.print(F("Every "));
  out.print(String(m.refresh));
  out.print(m.hasToken ? F(" s &middot; token saved") : F(" s &middot; no token"));
  out.print(F("</small></summary><div>"));
  if (place == 'd') write_message(out, m);
  out.print(F("<form method=post action=/settings>"
              "<label for=ref>Refresh time in seconds (15 to 3600)</label>"
              "<input id=ref name=refresh_s type=number min=15 max=3600 required value='"));
  out.print(String(m.refresh));
  // The stored token is never sent back to the browser; only whether one is set.
  out.print(F("'><label for=key>API token</label>"
              "<input id=key name=api_key type=password data-l='API token' autocomplete=off placeholder='"));
  if (m.hasToken) {
    out.print(F("Saved, ends in "));
    out.print(html_escape(m.tokenTail));
  } else {
    out.print(F("Paste your token"));
  }
  out.print(F("'><p class=hint>Leave empty to keep the token. Enter - to clear it.</p>"
              "<button class=main>Save data</button></form></div></details>"));

  write_card_start(out, "power", place == 'p', "Battery and screen");
  out.print(m.power.battery ? F("Battery monitor on") : F("Battery monitor off"));
  out.print(F(" &middot; dim: "));
  if (m.power.dimAfter < 0) {
    out.print(F("automatic"));
  } else if (m.power.dimAfter == 0) {
    out.print(F("never"));
  } else {
    out.print(F("after "));
    out.print(String(m.power.dimAfter < 60 ? m.power.dimAfter : m.power.dimAfter / 60));
    out.print(m.power.dimAfter < 60 ? F(" s") : F(" min"));
  }
  out.print(F("</small></summary><div>"));
  if (place == 'p') write_message(out, m);
  out.print(F("<form method=post action=/power>"
              "<label class=check><input type=checkbox name=bat value=1"));
  if (m.power.battery) out.print(F(" checked"));
  out.print(F("> Battery monitor</label>"
              "<p class=hint>Only for a ticker with a battery and the extra measuring wire "
              "fitted.</p>"
              "<label for=ds>Dim the screen when not touched</label><select id=ds name=dim_s>"));
  write_option(out, -1, m.power.dimAfter, "Automatic");
  write_option(out, 0, m.power.dimAfter, "Never");
  write_option(out, 30, m.power.dimAfter, "After 30 s");
  write_option(out, 60, m.power.dimAfter, "After 1 min");
  write_option(out, 300, m.power.dimAfter, "After 5 min");
  write_option(out, 900, m.power.dimAfter, "After 15 min");
  out.print(F("</select><p class=hint>Automatic: never, or after 1 minute with the battery "
              "monitor on.</p><label for=dl>Brightness when dimmed</label><select id=dl name=dim_level>"));
  write_option(out, 0, m.power.dimLevel, "Screen off");
  write_option(out, 5, m.power.dimLevel, "5%");
  write_option(out, 10, m.power.dimLevel, "10%");
  write_option(out, 25, m.power.dimLevel, "25%");
  write_option(out, 50, m.power.dimLevel, "50%");
  out.print(F("</select><label for=cv>Calibration: battery volts you measure now</label>"
              "<input id=cv name=cal_v inputmode=decimal placeholder='Like 3.95'>"
              "<p class=hint>"));
  if (m.power.battery && m.batteryValid) {
    out.print(F("The ticker reads about "));
    out.print(String(m.batteryMv / 1000.0f, 2));
    out.print(F(" V. "));
  }
  out.print(F("Leave empty to keep the calibration, 0 resets it. "
              "The percent is an estimate and reads high while charging.</p>"
              "<button class=main>Save battery and screen</button></form></div></details>"));

  write_card_start(out, "pw", place == 'w', "Password");
  out.print(m.passwordSet ? F("On") : F("Off"));
  out.print(F("</small></summary><div>"));
  if (place == 'w') write_message(out, m);
  out.print(F("<form method=post action=/password>"
              "<input type=text name=username value=stock-ticker autocomplete=username hidden>"));
  if (m.passwordSet) {
    out.print(F("<label for=p0>Current password</label>"
                "<input id=p0 name=current type=password data-l='current password' maxlength=64 "
                "required autocomplete=current-password>"));
  }
  out.print(F("<label for=p1>New password (4 to 64 characters)</label>"
              "<input id=p1 name=new type=password data-l='new password' minlength=4 maxlength=64 "
              "autocomplete=new-password>"
              "<label for=p2>New password again</label>"
              "<input id=p2 name=repeat type=password data-l='repeated password' minlength=4 "
              "maxlength=64 autocomplete=new-password><button class=main name=action value=set>"));
  out.print(m.passwordSet ? F("Change password") : F("Set password"));
  out.print(F("</button>"));
  if (m.passwordSet) {
    out.print(F("<button name=action value=remove formnovalidate>Remove password</button>"));
  }
  out.print(F("</form><p class=hint>This page is plain HTTP on your home network: the password "
              "keeps others out of the page, but is not encrypted on the way. If you forget it, "
              "remove it on the ticker's screen.</p>"));
  if (m.passwordSet) {
    out.print(F("<form method=post action=/logout><button>Log out</button></form>"));
  }
  out.print(F("</div></details></section></div>"));
  out.print(SHOW_SCRIPT_P);
  out.print(SCRIPT_P);
  out.print(PAGE_FOOT_P);
}

}  // namespace web_admin_page

#!/usr/bin/env python3
"""End-to-end checks of the web admin handlers against web_mock. Run after
build.sh:  python3 sim/web_mock/check.py"""
import html
import http.client
import json
import os
import pathlib
import shutil
import subprocess
import tempfile
import urllib.parse

BIN = pathlib.Path(__file__).resolve().parent / "build" / "web_mock"
PORT = 8947
HOST = f"127.0.0.1:{PORT}"
failed = []
count = 0


def check(name, ok, detail=""):
    global count
    count += 1
    if not ok:
        failed.append(name)
        print("FAIL", name, detail)


def req(method, path, form=None, js=None, headers=None):
    c = http.client.HTTPConnection("127.0.0.1", PORT, timeout=10)
    h = dict(headers or {})
    body = None
    if form is not None:
        body = urllib.parse.urlencode(form)
        h["Content-Type"] = "application/x-www-form-urlencoded"
    if js is not None:
        body = json.dumps(js)
        h["Content-Type"] = "application/json"
    c.request(method, path, body, h)
    r = c.getresponse()
    out = r.status, {k.lower(): v for k, v in r.getheaders()}, r.read()
    c.close()
    return out


def symbols():
    return json.loads(req("GET", "/api/settings")[2])["symbols"]


def post(path, form, cookie=None, headers=None):
    h = dict(headers or {})
    if cookie:
        h["Cookie"] = cookie
    return req("POST", path, form=form, headers=h)


def message(response):
    """Follows the redirect and returns the page's message text."""
    status, head, _ = response
    if status != 303:
        return f"status {status}"
    page = req("GET", head["location"].split("#")[0])[2].decode()
    at = page.find("data-m><span>")
    if at < 0:
        return ""
    at += len("data-m><span>")
    return html.unescape(page[at:page.find("</span>", at)])


def start(work, seed=None, env=None):
    args = [str(BIN), str(PORT)] + ([seed] if seed else [])
    p = subprocess.Popen(args, cwd=work, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                         env={**os.environ, **(env or {})}, text=True)
    assert p.stdout.readline().strip() == "ready"
    return p


def main():
    work = tempfile.mkdtemp()
    p = start(work)
    try:
        run(work)
    finally:
        p.kill()
        p.wait()

    # A board that already has 18 stocks keeps them.
    shutil.rmtree(work)
    work = tempfile.mkdtemp()
    many = ",".join(f"S{i}" for i in range(18))
    p = start(work, many)
    try:
        check("legacy list kept", len(symbols()) == 18)
        check("legacy cannot add", "full" in message(post("/add", {"symbol": "NEW"})))
        post("/move", {"symbol": "S1", "dir": "up"})
        check("legacy can reorder", symbols()[:2] == ["S1", "S0"])
        r = req("POST", "/api/settings", js={"symbols": symbols()[::-1]})
        check("legacy API reorder", r[0] == 200 and symbols()[0] == "S17")
        r = req("POST", "/api/settings", js={"symbols": symbols()[:-1] + ["NEW"]})
        check("legacy API cannot swap in a new one", r[0] == 400)
        post("/delete", {"symbol": "S5"})
        check("legacy can remove", len(symbols()) == 17)
    finally:
        p.kill()
        p.wait()
        shutil.rmtree(work)
    print(f"{count - len(failed)}/{count} checks passed")
    raise SystemExit(1 if failed else 0)


def run(work):
    stored = lambda: (pathlib.Path(work) / "sim_data" / "settings.json").read_text()

    status, head, body = req("GET", "/settings")
    check("page", status == 200 and body.endswith(b"</html>"))
    check("token never sent", b"demo-token-1234" not in body and b"ends in 1234" in body)
    check("logo", req("GET", "/logo.png")[2][:4] == b"\x89PNG")
    check("favicon", req("GET", "/favicon.png")[2][:4] == b"\x89PNG")
    check("root redirect", req("GET", "/")[0] == 303)

    check("bad symbol", "not a valid symbol" in message(post("/add", {"symbol": "A<B>"})))
    check("empty symbol", "not a valid symbol" in message(post("/add", {"symbol": ""})))
    check("duplicate", "AAPL is already" in message(post("/add", {"symbol": " aapl "})))
    check("added", "^GSPC added" in message(post("/add", {"symbol": "^gspc"})))
    for value in ("5", "abc", "4000", ""):
        check(f"refresh {value!r}", "Refresh time" in
              message(post("/settings", {"refresh_s": value, "api_key": ""})))
    check("refresh saved", "Settings saved" in
          message(post("/settings", {"refresh_s": "45", "api_key": ""})))
    check("blank token kept", '"api_key":"demo-token-1234"' in stored())
    check("bad shares", "Shares of AAPL not saved" in message(post("/shares", {"symbol": "AAPL", "qty": "x"})))
    post("/shares", {"symbol": "NVDA", "qty": "2,5"})
    check("shares", "NVDA=2.50" in stored())

    before = symbols()
    post("/move", {"symbol": "NVDA", "dir": "up"})
    check("move up", symbols().index("NVDA") == before.index("NVDA") - 1)
    r = req("POST", "/api/settings", js={"symbols": symbols()[::-1]})
    check("API reorder", r[0] == 200 and symbols()[0] == "^GSPC")
    check("shares survive reorder", "NVDA=2.50" in stored())
    post("/delete", {"symbol": "^GSPC"})
    check("delete", "^GSPC" not in symbols())

    # Every form comes back to where it was used, and Undo puts a stock back.
    post("/add", {"symbol": "AMD"})
    post("/move", {"symbol": "AMD", "dir": "up"})
    post("/shares", {"symbol": "AMD", "qty": "4"})
    before = symbols()
    at = before.index("AMD")
    r = post("/delete", {"symbol": "AMD"})
    check("remove anchor", r[1]["location"] == "/settings?m=removed&s=AMD#undo")
    page = req("GET", "/settings?m=removed&s=AMD")[2].decode()
    check("undo offered in place", "action=/undo" in page and
          page.index("id=undo") < page.index("id='s-" + before[at + 1]))
    r = post("/undo", {})
    check("undo", symbols() == before and r[1]["location"].endswith("#s-AMD"))
    check("undo keeps shares", "data-n='4.00'" in req("GET", "/settings")[2].decode())
    check("undo only once", "action=/undo" not in req("GET", "/settings?m=removed&s=AMD")[2].decode())
    post("/delete", {"symbol": "AMD"})
    for head_ in ({"Origin": "http://evil.example"}, {"Sec-Fetch-Site": "cross-site"}):
        check(f"cross-site undo {head_}", post("/undo", {}, headers=head_)[0] == 403)
    for path, form, anchor in (("/add", {"symbol": "?"}, "#add"),
                               ("/shares", {"symbol": "AAPL", "qty": "x"}, "#s-AAPL"),
                               ("/settings", {"refresh_s": "1"}, "#data"),
                               ("/power", {}, "#power"),
                               ("/password", {"action": "set", "new": "a"}, "#pw")):
        check(f"anchor {anchor}", post(path, form)[1]["location"].endswith(anchor))
    check("row opens", "<details open>" in req("GET", "/settings?m=shares&s=AAPL")[2].decode())
    state = json.loads(req("GET", "/api/state")[2])
    check("state age", 0 <= state["age"] < 600 and state["refresh_s"] == 45)

    for i in range(20):
        post("/add", {"symbol": f"X{i}"})
    check("limit 16", len(symbols()) == 16)
    post("/delete", {"symbol": "X1"})
    post("/add", {"symbol": "LAST"})
    check("undo cannot pass the limit",
          "full" in post("/undo", {})[1]["location"] and len(symbols()) == 16)
    post("/delete", {"symbol": "LAST"})
    post("/add", {"symbol": "X1"})
    check("full message", "list is full" in message(post("/add", {"symbol": "ZZZ"})))

    # A message code or symbol from the address cannot inject anything.
    page = req("GET", "/settings?m=dup&s=%3Cscript%3Ealert(1)")[2]
    check("no reflected input", b"alert(1)" not in page and b"That stock is already" in page)
    check("unknown code", b"data-m><span>" not in req("GET", "/settings?m=%3Cb%3E")[2])

    # Cross-site posts, with no password set.
    n = len(symbols())
    for head_ in ({"Origin": "http://evil.example"}, {"Origin": "null"},
                  {"Sec-Fetch-Site": "cross-site"}, {"Host": "evil.example"}):
        for path, form in (("/delete", {"symbol": "X1"}),
                           ("/password", {"action": "set", "new": "abcd", "repeat": "abcd"}),
                           ("/power", {"bat": "1"}), ("/settings", {"refresh_s": "99"})):
            check(f"cross-site {path} {head_}", post(path, form, headers=head_)[0] == 403)
        r = req("POST", "/api/settings", js={"refresh_s": 99}, headers=head_)
        check(f"cross-site API {head_}", r[0] == 403)
    check("nothing changed", len(symbols()) == n and '"refresh_s":45' in stored())
    check("own origin ok", post("/settings", {"refresh_s": "60", "api_key": ""},
                                headers={"Origin": "http://" + HOST})[0] == 303)

    health = json.loads(req("GET", "/api/health")[2])
    check("health", health["fw"] == "1.2.0" and health["reset"] == "power on" and
          health["heap"]["free"] > 0 and set(health["stack_left"]) == {"ui", "net", "async_tcp"})

    # Battery and screen.
    check("battery off by default", b"<span id=bat hidden>" in req("GET", "/settings")[2])
    check("state without battery", "battery" not in json.loads(req("GET", "/api/state")[2]))
    check("bad power", "choose values" in message(post("/power", {"dim_s": "x"})))
    post("/power", {"bat": "1", "dim_s": "300", "dim_level": "25"})
    check("power saved", all(s in stored() for s in ('"bat_on":true', '"dim_s":300', '"dim_level":25')))
    check("no reading", b"Battery: no reading" in req("GET", "/settings")[2])
    check("state no reading",
          json.loads(req("GET", "/api/state")[2])["battery"] == {"percent": None, "low": False})
    check("cal without reading", "no battery reading" in
          message(post("/power", {"bat": "1", "cal_v": "3.9"})))

    # Password.
    check("short", "4 to 64" in message(post("/password", {"action": "set", "new": "abc", "repeat": "abc"})))
    check("mismatch", "not the same" in
          message(post("/password", {"action": "set", "new": "abcd", "repeat": "abce"})))
    r = post("/password", {"action": "set", "new": "s3cret-pw", "repeat": "s3cret-pw"})
    cookie_line = r[1].get("set-cookie", "")
    check("cookie flags", "HttpOnly" in cookie_line and "SameSite=Strict" in cookie_line)
    mine = cookie_line.split(";")[0]
    check("password hashed", "s3cret-pw" not in stored() and '"web_pass":"v1$' in stored())

    status, _, body = req("GET", "/settings")
    check("login wall", status == 401 and b"name=password" in body and b"AAPL" not in body)
    status, _, body = req("GET", "/settings", headers={"Cookie": mine})
    check("logged in", status == 200 and b"AAPL" in body and b"s3cret" not in body)
    n = len(symbols())
    for path, form in (("/add", {"symbol": "ZZ"}), ("/delete", {"symbol": "AAPL"}),
                       ("/move", {"symbol": "AAPL", "dir": "down"}),
                       ("/shares", {"symbol": "AAPL", "qty": "9"}),
                       ("/settings", {"refresh_s": "99"}), ("/power", {}),
                       ("/password", {"action": "remove", "current": "s3cret-pw"}), ("/undo", {})):
        r = post(path, form, cookie="cyd_s=" + "0" * 32)
        check(f"locked out {path}", r[0] == 303 and r[1]["location"] == "/settings")
    check("unchanged", len(symbols()) == n and "AAPL=9" not in stored()
          and '"bat_on":true' in stored() and '"web_pass":"v1$' in stored())
    r = req("POST", "/api/settings", js={"refresh_s": 99})
    check("API 401", r[0] == 401 and "password" in json.loads(r[2])["error"])
    r = req("POST", "/api/settings", js={"refresh_s": 30}, headers={"Cookie": mine})
    check("API with cookie", r[0] == 200)
    info = json.loads(req("GET", "/api/device-info")[2])
    check("device-info open", info["fw"] == "1.2.0" and info["password"] is True)
    check("state open", req("GET", "/api/state")[0] == 200)
    check("settings GET open", req("GET", "/api/settings")[0] == 200)
    check("health closed", req("GET", "/api/health")[0] == 401)
    check("health with cookie", req("GET", "/api/health", headers={"Cookie": mine})[0] == 200)

    r = post("/login", {"password": "s3cret-pw"})
    other = r[1].get("set-cookie", "").split(";")[0]
    check("login", r[0] == 303 and req("GET", "/settings", headers={"Cookie": other})[0] == 200)
    post("/logout", {}, cookie=other)
    check("logout", req("GET", "/settings", headers={"Cookie": other})[0] == 401)
    r = post("/password", {"action": "set", "current": "nope", "new": "zzzz", "repeat": "zzzz"}, cookie=mine)
    check("change needs current", "pwwrong" in r[1]["location"])
    for _ in range(5):
        post("/login", {"password": "nope"})
    status, _, body = post("/login", {"password": "s3cret-pw"})
    check("lockout", status == 401 and b"Too many wrong tries" in body)


if __name__ == "__main__":
    main()

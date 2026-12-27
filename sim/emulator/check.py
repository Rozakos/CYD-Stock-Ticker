"""Uses the real firmware in the emulator the way people do, with the real price
server behind it, and checks what comes out. Needs a token in src/secrets.h.

    pio run -e emulator && python3 sim/emulator/check.py
"""
import json, re, sys, time

from emulator import OUT, Board

MORE = "GOOGL AMZN META NFLX AMD BTC-USD ETH-USD SPY QQQ INTC DIS KO".split()
failed = 0


def check(what, ok, detail=""):
    global failed
    failed += not ok
    print("ok    " if ok else "FAILED", what, "" if ok else detail, flush=True)


def healthy(board, when):
    m = board.mem()
    print("      ", when, m, flush=True)
    # A new TLS connection needs ~35 KB in one piece; the web page about 10 KB.
    check(f"{when}: memory", m["free"] > 40_000 and m["largest"] > 30_000 and m["lowest"] > 20_000, m)
    check(f"{when}: stacks", min(m["ui"], m["net"], m.get("async_tcp", 9999)) > 1500, m)


def prices(board):
    status, body = board.get("/api/state")
    quotes = json.loads(body)["quotes"] if status == 200 else []
    return {q["symbol"]: q["price"] for q in quotes if q["fresh"]}


board = Board(web_port=8071)   # so that it can run next to emulator.py
try:
    board.wait_log(r"\[tls\] connected")
    board.wait_log(r"TSLA stored")
    check("4 prices and 4 icons on a new board", len(prices(board)) == 4)
    first = board.shot("list")
    healthy(board, "4 stocks")

    for symbol in MORE:
        status, _ = board.get("/add", f"symbol={symbol}")
        if status != 200:
            check(f"adding {symbol} on the web page", False, status)
    board.wait_log(r"KO stored", 90)
    check("16 prices", len(prices(board)) == 16, prices(board))
    check("16 icons", len(set(re.findall(r"\[icon\] ([A-Z]\S*) stored", board.log))) == 16)
    check("the web page with 16 stocks", board.get("/settings")[0] == 200)
    healthy(board, "16 stocks")

    board.tap(160, 50)
    board.wait_log(r"history 1d: \d+ points")
    time.sleep(2)
    check("a tap on a stock opens its chart", board.shot("chart").tobytes() != first.tobytes())
    healthy(board, "chart open")
    board.tap(293, 23)
    board.tap(303, 11)
    board.shot("settings")

    at = len(board.log)
    board.restart()
    board.wait_log(r"\[tls\] connected", since=at)
    check("the icons are still there after a restart", "[icon] 16 stored" in board.log[at:])
    check("16 prices after the restart", len(prices(board)) == 16)
    healthy(board, "after the restart")
    check("no crash", not re.search(r"Guru Meditation|abort\(\)|Backtrace", board.log))
finally:
    board.stop()
    (OUT / "serial.log").write_text(board.log)

print(f"{failed} FAILED" if failed else "all good", "- pictures and log in", OUT)
sys.exit(failed > 0)

"""Run the shape probe in a real Chrome/CDP page and print the JSON report.

Start Chrome/MirageBrowser with:
    chrome.exe --remote-debugging-port=9222 --user-data-dir=<temp>

Then:
    python tools/oracle/run_chrome.py [http://127.0.0.1:9222]
"""

import json
import pathlib
import sys
import urllib.request

try:
    import websocket  # websocket-client
except ImportError:  # pragma: no cover
    print("pip install websocket-client", file=sys.stderr)
    raise

PROBE = pathlib.Path(__file__).with_name("probe.js").read_text(encoding="utf-8")


class CDP:
    def __init__(self, ws_url):
        self.ws = websocket.create_connection(ws_url, timeout=30)
        self.next_id = 1

    def call(self, method, params=None):
        msg_id = self.next_id
        self.next_id += 1
        self.ws.send(
            json.dumps({"id": msg_id, "method": method, "params": params or {}})
        )
        while True:
            message = json.loads(self.ws.recv())
            if message.get("id") == msg_id:
                if "error" in message:
                    raise RuntimeError(message["error"])
                return message.get("result", {})

    def close(self):
        self.ws.close()


def main():
    base = sys.argv[1] if len(sys.argv) > 1 else "http://127.0.0.1:9222"
    with urllib.request.urlopen(base + "/json", timeout=10) as resp:
        targets = json.load(resp)
    page = next(
        (t for t in targets if t.get("type") == "page" and t.get("webSocketDebuggerUrl")),
        None,
    )
    if not page:
        raise SystemExit("no page target; open a tab first")

    cdp = CDP(page["webSocketDebuggerUrl"])
    try:
        cdp.call("Runtime.enable")
        cdp.call("Page.enable")
        result = cdp.call(
            "Runtime.evaluate",
            {
                "expression": PROBE,
                "returnByValue": True,
                "awaitPromise": True,
                "userGesture": True,
            },
        )
        value = result.get("result", {}).get("value")
        if value is None:
            raise SystemExit(json.dumps(result, ensure_ascii=False, indent=2))
        print(json.dumps(json.loads(value), indent=2, ensure_ascii=False))
    finally:
        cdp.close()


if __name__ == "__main__":
    main()

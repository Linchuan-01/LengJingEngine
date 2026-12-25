"""BOSS 直聘 __zp_stoken__ 生成与职位查询示例。"""

from __future__ import annotations

import base64
import json
from pathlib import Path
from urllib.parse import quote

import requests

import LengJingEngine


class BossZpStokenExample:
    """执行 BOSS 安全脚本生成 __zp_stoken__ 并请求职位列表。"""

    API_URL = "https://www.zhipin.com/wapi/zpgeek/search/joblist.json"
    UA = (
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
        "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/156.0.0.0 Safari/537.36"
    )
    HEADERS = {
        "user-agent": UA,
        "accept": "application/json, text/plain, */*",
        "accept-language": "zh-CN,zh;q=0.9",
        "content-type": "application/x-www-form-urlencoded",
        "origin": "https://www.zhipin.com",
        "referer": "https://www.zhipin.com/web/geek/jobs?query=python&city=101010100",
        "x-requested-with": "XMLHttpRequest",
        "sec-ch-ua": '"Not:A-Brand";v="8", "Chromium";v="156"',
        "sec-ch-ua-mobile": "?0",
        "sec-ch-ua-platform": '"Windows"',
    }
    DATA = {
        "scene": "1",
        "query": "python",
        "city": "101010100",
        "experience": "",
        "degree": "",
        "industry": "",
        "scale": "",
        "salary": "",
        "page": "1",
        "pageSize": "15",
        "expectInfo": "",
        "multiSubway": "",
        "multiBusinessDistrict": "",
        "position": "",
        "jobType": "",
        "stage": "",
        "encryptExpectId": "",
    }

    def __init__(self) -> None:
        canvas_path = Path(__file__).resolve().parent / "assets" / "zp_canvas.png"
        encoded = base64.b64encode(canvas_path.read_bytes()).decode("ascii")
        self.canvas_data_url = "data:image/png;base64," + encoded

    def build_environment(self, security_url: str) -> dict:
        params = security_url.split("?", 1)[1]
        return {
            "location": {
                "href": security_url,
                "origin": "https://www.zhipin.com",
                "protocol": "https:",
                "host": "www.zhipin.com",
                "hostname": "www.zhipin.com",
                "port": "",
                "pathname": "/web/common/security-check.html",
                "search": "?" + params,
                "hash": "",
            },
            "canvas": {"toDataURL": {"png": self.canvas_data_url}},
            "window": {"origin": "https://www.zhipin.com"},
        }

    def solve_token(self, js_code: str, js_url: str, name: str, seed: str, ts: int) -> str:
        security_url = (
            "https://www.zhipin.com/web/common/security-check.html?"
            f"seed={quote(seed)}&name={name}&ts={ts}&callbackUrl=&srcReferer"
        )
        environment = self.build_environment(security_url)
        html_page = (
            "<!DOCTYPE html><html><head></head><body>"
            f'<script src="{js_url}"></script>'
            "</body></html>"
        )
        with LengJingEngine.Runtime(
            fingerprint=environment,
            config={"timezone": "Asia/Shanghai"},
        ) as runtime:
            ctx = runtime.new_context(url=environment["location"]["href"])
            ctx.expose(
                {
                    "baseURL": environment["location"]["href"],
                    "html": html_page,
                    "headers": [],
                    "resources": {js_url: js_code},
                },
                "snapshot",
            )
            ctx.eval("__lengjing__.page.load(__lengjing__.data.snapshot)")
            ctx.eval("try { localStorage.clear(); } catch(e) {}")
            ctx.eval("try { delete window.__lengjing__; } catch(e) {}")
            seed_escaped = json.dumps(seed, ensure_ascii=False)
            token = ctx.eval(
                f"encodeURIComponent((new window.ABC).z({seed_escaped}, {int(ts)}));"
            )
            ctx.close()
        return str(token)

    def request_challenge(self, session: requests.Session) -> dict:
        print("[1] POST joblist API")
        response = session.post(
            self.API_URL,
            headers=self.HEADERS,
            data=self.DATA,
            timeout=15,
        )
        return response.json()

    def run(self) -> None:
        session = requests.Session()
        payload = self.request_challenge(session)
        print(f"    code={payload.get('code')}  message={payload.get('message')}")
        if payload.get("code") != 37:
            print("    未触发 code=37，可能已有有效 cookie，直接输出结果：")
            print(json.dumps(payload, ensure_ascii=False, indent=2))
            return

        zp_data = payload["zpData"]
        seed, name, ts = zp_data["seed"], zp_data["name"], zp_data["ts"]
        print(f"[2] seed={seed} name={name} ts={ts}")

        js_url = f"https://www.zhipin.com/web/common/security-js/{name}.js"
        print(f"[3] 下载 {js_url}")
        js_code = session.get(
            js_url,
            headers={"user-agent": self.UA},
            timeout=15,
        ).text
        print(f"    JS 长度: {len(js_code)}")

        print("[4] LengJingEngine 计算 __zp_stoken__")
        token = self.solve_token(js_code, js_url, name, seed, ts)
        print(f"    token={token}")

        print("[5] 携带 __zp_stoken__ 重新请求")
        session.cookies.set("__zp_stoken__", token)
        response = session.post(
            self.API_URL,
            headers=self.HEADERS,
            data=self.DATA,
            timeout=15,
        )
        result = response.json()
        print(f"    code={result.get('code')}  message={result.get('message')}")
        print("response body:")
        print(json.dumps(result, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    BossZpStokenExample().run()

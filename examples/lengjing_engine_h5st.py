"""京东主站 h5st 生成与查询接口示例（对齐当前线上安全脚本）。"""

from __future__ import annotations

import hashlib
import json
import random
import time
from datetime import datetime
from pathlib import Path

import requests
from curl_cffi import requests as creq

import LengJingEngine


class JdH5stExample:
    """在 real_network 模式下执行当前 JD 安全脚本并请求查询接口。"""

    UA = (
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
        "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/156.0.0.0 Safari/537.36"
    )
    SECURITY_BASE = "https://storage.360buyimg.com/webcontainer/js_security_v3_0.1.4.js"
    ENVIRONMENT = {
        "navigator": {
            "userAgent": UA,
            "language": "zh-CN",
            "languages": ["zh-CN"],
            "platform": "Win32",
            "hardwareConcurrency": 8,
        },
        "location": {
            "href": "https://www.jd.com/",
            "origin": "https://www.jd.com",
            "protocol": "https:",
            "host": "www.jd.com",
            "hostname": "www.jd.com",
            "port": "",
            "pathname": "/",
            "search": "",
            "hash": "",
        },
    }
    QUERY_BODY = json.dumps(
        {
            "qryParam": [
                {"type": "advertGroup", "mapTo": "advertInfos", "id": "04079308"}
            ],
            "pageId": "",
            "activityId": "",
            "reqSrc": "mainActivity",
            "platform": 0,
            "siteClientVersion": "",
            "applyKey": "jd_mall_pc_home",
            "sourceCode": "pcDt",
        },
        separators=(",", ":"),
    )
    LABELS_READY_JS = (
        "!!(window.__JDWEBSIGNHELPER_$DATA__ && "
        "window.__JDWEBSIGNHELPER_$DATA__['main.sign#__data'] && "
        "window.__JDWEBSIGNHELPER_$DATA__['main.sign#__data'].labels && "
        "window.__JDWEBSIGNHELPER_$DATA__['main.sign#__data'].labels.length)"
    )

    def __init__(self) -> None:
        self.assets_dir = Path(__file__).resolve().parent / "assets"
        self.security_url = self.SECURITY_BASE + "?v=20240117"
        self.sign_obj = {
            "appid": "www-jd-com",
            "functionId": "qryCompositeMaterials",
            "client": "wh5",
            "body": hashlib.sha256(self.QUERY_BODY.encode("utf-8")).hexdigest(),
        }

    def load_security_script(self) -> str:
        try:
            return requests.get(self.security_url, timeout=20).text
        except Exception:
            return (self.assets_dir / "js_security_v3_0.1.4.js").read_text(encoding="utf-8")

    def pump(self, ctx, rounds=120, step=20, pause=0.01, until=None) -> bool:
        for _ in range(rounds):
            ctx.advance(step)
            time.sleep(pause)
            if until is not None and ctx.eval(until):
                return True
        return False

    def generate_h5st(self) -> str:
        security_js = self.load_security_script()
        call_js = "JSON.stringify(window.__signer._$sdnmd(%s))" % json.dumps(self.sign_obj)
        h5st = ""
        with LengJingEngine.Runtime(
            fingerprint=self.ENVIRONMENT,
            config={"real_network": True, "timezone": "Asia/Shanghai"},
        ) as runtime:
            ctx = runtime.new_context(url=self.ENVIRONMENT["location"]["href"])
            ctx.eval(security_js, name=self.security_url)
            self.pump(ctx, until=self.LABELS_READY_JS)
            ctx.eval("window.__signer = new window.ParamsSign({appId: 'b5216'});")
            for _ in range(6):
                out = json.loads(ctx.eval(call_js))
                h5st = out.get("h5st", "")
                self.pump(ctx, rounds=40)
                if h5st and ";tk03" in h5st:
                    break
            ctx.close()
        if not h5st:
            raise RuntimeError("h5st generation failed")
        return h5st

    def request_api(self, h5st: str) -> None:
        headers = {
            "accept": "text/plain, */*",
            "accept-language": "zh-CN,zh;q=0.9",
            "referer": "https://www.jd.com/",
            "user-agent": self.UA,
            "sec-ch-ua": '"Not:A-Brand";v="8", "Chromium";v="156"',
            "sec-ch-ua-mobile": "?0",
            "sec-ch-ua-platform": '"Windows"',
        }
        time.sleep(1.5)
        for attempt in range(4):
            ts = int(time.time() * 1000)
            uuid = str(ts) + "".join(str(random.randint(0, 9)) for _ in range(9))
            params = {
                "h5st": h5st,
                "uuid": uuid,
                "body": self.QUERY_BODY,
                "functionId": "qryCompositeMaterials",
                "appid": "www-jd-com",
                "client": "wh5",
                "callback": "jsonpResearch",
                "_": str(ts),
            }
            response = creq.Session(impersonate="chrome131").get(
                "https://api.m.jd.com/api",
                headers=headers,
                params=params,
                timeout=20,
            )
            body = response.content.decode("utf-8", errors="replace")
            print("HTTP status:", response.status_code)
            if response.status_code == 200 and body:
                print("response body:")
                print(body)
                return
            if body:
                print("response body:")
                print(body)
            if attempt < 3:
                time.sleep(2.0)
        raise RuntimeError("qryCompositeMaterials request failed")

    def run(self) -> None:
        h5st = self.generate_h5st()
        print("h5st:", h5st)
        print("h5st_len:", len(h5st))
        self.request_api(h5st)


if __name__ == "__main__":
    JdH5stExample().run()

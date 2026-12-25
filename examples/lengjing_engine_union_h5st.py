"""京东联盟 unionSearchRecommend 接口 h5st 生成与请求示例。"""

from __future__ import annotations

import json
import random
import time
import urllib.parse

import requests
from curl_cffi import requests as creq

import LengJingEngine


class UnionH5stExample:
    """在 real_network 模式下执行 Union 安全脚本并请求推荐商品接口。"""

    UA = (
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
        "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/156.0.0.0 Safari/537.36"
    )
    SECURITY_URL = "https://storage.360buyimg.com/webcontainer/js_security_v3_0.1.5.js"
    API_URL = "https://api.m.jd.com/api"
    FUNCTION_ID = "unionSearchRecommend"
    APP_ID = "586ae"
    APPID = "unionpc"
    ENVIRONMENT = {
        "navigator": {
            "userAgent": UA,
            "language": "zh-CN",
            "languages": ["zh-CN"],
            "platform": "Win32",
            "hardwareConcurrency": 8,
        },
        "location": {
            "href": "https://union.jd.com/proManager/index",
            "origin": "https://union.jd.com",
            "protocol": "https:",
            "host": "union.jd.com",
            "hostname": "union.jd.com",
            "port": "",
            "pathname": "/proManager/index",
            "search": "",
            "hash": "",
        },
    }
    BODY = {
        "funName": "getSkuByMaterialId",
        "page": {"pageNo": 1, "pageSize": 60},
        "param": {
            "materialId": 13884,
            "requestScene": 0,
            "requestExtFields": ["shopInfo", "orientations"],
        },
        "clientPageId": "jingfen_pc",
    }
    LABELS_READY_JS = (
        "!!(window.__JDWEBSIGNHELPER_$DATA__ && "
        "window.__JDWEBSIGNHELPER_$DATA__['main.sign#__data'] && "
        "window.__JDWEBSIGNHELPER_$DATA__['main.sign#__data'].labels && "
        "window.__JDWEBSIGNHELPER_$DATA__['main.sign#__data'].labels.length)"
    )
    H5ST_READY_JS = "!!(window.__sr && window.__sr.h5st)"

    def __init__(self) -> None:
        self.body_str = json.dumps(self.BODY, separators=(",", ":"), ensure_ascii=False)

    def pump(self, ctx, rounds=120, step=20, pause=0.01, until=None):
        for _ in range(rounds):
            ctx.advance(step)
            time.sleep(pause)
            if until is not None and ctx.eval(until):
                return True
        return False

    def generate_h5st(self, ctx) -> str:
        sign_js = (
            "window.__sr=null;"
            "window.__signer.sign({functionId:%s,appid:%s,body:%s})"
            ".then(function(r){window.__sr=r;})"
            ".catch(function(e){window.__sr={err:String(e)};});"
            % (
                json.dumps(self.FUNCTION_ID),
                json.dumps(self.APPID),
                json.dumps(self.body_str),
            )
        )
        ctx.eval(sign_js)
        self.pump(ctx, until=self.H5ST_READY_JS)
        ctx.eval(sign_js)
        self.pump(ctx, until=self.H5ST_READY_JS)
        result = json.loads(ctx.eval("JSON.stringify(window.__sr||null)"))
        if not result or not result.get("h5st"):
            raise RuntimeError("h5st generation failed")
        return result["h5st"]

    def build_h5st(self) -> str:
        security_js = requests.get(self.SECURITY_URL, timeout=30).text
        with LengJingEngine.Runtime(
            fingerprint=self.ENVIRONMENT,
            config={"real_network": True, "timezone": "Asia/Shanghai"},
        ) as runtime:
            ctx = runtime.new_context(url=self.ENVIRONMENT["location"]["href"])
            ctx.eval(security_js, name=self.SECURITY_URL)
            self.pump(ctx, until=self.LABELS_READY_JS)
            ctx.eval("window.__signer = new window.ParamsSign({appId:'586ae'});")
            h5st = self.generate_h5st(ctx)
            ctx.close()
        return h5st

    def request_api(self, h5st: str) -> dict:
        headers = {
            "accept": "application/json, text/plain, */*",
            "accept-language": "zh-CN,zh;q=0.9",
            "referer": "https://union.jd.com/proManager/index",
            "user-agent": self.UA,
        }
        print("h5st_len", len(h5st))
        time.sleep(1.5)
        last_status = None
        for _ in range(6):
            ts = int(time.time() * 1000)
            uuid = str(ts) + "".join(str(random.randint(0, 9)) for _ in range(9))
            params = {
                "functionId": self.FUNCTION_ID,
                "appid": self.APPID,
                "_": str(ts),
                "loginType": "3",
                "uuid": uuid,
                "x-api-eid-token": "",
                "h5st": h5st,
                "body": self.body_str,
            }
            response = creq.Session(impersonate="chrome131").get(
                self.API_URL,
                headers=headers,
                params=params,
                timeout=20,
            )
            last_status = response.status_code
            print("http", response.status_code)
            if response.status_code == 200 and response.text:
                try:
                    data = response.json()
                    if data.get("code") == 200:
                        return data
                except Exception:
                    pass
            time.sleep(2.0)
        raise RuntimeError("unionSearchRecommend failed, last_http=%s" % last_status)

    def run(self) -> None:
        h5st = self.build_h5st()
        print("h5st:", h5st)
        print("h5st_len:", len(h5st))
        data = self.request_api(h5st)
        print("response body:")
        print(json.dumps(data, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    UnionH5stExample().run()

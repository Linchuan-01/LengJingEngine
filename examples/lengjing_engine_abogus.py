"""抖音 a_bogus / bdms 执行与视频详情接口示例。"""

from __future__ import annotations

import json
from pathlib import Path
from urllib.parse import urlencode

import requests

import LengJingEngine


class AbogusExample:
    """执行 bdms 脚本、生成签名 URL 并请求抖音详情接口。"""

    UA = (
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
        "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0.0.0 Safari/537.36"
    )
    ENVIRONMENT = {
        "location": {
            "href": "https://www.douyin.com/video/7596496938191654184",
            "origin": "https://www.douyin.com",
            "protocol": "https:",
            "host": "www.douyin.com",
            "hostname": "www.douyin.com",
            "port": "",
            "pathname": "/video/7596496938191654184",
            "search": "",
            "hash": "",
        },
        "navigator": {
            "userAgent": UA,
            "language": "en-US",
            "languages": ["en-US", "en"],
        },
    }
    API_URL = "https://www-hj.douyin.com/aweme/v1/web/aweme/detail/"
    PARAMS = {
        "device_platform": "webapp",
        "aid": "6383",
        "channel": "channel_pc_web",
        "aweme_id": "7596496938191654184",
        "request_source": "600",
        "origin_type": "video_page",
        "update_version_code": "170400",
        "pc_client_type": "1",
        "pc_libra_divert": "Windows",
        "support_h265": "1",
        "support_dash": "1",
    }
    MESSAGE_CHANNEL_JS = """
      window.MessageChannel = __lengjing__.wrapNative(function() {
        const port1 = { onmessage: null };
        const port2 = { onmessage: null };
        port1.postMessage = function(data) {
          if (port2.onmessage) setTimeout(() => port2.onmessage({data}), 0);
        };
        port2.postMessage = function(data) {
          if (port1.onmessage) setTimeout(() => port1.onmessage({data}), 0);
        };
        return { port1, port2 };
      }, 'MessageChannel');
    """

    def __init__(self) -> None:
        self.assets_dir = Path(__file__).resolve().parent / "assets"

    def sign_url(self) -> str:
        js_code = (self.assets_dir / "bdms_1.0.1.19.js").read_text(encoding="utf-8")
        url = self.API_URL + "?" + urlencode(self.PARAMS, safe="*")
        with LengJingEngine.Runtime(
            fingerprint=self.ENVIRONMENT,
            tool_namespace="__lengjing__",
        ) as runtime:
            ctx = runtime.new_context(url=self.ENVIRONMENT["location"]["href"])
            ctx.eval(self.MESSAGE_CHANNEL_JS)
            ctx.eval(js_code, name="bdms_1.0.1.19.js")
            ctx.eval(
                """
                window.bdms.init({
                  "aid": 6383,
                  "pageId": 6241,
                  "paths": ["^/webcast/", "^/aweme/v1/", "^/aweme/v2/",
                            "/douplus/", "/v1/message/send", "^/live/",
                            "^/captcha/", "^/ecom/", "^/luna/pc"],
                  "boe": false,
                  "ddrt": 8.5,
                  "ic": 8.5
                });
                """
            )
            ctx.advance(0)
            entries = ctx.eval(
                """
                __lengjing__.netLog.entries.length = 0;
                var xhr = new XMLHttpRequest();
                xhr.open('GET', %s, true);
                xhr.setRequestHeader("Content-Type", 'application/json, text/plain, */*');
                xhr.send(null);
                __lengjing__.netLog.entries;
                """
                % json.dumps(url)
            )
            ctx.close()
        if not entries:
            raise RuntimeError("bdms did not produce a signed request")
        print(json.dumps(entries, ensure_ascii=False, indent=2))
        return entries[0]["url"]

    def fetch_detail(self, signed_url: str) -> dict:
        headers = {
            "authority": "www-hj.douyin.com",
            "accept": "application/json, text/plain, */*",
            "accept-language": "zh-CN,zh;q=0.9,en;q=0.8",
            "cache-control": "no-cache",
            "origin": "https://www.douyin.com",
            "pragma": "no-cache",
            "referer": "https://www.douyin.com/",
            "user-agent": self.UA,
            "x-tt-argus": "1",
        }
        cookies = {
            "ttwid": (
                "1%7CRCTP68lQdStT7TpVK0LqPhZXShOXu2nJYaHxBg7PuKA%7C1770294867"
                "%7C045ce092edf5affb5f93d28309b4cbbedf79413a2dff264b6af5354736b0054e"
            )
        }
        response = requests.get(
            signed_url,
            headers=headers,
            cookies=cookies,
            timeout=20,
        )
        print("HTTP status:", response.status_code)
        if response.status_code != 200:
            print(response.text)
            return {}
        payload = response.json()
        print("response body:")
        print(json.dumps(payload, ensure_ascii=False, indent=2))
        return payload

    def run(self) -> None:
        signed_url = self.sign_url()
        self.fetch_detail(signed_url)


if __name__ == "__main__":
    AbogusExample().run()

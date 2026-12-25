"""国家药监局数据查询接口签名与瑞数页面加载示例。"""

from __future__ import annotations

import hashlib
import re
import time
import urllib.parse

import requests

import LengJingEngine


class NmpaSearchExample:
    """先请求接口，触发瑞数校验后执行页面脚本并重放查询。"""

    UA = (
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
        "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/124.0.0.0 Safari/537.36"
    )
    PAGE_URL = "https://www.nmpa.gov.cn/datasearch/search-result.html"
    API_URL = "https://www.nmpa.gov.cn/datasearch/data/nmpadata/search"
    APP_SECRET = "nmpasecret2020"
    ENVIRONMENT = {
        "location": {
            "ancestorOrigins": {},
            "href": PAGE_URL,
            "origin": "https://www.nmpa.gov.cn",
            "protocol": "https:",
            "host": "www.nmpa.gov.cn",
            "hostname": "www.nmpa.gov.cn",
            "port": "",
            "pathname": "/datasearch/search-result.html",
            "search": "",
            "hash": "",
        },
        "navigator": {"userAgent": UA},
    }

    def __init__(self) -> None:
        self.params = {
            "itemId": "ff80808183cad75001840881f848179f",
            "isSenior": "N",
            "searchValue": "阿莫西林",
            "pageNum": 1,
            "pageSize": 10,
            "timestamp": int(time.time()) * 1000,
        }
        self.headers = {
            "Accept": "application/json, text/plain, */*",
            "User-Agent": self.UA,
            "sign": self.build_sign(self.params),
            "timestamp": str(self.params["timestamp"]),
        }

    @classmethod
    def build_sign(cls, params: dict) -> str:
        plain = "&".join(f"{key}={value}" for key, value in sorted(params.items()))
        plain += "&" + cls.APP_SECRET
        encoded = urllib.parse.quote(plain, safe="").replace("~", "%7E")
        return hashlib.md5(encoded.encode("utf-8")).hexdigest()

    def load_page_and_cookies(self, response: requests.Response, cookies: dict) -> None:
        match = re.search(r'src="([^"]+\.js)"[^>]*r=\'m\'', response.text)
        if not match:
            return
        js_url = self.ENVIRONMENT["location"]["origin"] + match.group(1)
        js_response = requests.get(js_url, headers=self.headers, cookies=cookies)
        snapshot = {
            "baseURL": self.ENVIRONMENT["location"]["href"],
            "html": response.text,
            "headers": [[key, value] for key, value in response.headers.items()],
            "resources": {js_url: js_response.text},
        }
        start_time = time.time()
        with LengJingEngine.Runtime(
            fingerprint=self.ENVIRONMENT,
            config={"timezone": "Asia/Shanghai"},
        ) as runtime:
            ctx = runtime.new_context(url=self.ENVIRONMENT["location"]["href"])
            ctx.expose(snapshot, "snapshot")
            ctx.eval("__lengjing__.page.load(__lengjing__.data.snapshot);")
            cookie_text = ctx.eval("document.cookie")
            self.update_cookies(cookies, cookie_text)
            print(f"计算耗时：{time.time() - start_time:.2f} 秒")
            ctx.close()

    @staticmethod
    def update_cookies(cookies: dict, cookie_text: str) -> None:
        for item in cookie_text.split(";"):
            item = item.strip()
            if "=" in item:
                key, value = item.split("=", 1)
                cookies[key.strip()] = value.strip()

    def run(self) -> None:
        cookies: dict = {}
        response = requests.get(
            self.API_URL,
            params=self.params,
            headers=self.headers,
            cookies=cookies,
        )
        if response.status_code != 200:
            cookies.update(response.cookies.get_dict())
            self.load_page_and_cookies(response, cookies)
            response = requests.get(
                self.API_URL,
                params=self.params,
                headers=self.headers,
                cookies=cookies,
            )
            print(response.content.decode())
            print(response.status_code)
        else:
            print("正常请求")
            print(response.text)


if __name__ == "__main__":
    NmpaSearchExample().run()

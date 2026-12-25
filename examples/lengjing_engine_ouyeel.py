"""欧冶云商瑞数页面执行与查询接口示例。"""

from __future__ import annotations

import json
import re
import time
import urllib.parse

import requests

import LengJingEngine


class OuyeelExample:
    """加载瑞数脚本，捕获签名 XHR 并重放查询请求。"""

    PAGE_URL = (
        "https://www.ouyeel.com/steel/search?"
        "shopCode=SCDPT37420601&pageIndex=2&pageSize=50&productType="
    )
    API_URL = "https://www.ouyeel.com/search-ng/commoditySearch/queryCommodityResult"
    UA = (
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
        "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/104.0.0.0 Safari/537.36"
    )
    ENVIRONMENT = {
        "location": {
            "href": PAGE_URL,
            "origin": "https://www.ouyeel.com",
            "protocol": "https:",
            "host": "www.ouyeel.com",
            "hostname": "www.ouyeel.com",
            "port": "",
            "pathname": "/steel/search",
            "search": "?shopCode=SCDPT37420601&pageIndex=2&pageSize=50&productType=",
            "hash": "",
        }
    }
    HEADERS = {
        "Accept": "application/json, text/plain, */*",
        "Accept-Language": "zh-CN,zh;q=0.9,en;q=0.8",
        "Cache-Control": "no-cache",
        "Connection": "keep-alive",
        "Content-Type": "application/x-www-form-urlencoded",
        "Origin": "https://www.ouyeel.com",
        "Pragma": "no-cache",
        "Referer": PAGE_URL,
        "Sec-Fetch-Dest": "empty",
        "Sec-Fetch-Mode": "cors",
        "Sec-Fetch-Site": "same-origin",
        "User-Agent": UA,
    }
    DATA = {
        "criteriaJson": (
            '{"pageSize":50,"industryComponent":null,"channel":null,"productType":null,'
            '"sort":null,"warehouseCode":null,"key_search":null,"is_central":null,'
            '"searchField":null,"companyCode":null,"inquiryCategory":null,'
            '"inquirySpec":null,"provider":null,"shopCode":"SCDPT37420601",'
            '"packCodes":null,"steelFactory":null,"resourceIds":null,'
            '"providerCode":null,"jsonParam":{"productType":"",'
            '"keywordAnalyseResult":null},"excludeShowSoldOut":null,"pageIndex":0,'
            '"maxPage":50}'
        )
    }

    def request_challenge(self) -> tuple[requests.Response, dict]:
        response = requests.post(self.API_URL, headers=self.HEADERS, data=self.DATA)
        return response, response.cookies.get_dict()

    def sign_request(self, html: str, cookies: dict) -> tuple[dict, str]:
        match = re.search(r'src="([^"]+\.js)"[^>]*r=\'m\'', html)
        if not match:
            raise RuntimeError("未找到瑞数脚本")
        js_path = match.group(1)
        js_url = self.ENVIRONMENT["location"]["origin"] + js_path
        js_response = requests.get(
            js_url,
            headers=self.HEADERS,
            cookies=cookies,
        )
        inline_scripts = re.findall(r"<script[^>]*r='m'[^>]*>([^<]+)</script>", html)
        start = time.time()
        with LengJingEngine.Runtime(fingerprint=self.ENVIRONMENT) as runtime:
            ctx = runtime.new_context(url=self.PAGE_URL)
            ctx.eval("document.documentElement.innerHTML = " + json.dumps(html))
            ctx.eval(inline_scripts[1])
            ctx.eval(js_response.text, name=js_url)
            try:
                ctx.eval(inline_scripts[-1])
            except Exception as exc:
                print(f"入口脚本异常（已继续）: {exc}")
            ctx.eval("window.dispatchEvent(new Event('load'))")
            print(f"第一阶段耗时：{time.time() - start}")
            body = urllib.parse.urlencode(self.DATA)
            entry = ctx.eval(
                """
                var xhr = new XMLHttpRequest();
                xhr.open('POST', %s);
                xhr.setRequestHeader('Content-Type', 'application/x-www-form-urlencoded');
                xhr.send(%s);
                window.__lengjing__.netLog.entries[0];
                """
                % (json.dumps(self.API_URL), json.dumps(body)),
                to_py=True,
            )
            cookie_text = ctx.eval("document.cookie")
            ctx.close()
        print(f"总耗时：{time.time() - start}")
        self.update_cookies(cookies, cookie_text)
        return entry, cookie_text

    @staticmethod
    def update_cookies(cookies: dict, cookie_text: str) -> None:
        for item in cookie_text.split(";"):
            item = item.strip()
            if "=" in item:
                key, value = item.split("=", 1)
                cookies[key.strip()] = value.strip()

    def replay(self, entry: dict, cookies: dict) -> requests.Response:
        return requests.post(
            entry["url"],
            headers=self.HEADERS,
            data=self.DATA,
            cookies=cookies,
        )

    def run(self) -> None:
        first, cookies = self.request_challenge()
        if first.status_code != 202:
            print("未触发瑞数校验")
            print(first.text)
            return
        entry, _ = self.sign_request(first.text, cookies)
        response = self.replay(entry, cookies)
        print(response.content.decode(errors="replace"))
        print(response.status_code)


if __name__ == "__main__":
    OuyeelExample().run()

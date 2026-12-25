"""重庆税务瑞数证书查询示例。"""

from __future__ import annotations

import json
import re
import time
import urllib.parse

import requests

import LengJingEngine

try:
    import ddddocr
except Exception:
    ddddocr = None


class TaxExample:
    """通过瑞数验证码与页面脚本完成税务查询接口请求。"""

    PAGE_URL = "http://chongqing.chinatax.gov.cn:8888/qxzfgs/wz/xzcf/swxzybcxcfjg"
    ORIGIN = "http://chongqing.chinatax.gov.cn:8888"
    API_PATH = "/api/loadNewsInfo"
    UA = (
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
        "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/114.0.0.0 Safari/537.36"
    )
    ENVIRONMENT = {
        "location": {
            "ancestorOrigins": {},
            "href": PAGE_URL,
            "origin": ORIGIN,
            "protocol": "http:",
            "host": "chongqing.chinatax.gov.cn:8888",
            "hostname": "chongqing.chinatax.gov.cn",
            "port": "8888",
            "pathname": "/qxzfgs/wz/xzcf/swxzybcxcfjg",
            "search": "",
            "hash": "",
        },
        "navigator": {"userAgent": UA},
    }
    BASE_HEADERS = {
        "Accept": "text/html,application/xhtml+xml,application/xml;q=0.9,*/*;q=0.8",
        "Accept-Language": "zh-CN,zh;q=0.9,en;q=0.8",
        "User-Agent": UA,
    }
    API_HEADERS = {
        "Accept": "application/json, text/javascript, */*; q=0.01",
        "Content-Type": "application/x-www-form-urlencoded; charset=UTF-8",
        "X-Requested-With": "XMLHttpRequest",
        "Origin": ORIGIN,
        "Referer": PAGE_URL,
        "User-Agent": UA,
    }

    @staticmethod
    def make_xhr_entry(ctx, method: str, path: str, body=None, content_type=None):
        script = (
            "window.__lengjing__.netLog.entries.length = 0;\n"
            "var _r = new XMLHttpRequest();\n"
            "_r.open(%s, %s, true);\n"
            % (json.dumps(method), json.dumps(path))
        )
        if content_type:
            script += "_r.setRequestHeader('Content-Type', %s);\n" % json.dumps(content_type)
        script += "_r.setRequestHeader('X-Requested-With', 'XMLHttpRequest');\n"
        script += "_r.send(%s);\n" % ("null" if body is None else json.dumps(body))
        ctx.eval(script)
        ctx.advance(0)
        entries = ctx.eval("window.__lengjing__.netLog.entries")
        return entries[-1] if entries else None

    @staticmethod
    def update_cookies(jar: dict, cookies: dict) -> None:
        jar.update(cookies)

    @staticmethod
    def parse_json(response: requests.Response) -> dict:
        for encoding in ("utf-8", "gbk"):
            try:
                return json.loads(response.content.decode(encoding))
            except Exception:
                continue
        return response.json()

    def prepare_context(self, ctx, html: str, js_url: str, js_code: str, key: str) -> None:
        ctx.expose(
            {
                "baseURL": self.PAGE_URL,
                "html": html,
                "headers": [],
                "resources": {js_url: js_code},
            },
            key,
        )
        ctx.eval(f"window.__lengjing__.page.load(window.__lengjing__.data.{key})")

    def load_challenge_resources(self, response: requests.Response) -> tuple[str, str]:
        match = re.search(r'src="([^"]+\.js)"[^>]*r=\'m\'', response.text)
        if not match:
            raise RuntimeError("未找到瑞数脚本")
        js_url = urllib.parse.urljoin(self.PAGE_URL, match.group(1))
        js_code = requests.get(
            js_url,
            headers=self.BASE_HEADERS,
            cookies=response.cookies.get_dict(),
            timeout=30,
        ).text
        return js_url, js_code

    def run(self) -> None:
        with LengJingEngine.Runtime(
            fingerprint=self.ENVIRONMENT,
            config={"timezone": "Asia/Shanghai"},
        ) as runtime:
            ctx = runtime.new_context(url=self.PAGE_URL)

            resp1 = requests.get(self.PAGE_URL, headers=self.BASE_HEADERS, timeout=30)
            print(f"首次请求状态码: {resp1.status_code}")
            js_url, js_code = self.load_challenge_resources(resp1)

            self.prepare_context(ctx, resp1.text, js_url, js_code, "s1")
            for _ in range(6):
                ctx.eval("window.__lengjing__.eventLoop.sleep(100)")

            entries = ctx.eval("window.__lengjing__.netLog.entries")
            cookies_str = entries[-1].get("cookieHeader") or ""
            print(f"首次 cookies 长度: {len(cookies_str)}")

            seed_cookie = "; ".join(
                f"{key}={value}" for key, value in resp1.cookies.get_dict().items()
            )
            resp2 = requests.get(
                self.PAGE_URL,
                headers={**self.BASE_HEADERS, "Cookie": seed_cookie + "; " + cookies_str},
                timeout=30,
            )
            print(f"第二次请求状态码: {resp2.status_code}")
            js_url2, js_code2 = self.load_challenge_resources(resp2)
            self.prepare_context(ctx, resp2.text, js_url2, js_code2, "s2")
            for _ in range(3):
                ctx.eval("window.__lengjing__.eventLoop.sleep(100)")

            jar = dict(resp1.cookies.get_dict())
            for part in ctx.eval("document.cookie").split("; "):
                if "=" in part:
                    key, value = part.split("=", 1)
                    jar[key.strip()] = value.strip()

            if ddddocr is None:
                print("缺少 ddddocr，无法识别验证码；请先 pip install ddddocr")
                ctx.close()
                return

            ocr = ddddocr.DdddOcr(show_ad=False)
            for _ in range(6):
                ts = int(time.time() * 1000)
                entry = self.make_xhr_entry(ctx, "GET", f"/verifyCode/getVerifyCode?_={ts}")
                if not entry:
                    continue
                captcha_url = urllib.parse.urljoin(self.ORIGIN, entry["url"])
                cookie_header = "; ".join(f"{key}={value}" for key, value in jar.items())
                if entry.get("cookieHeader"):
                    cookie_header += "; " + entry["cookieHeader"]
                captcha_response = requests.get(
                    captcha_url,
                    headers={
                        **self.BASE_HEADERS,
                        "Cookie": cookie_header,
                        "Referer": self.PAGE_URL,
                    },
                    timeout=30,
                )
                jar.update(captcha_response.cookies.get_dict())
                content_type = captcha_response.headers.get("content-type") or ""
                if captcha_response.status_code != 200 or "image" not in content_type:
                    print(
                        "验证码获取失败: status=%s len=%s"
                        % (captcha_response.status_code, len(captcha_response.content))
                    )
                    continue
                code = ocr.classification(captcha_response.content)
                print(f"验证码 OCR: {code}")

                form = urllib.parse.urlencode(
                    {
                        "twolm": "swxzybcxcfjg",
                        "siteCode": "wz",
                        "rows": "15",
                        "input1": "",
                        "input2": "",
                        "input3": "",
                        "input4": "",
                        "checkVerifyCode": code,
                    }
                )
                entry2 = self.make_xhr_entry(
                    ctx,
                    "POST",
                    self.API_PATH,
                    form,
                    "application/x-www-form-urlencoded; charset=UTF-8",
                )
                if not entry2:
                    continue
                api_url = urllib.parse.urljoin(self.ORIGIN, entry2["url"])
                cookie2 = "; ".join(f"{key}={value}" for key, value in jar.items())
                if entry2.get("cookieHeader"):
                    cookie2 += "; " + entry2["cookieHeader"]
                response = requests.post(
                    api_url,
                    headers={**self.API_HEADERS, "Cookie": cookie2},
                    data=form,
                    timeout=30,
                )
                print(f"状态码: {response.status_code}")
                if response.status_code != 200:
                    print(response.text)
                    continue
                payload = self.parse_json(response)
                print("response body:")
                print(json.dumps(payload, ensure_ascii=False, indent=2))
                if payload.get("state") == 0:
                    break
            ctx.close()


if __name__ == "__main__":
    TaxExample().run()

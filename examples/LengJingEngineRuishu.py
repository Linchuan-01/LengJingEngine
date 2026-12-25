"""瑞数双 Cookie 挑战求解器（基于 LengJingEngine 执行页面 JSVMP）。"""

from __future__ import annotations

import json
import re
import urllib.parse
from pathlib import Path

import requests

import LengJingEngine


class RuishuSolver:
    """解析瑞数挑战页、执行页面脚本并返回生成的 Cookie/存储状态。"""

    META_RE = re.compile(r'<meta\s+id="([^"]+)"\s+content="([^"]+)"\s+r=\'m\'', re.S)
    INLINE_RE = re.compile(r"<script[^>]*r='m'>\s*(\$_ts=window\[.*?;)\s*</script>", re.S)
    EXT_RE = re.compile(r'<script[^>]*\ssrc="([^"]+)"[^>]*r=\'m\'', re.S)
    SEED_RE = re.compile(r"^[A-Za-z0-9]{8,}[A-Za-z]$")
    SNAPSHOT_JS = """(function(){
      function snap(st){var o={};var n=st.length;for(var i=0;i<n;i++){
        var k=st.key(i);o[k]=String(st.getItem(k));}return o;}
      return JSON.stringify({local:snap(localStorage),
        session:snap(sessionStorage),cookie:document.cookie});
    })()"""

    def __init__(self, env_stub: str | Path | None = None) -> None:
        if env_stub is None:
            env_stub = Path(__file__).resolve().parent / "assets" / "ruishu_env.js"
        self.env_stub = Path(env_stub)

    def parse_challenge(self, html: str) -> dict | None:
        metas = self.META_RE.findall(html)
        inline = self.INLINE_RE.search(html)
        ext = self.EXT_RE.search(html)
        if not (metas and inline and ext):
            return None
        meta_id, meta_content = max(metas, key=lambda item: len(item[1]))
        return {
            "meta_id": meta_id,
            "meta_content": meta_content,
            "ts_code": inline.group(1),
            "ext_src": ext.group(1),
        }

    def load_stub(self) -> str:
        source = self.env_stub.read_text(encoding="utf-8")
        source = source.rsplit("module.exports", 1)[0]
        source += "\nglobalThis.__envSetup = setup;\n"
        polyfill = (
            "globalThis.Buffer={from:function(s,enc){s=String(s);"
            "if(enc==='base64')return{toString:function(){return atob(s)}};"
            "return{toString:function(){return btoa(s)}}}};"
        )
        return polyfill + "\n" + source

    def state_stub(self) -> str:
        stub = self.load_stub()
        return stub.replace(
            "def(window, 'localStorage', _mkStorage());",
            "def(window, 'localStorage', globalThis.localStorage);",
        ).replace(
            "def(window, 'sessionStorage', _mkStorage());",
            "def(window, 'sessionStorage', globalThis.sessionStorage);",
        )

    def _prepare(self, html: str, page_url: str, ua: str, session: requests.Session):
        challenge = self.parse_challenge(html)
        if challenge is None:
            return None
        ext_url = urllib.parse.urljoin(page_url, challenge["ext_src"])
        response = session.get(ext_url, headers={"User-Agent": ua})
        if response.status_code != 200 or len(response.content) < 1000:
            return None
        payload = {
            "url": page_url,
            "ua": ua,
            "meta_id": challenge["meta_id"],
            "meta_content": challenge["meta_content"],
            "ts_code": challenge["ts_code"],
            "ext_src": ext_url,
            "env_mode": "form",
        }
        return challenge, ext_url, response, payload

    def solve(
        self,
        html: str,
        page_url: str,
        ua: str,
        session: requests.Session,
    ) -> dict | None:
        prepared = self._prepare(html, page_url, ua, session)
        if prepared is None:
            return None
        challenge, ext_url, response, payload = prepared
        stub = self.load_stub()
        with LengJingEngine.Runtime() as runtime:
            ctx = runtime.new_context(url=page_url)
            ctx.eval(stub, name="ruishu_env.js")
            ctx.eval(
                "globalThis.__h = __envSetup("
                + json.dumps(payload, ensure_ascii=False)
                + ");",
                name="ruishu_setup.js",
            )
            ctx.eval(challenge["ts_code"], name="ruishu_inline.js")
            ctx.eval(response.text, name=ext_url)
            jar = ctx.eval("__h.jar()")
        cookies = {}
        for item in jar or []:
            name, _, value = item.partition("=")
            if name and value:
                cookies[name] = value
        return cookies

    def solve_state(
        self,
        html: str,
        page_url: str,
        ua: str,
        session: requests.Session,
    ) -> dict | None:
        prepared = self._prepare(html, page_url, ua, session)
        if prepared is None:
            return None
        challenge, ext_url, response, payload = prepared
        stub = self.state_stub()
        with LengJingEngine.Runtime() as runtime:
            ctx = runtime.new_context(url=page_url)
            ctx.eval(stub, name="ruishu_env.js")
            ctx.eval(
                "globalThis.__h = __envSetup("
                + json.dumps(payload, ensure_ascii=False)
                + ");",
                name="ruishu_setup.js",
            )
            ctx.eval(challenge["ts_code"], name="ruishu_inline.js")
            ctx.eval(response.text, name=ext_url)
            snap = json.loads(ctx.eval(self.SNAPSHOT_JS))
        cookies = {}
        for item in snap["cookie"].split(";"):
            item = item.strip()
            if "=" in item:
                name, value = item.split("=", 1)
                if name and value:
                    cookies[name] = value
        return {
            "cookies": cookies,
            "local": snap["local"],
            "session": snap["session"],
            "challenge": challenge,
        }

    def find_seed(self, session: requests.Session) -> str | None:
        candidates = [
            cookie.name
            for cookie in session.cookies
            if self.SEED_RE.match(cookie.name or "")
            and not cookie.name.startswith("enable_")
        ]
        if not candidates:
            return None
        candidates.sort(key=len, reverse=True)
        return candidates[0]

    def solve_and_replay(
        self,
        session: requests.Session,
        url: str,
        ua: str,
    ) -> requests.Response:
        response = session.get(url, headers={"User-Agent": ua})
        if response.status_code == 200:
            return response
        cookies = self.solve(response.text, url, ua, session)
        if not cookies:
            return response
        seed = self.find_seed(session)
        if seed:
            session.cookies.set(seed, session.cookies.get(seed))
        session.cookies.update(cookies)
        return session.get(url, headers={"User-Agent": ua})

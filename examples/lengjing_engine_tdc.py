"""腾讯 TDC 滑块验证码采集与提交示例。"""

from __future__ import annotations

import hashlib
import json
import time
from pathlib import Path

import cv2
import numpy as np
import requests
import urllib3

import LengJingEngine

urllib3.disable_warnings(urllib3.exceptions.InsecureRequestWarning)


class TdcExample:
    """执行腾讯验证码页面脚本、模拟拖拽并提交验证结果。"""

    BASE_URL = "https://turing.captcha.qcloud.com"
    UA_B64 = (
        "TW96aWxsYS81LjAgKFdpbmRvd3MgTlQgMTAuMDsgV2luNjQ7IHg2NCkg"
        "QXBwbGVXZWJLaXQvNTM3LjM2IChLSFRNTCwgbGlrZSBHZWNrbykgQ2hy"
        "b21lLzEwNC4wLjAuMCBTYWZhcmkvNTM3LjM2"
    )
    HEADERS = {
        "Accept": "*/*",
        "Accept-Language": "zh-CN,zh;q=0.9,en;q=0.8",
        "Cache-Control": "no-cache",
        "Connection": "keep-alive",
        "Pragma": "no-cache",
        "Referer": "https://login-user.kugou.com/",
        "Sec-Fetch-Dest": "script",
        "Sec-Fetch-Mode": "no-cors",
        "Sec-Fetch-Site": "cross-site",
        "User-Agent": (
            "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
            "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/125.0.0.0 Safari/537.36"
        ),
    }
    PREHANDLE_PARAMS = {
        "aid": "197787253",
        "protocol": "https",
        "accver": "1",
        "showtype": "popup",
        "ua": UA_B64,
        "noheader": "1",
        "fb": "1",
        "aged": "0",
        "enableAged": "0",
        "enableDarkMode": "0",
        "grayscale": "1",
        "clientype": "2",
        "cap_cd": "",
        "uid": "",
        "lang": "zh-cn",
        "entry_url": "https://login-user.kugou.com/login/",
        "elder_captcha": "0",
        "js": "/tcaptcha-frame.5bae14dd.js",
        "login_appid": "",
        "wb": "1",
        "subsid": "1",
        "callback": "",
        "sess": "",
    }
    ENVIRONMENT = {
        "location": {
            "href": (
                "https://login-user.kugou.com/login/?appid=1014"
                "&ref=https://www.kugou.com/reg/web/"
                "&redirect_uri=https://staticssl.kugou.com/common/html/login/regok.html"
                "&callback=UsLoginCallback"
            ),
            "origin": "https://login-user.kugou.com",
            "protocol": "https:",
            "host": "login-user.kugou.com",
            "hostname": "login-user.kugou.com",
            "port": "",
            "pathname": "/login/",
            "search": (
                "?appid=1014&ref=https://www.kugou.com/reg/web/"
                "&redirect_uri=https://staticssl.kugou.com/common/html/login/regok.html"
                "&callback=UsLoginCallback"
            ),
            "hash": "",
        }
    }
    JS_TRUSTED_DRAG = """
    const st = window.__lengjing__;
    const input = st.input;
    const traj = st.data.traj;

    const startX = 50 + Math.floor(Math.random() * 10);
    const startY = 410 + Math.floor(Math.random() * 15);
    const handle = document.body || document.documentElement;

    function dispatchTrustedDragByTrajectory(input, st, trajectory, start, handle) {
        const pointerBase = {
            target: handle,
            pointerId: 1,
            pointerType: "mouse",
            isPrimary: true,
            button: 0,
        };
        const down = {
            clientX: start.clientX,
            clientY: start.clientY,
            button: 0,
            buttons: 1,
        };
        input.dispatchPointerEvent({ ...pointerBase, ...down, type: "pointerdown" });
        input.dispatchMouseEvent({ target: handle, ...down, type: "mousedown" });

        let lastT = 0;
        let lastX = start.clientX;
        let lastY = start.clientY;

        for (const rawPt of trajectory) {
            const dx = Number(rawPt[0]) || 0;
            const dy = Number(rawPt[1]) || 0;
            const t = Number(rawPt[2]) || 0;
            const dt = Math.max(0, t - lastT);
            if (dt > 0) {
                st.eventLoop.sleep(dt);
            }
            lastX = start.clientX + dx;
            lastY = start.clientY + dy;
            lastT = t;

            const move = {
                target: document,
                clientX: lastX,
                clientY: lastY,
                button: 0,
                buttons: 1,
            };
            input.dispatchPointerEvent({ ...pointerBase, target: document, ...move, type: "pointermove" });
            input.dispatchMouseEvent({ ...move, type: "mousemove" });
        }

        const up = {
            target: document,
            clientX: lastX,
            clientY: lastY,
            button: 0,
            buttons: 0,
        };
        input.dispatchPointerEvent({ ...pointerBase, target: document, ...up, type: "pointerup" });
        input.dispatchMouseEvent({ ...up, type: "mouseup" });
    }

    dispatchTrustedDragByTrajectory(input, st, traj, { clientX: startX, clientY: startY }, handle);
    st.eventLoop.sleep(50);
    """
    JS_TDC_COLLECT = """
    const collect = decodeURIComponent(window.TDC.getData(true));
    const eksRaw = window.TDC.getInfo();
    ({ collect, eks: eksRaw.info || eksRaw })
    """

    @staticmethod
    def find_gap(bg_bytes: bytes, sprite_bytes: bytes, crop_xy, crop_wh):
        bg_img = cv2.imdecode(np.frombuffer(bg_bytes, np.uint8), cv2.IMREAD_COLOR)
        sprite_img = cv2.imdecode(np.frombuffer(sprite_bytes, np.uint8), cv2.IMREAD_COLOR)
        sx, sy = crop_xy
        sw, sh = crop_wh
        tp_gray = cv2.cvtColor(sprite_img, cv2.COLOR_BGR2GRAY)[sx : sx + sw, sy : sy + sh]
        bg_shift = cv2.pyrMeanShiftFiltering(bg_img, 5.0, 50.0)
        tp_edges = cv2.Canny(tp_gray, 255, 255)
        bg_edges = cv2.Canny(bg_shift, 255, 255)
        match_map = cv2.matchTemplate(bg_edges, tp_edges, cv2.TM_CCOEFF_NORMED)
        _, _, _, max_loc = cv2.minMaxLoc(match_map)
        return max_loc

    @staticmethod
    def solve_pow(challenge_prefix: str, target_md5: str, timeout: int = 30):
        start = time.time()
        nonce = 0
        while time.time() - start < timeout:
            digest = hashlib.md5(f"{challenge_prefix}{nonce}".encode()).hexdigest()
            if digest == target_md5:
                return nonce, int((time.time() - start) * 1000)
            nonce += 1
        return nonce, int((time.time() - start) * 1000)

    def prehandle(self) -> dict:
        url = self.BASE_URL + "/cap_union_prehandle"
        response = requests.get(
            url,
            headers=self.HEADERS,
            params=self.PREHANDLE_PARAMS,
            verify=False,
        )
        payload = json.loads(response.text[1:-1])
        data = payload["data"]
        dyn_info = data["dyn_show_info"]
        puzzle_cfg = next(
            item
            for item in dyn_info["fg_elem_list"]
            if item.get("move_cfg", {}).get("data_type")
        )
        config = data["comm_captcha_cfg"]
        return {
            "sess": payload["sess"],
            "sid": payload["sid"],
            "tdc_path": config["tdc_path"],
            "pow_prefix": config["pow_cfg"]["prefix"],
            "pow_md5": config["pow_cfg"]["md5"],
            "bg_url": dyn_info["bg_elem_cfg"]["img_url"],
            "sprite_url": dyn_info["sprite_url"],
            "puzzle_cfg": puzzle_cfg,
        }

    def download_images(self, state: dict) -> tuple[bytes, bytes]:
        bg = requests.get(
            self.BASE_URL + state["bg_url"],
            headers=self.HEADERS,
            verify=False,
        ).content
        sprite = requests.get(
            self.BASE_URL + state["sprite_url"],
            headers=self.HEADERS,
            verify=False,
        ).content
        return bg, sprite

    def run_capture(self, tdc_path: str, trajectory: list) -> tuple[str, object]:
        tdc_js = requests.get(
            self.BASE_URL + tdc_path,
            headers=self.HEADERS,
            verify=False,
        ).text
        with LengJingEngine.Runtime(fingerprint=self.ENVIRONMENT) as runtime:
            ctx = runtime.new_context(url=self.ENVIRONMENT["location"]["href"])
            ctx.expose(trajectory, "traj")
            ctx.eval(tdc_js)
            ctx.eval(self.JS_TRUSTED_DRAG)
            result = ctx.eval(self.JS_TDC_COLLECT, to_py=True)
            collect = result["collect"]
            eks = result["eks"]
            ctx.close()
        print(f"collect 长度: {len(collect)}")
        print(f"eks: {eks}")
        return collect, eks

    def submit(self, state: dict, gap_x: int, init_pos_y: int, pow_ans, pow_time, collect, eks):
        ans_data = json.dumps(
            [
                {
                    "elem_id": 1,
                    "type": "DynAnswerType_POS",
                    "data": f"{gap_x + 10},{init_pos_y}",
                }
            ]
        )
        verify_data = {
            "collect": collect,
            "tlg": str(len(collect)),
            "eks": eks,
            "sess": state["sess"],
            "ans": ans_data,
            "pow_answer": f"{state['pow_prefix']}{pow_ans}",
            "pow_calc_time": str(pow_time),
        }
        response = requests.post(
            self.BASE_URL + "/cap_union_new_verify",
            headers=self.HEADERS,
            data=verify_data,
            verify=False,
        )
        print(f"验证 HTTP {response.status_code}，原始响应: {response.text}")
        return response

    def run(self) -> None:
        state = self.prehandle()
        sess = state["sess"]
        puzzle_cfg = state["puzzle_cfg"]
        sprite_pos = puzzle_cfg["sprite_pos"]
        size_2d = puzzle_cfg["size_2d"]
        init_pos_y = puzzle_cfg["init_pos"][1]
        init_pos_x = puzzle_cfg["init_pos"][0]
        print(f"sess={sess}")
        print(f"拼图块: sprite_pos={sprite_pos}, size={size_2d}, init_pos_y={init_pos_y}")

        bg_data, sprite_data = self.download_images(state)
        gap_pos = self.find_gap(bg_data, sprite_data, sprite_pos, size_2d)
        gap_x = gap_pos[0]
        print(f"缺口位置: x={gap_x}, y={gap_pos[1]}")
        print(f"拼图初始位置: x={init_pos_x}, 需要移动距离: {gap_x - init_pos_x}px")

        pow_ans, pow_time = self.solve_pow(state["pow_prefix"], state["pow_md5"])
        print(f"POW: ans={pow_ans}, time={pow_time}ms")

        assets_dir = Path(__file__).resolve().parent / "assets"
        trajectory = json.loads((assets_dir / "tdc_trajectory.json").read_text(encoding="utf-8"))
        collect, eks = self.run_capture(state["tdc_path"], trajectory)
        self.submit(state, gap_x, init_pos_y, pow_ans, pow_time, collect, eks)


if __name__ == "__main__":
    TdcExample().run()

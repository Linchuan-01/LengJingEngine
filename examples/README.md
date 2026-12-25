# lengjing-engine 案例

所有案例均在 `examples/` 下，采用统一结构：类封装 + `run()` 入口。

```python
if __name__ == "__main__":
    ExampleClass().run()
```

公共资源在 `examples/assets/`（脚本、HTML 与图片数据），不再使用硬编码的本机绝对路径。

## 运行

```powershell
# 使用已安装的 LengJingEngine（WebCrawlerReverse 环境）
D:\miniconda\envs\WebCrawlerReverse\python.exe -X utf8 examples\lengjing_engine_union_h5st.py

# 使用开发构建
$env:PYTHONPATH = "E:\SoftWare\chromium-156.0.8078.47.1\src\out\Mirage"
D:\miniconda\python.exe -X utf8 examples\lengjing_engine_h5st.py
```

依赖：`requests`、`curl_cffi`；`lengjing_engine_tax.py` 可选依赖 `ddddocr`；`lengjing_engine_tdc.py` 依赖 `opencv-python`、`numpy`。

案例默认输出完整的端到端响应体（JSON 会格式化打印，不做截断）。

## 案例列表

| 文件 | 类 | 说明 | 当前验证 |
|---|---|---|---|
| `lengjing_engine_abogus.py` | `AbogusExample` | bdms 执行、a_bogus 签名与抖音详情接口 | 返回 HTTP 200 |
| `lengjing_engine_customs.py` | `CustomsExample` | 海关瑞数完整链路：挑战、页面、签名与查询解密 | 返回 HTTP 200 |
| `lengjing_engine_h5st.py` | `JdH5stExample` | 京东主站 h5st（线上 `0.1.4` 安全脚本 + `ParamsSign`） | 返回 HTTP 200、code=0 |
| `lengjing_engine_union_h5st.py` | `UnionH5stExample` | Union 页面 `real_network=True` 自动执行安全脚本与 h5st | 返回 code=200、50 条商品 |
| `lengjing_engine_nmpa.py` | `NmpaSearchExample` | 药监局签名与瑞数页面加载 | 返回 code=200、10 条数据 |
| `lengjing_engine_ouyeel.py` | `OuyeelExample` | 欧冶瑞数页面执行与查询重放 | 生成签名并重放请求 |
| `lengjing_engine_tax.py` | `TaxExample` | 重庆税务瑞数验证码与查询流程 | 需 OCR 与站点环境 |
| `lengjing_engine_tdc.py` | `TdcExample` | 腾讯 TDC 滑块采集、可信拖拽与提交 | 需站点验证码挑战 |
| `lengjing_engine_zp_stoken.py` | `BossZpStokenExample` | BOSS 直聘 `__zp_stoken__` 生成与职位查询 | 返回 code=0、15 个职位 |
| `LengJingEngineRuishu.py` | `RuishuSolver` | 瑞数双 Cookie 挑战求解辅助类，被海关案例复用 | 辅助模块 |

## 资源

| 资源 | 用途 |
|---|---|
| `assets/bdms_1.0.1.19.js` | 抖音 bdms 签名脚本 |
| `assets/js_security_v3_0.1.4.js` | 京东 h5st 当前安全脚本离线兜底 |
| `assets/ruishu_env.js` | 瑞数挑战环境适配脚本 |
| `assets/tdc_trajectory.json` | 腾讯 TDC 拖拽轨迹数据 |
| `assets/zp_canvas.png` | BOSS 安全脚本需要的 Canvas 数据 |

## 注意

- 站点脚本、接口与风控策略会变化，具体返回以实时运行结果为准。
- 案例仅用于授权测试和学习，请遵守目标网站服务条款与当地法律。

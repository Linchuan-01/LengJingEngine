# lengjing-engine 案例

本目录包含基于 `LengJingEngine` 的端到端案例。所有案例采用统一的类封装结构：

```python
class ExampleClass:
    def run(self) -> None:
        ...

if __name__ == "__main__":
    ExampleClass().run()
```

优点：

- 配置集中在类属性中，易于阅读和覆盖；
- `run()` 是唯一入口，便于脚本运行或集成测试；
- 资源统一放在 `assets/`，不依赖本机绝对路径；
- 默认打印完整端到端响应（JSON 会格式化输出，不做截断）。

> 案例仅用于授权测试和学习。站点脚本、Cookie、接口参数与风控策略会变化，返回状态以实时运行结果为准。

---

## 运行准备

### 使用已安装的版本

```powershell
python -m pip install lengjing-engine
python examples\lengjing_engine_h5st.py
```

### 使用开发构建

```powershell
$env:PYTHONPATH = "E:\SoftWare\chromium-156.0.8078.47.1\src\out\Mirage"
python examples\lengjing_engine_h5st.py
```

或指定输出目录：

```powershell
python examples\lengjing_engine_union_h5st.py
```

### 依赖

通用依赖：

```powershell
python -m pip install requests curl_cffi
```

可选依赖：

- `lengjing_engine_tax.py`：`ddddocr`
- `lengjing_engine_tdc.py`：`opencv-python`、`numpy`

---

## 案例列表

| 文件 | 类 | 说明 | 关键能力 | 当前状态 |
|---|---|---|---|---|
| `lengjing_engine_abogus.py` | `AbogusExample` | 抖音 `a_bogus` / bdms 签名与详情接口 | MessageChannel、bdms、XHR 记录器 | HTTP 200 |
| `lengjing_engine_h5st.py` | `JdH5stExample` | 京东主站 h5st（线上 `0.1.4` 安全脚本 + `ParamsSign`） | `real_network=True`、动态 rac、labels、签名 | HTTP 200，`code=0` |
| `lengjing_engine_union_h5st.py` | `UnionH5stExample` | 京东联盟 `unionSearchRecommend` | 真实网络、动态脚本自动加载、行为标记、重试 | `code=200` |
| `lengjing_engine_zp_stoken.py` | `BossZpStokenExample` | BOSS `__zp_stoken__` + 职位查询 | `page.load`、Canvas 指纹、Cookie | `code=0` |
| `lengjing_engine_nmpa.py` | `NmpaSearchExample` | 国家药监局查询 | 签名、瑞数 `page.load`、Cookie 重放 | `code=200` |
| `lengjing_engine_customs.py` | `CustomsExample` | 海关瑞数完整链路 | 挑战求解、存储状态、Worker/Blob 适配、响应解密 | HTTP 200 |
| `lengjing_engine_tax.py` | `TaxExample` | 重庆税务瑞数验证码查询 | `page.load`、OCR、XHR、Cookie | `state=0`（需 OCR） |
| `lengjing_engine_tdc.py` | `TdcExample` | 腾讯 TDC 滑块验证码 | TDC 采集、可信拖拽、POW | 受站点验证码策略影响 |
| `lengjing_engine_ouyeel.py` | `OuyeelExample` | 欧冶瑞数查询 | 页面脚本、签名 XHR、重放 | 生成签名并重放 |
| `LengJingEngineRuishu.py` | `RuishuSolver` | 瑞数双 Cookie 求解辅助类（被海关案例复用） | 扫挑战、执行 JSVMP、返回 Cookie/Storage | 辅助模块 |

---

## 典型用法

### 直接运行脚本

```powershell
D:\miniconda\envs\WebCrawlerReverse\python.exe -X utf8 examples\lengjing_engine_union_h5st.py
```

保存完整输出（响应可能较大）：

```powershell
python examples\lengjing_engine_abogus.py > abogus_result.txt
```

### 在 Python 中复用案例类

```python
import sys
sys.path.insert(0, "examples")

from lengjing_engine_h5st import JdH5stExample

example = JdH5stExample()
h5st = example.generate_h5st()
example.request_api(h5st)
```

### 覆盖配置

案例参数均在类属性中定义，可以继承或覆盖：

```python
class CustomH5stExample(JdH5stExample):
    SECURITY_BASE = "https://storage.360buyimg.com/webcontainer/js_security_v3_0.1.4.js"
    # 可覆盖 ENVIRONMENT / QUERY_BODY 等
```

---

## 资源说明

`assets/` 目录包含部分离线兜底资源：

| 资源 | 用途 |
|---|---|
| `bdms_1.0.1.19.js` | 抖音 bdms 签名脚本 |
| `js_security_v3_0.1.4.js` | 京东 h5st 安全脚本离线兜底 |
| `ruishu_env.js` | 瑞数挑战环境适配模块 |
| `tdc_trajectory.json` | 腾讯 TDC 拖拽轨迹数据 |
| `zp_canvas.png` | BOSS 安全脚本所需 Canvas 图像数据 |

这些资源只作为本地模拟/离线回退；涉及实时站点时，案例默认获取当前线上脚本或直接通过真实网络执行。

---

## 输出与观测

- 网络案例默认打印完整 API 响应；大型响应建议重定向到文件。
- 如需检查内部请求，可在案例运行中访问：

```python
entries = ctx.eval("__lengjing__.netLog.entries")
for entry in entries:
    print(entry["method"], entry["url"], entry["body"][:200])
```

- 需要观察 DOM/环境访问时：

```powershell
$env:LENGJING_ENGINE_TRACE_DOM = "1"
```

- 详细说明见 [网络能力](../docs/network.md)、[环境与指纹](../docs/environment.md)、[常见问题](../docs/troubleshooting.md)。

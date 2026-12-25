# 环境与指纹

本文档说明 lengjing-engine 如何构造浏览器环境，包括 Fingerprint Profile、DOM/BOM、兼容层、WebCrypto、Canvas/WebGL/Audio 和 IndexedDB。

---

## 1. Fingerprint Profile

### 默认 Profile

```python
import LengJingEngine

fp = LengJingEngine.Fingerprint.chrome156_win64()
```

默认 Profile 模拟 Chrome 156 Windows x64，主要包含：

| 分类 | 字段示例 |
|---|---|
| `navigator` | `userAgent`、`appVersion`、`platform`、`vendor`、`language`、`languages`、`hardwareConcurrency`、`deviceMemory`、`plugins`、`mimeTypes`、`userAgentData`、`connection` |
| `screen` | `width`、`height`、`availWidth`、`availHeight`、`colorDepth`、`pixelDepth`、`orientation` |
| `window` | `screenX`、`screenY`、`outerWidth`、`outerHeight`、`devicePixelRatio`、`innerWidth`、`innerHeight` |
| `webgl` | `VENDOR`、`RENDERER`、`VERSION`、`UNMASKED_VENDOR_WEBGL`、`UNMASKED_RENDERER_WEBGL`、各项上限值 |
| `webgl2` | `MAX_COMBINED_UNIFORM_BLOCKS`、`MAX_DRAW_BUFFERS` 等 |
| `canvas` | `toDataURL.png`、`toDataURL.jpeg`、`toDataURL.webp` 固定返回值 |
| `fonts` | 字体检测列表 |
| `timezone` | 默认 `Asia/Shanghai` |
| `locale` | 默认 `zh-CN` |

### 合并覆盖

```python
fp = LengJingEngine.Fingerprint.chrome156_win64().merge({
    "navigator": {
        "userAgent": (
            "Mozilla/5.0 (Windows NT 10.0; Win64; x64) "
            "AppleWebKit/537.36 (KHTML, like Gecko) Chrome/156.0.0.0 Safari/537.36"
        ),
        "languages": ["zh-CN", "zh"],
        "hardwareConcurrency": 8,
    },
    "screen": {"width": 1920, "height": 1080},
    "timezone": "Asia/Shanghai",
    "locale": "zh-CN",
})
```

规则：

- 嵌套字典递归合并；
- 列表、字符串、数字、布尔值直接覆盖；
- `Runtime` 会在合并后执行派生字段计算（如根据 UA 推导 `appVersion`、修复 `userAgentData` 默认值等）。

也可以直接传字典：

```python
runtime = LengJingEngine.Runtime(fingerprint={"navigator": {"userAgent": "..."}})
```

### 校验

```python
messages = fp.validate()
if messages:
    print("\n".join(messages))
```

`validate()` 返回一致性诊断列表，空列表表示通过。

### 时区与 locale 注意

- V8/ICU 的时区和 locale 是进程级设置；
- 同一进程首次创建 Runtime 时设置的 `timezone`/`locale` 会生效，之后不同值会被忽略并打印提示；
- 需要多个不同时区指纹时，使用多进程，而不是同一进程创建多个 Runtime。

---

## 2. 时间语义

### 逻辑时间模式（默认）

- 事件循环维护虚拟时钟，由 `ctx.advance(ms)`、`ctx.sleep(ms)`、`ctx.tick(ms)` 推进；
- `Date.now()` / `new Date()` 读取按逻辑步进递增，避免脚本看到时间冻结；
- 定时器按虚拟时间排序；
- 适合确定性签名、反自动化检测和时间类挑战脚本。

### 系统时间模式

```python
LengJingEngine.Runtime(time_mode="system")
# 或
LengJingEngine.Runtime(config={"time_mode": "system"})
```

使用真实系统时间；`ctx.sleep(ms)` 会真实阻塞等待。

---

## 3. 浏览器全局环境

### Window / BOM

已提供常用 BOM：

- `window` / `self` / `top` / `parent` / `frames` 基础关系
- `navigator`、`screen`、`location`、`history`
- `localStorage`、`sessionStorage`
- `performance`（`now`、`timeOrigin`、`memory` 等）
- `console`（`log/warn/error/info/debug/...`）
- `setTimeout`、`setInterval`、`clearTimeout`、`clearInterval`、`requestAnimationFrame`
- `atob` / `btoa`
- `chrome.loadTimes()` / `chrome.csi()` / `chrome.app`
- 常见全局构造器与 Window 自有属性表面

`navigator` 还包含：

- `plugins`、`mimeTypes`
- `userAgentData`（含 `brands`、`fullVersionList`、`platform`、`getHighEntropyValues`）
- `connection`
- `storage`、`mediaDevices`、`permissions`、`sendBeacon` 等轻量对象/函数

### Location / Navigation

- `location.href` 修改或调用 `location.assign/ reload` 会记录导航请求；
- 可通过 `__lengjing__.page.navigation()` 查看，`__lengjing__.page.clearNavigation()` 清除；
- `ctx.navigate(url)` 是 Python 侧真正通过 `//net` 加载页面的入口。

### Storage / IndexedDB

- `localStorage`、`sessionStorage`：内存键值存储，支持 `length`、`key()`、`getItem`、`setItem`、`removeItem`、`clear`；
- IndexedDB：内存实现，支持 `open`、`createObjectStore`、`transaction`、`objectStore`、`get/put/delete` 和常见事件；
- Cookie：内存 Cookie Jar（见 [网络能力](network.md)）。

所有状态默认不落盘，Context 关闭即释放。

---

## 4. DOM 与 CSSOM

### DOM

轻量 DOM 实现覆盖常见页面脚本操作：

- 解析 HTML 字符串、`documentElement` / `head` / `body`
- 节点创建与插入：`createElement`、`createTextNode`、`createComment`、`createDocumentFragment`、`appendChild`、`insertBefore`、`removeChild`、`cloneNode`
- 属性操作：`getAttribute`、`setAttribute`、`removeAttribute`、`hasAttribute`、`id`、`className`、`src`、`href`、`type`、`value` 等
- 内容与集合：`innerHTML`、`outerHTML`、`textContent`、`innerText`、`children`、`childNodes`
- 查询：`getElementById`、`getElementsByTagName`、`getElementsByClassName`、`querySelector`、`querySelectorAll`
- `classList`、`dataset`、`style`
- 事件：`addEventListener`、`removeEventListener`、`dispatchEvent`、`onclick`/`onload` 等事件属性

### iframe

- 未挂载 iframe 的 `contentWindow` 返回 `null`；
- 挂载后返回带独立构造函数/原型关系的 Window 风格对象；
- 用于兼容 iframe 环境检测和跨窗口属性读取。

### CSSStyleDeclaration / getComputedStyle

`compat_shims.inc` 根据采集的数据构建：

- `CSSStyleDeclaration` 原型与实例；
- 数值/驼峰/短横线属性访问；
- `getPropertyValue`、`setProperty`、`removeProperty`、`item`；
- `getComputedStyle(element)` 返回样式对象。

注意：这不是完整 CSS 引擎，`getComputedStyle` 返回的是数据模型，不是布局计算后的真实样式。

---

## 5. 兼容层（compat shims）

### 作用

部分风控脚本会检查：

- 某些 Web API 是否存在；
- 函数的 `name` / `length` / `toString`；
- 原型链和属性 descriptor；
- `window` 自有属性表面；
- CSSStyleDeclaration / getComputedStyle 行为；
- iframe `contentWindow` 语义。

`InstallCompatShims` 在 Context 初始化后执行：

1. 补齐缺失的 Window 函数/对象/构造器；
2. 安装 CSSStyleDeclaration 与 getComputedStyle；
3. 改进 iframe contentWindow 行为；
4. 对齐一部分原生方法原型形态。

### 数据和代码生成

相关文件：

```text
tools/
├─ gen_compat_shims.py
└─ compat_data/
   ├─ probe_spec.json
   ├─ real_missing_win.json
   ├─ real_cs_iframe.json
   ├─ real_cs_trace.json
   └─ iframe_shim.js
```

生成或更新 `src/env/compat_shims.inc`：

```powershell
python tools\gen_compat_shims.py
```

生成后的 `compat_shims.inc` 已提交在源码树中，正常构建无需每次运行生成器。

---

## 6. WebCrypto

`crypto.subtle` 支持：

- 摘要：`SHA-1`、`SHA-256`、`SHA-384`、`SHA-512`
- HMAC：`HMAC`（SHA 系列）
- AES：`AES-GCM`、`AES-CBC`、`AES-CTR`
- 密钥派生：`PBKDF2`、`HKDF`
- 随机数：`crypto.getRandomValues`、`crypto.randomUUID`
- 密钥导入/导出基础操作

当前未完整实现：

- RSA / ECDSA / ECDH / Ed25519 / X25519
- JWK 完整互操作
- 部分算法参数边界

使用示例：

```js
const data = new TextEncoder().encode("hello");
const digest = await crypto.subtle.digest("SHA-256", data);
```

---

## 7. Canvas / WebGL / Audio

### Canvas 2D

- 提供 Canvas 元素与 `CanvasRenderingContext2D`；
- 支持常见绘制 API：`fillRect`、`strokeRect`、`fillText`、`arc`、`beginPath`、`stroke`、`fill`、`drawImage`、渐变等；
- `toDataURL("image/png" | "image/jpeg" | "image/webp")` 默认返回 Profile 中的固定值（若未配置则返回稳定值）；
- `getImageData` 返回确定性数据模型；
- 可通过 `fingerprint["canvas"]["toDataURL"]["png"]` 覆盖返回的 Data URL。

示例：

```python
environment = {
    "canvas": {
        "toDataURL": {
            "png": "data:image/png;base64,...."
        }
    }
}
```

### WebGL

提供 `WebGLRenderingContext` / `WebGL2RenderingContext` 的参数模型：

- `getParameter` 返回 Profile 中配置的 `VENDOR`、`RENDERER`、上限值等；
- `getExtension` 支持常见扩展；
- `getSupportedExtensions`；
- shader/program/buffer/texture 等接口提供轻量实现；
- `readPixels` 返回确定性零/模型数据。

能力边界：不执行真实 GPU 渲染。

### Audio

提供 `AudioContext` / `OfflineAudioContext` 的确定性模型：

- `createOscillator`、`createGain`、`createAnalyser`、`createBufferSource` 等；
- `OfflineAudioContext.startRendering()` 返回稳定音频数据；
- 采样率、声道等参数可在 Profile 中覆盖。

能力边界：不运行真实 DSP 音频管线。

---

## 8. 反检测实践建议

1. **优先使用真实页面加载路径**：`page.load` / `navigate` 生成完整 DOM、脚本顺序和 `currentScript`，不要在空白 context 中孤立执行大段安全脚本。
2. **使用 `wrapNative` 构造浏览器风格函数**：保持 `name`、`length`、构造调用和原型外观。
3. **保持指纹内部一致**：UA、`userAgentData`、`platform`、`screen`、WebGL renderer 应来自同一设备画像。
4. **时间模式匹配目标**：反自动化脚本可能检查时间差；逻辑时间适合离线确定性和指纹场景，需要真实耗时行为时使用 `time_mode="system"`。
5. **核对脚本访问的环境属性**：使用 `LENGJING_ENGINE_TRACE_DOM=1` 观察缺失 DOM API 或异常调用点。
6. **不要盲目堆砌补丁**：先定位脚本实际读取的字段，最小化修改，避免引入新的可检测表面。
7. **注意 iframe/跨窗口语义**：检测脚本会检查未挂载 iframe 的 `contentWindow === null` 以及挂载后的原型关系。

---

## 9. 已知边界

- 不提供完整 HTML5 解析器、CSS 布局和盒模型；
- Canvas/WebGL/Audio 是确定性模型，不保证与真实 GPU/DSP 像素级一致；
- DOM wrapper 和部分集合原型行为仍在 M5 继续对齐；
- 缺失的 API 按目标脚本需要逐步补充，不是完整浏览器 polyfill；
- 不同 Context 之间的状态隔离，不会自动共享 Cookie/Storage；
- 时区/locale 在单进程内全局生效。

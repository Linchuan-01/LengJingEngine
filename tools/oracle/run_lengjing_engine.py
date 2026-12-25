"""Run the shape probe inside LengJingEngine and print the JSON report."""

import json
import pathlib
import sys

OUT_DIR = (
    sys.argv[1]
    if len(sys.argv) > 1
    else r"E:\SoftWare\chromium-156.0.8078.47.1\src\out\Mirage"
)
sys.path.insert(0, OUT_DIR)

import LengJingEngine  # noqa: E402

PROBE = pathlib.Path(__file__).with_name("probe.js").read_text(encoding="utf-8")


def main():
    with LengJingEngine.Runtime() as rt:
        ctx = rt.new_context(url="https://example.com/")
        report = ctx.eval(PROBE)
        print(json.dumps(json.loads(report), indent=2, ensure_ascii=False))
        ctx.close()


if __name__ == "__main__":
    main()

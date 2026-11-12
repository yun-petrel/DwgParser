# AI生成
#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
gates.py - tools/gates/gates.ps1 的纯 Python 等价实现。

为什么需要它
------------
在受限环境（agent 沙箱、部分 CI）中，Windows PowerShell 5.1 无法通过 `&` 调用
native exe：`$LASTEXITCODE` 恒为 null，`& DwgParser.Cli.exe` 甚至报
"Cannot run a document in the middle of a pipeline"。结果是 gates.ps1 全线
假红（表现为 BLOCKED/FAIL，而非真实回归）。

bash 与 Python 的 subprocess 都能正常启动 exe。因此本脚本用同一套判据重写，
让十二门在 PowerShell 受限时依然可跑。

判据与 gates.ps1 逐门对齐：PASS / FAIL(原因) / BLOCKED(缺依赖)；任一
FAIL/BLOCKED 则退出码 1（无 fixture 时 G2-G4 必须 BLOCKED，不得报绿）。
缺依赖一律报 BLOCKED 而非 FAIL——包括 tests 未构建时的 G7/G12。

用法
----
    python tools/gates/gates.py                  # 跑全部十二门（约 136s）
    python tools/gates/gates.py --gate fast      # 日常快检档（约 50s）
    python tools/gates/gates.py --gate G2,G3,G4  # 只跑指定门（依赖产物时自动前置 G1）
    python tools/gates/gates.py --gate list      # 列出可用门与档位
    python tools/gates/gates.py --json r.json    # 追加机器可读报告
    python tools/gates/gates.py --clean          # 跑完清理 out/gate 产物
    python tools/gates/gates.py --repo E:\\Project\\DwgParser

档位
----
    all   : G1..G12 全量
    fast  : G1,G2,G3,G4,G7,G11,G12（跳过最慢的 G8 跨版本矩阵与 G9/G10 冒烟）

注意
----
1. 需要自建产物：本脚本不隐式 restore，G1 的 `dotnet build` 会自行完成还原。
   CLI 未构建时 G2-G4、G8-G12 报 BLOCKED；tests 未构建时 G7/G12 报 BLOCKED。
2. 中文路径一律用 subprocess 列表参数传递（CreateProcessW，Unicode 安全）。
   切勿改成 shell 字符串拼接，bash 直传中文路径给 exe 会静默丢编码。
3. 产物写入 out/gate/，与 gates.ps1 一致；不触碰 out/base/manifest.json。
"""

from concurrent.futures import ThreadPoolExecutor

import argparse
import hashlib
import json
import math
import os
import re
import shutil
import subprocess
import sys
import threading
import time

REPO = ""
DOTNET = ""
CLI = ""
TESTS_EXE = ""
GATE_DIR = ""
ENV = {}
RESULTS = []
JOBS = 8
LOCK = threading.Lock()
TIMINGS = {}

FAST_GATES = ["G1", "G2", "G3", "G4", "G7", "G11", "G12"]
# CI 档：只含零外部 fixture 依赖的门（干净机器/无外网/项目外源图缺失时仍可跑）
CI_GATES = ["G1", "G5", "G6", "G7"]
# 门级并行簇：产物文件名互不重叠、不争用 dotnet 构建/运行目录
PARALLEL_GATES = ["G2", "G3", "G4", "G5", "G6", "G8", "G9", "G10", "G11"]


# --------------------------------------------------------------------------
# 基础设施
# --------------------------------------------------------------------------
def prepare_env():
    """补齐 NuGet 计算计算机级配置目录所需的环境变量，并禁用 MSBuild 节点复用。"""
    env = dict(os.environ)
    expected = {
        "ProgramFiles": r"C:\Program Files",
        "ProgramFiles(x86)": r"C:\Program Files (x86)",
        "CommonProgramFiles": r"C:\Program Files\Common Files",
        "CommonProgramFiles(x86)": r"C:\Program Files (x86)\Common Files",
    }
    for key, val in expected.items():
        if not env.get(key):
            env[key] = val
    env["MSBUILDDISABLENODEREUSE"] = "1"
    return env


def add(gate, status, detail):
    with LOCK:
        RESULTS.append((gate, status, detail))
        print("[{0}] {1}  {2}".format(status, gate, detail), flush=True)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def run(args, timeout=None):
    """执行外部命令，返回 (rc, 合并输出)。中文路径安全（list 参数）。"""
    try:
        proc = subprocess.run(
            args, cwd=REPO, env=ENV, capture_output=True, text=True,
            encoding="utf-8", errors="replace", timeout=timeout,
        )
        return proc.returncode, (proc.stdout or "") + (proc.stderr or "")
    except FileNotFoundError:
        return -1, "命令不存在: " + str(args[0])
    except subprocess.TimeoutExpired:
        return -2, "超时: " + " ".join(str(a) for a in args)


def load_json(path):
    try:
        with open(path, encoding="utf-8-sig") as fh:
            return json.load(fh)
    except Exception:
        return None


def manifest():
    path = os.path.join(REPO, "out", "base", "manifest.json")
    if not os.path.exists(path):
        return None
    data = load_json(path)
    if not isinstance(data, dict):
        return None
    return data


def fixtures():
    data = manifest()
    if data is None:
        return None
    items = data.get("fixtures")
    return items if isinstance(items, list) else None


def src_of(fx):
    src = fx.get("source") or ""
    return src if os.path.isabs(src) else os.path.join(REPO, src)


def base_of(fx, key):
    """manifest 里的相对路径（json/svg/pngL）解析为绝对路径。"""
    val = fx.get(key) or ""
    return val if os.path.isabs(val) else os.path.join(REPO, val)


def cli_ready():
    return os.path.exists(CLI)


def tests_ready():
    return os.path.exists(TESTS_EXE)


# --------------------------------------------------------------------------
# G1: 构建（0 警告 0 错误）
# --------------------------------------------------------------------------
def gate_g1():
    rc, out = run([DOTNET, "build", "DwgParser.sln", "-warnaserror",
                   "--no-incremental", "-nodeReuse:false"], timeout=1800)
    warns = len(re.findall(r": warning ", out))
    errors = len(re.findall(r": error ", out))
    if rc != 0 or errors > 0 or warns > 0:
        add("G1", "FAIL", "build rc={0} errors={1} warnings={2}".format(rc, errors, warns))
        return False
    add("G1", "PASS", "dotnet build -warnaserror --no-incremental（0 警告 0 错误）")
    return True


# --------------------------------------------------------------------------
# G2: JSON 结构快照 = 基线
# --------------------------------------------------------------------------
def gate_g2():
    fx = fixtures()
    if fx is None:
        add("G2", "BLOCKED", "out/base/manifest.json 缺失")
        return
    if not cli_ready():
        add("G2", "BLOCKED", "CLI 未构建")
        return
    bad = []
    for f in fx:
        stem, src = f.get("stem"), src_of(f)
        if not os.path.exists(src):
            bad.append(stem + ":fixture缺失(BLOCKED)")
            continue
        out_json = os.path.join(GATE_DIR, stem + ".json")
        rc, _ = run([CLI, src, "--json", out_json], timeout=600)
        if rc != 0:
            bad.append("{0}:run rc={1}".format(stem, rc))
            continue
        base = base_of(f, "json")
        if (not os.path.exists(base)) or sha256(out_json) != sha256(base):
            bad.append(stem + ":json≠基线")
    if bad:
        add("G2", "FAIL", "; ".join(bad))
    else:
        add("G2", "PASS", "JSON 结构快照=基线（{0} fixture）".format(len(fx)))


# --------------------------------------------------------------------------
# G3: SVG 渲染快照 = 基线
# --------------------------------------------------------------------------
def gate_g3():
    fx = fixtures()
    if fx is None:
        add("G3", "BLOCKED", "out/base/manifest.json 缺失")
        return
    if not cli_ready():
        add("G3", "BLOCKED", "CLI 未构建")
        return
    bad = []
    for f in fx:
        stem, src = f.get("stem"), src_of(f)
        if not os.path.exists(src):
            bad.append(stem + ":fixture缺失(BLOCKED)")
            continue
        out_svg = os.path.join(GATE_DIR, stem + ".svg")
        rc, _ = run([CLI, src, "--svg", out_svg], timeout=600)
        if rc != 0:
            bad.append("{0}:run rc={1}".format(stem, rc))
            continue
        base = base_of(f, "svg")
        if (not os.path.exists(base)) or sha256(out_svg) != sha256(base):
            bad.append(stem + ":svg≠基线")
    if bad:
        add("G3", "FAIL", "; ".join(bad))
    else:
        add("G3", "PASS", "SVG 渲染快照=基线（{0} fixture）".format(len(fx)))


# --------------------------------------------------------------------------
# G4: 同版本 convert 逐字节 = 源
# --------------------------------------------------------------------------
def gate_g4():
    fx = fixtures()
    if fx is None:
        add("G4", "BLOCKED", "out/base/manifest.json 缺失")
        return
    if not cli_ready():
        add("G4", "BLOCKED", "CLI 未构建")
        return
    bad = []
    for f in fx:
        stem, src = f.get("stem"), src_of(f)
        if not os.path.exists(src):
            bad.append(stem + ":fixture缺失(BLOCKED)")
            continue
        out_dwg = os.path.join(GATE_DIR, stem + ".conv.dwg")
        rc, _ = run([CLI, src, "--convert", str(f.get("sourceVersion")),
                     "--output", out_dwg], timeout=600)
        if rc != 0:
            bad.append("{0}:run rc={1}".format(stem, rc))
            continue
        if sha256(out_dwg) != sha256(src):
            bad.append(stem + ":convert≠源")
    if bad:
        add("G4", "FAIL", "; ".join(bad))
    else:
        add("G4", "PASS", "同版本 convert 逐字节=源（{0} fixture）".format(len(fx)))


# --------------------------------------------------------------------------
# G5: 全仓 *.cs <= 800 行（仅四个产品项目，与 gates.ps1 一致）
# --------------------------------------------------------------------------
def gate_g5():
    roots = ["DwgParser.Core", "DwgParser.Rendering",
             "DwgParser.Cli", "DwgParser.WinForms"]
    bad = []
    for root in roots:
        base = os.path.join(REPO, root)
        if not os.path.isdir(base):
            continue
        for dirpath, _dirnames, filenames in os.walk(base):
            for name in filenames:
                if not name.lower().endswith(".cs"):
                    continue
                path = os.path.join(dirpath, name)
                try:
                    with open(path, encoding="utf-8-sig", errors="replace") as fh:
                        lines = sum(1 for _ in fh)
                except OSError:
                    continue
                if lines > 800:
                    bad.append("{0}={1}行".format(name, lines))
    if bad:
        add("G5", "FAIL", "; ".join(bad))
    else:
        add("G5", "PASS", "全仓 *.cs ≤ 800 行")


# --------------------------------------------------------------------------
# G6: 依赖方向单向（Rendering -> Core）
# --------------------------------------------------------------------------
def gate_g6():
    bad = []
    core_dir = os.path.join(REPO, "DwgParser.Core")
    hits = []
    for dirpath, _dirnames, filenames in os.walk(core_dir):
        for name in filenames:
            if not name.lower().endswith(".cs"):
                continue
            path = os.path.join(dirpath, name)
            try:
                text = open(path, encoding="utf-8-sig", errors="replace").read()
            except OSError:
                continue
            if re.search(r"using\s+DwgParser\.Rendering", text):
                hits.append(path)
    if hits:
        bad.append("Core 引用 Rendering: " + "; ".join(hits[:3]))

    proj = os.path.join(core_dir, "DwgParser.Core.csproj")
    if os.path.exists(proj):
        text = open(proj, encoding="utf-8-sig", errors="replace").read()
        if re.search(r'ProjectReference\s+Include="[^"]*Rendering', text):
            bad.append("Core.csproj 引用 Rendering")

    device_files = [
        "DwgParser.Rendering/PngDrawDevice.cs",
        "DwgParser.Core/Render/Draw/SvgDrawDevice.cs",
        "DwgParser.Core/Render/Draw/RecordingDrawDevice.cs",
    ]
    for rel in device_files:
        path = os.path.join(REPO, rel.replace("/", os.sep))
        if os.path.exists(path):
            text = open(path, encoding="utf-8-sig", errors="replace").read()
            if "FrameRenderer" in text:
                bad.append(rel + " 反向引用 FrameRenderer")

    if bad:
        add("G6", "FAIL", "; ".join(bad))
    else:
        add("G6", "PASS", "依赖方向单向（Rendering→Core）")


# --------------------------------------------------------------------------
# G7: tests 全量不变量
# --------------------------------------------------------------------------
def gate_g7():
    if not tests_ready():
        add("G7", "BLOCKED", "tests 未构建（先跑 G1）")
        return
    rc, out = run([DOTNET, "run", "--project", "tests/DwgParser.Tests",
                   "-c", "Debug", "--no-build"], timeout=1800)
    tail = [ln for ln in out.strip().splitlines() if ln.strip()][-1:] or [""]
    if rc != 0:
        add("G7", "FAIL", "tests rc={0} {1}".format(rc, tail[0]))
        return
    add("G7", "PASS", "tests 全量不变量 rc=0（{0}）".format(tail[0]))


# --------------------------------------------------------------------------
# G8: 跨版本转换 x 自消费棘轮
# --------------------------------------------------------------------------
VERSIONS = ["AC1015", "AC1018", "AC1021", "AC1024", "AC1027", "AC1032"]


def _g8_combo(f, ver, src_json):
    """单组 fixture x 版本：转换 → 回读 → 比对 ltscale/celtscale。线程安全（独立产物、独立子进程）。"""
    stem, src = f.get("stem"), src_of(f)
    combo = "{0}:{1}".format(stem, ver)
    out_dwg = os.path.join(GATE_DIR, "{0}.g8.{1}.dwg".format(stem, ver))
    reread = os.path.join(GATE_DIR, "{0}.g8.{1}.json".format(stem, ver))
    bad = None
    rc, _ = run([CLI, src, "--convert", ver, "--output", out_dwg], timeout=600)
    if rc != 0:
        bad = "convert rc={0}".format(rc)
    else:
        rc, _ = run([CLI, out_dwg, "--json", reread], timeout=600)
        if rc != 0:
            bad = "reread rc={0}".format(rc)
        else:
            rj = load_json(reread)
            if rj and src_json:
                for key in ("ltscale", "celtscale"):
                    sv, rv = src_json.get(key), rj.get(key)
                    if sv is not None and rv is not None and sv != rv:
                        bad = "{0} 退化 {1}->{2}".format(key, sv, rv)
    return combo, bad


def gate_g8():
    data = manifest()
    if data is None:
        add("G8", "BLOCKED", "out/base/manifest.json 缺失")
        return
    if not cli_ready():
        add("G8", "BLOCKED", "CLI 未构建")
        return
    fx = data.get("fixtures") or []
    known = set(data.get("g8KnownBad") or [])
    new_bad, known_bad, recovered = [], [], []

    combos = []
    for f in fx:
        src = src_of(f)
        if not os.path.exists(src):
            continue
        src_json = load_json(base_of(f, "json"))
        for ver in VERSIONS:
            combos.append((f, ver, src_json))

    t_g8 = time.time()
    # 并行：每组独立产物路径、独立子进程，互不共享状态；--jobs 1 即等价串行
    workers = max(1, min(JOBS, len(combos) or 1))
    if workers == 1:
        results = [_g8_combo(f, ver, sj) for f, ver, sj in combos]
    else:
        with ThreadPoolExecutor(max_workers=workers) as pool:
            results = list(pool.map(lambda t: _g8_combo(*t), combos))
    cost = time.time() - t_g8

    for combo, bad in results:
        if bad:
            (known_bad if combo in known else new_bad).append(
                "{0}({1} {2})".format(combo, bad, "已知坏" if combo in known else "新坏"))
        elif combo in known:
            recovered.append(combo)

    if recovered:
        add("G8", "FAIL", "组合已修复但仍在 g8KnownBad 名单（请摘除）: " + "; ".join(recovered))
    elif new_bad:
        add("G8", "FAIL", "新坏组合: " + "; ".join(new_bad))
    else:
        add("G8", "PASS", "跨版本矩阵 {0}x{1}（已知坏挂名单 {2} 项，并行 {3} 路，{4:.1f}s）".format(
            len(fx), len(VERSIONS), len(known_bad), workers, cost))


# --------------------------------------------------------------------------
# G9: 编辑回路（setText / 三算子 / 负例 rc=2 / --edit-attr）
# --------------------------------------------------------------------------
def _wjson(path, obj):
    with open(path, "w", encoding="utf-8") as fh:
        json.dump(obj, fh, ensure_ascii=False)


def gate_g9():
    fx = fixtures()
    if fx is None:
        add("G9", "BLOCKED", "out/base/manifest.json 缺失")
        return
    if not cli_ready():
        add("G9", "BLOCKED", "CLI 未构建")
        return
    by = {f.get("stem"): f for f in fx}
    fail = []

    # 腿 1: mgf2_1015 setText + 腿 3 负例 + 腿 4 --edit-attr
    f1 = by.get("mgf2_1015")
    if f1 and os.path.exists(src_of(f1)):
        src1 = src_of(f1)
        insp_path = os.path.join(GATE_DIR, "g9inspect.json")
        rc, _ = run([CLI, src1, "--inspect", insp_path, "--limit", "40"], timeout=600)
        insp = load_json(insp_path) if rc == 0 else None
        if insp is None:
            fail.append("mgf2 --inspect rc={0}".format(rc))
        else:
            cands = insp.get("candidates") or []
            cand = next((c for c in cands if "setText" in (c.get("ops") or [])), None)
            if not cand:
                fail.append("mgf2 无 setText 候选")
            else:
                ops1 = os.path.join(GATE_DIR, "g9ops1.json")
                _wjson(ops1, {"ops": [{"op": "setText", "handle": cand.get("handle"),
                                       "value": "G9 编辑门测试文本"}]})
                out1 = os.path.join(GATE_DIR, "g9out-mgf2.dwg")
                rep1 = os.path.join(GATE_DIR, "g9rep-mgf2.json")
                rc, _ = run([CLI, src1, "--ops", ops1, "--output", out1,
                             "--report", rep1], timeout=600)
                if rc != 0:
                    fail.append("mgf2 setText rc={0}".format(rc))
                else:
                    re1 = os.path.join(GATE_DIR, "g9re-mgf2.json")
                    rc2, _ = run([CLI, out1, "--json", re1], timeout=600)
                    data = load_json(re1) if rc2 == 0 else None
                    if data is None:
                        fail.append("mgf2 回读 rc={0}".format(rc2))
                    else:
                        hit = next((e for e in (data.get("entities") or [])
                                    if e.get("handle") == cand.get("handle")), None)
                        if not hit or hit.get("text") != "G9 编辑门测试文本":
                            fail.append("mgf2 回读未见新值")

                # 腿 3: 负例（缺 --output 应 rc=2）
                rc_neg, _ = run([CLI, src1, "--ops", ops1,
                                 "--report", os.path.join(GATE_DIR, "g9r2.json")], timeout=600)
                if rc_neg != 2:
                    fail.append("负例（缺 output）rc={0} 应为 2".format(rc_neg))

            # 腿 4: --edit-attr 旧模式（原门仅在存在 setAttrib 候选时执行）
            ea = next((c for c in cands if "setAttrib" in (c.get("ops") or [])), None)
            if ea:
                eout = os.path.join(GATE_DIR, "g9ea.dwg")
                rc, _ = run([CLI, src1, "--edit-attr",
                             "{0}=G9ATTR".format(ea.get("handle")),
                             "--convert", "AC1015", "--output", eout], timeout=600)
                if rc != 0:
                    fail.append("edit-attr rc={0}".format(rc))
                else:
                    ej = os.path.join(GATE_DIR, "g9ea.json")
                    rc2, _ = run([CLI, eout, "--json", ej], timeout=600)
                    data = load_json(ej) if rc2 == 0 else None
                    if data is None:
                        fail.append("edit-attr 回读 rc={0}".format(rc2))
                    else:
                        hit = next((e for e in (data.get("entities") or [])
                                    if e.get("handle") == ea.get("handle")), None)
                        if not hit or hit.get("text") != "G9ATTR":
                            fail.append("edit-attr 回读未见新值")

    # 腿 2: kindee 三算子
    f2 = by.get("kindee测试260508")
    if f2 and os.path.exists(src_of(f2)):
        src2 = src_of(f2)
        insp2_path = os.path.join(GATE_DIR, "g9inspect2.json")
        rc, _ = run([CLI, src2, "--inspect", insp2_path], timeout=600)
        insp2 = load_json(insp2_path) if rc == 0 else None
        if insp2 is None:
            fail.append("kindee --inspect rc={0}".format(rc))
        else:
            cands2 = insp2.get("candidates") or []
            sa = next((c for c in cands2 if "setAttrib" in (c.get("ops") or [])), None)
            dl = next((c for c in cands2 if (c.get("ops") or []) == ["delete"]), None)
            if not sa or not dl:
                fail.append("kindee 缺 setAttrib/delete 候选")
            else:
                # 腿 2a: 取一枚 Line 候选供 moveEntity（改既有实体几何）腿用
                insp3_path = os.path.join(GATE_DIR, "g9inspect-line.json")
                rcL, _ = run([CLI, src2, "--inspect", insp3_path, "--kind", "Line",
                              "--limit", "4"], timeout=600)
                insp3 = load_json(insp3_path) if rcL == 0 else None
                # 须避开同单里被 delete 的那枚，否则它先被摘帧、moveEntity 回读即失踪
                ln = next((c for c in (insp3 or {}).get("candidates") or []
                           if c.get("handle") != dl.get("handle")), None)
                if ln is None:
                    fail.append("kindee 缺可平移的 Line 候选（moveEntity 腿）")
                ops2 = os.path.join(GATE_DIR, "g9ops2.json")
                ops_list = [
                    {"op": "setAttrib", "handle": sa.get("handle"), "text": "G9A", "tag": "G9TAG"},
                    {"op": "addMText", "x": 10.5, "y": 20.25, "value": "G9 新增注释", "height": 3.5},
                    {"op": "addPolyline", "closed": True,
                     "points": [[0, 0], [10, 0], [10, 5], [0, 5]]},
                    {"op": "addLine", "x1": 1, "y1": 2, "z1": 0, "x2": 11, "y2": 7, "z2": 0},
                    {"op": "addCircle", "cx": 20, "cy": 30, "radius": 4.5},
                    {"op": "addArc", "cx": -8, "cy": 6, "radius": 3, "start": 0, "end": 90},
                    {"op": "delete", "handle": dl.get("handle")},
                ]
                if ln:
                    ops_list.append({"op": "moveEntity", "handle": ln.get("handle"),
                                     "dx": 10, "dy": 5})
                _wjson(ops2, {"ops": ops_list})
                out2 = os.path.join(GATE_DIR, "g9out-kindee.dwg")
                rep2 = os.path.join(GATE_DIR, "g9rep-kindee.json")
                rc, _ = run([CLI, src2, "--ops", ops2, "--output", out2,
                             "--report", rep2], timeout=600)
                if rc != 0:
                    fail.append("kindee 三算子 rc={0}".format(rc))
                else:
                    rep = load_json(rep2)
                    if not rep or rep.get("written") is not True:
                        fail.append("kindee written=false")
                    bad = [o for o in (rep or {}).get("outcomes", [])
                           if o.get("status") != "Applied"]
                    if bad:
                        fail.append("kindee 未全 Applied: " + ";".join(
                            "{0}:{1}".format(o.get("op"), o.get("reason")) for o in bad))
                    re2 = os.path.join(GATE_DIR, "g9re-kindee.json")
                    rc2, _ = run([CLI, out2, "--json", re2], timeout=600)
                    data = load_json(re2) if rc2 == 0 else None
                    if data is None:
                        fail.append("kindee 回读 rc={0}".format(rc2))
                    else:
                        ents = data.get("entities") or []
                        ah = next((e for e in ents if e.get("handle") == sa.get("handle")), None)
                        if not ah or ah.get("tag") != "G9TAG":
                            fail.append("kindee setAttrib 回读未见新 tag")
                        if not any(e.get("text") == "G9 新增注释" for e in ents):
                            fail.append("kindee addMText 回读未见新增")
                        if any(e.get("handle") == dl.get("handle") for e in ents):
                            fail.append("kindee delete 回读仍存在")
                        want_poly = [[0, 0], [10, 0], [10, 5], [0, 5]]
                        poly_h = next((o.get("handle") for o in (rep or {}).get("outcomes", [])
                                       if o.get("op") == "addPolyline"), None)
                        ph = next((e for e in ents if e.get("handle") == poly_h), None)
                        if not poly_h or not ph:
                            fail.append("kindee addPolyline 回读未见新句柄")
                        elif ph.get("points") != want_poly or ph.get("closed") is not True:
                            fail.append("kindee addPolyline 回读顶点/闭合不合（{0} closed={1}）".format(
                                ph.get("points"), ph.get("closed")))

                        def near(a, b):
                            return a is not None and abs(a - b) <= 1e-9

                        def by_op(name):
                            h = next((o.get("handle") for o in (rep or {}).get("outcomes", [])
                                      if o.get("op") == name), None)
                            if not h:
                                return None
                            return next((e for e in ents if e.get("handle") == h), None)

                        le = by_op("addLine")
                        if not le or not near(le.get("start", [None, None])[0], 1) \
                                or not near(le.get("start", [None, None])[1], 2) \
                                or not near(le.get("end", [None, None])[0], 11) \
                                or not near(le.get("end", [None, None])[1], 7):
                            fail.append("kindee addLine 回读端点不合")
                        ce = by_op("addCircle")
                        if not ce or not near(ce.get("center", [None, None])[0], 20) \
                                or not near(ce.get("center", [None, None])[1], 30) \
                                or not near(ce.get("radius"), 4.5):
                            fail.append("kindee addCircle 回读圆心/半径不合")
                        ae = by_op("addArc")
                        if not ae or not near(ae.get("center", [None, None])[0], -8) \
                                or not near(ae.get("center", [None, None])[1], 6) \
                                or not near(ae.get("radius"), 3) \
                                or not near(ae.get("endAngle"), 1.5707963267948966):
                            fail.append("kindee addArc 回读圆心/半径/止角不合")

                        if ln:
                            base2 = load_json(base_of(f2, "json")) or {}
                            se = next((e for e in (base2.get("entities") or [])
                                       if e.get("handle") == ln.get("handle")), None)
                            me = next((e for e in ents
                                       if e.get("handle") == ln.get("handle")), None)
                            if not se or not me:
                                fail.append("kindee moveEntity 回读缺该枚实体")
                            elif not near(me.get("start", [None, None])[0],
                                          se["start"][0] + 10) \
                                    or not near(me.get("start", [None, None])[1],
                                                se["start"][1] + 5):
                                fail.append("kindee moveEntity 回读起点未按位移平移（{0}，源 {1}）".format(
                                    me.get("start"), se.get("start")))

                        # 腿 2c: setRadius / setEndpoint（细粒度几何改写，独立单）
                        insp4_path = os.path.join(GATE_DIR, "g9inspect-circle.json")
                        rcC, _ = run([CLI, src2, "--inspect", insp4_path, "--kind", "Circle",
                                      "--limit", "4"], timeout=600)
                        insp4 = load_json(insp4_path) if rcC == 0 else None
                        ci = next((c for c in (insp4 or {}).get("candidates") or []), None)
                        src_ents = (base2 or {}).get("entities") or []
                        sc = next((e for e in src_ents
                                   if e.get("handle") == (ci or {}).get("handle")), None)
                        sl = next((e for e in src_ents
                                   if e.get("handle") == ln.get("handle")), None)
                        if not ci or not sc or not sl:
                            fail.append("kindee 缺 setRadius/setEndpoint 腿候选或基线实体")
                        else:
                            new_r = (sc.get("radius") or 0) * 2.0
                            nx = sl["start"][0] + 1.0
                            ny = sl["start"][1] + 1.0
                            ops3 = os.path.join(GATE_DIR, "g9ops3.json")
                            _wjson(ops3, {"ops": [
                                {"op": "setRadius", "handle": ci.get("handle"),
                                 "radius": new_r},
                                {"op": "setEndpoint", "handle": ln.get("handle"),
                                 "end": "start", "x": nx, "y": ny},
                            ]})
                            out3 = os.path.join(GATE_DIR, "g9out-geom.dwg")
                            rep3 = os.path.join(GATE_DIR, "g9rep-geom.json")
                            rc3, _ = run([CLI, src2, "--ops", ops3, "--output", out3,
                                          "--report", rep3], timeout=600)
                            if rc3 != 0:
                                fail.append("geom 细粒度单 rc={0}".format(rc3))
                            else:
                                rp3 = load_json(rep3) or {}
                                bd3 = [o for o in (rp3.get("outcomes") or [])
                                       if o.get("status") != "Applied"]
                                if bd3:
                                    fail.append("geom 细粒度未全 Applied: " + ";".join(
                                        "{0}:{1}".format(o.get("op"), o.get("reason"))
                                        for o in bd3))
                                re3 = os.path.join(GATE_DIR, "g9re-geom.json")
                                rc4, _ = run([CLI, out3, "--json", re3], timeout=600)
                                d3 = load_json(re3) if rc4 == 0 else None
                                if d3 is None:
                                    fail.append("geom 回读 rc={0}".format(rc4))
                                else:
                                    e3 = d3.get("entities") or []
                                    c3 = next((e for e in e3
                                               if e.get("handle") == ci.get("handle")), None)
                                    l3 = next((e for e in e3
                                               if e.get("handle") == ln.get("handle")), None)
                                    if not c3 or abs((c3.get("radius") or 0) - new_r) > 1e-9:
                                        fail.append("setRadius 回读半径不合（{0} vs {1}）".format(
                                            (c3 or {}).get("radius"), new_r))
                                    elif not l3 or not near(l3["start"][0], nx)                                             or not near(l3["start"][1], ny):
                                        fail.append("setEndpoint 回读起点不合（{0} vs ({1},{2})）".format(
                                            (l3 or {}).get("start"), nx, ny))

                        # 腿 2d: movePolylineVertex（改既有 LWPOLYLINE 一枚顶点，凸度/闭合保真）
                        insp5_path = os.path.join(GATE_DIR, "g9inspect-poly.json")
                        rcP, _ = run([CLI, src2, "--inspect", insp5_path, "--kind",
                                      "LwPolyline", "--limit", "4"], timeout=600)
                        insp5 = load_json(insp5_path) if rcP == 0 else None
                        sp = next((c for c in (insp5 or {}).get("candidates") or []), None)
                        pol = next((e for e in src_ents
                                    if e.get("handle") == (sp or {}).get("handle")), None)
                        if not sp or not pol or len(pol.get("points") or []) < 2:
                            fail.append("kindee 缺 movePolylineVertex 腿候选或基线多段线")
                        else:
                            pts = pol["points"]
                            vx = pts[1][0] + 0.5
                            vy = pts[1][1] + 0.25
                            old_bulges = pol.get("bulges") or []
                            ops4 = os.path.join(GATE_DIR, "g9ops4.json")
                            _wjson(ops4, {"ops": [
                                {"op": "movePolylineVertex", "handle": sp.get("handle"),
                                 "index": 1, "x": vx, "y": vy},
                            ]})
                            out4 = os.path.join(GATE_DIR, "g9out-poly.dwg")
                            rep4 = os.path.join(GATE_DIR, "g9rep-poly.json")
                            rc5, _ = run([CLI, src2, "--ops", ops4, "--output", out4,
                                          "--report", rep4], timeout=600)
                            if rc5 != 0:
                                fail.append("多段线顶点单 rc={0}".format(rc5))
                            else:
                                re4 = os.path.join(GATE_DIR, "g9re-poly.json")
                                rc6, _ = run([CLI, out4, "--json", re4], timeout=600)
                                d4 = load_json(re4) if rc6 == 0 else None
                                if d4 is None:
                                    fail.append("多段线回读 rc={0}".format(rc6))
                                else:
                                    p4 = next((e for e in (d4.get("entities") or [])
                                               if e.get("handle") == sp.get("handle")), None)
                                    pts4 = (p4 or {}).get("points") or []
                                    if not p4 or len(pts4) != len(pts):
                                        fail.append("movePolylineVertex 回读顶点数不合")
                                    elif not near(pts4[1][0], vx) or not near(pts4[1][1], vy):
                                        fail.append("movePolylineVertex 回读 1 号顶点不合")
                                    elif len(p4.get("bulges") or []) != len(old_bulges) or any(
                                            abs(a - b) > 1e-9 for a, b in
                                            zip(p4.get("bulges") or [], old_bulges)):
                                        fail.append("movePolylineVertex 回读凸度流被带跑")
                                    elif bool(p4.get("closed")) != bool(pol.get("closed")):
                                        fail.append("movePolylineVertex 回读闭合标志被带跑")

                        # 腿 2e: moveEntity 打多段线（整枚平移）/ removePolylineVertex（删一枚顶点）
                        polys = [e for e in src_ents
                                 if (e.get("kind") or "") == "LwPolyline"
                                 and len(e.get("points") or []) >= 3]
                        if len(polys) < 2:
                            fail.append("kindee 缺多段线平移/删顶点腿候选")
                        else:
                            pm, pr = polys[0], polys[1]
                            pm0 = pm["points"]
                            pr0 = pr["points"]
                            ops5 = os.path.join(GATE_DIR, "g9ops5.json")
                            _wjson(ops5, {"ops": [
                                {"op": "moveEntity", "handle": pm.get("handle"),
                                 "dx": 10.0, "dy": 5.0},
                                {"op": "removePolylineVertex", "handle": pr.get("handle"),
                                 "index": 1},
                            ]})
                            out5 = os.path.join(GATE_DIR, "g9out-poly2.dwg")
                            rep5 = os.path.join(GATE_DIR, "g9rep-poly2.json")
                            rc7, _ = run([CLI, src2, "--ops", ops5, "--output", out5,
                                          "--report", rep5], timeout=600)
                            if rc7 != 0:
                                fail.append("多段线平移/删顶点单 rc={0}".format(rc7))
                            else:
                                re5 = os.path.join(GATE_DIR, "g9re-poly2.json")
                                rc8, _ = run([CLI, out5, "--json", re5], timeout=600)
                                d5 = load_json(re5) if rc8 == 0 else None
                                if d5 is None:
                                    fail.append("多段线平移/删顶点回读 rc={0}".format(rc8))
                                else:
                                    e5 = d5.get("entities") or []
                                    m5 = next((e for e in e5
                                               if e.get("handle") == pm.get("handle")), None)
                                    r5 = next((e for e in e5
                                               if e.get("handle") == pr.get("handle")), None)
                                    mp = (m5 or {}).get("points") or []
                                    rp = (r5 or {}).get("points") or []
                                    if len(mp) != len(pm0) or not mp or (
                                            not near(mp[0][0], pm0[0][0] + 10.0)
                                            or not near(mp[0][1], pm0[0][1] + 5.0)):
                                        fail.append("moveEntity 打多段线回读首点不合（{0}）".format(mp[:1]))
                                    elif len(rp) != len(pr0) - 1 or not rp or not near(
                                            rp[0][0], pr0[0][0]):
                                        fail.append("removePolylineVertex 回读顶点数/首点不合")

                        # 腿 2f: rotateEntity（绕基点旋转：直线端点 / 多段线顶点 / 弧圆心与起止角）
                        li_r = next((e for e in src_ents
                                     if (e.get("kind") or "") == "Line"), None)
                        pl_r = next((e for e in src_ents
                                     if (e.get("kind") or "") == "LwPolyline"
                                     and len(e.get("points") or []) >= 2), None)
                        ar_r = next((e for e in src_ents
                                     if (e.get("kind") or "") == "Arc"), None)
                        if not li_r or not pl_r or not ar_r:
                            fail.append("kindee 缺 rotateEntity 腿候选（Line/LwPolyline/Arc）")
                        else:
                            bx0, by0, deg0 = 0.0, 0.0, 90.0
                            th = math.radians(deg0)
                            cs, sn = math.cos(th), math.sin(th)

                            def _rot(x, y, _bx=bx0, _by=by0, _cs=cs, _sn=sn):
                                return (_bx + (x - _bx) * _cs - (y - _by) * _sn,
                                        _by + (x - _bx) * _sn + (y - _by) * _cs)

                            ls0 = _rot(li_r["start"][0], li_r["start"][1])
                            le0 = _rot(li_r["end"][0], li_r["end"][1])
                            pp0 = _rot(pl_r["points"][0][0], pl_r["points"][0][1])
                            ac0 = _rot(ar_r["center"][0], ar_r["center"][1])
                            two_pi = 2.0 * math.pi
                            sa0 = (ar_r["startAngle"] + th) % two_pi
                            ea0 = (ar_r["endAngle"] + th) % two_pi
                            ops6 = os.path.join(GATE_DIR, "g9ops6.json")
                            _wjson(ops6, {"ops": [
                                {"op": "rotateEntity", "handle": li_r.get("handle"),
                                 "bx": bx0, "by": by0, "angle": deg0},
                                {"op": "rotateEntity", "handle": pl_r.get("handle"),
                                 "bx": bx0, "by": by0, "angle": deg0},
                                {"op": "rotateEntity", "handle": ar_r.get("handle"),
                                 "bx": bx0, "by": by0, "angle": deg0},
                            ]})
                            out6 = os.path.join(GATE_DIR, "g9out-rot.dwg")
                            rep6 = os.path.join(GATE_DIR, "g9rep-rot.json")
                            rc9, _ = run([CLI, src2, "--ops", ops6, "--output", out6,
                                          "--report", rep6], timeout=600)
                            if rc9 != 0:
                                fail.append("旋转单 rc={0}".format(rc9))
                            else:
                                re6 = os.path.join(GATE_DIR, "g9re-rot.json")
                                rcA, _ = run([CLI, out6, "--json", re6], timeout=600)
                                d6 = load_json(re6) if rcA == 0 else None
                                if d6 is None:
                                    fail.append("旋转回读 rc={0}".format(rcA))
                                else:
                                    e6 = {e.get("handle"): e for e in (d6.get("entities") or [])}
                                    l6 = e6.get(li_r.get("handle"))
                                    p6 = e6.get(pl_r.get("handle"))
                                    a6 = e6.get(ar_r.get("handle"))
                                    if (not l6
                                            or not near(l6["start"][0], ls0[0])
                                            or not near(l6["start"][1], ls0[1])
                                            or not near(l6["end"][0], le0[0])):
                                        fail.append("rotateEntity 直线端点回读不合（{0}）".format(
                                            (l6 or {}).get("start")))
                                    elif (not p6
                                            or not near(p6["points"][0][0], pp0[0])
                                            or not near(p6["points"][0][1], pp0[1])
                                            or len(p6.get("bulges") or [])
                                            != len(pl_r.get("bulges") or [])
                                            or bool(p6.get("closed")) != bool(pl_r.get("closed"))):
                                        fail.append("rotateEntity 多段线首点/凸度/闭合不合")
                                    elif (not a6
                                            or not near(a6["center"][0], ac0[0])
                                            or not near(a6["center"][1], ac0[1])
                                            or not near(a6.get("startAngle") or 0.0, sa0)
                                            or not near(a6.get("endAngle") or 0.0, ea0)):
                                        fail.append("rotateEntity 弧圆心/起止角不合（{0}）".format(
                                            (a6 or {}).get("center")))

                            # 腿 2f-负例: 整圈旋转必须被拒且不落盘
                            ops7 = os.path.join(GATE_DIR, "g9ops7.json")
                            _wjson(ops7, {"ops": [
                                {"op": "rotateEntity", "handle": li_r.get("handle"),
                                 "bx": bx0, "by": by0, "angle": 360},
                            ]})
                            out7 = os.path.join(GATE_DIR, "g9out-rot-neg.dwg")
                            rep7 = os.path.join(GATE_DIR, "g9rep-rot-neg.json")
                            rcB, _ = run([CLI, src2, "--ops", ops7, "--output", out7,
                                          "--report", rep7], timeout=600)
                            if rcB == 0:
                                fail.append("整圈旋转负例未拒（rc=0）")
                            else:
                                g7 = load_json(rep7) or {}
                                oc7 = (g7.get("outcomes") or [{}])[0]
                                if oc7.get("status") != "Rejected":
                                    fail.append("整圈旋转负例状态非 Rejected（{0}）".format(
                                        oc7.get("status")))

                            # 腿 2g: scaleEntity（等比缩放：端点/圆心/顶点×k，半径与常数宽×k，角度/凸度不动）
                            k0 = 2.0
                            s_ls = (li_r["start"][0] * k0, li_r["start"][1] * k0)
                            s_le = (li_r["end"][0] * k0, li_r["end"][1] * k0)
                            s_pp = (pl_r["points"][0][0] * k0, pl_r["points"][0][1] * k0)
                            s_ac = (ar_r["center"][0] * k0, ar_r["center"][1] * k0)
                            cw0 = pl_r.get("constantWidth") or 0.0
                            ops8 = os.path.join(GATE_DIR, "g9ops8.json")
                            _wjson(ops8, {"ops": [
                                {"op": "scaleEntity", "handle": li_r.get("handle"),
                                 "bx": 0.0, "by": 0.0, "k": k0},
                                {"op": "scaleEntity", "handle": pl_r.get("handle"),
                                 "bx": 0.0, "by": 0.0, "k": k0},
                                {"op": "scaleEntity", "handle": ar_r.get("handle"),
                                 "bx": 0.0, "by": 0.0, "k": k0},
                            ]})
                            out8 = os.path.join(GATE_DIR, "g9out-scl.dwg")
                            rep8 = os.path.join(GATE_DIR, "g9rep-scl.json")
                            rcC, _ = run([CLI, src2, "--ops", ops8, "--output", out8,
                                          "--report", rep8], timeout=600)
                            if rcC != 0:
                                fail.append("缩放单 rc={0}".format(rcC))
                            else:
                                re8 = os.path.join(GATE_DIR, "g9re-scl.json")
                                rcD, _ = run([CLI, out8, "--json", re8], timeout=600)
                                d8 = load_json(re8) if rcD == 0 else None
                                if d8 is None:
                                    fail.append("缩放回读 rc={0}".format(rcD))
                                else:
                                    e8 = {e.get("handle"): e
                                          for e in (d8.get("entities") or [])}
                                    l8 = e8.get(li_r.get("handle"))
                                    p8 = e8.get(pl_r.get("handle"))
                                    a8 = e8.get(ar_r.get("handle"))
                                    if (not l8
                                            or not near(l8["start"][0], s_ls[0])
                                            or not near(l8["end"][0], s_le[0])
                                            or not near(l8["end"][1], s_le[1])):
                                        fail.append("scaleEntity 直线端点回读不合（{0}）".format(
                                            (l8 or {}).get("start")))
                                    elif (not p8
                                            or not near(p8["points"][0][0], s_pp[0])
                                            or not near(p8["points"][0][1], s_pp[1])
                                            or not near(p8.get("constantWidth") or 0.0, cw0 * k0)
                                            or len(p8.get("bulges") or [])
                                            != len(pl_r.get("bulges") or [])
                                            or bool(p8.get("closed")) != bool(pl_r.get("closed"))):
                                        fail.append("scaleEntity 多段线首点/常数宽/凸度/闭合不合")
                                    elif (not a8
                                            or not near(a8["center"][0], s_ac[0])
                                            or not near(a8["radius"],
                                                        (ar_r.get("radius") or 0.0) * k0)
                                            or not near(a8.get("startAngle") or 0.0,
                                                        ar_r["startAngle"])):
                                        fail.append("scaleEntity 弧圆心/半径/起止角不合（{0}）".format(
                                            (a8 or {}).get("center")))

                            # 腿 2h: mirrorEntity（关于过基点某方位角的直线镜像）
                            # 手性压测：旋转与缩放都不动的两项，镜像必须动 —— 弧起止角互换、凸度取反。
                            _a2 = 2.0 * math.radians(45.0)
                            _c2, _s2 = math.cos(_a2), math.sin(_a2)

                            def _nrm(a):
                                r = a % (2.0 * math.pi)
                                return r + 2.0 * math.pi if r < 0 else r

                            m_ls = (li_r["start"][0], -li_r["start"][1])          # 轴 0°：y 取反
                            m_le = (li_r["end"][0], -li_r["end"][1])
                            m_pp = (pl_r["points"][0][0] * _c2 + pl_r["points"][0][1] * _s2,
                                    pl_r["points"][0][0] * _s2 - pl_r["points"][0][1] * _c2)
                            m_plb = [(-b) for b in (pl_r.get("bulges") or [])]
                            m_ac = (ar_r["center"][0], -ar_r["center"][1])
                            m_as = _nrm(-ar_r["endAngle"])
                            m_ae = _nrm(-ar_r["startAngle"])
                            ops9 = os.path.join(GATE_DIR, "g9ops9.json")
                            _wjson(ops9, {"ops": [
                                {"op": "mirrorEntity", "handle": li_r.get("handle"),
                                 "bx": 0.0, "by": 0.0, "angle": 0.0},
                                {"op": "mirrorEntity", "handle": pl_r.get("handle"),
                                 "bx": 0.0, "by": 0.0, "angle": 45.0},
                                {"op": "mirrorEntity", "handle": ar_r.get("handle"),
                                 "bx": 0.0, "by": 0.0, "angle": 0.0},
                            ]})
                            out9 = os.path.join(GATE_DIR, "g9out-mir.dwg")
                            rep9 = os.path.join(GATE_DIR, "g9rep-mir.json")
                            rcE, _ = run([CLI, src2, "--ops", ops9, "--output", out9,
                                          "--report", rep9], timeout=600)
                            if rcE != 0:
                                fail.append("镜像单 rc={0}".format(rcE))
                            else:
                                re9 = os.path.join(GATE_DIR, "g9re-mir.json")
                                rcF, _ = run([CLI, out9, "--json", re9], timeout=600)
                                d9 = load_json(re9) if rcF == 0 else None
                                if d9 is None:
                                    fail.append("镜像回读 rc={0}".format(rcF))
                                else:
                                    e9 = {e.get("handle"): e
                                          for e in (d9.get("entities") or [])}
                                    l9 = e9.get(li_r.get("handle"))
                                    p9 = e9.get(pl_r.get("handle"))
                                    a9 = e9.get(ar_r.get("handle"))
                                    pb9 = p9.get("bulges") or [] if p9 else []
                                    if (not l9
                                            or not near(l9["start"][0], m_ls[0])
                                            or not near(l9["start"][1], m_ls[1])
                                            or not near(l9["end"][1], m_le[1])):
                                        fail.append("mirrorEntity 直线端点未按反射搬动（{0}）".format(
                                            (l9 or {}).get("start")))
                                    elif (not p9
                                            or not near(p9["points"][0][0], m_pp[0])
                                            or not near(p9["points"][0][1], m_pp[1])
                                            or len(pb9) != len(m_plb)
                                            or any(not near(a, b)
                                                   for a, b in zip(pb9, m_plb))
                                            or bool(p9.get("closed")) != bool(pl_r.get("closed"))):
                                        fail.append("mirrorEntity 多段线顶点/凸度取反/闭合不合（{0}/{1}）".format(
                                            (p9 or {}).get("points"), pb9))
                                    elif (not a9
                                            or not near(a9["center"][0], m_ac[0])
                                            or not near(a9["center"][1], m_ac[1])
                                            or not near(a9["radius"], ar_r.get("radius") or 0.0)
                                            or not near(a9.get("startAngle") or 0.0, m_as)
                                            or not near(a9.get("endAngle") or 0.0, m_ae)):
                                        fail.append("mirrorEntity 弧圆心/半径/起止角互换不合（{0}）".format(
                                            (a9 or {}).get("center")))

                            # 腿 2i: 同一句柄链式变换（累积仿射：先挪再转，最后只写一次几何段）
                            # 静默覆盖的老缺陷在这里会露出来 —— 若仍各自读原始几何，端点会落在只转不平移的位置。
                            c_ls = (-(li_r["start"][1] + 5.0), li_r["start"][0] + 10.0)
                            c_le = (-(li_r["end"][1] + 5.0), li_r["end"][0] + 10.0)
                            ops10 = os.path.join(GATE_DIR, "g9ops10.json")
                            _wjson(ops10, {"ops": [
                                {"op": "moveEntity", "handle": li_r.get("handle"),
                                 "dx": 10.0, "dy": 5.0},
                                {"op": "rotateEntity", "handle": li_r.get("handle"),
                                 "bx": 0.0, "by": 0.0, "angle": 90.0},
                            ]})
                            out10 = os.path.join(GATE_DIR, "g9out-chain.dwg")
                            rep10 = os.path.join(GATE_DIR, "g9rep-chain.json")
                            rcG, _ = run([CLI, src2, "--ops", ops10, "--output", out10,
                                          "--report", rep10], timeout=600)
                            if rcG != 0:
                                fail.append("链式变换单 rc={0}".format(rcG))
                            else:
                                oc10 = (load_json(rep10) or {}).get("outcomes") or []
                                if len(oc10) != 2 or any(o.get("status") != "Applied"
                                                        for o in oc10):
                                    fail.append("链式变换两条未都 Applied（{0}）".format(
                                        [o.get("status") for o in oc10]))
                                re10 = os.path.join(GATE_DIR, "g9re-chain.json")
                                rcH, _ = run([CLI, out10, "--json", re10], timeout=600)
                                d10 = load_json(re10) if rcH == 0 else None
                                if d10 is None:
                                    fail.append("链式回读 rc={0}".format(rcH))
                                else:
                                    e10 = {e.get("handle"): e
                                           for e in (d10.get("entities") or [])}
                                    l10 = e10.get(li_r.get("handle"))
                                    if (not l10
                                            or not near(l10["start"][0], c_ls[0])
                                            or not near(l10["start"][1], c_ls[1])
                                            or not near(l10["end"][0], c_le[0])
                                            or not near(l10["end"][1], c_le[1])):
                                        fail.append("链式变换（先挪再转）端点不合（{0}）".format(
                                            (l10 or {}).get("start")))

                            # 腿 2j: copyEntity（源逐位不动，新枚按位移搬动；层与颜色继承原件）
                            ops11 = os.path.join(GATE_DIR, "g9ops11.json")
                            _wjson(ops11, {"ops": [
                                {"op": "copyEntity", "handle": li_r.get("handle"),
                                 "dx": 10.0, "dy": 5.0},
                            ]})
                            out11 = os.path.join(GATE_DIR, "g9out-copy.dwg")
                            rep11 = os.path.join(GATE_DIR, "g9rep-copy.json")
                            rcI, _ = run([CLI, src2, "--ops", ops11, "--output", out11,
                                          "--report", rep11], timeout=600)
                            if rcI != 0:
                                fail.append("复制单 rc={0}".format(rcI))
                            else:
                                re11 = os.path.join(GATE_DIR, "g9re-copy.json")
                                rcJ, _ = run([CLI, out11, "--json", re11], timeout=600)
                                d11 = load_json(re11) if rcJ == 0 else None
                                if d11 is None:
                                    fail.append("复制回读 rc={0}".format(rcJ))
                                else:
                                    oc11 = (load_json(rep11) or {}).get("outcomes") or []
                                    nhv = oc11[0].get("handle") if oc11 else None
                                    nh = (format(int(nhv), "x") if isinstance(nhv, int)
                                          else str(nhv).lower())
                                    e11 = {e.get("handle"): e
                                           for e in (d11.get("entities") or [])}
                                    src0 = e11.get(li_r.get("handle"))
                                    cp = e11.get(nh) if nh else None
                                    if (not cp
                                            or not near(cp["start"][0], li_r["start"][0] + 10.0)
                                            or not near(cp["start"][1], li_r["start"][1] + 5.0)
                                            or not near(cp["end"][0], li_r["end"][0] + 10.0)
                                            or not near(cp["end"][1], li_r["end"][1] + 5.0)):
                                        fail.append("复制新枚端点不合（{0}）".format(
                                            (cp or {}).get("start")))
                                    if (not src0
                                            or not near(src0["start"][0], li_r["start"][0])
                                            or not near(src0["start"][1], li_r["start"][1])
                                            or not near(src0["end"][0], li_r["end"][0])):
                                        fail.append("复制动了源实体（{0}）".format(
                                            (src0 or {}).get("start")))

                            # 腿 2k: 阵列（矩形 2×2 铺满 / 环形 4 项绕原点 360°；源不动、副本逐枚对位）
                            # 副本句柄由写侧新分配，回读只能按几何匹配；凸度/常数宽/闭合须随角照抄。
                            ops12 = os.path.join(GATE_DIR, "g9ops12.json")
                            _wjson(ops12, {"ops": [
                                {"op": "arrayRectEntity", "handle": li_r.get("handle"),
                                 "rows": 2, "cols": 2, "dx": 10.0, "dy": 5.0},
                                {"op": "arrayPolarEntity", "handle": pl_r.get("handle"),
                                 "bx": 0.0, "by": 0.0, "count": 4, "angle": 360.0},
                            ]})
                            out12 = os.path.join(GATE_DIR, "g9out-array.dwg")
                            rep12 = os.path.join(GATE_DIR, "g9rep-array.json")
                            rcK, _ = run([CLI, src2, "--ops", ops12, "--output", out12,
                                          "--report", rep12], timeout=600)
                            if rcK != 0:
                                fail.append("阵列单 rc={0}".format(rcK))
                            else:
                                re12 = os.path.join(GATE_DIR, "g9re-array.json")
                                rcL, _ = run([CLI, out12, "--json", re12], timeout=600)
                                d12 = load_json(re12) if rcL == 0 else None
                                if d12 is None:
                                    fail.append("阵列回读 rc={0}".format(rcL))
                                else:
                                    oc12 = (load_json(rep12) or {}).get("outcomes") or []
                                    if (len(oc12) != 2
                                            or any(o.get("status") != "Applied"
                                                   for o in oc12)):
                                        fail.append("阵列单未双双 Applied（{0}）".format(
                                            [o.get("status") for o in oc12]))
                                    ents12 = d12.get("entities") or []
                                    by12 = {e.get("handle"): e for e in ents12}
                                    l12 = by12.get(li_r.get("handle"))
                                    p12 = by12.get(pl_r.get("handle"))
                                    if (not l12
                                            or not near(l12["start"][0], li_r["start"][0])
                                            or not near(l12["start"][1], li_r["start"][1])
                                            or not near(l12["end"][0], li_r["end"][0])):
                                        fail.append("阵列动了源直线（{0}）".format(
                                            (l12 or {}).get("start")))
                                    if (not p12
                                            or not near(p12["points"][0][0],
                                                        pl_r["points"][0][0])
                                            or not near(p12["points"][0][1],
                                                        pl_r["points"][0][1])):
                                        fail.append("阵列动了源多段线（{0}）".format(
                                            (p12 or {}).get("points")))
                                    src_h = {e.get("handle") for e in src_ents}
                                    new12 = [e for e in ents12
                                             if e.get("handle") not in src_h]
                                    if len(new12) != 6:
                                        fail.append("阵列新增 {0} 枚（应为 6）".format(
                                            len(new12)))
                                    rect_want = [
                                        ((li_r["start"][0] + 10.0, li_r["start"][1] + 5.0),
                                         (li_r["end"][0] + 10.0, li_r["end"][1] + 5.0)),
                                        ((li_r["start"][0] + 10.0, li_r["start"][1]),
                                         (li_r["end"][0] + 10.0, li_r["end"][1])),
                                        ((li_r["start"][0], li_r["start"][1] + 5.0),
                                         (li_r["end"][0], li_r["end"][1] + 5.0)),
                                    ]
                                    pool12 = list(new12)
                                    for ws, we in rect_want:
                                        hit = next((e for e in pool12
                                                    if e.get("kind") == "Line"
                                                    and near(e["start"][0], ws[0])
                                                    and near(e["start"][1], ws[1])
                                                    and near(e["end"][0], we[0])
                                                    and near(e["end"][1], we[1])), None)
                                        if hit is None:
                                            fail.append("矩形副本缺位（{0}）".format(ws))
                                        else:
                                            pool12.remove(hit)
                                    ppts = pl_r["points"]
                                    cwp = pl_r.get("constantWidth") or 0.0
                                    for deg in (90.0, 180.0, 270.0):
                                        rad = math.radians(deg)
                                        cc, ss = math.cos(rad), math.sin(rad)
                                        want = [(x * cc - y * ss, x * ss + y * cc)
                                                for (x, y) in ppts]
                                        hit = next((e for e in pool12
                                                    if e.get("kind") == "LwPolyline"
                                                    and len(e.get("points") or [])
                                                    == len(want)
                                                    and all(near(a[0], b[0])
                                                            and near(a[1], b[1])
                                                            for a, b in zip(
                                                                e.get("points") or [], want))
                                                    and [round(v, 12) for v in
                                                         (e.get("bulges") or [])]
                                                    == [round(v, 12) for v in
                                                        (pl_r.get("bulges") or [])]
                                                    and near(e.get("constantWidth") or 0.0, cwp)
                                                    and bool(e.get("closed"))
                                                    == bool(pl_r.get("closed"))), None)
                                        if hit is None:
                                            fail.append("环形副本缺位（{0}°）".format(deg))
                                        else:
                                            pool12.remove(hit)
                                    if pool12:
                                        fail.append("阵列有 {0} 枚副本未对上位置".format(
                                            len(pool12)))

                            # 腿 2l: offsetEntity（过给定点偏移复制：源不动，新枚等距平行/同心改半径）
                            c_r = next((e for e in src_ents
                                        if (e.get("kind") or "") == "Circle"), None)
                            if not c_r:
                                fail.append("kindee 缺 offsetEntity 圆候选")
                            else:
                                ldx0 = li_r["end"][0] - li_r["start"][0]
                                ldy0 = li_r["end"][1] - li_r["start"][1]
                                llen0 = math.hypot(ldx0, ldy0)
                                if llen0 < 1e-12:
                                    fail.append("offsetEntity 源直线退化")
                                else:
                                    onx0, ony0 = -ldy0 / llen0, ldx0 / llen0
                                    omid = ((li_r["start"][0] + li_r["end"][0]) * 0.5,
                                            (li_r["start"][1] + li_r["end"][1]) * 0.5)
                                    o_tx = omid[0] + onx0 * 5.0
                                    o_ty = omid[1] + ony0 * 5.0
                                    o_ls = (li_r["start"][0] + onx0 * 5.0,
                                            li_r["start"][1] + ony0 * 5.0)
                                    o_le = (li_r["end"][0] + onx0 * 5.0,
                                            li_r["end"][1] + ony0 * 5.0)
                                    c_cc = c_r["center"]
                                    c_r0 = c_r.get("radius") or 0.0
                                    c_want = c_r0 + 1.0
                                    a_cc = ar_r["center"]
                                    a_r0 = ar_r.get("radius") or 0.0
                                    a_want = a_r0 + 50.0
                                    ops13 = os.path.join(GATE_DIR, "g9ops13.json")
                                    _wjson(ops13, {"ops": [
                                        {"op": "offsetEntity", "handle": li_r.get("handle"),
                                         "tx": o_tx, "ty": o_ty},
                                        {"op": "offsetEntity", "handle": c_r.get("handle"),
                                         "tx": c_cc[0] + c_want, "ty": c_cc[1]},
                                        {"op": "offsetEntity", "handle": ar_r.get("handle"),
                                         "tx": a_cc[0] + a_want, "ty": a_cc[1]},
                                    ]})
                                    out13 = os.path.join(GATE_DIR, "g9out-offset.dwg")
                                    rep13 = os.path.join(GATE_DIR, "g9rep-offset.json")
                                    rcM, _ = run([CLI, src2, "--ops", ops13, "--output", out13,
                                                  "--report", rep13], timeout=600)
                                    if rcM != 0:
                                        fail.append("偏移单 rc={0}".format(rcM))
                                    else:
                                        re13 = os.path.join(GATE_DIR, "g9re-offset.json")
                                        rcN, _ = run([CLI, out13, "--json", re13], timeout=600)
                                        d13 = load_json(re13) if rcN == 0 else None
                                        if d13 is None:
                                            fail.append("偏移回读 rc={0}".format(rcN))
                                        else:
                                            oc13 = (load_json(rep13) or {}).get(
                                                "outcomes") or []
                                            if (len(oc13) != 3
                                                    or any(o.get("status") != "Applied"
                                                           for o in oc13)):
                                                fail.append("偏移单未三枚 Applied（{0}）".format(
                                                    [o.get("status") for o in oc13]))
                                            ents13 = d13.get("entities") or []
                                            by13 = {e.get("handle"): e for e in ents13}
                                            l13 = by13.get(li_r.get("handle"))
                                            if (not l13
                                                    or not near(l13["start"][0], li_r["start"][0])
                                                    or not near(l13["start"][1],
                                                                li_r["start"][1])):
                                                fail.append("偏移动了源直线（{0}）".format(
                                                    (l13 or {}).get("start")))
                                            src_h2 = {e.get("handle") for e in src_ents}
                                            new13 = [e for e in ents13
                                                     if e.get("handle") not in src_h2]
                                            if len(new13) != 3:
                                                fail.append("偏移新增 {0} 枚（应为 3）".format(
                                                    len(new13)))
                                            pool13 = list(new13)
                                            hit = next((e for e in pool13
                                                        if e.get("kind") == "Line"
                                                        and near(e["start"][0], o_ls[0])
                                                        and near(e["start"][1], o_ls[1])
                                                        and near(e["end"][0], o_le[0])
                                                        and near(e["end"][1], o_le[1])), None)
                                            if hit is None:
                                                fail.append("直线偏移副本缺位（{0}）".format(o_ls))
                                            else:
                                                pool13.remove(hit)
                                            hit = next((e for e in pool13
                                                        if e.get("kind") == "Circle"
                                                        and near(e["center"][0], c_cc[0])
                                                        and near(e["center"][1], c_cc[1])
                                                        and near(e["radius"], c_want)), None)
                                            if hit is None:
                                                fail.append("圆偏移副本缺位（r={0}）".format(c_want))
                                            else:
                                                pool13.remove(hit)
                                            hit = next((e for e in pool13
                                                        if e.get("kind") == "Arc"
                                                        and near(e["center"][0], a_cc[0])
                                                        and near(e["center"][1], a_cc[1])
                                                        and near(e["radius"], a_want)
                                                        and near(e["startAngle"],
                                                                ar_r["startAngle"])
                                                        and near(e["endAngle"],
                                                                ar_r["endAngle"])), None)
                                            if hit is None:
                                                fail.append("弧偏移副本缺位（r={0}、起止角应不变）"
                                                            .format(a_want))
                                            else:
                                                pool13.remove(hit)
                                            if pool13:
                                                fail.append("偏移有 {0} 枚副本未对上".format(
                                                    len(pool13)))

    # 腿 2m: offsetEntity 多段线（闭合直线多段线整圈外扩 / 含弧多段线同心改半径）
    plm = next((e for e in src_ents
                if (e.get("kind") or "") == "LwPolyline" and e.get("closed")
                and len(e.get("points") or []) >= 4
                and not [b for b in (e.get("bulges") or []) if abs(b) > 1e-12]), None)
    pla = next((e for e in src_ents
                if (e.get("kind") or "") == "LwPolyline" and e.get("closed")
                and [b for b in (e.get("bulges") or []) if abs(b) > 1e-12]), None)
    if not plm or not pla:
        fail.append("kindee 缺多段线偏移腿候选（闭合直线多段线/含弧多段线）")
    else:
        mp = [(p[0], p[1]) for p in plm["points"]]
        mxmin = min(p[0] for p in mp)
        mxmax = max(p[0] for p in mp)
        mymin = min(p[1] for p in mp)
        mymax = max(p[1] for p in mp)
        mthr = (mxmin - 5.0, (mymin + mymax) * 0.5)
        ap = [(p[0], p[1]) for p in pla["points"]]
        acx = sum(p[0] for p in ap) / len(ap)
        acy = sum(p[1] for p in ap) / len(ap)
        ar0 = max(math.hypot(p[0] - acx, p[1] - acy) for p in ap)
        awant = ar0 + 0.05
        ops14 = os.path.join(GATE_DIR, "g9ops14.json")
        _wjson(ops14, {"ops": [
            {"op": "offsetEntity", "handle": plm.get("handle"),
             "tx": mthr[0], "ty": mthr[1]},
            {"op": "offsetEntity", "handle": pla.get("handle"),
             "tx": acx + awant, "ty": acy},
        ]})
        out14 = os.path.join(GATE_DIR, "g9out-offpoly.dwg")
        rep14 = os.path.join(GATE_DIR, "g9rep-offpoly.json")
        rcO, _ = run([CLI, src2, "--ops", ops14, "--output", out14,
                      "--report", rep14], timeout=600)
        if rcO != 0:
            fail.append("多段线偏移单 rc={0}".format(rcO))
        else:
            re14 = os.path.join(GATE_DIR, "g9re-offpoly.json")
            rcP, _ = run([CLI, out14, "--json", re14], timeout=600)
            d14 = load_json(re14) if rcP == 0 else None
            if d14 is None:
                fail.append("多段线偏移回读 rc={0}".format(rcP))
            else:
                oc14 = (load_json(rep14) or {}).get("outcomes") or []
                if (len(oc14) != 2
                        or any(o.get("status") != "Applied" for o in oc14)):
                    fail.append("多段线偏移单未两枚 Applied（{0}）".format(
                        [o.get("status") for o in oc14]))
                ents14 = d14.get("entities") or []
                by14 = {e.get("handle"): e for e in ents14}
                for h0, pts0 in ((plm.get("handle"), mp), (pla.get("handle"), ap)):
                    got = by14.get(h0)
                    gp = [(p[0], p[1]) for p in (got or {}).get("points") or []]
                    if len(gp) != len(pts0) or any(
                            not near(a[0], b[0]) or not near(a[1], b[1])
                            for a, b in zip(gp, pts0)):
                        fail.append("多段线偏移动了源枚 {0}".format(h0))
                src_h3 = {e.get("handle") for e in src_ents}
                new14 = [e for e in ents14 if e.get("handle") not in src_h3]
                if len(new14) != 2:
                    fail.append("多段线偏移新增 {0} 枚（应为 2）".format(len(new14)))
                pool14 = list(new14)
                # 矩形副本：四边同步外扩 5 —— 用包围盒极值断言，不依赖实现细节
                hit = next((e for e in pool14
                            if (e.get("kind") or "") == "LwPolyline" and e.get("closed")
                            and len(e.get("points") or []) == len(mp)), None)
                if hit is None:
                    fail.append("多段线偏移缺矩形副本")
                else:
                    pool14.remove(hit)
                    hp = [(p[0], p[1]) for p in hit["points"]]
                    if (not near(min(p[0] for p in hp), mxmin - 5.0)
                            or not near(max(p[0] for p in hp), mxmax + 5.0)
                            or not near(min(p[1] for p in hp), mymin - 5.0)
                            or not near(max(p[1] for p in hp), mymax + 5.0)):
                        fail.append("矩形偏移副本包围盒不合（{0}）".format(
                            (min(p[0] for p in hp), max(p[0] for p in hp),
                             min(p[1] for p in hp), max(p[1] for p in hp))))
                # 含弧副本：同心改半径，凸度原样
                hit = next((e for e in pool14
                            if (e.get("kind") or "") == "LwPolyline" and e.get("closed")
                            and len(e.get("points") or []) == len(ap)), None)
                if hit is None:
                    fail.append("多段线偏移缺含弧副本")
                else:
                    pool14.remove(hit)
                    hp = [(p[0], p[1]) for p in hit["points"]]
                    for p in hp:
                        if not near(math.hypot(p[0] - acx, p[1] - acy), awant):
                            fail.append("含弧副本顶点不在新半径 {0:.6f} 上（{1}）".format(
                                awant, p))
                    hb = [b for b in (hit.get("bulges") or []) if abs(b) > 1e-12]
                    sb = [b for b in (pla.get("bulges") or []) if abs(b) > 1e-12]
                    if len(hb) != len(sb) or any(not near(a, b) for a, b in zip(hb, sb)):
                        fail.append("含弧副本凸度未照抄（{0} vs {1}）".format(hb, sb))
                if pool14:
                    fail.append("多段线偏移有 {0} 枚副本未对上".format(len(pool14)))

    # 腿 2n: setMTextInsert（MTEXT 插入点改写：只换几何前缀里的插点，正文/字高/其余实体不动）
    mt = next((e for e in src_ents
               if (e.get("kind") or "") == "MText" and not e.get("isErased")
               and (e.get("text") or "") and len(e.get("start") or []) >= 2), None)
    if mt is None:
        fail.append("kindee 缺 MTEXT 插入点腿候选")
    else:
        mx0, my0 = mt["start"][0], mt["start"][1]
        mx1, my1 = mx0 + 7.5, my0 - 3.25
        ops15 = os.path.join(GATE_DIR, "g9ops15.json")
        _wjson(ops15, {"ops": [{"op": "setMTextInsert", "handle": mt.get("handle"),
                                "x": mx1, "y": my1}]})
        out15 = os.path.join(GATE_DIR, "g9out-mtins.dwg")
        rep15 = os.path.join(GATE_DIR, "g9rep-mtins.json")
        rcM, _ = run([CLI, src2, "--ops", ops15, "--output", out15,
                      "--report", rep15], timeout=600)
        if rcM != 0:
            fail.append("MTEXT 插入点单 rc={0}".format(rcM))
        else:
            re15 = os.path.join(GATE_DIR, "g9re-mtins.json")
            rcQ, _ = run([CLI, out15, "--json", re15], timeout=600)
            d15 = load_json(re15) if rcQ == 0 else None
            if d15 is None:
                fail.append("MTEXT 插入点回读 rc={0}".format(rcQ))
            else:
                oc15 = (load_json(rep15) or {}).get("outcomes") or []
                if len(oc15) != 1 or oc15[0].get("status") != "Applied":
                    fail.append("MTEXT 插入点单未 Applied（{0}）".format(
                        [o.get("status") for o in oc15]))
                e15 = d15.get("entities") or []
                by15 = {e.get("handle"): e for e in e15}
                got15 = by15.get(mt.get("handle"))
                if got15 is None:
                    fail.append("MTEXT 插入点回读缺该枚 {0}".format(mt.get("handle")))
                else:
                    gx, gy = (got15.get("start") or [0, 0])[:2]
                    if not near(gx, mx1) or not near(gy, my1):
                        fail.append("MTEXT 插入点未落到给定值（({0},{1}) vs ({2},{3})）"
                                    .format(gx, gy, mx1, my1))
                    if got15.get("text") != (mt.get("text") or ""):
                        fail.append("MTEXT 正文被改（长度 {0} → {1}）".format(
                            len(mt.get("text") or ""), len(got15.get("text") or "")))
                    if not near(got15.get("height") or 0.0, mt.get("height") or 0.0):
                        fail.append("MTEXT 字高被改（{0} → {1}）".format(
                            mt.get("height"), got15.get("height")))
                if len(e15) != len(src_ents):
                    fail.append("MTEXT 插入点单实体数变了（{0}→{1}）".format(
                        len(src_ents), len(e15)))
                for e0 in src_ents:
                    h0 = e0.get("handle")
                    if h0 == mt.get("handle"):
                        continue
                    o0 = by15.get(h0)
                    if o0 is None:
                        fail.append("MTEXT 插入点单丢了实体 {0}".format(h0))
                        break
                    if (o0.get("start") != e0.get("start")
                            or o0.get("text") != e0.get("text")):
                        fail.append("MTEXT 插入点单牵动了他枚 {0}".format(h0))
                        break

    if fail:
        add("G9", "FAIL", "; ".join(fail))
    else:
        add("G9", "PASS", "编辑回路（setText/十三算子含 addPolyline+addLine/addCircle/addArc"
                          "/moveEntity 平移（含多段线）/setRadius 改半径/setEndpoint 改端点"
                          "/movePolylineVertex 改多段线顶点/removePolylineVertex 删多段线顶点"
                          "/rotateEntity 绕基点旋转（线端点/多段线顶点/弧圆心与起止角）"
                          "/scaleEntity 等比缩放（端点/圆心/顶点/半径/常数宽×k，角度与凸度不动）"
                          "/mirrorEntity 关于过基点某方位角直线镜像（端点/圆心/顶点反射，"
                          "弧起止角互换、凸度取反）"
                          "/同句柄链式变换（累积仿射：先挪再转只写一次几何段）"
                          "/copyEntity 按位移复制（源逐位不动、新枚继承几何与层色）"
                          "/arrayRectEntity 矩形阵列（rows×cols-1 枚副本逐格对位）"
                          "/arrayPolarEntity 环形阵列（副本绕基点旋转，凸度与常数宽随角照抄）"
                          "/offsetEntity 过点偏移复制（直线沿法向平移、圆/弧同心改半径、源不动）"
                          "/offsetEntity 多段线（闭合矩形整圈外扩、含弧段同心改半径且凸度照抄）"
                          "/setMTextInsert 改 MTEXT 插入点（正文/字高/他枚逐位不动）"
                          "/负例 rc=2 与整圈旋转被拒/edit-attr）")


# --------------------------------------------------------------------------
# G10: 只读诊断模式冒烟
# --------------------------------------------------------------------------
def _g10_one(task):
    """单个 fixture × 单模式/单附加输出的冒烟。返回失败描述或 None。"""
    stem, src, extra = task
    rc, _ = run([CLI, src] + extra, timeout=600)
    if rc != 0:
        return "{0}{1} rc={2}".format(stem, extra[0], rc)
    return None


def gate_g10():
    fx = fixtures()
    if fx is None:
        add("G10", "BLOCKED", "out/base/manifest.json 缺失")
        return
    if not cli_ready():
        add("G10", "BLOCKED", "CLI 未构建")
        return

    tasks = []
    for f in fx:
        src = src_of(f)
        if not os.path.exists(src):
            continue
        stem = f.get("stem")
        for mode in ("--strings", "--classes", "--eedaudit", "--fieldize",
                     "--writeback-probe"):
            tasks.append((stem, src, [mode]))

    zero = next((f for f in fx if os.path.exists(src_of(f))), None)
    if zero is not None:
        # 标注自证不依赖具体图纸内容（构建器 + 渲染器纯几何往返），跑一次即可
        tasks.append((zero.get("stem"), src_of(zero), ["--dimlinear-check"]))
        tasks.append((zero.get("stem"), src_of(zero), ["--dimradial-check"]))
        tasks.append((zero.get("stem"), src_of(zero), ["--dimangular-check"]))
        tasks.append((zero.get("stem"), src_of(zero), ["--dimbaseline-check"]))
        tasks.append((zero.get("stem"), src_of(zero), ["--dimordinate-check"]))

    acis = next((f for f in fx if f.get("sourceVersion") == "AC1027"
                 and os.path.exists(src_of(f))), None)
    if acis:
        src, stem = src_of(acis), acis.get("stem")
        tasks.append((stem, src, ["--acis", os.path.join(GATE_DIR, "g10.sab")]))
        tasks.append((stem, src, ["--preview", os.path.join(GATE_DIR, "g10.bmp")]))

    # 并行：每次调用是独立子进程、写独立产物（或只读），无共享状态
    workers = max(1, min(JOBS, len(tasks) or 1))
    if workers == 1:
        results = [_g10_one(t) for t in tasks]
    else:
        with ThreadPoolExecutor(max_workers=workers) as pool:
            results = list(pool.map(_g10_one, tasks))

    fail = [r for r in results if r]
    if fail:
        add("G10", "FAIL", "; ".join(fail))
    else:
        add("G10", "PASS", "只读诊断模式（strings/classes/eedaudit/fieldize/writeback-probe"
                           "/dimlinear-check 含对齐 /dimradial-check 含直径 /dimangular-check 含内角外角"
                           "/dimbaseline-check 含基线连续 /dimordinate-check 含引线轴向 + acis/preview）"
                           "全 rc=0（{0} 次调用，并行 {1} 路）".format(len(tasks), workers))


# --------------------------------------------------------------------------
# G11: PNG-L 分层渲染（哈希严格比对，漂移则像素差分容差 2000）
# --------------------------------------------------------------------------
def _g11_one(f):
    """单 fixture 的 PNG-L 渲染 + 哈希/像素差分，返回 (kind, msg)。kind ∈ pass/tol/fail/None。"""
    stem, src = f.get("stem"), src_of(f)
    if not os.path.exists(src):
        return (None, None)
    baseline = base_of(f, "pngL")
    if not os.path.exists(baseline):
        return ("fail", stem + ":基线 pngL 文件缺失")
    out_png = os.path.join(GATE_DIR, stem + ".g11.pngL")
    rc, _ = run([CLI, src, "--pngL", out_png], timeout=600)
    if rc != 0:
        return ("fail", "{0}:pngL rc={1}".format(stem, rc))
    if sha256(out_png) == (f.get("pngLSha256") or "").lower():
        return ("pass", None)
    pngdiff = os.path.join(REPO, "tools", "gates", "pngdiff.py")
    rc2, diff_out = run([sys.executable, pngdiff, out_png, baseline, "2000"], timeout=600)
    line = (diff_out.strip().splitlines() or [""])[0]
    if rc2 == 0:
        return ("tol", "{0}({1})".format(stem, line))
    if rc2 == 2:
        return ("fail", "{0}:{1}".format(stem, line))
    return ("fail", "{0}:超容差 {1}".format(stem, line))


def gate_g11():
    fx = fixtures()
    if fx is None:
        add("G11", "BLOCKED", "out/base/manifest.json 缺失")
        return
    if not cli_ready():
        add("G11", "BLOCKED", "CLI 未构建")
        return

    # 并行：每个 fixture 写独立 pngL 产物，pngdiff 只读比对，互不干扰
    workers = max(1, min(JOBS, len(fx) or 1))
    if workers == 1:
        results = [_g11_one(f) for f in fx]
    else:
        with ThreadPoolExecutor(max_workers=workers) as pool:
            results = list(pool.map(_g11_one, fx))

    fail, tol, exact = [], [], 0
    for kind, msg in results:
        if kind == "fail":
            fail.append(msg)
        elif kind == "tol":
            tol.append(msg)
        elif kind == "pass":
            exact += 1

    if fail:
        add("G11", "FAIL", "; ".join(fail))
    elif tol:
        add("G11", "PASS", "分层渲染像素差分（哈希漂移 {0} 项落容差内: {1}；并行 {2} 路）".format(
            len(tol), "; ".join(tol), workers))
    else:
        add("G11", "PASS", "分层渲染 PNG-L 全 fixture 哈希=基线（{0} 项，并行 {1} 路）".format(
            exact, workers))


# --------------------------------------------------------------------------
# G12: 拾取端到端（pick 子模式）
# --------------------------------------------------------------------------
def gate_g12():
    fx = fixtures()
    if fx is None:
        add("G12", "BLOCKED", "out/base/manifest.json 缺失")
        return
    if not tests_ready():
        add("G12", "BLOCKED", "tests 未构建（先跑 G1）")
        return
    f = next((x for x in fx if x.get("stem") == "测试" and os.path.exists(src_of(x))), None)
    if f is None:
        add("G12", "BLOCKED", "测试 fixture 缺失")
        return
    rc, out = run([DOTNET, "run", "--project", "tests/DwgParser.Tests",
                   "-c", "Debug", "--no-build", "--", "pick", src_of(f)], timeout=1800)
    if rc != 0:
        add("G12", "FAIL", "pick rc={0}".format(rc))
        return
    lines = [ln for ln in out.strip().splitlines() if ln.strip()]
    verdict = lines[-1] if lines else ""
    if "PASS" not in verdict:
        add("G12", "FAIL", "pick 无 PASS 结论: " + verdict)
        return
    add("G12", "PASS", "拾取端到端 " + verdict)


GATES = {
    "G1": gate_g1, "G2": gate_g2, "G3": gate_g3, "G4": gate_g4,
    "G5": gate_g5, "G6": gate_g6, "G7": gate_g7, "G8": gate_g8,
    "G9": gate_g9, "G10": gate_g10, "G11": gate_g11, "G12": gate_g12,
}


def _run_one(name):
    """跑单门并记录耗时（并行/串行均准确，供汇总与 JSON 消费）。"""
    t = time.time()
    GATES[name]()
    with LOCK:
        TIMINGS[name] = round(time.time() - t, 2)


def fixture_status():
    """返回 (fixture 总数, 源文件缺失的 stem 列表)。用于启动预检与 CI 档判断。"""
    fx = fixtures()
    if fx is None:
        return None, []
    miss = [str(f.get("stem")) for f in fx if not os.path.exists(src_of(f))]
    return len(fx), miss


def _run_scheduled(selected):
    """两级并行：G1 独占构建 → 无争用门并行 → G7/G12 串行收尾。

    判据与全串行完全一致：门之间只共享只读的 fixture 与基线文件，
    可写产物按门名/后缀严格分区（.json/.svg/.conv.dwg/.g11.pngL/.g8.<ver>.*/g9*/g10*）。
    """
    head = [g for g in selected if g not in PARALLEL_GATES]
    body = [g for g in selected if g in PARALLEL_GATES]

    # G1（构建）与 G7/G12（dotnet run）必须独占，其余按 PARALLEL_GATES 并行
    build = [g for g in head if g == "G1"]
    others = [g for g in head if g != "G1"]
    for name in build:
        _run_one(name)

    if body:
        workers = max(1, min(JOBS, len(body)))
        if workers > 1:
            with ThreadPoolExecutor(max_workers=workers) as pool:
                list(pool.map(_run_one, body))
        else:
            for name in body:
                _run_one(name)

    for name in others:
        _run_one(name)

GATE_DESC = {
    "G1": "构建 0 警告 0 错误",
    "G2": "JSON 结构快照=基线",
    "G3": "SVG 渲染快照=基线",
    "G4": "同版本 convert 逐字节=源",
    "G5": "全仓 *.cs ≤ 800 行",
    "G6": "依赖方向单向",
    "G7": "tests 全量不变量",
    "G8": "跨版本 9x6 矩阵棘轮（最慢，约 87s）",
    "G9": "编辑回路五腿",
    "G10": "只读诊断冒烟",
    "G11": "PNG-L 分层渲染",
    "G12": "拾取端到端",
}


def main(argv=None):
    global REPO, DOTNET, CLI, TESTS_EXE, GATE_DIR, ENV, JOBS

    parser = argparse.ArgumentParser(
        description="gates.ps1 的纯 Python 等价实现（PowerShell 受限环境用）")
    parser.add_argument("--gate", default="all",
                        help="all | fast | list | 逗号分隔门名（如 G2,G3,G4）")
    parser.add_argument("--repo", default="",
                        help="仓库根目录，默认取本脚本上两级")
    parser.add_argument("--clean", action="store_true",
                        help="跑完清理 out/gate 产物")
    parser.add_argument("--json", dest="json_out", default="",
                        help="把结果写成 JSON 报告（CI/agent 消费）")
    parser.add_argument("--jobs", type=int, default=0,
                        help="G8 并行路数，默认 8（1=等价串行；上限 min(16, CPU)）")
    parser.add_argument("--serial", action="store_true",
                        help="关闭门级并行，退回全串行（用于对照/排查资源争用）")
    args = parser.parse_args(argv)

    REPO = os.path.abspath(args.repo) if args.repo else os.path.abspath(
        os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
    ENV = prepare_env()
    DOTNET = shutil.which("dotnet") or os.path.join(
        ENV.get("ProgramFiles", r"C:\Program Files"), "dotnet", "dotnet.exe")
    CLI = os.path.join(REPO, "DwgParser.Cli", "bin", "Debug",
                       "net8.0-windows", "DwgParser.Cli.exe")
    TESTS_EXE = os.path.join(REPO, "tests", "DwgParser.Tests", "bin", "Debug",
                             "net8.0-windows", "DwgParser.Tests.exe")
    GATE_DIR = os.path.join(REPO, "out", "gate")
    os.makedirs(GATE_DIR, exist_ok=True)
    JOBS = args.jobs if args.jobs > 0 else min(8, os.cpu_count() or 4)

    sel = args.gate.strip().lower()
    if sel == "list":
        print("可用门：")
        for name in GATES:
            print("  {0:4s} {1}".format(name, GATE_DESC.get(name, "")))
        print("档位：")
        print("  all   G1..G12 全量（门级并行约 31s）")
        print("  fast  " + ",".join(FAST_GATES) + "（约 30s）")
        print("  ci    " + ",".join(CI_GATES) + "（零外部 fixture 依赖）")
        return 0

    if sel == "all":
        selected = list(GATES)
    elif sel == "fast":
        selected = list(FAST_GATES)
    elif sel == "ci":
        selected = list(CI_GATES)
    else:
        selected = [g.strip().upper() for g in args.gate.split(",") if g.strip()]
        unknown = [g for g in selected if g not in GATES]
        if unknown:
            print("未知门: " + ", ".join(unknown) + "（--gate list 查看清单）")
            return 2
        # G1 是构建前置；未显式列出时，只要选了依赖产物的门就先构建
        if "G1" not in selected and any(g not in ("G1", "G5", "G6") for g in selected):
            selected = ["G1"] + selected

    print("repo   : " + REPO)
    print("dotnet : " + DOTNET)
    print("cli    : " + CLI + ("" if os.path.exists(CLI) else "  (未构建)"))
    print("tests  : " + TESTS_EXE + ("" if os.path.exists(TESTS_EXE) else "  (未构建)"))
    print("gates  : " + ",".join(selected))
    print("jobs   : {0}（G8 并行路数）  调度: {1}".format(
        JOBS, "全串行" if args.serial else "门级并行"))
    n_fx, miss = fixture_status()
    if n_fx is None:
        print("fixtures: manifest 缺失")
    elif miss:
        print("fixtures: {0} 个，源缺失 {1} 个（{2}）".format(n_fx, len(miss), ", ".join(miss)))
    else:
        print("fixtures: {0} 个，源全部就位".format(n_fx))
    print("-" * 72, flush=True)

    t0 = time.time()
    if args.serial:
        for name in selected:
            _run_one(name)
    else:
        _run_scheduled(selected)

    elapsed = time.time() - t0
    # 并行执行会让结果到达顺序变化；统一按门序重排，保证输出与 JSON 稳定可比
    order = {name: i for i, name in enumerate(GATES)}
    RESULTS.sort(key=lambda r: order.get(r[0], 99))
    print("-" * 72)
    passed = sum(1 for _g, s, _d in RESULTS if s == "PASS")
    total = len(RESULTS)
    print("{0}/{1} PASS，耗时 {2:.1f}s".format(passed, total, elapsed))
    if TIMINGS:
        seq = [g for g in GATES if g in TIMINGS]
        print("门耗时: " + " | ".join(
            "{0} {1:.1f}s".format(g, TIMINGS[g]) for g in seq))
    hard = [(g, s, d) for g, s, d in RESULTS if s in ("FAIL", "BLOCKED")]
    for g, s, d in hard:
        print("  {0} {1}: {2}".format(s, g, d))

    if args.json_out:
        outp = args.json_out if os.path.isabs(args.json_out) else os.path.join(
            os.getcwd(), args.json_out)
        report = {
            "repo": REPO,
            "gates_requested": selected,
            "gates": [{"gate": g, "status": s, "detail": d} for g, s, d in RESULTS],
            "passed": passed,
            "total": total,
            "elapsed_sec": round(elapsed, 2),
            "timings": {g: TIMINGS[g] for g in GATES if g in TIMINGS},
            "exit_code": 0 if not hard else 1,
        }
        try:
            with open(outp, "w", encoding="utf-8") as fh:
                json.dump(report, fh, ensure_ascii=False, indent=2)
            print("JSON 报告: " + outp)
        except OSError as exc:
            print("JSON 报告写入失败: " + str(exc))

    if args.clean:
        try:
            shutil.rmtree(GATE_DIR, ignore_errors=True)
            print("已清理 out/gate")
        except OSError:
            pass

    return 0 if not hard else 1


if __name__ == "__main__":
    sys.exit(main())
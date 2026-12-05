#!/usr/bin/env python3
"""Sizes of the loader after a build, against tools/size_budget.json and the
latest release on GitHub. Writes a table (also to the job summary in GitHub Actions); fails when a
limit is passed, warns when a binary grew more than 2 % since the release.
  python tools/check_sizes.py          (from the repository, after idf.py build)
"""
import json, os, re, subprocess, sys, urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
APPS = {  # name: (map, bin, start of the asset name in the releases, followed by the version)
    "loader": ("build/esp32-loader.map", "build/esp32-loader.bin", "loader-"),
}


def memory(map_file):
    """static RAM and IRAM used, in bytes"""
    idf_size = os.path.join(os.environ["IDF_PATH"], "tools", "idf_size.py")
    out = subprocess.run([sys.executable, idf_size, "--json", map_file], capture_output=True, text=True, check=True)
    sizes = json.loads(out.stdout)
    return sizes["used_dram"], sizes["used_iram"]


def given_back(map_file):
    """static RAM the menu gives to the heap: the WiFi code grouped by main/linker.lf (main/netmem.cpp)
    and, where Bluetooth does not start, the libraries of its controller and host"""
    text = open(map_file).read()
    syms = {k: int(v, 16) for v, k in re.findall(r"(0x[0-9a-f]+)\s+_(loader_\w+|loaderbt_\w+|bt_\w+?) = ABSOLUTE", text)}
    def total(prefix):
        return sum(syms[n + "_end"] - syms[n + "_start"] for n in {k[:-6] for k in syms if k.endswith("_start") and k.startswith(prefix)}
                   if n + "_end" in syms)
    return total("loader_"), total("bt_") + total("loaderbt_")


def released():
    """sizes of the assets of the latest release, {} if not reachable"""
    repo = os.environ.get("GITHUB_REPOSITORY", "bmo00/loader-retroespmachine")
    try:
        with urllib.request.urlopen(f"https://api.github.com/repos/{repo}/releases/latest", timeout=20) as r:
            data = json.load(r)
        return data.get("tag_name", ""), {a["name"]: a["size"] for a in data.get("assets", [])}
    except Exception as e:
        print(f"latest release not read: {e}", file=sys.stderr)
        return "", {}


def main():
    budget = json.load(open(os.path.join(ROOT, "tools", "size_budget.json")))
    tag, assets = released()
    rows, errors, warnings = [], [], []
    for name, (map_file, bin_file, prefix) in APPS.items():
        size = os.path.getsize(os.path.join(ROOT, bin_file))
        dram, iram = memory(os.path.join(ROOT, map_file))
        net, bt = given_back(os.path.join(ROOT, map_file))
        before = next((v for k, v in assets.items()
                       if k.startswith(prefix) and k[len(prefix):len(prefix) + 1].isdigit() and k.endswith(".bin")), None)
        change = f"{size - before:+d}" if before else "-"
        rows.append(f"| {name} | {size} | {budget[name]['bin']} | {change} | {dram} | {budget[name]['dram']} | {dram - net} | {dram - net - bt} | {iram} | {budget[name]['iram']} |")
        if net < budget[name]["net_given_back"]:
            errors.append(f"{name}: the menu gives {net} bytes of the WiFi code back, expected {budget[name]['net_given_back']} (main/linker.lf)")
        if size > budget[name]["bin"]:
            errors.append(f"{name}: binary {size} bytes, limit {budget[name]['bin']}")
        if dram > budget[name]["dram"]:
            errors.append(f"{name}: static RAM {dram} bytes, limit {budget[name]['dram']}")
        if iram > budget[name]["iram"]:
            errors.append(f"{name}: IRAM {iram} bytes, limit {budget[name]['iram']}")
        if before and size > before * 1.02:
            warnings.append(f"{name}: binary grew {size - before} bytes since {tag}")
    table = ["| app | binary | limit | since " + (tag or "release") + " | static RAM | limit | in the menu | without Bluetooth | IRAM | limit |",
             "|---|---|---|---|---|---|---|---|---|---|"] + rows
    report = "\n".join(["### Sizes", ""] + table + [""] + [f"- error: {e}" for e in errors] + [f"- warning: {w}" for w in warnings])
    print(report)
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a") as f:
            f.write(report + "\n")
    for w in warnings:
        print(f"::warning::{w}")
    for e in errors:
        print(f"::error::{e}")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())

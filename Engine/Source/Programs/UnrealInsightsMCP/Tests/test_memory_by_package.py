"""trace_memory_by_package: at one time every package, with its bytes and allocation count, is the CLI's
(-logger=MemoryPackages, rule aAf at the same time), less the CLI's N/A group of the allocations without Asset
metadata, which the tool leaves out; top_n keeps the largest packages, in order, and package_filter is a case-sensitive
substring; in range mode the lifetime and sampled passes give the same series and peaks, each sample is the single-time
result at its time, and group_by mount adds up each mount's packages. Needs UIMCP_TEST_ASSET_MEMORY_TRACE: a trace
with memory events and Asset metadata (-trace=default,memory,assetmetadata,metadata). Any platform."""
import collections

from common import (ASSET_MEMORY_TRACE, EXE, Proxy, check, env_for, fresh_state, have_trace, json_lines, need, report,
                    require_exe, run_exe, section, skip, tool_json)

require_exe()
if not have_trace(ASSET_MEMORY_TRACE):
    skip("set UIMCP_TEST_ASSET_MEMORY_TRACE to a trace with memory events and Asset metadata")

ALL = 1_000_000  # a top_n above any package count: every package


def by_package(proxy, rid, args):
    """trace_memory_by_package through call_tool (the tool-search default): (its JSON result, whether it failed)."""
    msg = proxy.tool(rid, "call_tool", {"toolset_name": "trace-memory", "tool_name": "trace_memory_by_package",
                                        "arguments": args}, timeout=900)
    result = tool_json(msg) if msg else {"error": "no response"}
    return result, not msg or bool(msg.get("result", {}).get("isError")) or "error" in result


def mount_of(package):
    """The tool's mount of a package path: /Game/Maps/X is Game; a path that does not start with a slash has none."""
    if len(package) < 2 or package[0] != "/":
        return "(no mount)"
    end = package.find("/", 1)
    end = len(package) if end < 0 else end
    return package[1:end] if end > 1 else "(no mount)"


state = fresh_state("memory_by_package")
p = Proxy(env_for(state, "by-package"), mode_args=())

section("at one time, every package is the CLI's, less the allocations without Asset metadata")
opened = p.tool_result(1, "trace_open", {"file_path": ASSET_MEMORY_TRACE, "include_memory": True}, timeout=1800)
need(isinstance(opened, dict) and opened.get("status") == "ok", f"the trace opened with memory analysis ({str(opened)[:120]})")
duration = need(opened.get("duration_seconds"), f"the trace has a duration ({opened.get('duration_seconds')})")
t = round(duration / 2, 3)
single, failed = by_package(p, 2, {"time": t, "top_n": ALL})
need(not failed, f"trace_memory_by_package at {t} s answered ({str(single)[:160]})")
packages = {x["package"]: (x["bytes"], x["alloc_count"]) for x in single.get("packages", [])}
need(packages, f"the trace has packages at {t} s")
cli = run_exe([EXE, ASSET_MEMORY_TRACE, "-logger=MemoryPackages", "-rule=aAf", f"-timeA={t}"], timeout=900)
cli_bytes, cli_allocs = collections.Counter(), collections.Counter()
for record in json_lines(cli.stdout)[0]:
    if record.get("type") == "pkg_mem":
        cli_bytes[record["name"]] += record["size_bytes"]
        cli_allocs[record["name"]] += record["alloc_count"]
need(cli.returncode == 0 and cli_bytes, f"the CLI's MemoryPackages export ran (exit {cli.returncode}, {len(cli_bytes)} packages)")
# The CLI's records are per LLM tag and package; it also reports the allocations without Asset metadata, as N/A.
cli_packages = {name: (cli_bytes[name], cli_allocs[name]) for name in cli_bytes if name != "N/A"}
differing = sorted(name for name in set(cli_packages) | set(packages) if cli_packages.get(name) != packages.get(name))
check(not differing, f"the {len(packages)} packages, with their bytes and allocation counts, are the CLI's "
                     f"({len(differing)} differ: {differing[:3]})")
check(single.get("total_bytes") == sum(b for b, _ in packages.values())
      and single.get("match_alloc_count") == sum(a for _, a in packages.values()) and single.get("package_count") == len(packages),
      f"total_bytes, match_alloc_count and package_count add up the packages ({single.get('total_bytes')} bytes, "
      f"{single.get('match_alloc_count')} allocations, {single.get('package_count')} packages)")

section("top_n keeps the largest packages, in order; package_filter is a case-sensitive substring")
sizes = [x["bytes"] for x in single["packages"]]
check(sizes == sorted(sizes, reverse=True), "the packages are listed largest first")
top, failed = by_package(p, 3, {"time": t, "top_n": 5})
listed = top.get("packages", [])
# By bytes, not names: packages of the same size may come in either order.
check(not failed and [x["bytes"] for x in listed] == sizes[:5] and all(packages.get(x["package"], (None,))[0] == x["bytes"] for x in listed)
      and top.get("total_bytes") == single["total_bytes"],
      f"top_n 5 lists the 5 largest packages, and total_bytes still counts every package ({[x['bytes'] for x in listed]})")
mounts = collections.Counter(mount_of(name) for name in packages if mount_of(name) != "(no mount)")
need(mounts, "some packages are under a mount")
filter_text = f"/{mounts.most_common(1)[0][0]}/"
for rid, text in ((4, filter_text), (5, filter_text.upper())):
    filtered, failed = by_package(p, rid, {"time": t, "top_n": ALL, "package_filter": text})
    expected = {name: value for name, value in packages.items() if text in name}
    got = {x["package"]: (x["bytes"], x["alloc_count"]) for x in filtered.get("packages", [])}
    check(not failed and got == expected and filtered.get("total_bytes") == sum(b for b, _ in expected.values()),
          f"package_filter {text} selects the {len(expected)} packages whose path contains it, in that case ({len(got)} listed)")

section("range mode: the lifetime and sampled passes agree, and each sample is the single-time result")
times = [round(t / 2, 3), t]
runs = {}
for rid, mode in ((6, "lifetime"), (7, "sampled")):
    result, failed = by_package(p, rid, {"times": times, "mode": mode, "top_n": ALL, "series_top_n": ALL})
    need(not failed and result.get("mode") == mode and result.get("times") == times,
         f"the {mode} pass ran at {times} ({str(result)[:160]})")
    runs[mode] = result
life, sampled = runs["lifetime"], runs["sampled"]
check(life["total_bytes"] == sampled["total_bytes"] and life["total_alloc_counts"] == sampled["total_alloc_counts"]
      and (life["peak_bytes"], life["peak_time"]) == (sampled["peak_bytes"], sampled["peak_time"]),
      f"both passes give the same totals and peak ({life['total_bytes']}; peak {life['peak_bytes']} at {life['peak_time']} s)")
life_groups = {g["name"]: g for g in life["groups"]}
sampled_groups = {g["name"]: g for g in sampled["groups"]}
same = [name for name, g in life_groups.items()
        if (g.get("bytes"), g["peak_bytes"], g["peak_time"]) == (sampled_groups.get(name, {}).get("bytes"),
                                                                  sampled_groups.get(name, {}).get("peak_bytes"),
                                                                  sampled_groups.get(name, {}).get("peak_time"))]
check(len(same) == len(life_groups) == len(sampled_groups),
      f"and the same series and peak for every package ({len(same)} of {len(life_groups)})")
check(life["total_bytes"][1] == single["total_bytes"] and life["total_alloc_counts"][1] == single["match_alloc_count"],
      f"the sample at {t} s is the single-time total ({life['total_bytes'][1]} bytes, {life['total_alloc_counts'][1]} allocations)")
at_t = [name for name, (b, _) in packages.items() if (life_groups.get(name, {}).get("bytes") or [None, None])[1] == b]
check(len(at_t) == len(packages), f"and every package's sample at {t} s is its single-time bytes ({len(at_t)} of {len(packages)})")

section("group_by mount adds up each mount's packages")
grouped, failed = by_package(p, 8, {"times": [t], "group_by": "mount", "top_n": ALL, "series_top_n": ALL})
expected = collections.Counter()
for name, (b, _) in packages.items():
    expected[mount_of(name)] += b
got = {g["name"]: (g.get("bytes") or [None])[0] for g in grouped.get("groups", [])}
check(not failed and got == dict(expected) and grouped.get("total_bytes") == [single["total_bytes"]],
      f"one group per mount, holding its packages' bytes ({len(got)} groups, {len(expected)} mounts)")

section("time and the range arguments exclude each other; one of them is needed")
_, failed_both = by_package(p, 9, {"time": t, "times": [t]})
_, failed_none = by_package(p, 10, {})
check(failed_both and failed_none, f"time with times, and neither, are errors ({failed_both}, {failed_none})")
p.close()

report()

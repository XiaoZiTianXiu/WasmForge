"""Top CPU scopes of an Unreal trace, as text an agent can read.

  python ue_trace_top.py <file.utrace> [--top 25] [--from <s>] [--to <s>] [--by exclusive|inclusive] [--json]
         [--trace-query <TraceQuery.exe>]

Runs the engine's TraceQuery program (`TraceQuery <trace> -mode=Csv -aggregateStats [-timeA= -timeB=]`, build it with
`RunUBT.bat TraceQuery Win64 Development`) and prints the scopes sorted by total exclusive (or inclusive) time: name, count,
total, max and median, in milliseconds. Other questions go to TraceQuery directly, one JSON object per line:
  TraceQuery <trace> -mode=Json -logger=Log            the log captured in the trace (-trace=log)
  TraceQuery <trace> -mode=Json -logger=Regions        named regions (TRACE_BEGIN_REGION)
  TraceQuery <trace> -mode=Json -logger=CsvFrames      frame numbers
  TraceQuery <trace> -summary                          which event types the trace has
Capture with `-trace=cpu,frame,log,bookmark -tracefile=<file.utrace>` (add `-statnamedevents` for stat scopes).
Exit 0 ok, 1 TraceQuery failed or no scopes, 2 usage. Standard library only.
"""
import argparse, csv, io, json, os, subprocess, sys

COLUMNS = ["name", "count", "count_avg", "incl_total", "incl_min", "incl_max", "incl_avg", "incl_med",
           "excl_total", "excl_min", "excl_max", "excl_avg", "excl_med"]


def find_trace_query(explicit):
    if explicit:
        return explicit
    here = os.path.dirname(os.path.abspath(__file__))
    engine = os.path.normpath(os.path.join(here, "..", ".."))  # Engine/Extras/AgentTools -> Engine
    for rel in ("Binaries/Win64/TraceQuery.exe", "Binaries/Win64/TraceQuery/TraceQuery.exe", "Binaries/Linux/TraceQuery",
                "Binaries/Mac/TraceQuery"):
        p = os.path.join(engine, rel)
        if os.path.exists(p):
            return p
    return None


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("trace")
    ap.add_argument("--top", type=int, default=25)
    ap.add_argument("--from", dest="time_a", type=float)
    ap.add_argument("--to", dest="time_b", type=float)
    ap.add_argument("--by", choices=("exclusive", "inclusive"), default="exclusive")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--trace-query")
    a = ap.parse_args(argv)
    exe = find_trace_query(a.trace_query)
    if not exe:
        print("TraceQuery not found: build it (RunUBT.bat TraceQuery Win64 Development) or pass --trace-query", file=sys.stderr)
        return 2
    cmd = [exe, os.path.abspath(a.trace), "-mode=Csv", "-aggregateStats"]
    if a.time_a is not None:
        cmd.append(f"-timeA={a.time_a}")
    if a.time_b is not None:
        cmd.append(f"-timeB={a.time_b}")
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    rows = []
    for rec in csv.reader(io.StringIO(r.stdout)):
        if len(rec) != len(COLUMNS) or rec[0] in ("Name", "TimerName"):
            continue
        try:
            row = {"name": rec[0], "count": int(rec[1])}
            for k, v in zip(COLUMNS[2:], rec[2:]):
                row[k] = float(v)
        except ValueError:
            continue
        rows.append(row)
    if r.returncode != 0 or not rows:
        sys.stderr.write(r.stderr[-2000:])
        print(f"TraceQuery exit {r.returncode}, {len(rows)} scopes", file=sys.stderr)
        return 1
    key = "excl_total" if a.by == "exclusive" else "incl_total"
    rows.sort(key=lambda x: x[key], reverse=True)
    top = rows[: a.top]
    if a.json:
        print(json.dumps(top, indent=1))
        return 0
    pre = "excl" if a.by == "exclusive" else "incl"
    print(f"{'total ms':>10} {'max ms':>9} {'med ms':>8} {'count':>8}  scope ({a.by})")
    for x in top:
        print(f"{x[pre + '_total'] * 1000:10.2f} {x[pre + '_max'] * 1000:9.2f} {x[pre + '_med'] * 1000:8.3f} {x['count']:8d}  {x['name']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

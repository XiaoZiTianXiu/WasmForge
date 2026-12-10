# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Static Go long arguments: repeated text, build paths, and a bounded failure.

Go and Python are host-side test tools, not worker requirements.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

GO = r'''
package main
import("errors";"fmt";"os";"os/exec";"strings";"sync";"syscall")
func expected(kind, seed string) []string {
 a:=make([]string,2500)
 r:=uint32(17)
 for i:=range a {
  switch kind {
  case "paths":
   a[i]=fmt.Sprintf("out/Debug/soong/.intermediates/frameworks/base/libs/%s/module%04d/android_x86_64_static/obj/library/file%04d.o",seed,i,i)
  case "random":
   b:=make([]byte,180)
   const alphabet="abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-"
   for j:=range b {r^=r<<13;r^=r>>17;r^=r<<5;b[j]=alphabet[r%64]}
   a[i]=string(b)
  default:
   a[i]=fmt.Sprintf("%s argument %04d %s",seed,i,strings.Repeat("x",64))
  }
 }
 return a
}
func main() {
 if len(os.Args)>1 && os.Args[1]=="alive" {fmt.Println("PASS short launch");return}
 if len(os.Args)>1 && os.Args[1]=="child" {
  kind,seed:=os.Args[2],os.Args[3];a:=os.Args[4:];want:=expected(kind,seed)
  if len(a)!=len(want) {panic("argument count")}
  for i:=range a {if a[i]!=want[i] {panic(fmt.Sprintf("argument %d corrupted",i))}}
  fmt.Println("PASS 2500 arguments",kind,seed);return
 }
 exe,e:=os.Executable();if e!=nil {panic(e)}
 run:=func(kind,seed string) error {
  cmd:=exec.Command(exe,append([]string{"child",kind,seed},expected(kind,seed)...)...)
  cmd.Stdout=os.Stdout;cmd.Stderr=os.Stderr;return cmd.Run()
 }
 if os.Args[1]=="limit" {
  e=run("random","limit")
  if os.Args[2]=="native" {if e!=nil {panic(e)}} else if !errors.Is(e,syscall.E2BIG) {panic(fmt.Sprintf("expected E2BIG, got %v",e))}
  cmd:=exec.Command(exe,"alive");cmd.Stdout=os.Stdout;cmd.Stderr=os.Stderr
  if e=cmd.Run();e!=nil {panic(e)}
  fmt.Println("PASS incompressible",os.Args[2]);return
 }
 var wg sync.WaitGroup
 failures:=make(chan error,4)
 for _,seed:=range []string{"first","second","third","fourth"} {
  wg.Add(1)
  go func(seed string) {defer wg.Done();if e:=run(os.Args[1],seed);e!=nil {failures<-e}}(seed)
 }
 wg.Wait();close(failures)
 for e:=range failures {panic(e)}
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--go", type=Path, required=True)
    parser.add_argument("--uba", type=Path, required=True)
    parser.add_argument("--output-dir", type=Path)
    args = parser.parse_args()
    root = (args.output_dir or Path(tempfile.mkdtemp(prefix="uba-long-command-"))).resolve()
    root.mkdir(parents=True, exist_ok=True)
    (root / "probe.go").write_text(GO)
    env = dict(os.environ, GO111MODULE="off", CGO_ENABLED="0", GOOS="linux", GOARCH="amd64")
    subprocess.run([str(args.go.resolve()), "build", "-o", str(root / "probe"),
                    str(root / "probe.go")], env=env, check=True)
    results = []
    for scenario in ("repeated", "paths", "limit"):
        for mode in ("native", "local", "agent"):
            name = scenario + "-" + mode
            command = [str(root / "probe"), scenario]
            if scenario == "limit":
                command.append(mode)
            if mode != "native":
                command = [str(args.uba.resolve()), f"-dir={root / ('store-' + name)}",
                           f"-workdir={root}", mode, *command]
            log_path = root / (name + ".log")
            with log_path.open("w") as log:
                result = subprocess.run(command, cwd=root, stdout=log, stderr=subprocess.STDOUT, timeout=90)
            text = log_path.read_text(errors="replace")
            verified = (f"PASS incompressible {mode}" in text and "PASS short launch" in text
                        if scenario == "limit" else text.count("PASS 2500 arguments") == 4)
            passed = result.returncode == 0 and verified
            results.append({"scenario": scenario, "mode": mode, "command": command,
                            "exit": result.returncode, "verified": verified, "passed": passed})
            (root / "results.json").write_text(json.dumps(results, indent=2) + "\n")
            print(f"{'PASS' if passed else 'FAIL'} {name}: {log_path}", flush=True)
    return 0 if all(result["passed"] for result in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())

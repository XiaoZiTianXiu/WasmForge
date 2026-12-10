# Copyright Epic Games, Inc. All Rights Reserved.
"""
Runs the engine's Python tests after a Python upgrade, in two levels:

    python Engine/Source/ThirdParty/Python3/RunPythonTests.py --level smoke --out <results>
    python Engine/Source/ThirdParty/Python3/RunPythonTests.py --level full --out <results> \
        --plugin-tests <folder> --plugin-project <PySmoke.uproject> [--baseline <index.json>]

Any Python 3.9 or later runs it (not the engine's: the editor is what's under test). Build the editor first
(UnrealEditor and ShaderCompileWorker, with -Project=<the project> so its plugins are built too).

  smoke  The commandlet smoke test (_python_script_plugin_tests/commandlet_smoke.py, -run=pythonscript, the way a
         build machine runs Python): interpreter startup, the stdlib modules the engine relies on, the unreal
         module. Minutes. Run it first on every platform, after every build that changes Python.
  full   The smoke test, then:
           plugins     the Python plugin tests (the editor's own pip install of every Python plugin, then each ML
                       plugin's Python run for real). Their scripts are the Collab Hub artifact
                       python-upgrade/tests/plugin-smoke-scripts (download them to --plugin-tests, outside the
                       engine tree; the project they use is made by their make_project.py).
           automation  Editor.Python+System.Plugins.PythonScriptPlugin+Animation.MLDeformer (--filter to change
                       it), with the renderer unless --nullrhi. Animation.MLDeformer adds a real ML Deformer training
                       run on large content (TrainingProcess: a NeuralMorphModel on the Rampage mesh, 500
                       iterations). With --baseline (an earlier run's index.json), tests missing or with a different
                       result are failures.
         About an hour, most of it the plugin tests' pip install and the automation run.

Python package pins (do requested versions install, what does a new wheel need) aren't tested here: that's the
TPS audit process's install test, which doesn't need an engine build.

Each step passes when: exit code 0, its own result line or report says so, no "LogPython: Error" line, the log ends
with a clean shutdown ("LogExit: Exiting.", or for the automation run "TestExit: Automation Test Queue Empty") and no
new crash folder. Writes <out>/summary.json and each step's logs,
prints a table. Exit code 0 when every step passed, 1 otherwise, 2 when it couldn't run (no editor, missing inputs).
"""
import argparse
import json
import os
import platform
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
ENGINE_ROOT = os.path.normpath(os.path.join(HERE, '..', '..', '..', '..'))
SMOKE_SCRIPT = os.path.join(ENGINE_ROOT, 'Engine', 'Plugins', 'Experimental', 'PythonScriptPlugin', 'Content', 'Python',
                            '_python_script_plugin_tests', 'commandlet_smoke.py')
DEFAULT_PROJECT = os.path.join(ENGINE_ROOT, 'EngineTest', 'EngineTest.uproject')
DEFAULT_FILTER = 'Editor.Python+System.Plugins.PythonScriptPlugin+Animation.MLDeformer'
HOST = {'Windows': 'Win64', 'Darwin': 'Mac', 'Linux': 'Linux'}[platform.system()]
COMMON = ['-unattended', '-nosplash', '-nop4', '-nosound']


def editor(cmd):
	b = os.path.join(ENGINE_ROOT, 'Engine', 'Binaries', HOST)
	if HOST == 'Win64':
		return os.path.join(b, 'UnrealEditor-Cmd.exe' if cmd else 'UnrealEditor.exe')
	if HOST == 'Mac':
		return os.path.join(b, 'UnrealEditor.app', 'Contents', 'MacOS', 'UnrealEditor')
	return os.path.join(b, 'UnrealEditor')


def crash_folders(project):
	dirs = [os.path.join(os.path.dirname(project), 'Saved', 'Crashes'), os.path.join(ENGINE_ROOT, 'Engine', 'Saved', 'Crashes')]
	return {os.path.join(d, n) for d in dirs if os.path.isdir(d) for n in os.listdir(d)}


def run(cmd, log, timeout):
	start = time.time()
	with open(log, 'w', encoding='utf-8', errors='replace') as f:
		f.write(' '.join(cmd) + '\n\n')
		f.flush()
		try:
			rc = subprocess.run(cmd, stdout=f, stderr=subprocess.STDOUT, timeout=timeout).returncode
		except subprocess.TimeoutExpired:
			rc = 'timeout'
	return rc, round(time.time() - start, 1)


def read(path):
	if not os.path.exists(path):
		return ''
	with open(path, encoding='utf-8', errors='replace') as f:
		return f.read()


def editor_log_problems(text, rc, new_crashes, clean_end='LogExit: Exiting.'):
	"""The pass criteria every editor step shares. clean_end: the line a clean shutdown logs (-TestExit ends the
	editor with a forced RequestExit, which logs its own line instead of LogExit: Exiting.)."""
	problems = []
	if rc != 0:
		problems.append('exit code %s' % rc)
	errors = [l.strip() for l in text.splitlines() if 'LogPython: Error' in l]
	if errors:
		problems.append('%d LogPython: Error lines, first: %s' % (len(errors), errors[0][:300]))
	if clean_end not in text:
		problems.append('no clean shutdown (%s missing)' % clean_end)
	if new_crashes:
		problems.append('new crash folders: %s' % sorted(os.path.basename(c) for c in new_crashes))
	return problems


def step_smoke(a):
	log = os.path.join(a.out, 'smoke.log')
	before = crash_folders(a.project)
	rc, secs = run([editor(True), a.project, '-run=pythonscript', '-script=' + SMOKE_SCRIPT, '-nullrhi', '-stdout',
	                '-abslog=' + log] + COMMON, os.path.join(a.out, 'smoke.stdout.txt'), 1800)
	text = read(log)
	problems = editor_log_problems(text, rc, crash_folders(a.project) - before)
	if 'SMOKE RESULT OK' not in text:
		problems.append('no "SMOKE RESULT OK" line (the script failed or did not run)')
	python = next(((l.split('SMOKE python', 1)[1].split() or [None])[0] for l in text.splitlines() if 'SMOKE python' in l), None)
	return {'step': 'smoke', 'ok': not problems, 'seconds': secs, 'exit': rc, 'python': python, 'problems': problems,
	        'log': log}


def step_plugins(a):
	run_all = os.path.join(a.plugin_tests or '', 'run_all.py')
	if not a.plugin_tests or not os.path.exists(run_all) or not a.plugin_project:
		return {'step': 'plugins', 'ok': False, 'seconds': 0, 'exit': None,
		        'problems': ['not run: needs --plugin-tests (the plugin-smoke-scripts folder, with run_all.py) and '
		                     '--plugin-project (the project its make_project.py wrote)']}
	out = os.path.join(a.out, 'plugins')
	cmd = [sys.executable, run_all, '--engine', ENGINE_ROOT, '--project', a.plugin_project, '--out', out, '--fresh']
	if a.expect_python:
		cmd += ['--expect-python', a.expect_python]
	rc, secs = run(cmd, os.path.join(a.out, 'plugins.log'), 3 * 3600)
	summary = read(os.path.join(out, 'summary.json'))
	data = json.loads(summary) if summary else {}
	problems = [] if rc == 0 else ['exit code %s' % rc]
	problems += ['%s: %s' % (s['step'], '; '.join(s.get('problems') or ['failed'])) for s in data.get('steps', []) if not s.get('ok')]
	if not data:
		problems.append('no summary.json (see plugins.log)')
	return {'step': 'plugins', 'ok': not problems, 'seconds': secs, 'exit': rc, 'problems': problems,
	        'steps': {s['step']: s.get('ok') for s in data.get('steps', [])}, 'summary': os.path.join(out, 'summary.json')}


def test_results(index_json):
	with open(index_json, encoding='utf-8-sig') as f:
		d = json.load(f)
	return {t['fullTestPath']: t['state'] for t in d.get('tests', [])}


def step_automation(a):
	report = os.path.join(a.out, 'automation')
	log = os.path.join(a.out, 'automation.log')
	before = crash_folders(a.project)
	cmd = [editor(False), a.project, '-ExecCmds=Automation RunTests %s' % a.filter, '-TestExit=Automation Test Queue Empty',
	       '-ReportExportPath=' + report, '-windowed', '-abslog=' + log] + COMMON + (['-nullrhi'] if a.nullrhi else [])
	rc, secs = run(cmd, os.path.join(a.out, 'automation.stdout.txt'), 4 * 3600)
	problems = editor_log_problems(read(log), rc, crash_folders(a.project) - before,
	                               clean_end='TestExit: Automation Test Queue Empty')
	index = os.path.join(report, 'index.json')
	res = {'step': 'automation', 'seconds': secs, 'exit': rc, 'log': log, 'report': index}
	if not os.path.exists(index):
		problems.append('no index.json in the report folder')
	else:
		tests = test_results(index)
		failed = sorted(t for t, s in tests.items() if s != 'Success')
		res.update(tests=len(tests), passed=len(tests) - len(failed), failed=failed)
		if failed:
			problems.append('%d of %d tests failed' % (len(failed), len(tests)))
		if a.baseline:
			base = test_results(a.baseline)
			res['missing'] = sorted(set(base) - set(tests))
			res['new'] = sorted(set(tests) - set(base))
			res['changed'] = sorted(t for t in set(base) & set(tests) if base[t] != tests[t])
			if res['missing'] or res['changed']:
				problems.append('against the baseline: %d missing, %d with a different result'
				                % (len(res['missing']), len(res['changed'])))
	res.update(ok=not problems, problems=problems)
	return res


def main():
	ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
	ap.add_argument('--level', choices=('smoke', 'full'), default='smoke')
	ap.add_argument('--out', required=True, help='results folder (outside the engine tree)')
	ap.add_argument('--project', default=DEFAULT_PROJECT, help='project for the smoke and automation steps (default EngineTest)')
	ap.add_argument('--steps', help='comma list from smoke,plugins,automation (default: the level\'s)')
	ap.add_argument('--plugin-tests', help='folder with the plugin-smoke-scripts artifact\'s files (run_all.py)')
	ap.add_argument('--plugin-project', help='the project the plugin tests\' make_project.py wrote (PySmoke.uproject)')
	ap.add_argument('--expect-python', help='major.minor the plugins\' pip-install venv must run, e.g. 3.13')
	ap.add_argument('--filter', default=DEFAULT_FILTER, help='automation test filter (default %s)' % DEFAULT_FILTER)
	ap.add_argument('--nullrhi', action='store_true', help='run the automation step without a renderer')
	ap.add_argument('--baseline', help='an earlier automation run\'s index.json: missing tests and changed results fail')
	a = ap.parse_args()
	a.out, a.project = os.path.abspath(a.out), os.path.abspath(a.project)
	steps = a.steps.split(',') if a.steps else (['smoke'] if a.level == 'smoke' else ['smoke', 'plugins', 'automation'])
	if not os.path.exists(editor(True)):
		print('error: no editor at %s: build UnrealEditor first' % editor(True), file=sys.stderr)
		return 2
	if not os.path.exists(a.project):
		print('error: no project at %s' % a.project, file=sys.stderr)
		return 2
	os.makedirs(a.out, exist_ok=True)
	funcs = {'smoke': step_smoke, 'plugins': step_plugins, 'automation': step_automation}
	results = []
	start = time.time()
	for s in steps:
		print('== %s' % s, flush=True)
		r = funcs[s](a)
		results.append(r)
		if s == 'smoke' and not r['ok'] and len(steps) > 1:
			print('smoke failed: the other steps need a working interpreter, so they were not run', flush=True)
			break
	summary = {'engine': ENGINE_ROOT, 'host': HOST, 'level': a.level, 'seconds': round(time.time() - start, 1),
	           'ok': all(r['ok'] for r in results) and len(results) == len(steps), 'steps': results}
	with open(os.path.join(a.out, 'summary.json'), 'w', encoding='utf-8') as f:
		json.dump(summary, f, indent=1)
	print('\n%-12s %-6s %8s  details' % ('step', 'result', 'time'))
	for r in results:
		detail = '; '.join(r['problems']) or ('python %s' % r['python'] if r.get('python') else
		                                     ('%s of %s passed' % (r['passed'], r['tests']) if 'tests' in r else ''))
		print('%-12s %-6s %7ss  %s' % (r['step'], 'PASS' if r['ok'] else 'FAIL', r['seconds'], detail))
	print('\nsummary: %s' % os.path.join(a.out, 'summary.json'))
	return 0 if summary['ok'] else 1


if __name__ == '__main__':
	sys.exit(main())

# Copyright Epic Games, Inc. All Rights Reserved.
"""
Checks the checked-in Python versions against PythonVersions.txt (next to this file).

Run it after adding, removing or changing a Python version, and before submitting:

    <engine Python> -I Engine/Source/ThirdParty/Python3/CheckPythonVersions.py [--no-scan]

(<engine Python> is any Python; the engine's own is in Engine/Binaries/ThirdParty/Python3/<DIR_>/<platform>.)

Any Python 3.8 or later works. It checks:
  1. Layout: for every version in PythonVersions.txt and every platform it's present for, the files the build
     uses exist, and the SDK headers really are that version. A platform a version isn't present for is
     reported, not failed (platforms move to a new version one at a time), unless it's that platform's default.
  2. Helpers: PythonVersions.bat (Windows only) and python_versions.sh (when bash is available) resolve every
     version to the same folders and files as this script does.
  3. No hard-coded versions: the scripts, build files and code that use Python (CONSUMERS) get its version and
     folders from the helpers (Python3.Build.cs's Python3Versions, UBT's EnginePythonLocation, PythonVersions.bat,
     python_versions.sh, or UE_PYTHON_DIR in C++), so none of them may name a Python version, a Python3/<platform>
     or Python3/<version> folder, or build one from parts ("Python3", "Win64", or pathlib's "Python3" / "Win64")
     outside comments.
  4. Static files that can't call a helper (build graphs, .ini files, docs: STATIC_PATHS) may name the engine's
     Python folder, but only the one PythonVersions.txt selects for that platform, so a retired or moved version
     fails here instead of breaking them.
  5. Scan (unless --no-scan): no other file under Engine/ names a Python3/<platform> or Python3/<version>/<platform>
     folder or a hard-coded python3.XY/python3XY; new consumers go in CONSUMERS or STATIC_PATHS, data in SCAN_ALLOWED.
  6. OpenUSD plugInfo (Linux and Mac): every LibraryPath in USDCore's checked-in UsdResources names a library that
     exists, in the OpenUSD folder of the Python PythonVersions.txt selects for that platform (USD/<DIR_>/...,
     or the unversioned one when its DIR_ is "."). The USD BuildFor* scripts write them that way; the editor
     rewrites a runtime copy at startup, but anything that reads UsdResources without the engine uses these.
     Win64's LibraryPaths name Engine/Binaries/Win64, a build output, so they aren't checked.

Exit code 0 when everything passes, 1 otherwise.
"""
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ENGINE = os.path.normpath(os.path.join(HERE, '..', '..', '..'))
DATA_FILE = os.path.join(HERE, 'PythonVersions.txt')
PLATFORMS = ['Win64', 'WinArm64', 'Mac', 'Linux']

# Files that use Python's version or location, relative to Engine/. They must get both from the helpers.
CONSUMERS = [
	'Source/ThirdParty/Python3/Python3.Build.cs',
	'Source/ThirdParty/Python3/CopyPythonInstall_Win64.bat',
	'Source/ThirdParty/Python3/CopyPythonInstall_Mac.command',
	'Source/ThirdParty/Python3/BuildForLinux.sh',
	'Source/ThirdParty/Boost/Boost.Build.cs',
	'Source/ThirdParty/Boost/BuildForUE/Windows/BuildForWindows.bat',
	'Source/ThirdParty/Boost/BuildForUE/Mac/BuildForMac.command',
	'Source/ThirdParty/Boost/BuildForUE/Linux/BuildForLinux.sh',
	'Source/ThirdParty/Boost/BuildForUE/Linux/user-config.x86_64-unknown-linux-gnu.jam',
	'Source/ThirdParty/Boost/BuildForUE/Linux/user-config.aarch64-unknown-linux-gnueabi.jam',
	'Plugins/Runtime/USDCore/Source/UnrealUSDWrapper/UnrealUSDWrapper.Build.cs',
	'Plugins/Runtime/USDCore/Source/ThirdParty/USD/BuildForWindows.bat',
	'Plugins/Runtime/USDCore/Source/ThirdParty/USD/BuildForMac.command',
	'Plugins/Runtime/USDCore/Source/ThirdParty/USD/BuildForLinux.sh',
	'Build/BatchFiles/ExportUnrealConsole.bat',
	'Build/BatchFiles/ExportUnrealConsole.sh',
	# Tools that run the engine's Python (CY2026, retiring 3.11)
	'Source/Programs/UnrealBuildTool/System/EnginePythonLocation.cs',
	'Source/Programs/UnrealBuildTool/Modes/PipInstallMode.cs',
	'Source/Programs/AutomationTool/Gauntlet/Framework/Utils/Gauntlet.ReportGenUtils.cs',
	'Source/Programs/Enterprise/Datasmith/DatasmithFacadeCSharp/DatasmithFacadeCSharp.Target.cs',
	'Source/Programs/Enterprise/Datasmith/DatasmithMaxExporter/InstallerDirectLink/CreateMultilanguageInstaller.bat',
	'Source/Programs/UnrealAssetStringify/BuildScripts/UnrealAssetStringifyInstall.bat',
	'Source/Programs/UnrealAssetStringify/BuildScripts/UnrealAssetStringifyInstall.py',
	'Source/Programs/UnrealAssetStringify/Scripts/UnrealAssetStringifyOpenAsset.bat',
	'Source/Programs/WebTestsServerPy/createenv.bat',
	'Source/Programs/WebTestsServerPy/createenv.sh',
	'Source/ThirdParty/OpenSubdiv/BuildForWindows.bat',
	'Extras/UnrealRemoteConsole/ue_remote_console.bat',
	'Platforms/Wasm/Source/Programs/AutomationTool/WasmPlatform.Automation.cs',
	'Platforms/Wasm/Build/BuildDawn.ps1',
	'Plugins/VirtualProduction/Switchboard/Source/Switchboard/switchboard.bat',
	'Plugins/VirtualProduction/Switchboard/Source/Switchboard/switchboard.sh',
	'Plugins/VirtualProduction/Switchboard/Source/Switchboard/switchboard/devices/unreal/plugin_unreal.py',
	'Plugins/VirtualProduction/Switchboard/Source/SwitchboardEditor/Private/SwitchboardScriptInterop.cpp',
	'Plugins/Developer/UnrealCanvas/UnrealCanvasBridge/Source/UnrealCanvasBridge/Private/Install/UnrealCanvasInstaller.cpp',
	'Plugins/Experimental/Toolsets/ShellToolset/Source/ShellToolset/Private/Tests/ShellToolsetTests.cpp',
	'Plugins/Experimental/Animation/Kimodo/Scripts/RunAutomationTests.bat',
	'Plugins/Experimental/Animation/AnimGenOffline/Scripts/RunAutomationTests.bat',
	'Restricted/NotForLicensees/Source/Programs/AutomationTool/BuildScripts/RunEnterprisePythonTests.Automation.cs',
	'Restricted/NotForLicensees/Source/Programs/AutomationTool/BuildScripts/RunPythonScript.Automation.cs',
	'Restricted/NotForLicensees/Programs/AutoRTFM/build.go',
	'Restricted/NotForLicensees/Plugins/VirtualProduction/AIEditPreview/Scripts/bootstrap.py',
	'Restricted/NotForLicensees/Plugins/VirtualProduction/AIEditPreview/Source/AIEditPreview/Private/AIEditPreviewModule.cpp',
	'Restricted/NotForLicensees/Plugins/MerlinBridge/Source/MerlinBridge/Private/MerlinBridgeModule.cpp',
	'Restricted/NotForLicensees/Plugins/Orchestra/Source/EdScript/Private/PythonSupport/PythonHelperFunctions.cpp',
]
# Static file lists can't call a helper: they may name Python3/<platform> but not a version.
STATIC_LISTS = [
	'Build/Rsync/RsyncEngine.txt',
	'Build/InstalledEngineFilters.xml',
]
# Files that can't call a helper and name the engine's Python folder: it must be the one PythonVersions.txt selects.
STATIC_PATHS = [
	'Restricted/NotForLicensees/Build/DeployToolBuild.xml',
	'Restricted/NotForLicensees/Build/OnboardToolBuild.xml',
	'Restricted/NotForLicensees/Programs/SubmitTool/Config/Mac/MacSubmitTool.ini',
	'Restricted/NotForLicensees/Programs/SubmitTool/Config/Linux/LinuxSubmitTool.ini',
	'Restricted/NotForLicensees/Programs/UnrealGameSync/UnrealGameSync.ini',
	'Restricted/NotForLicensees/Source/Programs/Solaris/VerseLanguageTests/README.md',
	'Restricted/NotForLicensees/Plugins/Orchestra/Content/Python/init_unreal.py',
	'Platforms/Wasm/Docs/GettingStarted.md',
	'Platforms/Wasm/Docs/README.md',
	'Platforms/Wasm/KIT.md',
	'Platforms/Wasm/Skills/web-deploy/SKILL.md',
	'Platforms/Wasm/Skills/web-deploy/scripts/new_template_project.py',
	'Plugins/Experimental/Animation/AnimGenOffline/Scripts/Tests/HOW_TO_RUN_TESTS.md',
	'Source/Programs/UnrealBuildAccelerator/Visualizer/README.md',
	'Source/Programs/UnrealAssetStringify/Scripts/UnrealAssetStringifyP4VDiff.py',
]
# The scan's exceptions: recorded data (logs, sample tracebacks, test fixtures), tools that run some other Python, and this file.
SCAN_ALLOWED = [
	'Source/ThirdParty/Python3/CheckPythonVersions.py',
	'Source/Programs/AutomationTool/Gauntlet/SelfTest/TestData/',
	'Source/Programs/UnrealBuildAccelerator/Test/Private/UbaTestVerbs.cpp',
	'Source/ThirdParty/libVkLayer_khronos_validation/docker/docker-build-vklayers.sh',
	'Extras/AgentTools/ue_log_digest.py',
	'Extras/ushell/',
	'Programs/',  # Engine/Programs: build tools' logs and output, not source
]
SCAN_SKIP_DIRS = {'Intermediate', 'Saved', 'DerivedDataCache', 'Binaries', 'obj', 'bin', '__pycache__', 'node_modules', '.git', '.lore'}
SCAN_EXTENSIONS = ('.cs', '.cpp', '.h', '.inl', '.py', '.bat', '.cmd', '.sh', '.command', '.ps1', '.go', '.ini', '.xml', '.json',
	'.md', '.txt', '.js', '.ts', '.uplugin', '.uproject')
VERSION_FOLDER_LITERAL = re.compile(r'Python3[/\\]+(\d+\.\d+)[/\\]+(Win64|WinArm64|Mac|Linux)\b')
# "Python3", "Win64" as separate arguments (Path.Combine, os.path.join) or joined with pathlib's /
SPLIT_FOLDER_LITERAL = re.compile(r'(?:TEXT\()?["\']Python3["\']\)?\s*[,/]\s*(?:TEXT\()?["\'](Win64|WinArm64|Mac|Linux)["\']')
ANY_FOLDER = re.compile(r'Python3[/\\]+(?:(\d+\.\d+)[/\\]+)?(Win64|WinArm64|Mac|Linux)\b')
VERSION_LITERAL = re.compile(r'python3\.?1\d(?!\d)|python31\d|libpython3\.1\d|PYTHON_VERSION=3\.\d|using python : 3\.\d', re.IGNORECASE)
PLATFORM_FOLDER_LITERAL = re.compile(r'Python3[/\\]+(Win64|WinArm64|Mac|Linux)\b')
COMMENT = re.compile(r'^\s*(#|//|rem\b|::|\*|<!--)', re.IGNORECASE)

# OpenUSD's checked-in plugInfo files, relative to Engine/: platform -> (UsdResources folder, library folder under USD/<DIR_>/).
USD_PLUGIN = 'Plugins/Runtime/USDCore'
USD_PLUGINFO = {
	'Linux': ('Resources/UsdResources/Linux', 'Unix'),
	'Mac': ('Resources/UsdResources/Mac', 'Mac/lib'),
}
LIBRARY_PATH = re.compile(r'"LibraryPath"\s*:\s*"([^"]+)"')
ROOT_PATH = re.compile(r'"Root"\s*:\s*"([^"]*)"')

failures = []
notes = []


def fail(message):
	failures.append(message)


def read_data_file():
	values = {}
	for raw in open(DATA_FILE, encoding='utf-8'):
		line = raw.strip()
		if not line or line.startswith('#') or '=' not in line:
			continue
		key, value = line.split('=', 1)
		values[key] = value
	return values


def resolve(values, version, platform):
	"""The same rule as Python3.Build.cs, PythonVersions.bat and python_versions.sh."""
	folder = values['DIR_' + version]
	sub = platform if folder == '.' else os.path.join(folder, platform)
	tag = version.replace('.', '')
	bin_dir = os.path.join(ENGINE, 'Binaries', 'ThirdParty', 'Python3', sub)
	sdk_dir = os.path.join(ENGINE, 'Source', 'ThirdParty', 'Python3', sub)
	result = {
		'PYTHON_VERSION': version, 'PYTHON_TAG': tag, 'PYTHON_DIR': folder,
		'PYTHON_ABI': values.get('ABI_' + version, 'versioned'), 'PYTHON_PLATFORM': platform,
		'PYTHON_BIN_DIR': bin_dir, 'PYTHON_SDK_DIR': sdk_dir, 'PYTHON_INCLUDE': os.path.join(sdk_dir, 'include'),
		'PYTHON_BIN_REL': os.path.relpath(bin_dir, ENGINE),
	}
	if platform in ('Win64', 'WinArm64'):
		result.update(PYTHON_EXE=os.path.join(bin_dir, 'python.exe'), PYTHON_LIB=os.path.join(sdk_dir, 'libs', 'python%s.lib' % tag),
			PYTHON_DLL=os.path.join(bin_dir, 'python%s.dll' % tag), PYTHON_SHARED_LIB=os.path.join(bin_dir, 'python%s.dll' % tag))
	elif platform == 'Mac':
		lib = os.path.join(bin_dir, 'lib', 'libpython%s.dylib' % version)
		result.update(PYTHON_EXE=os.path.join(bin_dir, 'bin', 'python3'), PYTHON_LIB=lib, PYTHON_SHARED_LIB=lib)
	else:
		result.update(PYTHON_EXE=os.path.join(bin_dir, 'bin', 'python3'), PYTHON_LIB=os.path.join(sdk_dir, 'lib', 'libpython%s.a' % version),
			PYTHON_SHARED_LIB=os.path.join(bin_dir, 'lib', 'libpython%s.so' % version))
	return result


def required_files(paths, platform, version, abi):
	if platform in ('Win64', 'WinArm64'):
		files = [paths['PYTHON_EXE'], paths['PYTHON_DLL'], os.path.join(paths['PYTHON_BIN_DIR'], 'python3.dll'),
			os.path.join(paths['PYTHON_BIN_DIR'], 'Lib', 'os.py'), paths['PYTHON_LIB']]
		if abi == 'stable':
			files.append(os.path.join(paths['PYTHON_SDK_DIR'], 'libs', 'python3.lib'))
	elif platform == 'Mac':
		files = [paths['PYTHON_LIB'], os.path.join(paths['PYTHON_BIN_DIR'], 'bin', 'python' + version)]
	else:
		files = [paths['PYTHON_SHARED_LIB'] + '.1.0', paths['PYTHON_LIB'], os.path.join(paths['PYTHON_BIN_DIR'], 'bin', 'python' + version)]
	return files + [os.path.join(paths['PYTHON_INCLUDE'], 'Python.h'), os.path.join(paths['PYTHON_INCLUDE'], 'patchlevel.h')]


def header_version(include_dir):
	text = open(os.path.join(include_dir, 'patchlevel.h'), encoding='utf-8', errors='replace').read()
	major = re.search(r'#define\s+PY_MAJOR_VERSION\s+(\d+)', text)
	minor = re.search(r'#define\s+PY_MINOR_VERSION\s+(\d+)', text)
	return '%s.%s' % (major.group(1), minor.group(1)) if major and minor else None


def check_layout(values):
	versions = sorted(key[4:] for key in values if key.startswith('DIR_'))
	if not versions:
		fail('PythonVersions.txt lists no versions')
	present = {}
	for version in versions:
		for platform in PLATFORMS:
			paths = resolve(values, version, platform)
			if not os.path.isdir(paths['PYTHON_BIN_DIR']) and not os.path.isdir(paths['PYTHON_SDK_DIR']):
				notes.append('%s isn\'t present for %s' % (version, platform))
				continue
			present.setdefault(version, []).append(platform)
			missing = [f for f in required_files(paths, platform, version, paths['PYTHON_ABI']) if not os.path.isfile(f)]
			for f in missing:
				fail('%s %s: missing %s' % (version, platform, os.path.relpath(f, ENGINE)))
			if not missing:
				found = header_version(paths['PYTHON_INCLUDE'])
				if found != version:
					fail('%s %s: headers in %s are Python %s' % (version, platform, os.path.relpath(paths['PYTHON_INCLUDE'], ENGINE), found))
		if version not in present:
			fail('%s is listed but present for no platform' % version)
	default = values.get('DEFAULT')
	if default not in versions:
		fail('DEFAULT=%s isn\'t a listed version' % default)
	for platform in PLATFORMS:
		chosen = values.get('DEFAULT_' + platform, default)
		if chosen not in versions:
			fail('DEFAULT_%s=%s isn\'t a listed version' % (platform, chosen))
		elif platform not in present.get(chosen, []):
			fail('%s\'s default (%s) isn\'t present for it, so it can\'t build with Python there' % (platform, chosen))
	return versions, present


def run_bat_helper(version, platform):
	script = os.path.join(HERE, 'PythonVersions.bat')
	out = subprocess.run(['cmd', '/d', '/c', 'call', script, version, platform, '&&', 'set', 'PYTHON_'],
		capture_output=True, text=True)
	return out.returncode, dict(line.split('=', 1) for line in out.stdout.splitlines() if '=' in line)


def run_sh_helper(bash, version, platform):
	script = os.path.join(HERE, 'python_versions.sh').replace('\\', '/')
	command = '. "%s" && python_versions %s %s && set | grep "^PYTHON_"' % (script, version, platform)
	out = subprocess.run([bash, '-c', command], capture_output=True, text=True)
	return out.returncode, dict(line.split('=', 1) for line in out.stdout.splitlines() if '=' in line)


def same_path(a, b):
	norm = lambda p: os.path.normcase(os.path.normpath(re.sub(r'^/([a-zA-Z])/', r'\1:/', p.strip("'"))))
	return norm(a) == norm(b)


def check_helpers(values, versions):
	keys = ['PYTHON_VERSION', 'PYTHON_TAG', 'PYTHON_DIR', 'PYTHON_ABI', 'PYTHON_BIN_DIR', 'PYTHON_BIN_REL', 'PYTHON_SDK_DIR',
		'PYTHON_EXE', 'PYTHON_INCLUDE', 'PYTHON_LIB']
	if os.name == 'nt':
		for version in versions:
			for platform in ('Win64', 'WinArm64'):
				expected = resolve(values, version, platform)
				code, got = run_bat_helper(version, platform)
				if code != 0:
					fail('PythonVersions.bat %s %s failed' % (version, platform))
					continue
				for key in keys + ['PYTHON_DLL']:
					if not same_path(got.get(key, ''), expected[key]):
						fail('PythonVersions.bat %s %s: %s is %s, expected %s' % (version, platform, key, got.get(key), expected[key]))
	else:
		notes.append('PythonVersions.bat not checked (not Windows)')
	bash = shutil.which('bash')
	if bash:
		for version in versions:
			for platform in PLATFORMS:
				expected = resolve(values, version, platform)
				code, got = run_sh_helper(bash, version, platform)
				if code != 0:
					fail('python_versions.sh %s %s failed' % (version, platform))
					continue
				for key in keys + ['PYTHON_SHARED_LIB']:
					if not same_path(got.get(key, ''), expected[key]):
						fail('python_versions.sh %s %s: %s is %s, expected %s' % (version, platform, key, got.get(key), expected[key]))
	else:
		notes.append('python_versions.sh not checked (no bash)')


def check_literals():
	for rel in CONSUMERS + STATIC_LISTS:
		path = os.path.join(ENGINE, rel)
		if not os.path.isfile(path):
			notes.append('%s not found (not in this view?)' % rel)
			continue
		for number, line in enumerate(open(path, encoding='utf-8', errors='replace'), 1):
			if COMMENT.match(line):
				continue
			found = VERSION_LITERAL.search(line)
			if not found and rel in CONSUMERS:
				found = PLATFORM_FOLDER_LITERAL.search(line) or VERSION_FOLDER_LITERAL.search(line) or SPLIT_FOLDER_LITERAL.search(line)
			if found:
				fail('%s:%d hard-codes "%s"; get it from the Python version helpers' % (rel, number, found.group(0)))


def check_usd_pluginfo(values):
	usd = os.path.join(ENGINE, USD_PLUGIN)
	if not os.path.isdir(usd):
		notes.append('%s not found (not in this view?): plugInfo not checked' % USD_PLUGIN)
		return
	for platform, (resources_rel, lib_rel) in USD_PLUGINFO.items():
		version = values.get('DEFAULT_' + platform) or values.get('DEFAULT')
		folder = values.get('DIR_' + version) if version else None
		if folder is None:
			fail('PythonVersions.txt selects no Python for %s, so its OpenUSD plugInfo can\'t be checked' % platform)
			continue
		usd_sdk = os.path.join(usd, 'Source', 'ThirdParty', 'USD', *([] if folder == '.' else [folder]))
		expected = os.path.normcase(os.path.normpath(os.path.join(usd_sdk, lib_rel))) + os.sep
		resources = os.path.join(usd, resources_rel)
		checked = 0
		for root, _, files in os.walk(resources):
			if 'plugInfo.json' not in files:
				continue
			path = os.path.join(root, 'plugInfo.json')
			rel = os.path.relpath(path, ENGINE).replace(os.sep, '/')
			text = open(path, encoding='utf-8', errors='replace').read()
			found = ROOT_PATH.search(text)
			base = os.path.join(root, found.group(1) if found else '.')
			for library in LIBRARY_PATH.findall(text):
				if '@' in library:
					continue    # code-generation templates (@PLUG_INFO_LIBRARY_PATH@)
				checked += 1
				target = os.path.normpath(os.path.join(base, library))
				if not os.path.normcase(target).startswith(expected):
					fail('%s: LibraryPath "%s" isn\'t in %s, the OpenUSD build for Python %s (%s); rerun the USD BuildFor script\'s plugInfo step or modify_plugInfo_file.py'
						% (rel, library, os.path.relpath(expected, ENGINE).replace(os.sep, '/'), version, platform))
				elif not os.path.isfile(target):
					fail('%s: LibraryPath "%s" names a library that doesn\'t exist' % (rel, library))
		if checked:
			notes.append('OpenUSD plugInfo %s: %d LibraryPaths checked (Python %s)' % (platform, checked, version))
		else:
			notes.append('OpenUSD plugInfo %s: no plugInfo LibraryPaths under %s (not in this view?)' % (platform, resources_rel))


def selected_folder(values, platform):
	"""The folder under Python3 holding the selected version for a platform ('' for the unversioned one), or None."""
	version = values.get('DEFAULT_' + platform) or values.get('DEFAULT')
	folder = values.get('DIR_' + version) if version else None
	if folder is None:
		return None
	return '' if folder == '.' else folder


def check_static_paths(values):
	for rel in STATIC_PATHS:
		path = os.path.join(ENGINE, rel)
		if not os.path.isfile(path):
			notes.append('%s not found (not in this view?)' % rel)
			continue
		for number, line in enumerate(open(path, encoding='utf-8', errors='replace'), 1):
			for found in ANY_FOLDER.finditer(line):
				named, platform = found.group(1) or '', found.group(2)
				expected = selected_folder(values, platform)
				if expected is None:
					fail('%s:%d names "%s", but PythonVersions.txt selects no Python for %s' % (rel, number, found.group(0), platform))
				elif named != expected:
					want = 'Python3/%s%s' % (expected + '/' if expected else '', platform)
					fail('%s:%d names "%s"; the Python PythonVersions.txt selects for %s is in %s' % (rel, number, found.group(0), platform, want))
			found = VERSION_LITERAL.search(line)
			if found:
				fail('%s:%d hard-codes "%s"; name the interpreter without its version (bin/python3, python.exe)' % (rel, number, found.group(0)))


def scan_tree():
	"""Any other file under Engine/ that names a Python folder or a versioned interpreter, outside comments."""
	listed = set(CONSUMERS + STATIC_LISTS + STATIC_PATHS)
	python3_dirs = (os.path.join(ENGINE, 'Binaries', 'ThirdParty', 'Python3'), os.path.join(ENGINE, 'Source', 'ThirdParty', 'Python3'))
	for root, dirs, files in os.walk(ENGINE):
		dirs[:] = [d for d in dirs if d not in SCAN_SKIP_DIRS and not (root in python3_dirs and re.match(r'^\d+\.\d+$|^(Win64|WinArm64|Mac|Linux)$', d))]
		for name in files:
			if not name.endswith(SCAN_EXTENSIONS):
				continue
			path = os.path.join(root, name)
			rel = os.path.relpath(path, ENGINE).replace(os.sep, '/')
			if rel in listed or any(rel.startswith(a) for a in SCAN_ALLOWED):
				continue
			try:
				if os.path.getsize(path) > 4000000:
					continue
				text = open(path, encoding='utf-8', errors='ignore').read()
			except OSError:
				continue
			if 'ython3' not in text:
				continue
			for number, line in enumerate(text.splitlines(), 1):
				if COMMENT.match(line):
					continue
				found = ANY_FOLDER.search(line) or SPLIT_FOLDER_LITERAL.search(line)
				# vendored upstream sources (Source/ThirdParty) may name their own Python builds; only engine files can't
				if not found and not rel.startswith('Source/ThirdParty/'):
					found = VERSION_LITERAL.search(line)
				if found:
					fail('%s:%d names "%s": add the file to CONSUMERS (and use the helpers) or STATIC_PATHS, or to SCAN_ALLOWED if it is data' % (rel, number, found.group(0)))


def main():
	if not os.path.isfile(DATA_FILE):
		print('Missing %s' % DATA_FILE)
		return 1
	values = read_data_file()
	versions, present = check_layout(values)
	check_helpers(values, versions)
	check_literals()
	check_usd_pluginfo(values)
	check_static_paths(values)
	if '--no-scan' not in sys.argv[1:]:
		scan_tree()

	for version in versions:
		print('Python %s: %s' % (version, ', '.join(present.get(version, [])) or 'no platforms'))
	for note in notes:
		print('note: ' + note)
	for failure in failures:
		print('FAIL: ' + failure)
	print('%s (%d failure%s)' % ('FAILED' if failures else 'OK', len(failures), '' if len(failures) == 1 else 's'))
	return 1 if failures else 0


if __name__ == '__main__':
	sys.exit(main())

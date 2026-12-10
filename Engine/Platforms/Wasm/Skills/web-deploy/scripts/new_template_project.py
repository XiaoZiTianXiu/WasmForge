#!/usr/bin/env python3
# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Make a new project from a stock Blueprint or C++ template without the editor, the way the New Project dialog does
(GameProjectUtils::CreateProject for a template, Desktop / Maximum quality), so a template can be built, cooked and staged for
the web by scripts and agents:

  1. copy Templates/<template> without its FoldersToIgnore and FilesToIgnore (TemplateDefs.ini), moving folders by its
     FolderRenames, renaming files and replacing text by its FilenameReplacements and ReplacementsInFiles
     (%TEMPLATENAME% -> the new name); a C++ template's renamed UObject headers get ActiveClassRedirects and its modules
     take the new name, as the dialog does
  2. copy every SharedContentPacks entry from Templates/TemplateResources/<detail>/<MountName>/Content into Content/<MountName>
     (FFeaturePackContentSource::CopyAdditionalFilesToFolder; detail = EditDetailLevelPreference when the pack offers it),
     then the packs of the --variant the dialog's variant picker would add (TemplateDefs Variants, e.g. Combat or All)
  3. write the config values a new project gets (AddHardwareConfigValues, AddLumenConfigValues without disabling static
     lighting, AddRaytracingConfigValues, AddSubstrateConfigValues, AddNewProjectDefaultShadowConfigValues,
     AddPostProcessingConfigValues, AddUserInterfaceGameConfigValues, the template's ActiveGameNameRedirects, a new
     ProjectID): Substrate and Lumen on, as the dialog
  4. write <name>.uproject with the template's plugin list
  The project cooks both web mobile tiers ([/Script/WasmTargetPlatform.WasmTargetSettings] bTargetMobileDeferredTier=True,
  written out), and the page picks one per device. --forward-only writes False, so only the forward tier is cooked
  (--mobile-deferred, the default now, is kept for scripts).
  Options: --desktop-tier also sets bTargetDesktopTier=True (the web's SM5 tier, experimental, is cooked beside the mobile
  tiers, or beside the forward tier alone with --forward-only); --web-setting KEY=VALUE adds more keys to that section
  (the summary reports the tiers the file ends up with); --web-ready keeps plugins the
  web cannot run off for Wasm only (PlatformDenyList in the .uproject; none at present: OnlineSubsystemUtils holds the UDP
  net driver and OnlineSubsystemNull the sessions and LAN beacon the relay carries, and libOpus ships for the web).

    python new_template_project.py --template TP_ThirdPersonBP --out <folder>/<Name> [--engine-root <root>] [--forward-only]
                                   [--desktop-tier] [--variant <Name>] [--detail High|Standard] [--web-setting Key=Value ...] [--web-ready]
                                   [--force]
    python new_template_project.py --template TP_ThirdPersonBP --list-variants

A C++ template (a Source folder) gives a code project: build its <Name>Editor and <Name> targets before cooking. Stdlib only;
runs with the engine's own Python (Engine/Binaries/ThirdParty/Python3/3.13/Win64/python.exe). Exit 0 done, 1 failed, 2 usage.
"""
import argparse
import json
import os
import re
import shutil
import sys
import tempfile
import uuid

HERE = os.path.dirname(os.path.abspath(__file__))
# <root>/Engine/Platforms/Wasm/Skills/web-deploy/scripts
DEFAULT_ROOT = os.path.normpath(os.path.join(HERE, *[os.pardir] * 6))
TEXT_EXTENSIONS = ('.ini', '.cpp', '.h', '.cs', '.json', '.txt')


def read_text(path):
    raw = open(path, 'rb').read()
    return raw.decode('utf-8-sig'), raw.startswith(b'\xef\xbb\xbf')


def write_text(path, text, bom=False):
    """CRLF, as the template's files are (Perforce text files)."""
    data = text.replace('\r\n', '\n').replace('\n', '\r\n').encode('utf-8')
    with open(path, 'wb') as f:
        f.write((b'\xef\xbb\xbf' if bom else b'') + data)


def parse_struct_list(value):
    """(Extensions=("cpp","h"),From="x",To="y",bCaseSensitive=true) -> dict (enough for TemplateDefs' entries)."""
    out = {}
    m = re.search(r'Extensions=\(([^)]*)\)', value)
    if m:
        out['Extensions'] = [e.strip().strip('"') for e in m.group(1).split(',') if e.strip()]
    for key in ('From', 'To', 'MountName'):
        m = re.search(key + r'="([^"]*)"', value)
        if m:
            out[key] = m.group(1)
    m = re.search(r'bCaseSensitive=(\w+)', value)
    out['bCaseSensitive'] = bool(m and m.group(1).lower() == 'true')
    m = re.search(r'DetailLevels=\(([^)]*)\)', value)
    if m:
        out['DetailLevels'] = [d.strip().strip('"') for d in m.group(1).split(',') if d.strip()]
    return out


def split_groups(value):
    """The top-level parenthesised groups of '(a,(b)),(c)' -> ['(a,(b))', '(c)'] (quoted text may hold parentheses)."""
    groups, depth, start, quoted = [], 0, None, False
    for i, ch in enumerate(value):
        if ch == '"':
            quoted = not quoted
        elif quoted:
            continue
        elif ch == '(':
            if depth == 0:
                start = i
            depth += 1
        elif ch == ')':
            depth -= 1
            if depth == 0 and start is not None:
                groups.append(value[start:i + 1])
    return groups


def parse_variant(value):
    """(Name="Combat",LocalizedDisplayNames=(...),SharedContentPacks=((DetailLevels=(Standard),MountName="X"),...)) -> dict."""
    name = re.match(r'\(\s*Name="?([^",)]*)"?', value)
    packs = []
    m = re.search(r'SharedContentPacks=\(', value)
    if m:
        inner = split_groups(value[m.end() - 1:])
        packs = [parse_struct_list(g) for g in split_groups(inner[0][1:-1])] if inner else []
    return {'Name': name.group(1) if name else '', 'SharedContentPacks': [p for p in packs if 'MountName' in p]}


def template_defs(path):
    text, _ = read_text(path)
    defs = {'FoldersToIgnore': [], 'FilesToIgnore': [], 'FilenameReplacements': [], 'ReplacementsInFiles': [],
            'FolderRenames': [], 'SharedContentPacks': [], 'Variants': [], 'EditDetailLevelPreference': 'High'}
    for line in text.splitlines():
        line = line.strip()
        if not line or line.startswith(';') or '=' not in line:
            continue
        key, value = line.split('=', 1)
        if key in ('FoldersToIgnore', 'FilesToIgnore'):
            defs[key].append(value.strip().strip('"'))
        elif key in ('FilenameReplacements', 'ReplacementsInFiles', 'FolderRenames', 'SharedContentPacks'):
            defs[key].append(parse_struct_list(value))
        elif key == 'Variants':
            defs[key].append(parse_variant(value.strip()))
        elif key == 'EditDetailLevelPreference':
            defs[key] = value.strip().strip('"')
    return defs


def expand(token, template, name):
    return (token.replace('%TEMPLATENAME_UPPERCASE%', template.upper()).replace('%TEMPLATENAME_LOWERCASE%', template.lower())
            .replace('%TEMPLATENAME%', template).replace('%PROJECTNAME_UPPERCASE%', name.upper())
            .replace('%PROJECTNAME_LOWERCASE%', name.lower()).replace('%PROJECTNAME%', name))


def replace(text, rule, template, name):
    src, dst = expand(rule['From'], template, name), expand(rule['To'], template, name)
    if rule.get('bCaseSensitive'):
        return text.replace(src, dst)
    return re.sub(re.escape(src), lambda m: dst, text, flags=re.I)


def replace_in_file(text, rules, template, name):
    """ReplacementsInFiles as GameProjectUtils applies them, in two passes: every rule's From becomes a placeholder first
    (in rule order, honouring bCaseSensitive), then every placeholder its To. So no rule matches what an earlier rule
    wrote: with a project name that contains the template name, TP_FIRSTPERSON_API -> TP_FIRSTPERSONWEB_API stays that
    instead of the case-insensitive %TEMPLATENAME% rule turning it into TP_FirstPersonWebWEB_API."""
    marks = []
    for index, rule in enumerate(rules):
        src = expand(rule['From'], template, name)
        if not src:
            continue
        mark = f'\x00{index}\x01'  # control characters no source text holds; distinct ends, so two marks never form a third
        text = text.replace(src, mark) if rule.get('bCaseSensitive') else re.sub(re.escape(src), lambda m: mark, text, flags=re.I)
        marks.append((mark, expand(rule['To'], template, name)))
    for mark, dst in marks:
        text = text.replace(mark, dst)
    return text


class Ini:
    """Line-preserving ini edits: set a key in a section (replace or only when absent), adding the section if needed."""

    def __init__(self, path):
        self.path = path
        self.lines = read_text(path)[0].splitlines() if os.path.isfile(path) else []

    def _section(self, section):
        start = None
        for i, line in enumerate(self.lines):
            if line.strip() == f'[{section}]':
                start = i
                break
        if start is None:
            if self.lines and self.lines[-1].strip():
                self.lines.append('')
            self.lines += [f'[{section}]']
            return len(self.lines) - 1, len(self.lines)
        end = start + 1
        while end < len(self.lines) and not self.lines[end].lstrip().startswith('['):
            end += 1
        while end > start + 1 and not self.lines[end - 1].strip():
            end -= 1
        return start, end

    def set(self, section, key, value, replace_existing=True):
        if key[:1] in '+-.!':
            self.add(section, key, value)  # an array entry (--web-setting +Key=Value too) is added, never replaced
            return
        start, end = self._section(section)
        bare = key.lstrip('+-!.')
        for i in range(start + 1, end):
            k = self.lines[i].split('=', 1)[0].strip()
            if k == key or (k == bare and key == bare):
                if replace_existing:
                    self.lines[i] = f'{key}={value}'
                return
        self.lines.insert(end, f'{key}={value}')

    def add(self, section, key, value):
        """An array entry (+Key=Value): appended unless the same line is there already and no later line removes it."""
        start, end = self._section(section)
        lines = [line.strip() for line in self.lines[start + 1:end]]
        bare = key.lstrip('+-.!')
        entry, removal = f'{key}={value}', f'-{bare}={value}'
        last_entry = max((i for i, line in enumerate(lines) if line == entry), default=-1)
        # a later -Key=Value, or !Key=... (clear the whole array), takes the entry out again
        last_removal = max((i for i, line in enumerate(lines) if line == removal or line.startswith(f'!{bare}=')), default=-1)
        if last_entry < 0 or last_removal > last_entry:
            self.lines.insert(end, entry)

    def get(self, section, key):
        """The value of key's last plain line in section, matched without letter case as the config system does, or None."""
        start, end = self._section(section) if any(line.strip() == f'[{section}]' for line in self.lines) else (0, 0)
        found = [line.split('=', 1)[1].strip() for line in self.lines[start + 1:end]
                 if '=' in line and line.split('=', 1)[0].strip().lower() == key.lower()]
        return found[-1] if found else None

    def save(self):
        os.makedirs(os.path.dirname(self.path), exist_ok=True)
        write_text(self.path, '\n'.join(self.lines) + '\n')


R = '/Script/Engine.RendererSettings'
# GameProjectUtils.cpp (Release-5.8): (file, section, key, value, replace existing) in the order CreateProjectFromTemplate adds
NEW_PROJECT_VALUES = [
    ('DefaultEngine.ini', '/Script/HardwareTargeting.HardwareTargetingSettings', 'TargetedHardwareClass', 'Desktop', True),
    ('DefaultEngine.ini', '/Script/HardwareTargeting.HardwareTargetingSettings', 'DefaultGraphicsPerformance', 'Maximum', True),
    ('DefaultEngine.ini', R, 'r.GenerateMeshDistanceFields', 'True', True),
    ('DefaultEngine.ini', R, 'r.DynamicGlobalIlluminationMethod', '1', True),
    ('DefaultEngine.ini', R, 'r.ReflectionMethod', '1', True),
    ('DefaultEngine.ini', '/Script/WindowsTargetPlatform.WindowsTargetSettings', 'DefaultGraphicsRHI', 'DefaultGraphicsRHI_DX12', False),
    ('DefaultEngine.ini', R, 'r.SkinCache.CompileShaders', 'True', False),
    ('DefaultEngine.ini', R, 'r.RayTracing', 'True', False),
    ('DefaultEngine.ini', R, 'r.RayTracing.RayTracingProxies.ProjectEnabled', 'True', False),
    ('DefaultEngine.ini', R, 'r.Substrate', 'True', False),
    ('DefaultEngine.ini', R, 'r.Substrate.ProjectGBufferFormat', '0', False),
    ('DefaultEngine.ini', R, 'r.Shadow.Virtual.Enable', '1', True),
    ('DefaultEngine.ini', R, 'r.DefaultFeature.AutoExposure.ExtendDefaultLuminanceRange', 'True', False),
    ('DefaultEngine.ini', R, 'r.DefaultFeature.LocalExposure.HighlightContrastScale', '0.8', False),
    ('DefaultEngine.ini', R, 'r.DefaultFeature.LocalExposure.ShadowContrastScale', '0.8', False),
    ('DefaultGame.ini', 'ConsoleVariables', 'CommonUI.CheckKeyboardFocusAndParentage', '1', True),
    ('DefaultGame.ini', 'ConsoleVariables', 'CommonUI.DisallowUserFocusedWidgetForPendingFocusRecipient', '1', True),
    ('DefaultGame.ini', 'ConsoleVariables', 'CommonUI.FallbackToDesiredOnAutoRestoreFailure', '1', True),
]
WEB_SECTION = '/Script/WasmTargetPlatform.WasmTargetSettings'
# plugins enabled by default that the web cannot run (--web-ready). Not OnlineSubsystemUtils (IpNetDriver) or
# OnlineSubsystemNull (sessions, LAN beacon): the web socket subsystem relays their UDP, so joining a server needs them
WEB_DENY_PLUGINS = []


def walk(top):
    """os.walk that fails on any directory it cannot read: a skipped folder would silently drop files (a World Partition
    map's one-file-per-actor assets) from the new project."""
    def fail(error):
        raise SystemExit(f'cannot read {error.filename}: {error.strerror or error}')
    return os.walk(top, onerror=fail)


def ignored(rel, defs, template, name):
    # GameProjectUtils: a FoldersToIgnore entry is a path prefix (Content/ThirdPerson/Animations), FilesToIgnore a whole path
    if any(rel.lower().startswith(expand(f, template, name).lower().rstrip('/') + '/') for f in defs['FoldersToIgnore']):
        return True
    return any(rel.lower() == expand(f, template, name).lower() for f in defs['FilesToIgnore'])


def within(child, parent, real=True):
    """True when child is parent or inside it. Letter case never counts (a case-insensitive volume is the safe assumption
    for a refusal); real=True compares the resolved paths (links followed), real=False the paths as written."""
    resolve = os.path.realpath if real else os.path.abspath
    child, parent = (os.path.normcase(resolve(p)).casefold() for p in (child, parent))
    return child == parent or child.startswith(parent.rstrip(os.sep) + os.sep)


def inside(out, rel):
    """out/rel, refused when it would land outside the new project (a rooted or ../ path from a template rule)."""
    dest = os.path.normpath(os.path.join(out, rel))
    if not within(dest, out, real=False):  # the path as the rules make it (an old project's links do not count)
        raise SystemExit(f'a template rule puts {rel} outside the new project')
    return dest


def destination(rel, defs, template, name):
    """The new project's path for a template file: FolderRenames move its folder, FilenameReplacements rename its base name
    (the extension stays), as CreateProjectFromTemplate does."""
    folder, base = rel.rsplit('/', 1) if '/' in rel else ('', rel)
    stem, dot, ext = base.rpartition('.')
    if not dot:
        stem, ext = base, ''
    # GameProjectUtils.cpp: the first rule whose From starts the template's own subpath (FString::StartsWith, case-insensitive)
    # moves it; a rule never matches what another rule wrote (a project named <Template>Editor keeps Source/<Name>)
    source = folder
    for rule in defs['FolderRenames']:
        src = expand(rule.get('From', ''), template, name)
        if src and (source + '/').lower().startswith(src.lower() + '/'):
            folder = expand(rule.get('To', ''), template, name).rstrip('/') + source[len(src):]
            break
    for rule in defs['FilenameReplacements']:
        if ext.lower() in [e.lower() for e in rule.get('Extensions', [])]:
            stem = replace(stem, rule, template, name)
    return (folder + '/' if folder else '') + stem + (dot + ext if dot else '')


CONFIGURATIONS = {'unknown', 'debug', 'debuggame', 'development', 'shipping', 'test'}  # UnrealTargetConfiguration
WINDOWS_DEVICES = {'con', 'prn', 'aux', 'nul'} | {f'com{i}' for i in range(10)} | {f'lpt{i}' for i in range(10)}


def reserved_name(root, name):
    """Why a project name would collide with what UBT, the engine or Windows already use (None when it is free), like the
    dialog's IsValidProjectFileForCreation: a target named after a configuration or a platform is read as that by UBT, a
    module named like an engine module clashes with it, and a Windows device name cannot be a folder."""
    low = name.lower()
    if low in CONFIGURATIONS:
        return 'a build configuration'
    if low in WINDOWS_DEVICES:
        return 'a Windows device name'
    platforms = platform_names(root)
    if low in platforms or (low.endswith('targetplatform') and low[:-len('targetplatform')] in platforms):
        return 'a platform or platform group name'
    return 'an engine module' if low in engine_modules(root) else None


# UBT's target platforms and platform groups (UnrealTargetPlatform, UnrealPlatformGroup) that no DataDrivenPlatformInfo.ini
# names: the engine's own lists below add the rest (folder names, PlatformName, PlatformGroupName, IniParent)
UBT_PLATFORMS = {'win64', 'linux', 'linuxarm64', 'mac', 'ios', 'tvos', 'visionos', 'android', 'windows', 'microsoft',
                 'apple', 'unix', 'desktop', 'mobile', 'console', 'allplatforms'}


def platform_names(root):
    """Lower-case platform and platform-group names: UBT_PLATFORMS, every Engine/Platforms/<X> folder, every
    Engine/Config/<X> folder that holds a DataDrivenPlatformInfo.ini, and the PlatformName, PlatformGroupName and IniParent
    values those files give (Windows, Desktop, Mobile, Console, Unix, ...)."""
    names = set(UBT_PLATFORMS)
    files = []
    platforms = os.path.join(root, 'Engine', 'Platforms')
    for d in (os.listdir(platforms) if os.path.isdir(platforms) else []):
        names.add(d.lower())
        files.append(os.path.join(platforms, d, 'Config', 'DataDrivenPlatformInfo.ini'))
    config = os.path.join(root, 'Engine', 'Config')
    for d in (os.listdir(config) if os.path.isdir(config) else []):
        ddpi = os.path.join(config, d, 'DataDrivenPlatformInfo.ini')
        if os.path.isfile(ddpi):
            names.add(d.lower())
            files.append(ddpi)
    for ddpi in files:
        if os.path.isfile(ddpi):
            for line in read_text(ddpi)[0].splitlines():
                key, eq, value = line.partition('=')
                if eq and key.strip() in ('PlatformName', 'PlatformGroupName', 'IniParent'):
                    value = value.split(';', 1)[0].strip().strip('"')
                    if re.fullmatch(r'[A-Za-z0-9_]+', value):
                        names.add(value.lower())
    return names


def engine_modules(root):
    """Lower-case names of the engine's modules: the stem of every <Module>.Build.cs under Engine/Source, Engine/Plugins
    and Engine/Platforms (UBT's own rule), skipping the folders that never hold one (Public, Private, ThirdParty, ...)."""
    names = set()
    skip = {'public', 'private', 'internal', 'classes', 'thirdparty', 'intermediate', 'binaries', 'content', 'resources',
            'config', 'shaders', 'docs', 'extras', 'tests'}
    for top in ('Source', 'Plugins', 'Platforms'):
        for _, dirs, files in os.walk(os.path.join(root, 'Engine', top)):
            names.update(f[:-len('.Build.cs')].lower() for f in files if f.lower().endswith('.build.cs'))
            dirs[:] = [d for d in dirs if d.lower() not in skip]
    return names


def write_tiers(engine, mobile_deferred_tier, desktop_tier, web_settings):
    """Write the project's web tiers into its DefaultEngine.ini (engine: an Ini) and return (tiers, note) as the file ends up.
    Both mobile tiers unless --forward-only, written either way so the project keeps its tiers whatever the engine's default
    is. The engine does not run the deferred tier with r.MobileHDR off (TP_VirtualRealityBP), so such a template gets the
    forward tier only, and the note says why. --web-setting comes
    last and wins; the tiers and the note are read back from the file, so they always say what it holds."""
    off = lambda value: (value or '').lower() in ('false', '0', 'no', 'off')
    hdr_off = off(engine.get('/Script/Engine.RendererSettings', 'r.MobileHDR'))
    engine.set(WEB_SECTION, 'bTargetMobileDeferredTier', 'True' if mobile_deferred_tier and not hdr_off else 'False', True)
    if desktop_tier:
        engine.set(WEB_SECTION, 'bTargetDesktopTier', 'True', True)
    for kv in web_settings:
        k, _, v = kv.partition('=')
        engine.set(WEB_SECTION, k.strip(), v.strip(), True)
    on = lambda key: (engine.get(WEB_SECTION, key) or '').lower() in ('true', '1', 'yes', 'on')
    deferred_on = on('bTargetMobileDeferredTier')
    tiers = ['forward'] + (['mobile deferred'] if deferred_on else []) + (['desktop (experimental)'] if on('bTargetDesktopTier') else [])
    if hdr_off and deferred_on:
        note = ' (mobile HDR is off, and the engine does not run the deferred tier without it)'
    elif hdr_off and mobile_deferred_tier:
        note = ' (mobile HDR is off in this template: no deferred tier)'
    else:
        note = ''
    return tiers, note


def create(root, template, out, detail=None, desktop_tier=False, web_settings=(), force=False, web_ready=False, variant=None,
           mobile_deferred_tier=True):
    src = os.path.join(root, 'Templates', template)
    # the dialog takes the folder's .uproject whatever its name (TP_UEIntro_BP holds UEIntro.uproject); %TEMPLATENAME% is
    # that file's base name
    found = sorted(f for f in os.listdir(src) if f.lower().endswith('.uproject')) if os.path.isdir(src) else []
    source_uproject = template + '.uproject' if template + '.uproject' in found else (found[0] if len(found) == 1 else None)
    if source_uproject is None:
        raise SystemExit(f'no template {src}' + (f' (several .uproject files: {", ".join(found)})' if found else ''))
    tname = os.path.splitext(source_uproject)[0]
    code = os.path.isdir(os.path.join(src, 'Source'))
    name = os.path.basename(os.path.normpath(out))
    if not re.match(r'^[A-Za-z][A-Za-z0-9_]{0,19}$', name):
        raise SystemExit(f"'{name}' is not a project name the editor accepts (a letter, then letters, digits or _; 20 at most)")
    why = reserved_name(root, name)  # a Blueprint project gets targets and a module of that name as soon as it needs code
    if why:
        raise SystemExit(f"'{name}' is {why}: the project's module and targets take its name, so pick another")
    # --force deletes --out: never the engine, the templates, a folder inside them or one that holds them
    for keep in (os.path.join(root, 'Engine'), os.path.join(root, 'Templates')):
        if within(out, keep) or within(keep, out):
            raise SystemExit(f'{out} overlaps {keep}: make the project beside them (for example <root>/{name})')
    defs = template_defs(os.path.join(src, 'Config', 'TemplateDefs.ini'))
    detail = detail or defs['EditDetailLevelPreference']
    variant_packs = []
    if variant is not None:
        if not variant.strip():
            raise SystemExit(f"--variant needs a name (variants of {template}: {', '.join(v['Name'] for v in defs['Variants']) or 'none'})")
        # GameProjectUtils::CreateProjectFromTemplate: the chosen variant's packs are inserted after the template's own
        chosen = next((v for v in defs['Variants'] if v['Name'].lower() == variant.lower()), None)
        if chosen is None:
            raise SystemExit(f"{template} has no variant '{variant}' (variants: {', '.join(v['Name'] for v in defs['Variants']) or 'none'})")
        variant_packs = chosen['SharedContentPacks']
    # every refusal comes before an existing project is replaced (--force): the whole copy is planned first
    for pack in defs['SharedContentPacks'] + variant_packs:
        levels = pack.get('DetailLevels') or [detail]
        level = detail if detail in levels else levels[0]
        if not os.path.isdir(os.path.join(root, 'Templates', 'TemplateResources', level, pack['MountName'], 'Content')):
            raise SystemExit(f"shared pack {pack['MountName']} ({level}) missing under Templates/TemplateResources")
        for ext in ('', '__ExternalActors__/', '__ExternalObjects__/'):
            inside(out, f"Content/{ext}{pack['MountName']}")
    plan = []
    for dirpath, _, files in walk(src):
        for f in files:
            rel = os.path.relpath(os.path.join(dirpath, f), src).replace('\\', '/')
            if not ignored(rel, defs, tname, name):
                dest_rel = destination(rel, defs, tname, name).lstrip('/')  # the dialog's path append adds no root
                plan.append((dirpath, f, dest_rel, inside(out, dest_rel)))
    # two reflected headers with one base name (a project named like a template variant's prefix) break UHT and the build
    headers = {}
    for _, f, dest_rel, _ in plan:
        if dest_rel.lower().startswith('source/') and dest_rel.lower().endswith('.h'):
            headers.setdefault(os.path.basename(dest_rel).lower(), []).append(dest_rel)
    clashes = [paths for paths in headers.values() if len(paths) > 1]
    if clashes:
        raise SystemExit(f"'{name}' makes headers with the same name ({'; '.join(', '.join(p) for p in clashes[:3])}): pick another name")
    if os.path.exists(out) and not force:
        raise SystemExit(f'{out} exists (--force replaces it)')
    # the project is made in a sibling folder and moved into place at the end: a failure on the way leaves --out as it was
    # a fresh folder of this run's own (tempfile.mkdtemp never reuses a name, so nothing that exists is deleted)
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)  # --out's parent may be new
    final, out = out, tempfile.mkdtemp(prefix=f'.{name}.new-', dir=os.path.dirname(os.path.abspath(out)))
    plan = [(dirpath, f, dest_rel, os.path.join(out, os.path.relpath(dest, final))) for dirpath, f, dest_rel, dest in plan]
    try:
        return _fill(root, template, src, source_uproject, out, final, name, tname, code, defs, plan, detail, variant,
                     variant_packs, desktop_tier, web_settings, web_ready, mobile_deferred_tier, force)
    except BaseException:
        shutil.rmtree(out, ignore_errors=True)
        raise


def _fill(root, template, src, source_uproject, out, final, name, tname, code, defs, plan, detail, variant, variant_packs,
          desktop_tier, web_settings, web_ready, mobile_deferred_tier, force):
    """create()'s copy and settings into the sibling folder out, then the move to final (--out)."""
    copied = 0
    class_renames = []
    for dirpath, f, dest_rel, dest in plan:
        os.makedirs(os.path.dirname(dest), exist_ok=True)
        ext = os.path.splitext(f)[1].lstrip('.').lower()
        rules = [r for r in defs['ReplacementsInFiles'] if ext in [e.lower() for e in r.get('Extensions', [])]]
        if rules:
            text, bom = read_text(os.path.join(dirpath, f))
            text = replace_in_file(text, rules, tname, name)
            with open(dest, 'wb') as fh:   # keep the file's own line endings
                fh.write((b'\xef\xbb\xbf' if bom else b'') + text.encode('utf-8'))
        else:
            shutil.copyfile(os.path.join(dirpath, f), dest)
        os.chmod(dest, 0o666)
        copied += 1
        # UDefaultTemplateProjectDefs::IsClassRename: a renamed header with a .generated.h include is a UObject class
        old_stem, new_stem = os.path.splitext(f)[0], os.path.splitext(os.path.basename(dest_rel))[0]
        if ext == 'h' and old_stem != new_stem and '.generated.h"' in read_text(dest)[0].lower():
            class_renames.append((old_stem, new_stem))
    packs = []
    for pack in defs['SharedContentPacks'] + variant_packs:
        mount = pack['MountName']
        levels = pack.get('DetailLevels') or [detail]
        level = detail if detail in levels else levels[0]
        content = os.path.join(root, 'Templates', 'TemplateResources', level, mount, 'Content')
        if not os.path.isdir(content):
            raise SystemExit(f'shared pack {mount} ({level}) missing: {content}')
        n = 0
        # FFeaturePackContentSource::CopyAdditionalFilesToFolder: <pack>/Content/X -> Content/<mount>/X, and the pack's
        # one-file-per-actor folders <pack>/__ExternalActors__/X and __ExternalObjects__/X -> Content/__External...__/<mount>/X
        # (the variant maps are World Partition maps whose actors live there)
        pack_root = os.path.dirname(content)
        for src_dir, dest_dir in [(content, inside(out, f'Content/{mount}'))] + [
                (os.path.join(pack_root, ext), inside(out, f'Content/{ext}/{mount}'))
                for ext in ('__ExternalActors__', '__ExternalObjects__')]:
            if not os.path.isdir(src_dir):
                continue  # a pack without one-file-per-actor folders
            for dirpath, _, files in walk(src_dir):
                for f in files:
                    dest = os.path.join(dest_dir, os.path.relpath(os.path.join(dirpath, f), src_dir))
                    os.makedirs(os.path.dirname(dest), exist_ok=True)
                    shutil.copyfile(os.path.join(dirpath, f), dest)
                    os.chmod(dest, 0o666)
                    n += 1
        packs.append(f'{mount} ({level}, {n} files)')
        copied += n
    inis = {}
    for file, section, key, value, rep in NEW_PROJECT_VALUES:
        inis.setdefault(file, Ini(os.path.join(out, 'Config', file))).set(section, key, value, rep)
    engine = inis.setdefault('DefaultEngine.ini', Ini(os.path.join(out, 'Config', 'DefaultEngine.ini')))
    # UDefaultTemplateProjectDefs::AddConfigValues (every template), then the class renames (code templates)
    engine.add('/Script/Engine.Engine', '+ActiveGameNameRedirects', f'(OldGameName="/Script/{tname}",NewGameName="/Script/{name}")')
    engine.add('/Script/Engine.Engine', '+ActiveGameNameRedirects', f'(OldGameName="{tname}",NewGameName="/Script/{name}")')
    pid = uuid.uuid4().hex.upper()
    inis.setdefault('DefaultGame.ini', Ini(os.path.join(out, 'Config', 'DefaultGame.ini'))).set(
        '/Script/EngineSettings.GeneralProjectSettings', 'ProjectID', pid, True)
    for old, new in class_renames:
        engine.add('/Script/Engine.Engine', '+ActiveClassRedirects', f'(OldClassName="{old}",NewClassName="{new}")')
    tiers, tier_note = write_tiers(engine, mobile_deferred_tier, desktop_tier, web_settings)
    for ini in inis.values():
        ini.save()
    descriptor = json.loads(read_text(os.path.join(src, source_uproject))[0])
    descriptor['EngineAssociation'] = ''
    descriptor['Category'] = ''
    descriptor['Description'] = ''
    # FProjectDescriptor::Write leaves out an empty Modules list (the dialog saves the descriptor); UAT reads any "Modules"
    # key as a code project and then finds no targets for a Blueprint template such as TP_BlankBP
    if not descriptor.get('Modules'):
        descriptor.pop('Modules', None)
    for module in descriptor.get('Modules', []):
        # the dialog's "Fix up module names": the template's name inside each module name becomes the project's
        module['Name'] = module.get('Name', '').replace(tname, name)
    if web_ready:
        plugins = descriptor.setdefault('Plugins', [])
        for plugin in WEB_DENY_PLUGINS:
            entry = next((p for p in plugins if p.get('Name') == plugin), None)
            if entry is None:
                entry = {'Name': plugin, 'Enabled': True}
                plugins.append(entry)
            deny = entry.setdefault('PlatformDenyList', [])
            if 'Wasm' not in deny:
                deny.append('Wasm')
    with open(os.path.join(out, name + '.uproject'), 'w', encoding='utf-8', newline='\r\n') as f:
        json.dump(descriptor, f, indent='\t')
        f.write('\n')
    # the swap: the old project (--force) is moved aside, the new one moved in, and the old one deleted only after that;
    # a failed move puts the old one back
    old = None
    if os.path.exists(final):
        if not force:
            raise SystemExit(f'{final} exists (--force replaces it)')
        old = os.path.join(os.path.dirname(os.path.abspath(final)), f'.{name}.old-{uuid.uuid4().hex[:12]}')  # a new name
        os.replace(final, old)
    try:
        os.replace(out, final)
    except OSError:
        if old is not None:
            os.replace(old, final)
        raise
    if old is not None:
        shutil.rmtree(old, ignore_errors=True)
    uproject = os.path.join(final, name + '.uproject')
    print(f'new_template_project: {uproject} from {template}{" (C++)" if code else ""}: {copied} files'
          f'{f", {len(class_renames)} class redirects" if class_renames else ""}; shared packs {", ".join(packs) or "none"}; '
          f'Substrate, Lumen and the new-project values set{f"; variant {variant}" if variant else ""}'
          f'; tiers: {", ".join(tiers)}{tier_note}'
          f'{"; web-ready plugin rules" if web_ready and WEB_DENY_PLUGINS else ""}')
    return uproject


def self_test():
    import tempfile
    tmp = tempfile.mkdtemp()
    try:
        p = os.path.join(tmp, 'Config', 'DefaultEngine.ini')
        os.makedirs(os.path.dirname(p))
        write_text(p, '[/Script/Engine.RendererSettings]\nr.Substrate=False\nr.ReflectionMethod=0\n\n[URL]\nGameName=X\n')
        ini = Ini(p)
        ini.set(R, 'r.Substrate', 'True', False)
        ini.set(R, 'r.ReflectionMethod', '1', True)
        ini.set(R, 'r.RayTracing', 'True', False)
        ini.set(WEB_SECTION, 'bTargetMobileDeferredTier', 'True')
        ini.set(WEB_SECTION, 'bTargetDesktopTier', 'True')
        ini.save()
        text = read_text(p)[0]
        assert 'r.Substrate=False' in text and 'r.ReflectionMethod=1' in text and 'r.RayTracing=True' in text, text
        assert text.index('r.RayTracing=True') < text.index('[URL]') and f'[{WEB_SECTION}]\r\nbTargetMobileDeferredTier=True\r\nbTargetDesktopTier=True' in text, text
        assert replace('GameName=TP_ThirdPersonBP', {'From': '%TEMPLATENAME%', 'To': '%PROJECTNAME%'}, 'TP_ThirdPersonBP', 'TPWeb') == 'GameName=TPWeb'
        rule = parse_struct_list('(Extensions=("cpp","h","ini","cs"),From="%TEMPLATENAME%",To="%PROJECTNAME%",bCaseSensitive=false)')
        assert rule['Extensions'] == ['cpp', 'h', 'ini', 'cs'] and not rule['bCaseSensitive']
        pack = parse_struct_list('(MountName="Characters",DetailLevels=("High"))')
        assert pack == {'MountName': 'Characters', 'DetailLevels': ['High'], 'bCaseSensitive': False}, pack
        try:
            list(walk(os.path.join(tmp, 'no-such-folder')))
            raise AssertionError('walk did not fail on an unreadable folder')
        except SystemExit:
            pass
        var = parse_variant('(Name="All",LocalizedDisplayNames=((Language="en",Text="All (a, b)")),SharedContentPacks=('
                            '(DetailLevels=(Standard),MountName="Variant_A"),(MountName="Input",DetailLevels=("High"))))')
        assert var['Name'] == 'All' and [p['MountName'] for p in var['SharedContentPacks']] == ['Variant_A', 'Input'], var
        assert var['SharedContentPacks'][1]['DetailLevels'] == ['High'], var
        defs = {'FolderRenames': [parse_struct_list('(From="Source/%TEMPLATENAME%",To="Source/%PROJECTNAME%")'),
                                  parse_struct_list('(From="Source/%TEMPLATENAME%Editor", To="Source/%PROJECTNAME%Editor")')],
                'FilenameReplacements': [rule], 'FoldersToIgnore': ['Binaries', 'Content/TP/Animations'], 'FilesToIgnore': []}
        assert destination('Source/TP/Variant_A/TPCharacter.h', defs, 'TP', 'Web') == 'Source/Web/Variant_A/WebCharacter.h'
        assert destination('Source/TP.Target.cs', defs, 'TP', 'Web') == 'Source/Web.Target.cs'
        assert destination('Source/TPEditor/TPEditor.Build.cs', defs, 'TP', 'Web') == 'Source/WebEditor/WebEditor.Build.cs'
        assert destination('Content/TP/TP_Map.umap', defs, 'TP', 'Web') == 'Content/TP/TP_Map.umap'
        assert ignored('Content/TP/Animations/A.uasset', defs, 'TP', 'Web') and ignored('Binaries/x.dll', defs, 'TP', 'Web')
        assert not ignored('Content/TP/AnimationsX/A.uasset', defs, 'TP', 'Web')
        assert not {'OnlineSubsystemUtils', 'OnlineSubsystemNull'} & set(WEB_DENY_PLUGINS)  # the net driver joins through the relay
        ini.add('/Script/Engine.Engine', '+ActiveClassRedirects', '(OldClassName="A",NewClassName="B")')
        ini.add('/Script/Engine.Engine', '+ActiveClassRedirects', '(OldClassName="C",NewClassName="D")')
        ini.add('/Script/Engine.Engine', '+ActiveClassRedirects', '(OldClassName="A",NewClassName="B")')
        assert sum(line.startswith('+ActiveClassRedirects=') for line in ini.lines) == 2, ini.lines
        ini.set('/Script/WasmTargetPlatform.WasmTargetSettings', '+ShaderColdContainers', 'a')
        ini.set('/Script/WasmTargetPlatform.WasmTargetSettings', '+ShaderColdContainers', 'b')
        assert sum(line.startswith('+ShaderColdContainers=') for line in ini.lines) == 2, ini.lines
        ini.set(WEB_SECTION, '-ShaderColdContainers', 'a')  # a later removal: the same entry is added again after it
        ini.add(WEB_SECTION, '+ShaderColdContainers', 'a')
        start, end = ini._section(WEB_SECTION)
        assert ini.lines[end - 1] == '+ShaderColdContainers=a', ini.lines[start:end]
        # a project name that holds the template name: two-pass file replacements, folder rules on the source path
        upper = parse_struct_list('(Extensions=("h"),From="%TEMPLATENAME_UPPERCASE%",To="%PROJECTNAME_UPPERCASE%",bCaseSensitive=true)')
        assert replace_in_file('class TP_API ATpCharacter', [upper, rule], 'Tp', 'TpWeb') == 'class TPWEB_API ATpWebCharacter'
        assert destination('Source/TP/A.h', defs, 'TP', 'TPEditor') == 'Source/TPEditor/A.h'
        assert destination('Source/TPEditor/B.h', defs, 'TP', 'TPEditor') == 'Source/TPEditorEditor/B.h'
        assert inside(tmp, 'Source/x.h').startswith(os.path.normpath(tmp))
        for bad in ('../x.h', 'a/../../x.h'):
            try:
                inside(tmp, bad)
                raise AssertionError(f'{bad} was let out of the project')
            except SystemExit:
                pass
        # names a C++ project cannot take (its module and target take the name)
        fake = os.path.join(tmp, 'fake-engine')
        os.makedirs(os.path.join(fake, 'Engine', 'Source', 'Runtime', 'Core', 'Public'))
        write_text(os.path.join(fake, 'Engine', 'Source', 'Runtime', 'Core', 'Core.Build.cs'), '// module\n')
        os.makedirs(os.path.join(fake, 'Engine', 'Platforms', 'Wasm'))
        for bad, why in (('Shipping', 'configuration'), ('Win64', 'platform'), ('wasm', 'platform'),
                         ('WasmTargetPlatform', 'platform'), ('CON', 'device'), ('core', 'module')):
            got = reserved_name(fake, bad)
            assert got and why in got, (bad, got)
        assert reserved_name(fake, 'WebCpp') is None and reserved_name(fake, 'TP_ThirdPersonWeb') is None
        assert reserved_name(fake, 'Public') is None  # a folder name, not a module
        # platform and platform-group names, from the engine's own platform info files and UBT's groups
        os.makedirs(os.path.join(fake, 'Engine', 'Config', 'Windows'))
        write_text(os.path.join(fake, 'Engine', 'Config', 'Windows', 'DataDrivenPlatformInfo.ini'),
                   '[DataDrivenPlatformInfo]\nPlatformGroupName=Desktop\nIniParent=WindowsBase\n')
        for bad in ('Windows', 'windows', 'Desktop', 'WindowsBase', 'Microsoft', 'Unix', 'Mobile', 'Console', 'AllPlatforms'):
            got = reserved_name(fake, bad)
            assert got and 'platform' in got, (bad, got)
        try:
            create(fake, 'TP_None', os.path.join(fake, 'Engine', 'Mine'))
            raise AssertionError('a template that does not exist was not refused')
        except SystemExit:
            pass
        # the tier logic on a project config: default, --forward-only, mobile HDR off, and a --web-setting over it
        def tiers_for(hdr, deferred, settings=()):
            path = os.path.join(tmp, 'tiers', 'DefaultEngine.ini')
            os.makedirs(os.path.dirname(path), exist_ok=True)
            write_text(path, '[/Script/Engine.RendererSettings]\n' + ('r.MobileHDR=False\n' if not hdr else '') + 'r.X=1\n')
            project = Ini(path)
            got = write_tiers(project, deferred, False, settings)
            return got, project.get(WEB_SECTION, 'bTargetMobileDeferredTier')
        assert tiers_for(True, True) == ((['forward', 'mobile deferred'], ''), 'True')
        assert tiers_for(True, False) == ((['forward'], ''), 'False')
        assert tiers_for(False, True) == ((['forward'], ' (mobile HDR is off in this template: no deferred tier)'), 'False')
        assert tiers_for(False, False) == ((['forward'], ''), 'False')
        (tiers, note), value = tiers_for(False, True, ['bTargetMobileDeferredTier=True'])
        assert tiers == ['forward', 'mobile deferred'] and 'does not run the deferred tier' in note and value == 'True', (
            tiers, note, value)
        (tiers, note), value = tiers_for(True, True, ['bTargetMobileDeferredTier=False'])
        assert tiers == ['forward'] and note == '' and value == 'False', (tiers, note, value)
        print('new_template_project: self-test passed')
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def main(argv=None):
    # a console or redirect that cannot encode a path (a Japanese folder on cp1252) gets '?' instead of an exception
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, 'reconfigure'):
            stream.reconfigure(errors='replace')
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--template')
    ap.add_argument('--out', help='the new project folder; its name is the project name')
    ap.add_argument('--engine-root', default=DEFAULT_ROOT, help='the folder holding Engine/ and Templates/')
    ap.add_argument('--detail', choices=['High', 'Standard'])
    tiers = ap.add_mutually_exclusive_group()
    tiers.add_argument('--forward-only', action='store_true', help='cook the forward tier only (the default cooks both mobile '
                       'tiers)')
    tiers.add_argument('--mobile-deferred', action='store_true', help='the default now (both mobile tiers); kept for scripts')
    ap.add_argument('--desktop-tier', action='store_true', help='also cook the experimental desktop (SM5) tier')
    ap.add_argument('--variant', help="a TemplateDefs variant (the dialog's variant picker), e.g. Combat or All")
    ap.add_argument('--list-variants', action='store_true', help="print the template's variants and their packs")
    ap.add_argument('--web-setting', action='append', default=[])
    ap.add_argument('--web-ready', action='store_true')
    ap.add_argument('--force', action='store_true')
    ap.add_argument('--self-test', action='store_true')
    args = ap.parse_args(argv)
    if args.self_test:
        self_test()
        return 0
    if args.list_variants:
        if not args.template:
            ap.error('--list-variants needs --template')
        src = os.path.join(args.engine_root, 'Templates', args.template)
        if not os.path.isfile(os.path.join(src, 'Config', 'TemplateDefs.ini')):
            raise SystemExit(f'no template {src}')
        defs = template_defs(os.path.join(src, 'Config', 'TemplateDefs.ini'))
        for v in defs['Variants']:
            print(f"{v['Name']}: {', '.join(p['MountName'] for p in v['SharedContentPacks'])}")
        return 0
    if not args.template or not args.out:
        ap.error('--template and --out are required')
    create(args.engine_root, args.template, os.path.abspath(args.out), args.detail, args.desktop_tier, args.web_setting,
           args.force, args.web_ready, args.variant, not args.forward_only)
    return 0


if __name__ == '__main__':
    sys.exit(main())

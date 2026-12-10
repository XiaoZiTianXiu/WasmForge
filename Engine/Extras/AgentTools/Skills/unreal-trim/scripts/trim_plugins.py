"""Plugin and module graph of a target, and the plugin consistency checks that prevent the two boot crashes of plugin cuts.

  trim_plugins.py check --export <target.json> [--receipt <Target>.target] [--uproject <p>.uproject]
                        [--disabled <name|@file> ...] [--json <out.json>] [--md <out.md>]
  trim_plugins.py why --export <target.json> <module> [--uproject ...]
      The shortest Build.cs dependency chain from the target's roots (Launch, the project's modules, enabled plugins'
      modules) to <module>: what keeps an engine module in the binary when no plugin owns it.
  trim_plugins.py diff <old target.json> <new target.json> [--code <trim_code.json>] [--md <out.md>]
  trim_plugins.py graph --export <target.json> [--receipt ...] [--uproject ...] [--disabled ...] [--code <trim_code.json>]
                        [--plugin <name> ...] [--json ...] [--md ...] [--top 60]

<target.json> is UBT's module export of the target you ship, fresh for each platform:
  RunUBT.bat <Target> <Platform> <Configuration> -Project=<p>.uproject -Mode=JsonExport -OutputFile=<target.json>
<Target>.target is the build receipt (Binaries/<Platform>/<Target>.target); the plugins UBT enabled are the .uplugin
files among its runtime dependencies. Without a receipt the enabled set is derived from the modules in the binary.

check (exit 1 when anything is found):
- denied but linked: a plugin that is disabled (the .uproject's "Enabled": false, --disabled, or not enabled in the
  receipt) whose C++ runtime module is in the binary because a Build.cs links it. Its module never starts and
  GetModuleChecked asserts at boot. Denying it saves nothing: cut the Build.cs edge (listed) first.
- enabled but unbuilt: an enabled plugin with a runtime module for this platform, target type and configuration that is
  not in the binary. At run time the plugin manager tries to load it and the game exits ("Plugin 'X' failed to load
  because module 'X' could not be found").
graph: per plugin (and per engine folder, third party, project): modules in the binary, code and data bytes (from
trim_code.py's JSON), which other modules' Build.cs link it (the edges a cut must remove), and what leaves with it:
the modules no longer reachable from the target's roots (Launch, the project's modules, the other enabled plugins'
modules) once the plugin's modules are gone. "Leaves with it" is an upper bound until the link proves it.
"""
import argparse
import collections
import json
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from trimlib import common  # noqa: E402

RUNTIME_TYPES = {'Runtime', 'RuntimeNoCommandlet', 'RuntimeAndProgram', 'ClientOnly', 'ClientOnlyNoCommandlet',
                 'ServerOnly', 'CookedOnly', 'UncookedOnly'}
_TRAILING = re.compile(r',(\s*[}\]])')


def load_json_lenient(path):
    text = open(path, encoding='utf-8-sig', errors='replace').read()
    return json.loads(_TRAILING.sub(lambda m: m.group(1), text))


def owner_of(rules_path, cache={}):
    """(plugin name, .uplugin path) of the nearest .uplugin above a module's .Build.cs, or (folder, None)."""
    d = os.path.dirname(os.path.abspath(rules_path))
    start = d
    while True:
        if d in cache:
            r = cache[d]
            break
        try:
            up = [f for f in os.listdir(d) if f.lower().endswith('.uplugin')]
        except OSError:
            up = []
        if up:
            r = (up[0][:-len('.uplugin')], os.path.join(d, up[0]))
            break
        if os.path.exists(os.path.join(d, 'Source')) and any(f.lower().endswith('.uproject') for f in os.listdir(d)):
            r = ('(project)', None)
            break
        parent = os.path.dirname(d)
        if os.path.basename(d) == 'Source' and os.path.basename(parent) == 'Engine':
            rel = os.path.relpath(start, d).split(os.sep)
            r = ('Engine/' + rel[0], None)
            break
        if parent == d:
            r = ('?', None)
            break
        d = parent
    cache[start] = r
    return r


def read_lists(values):
    out = set()
    for v in values or []:
        if v.startswith('@'):
            for line in open(v[1:], encoding='utf-8-sig'):
                line = line.split('#')[0].strip()
                if line:
                    out.add(line.lower())
        else:
            out.update(x.strip().lower() for x in v.split(',') if x.strip())
    return out


class Target:
    def __init__(self, a):
        self.export = load_json_lenient(a.export)
        self.platform = self.export.get('Platform', '')
        self.config = self.export.get('Configuration', '')
        self.modules = self.export['Modules']
        self.binary = set()
        for b in self.export.get('Binaries', []):
            self.binary.update(b.get('Modules', []))
        self.owner = {}
        self.uplugin = {}
        for m, info in self.modules.items():
            name, path = owner_of(info['Rules'])
            self.owner[m] = name
            if path:
                self.uplugin[name.lower()] = path
        self.receipt_enabled = None
        self.receipt_note = None
        if a.receipt:
            r = load_json_lenient(a.receipt)
            self.receipt_enabled = {}
            for dep in r.get('RuntimeDependencies', []):
                p = dep.get('Path', '')
                if p.lower().endswith('.uplugin'):
                    n = os.path.basename(p)[:-len('.uplugin')]
                    self.receipt_enabled[n.lower()] = n
            if not self.receipt_enabled:
                # 5.8-era receipts list no plugin descriptors: the enabled set is unknown, not empty
                self.receipt_enabled = None
                self.receipt_note = 'the receipt lists no .uplugin files (enabled set derived from modules and the .uproject)'
        self.disabled = read_lists(a.disabled)
        self.uproject_enabled = set()
        self.uproject_disables_engine = False
        if a.uproject:
            up = load_json_lenient(a.uproject)
            self.uproject_disables_engine = bool(up.get('DisableEnginePluginsByDefault'))
            for p in up.get('Plugins', []) or []:
                if p.get('Enabled', True) is False:
                    self.disabled.add(p['Name'].lower())
                else:
                    self.uproject_enabled.add(p['Name'].lower())
        self.target_type = 'Game'
        for b in self.export.get('Binaries', []):
            f = b.get('File', '').lower()
            if 'editor' in os.path.basename(f):
                self.target_type = 'Editor'
        if a.receipt:
            # the receipt names the target type (Game, Client, Server, Editor, Program)
            self.target_type = load_json_lenient(a.receipt).get('TargetType', self.target_type) or self.target_type

    def edges(self, m):
        info = self.modules.get(m, {})
        out = set()
        for k in ('PublicDependencyModules', 'PrivateDependencyModules', 'DynamicallyLoadedModules'):
            out.update(info.get(k, []) or [])
        return out

    def is_cpp(self, m):
        return self.modules.get(m, {}).get('Type', 'CPlusPlus') == 'CPlusPlus'

    def descriptor(self, plugin):
        p = self.uplugin.get(plugin.lower())
        if not p:
            return None
        try:
            return load_json_lenient(p)
        except (OSError, ValueError):
            return None

    def descriptor_runtime_modules(self, plugin):
        d = self.descriptor(plugin)
        if not d:
            return []
        stp = d.get('SupportedTargetPlatforms')
        if stp and self.platform not in stp:
            return []
        out = []
        for m in d.get('Modules', []) or []:
            if m.get('Type') not in RUNTIME_TYPES:
                continue
            if m.get('PlatformAllowList') and self.platform not in m['PlatformAllowList']:
                continue
            if self.platform in (m.get('PlatformDenyList') or []):
                continue
            if self.target_type in (m.get('TargetDenyList') or []) or (
                    m.get('TargetAllowList') and self.target_type not in m['TargetAllowList']):
                continue
            if self.config in (m.get('TargetConfigurationDenyList') or []) or (
                    m.get('TargetConfigurationAllowList') and self.config not in m['TargetConfigurationAllowList']):
                continue
            if m.get('Type') == 'UncookedOnly':
                continue
            out.append(m['Name'])
        return out

    def enabled_plugins(self):
        if self.receipt_enabled is not None:
            return set(self.receipt_enabled)
        mods = {self.owner[m].lower() for m in self.binary if self.owner.get(m, '').lower() in self.uplugin}
        return (mods | self.uproject_enabled) - self.disabled

    def importers(self, mods):
        """Modules outside `mods` (in the binary) whose Build.cs links one of `mods` -> [(importer, target module)]."""
        out = []
        for m in self.binary:
            if m in mods:
                continue
            for d in self.edges(m):
                if d in mods:
                    out.append((m, d))
        return sorted(out)

    def reachable(self, roots, removed):
        seen = set()
        stack = [r for r in roots if r not in removed and r in self.modules]
        while stack:
            m = stack.pop()
            if m in seen:
                continue
            seen.add(m)
            for d in self.edges(m):
                if d not in removed and d not in seen and d in self.modules:
                    stack.append(d)
        return seen


def check(a):
    t = Target(a)
    enabled = t.enabled_plugins()
    by_plugin = collections.defaultdict(list)
    for m in t.binary:
        if t.owner.get(m, '').lower() in t.uplugin:
            by_plugin[t.owner[m]].append(m)
    linked = []
    for plugin, mods in sorted(by_plugin.items()):
        cpp = [m for m in mods if t.is_cpp(m) and m in t.descriptor_runtime_modules(plugin)]
        if not cpp:
            continue
        key = plugin.lower()
        why = None
        if key in t.disabled:
            why = 'disabled'
        elif t.receipt_enabled is not None and key not in enabled:
            why = 'not enabled in the receipt'
        if why:
            linked.append({'plugin': plugin, 'why': why, 'modules': sorted(cpp),
                           'linked_by': ['%s -> %s' % e for e in t.importers(set(mods))][:20]})
    unbuilt = []
    for key in sorted(enabled):
        name = t.receipt_enabled.get(key, key) if t.receipt_enabled else key
        missing = [m for m in t.descriptor_runtime_modules(name) if m not in t.binary]
        if missing and key in t.uplugin:
            unbuilt.append({'plugin': name, 'missing': missing})
        elif key not in t.uplugin and t.receipt_enabled is not None:
            # a plugin without any module in this target: content- or config-only, or every module excluded
            pass
    rep = common.meta('trim_plugins.py check', export=os.path.abspath(a.export), platform=t.platform, config=t.config,
                      receipt=a.receipt, modules_in_binary=len(t.binary), plugins_enabled=len(enabled),
                      plugins_with_modules_in_binary=len(by_plugin))
    rep['denied_but_linked'] = linked
    rep['enabled_but_unbuilt'] = unbuilt
    L = ['# Plugin consistency: %s %s %s' % (t.export.get('Name'), t.platform, t.config), '',
         '- %d modules in the binary; %d plugins have modules in it; %d plugins enabled (%s).' % (
             len(t.binary), len(by_plugin), len(enabled), 'receipt' if t.receipt_enabled is not None else 'from modules'),
         '- Measured %s on %s from `%s`.%s' % (rep['utc'], rep['machine'], a.export,
                                                (' Note: ' + t.receipt_note + '.') if t.receipt_note else ''), '',
         '## Denied but linked: %d' % len(linked), '']
    for e in linked:
        L.append('- **%s** (%s): %s; linked by %s' % (e['plugin'], e['why'], ', '.join(e['modules']),
                                                     ', '.join(e['linked_by']) or 'no Build.cs edge (UBT added it)'))
    L += ['', '## Enabled but unbuilt: %d' % len(unbuilt), '']
    for e in unbuilt:
        L.append('- **%s**: %s' % (e['plugin'], ', '.join(e['missing'])))
    md = '\n'.join(L) + '\n'
    if a.json:
        common.write_json(a.json, rep)
    if a.md:
        common.write_text(a.md, md)
    print(md)
    return 1 if (linked or unbuilt) else 0


def graph(a):
    t = Target(a)
    code = {}
    if a.code:
        cj = json.load(open(a.code, encoding='utf-8'))
        for m in cj.get('modules', []):
            code[m['module'].lower()] = (m.get('code', 0), m.get('data', 0))
    enabled = t.enabled_plugins()
    groups = collections.defaultdict(set)
    for m in t.binary:
        groups[t.owner.get(m, '?')].add(m)
    project_mods = {m for m in t.binary if t.owner.get(m) == '(project)'}
    plugin_mods = {g: ms for g, ms in groups.items() if g.lower() in t.uplugin}
    roots = {'Launch'} | project_mods
    for g, ms in plugin_mods.items():
        if g.lower() in enabled:
            roots |= ms
    base = t.reachable(roots, set())
    unexplained = sorted(t.binary - base)

    def size(ms):
        c = sum(code.get(m.lower(), (0, 0))[0] for m in ms)
        d = sum(code.get(m.lower(), (0, 0))[1] for m in ms)
        return c, d
    rows = []
    only = {p.lower() for p in (a.plugin or [])}
    for g, ms in groups.items():
        if only and g.lower() not in only:
            continue
        is_plugin = g.lower() in t.uplugin
        row = {'owner': g, 'kind': 'plugin' if is_plugin else ('project' if g == '(project)' else 'engine'),
               'enabled': (g.lower() in enabled) if is_plugin else None, 'modules': sorted(ms)}
        row['code'], row['data'] = size(ms)
        if is_plugin:
            left = t.reachable(roots - ms, ms)
            gone = (base - left) - ms
            imp = t.importers(ms)
            row['linked_by'] = ['%s -> %s' % e for e in imp]
            row['linked_by_owners'] = sorted({t.owner.get(i, '?') for i, _ in imp})
            row['leaves_with_it'] = sorted(gone) if not imp else []
            row['leaves_code'], row['leaves_data'] = size(gone) if not imp else (0, 0)
        rows.append(row)
    rows.sort(key=lambda r: -(r['code'] + r['data'] + r.get('leaves_code', 0) + r.get('leaves_data', 0)))
    rep = common.meta('trim_plugins.py graph', export=os.path.abspath(a.export), platform=t.platform, config=t.config,
                      code=a.code, modules_in_binary=len(t.binary))
    rep['owners'] = rows
    rep['unexplained_modules'] = unexplained
    L = ['# Plugin and module graph: %s %s %s' % (t.export.get('Name'), t.platform, t.config), '',
         '- %d modules in the binary, %d owners; bytes from %s.' % (len(t.binary), len(groups),
                                                                   ('`%s`' % a.code) if a.code else 'no code report'),
         '- "Leaves with it": modules no longer reachable from the roots once the plugin is gone (upper bound); empty '
         'while another module\'s Build.cs links the plugin (the "linked by" edges must be cut first).', '']
    L += common.md_table(['Owner', 'Kind', 'Enabled', 'Modules', 'Code MB', 'Data MB', 'Linked by (owners)',
                          'Leaves with it (modules, MB)'],
                         [(r['owner'], r['kind'], '' if r['enabled'] is None else ('yes' if r['enabled'] else 'NO'),
                           len(r['modules']), common.mb(r['code']), common.mb(r['data']),
                           ', '.join(r.get('linked_by_owners', []))[:120],
                           ('%d, %s' % (len(r['leaves_with_it']), common.mb(r['leaves_code'] + r['leaves_data'])))
                           if r.get('leaves_with_it') else '')
                          for r in rows[:a.top]], 'lllrrrll')
    if unexplained:
        L += ['', 'In the binary but not reachable from the roots (added by UBT or the platform): ' +
              ', '.join(unexplained[:60])]
    md = '\n'.join(L) + '\n'
    if a.json:
        common.write_json(a.json, rep)
    if a.md:
        common.write_text(a.md, md)
    print(md)
    return 0


def diff(a):
    """Modules (and their owners) a target change added or removed: the JsonExport rung of a Target.cs or plugin edit."""
    old, new = load_json_lenient(a.old), load_json_lenient(a.new)

    def mods(e):
        out = set()
        for b in e.get('Binaries', []):
            out.update(b.get('Modules', []))
        return out
    om, nm = mods(old), mods(new)
    code = {}
    if a.code:
        for m in json.load(open(a.code, encoding='utf-8')).get('modules', []):
            code[m['module'].lower()] = m.get('code', 0) + m.get('data', 0)

    def owner(e, m):
        info = e['Modules'].get(m)
        return owner_of(info['Rules'])[0] if info else '?'
    gone = sorted(om - nm)
    added = sorted(nm - om)
    L = ['# Module diff', '', '- old `%s`: %d modules; new `%s`: %d modules; %d removed, %d added.' % (
        a.old, len(om), a.new, len(nm), len(gone), len(added))]
    if code:
        L.append('- Removed modules held %s MB of code and data in `%s` (upper bound until the link).' % (
            common.mb(sum(code.get(m.lower(), 0) for m in gone)), a.code))
    for title, items, e in (('Removed', gone, old), ('Added', added, new)):
        L += ['', '## %s' % title, '']
        L += common.md_table(['Module', 'Owner', 'MB (code report)'],
                             [(m, owner(e, m), common.mb(code[m.lower()]) if m.lower() in code else '') for m in items],
                             'llr')
    md = '\n'.join(L) + '\n'
    if a.md:
        common.write_text(a.md, md)
    print(md)
    return 0


def why(a):
    t = Target(a)
    target = next((m for m in t.modules if m.lower() == a.module.lower()), None)
    if target is None or target not in t.binary:
        print('%s is not in the binary' % a.module)
        return 1
    enabled = t.enabled_plugins()
    roots = ['Launch'] + sorted(m for m in t.binary if t.owner.get(m) == '(project)')
    roots += sorted(m for m in t.binary if t.owner.get(m, '').lower() in enabled)
    prev = {r: None for r in roots if r in t.modules}
    queue = list(prev)
    while queue:
        m = queue.pop(0)
        if m == target:
            break
        for d in sorted(t.edges(m)):
            if d in t.modules and d not in prev:
                prev[d] = m
                queue.append(d)
    if target not in prev:
        print('%s: not reachable from the roots (added by UBT or the platform, not by a Build.cs edge)' % target)
        return 0
    chain = []
    m = target
    while m is not None:
        chain.append('%s [%s]' % (m, t.owner.get(m, '?')))
        m = prev[m]
    print(' <- '.join(chain))
    importers = sorted(i for i in t.binary if target in t.edges(i))
    print('linked by %d modules: %s' % (len(importers), ', '.join(importers[:40])))
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    w = sub.add_parser('why')
    w.add_argument('module')
    w.add_argument('--export', required=True)
    w.add_argument('--receipt')
    w.add_argument('--uproject')
    w.add_argument('--disabled', nargs='*')
    d = sub.add_parser('diff')
    d.add_argument('old')
    d.add_argument('new')
    d.add_argument('--code')
    d.add_argument('--md')
    for name in ('check', 'graph'):
        s = sub.add_parser(name)
        s.add_argument('--export', required=True)
        s.add_argument('--receipt')
        s.add_argument('--uproject')
        s.add_argument('--disabled', nargs='*', help='plugin names, comma lists, or @file (one name per line)')
        s.add_argument('--json')
        s.add_argument('--md')
        if name == 'graph':
            s.add_argument('--code', help="trim_code.py's JSON for bytes per module")
            s.add_argument('--plugin', nargs='*')
            s.add_argument('--top', type=int, default=60)
    a = ap.parse_args()
    return {'check': check, 'graph': graph, 'diff': diff, 'why': why}[a.cmd](a)


if __name__ == '__main__':
    sys.exit(main())

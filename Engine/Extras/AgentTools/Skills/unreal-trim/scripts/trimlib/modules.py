"""Map build products (object files, archives) to modules, and modules to plugins.

UBT writes a module's objects to `.../Intermediate/Build/<Platform>/<Arch?>/<Target>/<Configuration>/<Module or ShortName>/`;
third-party archives live under a `ThirdParty/<Library>/` folder; emscripten's own libraries come from its sysroot cache.
A module belongs to the plugin whose `.uplugin` is the nearest one above its `.Build.cs`; otherwise to the engine (Runtime,
Developer, Editor, Programs, ThirdParty) or the project.
"""
import os
import re

SKIP_DIRS = {'content', 'binaries', 'intermediate', 'saved', 'resources', 'shaders', 'documentation', '.git', 'config',
             'deriveddatacache', 'extras', 'templates'}


class ModuleIndex:
    """Index of `<Module>.Build.cs` files under the given roots: module name (and ShortName) -> (dir, owner)."""

    def __init__(self, roots):
        self.modules = {}  # lower name -> {'name', 'dir', 'owner', 'kind'}
        self.short = {}  # lower short name -> lower name
        for root in roots:
            if root and os.path.isdir(root):
                self._walk(os.path.abspath(root))

    def _walk(self, root):
        for d, dirs, files in os.walk(root):
            dirs[:] = [x for x in dirs if x.lower() not in SKIP_DIRS]
            for f in files:
                fl = f.lower()
                if fl.endswith('.build.cs'):
                    name = f[:-len('.build.cs')]
                    path = os.path.join(d, f)
                    owner, kind = self._owner(d)
                    self.modules[name.lower()] = {'name': name, 'dir': d, 'owner': owner, 'kind': kind}
                    try:
                        text = open(path, encoding='utf-8-sig', errors='replace').read()
                        m = re.search(r'\bShortName\s*=\s*"([^"]+)"', text)
                        if m:
                            self.short[m.group(1).lower()] = name.lower()
                    except OSError:
                        pass

    @staticmethod
    def _owner(d):
        p = d
        while True:
            try:
                for f in os.listdir(p):
                    if f.lower().endswith('.uplugin'):
                        return f[:-len('.uplugin')], 'plugin'
                    if f.lower().endswith('.uproject'):
                        return f[:-len('.uproject')], 'project'
            except OSError:
                pass
            base = os.path.basename(p)
            parent = os.path.dirname(p)
            if base == 'Source' and os.path.basename(os.path.dirname(parent)) == 'Platforms':
                return 'Engine/Platforms/' + os.path.basename(parent), 'engine'
            if base == 'Source' and os.path.basename(parent) == 'Engine':
                sub = os.path.relpath(d, p).split(os.sep)[0]
                return 'Engine/' + sub, 'engine'
            if parent == p:
                return '?', 'unknown'
            p = parent

    def lookup(self, folder_name):
        k = folder_name.lower()
        if k in self.modules:
            return self.modules[k]
        if k in self.short:
            return self.modules[self.short[k]]
        return None


_UBT_OBJ = re.compile(r'[/\\]Intermediate[/\\]Build[/\\][^/\\]+[/\\](?:[^/\\]+[/\\])?[^/\\]+[/\\]'
                      r'(?:Debug|DebugGame|Development|Test|Shipping)[/\\]([^/\\]+)[/\\]', re.I)
_THIRDPARTY = re.compile(r'[/\\]ThirdParty[/\\]([^/\\]+)[/\\]', re.I)


def module_of_input(path):
    """(module or library name, kind) for one link input path (object or archive, archive members stripped)."""
    p = path
    m = re.match(r'^(.*\.a)\((.*)\)$', p)
    member = None
    if m:
        p, member = m.group(1), m.group(2)
    mm = _UBT_OBJ.search(p)
    if mm:
        return mm.group(1), 'ubt'
    tp = _THIRDPARTY.search(p)
    if tp:
        return 'ThirdParty/' + tp.group(1), 'thirdparty'
    low = p.replace('\\', '/').lower()
    if '/cache/sysroot/' in low or '/emscripten/' in low or low.startswith('lib') or '/system/lib' in low:
        return 'emscripten/' + os.path.basename(p), 'toolchain'
    if p in ('<internal>', 'linker synthesized', '') or p.startswith('<'):
        return '(linker)', 'linker'
    return os.path.basename(p), 'other'

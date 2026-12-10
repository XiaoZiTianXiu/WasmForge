"""Static check of a Markdown skill tree (the unreal-trim skill by default), as the engine's skill loader reads it.

  trim_skillcheck.py [<skill dir>] [--deny <regex> ...]

Checks: every SKILL.md has frontmatter with `name` and a one-line `description` (the Toolset Registry's Markdown skills
read both, line by line); every relative Markdown link resolves to a file or folder (anchors ignored); every script the
text names under scripts/ exists and answers --help; no file of the tree matches a deny pattern (internal project
names; default: none). Exit 1 on any failure.
"""
import argparse
import os
import re
import subprocess
import sys

LINK = re.compile(r'\]\(([^)\s]+)\)')
SCRIPT = re.compile(r'`(?:scripts/)?((?:[a-z]+/)?trim_[a-z_]+\.py)|`scripts/([a-z_/]+\.py)')


def frontmatter(text):
    lines = text.splitlines()
    if not lines or lines[0].strip() != '---':
        return None
    out = {}
    for line in lines[1:]:
        if line.strip() == '---':
            return out
        k, sep, v = line.partition(':')
        if sep:
            out[k.strip()] = v.strip()
    return None


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('skill', nargs='?', default=os.path.dirname(here))
    ap.add_argument('--deny', nargs='*', default=[])
    a = ap.parse_args()
    root = os.path.abspath(a.skill)
    deny = [re.compile(d) for d in a.deny]  # case-sensitive: project names are proper nouns
    errors, skills, links, scripts = [], 0, 0, set()
    for d, dirs, files in os.walk(root):
        dirs[:] = [x for x in dirs if x != '__pycache__']
        for f in files:
            p = os.path.join(d, f)
            rel = os.path.relpath(p, root)
            if f.endswith(('.md', '.py', '.txt', '.json')):
                text = open(p, encoding='utf-8', errors='replace').read()
                for rx in deny:
                    m = rx.search(text)
                    if m:
                        errors.append('%s: denied text %r' % (rel, m.group(0)))
            if not f.endswith('.md'):
                continue
            text = open(p, encoding='utf-8').read()
            if f == 'SKILL.md':
                skills += 1
                fm = frontmatter(text)
                if fm is None:
                    errors.append(rel + ': no frontmatter')
                elif not fm.get('name') or not fm.get('description'):
                    errors.append(rel + ': frontmatter lacks name or description')
            for target in LINK.findall(text):
                if '://' in target or target.startswith(('#', 'mailto:')):
                    continue
                path = target.split('#')[0]
                if not path:
                    continue
                links += 1
                if not os.path.exists(os.path.normpath(os.path.join(d, path))):
                    if 'evidence-internal' in path:
                        continue  # internal-only file, absent from the engine copy by design
                    errors.append('%s: broken link %s' % (rel, target))
            scripts.update(x or y for x, y in SCRIPT.findall(text))
    for s in sorted(scripts):
        p = os.path.join(root, 'scripts', s)
        if not os.path.exists(p):
            errors.append('named script missing: scripts/' + s)
            continue
        r = subprocess.run([sys.executable, p, '--help'], capture_output=True, text=True, timeout=60)
        if r.returncode != 0:
            errors.append('scripts/%s --help failed: %s' % (s, (r.stderr or r.stdout).strip()[-200:]))
    print('%s: %d SKILL.md, %d relative links, %d scripts named; %d problems' % (root, skills, links, len(scripts),
                                                                                len(errors)))
    for e in errors:
        print('  ' + e)
    return 1 if errors else 0


if __name__ == '__main__':
    sys.exit(main())

# Copyright Epic Games, Inc. All Rights Reserved.
# Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"""Tests for check_stage.py's page-tag rules on a small synthetic stage:
  python check_stage_test.py
A tier's late .ucas ("tier" with "late") below Content/TierPaks or in Content/Paks passes; a "tier" outside forward, deferred and
desktop fails; "tier" without "late" on a Content/Paks file fails; a Content/TierPaks file tagged with another tier fails; a late file split into "parts" fails."""
import hashlib
import json
import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import check_stage  # noqa: E402

FAILED = []


def write(stage, rel, data=b'x' * 64):
    path = os.path.join(stage, *rel.split('/'))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data)
    return {'path': '/' + rel, 'url': rel, 'size': len(data), 'sha1': hashlib.sha1(data).hexdigest()}


def make_stage(stage, extra):
    write(stage, 'index.html', b'<html><head><meta name="ue-project" content="Game"></head></html>')
    entries = [write(stage, 'Game/Content/Paks/pakchunk0-Wasm.ucas'), write(stage, 'Game/Content/Paks/pakchunk1-Wasm.ucas')]
    entries[1]['late'] = True
    write(stage, 'Game/Binaries/Wasm/Game.js')
    write(stage, 'Game/Binaries/Wasm/Game.wasm')
    for rel, tags in extra:
        e = write(stage, rel)
        e.update(tags)
        entries.append(e)
    for name in ('wasm-manifest.json', 'wasm-cache.json'):
        listed = [dict(e, br=0) if name == 'wasm-cache.json' else e for e in entries]
        with open(os.path.join(stage, name), 'w', encoding='utf-8') as f:
            json.dump(listed, f)


def tag_checks(extra):
    with tempfile.TemporaryDirectory() as stage:
        make_stage(stage, extra)
        r = check_stage.check(stage)
    return [c for c in r['checks'] if '"late"' in c['check'] or '"tier"' in c['check'] or '"cold"' in c['check']]


def expect(name, extra, want):
    checks = tag_checks(extra)
    ok = all(c['pass'] for c in checks) == want and checks
    print(('pass ' if ok else 'FAIL ') + name + ('' if ok else ': ' + '; '.join(c['check'] for c in checks if not c['pass'])))
    if not ok:
        FAILED.append(name)


expect('a tier container and a tier-tagged late .ucas below Content/TierPaks pass',
       [('Game/Content/TierPaks/forward/Paks/pakchunk98-Wasm.ucas', {'tier': 'forward'}),
        ('Game/Content/TierPaks/forward/Paks/pakchunk5-Wasm.ucas', {'tier': 'forward', 'late': True})], True)
expect('a "tier" outside forward, deferred and desktop fails',
       [('Game/Binaries/Wasm/Game.wasm.extra', {'tier': 'SM5'})], False)
expect('a tier-tagged late .ucas in Content/Paks passes (the page loads it after ready for that tier only)',
       [('Game/Content/Paks/pakchunk5-Wasm.ucas', {'tier': 'forward', 'late': True})], True)
expect('a desktop-tagged late .ucas of a suffixed chunk (pakchunk1sm5) in Content/Paks passes',
       [('Game/Content/Paks/pakchunk1sm5-Wasm.ucas', {'tier': 'desktop', 'late': True})], True)
expect('"tier" without "late" on a Content/Paks file fails',
       [('Game/Content/Paks/pakchunk2-Wasm.ucas', {'tier': 'forward'})], False)
expect('a Content/TierPaks file without its tier fails',
       [('Game/Content/TierPaks/deferred/Paks/pakchunk97-Wasm.ucas', {'tier': 'forward'})], False)
expect('a tier cold container: cold on all its files, late on its .ucas',
       [('Game/Content/TierPaks/forward/Cold/Paks/pakchunk96-Wasm.ucas', {'tier': 'forward', 'cold': True, 'late': True}),
        ('Game/Content/TierPaks/forward/Cold/Paks/pakchunk96-Wasm.utoc', {'tier': 'forward', 'cold': True})], True)
expect('"cold" outside a tier cold container fails',
       [('Game/Content/TierPaks/forward/Paks/pakchunk98-Wasm.ucas', {'tier': 'forward', 'cold': True})], False)
expect('a cold container file without "cold" fails',
       [('Game/Content/TierPaks/deferred/Cold/Paks/pakchunk95-Wasm.utoc', {'tier': 'deferred'})], False)
expect('a late file split into "parts" fails (the page reads a late file before its release as ranges of its own url)',
       [('Game/Content/Paks/pakchunk3-Wasm.ucas', {'late': True, 'parts': [{'url': 'Game/Content/Paks/pakchunk3-Wasm.ucas.0', 'sha1': '0'}]})], False)
expect('a start-up file split into "parts" passes',
       [('Game/Content/Paks/pakchunk0-Wasm.utoc', {'parts': [{'url': 'Game/Content/Paks/pakchunk0-Wasm.utoc.0', 'sha1': '0'}]})], True)


def unlisted_check(extra_files, listed_extra=()):
    """the unlisted-files check of a stage with extra files on disk (and extra entries in both lists)"""
    with tempfile.TemporaryDirectory() as stage:
        make_stage(stage, list(listed_extra))
        for rel in ('Game/Binaries/Wasm/Game.js', 'Game/Binaries/Wasm/Game.wasm'):   # make_stage leaves them out of the lists
            os.remove(os.path.join(stage, *rel.split('/')))
        for rel in extra_files:
            write(stage, rel, b'{}' if rel.endswith('.json') else b'x' * 64)
        r = check_stage.check(stage)
    return next(c for c in r['checks'] if 'named by the lists' in c['check'])


def expect_unlisted(name, extra_files, want, listed_extra=()):
    c = unlisted_check(extra_files, listed_extra)
    ok = c['pass'] == want
    print(('pass ' if ok else 'FAIL ') + name + ('' if ok else ': ' + c['check']))
    if not ok:
        FAILED.append(name)


expect_unlisted('a stage whose files below the root are all listed passes (the .br of a listed file and the layout record too)',
                ['Game/Content/Paks/pakchunk0-Wasm.ucas.br', 'Game/Content/Paks/WasmPakLayout.json', 'NOTICES.txt'], True)
expect_unlisted("an earlier build's Development Game.js/.wasm beside the lists' Shipping build fails",
                ['Game/Binaries/Wasm/Game.js', 'Game/Binaries/Wasm/Game.wasm'], False)
expect_unlisted("a removed chunk's pak left in Content/Paks fails", ['Game/Content/Paks/pakchunk7-Wasm.pak'], False)
expect_unlisted("an unlisted file's .br fails", ['Game/Content/Paks/pakchunk7-Wasm.pak.br'], False)
expect_unlisted("a listed container's pieces pass",
                ['Game/Content/Paks/pakchunk0-Wasm.utoc.0'], True,
                [('Game/Content/Paks/pakchunk0-Wasm.utoc', {'parts': [{'url': 'Game/Content/Paks/pakchunk0-Wasm.utoc.0', 'sha1': '0'}]})])
expect_unlisted("the page's fixed root files pass (the worker, the install manifest, the command line, their .br)",
                ['sw.js', 'sw.js.br', 'manifest.webmanifest', 'UECommandLine.txt', '_headers'], True)
# UE-417050: every UAT stage has these two
expect_unlisted("the stage's renderer tiers (wasm-tiers.json, which UAT writes and the page fetches) pass", ['wasm-tiers.json'], True)
expect_unlisted("the pak layout record's .br passes", ['Game/Content/Paks/WasmPakLayout.json.br'], True)
expect_unlisted("a layout record .br outside Content/Paks fails", ['Game/Config/WasmPakLayout.json.br'], False)
expect_unlisted("a page script the page does not load fails (an earlier template's wasm-old.js)", ['wasm-old.js'], False)
expect_unlisted("a root file the page does not name fails (an earlier template's script)", ['old-loader.js'], False)
expect_unlisted('a layout record outside Content/Paks fails', ['Game/Config/WasmPakLayout.json'], False)
expect_unlisted('a .tmp (a write that never finished) fails, at the root and below it', ['Game/Content/partial.tmp'], False)
expect_unlisted('a .tmp at the root fails', ['index.html.tmp'], False)


def expect_named_icon():
    with tempfile.TemporaryDirectory() as stage:
        make_stage(stage, [])
        for rel in ('Game/Binaries/Wasm/Game.js', 'Game/Binaries/Wasm/Game.wasm'):
            os.remove(os.path.join(stage, *rel.split('/')))
        write(stage, 'index.html', b'<html><head><meta name="ue-project" content="Game"><link rel="apple-touch-icon" href="my-icon.png">'
              b'<script src="wasm-play.js"></script><script>load(\'wasm-debug.js\')</script></head></html>')
        for rel in ('wasm-play.js', 'wasm-play.js.br', 'wasm-debug.js'):
            write(stage, rel)
        write(stage, 'manifest.webmanifest', b'{"icons": [{"src": "./big-icon.png"}]}')
        write(stage, 'my-icon.png')
        write(stage, 'big-icon.png')
        unlisted, problems = check_stage.unlisted_files(stage)
    ok = unlisted == [] and not problems
    print(('pass ' if ok else 'FAIL ') + "the scripts the page loads, and the icons it and its install manifest name, pass at the root" + ('' if ok else f': {unlisted} {problems}'))
    if not ok:
        FAILED.append('named icon')
    # a stale script the page names only in a comment or a string is not loaded: it still blocks
    with tempfile.TemporaryDirectory() as stage:
        make_stage(stage, [])
        for rel in ('Game/Binaries/Wasm/Game.js', 'Game/Binaries/Wasm/Game.wasm'):
            os.remove(os.path.join(stage, *rel.split('/')))
        write(stage, 'index.html', b'<html><head><!-- <script src="old-loader.js"></script> --><script>var was = "old-shell.js";'
              b' var tag = \'<img src="old-img.js">\';</script><style>/* <img src="old-style.js"> */</style>'
              b'<title><script src="old-title.js"></script></title></head><body><textarea><img src="old-text.js"></textarea>'
              b'<template><img src="old-tmpl.js"></template><noscript><img src="old-nos.js"></noscript>'
              b'<template><template></template><img src="old-nest.js"></template><img src="kept.png">'
              b'<textarea/><img src="old-slash.js"></textarea><link rel="icon" href="kept2.png"/></body></html>')
        stale = ['old-img.js', 'old-loader.js', 'old-nest.js', 'old-nos.js', 'old-shell.js', 'old-slash.js', 'old-style.js', 'old-text.js',
                 'old-title.js', 'old-tmpl.js']
        write(stage, 'kept2.png')
        for rel in stale + ['kept.png']:
            write(stage, rel)
        unlisted, problems = check_stage.unlisted_files(stage)
    ok = sorted(unlisted) == stale
    print(('pass ' if ok else 'FAIL ') + "a root script the page names only in a comment, a script or a style block fails" + ('' if ok else f': {unlisted} {problems}'))
    if not ok:
        FAILED.append('named in a comment')


def expect_bad_parts():
    with tempfile.TemporaryDirectory() as stage:
        make_stage(stage, [('Game/Content/Paks/pakchunk0-Wasm.utoc', {'parts': 1})])
        unlisted, problems = check_stage.unlisted_files(stage)
    ok = unlisted is None and any('"parts" is not a list' in p for p in problems)
    print(('pass ' if ok else 'FAIL ') + 'an entry whose "parts" is not a list is a list problem, not an exception' + ('' if ok else f': {problems}'))
    if not ok:
        FAILED.append('bad parts')


expect_named_icon()
expect_bad_parts()
print('all passed' if not FAILED else f'{len(FAILED)} FAILED')
sys.exit(1 if FAILED else 0)

#!/usr/bin/env python3
"""Achievement lists for the app's list updater (source/lists.cpp), published on the "builds" branch by CI.

    make_lists.py <romfs/games> <rev> <commit> <out dir>

writes <out>/lists.json      {"rev", "commit", "files": {"<TID>.json": {"sha256", "min_app"}}}
       <out>/lists_bundle.json {"rev", "files": {"<TID>.json": "<file text>"}}
<rev> is the commit time (the same number CI writes to romfs/lists_rev.txt for the app it builds): the app uses
downloaded lists only while they are newer than its own. A list that needs a newer app than the released one
(a new reader or rule option) says so with "min_app": "X.Y.Z" in its JSON. Features this script can see are checked:
a list using them without a high enough "min_app" fails the build (REQUIRES below).
"""
import glob, hashlib, json, os, re, sys

# rule types -> first app version that reads them; older apps drop those achievements
REQUIRES = {'any': '0.40.0', 'all': '0.40.0'}
# rule options -> first app version that reads them (alone or inside "any" / "all")
OPTIONS = {'ranges': '0.50.0', 'find': '0.53.0'}
# "unwrap" steps (text before the ':') -> first app version that knows them
UNWRAPS = {'nrbf_with': '0.53.0'}
# readers -> first app version that has them
READERS = {'fez': '0.47.0', 'mhrise': '0.51.0'}

def version(v):
    return tuple(int(x) if x.isdigit() else 0 for x in (str(v).split('.') + ['0', '0', '0'])[:3])

def needed_min_app(d):
    """The highest version required by the rules of list d ('' when none)."""
    need = READERS.get(d.get('reader'), '')
    steps = d.get('unwrap') or []
    for s in [steps] if isinstance(steps, str) else steps:
        v = UNWRAPS.get(str(s).split(':')[0])
        if v and version(v) > version(need):
            need = v
    for a in d.get('achievements', []) or []:
        rule = (a.get('rule') or {}) if isinstance(a, dict) else {}
        uses = [REQUIRES.get(rule.get('type'))]
        uses += [v for k, v in OPTIONS.items() for r in [rule] + (rule.get('rules') or []) if k in r]
        for v in uses:
            if v and (not need or version(v) > version(need)):
                need = v
    return need

def main():
    games, rev, commit, out = sys.argv[1], int(sys.argv[2]), sys.argv[3], sys.argv[4]
    index, bundle = {}, {}
    for path in sorted(glob.glob(os.path.join(games, '*.json'))):
        name = os.path.basename(path)
        if not re.fullmatch(r'[0-9A-Fa-f]{16}\.json', name):
            continue
        raw = open(path, 'rb').read()
        text = raw.decode('utf-8')
        d = json.loads(text)   # must be valid JSON
        need = needed_min_app(d)
        if need and version(d.get('min_app', '')) < version(need):
            sys.exit(f'{name}: uses rules that need "min_app": "{need}" (has "{d.get("min_app", "")}")')
        index[name] = {'sha256': hashlib.sha256(raw).hexdigest(), 'min_app': str(d.get('min_app', ''))}
        bundle[name] = text
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, 'lists.json'), 'w', encoding='utf-8') as f:
        json.dump({'rev': rev, 'commit': commit, 'files': index}, f, ensure_ascii=False, separators=(',', ':'))
    with open(os.path.join(out, 'lists_bundle.json'), 'w', encoding='utf-8') as f:
        json.dump({'rev': rev, 'files': bundle}, f, ensure_ascii=False, separators=(',', ':'))
    print('lists:', len(index), 'files, rev', rev)

if __name__ == '__main__':
    main()

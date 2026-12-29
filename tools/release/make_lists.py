#!/usr/bin/env python3
"""Achievement lists for the app's list updater (source/lists.cpp), published on the "builds" branch by CI.

    make_lists.py <romfs/games> <rev> <commit> <out dir>

writes <out>/lists.json      {"rev", "commit", "files": {"<TID>.json": {"sha256", "min_app"}}, "scout_names"}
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
OPTIONS = {'ranges': '0.50.0', 'find': '0.53.0', 'utf16': '0.59.0', 'item': '0.59.0', 'json_path': '0.59.0'}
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

# data/scout_names/<TID>.json (names players gave to Scout's numbered achievements, tools/pc2switch/names.js) goes in the index
# itself: the app keeps it as lists_index.json, where the app and the live module read it (sharedNames in prefs.cpp).
def scout_names(folder):
    out = {}
    for path in sorted(glob.glob(os.path.join(folder, '*.json'))):
        tid = os.path.basename(path)[:-5]
        names = json.load(open(path, encoding='utf-8')).get('names')
        if not re.fullmatch(r'01[0-9A-F]{14}', tid) or not isinstance(names, dict) or not names:
            sys.exit(f'{path}: not a list of names')
        for k, v in names.items():
            if not isinstance(v, dict) or not isinstance(v.get('name'), str) or not v['name'] or not isinstance(v.get('desc', ''), str):
                sys.exit(f'{path}: "{k}" has no name')
        out[tid] = {k: {'name': v['name'], 'desc': v.get('desc', '')} for k, v in names.items()}
    return out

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
    names = scout_names(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'data', 'scout_names'))
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, 'lists.json'), 'w', encoding='utf-8') as f:
        json.dump({'rev': rev, 'commit': commit, 'files': index, 'scout_names': names}, f, ensure_ascii=False, separators=(',', ':'))
    with open(os.path.join(out, 'lists_bundle.json'), 'w', encoding='utf-8') as f:
        json.dump({'rev': rev, 'files': bundle}, f, ensure_ascii=False, separators=(',', ':'))
    print('lists:', len(index), 'files, rev', rev)

if __name__ == '__main__':
    main()

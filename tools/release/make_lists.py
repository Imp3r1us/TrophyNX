#!/usr/bin/env python3
"""Achievement lists for the app's list updater (source/lists.cpp), published on the "builds" branch by CI.

    make_lists.py <romfs/games> <rev> <commit> <out dir>

writes <out>/lists.json      {"rev", "commit", "files": {"<TID>.json": {"sha256", "min_app"}}}
       <out>/lists_bundle.json {"rev", "files": {"<TID>.json": "<file text>"}}
<rev> is the commit time (the same number CI writes to romfs/lists_rev.txt for the app it builds): the app uses
downloaded lists only while they are newer than its own. A list that needs a newer app than the released one
(a new reader or rule option) says so with "min_app": "X.Y.Z" in its JSON.
"""
import glob, hashlib, json, os, re, sys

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

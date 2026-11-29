#!/usr/bin/env python3
"""Download a save archive (a markdown index of "[Game [TITLEID]](zip url)" lines, such as Viren070/NX_Saves) into a cache folder,
one folder per Switch title id: <cache>/<TITLEID>/x<n>/... (zips are unpacked safely, then deleted). Titles that already have a
built-in list (romfs/games) are skipped unless --all. Files bigger than --cap MB are skipped. The saves are other people's:
keep the cache out of the repository.
usage: fetch_archive.py <index.md | url> <cache dir> [--cap 25] [--per-title 3] [--all] [--threads 8]"""
import argparse, concurrent.futures as cf, json, os, re, urllib.request, zipfile


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('index')
    ap.add_argument('cache')
    ap.add_argument('--cap', type=int, default=25)
    ap.add_argument('--per-title', type=int, default=3)
    ap.add_argument('--all', action='store_true')
    ap.add_argument('--threads', type=int, default=8)
    a = ap.parse_args()
    here = os.path.dirname(os.path.abspath(__file__))
    games = os.path.join(here, '..', '..', 'romfs', 'games')
    have = set() if a.all else {f[:16].upper() for f in os.listdir(games) if f.endswith('.json')}
    if a.index.startswith('http'):
        text = urllib.request.urlopen(a.index).read().decode('utf8')
    else:
        text = open(a.index, encoding='utf8').read()
    by = {}
    for name, url in re.findall(r'\[(.+?)\]\((https?://[^)]+)\)', text):
        m = re.findall(r'0[01][0-9A-Fa-f]{14}', name)
        if m and m[-1].upper() not in have:
            by.setdefault(m[-1].upper(), []).append((name, url))
    jobs = [(t, i, n, u) for t, lst in by.items() for i, (n, u) in enumerate(lst[:a.per_title])]
    cap = a.cap * 1024 * 1024

    def go(j):
        t, i, n, u = j
        ex = os.path.join(a.cache, t, 'x%d' % i)
        if os.path.isdir(ex):
            return 'cached'
        try:
            req = urllib.request.Request(u, headers={'User-Agent': 'trophynx-triage'})
            with urllib.request.urlopen(req, timeout=60) as r:
                if int(r.headers.get('Content-Length') or 0) > cap:
                    return 'big'
                data = r.read(cap + 1)
            if len(data) > cap:
                return 'big'
            os.makedirs(os.path.join(a.cache, t), exist_ok=True)
            zp = os.path.join(a.cache, t, '%d.zip' % i)
            open(zp, 'wb').write(data)
            with zipfile.ZipFile(zp) as z:
                if sum(x.file_size for x in z.infolist()) > 200 * 1024 * 1024:
                    return 'unzipped-big'
                root = os.path.normpath(ex) + os.sep
                for x in z.infolist():   # no path may leave the folder
                    p = os.path.normpath(os.path.join(ex, x.filename))
                    if not (p + os.sep).startswith(root):
                        continue
                    if x.is_dir():
                        os.makedirs(p, exist_ok=True)
                        continue
                    os.makedirs(os.path.dirname(p), exist_ok=True)
                    open(p, 'wb').write(z.read(x))
            os.remove(zp)
            return 'ok'
        except Exception as e:
            return 'error: ' + type(e).__name__ + ' ' + str(e)[:50]

    res = {}
    with cf.ThreadPoolExecutor(a.threads) as pool:
        for r in pool.map(go, jobs):
            res[r] = res.get(r, 0) + 1
    os.makedirs(a.cache, exist_ok=True)
    json.dump({t: [n for n, _ in lst[:a.per_title]] for t, lst in by.items()}, open(os.path.join(a.cache, 'titles.json'), 'w'))
    print(len(by), 'titles,', len(jobs), 'archives:', res)


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Download save .zip files from the Apollo Save Tool's public online database (bucanero/apollo-saves on GitHub: PS1,
PS2, PS3, PS4, PSP, PSV, DC), one folder per console title id, laid out the same way fetch_archive.py's cache is:
<cache>/<TITLEID>/x<n>/...  Each title folder in that repo also has a saves.txt describing each save (kept as notes.json
next to the extracted saves). One GitHub API call lists the whole repo tree; the zips themselves come from raw.githack /
githubusercontent, no token needed for the repo's public size. The saves are other people's: keep the cache out of git.

usage: fetch_apollo.py <cache dir> [--platform PS4] [--per-title 2] [--cap 25] [--threads 8]
"""
import argparse, concurrent.futures as cf, json, os, urllib.request, zipfile

REPO = 'bucanero/apollo-saves'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('cache')
    ap.add_argument('--platform', default='PS4')
    ap.add_argument('--per-title', type=int, default=2)
    ap.add_argument('--cap', type=int, default=25)
    ap.add_argument('--threads', type=int, default=8)
    a = ap.parse_args()
    req = urllib.request.Request('https://api.github.com/repos/%s/git/trees/master?recursive=1' % REPO, headers={'User-Agent': 'trophynx-triage'})
    tree = json.load(urllib.request.urlopen(req, timeout=60))['tree']
    by_title = {}
    for e in tree:
        parts = e['path'].split('/')
        if len(parts) != 3 or parts[0] != a.platform:
            continue
        tid, fname = parts[1], parts[2]
        by_title.setdefault(tid, {})[fname] = e
    print(len(by_title), '%s titles in the online save database' % a.platform)
    cap = a.cap * 1024 * 1024

    def go(item):
        tid, files = item
        notes = {}
        req_t = urllib.request.Request('https://raw.githubusercontent.com/%s/master/%s/%s/saves.txt' % (REPO, a.platform, tid), headers={'User-Agent': 'trophynx-triage'})
        try:
            for l in urllib.request.urlopen(req_t, timeout=30).read().decode('utf8', 'replace').splitlines():
                if '=' in l:
                    k, v = l.split('=', 1)
                    notes[k.strip()] = v.strip()
        except Exception:
            pass
        zips = sorted(n for n in files if n.lower().endswith('.zip'))[:a.per_title]
        results = []
        for i, name in enumerate(zips):
            ex = os.path.join(a.cache, tid, 'x%d' % i)
            if os.path.isdir(ex):
                results.append('cached'); continue
            try:
                if files[name].get('size', 0) and files[name]['size'] > cap:
                    results.append('big'); continue
                url = 'https://raw.githubusercontent.com/%s/master/%s/%s/%s' % (REPO, a.platform, tid, name)
                rq = urllib.request.Request(url, headers={'User-Agent': 'trophynx-triage'})
                with urllib.request.urlopen(rq, timeout=60) as r:
                    data = r.read(cap + 1)
                if len(data) > cap:
                    results.append('big'); continue
                os.makedirs(ex, exist_ok=True)
                zp = os.path.join(ex, '_.zip')
                open(zp, 'wb').write(data)
                root = os.path.normpath(ex) + os.sep
                with zipfile.ZipFile(zp) as z:
                    for x in z.infolist():
                        p = os.path.normpath(os.path.join(ex, x.filename))
                        if not (p + os.sep).startswith(root):
                            continue
                        if x.is_dir():
                            os.makedirs(p, exist_ok=True); continue
                        os.makedirs(os.path.dirname(p), exist_ok=True)
                        open(p, 'wb').write(z.read(x))
                os.remove(zp)
                results.append('ok')
            except Exception:
                results.append('error')
        if notes:
            open(os.path.join(a.cache, tid, 'notes.json'), 'w', encoding='utf8').write(json.dumps(notes))
        return tid, results

    res = {}
    with cf.ThreadPoolExecutor(a.threads) as pool:
        for tid, results in pool.map(go, by_title.items()):
            for r in results:
                res[r] = res.get(r, 0) + 1
    print('download results:', res)


if __name__ == '__main__':
    main()

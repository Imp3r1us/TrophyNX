#!/usr/bin/env python3
"""Writes synthetic LOVE / Balatro saves (same layout as the game's .jkr files, no real player data):
   a Lua table "return {...}" compressed with raw DEFLATE, in <out>/.lovegame/<slot>/profile.jkr and meta.jkr,
   plus the same table gzip- and zlib-wrapped (generic "unwrap" tests) and one plain-text copy.
usage: make_fixture.py <out dir>"""
import gzip, os, sys, zlib

def raw_deflate(b):
    c = zlib.compressobj(9, zlib.DEFLATED, -15)
    return c.compress(b) + c.flush()

PROFILE1 = ('return {["stake"]=1,["name"]="P1",["career_stats"]={["c_wins"]=3,["c_cards_played"]=2600,["c_cards_discarded"]=900,["c_rounds"]=40,},'
            '["high_scores"]={["furthest_ante"]={["amt"]=8,["label"]="Highest Ante",},["hand"]={["amt"]=1500000,["label"]="Best Hand",},'
            '["most_money"]={["amt"]=450,["label"]="Most Money",},["win_streak"]={["amt"]=inf,["label"]="x",},},'
            '["challenge_progress"]={["unlocked"]={},["completed"]={["c_omelette_1"]=true,},},["note"]="a\\"b\\\\c\\n",["list"]={[1]=10,[2]=20,[3]=30,},'
            '["gap"]={[1]=1,[3]=3,},}')
PROFILE2 = ('return {["career_stats"]={["c_wins"]=0,["c_cards_played"]=24,["c_cards_discarded"]=1,},'
            '["high_scores"]={["furthest_ante"]={["amt"]=2,},["hand"]={["amt"]=60,},["most_money"]={["amt"]=4,},},'
            '["challenge_progress"]={["unlocked"]={},["completed"]={},},}')
META = ('return {["alerted"]={["j_joker"]=true,},["unlocked"]={["j_joker"]=true,},'
        '["discovered"]={["j_joker"]=true,["j_caino"]=true,["b_red"]=true,},}')

if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else '.'
    for slot, prof in (('1', PROFILE1), ('2', PROFILE2)):
        d = os.path.join(out, '.lovegame', slot)
        os.makedirs(d, exist_ok=True)
        open(os.path.join(d, 'profile.jkr'), 'wb').write(raw_deflate(prof.encode()))
        open(os.path.join(d, 'meta.jkr'), 'wb').write(raw_deflate(META.encode()))
    open(os.path.join(out, 'plain.lua'), 'wb').write(PROFILE1.encode())
    open(os.path.join(out, 'profile.gz'), 'wb').write(gzip.compress(PROFILE1.encode(), mtime=0))
    open(os.path.join(out, 'profile.zlib'), 'wb').write(zlib.compress(PROFILE1.encode(), 9))
    open(os.path.join(out, 'profile.gz.gz'), 'wb').write(gzip.compress(gzip.compress(PROFILE1.encode(), mtime=0), mtime=0))
    print('wrote the Balatro-like fixtures to', out)

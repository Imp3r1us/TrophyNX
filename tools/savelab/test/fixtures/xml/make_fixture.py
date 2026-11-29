#!/usr/bin/env python3
"""Writes synthetic XML saves in the shape of Ittle Dew's (no real player data): global.ittlesave, save1.ittlesave (a run in progress),
save2.ittlesave (a finished one), and edge.xml (entities, CDATA, comments, namespaces-like names, single quotes, nested repeats).
usage: make_fixture.py <out dir>"""
import os, sys

GLOBAL = ('<?xml version="1.0"?><IttleSave version="2"><Meta><s k="Version" v="Current" /><s k="Lang" v="en-US" /></Meta>'
          '<Data><b k="DisplayTime" v="0" /><i k="NumCompletions" v="1" /><f k="FastestAllItems" v="0" /><f k="FastestFireIce" v="2701.5" />'
          '<f k="FastestPortalIce" v="0" /><f k="FastestFirePortal" v="3300" /></Data><Cards><i v="14" /><i v="19" /></Cards><Acmnts /></IttleSave>')
SAVE1 = ('<?xml version="1.0"?><IttleSave version="2"><Profile><i k="Number" v="1" /><f k="SecondsPlayed" v="3202.952" /></Profile>'
         '<Progress><p k="EnteredTutorial" t="18.2" v="1" /><p k="CompletedMaster" t="0" v="0" /><p k="ClearedFireTemple" t="1149.3" v="1" /></Progress>'
         '<Rooms><rz z="CASTLE"><r f="0" x="3" y="5" v="1" /><r f="1" x="6" y="5" v="1" /></rz><rz z="FIRE"><r f="1" x="3" y="2" v="1" /></rz></Rooms></IttleSave>')
SAVE2 = SAVE1.replace('<p k="CompletedMaster" t="0" v="0" />', '<p k="CompletedMaster" t="3900.5" v="1" />').replace('<i k="Number" v="1" />', '<i k="Number" v="2" />')
EDGE = ("﻿<?xml version='1.0' encoding='utf-8'?>\n<!-- a comment <with> markup -->\n<!DOCTYPE root>\n"
        "<root xmlns:x=\"urn:x\" id='7' big=\"123456789012345678901234567890\" neg=\"-3.5\" lead=\"007\" flag=\"True\">\n"
        "  <x:item name=\"a &amp; b &lt;c&gt; &#65;&#x42;\" n=\"1e3\">text &quot;one&quot;<![CDATA[ <raw> & ]]></x:item>\n"
        "  <item name=\"second\"/><item name=\"third\"></item>\n  <empty/>\n  <?pi ignored?>\n"
        "  <Completed>true</Completed><Done>false</Done><Count>200</Count><Word>True</Word>\n</root>\n")
if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else '.'
    os.makedirs(out, exist_ok=True)
    for n, t in (('global.ittlesave', GLOBAL), ('save1.ittlesave', SAVE1), ('save2.ittlesave', SAVE2), ('edge.xml', EDGE)):
        open(os.path.join(out, n), 'wb').write(t.encode('utf-8'))
    open(os.path.join(out, 'broken.xml'), 'wb').write(b'<a><b></a>')
    print('wrote the XML fixtures to', out)

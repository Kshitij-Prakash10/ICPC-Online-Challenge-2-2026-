#!/usr/bin/env python3
"""Whitespace variants of an instance.  usage: gen_ws.py SRC OUTPREFIX
Writes OUTPREFIX.{tabs,multispace,crlf,oneline,trailing_nofinalnl,leading_blanklines,mixed}.in"""
import random, sys
src, pre = sys.argv[1], sys.argv[2]
toks = open(src).read().split()
lines = open(src).read().split('\n')
rnd = random.Random(1)
V = {
  'tabs': '\n'.join('\t'.join(l.split()) for l in lines),
  'multispace': '\n'.join('   '.join(l.split()) for l in lines),
  'crlf': '\r\n'.join(lines),
  'oneline': ' '.join(toks),
  'trailing_nofinalnl': '\n'.join(l + ' \t ' for l in lines if l).rstrip('\n'),
  'leading_blanklines': '\n\n  \n' + '\n'.join(lines) + '\n\n\n',
  'mixed': ''.join(t + rnd.choice([' ', '\t', '\n', '\r\n', '  \t\n ', '\n\n']) for t in toks),
}
for k, v in V.items(): open(f'{pre}.{k}.in', 'w', newline='').write(v)

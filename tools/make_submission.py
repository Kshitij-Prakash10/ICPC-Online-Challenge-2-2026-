#!/usr/bin/env python3
"""Build the compact judge submission from solver-merged/main.cpp.

Codeforces limits the source field to 65,535 characters. This script:
  1. removes test-only code (built-in self-tests, calibration modes) that never runs
     unless a test environment variable is set,
     and test switches and log lines (environment variables the judge never sets),
  2. strips comments with the C++ preprocessor (g++ -fpreprocessed, so macros and
     includes are untouched),
  3. drops indentation, blank lines and spaces that are not needed between tokens
     (string/char literals and # lines are left unchanged),
  4. joins lines.
Then it compiles both the test-stripped source and the compact file and checks the
machine code is identical, so step 2-4 cannot change behaviour.

Usage: python3 tools/make_submission.py [--src solver-merged/main.cpp] [--out submission.cpp]
"""
import argparse, os, re, subprocess, sys, tempfile

TEST_BLOCKS = [  # function definitions / if-blocks removed with brace matching
    'static void selfTest() {', 'static void moveTest(int iters) {', 'static void newTest(int iters) {',
    'static void selfTest(const vector<int>& start) {',
    'if (const char* e = getenv("FB_FLOWCAL")) {', 'if (envFlag("FB_CGBENCH")) {', 'if (envFlag("MERGED_WORKDUMP")) {',
]
TEST_LINES = [
    'if (envFlag("SB_SELFTEST")) selfTest();', 'if (const char* e = getenv("SB_MOVETEST")) moveTest(atoi(e));',
    'if (const char* e = getenv("FB_NEWTEST")) { newTest(atoi(e)); exit(0); }', 'if (envFlag("ANNEAL_SELFTEST")) selfTest(edf);',
]
OPS = set('+-&|<>=/*%!^:.')


def strip_tests(s):
    for pat in TEST_BLOCKS:
        if s.count(pat) != 1:
            sys.exit(f'test block not found exactly once: {pat}')
        i = s.index(pat); k = s.index('{', i); depth = 0
        while True:
            depth += {'{': 1, '}': -1}.get(s[k], 0)
            if depth == 0:
                break
            k += 1
        e = k + 1 + (s[k + 1] == '\n')
        s = s[:i] + s[e:]
    for line in TEST_LINES:
        if s.count(line) != 1:
            sys.exit(f'test line not found exactly once: {line}')
        s = re.sub(r'[ \t]*' + re.escape(line) + r'\n', '', s)
    s = s.replace('if (lo == hi && !envFlag("ANNEAL_SELFTEST")) {', 'if (lo == hi) {')
    if s.count('OPNAME') == 1:  # only the definition is left once the self-test is gone
        s = re.sub(r'static const char\* OPNAME\[[^\n]*\n', '', s)
    return s


KNOBS = r'(?:FB_|AN_|SB_|ANNEAL_|MERGED_NOFB|MERGED_LOG|MERGED_TIME_SCALE)\w*'


def strip_knobs(s):
    """Remove test switches and log lines: environment variables that the judge never sets. The
    clock, seed and deterministic-mode variables stay, so the compact file can still be tested."""
    s = re.sub(r'^[ \t]*if \((?:const char\* e = getenv|envFlag)\("' + KNOBS + r'"\)\) [^{}\n]*;[^\n]*\n', '', s, flags=re.M)
    s = re.sub(r'!envFlag\("' + KNOBS + r'"\) && ', '', s)
    s = re.sub(r'!envFlag\("' + KNOBS + r'"\)', 'true', s)
    s = re.sub(r'envFlag\("' + KNOBS + r'"\)', 'false', s)
    s = re.sub(r'^[ \t]*if \(false(?: \|\| false)*\) [^{}\n]*;[^\n]*\n', '', s, flags=re.M)
    # log statements guarded by the trace, statistics and log flags, which only those variables set
    lit = re.compile(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'')
    for m in reversed(list(re.finditer(r'(?<!else )if \((?=(?:g_trace|g_stats|g_costmin|log_)\b(?! ==))', s))):
        def skip(k, op, cl):     # index after the bracket that matches s[k]
            depth = 0
            while True:
                q = lit.match(s, k)
                if q: k = q.end(); continue
                depth += (s[k] == op) - (s[k] == cl); k += 1
                if depth == 0: return k
        k = skip(s.index('(', m.start()), '(', ')')
        while s[k].isspace(): k += 1
        if s[k] == '{':
            k = skip(k, '{', '}')
        else:
            while s[k] != ';':
                q = lit.match(s, k); k = q.end() if q else skip(k, '(', ')') if s[k] == '(' else k + 1
            k += 1
        assert not re.match(r'\s*else\b', s[k:]), s[m.start():k + 20]
        s = s[:m.start()] + s[k:]
    return s


def strip_clock(s):
    """Remove the deterministic work clock, a test mode that the judge never uses: its counters, tables
    and WKC charges. --keep-clock keeps it, for comparing the compact file with the source."""
    def cut(s, a, b, new=''):
        if s.count(a) != 1: sys.exit(f'work clock block not found exactly once: {a}')
        i = s.index(a); return s[:i] + new + s[s.index(b, i):]
    s = cut(s, 'enum { WK_BUILD', 'static inline double clockSince(')
    s = cut(s, '    double real = chrono::duration', '}\n', '    return chrono::duration<double>(chrono::steady_clock::now() - t0).count();\n')
    s = cut(s, '    if (envFlag("MERGED_DETERMINISTIC")) g_det = true;', '    WKC(17,')
    s = re.sub(r'for \(int c = 0; c < WK_NCAT; \+\+c\) g_w[^\n]*\n', '\n', s)
    while True:
        m = re.search(r'\bWKC\(', s)
        if not m: break
        k = m.end(); depth = 1
        while depth: depth += (s[k] == '(') - (s[k] == ')'); k += 1
        assert s[k] == ';' and not re.search(r'(\)|else)\s*$', s[:m.start()]), s[m.start() - 40:k + 5]
        s = s[:m.start()] + s[k + 1:]
    assert not re.search(r'WK_|g_det|g_cnt|g_hardWall|workSeconds', re.sub(r'//[^\n]*', '', s))
    return s


def ident(c):
    return c.isalnum() or c == '_'


def need_space(a, b):
    return (ident(a) and ident(b)) or (a in OPS and b in OPS)


def squeeze(text):
    lit = re.compile(r'("(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\')')
    lines = []
    for line in text.split('\n'):
        line = line.strip()
        if not line:
            continue
        if line.startswith('#'):
            lines.append(line); continue
        parts = lit.split(line); res = []
        for i, p in enumerate(parts):
            if i % 2:
                res.append(p); continue
            p = re.sub(r'[ \t]+', ' ', p); out = []
            for j, ch in enumerate(p):
                if ch == ' ':
                    a = out[-1] if out else (res[-1][-1] if res and res[-1] else '')
                    b = p[j + 1] if j + 1 < len(p) else (parts[i + 1][:1] if i + 1 < len(parts) else '')
                    if a and b and not need_space(a, b):
                        continue
                out.append(ch)
            res.append(''.join(out))
        lines.append(''.join(res))
    joined, cur = [], ''
    for line in lines:
        if line.startswith('#'):
            if cur: joined.append(cur); cur = ''
            joined.append(line); continue
        cur = line if not cur else cur + (' ' if need_space(cur[-1], line[0]) else '') + line
    if cur: joined.append(cur)
    return '\n'.join(joined) + '\n'


def disasm(src, d, name):
    exe = os.path.join(d, name)
    subprocess.run(['g++', '-O2', '-std=c++17', '-o', exe, src], check=True)
    out = subprocess.run(['objdump', '-d', exe], capture_output=True, text=True, check=True).stdout
    return out.split('\n', 3)[-1]  # drop the header that names the file


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--src', default='solver-merged/main.cpp')
    ap.add_argument('--out', default='submission.cpp')
    ap.add_argument('--keep-clock', action='store_true')
    a = ap.parse_args()
    with tempfile.TemporaryDirectory() as d:
        notest = os.path.join(d, 'notest.cpp')
        src = strip_knobs(strip_tests(open(a.src).read()))
        open(notest, 'w').write(src if a.keep_clock else strip_clock(src))
        nocomment = subprocess.run(['g++', '-fpreprocessed', '-dD', '-E', '-P', notest],
                                   capture_output=True, text=True, check=True).stdout
        compact = squeeze(nocomment)
        cpath = os.path.join(d, 'compact.cpp'); open(cpath, 'w').write(compact)
        if disasm(notest, d, 'a') != disasm(cpath, d, 'b'):
            sys.exit('compact file compiles to different machine code; not written')
    open(a.out, 'w').write(compact)
    print(f'{a.out}: {len(compact)} characters (limit 65535); machine code identical to test-stripped source')
    if len(compact) > 65535:
        sys.exit('over the 65,535-character limit')


if __name__ == '__main__':
    main()

#!/usr/bin/env python3
"""Strip // and /* */ comments from C++ sources while preserving string/char literals.

Preserves raw string literals (R"(...)") including escaped-delimiter forms.
Preserves line endings (CRLF kept as-is per file).
Removes full-comment lines and trailing inline comments, trimming trailing whitespace.
"""
import os
import re
import sys

EXTS = ('.hpp', '.cpp', '.h')
EXCLUDE_DIRS = {'build', 'out', 'cmake-build-debug', '.git', 'third_party', 'external', 'deps', '_deps'}


def strip_source(src: str) -> str:
    out = []
    i = 0
    n = len(src)
    state = 'code'          # code | line_comment | block_comment | string | char | raw_string | raw_string_end
    raw_delim = ''
    while i < n:
        c = src[i]
        c2 = src[i:i+2]
        if state == 'code':
            if c2 == '//':
                state = 'line_comment'
                i += 2
                continue
            if c2 == '/*':
                state = 'block_comment'
                i += 2
                continue
            if c == '"':
                # detect raw string: R"delim(
                m = re.match(r'R"([^()\\ \t\r\n]*)\(', src[i-4:i+20]) if i >= 2 else None
                # simpler: look back for 'R'
                raw = False
                if i >= 1 and src[i-1] == 'R':
                    j = i
                    # parse delimiter between " and (
                    k = i + 1
                    delim = ''
                    while k < n and src[k] not in '()\\ \t\r\n':
                        delim += src[k]
                        k += 1
                    if k < n and src[k] == '(':
                        raw_delim = delim
                        raw = True
                if raw:
                    state = 'raw_string'
                    # 'R' was already emitted by the code-state char loop; emit only "delim(
                    out.append(src[i:k+1])
                    i = k + 1
                    continue
                state = 'string'
                out.append(c)
                i += 1
                continue
            if c == "'":
                # C++14 digit separator: ' between digits (e.g. 100'000) is not a char literal start.
                prev = src[i-1] if i > 0 else ''
                if prev.isdigit() or prev == "'":
                    out.append(c)
                    i += 1
                    continue
                state = 'char'
                out.append(c)
                i += 1
                continue
            out.append(c)
            i += 1
            continue
        if state == 'line_comment':
            if c == '\n':
                state = 'code'
                # drop trailing whitespace already emitted on this line
                while out and out[-1] in (' ', '\t'):
                    out.pop()
                out.append('\n')
                i += 1
                continue
            i += 1
            continue
        if state == 'block_comment':
            if c2 == '*/':
                state = 'code'
                i += 2
                continue
            if c == '\n':
                # preserve newline structure of block comment; emit newline
                while out and out[-1] in (' ', '\t'):
                    out.pop()
                out.append('\n')
            i += 1
            continue
        if state == 'string':
            out.append(c)
            if c == '\\' and i + 1 < n:
                out.append(src[i+1])
                i += 2
                continue
            if c == '"':
                state = 'code'
            i += 1
            continue
        if state == 'char':
            out.append(c)
            if c == '\\' and i + 1 < n:
                out.append(src[i+1])
                i += 2
                continue
            if c == "'":
                state = 'code'
            i += 1
            continue
        if state == 'raw_string':
            # look for )delim"
            end = ')' + raw_delim + '"'
            if src.startswith(end, i):
                out.append(end)
                i += len(end)
                state = 'code'
                continue
            out.append(c)
            i += 1
            continue
    text = ''.join(out)
    # remove lines that became blank because they were pure comments
    lines = text.split('\n')
    kept = []
    for ln in lines:
        if ln.strip() == '':
            # keep blank lines only if original had a blank line? Drop pure-comment-turned-blank lines.
            kept.append('')
        else:
            kept.append(ln.rstrip())
    # collapse multiple blank lines: keep at most one
    collapsed = []
    prev_blank = False
    for ln in kept:
        blank = (ln.strip() == '')
        if blank and prev_blank:
            continue
        collapsed.append(ln)
        prev_blank = blank
    # strip leading blank lines
    while collapsed and collapsed[0].strip() == '':
        collapsed.pop(0)
    while collapsed and collapsed[-1].strip() == '':
        collapsed.pop()
    return '\n'.join(collapsed) + '\n'


def iter_files(root):
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [d for d in dirnames if d not in EXCLUDE_DIRS]
        for fn in filenames:
            if fn.endswith(EXTS):
                yield os.path.join(dirpath, fn)


def main():
    root = r'E:\Project\DwgParser'
    dry = '--apply' not in sys.argv
    changed = 0
    for path in iter_files(root):
        with open(path, 'rb') as f:
            raw = f.read()
        try:
            src = raw.decode('utf-8')
        except UnicodeDecodeError:
            print(f'SKIP (non-utf8): {path}')
            continue
        out = strip_source(src)
        if out != src:
            changed += 1
            if not dry:
                with open(path, 'w', encoding='utf-8', newline='') as f:
                    f.write(out)
    print(f'{"DRY-RUN" if dry else "APPLIED"}: {changed} files would be/are modified.')


if __name__ == '__main__':
    main()

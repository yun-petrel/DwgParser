#!/usr/bin/env python3
"""Prepend AGPL-3.0 license header to all .hpp/.h files lacking one."""
import os
import re
import sys

ROOT = r'E:\Project\DwgParser'
EXTS = ('.hpp', '.h')
EXCLUDE_DIRS = {'out', 'build', '.git', 'cmake-build', '__pycache__'}

LICENSE = '''// DwgParser - Copyright (C) 2026 yun-petrel
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published
// by the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.
//
// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.
//
// SPDX-License-Identifier: AGPL-3.0-or-later

'''

LICENSE_RE = re.compile(r'Copyright|SPDX-License-Identifier|GNU Affero', re.IGNORECASE)


def has_license(src: str) -> bool:
    head = '\n'.join(src.splitlines()[:20])
    return bool(LICENSE_RE.search(head))


def iter_headers():
    for dirpath, dirnames, filenames in os.walk(ROOT):
        dirnames[:] = [d for d in dirnames if d not in EXCLUDE_DIRS]
        for fn in filenames:
            if fn.endswith(EXTS):
                yield os.path.join(dirpath, fn)


def main():
    dry = '--apply' not in sys.argv
    added = 0
    skipped = 0
    for path in iter_headers():
        with open(path, 'rb') as f:
            raw = f.read()
        try:
            src = raw.decode('utf-8')
        except UnicodeDecodeError:
            print(f'SKIP (non-utf8): {path}')
            skipped += 1
            continue
        if has_license(src):
            skipped += 1
            continue
        # BOM handling
        bom = b''
        if raw.startswith(b'\xef\xbb\xbf'):
            bom = b'\xef\xbb\xbf'
            src = src[1:]
        new = LICENSE + src
        added += 1
        if not dry:
            with open(path, 'wb') as f:
                f.write(bom + new.encode('utf-8'))
    print(f'{"DRY-RUN" if dry else "APPLIED"}: added={added}, skipped={skipped}')


if __name__ == '__main__':
    main()

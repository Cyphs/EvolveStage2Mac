#!/usr/bin/env python3
"""Checks that links between the pages lead somewhere, and that the Wine files match the checksums written down for them."""
import glob, hashlib, os, re, sys

bad = []

def headings(path):
    found, code = set(), False
    for line in open(path, encoding='utf-8'):
        if line.lstrip().startswith('```'):
            code = not code
        m = re.match(r'#+ (.*)', line)
        if not m or code:
            continue
        text = re.sub(r'\[([^\]]*)\]\([^)]*\)', r'\1', m[1].strip().lower())
        name = base = re.sub(r'[^\w\- ]', '', text).replace(' ', '-')
        n = 0
        while name in found:
            n += 1
            name = f'{base}-{n}'
        found.add(name)
    return found

# Names as they are spelled: GitHub minds upper and lower case, a Mac's disk doesn't.
known = {'.'}
for folder, folders, names in os.walk('.'):
    folders[:] = [f for f in folders if f != '.git']
    known.update(os.path.normpath(os.path.join(folder, n)) for n in folders + names)

LINK = re.compile(r'\]\(<?([^)>"]+?)>?(?:\s+"[^"]*")?\)|(?:href|src)="([^"]+)"')
pages = glob.glob('*.md') + glob.glob('*/*.md')
count = 0
for page in pages:
    for link in (a or b for a, b in LINK.findall(open(page, encoding='utf-8').read())):
        if re.match(r'[a-z]+:', link):
            continue
        count += 1
        path, _, anchor = link.partition('#')
        target = os.path.normpath(os.path.join(os.path.dirname(page), path)) if path else page
        if target not in known:
            bad.append(f'{page}: {link} does not exist')
        elif anchor and target.endswith('.md') and anchor not in headings(target):
            bad.append(f'{page}: {link} has no such heading')

script = open('install/install-crossover-fix.sh').read()
notes = open('wine/README.md', encoding='utf-8').read()
version = re.search(r'^VERSION=(\S+)', script, re.M)[1]
files = {f.replace('$VERSION', version): digest for f, digest in re.findall(r'(wine/\$VERSION/\S+) ([0-9a-f]{64})', script)}
for f, digest in files.items():
    if f not in known:
        bad.append(f'{f}: install-crossover-fix.sh needs it, but it is missing')
    elif hashlib.sha256(open(f, 'rb').read()).hexdigest() != digest:
        bad.append(f'{f}: not the file install-crossover-fix.sh expects')
    if digest not in notes:
        bad.append(f'{f}: its checksum is not in wine/README.md')
for f in known:
    if re.match(r'wine/.*\.(so|dll)$', f) and f not in files:
        bad.append(f'{f}: not in install-crossover-fix.sh')

print(f'{count} links in {len(pages)} pages, {len(files)} Wine files, {len(bad)} problems')
print('\n'.join(bad))
sys.exit(bool(bad) or not files)

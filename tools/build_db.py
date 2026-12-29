#!/usr/bin/env python3
"""
Build the CardHarmony IR database for the SD card from the Logitech Harmony archive:
https://github.com/pickysysadmin/logitech-harmony-ir-archive

    python build_db.py

asks whether to download the archive (one zip, read without unpacking it) or to use a
copy you have, and writes CardHarmony/db next to this script, ready for the SD card.
The questions can be skipped:

    python build_db.py download             download, then build
    python build_db.py <folder or zip>      use that copy
    python build_db.py <source> <output>    and write the four files in <output>

Output:
  brands.txt         one line per manufacturer:  name<TAB>count<TAB>offset<TAB>length
                     (offset and length of its block of lines in models.txt, in bytes)
  models.txt         one line per model, grouped by brand:  model<TAB>type<TAB>codeset<TAB>power
  codesets.idx       uint32 little endian offset of each codeset in codesets.bin
  codesets.bin       codesets, see FORMAT below

FORMAT of a codeset (little endian):
  u16 command count, then per command:
    u8  name length, name (UTF-8)
    u16 Pronto frequency word (carrier = 1e6 / (word * 0.241246) Hz)
    u8  number of distinct durations D (1..255)
    u16 duration[D]          in carrier cycles, as Pronto stores them
    u16 n_once, u16 n_repeat number of durations in the once and repeat parts
    indices                   one byte each, or two per byte (high nibble first) when D <= 16
  Durations alternate mark, space, mark... starting with a mark, in both parts.
"""
import hashlib, http.client, json, os, struct, sys, time, urllib.request, zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ARCHIVE = 'logitech-harmony-ir-archive'
URL = 'https://github.com/pickysysadmin/%s/archive/refs/heads/main.zip' % ARCHIVE
ZIP_NAME = ARCHIVE + '.zip'
OUTPUT = os.path.join(HERE, 'CardHarmony', 'db')

class Problem(Exception):
    """Something to tell the user in one line."""

class FolderSource:
    def __init__(self, path):
        self.path = path
    def json(self, name):
        with open(os.path.join(self.path, *name.split('/')), encoding='utf-8') as f:
            return json.load(f)

class ZipSource:
    """The zip GitHub makes: everything under one top folder. Files are read in place."""
    def __init__(self, path):
        try:
            self.zip = zipfile.ZipFile(path)
        except (zipfile.BadZipFile, OSError) as e:
            raise Problem('the zip does not open (%s): download it again' % e)
        tops = [n[:-len('index.json')] for n in self.zip.namelist() if n.count('/') <= 1 and n.endswith('index.json')]
        self.top = tops[0] if tops else ''
    def json(self, name):
        try:
            return json.loads(self.zip.read(self.top + name))
        except KeyError:
            raise FileNotFoundError(name)

def open_source(path):
    if os.path.isdir(path):
        # also accept the folder that contains the archive's folder, as unzipping often leaves it
        for p in [path] + [os.path.join(path, d) for d in sorted(os.listdir(path))]:
            if os.path.isfile(os.path.join(p, 'index.json')) and os.path.isdir(os.path.join(p, 'codesets')):
                return FolderSource(p)
        raise Problem("the archive is not in this folder (no index.json and codesets): " + path)
    if os.path.isfile(path):
        return ZipSource(path)
    raise Problem('not found: ' + path)

def download(url, dest):
    """Download to dest, replacing it only once the new file is complete."""
    part = dest + '.part'
    req = urllib.request.Request(url, headers={'User-Agent': 'CardHarmony build_db.py'})
    try:
        with urllib.request.urlopen(req, timeout=60) as r, open(part, 'wb') as f:
            total = int(r.headers.get('Content-Length') or 0)  # GitHub often does not say
            done, last = 0, 0.0
            while True:
                block = r.read(1 << 18)
                if not block:
                    break
                f.write(block)
                done += len(block)
                if time.time() - last > 0.3:
                    last = time.time()
                    of = ' of %d' % (total >> 20) if total else ''
                    sys.stdout.write('\rdownloaded %d%s MB   ' % (done >> 20, of))
                    sys.stdout.flush()
        print('\rdownloaded %d MB      ' % (done >> 20))
        if not zipfile.is_zipfile(part):
            raise Problem('the download is incomplete: try again')
        os.replace(part, dest)
    except (OSError, http.client.HTTPException) as e:
        raise Problem('download failed (%s)' % e)
    finally:
        if os.path.exists(part):
            os.remove(part)
    return dest

def local_copy():
    """An archive already next to the script or in the current folder."""
    for base in dict.fromkeys([HERE, os.getcwd()]):
        for n in sorted(os.listdir(base)):
            p = os.path.join(base, n)
            if n.startswith(ARCHIVE) and (n.endswith('.zip') or os.path.isdir(p)):
                return p
    return None

def ask_source():
    print("Where do I get the Logitech archive from?")
    print('  1) download it from GitHub (one zip, about 215 MB)')
    print('  2) use a copy on this computer (folder or zip)')
    while True:
        c = input('Choice [1/2]: ').strip()
        if c == '1':
            return download(URL, os.path.join(HERE, ZIP_NAME))
        if c == '2':
            break
    found = local_copy()
    if found:
        print('Found: ' + found)
    while True:
        p = input('Path' + (' (Enter to use this one)' if found else '') + ': ').strip().strip('"')
        if p or found:
            return p or found

class Progress:
    """One updating line on the console, at most a few times a second."""
    def __init__(self, what, total):
        self.what, self.total, self.last = what, total, 0.0
    def __call__(self, done, extra=''):
        now = time.time()
        if now - self.last < 0.3 and done < self.total:
            return
        self.last = now
        sys.stdout.write('\r%s: %d/%d (%d%%) %s   ' % (self.what, done, self.total, 100 * done // max(1, self.total), extra))
        sys.stdout.flush()
        if done >= self.total:
            sys.stdout.write('\n')

def pronto_words(s):
    w = [int(x, 16) for x in s.split()]
    if len(w) < 4 or w[0] != 0:
        return None
    n1, n2 = w[2], w[3]
    once = w[4:4 + 2 * n1]
    rep = w[4 + 2 * n1:4 + 2 * n1 + 2 * n2]
    if len(once) != 2 * n1 or len(rep) != 2 * n2 or (not once and not rep) or w[1] == 0:
        return None
    return w[1], once, rep

def pack_command(name, pr):
    freq, once, rep = pr
    # a few archive entries carry words wider than 16 bits (very long gaps): clamp them
    once = [min(d, 0xFFFF) for d in once]
    rep = [min(d, 0xFFFF) for d in rep]
    if freq > 0xFFFF:
        return None
    durs = sorted(set(once + rep))
    if len(durs) > 255:
        return None
    pos = {d: i for i, d in enumerate(durs)}
    idx = [pos[d] for d in once + rep]
    nb = name.encode('utf-8')[:255]
    out = bytearray(struct.pack('<B', len(nb)) + nb)
    out += struct.pack('<HB', freq, len(durs))
    out += struct.pack('<%dH' % len(durs), *durs)
    out += struct.pack('<HH', len(once), len(rep))
    if len(durs) <= 16:
        for i in range(0, len(idx), 2):
            hi = idx[i]; lo = idx[i + 1] if i + 1 < len(idx) else 0
            out.append((hi << 4) | lo)
    else:
        out += bytes(idx)
    return bytes(out)

def power_field(dev):
    p = dev.get('power')
    if not p:
        return ''
    def first(lst):
        for step in lst or []:
            if isinstance(step, str):
                return step
            if isinstance(step, dict) and 'command' in step:
                return step['command']
        return ''
    t = p.get('type')
    if t == 'discrete':
        return 'd:%s,%s' % (first(p.get('on')), first(p.get('off')))
    if t == 'toggle':
        return 't:%s' % first(p.get('toggle'))
    return ''

def clean(s):
    return ' '.join(str(s).replace('\t', ' ').split())

def build(src, final):
    # Work in a side folder: an interrupted run never leaves a half-made database.
    out = final.rstrip('/\\') + '.tmp'
    os.makedirs(out, exist_ok=True)
    fm = open(os.path.join(out, 'models.txt'), 'wb')
    brands = src.json('index.json')
    brands.sort(key=lambda b: clean(b['n']).casefold())
    cs_id = {}
    cs_list = []
    brand_lines = []
    n_models = 0
    progress = Progress('brands', len(brands))
    for bi, b in enumerate(brands):
        progress(bi, clean(b['n'])[:30].encode('ascii', 'replace').decode())
        bdir = 'devices/%s/' % b['s']
        try:
            idx = src.json(bdir + 'index.json')
        except FileNotFoundError:
            continue
        lines = []
        for e in idx:
            try:
                d = src.json(bdir + e['f'])
            except FileNotFoundError:
                continue
            cs = d.get('codeset')
            if not cs:
                continue
            if cs not in cs_id:
                cs_id[cs] = len(cs_list); cs_list.append(cs)
            model = clean(d.get('model') or '') or ('#%d' % d.get('globalDeviceId', 0))
            lines.append((model.casefold(), '%s\t%d\t%d\t%s' % (model, d.get('deviceType') or 0, cs_id[cs], power_field(d))))
        if not lines:
            continue
        lines.sort()
        block = ('\n'.join(l for _, l in lines) + '\n').encode('utf-8')
        brand_lines.append('%s\t%d\t%d\t%d' % (clean(b['n']), len(lines), fm.tell(), len(block)))
        fm.write(block)
        n_models += len(lines)
    progress(len(brands))
    fm.close()
    with open(os.path.join(out, 'brands.txt'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('\n'.join(brand_lines) + '\n')
    skipped = 0
    with open(os.path.join(out, 'codesets.bin'), 'wb') as fb, open(os.path.join(out, 'codesets.idx'), 'wb') as fi:
        progress = Progress('code sets', len(cs_list))
        for ci, cs in enumerate(cs_list):
            progress(ci)
            fi.write(struct.pack('<I', fb.tell()))
            cmds = src.json(cs)['commands']
            packed = []
            for c in cmds:
                pr = pronto_words(c['pronto']) if c.get('pronto') else None
                pk = pack_command(c['name'], pr) if pr else None
                if pk: packed.append(pk)
                else: skipped += 1
            fb.write(struct.pack('<H', len(packed)))
            for pk in packed: fb.write(pk)
        progress(len(cs_list))
    os.makedirs(final, exist_ok=True)
    md5 = hashlib.md5()
    with open(os.path.join(out, 'codesets.bin'), 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            md5.update(block)
    for n in ('brands.txt', 'models.txt', 'codesets.idx', 'codesets.bin'):
        os.replace(os.path.join(out, n), os.path.join(final, n))
    os.rmdir(out)
    print('Done: %d brands, %d models, %d code sets (%d commands left out)' % (len(brand_lines), n_models, len(cs_list), skipped))
    print('Database in: ' + final)
    print('MD5 of codesets.bin, to check the copy on the SD card: ' + md5.hexdigest())

def main(args):
    if len(args) > 2 or (args and args[0] in ('-h', '--help')):
        sys.exit(__doc__)
    if not args:
        source = ask_source()
    elif args[0] == 'download':
        source = download(URL, os.path.join(HERE, ZIP_NAME))
    else:
        source = args[0]
    print("Opening the archive...")
    build(open_source(source), os.path.abspath(args[1]) if len(args) > 1 else OUTPUT)

if __name__ == '__main__':
    code = 0
    try:
        main(sys.argv[1:])
    except Problem as e:
        print('\nError: %s' % e)
        code = 1
    except (KeyboardInterrupt, EOFError):
        print('\nStopped.')
        code = 1
    if len(sys.argv) == 1 and sys.stdin.isatty():
        input('Press Enter to close.')  # started with a double click, the window would vanish
    sys.exit(code)

#!/usr/bin/env python3
"""Regenerate the fuzz seed corpus (tests/fuzz/seeds): the shapes of the #20 test fixtures, small.

Needs 7zz and ffmpeg (tar, xz, zstd, bzip2, gzip come from Python). Every archive seed starts with the name byte the
fuzz targets read first (FuzzCommon.h: 1 a.zip, 2 a.7z, 3 a.rar, 4 a.mp4, ...); names/ holds raw name lists for
fuzz_codec. Output is deterministic apart from 7zz/ffmpeg timestamps; re-run only when the shapes change.
"""
import bz2, gzip, io, lzma, os, shutil, struct, subprocess, sys, tarfile, tempfile, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, 'seeds')
RAR = os.path.join(HERE, '..', 'fixtures', 'rar')
NAME = {'bin': 0, 'zip': 1, '7z': 2, 'rar': 3, 'mp4': 4, '7z.001': 5, 'part1.rar': 6, 'tar.gz': 7, 'zip.001': 8,
        'none': 9, 'jpg': 10, 'mkv': 11, 'r00': 12, 'z01': 13, 'part01.rar': 14, '001': 15}
SIBLING = 0x10
RECURSIVE = 0x20

sz = shutil.which('7zz') or sys.exit('needs 7zz')
ffmpeg = shutil.which('ffmpeg') or sys.exit('needs ffmpeg')
tmp = tempfile.mkdtemp()
payload = os.path.join(tmp, 'payload')
os.makedirs(os.path.join(payload, 'sub'))
open(os.path.join(payload, 'a.txt'), 'wb').write(b'hello archive\n')
open(os.path.join(payload, 'sub', 'b.bin'), 'wb').write(bytes((i * 7 + 3) % 251 for i in range(600)))


def run(*args, cwd=payload):
    subprocess.run(args, cwd=cwd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def seven(name, *extra):
    out = os.path.join(tmp, name)
    if os.path.exists(out):
        os.remove(out)
    run(sz, 'a', '-bso0', '-bsp0', *extra, out, 'a.txt', 'sub')
    return open(out, 'rb').read() if os.path.exists(out) else b''  # a volume set has no plain file


def put(name, selector, data):
    with open(os.path.join(OUT, name), 'wb') as f:
        f.write(bytes([selector]) + data)


def raw_zip(items):
    out, cd = b'', b''
    for name, data in items:
        c = zlib.crc32(data)
        off = len(out)
        out += struct.pack('<IHHHHHIIIHH', 0x04034b50, 20, 0, 0, 0, 0x21, c, len(data), len(data), len(name), 0) + name + data
        cd += struct.pack('<IHHHHHHIIIHHHHHII', 0x02014b50, 20, 20, 0, 0, 0, 0x21, c, len(data), len(data), len(name), 0, 0, 0, 0, 0, off) + name
    return out + cd + struct.pack('<IHHHHIIH', 0x06054b50, 0, 0, len(items), len(items), len(cd), len(out), 0)


def tar_of(entries, mode='w'):
    b = io.BytesIO()
    with tarfile.open(fileobj=b, mode=mode, format=tarfile.PAX_FORMAT) as t:
        for name, kind, data in entries:
            ti = tarfile.TarInfo(name)
            ti.mtime = 1700000000
            if kind == 'file':
                ti.size = len(data)
                t.addfile(ti, io.BytesIO(data))
            elif kind == 'link':
                ti.type, ti.linkname = tarfile.SYMTYPE, data
                t.addfile(ti)
            elif kind == 'hard':
                ti.type, ti.linkname = tarfile.LNKTYPE, data
                t.addfile(ti)
            elif kind == 'dir':
                ti.type = tarfile.DIRTYPE
                t.addfile(ti)
            elif kind == 'fifo':
                ti.type = tarfile.FIFOTYPE
                t.addfile(ti)
    return b.getvalue()


def apate(original, mask):
    head = original[:len(mask)][::-1]
    return mask + original[len(mask):] + head + struct.pack('<i', len(mask))


shutil.rmtree(OUT, ignore_errors=True)
os.makedirs(os.path.join(OUT, 'names'))

# real carriers
mp4 = os.path.join(tmp, 'clip.mp4')
run(ffmpeg, '-v', 'error', '-f', 'lavfi', '-i', 'testsrc=duration=0.3:size=32x24:rate=5', '-c:v', 'mpeg4', '-y', mp4)
jpg = os.path.join(tmp, 'f.jpg')
run(ffmpeg, '-v', 'error', '-f', 'lavfi', '-i', 'testsrc=size=16x16', '-frames:v', '1', '-y', jpg)
mp4b, jpgb = open(mp4, 'rb').read(), open(jpg, 'rb').read()

# plain formats
z = seven('p.zip', '-tzip')
put('zip-deflate', NAME['zip'], z)
put('zip-stored', NAME['zip'], seven('s.zip', '-tzip', '-mx0'))
put('zip-zipcrypto', NAME['zip'], seven('zc.zip', '-tzip', '-pPW', '-mem=ZipCrypto'))
put('zip-aes', NAME['zip'], seven('za.zip', '-tzip', '-pPW', '-mem=AES256'))
s7 = seven('p.7z', '-mx1')
put('7z-plain', NAME['7z'], s7)
put('7z-encrypted', NAME['7z'], seven('e.7z', '-pPW', '-mx1'))
put('7z-header-encrypted', NAME['7z'], seven('he.7z', '-pPW', '-mhe=on', '-mx1'))
put('7z-renamed', NAME['bin'], s7)
seven('v.7z', '-mx0', '-v300')
put('7z-volume-1', NAME['7z.001'] | SIBLING, open(os.path.join(tmp, 'v.7z.001'), 'rb').read())
put('zip-split-numbered', NAME['zip.001'] | SIBLING, z[:len(z) // 2])
tar = tar_of([('a.txt', 'file', b'hello archive\n'), ('sub', 'dir', b''), ('sub/b.bin', 'file', b'\x01' * 300)])
put('tar', NAME['bin'], tar)
put('tar-gz', NAME['tar.gz'], gzip.compress(tar, mtime=0))
put('tar-xz', NAME['none'], lzma.compress(tar))
put('tar-bz2', NAME['none'], bz2.compress(tar))
zst = subprocess.run(['zstd', '-q', '-c'], input=tar, stdout=subprocess.PIPE).stdout if shutil.which('zstd') else b''
if zst:
    put('tar-zst', NAME['none'], zst)
put('gz-single', NAME['none'], gzip.compress(b'just one file\n' * 20, mtime=0))
put('ar', NAME['bin'], b'!<arch>\n' + b'a.txt/          0           0     0     644     14        `\nhello archive\n')
for f in sorted(os.listdir(RAR)):
    if f.endswith('.rar') and ('.part' not in f or '.part1.' in f):
        sel = NAME['part1.rar'] | SIBLING if '.part1.' in f else NAME['rar']
        put('rar-' + f[:-4], sel, open(os.path.join(RAR, f), 'rb').read())

# disguises
put('mp4-appended-7z', NAME['mp4'], mp4b + s7)
put('mp4-appended-zip', NAME['mp4'], mp4b + z)
put('jpg-appended-zip', NAME['jpg'], jpgb + z)
put('apate-zip', NAME['mp4'], apate(z + b'\0' * max(0, len(mp4b) - len(z)), mp4b))
put('apate-7z', NAME['mp4'], apate(s7 + b'\0' * max(0, len(mp4b) - len(s7)), mp4b))
ftyp_len = struct.unpack('>I', mp4b[:4])[0]
put('mp4-free-box-7z', NAME['mp4'], mp4b[:ftyp_len] + struct.pack('>I', 8 + len(s7)) + b'free' + s7 + mp4b[ftyp_len:])
mkv = os.path.join(tmp, 'c.mkv')
open(os.path.join(tmp, 'x.7z'), 'wb').write(s7)
run(ffmpeg, '-v', 'error', '-i', mp4, '-attach', os.path.join(tmp, 'x.7z'), '-metadata:s:t', 'mimetype=application/octet-stream',
    '-c', 'copy', '-y', mkv)
put('mkv-attachment-7z', NAME['mkv'], open(mkv, 'rb').read())
put('exe-sfx-zip', NAME['bin'], b'MZ' + b'\0' * 200 + z)

# names in legacy encodings (no UTF-8 flag) and nesting
names = ['日本語のファイル.txt'.encode('cp932'), '中文文件名.txt'.encode('gb18030'), '繁體中文.txt'.encode('big5'), 'ソフト\\表示.txt'.encode('cp932')]
put('zip-legacy-names', NAME['zip'], raw_zip([(n, b'x') for n in names]))
for i, n in enumerate(names):
    open(os.path.join(OUT, 'names', 'name-%d' % i), 'wb').write(b'\n'.join(names[i:] + names[:i]))
open(os.path.join(OUT, 'names', 'mixed-utf8'), 'wb').write('ファイル\n文件\n../x\nC:\\y\n'.encode('utf-8'))
put('zip-nested-7z', NAME['zip'] | RECURSIVE, raw_zip([(b'inner.7z', s7), (b'note.txt', b'n')]))

# hostile shapes (tests/tst_archive_hostile.cpp has the full set)
put('tar-links', NAME['bin'], tar_of([('d', 'link', '.'), ('x', 'link', 'd/../escape'), ('out', 'link', '/tmp'),
                                       ('out/w.txt', 'file', b'w'), ('h', 'hard', '/etc/passwd'), ('p', 'fifo', b''),
                                       ('ok.txt', 'file', b'ok')]))
put('zip-slip', NAME['zip'], raw_zip([(b'../evil', b'x'), (b'..\\..\\e2', b'y'), (b'/abs', b'z'), (b'C:\\w', b'w'), (b'ok', b'o')]))

shutil.rmtree(tmp)
print(len(os.listdir(OUT)) - 1, 'seeds +', len(os.listdir(os.path.join(OUT, 'names'))), 'name lists in', OUT)

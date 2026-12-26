import struct, sys, re, subprocess
p = sys.argv[1]; needle = sys.argv[2].encode()
b = open(p, 'rb').read()
pe = struct.unpack_from('<I', b, 0x3c)[0]
nsec = struct.unpack_from('<H', b, pe + 6)[0]; opt = pe + 24
base = struct.unpack_from('<I', b, opt + 28)[0]
so = opt + struct.unpack_from('<H', b, pe + 20)[0]
sects = [struct.unpack_from('<8sIIII', b, so + 40 * i) for i in range(nsec)]
def va_of(off):
    for n, vs, va, rs, ro in sects:
        if ro <= off < ro + rs: return base + va + off - ro
i = b.find(needle)
va = va_of(i)
print('string at va %x' % va)
for r in re.finditer(re.escape(b'\x68' + struct.pack('<I', va)), b):
    x = va_of(r.start())
    print('push at %x' % x)
    out = subprocess.run(['objdump', '-d', '-M', 'intel', '--start-address=%d' % (x - 0x140), '--stop-address=%d' % (x + 0x20), p], capture_output=True, text=True).stdout
    for line in out.splitlines():
        if 'call' in line or 'push   0x' in line or 'ret' in line or 'shl' in line or 'rol' in line or 'add ' in line and 'e' in line.split('add')[1][:8]:
            print('   ', line.split('\t')[0].strip(), line.split('\t')[-1])

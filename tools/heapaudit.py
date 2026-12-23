"""Reads a heapaudit_<seconds>.txt (src/HeapAudit.cpp) and the build's OpenRasa.map and prints who holds the heap.

    python tools/heapaudit.py <heapaudit_N.txt> <OpenRasa.map> [--stacks N] [--owner <text>]

Tables: by the module that called the heap; for the exe, by the first frame outside the allocators (malloc / operator new / the
std allocators / Python's PyMem and PyObject allocators), by that frame's object file, and by the first frame in OpenRasa's own code
(not Python, the C runtime, SDL or the other libraries). --stacks prints the largest stacks resolved; --owner limits them to stacks
whose owner frame contains the text.
"""
import bisect
import re
import subprocess
import sys
from collections import defaultdict

ALLOCATORS = re.compile(
    r'^(malloc|malloc_base|calloc_base|calloc|realloc_base|realloc|recalloc|operator new|aligned_|'
    r'std::_Allocate|std::allocator|std::_Default_allocate|std::_Allocate_manually|'
    r'PyMem_|PyObject_Malloc|PyObject_Realloc|_PyObject_GC_|PyObject_GC_|PyObject_New|PyObject_NewVar|new_arena|'
    r'_heap_alloc|_nh_malloc|hookAlloc|hookReAlloc|hookK32ReAlloc|captureStack|SDL_malloc|SDL_realloc|SDL_calloc|'
    r'real_malloc|real_realloc|real_calloc)')
OWN_OBJECTS = re.compile(r'^(main|Engine|Config|BoostEnum|PyProfile|Stub|PyCppObject|Ui\w+|PyMarshal|EntityBody|Collision|Audio|Assets|'
                         r'CommandLine|Cursor|World|Player|FrameStats|GpuTexture|SceneView|Avatar|Beams|ParticleSim|WorldContent|SceneWidget|'
                         r'FontMetrics|RichText|Catalogs|VoiceChat|Rqs|Socket|AuthCrypt|AuthClient|TrConnection|GameCrypt|GameProtocol|'
                         r'Bink|MoviePlayer|D3D9Renderer|GpuD3D9|VulkanRenderer|\w*Gpu\w*|\w*Pass)\.cpp\.obj$')


def load_map(path):
    base = 0x400000
    syms = []
    in_publics = False
    for line in open(path, encoding='latin-1'):
        m = re.match(r'\s*Preferred load address is ([0-9a-fA-F]+)', line)
        if m:
            base = int(m.group(1), 16)
        if 'Publics by Value' in line or 'Static symbols' in line:
            in_publics = True
            continue
        if not in_publics:
            continue
        m = re.match(r'\s*[0-9a-fA-F]{4}:[0-9a-fA-F]{8}\s+(\S+)\s+([0-9a-fA-F]{8})\s+(?:f\s+)?(?:i\s+)?(\S+)\s*$', line)
        if m:
            va = int(m.group(2), 16)
            if va:
                obj = m.group(3).split(':')[-1]
                syms.append((va - base, m.group(1), obj))
    syms.sort()
    return syms


def demangle(names):
    """undname.exe from the compiler environment, when it is there; the mangled names otherwise."""
    out = {}
    todo = [n for n in names if n.startswith('?')]
    for n in names:
        out[n] = n.lstrip('_') if not n.startswith('?') else n
    try:
        for i in range(0, len(todo), 50):
            chunk = todo[i:i + 50]
            r = subprocess.run(['undname', '0x1000'] + chunk, capture_output=True, text=True)
            for a, b in re.findall(r'Undecoration of :- "(.*)"\s*is :- "(.*)"', r.stdout):
                out[a] = b
    except OSError:
        pass
    return out


class Resolver:
    def __init__(self, syms):
        self.syms = syms
        self.keys = [s[0] for s in syms]
        self.used = set()
        self.names = {}

    def demangle_used(self, used):
        self.names = demangle(sorted(used))

    def __call__(self, rva):
        i = bisect.bisect_right(self.keys, rva) - 1
        if i < 0:
            return ('?', '?')
        _, name, obj = self.syms[i]
        self.used.add(name)
        return (self.names.get(name, name), obj)


def short(name, n=110):
    name = re.sub(r'\b(public|private|protected|virtual|static|__thiscall|__cdecl|__stdcall|__fastcall|class|struct) ', '', name)
    name = name.replace('std::basic_string<char,std::char_traits<char>,std::allocator<char> >', 'std::string')
    return name if len(name) <= n else name[:n] + '...'


def main():
    args = sys.argv[1:]
    nstacks = 0
    owner_filter = None
    if '--stacks' in args:
        i = args.index('--stacks'); nstacks = int(args[i + 1]); del args[i:i + 2]
    if '--owner' in args:
        i = args.index('--owner'); owner_filter = args[i + 1]; del args[i:i + 2]
        nstacks = nstacks or 30
    audit, mapfile = args
    res = Resolver(load_map(mapfile))
    header = []
    rows = []
    reservations = []
    for line in open(audit, encoding='latin-1'):
        if line.startswith('#'):
            header.append(line.rstrip())
            continue
        parts = line.split()
        if parts and parts[0] == 'V':
            reservations.append((int(parts[1]), parts[2], parts[3:]))
            continue
        if len(parts) < 3:
            continue
        rows.append((int(parts[0]), int(parts[1]), int(parts[2]), parts[3:]))
    # demangle the names the stacks use
    for frames in [r[3] for r in rows] + [r[2] for r in reservations]:
        for f in frames:
            mod, _, off = f.rpartition('+')
            if mod.lower() == 'openrasa.exe':
                res(int(off, 16))
    res.demangle_used(res.used)
    print('\n'.join(header))
    by_module = defaultdict(lambda: [0, 0])
    by_func = defaultdict(lambda: [0, 0])
    by_obj = defaultdict(lambda: [0, 0])
    by_owner = defaultdict(lambda: [0, 0])
    by_owner_obj = defaultdict(lambda: [0, 0])
    resolved = []
    for b, n, peak, frames in rows:
        if b <= 0:
            continue
        rf = []
        for f in frames:
            mod, _, off = f.rpartition('+')
            if mod.lower() == 'openrasa.exe':
                name, obj = res(int(off, 16))
                rf.append((mod, name, obj))
            else:
                rf.append((mod, f, ''))
        # first frame outside the hook / allocators
        first = None
        for mod, name, obj in rf:
            if mod.lower() == 'openrasa.exe' and (ALLOCATORS.match(name) or obj.startswith('HeapAudit')):
                continue
            first = (mod, name, obj)
            break
        if first is None:
            first = rf[-1] if rf else ('?', '?', '?')
        by_module[first[0]][0] += b; by_module[first[0]][1] += n
        if first[0].lower() == 'openrasa.exe':
            by_func[first[1]][0] += b; by_func[first[1]][1] += n
            by_obj[first[2]][0] += b; by_obj[first[2]][1] += n
            # the owner: the first frame that is neither an allocator nor the standard library (whose templates are folded into
            # whichever object file had them first)
            owner = next((x for x in rf if x[0].lower() == 'openrasa.exe' and not ALLOCATORS.match(x[1]) and not x[2].startswith('HeapAudit')
                          and not x[1].startswith('std::') and not re.match(r'^[\w ]*(std::|__)', x[1])
                          and not x[1].startswith('`')), None)
            key = owner[1] if owner else '(no OpenRasa frame: ' + first[2] + ')'
            by_owner[key][0] += b; by_owner[key][1] += n
            okey = owner[2] if owner else first[2]
            by_owner_obj[okey][0] += b; by_owner_obj[okey][1] += n
        else:
            key = '(' + first[0] + ')'
            by_owner[key][0] += b; by_owner[key][1] += n
            by_owner_obj[key][0] += b; by_owner_obj[key][1] += n
        resolved.append((b, n, rf, first))

    def table(title, d, limit=40):
        tot = sum(v[0] for v in d.values())
        print('\n== %s (%.1f MB)' % (title, tot / 1048576))
        for k, (b, n) in sorted(d.items(), key=lambda kv: -kv[1][0])[:limit]:
            print('%8.1f MB %9d  %s' % (b / 1048576, n, short(k)))

    table('by calling module', by_module, 20)
    table('exe: by object file of the first frame outside the allocators', by_obj, 40)
    table('exe: by the first frame outside the allocators', by_func, 50)
    table('by the object file of the first frame in OpenRasa\'s own code', by_owner_obj, 40)
    table('by the first frame in OpenRasa\'s own code', by_owner, 60)
    if reservations:
        print('\n== address space reservations of 1 MB or more (%.1f MB)' % (sum(r[0] for r in reservations) / 1048576))
        for size, base, frames in sorted(reservations, key=lambda r: -r[0]):
            where = []
            for f in frames:
                mod, _, off = f.rpartition('+')
                if mod.lower() == 'openrasa.exe':
                    name, obj = res(int(off, 16))
                    if obj.startswith('HeapAudit'):
                        continue
                    where.append(short(name, 60))
                else:
                    where.append(mod)
                if len(where) >= 6:
                    break
            print('%8.1f MB at %s  %s' % (size / 1048576, base, ' <- '.join(where)))
    if nstacks:
        print('\n== largest stacks')
        shown = 0
        for b, n, rf, first in sorted(resolved, key=lambda r: -r[0]):
            names = [x[1] for x in rf]
            if owner_filter and not any(owner_filter in x for x in names):
                continue
            print('%8.1f MB %8d' % (b / 1048576, n))
            for mod, name, obj in rf:
                if mod.lower() == 'openrasa.exe' and obj.startswith('HeapAudit'):
                    continue
                print('            %s  [%s]' % (short(name, 140), obj or mod))
            shown += 1
            if shown >= nstacks:
                break


if __name__ == '__main__':
    main()

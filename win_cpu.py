import ctypes as ct
import struct

kernel = ct.WinDLL("kernel32", use_last_error=True)
mask_type = ct.c_size_t
process = ct.c_void_p(-1)

def current_mask():
    allowed, system = mask_type(), mask_type()
    if not kernel.GetProcessAffinityMask(process, ct.byref(allowed), ct.byref(system)):
        raise ct.WinError(ct.get_last_error())
    return allowed.value

def topology():
    if ct.sizeof(mask_type) != 8 or kernel.GetActiveProcessorGroupCount() != 1:
        raise RuntimeError("Requires 64-bit Windows with one processor group")
    size = ct.c_ulong()
    query = kernel.GetLogicalProcessorInformation
    query(None, ct.byref(size))
    buf = ct.create_string_buffer(size.value)
    if not query(buf, ct.byref(size)):
        raise ct.WinError(ct.get_last_error())
    allowed = current_mask()
    groups = []
    for mask, relation, level, assoc, line, capacity, kind in struct.iter_unpack('<QI4xBBHII4x', buf.raw):
        ids = [i for i in range(64) if mask & allowed & (1 << i)]
        if relation == 0 and ids:
            groups.append(ids)
        if relation == 2 and kind in (0,1):
            print('Cache L',level,capacity//1024,'KiB',ids)
    groups.sort()
    topology.groups=groups
    print('Core groups:',groups, flush=True)
    cores = [g[0] for g in groups]
    return cores, cores + [i for g in groups for i in g[1:]], True

def set_mask(mask):
    if not kernel.SetProcessAffinityMask(process, mask_type(mask)) or current_mask() != mask:
        raise ct.WinError(ct.get_last_error())

def symmetric_smt2():
    return all(len(g)==2 for g in topology.groups)

def peak(proc):
    counters=(mask_type*16)()
    if not kernel.K32GetProcessMemoryInfo(ct.c_void_p(int(proc._handle)),ct.byref(counters),80):
        raise ct.WinError(ct.get_last_error())
    return counters[1]

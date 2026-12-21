#!/usr/bin/env python3
"""Cross-verify struct field offsets & PluginInterface vtable across all hdtsmp64.dll variants in an FSMP FOMOD zip."""
import ctypes
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
from ctypes import wintypes

DEFAULT_DUMPBIN = os.environ.get("DUMPBIN") or shutil.which("dumpbin") or "dumpbin.exe"


class SYMBOL_INFOW(ctypes.Structure):
    _fields_ = [
        ("SizeOfStruct", wintypes.ULONG),
        ("TypeIndex", wintypes.ULONG),
        ("Reserved", ctypes.c_uint64 * 2),
        ("Index", wintypes.ULONG),
        ("Size", wintypes.ULONG),
        ("ModBase", ctypes.c_uint64),
        ("Flags", wintypes.ULONG),
        ("Value", ctypes.c_uint64),
        ("Address", ctypes.c_uint64),
        ("Register", wintypes.ULONG),
        ("Scope", wintypes.ULONG),
        ("Tag", wintypes.ULONG),
        ("NameLen", wintypes.ULONG),
        ("MaxNameLen", wintypes.ULONG),
        ("Name", wintypes.WCHAR * 1024),
    ]


def load_syms(dll_path: str):
    dbg = ctypes.WinDLL("dbghelp.dll")
    hp = ctypes.c_void_p(0x30001 + (abs(hash(dll_path)) % 10000))
    dbg.SymSetOptions(0x00000002 | 0x00000004)
    dbg.SymInitialize(hp, os.path.dirname(os.path.abspath(dll_path)).encode("mbcs", "ignore"), False)
    dbg.SymLoadModuleExW.argtypes = [
        wintypes.HANDLE, wintypes.HANDLE, wintypes.LPCWSTR, wintypes.LPCWSTR,
        ctypes.c_uint64, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD,
    ]
    dbg.SymLoadModuleExW.restype = ctypes.c_uint64
    base = dbg.SymLoadModuleExW(hp, None, dll_path, None, 0x10000000, 0, None, 0)
    syms = {}
    cb_type = ctypes.WINFUNCTYPE(wintypes.BOOL, ctypes.POINTER(SYMBOL_INFOW), wintypes.ULONG, ctypes.c_void_p)

    def cb(psi, sz, ctx):
        rva = psi.contents.Address - base
        nm = psi.contents.Name
        if nm not in syms or psi.contents.Size > syms[nm][1]:
            syms[nm] = (rva, psi.contents.Size)
        return True

    dbg.SymEnumSymbolsW.argtypes = [wintypes.HANDLE, ctypes.c_uint64, wintypes.LPCWSTR, cb_type, ctypes.c_void_p]
    dbg.SymEnumSymbolsW(hp, base, "*", cb_type(cb), None)
    dbg.SymCleanup(hp)
    return syms


def pe_info(dll_path: str):
    data = open(dll_path, "rb").read()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    nsec = struct.unpack_from("<H", data, pe + 6)[0]
    opt_sz = struct.unpack_from("<H", data, pe + 20)[0]
    img_base = struct.unpack_from("<Q", data, pe + 24 + 24)[0]
    secs = [struct.unpack_from("<IIII", data, pe + 24 + opt_sz + i * 40 + 8) for i in range(nsec)]

    def r2o(rva):
        for vs, vr, rs, rp in secs:
            if vr <= rva < vr + max(vs, rs):
                return rp + (rva - vr)
        raise ValueError(hex(rva))

    return data, img_base, r2o


def disasm(dumpbin: str, dll_path: str, img_base: int, rva: int, sz: int) -> str:
    return subprocess.check_output(
        [dumpbin, "/DISASM", f"/RANGE:{img_base + rva:#x},{img_base + rva + sz:#x}", dll_path],
        text=True, errors="replace",
    )


def verify_one(name: str, dll_path: str, dumpbin: str) -> bool:
    data, img_base, r2o = pe_info(dll_path)
    syms = load_syms(dll_path)
    ok = True

    def chk(label: str, cond: bool, detail: str = ""):
        nonlocal ok
        if not cond:
            ok = False
            print(f"    [FAIL] {label}: {detail}")

    # 1. VersionInfo
    grva, _ = syms["hdt::g_pluginInterface"]
    vi = struct.unpack_from("<6i", data, r2o(grva + 8))
    chk("VersionInfo==(2,0,0,3,24,0)", vi == (2, 0, 0, 3, 24, 0), f"got {vi}")

    # 2. PluginInterfaceImpl vtable
    vtrva, _ = syms["hdt::PluginInterfaceImpl::`vftable'"]
    vt1 = struct.unpack_from("<Q", data, r2o(vtrva + 8))[0] - img_base
    vt2 = struct.unpack_from("<Q", data, r2o(vtrva + 16))[0] - img_base
    vt3 = struct.unpack_from("<Q", data, r2o(vtrva + 24))[0] - img_base
    d_vt1 = disasm(dumpbin, dll_path, img_base, vt1, 16)
    d_vt2 = disasm(dumpbin, dll_path, img_base, vt2, 24)
    d_vt3 = disasm(dumpbin, dll_path, img_base, vt3, 24)
    chk("vt[1] getVersionInfo +8", "+8]" in d_vt1, d_vt1.strip().splitlines()[-1] if d_vt1 else "")
    chk("vt[2] addListener(Post) +78h", "rcx,78h" in d_vt2, d_vt2)
    chk("vt[3] addListener(Pre) +20h", "rcx,20h" in d_vt3, d_vt3)

    # 3. SkinnedMeshBone ctor (+18h name, +30h m_rig, +150h userObjectPtr)
    r, s = syms["hdt::SkinnedMeshBone::SkinnedMeshBone"]
    d = disasm(dumpbin, dll_path, img_base, r, s)
    chk("SkinnedMeshBone +18h", "+18h]" in d)
    chk("SkinnedMeshBone +30h", "+30h]" in d)
    chk("SkinnedMeshBone +150h", "50 01 00 00" in d or "+150h]" in d)

    # 4. SkyrimBone ctor (+418h node, +420h skeleton)
    r, s = syms["hdt::SkyrimBone::SkyrimBone"]
    d = disasm(dumpbin, dll_path, img_base, r, s)
    chk("SkyrimBone +418h", "+418h]" in d)
    chk("SkyrimBone +420h", "+420h]" in d)

    # 5. SkinnedMeshWorld::applyGravity (+28h gravityFactor, +E8h colFlags)
    r, s = syms["hdt::SkinnedMeshWorld::applyGravity"]
    d = disasm(dumpbin, dll_path, img_base, r, s)
    chk("applyGravity +28h", "+28h]" in d)
    chk("applyGravity +E8h", "+0E8h]" in d)

    # 6. btRigidBody::setupRigidBody (+118h internalType=2, +240h/+244h damping)
    r, s = syms["btRigidBody::setupRigidBody"]
    d = disasm(dumpbin, dll_path, img_base, r, min(s, 300))
    chk("setupRigidBody +118h", "+118h],2" in d)
    chk("setupRigidBody +240h", "+240h]" in d)
    chk("setupRigidBody +244h", "+244h]" in d)

    # 7. btRigidBody::addConstraintRef (+274h size, +280h data)
    r, s = syms["btRigidBody::addConstraintRef"]
    d = disasm(dumpbin, dll_path, img_base, r, 80)
    chk("addConstraintRef +274h", "+274h]" in d)
    chk("addConstraintRef +280h", "+280h]" in d)

    # 8. btTypedConstraint ctor (+8 type, +28h rbA, +30h rbB)
    r, s = syms["btTypedConstraint::btTypedConstraint"]
    d = disasm(dumpbin, dll_path, img_base, r, 96)
    chk("btTypedConstraint +8", "+8]," in d)
    chk("btTypedConstraint +28h", "+28h]," in d)
    chk("btTypedConstraint +30h", "+30h]," in d)

    # 9. btGeneric6DofSpring2Constraint
    for fn, needles in [
        ("btGeneric6DofSpring2Constraint::btGeneric6DofSpring2Constraint", ["+310h]", "edx,0Ch"]),
        ("btGeneric6DofSpring2Constraint::setStiffness", ["+3A0h]", "+4A4h]"]),
        ("btGeneric6DofSpring2Constraint::setDamping", ["+3C0h]", "+4ACh]"]),
        ("btGeneric6DofSpring2Constraint::setEquilibriumPoint", ["+3E0h]", "+394h]"]),
        ("btGeneric6DofSpring2Constraint::enableSpring", ["+386h]", "+380h]"]),
        ("btGeneric6DofSpring2Constraint::testAngularLimitMotor", ["+470h]", "+474h]"]),
    ]:
        r, s = syms[fn]
        d = disasm(dumpbin, dll_path, img_base, r, min(s, 140))
        for nd in needles:
            chk(f"{fn} {nd}", nd in d)

    print(f"  [{'PASS' if ok else 'FAIL'}] {name} (vi={vi[:3]}/{vi[3:]})")
    return ok


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    if len(sys.argv) < 2:
        sys.exit("Usage: python verify_fsmp_variants.py <path/to/FSMP.zip> [path/to/dumpbin.exe]")
    zip_path = sys.argv[1]
    dumpbin = sys.argv[2] if len(sys.argv) > 2 else DEFAULT_DUMPBIN
    if not os.path.isfile(dumpbin) and not shutil.which(dumpbin):
        sys.exit("dumpbin.exe not found; run from a VS Developer Command Prompt, pass its path, or set DUMPBIN")
    tmp = tempfile.mkdtemp(prefix="fsmp_vfy_")
    all_ok = True
    try:
        with zipfile.ZipFile(zip_path) as zf:
            dlls = sorted(n for n in zf.namelist() if n.lower().endswith("hdtsmp64.dll"))
            for i, dname in enumerate(dlls):
                pname = dname[:-4] + ".pdb"
                sub = os.path.join(tmp, f"v{i}")
                os.makedirs(sub)
                dp = os.path.join(sub, "hdtsmp64.dll")
                pp = os.path.join(sub, "hdtsmp64.pdb")
                open(dp, "wb").write(zf.read(dname))
                open(pp, "wb").write(zf.read(pname))
                if not verify_one(os.path.dirname(os.path.dirname(os.path.dirname(dname))), dp, dumpbin):
                    all_ok = False
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    print("ALL VARIANTS VERIFIED:", all_ok)
    sys.exit(0 if all_ok else 1)


if __name__ == "__main__":
    main()

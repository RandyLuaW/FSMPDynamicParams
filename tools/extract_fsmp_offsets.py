#!/usr/bin/env python3
"""Inspect hdtsmp64.dll + sibling PDB and extract/verify JSON offset profiles for FSMPDynamicParams.

Usage:
  # Single DLL + sibling PDB -> JSON
  python extract_fsmp_offsets.py --dll path/to/hdtsmp64.dll --variant avx512 --emit-json out.json

  # Batch extract all variants inside an official FSMP FOMOD zip
  python extract_fsmp_offsets.py --batch-zip "FSMP 4.1.1.zip" --out-dir dist/SKSE/Plugins/FSMPDynamicParams/offsets
"""
import argparse
import ctypes
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
from ctypes import wintypes

DEFAULT_DLL = ""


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


class PEImage:
    def __init__(self, path: str):
        self.path = path
        self.data = open(path, "rb").read()
        self.sha256 = hashlib.sha256(self.data).hexdigest()
        pe = struct.unpack_from("<I", self.data, 0x3C)[0]
        nsec = struct.unpack_from("<H", self.data, pe + 6)[0]
        opt_sz = struct.unpack_from("<H", self.data, pe + 20)[0]
        opt_off = pe + 24
        self.image_base = struct.unpack_from("<Q", self.data, opt_off + 24)[0]
        self.secs = []
        for i in range(nsec):
            o = opt_off + opt_sz + i * 40
            vsz, vrva, rsz, rptr = struct.unpack_from("<IIII", self.data, o + 8)
            self.secs.append((vrva, max(vsz, rsz), rptr))

    def rva_to_off(self, rva: int) -> int:
        for vrva, sz, rptr in self.secs:
            if vrva <= rva < vrva + sz:
                return rptr + (rva - vrva)
        raise ValueError(f"RVA {rva:#x} not in any section")

    def read_u64(self, rva: int) -> int:
        return struct.unpack_from("<Q", self.data, self.rva_to_off(rva))[0]

    def read_bytes(self, rva: int, n: int) -> bytes:
        o = self.rva_to_off(rva)
        return self.data[o : o + n]


def load_symbols(dll_path: str):
    dbg = ctypes.WinDLL("dbghelp.dll")
    hp = ctypes.c_void_p(0x20001 + (abs(hash(dll_path)) % 10000))
    dbg.SymSetOptions(0x00000002 | 0x00000004)  # UNDNAME | DEFERRED_LOADS
    if not dbg.SymInitialize(hp, os.path.dirname(os.path.abspath(dll_path)).encode("mbcs", "ignore"), False):
        raise RuntimeError("SymInitialize failed")
    dbg.SymLoadModuleExW.argtypes = [
        wintypes.HANDLE, wintypes.HANDLE, wintypes.LPCWSTR, wintypes.LPCWSTR,
        ctypes.c_uint64, wintypes.DWORD, ctypes.c_void_p, wintypes.DWORD,
    ]
    dbg.SymLoadModuleExW.restype = ctypes.c_uint64
    base = dbg.SymLoadModuleExW(hp, None, dll_path, None, 0x10000000, 0, None, 0)
    if not base:
        dbg.SymCleanup(hp)
        raise RuntimeError(f"SymLoadModuleExW failed for {dll_path}")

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


def hex_str(v: int) -> str:
    return f"0x{v:X}"


def detect_variant_from_path(path: str) -> str:
    low = path.lower().replace("\\", "/")
    for tag in ("avx512", "avx2", "avx", "noavx", "cuda", "non-avx"):
        if tag in low:
            return tag.replace("non-avx", "noavx")
    if "vs2022-windows/" in low or "windows-x64/" in low:
        return "noavx"
    return "unknown"


def decode_skse_version(pv: int) -> str:
    major = (pv >> 24) & 0xFF
    minor = (pv >> 16) & 0xFF
    patch = (pv >> 4) & 0xFFF
    sub = pv & 0xF
    return f"{major}.{minor}.{patch}.{sub}"


def extract_profile(dll_path: str, variant_override: str = "") -> dict:
    pe = PEImage(dll_path)
    syms = load_symbols(dll_path)

    required = [
        "SKSEPlugin_Version",
        "hdt::SkyrimBone::`vftable'",
        "btRigidBody::`vftable'",
        "hdt::PluginInterfaceImpl::onPostPostLoad",
        "hdt::SkinnedMeshBone::SkinnedMeshBone",
        "hdt::SkyrimBone::SkyrimBone",
        "hdt::SkinnedMeshWorld::applyGravity",
        "btRigidBody::addConstraintRef",
        "btGeneric6DofSpring2Constraint::setStiffness",
        "btGeneric6DofSpring2Constraint::setDamping",
        "btGeneric6DofSpring2Constraint::setEquilibriumPoint",
        "btGeneric6DofSpring2Constraint::enableSpring",
    ]
    missing = [k for k in required if k not in syms]
    if missing:
        raise RuntimeError(f"Missing required PDB symbols (is sibling .pdb present?): {missing}")

    vrva, _ = syms["SKSEPlugin_Version"]
    vb = pe.read_bytes(vrva, 48)
    _, pv = struct.unpack_from("<II", vb, 0)
    fsmp_ver = decode_skse_version(pv)
    short_ver = ".".join(fsmp_ver.split(".")[:3])

    variant = variant_override or detect_variant_from_path(dll_path)
    if variant == "unknown":
        # Inspect CodeView PDB path (e.g. "vs2022-windows-avx512") or banner "(avx512)".
        m = re.search(rb"(?:windows-|\()(avx512|avx2|noavx|non-avx|cuda|avx)(?:\\|/|\)|[^a-z0-9]|$)", pe.data, re.IGNORECASE)
        if m:
            variant = m.group(1).decode("ascii").lower().replace("non-avx", "noavx")

    # Check VersionInfo from hdt::g_pluginInterface + 0x08 if present
    iface_major, bullet_major, bullet_minor = 2, 3, 24
    if "hdt::g_pluginInterface" in syms:
        grva, _ = syms["hdt::g_pluginInterface"]
        try:
            vi = struct.unpack_from("<6i", pe.read_bytes(grva + 8, 24), 0)
            if 1 <= vi[0] <= 10 and 2 <= vi[3] <= 5:
                iface_major, bullet_major, bullet_minor = vi[0], vi[3], vi[4]
        except Exception:
            pass

    rva_bone_vt = syms["hdt::SkyrimBone::`vftable'"][0]
    rva_rb_vt = syms["btRigidBody::`vftable'"][0]

    return {
        "label": f"FSMP {short_ver} ({variant})",
        "fsmpVersion": fsmp_ver,
        "variant": variant,
        "sha256": pe.sha256,
        "expectedIfaceMajor": iface_major,
        "expectedBulletMajor": bullet_major,
        "expectedBulletMinor": bullet_minor,
        "rvaSkyrimBoneVftable": hex_str(rva_bone_vt),
        "rvaRigidBodyVftable": hex_str(rva_rb_vt),
        "offColFlags": "0xE8",
        "offColActivationState": "0xF8",
        "offColInternalType": "0x118",
        "offColUserObjectPtr": "0x120",
        "offRbLinearDamping": "0x240",
        "offRbAngularDamping": "0x244",
        "offRbConstraintRefsSize": "0x274",
        "offRbConstraintRefsData": "0x280",
        "offBoneName": "0x18",
        "offBoneGravityFactor": "0x28",
        "offBoneRigidBody": "0x30",
        "offSkyrimBoneNode": "0x418",
        "offSkyrimBoneSkeleton": "0x420",
        "offCstObjectType": "0x08",
        "offCstRbA": "0x28",
        "offCstRbB": "0x30",
        "offLinLowerLimit": "0x310",
        "offLinUpperLimit": "0x320",
        "offLinEnableSpring": "0x386",
        "offLinStiffness": "0x3A0",
        "offLinDamping": "0x3C0",
        "offLinEquilibrium": "0x3E0",
        "offAngLimitsBase": "0x470",
        "offAngLimitsStride": "0x60",
        "offAngLoLimit": "0x00",
        "offAngHiLimit": "0x04",
        "offAngEnableSpring": "0x30",
        "offAngStiffness": "0x34",
        "offAngDamping": "0x3C",
        "offAngEquilibrium": "0x44",
    }


def batch_zip(zip_path: str, out_dir: str):
    os.makedirs(out_dir, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix="fsmp_extract_")
    try:
        with zipfile.ZipFile(zip_path) as zf:
            names = zf.namelist()
            dlls = [n for n in names if n.lower().endswith("hdtsmp64.dll")]
            print(f"Found {len(dlls)} hdtsmp64.dll entries in {zip_path}")
            seen_sha = set()
            for idx, dname in enumerate(sorted(dlls)):
                pname = dname[:-4] + ".pdb"
                if pname not in names:
                    # Case-insensitive fallback
                    hits = [n for n in names if n.lower() == pname.lower()]
                    pname = hits[0] if hits else None
                if not pname:
                    print(f"  [SKIP] {dname}: no matching .pdb")
                    continue
                sub = os.path.join(tmp, f"v{idx}")
                os.makedirs(sub, exist_ok=True)
                dpath = os.path.join(sub, "hdtsmp64.dll")
                ppath = os.path.join(sub, "hdtsmp64.pdb")
                open(dpath, "wb").write(zf.read(dname))
                open(ppath, "wb").write(zf.read(pname))
                variant = detect_variant_from_path(dname)
                try:
                    prof = extract_profile(dpath, variant_override=variant)
                    if prof["sha256"] in seen_sha:
                        print(f"  [DUP]  {dname} (sha256={prof['sha256'][:12]})")
                        continue
                    seen_sha.add(prof["sha256"])
                    short_ver = ".".join(prof["fsmpVersion"].split(".")[:3])
                    safe_var = re.sub(r"[^a-zA-Z0-9_-]+", "_", prof["variant"])
                    out_file = os.path.join(out_dir, f"fsmp_{short_ver}_{safe_var}_{prof['sha256'][:8]}.json")
                    open(out_file, "w", encoding="utf-8").write(json.dumps(prof, indent=2) + "\n")
                    print(f"  [OK]   {dname} -> {os.path.basename(out_file)} (boneVt={prof['rvaSkyrimBoneVftable']}, rbVt={prof['rvaRigidBodyVftable']})")
                except Exception as e:
                    print(f"  [ERR]  {dname}: {e}")
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    ap = argparse.ArgumentParser()
    ap.add_argument("--dll", default=DEFAULT_DLL)
    ap.add_argument("--variant", default="")
    ap.add_argument("--emit-json", default="")
    ap.add_argument("--batch-zip", default="")
    ap.add_argument("--out-dir", default="")
    args = ap.parse_args()

    if args.batch_zip:
        if not args.out_dir:
            ap.error("--batch-zip requires --out-dir")
        batch_zip(args.batch_zip, args.out_dir)
        return

    if not args.dll:
        ap.error("provide --dll <path/to/hdtsmp64.dll> or --batch-zip <path/to/FSMP.zip> --out-dir <dir>")
    prof = extract_profile(args.dll, variant_override=args.variant)
    text = json.dumps(prof, indent=2) + "\n"
    if args.emit_json:
        os.makedirs(os.path.dirname(os.path.abspath(args.emit_json)), exist_ok=True)
        open(args.emit_json, "w", encoding="utf-8").write(text)
        print(f"Wrote {args.emit_json}")
    print(text)


if __name__ == "__main__":
    main()

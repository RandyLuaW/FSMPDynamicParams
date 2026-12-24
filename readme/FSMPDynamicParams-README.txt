FSMPDynamicParams 1.2.0
=======================

Runtime bone & constraint parameter modifier for Faster HDT-SMP (FSMP) 3.0.6+
(4.1.1 recommended). Modifies physics parameters in place during hdt::PreStepEvent
without reloading XML files or resetting skeletons (eliminating reload jitter
and T-pose flashes).

Requirements
------------
- Skyrim SE 1.5.97, AE 1.6.x, AE 1.7.x, or Skyrim VR 1.4.15.0 (choose matching
  build in FOMOD)
- SKSE64 matching your game version (or SKSEVR 0.2.0.12+ for Skyrim VR)
- Address Library for SKSE Plugins (or VR Address Library for SKSEVR providing
  Data\SKSE\Plugins\version-1-4-15-0.csv for Skyrim VR)
- Faster HDT-SMP (FSMP) 3.0.6 or newer (4.1.1 recommended; official noavx / avx /
  avx2 / avx512, or compatible forks such as FSMP Discontinuity Guard).
  Versions prior to 3.0.6 (e.g. 3.0.0 / 3.0.2 / 3.0.4) are NOT supported.
- Optional: SKSE Menu Framework 3 (for the in-game debug panel; runs headless
  without it)

Runtime Verification Status
---------------------------
- SE 1.5.97 (SE 1.5.97 + AE 1.6.x build):
  * VERIFIED in-game on official FSMP 4.1.1 avx512 (exact SHA-256, v1.0.0).
  * VERIFIED in-game on FSMP Discontinuity Guard 4.1.1 avx512 via the read-only
    RTTI closed-loop fallback path (v1.1.0).
- AE 1.6.x: EXPERIMENTAL — NOT verified in-game yet.
- AE 1.7.x (format 5 build): EXPERIMENTAL — NOT verified in-game yet.
- Skyrim VR 1.4.15.0 (VR-only build): EXPERIMENTAL — NOT verified in-game yet.
  Built with CommonLibSSE-NG (ENABLE_SKYRIM_VR=ON) plus the NiAVObject::userData
  VR offset fix (0x100 -> 0x110).
- Native Papyrus API (v1.2.0, Scripts\FSMPDynamicParams.pex): EXPERIMENTAL —
  NOT verified in-game yet (31 Global Native functions compiled cleanly with 0
  errors/warnings; registers automatically across SE, AE, and VR without extra
  Papyrus extenders; hardened for OpenPapyrus / OpenPapyrus VR same-frame
  back-to-back calls, with GetLastSnapshotSeq() and 64-anchor array cap).
- Other bundled profiles (official noavx / avx / avx2, Discontinuity Guard
  avx / avx2 / avx512 exact JSON): cross-verified offline against PDBs and
  relocated DLLs; not individually tested in-game.

FSMP Version Compatibility
--------------------------
- Supported (exact SHA-256 JSON bundled):
  * Official FSMP 4.1.1 (noavx / avx / avx2 / avx512) — recommended.
  * FSMP Discontinuity Guard 4.1.1 (avx / avx2 / avx512).
- Supported via read-only RTTI fallback (v1.1.0+):
  * Official FSMP 3.0.6 - 4.0.1 (3.0.6, 3.1.0, 3.3.0, and 4.0.1 — 16 DLLs —
    cross-verified offline against PDBs with matching offsets; not individually
    tested in-game).
  * Other 3.0.6+ forks / custom builds that keep PluginInterface 2.x,
    Bullet 3.24.x, unchanged SkyrimBone/Bullet struct layout, and MSVC RTTI.
- NOT supported:
  * FSMP versions prior to 3.0.6 (3.0.0, 3.0.2, 3.0.4 and older). In 3.0.0-3.0.4,
    SkyrimBone m_node/m_skeleton offsets are shifted by +0x40 (+0x458/+0x460 vs
    +0x418/+0x420). Please upgrade FSMP to 3.0.6 or newer (4.1.1 recommended).
- Unverified:
  * FSMP 4.2.0-beta or future major releases are not targeted yet.

In-Game Menu (Optional)
-----------------------
With SKSE Menu Framework 3 installed, open "FSMP Dynamic Params":
1. Probe & Inspector — inspect FSMP handshake, skeletons, bones, and D6Spring2
   constraints; click Edit to send an entry to Live Tweaker.
2. Live Tweaker      — modify individual bones or constraints for any actor.
3. Anchor Presets    — load 2-4 SMP XML anchor files and smoothly blend them.

Note: While the SMF menu is open, game physics may be paused. Close the menu
briefly after requesting a snapshot or restore so FSMP can step.

Log File
--------
- SE / AE: Documents\My Games\Skyrim Special Edition\SKSE\FSMPDynamicParams.log
- VR:      Documents\My Games\Skyrim VR\SKSE\FSMPDynamicParams.log

When reporting issues on AE 1.6.x / 1.7.x, Skyrim VR 1.4.15, or unsupported
FSMP versions, please include the first 15 lines of this log (and any lines
mentioning "address library", "format", "sha256", "diag", "rtti", or "papyrus").

Safety & Optional Config
------------------------
1. Exact SHA-256 profiles under Data\SKSE\Plugins\FSMPDynamicParams\offsets\
   are always matched first (includes 4 official FSMP 4.1.1 variants + 3 FSMP
   Discontinuity Guard 4.1.1 variants).
2. For unknown/custom hdtsmp64.dll builds, v1.1.0+ checks interface/Bullet
   version (2.x / 3.24.x), resolves MSVC RTTI vftables dynamically, and runs a
   strictly read-only closed-loop SEH-guarded self-check in PreStepEvent before
   enabling writes. Any invariant violation permanently disables writes.
3. Optional INI (not required): Data\SKSE\Plugins\FSMPDynamicParams.ini
     [General]
     bAllowVerifiedFallback=true
     iMinFallbackBones=6
     iMinFallbackConstraints=2
   Set bAllowVerifiedFallback=false to enforce strict SHA-256 whitelist mode.

Licenses
--------
FSMPDynamicParams is open-source software licensed under the GNU General Public
License v3.0 (GPL-3.0-only). See the bundled licenses\FSMPDynamicParams\ folder
for the full LICENSE, NOTICE, and third-party license texts.

--------------------------------------------------------------------------------
简要中文说明
--------------------------------------------------------------------------------
- 本插件为 Faster HDT-SMP (FSMP) 3.0.6+（推荐 4.1.1）的独立附属运行期调参层，
  不替换 hdtsmp64.dll。
- 在安装向导（FOMOD）中选择对应游戏版本：
  * SE 1.5.97 / AE 1.6.x（推荐默认项）：SE 1.5.97 核心后端已实机验收，AE 1.6.x
    与 v1.2.0 新增 Papyrus 绑定均为实验性、未实机验证。
  * Skyrim VR 1.4.15（实验性、未实机验证）：独立 VR-only 构建，含 CommonLibSSE-NG
    的 NiAVObject::userData 偏移修复（0x100 -> 0x110），需配合 SKSEVR 0.2.0.12+
    与 VR Address Library（Data\SKSE\Plugins\version-1-4-15-0.csv）。
  * AE 1.7.x（实验性、未实机验证）：Address Library format 5 构建。
  * SE 1.5.97 Only（回退）：独立 SE-only 构建。
  （注：DLL 内置 VR/非 VR 运行时误装拦截，装错版本会直接提示重新选择 FOMOD 项。）
- 原生 Papyrus API 与 OpenPapyrus 兼容（v1.2.0，实验性、未实机验证）：
  * 随包附带 Scripts\FSMPDynamicParams.pex 与 Source\Scripts\FSMPDynamicParams.psc，
    跨 SE / AE / VR 自动注册 31 个无状态 Global Native 函数（无需额外 Papyrus 扩展，
    也不向存档写入数据）。
  * 已针对 OpenPapyrus / OpenPapyrus VR 单帧 Update 窗口背靠背调用加固：合并恢复与
    写入锁并预拆离原值映射（消除同帧恢复+新覆盖 1 帧回弹与原值丢失）、锚点数组上限
    64、新增 GetLastSnapshotSeq() 供快照安全轮询，并在 kPostLoad 记录检测到的
    OpenPapyrus[VR].dll 版本。
- 日志路径：
  * SE / AE：Documents\My Games\Skyrim Special Edition\SKSE\FSMPDynamicParams.log
  * VR：     Documents\My Games\Skyrim VR\SKSE\FSMPDynamicParams.log
- 已内置 7 份经 PDB 交叉校验的精确偏移表（官方 FSMP 4.1.1 的 noavx / avx / avx2 /
  avx512 共 4 份 + FSMP Discontinuity Guard 4.1.1 的 avx / avx2 / avx512 共 3 份）。
- FSMP 版本兼容说明：
  * 推荐官方 FSMP 4.1.1（或 FSMP Discontinuity Guard 4.1.1 等兼容分支）。
  * 官方 3.0.6 - 4.0.1 可通过 v1.1.0 只读 RTTI 闭环回退自动适配（已离线核验 3.0.6 /
    3.1.0 / 3.3.0 / 4.0.1 共 16 份 DLL，与 4.1.1 偏移一致，但未逐一实机测试）。
  * 不兼容 3.0.6 以前版本（如 3.0.0 / 3.0.2 / 3.0.4）：其 SkyrimBone 偏移整体大
    +0x40，无计划补齐旧版适配；请升级 FSMP 至 3.0.6 及以上（推荐 4.1.1）。
  * 4.2.0-beta 及未来新版暂未跟进验证。
- 对于未命中精确 SHA-256 的兼容 3.0.6+ 第三方/自编译分支，v1.1.0 会在校验接口/Bullet
  版本（2.x / 3.24.x）后，通过 MSVC RTTI 动态解析虚表并在 PreStepEvent 挂载受 SEH
  保护的只读闭环探针；仅在骨骼/约束双向闭环与参数不变量全部通过且零反例后才开启写入，
  否则永久停用，绝不盲写内存。
- 可选配置：Data\SKSE\Plugins\FSMPDynamicParams.ini（不创建则默认开启安全回退；
  设置 [General] bAllowVerifiedFallback=false 可强制仅允许精确 SHA-256 白名单）。
- 若安装了 SKSE Menu Framework 3，可在游戏内打开 "FSMP Dynamic Params" 三页调试面板；
  未安装时自动无头运行，供外部插件通过 C-API（IFsmpDynamicParams.h）或 Papyrus 脚本
  （FSMPDynamicParams.psc）调用。
- 本项目基于 GNU General Public License v3.0（GPL-3.0-only）协议开源，完整许可文本见
  压缩包内 licenses\FSMPDynamicParams\ 目录。

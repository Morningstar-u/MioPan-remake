import re
from pathlib import Path

def patch_regex(rel, patterns, add_stdint=False):
    p = Path(rel)
    if not p.exists():
        print(f"SKIP (not found): {rel}")
        return
    s = p.read_text(encoding="utf-8")
    total = 0
    for pat, rep in patterns:
        s, n = re.subn(pat, rep, s)
        total += n
    if add_stdint and "stdint.h" not in s and "cstdint" not in s:
        s = "#include <stdint.h>\n" + s
    p.write_text(s, encoding="utf-8")
    print(f"OK {rel}: {total} replacements")

patch_regex("zero_rom/zero2np/src/graphics/graph3d/g3dDebug.c", [
    (r"\(int\)\(pVC \+ 1\)", "(int)(uintptr_t)(pVC + 1)"),
    (r"\(int\)piNext\b", "(int)(uintptr_t)piNext"),
    (r"\(int\)piCur\b", "(int)(uintptr_t)piCur"),
    (r"\(int\)pDmaPacket\b", "(int)(uintptr_t)pDmaPacket"),
    (r"\(int\)pSendData\b", "(int)(uintptr_t)pSendData"),
    (r"\(u_int\)packet\.pBase\b", "(u_int)(uintptr_t)packet.pBase"),
    (r"(sceVif1PkInit\([^\n]*?)\(u_int\)\s*(?!\(uintptr_t\))", r"\1(u_int)(uintptr_t)"),
], add_stdint=True)
patch_regex("zero_rom/zero2np/src/graphics/graph3d/g3dGsWrapper.c", [
    (r"\(u_int\)pGT\b", "(u_int)(uintptr_t)pGT"),
    (r"\(int\)sp\b", "(int)(uintptr_t)sp"),
    (r"\(u_int\)sp\b", "(u_int)(uintptr_t)sp"),
    (r"\(u_int\)dstaddr\b", "(u_int)(uintptr_t)dstaddr"),
], add_stdint=True)
patch_regex("zero_rom/zero2np/src/graphics/graph3d/gra3dDma.c", [
    (r"\(unsigned int\)pMSTop\b", "(unsigned int)(uintptr_t)pMSTop"),
    (r"\(unsigned int\)pMS\b", "(unsigned int)(uintptr_t)pMS"),
], add_stdint=True)
patch_regex("zero_rom/zero2np/src/graphics/movie/movie.c", [(r"\(int\)ret\b", "(int)(uintptr_t)ret")], add_stdint=True)
patch_regex("zero_rom/zero2np/src/outgame/mission_ctl.c", [(r"\bstatic\s+(int\s+Mis(?:St|En)Sub(?:Init|LoadWait|Exec|End|Miss|AllClear|AllClearS)\s*\()", r"\1")])
patch_regex("zero_rom/zero2np/src/system/iop/iop.c", [
    (r"(sceSifSetDmaIntr\(&dat,\s*1,\s*)_intr_SifSetDma\b", r"\1(void *)_intr_SifSetDma"),
    (r"(sceSdSetTransIntrHandler\(core,\s*)_intr_SignalTransCore\b", r"\1(void *)_intr_SignalTransCore"),
])
patch_regex("zero_rom/zero2np/src/system/iop/iop_load.c", [(r"(sceSdSetTransIntrHandler\(trans_spu_core,\s*)_intr_SignalTransCore\b", r"\1(void *)_intr_SignalTransCore")])
patch_regex("zero_rom/zero2np/src/system/iop/iop_pcmstream.c", [(r"(sceSdSetTransIntrHandler\(stp->trans_core,\s*)_intr_SignalSema\b", r"\1(void *)_intr_SignalSema")])
patch_regex("zero_rom/zero2np/src/system/iop/iop_snd.c", [
    (r"(sceSdSetTransIntrHandler\(trans_spu_core,\s*)_intr_SignalTransCore\b", r"\1(void *)_intr_SignalTransCore"),
    (r"\(unsigned int\)si->stop_block\b", "(unsigned int)(uintptr_t)si->stop_block"),
    (r"\(int\)si->stop_block\b", "(int)(uintptr_t)si->stop_block"),
], add_stdint=True)
patch_regex("zero_rom/zero2np/src/system/iop/iop_stream.c", [
    (r"(sceSdSetSpu2IntrHandler\()_intr_SignalSemaSPUAdrs\b", r"\1(void *)_intr_SignalSemaSPUAdrs"),
    (r"(sceSdSetTransIntrHandler\(trans_core,\s*)_intr_SignalTransCore\b", r"\1(void *)_intr_SignalTransCore"),
])
patch_regex("zero_rom/zero2np/src/system/playpss/playpss.c", [(r"\(int\)setLoadImageTags\(", "(int)(uintptr_t)setLoadImageTags(")], add_stdint=True)

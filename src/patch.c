#include "patch.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

_Static_assert(sizeof(void *) == 4, "Cricket07CPUGameplay requires a 32-bit process");

enum {
    OFF_HALF_SKIP = 0x126,
    OFF_SCORE_SIGN = 0x131,
    OFF_FIRST_DISPATCH = 0x176,
    OFF_SECOND_THRESHOLD = 0x31e,
    OFF_SCORING_C_LONG = 0x633,
    OFF_SCORING_C_SHORT = 0x64e,
    OFF_SCORING_Q_DIVISOR = 0x692,
    OFF_RUN_DIVISOR = 0x6e5,
    OFF_SCORING_CUTOFF = 0x6f2,
    OFF_SIX_SPLIT = 0x76f,
    OFF_NO_ACCEL = 0x250,
    OFF_ACCEL = 0x2e5,
    OFF_CHASE = 0x30b,
    OFF_SCORING_Q_CONTINUE = 0x6a6,
    OFF_CUTOFF_FAIL = 0x6fc,
    OFF_CUTOFF_PASS = 0x72c,
    OFF_SIX_CONTINUE = 0x790,
    OFF_SCORE_DIFF_CALL = 0x12c,
    RVA_LIVE_GROUNDED_CHASE = 0x153781,
    RVA_LIVE_GROUNDED_FIRST_INNINGS = 0x1537c7,
    RVA_LIVE_LOFTED_CHASE = 0x153f85
};

/* Chase-only FDIVR followed by the phase RunRate load in each live selector. */
static const BYTE live_grounded_chase[] = {0xd8,0x7c,0x24,0x10,0xdb,0x04,0xa9};
static const BYTE live_lofted_chase[] = {0xd8,0x7c,0x24,0x14,0xdb,0x04,0x99};
/* Replace FILD allottedOvers / FDIVR scaledTarget with FILD RunRate[phase].
   Preserve EDX and leave one result on the x87 stack for the native comparison. */
static const BYTE live_first_innings_scaled[] = {0xdb,0x44,0x24,0x1c,0xd8,0x7c,0x24,0x18};
static const BYTE live_first_innings_direct[] = {0x52,0x8b,0x54,0x24,0x28,0xdb,0x04,0xaa,0x5a};
static const int balls_per_over = 6;

static CPU_Config active_config;
static int (__cdecl *score_difference)(void *match);

static void message(CPU_Log log, const char *text) { if (log) log(text); }

static int __cdecl first_innings_decision(void *match) {
    BYTE *m = (BYTE *)match;
    int innings, allotted, completed, balls, runs;
    if (!m || !score_difference) return 0;
    innings = m[0x58c9];
    if (innings != 0) return 0;
    memcpy(&allotted, m + 0x58c4, 2);
    allotted = (int)(int16_t)allotted;
    memcpy(&completed, m + 0x58e4, 2);
    completed = (int)(int16_t)completed;
    memcpy(&balls, m + 0x21214, 2);
    balls &= 0xffff;
    runs = -score_difference(match);
    return CPU_ShouldAccelerateFirst(&active_config, allotted, completed, balls, runs);
}

static int overs_from_match(const BYTE *m){return (int)(int16_t)*(const uint16_t *)(m+0x58c4);}
static int __cdecl scoring_cutoff(BYTE *match,int batting_type, int random_value) {
    return CPU_PassesScoringCutoff(&active_config,overs_from_match(match), batting_type, random_value);
}

static int __cdecl boundary_runs(BYTE *match,int batting_type, int random_percent) {
    return CPU_BoundaryRuns(&active_config,overs_from_match(match), batting_type, random_percent);
}
static int __cdecl accelerated_t(BYTE *match,int t){return CPU_AcceleratedT(&active_config,overs_from_match(match),t);}

static BOOL readable_executable(const BYTE *p, size_t length) {
    uintptr_t at = (uintptr_t)p, end;
    if (!length || length > UINTPTR_MAX - at) return FALSE;
    end = at + length;
    while (at < end) {
        MEMORY_BASIC_INFORMATION m;
        DWORD protection;
        uintptr_t next;
        if (!VirtualQuery((const void *)at, &m, sizeof(m)) || m.State != MEM_COMMIT ||
            (m.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return FALSE;
        protection = m.Protect & 0xffu;
        if (protection != PAGE_EXECUTE && protection != PAGE_EXECUTE_READ &&
            protection != PAGE_EXECUTE_READWRITE && protection != PAGE_EXECUTE_WRITECOPY) return FALSE;
        next = (uintptr_t)m.BaseAddress + m.RegionSize;
        if (next <= at) return FALSE;
        at = next;
    }
    return TRUE;
}

static BOOL inspect_pe(BYTE *base, IMAGE_NT_HEADERS32 **out_pe, IMAGE_SECTION_HEADER **out_text,
                       CPU_Log log) {
    IMAGE_DOS_HEADER *dos;
    IMAGE_NT_HEADERS32 *pe;
    IMAGE_SECTION_HEADER *sections, *text = NULL;
    if (!base || !out_pe || !out_text) return FALSE;
    dos = (IMAGE_DOS_HEADER *)base;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < (LONG)sizeof(*dos) ||
        dos->e_lfanew > 0x100000) goto bad;
    pe = (IMAGE_NT_HEADERS32 *)(base + dos->e_lfanew);
    if (pe->Signature != IMAGE_NT_SIGNATURE || pe->FileHeader.Machine != IMAGE_FILE_MACHINE_I386 ||
        pe->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR32_MAGIC ||
        !pe->FileHeader.NumberOfSections || pe->FileHeader.NumberOfSections > 96) goto bad;
    sections = IMAGE_FIRST_SECTION(pe);
    for (unsigned i = 0; i < pe->FileHeader.NumberOfSections; ++i) {
        if ((sections[i].Characteristics & (IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ)) ==
            (IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ)) {
            if (!memcmp(sections[i].Name, ".text", 5)) { text = &sections[i]; break; }
            if (!text) text = &sections[i];
        }
    }
    if (!text) goto bad;
    {
        size_t span = text->Misc.VirtualSize;
        if (span < text->SizeOfRawData) span = text->SizeOfRawData;
        if ((uint64_t)text->VirtualAddress + span > pe->OptionalHeader.SizeOfImage ||
            !readable_executable(base + text->VirtualAddress, span)) goto bad;
    }
    *out_pe = pe;
    *out_text = text;
    return TRUE;
bad:
    message(log, "WARNING: NOT APPLIED: host is not a readable PE32/x86 image with an executable code section.");
    return FALSE;
}

static const int anchor_pattern[] = {
    0x83,0xec,0x28,0x53,0x55,0x56,0x57,0xc7,0x44,0x24,0x10,0,0,0,0,0xe8,
    -1,-1,-1,-1,0x8b,0x74,0x24,0x3c,0x89,0x44,0x24,0x24,0x0f,0xb6,0x86,0xc9,0x58,0,0
};

static BYTE *find_anchor(BYTE *base, const IMAGE_SECTION_HEADER *section, CPU_Log log) {
    size_t span = section->Misc.VirtualSize, count = 0;
    BYTE *found = NULL, *start;
    if (span < section->SizeOfRawData) span = section->SizeOfRawData;
    start = base + section->VirtualAddress;
    if (span < sizeof(anchor_pattern) / sizeof(anchor_pattern[0])) return NULL;
    for (size_t i = 0; i <= span - sizeof(anchor_pattern) / sizeof(anchor_pattern[0]); ++i) {
        BOOL equal = TRUE;
        for (size_t j = 0; j < sizeof(anchor_pattern) / sizeof(anchor_pattern[0]); ++j)
            if (anchor_pattern[j] >= 0 && start[i + j] != (BYTE)anchor_pattern[j]) { equal = FALSE; break; }
        if (equal) { found = start + i; ++count; }
    }
    if (count != 1) {
        char line[200];
        snprintf(line, sizeof(line), "WARNING: NOT APPLIED: statistical-delivery signature matched %lu times; exactly one compatible routine is required.",
                 (unsigned long)count);
        message(log, line);
        return NULL;
    }
    return found;
}

static BOOL exact(BYTE *at, const BYTE *expected, size_t length, const char *name, CPU_Log log) {
    if (!readable_executable(at, length) || memcmp(at, expected, length)) {
        char line[220];
        snprintf(line, sizeof(line), "WARNING: NOT APPLIED: required %s instruction signature differs at %p.", name, (void *)at);
        message(log, line);
        return FALSE;
    }
    return TRUE;
}

typedef struct Code {
    BYTE *base;
    size_t used, capacity;
} Code;

static BOOL emit8(Code *c, BYTE v) {
    if (c->used >= c->capacity) return FALSE;
    c->base[c->used++] = v; return TRUE;
}
static BOOL emit32(Code *c, uint32_t v) {
    if (c->capacity - c->used < 4) return FALSE;
    memcpy(c->base + c->used, &v, 4); c->used += 4; return TRUE;
}
static BOOL emit_rel32(Code *c, BYTE opcode, const void *target) {
    intptr_t delta;
    if (!emit8(c, opcode)) return FALSE;
    delta = (const BYTE *)target - (c->base + c->used + 4);
    return emit32(c, (uint32_t)delta);
}
static BOOL emit_jcc32(Code *c, BYTE condition, const void *target) {
    intptr_t delta;
    if (!emit8(c, 0x0f) || !emit8(c, condition)) return FALSE;
    delta = (const BYTE *)target - (c->base + c->used + 4);
    return emit32(c, (uint32_t)delta);
}
static BOOL emit_mov_eax(Code *c, const void *target) {
    return emit8(c, 0xb8) && emit32(c, (uint32_t)(uintptr_t)target);
}

static BYTE *build_live_chase_stub(Code *code, BYTE *site, const BYTE original[7]) {
    BYTE *entry = code->base + code->used;
    for (size_t i = 0; i < 4; ++i)
        if (!emit8(code, original[i])) return NULL; /* fdivr: runs per ball */
    /* fimul dword [balls_per_over] scales ST(0) with no GPR or x87 depth change. */
    if (!emit8(code, 0xda) || !emit8(code, 0x0d) ||
        !emit32(code, (uint32_t)(uintptr_t)&balls_per_over)) return NULL;
    for (size_t i = 4; i < 7; ++i)
        if (!emit8(code, original[i])) return NULL; /* fild: configured RunRate floor */
    return emit_rel32(code, 0xe9, site + 7) ? entry : NULL;
}

static BYTE *build_sign_stub(Code *c, BYTE *anchor) {
    BYTE *entry = c->base + c->used;
    const BYTE head[] = {0x80,0xbe,0xc9,0x58,0x00,0x00,0x00,0x75,0x02,0xf7,0xd8,
                         0x8a,0x9e,0xc9,0x58,0x00,0x00};
    if (c->capacity - c->used < sizeof(head)) return NULL;
    memcpy(c->base + c->used, head, sizeof(head)); c->used += sizeof(head);
    if (!emit_rel32(c, 0xe9, anchor + OFF_SCORE_SIGN + 6)) return NULL;
    return entry;
}

static BYTE *build_first_stub(Code *c, BYTE *anchor) {
    BYTE *entry = c->base + c->used;
    if (!emit8(c,0x84) || !emit8(c,0xdb) ||
        !emit_jcc32(c,0x85,anchor + OFF_CHASE) ||
        !emit8(c,0x51) || !emit8(c,0x52) || !emit8(c,0x56) ||
        !emit_mov_eax(c,(const void *)first_innings_decision) || !emit8(c,0xff) || !emit8(c,0xd0) ||
        !emit8(c,0x83) || !emit8(c,0xc4) || !emit8(c,0x04) ||
        !emit8(c,0x85) || !emit8(c,0xc0) ||
        !emit8(c,0x5a) || !emit8(c,0x59) ||
        !emit_jcc32(c,0x84,anchor + OFF_NO_ACCEL) || !emit_rel32(c,0xe9,anchor + OFF_ACCEL)) return NULL;
    return entry;
}

static BYTE *build_cutoff_stub(Code *c, BYTE *anchor) {
    BYTE *entry = c->base + c->used;
    if (!emit8(c,0x51) || !emit8(c,0x52) ||
        !emit8(c,0x50) || !emit8(c,0x50) || !emit8(c,0x57) || !emit8(c,0x56) ||
        !emit_mov_eax(c,(const void *)scoring_cutoff) || !emit8(c,0xff) || !emit8(c,0xd0) ||
        !emit8(c,0x83) || !emit8(c,0xc4) || !emit8(c,0x0c) ||
        !emit8(c,0x85) || !emit8(c,0xc0) ||
        !emit8(c,0x58) || !emit8(c,0x5a) || !emit8(c,0x59) ||
        !emit_jcc32(c,0x84,anchor + OFF_CUTOFF_FAIL) ||
        !emit_rel32(c,0xe9,anchor + OFF_CUTOFF_PASS)) return NULL;
    return entry;
}

static BYTE *build_scoring_q_stub(Code *c, BYTE *anchor, int divisor) {
    BYTE *entry = c->base + c->used;
    if (!emit8(c,0x85) || !emit8(c,0xed) ||
        !emit_jcc32(c,0x84,anchor + OFF_SCORING_Q_CONTINUE) ||
        !emit8(c,0x57) || !emit8(c,0x89) || !emit8(c,0xc8) ||
        !emit8(c,0x99) || !emit8(c,0xbf) || !emit32(c,(uint32_t)divisor) ||
        !emit8(c,0xf7) || !emit8(c,0xff) || !emit8(c,0x89) || !emit8(c,0xc1) ||
        !emit8(c,0x5f) || !emit_rel32(c,0xe9,anchor + OFF_SCORING_Q_CONTINUE)) return NULL;
    return entry;
}

static BYTE *build_chase_stub(Code *c,BYTE *anchor){
    BYTE *entry=c->base+c->used;
    /* push eax; read allotted overs; select threshold; cmp saved stack slot;
       pop eax preserves flags, then resume the native JLE. */
    if(!emit8(c,0x50)||!emit8(c,0x0f)||!emit8(c,0xbf)||!emit8(c,0x86)||!emit32(c,0x58c4)||
       !emit8(c,0x83)||!emit8(c,0xf8)||!emit8(c,0x14))return NULL;
    BYTE *short_jump=c->base+c->used;if(!emit8(c,0x7e)||!emit8(c,0))return NULL;
    if(!emit8(c,0xb8)||!emit32(c,(uint32_t)active_config.fifty.chase_threshold))return NULL;
    BYTE *compare_jump=c->base+c->used;if(!emit8(c,0xeb)||!emit8(c,0))return NULL;
    BYTE *short_label=c->base+c->used;
    if(!emit8(c,0xb8)||!emit32(c,(uint32_t)active_config.twenty.chase_threshold))return NULL;
    BYTE *compare_label=c->base+c->used;
    if(!emit8(c,0x39)||!emit8(c,0x44)||!emit8(c,0x24)||!emit8(c,0x40)||
       !emit8(c,0x58)||!emit_rel32(c,0xe9,anchor+OFF_SECOND_THRESHOLD+5))return NULL;
    short_jump[1]=(BYTE)(short_label-(short_jump+2));compare_jump[1]=(BYTE)(compare_label-(compare_jump+2));
    return entry;
}

static BYTE *build_divisor_stub(Code *c, const BYTE *cutoff_stub) {
    BYTE *entry = c->base + c->used;
    if (!emit8(c,0x51) || !emit8(c,0x50) || !emit8(c,0x56) ||
        !emit_mov_eax(c,(const void *)accelerated_t) || !emit8(c,0xff) || !emit8(c,0xd0) ||
        !emit8(c,0x83) || !emit8(c,0xc4) || !emit8(c,0x08) || !emit8(c,0x59) ||
        !emit8(c,0x31) || !emit8(c,0xd2) ||
        !emit8(c,0x31) || !emit8(c,0xff) ||
        !emit_rel32(c,0xe9,cutoff_stub)) return NULL;
    return entry;
}

static BYTE *build_six_stub(Code *c, BYTE *anchor) {
    BYTE *entry = c->base + c->used;
    if (!emit8(c,0x51) || !emit8(c,0x52) || !emit8(c,0x50) ||
        !emit8(c,0x52) || !emit8(c,0x57) || !emit8(c,0x56) ||
        !emit_mov_eax(c,(const void *)boundary_runs) || !emit8(c,0xff) || !emit8(c,0xd0) ||
        !emit8(c,0x83) || !emit8(c,0xc4) || !emit8(c,0x0c)) return NULL;
    {
        const BYTE store[] = {0x88,0x86,0x19,0x12,0x02,0x00};
        if (c->capacity - c->used < sizeof(store)) return NULL;
        memcpy(c->base + c->used, store, sizeof(store)); c->used += sizeof(store);
    }
    if (!emit8(c,0x58) || !emit8(c,0x5a) || !emit8(c,0x59)) return NULL;
    if (!emit_rel32(c,0xe9,anchor + OFF_SIX_CONTINUE)) return NULL;
    return entry;
}

static void encode_jump(BYTE *out, size_t length, BYTE *at, BYTE *target) {
    int32_t relative = (int32_t)(target - (at + 5));
    memset(out, 0x90, length); out[0] = 0xe9; memcpy(out + 1, &relative, 4);
}

BOOL CPU_Install(BYTE *image_base, const CPU_Config *config, CPU_Log log) {
    static const BYTE sig_half[5] = {0xe9,0x2c,0x02,0x00,0x00};
    static const BYTE sig_sign[6] = {0x8a,0x9e,0xc9,0x58,0x00,0x00};
    static const BYTE sig_dispatch[6] = {0x0f,0x85,0x8f,0x01,0x00,0x00};
    static const BYTE sig_second[5] = {0x83,0x7c,0x24,0x3c,0x07};
    static const BYTE sig_c_long[6] = {0x69,0xc9,0x30,0x6f,0x01,0x00};
    static const BYTE sig_c_short[6] = {0x69,0xc9,0x40,0x42,0x0f,0x00};
    static const BYTE sig_q_divisor[5] = {0x85,0xed,0x74,0x10,0xb8};
    static const BYTE sig_divisor[6] = {0x99,0x83,0xe2,0x03,0x03,0xc2};
    static const BYTE sig_cutoff[5] = {0x83,0xff,0x02,0x75,0x22};
    static const BYTE sig_six[10] = {0x83,0xff,0x01,0xc6,0x86,0x19,0x12,0x02,0x00,0x04};
    IMAGE_NT_HEADERS32 *pe;
    IMAGE_SECTION_HEADER *text;
    BYTE *anchor, *stubs, *sign_stub, *first_stub, *chase_stub, *scoring_q_stub, *divisor_stub, *cutoff_stub, *six_stub;
    BYTE p_sign[6], p_dispatch[6], p_chase[5], p_divisor[6], p_cutoff[5], p_six[10];
    Code code;
    DWORD old_protection, ignored, stub_old, live_old;
    BYTE *grounded_site = NULL, *lofted_site = NULL, *first_intent_site = NULL;
    BYTE *grounded_stub = NULL, *lofted_stub = NULL, *first_intent_stub = NULL;
    const size_t live_span = RVA_LIVE_LOFTED_CHASE + sizeof(live_lofted_chase) - RVA_LIVE_GROUNDED_CHASE;
    size_t patch_span;
    int32_t relative;
    if (!config || !inspect_pe(image_base, &pe, &text, log) || !(anchor = find_anchor(image_base, text, log))) return FALSE;
    if (config->fix_live_chase_run_rate) {
        if (RVA_LIVE_GROUNDED_CHASE < text->VirtualAddress ||
            RVA_LIVE_LOFTED_CHASE + sizeof(live_lofted_chase) > pe->OptionalHeader.SizeOfImage ||
            RVA_LIVE_LOFTED_CHASE + sizeof(live_lofted_chase) - text->VirtualAddress >
                max(text->Misc.VirtualSize, text->SizeOfRawData)) {
            message(log, "WARNING: NOT APPLIED: live chase sites are outside the executable section.");
            return FALSE;
        }
        grounded_site = image_base + RVA_LIVE_GROUNDED_CHASE;
        lofted_site = image_base + RVA_LIVE_LOFTED_CHASE;
        first_intent_site = image_base + RVA_LIVE_GROUNDED_FIRST_INNINGS;
        if (!exact(grounded_site, live_grounded_chase, sizeof(live_grounded_chase), "ordinary live CPU chase rate", log) ||
            !exact(lofted_site, live_lofted_chase, sizeof(live_lofted_chase), "lofted live CPU chase rate", log) ||
            !exact(first_intent_site, live_first_innings_scaled, sizeof(live_first_innings_scaled), "ordinary live CPU first-innings target", log)) return FALSE;
    }
    if (!exact(anchor + OFF_HALF_SKIP,sig_half,sizeof(sig_half),"halfway-gate",log) ||
        !exact(anchor + OFF_SCORE_SIGN,sig_sign,sizeof(sig_sign),"first-innings score-sign",log) ||
        !exact(anchor + OFF_FIRST_DISPATCH,sig_dispatch,sizeof(sig_dispatch),"first-innings decision",log) ||
        !exact(anchor + OFF_SECOND_THRESHOLD,sig_second,sizeof(sig_second),"second-innings run-rate",log) ||
        !exact(anchor + OFF_SCORING_C_LONG,sig_c_long,sizeof(sig_c_long),"long-format scoring-opportunity C",log) ||
        !exact(anchor + OFF_SCORING_C_SHORT,sig_c_short,sizeof(sig_c_short),"short-format scoring-opportunity C",log) ||
        !exact(anchor + OFF_SCORING_Q_DIVISOR,sig_q_divisor,sizeof(sig_q_divisor),"accelerated scoring-opportunity divisor",log) ||
        !exact(anchor + OFF_RUN_DIVISOR,sig_divisor,sizeof(sig_divisor),"acceleration run-distribution divisor",log) ||
        !exact(anchor + OFF_SCORING_CUTOFF,sig_cutoff,sizeof(sig_cutoff),"batting-type cutoff",log) ||
        !exact(anchor + OFF_SIX_SPLIT,sig_six,sizeof(sig_six),"four/six split",log) ||
        anchor[OFF_SCORE_DIFF_CALL] != 0xe8) return FALSE;
    memcpy(&relative, anchor + OFF_SCORE_DIFF_CALL + 1, 4);
    score_difference = (int (__cdecl *)(void *))(anchor + OFF_SCORE_DIFF_CALL + 5 + relative);
    if (!readable_executable((const BYTE *)score_difference, 1)) {
        message(log,"WARNING: NOT APPLIED: score-difference call target is not executable."); return FALSE;
    }
    active_config = *config;
    stubs = (BYTE *)VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!stubs) { message(log,"WARNING: NOT APPLIED: executable-stub allocation failed."); return FALSE; }
    code.base = stubs; code.used = 0; code.capacity = 4096;
    sign_stub = build_sign_stub(&code,anchor);
    first_stub = build_first_stub(&code,anchor);
    chase_stub = build_chase_stub(&code,anchor);
    scoring_q_stub = build_scoring_q_stub(&code,anchor,config->scoring_opportunity_acceleration_divisor);
    cutoff_stub = build_cutoff_stub(&code,anchor);
    /* With EDI set to Aggressive, use the same format-aware cutoff as normal play. */
    divisor_stub = cutoff_stub ? build_divisor_stub(&code,cutoff_stub) : NULL;
    six_stub = build_six_stub(&code,anchor);
    if (grounded_site) {
        grounded_stub = build_live_chase_stub(&code, grounded_site, live_grounded_chase);
        lofted_stub = build_live_chase_stub(&code, lofted_site, live_lofted_chase);
        first_intent_stub = code.base + code.used;
        for (size_t i = 0; i < sizeof(live_first_innings_direct); ++i) {
            if (!emit8(&code, live_first_innings_direct[i])) {
                first_intent_stub = NULL;
                break;
            }
        }
        if (first_intent_stub && !emit_rel32(&code, 0xe9, first_intent_site + sizeof(live_first_innings_scaled)))
            first_intent_stub = NULL;
    }
    if (!sign_stub || !first_stub || !chase_stub || !scoring_q_stub || !divisor_stub || !cutoff_stub || !six_stub ||
        (grounded_site && (!grounded_stub || !lofted_stub || !first_intent_stub)) ||
        !VirtualProtect(stubs,4096,PAGE_EXECUTE_READ,&stub_old)) {
        VirtualFree(stubs,0,MEM_RELEASE);
        message(log,"WARNING: NOT APPLIED: native hook stubs could not be finalized."); return FALSE;
    }
    encode_jump(p_sign,sizeof(p_sign),anchor+OFF_SCORE_SIGN,sign_stub);
    encode_jump(p_dispatch,sizeof(p_dispatch),anchor+OFF_FIRST_DISPATCH,first_stub);
    encode_jump(p_chase,sizeof(p_chase),anchor+OFF_SECOND_THRESHOLD,chase_stub);
    encode_jump(p_divisor,sizeof(p_divisor),anchor+OFF_RUN_DIVISOR,divisor_stub);
    encode_jump(p_cutoff,sizeof(p_cutoff),anchor+OFF_SCORING_CUTOFF,cutoff_stub);
    encode_jump(p_six,sizeof(p_six),anchor+OFF_SIX_SPLIT,six_stub);
    patch_span = OFF_SIX_SPLIT + sizeof(sig_six) - OFF_HALF_SKIP;
    if (!VirtualProtect(anchor + OFF_HALF_SKIP,patch_span,PAGE_EXECUTE_READWRITE,&old_protection)) {
        VirtualFree(stubs,0,MEM_RELEASE);
        message(log,"WARNING: NOT APPLIED: statistical-delivery code pages could not be made writable."); return FALSE;
    }
    if (memcmp(anchor+OFF_HALF_SKIP,sig_half,sizeof(sig_half)) || memcmp(anchor+OFF_SCORE_SIGN,sig_sign,sizeof(sig_sign)) ||
        memcmp(anchor+OFF_FIRST_DISPATCH,sig_dispatch,sizeof(sig_dispatch)) || memcmp(anchor+OFF_SECOND_THRESHOLD,sig_second,sizeof(sig_second)) ||
        memcmp(anchor+OFF_SCORING_C_LONG,sig_c_long,sizeof(sig_c_long)) ||
        memcmp(anchor+OFF_SCORING_C_SHORT,sig_c_short,sizeof(sig_c_short)) ||
        memcmp(anchor+OFF_SCORING_Q_DIVISOR,sig_q_divisor,sizeof(sig_q_divisor)) ||
        memcmp(anchor+OFF_RUN_DIVISOR,sig_divisor,sizeof(sig_divisor)) ||
        memcmp(anchor+OFF_SCORING_CUTOFF,sig_cutoff,sizeof(sig_cutoff)) || memcmp(anchor+OFF_SIX_SPLIT,sig_six,sizeof(sig_six))) {
        VirtualProtect(anchor+OFF_HALF_SKIP,patch_span,old_protection,&ignored);
        VirtualFree(stubs,0,MEM_RELEASE);
        message(log,"WARNING: NOT APPLIED: a required instruction changed during initialization."); return FALSE;
    }
    if (grounded_site && !VirtualProtect(grounded_site, live_span, PAGE_EXECUTE_READWRITE, &live_old)) {
        VirtualProtect(anchor + OFF_HALF_SKIP, patch_span, old_protection, &ignored);
        VirtualFree(stubs, 0, MEM_RELEASE);
        message(log, "WARNING: NOT APPLIED: live chase code page could not be made writable.");
        return FALSE;
    }
    if (grounded_site && (memcmp(grounded_site, live_grounded_chase, sizeof(live_grounded_chase)) ||
                          memcmp(lofted_site, live_lofted_chase, sizeof(live_lofted_chase)) ||
                          memcmp(first_intent_site, live_first_innings_scaled, sizeof(live_first_innings_scaled)))) {
        VirtualProtect(grounded_site, live_span, live_old, &ignored);
        VirtualProtect(anchor + OFF_HALF_SKIP, patch_span, old_protection, &ignored);
        VirtualFree(stubs, 0, MEM_RELEASE);
        message(log, "WARNING: NOT APPLIED: a live chase instruction changed during initialization.");
        return FALSE;
    }
    if (config->remove_halfway_gate) memset(anchor + OFF_HALF_SKIP,0x90,sizeof(sig_half));
    memcpy(anchor + OFF_SCORE_SIGN,p_sign,sizeof(p_sign));
    memcpy(anchor + OFF_FIRST_DISPATCH,p_dispatch,sizeof(p_dispatch));
    memcpy(anchor+OFF_SECOND_THRESHOLD,p_chase,sizeof(p_chase));
    memcpy(anchor + OFF_SCORING_C_LONG + 2,&config->fifty.c,4);
    memcpy(anchor + OFF_SCORING_C_SHORT + 2,&config->twenty.c,4);
    encode_jump(anchor + OFF_SCORING_Q_DIVISOR,5,anchor + OFF_SCORING_Q_DIVISOR,scoring_q_stub);
    memcpy(anchor + OFF_RUN_DIVISOR,p_divisor,sizeof(p_divisor));
    memcpy(anchor + OFF_SCORING_CUTOFF,p_cutoff,sizeof(p_cutoff));
    memcpy(anchor + OFF_SIX_SPLIT,p_six,sizeof(p_six));
    BOOL live_flushed = TRUE, live_restored = TRUE;
    if (grounded_site) {
        encode_jump(grounded_site, sizeof(live_grounded_chase), grounded_site, grounded_stub);
        encode_jump(lofted_site, sizeof(live_lofted_chase), lofted_site, lofted_stub);
        encode_jump(first_intent_site, sizeof(live_first_innings_scaled), first_intent_site, first_intent_stub);
        live_flushed = FlushInstructionCache(GetCurrentProcess(), grounded_site, live_span);
        live_restored = VirtualProtect(grounded_site, live_span, live_old, &ignored);
    }
    const BOOL flushed = FlushInstructionCache(GetCurrentProcess(), anchor + OFF_HALF_SKIP, patch_span);
    const BOOL restored = VirtualProtect(anchor + OFF_HALF_SKIP, patch_span, old_protection, &ignored);
    if (!flushed || !restored || !live_flushed || !live_restored) {
        message(log,"WARNING: patch installed but instruction-cache/protection finalization failed; restart without the ASI before retrying.");
        return FALSE;
    }
    {
        char line[260];
        snprintf(line,sizeof(line),"INITIALIZATION SUCCESS: compatible statistical-delivery routine at %p; halfway gate %s; chase thresholds short/long > %d/%d.",
                 (void *)anchor,config->remove_halfway_gate?"removed":"retained",config->twenty.chase_threshold,config->fifty.chase_threshold);
        message(log,line);
    }
    {
        char line[240];
        snprintf(line,sizeof(line),"APPLIED: scoring-opportunity C short/long=%d/%d; accelerated q divisor=%d.",
                 config->twenty.c,config->fifty.c,config->scoring_opportunity_acceleration_divisor);
        message(log,line);
    }
    message(log,"APPLIED: each batting progress range uses only its own first-innings run-rate threshold.");
    message(log,"APPLIED: accelerated deliveries use the configured Aggressive boundary cutoff for their format.");
    message(log, grounded_site ? "APPLIED: live CPU chase targets use runs per over in ordinary and lofted shot intent (FixChaseRunRate=1)."
                               : "Live CPU pacing corrections disabled (FixChaseRunRate=0).");
    if (first_intent_site) message(log, "APPLIED: live CPU ordinary first-innings intent uses the configured phase RunRate directly.");
    return TRUE;
}

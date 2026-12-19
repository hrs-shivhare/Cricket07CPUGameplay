#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../src/logic.h"
#include "../src/patch.h"

static unsigned checks;
static int failures;
static char last_log[400];
static void check(int ok,const char *name){++checks;if(!ok){++failures;fprintf(stderr,"FAIL: %s\n",name);}}
static void capture(const char *line){snprintf(last_log,sizeof(last_log),"%s",line);}

/* Run the actual chase instructions with the same x87 and stack inputs. */
__attribute__((naked)) static double run_live_chase(BYTE *entry, float numerator, int denominator, const int *phase_rate) {
    __asm__("pushl %ebp\n\t"
            "pushl %ebx\n\t"
            "subl $24, %esp\n\t"
            "movl 40(%esp), %eax\n\t"
            "movl %eax, 12(%esp)\n\t"
            "movl %eax, 16(%esp)\n\t"
            "fildl 44(%esp)\n\t"
            "movl 48(%esp), %ecx\n\t"
            "xorl %ebp, %ebp\n\t"
            "xorl %ebx, %ebx\n\t"
            "call *36(%esp)\n\t"
            "addl $24, %esp\n\t"
            "popl %ebx\n\t"
            "popl %ebp\n\t"
            "ret");
}

__attribute__((naked)) static double run_live_first_target(BYTE *entry, const int *phase_rates, int phase,
                                                           float scaled_target, int overs) {
    __asm__("pushl %ebp\n\t"
            "subl $40, %esp\n\t"
            "movl 52(%esp), %eax\n\t"
            "movl %eax, 32(%esp)\n\t"
            "movl 56(%esp), %ebp\n\t"
            "movl 60(%esp), %eax\n\t"
            "movl %eax, 20(%esp)\n\t"
            "movl 64(%esp), %eax\n\t"
            "movl %eax, 24(%esp)\n\t"
            "call *48(%esp)\n\t"
            "addl $40, %esp\n\t"
            "popl %ebp\n\t"
            "ret");
}

static void check_live_pacing(BYTE *image, int enabled) {
    BYTE *grounded = image + 0x153781;
    BYTE *lofted = image + 0x153f85;
    BYTE *first_intent = image + 0x1537c7;
    const BYTE return_rate[] = {0xdd, 0xd8, 0xc3}; /* drop the phase floor and return through ST(0) */
    DWORD original_protection, ignored;
    const int phase_rate = 6;
    const size_t span = (size_t)(lofted - grounded) + 7 + sizeof(return_rate);
    check(grounded[0] == (enabled ? 0xe9 : 0xd8) && lofted[0] == (enabled ? 0xe9 : 0xd8),
          "switch controls installation at both live intent sites");
    check(first_intent[0] == (enabled ? 0xe9 : 0xdb),
          "same switch controls the live first-innings target");
    if (!VirtualProtect(grounded, span, PAGE_EXECUTE_READWRITE, &original_protection)) {
        check(0, "make private live chase successors writable");
        return;
    }
    memcpy(grounded + 7, return_rate, sizeof(return_rate));
    memcpy(lofted + 7, return_rate, sizeof(return_rate));
    first_intent[8] = 0xc3; /* return the target before the native score-rate comparison */
    FlushInstructionCache(GetCurrentProcess(), grounded, span);
    VirtualProtect(grounded, span, original_protection, &ignored);
    check(run_live_chase(grounded, 90.0f, 60, &phase_rate) == (enabled ? 9.0 : 1.5),
          "ordinary live chase rate with 60 remaining balls");
    check(run_live_chase(lofted, 90.0f, 59, &phase_rate) == (enabled ? 540.0 : 90.0) / 59.0,
          "lofted live chase rate retains its remaining-minus-one denominator");
    const int phase_rates[] = {9, 6, 8};
    const double target_50 = run_live_first_target(first_intent, phase_rates, 1, 60.0f, 50);
    check(target_50 > (enabled ? 5.9999 : 1.1999) && target_50 < (enabled ? 6.0001 : 1.2001),
          "50-over first innings uses phase rate 6 when enabled and 1.2 when disabled");
    check(run_live_first_target(first_intent, phase_rates, 2, 80.0f, 20) == (enabled ? 8.0 : 4.0),
          "20-over first innings uses phase rate 8 when enabled and 4 when disabled");
}

/* The patched blocks take ESI = match, EDI = batting type, and EAX = t. */
__attribute__((naked)) static int run_cutoff_block(BYTE *entry, BYTE *match, int type, int t) {
    __asm__("pushl %esi\n\t"
            "pushl %edi\n\t"
            "movl 16(%esp), %esi\n\t"
            "movl 20(%esp), %edi\n\t"
            "movl 24(%esp), %eax\n\t"
            "call *12(%esp)\n\t"
            "popl %edi\n\t"
            "popl %esi\n\t"
            "ret");
}

static void check_phase_boundaries(CPU_Config *config, int overs) {
    CPU_Format *format = overs > 20 ? &config->fifty : &config->twenty;
    const CPU_Format previous = *format;
    const double limits[] = {20, 40, 60, 80};
    const double rates[] = {2, 4, 6, 8};
    memcpy(format->percent, limits, sizeof(limits));
    memcpy(format->run_rate, rates, sizeof(rates));
    for (int i = 0; i < 3; ++i) {
        const int boundary = overs * (i + 1) / 5;
        const int rate = (int)rates[i];
        check(!CPU_ShouldAccelerateFirst(config, overs, boundary - 1, 5, (boundary - 1) * rate),
              "active phase with equal run rate does not fall through to a later phase");
        check(CPU_ShouldAccelerateFirst(config, overs, boundary, 0, boundary * rate),
              "exact progress boundary starts the next phase");
    }
    check(!CPU_ShouldAccelerateFirst(config, overs, overs * 4 / 5, 0, 0),
          "exact final progress boundary ends acceleration eligibility");
    *format = previous;
}

static void check_native_cutoffs(BYTE *routine) {
    /* Replace only the two successors in the private test image with return
       markers, so the real generated stubs can run without game state or RNG. */
    const BYTE pass[] = {0xb8, 1, 0, 0, 0, 0xc3};
    const BYTE fail[] = {0x31, 0xc0, 0xc3};
    DWORD old;
    if (!VirtualProtect(routine + 0x6fc, 0x36, PAGE_EXECUTE_READWRITE, &old)) {
        check(0, "make the private cutoff successors writable");
        return;
    }
    memcpy(routine + 0x6fc, fail, sizeof(fail));
    memcpy(routine + 0x72c, pass, sizeof(pass));
    FlushInstructionCache(GetCurrentProcess(), routine + 0x6fc, 0x36);
    BYTE match[0x58c6] = {0};
    BYTE *accelerated = routine + 0x6e5;
    BYTE *normal = routine + 0x6f2;
    match[0x58c4] = 20;
    check(run_cutoff_block(accelerated, match, 2, 359) == 1, "20-over accelerated t=179 passes configured Aggressive cutoff 180");
    check(run_cutoff_block(accelerated, match, 2, 360) == 0, "20-over accelerated t=180 fails at the configured boundary");
    match[0x58c4] = 50;
    check(run_cutoff_block(accelerated, match, 2, 299) == 1, "50-over accelerated t=149 passes configured Aggressive cutoff 150");
    check(run_cutoff_block(accelerated, match, 2, 300) == 0, "50-over accelerated t=150 fails at the configured boundary");
    check(run_cutoff_block(normal, match, 1, 79) == 1 && run_cutoff_block(normal, match, 1, 80) == 0,
          "normal deliveries still use the batter's Moderate cutoff");
}

static BYTE *map_image(const char *path,size_t *size){
    FILE *f=fopen(path,"rb");BYTE *disk=NULL,*image=NULL;long length;IMAGE_DOS_HEADER *dos;IMAGE_NT_HEADERS32 *pe;IMAGE_SECTION_HEADER *sections;
    if(!f)return NULL;if(fseek(f,0,SEEK_END)||(length=ftell(f))<64||fseek(f,0,SEEK_SET))goto done;
    disk=malloc((size_t)length);if(!disk||fread(disk,1,(size_t)length,f)!=(size_t)length)goto done;
    dos=(IMAGE_DOS_HEADER *)disk;if(dos->e_magic!=IMAGE_DOS_SIGNATURE||dos->e_lfanew<0)goto done;
    pe=(IMAGE_NT_HEADERS32 *)(disk+dos->e_lfanew);if(pe->Signature!=IMAGE_NT_SIGNATURE||pe->OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR32_MAGIC)goto done;
    *size=pe->OptionalHeader.SizeOfImage;image=VirtualAlloc(NULL,*size,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);if(!image)goto done;
    memcpy(image,disk,pe->OptionalHeader.SizeOfHeaders);sections=IMAGE_FIRST_SECTION(pe);
    for(unsigned i=0;i<pe->FileHeader.NumberOfSections;++i){if((uint64_t)sections[i].PointerToRawData+sections[i].SizeOfRawData>(size_t)length)goto bad;memcpy(image+sections[i].VirtualAddress,disk+sections[i].PointerToRawData,sections[i].SizeOfRawData);}
    for(unsigned i=0;i<pe->FileHeader.NumberOfSections;++i){DWORD old;size_t n=sections[i].Misc.VirtualSize;if(n<sections[i].SizeOfRawData)n=sections[i].SizeOfRawData;if((sections[i].Characteristics&IMAGE_SCN_MEM_EXECUTE)&&!VirtualProtect(image+sections[i].VirtualAddress,n,PAGE_EXECUTE_READ,&old))goto bad;}
    goto done;
bad:VirtualFree(image,0,MEM_RELEASE);image=NULL;
done:free(disk);fclose(f);return image;
}

int main(int argc,char **argv){
    CPU_Config c;BYTE *image;size_t size;HMODULE asi;void(__cdecl *init)(void);LONG(__cdecl *state)(void);
    if(argc!=3){fprintf(stderr,"Usage: native_test ASI GAME_EXE\n");return 2;}CPU_DefaultConfig(&c);
    check(CPU_ShouldAccelerateFirst(&c,50,20,0,20),"long phase below configured percent");
    check(!CPU_ShouldAccelerateFirst(&c,50,50,0,21),"long phase ends at 100 percent");
    check(!CPU_ShouldAccelerateFirst(&c,50,21,0,336),"long phase rejects rate at every phase cutoff");
    check(CPU_ShouldAccelerateFirst(&c,20,4,0,4),"short phase below configured percent");
    check_phase_boundaries(&c,20);
    check_phase_boundaries(&c,50);
    check(CPU_OpportunityC(150,62)==241&&CPU_OpportunityC(120,50)==240,"requested opportunity conversion");
    check(CPU_PassesScoringCutoff(&c,20,0,119)&&!CPU_PassesScoringCutoff(&c,20,0,120),"short aggressive cutoff");
    c.fifty.cutoff[0]=200;
    check(CPU_PassesScoringCutoff(&c,50,0,199)&&!CPU_PassesScoringCutoff(&c,50,0,200),"long aggressive cutoff independent");
    check(CPU_BoundaryRuns(&c,20,0,9)==6&&CPU_BoundaryRuns(&c,20,0,10)==4,"short six percentage");
    c.fifty.six_percent[0]=30;
    check(CPU_BoundaryRuns(&c,50,0,29)==6&&CPU_BoundaryRuns(&c,50,0,30)==4,"long six percentage independent");
    c.twenty.acceleration_percent=0;c.fifty.acceleration_percent=100;
    check(CPU_AcceleratedT(&c,20,120)==120&&CPU_AcceleratedT(&c,50,120)==60,"acceleration format split");
    image=map_image(argv[2],&size);check(image!=NULL,"private-map actual Cricket07 executable");
    if(image){
        BYTE *routine=image+0x74dc0;
        c.twenty.chase_threshold=9;c.fifty.chase_threshold=11;
        c.twenty.acceleration_percent=c.fifty.acceleration_percent=100;
        c.twenty.cutoff[0]=180;c.fifty.cutoff[0]=150;
        const BOOL installed = CPU_Install(image,&c,capture);
        check(installed,"install all hooks into private actual-executable mapping");
        check(!memcmp(routine+0x126,"\x90\x90\x90\x90\x90",5),"halfway suppression jump removed only when enabled");
        check(routine[0x131]==0xe9&&routine[0x176]==0xe9,"first-innings sign and decision hooks installed");
        check(routine[0x31e]==0xe9,"second-innings format threshold hook installed");
        check(routine[0x633 + 2]==(BYTE)c.fifty.c&&routine[0x64e + 2]==(BYTE)c.twenty.c,"opportunity constants installed");
        check(routine[0x692]==0xe9,"opportunity acceleration divisor hook installed");
        check(routine[0x6e5]==0xe9,"acceleration run-distribution divisor hook installed");
        check(routine[0x6f2]==0xe9&&routine[0x76f]==0xe9,"cutoff and six-split hooks installed");
        check(!CPU_Install(image,&c,capture),"duplicate or overlapping hook set rejected");
        check(strstr(last_log,"NOT APPLIED")!=NULL,"rejection produces diagnostic log");
        if(routine[0x6e5]==0xe9 && routine[0x6f2]==0xe9)check_native_cutoffs(routine);
        if(installed)check_live_pacing(image,1);
        VirtualFree(image,0,MEM_RELEASE);
    }
    image = map_image(argv[2], &size);
    check(image != NULL, "map a second private image for the disabled setting");
    if (image) {
        c.fix_live_chase_run_rate = 0;
        const BOOL installed = CPU_Install(image, &c, capture);
        check(installed, "install with the live CPU fix disabled");
        if (installed) check_live_pacing(image, 0);
        VirtualFree(image, 0, MEM_RELEASE);
    }
    (void)size;
    asi=LoadLibraryA(argv[1]);check(asi!=NULL,"Windows loads compiled ASI");if(asi){init=(void(__cdecl *)(void))GetProcAddress(asi,"InitializeASI");state=(LONG(__cdecl *)(void))GetProcAddress(asi,"GetCPUGameplayStatus");check(init&&state,"undecorated loader exports");if(init&&state){check(state()==0,"DllMain performs no patching");init();check(state()==-1,"ASI safely rejects non-game test host");init();check(state()==-1,"initialization idempotent");}FreeLibrary(asi);}
    printf("%u checks, %d failures.\n",checks,failures);return failures?1:0;
}

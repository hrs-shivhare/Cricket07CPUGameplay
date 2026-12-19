#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wincrypt.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "patch.h"

static HMODULE module_self;
static volatile LONG initialized, status;
static const char reference_sha[] = "d776dba0cc506b968f7d228e036cf42aeb4abe45a8d1ad0d7226cdebf91553a2";

static BOOL sibling_path(WCHAR *path, size_t count, const WCHAR *name) {
    DWORD n = GetModuleFileNameW(module_self,path,(DWORD)count);
    if (!n || n >= count) return FALSE;
    while (n && path[n-1] != L'\\' && path[n-1] != L'/') --n;
    if (n + wcslen(name) + 1 > count) return FALSE;
    wcscpy(path+n,name); return TRUE;
}

static void log_line(const char *line) {
    WCHAR path[32768]; SYSTEMTIME time; char prefix[48]; HANDLE file; DWORD written;
    if (!sibling_path(path,sizeof(path)/sizeof(path[0]),L"Cricket07CPUGameplay.log")) return;
    file=CreateFileW(path,FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,NULL,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE)return;
    GetLocalTime(&time);
    snprintf(prefix,sizeof(prefix),"[%04u-%02u-%02u %02u:%02u:%02u] ",time.wYear,time.wMonth,time.wDay,time.wHour,time.wMinute,time.wSecond);
    WriteFile(file,prefix,(DWORD)strlen(prefix),&written,NULL);WriteFile(file,line,(DWORD)strlen(line),&written,NULL);WriteFile(file,"\r\n",2,&written,NULL);CloseHandle(file);
}

static void logf_line(const char *format, ...) {
    char line[600]; va_list args; va_start(args,format); vsnprintf(line,sizeof(line),format,args); va_end(args); log_line(line);
}

static void log_hash(void) {
    WCHAR path[32768]; BYTE buffer[16384],digest[32]; char actual[65]; HANDLE file=INVALID_HANDLE_VALUE;
    HCRYPTPROV provider=0;HCRYPTHASH hash=0;DWORD n,size=sizeof(digest);BOOL ok=FALSE;
    n=GetModuleFileNameW(NULL,path,sizeof(path)/sizeof(path[0]));if(!n||n>=sizeof(path)/sizeof(path[0]))goto done;
    file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if(file==INVALID_HANDLE_VALUE||!CryptAcquireContextW(&provider,NULL,NULL,PROV_RSA_AES,CRYPT_VERIFYCONTEXT)||!CryptCreateHash(provider,CALG_SHA_256,0,0,&hash))goto done;
    for(;;){if(!ReadFile(file,buffer,sizeof(buffer),&n,NULL))goto done;if(!n)break;if(!CryptHashData(hash,buffer,n,0))goto done;}
    if(!CryptGetHashParam(hash,HP_HASHVAL,digest,&size,0)||size!=sizeof(digest))goto done;
    for(unsigned i=0;i<sizeof(digest);++i)snprintf(actual+2*i,3,"%02x",digest[i]);
    if(strcmp(actual,reference_sha))logf_line("WARNING: executable SHA-256 differs from reference (%s). Continuing only if the statistical-delivery routine and every hook signature match.",actual);
    else logf_line("Executable SHA-256 matches reference: %s.",actual);
    ok=TRUE;
done:
    if(hash)CryptDestroyHash(hash);if(provider)CryptReleaseContext(provider,0);if(file!=INVALID_HANDLE_VALUE)CloseHandle(file);
    if(!ok)log_line("WARNING: executable SHA-256 unavailable. Continuing only if all routine signatures match.");
}

static double read_double(const WCHAR *ini, const WCHAR *section, const WCHAR *key, double fallback, double low, double high) {
    WCHAR text[80],fallback_text[40],*end; double value;
    swprintf(fallback_text,sizeof(fallback_text)/sizeof(fallback_text[0]),L"%.6g",fallback);
    GetPrivateProfileStringW(section,key,fallback_text,text,sizeof(text)/sizeof(text[0]),ini);
    value=wcstod(text,&end);
    if(end==text||*end||value<low||value>high){logf_line("WARNING: invalid INI value for %ls/%ls; using %.6g.",section,key,fallback);return fallback;}
    return value;
}

static int read_int(const WCHAR *ini,const WCHAR *section,const WCHAR *key,int fallback,int low,int high){
    WCHAR text[80],fallback_text[32],*end;long value;
    swprintf(fallback_text,sizeof(fallback_text)/sizeof(fallback_text[0]),L"%d",fallback);
    GetPrivateProfileStringW(section,key,fallback_text,text,sizeof(text)/sizeof(text[0]),ini);value=wcstol(text,&end,10);
    if(end==text||*end||value<low||value>high){logf_line("WARNING: invalid INI value for %ls/%ls; using %d.",section,key,fallback);return fallback;}
    return (int)value;
}

static void load_config(CPU_Config *c) {
    WCHAR ini[32768];CPU_Config defaults;
    CPU_DefaultConfig(&defaults);*c=defaults;
    if(!sibling_path(ini,sizeof(ini)/sizeof(ini[0]),L"Cricket07CPUGameplay.ini")){log_line("WARNING: INI path unavailable; using built-in defaults.");return;}
    c->remove_halfway_gate=read_int(ini,L"Acceleration",L"RemoveHalfwayGate",defaults.remove_halfway_gate,0,1);
    c->scoring_opportunity_acceleration_divisor=read_int(ini,L"Acceleration",L"AccelerationQDivisor",defaults.scoring_opportunity_acceleration_divisor,1,32767);
    c->fix_live_chase_run_rate = read_int(ini,L"CPUPacing",L"FixChaseRunRate",defaults.fix_live_chase_run_rate,0,1);
    for(int f=0;f<2;f++){
        CPU_Format *v=f?&c->fifty:&c->twenty;
        const CPU_Format *d=f?&defaults.fifty:&defaults.twenty;
        const WCHAR *prefix=f?L"FiftyOvers":L"TwentyOvers";
        WCHAR section[80],key[100];
        swprintf(section,80,L"%lsFirstInningsRunrate",prefix);
        for(int i=0;i<4;i++){
            swprintf(key,100,L"%lsPhase%dPercent",prefix,i+1);
            v->percent[i]=read_double(ini,section,key,d->percent[i],0,100);
            swprintf(key,100,L"%lsPhase%dRunRate",prefix,i+1);
            v->run_rate[i]=read_double(ini,section,key,d->run_rate[i],0,1000);
        }
        swprintf(section,80,L"%lsSecondInnings",prefix);
        v->chase_threshold=read_int(ini,section,L"RunrateThreshold",d->chase_threshold,0,127);
        swprintf(section,80,L"%lsScoring",prefix);
        swprintf(key,100,L"%lsScoringOpportunity",prefix);
        v->opportunity_percent=read_int(ini,section,key,d->opportunity_percent,1,100);
        v->c=CPU_OpportunityC(f?120:150,v->opportunity_percent);
        const WCHAR *type[3]={L"Aggressive",L"Moderate",L"Defensive"};
        for(int i=0;i<3;i++){
            swprintf(key,100,L"%ls%lsBoundaryPercent",prefix,type[i]);
            v->boundary_percent[i]=read_double(ini,section,key,d->boundary_percent[i],0,100);
            v->cutoff[i]=(int)(v->boundary_percent[i]*5.0);
            swprintf(key,100,L"%ls%lsSixPercent",prefix,type[i]);
            v->six_percent[i]=read_int(ini,section,key,d->six_percent[i],0,100);
        }
        swprintf(key,100,L"%lsAccelerationPercent",prefix);
        v->acceleration_percent=read_int(ini,section,key,d->acceleration_percent,0,300);
    }
    logf_line("INI loaded: halfway=%d q-divisor=%d, C short/long=%d/%d, chase thresholds=%d/%d, acceleration percent=%d/%d.",c->remove_halfway_gate,c->scoring_opportunity_acceleration_divisor,c->twenty.c,c->fifty.c,c->twenty.chase_threshold,c->fifty.chase_threshold,c->twenty.acceleration_percent,c->fifty.acceleration_percent);
}

void InitializeASI(void) {
    CPU_Config config;
    if(InterlockedCompareExchange(&initialized,1,0))return;
    log_line("Cricket07CPUGameplay 1.3 initializing (signature-checked x86 hooks; executable hash is diagnostic only).");
    log_hash();load_config(&config);
    if(!CPU_Install((BYTE *)GetModuleHandleW(NULL),&config,log_line)){InterlockedExchange(&status,-1);return;}
    InterlockedExchange(&status,1);
}

LONG GetCPUGameplayStatus(void){return InterlockedCompareExchange(&status,0,0);}

BOOL WINAPI DllMain(HINSTANCE module,DWORD reason,LPVOID reserved){(void)reserved;if(reason==DLL_PROCESS_ATTACH){module_self=module;DisableThreadLibraryCalls(module);}return TRUE;}

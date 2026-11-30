#!/usr/bin/env python3
"""Kontrolowane aplikacje BUR: rodzic bez sieci, dziecko z manifestem sieci.
Korzysta z flag, nagłówków i narzędzi istniejącego harnessu BWS. Bez dysków użytkownika.
"""
import ast, os, shutil, subprocess, sys, time, socket, threading
from pathlib import Path
from test_bws_abuse_qemu import ROOT, run_cmd, get_make_objs, OVMF_SRC
restricted='--restricted' in sys.argv
runtime='--runtime' in sys.argv
received=bytearray()
server=None
port=0
if runtime:
    server=socket.socket();server.bind(('127.0.0.1',0));server.listen(1);port=server.getsockname()[1]
    def collect():
        conn,_=server.accept()
        with conn:
            while True:
                data=conn.recv(1024)
                if not data:break
                received.extend(data)
    threading.Thread(target=collect,daemon=True).start()
OUT=ROOT/'.tarcza-test/etap2'/('runtime-qemu' if runtime else 'domeny-qemu' if restricted else 'dziedziczenie')
OUT.mkdir(parents=True,exist_ok=True)
tree=ast.parse((ROOT/'testy/test_bws_abuse_qemu.py').read_text())
texts={}
for node in ast.walk(tree):
    if isinstance(node,ast.Call) and isinstance(node.func,ast.Attribute) and node.func.attr=='write_text' and isinstance(node.func.value,ast.Name) and node.args and isinstance(node.args[0],ast.Constant):
        texts[node.func.value.id]=node.args[0].value
texts['abuse_src']=texts['abuse_src'].replace('#include <stddef.h>','#include <stddef.h>\n#include "jadro/bws/bws_nowoczesne.h"')
prefix=texts['abuse_src'].rsplit('extern "C" __attribute__((noreturn)) void _start() {',1)[0]
flags=['x86_64-linux-gnu-g++-13','-std=gnu++17','-O2','-ffreestanding','-fno-asynchronous-unwind-tables','-fno-unwind-tables','-mcmodel=large','-mno-red-zone','-mno-mmx','-mno-sse','-mno-sse2','-fstack-protector-strong','-mstack-protector-guard=global','-fcf-protection=none','-fno-pic','-fno-pie','-ffunction-sections','-fdata-sections','-fno-exceptions','-fno-rtti','-fno-threadsafe-statics','-I.','-Ijadro/bws','-Ijadro/gui','-Ijadro/fs','-Ijadro/arch','-Ijadro/mm','-Ijadro/siec','-Ijadro/diag','-Ijadro/rdzen']
parent=r'''
extern "C" __attribute__((noreturn)) void _start(){
    CHECK_BWS(bws_wywolaj(BWS_SOCKET_CREATE,1,0,0,0)==0,"Rodzic ma nieoczekiwane prawo sieci");
    log_s("[PZB-BASELINE] RODZIC_BEZ_SIECI\n");
    uint64_t endpoint=bws_wywolaj(BWS_IPC_CREATE,0,0,0,0);CHECK_BWS(endpoint!=0,"Brak endpointu");
    char arg[17]={};for(unsigned i=0;i<16;++i)arg[i]="0123456789abcdef"[(endpoint>>(60-i*4))&15];
    CHECK_BWS(bws_wywolaj(BWS_URUCHOM_PROGRAM,(uint64_t)"/programy/przegladarka.cebula/przegladarka.bur",(uint64_t)arg,0,0)==1,"Nie uruchomiono dziecka");
    uint64_t end=bws_wywolaj(60,0,0,0,0)+2000000000ULL;while(bws_wywolaj(60,0,0,0,0)<end){}
    BwsIpcOdbierzTozsamosc m={};
    CHECK_BWS(bws_wywolaj(BWS_IPC_ODBIERZ_TOZSAMOSC,endpoint,(uint64_t)&m,sizeof m,1)==1,"Nie odebrano IPC");
    CHECK_BWS(m.generacja_nadawcy>0&&m.domena_nadawcy>0&&!m.kontekst_aktualny&&m.prawa_biezace==0,"Martwy nadawca IPC otrzymal aktualna tozsamosc");
    log_s("[PZB-IPC] MARTWY_NADAWCA_BEZ_AUTORYTETU\n");
    for(;;)bws_wywolaj(BWS_CZAS_MONOTONICZNY_NS,0,0,0,0);
}
'''
child=r'''
extern "C" __attribute__((noreturn)) void _start(){
    uint64_t s=bws_wywolaj(BWS_SOCKET_CREATE,1,0,0,0);
    CHECK_BWS(EXPECT_NETWORK ? s!=0 : s==0,"Nieprawidlowa efektywna siec dziecka");
    char text[64]={};uint64_t read=bws_wywolaj(BWS_CZYTAJ_PLIK,(uint64_t)"/cytaty.txt",(uint64_t)text,sizeof text,0);
    CHECK_BWS(EXPECT_NETWORK ? read>0 : read==0,"Nieprawidlowy efektywny odczyt");
    log_s(EXPECT_NETWORK ? "[PZB-BASELINE] DZIECKO_SIEC_Z_MANIFESTU\n":"[PZB-DOMAIN] DZIECKO_ODMOWA_SIECI_I_ODCZYTU\n");
    if(s)bws_wywolaj(BWS_SOCKET_CLOSE,s,0,0,0);
    char arg[32]={};CHECK_BWS(bws_wywolaj(45,(uint64_t)arg,sizeof arg,0,0)>0,"Brak argumentu IPC");
    uint64_t endpoint=0;for(unsigned i=0;i<16;++i)endpoint=(endpoint<<4)|(arg[i]<='9'?arg[i]-'0':arg[i]-'a'+10);
    const char text_ipc[]="dane";BwsIpcWyslij msg={1,0,0,(uint64_t)text_ipc,sizeof text_ipc,0};
    CHECK_BWS(bws_wywolaj(69,endpoint,(uint64_t)&msg,0,0)==1,"Blad wyslania IPC");
    CHECK_BWS(bws_wywolaj(BWS_URUCHOM_PROGRAM,(uint64_t)"/programy/husarz-worker.cebula/husarz-worker.bur",0,0,0)==1,"Nie uruchomiono wnuka");
    bws_zakoncz_proces();for(;;){}
}
'''
grandchild=r'''
extern "C" __attribute__((noreturn)) void _start(){
    uint64_t s=bws_wywolaj(BWS_SOCKET_CREATE,1,0,0,0);
    CHECK_BWS(EXPECT_NETWORK ? s!=0 : s==0,"Nieprawidlowe prawo sieci wnuka po smierci rodzica");
    uint64_t create=bws_wywolaj(BWS_UTWORZ_PLIK,(uint64_t)"/uzytkownicy/pzb-proba.txt",0,0,0);
    CHECK_BWS(EXPECT_NETWORK ? create!=0 : create==0,"Nieprawidlowe prawo zapisu wnuka");
    log_s(EXPECT_NETWORK ? "[PZB-BASELINE] WNUK_SIEC_I_ZAPIS\n":"[PZB-DOMAIN] WNUK_ODMOWA_SIECI_I_ZAPISU\n");
    if(s)bws_wywolaj(BWS_SOCKET_CLOSE,s,0,0,0);
    bws_zakoncz_proces();for(;;){}
}
'''
# Wylacznie testowy zaufany fixture rozruchowy otrzymuje INSPEKCJE.
# Zwykle aplikacje nie otrzymuja zadnego dodatkowego prawa.
wm=texts['wm_src'].rsplit('extern "C" __attribute__((noreturn)) void _start() {',1)[0]+r'''
#include "jadro/bws/tarcza.h"
#include "jadro/bws/procesy_migawka.h"
static Tarcza::Migawka m;
static struct {BwsProcesyNaglowek n;BwsProcesInfoV2 wpisy[16];} procesy;
static void log_s(const char* s){bws_wywolaj(1,(uint64_t)s,0,0,0);}
#define C(c) do{if(!(c)){log_s("[PZB-AUTHORIZED] FAIL\n");for(;;){};}}while(0)
extern "C" __attribute__((noreturn)) void _start(){
    C(bws_wywolaj(112,(uint64_t)&m,sizeof m,1,0)==1);
    C(bws_wywolaj(112,0,sizeof m,1,0)==3);
    C(bws_wywolaj(112,0xFFFFFFFF80000000ULL,~0ULL,1,0)==3);
    C(bws_wywolaj(112,0x400000000000ULL,sizeof m,1,0)==3);
    C(bws_wywolaj(112,(uint64_t)&_start,sizeof m,1,0)==3);
    C(bws_wywolaj(112,(uint64_t)&m,1,1,0)==3);
    C(bws_wywolaj(112,(uint64_t)&m,sizeof m,2,0)==4);
    C(bws_wywolaj(112,0x7fffffffffffULL,sizeof m,1,0)==3);
    uint64_t heap=bws_wywolaj(35,4096,0,0,0);C(heap!=0);
    C(bws_wywolaj(112,heap+4096-8,sizeof m,1,0)==3);
    uint64_t start=bws_wywolaj(60,0,0,0,0);
    for(unsigned i=0;i<16;++i)C(bws_wywolaj(103,(uint64_t)&procesy,sizeof procesy,2,0)==1);
    uint64_t duration=bws_wywolaj(60,0,0,0,0)-start;
    char perf[96]="[PZB-PERF] BWS103_16_NS=";unsigned pos=0;while(perf[pos])++pos;
    char digits[24];unsigned n=0;do{digits[n++]=char('0'+duration%10);duration/=10;}while(duration);
    while(n)perf[pos++]=digits[--n];perf[pos++]='\n';perf[pos]=0;log_s(perf);
    log_s("[PZB-AUTHORIZED] INVALID_POINTERS_PASS\n");
    bws_wywolaj(10,(uint64_t)"/programy/test.cebula/test.bur",0,0,0);
    for(;;)bws_wywolaj(60,0,0,0,0);
}
'''
if runtime:
    child=r'''
extern "C" __attribute__((noreturn)) void _start(){
    char arg[32]={};CHECK_BWS(bws_wywolaj(45,(uint64_t)arg,sizeof arg,0,0)>0,"Brak argumentu IPC");
    uint64_t ep=0;for(unsigned i=0;i<16;++i)ep=(ep<<4)|(arg[i]<='9'?arg[i]-'0':arg[i]-'a'+10);
    uint64_t s=bws_wywolaj(79,1,0,0,0);CHECK_BWS(s!=0,"Nie utworzono gniazda przed cofnieciem");
    uint8_t ip[4]={10,0,2,2};CHECK_BWS(bws_wywolaj(80,s,(uint64_t)ip,SERVER_PORT,0)==1,"Nie nawiazano TCP");
    BwsIoResult result={};const char before[]="przed",after[]="po";
    CHECK_BWS(bws_wywolaj(81,s,(uint64_t)before,5,(uint64_t)&result)==1&&result.bajty==5,"Brak wysylki przed cofnieciem");
    char text[64]={};CHECK_BWS(bws_wywolaj(5,(uint64_t)"/cytaty.txt",(uint64_t)text,sizeof text,0)>0,"Brak odczytu przed cofnieciem");
    log_s("[PZB-RUNTIME] TCP_I_ODCZYT_PRZED_COFlNIECIEM\n");
    CHECK_BWS(bws_wywolaj(10,(uint64_t)"/programy/husarz-worker.cebula/husarz-worker.bur",0,0,0)==1,"Brak dziecka wyzwalajacego kontrolowana zmiane");
    CHECK_BWS(bws_wywolaj(81,s,(uint64_t)after,2,(uint64_t)&result)==0,"Wysylka po cofnieciu");
    CHECK_BWS(bws_wywolaj(79,1,0,0,0)==0,"Nowe gniazdo po cofnieciu");
    CHECK_BWS(bws_wywolaj(5,(uint64_t)"/cytaty.txt",(uint64_t)text,sizeof text,0)==0,"Odczyt po cofnieciu");
    const char data[]="gotowe";BwsIpcWyslij msg={1,0,0,(uint64_t)data,sizeof data,0};
    CHECK_BWS(bws_wywolaj(69,ep,(uint64_t)&msg,0,0)==1,"IPC po cofnieciu nie powinno byc wylaczone");
    log_s("[PZB-RUNTIME] COFNIECIE_PASS\n");bws_zakoncz_proces();for(;;){}
}
'''.replace('SERVER_PORT',str(port))
    wm=wm.replace('for(;;)bws_wywolaj(60,0,0,0,0);',r'''
    bool checked=false;
    for(;;){
        if(!checked&&bws_wywolaj(112,(uint64_t)&m,sizeof m,1,0)==1){
            for(unsigned i=0;i<m.liczba;++i)if(m.wpisy[i].bws==81&&m.wpisy[i].kategoria==Tarcza::JAWNE_OGRANICZENIE){
                uint64_t s=bws_wywolaj(79,1,0,0,0);C(s!=0);bws_wywolaj(83,s,0,0,0);
                log_s("[PZB-RUNTIME] INNY_PROCES_ODZYSKAL_TCP\n");checked=true;break;
            }
        }
        bws_wywolaj(60,0,0,0,0);
    }
''')
def build(name,source,linker):
    src=OUT/(name+'.cpp');src.write_text(source)
    obj=OUT/(name+'.o');elf=OUT/(name+'.elf');binary=OUT/(name+'.bin')
    run_cmd([*flags,'-c',str(src),'-o',str(obj)])
    run_cmd(['x86_64-linux-gnu-ld','--gc-sections','-T',linker,'-nostdlib','-no-pie','--undefined=__stack_chk_guard','--undefined=__stack_chk_fail',str(obj),'bursztyn_gui.o','-o',str(elf)])
    run_cmd(['x86_64-linux-gnu-objcopy','-O','binary',str(elf),str(binary)])
    run_cmd(['python3','narzedzia/kompresuj_blob.py',str(binary),str(binary)+'.bz'])
    run_cmd(['x86_64-linux-gnu-ld','-r','-b','binary',name+'.bin.bz','-o',name+'_blob.o'],cwd=OUT)
    return str(OUT/(name+'_blob.o'))
replacements={'menedzer_okien_blob.o':build('menedzer_okien',wm,'programy/menedzer_okien/menedzer_okien_linker.ld'),
'test_blob.o':build('test',prefix+parent,'programy/test/test_linker.ld'),
'przegladarka_blob.o':build('przegladarka',prefix+child.replace('EXPECT_NETWORK','0' if restricted else '1'),'programy/test/test_linker.ld'),
'husarz_worker_blob.o':build('husarz_worker',prefix+grandchild.replace('EXPECT_NETWORK','0' if restricted or runtime else '1'),'programy/test/test_linker.ld')}
fixture=OUT/'fixture.cpp'
fixture.write_text(r'''
#include "jadro/bws/pzb_domeny.h"
#include "jadro/bws/scheduler.h"
#include "jadro/bws/uruchamianie_polityka.h"
extern "C" bool real_init(int,uint64_t,uint8_t) asm("__real__ZN9PzbDomeny11inicjalizujEimh");
extern "C" bool wrap_init(int pid,uint64_t base,uint8_t level) asm("__wrap__ZN9PzbDomeny11inicjalizujEimh");
extern "C" bool wrap_init(int pid,uint64_t base,uint8_t level){
    if(uruchamianie::rowne(tablica_procesow[pid].sciezka_pliku,"/menedzer_okien.bur"))base|=PRAWO_INSPEKCJA_BEZPIECZENSTWA;
    if(!real_init(pid,base,level))return false;
#if RESTRICT_TEST
    if(uruchamianie::rowne(tablica_procesow[pid].sciezka_pliku,"/programy/test.cebula/test.bur")){
        PzbDomeny::Tozsamosc t{uint32_t(pid),scheduler_generacja_procesu(pid)};
        auto* p=PzbDomeny::tabela.proces(t);
        if(!p||!PzbDomeny::zastosuj(t,p->domena,PzbDomeny::DOZWOLONE))return false;
    }
#endif
#if RUNTIME_TEST
    if(uruchamianie::rowne(tablica_procesow[pid].sciezka_pliku,"/programy/husarz-worker.cebula/husarz-worker.bur")){
        PzbDomeny::Tozsamosc t{uint32_t(pid),scheduler_generacja_procesu(pid)};
        auto* p=PzbDomeny::tabela.proces(t);if(!p||!PzbDomeny::zastosuj(t,p->domena,PzbDomeny::DOZWOLONE))return false;
    }
#endif
    return true;
}
''')
run_cmd([*flags,'-DRESTRICT_TEST='+('1' if restricted else '0'),'-DRUNTIME_TEST='+('1' if runtime else '0'),'-c',str(fixture),'-o',str(OUT/'fixture.o')])
objs=get_make_objs()
if 'fpu_probe_blob.o' not in objs:objs.append('fpu_probe_blob.o')
kernel=OUT/'kernel.bin'
run_cmd(['x86_64-linux-gnu-g++-13','-T','jadro/arch/linker.ld','-nostdlib','-no-pie','-static','-Wl,-z,noexecstack','-Wl,-z,max-page-size=0x1000','-Wl,--build-id=none','-o',str(kernel),*[replacements.get(o,o) for o in objs],str(OUT/'fixture.o'),'-Wl,--wrap=_ZN9PzbDomeny11inicjalizujEimh','-lgcc'])
iso_dir=OUT/'iso'
shutil.copytree(ROOT/'isodir',iso_dir,dirs_exist_ok=True)
shutil.copyfile(kernel,iso_dir/'boot/system_operacyjny.bin')
(iso_dir/'boot/grub/grub.cfg').write_text('set timeout=0\nmenuentry "PZB test" {\ninsmod all_video\nset gfxpayload=keep\nmultiboot2 /boot/system_operacyjny.bin\nboot\n}\n')
iso=OUT/'test.iso';run_cmd(['grub-mkrescue','-o',str(iso),str(iso_dir),'--xorriso=xorriso'])
shutil.copyfile(OVMF_SRC,OUT/'OVMF.fd')
log=OUT/'serial.txt'
log.write_text('')  # Kazdy przebieg musi czytac wylacznie swiezy log.
cmd=['qemu-system-x86_64','-machine','pc,hpet=on','-cpu','max','-accel','tcg,thread=single','-m','2G','-vga','std','-global','VGA.vgamem_mb=64','-display','none','-drive',f'if=pflash,format=raw,file={OUT}/OVMF.fd','-drive',f'if=none,id=media,format=raw,readonly=on,file={iso}','-device','ide-cd,drive=media,bus=ide.0,bootindex=1','-serial',f'file:{log}','-no-reboot']
if runtime:cmd+=['-netdev','user,id=n1','-device','e1000,netdev=n1']
proc=subprocess.Popen(cmd,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
try:
    end=time.monotonic()+90
    while time.monotonic()<end:
        data=log.read_text(errors='replace') if log.exists() else ''
        if (('WNUK_ODMOWA_SIECI_I_ZAPISU' if restricted or runtime else 'WNUK_SIEC_I_ZAPIS') in data and 'MARTWY_NADAWCA_BEZ_AUTORYTETU' in data) or '[BWS-ABUSE-FAIL]' in data or '[PZB-AUTHORIZED] FAIL' in data:break
        time.sleep(.2)
    assert 'MARTWY_NADAWCA_BEZ_AUTORYTETU' in data and 'INVALID_POINTERS_PASS' in data and 'RODZIC_BEZ_SIECI' in data and '[BWS-ABUSE-FAIL]' not in data and '[PZB-AUTHORIZED] FAIL' not in data,data[-3000:]
    assert ('WNUK_ODMOWA_SIECI_I_ZAPISU' if restricted or runtime else 'WNUK_SIEC_I_ZAPIS') in data,data[-3000:]
    if runtime:
        assert 'COFNIECIE_PASS' in data and 'INNY_PROCES_ODZYSKAL_TCP' in data,data[-3000:]
        assert bytes(received)==b'przed',repr(bytes(received))
        print('PASS: aktywne TCP przed cofnieciem, odmowa wysylki po cofnieciu, inny proces odzyskal zasob; serwer odebral tylko przed')
    print('PASS: rzeczywisty BWS 112 autoryzowany, bledne wskazniki; ograniczenie_od_startu=' + str(restricted) + '; runtime=' + str(runtime) + '; dziecko i wnuk, siec i pliki, smierc rodzica. Brak dowodu pelnej izolacji IPC.')

finally:
    proc.terminate();proc.wait(timeout=10)
    if server:server.close()

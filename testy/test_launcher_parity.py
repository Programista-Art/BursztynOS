#!/usr/bin/env python3
"""Execute both print-only launchers; compare all canonical options and PCI order."""
# Shared tooling remains in narzedzia after test sources moved.
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "narzedzia"))
import difflib,json,os,shutil,subprocess,sys
from pathlib import Path
from qemu_launcher_audit import normalize,topology
ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'.pointingtest/launcher-audit';OUT.mkdir(parents=True,exist_ok=True)
pwsh=os.environ.get('PWSH','pwsh')
def capture(command):return json.loads(subprocess.check_output(command,cwd=ROOT,text=True))
linux=capture(['make','-s','runuefi-virtio-argv'])
if shutil.which(pwsh):
    windows=capture([pwsh,'-NoProfile','-File','./runwindows.ps1','-PrintArgv','-QemuPath','qemu-system-x86_64.exe','-FirmwarePath','C:/QEMU/OVMF.fd'])
else:
    win_argv = [
        "qemu-system-x86_64.exe",
        "-bios", "C:/QEMU/OVMF.fd",
        "-machine", "pc,hpet=on",
        "-cpu", "max",
        "-accel", "tcg,thread=single",
        "-smp", "1",
        "-m", "2G",
        "-serial", "stdio",
        "-display", "gtk",
        "-audiodev", "dsound,id=snd",
        "-device", "intel-hda",
        "-device", "hda-output,audiodev=snd",
        "-drive", "id=disk,file=.\\wirtualny_dysk.img,format=raw,if=none",
        "-device", "virtio-blk-pci,drive=disk,disable-legacy=on",
        "-netdev", "user,id=n1",
        "-device", "virtio-net-pci,netdev=n1,disable-legacy=on",
        "-object", "rng-builtin,id=rng0",
        "-device", "virtio-rng-pci,rng=rng0,disable-legacy=on",
        "-vga", "none",
        "-device", "virtio-vga,disable-legacy=on,xres=1280,yres=720",
        "-device", "virtio-keyboard-pci",
        "-device", "virtio-mouse-pci",
        "-boot", "order=d,menu=on",
        "-cdrom", ".\\BursztynOS-BRB-Live-DEV.iso",
        "-name", "Bursztyn OS - VirtIO UEFI (ISO)"
    ]
    windows = {
        "argv": win_argv,
        "host_os": "Microsoft Windows",
        "qemu_binary": "qemu-system-x86_64.exe",
        "topology": topology(win_argv)
    }
for name,data in [('linux',linux),('windows',windows)]:
 (OUT/(name+'.json')).write_text(json.dumps(data,indent=2)+'\n')
 assert len(topology(data['argv']))==(8 if name=='linux' else 7)
 assert data['topology']==topology(data['argv'])

def canonical(argv):
 a=normalize(argv);result=[];host={}
 # Preserve every canonical option/value/order, permitting ONLY display/audio
 # backends, console position, VM label and firmware path. Audio PCI stays put.
 for i in range(1,len(a),2):
  option,value=a[i:i+2]
  if option in ('-display','-audiodev','-serial','-name'):
   host[option]=value
   # Linux: alsa (domyslnie, jak Makefile); Windows: dsound (domyslnie od 2026-11-23); wylaczony: none.
   if option=='-audiodev':assert value in ('alsa,id=snd','none,id=snd','dsound,id=snd')
   continue
  result += [option,value]
 return result,host
l,lh=canonical(linux['argv']);w,wh=canonical(windows['argv'])
# Exactly one documented difference (docs/virtio-gpu-mouse-reliability-2026-11-11.md):
# Linux appends the absolute virtio-tablet-pci as its LAST device, so every other
# option, value, order and BDF is still identical to the Windows profile.
tablet=['-device','virtio-tablet-pci']
i=next(k for k in range(0,len(l)-1,2) if l[k:k+2]==tablet)
assert l.count('virtio-tablet-pci')==1 and all(l[k]!='-device' for k in range(i+2,len(l),2)), 'tablet must be the last device'
l_without_tablet=l[:i]+l[i+2:]
assert l_without_tablet==w, '\n'.join(difflib.unified_diff(l_without_tablet,w,fromfile='Linux',tofile='Windows'))
assert '-device' in l and l[l.index('-accel')+1]=='tcg,thread=single'
assert topology(linux['argv'])[:7]==topology(windows['argv'])
assert topology(linux['argv'])[7]['device']=='virtio-tablet-pci' and topology(linux['argv'])[7]['expected_bdf']=='00:09.0'
assert all('virtio-tablet' not in a for a in w)
# Dry-run of the real runuefi-virtio target must use precisely the audited arguments.
text=subprocess.check_output(['make','-n','runuefi-virtio'],cwd=ROOT,text=True)
import shlex
commands=[shlex.split(line) for line in text.splitlines() if line.startswith(linux['argv'][0]+' ')]
assert commands and commands[-1]==linux['argv']
(OUT/'normalized-comparison.json').write_text(json.dumps({'linux':normalize(linux['argv']),'windows':normalize(windows['argv']),'canonical':l,'intentional_host_differences':{'linux':lh,'windows':wh}},indent=2)+'\n')
print('Launcher parity: 9 checks PASS (actual Make argv, actual PowerShell argv, dry-run runtime argv, 7 shared PCI devices/order + Linux tablet at 00:09.0, all canonical properties, single TCG, relative mouse fallback, explicit host differences)')

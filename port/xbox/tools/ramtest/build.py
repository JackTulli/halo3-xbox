"""Builds the memory test (ramtest.cpp), a program of its own: build-xbox-rxdk/ramtest/default.xbe.

Put it in a folder of its own on the console and start it. With no ramtest.txt beside it, it looks for the console's
highest good clock (about 45 minutes; after a freeze switch off and on and start it again: it goes on from there) and
keeps it in T:\\clock.txt, where the game finds it if halo3-xbox.txt has HALO3_XBOX_OVERCLOCK=1. The memory runs faster
too: a clock that passed can still damage what is written to the drive."""
import importlib.util,sys,subprocess,os
from pathlib import Path
S=Path(__file__).resolve().parent; R=S.parents[3]; H=R/"build-xbox-rxdk/ramtest"; H.mkdir(parents=True,exist_ok=True)
sp=importlib.util.spec_from_file_location("lx",R/"port/xbox/build/link-xbox-rxdk.py"); lx=importlib.util.module_from_spec(sp); sp.loader.exec_module(lx)
rx=lx.find_rxdk(None); src=(R/"port/xbox/build/link-xbox-rxdk.py").read_text()
real=lx.run_checked
def compile_(cmd,label,cwd=None): real([str(S/"ramtest.cpp") if c.endswith("rx_smoke_main.cpp") else str(H/"ramtest.obj") if c.endswith("rx_smoke_main.obj") else c for c in cmd],label)
lx.run_checked=compile_; lx.compile_smoke_main(R,rx,H); lx.run_checked=real
link,_=lx.find_linker(None); exe,mp,xbe=H/"ramtest.exe",H/"ramtest.map",H/"default.xbe"
real([link,"/nologo","/machine:x86","/subsystem:windows","/fixed:no","/base:0x00010000","/stack:0x20000","/opt:noicf","/incremental:no","/opt:ref","/nodefaultlib","/entry:mainCRTStartup",f"/libpath:{rx/'lib'}",f"/map:{mp}",f"/out:{exe}","/safeseh:no","/ignore:4210,4254,4078,4099",*lx.KERNEL_ALTERNATES,str(H/"ramtest.obj"),"libcmt.lib","oldnames.lib","xapilib.lib","d3d8.lib","d3dx8.lib","xgraphics.lib","xonline.lib","xboxkrnl.lib"],"link")
real([str(rx/"bin/patchsubsystem.exe"),"-i",str(exe),"-s","0x000E"],"subsystem")
real([str(rx/"bin/imagebld.exe"),f"/IN:{exe}",f"/OUT:{xbe}","/TESTNAME:Memory test","/TESTID:0x4D5307E6","/NOLIBWARN","/STACK:0x20000","/INITFLAGS:0x00000000"],"image")
b=xbe.read_bytes(); print("flags at 0x124: %x"%int.from_bytes(b[0x124:0x128],"little"),len(b)>>10,"KB")

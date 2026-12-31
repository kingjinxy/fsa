#!/usr/bin/env python3
"""Builds the port as a Wii disc image for a USB loader, from the linked port and the extracted
game in orig/ (USA G4SE01). The image holds game files: it stays under build/.

usage: tools/wii_disc.py fsa.dol   ->  build/wii/disc/XFSE01.wbfs
Needs DEVKITPPC, and Wiimms ISO Tools (wit): $WIT or ~/tools/wiimms-iso-tools/project/wit."""
import os, re, shutil, struct, subprocess, sys
from pathlib import Path

repo = Path(__file__).resolve().parent.parent
out = repo / 'build/wii/disc'
root = out / 'root'
disc_id = re.search(r'PORT_DISC_ID "(\w{6})"', (repo / 'include/wii/dvd_shim.h').read_text())[1]
gcc = os.environ['DEVKITPPC'] + '/bin/powerpc-eabi-'
wit = os.environ.get('WIT', str(Path.home() / 'tools/wiimms-iso-tools/project/wit'))
run = lambda *a: subprocess.run([str(x) for x in a], check=True)

shutil.rmtree(root, ignore_errors=True)
(root / 'sys').mkdir(parents=True)
# hard links: the files are only read
shutil.copytree(repo / 'orig/files', root / 'files', copy_function=os.link)
shutil.copy(sys.argv[1], root / 'sys/main.dol')

# the apploader: code and data in one piece at 0x81200000, behind its 32-byte header
(out / 'apploader.ld').write_text('SECTIONS { . = 0x81200000; .all : { *(.text*) *(.rodata*) *(.data*) *(.sdata*) '
                                  '*(.bss*) *(.sbss*) *(COMMON) } }\n')
run(gcc + 'gcc', '-O2', '-mcpu=750', '-meabi', '-mhard-float', '-msdata=none', '-ffreestanding', '-nostdlib',
    '-fno-common', '-e', 'apploader_entry', '-T', out / 'apploader.ld', repo / 'tools/wii_apploader.c',
    '-o', out / 'apploader.elf')
run(gcc + 'objcopy', '-O', 'binary', out / 'apploader.elf', out / 'apploader.bin')
code = (out / 'apploader.bin').read_bytes()
code += bytes(-len(code) % 32)
entry = struct.unpack_from('>I', (out / 'apploader.elf').read_bytes(), 0x18)[0]
(root / 'sys/apploader.img').write_bytes(struct.pack('>16sIIII', b'2026/12/30', entry, len(code), 0, 0) + code)

# disc header: ID, Wii magic, title; wit fills in the offsets of the DOL and file table
boot = bytearray(0x440)
boot[0:6] = disc_id.encode()
struct.pack_into('>I', boot, 0x18, 0x5D1C9EA3)
title = b'Four Swords Adventures (port)'
boot[0x20:0x20 + len(title)] = title
(root / 'sys/boot.bin').write_bytes(boot)

image = out / f'{disc_id}.wbfs'
run(wit, 'copy', root, image, '--wbfs', '--overwrite', '--ios', '58')
print(image)

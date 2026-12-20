"""Compile the real bootloader decision code against a fault-injecting flash."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
headers = ('sys/reent.h', 'bootloader_init.h', 'bootloader_utility.h',
           'bootloader_common.h', 'bootloader_flash_priv.h', 'esp_flash_encrypt.h',
           'esp_image_format.h', 'soc/rtc_cntl_reg.h')
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    for header in headers:
        target = path / header
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text('')
    exe = path / ('base-boot-test.exe' if os.name == 'nt' else 'base-boot-test')
    subprocess.run([os.environ.get('CC', 'cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-I', str(path), str(root / 'bootloader/tests/base_boot_test.c'), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)

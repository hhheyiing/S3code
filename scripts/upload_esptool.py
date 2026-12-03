"""Use esptool 5 for USB uploads while retaining PlatformIO's board settings."""
import os
import subprocess
import sys
from pathlib import Path

from SCons.Script import COMMAND_LINE_TARGETS, Import

Import('env')

if {'upload', 'uploadfs'} & set(COMMAND_LINE_TARGETS):
    if not env.subst('$UPLOAD_PORT'):
        from serial.tools import list_ports
        from SCons.Errors import UserError

        ports = [p.device for p in list_ports.comports() if (p.vid, p.pid) == (0x303A, 0x1001)]
        if not ports:
            raise UserError('ESP32 USB Serial/JTAG (303A:1001) not found. Connect the board via USB and retry Upload.')
        if len(ports) > 1:
            raise UserError('Multiple ESP32 USB ports: ' + ', '.join(ports) + '. Select one with upload_port or --upload-port.')
        env.Replace(UPLOAD_PORT=ports[0])

    version = '5.6.0'
    tool_dir = Path(env.subst('$PROJECT_DIR')) / '.pio' / 'tools' / ('esptool-' + version)
    python = tool_dir / ('Scripts/python.exe' if os.name == 'nt' else 'bin/python')
    marker = tool_dir / '.installed'
    if not python.exists() or not marker.exists():
        subprocess.check_call([sys.executable, '-m', 'venv', str(tool_dir)])
        subprocess.check_call([str(python), '-m', 'pip', 'install', 'esptool==' + version])
        marker.touch()

    # Keep PlatformIO's detected port, flash addresses, images and reset options.
    command = env['UPLOADCMD'].replace('"$PYTHONEXE" "$UPLOADER"', '"$UPLOAD_PYTHON" -m esptool')
    env.Replace(UPLOAD_PYTHON=str(python), UPLOADCMD=command)
    aliases = {name: name.replace('_', '-') for name in (
        '--flash_mode', '--flash_freq', '--flash_size', 'default_reset', 'hard_reset', 'write_flash'
    )}
    no_stub = '--no-stub' in env.GetProjectOption('upload_flags', [])
    env.Replace(UPLOADERFLAGS=[aliases.get(flag, flag) for flag in env['UPLOADERFLAGS']
                               if not (no_stub and flag == '-z')])

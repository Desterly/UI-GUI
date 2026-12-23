// A Python program that looks into print files. It runs as a separate process, so that a damaged archive can never
// take the interface down with it.

#pragma once

// This helper executes in the firmware's Python interpreter. It reads archive members
// in place and leaves extraction and package validation to the firmware print service.
inline constexpr char preview_script[] = R"PY(
import base64
import json
from pathlib import Path
from pathlib import PurePosixPath
import re
import sys
import zipfile
import xml.etree.ElementTree as ET

PNG_LIMIT = 640 * 1024
TEXT_LIMIT = 512 * 1024
PNG_MAGIC = b'\x89PNG\r\n\x1a\n'

def resolve(root, path, base=None):
    p = PurePosixPath(path)
    if p.is_absolute() or '..' in p.parts or not p.parts:
        raise ValueError('Invalid preview path')
    if base is None and p.parts[0] == '.udisk':
        root = (root / '.udisk').resolve(strict=True)
        p = PurePosixPath(*p.parts[1:])
    target = ((base or root) / p).resolve(strict=True)
    if not target.is_relative_to(root) or not target.is_file():
        raise ValueError('Preview file is outside the print directory')
    return target

def png(text, item):
    if len(text) <= PNG_LIMIT and text.startswith(PNG_MAGIC):
        width = int.from_bytes(text[16:20], 'big')
        height = int.from_bytes(text[20:24], 'big')
        if 0 < width <= 1024 and 0 < height <= 1024:
            item.update(png=text.hex(), width=width, height=height)

def embedded(data, item):
    matches = re.findall(rb'^; thumbnail begin ([0-9]+)x([0-9]+) [0-9]+\r?\n((?:; [A-Za-z0-9+/=]+\r?\n)+); thumbnail end', data, re.M)
    matches.sort(key=lambda group: abs(int(group[0]) - 240))
    for _, _, lines in matches:
        try:
            png(base64.b64decode(b''.join(line[2:] for line in lines.splitlines()), validate=True), item)
        except ValueError:
            continue
        if 'png' in item:
            return

def archive(path, selected):
    with zipfile.ZipFile(path) as z:
        members = z.infolist()
        if len(members) > 20000:
            raise ValueError('Too many archive entries')
        by_name = {}
        for member in members:
            pure = PurePosixPath(member.filename)
            if pure.is_absolute() or '..' in pure.parts or '\\' in member.filename:
                raise ValueError('Unsafe archive path')
            if member.filename in by_name:
                raise ValueError('Duplicate archive entries')
            by_name[member.filename] = member
        def get(name, max_bytes):
            info = by_name.get(name)
            return z.read(info) if info and info.file_size <= max_bytes else b''
        if path.suffix.lower() == '.zip':
            first = next((m for m in members if m.filename.lower().endswith('.gcode') and not m.is_dir()), None)
            if first is None:
                raise ValueError('No G-code in ZIP')
            plate = {'number': 1}
            with z.open(first) as gcode:
                embedded(gcode.read(TEXT_LIMIT), plate)
            return [plate]
        project_name = next((name for name in by_name if name.lower().endswith('project_settings.config')), '')
        project = json.loads(get(project_name, TEXT_LIMIT) or b'{}')
        if not isinstance(project, dict):
            raise ValueError('Unreadable project settings in 3MF')
        if 'Snapmaker U1' not in str(project.get('printer_model', '')):
            raise ValueError('This 3MF does not identify a Snapmaker U1 print')
        content = get('[Content_Types].xml', TEXT_LIMIT)
        if b'<Default Extension="gcode" ContentType="text/x.gcode"/>' not in content:
            raise ValueError('No sliced G-code in 3MF')
        by_plate = {}
        for name in by_name:
            m = re.fullmatch(r'(?:.*/)?plate_([1-9][0-9]?)\.gcode', name, re.I)
            if not m:
                continue
            number = int(m[1])
            if 1 <= number <= 35:
                if number in by_plate:
                    raise ValueError('Duplicate build plate numbers')
                by_plate[number] = name
        if not by_plate:
            raise ValueError('No selectable build plates')
        slice_name = next((n for n in by_name if n.lower().endswith('slice_info.config')), '')
        slice_info = get(slice_name, TEXT_LIMIT)
        properties = {}
        if slice_info and b'<!DOCTYPE' not in slice_info.upper() and b'<!ENTITY' not in slice_info.upper():
            try:
                for p in ET.fromstring(slice_info).iter('plate'):
                    meta = {v.get('key'): v.get('value') for v in p.findall('metadata')}
                    if not str(meta.get('index', '')).isdigit():
                        continue
                    tools = []
                    materials = []
                    filaments = []
                    for f in p.findall('filament'):
                        if (f.get('id') or '').isdigit() and 1 <= int(f.get('id')) <= 32:
                            tools.append(int(f.get('id')) - 1)
                            filaments.append([int(f.get('id')) - 1, f.get('type') or '', f.get('color') or ''])
                        if f.get('type'):
                            materials.append(f.get('type'))
                    properties[int(meta['index'])] = (sorted(set(tools)), ' / '.join(dict.fromkeys(materials)), filaments)
            except ET.ParseError:
                pass
        def texts(key):
            value = project.get(key)
            return [str(entry) for entry in value[:32]] if isinstance(value, list) else []
        result = [{'number': n, 'tools': properties.get(n, ([], '', []))[0],
                   'material': properties.get(n, ([], '', []))[1],
                   'filaments': properties.get(n, ([], '', []))[2],
                   'nozzles': texts('nozzle_diameter'), 'nozzle_types': texts('filament_volume_type')}
                  for n in sorted(by_plate)]
        if selected not in by_plate:
            selected = result[0]['number']
        item = next(value for value in result if value['number'] == selected)
        for pattern in (f'top_{selected}.png', f'plate_{selected}.png'):
            name = next((n for n in by_name if PurePosixPath(n).name.lower() == pattern), '')
            png(get(name, PNG_LIMIT), item)
            if 'png' in item:
                break
        if 'png' not in item:
            with z.open(by_plate[selected]) as gcode:
                embedded(gcode.read(TEXT_LIMIT), item)
        return result

def main():
    root = Path(sys.argv[1]).resolve(strict=True)
    relative = sys.argv[2]
    path = resolve(root, relative)
    if path.suffix.lower() in ('.zip', '.3mf'):
        return {'package': True, 'plates': archive(path, int(sys.argv[3]))}
    item = {'number': 1}
    thumbnail = sys.argv[4]
    if thumbnail and not relative.startswith('.udisk/'):
        try:
            target = resolve(root, thumbnail, path.parent)
            if target.stat().st_size <= PNG_LIMIT:
                png(target.read_bytes(), item)
        except (OSError, ValueError):
            pass
    if 'png' not in item:
        with path.open('rb') as f:
            embedded(f.read(TEXT_LIMIT), item)
    return {'plates': [item]}

try:
    print(json.dumps(main(), ensure_ascii=True))
except (OSError, ValueError, RuntimeError, zipfile.BadZipFile) as e:
    print(json.dumps({'error': str(e)[:240]}))
except Exception:
    # A file that breaks an assumption above must still produce an answer.
    print(json.dumps({'error': 'This file could not be read'}))
)PY";

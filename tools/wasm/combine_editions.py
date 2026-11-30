"""Combine two staged 95 editions, sharing byte-identical PAK records."""
import argparse
from collections import Counter
from hashlib import sha256
import json
import re
from pathlib import Path
import shutil
from zipfile import ZipFile, ZIP_DEFLATED


def pak_records(path, height, require_marker):
    """Return complete local ZIP records and the original central directory."""
    data = path.read_bytes()
    with ZipFile(path) as archive:
        marker_name = 'compiled/render-height.txt'
        if require_marker or marker_name in archive.namelist():
            if int(archive.read(marker_name)) != height:
                raise ValueError(f'Incorrect render height in {path}')
        offsets = sorted(entry.header_offset for entry in archive.infolist())
        offsets.append(archive.start_dir)
    if offsets[0] != 0:
        raise ValueError(f'Unexpected content before ZIP entries: {path}')
    return [data[a:b] for a, b in zip(offsets, offsets[1:])], data[offsets[-1]:]


def share_paks(items, output):
    archives = [pak_records(source, height, name.startswith("hd/")) for source, name, height in items]
    keys = [[sha256(record).digest() for record in records] for records, _ in archives]
    counts = Counter(key for archive_keys in keys for key in set(archive_keys))
    shared = {}
    plans = []
    with (output / 'common-resources.data').open('wb') as common:
        for (records, trailer), archive_keys, (_, name, _) in zip(archives, keys, items, strict=True):
            position = 0
            common_ranges = []
            local_ranges = []
            with (output / name).open('wb') as local:
                for key, record in zip(archive_keys, records, strict=True):
                    size = len(record)
                    if counts[key] > 1:
                        if key not in shared:
                            shared[key] = common.tell()
                            common.write(record)
                        common_ranges.append([shared[key], position, size])
                    else:
                        local_ranges.append([local.tell(), position, size])
                        local.write(record)
                    position += size
                local_ranges.append([local.tell(), position, len(trailer)])
                local.write(trailer)
                shared_path = '../common-resources.data' if '/' in name else './common-resources.data'
                plans.append({
                    'bytes': position + len(trailer),
                    'parts': [
                        {'path': './' + Path(name).name, 'bytes': local.tell(), 'ranges': local_ranges},
                        {'path': shared_path, 'ranges': sorted(common_ranges)},
                    ],
                })
        for plan in plans:
            plan['parts'][1]['bytes'] = common.tell()
    return plans


def read_config(root, filename, name):
    prefix = f'window.{name} = '
    source = (root / filename).read_text(encoding='utf-8').strip()
    if not source.startswith(prefix) or not source.endswith(';'):
        raise ValueError(f'Invalid web configuration in {root}')
    return json.loads(source[len(prefix):-1])


def combine(args):
    web_version = Path(__file__).with_name('web-version.txt').read_text(encoding='utf-8').strip()
    if not re.fullmatch(r'\d+\.\d+\.\d+', web_version):
        raise ValueError('Expected a numeric 95 web release version')
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=False)
    inputs = [
        (args.standard / 'pvz-perf.data', 'pvz-perf.data', 600),
        (args.hd_1200 or args.hd / 'pvz-perf.data', 'hd/pvz-perf.data', 1200),
    ]
    sources = {}
    editions = (
        ('standard', args.standard, output, './hd/index.html', '跳转高清版'),
        ('hd', args.hd, output / 'hd', '../index.html', '跳转低清版'),
    )
    for edition, source, destination, _, _ in editions:
        manifest = json.loads((source / 'web-build-manifest.json').read_bytes())
        if len([n for n in manifest['files'] if n.endswith('.wasm.gz')]) != 3:
            raise ValueError(f'Expected three Wasm runtimes in {source}')
        sources[edition] = {k: manifest[k] for k in ('source_commit', 'source_dirty')}
        for name in manifest['files']:
            if name.endswith('.data') or name == 'web-config.js':
                continue
            output_file = destination / name
            output_file.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source / name, output_file)

    configs = [read_config(source, 'web-config.js', 'PVZWebConfig') for _, source, _, _, _ in editions]
    bypass_modes = {config['bypassBilibiliChecks'] for config in configs}
    if len(bypass_modes) != 1:
        raise ValueError('Both editions must have the same Bilibili mode')
    if not configs[0]['bypassBilibiliChecks']:
        storage_id = configs[0].get('sharedStorageId', '')
        if not re.fullmatch(r'st_[a-z0-9]{16}', storage_id) or configs[1].get('sharedStorageId') != storage_id:
            raise ValueError('Both Bilibili editions need the same 95 shared storage ID')

    plans = share_paks(inputs, output)
    configurations = ({600: plans[0]}, {1200: plans[1]})
    for (_, source, destination, href, label), packs, config in zip(editions, configurations, configs, strict=True):
        if config['bypassBilibiliChecks']:
            config.pop('sharedStorageId', None)
        graphics = read_config(source, 'graphics-config.js', 'PVZGraphicsConfig')
        graphics['version'] = web_version
        (destination / 'graphics-config.js').write_text(
            'window.PVZGraphicsConfig = ' + json.dumps(graphics) + ';\n', encoding='utf-8')
        readme = destination / 'README.txt'
        _, _, contents = readme.read_text(encoding='utf-8').partition('\n')
        readme.write_text(f'PvZ 95 Web v{web_version}\n{contents}', encoding='utf-8')
        config['editionSwitch'] = {'href': href, 'label': label}
        config['renderHeight'] = next(iter(packs))
        config['renderPacks'] = packs
        (destination / 'web-config.js').write_text(
            'window.PVZWebConfig = ' + json.dumps(config, ensure_ascii=False, separators=(',', ':')) + ';\n',
            encoding='utf-8')

    files = {p.relative_to(output).as_posix(): {
        'bytes': p.stat().st_size,
        'sha256': sha256(p.read_bytes()).hexdigest(),
    } for p in sorted(output.rglob('*')) if p.is_file()}
    manifest = output / 'web-build-manifest.json'
    manifest.write_text(json.dumps({'version': web_version, 'editions': sources, 'files': files}, indent=2) + '\n', encoding='utf-8')
    with ZipFile(args.zip, 'x', ZIP_DEFLATED, compresslevel=9) as archive:
        for name in [*files, manifest.name]:
            archive.write(output / name, name)
    with ZipFile(args.zip) as archive:
        broken = archive.testzip()
        if broken:
            raise ValueError(f'CRC check failed: {broken}')
    print(json.dumps({'zip_bytes': args.zip.stat().st_size, 'wasm_runtimes': 6,
                      'under_140MB': args.zip.stat().st_size <= 140_000_000}))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ('standard', 'hd', 'output', 'zip'):
        parser.add_argument('--' + option, type=Path, required=True)
    parser.add_argument('--hd-1200', type=Path, help='Optional 1200p replacement PAK')
    combine(parser.parse_args())

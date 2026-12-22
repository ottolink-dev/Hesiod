#!/usr/bin/env python3
"""Compare actual ExportAsset paths in fresh processes with fixed source tile size.

Use the same built application for both modes. Runtime validation rejects logged
errors even if the batch command exits successfully. RSS includes the whole graph.
"""
import argparse
import hashlib
import json
import platform
import re
import struct
import subprocess
import sys
from pathlib import Path

from memory_study import prepare_run, measure_process, validate_run
from overnight_fixtures import attributes
from hsd.builder import Graph, Project

ROOT = Path(__file__).resolve().parents[2]


def fixture(catalog, terrain, stream):
    graph = Graph(config={'shape': (512, 512), 'tiling': (2, 2), 'overlap': 0.0})
    source = 'GaussianPulse' if terrain == 'hill' else 'White'
    values = {'radius': 0.22, 'center': [0.4, 0.5]} if terrain == 'hill' else {'seed': 42}
    graph.add_node('source', source, attributes(catalog, source, values))
    graph.add_node('color', 'ColorizeGradient', attributes(catalog, 'ColorizeGradient'))
    graph.link('source', 'output', 'color', 'level')
    graph.add_node('export', 'ExportAsset', attributes(catalog, 'ExportAsset', {
        'auto_export': True, 'fname': 'exports/result', 'pattern': '{FILENAME}.{EXT}',
        'mesh_type': 0, 'export_format': 11, 'fit_boundaries': True,
        'stream_export': stream, 'max_error': 0.0005,
    }))
    graph.link('source', 'output', 'export', 'elevation')
    graph.link('color', 'texture', 'export', 'texture')
    project = Project(); project.add_graph(graph)
    data = project.to_hsd()
    expected = [{'graph': 'graph', 'id': n['id'], 'type': n['label']}
                for n in data['graph_manager']['graph_nodes']['graph']['nodes']]
    return data, expected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--binary', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--sizes', type=int, nargs='+', default=[512, 1024, 2048])
    parser.add_argument('--repeats', type=int, default=3)
    parser.add_argument('--terrains', nargs='+', choices=['hill', 'noise'], default=['hill', 'noise'])
    args = parser.parse_args()
    if any(n < 256 or n % 256 for n in args.sizes) or args.repeats < 1:
        parser.error('sizes must be positive multiples of 256; repeats must be positive')
    args.output.mkdir(parents=True, exist_ok=False)
    catalog = json.loads((ROOT / 'Hesiod/data/node_documentation.json').read_text())
    def revision(path):
        return subprocess.check_output(['git', '-C', str(path), 'rev-parse', 'HEAD'], text=True).strip()
    with args.binary.open('rb') as binary:
        binary_hash = hashlib.file_digest(binary, 'sha256').hexdigest()
    provenance = {'binary': str(args.binary.resolve()), 'binary_sha256': binary_hash,
                  'platform': platform.platform(), 'hesiod_base': revision(ROOT),
                  'highmap_base': revision(ROOT / 'external/HighMap'),
                  'source_note': 'Working-tree changes are recorded separately with source checksums.',
                  'source_tile_shape': [256, 256], 'storage': 'VA_DISK_LRU_STREAM',
                  'threads': 1, 'repeats': args.repeats, 'sizes': args.sizes,
                  'rss_scope': 'Whole process, including graph inputs and application startup; excludes filesystem page cache.'}
    (args.output / 'provenance.json').write_text(json.dumps(provenance, indent=2) + '\n')
    runs = []
    for terrain in args.terrains:
        for size in args.sizes:
            for repeat in range(args.repeats):
                # Alternate order to reduce systematic time/order bias.
                for stream in ([False, True] if repeat % 2 == 0 else [True, False]):
                    mode = 'stream' if stream else 'existing'
                    folder = args.output / f'{terrain}-{size}-{mode}-{repeat + 1}'
                    graph, expected = fixture(catalog, terrain, stream)
                    command, env = prepare_run(folder, args.binary, graph, size, size // 256, 0,
                                               'disk-sequential', threads=1)
                    result = measure_process(command, folder, env, timeout=600, max_rss_mib=24000)
                    if result['app_exit'] != 0 or result['failure_kind']:
                        raise RuntimeError(f'{folder}: failed process: {result}')
                    validation = validate_run(folder, expected, size, size // 256, 0, export=True)
                    exports = list((folder / 'exports').glob('*'))
                    if len(exports) != 3 or sorted(p.suffix for p in exports) != ['.glb', '.png', '.png']:
                        raise RuntimeError(f'{folder}: expected GLB and two PNGs')
                    glb = next(p for p in exports if p.suffix == '.glb')
                    with glb.open('rb') as source:
                        magic, version, length, json_size, kind = struct.unpack('<5I', source.read(20))
                        if (magic, version, kind) != (0x46546c67, 2, 0x4e4f534a) or length != glb.stat().st_size:
                            raise RuntimeError(f'{glb}: invalid GLB header')
                        document = json.loads(source.read(json_size))
                    generator = document['asset'].get('generator', '')
                    if ('HighMap streaming export' in generator) != stream:
                        raise RuntimeError(f'{glb}: did not execute requested exporter: {generator}')
                    surface = None
                    if stream:
                        match = re.search(r'ExportAsset streamed: vertices=(\d+), triangles=(\d+), sample_checks=(\d+), max_height_error=([0-9.eE+-]+)', (folder / 'app.log').read_text())
                        if not match or int(match[3]) < size * size or float(match[4]) > 0.000502001:
                            raise RuntimeError(f'{folder}: missing or failed streamed surface validation')
                        surface = {'vertices': int(match[1]), 'triangles': int(match[2]),
                                   'sample_checks': int(match[3]), 'max_height_error': float(match[4])}
                    fingerprints = {}
                    for path in exports:
                        with path.open('rb') as source:
                            digest = hashlib.file_digest(source, 'sha256').hexdigest()
                        fingerprints[path.name] = {'bytes': path.stat().st_size, 'sha256': digest}
                    row = {'terrain': terrain, 'size': size, 'mode': mode, 'repeat': repeat + 1,
                           'measurement': result, 'validation': validation, 'surface': surface,
                           'exports': fingerprints}
                    runs.append(row)
                    (args.output / 'runs.json').write_text(json.dumps(runs, indent=2) + '\n')
                    print(json.dumps({'terrain': terrain, 'size': size, 'mode': mode,
                                      'repeat': repeat + 1, 'measurement': result}), flush=True)
    print(f'Completed {len(runs)} validated application runs', flush=True)


if __name__ == '__main__':
    main()

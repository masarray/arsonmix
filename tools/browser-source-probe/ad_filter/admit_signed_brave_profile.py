#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Verify and preserve the exact input from an authenticated isolated Brave client.
Not a public-release authorization. Capture's official pinned installer gate is separate.
"""
import argparse
import hashlib
import json
import sys
import zipfile
from pathlib import Path
from capture_brave_reference_profile import CATALOG_BLOB, VERSION
from prepare_brave_catalog import CATALOG_REV, MAX_CATALOG, prepare
from stage_packaged_brave_profile import RESOURCE_ID
from verify_document_profile import MAX_LIST_BYTES, MAX_RESOURCE_BYTES, read_pinned, verify

BASELINE = Path(__file__).with_name('fixtures') / 'brave-production-baseline.json'
INSTALLER_SHA = '6544386e14d53d54b4c029c4ce80d8c2f1eb74095df029fea5c8a1880ae6af21'
# Canonical packaging scope is shared by both admission and archive verification.
sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "scripts"))
from brave_source_archive import SCOPE


def digest(data):
    return hashlib.sha256(data).hexdigest()


def version(v):
    if not isinstance(v, str) or not VERSION.fullmatch(v):
        raise ValueError('invalid component version')
    return tuple(map(int, v.split('.')))


def snapshot(root, expected):
    manifest_path = root / 'profile.json'
    with (root / 'catalog.json').open('rb') as f:
        catalogue = f.read(MAX_CATALOG + 1)
    if (not 0 < len(catalogue) <= MAX_CATALOG or
            hashlib.sha1(f'blob {len(catalogue)}\0'.encode() + catalogue).hexdigest() != CATALOG_BLOB):
        raise ValueError('catalogue is not the pinned official Git object')
    profile = json.loads(read_pinned(manifest_path, expected, 64 * 1024))
    verify(manifest_path, expected)
    origin = profile.get('provenance', {})
    if (origin.get('catalog_revision') != CATALOG_REV or
            origin.get('catalog_sha256') != digest(catalogue) or
            origin.get('acquisition') != 'official-brave-isolated-profile' or
            origin.get('production_authorized') is not False):
        raise ValueError('not an official profile capture')
    selected = prepare(catalogue, digest(catalogue))['components']
    if len(profile['lists']) != len(selected):
        raise ValueError('official component count differs')
    payloads = {}
    for found, wanted in zip(profile['lists'], selected):
        if (found.get('upstream_component') != wanted['upstream_component'] or
                found.get('upstream_first_party') != wanted['upstream_first_party'] or
                found.get('permission_mask') != wanted['upstream_permission_mask'] or
                found['file'] != wanted['upstream_component'] + '-list.txt'):
            raise ValueError('official component classification differs')
        payloads[found['file']] = read_pinned(root / found['file'], found['sha256'], MAX_LIST_BYTES)
    res = profile['resources']
    if res['file'] != RESOURCE_ID + '-resources.json':
        raise ValueError('wrong official resource registry')
    payloads[res['file']] = read_pinned(root / res['file'], res['sha256'], MAX_RESOURCE_BYTES)
    reference = json.loads(BASELINE.read_text(encoding='utf-8'))
    baseline = reference['components']
    versions = origin.get('component_versions')
    if not isinstance(versions, dict) or set(payloads) != set(versions) or set(payloads) != set(baseline):
        raise ValueError('official profile component set differs')
    receipt = {}
    for name, contents in sorted(payloads.items()):
        reviewed = baseline[name]
        v, old = version(versions[name]), version(reviewed['version'])
        pinned = digest(contents)
        if v < old or (v == old and (pinned != reviewed['sha256'] or len(contents) != reviewed['bytes'])):
            raise ValueError('component rollback or same-version mutation: ' + name)
        receipt[name] = {'version': versions[name], 'sha256': pinned, 'bytes': len(contents)}
    return {
        'schema': 1, 'engine': 'adblock-rust-0.13.7', 'scope': SCOPE,
        'catalogRevision': CATALOG_REV, 'catalogSha256': digest(catalogue),
        'profileSha256': expected, 'installerSha256': INSTALLER_SHA,
        'baselineRun': reference['referenceRun'], 'components': receipt,
        'sources': {item['upstream_component']: item['source_urls'] for item in selected},
        'publicReleaseAuthorized': False,
    }, {'profile.json': read_pinned(manifest_path, expected, 64 * 1024), 'catalog.json': catalogue, **payloads}


def archive(root, expected, destination):
    receipt, files = snapshot(root, expected)
    if destination.exists():
        raise ValueError('refuse to replace archived source')
    files['SOURCE_RECEIPT.json'] = (json.dumps(receipt, indent=2) + '\n').encode('utf-8')
    with zipfile.ZipFile(destination, 'x', compression=zipfile.ZIP_DEFLATED, compresslevel=6) as out:
        for name, content in sorted(files.items()):
            info = zipfile.ZipInfo(name, (1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            out.writestr(info, content)
    print('OFFICIAL_BRAVE_SNAPSHOT_ARCHIVED', expected, digest(destination.read_bytes()))


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('root', type=Path)
    cli.add_argument('profile_sha256')
    cli.add_argument('archive', type=Path)
    args = cli.parse_args()
    archive(args.root, args.profile_sha256, args.archive)

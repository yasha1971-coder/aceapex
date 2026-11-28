#!/usr/bin/env python3
"""Package saved H2.1 logs/inventories for PRIVATE yasha-context only.

Yakov's publication rule: the open PR gets tables, forecast/fact, scripts and a
shared path/size/SHA manifest. This packager's full output is private evidence;
do not publish it in an open PR. No packets, corpora, ELF or keys are included.

Run only after host timers finish and unchanged analyze.py reports COMPLETE on
the full private work tree. This script only reads saved bytes; no codec, timer,
SSH, cloud action, source mutation or private-evidence deletion is supported.
"""

import argparse
import datetime as dt
import gzip
import hashlib
import io
import json
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import tarfile


SIGNATURE = "[written by ChatGPT (AI) at the author's request; checked by the author]"
TOP = {'status.json', 'events.jsonl', 'host-start.json', 'host-end.json',
       'artifact-validation.json', 'known-answer.json', 'aa-control.json',
       'primary-grid.json', 'primary-progress.json'}
PAIR_FILES = {'request.json', 'result.json', 'started.json', 'receipt.json', 'stdout', 'stderr'}
REPORTS = {'analysis.json': 'analysis.json', 'TABLE.csv': 'TABLE.csv',
           'RESULTS.md': 'RESULTS.md', 'SHA256SUMS.txt': 'PRIVATE_SAVED_FILE_SHA256SUMS.txt'}
SECRET = re.compile(rb'-----BEGIN (?:[A-Z0-9 ]+ )?PRIVATE KEY-----|'
                    rb'\b(?:ghp_|github_pat_)[A-Za-z0-9_]{20,}|\bya29\.[A-Za-z0-9._-]{20,}|'
                    rb'"(?:refresh_token|access_token|private_key)"\s*:')


def need(value, reason):
    if not value:
        raise ValueError(reason)


def fingerprint(path):
    info = path.stat()
    return info.st_dev, info.st_ino, info.st_size, info.st_mtime_ns, info.st_ctime_ns


def regular(path):
    need(path.absolute() == path.resolve() and stat.S_ISREG(path.lstat().st_mode),
         'nonregular file or symlink path: ' + str(path))


def digest(path):
    regular(path)
    before = fingerprint(path)
    value = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(4 * 1024 * 1024), b''):
            value.update(block)
    need(before == fingerprint(path), 'file changed while hashing: ' + str(path))
    return dict(bytes=before[2], sha256=value.hexdigest())


def relative(name):
    need(isinstance(name, str) and name and '\\' not in name and
         all(character.isprintable() for character in name), 'control/backslash in relative path')
    value = PurePosixPath(name)
    canonical = name[:-1] if name.endswith('/') else name
    need(not value.is_absolute() and value.parts and '..' not in value.parts and
         value.as_posix() == canonical,
         'unsafe relative path: ' + name)
    return value


def public_host(name):
    parts = relative(name).parts
    if len(parts) == 1:
        return (name in TOP or name in ('stdout', 'stderr') or name.endswith(('.stdout', '.stderr'))
                or bool(re.fullmatch(r'(?:aa-d2_[a-z0-9_]+|known-answer-trial-[0-9]+)\.json', name)))
    if parts[0] == 'pairs':
        return parts[-1] in PAIR_FILES or (len(parts) > 2 and parts[-2] == 'cwd' and parts[-1].endswith('.tbb'))
    if parts[:2] == ('artifacts', 'evidence'):
        return True
    return parts == ('artifacts', 'bin', 'compile_commands.json')


def role(name):
    parts = relative(name).parts
    if parts[:2] == ('artifacts', 'prepared'):
        return 'private input/BWT/packet/restoration bytes'
    if parts[:2] == ('artifacts', 'bin') and parts[-1] != 'compile_commands.json':
        return 'private executable/library bytes'
    return 'saved log/metadata' if public_host(name) else 'private other saved file'


def write_json(path, value):
    with path.open('x', encoding='utf-8') as stream:
        json.dump(value, stream, sort_keys=True, indent=2)
        stream.write('\n')


def private_artifact_inventory(archive, host_inventory):
    records, seen, total = [], set(), 0
    with tarfile.open(archive, 'r:gz') as stream:
        for member_count, member in enumerate(stream, 1):
            need(member_count <= 10000, 'private artifact exceeds ten thousand members')
            parsed = relative(member.name)
            parts, canonical_name = parsed.parts, parsed.as_posix()
            need(parts[0] in ('evidence', 'prepared', 'bin') and canonical_name not in seen,
                 'unexpected/duplicate private artifact member')
            need(member.isdir() or member.isfile(), 'link/device in private artifact')
            seen.add(canonical_name)
            if member.isdir():
                need(member.size == 0, 'directory member contains payload bytes')
                continue
            need(member.name == canonical_name, 'noncanonical regular artifact member')
            total += member.size
            need(0 <= member.size <= 512 * 1024 * 1024 and total <= 2 * 1024 * 1024 * 1024,
                 'private artifact exceeds frozen extraction limits')
            source = stream.extractfile(member)
            need(source is not None, 'missing artifact member stream')
            value, actual = hashlib.sha256(), 0
            with source:
                for block in iter(lambda: source.read(4 * 1024 * 1024), b''):
                    value.update(block)
                    actual += len(block)
            need(actual == member.size, 'short private artifact member')
            record = dict(path=member.name, bytes=actual, sha256=value.hexdigest())
            corresponding = host_inventory.get('artifacts/' + member.name)
            need(corresponding is not None and all(corresponding[k] == record[k] for k in ('bytes', 'sha256')),
                 'private transport member differs from full audited host copy: ' + member.name)
            record.update(public_log=public_host('artifacts/' + member.name),
                          role=role('artifacts/' + member.name))
            records.append(record)
    return dict(files=sorted(records, key=lambda row: row['path']), total_uncompressed_file_bytes=total)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work', type=Path, required=True, help='full completed private host work tree')
    parser.add_argument('--analysis', type=Path, required=True, help='unchanged full analyze.py output directory')
    parser.add_argument('--cloud-artifact', type=Path, required=True, help='retained private C4 artifacts.tar.gz')
    parser.add_argument('--receipt', type=Path, action='append', default=[], help='explicit lifecycle/cost/failure log to include')
    parser.add_argument('--output', type=Path, required=True, help='fresh public bundle directory outside private inputs')
    args = parser.parse_args()
    work, analysis, archive, output = (path.absolute() for path in
                                     (args.work, args.analysis, args.cloud_artifact, args.output))
    need(work.is_dir() and work.resolve() == work and analysis.is_dir() and analysis.resolve() == analysis,
         'work/analysis must be nonsymlink directories')
    need(not output.exists() and output.resolve() == output and
         not output.is_relative_to(work) and not output.is_relative_to(analysis), 'unsafe/fresh output path')
    report_records = {name: digest(analysis / name) for name in REPORTS}
    original_bytes = (analysis / 'analysis.json').read_bytes()
    need(hashlib.sha256(original_bytes).hexdigest() == report_records['analysis.json']['sha256'],
         'private analysis changed while being loaded')
    original = json.loads(original_bytes)
    status = json.loads((work / 'status.json').read_bytes())
    need(status['status'] == original['status'] == 'COMPLETE' and (work / 'host-end.json').is_file(),
         'host timers/full private audit have not completed')
    need(original['h21_verdict'] in ('HIT', 'MISS') and not original['missing_evidence']
         and original['identity'] == status['identity'], 'incomplete/mismatched private audit')
    expected = original['saved_file_inventory']
    inventory, raw = {}, {}
    for path in sorted(work.rglob('*')):
        need(not path.is_symlink(), 'symlink anywhere in private work tree')
        if path.is_dir():
            continue
        name = path.relative_to(work).as_posix()
        record = digest(path)
        need(expected.get(name) == record, 'work bytes differ from completed private audit: ' + name)
        inventory[name] = dict(**record, role=role(name), public_log=public_host(name))
        if public_host(name):
            raw['host/' + name] = path
    need(set(inventory) == set(expected), 'private work file set changed after audit')
    before_archive = fingerprint(archive)
    transport = digest(archive)
    need(before_archive == fingerprint(archive), 'private C4 artifact changed during transport hashing')
    need(transport['sha256'] == original['cloud']['artifact_sha256'], 'private C4 transport differs')
    private_c4 = private_artifact_inventory(archive, inventory)
    need(before_archive == fingerprint(archive), 'private C4 artifact changed during inventory')
    for path in args.receipt:
        path = path.absolute()
        regular(path)
        need(path.suffix in ('.json', '.jsonl', '.stdout', '.stderr', '.csv', '.log', '.txt')
             and not any(part in ('_local', '.ssh', '.config') for part in path.parts),
             'receipt must be an explicitly curated publication-safe saved log')
        name = 'cloud-receipts/' + path.name
        need(name not in raw, 'duplicate public receipt basename')
        raw[name] = path
    # Publication is an explicit log whitelist, not a recursive cloud-attempt copy.
    # In particular _local contains SSH keys and DEV-2 source/input archives.
    raw_inventory = {}
    for name, path in sorted(raw.items()):
        rec = digest(path)
        need(rec['bytes'] <= 64 * 1024 * 1024, 'oversized publication log')
        need(not SECRET.search(path.read_bytes()), 'potential credential in public log; preserve privately and review: ' + name)
        raw_inventory[name] = rec
    output.mkdir(parents=True, exist_ok=False)
    bundle = output / 'raw-logs.tar.gz'
    with bundle.open('xb') as target:
        with gzip.GzipFile(filename='', mode='wb', fileobj=target, mtime=0) as compressed:
            with tarfile.open(fileobj=compressed, mode='w', format=tarfile.PAX_FORMAT) as tar:
                for name, path in sorted(raw.items()):
                    data = path.read_bytes()
                    need(dict(bytes=len(data), sha256=hashlib.sha256(data).hexdigest()) == raw_inventory[name],
                         'public log changed during packaging')
                    info = tarfile.TarInfo(name)
                    info.size, info.mode, info.mtime = len(data), 0o644, 0
                    info.uid = info.gid = 0
                    info.uname = info.gname = ''
                    tar.addfile(info, io.BytesIO(data))
    for source, destination in REPORTS.items():
        path = analysis / source
        regular(path)
        need(digest(path) == report_records[source], 'private report changed during packaging')
        shutil.copyfile(path, output / destination)
        need(digest(output / destination) == report_records[source], 'public report copy differs')
    write_json(output / 'PRIVATE_HOST_INVENTORY.json', inventory)
    write_json(output / 'PRIVATE_C4_ARTIFACT_INVENTORY.json', private_c4)
    write_json(output / 'PUBLIC_RAW_LOG_INVENTORY.json', raw_inventory)
    write_json(output / 'SOURCE_INVENTORY.json', original['source_inventory'])
    scope = SIGNATURE + '''

PRIVATE H2.1 package: saved native stdout/stderr, every attempt/request/result,
load/admission/order records, source and private-file inventories, and the full
auditor's retained report. No corpus/BWT/packet/ELF bytes are published here.

The original analyze.py COMPLETE result was produced on the full private tree.
It cannot return the same full verification from this thin bundle: its binary,
packet and restored-byte checks require the retained private C4 artifact and
host work. Inventoried hashes record identity, not public possession of bytes.
Public logs permit arithmetic/order/load review; no separate public arithmetic
replayer is included yet. This package does not claim whole-codec performance.
Keep the full output in private yasha-context. Only tables, forecast/fact,
scripts and a shared artifact manifest belong in the open PR.
'''
    (output / 'PUBLICATION_SCOPE.md').write_text(scope, encoding='utf-8')
    publication_files = {p.name: digest(p) for p in sorted(output.iterdir()) if p.is_file()}
    manifest = dict(schema='crown2-h21-publication-manifest-v1',
                    packed_utc=dt.datetime.now(dt.timezone.utc).isoformat(),
                    identity=original['identity'], private_audit_status='COMPLETE',
                    h21_verdict=original['h21_verdict'],
                    original_private_work=status['own_work'],
                    private_cloud_artifact=dict(**transport, retained_path=str(archive), published=False),
                    private_evidence_deleted=False, public_arithmetic_replay='NOT_IMPLEMENTED',
                    excluded_bytes_scope='prepared plaintext/BWT/packets/restorations and executable/library bytes',
                    public_files=publication_files, public_raw_files=len(raw),
                    private_host_files=len(inventory), private_c4_files=len(private_c4['files']),
                    deterministic_archive='sorted relative names; uid/gid/mtime zero; gzip mtime zero and empty filename',
                    packager_sha256=digest(Path(__file__).absolute())['sha256'])
    write_json(output / 'PUBLICATION_MANIFEST.json', manifest)
    final = {p.name: digest(p) for p in sorted(output.iterdir()) if p.is_file()}
    (output / 'SHA256SUMS.txt').write_text(''.join(rec['sha256'] + ' *' + name + '\n'
                                                for name, rec in sorted(final.items())), encoding='ascii')
    print(json.dumps(dict(status='PACKAGED_SAVED_LOGS_ONLY', output=str(output),
                          public_raw_files=len(raw), raw_archive=digest(bundle)), sort_keys=True))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())

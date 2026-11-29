#!/usr/bin/env python3
"""Strict H24 saved complete archive and option audit. No native execution."""
import argparse
import json
from pathlib import Path

from analyze_h23_cloud import Artifacts, analyze as analyze_archive_gate


def analyze(artifacts, expected_source, expected_calibration):
    return analyze_archive_gate(artifacts, expected_source, expected_calibration, stage='h24')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--artifacts', type=Path, required=True)
    parser.add_argument('--source-sha', required=True)
    parser.add_argument('--calibration', required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    result = analyze(Artifacts(args.artifacts), args.source_sha, args.calibration)
    with args.output.open('x', encoding='utf-8') as output:
        json.dump(result, output, sort_keys=True, indent=2)
        output.write('\n')
    print(json.dumps({k: result[k] for k in ('status', 'strict_portfolio_cap',
                                             'minimum_portfolio_bytes', 'novel_feasible')}))

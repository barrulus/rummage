#!/usr/bin/env python3
"""Report manual validation as commit statuses that PR protection can evaluate."""
import argparse
import json
import os
import subprocess

REQUIRED_JOBS = (
    'Build and check website',
    'Tests and lint',
    'Nix packages and installed checks',
    'Arch Linux package and clean install',
    'Debian 13 package and clean install',
    'openSUSE Tumbleweed package and clean install',
    'Fedora 45 package and clean install',
)


def api(path, payload=None):
    command = ['gh', 'api', path]
    if payload is not None:
        command += ['--method', 'POST', '--input', '-']
    return json.loads(subprocess.check_output(
        command, input=json.dumps(payload) if payload is not None else None, text=True))


def statuses(jobs, sha):
    """Missing, skipped, cancelled, or wrong-revision jobs cannot satisfy the gate."""
    result = {}
    for name in REQUIRED_JOBS:
        matches = [job for job in jobs if job['name'] == name]
        passed = (len(matches) == 1 and matches[0]['head_sha'] == sha
                  and matches[0]['status'] == 'completed'
                  and matches[0]['conclusion'] == 'success')
        result[name] = 'success' if passed else 'failure'
    return result


def report(repository, run_id, sha, pending=False, request=api):
    prefix = f'repos/{repository}'
    run = request(f'{prefix}/actions/runs/{run_id}')
    if (run['head_sha'] != sha or run['event'] != 'workflow_dispatch'
            or run['head_branch'] == 'main' or run['path'] != '.github/workflows/ci.yml'):
        raise ValueError('Status reporting requires this commit’s manual branch CI run')
    if pending:
        states = dict.fromkeys(REQUIRED_JOBS, 'pending')
    else:
        jobs = []
        page = 1
        while True:
            batch = request(f'{prefix}/actions/runs/{run_id}/jobs?filter=latest&per_page=100&page={page}')
            jobs.extend(batch['jobs'])
            if len(jobs) >= batch['total_count']:
                break
            if not batch['jobs']:
                raise ValueError('Incomplete workflow jobs response')
            page += 1
        states = statuses(jobs, sha)
    for name, state in states.items():
        request(f'{prefix}/statuses/{sha}', {
            'context': name,
            'state': state,
            'target_url': run['html_url'],
            'description': {
                'pending': 'Manual validation is running',
                'success': 'Manual validation passed for this commit',
                'failure': 'Required job did not complete successfully for this commit',
            }[state],
        })
        print(f'{name}: {state}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--pending', action='store_true')
    args = parser.parse_args()
    report(os.environ['GITHUB_REPOSITORY'], os.environ['GITHUB_RUN_ID'],
           os.environ['GITHUB_SHA'], args.pending)


if __name__ == '__main__':
    main()

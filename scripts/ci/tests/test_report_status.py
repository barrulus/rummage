import copy
import importlib.util
from pathlib import Path
import unittest

SPEC = importlib.util.spec_from_file_location(
    'report_status', Path(__file__).resolve().parents[1] / 'report-status.py')
report = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(report)
SHA = 'a' * 40


class ReportStatusTest(unittest.TestCase):
    def setUp(self):
        self.jobs = [dict(name=name, head_sha=SHA, status='completed', conclusion='success')
                     for name in report.REQUIRED_JOBS]
        self.run = dict(head_sha=SHA, event='workflow_dispatch', head_branch='feature',
                        path='.github/workflows/ci.yml', html_url='https://github.com/owner/repo/actions/runs/42')
        self.writes = []

    def request(self, path, payload=None):
        if payload is not None:
            self.writes.append((path, payload))
            return {}
        if '/jobs?' in path:
            return dict(jobs=self.jobs, total_count=len(self.jobs))
        return self.run

    def test_success_is_reported_for_the_exact_tested_commit(self):
        report.report('owner/repo', '42', SHA, request=self.request)
        self.assertEqual(len(self.writes), len(report.REQUIRED_JOBS))
        for path, payload in self.writes:
            self.assertEqual(path, f'repos/owner/repo/statuses/{SHA}')
            self.assertEqual(payload['state'], 'success')
            self.assertEqual(payload['target_url'], self.run['html_url'])

    def test_rerun_resets_every_required_status_to_pending(self):
        report.report('owner/repo', '42', SHA, pending=True, request=self.request)
        self.assertEqual({p['context'] for _, p in self.writes}, set(report.REQUIRED_JOBS))
        self.assertEqual({p['state'] for _, p in self.writes}, {'pending'})

    def test_failed_skipped_cancelled_running_and_stale_jobs_fail_closed(self):
        for change in ({'conclusion': 'failure'}, {'conclusion': 'skipped'},
                       {'conclusion': 'cancelled'}, {'status': 'in_progress'},
                       {'head_sha': 'b' * 40}):
            with self.subTest(change=change):
                jobs = copy.deepcopy(self.jobs)
                jobs[0].update(change)
                self.assertEqual(report.statuses(jobs, SHA)[jobs[0]['name']], 'failure')

    def test_missing_and_duplicate_jobs_fail_closed(self):
        name = self.jobs[0]['name']
        self.assertEqual(report.statuses(self.jobs[1:], SHA)[name], 'failure')
        self.assertEqual(report.statuses([*self.jobs, self.jobs[0]], SHA)[name], 'failure')

    def test_wrong_run_identity_cannot_publish(self):
        original = self.run.copy()
        for change in ({'head_sha': 'b' * 40}, {'event': 'push'},
                       {'head_branch': 'main'}, {'path': '.github/workflows/other.yml'}):
            with self.subTest(change=change):
                self.run = original | change
                with self.assertRaises(ValueError):
                    report.report('owner/repo', '42', SHA, request=self.request)
                self.assertEqual(self.writes, [])

    def test_jobs_are_paginated(self):
        def request(path, payload=None):
            if '/jobs?' in path:
                if path.endswith('page=1'):
                    return dict(jobs=[dict(name='unrelated')] * 100, total_count=107)
                return dict(jobs=self.jobs, total_count=107)
            return self.request(path, payload)
        report.report('owner/repo', '42', SHA, request=request)
        self.assertEqual({p['state'] for _, p in self.writes}, {'success'})

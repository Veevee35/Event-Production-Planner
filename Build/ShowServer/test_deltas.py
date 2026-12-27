"""Regression checks for compact desk synchronization. Uses a disposable DB."""
from pathlib import Path
import tempfile
import unittest

import server


class Cases(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.path = Path(directory.name) / 'operations.db'
        self.key = server.init(self.path, 'Operator')
        self.original = {'shows': [{'id': 's', 'name': 'Stage', 'venue': 'Hall',
                                    'events': [], 'items': []}], 'stock': []}
        self.initial = self.request('seed', tag='0', db=self.original)

    def request(self, action, **kw):
        return server.request(self.path, self.key, dict(kw, action=action))

    def test_round_trip_after_more_than_twelve_saves(self):
        expected = []
        ref = self.initial
        for index in range(15):
            edits = [[['shows', 0, 'events'], index, 0, [{'id': str(index)}]]]
            ref = self.request('save', changes=edits, **ref)
            expected.append(edits)
        edits = [[['shows', 0, 'events'], 3, 2, []], [['shows', 0, 'venue']],
                 [['shows', 0, 'name'], 'Main stage']]
        ref = self.request('save', changes=edits, **ref)
        expected.append(edits)
        changes = self.request('load', delta=1, since=self.initial['ticket'])
        self.assertEqual(changes, dict(ref, since=self.initial['ticket'], groups=expected))
        show = self.request('load')['db']['shows'][0]
        self.assertEqual(show['name'], 'Main stage')
        self.assertNotIn('venue', show)
        self.assertEqual([e['id'] for e in show['events']], [str(i) for i in range(15) if i not in (3, 4)])
        self.assertEqual(self.request('poll'), {'tag': ref['tag']})
        self.assertEqual(self.request('poll', delta=1), ref)

    def test_legacy_upgrade_and_missing_history(self):
        with server.connection(self.path) as db:
            db.execute('DROP TABLE sync_revision')
        server.upgrade(self.path)
        fresh = self.request('load', delta=1)
        self.assertEqual(fresh['db'], self.original)
        self.assertNotEqual(fresh['ticket'], self.initial['ticket'])
        with self.assertRaises(server.Problem) as err:
            self.request('save', changes=[[['selected'], 's']], **self.initial)
        self.assertEqual(err.exception.status, 412)
        server.upgrade(self.path)
        self.assertEqual(self.request('load', delta=1), fresh)
        # An older desktop still writes full records. No incomplete patch can
        # bridge that gap, even when a later client resumes compact edits.
        legacy = self.request('save', tag=fresh['tag'], db=self.original)
        self.request('save', changes=[[['selected'], 's']], **legacy)
        current = self.request('load', delta=1, since=fresh['ticket'])
        self.assertEqual(current['db']['selected'], 's')
        self.assertNotIn('groups', current)

    def test_edits_reject_invalid_targets_without_partial_commit(self):
        for invalid in ([['shows', -1], {}], [['shows', 0]], [['shows', True], {}],
                        [['stock'], 0, -1, []], [['selected', 'field'], True],
                        [['shows', 0, 'name'], ''], [[], {}], [['stock'], 0, 0, [{'key': ''}]]):
            with self.subTest(invalid=invalid), self.assertRaises(server.Problem):
                self.request('save', changes=[[['selected'], 's'], invalid], **self.initial)
        with self.assertRaises(server.Problem):
            self.request('save', tag='1', changes=[[['selected'], 's']])
        self.assertEqual(self.request('load', delta=1), dict(self.initial, db=self.original))

    def test_quote_decisions_are_still_protected(self):
        data = self.original
        data['shows'][0]['proposal'] = {'tiers': ['Small', 'Medium', 'Large'],
            'lines': [{'tier': 0, 'name': 'PA', 'qty': 1, 'price': 100, 'detail': '', 'option': 'included'}]}
        ref = self.request('save', tag='1', db=data)
        client = self.request('grant', role='client', show='s', name='Venue', days=1)
        self.request('publish', tag=ref['tag'], show='s', audience=client['id'],
                     design='Rehearsal', tier={'index': 0, 'amount': 100})
        revision = self.request('poll', delta=1)
        with self.assertRaises(server.Problem) as err:
            self.request('save', changes=[[['shows', 0, 'portal', 'quote', 'stage'], 'Approved']], **revision)
        self.assertEqual(err.exception.status, 409)
        self.assertEqual(self.request('load')['db']['shows'][0]['portal']['quote']['stage'], 'Pending')


if __name__ == '__main__':
    unittest.main(verbosity=2)

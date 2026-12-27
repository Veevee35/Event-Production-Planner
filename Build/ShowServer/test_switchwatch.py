import unittest
from unittest.mock import patch, Mock
from urllib.request import Request, urlopen
from urllib.error import HTTPError
import json
import switchwatch as watch


class WatchTests(unittest.TestCase):
    def test_targets_are_explicit(self):
        item = dict(address='172.20.1.2', ports=[dict(index=9, label='Uplink')])
        self.assertEqual(watch.configuration(dict(switches=[item])), {'172.20.1.2': {9: 'Uplink'}})
        for bad in [dict(item, address='localhost'), dict(item, address='224.0.0.1'), dict(item, ports=[]),
                    dict(item, ports=[dict(label='Uplink', index=None)]), dict(item, ports=item['ports'] * 2)]:
            with self.assertRaises(ValueError):
                watch.configuration(dict(switches=[bad]))

    @patch('switchwatch.subprocess.run')
    def test_get_reads_documented_counters_only(self, run):
        run.return_value = Mock(stdout=b'12\n1\n10000\n2\n3\n0\n0\n10\n', returncode=0)
        data = watch.read_batch('snmpget', '10.5.5.2', [1])
        self.assertEqual(data[1], (12, 1, 10000, 2, 3, 0, 0, 10))
        cmd = run.call_args.args[0]
        self.assertEqual(cmd[0], 'snmpget')
        self.assertIn('authPriv', cmd)
        self.assertIn('udp:10.5.5.2', cmd)
        self.assertEqual(cmd[-7:], [oid+'1' for oid in watch.FIELDS])
        run.return_value = Mock(stdout=b'No such instance\n', returncode=0)
        with self.assertRaises(ValueError):
            watch.read_batch('snmpget', '10.5.5.2', [1])

    def test_counter_reset_and_wrap(self):
        earlier = (1000, 1, 1000, 0, 50, 2, 3, 90)
        later = (1500, 1, 1000, 5000000, 10000050, 3, 5, 90)
        result = watch.measure('FOH', later, earlier, 5)
        self.assertEqual((result['rx'], result['tx'], result['errors']), (8, 16, 3))
        self.assertIsNone(watch.measure('FOH', earlier, later, 5)['rx'])
        self.assertIsNone(watch.measure('FOH', later[:-1]+(95,), earlier, 5)['rx'])
        self.assertIsNone(watch.measure('FOH', later, earlier, 110)['rx'])

    def test_loopback_requires_origin_and_session(self):
        with watch.ThreadingHTTPServer(('127.0.0.1', 0), watch.handler({'A': {'address': '10.1.2.3'}}, 'test-key')) as server:
            thread = watch.threading.Thread(target=server.serve_forever, daemon=True)
            thread.start()
            url = 'http://127.0.0.1:'+str(server.server_port)+'/v1/switches'
            headers = {'Origin': 'http://127.0.0.1:6500', 'Authorization': 'Bearer test-key'}
            try:
                with urlopen(Request(url, headers=headers), timeout=4) as response:
                    self.assertEqual(json.load(response), [{'address': '10.1.2.3'}])
                    self.assertEqual(response.headers['Access-Control-Allow-Origin'], headers['Origin'])
                for invalid in [dict(headers, Origin='https://example.org'), dict(headers, Authorization='None')]:
                    with self.assertRaises(HTTPError) as err:
                        urlopen(Request(url, headers=invalid), timeout=4)
                    self.assertEqual(err.exception.code, 403)
            finally:
                server.shutdown()
                thread.join()


if __name__ == '__main__':
    unittest.main()

"""Small smoke rehearsal with no external sockets or live keys."""
import json
import tempfile
import unittest
from pathlib import Path
from threading import Event

import rehearse


class Rehearsal(unittest.TestCase):
    def test_simulated_loss_reconnect_and_reports(self):
        with tempfile.TemporaryDirectory() as directory:
            opts=rehearse.parser().parse_args(['--output',directory,'--seconds','5','--loss','5'])
            data,out=rehearse.execute(opts,lambda message:None)
            self.assertFalse(data['problem'],data['problem'])
            self.assertTrue(data['databaseVerified'])
            self.assertEqual(len(data['reconnectMs']),1)
            self.assertGreater(data['omittedBeforeSend'],0)
            self.assertGreater(data['voice']['count'],0)
            self.assertEqual(data['voice']['count'],data['requestedVoiceDeliveries'])
            self.assertEqual(data['text']['count'],data['groupTexts']*opts.users)
            self.assertEqual(data,json.loads(out.with_suffix('.json').read_text('utf-8')))
            self.assertIn('Frames intentionally omitted',out.read_text('utf-8'))
            self.assertEqual(len(list(Path(directory).iterdir())),2)

    def test_bounds_and_stop(self):
        for change in ('--users 14','--users 101','--mics 16','--loss 51','--seconds 86401','--interruptions 99'):
            trial=rehearse.Trial(rehearse.parser().parse_args(change.split()),print,Event())
            with self.assertRaises(RuntimeError):
                trial.run()
        flag=Event()
        flag.set()
        with tempfile.TemporaryDirectory() as directory:
            opts=rehearse.parser().parse_args(['--output',directory])
            self.assertEqual(rehearse.execute(opts,lambda msg:None,flag)[0]['outcome'],'Stopped')


if __name__=='__main__':
    unittest.main()

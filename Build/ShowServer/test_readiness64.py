import unittest
import server
import test_caller63


class Protection(unittest.TestCase):
    setUp=test_caller63.CallerCases.setUp
    send=test_caller63.CallerCases.send
    run_as=test_caller63.CallerCases.run_as

    def test_backup_has_to_take_control_and_cannot_repeat_go(self):
        b=self.run_as('grant',name='Assistant caller',role='planner',days=1)
        self.send('station',department='Director')
        self.send('station',b['key'],department='Director')
        peer=self.run_as('login',b['key'])['user']['id']
        self.send('caller64',mode='pair',backup=peer)
        self.send('add',cues=[dict(title='Walk on',departments=['Stage'])])
        last=self.send('call',phase='Standby')['current']
        version=self.version
        with self.assertRaises(server.Problem):
            self.send('call',b['key'],phase='Go')
        board=self.send('caller64',b['key'],mode='take')
        self.assertEqual(board['current'],last)
        with self.assertRaises(server.Problem):
            self.send('call',phase='Go',version=version)
        with self.assertRaises(server.Problem):
            self.send('call',phase='Go')
        result=self.send('call',b['key'],phase='Go',nonce='take-001')
        self.assertEqual(result['current']['phase'],'Go')
        self.assertEqual(result,self.send('call',b['key'],phase='Go',nonce='take-001'))
        with self.assertRaises(server.Problem):
            self.send('call',b['key'],phase='Go')
        self.assertNotIn('caller64',self.send('caller64',b['key'],mode='release'))

    def test_require_two_online_planner_keys(self):
        self.send('station',department='Director')
        for peer in ('offline',self.run_as('login')['user']['id']):
            with self.assertRaises(server.Problem):
                self.send('caller64',mode='pair',backup=peer)
        with self.assertRaises(server.Problem):
            self.send('caller64',self.video,mode='take')

    def test_media_lane_reserves_foreground(self):
        lane=server.MediaLane()
        chunk=dict(action='studio',op='download')
        live=dict(action='live',op='call')
        self.assertEqual(0,lane.reserve(chunk,{},1))
        self.assertGreater(lane.reserve(chunk,dict(connected=1),1),0)
        self.assertEqual(0,lane.reserve(live,{},1))
        self.assertGreater(lane.reserve(chunk,{},1),.21)
        self.assertEqual(0,lane.reserve(dict(action='save'),{},1))
        self.assertEqual(0,lane.reserve(chunk,{},10))

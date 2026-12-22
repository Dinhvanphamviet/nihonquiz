"""T09.2.7/8: actual admin envelopes, router, services, DB and raw files over verified TLS."""
import argparse
import base64
from contextlib import closing
import hashlib
from pathlib import Path
import sqlite3
import subprocess
import sys
import unittest
from network_fixture import BINARY, HELLO, PASSWORD, local_tls_workspace, make_frame, receive_frame, seed_room_stock


def document(text):
    return {"blocks": [{"type": "text", "text": text}]}


class BankAdminTests(unittest.TestCase):
    def setUp(self):
        fixture = local_tls_workspace(BINARY, max_clients=4)
        self.server = fixture.__enter__()
        self.addCleanup(fixture.__exit__, None, None, None)
        self.media = self.server.database.parent / 'media'
        self.media.mkdir()
        self.server.command += ['--media-root', self.media]
        if self._testMethodName == 'test_large_bank_pages_do_not_scan_all_readiness':
            subprocess.run([sys.executable, str(Path(__file__).resolve().parents[1] / 'sql/seed_mock_bank.py'),
                            str(self.server.database), '--media-root', str(self.media), '--groups-per-cell', '24'],
                           check=True, stdout=subprocess.DEVNULL, timeout=60)
        running = self.server.running()
        running.__enter__()
        self.addCleanup(running.__exit__, None, None, None)
        self.serial = 0

    def request(self, peer, action, payload=None, failure=None):
        self.serial += 1
        request_id = f'bank-{self.serial}'
        peer.sendall(make_frame(request_id, action, payload))
        reply = receive_frame(peer)
        while reply.get('type') == 'event':
            reply = receive_frame(peer)
        self.assertEqual((reply['type'], reply['action'], reply['request_id']), ('response', action, request_id))
        self.assertEqual(reply['ok'], failure is None, reply)
        if failure:
            self.assertEqual(reply['error']['code'], failure)
            return None
        return reply['payload']

    def sql(self, statement, parameters=()):
        with closing(sqlite3.connect(self.server.database)) as db, db:
            db.execute('PRAGMA foreign_keys=ON')
            return db.execute(statement, parameters).fetchall()

    def topic(self):
        for name in ('Từ vựng', 'Ngữ pháp', 'Đọc hiểu', 'Nghe hiểu'):
            self.sql('INSERT OR IGNORE INTO topics(name) VALUES(?)', (name,))
        return {'id': self.sql("SELECT id FROM topics WHERE name='Từ vựng'")[0][0], 'name': 'Từ vựng'}

    def account(self, peer, username, admin=False):
        self.request(peer, 'HELLO', HELLO)
        user = self.request(peer, 'REGISTER', {'username': username, 'display_name': username, 'password': PASSWORD})['user']
        self.request(peer, 'LOGIN', {'username': username, 'password': PASSWORD})
        if admin:
            self.sql("UPDATE users SET role='admin' WHERE id=?", (user['id'],))
        return user

    def group(self, topic, active=False):
        return {'instructions': {'blocks': []}, 'transcript': None, 'difficulty': None, 'is_active': active, 'stimuli': [],
                'questions': [{'position': 1, 'topic_id': topic, 'difficulty': 1, 'jlpt_level': None, 'question_type': None,
                  'prompt': document('問題'), 'target_ref_id': None, 'correct_option_position': 1, 'is_active': True,
                  'options': [{'position': n, 'presentation': 'content', 'content': document(str(n))} for n in (1, 2)]}]}

    def upload(self, peer, filename, kind, mime):
        data = (Path(__file__).resolve().parents[1] / 'sql/demo-assets' / filename).read_bytes()
        state = self.request(peer, 'BANK_UPLOAD_BEGIN', {'kind': kind, 'media_type': mime, 'byte_size': len(data)})
        self.assertEqual((state['next_offset'], state['byte_size']), (0, len(data)))
        chunks = [(0, data[:17])] + [(offset, data[offset:offset+49152]) for offset in range(17, len(data), 49152)]
        for start, chunk in chunks:
            response = self.request(peer, 'BANK_UPLOAD_CHUNK', {'upload_id': state['upload_id'], 'offset': start,
                                                              'data_base64': base64.b64encode(chunk).decode()})
            self.assertEqual(response['next_offset'], start + len(chunk))
        asset = self.request(peer, 'BANK_UPLOAD_FINISH', {'upload_id': state['upload_id']})['asset']
        self.assertEqual((asset['sha256'], asset['byte_size']), (hashlib.sha256(data).hexdigest(), len(data)))
        self.assertEqual((self.media / 'bank-assets' / asset['id']).read_bytes(), data)
        self.assertNotIn('storage_key', asset)
        return asset, data

    def test_large_bank_pages_do_not_scan_all_readiness(self):
        total = self.sql('SELECT count(*) FROM question_groups')[0][0]
        self.assertEqual(total, 9960)
        with closing(self.server.connect(timeout=3)) as peer:
            self.account(peer, 'wide_bank_admin', admin=True)
            for offset in (0, 12, total - 12):
                page = self.request(peer, 'BANK_LIST_GROUPS', {'limit': 12, 'offset': offset})
                self.assertEqual(len(page['items']), 12)
                self.assertEqual(page['has_more'], offset + 12 < total)
                expected = self.sql('SELECT id FROM question_groups ORDER BY id DESC LIMIT 12 OFFSET ?', (offset,))
                self.assertEqual([item['id'] for item in page['items']], [row[0] for row in expected])
                self.assertTrue(all(item['eligible_now'] for item in page['items']))
            for kind,unit in (('single','question'),('group','group')):
                expected=[row[0] for row in self.sql("SELECT DISTINCT q.group_id FROM questions q JOIN jlpt_question_types t ON t.code=q.question_type WHERE t.selection_unit=? ORDER BY q.group_id DESC",(unit,))]
                self.assertTrue(expected)
                for offset in (0,12,len(expected)-12,len(expected)):
                    selected=self.request(peer,'BANK_LIST_GROUPS',{'entry_kind':kind,'limit':12,'offset':offset})
                    self.assertEqual([item['id'] for item in selected['items']],expected[offset:offset+12])
                    self.assertEqual(selected['has_more'],offset+12<len(expected))
                    if offset==0 and kind=='group':self.assertTrue(any(item['question_count']==1 for item in selected['items']))
            group_id = page['items'][0]['id']
            detail = self.request(peer, 'BANK_GET_GROUP', {'group_id': group_id})['group']
            self.assertEqual(detail['id'], group_id)
            self.assertTrue(detail['eligible_now'])

    def test_entry_kind_filter_is_global_composable_and_paged(self):
        with closing(self.server.connect()) as peer:
            self.account(peer,'kind_admin',admin=True)
            topic=self.topic()['id']
            expected={'single':[],'group':[]}
            for index in range(16):
                group=self.group(topic)
                kind='single' if index%2 else 'group'
                if kind=='group':
                    group['difficulty']=2
                    group['stimuli']=[{'position':1,'label':None,'content':{'blocks':[{'type':'blank','id':'gap1'}]}}]
                    group['questions'][0].update(jlpt_level='N5',question_type='text_grammar',target_ref_id='gap1',difficulty=2)
                group_id=self.request(peer,'BANK_CREATE_GROUP',{'group':group})['group_id']
                expected[kind].insert(0,group_id)
            for kind,ids in expected.items():
                seen=[]
                for offset in range(0,len(ids)+3,3):
                    page=self.request(peer,'BANK_LIST_GROUPS',{'entry_kind':kind,'limit':3,'offset':offset})
                    self.assertEqual([item['id'] for item in page['items']],ids[offset:offset+3])
                    self.assertEqual(page['has_more'],offset+3<len(ids))
                    seen.extend(item['id'] for item in page['items'])
                self.assertEqual(seen,ids)
            self.assertEqual(len(self.request(peer,'BANK_LIST_GROUPS',{'limit':100})['items']),16)
            combined=self.request(peer,'BANK_LIST_GROUPS',{'entry_kind':'group','topic_id':topic,'jlpt_level':'N5','question_type':'text_grammar','question_difficulty':2,'group_difficulty':2,'is_active':False,'limit':1,'offset':2})
            self.assertEqual(combined['items'][0]['id'],expected['group'][2])
            self.assertTrue(combined['has_more'])
            empty=self.request(peer,'BANK_LIST_GROUPS',{'entry_kind':'single','question_type':'text_grammar'})
            self.assertEqual(empty['items'],[]);self.assertFalse(empty['has_more'])
            for bad in (None,'all','',True,1,[],{},'Group'):
                self.request(peer,'BANK_LIST_GROUPS',{'entry_kind':bad},failure='INVALID_PAYLOAD')

    def test_all_admin_routes_enforce_current_db_role(self):
        with self.server.connect() as peer:
            self.request(peer, 'BANK_LIST_ASSETS', failure='HANDSHAKE_REQUIRED')
            self.request(peer, 'HELLO', HELLO)
            self.request(peer, 'BANK_LIST_ASSETS', failure='AUTH_REQUIRED')
        with self.server.connect() as peer:
            user = self.account(peer, 'bank_regular')
            calls = {
                'BANK_LIST_TOPICS': {},
                'BANK_GET_TYPE_CATALOG': {}, 'BANK_LIST_GROUPS': {}, 'BANK_GET_GROUP': {'group_id': 1},
                'BANK_CREATE_GROUP': {'group': self.group(1)}, 'BANK_UPDATE_GROUP': {'group_id': 1, 'group': self.group(1)},
                'BANK_SET_GROUP_ACTIVE': {'group_id': 1, 'is_active': True}, 'BANK_LIST_ASSETS': {},
                'BANK_GET_ASSET_CHUNK': {'asset_id': 'missing', 'offset': 0},
                'BANK_UPLOAD_BEGIN': {'kind': 'image', 'media_type': 'image/png', 'byte_size': 1},
                'BANK_UPLOAD_CHUNK': {'upload_id': 'missing', 'offset': 0, 'data_base64': 'AQ=='},
                'BANK_UPLOAD_FINISH': {'upload_id': 'missing'}, 'BANK_UPLOAD_ABORT': {'upload_id': 'missing'},
            }
            for action, payload in calls.items():
                self.request(peer, action, payload, failure='FORBIDDEN')
            self.sql("UPDATE users SET role='admin' WHERE id=?", (user['id'],))
            topic = self.topic()
            self.assertIn(topic, self.request(peer, 'BANK_LIST_TOPICS')['items'])
            self.sql("UPDATE users SET role='user' WHERE id=?", (user['id'],))
            self.request(peer, 'BANK_LIST_TOPICS', failure='FORBIDDEN')

    def test_group_writes_readiness_and_referenced_version_preserve_result(self):
        with self.server.connect() as peer:
            self.account(peer, 'bank_author', admin=True)
            topic = self.topic()
            self.assertEqual(len(self.request(peer, 'BANK_LIST_TOPICS')['items']), 4)
            self.assertEqual(len(self.request(peer, 'BANK_GET_TYPE_CATALOG')['items']), 21)
            group = self.group(topic['id'])
            result = self.request(peer, 'BANK_CREATE_GROUP', {'group': group, 'extension': True})
            old_id = result['group_id']
            self.assertEqual((result['previous_group_id'], result['created_version']), (None, False))
            detail = self.request(peer, 'BANK_GET_GROUP', {'group_id': old_id})['group']
            self.assertEqual(detail['questions'][0]['prompt'], group['questions'][0]['prompt'])
            self.assertFalse(detail['eligible_now'])
            self.assertTrue(self.request(peer, 'BANK_SET_GROUP_ACTIVE', {'group_id': old_id, 'is_active': True})['group']['eligible_now'])
            config = {'exam_format': 'custom', 'selection_mode': 'total', 'topic_id': topic['id'], 'jlpt_level': None,
                      'duration_seconds': 300, 'difficulty_quotas': {'1': 1, '2': 0, '3': 0, '4': 0, '5': 0}}
            room = self.request(peer, 'CREATE_ROOM', {'config': config})['room']
            exam = {'exam_id': room['exam_id']}
            self.request(peer, 'START_ROOM', exam)
            before = self.sql('SELECT payload_json FROM exam_groups WHERE exam_id=?', (room['exam_id'],))
            group['is_active'] = True
            group['questions'][0]['correct_option_position'] = 2
            changed = self.request(peer, 'BANK_UPDATE_GROUP', {'group_id': old_id, 'group': group})
            self.assertTrue(changed['created_version'])
            self.assertEqual(changed['previous_group_id'], old_id)
            self.assertNotEqual(changed['group_id'], old_id)
            self.assertEqual(self.sql('SELECT payload_json FROM exam_groups WHERE exam_id=?', (room['exam_id'],)), before)
            self.assertFalse(self.request(peer, 'BANK_GET_GROUP', {'group_id': old_id})['group']['is_active'])
            self.request(peer, 'UPDATE_ANSWER', {**exam, 'position': 1, 'selected_option_position': 1})
            saved = self.request(peer, 'SUBMIT_EXAM', exam)['result']
            self.assertEqual(saved['correct_count'], 1)
            self.assertEqual(self.request(peer, 'GET_HISTORY')['items'], [saved])
            self.request(peer, 'BANK_UPDATE_GROUP', {'group_id': changed['group_id'], 'group': {**group, 'questions': []}}, failure='INVALID_PAYLOAD')
            self.assertEqual(self.sql('SELECT count(*) FROM question_groups')[0][0], 2)

    def test_waiting_room_replans_with_current_bank_when_started(self):
        with self.server.connect() as peer:
            self.account(peer, 'bank_waiting', admin=True)
            topic = self.topic()
            group = self.group(topic['id'], active=True)
            created = self.request(peer, 'BANK_CREATE_GROUP', {'group': group})
            config = {'exam_format': 'custom', 'selection_mode': 'total', 'topic_id': topic['id'], 'jlpt_level': None,
                      'duration_seconds': 300, 'difficulty_quotas': {'1': 1, '2': 0, '3': 0, '4': 0, '5': 0}}
            room = self.request(peer, 'CREATE_ROOM', {'config': config})['room']
            group['questions'][0]['prompt'] = document('After edit')
            changed = self.request(peer, 'BANK_UPDATE_GROUP', {'group_id': created['group_id'], 'group': group})
            self.request(peer, 'START_ROOM', {'exam_id': room['exam_id']})
            snapshot = self.sql('SELECT group_id,payload_json FROM exam_groups WHERE exam_id=?', (room['exam_id'],))
            self.assertEqual(snapshot[0][0], changed['group_id'])
            self.assertIn('After edit', snapshot[0][1])
            empty = {**group, 'is_active': False, 'questions': []}
            draft = self.request(peer, 'BANK_CREATE_GROUP', {'group': empty})
            self.request(peer, 'BANK_SET_GROUP_ACTIVE', {'group_id': draft['group_id'], 'is_active': True}, failure='INVALID_PAYLOAD')
            self.assertFalse(self.request(peer, 'BANK_GET_GROUP', {'group_id': draft['group_id']})['group']['is_active'])

    def test_upload_preview_abort_and_session_owner_over_tls(self):
        with self.server.connect() as owner, self.server.connect() as other:
            user = self.account(owner, 'bank_media_admin', admin=True)
            self.request(other, 'HELLO', HELLO)
            self.request(other, 'LOGIN', {'username': user['username'], 'password': PASSWORD})
            asset, raw = self.upload(owner, 'library-hours-v1.png', 'image', 'image/png')
            page = self.request(owner, 'BANK_LIST_ASSETS', {'limit': 1})
            self.assertEqual(page['items'], [asset])
            chunk = self.request(owner, 'BANK_GET_ASSET_CHUNK', {'asset_id': asset['id'], 'offset': 0})
            self.assertEqual(base64.b64decode(chunk['data_base64']), raw)
            self.assertTrue(chunk['eof'])
            eof = self.request(owner, 'BANK_GET_ASSET_CHUNK', {'asset_id': asset['id'], 'offset': len(raw)})
            self.assertEqual((eof['data_base64'], eof['eof']), ('', True))
            self.request(owner, 'BANK_GET_ASSET_CHUNK', {'asset_id': asset['id'], 'offset': len(raw)+1}, failure='INVALID_PAYLOAD')
            self.upload(owner, 'quick-response-v1.wav', 'audio', 'audio/wav')
            state = self.request(owner, 'BANK_UPLOAD_BEGIN', {'kind': 'image', 'media_type': 'image/png', 'byte_size': 20})
            payload = {'upload_id': state['upload_id'], 'offset': 0, 'data_base64': 'AQ=='}
            self.request(other, 'BANK_UPLOAD_CHUNK', payload, failure='FORBIDDEN')
            self.request(other, 'BANK_UPLOAD_ABORT', {'upload_id': state['upload_id']}, failure='FORBIDDEN')
            self.request(owner, 'BANK_UPLOAD_CHUNK', {**payload, 'data_base64': 'AQ'}, failure='INVALID_PAYLOAD')
            self.request(owner, 'BANK_UPLOAD_CHUNK', {**payload, 'offset': 1}, failure='INVALID_PAYLOAD')
            self.request(owner, 'BANK_UPLOAD_ABORT', {'upload_id': state['upload_id'], 'extension': True})
            self.request(owner, 'BANK_UPLOAD_FINISH', {'upload_id': state['upload_id']}, failure='INVALID_STATE')
            self.assertEqual(list((self.media / '.bank-upload').iterdir()), [])
            self.assertEqual(len(self.sql('SELECT id FROM assets')), 2)
            topic = self.topic()
            group = self.group(topic['id'])
            group['instructions'] = {'blocks': [{'type': 'image', 'asset_version_id': asset['id'], 'alt': '図'}]}
            result = self.request(owner, 'BANK_CREATE_GROUP', {'group': group})
            detail = self.request(owner, 'BANK_GET_GROUP', {'group_id': result['group_id']})['group']
            self.assertEqual(detail['assets'], [asset])
            self.assertEqual(len(self.sql('SELECT id FROM assets')), 2)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--server', type=Path, default=BINARY)
    args = parser.parse_args()
    BINARY = args.server.resolve()
    unittest.main(argv=[sys.argv[0]], verbosity=2)

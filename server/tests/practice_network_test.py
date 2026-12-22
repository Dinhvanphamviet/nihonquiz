"""START_PRACTICE through real TLS, sharing all existing exam/media/history services."""
import argparse
import base64
from contextlib import closing
from collections import Counter
import hashlib
import json
from pathlib import Path
import sqlite3
import sys
import time
import unittest
from network_fixture import BINARY, HELLO, PASSWORD, SERVER_DIR, local_tls_workspace, make_frame, receive_frame, seed_room_stock


class PracticeNetworkTests(unittest.TestCase):
    def setUp(self):
        fixture = local_tls_workspace(BINARY, max_clients=4)
        self.server = fixture.__enter__()
        self.addCleanup(fixture.__exit__, None, None, None)
        self.topic, self.group = seed_room_stock(self.server.database, 'Practice TLS')
        self.media = self.server.database.parent / 'media'
        self.media.mkdir()
        self.server.command += ['--media-root', self.media]
        running = self.server.running()
        running.__enter__()
        self.addCleanup(running.__exit__, None, None, None)
        self.serial, self.events = 0, {}

    def sql(self, query, values=()):
        with closing(sqlite3.connect(self.server.database)) as db, db:
            db.execute('PRAGMA foreign_keys=ON')
            return db.execute(query, values).fetchall()

    def request(self, peer, action, payload=None, failure=None):
        self.serial += 1
        rid = f'practice-{self.serial}'
        peer.sendall(make_frame(rid, action, payload))
        reply = receive_frame(peer)
        while reply.get('type') == 'event':
            self.events.setdefault(peer, []).append(reply)
            reply = receive_frame(peer)
        self.assertEqual((reply['type'], reply['request_id'], reply['action']), ('response', rid, action))
        self.assertEqual(reply['ok'], failure is None, reply)
        if failure:
            self.assertEqual(reply['error']['code'], failure)
            return reply['error']
        return reply['payload']

    def account(self, peer, username):
        self.request(peer, 'HELLO', HELLO)
        user = self.request(peer, 'REGISTER', {'username': username, 'display_name': username, 'password': PASSWORD})['user']
        self.request(peer, 'LOGIN', {'username': username, 'password': PASSWORD})
        return user

    def config(self, **patch):
        value = dict(exam_format='custom', selection_mode='total', jlpt_level=None, topic_id=self.topic,
                     duration_seconds=120, difficulty_quotas={'1': 1, '2': 0, '3': 0, '4': 0, '5': 0})
        value.update(patch)
        return value

    def test_total_answers_submit_history_and_private_events(self):
        self.sql("UPDATE questions SET prompt_json=json_set(prompt_json, '$.explanation', ?) WHERE group_id=?",
                 ('This explanation belongs to the snapshot', self.group))
        with closing(self.server.connect()) as peer, closing(self.server.connect()) as outsider:
            user = self.account(peer, 'practice_owner')
            self.account(outsider, 'practice_other')
            state = self.request(peer, 'START_PRACTICE', {'config': self.config(), 'user_id': 9999})['exam']
            exam_id = state['exam_id']
            self.assertEqual((state['mode'], state['status'], state['question_count']), ('practice', 'running', 1))
            self.assertEqual(state['deadline_at']-state['started_at'], 120)
            self.assertEqual(state['attempt']['answer_count'], 0)
            self.assertEqual(self.sql('SELECT mode,owner_id,room_code FROM exams WHERE id=?', (exam_id,)), [('practice',user['id'],None)])
            self.assertEqual(self.sql('SELECT count(*) FROM attempts WHERE exam_id=?', (exam_id,)), [(1,)])
            self.assertEqual(self.request(outsider, 'LIST_ROOMS', {})['items'], [])
            self.request(outsider, 'GET_EXAM', {'exam_id': exam_id}, 'FORBIDDEN')
            self.request(outsider, 'SUBMIT_EXAM', {'exam_id': exam_id}, 'FORBIDDEN')
            section_input = {'exam_id': exam_id, 'section_position': 1, 'limit': 1}
            review = {**section_input, 'review': True}
            self.request(peer, 'GET_EXAM_SECTION', {**section_input, 'review': 'true'}, 'INVALID_PAYLOAD')
            self.request(peer, 'GET_EXAM_SECTION', review, 'FORBIDDEN')
            section = self.request(peer, 'GET_EXAM_SECTION', section_input)
            public = json.dumps(section)
            for private in ('correct_option_position','explanation','storage_key','transcript'):
                self.assertNotIn(private, public)
            self.request(peer, 'UPDATE_ANSWER', {'exam_id':exam_id,'position':1,'selected_option_position':9}, 'INVALID_OPTION')
            saved = self.request(peer, 'UPDATE_ANSWER', {'exam_id':exam_id,'position':1,'selected_option_position':1})
            self.assertEqual(saved['answers_revision'],1)
            self.request(peer, 'GET_EXAM_ANSWERS', {'exam_id':exam_id,'answers_revision':0}, 'ANSWERS_CHANGED')
            answers = self.request(peer, 'GET_EXAM_ANSWERS', {'exam_id':exam_id,'answers_revision':1})
            self.assertEqual(answers['items'],[{'position':1,'selected_option_position':1}])
            cleared = self.request(peer, 'CLEAR_ANSWER', {'exam_id':exam_id,'position':1})
            self.assertEqual(cleared['answers_revision'],2)
            self.request(peer, 'UPDATE_ANSWER', {'exam_id':exam_id,'position':1,'selected_option_position':1})
            result = self.request(peer, 'SUBMIT_EXAM', {'exam_id':exam_id})['result']
            self.assertEqual((result['correct_count'],result['question_count'],result['submit_reason']), (1,1,'manual'))
            self.assertIsNone(result['room_code'])
            self.assertEqual(self.request(peer, 'SUBMIT_EXAM', {'exam_id':exam_id})['result'], result)
            self.request(peer, 'PING')
            counts = Counter(event['event'] for event in self.events[peer])
            self.assertEqual(counts['ATTEMPT_SUBMITTED'],1)
            self.assertEqual(counts['EXAM_CLOSED'],1)
            self.assertEqual(counts['ROOM_LIST_UPDATED'],0)
            self.request(outsider,'PING')
            self.assertEqual(self.events.get(outsider,[]),[])
            final = self.request(peer,'GET_EXAM',{'exam_id':exam_id})['exam']
            self.assertEqual((final['status'],final['result']),('finished',result))
            history = self.request(peer,'GET_HISTORY',{'mode':'practice'})
            self.assertEqual(history['items'],[result])
            self.assertEqual(self.request(outsider,'GET_HISTORY',{})['items'],[])
            self.request(peer,'GET_ROOM_RESULTS',{'exam_id':exam_id},'ROOM_NOT_FOUND')
            self.sql("UPDATE questions SET prompt_json=json_remove(prompt_json, '$.explanation') WHERE group_id=?",
                     (self.group,))
            self.request(peer, 'GET_EXAM_SECTION', section_input, 'EXAM_CLOSED')
            self.request(outsider, 'GET_EXAM_SECTION', review, 'FORBIDDEN')
            review_question = self.request(peer, 'GET_EXAM_SECTION', review)['groups'][0]['questions'][0]
            self.assertEqual(review_question['correct_option_position'], 1)
            self.assertEqual(review_question['explanation'], 'This explanation belongs to the snapshot')
            self.assertNotIn('explanation', review_question['prompt'])

            room_id = self.request(peer, 'CREATE_ROOM', {'config': self.config()})['room']['exam_id']
            self.request(peer, 'START_ROOM', {'exam_id': room_id})
            self.request(peer, 'SUBMIT_EXAM', {'exam_id': room_id})
            self.request(peer, 'GET_EXAM_SECTION', {**review, 'exam_id': room_id}, 'FORBIDDEN')
            self.request(peer, 'CLOSE_ROOM', {'exam_id': room_id})
            room_review = self.request(peer, 'GET_EXAM_SECTION', {**review, 'exam_id': room_id})
            self.assertIn('correct_option_position', room_review['groups'][0]['questions'][0])
            self.request(outsider, 'GET_EXAM_SECTION', {**review, 'exam_id': room_id}, 'FORBIDDEN')

    def test_by_type_whole_groups_and_immutable_snapshot(self):
        self.sql("UPDATE question_groups SET difficulty=2 WHERE id=?", (self.group,))
        self.sql("UPDATE questions SET jlpt_level='N3',question_type='reading_short' WHERE group_id=?", (self.group,))
        original = self.sql('SELECT prompt_json FROM questions WHERE group_id=?',(self.group,))[0][0]
        with closing(sqlite3.connect(self.server.database)) as db, db:
            db.execute('PRAGMA foreign_keys=ON')
            qid = db.execute("INSERT INTO questions(group_id,position,topic_id,difficulty,jlpt_level,question_type,prompt_json,correct_option_position) VALUES(?,2,?,2,'N3','reading_short',?,1)", (self.group,self.topic,original)).lastrowid
            db.executemany('INSERT INTO question_options(question_id,position,content_json) VALUES(?,?,?)',[(qid,pos,original) for pos in range(1,5)])
            first=db.execute('SELECT id FROM questions WHERE group_id=? AND position=1',(self.group,)).fetchone()[0]
            db.executemany('INSERT INTO question_options(question_id,position,content_json) VALUES(?,?,?)',[(first,pos,original) for pos in (3,4)])
        self.sql('INSERT INTO stimuli(group_id,position,content_json) VALUES(?,1,?)',(self.group,original))
        config = dict(exam_format='custom',selection_mode='by_type',jlpt_level='N3',topic_id=self.topic,duration_seconds=120,
                      type_quotas=[dict(question_type='reading_short',difficulty=2,quantity=1)])
        with closing(self.server.connect()) as peer:
            self.account(peer,'practice_group')
            state = self.request(peer,'START_PRACTICE',{'config':config})['exam']
            self.assertEqual(state['question_count'],2)
            self.assertEqual(state['config']['type_quotas'],config['type_quotas'])
            query = {'exam_id':state['exam_id'],'section_position':1}
            page = self.request(peer,'GET_EXAM_SECTION',query)
            self.assertEqual(len(page['groups']),1)
            self.assertEqual(len(page['groups'][0]['questions']),2)
            self.sql('UPDATE questions SET prompt_json=? WHERE group_id=?',(json.dumps({'blocks':[{'type':'text','text':'updated bank'}]}),self.group))
            self.assertEqual(self.request(peer,'GET_EXAM_SECTION',query),page)

    def test_invalid_auth_shortage_and_busy_leave_no_drafts(self):
        with closing(self.server.connect()) as peer:
            self.request(peer,'HELLO',HELLO)
            self.request(peer,'START_PRACTICE',{'config':self.config()},'AUTH_REQUIRED')
            self.request(peer,'REGISTER',{'username':'practice_errors','display_name':'Errors','password':PASSWORD})
            self.request(peer,'LOGIN',{'username':'practice_errors','password':PASSWORD})
            before = self.sql('SELECT count(*) FROM exams')[0][0]
            self.request(peer,'START_PRACTICE',{'config':self.config(duration_seconds=0)},'INVALID_PAYLOAD')
            self.request(peer,'START_PRACTICE',{'config':self.config(difficulty_quotas={'1':2,'2':0,'3':0,'4':0,'5':0})},'INSUFFICIENT_QUESTIONS')
            with closing(sqlite3.connect(self.server.database)) as writer:
                writer.execute('BEGIN IMMEDIATE')
                self.request(peer,'START_PRACTICE',{'config':self.config()},'SERVER_BUSY')
                writer.rollback()
            self.assertEqual(self.sql('SELECT count(*) FROM exams')[0][0],before)
            self.assertEqual(self.sql('SELECT count(*) FROM attempts')[0][0],0)
            self.request(peer,'PING')
            self.assertEqual(self.events.get(peer,[]),[])
            self.assertEqual(self.request(peer,'START_PRACTICE',{'config':self.config()})['exam']['status'],'running')

    def test_media_uses_existing_exam_asset_route(self):
        data = (SERVER_DIR/'sql/demo-assets/library-hours-v1.png').read_bytes()
        (self.media/'practice-image.png').write_bytes(data)
        self.sql('INSERT INTO assets(id,kind,storage_key,media_type,sha256,byte_size) VALUES(?,?,?,?,?,?)',
                 ('practice-img','image','practice-image.png','image/png',hashlib.sha256(data).hexdigest(),len(data)))
        content=json.dumps({'blocks':[{'type':'text','text':'画像を見てください。'},{'type':'image','asset_version_id':'practice-img'}]})
        self.sql('INSERT INTO stimuli(group_id,position,content_json) VALUES(?,1,?)',(self.group,content))
        with closing(self.server.connect()) as peer, closing(self.server.connect()) as other:
            self.account(peer,'practice_media')
            self.account(other,'practice_nomedia')
            state=self.request(peer,'START_PRACTICE',{'config':self.config()})['exam']
            exam_id=state['exam_id']
            section=self.request(peer,'GET_EXAM_SECTION',{'exam_id':exam_id,'section_position':1})
            self.assertEqual(section['groups'][0]['assets'][0]['id'],'practice-img')
            chunks=bytearray()
            while True:
                chunk=self.request(peer,'GET_ASSET',{'exam_id':exam_id,'asset_id':'practice-img','offset':len(chunks),'length':4096})
                chunks.extend(base64.b64decode(chunk['data_base64']))
                if chunk['eof']:break
            self.assertEqual(bytes(chunks),data)
            asset_input = {'exam_id': exam_id, 'asset_id': 'practice-img', 'offset': 0, 'length': 4096}
            self.request(other, 'GET_ASSET', asset_input, 'FORBIDDEN')
            self.request(peer, 'GET_ASSET', {**asset_input, 'review': True}, 'FORBIDDEN')
            self.request(peer, 'SUBMIT_EXAM', {'exam_id': exam_id})
            self.request(peer, 'GET_ASSET', asset_input, 'EXAM_CLOSED')
            review_asset = {**asset_input, 'review': True}
            self.assertEqual(base64.b64decode(self.request(peer, 'GET_ASSET', review_asset)['data_base64']), data[:4096])
            self.request(other, 'GET_ASSET', review_asset, 'FORBIDDEN')

    def test_timeout_and_reconnect_restore_real_attempt(self):
        with closing(self.server.connect()) as peer:
            self.account(peer,'practice_restore')
            state=self.request(peer,'START_PRACTICE',{'config':self.config(duration_seconds=2)})['exam']
            exam_id=state['exam_id']
            self.request(peer,'UPDATE_ANSWER',{'exam_id':exam_id,'position':1,'selected_option_position':1})
        with closing(self.server.connect()) as peer:
            self.request(peer,'HELLO',HELLO)
            self.request(peer,'LOGIN',{'username':'practice_restore','password':PASSWORD})
            restored=self.request(peer,'GET_EXAM',{'exam_id':exam_id})['exam']
            self.assertEqual(restored['exam_id'],exam_id)
            self.assertEqual(restored['attempt']['answer_count'],1)
            time.sleep(2.2)
            ended=self.request(peer,'GET_EXAM',{'exam_id':exam_id})['exam']
            self.assertEqual(ended['status'],'finished')
            self.assertEqual(ended['result']['submit_reason'],'timeout')
            self.assertEqual(ended['result']['correct_count'],1)
            self.request(peer,'UPDATE_ANSWER',{'exam_id':exam_id,'position':1,'selected_option_position':2},'EXAM_EXPIRED')
            self.assertEqual(len(self.request(peer,'GET_HISTORY',{'mode':'practice'})['items']),1)


if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--server',type=Path,default=BINARY)
    args=parser.parse_args()
    BINARY=args.server.resolve()
    unittest.main(argv=[sys.argv[0]],verbosity=2)

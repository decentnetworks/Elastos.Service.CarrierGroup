#!/usr/bin/env python
# -*- coding: utf-8 -*-
# by vellhe 2017/7/9
from flask import Flask, abort, request, jsonify,make_response
from flask_cors import CORS
import argparse
import json
from pathlib import Path
import sqlite3
import chatrobot_restful_api as chatrobot

RUNTIME_DATA_DIR = ""

def start(manager_ip, manager_port, data_dir):
    global RUNTIME_DATA_DIR
    Path(data_dir).mkdir(parents=True, exist_ok=True)
    RUNTIME_DATA_DIR = str(Path(data_dir).resolve())
    print(data_dir)
    chatrobot.start(manager_ip, manager_port, data_dir)
app = Flask(__name__)
CORS(app, resource={r"/*":{"orgins":"*"}}, supports_credentials=True)
@app.route("/")
def hello():
    return "<h1 style='color:blue'>Hello There OK!</h1>"

@app.route('/create', methods=['GET'])
def create():
    name = request.args.get('name') or ''
    chatrobot.createGroup(name);
    print("create");
    return jsonify({'result':"success"});

@app.route('/group/name', methods=['GET'])
def set_group_name():
    group_id = request.args.get('group_id')
    name = request.args.get('name') or ''
    if not group_id or not name.strip():
        return jsonify({'code':1, 'error':'missing group_id or name'}), 400
    try:
        ret = chatrobot.setGroupName(group_id, name)
    except ValueError:
        return jsonify({'code':1, 'error':'bad group_id'}), 400
    if ret != 0:
        return jsonify({'code':2, 'error':'rename failed (service may not be ready)'}), 500
    return jsonify({'code':0, 'group_id':str(group_id)})

@app.route('/groups', methods=['GET'])
def list_groups():
    data = chatrobot.list();
    print("groups:", data);
    return jsonify({'code':0, 'data':data});

def _read_agent_table(group_id):
    db_path = Path(RUNTIME_DATA_DIR) / ("carrierService" + str(group_id)) / "chatrobot.db"
    if not db_path.exists():
        return None, "group db not found"
    conn = sqlite3.connect(str(db_path))
    try:
        cur = conn.cursor()
        cur.execute("select UserId, Address from agent_table order by id asc")
        rows = cur.fetchall()
        data = []
        for row in rows:
            data.append({"userid": row[0], "address": row[1]})
        return data, ""
    finally:
        conn.close()

def _read_member_table(group_id):
    db_path = Path(RUNTIME_DATA_DIR) / ("carrierService" + str(group_id)) / "chatrobot.db"
    if not db_path.exists():
        return None, "group db not found"
    conn = sqlite3.connect(str(db_path))
    try:
        cur = conn.cursor()
        cur.execute("select Friendid, NickName, Status, MsgTimeStamp from member_table order by id asc")
        rows = cur.fetchall()
        return [{
            "userid": row[0],
            "nickname": row[1],
            "status": row[2],
            "last_message_timestamp": row[3]
        } for row in rows], ""
    finally:
        conn.close()

def _read_signer_table(group_id):
    db_path = Path(RUNTIME_DATA_DIR) / ("carrierService" + str(group_id)) / "chatrobot.db"
    if not db_path.exists():
        return None, "group db not found"
    conn = sqlite3.connect(str(db_path))
    try:
        cur = conn.cursor()
        cur.execute("select UserId from signer_table order by id asc")
        return [row[0] for row in cur.fetchall()], ""
    except sqlite3.OperationalError as err:
        # Older group DBs predate signer_table; that is "no signers", not an error.
        return [], str(err)
    finally:
        conn.close()

def _read_signer_proof(group_id):
    """(signers, proof) the group service signed last, or (None, None)."""
    db_path = Path(RUNTIME_DATA_DIR) / ("carrierService" + str(group_id)) / "chatrobot.db"
    if not db_path.exists():
        return None, None
    conn = sqlite3.connect(str(db_path))
    try:
        row = conn.execute("select Signers, Proof from signer_proof_table where id=1").fetchone()
        return (row[0], row[1]) if row else (None, None)
    except sqlite3.OperationalError:
        return None, None
    finally:
        conn.close()

_B58 = "123456789ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz"

def _userid_from_address(address):
    """A Carrier address is the 32-byte public key plus nospam and checksum;
    the userid is that key re-encoded. Derived here so the endpoint can report
    the group userid that has to sign the proof."""
    n = 0
    for ch in address:
        idx = _B58.find(ch)
        if idx < 0:
            return ""
        n = n * 58 + idx
    raw = n.to_bytes((n.bit_length() + 7) // 8, "big")
    raw = b"\0" * (38 - len(raw)) + raw if len(raw) < 38 else raw
    key = raw[:32]
    m = int.from_bytes(key, "big")
    out = ""
    while m:
        m, rem = divmod(m, 58)
        out = _B58[rem] + out
    return "1" * (len(key) - len(key.lstrip(b"\0"))) + out

def _group_userid(group_id):
    try:
        for group in json.loads(chatrobot.list()):
            if str(group.get("id")) == str(group_id):
                return _userid_from_address(group.get("address", ""))
    except Exception:
        return ""
    return ""

@app.route('/member/list', methods=['GET'])
def list_members():
    group_id = request.args.get('group_id')
    if not group_id:
        return jsonify({'code':1, 'error':'missing group_id'}), 400
    data, err = _read_member_table(group_id)
    if data is None:
        return jsonify({'code':2, 'error':err}), 404
    return jsonify({'code':0, 'group_id':str(group_id), 'count':len(data), 'data':data})

@app.route('/group/signers', methods=['GET'])
def group_signers():
    """What a member's client needs to publish this group's beagles.eth record.

    signersProof is "<sigHex>.<ts>": the group's own Carrier key (XEdDSA) over
    "beagle-group-signers\n<groupUserid>\n<signers>\n<ts>". It is signed by
    the group service on every /signer change and served only while it covers
    exactly the current list; otherwise it is null."""
    group_id = request.args.get('group_id')
    if not group_id:
        return jsonify({'code':1, 'error':'missing group_id'}), 400
    signers, err = _read_signer_table(group_id)
    if signers is None:
        return jsonify({'code':2, 'error':err}), 404
    # Sorted, de-duplicated and comma-joined: the exact string that is signed,
    # and the only form the gateway accepts.
    joined = ",".join(sorted(set(signers)))
    signed_list, proof = _read_signer_proof(group_id)
    body = {
        'code': 0,
        'group_id': str(group_id),
        'groupUserid': _group_userid(group_id),
        'signers': joined,
        'signersProof': proof if (proof and signed_list == joined) else None,
    }
    if body['signersProof'] is None:
        body['note'] = ('no signers' if not joined else
                        'unsigned: run /signer list or change the list to sign it')
    return jsonify(body)

@app.route('/agent/list', methods=['GET'])
def list_agents():
    group_id = request.args.get('group_id')
    if not group_id:
        return jsonify({'code':1, 'error':'missing group_id'}), 400
    data, err = _read_agent_table(group_id)
    if data is None:
        return jsonify({'code':2, 'error':err}), 404
    return jsonify({'code':0, 'group_id':str(group_id), 'data':data})

@app.route('/agent/add', methods=['GET', 'POST'])
def add_agent():
    group_id = request.values.get('group_id')
    address = request.values.get('address')
    if not group_id or not address:
        return jsonify({'code':1, 'error':'missing group_id or address'}), 400
    ret = chatrobot.addAgent(group_id, address)
    if ret != 0:
        return jsonify({'code':2, 'error':'add agent command failed (service may not be ready)'}), 500
    data, _ = _read_agent_table(group_id)
    return jsonify({'code':0, 'group_id':str(group_id), 'address':address, 'data':data if data is not None else []})

@app.route('/agent/remove', methods=['GET', 'POST'])
def remove_agent():
    group_id = request.values.get('group_id')
    user_id = request.values.get('userid')
    if not group_id or not user_id:
        return jsonify({'code':1, 'error':'missing group_id or userid'}), 400
    ret = chatrobot.removeAgent(group_id, user_id)
    if ret != 0:
        return jsonify({'code':2, 'error':'remove agent command failed (service may not be ready)'}), 500
    data, _ = _read_agent_table(group_id)
    return jsonify({'code':0, 'group_id':str(group_id), 'userid':user_id, 'data':data if data is not None else []})

parser = argparse.ArgumentParser()
parser.add_argument('--ip', type=str, default="127.0.0.1")
parser.add_argument('--port', type=int, default=5000)
parser.add_argument('--manager_ip', type=str, default="127.0.0.1")
parser.add_argument('--manager_port', type=int, default=3333)
default_data_path = str((Path(__file__).resolve().parent.parent / "runtime_data").resolve())
parser.add_argument('--data_path', type=str, default=default_data_path)
args = parser.parse_args();

if __name__ == "__main__":
    # 将host设置为0.0.0.0，则外网用户也可以访问到这个服务
    start(args.manager_ip, args.manager_port, args.data_path)
    print("start in************************************8")
    app.run(host=args.ip, port=args.port)

#!/usr/bin/env python3
"""R25A experimental host-only independent monotonic epoch witness.

State and HMAC key live on the WINDOWS HOST (outside QNX VM images). The
QNX server MUST CHECK before consuming an epoch and ADVANCE after fsync
and journal readback, before exposing its endpoint.

Trust boundary: trusted host-only transport and host file ownership. This is
NOT TPM monotonic NV storage, signed remote attestation, TLS, or protection
against a compromised Windows host/network intermediary. No PHI is sent.
"""
from __future__ import annotations
import argparse
import hashlib
import hmac
import json
import os
from pathlib import Path
import secrets
import socketserver
import sys
import threading

KEY_FILE = 'witness.secret'
CHAIN_FILE = 'witness.hmac_chain.jsonl'
PREFIX = 'PF4-R25A-EPOCH-WITNESS-v1'
MAX_LINE = 160

def _mac(key: bytes, prev: str, epoch: int) -> str:
    return hmac.new(key, (PREFIX+'|'+prev+'|'+str(epoch)).encode('ascii'), hashlib.sha256).hexdigest()

def _fsync_dir(path: Path) -> None:
    if os.name == 'nt':
        return
    d = os.open(str(path), os.O_RDONLY)
    try: os.fsync(d)
    finally: os.close(d)

class Witness:
    def __init__(self, root: Path):
        self.root = root
        self.key_file = root / KEY_FILE
        self.chain_file = root / CHAIN_FILE
        self.lock = threading.RLock()
        if not self.key_file.is_file() or not self.chain_file.is_file():
            raise ValueError('WITNESS_NOT_ENROLLED')
        self.key = self.key_file.read_bytes()
        if len(self.key) != 32: raise ValueError('KEY_LENGTH')
        self.epoch, self.count, self.last_mac = self._read()

    def _read(self):
        epoch, count, prev = 0, 0, '0' * 64
        raw = self.chain_file.read_bytes()
        if not raw or not raw.endswith(b'\n'): raise ValueError('TRUNCATED_OR_EMPTY_CHAIN')
        for line in raw.splitlines():
            try:
                rec = json.loads(line.decode('ascii'))
                if set(rec) != {'epoch', 'previous', 'mac'}: raise ValueError('FIELDS')
                e = rec['epoch']
                if type(e) is not int or e < 1 or e >= 4294967295: raise ValueError('EPOCH_RANGE')
                if rec['previous'] != prev or not hmac.compare_digest(rec['mac'], _mac(self.key, prev, e)):
                    raise ValueError('BROKEN_HMAC_CHAIN')
                if count == 0:
                    if e < 1: raise ValueError('INVALID_GENESIS')
                elif e != epoch + 1: raise ValueError('NONMONOTONIC_SEQUENCE')
            except Exception as e:
                raise ValueError('INVALID_WITNESS_RECORD') from e
            epoch, prev, count = e, rec['mac'], count + 1
        return epoch, count, prev

    def reload(self):
        self.epoch, self.count, self.last_mac = self._read()

    def advance(self, old: int, new: int) -> str:
        with self.lock:
            self.reload()  # re-check authoritative host bytes before each mutation
            if self.epoch != old: return 'DENY STALE'
            if new != old + 1 or new >= 4294967295: return 'DENY NONMONOTONIC'
            payload = {'epoch': new, 'previous': self.last_mac, 'mac': _mac(self.key, self.last_mac, new)}
            raw = (json.dumps(payload, sort_keys=True, separators=(',', ':'))+'\n').encode('ascii')
            with self.chain_file.open('ab', buffering=0) as f:
                n = f.write(raw)
                if n != len(raw): return 'DENY SHORT_WRITE'
                os.fsync(f.fileno())
            self.reload()
            if self.epoch != new: return 'DENY WRITEBACK'
            return 'ADVANCED '+str(self.epoch)

    def check(self, claimed: int) -> str:
        with self.lock:
            self.reload()
            if claimed != self.epoch: return 'DENY STALE'
            return 'OK '+str(self.epoch)

    def status(self) -> dict:
        with self.lock:
            self.reload()
            return {'epoch': self.epoch, 'hmac_records': self.count,
                    'head_mac_sha256': hashlib.sha256(self.last_mac.encode('ascii')).hexdigest(),
                    'status': 'VALID'}

def enroll(root: Path, epoch: int) -> None:
    if epoch < 1 or epoch >= 4294967295: raise ValueError('ENROLL_EPOCH_RANGE')
    root.mkdir(parents=True, exist_ok=True)
    keyfile, chainfile = root / KEY_FILE, root / CHAIN_FILE
    if keyfile.exists() or chainfile.exists(): raise ValueError('REFUSE_REENROLL_EXISTING_WITNESS')
    key = secrets.token_bytes(32)
    # CRITICAL WINDOWS BINARY-INTEGRITY RULE:
    # A 32-byte cryptographic key is arbitrary bytes, not text. Without
    # O_BINARY, Windows CRT text-mode os.write can expand 0x0A to CRLF;
    # a random key could then persist as 33+ bytes and enrollment fails
    # closed with KEY_LENGTH. The initial chain record also needs exact
    # binary bytes. Linux/POSIX needs no extra flag.
    flags = os.O_WRONLY|os.O_CREAT|os.O_EXCL|getattr(os, 'O_BINARY', 0)
    fd = os.open(str(keyfile), flags, 0o600)
    try:
        n = os.write(fd, key)
        if n != len(key): raise OSError('KEY_SHORT_WRITE')
        os.fsync(fd)
    finally: os.close(fd)
    payload = {'epoch': epoch, 'previous': '0'*64, 'mac': _mac(key, '0'*64, epoch)}
    raw = (json.dumps(payload, sort_keys=True, separators=(',', ':'))+'\n').encode('ascii')
    fd = os.open(str(chainfile), flags, 0o600)
    try:
        n = os.write(fd, raw)
        if n != len(raw): raise OSError('ENROLL_SHORT_WRITE')
        os.fsync(fd)
    finally: os.close(fd)
    _fsync_dir(root)
    Witness(root)

class Handler(socketserver.StreamRequestHandler):
    def handle(self):
        self.connection.settimeout(4.0)
        raw = self.rfile.readline(MAX_LINE + 1)
        if len(raw)>MAX_LINE or not raw.endswith(b'\n'):
            self.wfile.write(b'DENY PROTOCOL\n'); return
        try: message = raw.decode('ascii').strip().split(' ')
        except UnicodeDecodeError:
            self.wfile.write(b'DENY PROTOCOL\n'); return
        response = 'DENY PROTOCOL'
        try:
            if len(message)==2 and message[0]=='CHECK':
                n = parse_epoch(message[1]); response = self.server.witness.check(n)
            elif len(message)==3 and message[0]=='ADVANCE':
                old,new = parse_epoch(message[1]),parse_epoch(message[2]); response = self.server.witness.advance(old,new)
        except (ValueError, OSError) as e:
            response = 'DENY INTEGRITY'
            print('R25_WITNESS_REFUSED reason='+str(type(e).__name__), flush=True)
        self.wfile.write((response+'\n').encode('ascii'))

def parse_epoch(s: str) -> int:
    if not s.isascii() or not s.isdecimal() or len(s)>10 or s[0]=='0': raise ValueError('EPOCH_SYNTAX')
    n = int(s)
    if n<1 or n>=4294967295: raise ValueError('EPOCH_RANGE')
    return n

class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address=True
    daemon_threads=True
    def __init__(self, addr, witness):
        self.witness = witness
        super().__init__(addr, Handler)


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument('--root', type=Path, required=True)
    group=ap.add_mutually_exclusive_group(required=True)
    group.add_argument('--enroll', type=int)
    group.add_argument('--status', action='store_true')
    group.add_argument('--serve', action='store_true')
    ap.add_argument('--listen', default='127.0.0.1')
    ap.add_argument('--port', type=int, default=0)
    args=ap.parse_args()
    try:
        if args.enroll is not None:
            enroll(args.root,args.enroll)
            print('R25_WITNESS_ENROLL=PASS epoch='+str(args.enroll), flush=True)
            return 0
        witness=Witness(args.root)
        if args.status:
            print('R25_WITNESS_STATUS='+json.dumps(witness.status(),sort_keys=True), flush=True)
            return 0
        if not (1<=args.port<=65535): raise ValueError('PORT_RANGE')
        with Server((args.listen,args.port),witness) as server:
            print('R25_WITNESS_READY bind='+args.listen+' port='+str(args.port)+' epoch='+str(witness.epoch), flush=True)
            server.serve_forever(poll_interval=0.2)
        return 0
    except (ValueError, OSError) as e:
        print('R25_WITNESS_FATAL='+str(e), file=sys.stderr, flush=True)
        return 2

if __name__=='__main__': raise SystemExit(main())

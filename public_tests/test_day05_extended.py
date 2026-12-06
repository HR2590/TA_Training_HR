#!/usr/bin/env python3
import argparse, concurrent.futures, contextlib, os, socket, sqlite3, struct, subprocess, tempfile, threading, time
from pathlib import Path

def frame(payload): return struct.pack('>H', len(payload)) + payload

def message(stan=123456, amount=1000, pan='4111111111111111', merchant='MERCHANT0000001', rc=None):
    fields={3:'000000',4:f'{amount:012d}',7:'1205120000',11:f'{stan:06d}',13:'1205',37:f'{stan:012d}',41:'TERM0001',42:merchant,49:'484'}
    if pan is not None: fields[2]=f'{len(pan):02d}'+pan
    if rc is not None: fields[39]=rc
    bitmap=sum(1 << (64-i) for i in fields)
    return frame((('0110' if rc is not None else '0100')+f'{bitmap:016X}'+''.join(fields[i] for i in sorted(fields))).encode())

def exact(s,n):
    data=b''
    while len(data)<n:
        part=s.recv(n-len(data))
        if not part: raise EOFError('Incomplete response')
        data+=part
    return data

def receive(s):
    h=exact(s,2); return h+exact(s,struct.unpack('>H',h)[0])

def closed(s):
    try: assert s.recv(1)==b'', 'Unexpected response'
    except ConnectionResetError: pass

def port():
    with socket.socket() as s:
        s.bind(('127.0.0.1',0)); return s.getsockname()[1]

@contextlib.contextmanager
def environment(mode='echo'):
    with tempfile.TemporaryDirectory() as tmp:
        db=Path(tmp)/'test.sqlite'; log=Path(tmp)/'gateway.log'
        with sqlite3.connect(db) as c:
            c.executescript(Path(args.schema).read_text())
            c.execute('INSERT OR IGNORE INTO authorized_merchants(merchant_ref) VALUES (?)',('MERCHANT0000001',))
        upstream=socket.socket(); upstream.bind(('127.0.0.1',0)); ap=upstream.getsockname()[1]
        done=threading.Event(); seen=[]; errors=[]; workers=[]
        def worker(s):
            with s:
                s.settimeout(.2)
                # Use blocking reads with a finite timeout; tests send complete frames promptly.
                s.settimeout(4)
                try:
                    while not done.is_set():
                        req=receive(s); seen.append(req)
                        if mode=='slow': done.wait(5); return
                        # STAN follows DE2, DE3, DE4 and DE7 in our test messages.
                        p=req[2:]; offset=20+2+int(p[20:22])+6+12+10
                        stan=int(p[offset:offset+6]); s.sendall(message(stan=stan,rc='00'))
                except (EOFError, ConnectionResetError, BrokenPipeError, socket.timeout): pass
                except Exception as e: errors.append(str(e))
        def accept():
            while not done.is_set():
                try: s,_=upstream.accept()
                except socket.timeout: continue
                except OSError: return
                t=threading.Thread(target=worker,args=(s,),daemon=True); workers.append(t); t.start()
        if mode!='off':
            upstream.listen(); upstream.settimeout(.1); threading.Thread(target=accept,daemon=True).start()
        else: upstream.close()
        gp=port(); env=dict(os.environ,ISO8583_DB_PATH=str(db),ISO8583_CONNECTION_TIMEOUT_MS='1000',ISO8583_RESPONSE_TIMEOUT_MS='1500',ISO8583_DB_TIMEOUT_MS='400')
        with log.open('w') as out:
            proc=subprocess.Popen([str(Path(args.gateway).resolve()),f'127.0.0.1:{gp}',f'127.0.0.1:{ap}'],env=env,stdout=out,stderr=subprocess.STDOUT)
            def client(): return socket.create_connection(('127.0.0.1',gp),timeout=5)
            try:
                for _ in range(100):
                    if proc.poll() is not None: raise RuntimeError('Gateway exited: '+log.read_text())
                    try:
                        with client(): pass
                        break
                    except OSError: time.sleep(.03)
                else: raise RuntimeError('Gateway did not start')
                yield client,db,seen,log
                assert not errors, errors
            except Exception:
                print(log.read_text()); raise
            finally:
                done.set(); upstream.close(); proc.terminate()
                try: proc.wait(3)
                except subprocess.TimeoutExpired: proc.kill(); proc.wait()

def rows(db):
    with sqlite3.connect(db) as c: return c.execute('SELECT status,outcome_code FROM transactions ORDER BY id').fetchall()

def invalid(data):
    with environment() as (client,db,seen,log):
        with client() as s: s.sendall(data); s.shutdown(socket.SHUT_WR); closed(s)
        assert not seen and not rows(db)

def decline(amount=1000,pan='4111111111111111',merchant='MERCHANT0000001',rc='61'):
    with environment('off') as (client,db,seen,log):
        with client() as s:
            s.sendall(message(amount=amount,pan=pan,merchant=merchant)); r=receive(s)
        assert r[2:6]==b'0110' and response_code(r)==rc, r
        assert rows(db)==[('DECLINED',rc)],rows(db)
        assert not seen

def response_code(r):
    p=r[2:]; bits=int(p[4:20],16); offset=20
    sizes={3:6,4:12,7:10,11:6,12:6,13:4,37:12,38:6}
    for i in range(2,40):
        if not bits & (1<<(64-i)): continue
        if i==39: return p[offset:offset+2].decode()
        if i==2: offset+=2+int(p[offset:offset+2])
        else: offset+=sizes[i]
    raise AssertionError('Missing DE39')

def failure(mode):
    with environment(mode) as (client,db,seen,log):
        with client() as s:
            start=time.monotonic(); s.sendall(message()); closed(s); elapsed=time.monotonic()-start
        if mode=='slow':
            assert 1.35<=elapsed<=3,elapsed; assert seen==[message()]; expected='Authorizer response timeout'
        else:
            assert elapsed<1.5,elapsed; expected='Authorizer connection failed'
        assert expected in log.read_text(),log.read_text()
        assert rows(db)==[('PENDING',None)],rows(db)

def allowed(kind):
    with environment() as (client,db,seen,log):
        def one(stan):
            with client() as s:
                req=message(stan); s.sendall(req[:5]); s.sendall(req[5:]); assert receive(s)==message(stan,rc='00')
        if kind=='parallel':
            with concurrent.futures.ThreadPoolExecutor(4) as pool: list(pool.map(one,range(123456,123460)))
            count=4
        elif kind=='multiple':
            with client() as s:
                s.sendall(message(123456)+message(123457)); assert receive(s)==message(123456,rc='00'); assert receive(s)==message(123457,rc='00')
            count=2
        else:
            with client() as bad, client() as good:
                bad.sendall(b'\x00\x00'); closed(bad); good.sendall(message()); assert receive(good)==message(rc='00')
            count=1
        assert len(seen)==count and set(seen)=={message(i) for i in range(123456,123456+count)}
        assert rows(db)==[('APPROVED','00')]*count
        assert 'Upstream response RC=00 latency_ms=' in log.read_text()

def db_lock():
    with environment() as (client,db,seen,log):
        with sqlite3.connect(db) as lock:
            lock.execute('BEGIN IMMEDIATE')
            with client() as s:
                start=time.monotonic(); s.sendall(message()); assert receive(s)==message(rc='00'); elapsed=time.monotonic()-start
            lock.rollback()
        assert elapsed<3,elapsed
        assert seen==[message()]
        assert 'Database persistence failed' in log.read_text()

if __name__=='__main__':
    p=argparse.ArgumentParser(); p.add_argument('--gateway',default='day05_codec_only/build/gateway'); p.add_argument('--schema',default='day05_codec_only/schema.sql'); args=p.parse_args()
    tests=[('Zero length',lambda:invalid(b'\x00\x00')),('Truncated frame',lambda:invalid(b'\x00\x20' + b'0100')),('Invalid bitmap',lambda:invalid(frame(b'0100Z000000000000000'))),('Local amount decline, upstream off',lambda:decline(amount=1000000)),('Local Luhn decline, upstream off',lambda:decline(pan='4111111111111112',rc='14')),('Unknown merchant, upstream off',lambda:decline(merchant='MERCHANT9999999',rc='03')),('Missing DE2',lambda:decline(pan=None,rc='30')),('Connection refused',lambda:failure('off')),('Response timeout',lambda:failure('slow')),('Multiple requests',lambda:allowed('multiple')),('Concurrent clients',lambda:allowed('parallel')),('Client failure isolation',lambda:allowed('isolation')),('SQLite write lock',db_lock)]
    failed=0
    for name,test in tests:
        try: test(); print('PASS:',name)
        except Exception as e: failed+=1; print('FAIL:',name,repr(e))
    print(f'\n{len(tests)-failed}/{len(tests)} passed')
    print('NOT TESTED: TCP connection timeout (requires a controlled dropped-SYN network).')
    raise SystemExit(bool(failed))

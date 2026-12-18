"""Local-only frame inference. No video frames are persisted."""
import argparse, fcntl, hashlib, json, math, os, secrets, subprocess, sys, threading, time
from pathlib import Path
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

os.chdir(Path(__file__).resolve().parent)
parser = argparse.ArgumentParser()
parser.add_argument('--cpu', action='store_true')
parser.add_argument('--no-open', action='store_true')
parser.add_argument('--port', type=int, default=0)
args = parser.parse_args()
cache = Path.home() / 'Library/Caches/local.yonglian.flow'
cache.mkdir(mode=0o700, parents=True, exist_ok=True)
feed = cache/'live.json'
lock = open(cache/'service.lock', 'a+')

def launch(url):
    print(url, flush=True)
    if not args.no_open:
        if subprocess.call(['open','-a','Google Chrome',url],stderr=subprocess.DEVNULL):
            subprocess.call(['open',url])
try:
    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
except BlockingIOError:
    lock.seek(0)
    url = lock.read().strip()
    if url.startswith('http://127.0.0.1:') and url[17:].isdigit():
        print('已有服务运行，正在打开页面')
        launch(url)
    else:
        print('服务正在启动，请稍等')
    sys.exit()
lock.seek(0)
lock.truncate()
import model
from model import cv, np
if hashlib.sha256(Path('data/yolox_s.onnx').read_bytes()).hexdigest() != 'c5c2d13e59ae883e6af3b45daea64af4833a4951c92d116ec270d9ddbe998063':
    sys.exit('模型文件校验失败，请恢复原始 yolox_s.onnx')
engine = model.initialize(args.cpu)
print('推理后端',engine)
token = secrets.token_hex(24)
zones = json.loads(Path('zones.json').read_text())
page = Path('live.in').read_text()
for key,filename in [('STYLE','base.css'),('LOGO','logo.svg'),('DRAW','paint.js'),('UI','live.js'),('ZONES','zones.json')]:
    page = page.replace('@@'+key+'@@',Path(filename).read_text())
page = page.replace('@@TOKEN@@',token).replace('@@ENGINE@@',engine).encode()
mutex = threading.Lock()
streams = {}
owner = None
last_seen = time.monotonic()
total = 0

def unlink_zone():
    global owner
    owner = None
    feed.unlink(missing_ok=True)

def infer(buf, headers):
    global owner,total
    stream = headers.get('X-Stream','')
    t = float(headers['X-Time'])
    src = headers['X-Source']
    zone = int(headers.get('X-Zone','-1'))
    if not (0<len(stream)<=80 and math.isfinite(t) and 0<=t<1e9 and -1<=zone<len(zones)):
        raise ValueError()
    img = cv.imdecode(np.frombuffer(buf,np.uint8),cv.IMREAD_COLOR)
    if img is None or max(img.shape[:2])>1600:
        raise ValueError()
    h,w = img.shape[:2]
    start = time.perf_counter()
    det = model.detect(img)
    cost = round((time.perf_counter()-start)*1000,1)
    inset = {'square':.14,'hall':.22}.get(src,0)
    if stream not in streams:
        if len(streams)>=8:
            streams.pop(next(iter(streams)))
        streams[stream]=model.Tracker()
    people,reset = streams[stream].update(det,t,w,h,inset)
    total += 1
    if zone>=0 and (owner!=stream or time.monotonic()-getattr(infer,'written',0)>.35):
        tmp = feed.with_suffix('.tmp')
        tmp.write_text(json.dumps(dict(at=time.time(),zone=zones[zone],count=len(people)),ensure_ascii=False))
        tmp.replace(feed)
        owner = stream
        infer.written = time.monotonic()
    elif zone<0 and owner==stream:
        unlink_zone()
    if total==1 or total%150==0:
        print('已推理',total,'帧，本帧',cost,'ms，检出',len(people),'人')
    return json.dumps(dict(people=people,ms=cost,inset=inset,reset=reset,seq=total,engine=engine),separators=(',',':')).encode()

class Handler(BaseHTTPRequestHandler):
    timeout = 10
    def log_message(self,*args):
        pass
    def reply(self,data=b'{}',mime='application/json',status=200):
        self.send_response(status)
        self.send_header('Content-Type',mime)
        self.send_header('Content-Length',str(len(data)))
        self.send_header('Cache-Control','no-store')
        self.send_header('X-Frame-Options','DENY')
        self.send_header('Cross-Origin-Resource-Policy','same-origin')
        self.send_header('Content-Security-Policy',"default-src 'self'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; media-src blob: 'self'; img-src 'self' data:; frame-ancestors 'none'")
        self.end_headers()
        try:
            self.wfile.write(data)
        except OSError:
            pass
    def do_GET(self):
        global last_seen
        if self.headers.get('Host')!=host:
            return self.reply(status=403)
        if self.path=='/':
            last_seen = time.monotonic()
            return self.reply(page,'text/html; charset=utf-8')
        if self.path in ('/square.mp4','/hall.mp4'):
            return self.reply(Path('data'+self.path).read_bytes(),'video/mp4')
        self.reply(status=404)
    def do_POST(self):
        global last_seen
        if (self.headers.get('Host')!=host or self.headers.get('Origin')!=url
                or self.headers.get('X-Token')!=token):
            return self.reply(status=403)
        last_seen = time.monotonic()
        if self.path=='/ping':
            return self.reply()
        if self.path=='/exit':
            self.reply()
            return self.server.shutdown()
        if self.path=='/release':
            with mutex:
                if owner==self.headers.get('X-Stream'):
                    unlink_zone()
            return self.reply()
        if self.path!='/frame':
            return self.reply(status=404)
        try:
            size = int(self.headers.get('Content-Length','0'))
            if not 0<size<4_000_000:
                return self.reply(status=413)
            buf=self.rfile.read(size)
            with mutex:
                answer=infer(buf,self.headers)
        except (ValueError,TypeError,KeyError,cv.error):
            return self.reply(status=400)
        except Exception as exc:
            print('本帧处理失败',type(exc).__name__,str(exc)[:180])
            return self.reply(status=500)
        self.reply(answer)

server = ThreadingHTTPServer(('127.0.0.1',args.port),Handler)
host = '127.0.0.1:'+str(server.server_port)
url = 'http://'+host
lock.write(url)
lock.flush()
def watchdog():
    while True:
        time.sleep(15)
        if time.monotonic()-last_seen>240:
            server.shutdown()
            return
threading.Thread(target=watchdog,daemon=True).start()
try:
    launch(url)
    server.serve_forever()
except KeyboardInterrupt:
    pass
finally:
    server.server_close()
    with mutex:
        unlink_zone()
    lock.seek(0)
    lock.truncate()
    print('推理服务已停止')


"""Run official YOLOX-S / COCO on decoded camera frames. Only class 0 is retained."""
from pathlib import Path
import os,time,json
import numpy as np
import onnxruntime as ort
import cv2 as cv
os.chdir(Path(__file__).resolve().parent)
cv.setNumThreads(1)
opts=ort.SessionOptions()
opts.intra_op_num_threads=4
opts.inter_op_num_threads=1
opts.log_severity_level=3
def initialize(cpu=False):
 global sess
 ep=['CPUExecutionProvider']
 if not cpu and 'CoreMLExecutionProvider' in ort.get_available_providers():
  ep.insert(0,'CoreMLExecutionProvider')
 try:
  sess=ort.InferenceSession('data/yolox_s.onnx',opts,providers=ep)
  detect(np.zeros((640,640,3),np.uint8))
 except Exception:
  if len(ep)==1:raise
  print('Core ML 初始化失败，改用 CPU')
  return initialize(True)
 return 'Core ML + CPU' if 'CoreMLExecutionProvider' in sess.get_providers() else 'CPU'
grid=np.concatenate([np.indices((n,n))[::-1].reshape(2,-1).T for n in [80,40,20]]).astype('f')
scale=np.concatenate([np.full((n*n,1),640/n,'f') for n in [80,40,20]])
def detect(frame):
 h,w=frame.shape[:2]
 scale0=640/max(h,w)
 x=np.full((640,640,3),114,dtype=np.float32)
 ih,iw=max(1,int(h*scale0)),max(1,int(w*scale0))
 x[:ih,:iw]=cv.resize(frame,(iw,ih))
 pred=sess.run(None,{'images':np.ascontiguousarray(x.transpose(2,0,1)[None])})[0][0]
 score=pred[:,4]*pred[:,5]
 ok=(score>=.14)&(pred[:,5:85].argmax(axis=1)==0)
 sz=np.exp(pred[ok,2:4])*scale[ok]/scale0
 xy=(pred[ok,:2]+grid[ok])*scale[ok]/scale0 - sz/2
 a=np.clip(xy,0,[w,h]);b=np.clip(xy+sz,0,[w,h])
 boxes=np.c_[a,b-a]
 ix=cv.dnn.NMSBoxes(boxes.tolist(),score[ok].tolist(),.14,.51)
 return [[round(float(v),2) for v in boxes[j]]+[round(float(score[ok][j]),4)] for j in np.asarray(ix).flatten() if min(boxes[j,2:])>5]

from scipy.optimize import linear_sum_assignment
def pair(a,b):
 a=a[:,None,:];b=b[None,:,:]
 area=np.prod(np.maximum(0,np.minimum(a[:,:,:2]+a[:,:,2:],b[:,:,:2]+b[:,:,2:])-np.maximum(a[:,:,:2],b[:,:,:2])),axis=2)
 iou=area/(a[:,:,2]*a[:,:,3]+b[:,:,2]*b[:,:,3]-area+1e-6)
 d=np.linalg.norm(a[:,:,:2]+a[:,:,2:]*.5-b[:,:,:2]-b[:,:,2:]*.5,axis=2)/np.maximum(a[:,:,3],b[:,:,3])
 return 1-iou+.42*d

class Tracker:
    """短时关联，按视频时间估算位移。每次切换或跳转都清空。"""
    def __init__(self):
        self.tracks = {}
        self.idx = 0
        self.last = -1

    def update(self, obs, t, w, h, inset):
        reset = t <= self.last or t-self.last > 1
        if reset:
            self.tracks.clear()
        self.last = t
        tracks = self.tracks = {k:v for k,v in self.tracks.items() if t-v[0] < .55}
        keys = list(tracks)
        matches = {}
        boxes = np.asarray(obs).reshape(-1,5)[:,:4]
        if keys and len(boxes):
            prev = np.stack([tracks[k][1]+tracks[k][2]*(t-tracks[k][0]) for k in keys])
            cost = pair(prev,boxes)
            for r,c in zip(*linear_sum_assignment(cost)):
                if cost[r,c] < .98:
                    matches[c] = keys[r]
        result = []
        for j,b in enumerate(boxes):
            score = obs[j][-1]
            if j not in matches:
                if score < .32:
                    continue
                self.idx += 1
                k,vel,hist = self.idx, b*0, []
            else:
                k = matches[j]
                then,old,v,hist = tracks[k]
                dt = t-then
                vel = .64*v+.36*(b-old)/max(.012,dt)
                b = .76*b+.24*(old+v*dt)
            tracks[k] = (t,b,vel,hist)
            x,y,bw,bh = b
            u,v = (x+bw/2)/w,(y+bh)/h
            gx,gy,state = -1.,-1.,0
            if 0<=u<=1 and 0<=v<.993 and sum(boxes[j,1::2])<h*.996:
                # 与样片一致的梯形地面近似。未标定的输入只使用归一化坐标。
                den = 1-2*inset+2*inset*v
                gx,gy = ((1-2*inset)*u+inset*v)/den, v/den
                hist.append((t,[gx,gy]))
                while hist[0][0]<t-.9:
                    hist.pop(0)
                if len(hist)>2 and t-hist[0][0]>=.56:
                    path = np.asarray([a[1] for a in hist])
                    m = max(1,min(4,len(path)//3))
                    delta = np.linalg.norm(np.median(path[-m:],0)-np.median(path[:m],0))
                    state = 1 if delta>.023 else 2
            result.append([k,*[round(float(q),1) for q in b],round(float(gx),4),round(float(gy),4),state,round(score,3)])
        return result,reset


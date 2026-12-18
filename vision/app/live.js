const $=id=>document.getElementById(id),display=$('display'),ground=$('ground'),zone=$('zone')
const ids=['square','hall','local','cam']
zones.forEach((z,i)=>zone.add(new Option(z,i)))
let active,closed=false,selected=0
const post=(path,id,params={})=>fetch('/'+path,{method:'POST',...params,headers:{'X-Token':token,'X-Stream':id,...params.headers}})
function statusText(s,off=false){
 $('status').textContent=s
 $('status').toggleAttribute('data-stop',off)
}
function note(msg=''){
 $('message').hidden=!msg
 $('message').textContent=msg
}
function binding(){
 $('binding').textContent=zone.value<0?'选择一个景点，可将本帧检出人数送到 Mac 全功能版 1.26.4。':
 '联动演示 · '+zones[zone.value]+'使用视频检出人数，其余点位使用模拟数据。暂停后自动恢复全园模拟。'
}
function release(a){
 if(a)post('release',a.id,{keepalive:true}).catch(()=>{})
}
function clean(){
 const a=active
 active=null
 if(!a)return
 release(a)
 a.v.pause()
 if(a.v.srcObject)a.v.srcObject.getTracks().forEach(t=>t.stop())
 if(a.url)URL.revokeObjectURL(a.url)
 a.v.removeAttribute('src')
 a.v.srcObject=null
 a.v.load()
}
function clearView(){
 selected=0
 $('export').disabled=true
 for(const id of ['people','located','moving'])$(id).textContent='—'
 $('item').textContent='等待识别结果'
 $('key').textContent=''
 for(const can of [display,ground])can.getContext('2d').clearRect(0,0,can.width,can.height)
}
function failure(msg){
 clearView()
 clean()
 statusText('已停止',true)
 $('play').disabled=true
 $('stat').textContent='已停止'
 zone.value=-1
 binding()
 note(msg)
}
function render(){
 const a=active
 if(!a||!a.result)return
 const F=a.result.people, n=a.D.frames.length-1
 const p=F.find(x=>x[0]===selected)
 if(!p)selected=0
 const ctx=display.getContext('2d')
 ctx.drawImage(a.last,0,0)
 boxes(ctx,a.D,n,selected,$('show').checked)
 const c=ground.getContext('2d')
 c.setTransform(1.5,0,0,1.5,0,0)
 plane(c,a.D,n,selected,$('trails').checked,$('heat').checked)
 const count=counts(F)
 ;['people','located','moving'].forEach((id,i)=>$(id).textContent=count[i])
 $('key').innerHTML=[1,2,0].map((i,j)=>'<span><i style="background:'+tones[i]+'"></i>'+tags[i]+'　'+count[j+2]+'</span>').join('')
 $('item').textContent=p?'轨迹 #'+p[0]+'　检测分数 '+Math.round(p[8]*100)+'%　'+tags[p[7]]+(p[5]>=0?'　X '+p[5].toFixed(2)+'　Y '+p[6].toFixed(2):'　脚部超出画面'):'点击检测框或圆点查看轨迹。新轨迹需观察约 0.6 秒。'
}
function pick(e){
 const a=active
 if(!a?.result)return
 const el=e.target,r=el.getBoundingClientRect(),scale=Math.min(r.width/el.width,r.height/el.height)
 const x=(e.clientX-r.left-r.width/2)/scale+el.width/2,y=(e.clientY-r.top-r.height/2)/scale+el.height/2
 let found,dist=Infinity
 for(const p of a.result.people){
  let d
  if(el===display){
   if(x<p[1]||x>p[1]+p[3]||y<p[2]||y>p[2]+p[4])continue
   d=p[3]*p[4]
  }else{
   if(p[5]<0)continue
   d=Math.hypot(x/1.5-36-p[5]*528,y/1.5-38-p[6]*425)
   if(d>20)continue
  }
  if(d<dist){dist=d; found=p}
 }
 selected=found&&found[0]!==selected?found[0]:0
 render()
}
ground.onclick=display.onclick=pick
for(const id of ['show','heat','trails'])$(id).onchange=render
function reset(a){
 release(a)
 a.id=crypto.randomUUID()
 a.times=[]
 a.D.frames=[]
 a.result=null
 a.prev=-1
 selected=0
 $('export').disabled=true
}
async function step(a,tm){
 const v=a.v,id=a.id
 if(a!==active||a.busy||v.readyState<2||v.seeking||a.prev===tm)return
 a.busy=true
 a.prev=tm
 try{
  const scale=Math.min(1,1440/Math.max(v.videoWidth,v.videoHeight))
  const w=Math.round(v.videoWidth*scale),h=Math.round(v.videoHeight*scale)
  if(a.snap.width!==w||a.snap.height!==h){a.snap.width=w;a.snap.height=h}
  a.snap.getContext('2d').drawImage(v,0,0,w,h)
  const blob=await new Promise(resolve=>a.snap.toBlob(resolve,'image/jpeg',.89))
  if(a!==active||id!==a.id)return
  const response=await post('frame',id,{body:blob,headers:{'X-Time':String(tm),'X-Source':a.key,'X-Zone':v.paused?'-1':zone.value},signal:AbortSignal.timeout(10000)})
  if(!response.ok)throw Error(response.status)
  const res=await response.json()
  if(a!==active||id!==a.id)return
  if(res.reset){a.D.frames=[];selected=0}
  const now=performance.now()
  a.times.push(now)
  while(a.times.length>2&&a.times[0]<now-1800)a.times.shift()
  const fps=(a.times.length-1)*1000/Math.max(1,now-a.times[0])
  a.result=res
  if(display.width!==w||display.height!==h){
   display.width=a.last.width=w
   display.height=a.last.height=h
  }
  a.last.getContext('2d').drawImage(a.snap,0,0)
  a.D.w=w;a.D.h=h;a.D.inset=res.inset
  a.D.fps=Math.max(3,fps)
  a.D.frames.push(res.people)
  if(a.D.frames.length>80)a.D.frames.shift()
  a.time=tm
  render()
  $('stat').textContent=(a.times.length>2?fps.toFixed(1):'…')+' FPS　'+res.ms+' ms'
  $('total').textContent='本次服务已推理 '+res.seq+' 帧 · '+res.engine
  $('time').textContent=Math.floor(tm/60)+':'+String(Math.floor(tm%60)).padStart(2,'0')
  if(!a.drag)$('seek').value=tm
  $('export').disabled=false
  statusText(v.paused?'已暂停':'实时推理中',v.paused)
 }catch(e){
  if(a===active&&id===a.id)failure('无法取得本机推理结果。请检查终端窗口，必要时重新双击启动工具。')
 }finally{a.busy=false}
}
function watch(a){
 if(active!==a)return
 const v=a.v
 if(v.requestVideoFrameCallback){
  v.requestVideoFrameCallback((_,m)=>{if(a!==active)return;watch(a);if(!v.paused)step(a,m.mediaTime)})
 }else requestAnimationFrame(()=>{if(active!==a)return;watch(a);if(!v.paused)step(a,v.currentTime)})
}
async function start(key,file){
 if(closed)return
 clean()
 note()
 const v=document.createElement('video')
 v.muted=true;v.playsInline=true;v.loop=key!=='cam'
 const a=active={key,v,id:crypto.randomUUID(),times:[],snap:document.createElement('canvas'),last:document.createElement('canvas'),D:{key,frames:[]}}
 selected=0
 zone.value=-1;binding()
 ids.forEach(id=>$(id).setAttribute('aria-pressed',key===id))
 $('source').textContent=key==='cam'?'本机摄像头 · 无音频':key==='local'?'本地视频 · '+file.name:'实拍样片 · '+$(key).textContent+'　/　当前帧送入本机模型'
 $('export').disabled=true
 $('play').disabled=true
 $('play').textContent=key==='cam'?'关闭镜头':'暂停'
 $('seek').hidden=key==='cam'
 $('seek').value=0
 $('time').textContent=''
 $('stat').textContent='等待首帧'
 clearView()
 statusText(key==='cam'?'等待授权':'正在读取')
 try{
  if(key==='cam'){
   const stream=await navigator.mediaDevices.getUserMedia({video:{width:{ideal:1280},height:{ideal:720}},audio:false})
   if(active!==a){stream.getTracks().forEach(t=>t.stop());return}
   v.srcObject=stream
   stream.getVideoTracks()[0].onended=()=>{if(a===active)failure('镜头已断开，可重新选择输入。')}
  }else{
   const blob=file||await (await fetch('/'+key+'.mp4')).blob()
   if(active!==a)return
   a.url=URL.createObjectURL(blob);v.src=a.url
  }
  v.onerror=()=>{if(active===a)failure('浏览器无法解码该视频，请使用 H.264 MP4。')}
  await v.play()
  if(a!==active)return
  $('play').disabled=false
  if(key!=='cam')$('seek').max=v.duration
  watch(a)
 }catch(err){
  if(active===a)failure(key==='cam'?'摄像头不可用，请检查浏览器与 macOS 的相机权限。':'无法打开视频，请尝试 H.264 MP4。')
 }
}
for(const id of ['square','hall','cam'])$(id).onclick=()=>start(id)
$('local').onclick=()=>$('file').click()
$('file').onchange=e=>{const f=e.target.files[0];if(f)start('local',f);e.target.value=''}
$('play').onclick=async()=>{
 const a=active
 if(!a)return
 if(a.key==='cam'){clean();clearView();zone.value=-1;binding();statusText('镜头已关闭',true);$('play').disabled=true;$('stat').textContent='已停止';return}
 if(a.v.paused){
  a.times=[];await a.v.play();$('play').textContent='暂停'
 }else{
  a.v.pause();release(a);$('play').textContent='继续';statusText('已暂停',true)
 }
}
$('seek').oninput=()=>{if(active)active.drag=true}
$('seek').onchange=()=>{
 const a=active
 if(!a)return
 a.drag=false;reset(a)
 a.v.onseeked=()=>{a.v.onseeked=null;const once=()=>{if(active===a&&a.v.paused){if(a.busy)setTimeout(once,25);else step(a,a.v.currentTime)}};once()}
 a.v.currentTime=Number($('seek').value)
}
zone.onchange=()=>{release(active);binding()}
$('export').onclick=()=>{
 const a=active
 if(!a?.result)return
 const data={source:a.key,seconds:a.time,width:a.D.w,height:a.D.h,model:'YOLOX-S',count:a.result.people.length,tracks:a.result.people.map(([id,x,y,w,h,u,v,s,score])=>({id,box:[x,y,w,h],relative:u>=0?[u,v]:null,state:tags[s],score}))}
 const el=document.createElement('a')
 el.href=URL.createObjectURL(new Blob([JSON.stringify(data,null,2)],{type:'application/json'}))
 el.download='客流识别-'+a.result.seq+'.json';el.click()
 setTimeout(()=>URL.revokeObjectURL(el.href),1000)
}
$('quit').onclick=async()=>{
 closed=true;clean()
 await post('exit','all').catch(()=>{})
 location.replace('about:blank')
}
addEventListener('pagehide',clean)
setInterval(()=>{if(closed)return;post('ping','local').then(r=>{if(!r.ok)throw Error()}).catch(()=>failure('推理服务已断开，请重新启动。'))},10000)
start('square')

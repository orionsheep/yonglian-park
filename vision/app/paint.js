const tones=['#e5f2fa','#4af5ce','#ffbe54'],tags=['观察中','移动','短暂停留'];
function rect(c,x,y,w,h,r,fill,stroke){
 c.beginPath();c.roundRect(x,y,w,h,r);
 if(fill){c.fillStyle=fill;c.fill()}if(stroke){c.strokeStyle=stroke;c.stroke()}
}
function txt(c,s,x,y,size,color,bold=500,align='left',font='"PingFang SC","Microsoft YaHei",sans-serif'){
 c.fillStyle=color;c.font=bold+' '+size+'px '+font;c.textBaseline='middle';c.textAlign=align;c.fillText(s,x,y)
}
function dot(c,x,y,r,col,stroke){
 c.beginPath();c.arc(x,y,r,0,Math.PI*2);c.fillStyle=col;c.fill();
 if(stroke){c.strokeStyle=stroke;c.stroke()}
}
function line(c,x,y,X,Y,col,th=1){
 c.strokeStyle=col;c.lineWidth=th;c.beginPath();c.moveTo(x,y);c.lineTo(X,Y);c.stroke()
}
function counts(F){let ok=F.filter(a=>a[5]>=0);return [F.length,ok.length,ok.filter(b=>b[7]==1).length,ok.filter(b=>b[7]==2).length,ok.filter(b=>!b[7]).length]}
function boxes(c,D,n,selected=0,show=true){
 if(!show)return;
 c.save();c.lineWidth=2.1;
 for(let [k,x,y,w,h,gx,gy,s,score] of D.frames[n]){
  const hot=k===selected,col=hot?'#fff':tones[s];
  if(selected&&!hot)c.globalAlpha=.39;
  c.lineWidth=hot?4:2.1;c.shadowColor='#0715148c';c.shadowBlur=2.5;
  rect(c,x,y,w,h,3,hot?'#fff4':null,col);
  c.globalAlpha=1;if(selected&&!hot)continue;
  c.lineWidth=1.8;
  if(gx>=0)dot(c,x+w/2,y+h,4.4,col,'#0b3d36');
  if(hot||(!selected&&k<=4&&y>27)){
   let str=hot?'#'+k+'  '+Math.round(score*100)+'%':'#'+k;
   let bw=hot?111:46;let px=Math.min(D.w-bw,x),py=Math.max(0,y-26);
   c.shadowBlur=0;rect(c,px,py,bw,26,4,'#082b29ed');txt(c,str,px+7,py+14,18,col,600)
  }
 }
 c.restore()
}
function plane(c,D,n,selected=0,trails=true,heat=false){
 c.save();c.fillStyle='#112e2d';c.fillRect(0,0,600,520);
 const xx=x=>36+528*x,yy=y=>38+425*y;
 for(let x=0;x<600;x+=33)line(c,x,0,x,520,'#c6e5c511');
 for(let y=0;y<520;y+=33)line(c,0,y,600,y,'#c6e5c511');
 let a=D.inset;
 c.beginPath();c.moveTo(xx(0),yy(0));c.lineTo(xx(1),yy(0));c.lineTo(xx(1-a),yy(1));c.lineTo(xx(a),yy(1));c.closePath();c.fillStyle='#1c403c';c.fill();c.lineWidth=1.4;c.setLineDash([5,5]);c.strokeStyle='#85aea5';c.stroke();c.setLineDash([]);
 for(let i=1;i<=7;i++){let y=i/8;line(c,xx(a*y),yy(y),xx(1-a*y),yy(y),'#deffeb20')}
 for(let i=1;i<12;i++)line(c,xx(i/12),yy(0),xx(a+(1-2*a)*i/12),yy(1),'#deffeb19');
 if(D.key==='square'){
 c.save();c.beginPath();c.rect(36,38,528,425);c.clip();c.beginPath();c.ellipse(307,53,86,64,0,0,Math.PI*2);c.fillStyle='#254d4b';c.fill();c.lineWidth=1;c.strokeStyle='#71938a';c.stroke();txt(c,'喷 泉',307,73,16,'#bdd2ca',500,'center');c.restore()
 }
 txt(c,'远端',300,18,15,'#a2bfb4',500,'center');txt(c,'近端',300,489,15,'#a2bfb4',500,'center');
 let f=D.frames[n],all=new Map();
 if(trails)for(let i=Math.max(0,n-Math.round(D.fps*1.35));i<=n;i+=2){
  for(let p of D.frames[i])if(p[5]>=0){if(!all.has(p[0]))all.set(p[0],[]);all.get(p[0]).push(p)}
 }
 if(heat)for(let p of f)if(p[5]>=0){
 let x=xx(p[5]),y=yy(p[6]),g=c.createRadialGradient(x,y,1,x,y,45);g.addColorStop(0,'#ffb338b0');g.addColorStop(.5,'#e8ee6640');g.addColorStop(1,'#45f5c100');c.fillStyle=g;c.fillRect(x-46,y-46,92,92)
 }
 for(let p of f){
  let k=p[0];if(p[5]<0)continue;let x=xx(p[5]),y=yy(p[6]),hot=selected===k,col=tones[p[7]];
  c.globalAlpha=selected&&!hot?.4:1;
  const h=all.get(k)||[];
  for(let i=1;i<h.length;i++){c.globalAlpha=(selected&&!hot?.24:.85)*i/h.length;line(c,xx(h[i-1][5]),yy(h[i-1][6]),xx(h[i][5]),yy(h[i][6]),col,hot?4:2.6)}
  c.globalAlpha=selected&&!hot?.4:1;c.lineWidth=1.8;dot(c,x,y,hot?13:10,col+'28');dot(c,x,y,hot?8:6,col,'#0c322e');
  if(hot||(!selected&&k<=4)){if(hot){c.lineWidth=2;dot(c,x,y,16,'#ffffff0a','#fff')}txt(c,'#'+k,x+10,y-12,16,'#fff',600)}
 }
 c.restore()
}

import fs from 'node:fs'
import vm from 'node:vm'
import assert from 'node:assert/strict'
const read = path => fs.readFileSync(new URL(path,import.meta.url),'utf8')
const html = read('planner.html')
assert.equal(html===read('游客游线规划图.html'),true)
const nodes = new Map()
function get(id){
 if(!nodes.has(id))nodes.set(id,{
  replaceChildren(){},setAttribute(){},querySelector:s=>get(id+s)
 })
 return nodes.get(id)
}
get('start').value='09:00'
get('speed').value='66.6666667'
get('speed').selectedOptions=[{textContent:'4 km/h'}]
let output
const context = {window:{},document:{getElementById:get,createElement:()=>({click(){}})},
 Blob,URL:{createObjectURL(blob){output=blob}},setTimeout(){}}
// Only stub the SVG viewport. Exercise original row handlers, timing and download.
vm.runInNewContext(html.split('<script>')[1].split('</script>')[0].replace('window.onresize=view;','fit=()=>{};pick=()=>{};'),context)
assert.equal(get('end').textContent,'11:37')
get('row4input').value='25'
get('row4input').oninput()
assert.equal(get('end').textContent,'11:52')
get('save').onclick()
const txt=await output.text()
assert.match(txt,/11:52 结束/)
assert.match(txt,/摩天轮.*停留 25 分钟/)
process.stdout.write(txt)

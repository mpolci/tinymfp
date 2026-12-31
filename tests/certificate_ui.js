const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict')
const html=fs.readFileSync(__dirname+'/../main/index.html','utf8')
const script=html.split('<script>')[1].split('</script>')[0]
async function exercise(lang){
  const elements={},calls=[]
  for(const [,id] of html.matchAll(/ id="([^"]+)"/g))
    elements[id]={dataset:{},querySelector(){return {}},scrollIntoView(){},reset(){}}
  const board={id:0,state:0,port:24,mode:2,devices:[],present:true,tls_trial:false}
  const cert={host:'tinymfp.local',matches:true,sha256:'A'.repeat(64),remaining:240,
    start:'2020-01-01T00:00:00Z',end:'2099-01-01T00:00:00Z',issuer:'CN=Example'}
  let poll
  const context={
    Blob,document:{documentElement:{lang},querySelectorAll:()=>[],getElementById:id=>elements[id],querySelector:()=>({})},
    setInterval:fn=>{poll=fn},clearInterval(){},confirm:()=>true,
    async fetch(path,{headers,body}){
      assert.equal(headers['X-TinyMFP'],'12345678')
      calls.push({path,body})
      if(path==='/status')return {ok:true,json:async()=>board}
      return {ok:true,json:async()=>cert,text:async()=>'OK'}
    }
  }
  vm.runInNewContext(script,context)
  elements.pin.value='12345678'
  await elements.auth.onsubmit({preventDefault(){}})
  assert.equal(elements.generate.disabled,true)
  board.mode=0
  await poll()
  assert.equal(elements.generate.disabled,false)
  elements.cert.open=true
  await elements.cert.ontoggle()
  assert.equal(elements.certHash.textContent,cert.sha256)
  assert.ok(elements.expiry.textContent.includes('2099'))
  cert.matches=false
  await elements.cert.ontoggle()
  assert.match(elements.certStatus.textContent,/mismatch|non corrispondente/)
  cert.matches=true
  await elements.generate.onclick()
  assert.match(calls.at(-1).body,/^G\d{10}$/)
  assert.equal(elements.certPreview.hidden,false)
  elements.certFile.files=[new Blob(['certificate'])]
  elements.keyFile.files=[new Blob(['key'])]
  await elements.certUpload.onsubmit({preventDefault(){}})
  assert.match(await calls.at(-1).body.text(),/^U\d{10}certificate\x00key$/)
  board.tls_trial=true
  await poll()
  assert.equal(elements.certTrial.hidden,false)
  assert.equal(elements.certManage.hidden,true)
  await elements.keep.onclick()
  assert.ok(calls.some(c=>c.body==='C'+cert.sha256))
  elements.revert.onclick()
  assert.equal(calls.at(-1).body,'R')
}
Promise.all(['it','en'].map(exercise)).then(()=>console.log('Certificate UI OK'))
  .catch(error=>{console.error(error);process.exitCode=1})

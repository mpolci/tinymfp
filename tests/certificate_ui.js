const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict')
const html=fs.readFileSync(__dirname+'/../main/index.html','utf8')
const script=html.split('<script>')[1].split('</script>')[0]
async function exercise(lang,upload){
  const elements={},calls=[]
  for(const [,id] of html.matchAll(/ id="([^"]+)"/g))
    elements[id]={dataset:{},querySelector(){return {}},scrollIntoView(){},reset(){}}
  const board={id:0,state:0,port:24,mode:2,devices:[],present:true}
  const cert={host:'tinymfp.local',matches:true,sha256:'A'.repeat(64),
    start:'2020-01-01T00:00:00Z',end:'2099-01-01T00:00:00Z',issuer:'CN=Example'}
  let poll,approve=false,confirmations=0
  const context={
    Blob,document:{documentElement:{lang},querySelectorAll:()=>[],getElementById:id=>elements[id],querySelector:()=>({})},
    setInterval:fn=>{poll=fn},clearInterval(){},confirm:()=>{confirmations++;return approve},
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
  elements.certFile.files=[new Blob(['certificate'])]
  elements.keyFile.files=[new Blob(['key'])]
  elements.certUpload.reset=()=>{}
  const submit=()=>upload?elements.certUpload.onsubmit({preventDefault(){}}):elements.generate.onclick()
  const before=calls.length
  await submit()
  assert.equal(calls.length,before)
  assert.equal(confirmations,1)
  approve=true
  await submit()
  assert.equal(confirmations,2)
  assert.equal(calls.length,before+1)
  assert.equal(calls.at(-1).path,'/certificate/install')
  if(upload)assert.match(await calls.at(-1).body.text(),/^U\d{10}certificate\x00key$/)
  else assert.match(calls.at(-1).body,/^G\d{10}$/)
  assert.equal(elements.panel.hidden,true)
}
Promise.all(['it','en'].flatMap(lang=>[exercise(lang,false),exercise(lang,true)]))
  .then(()=>console.log('Single confirmation for generation and upload OK'))
  .catch(error=>{console.error(error);process.exitCode=1})

// Exercise the embedded UI without a network or a real printer.
const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict')
const html=fs.readFileSync(__dirname+'/../main/index.html','utf8')
const model={id:0,simulate:false,state:0,port:144,present:true,armed:false,mode:0,phase:'In attesa',
  claims:1,sends:2,sd_jobs:0,sd_bytes:0,reconnects:1,outage_ms:44633,device:'Standby o errore',setup:false,host:'ESP_OK',devices:[],light:40,preferences:[1,0,40,7,5]}
const elements={}
for(const [,id] of html.matchAll(/ id="([^"]+)"/g))
  elements[id]={dataset:new Proxy({},{set(obj,key,v){obj[key]=String(v);return true}}),scrollIntoView(){},focus(){},button:{},querySelector(){return this.button}}
const bar={},requests=[]
let consent=false,expired=false,poll
const context={
  document:{documentElement:{lang:"it"},querySelectorAll:()=>[],getElementById:id=>elements[id],querySelector:s=>bar},
  setInterval:fn=>{poll=fn;return 1},clearInterval:()=>{poll=null},
  setTimeout:()=>{},confirm:()=>consent,
  async fetch(path,options){
    requests.push([path,options.body])
    if(expired)return {status:403}
    if(path==='/preferences')model.preferences=Array.from(options.body)
    if(path==='/paper')model.mode=Number(options.body)
    if(path==='/samsung-probe')return {ok:true,json:async()=>({result:'ok',mono:667,color:934})}
    return {ok:true,json:async()=>({...model}),text:async()=>'OK'}
  }
}
vm.createContext(context)
vm.runInContext(html.split('<script>')[1].split('</script>')[0],context)
const next=()=>new Promise(resolve=>setImmediate(resolve))
async function test(){
  elements.pin.value='test'
  await elements.auth.onsubmit({preventDefault(){}})
  assert.equal(elements.mode.textContent,'In pausa')
  assert.match(elements.device.textContent,/0x90/)
  assert.equal(elements.samsungInfo.hidden,true)
  assert.equal(elements.verify.hidden,true)
  elements.auto.onclick()
  assert.equal(requests.length,1)
  assert.match(elements.future.textContent,/In pausa/)
  assert.match(elements.radio.textContent,/44.6 s/)
  elements.editOptions.onclick()
  assert.equal(elements.options.open,true)
  assert.equal(elements.normal.value,40)
  assert.equal(elements.power.value,'0')
  const save=()=>elements.preferences.onsubmit({preventDefault(){}})
  elements.normal.value=25
  elements.dim.value=30
  await save()
  assert.equal(requests.length,1)
  elements.dim.value=5
  elements.power.value='1'
  await save()
  assert.equal(requests.length,1)
  consent=true
  await save()
  assert.deepEqual(model.preferences,[1,1,25,5,5])
  assert.match(elements.startup.textContent,/Avvio automatico/)
  assert.equal(model.mode,0)
  assert.equal(elements.wake.hidden,false)
  model.toner={state:'reading'}
  await poll()
  assert.equal(elements.toner.disabled,true)
  assert.equal(elements.auto.disabled,true)
  assert.equal(elements.levels.hidden,true)
  model.toner={state:'ok',raw:[1,1,3,255,36,89,51,0]}
  for(let i=0;i<4;i++)elements['ink'+i].style={setProperty(k,v){this[k]=v}}
  await poll()
  assert.equal(elements.levels.hidden,false)
  assert.equal(elements.ink0.textContent,'Nero 36%')
  assert.equal(elements.ink1.textContent,'Ciano 89%')
  assert.equal(elements.ink2.textContent,'Magenta 51%')
  assert.equal(elements.ink3.style['--value'],'0%')
  model.port=0x98
  model.device='Stato incerto, controlla spie'
  model.toner.raw=[1,1,1,255,36,89,51,0]
  model.toner.samsung={name:'Ready',label:'Pronta',code:'',level:0,verified:true,age:8}
  await poll()
  assert.equal(elements.device.textContent,'Pronta')
  assert.equal(elements.device.dataset.level,'0')
  assert.equal(elements.verify.hidden,true)
  assert.equal(elements.portNote.hidden,true)
  assert.equal(elements.samsungInfo.hidden,false)
  assert.equal(elements.samsungInfo.textContent,'Samsung · Ready · 01 01 01 FF · 8 s fa')
  assert.equal(elements.readUsage.disabled,false)
  await elements.readUsage.onclick()
  assert.match(elements.usageResult.textContent,/1601 pagine.*667 in nero.*934 a colori/)
  model.recent=true
  await poll()
  assert.equal(elements.usageResult.textContent,'')
  assert.equal(elements.readUsage.disabled,true)
  await elements.readUsage.onclick()
  assert.equal(requests.filter(([path,id])=>path==='/samsung-probe'&&id==='A').length,1)
  model.recent=false
  assert.match(elements.usbPort.textContent,/Stato incerto.*0x98/)
  model.port=0x38
  model.device='Carta esaurita'
  await poll()
  assert.match(elements.device.textContent,/Carta esaurita/)
  assert.equal(elements.device.dataset.level,'2')
  model.port=0x98
  model.device='Stato incerto, controlla spie'
  assert.equal(elements.levels.hidden,false)
  await elements.refresh.onclick()
  assert.equal(requests.filter(([path,id])=>path==='/refresh'&&id==='1').length,1)
  assert.equal(requests.filter(([path])=>path==='/toner').length,0)
  model.toner.state='hidden'
  model.toner.raw=[4,8,3,1,36,89,89,89]
  model.toner.samsung={name:'FrontCoverOpen',label:'Sportello aperto',code:'S2-4110',level:2,verified:true,age:15}
  await poll()
  assert.equal(elements.device.textContent,'Sportello aperto · S2-4110')
  assert.equal(elements.device.dataset.level,'2')
  assert.equal(elements.verify.hidden,true)
  assert.equal(elements.portNote.hidden,true)
  assert.equal(elements.levels.hidden,true)
  assert.match(elements.tonerLevels.textContent,/non mostra/)
  assert.match(elements.samsungInfo.textContent,/CoverOpen.*15 s fa/)
  model.toner.state='ok'
  model.toner.raw=[4,3,2,2,36,89,89,89]
  model.toner.samsung={name:'FirstPaperEmpty',label:'Controlla carta e cassetto',code:'M1-5012',level:2,verified:true,age:2}
  await poll()
  assert.equal(elements.verify.hidden,true)
  assert.equal(elements.device.textContent,'Controlla carta e cassetto · M1-5012')
  model.toner.raw=[4,8,3,0,36,89,89,89]
  model.toner.samsung={name:'CoverOpen',label:'Coperchio o inceppamento',code:'S2-4611',level:2,verified:false,age:1}
  await poll()
  assert.equal(elements.verify.hidden,false)
  assert.equal(elements.device.textContent,'Coperchio o inceppamento · S2-4611')
  assert.equal(elements.levels.hidden,false)
  model.toner.state='invalid'
  model.toner.samsung={name:'Unknown',label:'Stato sconosciuto',code:'',level:1,verified:false,age:0}
  await poll()
  assert.equal(elements.device.textContent,'Stato sconosciuto')
  assert.equal(elements.device.dataset.level,'1')
  assert.equal(elements.verify.hidden,false)
  assert.equal(elements.portNote.hidden,true)
  assert.equal(elements.levels.hidden,true)
  assert.match(elements.tonerLevels.textContent,/non riuscita/)
  model.toner.samsung=null
  await poll()
  assert.match(elements.device.textContent,/0x98/)
  assert.equal(elements.device.dataset.level,'')
  assert.equal(elements.portNote.hidden,false)
  assert.equal(elements.verify.hidden,true)
  assert.equal(elements.samsungInfo.hidden,true)
  assert.equal(elements.samsungInfo.textContent,'')
  await elements.toner.onclick()
  assert.equal(requests.filter(([path,id])=>path==='/toner'&&id==='1').length,1)
  model.toner={state:'invalid'}
  await poll()
  assert.equal(elements.levels.hidden,true)
  assert.match(elements.tonerLevels.textContent,/non riuscita/)
  await elements.wake.onclick()
  assert.ok(requests.some(([path,id])=>path==='/wake'&&id==='1'))
  assert.equal(model.mode,0)
  model.waking=true
  await poll()
  assert.equal(elements.wake.disabled,true)
  model.waking=false
  await poll()
  consent=true
  elements.auto.onclick()
  await next()
  assert.equal(elements.mode.textContent,'Stampa automatica')
  model.sample_pair=true
  await poll()
  assert.match(elements.mode.textContent,/Prova automatica/)
  assert.match(elements.paper.textContent,/nero e poi colore/)
  model.sample_pair=false
  assert.equal(elements.upgrade.button.disabled,true)
  assert.equal(elements.preferences.button.disabled,true)
  assert.equal(elements.saveHint.hidden,false)
  assert.match(elements.future.textContent,/automatica/)
  assert.equal(elements.wake.hidden,true)
  assert.equal(elements.toner.hidden,true)
  await elements.pause.onclick()
  assert.equal(model.mode,0)
  elements.arm.onclick()
  await next()
  assert.equal(model.mode,1)
  Object.assign(model,{mode:0,id:8,state:5,cancelable:true,page:2,pages:3,percent:41})
  await poll()
  assert.equal(elements.arm.disabled,true)
  assert.equal(bar.value,41)
  elements.cancel.onclick()
  await next()
  assert.ok(requests.some(([path,id])=>path==='/cancel'&&id==='8'))
  Object.assign(model,{state:9,phase:'Invio USB completato',port:0x98,job:'USB #8'})
  await poll()
  assert.match(elements.warning.textContent,/riprendere da sola/)
  assert.equal(elements.portNote.hidden,false)
  assert.match(elements.portNote.textContent,/sportello aperto/)
  assert.equal(elements.engine.hidden,true)
  assert.equal(elements.phase.textContent,'Invio USB completato')
  const warning=elements.warning.textContent
  model.cancelable=false
  model.engine={job:8,id:13,code:1,phase:'Stampa in corso'}
  for(const phase of ['Preparazione Samsung','Stampa in corso','Attesa Samsung','Fine lavoro Samsung','Annullato da Samsung','Esito non confermato']){
    model.engine.phase=phase
    await poll()
    assert.equal(elements.phase.textContent,phase)
    assert.equal(elements.engine.hidden,false)
    assert.match(elements.engine.textContent,/Invio USB completato.*ID Samsung 13.*Codice 0x01/)
    assert.match(elements.warning.textContent,/non garantisce l’uscita del foglio/)
    assert.ok(elements.warning.textContent.endsWith(warning))
    assert.equal(elements.cancel.hidden,true)
    assert.equal(elements.progress.hidden,true)
    assert.equal(elements.arm.disabled,false)
  }
  model.engine={job:8,id:0,code:-1,phase:'Esito non confermato'}
  await poll()
  assert.equal(elements.engine.textContent,'Invio USB completato')
  for(const engine of [null,{job:7,id:13,code:1,phase:'Stampa in corso'},{job:8,phase:''}]){
    model.engine=engine
    await poll()
    assert.equal(elements.phase.textContent,'Invio USB completato')
    assert.equal(elements.warning.textContent,warning)
    assert.equal(elements.engine.hidden,true)
    assert.equal(elements.engine.textContent,'')
  }
  model.engine={job:8,id:13,code:1,phase:'Stampa in corso'}
  model.waking=true
  model.wake='Risveglio Samsung'
  await poll()
  assert.equal(elements.phase.textContent,model.wake)
  assert.equal(elements.engine.hidden,true)
  model.waking=false
  model.state=5
  await poll()
  assert.equal(elements.engine.hidden,true)
  assert.equal(elements.progress.hidden,false)
  model.state=9
  Object.assign(model,{phase:'Simulazione completata',simulate:true,port:0x18})
  await poll()
  assert.equal(elements.phase.textContent,'Simulazione completata')
  assert.equal(elements.engine.hidden,true)
  assert.equal(elements.portNote.hidden,true)
  assert.doesNotMatch(elements.warning.textContent,/riprendere da sola/)
  expired=true
  await poll()
  assert.equal(poll,null)
  assert.equal(elements.panel.hidden,true)
  console.log('Dashboard mock OK')
}
test().catch(error=>{console.error(error);process.exitCode=1})

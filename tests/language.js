// Exercise both startup languages, including the authenticated restart request.
const fs = require('node:fs')
const vm = require('node:vm')
const assert = require('node:assert/strict')
const html = fs.readFileSync(__dirname + '/../main/index.html', 'utf8')
const script = html.split('<script>')[1].split('</script>')[0]
assert.match(html, /<html lang="en">/)
async function check(lang, next, paused) {
  const elements = {}
  for (const [,id] of html.matchAll(/ id="([^"]+)"/g))
    elements[id] = {dataset:{}, querySelector(){return {}}}
  const login = {dataset:{it:'Accedi'},textContent:'Sign in'}
  const requests = []
  const status = {id:0, state:0, mode:0, port:24, devices:[], present:true}
  let poll
  const context = {
    document:{documentElement:{lang},getElementById:id=>elements[id],
      querySelector:()=>({}),querySelectorAll:()=>[login]},
    confirm:()=>true, setInterval:fn=>{poll=fn}, clearInterval:()=>{},
    async fetch(path, options) {
      requests.push([path,options.body,options.headers['X-TinyMFP']])
      return {ok:true,json:async()=>status,text:async()=>'OK'}
    }
  }
  vm.runInNewContext(script,context)
  assert.equal(login.textContent,lang==='it'?'Accedi':'Sign in')
  elements.pin.value='test'
  await elements.auth.onsubmit({preventDefault(){}})
  assert.equal(elements.mode.textContent,paused)
  assert.equal(elements.language.disabled,false)
  for(const mode of [1,2,3,0]){
    status.mode=mode
    await poll()
    assert.equal(elements.language.disabled,mode!==0)
  }
  status.state=5
  await poll()
  assert.equal(elements.language.disabled,true)
  status.state=0
  await poll()
  elements.language.onclick()
  assert.deepEqual(requests.at(-1),['/language',next,'test'])
}
Promise.all([check('en','it','Paused'),check('it','en','In pausa')])
  .then(()=>console.log('Language switching OK'))
  .catch(error=>{console.error(error);process.exitCode=1})

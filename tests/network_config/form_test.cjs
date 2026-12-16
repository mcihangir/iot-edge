// SPDX-License-Identifier: Apache-2.0
// Run with Node.js. Minimal DOM and a simulated HTTP endpoint.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const config = require('../../config/default_config.json');
const nodes = [], writes = [];
const document = {
    getElementById: () => ({}),
    querySelectorAll: () => [],
    addEventListener() {},
    createElement(tag) {
        const node = {tag, dataset:{}, append(){}, setAttribute(){}, addEventListener(){}};
        nodes.push(node);
        return node;
    }
};
async function fetch(url, opts) {
    const key = url.split('/').pop();
    assert.equal(url, '/api/v1/config/'+key);
    if(opts.method === 'PUT'){
        const patch = JSON.parse(opts.body);
        writes.push(patch);
        for(const [name,v] of Object.entries(patch)){
            if(key === 'network')Object.assign(config[key][name],v);
            else config[key][name] = v;
        }
        return {ok:true,status:204};
    }
    const data=structuredClone(config[key]);
    if(data.cellular?.password)data.cellular.password='********';
    return {ok:true,status:200,json:async()=>data};
}
const context = vm.createContext({document,fetch,AbortController,setTimeout,clearTimeout,TextEncoder});
const source = fs.readFileSync(__dirname+'/../../web/app.js','utf8');
vm.runInContext(source.replace(/openPage\('Dashboard'\);\s*$/, ''),context);
const input = name=>nodes.find(n=>n.name===name);
const submit = ()=>nodes.find(n=>n.tag==='form').onsubmit({preventDefault(){}});
const notice = ()=>nodes.find(n=>n.className==='form-note').textContent;
async function run(){
    await context.showSettings('Network',document.createElement('div'),0);
    assert.equal(nodes.filter(n=>n.tag==='input'&&!n.disabled).length,9);
    assert.equal(input('wifi.enabled').checked,false);
    assert.equal(input('cellular.priority').value,3);
    for(const value of [0,256,1.5,1]){
        input('cellular.priority').value=value;
        await submit();
        assert.equal(writes.length,0);
    }
    assert.match(notice(),/different priorities/);
    input('ethernet.priority').value=3;
    await submit();
    assert.deepEqual(writes,[{ethernet:{priority:3},cellular:{priority:1}}]);
    assert.match(notice(),/verified/);
    input('wifi.enabled').checked=true;
    await submit();
    assert.deepEqual(writes[1],{wifi:{enabled:true}});
    await submit();
    assert.equal(writes.length,2);
    assert.equal(input('cellular.apn').value,'internet');
    assert.equal(input('cellular.authentication').value,'none');
    for(const value of ['a..b','-bad','a-','a'.repeat(64),'a'.repeat(60)+'.'+'b'.repeat(40)]){
        input('cellular.apn').value=value;
        await submit();
        assert.equal(writes.length,2);
    }
    input('cellular.apn').value='example.test';
    input('cellular.username').value='ü'.repeat(32);
    await submit();
    assert.equal(writes.length,2);
    input('cellular.username').value='demo';
    input('cellular.authentication').value='chap';
    await submit();
    assert.deepEqual(writes[2],{cellular:{apn:'example.test',username:'demo',authentication:'chap'}});
    const password=input('cellular.password');
    assert.equal(password.type,'password');
    password.value='test-only';
    await submit();
    assert.deepEqual(writes[3],{cellular:{password:'test-only'}});
    assert.equal(password.value,'********');
    assert.match(notice(),/masks/);
    input('cellular.apn').value='internet';
    await submit();
    assert.deepEqual(writes[4],{cellular:{apn:'internet'}});
    assert.equal(config.network.cellular.password,'test-only');
    password.value='';
    await submit();
    assert.deepEqual(writes[5],{cellular:{password:''}});
    assert.equal(password.value,'');
    nodes.length=0;
    await context.showSettings('Telemetry',document.createElement('div'),0);
    input('gnss_interval_ms').value=12;
    await submit();
    assert.deepEqual(writes[6],{gnss_interval_ms:12000});
    assert.match(notice(),/verified/);
    console.log('Form tests passed');
}
run().catch(e=>{console.error(e);process.exitCode=1;});

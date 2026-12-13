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
    return {ok:true,status:200,json:async()=>structuredClone(config[key])};
}
const context = vm.createContext({document,fetch,AbortController,setTimeout,clearTimeout,TextEncoder});
const source = fs.readFileSync(__dirname+'/../../web/app.js','utf8');
vm.runInContext(source.replace(/openPage\('Dashboard'\);\s*$/, ''),context);
const input = name=>nodes.find(n=>n.name===name);
const submit = ()=>nodes.find(n=>n.tag==='form').onsubmit({preventDefault(){}});
const notice = ()=>nodes.find(n=>n.className==='form-note').textContent;
async function run(){
    await context.showSettings('Network',document.createElement('div'),0);
    assert.equal(nodes.filter(n=>n.tag==='input'&&!n.disabled).length,6);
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
    nodes.length=0;
    await context.showSettings('Telemetry',document.createElement('div'),0);
    input('gnss_interval_ms').value=12;
    await submit();
    assert.deepEqual(writes[2],{gnss_interval_ms:12000});
    assert.match(notice(),/verified/);
    console.log('Form tests passed');
}
run().catch(e=>{console.error(e);process.exitCode=1;});

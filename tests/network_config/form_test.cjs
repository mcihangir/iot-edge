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
        const node = {tag, dataset:{}, events:{}, append(...children){for(const c of children)c.parent=this;},
            setAttribute(){}, addEventListener(name,fn){this.events[name]=fn;}};
        nodes.push(node);
        return node;
    }
};
async function fetch(url, opts) {
    const key = url.split('/').pop().replaceAll('-','_');
    assert.equal(url, '/api/v1/config/'+key.replaceAll('_','-'));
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
    for(const profile of [data,data.wifi,data.cellular])if(profile?.password)profile.password='********';
    return {ok:true,status:200,json:async()=>data};
}
const context = vm.createContext({document,fetch,AbortController,setTimeout,clearTimeout,TextEncoder});
const source = fs.readFileSync(__dirname+'/../../web/app.js','utf8');
vm.runInContext(source.replace(/openPage\('Dashboard'\);\s*$/, ''),context);
const input = name=>nodes.find(n=>n.name===name);
const submit = ()=>nodes.find(n=>n.tag==='form').onsubmit({preventDefault(){}});
const notice = ()=>nodes.find(n=>n.className==='form-note').textContent;
function toggle(key,on){
    assert.equal(input(key).disabled,false);
    input(key).checked=on;
    nodes.find(n=>n.tag==='form').events.change();
}
async function run(){
    await context.showSettings('Network',document.createElement('div'),0);
    assert.equal(nodes.filter(n=>n.tag==='input'&&!n.disabled).length,8);
    for(const key of ['ethernet','wifi','cellular']){
        const card=nodes.find(n=>n.dataset.interface===key);
        assert.ok(card);
        for(const node of nodes.filter(n=>n.name?.startsWith(key+'.'))){
            assert.equal(node.parent.parent.parent,card);
            assert.equal(node.disabled,key==='wifi'&&node.name!=='wifi.enabled');
        }
    }
    toggle('wifi.enabled',true);
    assert.equal(input('wifi.ssid').disabled,false);
    input('wifi.password').value='bad';
    toggle('wifi.enabled',false);
    assert.equal(input('wifi.password').disabled,true);
    await submit();
    assert.equal(writes.length,0);
    toggle('ethernet.enabled',false);
    toggle('cellular.enabled',false);
    assert.match(notice(),/disconnect/);
    assert.equal(input('cellular.apn').disabled,true);
    assert.equal(input('ethernet.priority').disabled,true);
    toggle('ethernet.enabled',true);
    toggle('cellular.enabled',true);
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
    toggle('wifi.enabled',true);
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
    nodes.length=0;
    await context.showSettings('Network',document.createElement('div'),0);
    assert.equal(input('wifi.security').value,'wpa2_psk');
    input('wifi.ssid').value='ü'.repeat(17);
    await submit();
    assert.equal(writes.length,7);
    input('wifi.ssid').value='lab';
    input('wifi.password').value='short';
    await submit();
    assert.equal(writes.length,7);
    input('wifi.password').value='wifi-test';
    input('cellular.password').value='cell-test';
    await submit();
    assert.deepEqual(writes[7],{wifi:{ssid:'lab',password:'wifi-test'},cellular:{password:'cell-test'}});
    assert.equal(input('wifi.password').value,'********');
    input('wifi.security').value='open';
    await submit();
    assert.equal(writes.length,8);
    input('wifi.password').value='';
    await submit();
    assert.deepEqual(writes[8],{wifi:{security:'open',password:''}});
    for(const page of ['MQTT Client','FTP Client']){
        nodes.length=0;
        await context.showSettings(page,document.createElement('div'),0);
        if(page==='FTP Client'){
            assert.equal(input('password').disabled,true);
            toggle('enabled',true);
            await submit();
            assert.deepEqual(writes.at(-1),{enabled:true});
        }
        const count=writes.length;
        input('password').value='test-only';
        if(page==='MQTT Client'){
            await submit();
            assert.equal(writes.length,count);
            input('username').value='test';
        }
        await submit();
        assert.equal(input('password').value,'********');
        assert.match(notice(),/masks/);
        input('password').value='';
        await submit();
        assert.deepEqual(writes.at(-1),{password:''});
    }
    nodes.length=0;
    await context.showSettings('Network',document.createElement('div'),0);
    input('cellular.apn').value='bad..apn';
    input('cellular.password').value='discard-me';
    toggle('cellular.enabled',false);
    await submit();
    assert.deepEqual(writes.at(-1),{cellular:{enabled:false}});
    assert.equal(input('cellular.apn').value,'internet');
    assert.equal(input('cellular.password').value,'********');
    assert.equal(config.network.cellular.password,'cell-test');
    assert.equal(input('cellular.password').disabled,true);
    toggle('cellular.enabled',true);
    assert.equal(input('cellular.password').disabled,false);
    for(const page of ['TCP Client','TCP Server','UDP','HTTP Client','FTP Client','Telemetry','MQTT Client']){
        nodes.length=0;
        await context.showSettings(page,document.createElement('div'),0);
        const others=nodes.filter(n=>n.name&&n.name!=='enabled');
        assert.ok(others.length);
        for(const on of [false,true,false]){
            toggle('enabled',on);
            assert.ok(others.every(n=>n.disabled===!on));
        }
    }
    console.log('PASS grouping, disabled fields, masked credentials, priority and partial updates across eight pages');
}
run().catch(e=>{console.error(e);process.exitCode=1;});

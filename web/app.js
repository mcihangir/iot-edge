/** IoT Edge — browser UI. No framework or external JavaScript dependency. */
'use strict';
const $ = id => document.getElementById(id);
const own = (obj, key) => Object.prototype.hasOwnProperty.call(obj, key);
// Only communication services belong in Service Status. Sensor and manager
// states are not communication service states, even if MCU groups them there.
const serviceNames = [
    ['HTTP Server', ['HTTP Server','http_server']],
    ['TCP Client', ['TCP Client','tcp_client']],
    ['TCP Server', ['TCP Server','tcp_server']],
    ['UDP', ['UDP','UDP Client','udp','udp_client']],
    ['MQTT Client', ['MQTT Client','MQTT','mqtt_client','mqtt']],
    ['HTTP Client', ['HTTP Client','http_client']],
    ['FTP Client', ['FTP Client','FTP','ftp_client','ftp']]
];
function serviceState(reported, aliases) {
    for (const key of aliases) {
        if (!own(reported,key) || typeof reported[key] !== 'string') continue;
        const value = reported[key].trim();
        if (!value || /^(not implemented|not reported|not available|unavailable|unknown)$/i.test(value)) continue;
        return value;
    }
    return '—';
}
const telemetryTypes = [
    ['GNSS','gnss'], ['Sensors','sensors'], ['I/O','io'], ['System','system']
];
function record(value) {
    return value && typeof value === 'object' && !Array.isArray(value) ? value : {};
}
function validInterval(value) {
    return Number.isInteger(value) && value >= 0 && value <= 2147483647;
}
// Configuration is not proof of a running thread or a successful report.
// Future firmware may supply status.telemetry_status.<type>.{interval_ms,status}.
function telemetrySummary(key, config, reported) {
    const current = record(reported[key]);
    const raw = validInterval(current.interval_ms) ? current.interval_ms : config[key+'_interval_ms'];
    const interval = validInterval(raw) ? (raw === 0 ? '0 s' : String(raw/1000)+' s') : '—';
    let status = serviceState(current,['status']);
    if (status === '—') {
        if (raw === 0) status = 'Disabled';
        else if (config.enabled === false) status = 'Paused';
        else if (validInterval(raw) && raw > 0 && config.enabled === true) status = 'Enabled';
    }
    return {interval,status};
}
function statusClass(value) {
    const state = value.toLowerCase();
    if (['running','connected','ready','active','enabled'].includes(state)) return 'state-positive';
    if (['connecting','waiting for network','reconnecting','paused'].includes(state)) return 'state-pending';
    if (['error','failed'].includes(state)) return 'state-error';
    return 'state-neutral';
}
function stateLine(parent,label,value) {
    const row=el('div',undefined,'line');
    row.append(el('span',label),el('strong',value,statusClass(value)));
    parent.append(row);
}

/* One configuration registry; field names are the MCU JSON contract.
 * Missing or incompatible fields remain unavailable, never default to zero.
 * Eight configuration endpoints match the MCU configuration service table.
 * System and I/O remain optional until supported by firmware.
 */
const field = (key, label, type, options = {}) => ({key, label, type, ...options});
const enabledField = () => field('enabled','Enable service','checkbox');
const textField = (key,label,maxBytes) => field(key,label,'text',{maxBytes,required:true});
const numberField = (key,label,min,max,options={}) => field(key,label,'number',{min,max,...options});
const portField = label => numberField('port',label,1,65535);
const reconnectField = () => numberField('reconnect_interval_ms','Reconnect interval (ms)',100,3600000);
const intervalField = (key,label) => numberField(key,label,0,2147483.647,{scale:1000,step:0.001,hint:'0 = disabled; positive values = seconds.'});
const networkLinks = [['ethernet','Ethernet'],['wifi','Wi-Fi'],['cellular','Cellular']];
const passwordField=(key,label='Password')=>field(key,label,'password',{maxBytes:63,hint:'Replace the mask to change the password. Delete it to clear the password.'});
const networkDetails = {
    ethernet: [],
    wifi: [
        field('wifi.ssid','Network name (SSID)','text',{maxBytes:32}),
        field('wifi.security','Security','select',{choices:['open','wpa2_psk','wpa3_sae'],names:['Open','WPA2 Personal','WPA3 Personal']}),
        field('wifi.password','Password','password',{maxBytes:63})
    ],
    cellular: [
        field('cellular.apn','APN','text',{maxBytes:100,hint:'Leave blank for the operator default.'}),
        field('cellular.authentication','Authentication','select',{choices:['none','pap','chap'],names:['None','PAP','CHAP']}),
        field('cellular.username','Username','text',{maxBytes:63}),
        field('cellular.password','Password','password',{maxBytes:63})
    ]
};
const schemas = {
    'System': {paths:['system'], fields:[field('device_name','Device name','text'),field('hostname','Hostname','text'),field('log_level','Log level','select',{choices:['error','warning','info','debug']})]},
    'Network': {
        paths:['network'],
        description:'Lower numbers take priority (1–255). Give each enabled interface a different priority.',
        fields:networkLinks.flatMap(([key,label])=>[
            field(key+'.enabled','Enable '+label,'checkbox'),
            numberField(key+'.priority','Priority',1,255),
            ...networkDetails[key]
        ])
    },
    'Telemetry': {paths:['telemetry'], description:'Report intervals are independent of the transport. The master switch pauses all reports without changing their intervals.', fields:[field('enabled','Enable telemetry','checkbox'),intervalField('gnss_interval_ms','GNSS interval (s)'),intervalField('sensors_interval_ms','Sensors interval (s)'),intervalField('io_interval_ms','I/O interval (s)'),intervalField('system_interval_ms','System interval (s)')]},
    'TCP Client': {paths:['tcp-client'],fields:[enabledField(),textField('host','Server address',255),portField('Server port'),numberField('connect_timeout_ms','Connect timeout (ms)',100,60000),reconnectField()]},
    'TCP Server': {paths:['tcp-server'],fields:[enabledField(),textField('bind_address','Bind address',45),portField('Listen port'),numberField('max_clients','Maximum clients',1,10)]},
    'UDP': {paths:['udp','udp-client'],description:'Datagram service. Available settings depend on the device firmware.',fields:[enabledField(),textField('host','Destination address',255),portField('Destination port'),numberField('local_port','Local port',0,65535,{hint:'0 = automatic local port.'})]},
    'MQTT Client': {paths:['mqtt-client','mqtt'],description:'MQTT and HTTP are unencrypted. Use test credentials only on trusted networks. Clear credentials before changing brokers. Report intervals are managed on the Telemetry page.',fields:[enabledField(),textField('host','Broker address',127),portField('Broker port'),textField('client_id','Client ID',63),field('username','Username','text',{maxBytes:63}),passwordField('password'),textField('publish_topic','Publish topic',127),textField('subscribe_topic','Subscribe topic',127),numberField('keepalive_sec','Keepalive (s)',0,65535),reconnectField()]},
    'HTTP Client': {paths:['http-client'],description:'Report intervals are managed on the Telemetry page.',fields:[enabledField(),textField('url','Server URL',255),numberField('timeout_ms','Request timeout (ms)',100,60000)]},
    'FTP Client': {paths:['ftp-client','ftp'],description:'Stored settings only. HTTP is unencrypted. Use test credentials only.',fields:[enabledField(),textField('host','Server address',255),portField('Server port'),textField('username','Username',63),passwordField('password'),field('passive_mode','Passive mode','checkbox'),numberField('connect_timeout_ms','Connect timeout (ms)',100,60000)]},
    'I/O Control': {paths:['io'],fields:[field('pwm_enabled','Enable PWM','checkbox'),numberField('pwm_duty','PWM duty (%)',0,100),numberField('temperature_interval','Temperature sampling interval (s)',0,2147483647)]}
};
let generation=0, timer=null, controller=null, systemInfo=null;
function objectResponse(value) {
    if (!value || typeof value !== 'object' || Array.isArray(value)) throw Error('Invalid API response');
    return value;
}
function el(tag,text,cls) {
    const n=document.createElement(tag);
    if(text!==undefined)n.textContent=text;
    if(cls)n.className=cls;
    return n;
}
class HttpError extends Error {
    constructor(status) { super('HTTP '+status); this.status=status; }
}
async function api(path,options={}) {
    const c=new AbortController(), upstream=options.signal;
    const abort=()=>c.abort();
    if(upstream){if(upstream.aborted)c.abort();else upstream.addEventListener('abort',abort,{once:true});}
    const timeout=setTimeout(abort,5000);
    try {
        const r=await fetch('/api/v1/'+path,{cache:'no-store',...options,signal:c.signal});
        if(!r.ok)throw new HttpError(r.status);
        if(r.status===204)return null;
        if(options.method==='PUT')return null;
        return await r.json();
    } finally {clearTimeout(timeout);if(upstream)upstream.removeEventListener('abort',abort);}
}
function line(parent,label,value){const n=el('div',undefined,'line');n.append(el('span',label),el('strong',String(value??'—')));parent.append(n);}
function formatStatus(key,value){
    if(value==null||!['string','number','boolean'].includes(typeof value))return '—';
    if(key==='uptime'&&Number.isFinite(value)&&value>=0){const n=Math.floor(value);return [Math.floor(n/3600),Math.floor(n/60)%60,n%60].map(v=>String(v).padStart(2,'0')).join(':');}
    return String(value);
}
function message(t){$('message').textContent=t;}
function unsupported(error){return [404,405,501].includes(error.status);}

/* Resolve known endpoint aliases on GET only. PUT always uses the endpoint
 * that actually returned the configuration; never retry a write elsewhere. */
async function loadConfig(schema,signal){
    for(let i=0;i<schema.paths.length;i++){
        const path='config/'+schema.paths[i];
        try {return {path,data:objectResponse(await api(path,{signal}))};}
        catch(e){if(!unsupported(e)||i===schema.paths.length-1)throw e;}
    }
}
function compatible(f,value){
    if(f.type==='checkbox')return typeof value==='boolean';
    if(f.type==='number')return Number.isInteger(value)&&value>=-2147483648&&value<=2147483647;
    if(f.type==='select')return typeof value==='string'&&f.choices.includes(value);
    return typeof value==='string';
}
function valueFromInput(f,input){
    if(f.type==='checkbox')return input.checked;
    if(f.type==='number'){
        if(input.value==='')throw Error(f.label+': enter a number.');
        const value=Number(input.value), scale=f.scale||1, raw=value*scale;
        const wire=Math.round(raw);
        if(!Number.isFinite(value)||value<f.min||value>f.max||Math.abs(raw-wire)>1e-6)throw Error(f.label+': invalid value.');
        return wire;
    }
    const value=input.value;
    if(f.required&&!value.trim())throw Error(f.label+': value is required.');
    if(value.includes('\0'))throw Error(f.label+': null characters are not allowed.');
    if(f.maxBytes&&new TextEncoder().encode(value).length>f.maxBytes)throw Error(f.label+': maximum '+f.maxBytes+' UTF-8 bytes.');
    if(f.key==='cellular.apn'&&value&&value.split('.').some(label=>!/^[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?$/i.test(label)))throw Error('APN: use dot-separated letters, digits and internal hyphens.');
    if((f.key.startsWith('cellular.')||f.key==='wifi.ssid'||f.key==='username'||f.type==='password')&&/[\x00-\x1f\x7f]/.test(value))throw Error(f.label+': control characters are not allowed.');
    if(f.type==='select'&&!f.choices.includes(value))throw Error(f.label+': select a valid option.');
    if(f.key==='publish_topic'&&/[+#]/.test(value))throw Error('Publish topic cannot contain + or #.');
    // Match the MCU's basic URL validation; TLS availability is separate.
    if(f.key==='url'&&(!/^https?:\/\/[^/?#]/.test(value)||/[ \t\r\n]/.test(value)))throw Error(f.label+': enter an http:// or https:// URL with a host and no whitespace.');
    return value;
}
// Keep dotted form keys local. The API accepts nested, partial objects.
function formDataFor(page,data){
    if(page!=='Network')return data;
    const result={};
    for(const f of schemas.Network.fields){
        const [key,name]=f.key.split('.');
        if(data[key] && own(data[key],name))result[f.key]=data[key][name];
    }
    return result;
}

function networkPatch(current,patch){
    const next={...current,...patch}, used=new Set(), body={};
    const password=next['wifi.password'];
    if(next['wifi.enabled']&&password&&next['wifi.security']==='open')throw Error('Clear the Wi-Fi password for open networks.');
    if(next['wifi.enabled']&&password&&next['wifi.security']==='wpa2_psk'&&new TextEncoder().encode(password).length<8)throw Error('WPA2 requires at least 8 bytes.');
    for(const [key] of networkLinks){
        const priority=next[key+'.priority'];
        if(next[key+'.enabled'] && priority!==undefined){
            if(used.has(priority))throw Error('Enabled interfaces must have different priorities.');
            used.add(priority);
        }
    }
    for(const [path,value] of Object.entries(patch)){
        const [key,name]=path.split('.');
        if(!body[key])body[key]={};
        body[key][name]=value;
    }
    return body;
}

async function showSettings(page,root,g,signal){
    const schema=schemas[page];
    const form=el('form',undefined,'panel settings');
    const network=page==='Network';
    if(network)form.className='settings network-settings';
    form.append(el('h2',network?'Interface priority':page+' Settings'));
    if(schema.description)form.append(el('p',schema.description,'muted'));
    const note=el('p','Loading configuration…','form-note');note.setAttribute('role','status');
    if(!network)form.append(note);
    const groups=new Map();
    if(network){
        for(const [key,title] of networkLinks){
            const card=el('section',undefined,'interface-card');
            card.dataset.interface=key;
            const bar=el('div',undefined,'interface-bar');
            const heading=el('h3',title);
            heading.id='interface-'+key;
            card.setAttribute('aria-labelledby',heading.id);
            bar.append(heading);
            card.append(bar);
            const fields=el('div',undefined,'interface-fields');
            if(networkDetails[key].length)card.append(fields);
            const help=el('p',undefined,'interface-help');
            if(key!=='ethernet')card.append(help);
            form.append(card);
            groups.set(key,{card,bar,fields,help});
        }
    }
    const controls=new Map();
    for(const f of schema.fields){
        const row=el('div',undefined,'field'+(f.type==='checkbox'?' checkbox-field':''));
        const label=el('label',f.label);label.htmlFor='field-'+f.key;
        const input=el(f.type==='select'?'select':'input');input.id=label.htmlFor;input.name=f.key;
        if(f.type==='select'){
            const blank=el('option','Not available');blank.value='';input.append(blank);
            for(const [i,v] of f.choices.entries()){const opt=el('option',f.names?.[i]||v);opt.value=v;input.append(opt);}
        }else{
            input.type=f.type;
            if(f.type==='password'){
                input.autocomplete='new-password';
                input.addEventListener('focus',()=>{if(input.value==='********')input.select();});
            }
            if(f.type==='number'){input.min=f.min;input.max=f.max;input.step=f.step||1;}
            if(f.type==='checkbox')input.indeterminate=true;
            else input.placeholder=f.required?'Required':'Optional';
            if(f.required)input.required=true;
        }
        input.disabled=true;
        const hint=el('small',f.hint||'','field-note');hint.id='hint-'+f.key;input.setAttribute('aria-describedby',hint.id);
        if(f.type==='checkbox')row.append(input,label,hint);else row.append(label,input,hint);
        const [key,part]=f.key.split('.');
        const master=network?key+'.enabled':'enabled';
        if(network){
            const group=groups.get(key);
            if(part==='enabled'||part==='priority'){
                row.className+=' interface-'+part;
                input.setAttribute('aria-label',part==='enabled'?f.label:key+' priority');
                group.bar.append(row);
            }else group.fields.append(row);
        }else form.append(row);
        controls.set(f.key,{f,input,hint,label,master,supported:false});
    }
    const actions=el('div',undefined,'actions');
    const apply=el('button','Apply settings','action');apply.type='submit';apply.disabled=true;
    const reload=el('button','Reload settings','action secondary');reload.type='button';reload.disabled=true;
    actions.append(apply,reload);
    if(network){
        const footer=el('div',undefined,'network-actions');
        footer.append(note,actions);
        form.append(el('p','Changes may interrupt access. HTTP is unencrypted. Use a trusted network.','muted'),footer);
    }else form.append(actions);
    root.append(form);
    let current=null, path=null, busy=false;
    function notice(text,kind=''){note.textContent=text;note.dataset.kind=kind;}
    // The switch remains editable. Inactive drafts stay local until the next read-back.
    function editable(control){
        const owner=controls.get(control.master);
        return control.supported && (!owner || owner===control || (owner.supported && owner.input.checked));
    }
    function dirty(){
        if(!current)return false;
        for(const control of controls.values()){
            if(!editable(control))continue;
            const {f,input}=control;
            try{if(valueFromInput(f,input)!==current[f.key])return true;}catch(e){return true;}
        }
        return false;
    }
    function sync(){
        for(const control of controls.values()){
            const {f,input,hint,supported}=control;
            input.disabled=busy||!editable(control);
            if(supported&&f.scale===1000){
                const master=controls.get('enabled');
                hint.textContent=master&&master.supported&&!master.input.checked?'Paused by master switch; interval retained.':Number(input.value)===0?'Disabled (0 s).':f.hint;
            }
        }
        for(const [key,group] of groups){
            const owner=controls.get(key+'.enabled');
            const on=owner.supported&&owner.input.checked;
            group.card.dataset.enabled=String(on);
            const label=owner.supported?(on?'Enabled':'Disabled'):'Unavailable';
            owner.label.textContent=label;
            if(key==='wifi'){
                const mode=controls.get('wifi.security').input.value;
                const rule=mode==='open'?'Clear the password for an open network.':mode==='wpa2_psk'?'WPA2 passwords require at least 8 bytes.':'';
                group.help.textContent='Stored profile only. No Wi-Fi adapter on this board.'+(on&&rule?' '+rule:'');
            }
            if(key==='cellular')group.help.textContent=on?'PAP and CHAP require a username and password.':'Saved settings are retained.';
        }
        apply.disabled=busy||!dirty();reload.disabled=busy;
    }
    function clearFields(){
        for(const {f,input,hint} of controls.values()){
            controls.get(f.key).supported=false;input.disabled=true;
            if(f.type==='checkbox'){input.checked=false;input.indeterminate=true;}else input.value='';
            hint.textContent='Not reported by firmware.';
        }
    }
    function populate(data){
        clearFields();current=data;let count=0;
        for(const control of controls.values()){
            const {f,input,hint}=control;
            if(!own(data,f.key)||!compatible(f,data[f.key]))continue;
            control.supported=true;count++;
            if(f.type==='checkbox'){input.indeterminate=false;input.checked=data[f.key];}else input.value=f.type==='number'?data[f.key]/(f.scale||1):data[f.key];
            hint.textContent=f.hint||'';
        }
        return count;
    }
    async function load(){
        busy=true;current=null;path=null;clearFields();sync();notice('Loading configuration…');
        try{
            const result=await loadConfig(schema,signal);if(g!==generation)return;
            path=result.path;const count=populate(formDataFor(page,result.data));$('connection').textContent='Device API online';
            notice(count===controls.size?'Configuration loaded from device.':count?'Partial firmware support. Unreported fields are read-only.':'No compatible settings reported by firmware.',count===controls.size?'':'warning');
        }catch(e){if(g!==generation)return;notice(unsupported(e)?'Configuration API not supported by this firmware ('+e.message+'). Fields are unavailable until the MCU provides them.':'Configuration unavailable: '+e.message+'. Use Reload settings to retry.','warning');}
        finally{if(g===generation){busy=false;sync();}}
    }
    function edited(){
        sync();
        if(network&&current){
            const allOff=['ethernet','cellular'].every(key=>!controls.get(key+'.enabled').input.checked);
            if(allOff)notice('Ethernet and cellular are both disabled. Applying may disconnect this page.','warning');
            else notice(dirty()?'Unsaved changes. Disabled profiles keep their saved values.':'No pending changes.');
        }
    }
    form.addEventListener('input',edited);form.addEventListener('change',edited);
    reload.onclick=()=>{if(dirty()&&!window.confirm('Discard unapplied changes?'))return;load();};
    form.onsubmit=async e=>{
        e.preventDefault();if(busy||!current||!path)return;
        const patch={};
        try{
            for(const control of controls.values()){
                if(!editable(control))continue;
                const {f,input}=control;
                const value=valueFromInput(f,input);
                if(value!==current[f.key])patch[f.key]=value;
            }
        }
        catch(error){notice(error.message,'error');return;}
        const isSecret=key=>controls.get(key).f.type==='password';
        const secrets=Object.keys(patch).filter(isSecret);
        if(page==='MQTT Client'&&editable(controls.get('password'))&&(patch.password??current.password)&&!(patch.username??current.username)){notice('A password requires an MQTT username.','error');return;}
        if(secrets.some(key=>patch[key]==='********')){notice('Eight asterisks are reserved for masking.','error');return;}
        if(!Object.keys(patch).length)return;
        let body;
        try{body=page==='Network'?networkPatch(current,patch):patch;}
        catch(error){notice(error.message,'error');return;}
        busy=true;sync();notice('Applying settings…');
        try{
            await api(path,{method:'PUT',headers:{'Content-Type':'application/json'},body:JSON.stringify(body),signal});if(g!==generation)return;
            // Read back the device state rather than claiming local values are saved.
            try{
                const data=formDataFor(page,objectResponse(await api(path,{signal})));if(g!==generation)return;
                populate(data);
                const match=Object.entries(patch).every(([key,value])=>own(data,key)&&data[key]===(isSecret(key)&&value?'********':value));
                const success=secrets.some(key=>patch[key])?'Password update accepted. The device masks the saved value.':'Configuration accepted and verified by device.';
                notice(match?success:'Device accepted update; read-back differs from requested values.',match?'success':'warning');
            }catch(error){if(g!==generation)return;current=null;path=null;clearFields();notice('Device accepted update, but read-back failed. Reload settings to verify.','warning');}
        }catch(error){if(g!==generation)return;notice('Update not confirmed: '+error.message+'. Reload settings before retrying if the connection was lost.','error');}
        finally{if(g===generation){busy=false;sync();}}
    };
    await load();
}
async function show(page){
    const g=++generation;clearTimeout(timer);if(controller)controller.abort();controller=new AbortController();const signal=controller.signal;
    const root=$('content');root.replaceChildren();message('');$('heading').textContent=page;$('breadcrumb').textContent='IoT Edge / '+page;
    document.querySelectorAll('nav button').forEach(b=>{const active=b.dataset.page===page;b.classList.toggle('active',active);if(active)b.setAttribute('aria-current','page');else b.removeAttribute('aria-current');});
if(page==='Dashboard'){
    const cards=el('div',undefined,'cards');
    const fields=[['network','Network status'],['uptime','Uptime'],['temperature_mc','MCU temperature'],['ip_address','IP address']];
    const values={};
    for(const [key,label] of fields){const tile=el('div',undefined,'tile');values[key]=el('strong','—');tile.append(el('span',label),values[key]);cards.append(tile);}
    const info=el('section',undefined,'panel system-info');
    const services=el('section',undefined,'panel services');
    const telemetry=el('section',undefined,'panel telemetry-status');
    const gnss=el('section',undefined,'panel gnss');
    const infoFields=[['device_name','Device name'],['board','Board'],['mcu','MCU'],['architecture','Architecture'],['os','Operating system'],['os_version','OS version'],['app_version','Application version'],['flash_kb','Flash'],['ram_kb','RAM']];
    const infoNote=el('p','Loading system information…','muted');
    info.append(el('h2','System Information'),infoNote);
    const infoGrid=el('div',undefined,'info-grid');info.append(infoGrid);
    for(const [,label] of infoFields)line(infoGrid,label,'—');
    const retry=el('button','Retry system information','action');retry.hidden=true;info.append(retry);
    async function loadInfo(){
        retry.hidden=true;infoNote.textContent='Loading system information…';
        try{if(!systemInfo)systemInfo=objectResponse(await api('system/info',{signal}));if(g!==generation)return;
            infoGrid.replaceChildren();for(const [key,label] of infoFields)line(infoGrid,label,(['flash_kb','ram_kb'].includes(key)&&Number.isFinite(systemInfo[key]))?(systemInfo[key]>=1024&&systemInfo[key]%1024===0?systemInfo[key]/1024+' MB':systemInfo[key]+' KB'):systemInfo[key]);infoNote.textContent='Read-only firmware information';
        }catch(e){if(g!==generation)return;infoNote.textContent='System information unavailable: '+e.message;retry.hidden=false;}
    }
    retry.onclick=loadInfo;
    const gnssNote=el('p','Waiting for GNSS data…','muted');
    const map=el('iframe');map.title='GNSS location on OpenStreetMap';map.loading='lazy';map.referrerPolicy='no-referrer';map.hidden=true;
    const mapNote=el('p','Map requires browser internet access. Coordinates remain available offline.','muted');
    const mapLink=el('a','Open in OpenStreetMap');mapLink.target='_blank';mapLink.rel='noopener noreferrer';mapLink.hidden=true;
    const gnssValues=el('div',undefined,'info-grid');
    gnss.append(el('h2','GNSS Location'),gnssNote,map,gnssValues,mapNote,mapLink);
    function clearGnssValues(){gnssValues.replaceChildren();for(const label of ['Latitude','Longitude','Altitude (m)','Speed (km/h)','Satellites'])line(gnssValues,label,'—');}
    clearGnssValues();
    function renderServices(reported={}){
        services.replaceChildren(el('h2','Service Status'));
        const serviceGrid=el('div',undefined,'service-grid');
        for(const [label,aliases] of serviceNames)stateLine(serviceGrid,label,serviceState(reported,aliases));
        services.append(serviceGrid);
    }
    let telemetryConfig={}, telemetryReported={}, nextConfigRead=0;
    function renderTelemetry(){
        telemetry.replaceChildren(el('h2','Telemetry Status'));
        const grid=el('div',undefined,'telemetry-grid');
        for(const [label,key] of telemetryTypes){
            const item=el('div',undefined,'telemetry-item');
            const summary=telemetrySummary(key,telemetryConfig,telemetryReported);
            item.append(el('h3',label));
            line(item,'Interval',summary.interval);
            stateLine(item,'Status',summary.status);
            grid.append(item);
        }
        telemetry.append(grid,el('p','Enabled and paused reflect configuration; live status is shown when reported by the device.','muted'));
    }
    renderServices();renderTelemetry();
    const overview=el('div',undefined,'overview-grid');overview.append(info,gnss);
    root.append(cards,overview,services,telemetry);loadInfo();
    let lastLocation='';
    async function refreshStatus(){
        try{const s=objectResponse(await api('status',{signal}));if(g!==generation)return;
            $('connection').textContent='Device API online';
            for(const [k] of fields)values[k].textContent=k==='temperature_mc'?(s.temperature_valid===true&&Number.isFinite(s.temperature_mc)?(s.temperature_mc/1000).toFixed(1)+' °C':'—'):formatStatus(k,s[k]);
            renderServices(record(s.services));
            telemetryReported=record(s.telemetry_status);
            renderTelemetry();message('');
        }catch(e){if(g!==generation)return;$('connection').textContent='Status API unavailable';for(const [k] of fields)values[k].textContent='—';renderServices();telemetryReported={};telemetryConfig={};nextConfigRead=0;renderTelemetry();message('Status API unavailable: '+e.message);}
    }
    async function refreshTelemetry(){
        if(Date.now()<nextConfigRead)return;
        try{
            const result=await loadConfig(schemas.Telemetry,signal);if(g!==generation)return;
            telemetryConfig=result.data;nextConfigRead=Date.now()+10000;
        }catch(e){if(g!==generation)return;telemetryConfig={};nextConfigRead=Date.now()+(unsupported(e)?30000:10000);}
        renderTelemetry();
    }
    async function refreshGnss(){
        try{const s=objectResponse(await api('gnss',{signal}));if(g!==generation)return;
            const lat = Number.isFinite(s.latitude_e6) ? s.latitude_e6 / 1000000 : NaN;
            const lon = Number.isFinite(s.longitude_e6) ? s.longitude_e6 / 1000000 : NaN;
            const altitude = Number.isFinite(s.altitude_mm) ? s.altitude_mm / 1000 : NaN;
            const speed = Number.isFinite(s.speed_mm_s) ? s.speed_mm_s * 0.0036 : NaN;
            const valid=Number.isFinite(lat)&&Number.isFinite(lon)&&Math.abs(lat)<=90&&Math.abs(lon)<=180;
            gnssValues.replaceChildren();
            line(gnssValues, 'Latitude', Number.isFinite(lat) ? lat.toFixed(6) : '—');
            line(gnssValues, 'Longitude', Number.isFinite(lon) ? lon.toFixed(6) : '—');
            line(gnssValues, 'Altitude (m)', Number.isFinite(altitude) ? altitude.toFixed(3) : '—');
            line(gnssValues, 'Speed (km/h)', Number.isFinite(speed) ? speed.toFixed(2) : '—');
            line(gnssValues, 'Satellites', s.satellites);
            gnssNote.textContent=s.simulated===true?'Simulation mode — not a measured position':s.fix===true?'GNSS fix available':s.fix===false?'No GNSS fix':'GNSS fix status not reported';
            if(!valid||!(s.simulated===true||s.fix===true)){map.hidden=true;mapLink.hidden=true;lastLocation='';return;}
            const key=lat+','+lon;
            if(key!==lastLocation){const d=.008;const bbox=[Math.max(-180,lon-d),Math.max(-85,lat-d),Math.min(180,lon+d),Math.min(85,lat+d)];
                if(Math.abs(lat)<85){map.src='https://www.openstreetmap.org/export/embed.html?bbox='+encodeURIComponent(bbox.join(','))+'&layer=mapnik&marker='+encodeURIComponent(key);map.hidden=false;}else map.hidden=true;
                mapLink.href='https://www.openstreetmap.org/?mlat='+lat+'&mlon='+lon+'#map=16/'+lat+'/'+lon;mapLink.hidden=false;lastLocation=key;
            }
        }catch(e){if(g!==generation)return;gnssNote.textContent='GNSS API unavailable: '+e.message;clearGnssValues();map.hidden=true;mapLink.hidden=true;lastLocation='';}
    }
    async function refresh(){if(g!==generation||document.hidden)return;await refreshStatus();if(g!==generation||document.hidden)return;await refreshGnss();if(g!==generation||document.hidden)return;await refreshTelemetry();if(g===generation&&!document.hidden)timer=setTimeout(refresh,5000);}
    refresh();return;
}
    if(schemas[page]){await showSettings(page,root,g,signal);return;}
    root.append(el('section',page+' is planned for a future firmware stage.','panel'));
}
function openPage(page){show(page).catch(e=>{ $('connection').textContent='UI error';message(e.message); });}
document.querySelectorAll('nav button').forEach(b=>{b.onclick=()=>openPage(b.dataset.page);});
document.addEventListener('visibilitychange',()=>{if(document.hidden)clearTimeout(timer);else if($('heading').textContent==='Dashboard')openPage('Dashboard');});
openPage('Dashboard');

'use strict';
const $=id=>document.getElementById(id);
const groups={'Overview':['Dashboard'],'Configuration':['System','Network','TCP Client','TCP Server','MQTT','HTTP Client','FTP'],'Hardware':['I/O Control'],'Maintenance':['Diagnostics','Maintenance']};
const schemas={
'System':['system',[['device_name','Device name','text'],['hostname','Hostname','text'],['log_level','Log level',['error','warning','info','debug']]]],
'Network':['network',[['interface','Interface',['eth0','wlan0','ppp0']],['dhcp','Enable DHCP','checkbox'],['ip_address','IP address','text'],['netmask','Subnet mask','text'],['gateway','Gateway','text']]],
'TCP Client':['tcp-client',[['enabled','Enable service','checkbox'],['host','Server address','text'],['port','Server port','number'],['connect_timeout_ms','Connect timeout (ms)','number'],['reconnect_interval_ms','Reconnect interval (ms)','number']]],
'TCP Server':['tcp-server',[['enabled','Enable service','checkbox'],['bind_address','Bind address','text'],['port','Listen port','number'],['max_clients','Maximum clients','number']]],
'MQTT':['mqtt',[['enabled','Enable service','checkbox'],['broker','Broker address','text'],['port','Broker port','number'],['client_id','Client ID','text'],['publish_topic','Publish topic','text'],['subscribe_topic','Subscribe topic','text'],['publish_interval','Publish interval (s)','number'],['tls','Enable TLS','checkbox']]],
'HTTP Client':['http-client',[['enabled','Enable service','checkbox'],['url','Server URL','text'],['interval','Interval (s)','number']]],
'FTP':['ftp',[['enabled','Enable service','checkbox'],['server','Server address','text'],['port','Port','number'],['username','Username','text']]],
'I/O Control':['io',[['pwm_enabled','Enable PWM','checkbox'],['pwm_duty','PWM duty (%)','number'],['temperature_interval','Temperature interval (s)','number']]]};
let generation=0,timer=null,controller=null,systemInfo=null;
function objectResponse(value){if(!value||typeof value!=='object'||Array.isArray(value))throw Error('Invalid API response');return value;}
function el(tag,text,cls){const n=document.createElement(tag);if(text!==undefined)n.textContent=text;if(cls)n.className=cls;return n;}
async function api(path,options={}){const c=new AbortController();const upstream=options.signal;const abort=()=>c.abort();if(upstream){if(upstream.aborted)c.abort();else upstream.addEventListener('abort',abort,{once:true});}const timeout=setTimeout(abort,5000);try{const r=await fetch('/api/v1/'+path,{cache:'no-store',...options,signal:c.signal});if(!r.ok)throw Error('HTTP '+r.status);return r.status===204?null:await r.json();}finally{clearTimeout(timeout);if(upstream)upstream.removeEventListener('abort',abort);}}
function line(parent,label,value){const n=el('div',undefined,'line');n.append(el('span',label),el('strong',String(value??'—')));parent.append(n);}
function formatStatus(key,value){
    if(value==null)return '—';
    if(key==='uptime'&&Number.isFinite(value)&&value>=0){const n=Math.floor(value);return [Math.floor(n/3600),Math.floor(n/60)%60,n%60].map(v=>String(v).padStart(2,'0')).join(':');}
    if(key==='temperature'&&Number.isFinite(value))return value.toFixed(1)+' °C';
    return String(value);
}
function message(t){$('message').textContent=t;}
async function show(page){const g=++generation;clearTimeout(timer);if(controller)controller.abort();controller=new AbortController();const signal=controller.signal;const root=$('content');root.replaceChildren();message('');$('heading').textContent=page;$('breadcrumb').textContent='IoT Edge / '+page;document.querySelectorAll('nav button').forEach(b=>b.classList.toggle('active',b.textContent===page));
if(page==='Dashboard'){
    const cards=el('div',undefined,'cards');
    const fields=[['network','Network status'],['uptime','Uptime'],['temperature','MCU temperature'],['ip_address','IP address']];
    const values={};
    for(const [key,label] of fields){const tile=el('div',undefined,'tile');values[key]=el('strong','—');tile.append(el('span',label),values[key]);cards.append(tile);}
    const info=el('section',undefined,'panel system-info');
    const services=el('section',undefined,'panel services');
    const gnss=el('section',undefined,'panel gnss');
    const infoFields=[['device_name','Device name'],['board','Board'],['mcu','MCU'],['architecture','Architecture'],['os','Operating system'],['os_version','OS version'],['app_version','Application version'],['flash_kb','Flash'],['ram_kb','RAM']];
    const infoNote=el('p','Loading system information…','muted');
    info.append(el('h2','System Information'),infoNote);
    const infoGrid=el('div',undefined,'info-grid');info.append(infoGrid);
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
    const overview=el('div',undefined,'overview-grid');overview.append(info,gnss);root.append(cards,overview,services);loadInfo();
    let lastLocation='';
    async function refreshStatus(){
        try{const s=objectResponse(await api('status',{signal}));if(g!==generation)return;
            $('connection').textContent='Device API online';for(const [k] of fields)values[k].textContent=formatStatus(k,s[k]);
            services.replaceChildren(el('h2','Service Status'));const serviceGrid=el('div',undefined,'service-grid');for(const [k,v] of Object.entries(s.services??{}))line(serviceGrid,k,v);if(!serviceGrid.children.length)serviceGrid.append(el('p','No service data','muted'));services.append(serviceGrid);message('');
        }catch(e){if(g!==generation)return;$('connection').textContent='Status API unavailable';for(const [k] of fields)values[k].textContent='—';services.replaceChildren(el('h2','Service Status'),el('p','No live data'));message('Status API unavailable: '+e.message);}
    }
    async function refreshGnss(){
        try{const s=objectResponse(await api('gnss',{signal}));if(g!==generation)return;
            const lat=s.latitude,lon=s.longitude;
            const valid=typeof lat==='number'&&typeof lon==='number'&&Number.isFinite(lat)&&Number.isFinite(lon)&&Math.abs(lat)<=90&&Math.abs(lon)<=180;
            gnssValues.replaceChildren();for(const [k,label] of [['latitude','Latitude'],['longitude','Longitude'],['altitude','Altitude (m)'],['speed','Speed (km/h)'],['satellites','Satellites']])line(gnssValues,label,s[k]);
            gnssNote.textContent=s.simulated===true?'Simulation mode — not a measured position':s.fix===true?'GNSS fix available':'No GNSS fix';
            if(!valid||!(s.simulated===true||s.fix===true)){map.hidden=true;mapLink.hidden=true;lastLocation='';return;}
            const key=lat+','+lon;
            if(key!==lastLocation){const d=.008;const bbox=[Math.max(-180,lon-d),Math.max(-85,lat-d),Math.min(180,lon+d),Math.min(85,lat+d)];
                if(Math.abs(lat)<85){map.src='https://www.openstreetmap.org/export/embed.html?bbox='+encodeURIComponent(bbox.join(','))+'&layer=mapnik&marker='+encodeURIComponent(key);map.hidden=false;}else map.hidden=true;
                mapLink.href='https://www.openstreetmap.org/?mlat='+lat+'&mlon='+lon+'#map=16/'+lat+'/'+lon;mapLink.hidden=false;lastLocation=key;
            }
        }catch(e){if(g!==generation)return;gnssNote.textContent='GNSS API unavailable: '+e.message;gnssValues.replaceChildren();map.hidden=true;mapLink.hidden=true;lastLocation='';}
    }
    async function refresh(){if(g!==generation||document.hidden)return;await refreshStatus();if(g!==generation||document.hidden)return;await refreshGnss();if(g===generation&&!document.hidden)timer=setTimeout(refresh,5000);}
    refresh();return;
}
if(!schemas[page]){root.append(el('div',page+' is planned for a future firmware stage.','panel'));return;}
const [resource,fields]=schemas[page];const path='config/'+resource;const form=el('form',undefined,'panel');form.append(el('h2',page+' Settings'));const inputs={};for(const [key,label,type] of fields){const row=el('div',undefined,'field');const l=el('label',label);l.htmlFor='field-'+key;const input=el(Array.isArray(type)?'select':'input');input.id=l.htmlFor;if(Array.isArray(type)){for(const v of type){const o=el('option',v);o.value=v;input.append(o);}}else{input.type=type;if(type==='number'){input.min=key==='port'?1:0;input.step=1;if(key==='port')input.max=65535;if(key==='pwm_duty')input.max=100;}}input.disabled=true;inputs[key]=input;row.append(l,input);form.append(row);}const apply=el('button','Apply settings','action');apply.disabled=true;apply.type='submit';form.append(apply);root.append(form);let current;try{current=await api(path,{signal});if(g!==generation)return;if(!current||typeof current!=='object'||Array.isArray(current))throw Error('Invalid configuration response');for(const [key,,type] of fields){const i=inputs[key];if(!Object.prototype.hasOwnProperty.call(current,key))continue;i.disabled=false;if(type==='checkbox')i.checked=current[key]===true;else i.value=current[key];}apply.disabled=!Object.values(inputs).some(i=>!i.disabled);}catch(e){if(g===generation)message('Configuration API unavailable. '+e.message);return;}
form.onsubmit=async e=>{e.preventDefault();const data={...current};for(const [key,,type] of fields){const i=inputs[key];if(i.disabled)continue;if(type==='number'&&i.value===''){message('Enter a numeric value.');return;}data[key]=type==='checkbox'?i.checked:type==='number'?Number(i.value):i.value;}apply.disabled=true;try{await api(path,{method:'PUT',headers:{'Content-Type':'application/json'},body:JSON.stringify(data),signal});if(g===generation){current=data;message('Configuration accepted by device.');}}catch(e){if(g===generation)message('Update failed: '+e.message);}finally{if(g===generation)apply.disabled=false;}};}
$('connection').textContent='JavaScript loaded';
window.addEventListener('error',e=>{ $('connection').textContent='UI error'; message(e.message); });
window.addEventListener('unhandledrejection',e=>{ $('connection').textContent='UI error'; message(String(e.reason)); });
function openPage(page){show(page).catch(e=>{ $('connection').textContent='UI error'; message(e.message); });}
document.querySelectorAll('nav button').forEach(b=>{b.onclick=()=>openPage(b.textContent);});
document.addEventListener('visibilitychange',()=>{if(document.hidden)clearTimeout(timer);else if($('heading').textContent==='Dashboard')openPage('Dashboard');});openPage('Dashboard');

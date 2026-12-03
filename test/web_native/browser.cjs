const fs=require('fs'),path=require('path'),assert=require('assert');
const {chromium}=require('playwright');
(async()=>{
 const html=fs.readFileSync(path.join(__dirname,'../../lib/mylib/src/web_page.h'),'utf8').split('R"PAGE(')[1].split(')PAGE";')[0];
 const browser=await chromium.launch({channel:'msedge',headless:true});
 try {
 const page=await browser.newPage({viewport:{width:390,height:844},isMobile:true,hasTouch:true});
 let configured=true,offline=false,delayMove=false;const posts=[],errors=[];
 page.on('pageerror',e=>errors.push(e.message));page.on('dialog',d=>d.accept());
 const fixture=()=>({phone_rssi_dbm:-55,tx_power_dbm:19.5,tx_power_set:true,configured,control_ready:configured,restart_pending:false,storage_ready:true,active_id:configured?7:0,saved_id:configured?7:0,mac:'AA:BB:CC:11:22:33',ap_ssid:'Climber-7-112233',ap_ip:'192.168.4.1',uptime_ms:123000,wifi_connected:true,wifi_ip:'192.168.2.30',wifi_tcp:true,ethernet_link:true,ethernet_tcp:true,management_tcp:false,saved_climber_stop_seconds:5,saved_ip:'192.168.1.107',saved_server_ip:'192.168.1.121',saved_wifi_ssid:'SiteNet',saved_wifi_server_ip:'192.168.2.48',climber:{connected:true,speed:0,power:0,direction:'stop',pwm:0,pwm_max:1000,voltage:24.3,current:0.1,actual_power:2.43,fault:'none'},pulse_count:10,pulse_speed:0,actuators:[{connected:true,distance:12,error:0},{connected:false,distance:null,error:null}]});
 await page.route('http://192.168.4.1/**',async route=>{
  const r=route.request(),url=new URL(r.url());if(offline){await route.abort();return;}
  if(url.pathname==='/'){await route.fulfill({contentType:'text/html',body:html});return;}
  if(r.method()==='POST') {const data=JSON.parse(r.postData());posts.push({path:url.pathname,data,token:r.headers()['x-session-token']});if(delayMove&&data.action==='speed')await new Promise(r=>setTimeout(r,350));await route.fulfill({contentType:'application/json',body:JSON.stringify({status:'ok',reason:'accepted'})});return;}
  await route.fulfill({contentType:'application/json',body:JSON.stringify(url.pathname==='/api/session'?{token:'test-session'}:fixture())});
 });
 await page.goto('http://192.168.4.1/');await page.waitForFunction(()=>!document.getElementById('controls').disabled);
 assert.equal(await page.locator('[name=wifi_password]').inputValue(),'');
 assert((await page.locator('#identity').textContent()).includes('-55 dBm'));
 assert((await page.locator('#identity').textContent()).includes('19.5 dBm'));
 assert((await page.locator('#linkStats').textContent()).startsWith('0.0%'));
 assert((await page.locator('#g2').textContent()).includes('\u672a\u77e5'));
 assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
 await page.screenshot({path:path.join(process.env.TEMP,'s3-web-mobile.png'),fullPage:true});
 await page.locator('#level').fill('35');delayMove=true;
 await page.locator('#run').dispatchEvent('keydown',{code:'Space'});
 await page.waitForTimeout(600);await page.locator('#run').dispatchEvent('keyup',{code:'Space'});await page.waitForTimeout(900);delayMove=false;
 const motions=posts.filter(p=>p.path==='/api/command');assert(motions.some(p=>p.data.action==='speed'&&p.data.value===35));assert.equal(motions.at(-1).data.action,'stop');
 assert(posts.every(p=>p.token==='test-session'));
 await page.locator('#distance1').fill('23');await page.locator('[data-index="1"][data-action="move"]').click();await page.waitForTimeout(100);
 assert(posts.some(p=>p.data.target==='ganzi1'&&p.data.value===23));
 await page.locator('#stopAll').click();await page.waitForTimeout(100);assert(posts.some(p=>p.path==='/api/stop'));
 configured=false;await page.waitForFunction(()=>document.getElementById('controls').disabled);assert(!(await page.locator('[name=id]').isDisabled()));
 offline=true;await page.waitForTimeout(2200);assert(await page.locator('#run').isDisabled());
 assert(await page.locator('#otaUpload').isDisabled());
 const [picker]=await Promise.all([page.waitForEvent('filechooser'),page.locator('#firmware').click()]);
 await picker.setFiles({name:'firmware.bin',mimeType:'application/octet-stream',buffer:Buffer.alloc(24)});
 assert.equal(await page.locator('#firmware').evaluate(el=>el.files[0].name),'firmware.bin');
 assert(!((await page.locator('#linkStats').textContent()).startsWith('0.0%')));offline=false;configured=true;await page.waitForFunction(()=>!document.getElementById('controls').disabled);assert((await page.locator('#notice').textContent()).includes('\u6062\u590d'));await page.reload();await page.waitForFunction(()=>!document.getElementById('controls').disabled);
 const firmware=Buffer.alloc(1500);firmware[0]=0xe9;firmware[12]=9;
 await page.locator('#firmware').setInputFiles({name:'firmware.bin',mimeType:'application/octet-stream',buffer:firmware});await page.locator('#ota button').click();
 await page.waitForFunction(()=>document.getElementById('otaStatus').textContent.includes('校验通过'));
 const chunks=posts.filter(p=>p.path==='/api/ota'&&p.data.action==='write');assert.deepEqual(chunks.map(p=>p.data.offset),[0,672,1344]);assert(Buffer.concat(chunks.map(p=>Buffer.from(p.data.data,'base64'))).equals(firmware));
 await page.reload();await page.waitForFunction(()=>!document.getElementById('controls').disabled);
 assert.equal(await page.locator('[name=climber_stop_seconds]').inputValue(),'5');await page.locator('[name=climber_stop_seconds]').fill('12');
 await page.locator('[name=id]').fill('9');await page.locator('#config button[type=submit]').click();await page.waitForTimeout(150);
 const save=posts.find(p=>p.path==='/api/config');assert.equal(save.data.id,9);assert.equal(save.data.climber_stop_seconds,12);assert.equal(save.data.wifi_password,'');assert(await page.locator('#run').isDisabled());
 assert.deepEqual(errors,[]);console.log('PASS: mobile layout, state rendering, press/release ordering, token, actuator, stop, commissioning, offline, save/restart UI');
 } finally {await browser.close();}
})().catch(e=>{console.error(e);process.exit(1)});

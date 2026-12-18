// Playwright runs against intercepted local fixtures only.
const assert = require('node:assert/strict');
const path = require('node:path');
const {chromium} = require('playwright');
const root = 'http://127.0.0.1:8787';
const now = 1800000000;
const state = {
  sensors:{'car.chargePct':{at:now, value:36, unit:'%'},'car.caseOpen':{at:now, value:0, unit:''}},
  catalog:{'car.ambientC':'°C','car.chargePct':'%','car.caseOpen':''},
  actions:['log','notify','on:lamp','off:lamp','start:car','stop:car'], services:{ntp:true},
  rules:[], events:[], gps:{car:{count:2,recording:true}}, tiles:false,
  meters:{water:{source:'car.rtuValue',unit:'m³', rows:[{at:now, value:25.2, delta:0.5, reset:0}]}}
};
async function run() {
  const browser = await chromium.launch({executablePath:process.env.CHROMIUM_PATH});
  try {
    const page = await browser.newPage({viewport:{width:350,height:760}});
    const errors = [], posts = [];
    page.on('pageerror', e => errors.push(e));
    page.setDefaultTimeout(5000);
    await page.route('**/*',route => {
      const req = route.request();
      const url = new URL(req.url());
      assert.equal(url.origin,root);
      if (['/iot.html','/iot.css','/iot.js','/panel.css'].includes(url.pathname)) {
        return route.fulfill({path:path.join(__dirname,url.pathname.slice(1)),
          headers:{'Content-Security-Policy':"default-src 'self'; base-uri 'none'; frame-ancestors 'none'; form-action 'none'"}});
      }
      if (req.headers().authorization !== 'Bearer '+'x'.repeat(40)) return route.fulfill({status:401,json:{}});
      if (req.method()==='POST') {
        const data = req.postDataJSON();
        posts.push([url.pathname,data]);
        if (url.pathname==='/iot/rules' && data.op==='add') state.rules.push({...data,threshold:data.limit,enabled:1,id:1});
        return route.fulfill({json:{ok:true}});
      }
      if (url.pathname==='/iot/state') return route.fulfill({json:state});
      if (url.pathname==='/iot/track/car') return route.fulfill({json:{points:[[now-600,50,150],[now-60,50,179.99],[now,50.01,-179.98]],breaks:[1]}});
      if (url.pathname==='/iot/meter/water') return route.fulfill({body:'unix,value', contentType:'text/csv'});
      return route.abort();
    });
    const fits = async () => assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
    await page.goto(root+'/iot.html');
    await page.fill('#key','x'.repeat(40));
    await page.click('#login button');
    await page.getByText('36 %',{exact:true}).click();
    await fits();
    assert.equal(await page.inputValue('#sensor'),'car.chargePct');
    assert.equal(await page.inputValue('#key'),'');
    await page.selectOption('#comparison','<');
    await page.fill('#limit','10');
    await page.selectOption('#action','notify');
    await page.fill('#cooldown','60');
    page.once('dialog', dialog=>dialog.dismiss());
    await page.click('#editor button');
    assert.equal(posts.length,0);
    page.once('dialog', dialog=>dialog.accept());
    await page.click('#editor button');
    await page.waitForSelector('#rulesList button');
    assert.deepEqual(posts,[['/iot/rules',{op:'add',key:'car.chargePct',cmp:'<',limit:10,action:'notify',cooldown:60,confirmed:true}]]);
    await page.click('#lang');
    await page.getByRole('button',{name:'Route',exact:true}).click();
    await page.getByText(/50.01000/).waitFor();
    const distance = await page.textContent('#distance');
    assert.match(distance,/2\.4\d km/);
    await fits();
    const [file] = await Promise.all([page.waitForEvent('download'),(async()=>{
      page.once('dialog', dialog=>dialog.accept());
      await page.click('#gpx');
    })()]);
    assert.equal(file.suggestedFilename(),'car.gpx');
    await page.getByRole('button',{name:'Meters',exact:true}).click();
    await page.getByText(/25.2 m³/).first().waitFor();
    await fits();
    const [csv] = await Promise.all([page.waitForEvent('download'),page.getByText('CSV',{exact:true}).click()]);
    assert.equal(csv.suggestedFilename(),'water.csv');
    await page.setViewportSize({width:1280,height:780});
    await page.click('#lock');
    assert.equal(await page.locator('#sensors button').count(),0);
    assert.equal(await page.textContent('#distance'),'');
    assert.equal(await page.evaluate(()=>localStorage.length+sessionStorage.length),0);
    assert.deepEqual(errors,[]);
    console.log('IoT browser tests passed');
  } finally {
    await browser.close();
  }
}
run().catch(error=>{console.error(error);process.exitCode=1;});

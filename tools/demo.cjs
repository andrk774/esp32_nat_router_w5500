// Generate the public simulator without modifying the firmware's dashboard.
'use strict';
const fs = require('node:fs');
const path = require('node:path');
const crypto = require('node:crypto');
const root = path.join(__dirname, '..');
const ui = path.join(root, 'components/http_server');
const assets = path.join(ui, 'pwa');
const read = file => fs.readFileSync(file, 'utf8');
const version = read(path.join(root,'CMakeLists.txt')).match(/set\(PROJECT_VER "([\d.rc-]+)"\)/)[1];
if (!process.argv[2]) throw Error('Usage: node tools/demo.cjs OUTPUT_DIRECTORY');
const target = path.resolve(process.argv[2]);
fs.mkdirSync(target, {recursive:true});
const write = (file, data) => fs.writeFileSync(path.join(target,file), data);
const js = read(path.join(root,'web/demo.js')).replace('__VERSION__', version);
const source = read(path.join(ui,'pages/router.html'));
if (!source.includes('<script>') || !source.includes('window.ROUTERBOX_DEMO')) throw Error('Missing demo support');
const modules = ['system','modem','network','routes','telegram','hardware','update','access','rules','maintenance','health','radio','family','sensors','quality32','radio32']
  .map(name=>read(path.join(root,'web/features',name+'.js'))+'\n').join('');
if (/<\/script/i.test(modules)) throw Error('Unsafe inline feature script');
const page = source.replace('<script>', () => '<script>\n' + js + '\n</script>\n<script>')
    .replace("let lang = 'ru';",m=>modules+'\n'+m);
write('index.html',page);
const manifest = JSON.parse(read(path.join(assets,'router.webmanifest')));
Object.assign(manifest,{id:'./', start_url:'./', name:'RouterBox S3 Demo', short_name:'RouterBox Demo'});
write('router.webmanifest', JSON.stringify(manifest,null,2));
const digest = crypto.createHash('sha256').update(page).digest('hex').slice(0,12);
const sw = read(path.join(assets,'router-sw.js')).replace('const DEMO = false;', 'const DEMO = true;')
    .replace(/const cacheName = prefix \+ '[^']+';/, "const cacheName = prefix + 'demo-"+digest+"';");
if (!sw.includes('const DEMO = true;')) throw Error('Demo must cache only its own sample data');
write('router-sw.js',sw);
for (const icon of manifest.icons) write(icon.src, fs.readFileSync(path.join(assets,icon.src)));
console.log('RouterBox S3 '+version+' simulator generated in '+target);

// Each route must have a real workflow or calculation test as well as a render check.
// Short names point to *.test.js under ShowPlannerTests.
'use strict';
const assert = require('node:assert/strict');
const fs = require('node:fs'), path = require('node:path');
const root = path.join(__dirname,'../ShowPlannerTests');
const routes = {operations:{}, planner:{}, engineering:{}};
function group(area, list, tests) {
  const files = tests.split(' ').map(name => /\.(?:py|cjs|html)$/.test(name) ? name : name+'.test.js');
  for (const file of files) assert(fs.statSync(path.join(root,file)).isFile(),file);
  for (const key of list.split(' ')) {
    assert(!routes[area][key],'Duplicate coverage entry '+key);
    routes[area][key] = files;
  }
}
group('operations','calendar','calendar desk');
group('operations','builder65 critical65 book65 optimize65 predict65','planning65 planning65-browser.cjs');
group('operations','tour64 venues64 rider64 margin64 package64','production64 production64-browser.cjs');
group('operations','caller','caller63 live-timing ../ShowServer/test_live_browser.cjs');
group('operations','ready budget mobile history','operations audit-operations');
group('operations','impact','impact audit-operations');
group('operations','roster','roster');
group('operations','messages team','team ../ShowServer/test_sync.cjs');
group('operations','sheets','changesheets');
group('operations','handoff holds counts supplies transfers docks rates claims','logistics');
group('operations','inventory','booking inventory audit-operations');
group('operations','lifecycle63 flip63 scores63 standards63','workflow63 workflow63-browser.cjs');
group('operations','swaps tiles loadin forecast analytics','production-tools audit-production');
group('operations','assets rentals','assets');
group('operations','kits maintenance orders picking','warehouse');
group('operations','seals','seals');
group('operations','fleet labels','fleet');
group('operations','strike','delivery62 studio-live.cjs');
group('operations','access looms printers racks outage returns comms lipsync','fieldtools');
group('operations','trace','trace');
group('operations','network','network');
group('operations','purchasing','purchasing purchasing-browser.cjs');
group('operations','contacts invoices','office');
group('operations','proposals timecards changes report','business');
group('operations','ndi65 graphics65 director65 stream65 outputs65','broadcast65 broadcast65-browser.cjs');
group('operations','server','../ShowServer/test_server.py ../ShowServer/test_desk.cjs');
group('operations','crew69 join69','rehearsal69.cjs host69.py ../ShowServer/test_crew_host.py');
group('planner','overview','planner-tabs live.test.cjs');
group('planner','inventory','inventory audit-production');
group('planner','cable','cable connectors led preruns cable-ui.html led-live.test.cjs');
group('planner','coverage','coverage coverage-ui.html coverage-live.test.cjs');
group('planner','pa rigging','loads led-support loads-ui.html units-ui.html audit-production');
group('planner','power','power power-ui.html audit-production');
group('planner','truck','truck truck.ui.html audit-production');
group('planner','crew','crew');
group('planner','floor','floor ../QA/backups.cjs');
group('planner','engineering','engineering engineering-tools-browser.cjs');
group('planner','impact','impact');
group('planner','analysis','analysis');
group('engineering','sound zones rigs circuits routes notes','engineering');
group('engineering','designs surveys projection radio measurements','engineering-tools engineering-tools-browser.cjs');
group('engineering','walllab shotlab consolelab','av62 av62-browser.cjs');
group('engineering','tracing seatview faults shotlist clashes','spatial63 spatial63-browser.cjs');
group('engineering','receivers64 blend64 fiber64 sync64 heat64','av64 av64-browser.cjs');
module.exports = routes;

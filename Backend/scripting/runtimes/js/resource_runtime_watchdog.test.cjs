'use strict';

// The generated resource runtime page (Dev/tools/build_resource_runtime.py): proves the worker
// reports liveness before loading heavy modules, waits longer during cold start than after
// runtimeReady, stops its watchdog before terminating so runtimeFailed is emitted once, and logs
// diagnostic details on worker error and messageerror events.
const test = require('node:test');
const assert = require('node:assert/strict');
const { execFileSync } = require('node:child_process');
const path = require('node:path');
const vm = require('node:vm');

const repoRoot = path.resolve(__dirname, '../../../..');

let cachedHtml = null;
function generatedHtml() {
  if (cachedHtml !== null) {
    return cachedHtml;
  }
  const python = process.platform === 'win32' ? 'python' : 'python3';
  const script = [
    'import sys',
    `sys.path.insert(0, ${JSON.stringify(path.join(repoRoot, 'Dev/tools'))})`,
    'import build_resource_runtime',
    'sys.stdout.write(build_resource_runtime.generate("test"))',
  ].join('; ');
  cachedHtml = execFileSync(python, ['-c', script], {
    encoding: 'utf8',
    maxBuffer: 32 * 1024 * 1024,
  });
  return cachedHtml;
}

function loadPage() {
  const html = generatedHtml();
  const openTag = '<script>';
  const closeTag = '</script>';
  const start = html.indexOf(openTag);
  const end = html.lastIndexOf(closeTag);
  assert.ok(start >= 0 && end > start, 'generated HTML should contain a script block');
  const scriptSource = html.slice(start + openTag.length, end);

  let now = 1000;
  let nextTimerId = 1;
  const intervals = new Map();
  const events = [];
  const sentToHost = [];
  const createdBlobs = [];
  let workerInstance = null;

  class FakeBlob {
    constructor(parts, options) {
      this.parts = parts;
      this.options = options;
      createdBlobs.push(this);
    }
  }

  class FakeWorker {
    constructor(url) {
      this.url = url;
      this.onmessage = null;
      this.onerror = null;
      this.onmessageerror = null;
      this.terminated = false;
      workerInstance = this;
    }
    postMessage() {}
    terminate() {
      this.terminated = true;
      events.push('terminate');
    }
  }

  const webview = {
    addEventListener() {},
    postMessage(message) {
      sentToHost.push(message);
      events.push('toHost:' + message.op);
    },
  };

  const sandbox = {
    Date: { now: () => now },
    Worker: FakeWorker,
    Blob: FakeBlob,
    URL: { createObjectURL: () => 'blob:test' },
    TextEncoder,
    SharedArrayBuffer,
    Int32Array,
    Uint8Array,
    Atomics,
    setInterval(fn, ms) {
      const id = nextTimerId++;
      intervals.set(id, { fn, ms, cleared: false });
      return id;
    },
    clearInterval(id) {
      const entry = intervals.get(id);
      if (entry) {
        entry.cleared = true;
        intervals.delete(id);
      }
      events.push('clearInterval');
    },
    setTimeout() {
      return nextTimerId++;
    },
    chrome: { webview },
  };
  sandbox.self = sandbox;

  vm.runInNewContext(scriptSource, sandbox, { filename: 'resource_runtime_page.js' });
  assert.ok(workerInstance, 'page should construct a Worker');
  assert.equal(createdBlobs.length, 1);

  const bootstrap = createdBlobs[0].parts[0];
  const tickWatchdog = (ms) => {
    now += ms;
    for (const entry of [...intervals.values()]) {
      if (!entry.cleared) {
        entry.fn();
      }
    }
  };

  return { worker: workerInstance, bootstrap, tickWatchdog, sentToHost, events, intervals };
}

test('bootstrap sends an immediate heartbeat before loading modules', () => {
  const { bootstrap } = loadPage();
  const beatIndex = bootstrap.indexOf("self.postMessage({ op: 'heartbeat' });");
  const loadIndex = bootstrap.indexOf('function load(name)');
  const callIndex = bootstrap.indexOf("load('Client/resources/worker.cjs')");
  assert.ok(beatIndex >= 0, 'bootstrap must post an initial heartbeat');
  assert.ok(loadIndex > beatIndex, 'initial heartbeat must run before module loader setup');
  assert.ok(callIndex > beatIndex, 'initial heartbeat must run before loading worker.cjs');
});

test('cold start waits 30 seconds before terminating and emits runtimeFailed once', () => {
  const { worker, tickWatchdog, sentToHost, events, intervals } = loadPage();

  tickWatchdog(25000);
  assert.equal(worker.terminated, false);
  assert.equal(sentToHost.length, 0);

  tickWatchdog(5000);
  assert.equal(worker.terminated, false);
  assert.equal(sentToHost.length, 0);

  tickWatchdog(1000);
  assert.equal(worker.terminated, true);
  assert.equal(intervals.size, 0, 'watchdog interval must be cleared on failure');
  assert.deepEqual(JSON.parse(JSON.stringify(sentToHost)), [
    { op: 'runtimeFailed', text: 'Client resource worker failed to start' },
  ]);
  assert.deepEqual(events.slice(0, 3), ['clearInterval', 'terminate', 'toHost:runtimeFailed']);

  tickWatchdog(60000);
  assert.equal(sentToHost.length, 1, 'runtimeFailed must not repeat after watchdog clears');
});

test('after runtimeReady the watchdog uses a 15 second timeout and stops cleanly', () => {
  const { worker, tickWatchdog, sentToHost, events, intervals } = loadPage();

  tickWatchdog(20000);
  worker.onmessage({ data: { op: 'runtimeReady' } });
  assert.equal(worker.terminated, false);
  assert.equal(sentToHost.length, 1);
  assert.equal(sentToHost[0].op, 'runtimeReady');

  tickWatchdog(15000);
  assert.equal(worker.terminated, false);
  assert.equal(sentToHost.length, 1);

  tickWatchdog(1000);
  assert.equal(worker.terminated, true);
  assert.equal(intervals.size, 0, 'watchdog interval must be cleared on stall');
  assert.deepEqual(JSON.parse(JSON.stringify(sentToHost[1])), {
    op: 'runtimeFailed',
    text: 'Client resource worker stalled',
  });
  const failIndex = events.indexOf('toHost:runtimeFailed');
  assert.ok(events.indexOf('clearInterval') < events.indexOf('terminate'));
  assert.ok(events.indexOf('terminate') < failIndex);

  tickWatchdog(30000);
  assert.equal(sentToHost.length, 2, 'runtimeFailed must not repeat after stall');
});

test('worker.onerror and worker.onmessageerror log structured diagnostics', () => {
  const { worker, sentToHost } = loadPage();

  worker.onerror({
    type: 'error',
    message: '',
    filename: 'blob:worker',
    lineno: 12,
    colno: 34,
  });
  worker.onmessageerror({ type: 'messageerror', message: 'clone failed' });

  assert.equal(sentToHost.length, 2);
  assert.equal(sentToHost[0].op, 'log');
  assert.equal(sentToHost[0].resource, 'host');
  assert.ok(sentToHost[0].text.includes('"type":"error"'));
  assert.ok(sentToHost[0].text.includes('"message":""'));
  assert.ok(sentToHost[0].text.includes('"filename":"blob:worker"'));
  assert.ok(sentToHost[0].text.includes('"lineno":12'));
  assert.ok(sentToHost[0].text.includes('"colno":34'));

  assert.equal(sentToHost[1].op, 'log');
  assert.equal(sentToHost[1].resource, 'host');
  assert.ok(sentToHost[1].text.includes('"type":"messageerror"'));
  assert.ok(sentToHost[1].text.includes('"message":"clone failed"'));
});

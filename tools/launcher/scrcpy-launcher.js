#!/usr/bin/env node
const path = require('path');
const fs = require('fs');
const { spawn } = require('child_process');

function exists(p) {
  try {
    return fs.existsSync(p);
  } catch {
    return false;
  }
}

const isWindows = process.platform === 'win32';
const isMac = process.platform === 'darwin';

const selfPath = process.argv[1];
const baseDir = path.dirname(selfPath);

let target;
let targetArgs = [];
if (isMac) {
  const appBundle = path.join(baseDir, 'Scrcpy.app');
  if (exists(appBundle)) {
    target = 'open';
    targetArgs = ['-W', '-n', '-a', appBundle, '--args'];
  }
}
if (!target) {
  const binName = isWindows ? 'scrcpy.exe' : 'scrcpy';
  target = path.join(baseDir, binName);
}

if (target !== 'open' && !exists(target)) {
  console.error(`[scrcpy-launcher] target not found: ${target}`);
  process.exit(1);
}

const args = process.argv.slice(2);
const child = spawn(target, [...targetArgs, ...args], {
  stdio: 'inherit',
  windowsHide: true,
});

child.on('exit', (code, signal) => {
  if (signal) {
    process.kill(process.pid, signal);
  } else {
    process.exit(code ?? 0);
  }
});

process.on('SIGTERM', () => {
  if (!child.killed) {
    child.kill('SIGTERM');
  }
});

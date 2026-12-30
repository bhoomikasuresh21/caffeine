#!/usr/bin/env node
/* ==========================================================================
   Caffeine — deploy\build-pages.js
   --------------------------------------------------------------------------
   Builds the public preview that lives on GitHub Pages, then publishes it to
   the "gh-pages" branch of this repository.

   What it does, step by step:
     1. Copies the website from public\ into build\pages\.
     2. Turns deploy\static-demo.template.js + deploy\static-products.json
        into build\pages\js\static-demo.js. That script answers the API calls
        in the browser (orders stay in each visitor's browser) so the site
        works on GitHub Pages, which can only serve static files.
     3. Adds <script src="js/static-demo.js"> just before js\api.js on every
        HTML page (only in the build copy — public\ is not touched).
     4. Commits the build folder as the root of the orphan gh-pages branch
        and pushes it to GitHub. Your master branch and files are untouched.

   Usage:
     node deploy\build-pages.js             build + publish to GitHub
     node deploy\build-pages.js --no-push   build only (for local testing)

   Requirements: Node.js 16+ and a git clone that can push to GitHub.
   ========================================================================== */
'use strict';

const fs = require('fs');
const path = require('path');
const { execFileSync } = require('child_process');

const ROOT = path.resolve(__dirname, '..');
const PUBLIC_DIR = path.join(ROOT, 'public');
const OUT_DIR = path.join(ROOT, 'build', 'pages');
const TEMPLATE_FILE = path.join(__dirname, 'static-demo.template.js');
const PRODUCTS_FILE = path.join(__dirname, 'static-products.json');
const API_TAG = '<script src="js/api.js"></script>';
const DEMO_TAG = '<script src="js/static-demo.js"></script>';
const NO_PUSH = process.argv.includes('--no-push');

function step(message) {
  console.log('[deploy] ' + message);
}

function fail(message) {
  console.error('\n[deploy] ERROR: ' + message);
  process.exit(1);
}

/* --------------------------------------------------------------------------
   1. Copy the website
   -------------------------------------------------------------------------- */

function copyWebsite() {
  fs.rmSync(OUT_DIR, { recursive: true, force: true });
  fs.mkdirSync(path.dirname(OUT_DIR), { recursive: true });
  fs.cpSync(PUBLIC_DIR, OUT_DIR, { recursive: true });
  // .nojekyll tells GitHub Pages to serve the files exactly as they are.
  fs.writeFileSync(path.join(OUT_DIR, '.nojekyll'), '');
  // The GitHub Actions workflow that publishes gh-pages must exist on the
  // gh-pages branch too, because a "push" trigger reads it from that branch.
  const workflow = path.join(ROOT, '.github', 'workflows', 'pages.yml');
  if (fs.existsSync(workflow)) {
    const workflowCopy = path.join(OUT_DIR, '.github', 'workflows', 'pages.yml');
    fs.mkdirSync(path.dirname(workflowCopy), { recursive: true });
    fs.copyFileSync(workflow, workflowCopy);
  }
  step('Copied public\\ to build\\pages\\');
}

/* --------------------------------------------------------------------------
   2. Build js\static-demo.js
   -------------------------------------------------------------------------- */

function buildStaticDemoScript() {
  const template = fs.readFileSync(TEMPLATE_FILE, 'utf8');
  if (template.split('/*__PRODUCTS__*/null').length !== 2) {
    fail('deploy\\static-demo.template.js must contain "/*__PRODUCTS__*/null" exactly once.');
  }

  let menu;
  try {
    menu = JSON.parse(fs.readFileSync(PRODUCTS_FILE, 'utf8').replace(/^\uFEFF/, ''));
  } catch (error) {
    fail('deploy\\static-products.json is not valid JSON: ' + error.message);
  }
  if (!menu || menu.success !== true || !Array.isArray(menu.products) || menu.products.length === 0) {
    fail('deploy\\static-products.json does not contain a menu. Refresh it from GET /api/products.');
  }

  // Keep the data compact, and never let "</script>" sneak into the JS file.
  const json = JSON.stringify({ success: true, count: menu.count, products: menu.products })
    .replace(/</g, '\\u003c');
  const script = template.replace('/*__PRODUCTS__*/null', function () {
    return json;
  });
  if (script.indexOf('/*__PRODUCTS__*/null') !== -1) {
    fail('The /*__PRODUCTS__*/null placeholder in deploy\\static-demo.template.js was not replaced.');
  }

  const target = path.join(OUT_DIR, 'js', 'static-demo.js');
  fs.mkdirSync(path.dirname(target), { recursive: true });
  fs.writeFileSync(target, script, 'utf8');
  step('Built build\\pages\\js\\static-demo.js (' + menu.products.length + ' drinks in the menu)');
}

/* --------------------------------------------------------------------------
   3. Add the preview script tag to every HTML page (build copy only)
   -------------------------------------------------------------------------- */

function injectScriptTags() {
  const pages = fs.readdirSync(OUT_DIR).filter(function (name) {
    return name.toLowerCase().endsWith('.html');
  });
  if (pages.length === 0) fail('No HTML pages found in public\\.');

  pages.forEach(function (name) {
    const file = path.join(OUT_DIR, name);
    const html = fs.readFileSync(file, 'utf8');
    const first = html.indexOf(API_TAG);
    if (first === -1 || html.indexOf(API_TAG, first + 1) !== -1) {
      fail(name + ' must contain ' + API_TAG + ' exactly once.');
    }
    const updated = html.replace(API_TAG, DEMO_TAG + '\n  ' + API_TAG);
    fs.writeFileSync(file, updated, 'utf8');
  });
  step('Added js/static-demo.js to ' + pages.length + ' pages');
}

/* --------------------------------------------------------------------------
   4. Publish build\pages\ to the gh-pages branch
   -------------------------------------------------------------------------- */

function git(args, options) {
  const settings = options || {};
  return execFileSync('git', args, {
    cwd: ROOT,
    env: Object.assign({}, process.env, settings.env || {}),
    encoding: 'utf8',
    stdio: ['ignore', 'pipe', 'pipe']
  }).trim();
}

function tryGit(args, options) {
  try {
    return git(args, options);
  } catch (error) {
    return null;
  }
}

function remoteUrl() {
  const url = tryGit(['remote', 'get-url', 'origin']) || '';
  const match = /github\.com[:/]([^/]+)\/([^/]+?)(?:\.git)?$/i.exec(url);
  if (!match) return null;
  return { owner: match[1], repo: match[2] };
}

function publish() {
  const remote = remoteUrl();
  if (!remote) fail('Could not read the GitHub remote "origin". Run: git remote -v');

  step('Publishing to the gh-pages branch of ' + remote.owner + '/' + remote.repo + ' ...');

  const indexFile = path.join(ROOT, 'build', 'pages.index');
  if (fs.existsSync(indexFile)) fs.unlinkSync(indexFile);
  const env = { GIT_INDEX_FILE: indexFile };

  try {
    // Put every file from build\pages\ into a throw-away git index.
    git(['--work-tree=' + OUT_DIR, 'add', '-A'], { env: env });
    const tree = git(['write-tree'], { env: env });

    // Where is the gh-pages branch right now (if it exists at all)?
    let previous = tryGit(['rev-parse', '--verify', '--quiet', 'refs/remotes/origin/gh-pages^{commit}']);
    if (!previous) previous = tryGit(['rev-parse', '--verify', '--quiet', 'refs/heads/gh-pages^{commit}']);

    if (previous && tryGit(['rev-parse', previous + '^{tree}']) === tree) {
      step('Nothing changed since the last publish — GitHub Pages is already up to date.');
      return;
    }

    const message = 'Deploy public preview (' + new Date().toISOString().replace(/\.\d{3}Z$/, 'Z') + ')';
    const commitArgs = ['commit-tree', tree, '-m', message];
    if (previous) commitArgs.push('-p', previous);
    const commit = git(commitArgs, { env: env });

    git(['push', 'origin', commit + ':refs/heads/gh-pages']);
    step('Pushed ' + commit.slice(0, 7) + ' to origin/gh-pages');
    step('Public preview: https://' + remote.owner.toLowerCase() + '.github.io/' + remote.repo + '/');
    step('(GitHub usually takes 30-90 seconds to show the new version.)');
  } finally {
    if (fs.existsSync(indexFile)) fs.unlinkSync(indexFile);
  }
}

/* --------------------------------------------------------------------------
   Run
   -------------------------------------------------------------------------- */

copyWebsite();
buildStaticDemoScript();
injectScriptTags();

if (NO_PUSH) {
  step('Build finished (--no-push). Test it with: npx serve build\\pages');
} else {
  try {
    publish();
  } catch (error) {
    const stderr = error && error.stderr ? String(error.stderr).trim() : '';
    fail('git failed while publishing.\n' + (stderr || (error && error.message) || 'Unknown error'));
  }
}

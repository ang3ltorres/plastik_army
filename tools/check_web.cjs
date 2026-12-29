// Run against the local server in ../simplegl/tools/serve_web.py. The browser
// contexts are disposable so this never reads or overwrites a player's saves.
const assert = require('node:assert/strict');
const {chromium} = require('playwright-core');
const url = new URL(process.argv[2] || 'http://127.0.0.1:8000/');
url.searchParams.set('mute', '');
const failures = [];

async function page(browser) {
    const p = await browser.newPage({viewport: {width: 960, height: 640}});
    p.setDefaultTimeout(20000);
    p.on('pageerror', error => failures.push(error.message));
    p.on('console', message => {
        // Native LAN log messages use stderr.
        const text = message.text();
        if (/^LAN (joined|left|slot) /.test(text)) return;
        if (message.type() === 'error' || /GL_INVALID|WebGL: INVALID/.test(text))
            failures.push(text);
    });
    // The HTML fallback should never cover a menu, a download or a restore.
    await p.addInitScript(() => {
        document.addEventListener('DOMContentLoaded', () => {
            const status = document.getElementById('status');
            const check = () => {
                if (!status.hidden) throw new Error('Unexpected HTML over the game: ' + status.innerText);
            };
            check();
            new MutationObserver(check).observe(status, {attributeFilter: ['hidden']});
        });

        // Wait for the first 2D menu batch, then count 3D mesh submissions.
        window.draws = 0;
        const gl = WebGL2RenderingContext.prototype;
        const sprites = gl.drawArraysInstanced;
        gl.drawArraysInstanced = function(...args) {
            gl.drawArraysInstanced = sprites;
            window.menuDrawn = true;
            return sprites.apply(this, args);
        };
        const draw = gl.drawElements;
        gl.drawElements = function(...args) {
            ++window.draws;
            return draw.apply(this, args);
        };
    });
    await p.goto(url.href);
    await ready(p);
    return p;
}

async function ready(p) {
    await p.waitForFunction(() => window.menuDrawn);
    await frames(p, 3);
    assert.deepEqual(failures, []);
}

async function frames(p, count) {
    await p.evaluate(n => new Promise(done => {
        const frame = () => --n > 0 ? requestAnimationFrame(frame) : done();
        requestAnimationFrame(frame);
    }), count);
}

async function press(p, ...keys) {
    for (const key of keys) await p.keyboard.press(key);
    await frames(p, 3);
}

async function match(p) {
    // Menus use instanced 2D strips. A restored mission starts paused, so
    // it can render exactly one 3D frame, with a map-dependent draw count.
    await p.waitForFunction(() => window.draws > 0);
    await frames(p, 2);
    assert.deepEqual(failures, []);
}

async function solo(browser) {
    const p = await page(browser);
    const downloads = () => p.evaluate(() => performance.getEntriesByType('resource').map(r => r.name));
    const menu = await downloads();
    assert(!menu.some(path => /[.]glb$|\/(sound|music)\//.test(path)));
    const previews = menu.filter(path => /\/maps\/.*[.]png$/.test(path));
    assert(previews.length > 0);
    await press(p, 'Enter');
    const played = new Set();
    for (let i = 0; i < previews.length; ++i) {
        if (i) await press(p, 'ArrowDown');
        const terrain = p.waitForResponse(/\/maps\/[^/]+[.]glb$/);
        await p.evaluate(() => window.draws = 0);
        await press(p, 'Enter');
        const file = await terrain;
        assert(file.ok());
        played.add(file.url());
        await match(p);
        if (!i) {
            await press(p, 'c');
            await p.waitForFunction(() => !!document.pointerLockElement);
            await p.mouse.click(480, 325);
            await press(p, 'Tab');
            await p.waitForFunction(() => !document.pointerLockElement);
            await p.setViewportSize({width: 1100, height: 690});
            await p.waitForFunction(() => Module.canvas.width === 1100 && Module.canvas.height === 690);
            await press(p, 'F9');
        }
        await press(p, 'Escape');
        await press(p, 'ArrowDown', 'ArrowDown', 'ArrowDown', 'Enter');
        console.log('PASS', file.url().split('/').pop());
    }
    assert.deepEqual(played, new Set(previews.map(path => path.replace(/[.]png$/, '.glb'))));
    assert(!(await downloads()).some(path => /\/(sound|music)\//.test(path)));
    await p.reload();
    await ready(p);
    const restored = p.waitForResponse([...played][0]);
    await press(p, 'F10');
    assert((await restored).ok());
    await match(p);
    await press(p, 'Enter');
    const pausedDraws = await p.evaluate(() => window.draws);
    await p.waitForFunction(count => window.draws > count, pausedDraws);
    assert.deepEqual(failures, []);
    await p.close();
    console.log('PASS possession, resize, persistent save and restore');
}

async function room(browser) {
    const host = await page(browser);
    const guest = await page(browser);
    const joined = host.waitForEvent('console', m => m.text().includes('LAN joined lobby slot 2'));
    await press(host, 'ArrowDown', 'Enter', 'Enter');
    await press(guest, 'ArrowDown', 'Enter', 'ArrowDown', 'Enter');
    await joined;
    await press(host, 'Enter');
    await Promise.all([match(host), match(guest)]);
    await press(guest, 'c');
    await guest.waitForFunction(() => !!document.pointerLockElement);
    // Let the simulation run through several of its two-second checksum checks.
    await guest.waitForTimeout(7500);
    const before = await guest.evaluate(() => window.draws);
    await guest.waitForFunction(count => window.draws > count + 150, before);
    assert.deepEqual(failures, []);
    await guest.close();
    await host.close();
    console.log('PASS host and guest deployed and exchanged commands');
}

(async () => {
    const browser = await chromium.launch({
        executablePath: process.env.CHROME || '/usr/bin/google-chrome',
        args: ['--mute-audio', '--enable-unsafe-swiftshader', '--use-gl=angle', '--use-angle=swiftshader',
               '--disable-background-timer-throttling', '--disable-backgrounding-occluded-windows',
               '--disable-renderer-backgrounding']
    });
    try {
        await solo(browser);
        await room(browser);
    } finally {
        await browser.close();
    }
})().catch(error => { console.error(error, failures); process.exitCode = 1; });

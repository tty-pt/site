#!/usr/bin/env node
/**
 * tests/e2e/nd-seven-regression.mjs
 *
 * Phase 6 Automated Hardware WebGL2 Visual, Boot & Performance Regression Gate
 * for NeverDark Seven (/nd?stage=seven).
 *
 * Gates:
 *   1. Frame-1 Boot Completeness & Zero Post-Reveal Pop-In (SSIM > 99%, 0 404s, 0 WebGL/console errors)
 *   2. Multi-Altitude LOD Seam Suite (6 canonical viewpoints + LOD band shading continuity)
 *   3. Performance & Draw-Call Budgets (boot < 1500 ms, steady frame < 16.6 ms on GPU,
 *      veg_passes <= 6, imp_draws <= 2)
 *
 * Usage:
 *   node tests/e2e/nd-seven-regression.mjs [--url http://127.0.0.1:PORT] [--out DIR] [--software] [--keep]
 */

import fs from 'node:fs';
import os from 'node:os';
import net from 'node:net';
import path from 'node:path';
import http from 'node:http';
import zlib from 'node:zlib';
import { fileURLToPath } from 'node:url';
import { execFileSync, spawn } from 'node:child_process';
import { chromium } from 'playwright';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const REPO_ROOT = path.resolve(__dirname, '../..');

/* ---------- CLI Arguments ---------- */

function parseArgs(argv) {
	const opts = {
		url: null,
		out: null,
		software: false,
		cold: false,
		keep: false,
		viewport: { width: 1280, height: 720 },
	};
	for (let i = 2; i < argv.length; i++) {
		const a = argv[i];
		if (a === '--url' && argv[i + 1]) {
			opts.url = argv[++i].replace(/\/$/, '');
		} else if (a === '--out' && argv[i + 1]) {
			opts.out = path.resolve(argv[++i]);
		} else if (a === '--software') {
			opts.software = true;
		} else if (a === '--cold') {
			opts.cold = true;
		} else if (a === '--keep') {
			opts.keep = true;
		} else if (a === '--help' || a === '-h') {
			console.log('Usage: node tests/e2e/nd-seven-regression.mjs [--url URL] [--out DIR] [--software] [--cold] [--keep]');
			process.exit(0);
		}
	}
	return opts;
}

/* ---------- Minimal Zero-Dep PNG Decoder + SSIM + LOD Band Analysis ---------- */

function paethPredictor(a, b, c) {
	const p = a + b - c;
	const pa = Math.abs(p - a);
	const pb = Math.abs(p - b);
	const pc = Math.abs(p - c);
	if (pa <= pb && pa <= pc) return a;
	if (pb <= pc) return b;
	return c;
}

function decodePng(buf) {
	const sig = [137, 80, 78, 71, 13, 10, 26, 10];
	for (let i = 0; i < 8; i++) {
		if (buf[i] !== sig[i]) throw new Error('Invalid PNG signature');
	}
	let width = 0, height = 0, bitDepth = 0, colorType = 0;
	const idatChunks = [];
	let off = 8;
	while (off + 8 <= buf.length) {
		const len = buf.readUInt32BE(off);
		const type = buf.toString('ascii', off + 4, off + 8);
		const dataStart = off + 8;
		const dataEnd = dataStart + len;
		if (type === 'IHDR') {
			width = buf.readUInt32BE(dataStart);
			height = buf.readUInt32BE(dataStart + 4);
			bitDepth = buf[dataStart + 8];
			colorType = buf[dataStart + 9];
		} else if (type === 'IDAT') {
			idatChunks.push(buf.subarray(dataStart, dataEnd));
		} else if (type === 'IEND') {
			break;
		}
		off = dataEnd + 4;
	}
	if (bitDepth !== 8 || (colorType !== 6 && colorType !== 2)) {
		throw new Error(`Unsupported PNG format: bitDepth=${bitDepth} colorType=${colorType}`);
	}
	const bpp = colorType === 6 ? 4 : 3;
	const stride = width * bpp;
	const raw = zlib.inflateSync(Buffer.concat(idatChunks));
	const recon = new Uint8Array(height * stride);
	for (let y = 0; y < height; y++) {
		const filter = raw[y * (stride + 1)];
		const rowIn = y * (stride + 1) + 1;
		const rowOut = y * stride;
		const prevRow = (y - 1) * stride;
		for (let x = 0; x < stride; x++) {
			const val = raw[rowIn + x];
			const a = x >= bpp ? recon[rowOut + x - bpp] : 0;
			const b = y > 0 ? recon[prevRow + x] : 0;
			const c = (x >= bpp && y > 0) ? recon[prevRow + x - bpp] : 0;
			let out = val;
			if (filter === 1) out = (val + a) & 0xff;
			else if (filter === 2) out = (val + b) & 0xff;
			else if (filter === 3) out = (val + ((a + b) >> 1)) & 0xff;
			else if (filter === 4) out = (val + paethPredictor(a, b, c)) & 0xff;
			recon[rowOut + x] = out;
		}
	}
	const rgba = new Uint8Array(width * height * 4);
	if (bpp === 4) {
		rgba.set(recon);
	} else {
		for (let i = 0, j = 0; i < recon.length; i += 3, j += 4) {
			rgba[j] = recon[i];
			rgba[j + 1] = recon[i + 1];
			rgba[j + 2] = recon[i + 2];
			rgba[j + 3] = 255;
		}
	}
	return { width, height, rgba };
}

/**
 * Compute 8x8 windowed luminance SSIM over [x0, y0, x1, y1).
 * Returns { ssim, meanAbsDiff, pctDiffOver5 }.
 */
function computeSSIM(imgA, imgB, region = null) {
	if (imgA.width !== imgB.width || imgA.height !== imgB.height) {
		throw new Error(`Dimension mismatch: ${imgA.width}x${imgA.height} vs ${imgB.width}x${imgB.height}`);
	}
	const w = imgA.width;
	const h = imgA.height;
	const x0 = region ? Math.max(0, region.x0) : 0;
	const y0 = region ? Math.max(0, region.y0) : 0;
	const x1 = region ? Math.min(w, region.x1) : w;
	const y1 = region ? Math.min(h, region.y1) : h;

	const lumA = new Float32Array(w * h);
	const lumB = new Float32Array(w * h);
	let diffSum = 0;
	let diffOver5 = 0;
	let pxCount = 0;

	for (let y = y0; y < y1; y++) {
		for (let x = x0; x < x1; x++) {
			const idx = y * w + x;
			const p = idx * 4;
			const la = 0.2126 * imgA.rgba[p] + 0.7152 * imgA.rgba[p + 1] + 0.0722 * imgA.rgba[p + 2];
			const lb = 0.2126 * imgB.rgba[p] + 0.7152 * imgB.rgba[p + 1] + 0.0722 * imgB.rgba[p + 2];
			lumA[idx] = la;
			lumB[idx] = lb;
			const dr = Math.abs(imgA.rgba[p] - imgB.rgba[p]);
			const dg = Math.abs(imgA.rgba[p + 1] - imgB.rgba[p + 1]);
			const db = Math.abs(imgA.rgba[p + 2] - imgB.rgba[p + 2]);
			const dm = (dr + dg + db) / 3.0;
			diffSum += dm;
			if (dm > 5.0) diffOver5++;
			pxCount++;
		}
	}

	const C1 = (0.01 * 255) ** 2;
	const C2 = (0.03 * 255) ** 2;
	const blk = 8;
	let ssimSum = 0;
	let blocks = 0;

	for (let by = y0; by + blk <= y1; by += blk) {
		for (let bx = x0; bx + blk <= x1; bx += blk) {
			let sumA = 0, sumB = 0;
			for (let dy = 0; dy < blk; dy++) {
				const row = (by + dy) * w + bx;
				for (let dx = 0; dx < blk; dx++) {
					sumA += lumA[row + dx];
					sumB += lumB[row + dx];
				}
			}
			const n = blk * blk;
			const muA = sumA / n;
			const muB = sumB / n;
			let varA = 0, varB = 0, cov = 0;
			for (let dy = 0; dy < blk; dy++) {
				const row = (by + dy) * w + bx;
				for (let dx = 0; dx < blk; dx++) {
					const da = lumA[row + dx] - muA;
					const db = lumB[row + dx] - muB;
					varA += da * da;
					varB += db * db;
					cov += da * db;
				}
			}
			varA /= (n - 1);
			varB /= (n - 1);
			cov /= (n - 1);
			const num = (2 * muA * muB + C1) * (2 * cov + C2);
			const den = (muA * muA + muB * muB + C1) * (varA + varB + C2);
			ssimSum += num / den;
			blocks++;
		}
	}

	return {
		ssim: blocks > 0 ? ssimSum / blocks : 0,
		meanAbsDiff: pxCount > 0 ? diffSum / pxCount : 255,
		pctDiffOver5: pxCount > 0 ? (diffOver5 * 100.0) / pxCount : 100,
	};
}

function analyzeFrameEntropy(img) {
	const { width: w, height: h, rgba } = img;
	const total = w * h;
	let sum = 0, sum2 = 0, nonBlack = 0, sumR = 0, sumG = 0, sumB = 0;
	for (let i = 0; i < total; i++) {
		const p = i * 4;
		const r = rgba[p], g = rgba[p + 1], b = rgba[p + 2];
		const lum = 0.2126 * r + 0.7152 * g + 0.0722 * b;
		sum += lum;
		sum2 += lum * lum;
		sumR += r;
		sumG += g;
		sumB += b;
		if (lum > 14.0) nonBlack++;
	}
	const meanLum = sum / total;
	const stdLum = Math.sqrt(Math.max(0, sum2 / total - meanLum * meanLum));
	return {
		meanLum,
		stdLum,
		nonBlackPct: (nonBlack * 100.0) / total,
		meanRGB: [sumR / total, sumG / total, sumB / total],
	};
}

/**
 * Measure horizontal-band color delta across near (LOD 0) -> mid (LOD 1) -> far (LOD 2 impostor)
 * on oblique viewpoints. Restricts to central 50% width to stay clear of side HUD panels.
 */
function analyzeLodBandContinuity(img) {
	const { width: w, height: h, rgba } = img;
	const x0 = Math.floor(w * 0.25);
	const x1 = Math.floor(w * 0.75);
	const bandDefs = [
		{ name: 'near_lod0', y0: Math.floor(h * 0.74), y1: Math.floor(h * 0.88) },
		{ name: 'mid_lod1',  y0: Math.floor(h * 0.58), y1: Math.floor(h * 0.72) },
		{ name: 'far_lod2',  y0: Math.floor(h * 0.44), y1: Math.floor(h * 0.56) },
	];
	const bands = bandDefs.map((b) => {
		let rSum = 0, gSum = 0, bSum = 0, n = 0;
		let allR = 0, allG = 0, allB = 0, allN = 0;
		for (let y = b.y0; y < b.y1; y++) {
			for (let x = x0; x < x1; x++) {
				const p = (y * w + x) * 4;
				const r = rgba[p], g = rgba[p + 1], bl = rgba[p + 2];
				allR += r; allG += g; allB += bl; allN++;
				const lum = 0.2126 * r + 0.7152 * g + 0.0722 * bl;
				/* Flora/terrain green-earth pixels (exclude bright blue sky or pure black UI) */
				if (lum > 18 && g >= r * 0.80 && g >= bl * 0.85) {
					rSum += r; gSum += g; bSum += bl; n++;
				}
			}
		}
		const useVeg = n >= 200;
		const denom = useVeg ? n : Math.max(1, allN);
		const rgb = useVeg
			? [rSum / denom, gSum / denom, bSum / denom]
			: [allR / denom, allG / denom, allB / denom];
		const lum = 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2];
		return { name: b.name, rgb, lum, vegPixels: n, usedVeg: useVeg };
	});
	const rgbDist = (a, b) => Math.hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
	const delta01 = rgbDist(bands[0].rgb, bands[1].rgb);
	const delta12 = rgbDist(bands[1].rgb, bands[2].rgb);
	const lumDelta01 = Math.abs(bands[0].lum - bands[1].lum);
	const lumDelta12 = Math.abs(bands[1].lum - bands[2].lum);
	return { bands, delta01, delta12, lumDelta01, lumDelta12 };
}

/* ---------- Ephemeral Isolated Axil Server ---------- */

function getFreePort() {
	return new Promise((resolve, reject) => {
		const srv = net.createServer();
		srv.unref();
		srv.on('error', reject);
		srv.listen(0, '127.0.0.1', () => {
			const port = srv.address().port;
			srv.close(() => resolve(port));
		});
	});
}

function httpGetStatus(urlStr) {
	return new Promise((resolve) => {
		const req = http.get(urlStr, { timeout: 2500, agent: false, headers: { Connection: 'close' } }, (res) => {
			res.resume();
			resolve(res.statusCode || 0);
		});
		req.on('error', () => resolve(0));
		req.on('timeout', () => {
			req.destroy();
			resolve(0);
		});
	});
}

async function startIsolatedServer() {
	const port = await getFreePort();
	const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'nd-seven-reg-srv-'));
	const dbPath = path.join(tmpDir, 'universe.db');
	const logPath = path.join(tmpDir, 'axil.log');

	const pristineDb = path.join(REPO_ROOT, 'var/nd/universe.db.pristine');
	const liveDb = path.join(REPO_ROOT, 'var/nd/universe.db');
	if (fs.existsSync(pristineDb)) {
		fs.copyFileSync(pristineDb, dbPath);
	} else if (fs.existsSync(liveDb)) {
		fs.copyFileSync(liveDb, dbPath);
	} else {
		execFileSync('bash', [path.join(REPO_ROOT, 'scripts/seed-nd-universe.sh'), dbPath, '1'], {
			cwd: REPO_ROOT,
			stdio: 'pipe',
		});
	}

	const envCmd = `
		. "${REPO_ROOT}/scripts/nd-kernel-mods.sh"
		printf '%s\n%s\n' "$(nd_local_ld_path "${REPO_ROOT}")" "$ND_KERNEL_MODS"
	`;
	const [localLdPath, ndKernelMods] = execFileSync('sh', ['-c', envCmd], {
		cwd: REPO_ROOT,
		encoding: 'utf8',
	}).split('\n');

	const axilBin = fs.existsSync(path.join(REPO_ROOT, 'external/axil/bin/axil'))
		? path.join(REPO_ROOT, 'external/axil/bin/axil')
		: 'axil';

	const modsArg = ndKernelMods ? `mods/core/core:${ndKernelMods}` : 'mods/core/core';
	const logFd = fs.openSync(logPath, 'w');
	const env = {
		...process.env,
		AUTH_SKIP_CONFIRM: '1',
		AXIL_ND_DB: dbPath,
		AXIL_ND_HTDOCS: path.join(REPO_ROOT, 'htdocs'),
		AXIL_ND_ART: path.join(REPO_ROOT, 'htdocs/nd/art'),
		LD_LIBRARY_PATH: localLdPath
			? `${localLdPath}${process.env.LD_LIBRARY_PATH ? ':' + process.env.LD_LIBRARY_PATH : ''}`
			: (process.env.LD_LIBRARY_PATH || ''),
		CORM_AXIS_PATH: process.env.CORM_AXIS_PATH || localLdPath || '',
	};

	const child = spawn(axilBin, ['-A', '-C', REPO_ROOT, '-p', String(port), '-d', '-m', modsArg], {
		cwd: REPO_ROOT,
		env,
		stdio: ['ignore', logFd, logFd],
	});
	fs.closeSync(logFd);

	const baseUrl = `http://127.0.0.1:${port}`;
	const deadline = Date.now() + 20000;
	let ready = false;
	while (Date.now() < deadline) {
		if (child.exitCode !== null) break;
		const status = await httpGetStatus(`${baseUrl}/nd?stage=seven`);
		if (status === 200) {
			ready = true;
			break;
		}
		await new Promise((r) => setTimeout(r, 150));
	}

	const stop = async () => {
		try {
			if (child.exitCode === null) {
				child.kill('SIGTERM');
				await new Promise((r) => setTimeout(r, 250));
				if (child.exitCode === null) child.kill('SIGKILL');
			}
		} catch (_) {}
		try {
			fs.rmSync(tmpDir, { recursive: true, force: true });
		} catch (_) {}
	};

	if (!ready) {
		const logTail = fs.existsSync(logPath) ? fs.readFileSync(logPath, 'utf8').slice(-2000) : '';
		await stop();
		throw new Error(`Isolated axil server failed to start on :${port}\n${logTail}`);
	}

	return { baseUrl, port, stop };
}

/* ---------- Browser Launch with Hardware WebGL2 Auto-Detection ---------- */

async function launchWebGLBrowser(forceSoftware, viewport) {
	let bundledExe = null;
	try {
		const p = chromium.executablePath();
		if (p && fs.existsSync(p)) bundledExe = p;
	} catch (_) {}
	const executablePath = bundledExe
		? undefined
		: (fs.existsSync('/usr/bin/google-chrome') ? '/usr/bin/google-chrome' : undefined);
	const configs = forceSoftware
		? [{
			mode: 'software',
			args: [
				'--use-gl=angle',
				'--use-angle=swiftshader',
				'--enable-unsafe-swiftshader',
				'--enable-webgl',
				'--ignore-gpu-blocklist',
				'--no-sandbox',
				'--disable-dev-shm-usage',
			],
		}]
		: [
			{
				mode: 'hardware',
				args: [
					'--use-gl=angle',
					'--use-angle=gl',
					'--enable-webgl',
					'--ignore-gpu-blocklist',
					'--no-sandbox',
					'--disable-dev-shm-usage',
				],
			},
			{
				mode: 'hardware',
				args: [
					'--use-gl=angle',
					'--use-angle=gl-egl',
					'--enable-webgl',
					'--ignore-gpu-blocklist',
					'--no-sandbox',
					'--disable-dev-shm-usage',
				],
			},
			{
				mode: 'software',
				args: [
					'--use-gl=angle',
					'--use-angle=swiftshader',
					'--enable-unsafe-swiftshader',
					'--enable-webgl',
					'--ignore-gpu-blocklist',
					'--no-sandbox',
					'--disable-dev-shm-usage',
				],
			},
		];

	let lastErr = null;
	for (const cfg of configs) {
		const profileDir = fs.mkdtempSync(path.join(os.tmpdir(), 'nd-seven-reg-prof-'));
		let context = null;
		try {
			context = await chromium.launchPersistentContext(profileDir, {
				headless: true,
				executablePath,
				viewport,
				args: cfg.args,
			});
			const page = await context.newPage();
			const probe = await page.evaluate(() => {
				const c = document.createElement('canvas');
				const gl = c.getContext('webgl2');
				if (!gl) return { ok: false };
				const dbg = gl.getExtension('WEBGL_debug_renderer_info');
				const vendor = dbg ? gl.getParameter(dbg.UNMASKED_VENDOR_WEBGL) : gl.getParameter(gl.VENDOR);
				const renderer = dbg ? gl.getParameter(dbg.UNMASKED_RENDERER_WEBGL) : gl.getParameter(gl.RENDERER);
				const parallelShader = !!gl.getExtension('KHR_parallel_shader_compile');
				return { ok: true, vendor, renderer, parallelShader };
			});
			await page.close();
			if (probe.ok) {
				/* Keep each tab's DOM storage isolated while preserving the ephemeral profile's
				 * on-disk ANGLE/Mesa GPU shader cache across warmup and fresh-tab runs. */
				await context.addInitScript(() => {
					try {
						localStorage.clear();
						sessionStorage.clear();
					} catch (_) {}
				});
				const isSw = /swiftshader|llvmpipe|software/i.test(String(probe.renderer || ''));
				return {
					context,
					profileDir,
					gpuMode: isSw ? 'software' : cfg.mode,
					vendor: probe.vendor,
					renderer: probe.renderer,
					parallelShader: probe.parallelShader,
				};
			}
			await context.close();
			fs.rmSync(profileDir, { recursive: true, force: true });
		} catch (err) {
			lastErr = err;
			if (context) await context.close().catch(() => {});
			fs.rmSync(profileDir, { recursive: true, force: true });
		}
	}
	throw new Error(`Unable to initialize WebGL2 in headless Chrome: ${lastErr?.message || 'no context'}`);
}

/* ---------- Page Helpers ---------- */

function attachMonitors(page) {
	const httpFailures = [];
	const consoleErrors = [];
	const pageErrors = [];
	const webglWarnings = [];

	page.on('response', (res) => {
		const status = res.status();
		if (status >= 400) {
			httpFailures.push({ status, url: res.url() });
		}
	});
	page.on('pageerror', (err) => {
		pageErrors.push(String(err?.message || err));
	});
	page.on('console', (msg) => {
		const type = msg.type();
		const text = msg.text();
		if (type === 'error') {
			consoleErrors.push(text);
		} else if (type === 'warning' && /webgl|gl_invalid|shader|program|framebuffer|texture/i.test(text)) {
			webglWarnings.push(text);
		}
	});

	return { httpFailures, consoleErrors, pageErrors, webglWarnings };
}

async function readTelemetry(page) {
	return await page.evaluate(() => {
		const stage = document.getElementById('game-stage');
		const status = document.getElementById('seven-shader-status');
		const raw = stage ? stage.getAttribute('data-seven-tel') : null;
		let tel = null;
		if (raw) {
			try { tel = JSON.parse(raw); } catch (_) {}
		}
		return {
			tel,
			statusHidden: !!(status && status.classList.contains('hidden')),
			statusText: status ? status.textContent?.trim() : '',
		};
	});
}

async function waitForCurtainLift(page, timeoutMs = 20000) {
	await page.waitForFunction(() => {
		const stage = document.getElementById('game-stage');
		if (!stage) return false;
		const raw = stage.getAttribute('data-seven-tel');
		if (!raw) return false;
		try {
			const t = JSON.parse(raw);
			return t.curtain === 1;
		} catch (_) {
			return false;
		}
	}, null, { timeout: timeoutMs, polling: 16 });
}

async function waitForSettledScene(page, timeoutMs = 6000, requireTierB = false) {
	const start = Date.now();
	while (Date.now() - start < timeoutMs) {
		const snap = await readTelemetry(page);
		if (snap.tel && snap.tel.curtain === 1 &&
		    (!requireTierB || snap.tel.tier_b === 1) &&
		    snap.tel.post >= (requireTierB ? 20 : 10)) {
			return snap.tel;
		}
		await page.waitForTimeout(50);
	}
	return (await readTelemetry(page)).tel;
}

async function captureCanvasPng(page, filePath) {
	const canvas = page.locator('#seven-stage-canvas');
	const box = await canvas.boundingBox();
	if (!box || box.width < 100 || box.height < 100) {
		throw new Error(`Invalid #seven-stage-canvas bounding box: ${JSON.stringify(box)}`);
	}
	const buf = await page.screenshot({
		clip: {
			x: Math.round(box.x),
			y: Math.round(box.y),
			width: Math.round(box.width),
			height: Math.round(box.height),
		},
	});
	if (filePath) fs.writeFileSync(filePath, buf);
	return buf;
}

/* ---------- Gate 1: Frame-1 Boot Completeness & Zero Pop-In ---------- */

async function runGate1BootCompleteness(context, baseUrl, outDir, gpuMode) {
	const page = await context.newPage();
	const mon = attachMonitors(page);

	const url = `${baseUrl}/nd?stage=seven&telemetry=1&freeze_time=0`;
	const tNav = Date.now();
	await page.goto(url, { waitUntil: 'domcontentloaded' });
	await waitForCurtainLift(page, gpuMode === 'hardware' ? 15000 : 30000);
	const navToCurtainMs = Date.now() - tNav;

	/* Capture Frame 1 immediately on curtain lift */
	const snap1 = await readTelemetry(page);
	const png1Buf = await captureCanvasPng(page, path.join(outDir, '00_frame1_boot.png'));

	/* Wait 2,000 ms with frozen wind/camera and capture Frame 2s */
	await page.waitForTimeout(2000);
	const snap2 = await readTelemetry(page);
	const png2Buf = await captureCanvasPng(page, path.join(outDir, '00_frame2s_settled.png'));

	/* Also verify all 31 canonical baked plant species icons return HTTP 200 */
	const plantDir = path.join(REPO_ROOT, 'htdocs/nd/art/plant');
	const plantSpecies = fs.existsSync(plantDir)
		? fs.readdirSync(plantDir, { withFileTypes: true })
			.filter((d) => d.isDirectory() && !d.name.startsWith('.'))
			.map((d) => d.name)
			.sort()
		: [];
	const icon404s = [];
	for (const sp of plantSpecies) {
		for (const sz of ['small', 'big']) {
			const rel = `${sp}/${sz}/1.png`;
			const code = await httpGetStatus(`${baseUrl}/nd/art/plant/${rel}`);
			if (code !== 200) icon404s.push({ file: rel, status: code });
		}
	}

	await page.close();

	const img1 = decodePng(png1Buf);
	const img2 = decodePng(png2Buf);
	const fullSsim = computeSSIM(img1, img2);
	/* Lower 60% of canvas (terrain + trees + grass + impostors) */
	const vegRegion = { x0: 0, y0: Math.floor(img1.height * 0.40), x1: img1.width, y1: img1.height };
	const vegSsim = computeSSIM(img1, img2, vegRegion);

	const t1 = snap1.tel || {};
	const t2 = snap2.tel || {};
	const failures = [];

	if (t1.curtain !== 1) failures.push(`Frame-1 curtain_lifted expected 1, got ${t1.curtain}`);
	if (!snap1.statusHidden) failures.push(`#seven-shader-status still visible on Frame 1 ("${snap1.statusText}")`);
	if (!(t1.terr > 0)) failures.push(`Frame-1 terrain_chunks expected > 0, got ${t1.terr}`);
	if (!(t1.m3d > 0)) failures.push(`Frame-1 mesh3d_instances expected > 0, got ${t1.m3d}`);
	if (!(t1.imp > 0)) failures.push(`Frame-1 impostor_instances expected > 0, got ${t1.imp}`);
	if (!(t1.grass > 0)) failures.push(`Frame-1 grass_chunks expected > 0, got ${t1.grass}`);
	if (fullSsim.ssim < 0.99) {
		failures.push(
			`Frame-1 vs t=2s SSIM ${(fullSsim.ssim * 100).toFixed(2)}% < 99.00% ` +
			`(veg-band SSIM ${(vegSsim.ssim * 100).toFixed(2)}%, meanAbsDiff=${fullSsim.meanAbsDiff.toFixed(2)})`
		);
	}
	if (mon.httpFailures.length > 0) {
		failures.push(`HTTP >= 400 responses (${mon.httpFailures.length}): ${JSON.stringify(mon.httpFailures.slice(0, 5))}`);
	}
	if (plantSpecies.length < 31) {
		failures.push(`Expected >= 31 baked plant species in htdocs/nd/art/plant, found ${plantSpecies.length}`);
	}
	if (icon404s.length > 0) {
		failures.push(`Plant icon HTTP failures (${icon404s.length}): ${JSON.stringify(icon404s.slice(0, 5))}`);
	}
	if (mon.pageErrors.length > 0) {
		failures.push(`Page errors (${mon.pageErrors.length}): ${mon.pageErrors.slice(0, 3).join(' | ')}`);
	}
	if (mon.consoleErrors.length > 0) {
		failures.push(`Console errors (${mon.consoleErrors.length}): ${mon.consoleErrors.slice(0, 3).join(' | ')}`);
	}
	if (mon.webglWarnings.length > 0) {
		failures.push(`WebGL warnings (${mon.webglWarnings.length}): ${mon.webglWarnings.slice(0, 3).join(' | ')}`);
	}

	return {
		pass: failures.length === 0,
		failures,
		navToCurtainMs,
		bootMs: t1.boot_ms ?? -1,
		frame1: t1,
		frame2s: t2,
		fullSsim,
		vegSsim,
		plantIconCount: plantSpecies.length,
		http404Count: mon.httpFailures.length + icon404s.length,
		errorCount: mon.pageErrors.length + mon.consoleErrors.length + mon.webglWarnings.length,
	};
}

/* ---------- Gate 2: Multi-Altitude LOD Seam Suite ---------- */

const VIEWPOINTS = [
	{
		id: '01_default',
		label: 'Ground default',
		query: 'stage=seven&telemetry=1&zoom=1.0&pitch=35&yaw=0&freeze_time=0',
		checkLodBands: false,
	},
	{
		id: '02_low_oblique',
		label: 'Low oblique (LOD 0 -> LOD 1)',
		query: 'stage=seven&telemetry=1&zoom=0.075&pitch=26&yaw=25&freeze_time=0',
		checkLodBands: true,
	},
	{
		id: '03_mid_oblique',
		label: 'Mid oblique (LOD 1 -> LOD 2 impostors)',
		query: 'stage=seven&telemetry=1&zoom=0.026&pitch=20&yaw=0&freeze_time=0',
		checkLodBands: true,
	},
	{
		id: '04_high_altitude',
		label: 'High altitude forest & terrain',
		query: 'stage=seven&telemetry=1&zoom=0.008&pitch=30&yaw=0&freeze_time=0',
		checkLodBands: false,
	},
	{
		id: '05_shoreline',
		label: 'Shoreline & distant biome transition',
		query: 'stage=seven&telemetry=1&zoom=0.015&pitch=22&yaw=-110&freeze_time=0',
		checkLodBands: false,
	},
	{
		id: '06_sunset_backlight',
		label: 'Sunset backlight foliage & sky',
		query: 'stage=seven&telemetry=1&zoom=0.085&pitch=12&yaw=-95&freeze_time=155',
		checkLodBands: false,
	},
];

async function runGate2Viewpoints(context, baseUrl, outDir, gpuMode) {
	const results = [];
	const failures = [];

	for (const vp of VIEWPOINTS) {
		const page = await context.newPage();
		const mon = attachMonitors(page);

		await page.goto(`${baseUrl}/nd?${vp.query}`, { waitUntil: 'domcontentloaded' });
		await waitForCurtainLift(page, gpuMode === 'hardware' ? 15000 : 30000);
		const tel = await waitForSettledScene(page, gpuMode === 'hardware' ? 4000 : 8000, false);
		const pngBuf = await captureCanvasPng(page, path.join(outDir, `${vp.id}.png`));
		await page.close();

		const img = decodePng(pngBuf);
		const entropy = analyzeFrameEntropy(img);
		const lodBands = vp.checkLodBands ? analyzeLodBandContinuity(img) : null;

		const vpFailures = [];
		if (mon.httpFailures.length > 0) {
			vpFailures.push(`${vp.id}: ${mon.httpFailures.length} HTTP >= 400 responses`);
		}
		if (mon.pageErrors.length > 0 || mon.consoleErrors.length > 0 || mon.webglWarnings.length > 0) {
			vpFailures.push(`${vp.id}: runtime/WebGL errors (${mon.pageErrors.length}/${mon.consoleErrors.length}/${mon.webglWarnings.length})`);
		}
		if (entropy.stdLum < 8.0 || entropy.nonBlackPct < 75.0) {
			vpFailures.push(`${vp.id}: blank/degenerate frame (stdLum=${entropy.stdLum.toFixed(1)}, nonBlack=${entropy.nonBlackPct.toFixed(1)}%)`);
		}
		if (lodBands) {
			/* Catch jarring brightness/shading cliff (> 75 RGB Euclidean delta or > 48 luminance cliff) */
			if (lodBands.delta01 > 75.0 || lodBands.lumDelta01 > 48.0) {
				vpFailures.push(`${vp.id}: LOD 0->1 color cliff (dRGB=${lodBands.delta01.toFixed(1)}, dLum=${lodBands.lumDelta01.toFixed(1)})`);
			}
			if (lodBands.delta12 > 75.0 || lodBands.lumDelta12 > 48.0) {
				vpFailures.push(`${vp.id}: LOD 1->2 impostor color cliff (dRGB=${lodBands.delta12.toFixed(1)}, dLum=${lodBands.lumDelta12.toFixed(1)})`);
			}
		}

		failures.push(...vpFailures);
		results.push({
			id: vp.id,
			label: vp.label,
			pass: vpFailures.length === 0,
			tel,
			entropy,
			lodBands,
		});
	}

	return { pass: failures.length === 0, failures, results };
}

/* ---------- Gate 3: Performance & Draw-Call Budgets ---------- */

async function runGate3PerfBudgets(context, baseUrl, gpuMode, gate1) {
	const page = await context.newPage();
	const mon = attachMonitors(page);

	/* Live steady-state run (unfrozen wind) on default view */
	await page.goto(`${baseUrl}/nd?stage=seven&telemetry=1&zoom=1.0&pitch=35&yaw=0`, {
		waitUntil: 'domcontentloaded',
	});
	await waitForCurtainLift(page, gpuMode === 'hardware' ? 15000 : 30000);
	await waitForSettledScene(page, gpuMode === 'hardware' ? 12000 : 20000, true);

	/* Sample ~60 rAF ticks (~1s) and deduplicated live telemetry frames */
	const samples = await page.evaluate(async () => {
		const stage = document.getElementById('game-stage');
		const frameMsList = [];
		const rafDeltaList = [];
		let maxVegPasses = 0;
		let maxImpDraws = 0;
		let maxM3dDraws = 0;
		let maxGrassDraws = 0;
		let lastTel = null;
		let lastFrameSeen = -1;

		let prev = performance.now();
		for (let i = 0; i < 60; i++) {
			await new Promise((r) => requestAnimationFrame(r));
			const now = performance.now();
			rafDeltaList.push(now - prev);
			prev = now;
			const raw = stage ? stage.getAttribute('data-seven-tel') : null;
			if (raw) {
				try {
					const t = JSON.parse(raw);
					lastTel = t;
					if (t.frame !== lastFrameSeen) {
						lastFrameSeen = t.frame;
						if (t.frame_ms > 0) frameMsList.push(t.frame_ms);
					}
					if (t.veg_passes > maxVegPasses) maxVegPasses = t.veg_passes;
					if (t.imp_draws > maxImpDraws) maxImpDraws = t.imp_draws;
					if (t.m3d_draws > maxM3dDraws) maxM3dDraws = t.m3d_draws;
					if (t.grass_draws > maxGrassDraws) maxGrassDraws = t.grass_draws;
				} catch (_) {}
			}
		}
		if (frameMsList.length === 0 && lastTel && lastTel.frame_ms > 0) {
			frameMsList.push(lastTel.frame_ms);
		}
		return { frameMsList, rafDeltaList, maxVegPasses, maxImpDraws, maxM3dDraws, maxGrassDraws, lastTel };
	});
	await page.close();

	const median = (arr) => {
		if (!arr.length) return 0;
		const s = [...arr].sort((a, b) => a - b);
		return s[Math.floor(s.length / 2)];
	};

	const medianFrameMs = median(samples.frameMsList);
	const medianRafMs = median(samples.rafDeltaList);
	const coldBootMs = gate1.bootMs > 0 ? gate1.bootMs : gate1.navToCurtainMs;

	const frameBudgetMs = gpuMode === 'hardware' ? 16.6 : 120.0;
	const bootBudgetMs = gpuMode === 'hardware' ? 1500.0 : 8000.0;

	const failures = [];
	if (samples.maxVegPasses > 6) {
		failures.push(`veg_passes ${samples.maxVegPasses} > budget 6`);
	}
	if (samples.maxImpDraws > 2) {
		failures.push(`impostor_draws ${samples.maxImpDraws} > budget 2`);
	}
	if (coldBootMs > bootBudgetMs) {
		failures.push(`cold boot ${coldBootMs.toFixed(1)} ms > ${gpuMode} budget ${bootBudgetMs} ms`);
	}
	if (medianFrameMs > frameBudgetMs) {
		failures.push(`steady CPU+GL submit frame_ms ${medianFrameMs.toFixed(2)} ms > ${gpuMode} budget ${frameBudgetMs} ms`);
	}
	if (mon.pageErrors.length > 0 || mon.consoleErrors.length > 0) {
		failures.push(`Perf run console/page errors: ${mon.consoleErrors.concat(mon.pageErrors).slice(0, 3).join(' | ')}`);
	}

	return {
		pass: failures.length === 0,
		failures,
		gpuMode,
		coldBootMs,
		bootBudgetMs,
		medianFrameMs,
		medianRafMs,
		frameBudgetMs,
		maxVegPasses: samples.maxVegPasses,
		maxImpDraws: samples.maxImpDraws,
		maxM3dDraws: samples.maxM3dDraws,
		maxGrassDraws: samples.maxGrassDraws,
		lastTel: samples.lastTel,
	};
}

async function warmupGpuShaderCache(context, baseUrl, gpuMode) {
	const page = await context.newPage();
	const t0 = Date.now();
	await page.goto(`${baseUrl}/nd?stage=seven&telemetry=1&freeze_time=0`, { waitUntil: 'domcontentloaded' });
	await waitForCurtainLift(page, gpuMode === 'hardware' ? 20000 : 35000);
	const snap = await readTelemetry(page);
	const wallMs = Date.now() - t0;
	await page.close();
	/* Allow warmup Web Workers and Chromium's disk shader cache writer to quiesce */
	await new Promise((r) => setTimeout(r, 400));
	return {
		bootMs: snap.tel?.boot_ms ?? wallMs,
		wallMs,
	};
}

/* ---------- Main Runner ---------- */

async function main() {
	const opts = parseArgs(process.argv);
	const ownOutDir = !opts.out;
	const outDir = opts.out || fs.mkdtempSync(path.join(os.tmpdir(), 'nd-seven-reg-out-'));
	fs.mkdirSync(outDir, { recursive: true });

	let server = null;
	let context = null;
	let profileDir = null;
	const cleanup = async () => {
		if (context) {
			await context.close().catch(() => {});
			context = null;
		}
		if (profileDir) {
			fs.rmSync(profileDir, { recursive: true, force: true });
			profileDir = null;
		}
		if (server) {
			await server.stop().catch(() => {});
			server = null;
		}
		if (ownOutDir && !opts.keep) {
			fs.rmSync(outDir, { recursive: true, force: true });
		}
	};

	process.on('SIGINT', async () => { await cleanup(); process.exit(130); });
	process.on('SIGTERM', async () => { await cleanup(); process.exit(143); });

	try {
		const baseUrl = opts.url || (server = await startIsolatedServer()).baseUrl;
		const gl = await launchWebGLBrowser(opts.software, opts.viewport);
		context = gl.context;
		profileDir = gl.profileDir;

		console.log('=== NeverDark Seven Hardware WebGL2 Regression Gate ===');
		console.log(`Server:   ${baseUrl}${server ? ' (isolated ephemeral axil)' : ' (external)'}`);
		console.log(`WebGL2:   mode=${gl.gpuMode} parallelShader=${gl.parallelShader}`);
		console.log(`Renderer: ${gl.renderer}`);
		console.log(`OutDir:   ${outDir}`);

		/* Populate Chromium's ephemeral profile GPU shader cache (unless --cold) so Gate 1/3
		 * measure a real fresh-tab WASM/worker/impostor-bake boot without empty-profile Mesa JIT. */
		let driverWarmup = null;
		if (!opts.cold) {
			driverWarmup = await warmupGpuShaderCache(context, baseUrl, gl.gpuMode);
			console.log(`Warmup:   empty-profile driver shader compile=${driverWarmup.bootMs.toFixed(1)}ms (wall=${driverWarmup.wallMs}ms)`);
		}

		/* Gate 1 */
		console.log('\n[Gate 1] Frame-1 Boot Completeness & Zero Pop-In...');
		const g1 = await runGate1BootCompleteness(context, baseUrl, outDir, gl.gpuMode);
		console.log(
			`  boot_ms=${g1.bootMs.toFixed(1)}ms (nav->curtain=${g1.navToCurtainMs}ms) ` +
			`curtain=${g1.frame1.curtain} terr=${g1.frame1.terr} m3d=${g1.frame1.m3d} ` +
			`imp=${g1.frame1.imp} grass=${g1.frame1.grass} passes=${g1.frame1.veg_passes} imp_draws=${g1.frame1.imp_draws}`
		);
		console.log(
			`  SSIM(frame1 vs t=2s)=${(g1.fullSsim.ssim * 100).toFixed(3)}% ` +
			`(veg-band=${(g1.vegSsim.ssim * 100).toFixed(3)}%, meanAbsDiff=${g1.fullSsim.meanAbsDiff.toFixed(2)}) ` +
			`icons=${g1.plantIconCount} 404s=${g1.http404Count} errs=${g1.errorCount}`
		);
		console.log(`  Gate 1: ${g1.pass ? 'PASS' : 'FAIL'}`);
		for (const f of g1.failures) console.error(`    FAIL: ${f}`);

		/* Gate 2 */
		console.log('\n[Gate 2] Multi-Altitude LOD Seam Suite (6 viewpoints)...');
		const g2 = await runGate2Viewpoints(context, baseUrl, outDir, gl.gpuMode);
		for (const r of g2.results) {
			const bandStr = r.lodBands
				? ` lod0->1_dRGB=${r.lodBands.delta01.toFixed(1)} lod1->2_dRGB=${r.lodBands.delta12.toFixed(1)}`
				: '';
			console.log(
				`  ${r.id.padEnd(20)} ${r.pass ? 'PASS' : 'FAIL'} ` +
				`terr=${r.tel?.terr ?? 0} m3d=${r.tel?.m3d ?? 0} imp=${r.tel?.imp ?? 0} ` +
				`grass=${r.tel?.grass ?? 0} stdLum=${r.entropy.stdLum.toFixed(1)}${bandStr}`
			);
		}
		console.log(`  Gate 2: ${g2.pass ? 'PASS' : 'FAIL'}`);
		for (const f of g2.failures) console.error(`    FAIL: ${f}`);

		/* Gate 3 */
		console.log('\n[Gate 3] Performance & Draw-Call Budgets...');
		const g3 = await runGate3PerfBudgets(context, baseUrl, gl.gpuMode, g1);
		console.log(
			`  boot=${g3.coldBootMs.toFixed(1)}ms (budget <${g3.bootBudgetMs}ms) ` +
			`median_frame=${g3.medianFrameMs.toFixed(2)}ms (budget <${g3.frameBudgetMs}ms) ` +
			`median_raf=${g3.medianRafMs.toFixed(2)}ms`
		);
		console.log(
			`  veg_passes=${g3.maxVegPasses}/6 imp_draws=${g3.maxImpDraws}/2 ` +
			`m3d_draws=${g3.maxM3dDraws} grass_draws=${g3.maxGrassDraws}`
		);
		console.log(`  Gate 3: ${g3.pass ? 'PASS' : 'FAIL'}`);
		for (const f of g3.failures) console.error(`    FAIL: ${f}`);

		const report = {
			timestamp: new Date().toISOString(),
			webgl: {
				gpuMode: gl.gpuMode,
				vendor: gl.vendor,
				renderer: gl.renderer,
				parallelShader: gl.parallelShader,
			},
			driverWarmup,
			gate1: g1,
			gate2: g2,
			gate3: g3,
			overallPass: g1.pass && g2.pass && g3.pass,
		};

		if (opts.out || opts.keep) {
			fs.writeFileSync(path.join(outDir, 'report.json'), JSON.stringify(report, null, 2));
		}

		console.log(`\n=== OVERALL: ${report.overallPass ? 'ALL GATES PASS' : 'FAILED'} ===`);
		await cleanup();
		process.exit(report.overallPass ? 0 : 1);
	} catch (err) {
		console.error(`FATAL: ${err?.stack || err}`);
		await cleanup();
		process.exit(1);
	}
}

main();

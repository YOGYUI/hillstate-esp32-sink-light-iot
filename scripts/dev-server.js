#!/usr/bin/env node
/**
 * ESP32 웹서버 개발용 모의 서버
 * 실행: node scripts/dev-server.js
 * 접속: http://localhost:3000
 */

const http = require('http');
const fs = require('fs');
const path = require('path');

const PORT = 3000;
const WEB_DIR = path.join(__dirname, '..', 'web');

// ── 모의 상태 ──────────────────────────────────────────────
let lightState = 0;

const MOCK_APS = [
    { ssid: 'HomeNetwork',      rssi: -48, authmode: 3 },
    { ssid: 'NeighborWifi',     rssi: -67, authmode: 3 },
    { ssid: 'GuestNetwork',     rssi: -72, authmode: 0 },
    { ssid: 'iPhone of Dennis', rssi: -78, authmode: 4 },
    { ssid: 'CafeWifi_Free',    rssi: -84, authmode: 0 },
];

// MOCK_AP_MODE=1 환경변수로 AP 모드 시뮬레이션 가능
const AP_MODE = process.env.MOCK_AP_MODE === '1';

let wifiStatus = {
    connected: true,
    ssid: 'HomeNetwork',
    rssi: -48,
    ip: '192.168.1.150',
};
let mqttConfig = {
    pin_state:          22,
    pin_ctrl:           23,
    toggle_interval_ms: 200,
    broker_uri: 'mqtt://127.0.0.1',
    port: 1883,
    username: 'username',
    client_id: 'esp32-sink-light-dev',
    pub_topic: 'home/hillstate/sinklight/state',
    sub_topic: 'home/hillstate/sinklight/command',
};

// ── 유틸 ───────────────────────────────────────────────────
const sleep = ms => new Promise(r => setTimeout(r, ms));

const MIME = {
    '.html': 'text/html; charset=utf-8',
    '.css':  'text/css',
    '.js':   'application/javascript',
    '.svg':  'image/svg+xml',
    '.ico':  'image/x-icon',
};

function json(res, data, status = 200) {
    const body = JSON.stringify(data);
    res.writeHead(status, { 'Content-Type': 'application/json' });
    res.end(body);
}

function readBody(req) {
    return new Promise((resolve, reject) => {
        let data = '';
        req.on('data', chunk => (data += chunk));
        req.on('end', () => {
            try { resolve(JSON.parse(data || '{}')); }
            catch { reject(new Error('Invalid JSON')); }
        });
        req.on('error', reject);
    });
}

function serveStatic(res, filePath) {
    const ext = path.extname(filePath);
    fs.readFile(filePath, (err, data) => {
        if (err) {
            res.writeHead(404);
            res.end('Not found');
            return;
        }
        res.writeHead(200, { 'Content-Type': MIME[ext] || 'text/plain' });
        res.end(data);
    });
}

// ── 제어 명령 시뮬레이션 (하드웨어 토글 딜레이 흉내) ───────
function simulateControl(targetState) {
    console.log(`[CTRL] command received: state → ${targetState}`);
    return new Promise(resolve => {
        setTimeout(() => {
            lightState = targetState;
            console.log(`[CTRL] state changed: ${lightState}`);
            resolve();
        }, 300);
    });
}

// ── 라우터 ─────────────────────────────────────────────────
async function router(req, res) {
    const url = new URL(req.url, `http://localhost:${PORT}`);
    const pathname = url.pathname;
    const method = req.method;

    // 정적 파일
    if (method === 'GET' && !pathname.startsWith('/api/')) {
        const target = pathname === '/' ? '/index.html' : pathname;
        return serveStatic(res, path.join(WEB_DIR, target));
    }

    // API: GET /api/state
    if (method === 'GET' && pathname === '/api/state') {
        return json(res, { state: lightState });
    }

    // API: POST /api/control
    if (method === 'POST' && pathname === '/api/control') {
        try {
            const body = await readBody(req);
            if (typeof body.state !== 'number') {
                return json(res, { error: 'Missing state' }, 400);
            }
            simulateControl(body.state);   // 비동기로 상태 전환
            return json(res, { ok: true });
        } catch {
            return json(res, { error: 'Invalid JSON' }, 400);
        }
    }

    // API: GET /api/info
    if (method === 'GET' && pathname === '/api/info') {
        return json(res, {
            ip:       '127.0.0.1',
            mac:      'DE:AD:BE:EF:00:01',
            firmware: '1.0.0',
            device:   'ESP32 Sink Light (Mock)',
        });
    }

    // API: GET /api/config
    if (method === 'GET' && pathname === '/api/config') {
        return json(res, mqttConfig);
    }

    // API: POST /api/config
    if (method === 'POST' && pathname === '/api/config') {
        try {
            const body = await readBody(req);
            mqttConfig = { ...mqttConfig, ...body };
            delete mqttConfig.password;
            console.log('[CFG] config updated:', mqttConfig);
            console.log('[CFG] (실제 기기라면 여기서 재시작됩니다)');
            return json(res, { ok: true, restart: true });
        } catch {
            return json(res, { error: 'Invalid JSON' }, 400);
        }
    }

    // API: GET /api/mqtt/status
    if (method === 'GET' && pathname === '/api/mqtt/status') {
        return json(res, {
            connected: !AP_MODE,
            broker_uri: mqttConfig.broker_uri,
            pub_topic: mqttConfig.pub_topic,
            sub_topic: mqttConfig.sub_topic,
        });
    }

    // API: POST /api/reboot
    if (method === 'POST' && pathname === '/api/reboot') {
        console.log('[SYS] 재시작 요청 수신 (모의 서버: 실제 재시작 안 함)');
        return json(res, { ok: true });
    }

    // API: GET /api/wifi/status
    if (method === 'GET' && pathname === '/api/wifi/status') {
        if (AP_MODE) {
            return json(res, {
                mode: 'ap',
                connected: false,
                ap_ssid: 'SinkLight-A1B2',
                ip: '192.168.4.1',
            });
        }
        return json(res, { mode: 'sta', ...wifiStatus });
    }

    // API: GET /api/wifi/scan  (2초 딜레이로 실제 스캔 흉내)
    if (method === 'GET' && pathname === '/api/wifi/scan') {
        await sleep(2000);
        return json(res, { aps: MOCK_APS });
    }

    // API: POST /api/wifi/connect
    if (method === 'POST' && pathname === '/api/wifi/connect') {
        try {
            const body = await readBody(req);
            if (!body.ssid) return json(res, { error: 'Missing ssid' }, 400);
            console.log(`[WIFI] connect → ssid="${body.ssid}" (재시작 후 적용)`);
            wifiStatus = { ...wifiStatus, ssid: body.ssid };
            return json(res, { ok: true, restart: true });
        } catch {
            return json(res, { error: 'Invalid JSON' }, 400);
        }
    }

    res.writeHead(404);
    res.end('Not found');
}

// ── 서버 시작 ───────────────────────────────────────────────
const server = http.createServer(async (req, res) => {
    try {
        await router(req, res);
    } catch (err) {
        console.error('[ERR]', err);
        if (!res.headersSent) {
            res.writeHead(500);
            res.end('Internal error');
        }
    }
});

server.listen(PORT, () => {
    console.log(`ESP32 mock server running at http://localhost:${PORT}`);
    console.log(`Web files: ${WEB_DIR}`);
    console.log(`WiFi mode: ${AP_MODE ? 'AP (MOCK_AP_MODE=1)' : 'STA (connected)'}`);
    console.log('Press Ctrl+C to stop.\n');
});

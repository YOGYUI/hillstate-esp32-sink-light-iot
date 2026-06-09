let currentState = -1;

async function fetchState() {
    try {
        const res = await fetch('/api/state');
        if (!res.ok) throw new Error();
        const data = await res.json();
        updateStateUI(data.state);
        setOnline(true);
    } catch {
        setOnline(false);
    }
}

function setOnline(online) {
    const badge = document.getElementById('conn-status');
    const btn = document.getElementById('btn-toggle');
    if (online) {
        badge.textContent = '온라인';
        badge.className = 'status-badge online';
        btn.disabled = false;
    } else {
        badge.textContent = '오프라인';
        badge.className = 'status-badge';
        btn.disabled = true;
    }
}

function updateStateUI(state) {
    currentState = state;
    const indicator = document.getElementById('indicator');
    const text = document.getElementById('state-text');
    if (state === 1) {
        indicator.className = 'indicator on';
        text.textContent = '켜짐';
    } else {
        indicator.className = 'indicator';
        text.textContent = '꺼짐';
    }
}

async function toggleLight() {
    if (currentState === -1) return;
    const btn = document.getElementById('btn-toggle');
    btn.disabled = true;

    const target = currentState === 1 ? 0 : 1;
    try {
        await fetch('/api/control', {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify({ state: target }),
        });
        // Poll until state matches or timeout (3s)
        for (let i = 0; i < 6; i++) {
            await sleep(500);
            await fetchState();
            if (currentState === target) break;
        }
    } catch (e) {
        console.error('Control failed:', e);
    }
    btn.disabled = false;
}

// ── WiFi ──────────────────────────────────────────────────────

const AUTH_OPEN = 0;

function rssiToBars(rssi) {
    if (rssi >= -50) return { bars: '▂▄▆█', cls: '' };
    if (rssi >= -65) return { bars: '▂▄▆·', cls: '' };
    if (rssi >= -75) return { bars: '▂▄··', cls: 'weak' };
    return { bars: '▂···', cls: 'poor' };
}

function authmodeLabel(mode) {
    const m = { 0: '', 1: 'WEP', 2: 'WPA', 3: 'WPA2', 4: 'WPA/WPA2', 5: 'Enterprise', 6: 'WPA3', 7: 'WPA2/WPA3' };
    return m[mode] ?? '';
}

function escHtml(s) {
    return s.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
}

async function loadWifiStatus() {
    try {
        const res = await fetch('/api/wifi/status');
        const d = await res.json();
        const stateEl = document.getElementById('wifi-state');

        if (d.mode === 'ap') {
            stateEl.textContent = 'AP 모드 (미연결)';
            stateEl.className = 'wifi-mode-ap';
            document.getElementById('wifi-ssid-cur').textContent = d.ap_ssid + ' (이 장치의 AP)';
            document.getElementById('wifi-rssi-cur').textContent = '-';
            showApBanner(d.ap_ssid, d.ip);
        } else {
            stateEl.textContent = d.connected ? '연결됨' : '연결 안됨';
            stateEl.className = '';
            document.getElementById('wifi-ssid-cur').textContent = d.ssid || '-';
            if (d.connected && d.rssi) {
                const { bars } = rssiToBars(d.rssi);
                document.getElementById('wifi-rssi-cur').textContent = `${d.rssi} dBm  ${bars}`;
            } else {
                document.getElementById('wifi-rssi-cur').textContent = '-';
            }
            hideApBanner();
        }
    } catch { /* ignore */ }
}

function showApBanner(apSsid, apIp) {
    const banner = document.getElementById('ap-banner');
    banner.classList.remove('hidden');
    document.getElementById('ap-banner-detail').textContent =
        `AP: ${apSsid}  |  IP: ${apIp}`;
}

function hideApBanner() {
    document.getElementById('ap-banner').classList.add('hidden');
}

async function scanWifi() {
    const btn = document.getElementById('btn-scan');
    const list = document.getElementById('scan-list');

    btn.textContent = '검색 중...';
    btn.disabled = true;
    list.className = 'scan-list visible';
    list.innerHTML = '<div class="scan-msg">스캔 중... (약 2~3초)</div>';

    try {
        const res = await fetch('/api/wifi/scan');
        const d = await res.json();

        list.innerHTML = '';
        if (!d.aps || d.aps.length === 0) {
            list.innerHTML = '<div class="scan-msg">검색된 AP 없음</div>';
        } else {
            d.aps.forEach(ap => {
                const { bars, cls } = rssiToBars(ap.rssi);
                const lock = ap.authmode !== AUTH_OPEN ? ' 🔒' : '';
                const auth = authmodeLabel(ap.authmode);
                const item = document.createElement('div');
                item.className = 'ap-item';
                item.innerHTML =
                    `<span class="ap-signal ${cls}">${bars}</span>` +
                    `<span class="ap-ssid">${escHtml(ap.ssid)}</span>` +
                    `<span class="ap-meta">${ap.rssi} dBm${lock}${auth ? ' · ' + auth : ''}</span>`;
                item.addEventListener('click', () => selectAP(ap.ssid, ap.authmode, item));
                list.appendChild(item);
            });
        }
    } catch {
        list.innerHTML = '<div class="scan-msg">스캔 실패</div>';
    }

    btn.textContent = 'AP 검색';
    btn.disabled = false;
}

function selectAP(ssid, authmode, el) {
    document.querySelectorAll('.ap-item').forEach(i => i.classList.remove('selected'));
    el.classList.add('selected');
    document.getElementById('wifi-ssid-input').value = ssid;
    const passGroup = document.getElementById('wifi-pass-group');
    if (authmode === AUTH_OPEN) {
        passGroup.style.display = 'none';
        document.getElementById('wifi-pass-input').value = '';
    } else {
        passGroup.style.display = 'block';
        document.getElementById('wifi-pass-input').focus();
    }
}

async function connectWifi() {
    const ssid = document.getElementById('wifi-ssid-input').value.trim();
    if (!ssid) { alert('SSID를 입력하세요.'); return; }

    const btn = document.getElementById('btn-wifi-connect');
    btn.textContent = '연결 중...';
    btn.disabled = true;

    try {
        const res = await fetch('/api/wifi/connect', {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify({
                ssid,
                password: document.getElementById('wifi-pass-input').value,
            }),
        });
        const d = await res.json();
        if (d.ok) btn.textContent = '재시작 중...';
    } catch {
        btn.textContent = '연결 후 재시작';
        btn.disabled = false;
    }
}

// ── 디바이스 정보 ─────────────────────────────────────────────

async function loadDeviceInfo() {
    try {
        const res = await fetch('/api/info');
        const d = await res.json();
        document.getElementById('info-ip').textContent = d.ip || '-';
        document.getElementById('info-mac').textContent = d.mac || '-';
        document.getElementById('info-fw').textContent = d.firmware || '-';
        document.getElementById('info-dev').textContent = d.device || '-';
    } catch { /* ignore */ }
}

async function loadConfig() {
    try {
        const res = await fetch('/api/config');
        const d = await res.json();
        document.getElementById('cfg-pin-state').value = d.pin_state ?? '';
        document.getElementById('cfg-pin-ctrl').value  = d.pin_ctrl  ?? '';
        document.getElementById('cfg-uri').value       = d.broker_uri || '';
        document.getElementById('cfg-port').value      = d.port || '';
        document.getElementById('cfg-user').value      = d.username || '';
        document.getElementById('cfg-cid').value       = d.client_id || '';
        document.getElementById('cfg-pub-topic').value = d.pub_topic || '';
        document.getElementById('cfg-sub-topic').value = d.sub_topic || '';
    } catch { /* ignore */ }
}

async function saveConfig(event) {
    event.preventDefault();
    const btn = document.getElementById('btn-save');
    btn.textContent = '저장 중...';
    btn.disabled = true;

    const payload = {
        pin_state: parseInt(document.getElementById('cfg-pin-state').value),
        pin_ctrl:  parseInt(document.getElementById('cfg-pin-ctrl').value),
        broker_uri: document.getElementById('cfg-uri').value.trim(),
        port: parseInt(document.getElementById('cfg-port').value) || 1883,
        username: document.getElementById('cfg-user').value.trim(),
        password: document.getElementById('cfg-pass').value,
        client_id: document.getElementById('cfg-cid').value.trim(),
        pub_topic: document.getElementById('cfg-pub-topic').value.trim(),
        sub_topic: document.getElementById('cfg-sub-topic').value.trim(),
    };

    try {
        const res = await fetch('/api/config', {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify(payload),
        });
        const d = await res.json();
        if (d.ok) {
            btn.textContent = '저장됨 — 재시작 중...';
        }
    } catch {
        btn.textContent = '저장 후 재시작';
        btn.disabled = false;
    }
}

function sleep(ms) {
    return new Promise(resolve => setTimeout(resolve, ms));
}

// Init
loadWifiStatus();
loadDeviceInfo();
loadConfig();
fetchState();
setInterval(fetchState, 3000);

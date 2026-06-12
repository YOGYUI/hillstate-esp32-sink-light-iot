// ── 탭 ───────────────────────────────────────────────────────

function switchTab(tabId) {
    document.querySelectorAll('.tab-btn').forEach(btn =>
        btn.classList.toggle('active', btn.dataset.tab === tabId));
    document.querySelectorAll('.tab-content').forEach(el =>
        el.classList.toggle('active', el.id === tabId));
}

// ── 조명 제어 ─────────────────────────────────────────────────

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
    const btn   = document.getElementById('btn-toggle');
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
    const text      = document.getElementById('state-text');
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

// ── 재시작 공통 헬퍼 ─────────────────────────────────────────

// 디바이스 재시작 후 서버가 응답을 재개할 때까지 폴링, 완료되면 자동 새로고침
async function waitAndReload(btn, initialDelay = 1500, pollInterval = 1500, timeout = 30000) {
    btn.textContent = '재시작 중...';
    btn.disabled = true;

    // 디바이스가 재시작 시퀀스를 시작할 시간을 준다
    await sleep(initialDelay);

    const deadline = Date.now() + timeout;
    let elapsed = 0;

    while (Date.now() < deadline) {
        btn.textContent = `연결 대기 중... (${elapsed}초)`;
        try {
            const controller = new AbortController();
            const tid = setTimeout(() => controller.abort(), 2000);
            const res = await fetch('/api/state', { signal: controller.signal });
            clearTimeout(tid);
            if (res.ok) {
                btn.textContent = '연결됨! 새로고침 중...';
                await sleep(500);
                window.location.reload();
                return;
            }
        } catch { /* 재시작 중 — 계속 대기 */ }
        await sleep(pollInterval);
        elapsed = Math.round((Date.now() - (deadline - timeout)) / 1000);
    }

    // 타임아웃: 수동 새로고침으로 전환
    btn.textContent = '연결 시간 초과 — 클릭하여 새로고침';
    btn.disabled = false;
    btn.onclick = () => window.location.reload();
}

// ── 디바이스 재시작 ───────────────────────────────────────────

async function rebootDevice() {
    if (!confirm('디바이스를 재시작하시겠습니까?')) return;
    const btn = document.getElementById('btn-reboot');
    btn.disabled = true;
    try {
        await fetch('/api/reboot', { method: 'POST' });
    } catch { /* 재시작으로 인한 연결 끊김은 정상 */ }
    waitAndReload(btn);
}

// ── 디바이스 정보 ─────────────────────────────────────────────

async function loadDeviceInfo() {
    try {
        const res = await fetch('/api/info');
        const d = await res.json();
        document.getElementById('info-ip').textContent  = d.ip       || '-';
        document.getElementById('info-mac').textContent = d.mac      || '-';
        document.getElementById('info-fw').textContent  = d.firmware || '-';
        document.getElementById('info-dev').textContent = d.device   || '-';
    } catch { /* ignore */ }
}

// ── MQTT 상태 ─────────────────────────────────────────────────

async function loadMqttStatus() {
    try {
        const res = await fetch('/api/mqtt/status');
        const d = await res.json();

        // 상태/제어 탭 — 디바이스 정보 카드 내 표시
        const stateEl    = document.getElementById('info-mqtt-state');
        const brokerRow  = document.getElementById('info-mqtt-broker-row');
        // MQTT 탭 — 연결 상태 카드 표시
        const badgeEl    = document.getElementById('mqtt-conn-badge');
        const connBrokerRow = document.getElementById('mqtt-conn-broker-row');

        if (d.connected) {
            stateEl.textContent  = '연결됨';
            stateEl.className    = 'mqtt-state connected';
            badgeEl.textContent  = '연결됨';
            badgeEl.className    = 'mqtt-state connected';
            brokerRow.style.display    = 'flex';
            connBrokerRow.style.display = 'flex';
        } else {
            stateEl.textContent  = '미연결';
            stateEl.className    = 'mqtt-state disconnected';
            badgeEl.textContent  = '미연결';
            badgeEl.className    = 'mqtt-state disconnected';
            brokerRow.style.display    = 'none';
            connBrokerRow.style.display = 'none';
        }
        document.getElementById('info-mqtt-broker').textContent = d.broker_uri || '-';
        document.getElementById('mqtt-conn-broker').textContent = d.broker_uri || '-';
    } catch { /* ignore */ }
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
    const btn  = document.getElementById('btn-scan');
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
        if (d.ok) waitAndReload(btn);
    } catch {
        btn.textContent = '연결 후 재시작';
        btn.disabled = false;
    }
}

// ── 설정 로드 / 저장 ──────────────────────────────────────────

async function loadConfig() {
    try {
        const res = await fetch('/api/config');
        const d = await res.json();
        document.getElementById('cfg-pin-state').value  = d.pin_state          ?? '';
        document.getElementById('cfg-pin-ctrl').value   = d.pin_ctrl           ?? '';
        document.getElementById('cfg-toggle-ms').value  = d.toggle_interval_ms ?? '';
        document.getElementById('cfg-uri').value        = d.broker_uri  || '';
        document.getElementById('cfg-port').value       = d.port        || '';
        document.getElementById('cfg-user').value       = d.username    || '';
        document.getElementById('cfg-cid').value        = d.client_id   || '';
        document.getElementById('cfg-pub-topic').value  = d.pub_topic   || '';
        document.getElementById('cfg-sub-topic').value  = d.sub_topic   || '';
    } catch { /* ignore */ }
}

async function saveMqttConfig(event) {
    event.preventDefault();
    const btn = document.getElementById('btn-save-mqtt');
    btn.textContent = '저장 중...';
    btn.disabled = true;

    const passVal = document.getElementById('cfg-pass').value;
    const payload = {
        broker_uri: document.getElementById('cfg-uri').value.trim(),
        port:       parseInt(document.getElementById('cfg-port').value) || 1883,
        username:   document.getElementById('cfg-user').value.trim(),
        client_id:  document.getElementById('cfg-cid').value.trim(),
        pub_topic:  document.getElementById('cfg-pub-topic').value.trim(),
        sub_topic:  document.getElementById('cfg-sub-topic').value.trim(),
        // 비밀번호 미입력 시 생략 → 기존 NVS 값 유지
        ...(passVal && { password: passVal }),
    };

    try {
        const res = await fetch('/api/config', {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify(payload),
        });
        const d = await res.json();
        if (d.ok) waitAndReload(btn);
    } catch {
        btn.textContent = '저장 후 재시작';
        btn.disabled = false;
    }
}

async function saveHardwareConfig(event) {
    event.preventDefault();
    const btn = document.getElementById('btn-save-hw');
    btn.textContent = '저장 중...';
    btn.disabled = true;

    const payload = {
        pin_state:          parseInt(document.getElementById('cfg-pin-state').value),
        pin_ctrl:           parseInt(document.getElementById('cfg-pin-ctrl').value),
        toggle_interval_ms: parseInt(document.getElementById('cfg-toggle-ms').value),
    };

    try {
        const res = await fetch('/api/config', {
            method: 'POST',
            headers: { 'Content-Type': 'application/json' },
            body: JSON.stringify(payload),
        });
        const d = await res.json();
        if (d.ok) waitAndReload(btn);
    } catch {
        btn.textContent = '저장 후 재시작';
        btn.disabled = false;
    }
}

function sleep(ms) {
    return new Promise(resolve => setTimeout(resolve, ms));
}

// ── 초기화 ────────────────────────────────────────────────────

loadWifiStatus();
loadDeviceInfo();
loadMqttStatus();
loadConfig();
fetchState();
setInterval(fetchState, 3000);
setInterval(loadMqttStatus, 5000);

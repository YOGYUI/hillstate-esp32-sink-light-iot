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
loadDeviceInfo();
loadConfig();
fetchState();
setInterval(fetchState, 3000);

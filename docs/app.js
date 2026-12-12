'use strict';
(() => {
  // Protocol contract: mirrors firmware/ir_remote/config.h (PROTO_VERSION 1).
  const SERVICE = 'e34217b6-9628-4e1f-8628-75432bd1ed25';
  const CHR_CMD = 'c6cdc29b-c6c1-4d87-a851-f03bf767bf07';
  const CHR_EVT = '625f328c-38af-4185-b255-28cd7f77bf48';
  const CHR_STA = 'f5a4da14-53a8-4b71-976d-b5926be0c320';
  const NAME = 'ESP32-IR-Remote';
  const OP = { SEND_IR: 1, MAINT_ON: 2, MAINT_OFF: 3 };
  const EV_ACCEPTED = 0, EV_DONE = 1;
  const EV_ERR = { 0x80: 'pedido inválido', 0x81: 'comando desconhecido', 0x82: 'dispositivo ocupado',
    0x83: 'não autorizado (pareie novamente)', 0x84: 'falha ao emitir IR', 0x85: 'erro na manutenção' };
  const MAINT = ['Desligada', 'Conectando ao Wi‑Fi', 'Ligada', 'Falhou'];
  const MAX_PENDING = 3, ACK_TIMEOUT = 3000, MAX_BACKOFF = 15000;

  const $ = id => document.getElementById(id);
  const cmdButtons = [...document.querySelectorAll('button[data-i]')];
  const maintButtons = [$('m-on'), $('m-off')];

  let dev = null, cmdChr = null, connected = false, connecting = false;
  let authFailed = false, delay = 1000, retryTimer = null, seq = 0, pending = 0, chain = Promise.resolve();
  const inflight = new Map(); // seq -> {button, idx, t0, timer}

  // ---------- UI ----------
  function setConn(text, cls) {
    $('conn').textContent = text;
    $('conn').className = 'status ' + (cls || '');
  }
  function setLast(text, cls) {
    $('last').textContent = text;
    $('last').className = 'status last ' + (cls || '');
  }
  function setMsg(text) {
    $('msg').textContent = text || '';
    $('msg').classList.toggle('hidden', !text);
  }
  function enableControls() {
    for (const b of [...cmdButtons, ...maintButtons]) b.disabled = !connected;
    $('connect').classList.toggle('hidden', connected);
    $('connect').disabled = !navigator.bluetooth || connecting;
  }
  function flash(btn, state, ms) {
    btn.dataset.s = state;
    clearTimeout(btn._t);
    if (ms) btn._t = setTimeout(() => delete btn.dataset.s, ms);
  }
  function setState(text, cls) {
    setConn(text, cls);
    enableControls();
  }

  function friendlyError(e) {
    const m = String((e && (e.message || e.name)) || e);
    if (e && e.name === 'NotFoundError') return null; // user closed the chooser
    if (/auth|insufficient|encrypt|pairing/i.test(m) || (e && (e.name === 'NotAllowedError' || e.name === 'NetworkError')))
      return 'Falha no pareamento ou na conexão. Confira o PIN de 6 dígitos; se a janela de pareamento fechou, pressione BOOT no dispositivo e tente de novo; ou remova o pareamento antigo nas configurações de Bluetooth do Android.';
    return 'Erro: ' + m;
  }
  const isAuthError = e => /auth|insufficient|encrypt|pairing/i.test(String(e && e.message)) ||
    (e && e.name === 'NotAllowedError');

  // ---------- status ----------
  function onStatus(dv) {
    if (dv.byteLength < 14) return;
    const state = dv.getUint8(1);
    const ip = [2, 3, 4, 5].map(i => dv.getUint8(i)).join('.');
    const secs = dv.getUint16(6, true);
    const flags = dv.getUint8(13);
    let t = 'Estado: ' + (MAINT[state] || state);
    if (state === 2) t += ' · IP ' + ip + ' · ' + Math.ceil(secs / 60) + ' min restantes';
    if (flags & 1) t += ' · Pareamento aberto';
    if (flags & 2) t += ' · OTA em andamento';
    $('mstate').textContent = t;
    const link = $('m-link');
    const show = state === 2 && ip !== '0.0.0.0';
    link.classList.toggle('hidden', !show);
    if (show) link.href = 'http://' + ip + '/';
  }

  // ---------- events ----------
  function onEvent(ev) {
    const dv = ev.target.value;
    const r = inflight.get(dv.getUint8(0));
    if (!r) return;
    const st = dv.getUint8(1);
    if (st === EV_ACCEPTED) { flash(r.button, 'accepted'); return; }
    finish(dv.getUint8(0));
    if (st === EV_DONE) {
      flash(r.button, 'sent', 700);
      setLast(r.idx === undefined ? 'Concluído' : 'Enviado (IR emitido)', 'ok');
      if (navigator.vibrate) navigator.vibrate(25);
    } else {
      flash(r.button, 'error', 1500);
      setLast('Erro: ' + (EV_ERR[st] || 'código 0x' + st.toString(16)), 'err');
    }
  }
  function finish(s) {
    const r = inflight.get(s);
    if (r) { clearTimeout(r.timer); inflight.delete(s); }
  }

  // ---------- sending ----------
  function send(button, op, arg) {
    if (!connected) return;
    if (pending >= MAX_PENDING) {
      flash(button, 'busy', 800);
      setLast('Ocupado: aguarde os comandos anteriores', 'warn');
      return;
    }
    const s = seq = (seq + 1) & 0xff;
    finish(s); // reuse of an old seq: drop its stale record
    const rec = { button, idx: op === OP.SEND_IR ? arg : undefined, t0: performance.now() };
    rec.timer = setTimeout(() => {
      if (inflight.get(s) === rec) {
        inflight.delete(s);
        flash(button, 'error', 1500);
        setLast('Sem confirmação (não reenviado)', 'warn');
      }
    }, ACK_TIMEOUT);
    inflight.set(s, rec);
    pending++;
    chain = chain.then(() => cmdChr.writeValueWithResponse(new Uint8Array([op, s, arg])))
      .catch(e => { // never retried: Power/Mute are not idempotent
        finish(s);
        flash(button, 'error', 1500);
        setLast('Falha ao enviar: ' + (e.message || e), 'err');
      })
      .finally(() => { pending--; });
  }

  // ---------- connection ----------
  async function connect(d, interactive) {
    if (connecting || connected) return;
    connecting = true;
    clearTimeout(retryTimer); retryTimer = null;
    setState(interactive ? 'Conectando' : 'Reconectando', 'warn');
    try {
      const server = await d.gatt.connect();
      const svc = await server.getPrimaryService(SERVICE);
      cmdChr = await svc.getCharacteristic(CHR_CMD);
      const evt = await svc.getCharacteristic(CHR_EVT);
      const sta = await svc.getCharacteristic(CHR_STA);
      // Chrome hands back the same objects on reconnect: attach listeners once.
      if (!evt._bound) { evt._bound = true; evt.addEventListener('characteristicvaluechanged', onEvent); }
      if (!sta._bound) { sta._bound = true; sta.addEventListener('characteristicvaluechanged', e => onStatus(e.target.value)); }
      setConn('Pareando', 'warn');
      setMsg('Digite o PIN de 6 dígitos quando o Android pedir.');
      await evt.startNotifications();
      await sta.startNotifications();
      onStatus(await sta.readValue()); // needs an authenticated bond
      connected = true; delay = 1000; authFailed = false;
      setMsg('');
      setState('Conectado', 'ok');
    } catch (e) {
      try { d.gatt.disconnect(); } catch (_) { /* already down */ }
      connected = false;
      const m = friendlyError(e);
      setMsg(m || '');
      setState('Desconectado', 'err');
      // auth failures are not retried automatically: each retry would re-open the pairing dialog
      authFailed = isAuthError(e);
      connecting = false;
      if (!authFailed) scheduleReconnect();
    } finally {
      connecting = false;
      enableControls();
    }
  }

  function scheduleReconnect() {
    if (!dev || connected || connecting || retryTimer || document.hidden) return;
    retryTimer = setTimeout(() => { retryTimer = null; connect(dev, false); }, delay);
    delay = Math.min(delay * 2, MAX_BACKOFF);
  }

  function onDisconnected() {
    connected = false; cmdChr = null;
    if (inflight.size) setLast('Conexão perdida: comandos pendentes sem confirmação (não reenviados)', 'warn');
    for (const [s, r] of [...inflight]) { flash(r.button, 'error', 1500); finish(s); }
    if (authFailed) { setState('Desconectado', 'err'); return; }
    setState('Reconectando', 'warn');
    scheduleReconnect();
  }

  function adopt(d) {
    dev = d;
    d.addEventListener('gattserverdisconnected', onDisconnected); // same fn: deduplicated
  }

  async function onConnectClick() {
    setMsg('');
    try {
      const d = await navigator.bluetooth.requestDevice({
        filters: [{ services: [SERVICE] }, { name: NAME }],
        optionalServices: [SERVICE]
      });
      adopt(d);
      delay = 1000; authFailed = false;
      await connect(d, true);
    } catch (e) {
      const m = friendlyError(e);
      if (m) setMsg(m);
    }
  }

  async function autoConnect() {
    try {
      if (!navigator.bluetooth.getDevices) return;
      const ds = await navigator.bluetooth.getDevices();
      const d = ds.find(x => x.name === NAME) || ds[0];
      if (!d || !d.watchAdvertisements) return;
      setConn('Procurando dispositivo', 'warn');
      const ac = new AbortController();
      await new Promise((res, rej) => {
        const t = setTimeout(() => rej(new Error('timeout')), 8000);
        d.addEventListener('advertisementreceived', () => { clearTimeout(t); res(); }, { once: true });
        d.watchAdvertisements({ signal: ac.signal }).catch(rej);
      }).finally(() => ac.abort());
      adopt(d);
      await connect(d, false);
    } catch (_) {
      if (!connected && !connecting) setState('Desconectado');
    }
  }

  // ---------- wiring ----------
  function bindButton(b, fn) {
    const up = () => b.classList.remove('pressed');
    b.addEventListener('pointerdown', () => { if (!b.disabled) b.classList.add('pressed'); });
    for (const t of ['pointerup', 'pointerleave', 'pointercancel']) b.addEventListener(t, up);
    b.addEventListener('click', fn); // click only: one tap = one command
  }
  for (const b of cmdButtons) bindButton(b, () => send(b, OP.SEND_IR, +b.dataset.i));
  bindButton($('m-on'), () => send($('m-on'), OP.MAINT_ON, 0));
  bindButton($('m-off'), () => send($('m-off'), OP.MAINT_OFF, 0));
  $('connect').addEventListener('click', onConnectClick);

  document.addEventListener('visibilitychange', () => {
    if (document.hidden) { clearTimeout(retryTimer); retryTimer = null; }
    else if (dev && !connected) { delay = 1000; scheduleReconnect(); }
  });

  if ('serviceWorker' in navigator) navigator.serviceWorker.register('./sw.js').catch(() => {});

  if (!navigator.bluetooth) {
    setState('Desconectado', 'err');
    setMsg('Web Bluetooth indisponível. Use o Chrome no Android (ou desktop) via HTTPS. iOS/Safari não é suportado.');
  } else {
    setState('Desconectado');
    autoConnect();
  }
})();

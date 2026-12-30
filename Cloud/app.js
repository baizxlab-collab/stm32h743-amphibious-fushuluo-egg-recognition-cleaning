'use strict';
const $ = id => document.getElementById(id);
let last, held = false, beat, received = 0, active = false, showing = 0, loading = 0;
let pointer = null, runRequest = null, feedbackUntil = 0, failedPhoto = 0;
const post = (path, data, signal = AbortSignal.timeout(1800)) => fetch(path, {
  method: 'POST', headers: {'Content-Type':'application/json', 'X-Station':'ui'},
  body: JSON.stringify(data), signal, keepalive: data.op === 'stop' || data.op === 'normal_stop' || data.op === 'disinfect_off'
});
const timeOf = ms => new Date(ms).toLocaleTimeString('zh-CN', {hour12:false});

function photo(s) {
  const stamp = s.photo;
  $('camtitle').textContent = s.source === 'test' ? '本地测试图' : s.demo ? '模拟抓拍' : '最近抓拍';
  $('channel').textContent = s.demo ? (s.source === 'test' ? '本地导入' : '测距示意图') : 'K230 / 广和通 L610';
  $('photoStatus').classList.toggle('alert', s.upload_state === 4);
  $('photoStatus').textContent = s.photo_status;
  if (!stamp) {
    showing = loading = 0;
    $('viewer').disabled = $('image').hidden = $('download').hidden = true;
    $('empty').hidden = false;
    $('empty').textContent = s.serial ? '在上位机连接云端以接收照片' : '等待图像上传';
    $('stamp').textContent = '暂无图像';
    $('photoMeta').textContent = '';
    if ($('zoom').open) $('zoom').close();
    return;
  }
  if (stamp === showing) return;
  if (Date.now() - failedPhoto < 1400) {
    $('photoStatus').textContent = '图像读取失败，正在重试';
    return;
  }
  if (stamp === loading) return;
  loading = stamp;
  const img = new Image();
  const date = new Date(stamp);
  img.onload = () => {
    if (last.photo !== stamp) return;
    showing = stamp;
    loading = 0;
    $('image').src = img.src;
    $('image').hidden = $('viewer').disabled = $('download').hidden = false;
    $('empty').hidden = true;
    $('download').href = img.src;
    $('download').download = 'capture-' + stamp + '.jpg';
    $('stamp').textContent = '收到于 ' + (new Date().toDateString() === date.toDateString() ?
      timeOf(stamp) : date.toLocaleString('zh-CN', {hour12:false}));
    $('photoMeta').textContent = (s.photo_id ? '#' + s.photo_id + ' · ' : '') + img.width + ' × ' + img.height + ' · ' + (s.photo_size / 1024).toFixed(1) + ' KiB';
  };
  img.onerror = () => {
    if (loading === stamp) {
      loading = 0;
      failedPhoto = Date.now();
    }
  };
  img.src = '/photo?t=' + stamp;
}
$('viewer').onclick = () => {
  $('large').src = $('image').src;
  $('zoom').showModal();
};
$('dismiss').onclick = () => $('zoom').close();

function show(s) {
  const prior = last;
  last = s;
  received = Date.now();
  $('dashboard').hidden = false;
  $('login').hidden = true;
  $('source').textContent = s.demo ? '本机模拟' : s.serial ? 'H743 串口直连' : 'H743 云端';
  $('online').textContent = s.online ? '在线' : '离线';
  $('online').classList.toggle('offline', !s.online);
  $('mode').textContent = !s.online ? '离线' : s.homing ? '云台回正中' : s.label;
  $('mode').classList.toggle('alert', !s.online || s.mode >= 5);
  $('mm').textContent = s.online && s.mm ? s.mm : '—';
  $('rpm').textContent = s.online ? s.rpm : '—';
  $('homeLabel').textContent = !s.online ? '—' : s.home_label + (s.home_ms ? '  ' + (s.home_ms/1000).toFixed(2) + ' s' : '');
  $('hallTitle').textContent = s.demo ? '霍尔输入（模拟）' : '霍尔输入 PB6';
  $('hall').textContent = !s.online ? '—' : s.hall ? '低电平，已触发' : '高电平，已释放';
  $('permit').textContent = !s.online ? '—' : s.demo ? '模拟许可' : s.key1 ? '已按下' : '已松开';
  $('auxTitle').textContent = s.demo ? '激光消杀（模拟）' : s.disinfection_capable ? '低压输出测试' : '激光消杀';
  $('disinfectionStatus').textContent = !s.online ? '—' : s.disinfection ? '进行中 · 最长 2 秒' :
    s.disinfection_capable ? '已关闭' : '未启用';
  $('disinfectionStatus').classList.toggle('alert', s.online && !!s.disinfection);
  $('warning').textContent = s.hint;
  $('warning').classList.toggle('alert', !s.online || !!s.home_fault || !!s.fault || s.mode >= 5);
  $('lightText').textContent = s.light ? '关闭指示灯' : '打开指示灯';
  $('light').classList.toggle('on', !!s.light);
  $('disinfectText').textContent = s.aux_label;
  $('capture').setAttribute('aria-busy', [1,2,3].includes(s.upload_state));
  $('disinfect').classList.toggle('on', !!s.disinfection);
  for (const [id,op] of Object.entries({run:'run',normalStop:'normal_stop',stop:'stop',reset:'reset',home:'home',
    disinfect:s.disinfection?'disinfect_off':'disinfect_on',light:s.light?'light_off':'light_on',capture:'snapshot'}))
    $(id).disabled = op !== 'stop' && (!s.online || !s.can[op]);
  if (held && $('run').disabled) {
    if (s.run_blocked || s.mode >= 5) clearHold();
    else release();
  }
  if (Date.now() >= feedbackUntil) $('feedback').textContent = s.demo ?
    '模拟操作，未连接实物' : s.out ? '电机输出已启用，请确保现场安全' : '电机输出已禁用';
  photo(s);
  const d = s.samples.map((v,i) => (i ? 'L':'M') + (i*640/Math.max(1,s.samples.length-1)) + ',' + (140-Math.min(v,1250)*.112)).join('');
  $('line').setAttribute('d',d);
  $('band').setAttribute('d',s.samples.length>1 ? d+'L640,140H0Z' : '');
  $('rangeInfo').textContent = s.demo ? '模拟数据' : 'VL53L1X';
  if (!prior || JSON.stringify(prior.log) !== JSON.stringify(s.log)) {
    $('logs').replaceChildren(...s.log.map(([t,msg]) => {
      const div = document.createElement('div'), tm = document.createElement('time');
      tm.textContent = t;
      div.append(tm, msg);
      return div;
    }));
  }
}

async function refresh() {
  const before = received;
  try {
    const r = await fetch('/state', {signal:AbortSignal.timeout(1600)});
    if (!r.ok) throw Error();
    const s = await r.json();
    if (received === before) show(s);
    return true;
  } catch {return false;}
}
function feedback(msg) {
  $('feedback').textContent = msg;
  feedbackUntil = Date.now()+2600;
}
async function send(op) {
  let ctrl;
  if (op === 'run') {
    if (runRequest) return;
    ctrl = runRequest = new AbortController();
  }
  const expire = ctrl && setTimeout(() => ctrl.abort(), 420);
  try {
    const r = await post('/command', {op}, ctrl?.signal);
    if (!r.ok) throw Error();
    if (op === 'stop') feedback('急停已提交，请确认设备回报或使用现场急停');
    else if (!ctrl || held) feedback(ctrl ? '正在巡航，松开即停' : '指令已提交，等待设备回报');
  } catch {
    if (ctrl && ctrl !== runRequest) return;
    feedback(op === 'stop' ? '急停未确认，请使用现场硬件急停' : '请求未确认，请检查连接和设备状态');
    if (held) release();
  } finally {
    clearTimeout(expire);
    if (ctrl && runRequest === ctrl) runRequest = null;
  }
}
function clearHold() {
  held = false;
  pointer = null;
  clearInterval(beat);
  runRequest?.abort();
  runRequest = null;
  $('run').classList.remove('down');
}
function release() {
  if (!held) return;
  clearHold();
  send('normal_stop');
}
function hold() {
  if (held || $('run').disabled) return;
  held = true;
  $('run').classList.add('down');
  send('run');
  beat = setInterval(() => Date.now()-received > 1400 ? release() : send('run'), 250);
}
$('run').onpointerdown = e => {
  if (e.button || held || $('run').disabled) return;
  e.preventDefault();
  $('run').setPointerCapture(e.pointerId);
  pointer = e.pointerId;
  hold();
};
$('run').onpointermove = e => {
  if (e.pointerId !== pointer) return;
  const r = $('run').getBoundingClientRect();
  if (e.clientX<r.left || e.clientX>r.right || e.clientY<r.top || e.clientY>r.bottom) release();
};
$('run').oncontextmenu = e => e.preventDefault();
for (const k of ['pointerup','pointercancel','lostpointercapture'])
  $('run').addEventListener(k, e => {if (pointer === e.pointerId) release();});
$('run').onkeydown = e => {if ([' ','Enter'].includes(e.key)) {e.preventDefault(); if (!e.repeat) hold();}};
$('run').onkeyup = e => {if ([' ','Enter'].includes(e.key)) release();};
$('run').onblur = release;
window.addEventListener('blur', release);
window.addEventListener('pagehide', release);
document.onvisibilitychange = () => {if (document.hidden) release();};
$('stop').onclick = () => {
  clearHold();
  send('stop');
};
$('normalStop').onclick = () => held ? release() : send('normal_stop');
$('home').onclick = () => send('home');
$('reset').onclick = () => send('reset');
// Keep the action the operator saw at press time. If the output timed out
// before release, an intended OFF must never enable it again.
const auxButton = $('disinfect');
let auxPressed = null;
const auxAction = () => last.disinfection ? 'disinfect_off' : 'disinfect_on';
auxButton.onpointerdown = e => {if (!e.button) auxPressed = auxAction();};
auxButton.onpointercancel = () => {auxPressed = null;};
auxButton.onkeydown = e => {
  if ([' ', 'Enter'].includes(e.key)) {
    if (e.repeat) e.preventDefault();
    else auxPressed = auxAction();
  }
};
auxButton.onclick = () => {
  const intent = auxPressed || auxAction();
  auxPressed = null;
  if (intent === auxAction()) send(intent);
  else feedback('消杀状态已变化，未重复操作');
};
$('light').onclick = () => send(last.light ? 'light_off' : 'light_on');
$('capture').onclick = () => send('snapshot');

async function init(token) {
  if (token) {
    const r = await post('/login', {token});
    if (!r.ok) $('err').textContent='配对码或密钥无效，请重新连接。';
  }
  if (!await refresh()) {
    $('login').hidden = false;
    return;
  }
  if (active) return;
  active = true;
  $('key').value = '';
  if (window.io) {
    const socket = io({transports:['polling'], upgrade:false});
    socket.on('status', show);
  }
  setInterval(async () => {
    if (Date.now()-received>1100 && !await refresh() && Date.now()-received>1900)
      show({...last, online:false, hint:'已失去连接，请检查设备并使用现场急停'});
  }, 600);
}
function connect(token) {
  init(token).catch(() => {
    $('login').hidden=false;
    $('err').textContent='连接超时，请重试。';
  });
}
$('login').onsubmit = e => {e.preventDefault();connect($('key').value);};
const token = location.hash.slice(1);
history.replaceState(null, '', '/');
$('clock').textContent = timeOf(Date.now());
setInterval(() => $('clock').textContent = timeOf(Date.now()), 500);
connect(token);

#pragma once
// WebCore runs this in its internal media-controls world and closed UA shadow
// tree. No page script injection, polling timer or external assets are needed.
static constexpr char wyzarMediaControlsScript[] = R"JS(
function createControls(root, media, host) {
    const doc = media.ownerDocument;
    const style = doc.createElement('style');
    style.textContent = '.media-controls-container{all:initial;display:block;position:relative;left:0;top:0;width:100%;height:100%;overflow:hidden;pointer-events:inherit} :host(audio) .time{display:none} .wyzar-media{box-sizing:border-box;position:absolute;left:0;right:0;bottom:0;height:32px;max-height:100%;display:flex;align-items:center;gap:6px;padding:3px 6px;background:#242233;color:#faf9fc;font:12px sans-serif;z-index:1} button{position:static;height:22px;min-width:48px;border:1px solid #9288b0;border-radius:3px;background:#38314d;color:inherit;font:inherit} input{min-width:20px;flex:1;width:70px;appearance:none;height:6px;background:#9288b0;border-radius:3px} input::-webkit-slider-thumb{appearance:none;width:10px;height:14px;background:#faf9fc;border-radius:2px} .time{white-space:nowrap}';
    const container = doc.createElement('div');
    container.className = host.mediaControlsContainerClassName;
    const panel = doc.createElement('div');
    panel.className = 'wyzar-media';
    panel.setAttribute('useragentpart', '-webkit-media-controls');
    const button = (label, action) => {
        const node = doc.createElement('button');
        node.type = 'button'; node.textContent = label;
        node.addEventListener('click', action); panel.appendChild(node); return node;
    };
    const play = button('Play', () => media.paused ? media.play().catch(update) : media.pause());
    const seek = doc.createElement('input');
    seek.type = 'range'; seek.min = '0'; seek.max = '1'; seek.step = '.1';
    seek.setAttribute('aria-label','Seek');
    seek.addEventListener('input', () => { if (Number.isFinite(media.duration)) media.currentTime = Number(seek.value); });
    panel.appendChild(seek);
    const time = doc.createElement('span'); time.className = 'time'; panel.appendChild(time);
    const mute = button('Mute', () => {
        const resume = !media.paused;
        media.muted = !media.muted;
        if (resume && !media.muted) media.play().catch(update);
    });
    const stamp = value => {
        if (!Number.isFinite(value) || value < 0) return '0:00';
        return Math.floor(value / 60) + ':' + String(Math.floor(value % 60)).padStart(2,'0');
    };
    const text = (node, value) => { if (node.textContent !== value) node.textContent = value; };
    function update() {
        panel.style.display = media.controls ? 'flex' : 'none';
        text(play, media.paused ? 'Play' : 'Pause');
        text(mute, media.muted ? 'Unmute' : 'Mute');
        seek.disabled = !Number.isFinite(media.duration) || media.duration <= 0;
        seek.max = String(seek.disabled ? 1 : media.duration);
        seek.value = String(media.currentTime || 0);
        text(time, stamp(media.currentTime) + ' / ' + stamp(media.duration));
    }
    const events = ['play','pause','ended','loadedmetadata','durationchange','timeupdate','volumechange','emptied','error'];
    const observer = new MutationObserver(update);
    function connect() {
        for (const event of events) media.addEventListener(event, update);
        observer.observe(media,{attributes:true,attributeFilter:['controls']});
        update();
    }
    function disconnect() {
        for (const event of events) media.removeEventListener(event, update);
        observer.disconnect();
    }
    root.appendChild(style); root.appendChild(container); container.appendChild(panel);
    // Captured controls input must not also activate a site's video overlay.
    for (const event of ['click','mousedown','mouseup','pointerdown','pointerup','keydown','keyup'])
        panel.addEventListener(event, event => event.stopPropagation());
    host.controller = {deinitialize:disconnect, reinitialize() { connect(); return true; }};
    connect();
    return host.controller;
}
)JS";

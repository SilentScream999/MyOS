#pragma once
// Evaluating this expression returns a dispatcher held by the content child.
// No timers, node objects or callbacks cross the IPC boundary.
extern "C" const char page_bindings[]=R"JS(
((call) => {
    const items = Object.create(null);
    const events = new WeakMap();
    let now = 0, sequence = 0, timers = [];
    class EventTarget {
        constructor() { events.set(this, Object.create(null)); }
        addEventListener(name, fn) {
            if (typeof fn !== 'function') return;
            const list = events.get(this)[name] ||= [];
            if (!list.includes(fn)) list.push(fn);
            if (name === 'click' && this.index) call(8, this.index, '');
        }
        removeEventListener(name, fn) {
            const list = events.get(this)[name];
            if (list) events.get(this)[name] = list.filter(f => f !== fn);
        }
    }
    function fire(target, type) {
        const event = {type, target, currentTarget:target};
        const list = events.get(target)[type] || [];
        for (const fn of list.slice()) fn.call(target, event);
        const handler = target['on' + type];
        if (typeof handler === 'function') handler.call(target, event);
    }
    class Element extends EventTarget {
        constructor(i) {
            super();
            Object.defineProperty(this, 'index', {value:i});
            this.style = {};
            for (const prop of ['color','fontSize','display','textAlign','width','marginLeft','lineHeight']) {
                let css = '';
                for (const c of prop) css += c !== c.toLowerCase() ? '-' + c.toLowerCase() : c;
                Object.defineProperty(this.style, prop, {set(v){call(3,i,call(7,i,'')+';'+css+':'+v)}});
            }
        }
        set onclick(fn) { this.handler = fn; if (typeof fn === 'function') call(8,this.index,''); }
        get onclick() { return this.handler; }
        get textContent() { return call(1,this.index,''); }
        set textContent(s) { call(2,this.index,String(s)); }
        get tagName() { return call(6,this.index,'').toUpperCase(); }
        setAttribute(k,v) { if (k==='style') call(3,this.index,String(v)); else throw TypeError(k); }
        appendChild(child) { call(5,this.index,String(child.index)); return child; }
    }
    const node = i => i ? (items[i] ||= new Element(i)) : null;
    const find = q => node(call(0,0,String(q)));
    class Document extends EventTarget {
        getElementById(id) { return find('#'+id); }
        querySelector(q) { return find(q); }
        createElement(t) { return node(call(4,0,String(t))); }
        get body() { return find('body'); }
        get title() { return call(1,0,''); }
        set title(s) { call(2,0,String(s)); }
    }
    const doc = new Document();
    doc.readyState = 'loading';
    globalThis.window = globalThis;
    globalThis.document = doc;
    events.set(window, Object.create(null));
    window.addEventListener = EventTarget.prototype.addEventListener.bind(window);
    window.removeEventListener = EventTarget.prototype.removeEventListener.bind(window);
    let queued = 0;
    window.queueMicrotask = fn => {
        if (typeof fn !== 'function') throw TypeError('Expected a callback');
        if (++queued <= 64) Promise.resolve().then(fn);
    };
    window.setTimeout = (fn, delay=0, ...args) => {
        if (typeof fn !== 'function') throw TypeError('Expected a callback');
        const at = now + Math.min(60000,Math.max(0,Number(delay)||0));
        if (timers.length >= 32) throw RangeError('Timer limit');
        const id = ++sequence;
        timers.push({id,at,fn,args});
        return id;
    };
    window.clearTimeout = id => { timers = timers.filter(t => t.id !== id); };
    return (target, elapsed) => {
        if (queued > 64) throw RangeError('Microtask limit');
        if (target === -2) queued = 0;
        now += elapsed;
        if (target === -2) {
            let wait = 60001;
            for (const t of timers) wait = Math.min(wait, Math.max(0, Math.ceil(t.at-now)));
            return wait;
        }
        if (target === -1) {
            doc.readyState = 'interactive';
            fire(doc, 'DOMContentLoaded');
        } else if (target === -3) {
            doc.readyState = 'complete';
            fire(window, 'load');
        } else if (target) {
            if (items[target]) fire(items[target], 'click');
        } else {
            // One task per turn, followed by a microtask checkpoint in C.
            let next;
            for (const t of timers) if (t.at <= now && (!next || t.at < next.at)) next = t;
            if (next) {
                timers = timers.filter(t => t !== next);
                next.fn.apply(window, next.args);
            }
        }
    };
})(globalThis.__document)
)JS";

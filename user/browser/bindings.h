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
        addEventListener(name, fn, options) {
            if (typeof fn !== 'function') return;
            const list = events.get(this)[name] ||= [];
            if (!list.some(entry => entry.fn === fn)) list.push({fn, once:!!(options && options.once)});
            if (name === 'click' && this.index) call(8, this.index, '');
        }
        removeEventListener(name, fn) {
            const list = events.get(this)[name];
            if (list) events.get(this)[name] = list.filter(entry => entry.fn !== fn);
        }
    }
    function fire(target, type) {
        // Capture the path first. Removing a node during a listener
        // must not change which ancestors receive this click.
        const path = [target];
        if (type === 'click') {
            for (let n = target.index; (n = call(9,n,''));) path.push(node(n));
            path.push(doc, window);
        } else if (type === 'DOMContentLoaded') path.push(window);
        let stopped = false;
        const event = {type, target, bubbles:path.length>1, stopPropagation(){stopped=true;}};
        for (const current of path) {
            event.currentTarget = current;
            const listeners = events.get(current);
            for (const entry of (listeners[type] || []).slice()) {
                if (!listeners[type].includes(entry)) continue;
                if (entry.once) current.removeEventListener(type, entry.fn);
                entry.fn.call(current,event);
            }
            const handler = current['on' + type];
            if (typeof handler === 'function') handler.call(current, event);
            if (stopped) break;
        }
        event.currentTarget = null;
    }
    class ClassList {
        constructor(i) { this.i = i; }
        get length() { return call(19,this.i,''); }
        item(i) { return call(18,this.i,String(i)) || null; }
        contains(name) { return !!call(17,this.i,String(name)); }
        toggle(name, force) {
            name = String(name);
            if (!name) throw TypeError('Empty class');
            for (const ch of name) if (' \t\n\f\r'.includes(ch)) throw TypeError('Invalid class');
            const has = this.contains(name);
            const add = arguments.length === 1 ? !has : !!force;
            if (add !== has) {
                const all = [];
                const count = this.length;
                for (let i=0; i<count; ++i) {
                    const token = this.item(i);
                    if (token !== name) all.push(token);
                }
                if (add) all.push(name);
                call(16,this.i,all.join(' '));
            }
            return add;
        }
        add(...names) { for (const name of names) this.toggle(name,true); }
        remove(...names) { for (const name of names) this.toggle(name,false); }
    }
    class Element extends EventTarget {
        constructor(i) {
            super();
            Object.defineProperty(this, 'index', {value:i});
            this.style = {};
            this.classList = new ClassList(i);
            for (const prop of ['color','fontSize','display','textAlign','width','marginLeft','lineHeight','padding','paddingLeft','paddingRight','minWidth','maxWidth','boxSizing']) {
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
        get parentElement() { return node(call(9,this.index,'')); }
        get firstElementChild() { return node(call(10,this.index,'')); }
        get nextElementSibling() { return node(call(11,this.index,'')); }
        get id() { return call(13,this.index,''); }
        set id(v) { call(14,this.index,String(v)); }
        get className() { return call(15,this.index,''); }
        set className(v) { call(16,this.index,String(v)); }
        querySelector(q) { return node(call(0,this.index,String(q))); }
        remove() { call(12,this.index,''); }
        setAttribute(k,v) {
            if (k==='class') this.className=v;
            else if (k==='id') this.id=v;
            else if (k==='style') call(3,this.index,String(v));
            else throw TypeError(k);
        }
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
    function schedule(fn, delay, args, repeat) {
        if (typeof fn !== 'function') throw TypeError('Expected a callback');
        delay = Math.min(60000,Math.max(0,Number(delay)||0));
        const at = now + delay;
        if (timers.length >= 32) throw RangeError('Timer limit');
        const id = ++sequence;
        timers.push({id,at,fn,args,repeat:repeat ? Math.max(16,delay) : 0});
        return id;
    };
    window.setTimeout = (fn, delay=0, ...args) => schedule(fn,delay,args,false);
    window.setInterval = (fn, delay=0, ...args) => schedule(fn,delay,args,true);
    window.clearInterval = window.clearTimeout = id => { timers = timers.filter(t => t.id !== id); };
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
                if (next.repeat) next.at = now + next.repeat;
                else timers = timers.filter(t => t !== next);
                next.fn.apply(window, next.args);
            }
        }
    };
})(globalThis.__document)
)JS";

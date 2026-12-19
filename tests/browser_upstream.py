"""Compare the bundled page with the Linux WebKitGTK WebProcess, offline."""
import ctypes as c
from pathlib import Path
import time

ROOT = Path(__file__).resolve().parents[1]
P, I, S = c.c_void_p, c.c_int, c.c_char_p


def function(lib, name, result, *args):
    fn = getattr(lib, name)
    fn.argtypes, fn.restype = args, result
    return fn


def check():
    gtk = c.CDLL('libgtk-3.so.0')
    wk = c.CDLL('libwebkit2gtk-4.1.so.0')
    if not function(gtk, 'gtk_init_check', I, P, P)(None, None):
        raise RuntimeError('A GTK display is required. Try xvfb-run.')
    window = function(gtk, 'gtk_offscreen_window_new', P)()
    view = function(wk, 'webkit_web_view_new', P)()
    function(gtk, 'gtk_widget_set_size_request', None, P, I, I)(view, 900, 600)
    function(gtk, 'gtk_container_add', None, P, P)(window, view)
    function(gtk, 'gtk_widget_show_all', None, P)(window)
    title = function(wk, 'webkit_web_view_get_title', S, P)
    iterate = function(gtk, 'gtk_main_iteration_do', I, I)
    source = (ROOT / 'user/browser/example.h').read_text().split('R"HTML(')[1].split(')HTML"')[0]
    # Request a WebProcess snapshot at each state. The two captures must
    # contain actual glyphs in the corresponding CSS foreground color.
    cairo = c.CDLL('libcairo.so.2')
    finish = function(wk, 'webkit_web_view_get_snapshot_finish', P, P, P, P)
    flush = function(cairo, 'cairo_surface_flush', None, P)
    destroy = function(cairo, 'cairo_surface_destroy', None, P)
    width = function(cairo, 'cairo_image_surface_get_width', I, P)
    height = function(cairo, 'cairo_image_surface_get_height', I, P)
    stride = function(cairo, 'cairo_image_surface_get_stride', I, P)
    pixels = function(cairo, 'cairo_image_surface_get_data', P, P)
    pending = []
    callback = c.CFUNCTYPE(None, P, P, P)

    @callback
    def captured(sender, result, _):
        pending.append(finish(sender, result, None))

    snapshot = function(wk, 'webkit_web_view_get_snapshot', None, P, I, I, P, callback, P)
    evaluate = function(wk, 'webkit_web_view_evaluate_javascript', None,
                        P, S, c.c_ssize_t, S, S, P, P, P)
    deadline = time.monotonic() + 20

    def wait_for(condition):
        while not condition():
            if time.monotonic() >= deadline:
                raise AssertionError(f'Upstream document stalled at {title(view)!r}')
            iterate(False)
            time.sleep(.002)

    def check_frame(state, expected):
        wait_for(lambda: title(view) == state)
        snapshot(view, 0, 0, None, captured, None)
        wait_for(lambda: pending)
        surface = pending.pop()
        if not surface:
            raise AssertionError('WebProcess snapshot failed')
        try:
            flush(surface)
            if width(surface) < 900 or height(surface) < 600 or not pixels(surface):
                raise AssertionError('Invalid viewport surface')
            data = c.string_at(pixels(surface), height(surface) * stride(surface))
            if data.count(expected.to_bytes(4, 'little')) < 10:
                raise AssertionError(f'Missing expected text color in {state!r}')
        finally:
            destroy(surface)

    # The host dispatches the click only after the first frame is available.
    # Let WebCore hit-test the button, then reflow the same document.
    inspect = b"""
    (() => {
        const r = document.querySelector('#result');
        const button = document.querySelector('#add').getBoundingClientRect();
        if (!r.textContent.endsWith(' = 50') || getComputedStyle(r).fontSize !== '24px'
            || r.getBoundingClientRect().width !== 640) throw Error('layout');
        document.elementFromPoint(button.x + button.width/2, button.y + button.height/2).click();
        document.body.style.width = '320px';
        setTimeout(() => {
            if (r.textContent.endsWith('34 = 84') && r.getBoundingClientRect().width === 320
                && getComputedStyle(r).color === 'rgb(26, 101, 150)')
                document.title = 'layout-ok';
        }, 800);
    })()
    """
    function(wk, 'webkit_web_view_load_html', None, P, S, S)(view, source.encode(), None)
    loading = function(wk, 'webkit_web_view_is_loading', I, P)
    try:
        wait_for(lambda: not loading(view))
        check_frame(b'Browser lab', 0xff007566)
        evaluate(view, inspect, -1, None, None, None, None, None)
        check_frame(b'layout-ok', 0xff1a6596)
        print('PASS: host WebKitGTK WebProcess, WebCore reflow, hit test, JavaScriptCore and two rendered frames')
    finally:
        function(gtk, 'gtk_widget_destroy', None, P)(window)


if __name__ == '__main__':
    check()

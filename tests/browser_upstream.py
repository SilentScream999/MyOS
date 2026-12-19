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
    test = """
    <script>
    document.addEventListener('DOMContentLoaded', () => {
        const r = document.querySelector('#result');
        if (!r.textContent.endsWith(' = 50') || getComputedStyle(r).fontSize !== '24px'
            || r.getBoundingClientRect().width !== 640) throw Error('layout');
        document.querySelector('#add').click();
        setTimeout(() => {
            if (r.textContent.endsWith('34 = 84') && getComputedStyle(r).color === 'rgb(26, 101, 150)')
                document.title = 'layout-ok';
        }, 800);
    });
    </script>
    """
    html = source.replace('</body>', test + '</body>')
    function(wk, 'webkit_web_view_load_html', None, P, S, S)(view, html.encode(), None)
    deadline = time.monotonic() + 15
    try:
        while time.monotonic() < deadline:
            iterate(False)
            if title(view) == b'layout-ok':
                print('PASS: host WebKitGTK WebProcess, WebCore DOM, geometry and JavaScriptCore')
                return
            time.sleep(.002)
        raise AssertionError(f'Upstream document stalled at {title(view)!r}')
    finally:
        function(gtk, 'gtk_widget_destroy', None, P)(window)


if __name__ == '__main__':
    check()

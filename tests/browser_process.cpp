// Offline fixtures only. The guest confinement test runs separately in QEMU.
#include "user/browser/content_process.h"
#include "user/browser/example.h"
#include <cassert>
#include <cstdio>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace reader;
static int channel;
static Document page;
static Layout layout;
static bool exchangeBytes(unsigned op, void* data, unsigned length, unsigned = 1)
{
    auto* p = static_cast<char*>(data);
    while (length) {
        auto part = length > IPC_MAX ? IPC_MAX : length;
        auto n = op == IPC_SEND ? send(channel, p, part, MSG_NOSIGNAL) : recv(channel, p, part, 0);
        if (n <= 0)
            return false;
        p += n;
        length -= n;
    }
    return true;
}

static unsigned receivePage(const char* total, unsigned color, unsigned delay)
{
    LayoutFrame frame {};
    Response reply {};
    assert(exchangeBytes(IPC_RECV, &frame, sizeof(frame)));
    assert(decodeLayout(frame, reply) && reply.valid(page));
    assert(reply.live && reply.status == Scripted && reply.delay == delay);
    assert(!strcmp(reply.title, "Browser lab"));
    page.clear();
    assert(exchangeBytes(IPC_RECV, page.runs, reply.runs * sizeof(Document::Run)));
    assert(exchangeBytes(IPC_RECV, page.body, reply.bytes));
    assert(exchangeBytes(IPC_RECV, page.links, reply.links));
    page.num = reply.runs;
    page.body[page.used = reply.bytes] = 0;
    page.links[page.linkUsed = reply.links] = 0;
    assert(validate(page) && strstr(page.body, total));
    layout.build(page, 800, [](int, char) { return 8; }, nullptr, reader_box_width);
    bool painted = false;
    unsigned target = 0;
    for (unsigned i = 0; i < layout.count; ++i) {
        auto& fragment = layout.pieces[i];
        if (fragment.size == 24 && fragment.color == color)
            painted = true;
        if (action(fragment.link)) {
            assert(layout.hit(fragment.x, fragment.y) == fragment.link);
            target = fragment.link - ActionBase;
        }
    }
    assert(painted && target);
    return target;
}

static pid_t startChild()
{
    int pair[2];
    assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
    auto child = fork();
    assert(child >= 0);
    if (!child) {
        close(pair[0]);
        channel = pair[1];
        int result = servePage(exchangeBytes);
        stop_scripts();
        _exit(result);
    }
    close(pair[1]);
    channel = pair[0];
    return child;
}

static void finishChild(pid_t child, int expected)
{
    close(channel);
    int status;
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == expected);
}

int main()
{
    LoadFrame load {};
    auto child = startChild();
    // Invalid version and an incomplete payload both end the page session.
    assert(encodeLoad(load, { 10, 1, 1 }));
    load.bytes[16] ^= 1;
    assert(exchangeBytes(IPC_SEND, &load, sizeof(load)));
    finishChild(child, 3);
    child = startChild();
    assert(encodeLoad(load, { 10, 1, 1 }));
    assert(exchangeBytes(IPC_SEND, &load, sizeof(load)));
    char truncated[] = "short";
    assert(exchangeBytes(IPC_SEND, truncated, sizeof(truncated)));
    finishChild(child, 3);
    child = startChild();
    char html[sizeof(examplePage)];
    memcpy(html, examplePage, sizeof(html));
    assert(encodeLoad(load, { sizeof(html) - 1, 1, 1 }));
    assert(exchangeBytes(IPC_SEND, &load, sizeof(load)));
    assert(exchangeBytes(IPC_SEND, html, sizeof(html) - 1));
    auto target = receivePage(" = 50", 0xff007566, Idle);
    EventFrame event {};
    assert(encodeEvent(event, { target, 10 }) && exchangeBytes(IPC_SEND, &event, sizeof(event)));
    assert(receivePage(" = 84", 0xffab4064, 650) == target);
    assert(encodeEvent(event, { 0, 650 }) && exchangeBytes(IPC_SEND, &event, sizeof(event)));
    assert(receivePage(" = 84", 0xff1a6596, Idle) == target);
    finishChild(child, 0);
    puts("PASS: separate content child, load, script, layout, hit test, Promise, timer and clean exit");
}

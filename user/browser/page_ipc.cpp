#include "config.h"
#include "WebKit/Platform/IPC/Encoder.h"
#include "WebKit/Platform/IPC/Decoder.h"
#include "content.h"

namespace reader {
static constexpr unsigned protocolVersion = 1;

template<class Frame> static bool finish(Frame& frame, const IPC::Encoder& message)
{
    if (message.span().size() != sizeof(frame.bytes))
        return false;
    memcpy(frame.bytes, message.span().data(), sizeof(frame.bytes));
    return true;
}

template<class Frame> static auto openFrame(const Frame& frame, IPC::MessageName name)
{
    auto message = IPC::Decoder::create(frame.bytes, [](auto) { }, {});
    if (!message || message->messageName() != name || !message->matches({ IPC::receiverName(name), 1 })
        || message->template decode<unsigned>() != protocolVersion)
        return std::unique_ptr<IPC::Decoder> { };
    return message;
}

static bool validLoad(const Request& request)
{
    return request.length <= 512 * 1024 && request.scripting <= 1 && request.interactive <= request.scripting;
}

bool encodeLoad(LoadFrame& frame, const Request& request)
{
    if (!validLoad(request))
        return false;
    IPC::Encoder message(IPC::MessageName::Load, 1);
    message << protocolVersion << request.length << request.scripting << request.interactive;
    return finish(frame, message);
}

bool decodeLoad(const LoadFrame& frame, Request& request)
{
    auto message = openFrame(frame, IPC::MessageName::Load);
    if (!message)
        return false;
    auto length = message->decode<unsigned>();
    auto scripting = message->decode<unsigned>();
    auto interactive = message->decode<unsigned>();
    if (!length || !scripting || !interactive || message->currentBufferOffset() != sizeof(frame.bytes))
        return false;
    Request decoded { *length, *scripting, *interactive };
    if (!validLoad(decoded))
        return false;
    request = decoded;
    return true;
}

bool encodeLayout(LayoutFrame& frame, const Response& reply)
{
    IPC::Encoder message(IPC::MessageName::DidLayout, 1);
    message << protocolVersion << reply.status << reply.runs << reply.bytes << reply.links
            << reply.limited << reply.live << reply.delay;
    message.encodeSpan(std::span(reply.title));
    return finish(frame, message);
}

bool decodeLayout(const LayoutFrame& frame, Response& reply)
{
    auto message = openFrame(frame, IPC::MessageName::DidLayout);
    if (!message)
        return false;
    Response decoded {};
    for (auto* field : { &decoded.status, &decoded.runs, &decoded.bytes, &decoded.links,
                         &decoded.limited, &decoded.live, &decoded.delay }) {
        auto value = message->decode<unsigned>();
        if (!value)
            return false;
        *field = *value;
    }
    auto title = message->decodeSpan<char>(sizeof(decoded.title));
    if (title.size() != sizeof(decoded.title) || title.back() || message->currentBufferOffset() != sizeof(frame.bytes))
        return false;
    memcpy(decoded.title, title.data(), title.size());
    reply = decoded;
    return true;
}

bool encodeEvent(EventFrame& frame,PageEvent event)
{
    if (event.target>=8192 || event.elapsed>60000)
        return false;
    IPC::Encoder message(event.target ? IPC::MessageName::Click : IPC::MessageName::Timer, 1);
    message << event.target << event.elapsed;
    if (message.span().size()!=sizeof(frame.bytes))
        return false;
    memcpy(frame.bytes,message.span().data(),sizeof(frame.bytes));
    return true;
}

bool decodeEvent(const EventFrame& frame,PageEvent& event)
{
    auto message=IPC::Decoder::create(frame.bytes,[](auto){},{});
    if (!message || !message->matches({IPC::ReceiverName::WebPage,1})
        || (message->messageName()!=IPC::MessageName::Click && message->messageName()!=IPC::MessageName::Timer))
        return false;
    auto target=message->decode<unsigned>();
    if (!target || *target>=8192 || !!*target!=(message->messageName()==IPC::MessageName::Click))
        return false;
    auto elapsed=message->decode<unsigned>();
    if (!elapsed || *elapsed>60000 || message->currentBufferOffset()!=sizeof(frame.bytes))
        return false;
    event={*target,*elapsed};
    return true;
}
}

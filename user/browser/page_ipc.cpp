#include "config.h"
#include "WebKit/Platform/IPC/Encoder.h"
#include "WebKit/Platform/IPC/Decoder.h"
#include "page_ipc.h"

namespace reader {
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
    if (!message || !message->matches({IPC::ReceiverName::WebPage,1}))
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

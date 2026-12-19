#pragma once
// Wyzar's async-only profile. The dedicated child endpoint identifies its
// page. These private message numbers are independent of WPE's full schema.
#include <wtf/ArgumentCoder.h>
namespace IPC {
enum class ReceiverName : uint8_t { WebPage, WebPageProxy };
enum class MessageName : uint16_t { Invalid, Click, Timer, Load, DidLayout };
constexpr ReceiverName receiverName(MessageName name)
{
    return name == MessageName::DidLayout ? ReceiverName::WebPageProxy : ReceiverName::WebPage;
}
constexpr bool messageIsSync(MessageName) { return false; }
constexpr bool messageAllowedWhenWaitingForSyncReply(MessageName) { return false; }
constexpr bool messageAllowedWhenWaitingForUnboundedSyncReply(MessageName) { return false; }
constexpr bool isAsyncReply(MessageName) { return false; }

template<> struct ArgumentCoder<MessageName> {
    template<class E> static void encode(E& encoder, MessageName name)
    {
        encoder << static_cast<uint16_t>(name);
    }
    template<class D> static std::optional<MessageName> decode(D& decoder)
    {
        auto raw = decoder.template decode<uint16_t>();
        if (!raw || !*raw || *raw > static_cast<uint16_t>(MessageName::DidLayout))
            return std::nullopt;
        return static_cast<MessageName>(*raw);
    }
};
}

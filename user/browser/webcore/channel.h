#pragma once

// Wyzar datagrams carry one small, attachment-free WebKit message each.
// These helpers have no dependency on the reader's private IPC format.
#include "ArgumentCoders.h"
#include "Decoder.h"
#include "Encoder.h"
#include "user/browser/ipc.h"
#include <tuple>
#include <type_traits>

namespace WyzarWebKit {

// A decoded argument must not borrow storage from the temporary decoder.
template<typename... T>
constexpr bool scalarArguments(std::tuple<T...>*)
{
    return (std::is_arithmetic_v<T> && ...);
}

template<typename Message>
concept Datagram = !Message::isSync && scalarArguments(static_cast<typename Message::Arguments*>(nullptr));

template<Datagram Message>
bool send(uint32_t peer, uint64_t destination, Message message)
{
    IPC::Encoder encoder(Message::name(), destination);
    message.encode(encoder);
    auto bytes = encoder.span();
    if (bytes.size() > IPC_MAX || !encoder.releaseAttachments().isEmpty())
        return false;
    // IPC_SEND copies the data into the queue before returning.
    return browser_ipc(peer, IPC_SEND, const_cast<uint8_t*>(bytes.data()), bytes.size()) == static_cast<int>(bytes.size());
}

template<Datagram Message>
std::optional<typename Message::Arguments> decode(std::span<const uint8_t> bytes, uint64_t destination)
{
    if (bytes.empty() || bytes.size() > IPC_MAX)
        return std::nullopt;
    auto decoder = IPC::Decoder::create(bytes, { });
    if (!decoder || !decoder->isValid() || decoder->messageName() != Message::name()
        || decoder->destinationID() != destination || decoder->isSyncMessage())
        return std::nullopt;
    auto arguments = decoder->decode<typename Message::Arguments>();
    if (!arguments || !decoder->isValid() || decoder->currentBufferOffset() != bytes.size())
        return std::nullopt;
    return arguments;
}

} // namespace WyzarWebKit

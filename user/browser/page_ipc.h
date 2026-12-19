#pragma once
namespace reader {
struct PageEvent { unsigned target,elapsed; };
struct alignas(8) EventFrame { unsigned char bytes[24]; };
bool encodeEvent(EventFrame&,PageEvent);
bool decodeEvent(const EventFrame&,PageEvent&);
}

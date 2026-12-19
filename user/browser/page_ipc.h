#pragma once
namespace reader {
struct Request;
struct Response;
// Dedicated endpoint per page. Versioned, fixed-size control frames precede
// bounded bulk transfers. No native pointers or compiler padding on the wire.
struct alignas(8) LoadFrame { unsigned char bytes[32]; };
struct alignas(8) LayoutFrame { unsigned char bytes[176]; };
bool encodeLoad(LoadFrame&, const Request&);
bool decodeLoad(const LoadFrame&, Request&);
bool encodeLayout(LayoutFrame&, const Response&);
bool decodeLayout(const LayoutFrame&, Response&);
struct PageEvent { unsigned target,elapsed; };
struct alignas(8) EventFrame { unsigned char bytes[24]; };
bool encodeEvent(EventFrame&,PageEvent);
bool decodeEvent(const EventFrame&,PageEvent&);
}

#ifndef WYZAR_SOCKET_ABI_H
#define WYZAR_SOCKET_ABI_H
#include <stdint.h>
#define SYS_SOCKET 240u
#define WSOCK_STREAM 1u
#define WSOCK_DGRAM 2u
#define WSOCK_CREATE 0u
#define WSOCK_BIND 1u
#define WSOCK_CONNECT 2u
#define WSOCK_LISTEN 3u
#define WSOCK_ACCEPT 4u
#define WSOCK_SEND 5u
#define WSOCK_RECV 6u
#define WSOCK_SHUTDOWN 7u
#define WSOCK_CLOSE 8u
#define WSOCK_POLL 9u
#define WSOCK_INFO 10u
#define WSOCK_IN 0x001u
#define WSOCK_OUT 0x004u
#define WSOCK_ERR 0x008u
#define WSOCK_HUP 0x010u
#define WSOCK_NVAL 0x020u
#define WSOCK_RDHUP 0x2000u
#define WSOCK_TRUNC 0x020u
#define WSOCK_IO_MAX 4096u
#define WSOCK_POLL_MAX 32u
#define WSOCK_BAD_FD (-9)
#define WSOCK_AGAIN (-11)
#define WSOCK_FAULT (-14)
#define WSOCK_INVALID (-22)
#define WSOCK_FULL (-24)
#define WSOCK_PIPE (-32)
#define WSOCK_ADDR_IN_USE (-98)
#define WSOCK_NET_DOWN (-100)
#define WSOCK_NET_RESET (-102)
#define WSOCK_CONN_RESET (-104)
#define WSOCK_IS_CONNECTED (-106)
#define WSOCK_NOT_CONNECTED (-107)
#define WSOCK_TIMEOUT (-110)
#define WSOCK_REFUSED (-111)
#define WSOCK_IN_PROGRESS (-115)
enum NativeTcpState {TcIdle,TcListen,TcSynSent,TcSynReceived,TcEstablished,TcCloseWait,
    TcFinWait1,TcFinWait2,TcClosing,TcLastAck,TcTimeWait,TcClosed,TcError};
// Native socket descriptors are PID-owned generation handles, separate from the
// VFS file table. All operations return immediately; poll reports readiness.
typedef struct SocketRequest {
    uint32_t descriptor,type,flags,length;
    uint64_t buffer;
    uint32_t address;
    uint16_t port,reserved0;
    uint32_t how,count;
    uint64_t reserved1;
} SocketRequest;
typedef struct SocketPoll {uint32_t descriptor;uint16_t events,revents;} SocketPoll;
typedef struct SocketInfo {
    uint32_t type,state,local_address,remote_address;
    uint16_t local_port,remote_port;
    int32_t error;
    uint32_t readable,writable,send_window,congestion_window,rto_ms,retransmissions;
    uint64_t sent_bytes,received_bytes;
} SocketInfo;
#endif

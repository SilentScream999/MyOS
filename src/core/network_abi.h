#ifndef WYZAR_NETWORK_ABI_H
#define WYZAR_NETWORK_ABI_H
#include <stdint.h>
#define SYS_NETWORK 239u
#define NET_INFO 0u
#define NET_CONFIG 1u
#define NET_PING 2u
#define NET_TCP 3u
#define NET_READ 4u
#define NET_CANCEL 5u
#define NET_DETAILS 6u
#define NET_DHCP 7u
#define NET_DNS_SERVER 8u
#define NET_RESOLVE 9u
#define NET_UDP_OPEN 10u
#define NET_UDP_SEND 11u
#define NET_UDP_RECV 12u
#define NET_UDP_CLOSE 13u
#define NET_PROFILE_GET 14u
#define NET_PROFILE_SAVE 15u
#define NET_DEVICE_GET 16u
#define NET_ADAPTER_GET 17u
#define NET_RUNTIME_GET 18u
#define NET_RESET 19u
#define NET_WIFI_FIRMWARE 20u
#define NET_WIFI_NVM 21u
#define NET_WIFI_RUNTIME 22u
#define NET_WIFI_SCAN 23u
#define NET_WIFI_SCAN_GET 24u
#define NET_WIFI_SURVEY 25u
#define NET_WIFI_ASSOCIATE 26u
#define NET_WIFI_CHOOSE 27u
#define NET_WIFI_STOP 28u
#define NET_WIFI_HANDSHAKE 29u
#define NET_WIFI_SESSION_GET 30u
#define NET_WIFI_EAPOL_RECV 31u
#define NET_WIFI_EAPOL_SEND 32u
#define NET_WIFI_HANDSHAKE_DONE 33u
#define NET_WIFI_NETWORK_TRIAL 34u
#define NET_WIFI_DATA_INFO 35u
#define NET_WIFI_ETH_GET 36u
#define NET_WIFI_AIR_SEND 37u
#define NET_WIFI_AIR_GET 38u
#define NET_WIFI_ETH_SEND 39u
#define NET_WIFI_CONNECT 40u
#define NET_WIFI_STATUS 41u
#define NET_WIFI_DISCONNECT 42u
#define NET_INTERFACE_SELECT 43u
#define NET_WIFI_START_SERVICE 44u
#define NET_WIFI_LINKED_ROW 45u
#define NET_WIFI_PROFILES 46u
#define NET_WIFI_SESSION_KEY 47u
#define WIFI_PROFILE_LIMIT 6u
enum { WIFI_LIST, WIFI_SAVE, WIFI_FORGET, WIFI_CLEAR, WIFI_JOIN, WIFI_AUTO };
enum { WIFI_MEMORY, WIFI_UNLOCKED, WIFI_LOCKED, WIFI_UNAVAILABLE };
enum { WIFI_KEEP_POLICY, WIFI_AUTOMATIC, WIFI_MANUAL };
enum { WIFI_BAND_UNKNOWN, WIFI_BAND_24, WIFI_BAND_5 };
// Preserve the x86 v1 profile byte. Legacy values 0/1 have no band hint.
typedef struct WifiSavedRow {uint8_t length,ssid[32],automatic:1,band:2,history:5;} WifiSavedRow;
typedef struct WifiProfileMenu {
    uint32_t action,index,revision,state,count,can_save,save_failed;
    WifiSavedRow rows[WIFI_PROFILE_LIMIT];
} WifiProfileMenu;
typedef struct WifiPrivateProfile { WifiSavedRow row; uint8_t pmk[32]; } WifiPrivateProfile;
// Copied directly from the selecting task to the new service's private stack.
typedef struct NetworkWifiStart {
    uint32_t version,index,generation,reserved;
    uint8_t pmk[32];
} NetworkWifiStart;
// Internal service stack only. The public Settings syscall still takes NetworkWifiStart.
typedef struct WifiServiceLaunch {
    uint32_t version,index,generation,length;
    uint8_t secret[64];
    uint8_t ssid[32];uint32_t ssid_length,padding[3];
    WifiPrivateProfile saved[WIFI_PROFILE_LIMIT];
    uint32_t count;
} WifiServiceLaunch;
#define WIFI_START_ADDRESS (0x00007fff00000000ull-sizeof(WifiServiceLaunch))
#define NET_INTERFACE_ETHERNET 0u
#define NET_INTERFACE_WIFI 1u
#define NET_WIFI_CONNECT_AUTO 1u
#define NET_WIFI_CONNECT_REFRESH 2u
#define NET_WIFI_CONNECT_SAVED 3u
typedef struct NetworkWifiConnectRequest {
    uint32_t version;
    uint8_t country[2],reserved[2];
    uint32_t generation,flags;
} NetworkWifiConnectRequest;
typedef struct NetworkInterfaceRequest {uint32_t version,interface_id,reserved[2];} NetworkInterfaceRequest;
// Local UI status only. No keys, passphrase or unique hardware address.
typedef struct NetworkWifiStatus {
    uint32_t version,available,busy,state,error,selected,generation,channel;
    int32_t signal_dbm;
    uint32_t ssid_length,security,sleeping,reserved;
    uint8_t ssid[32];
} NetworkWifiStatus;
#define NET_WIFI_SESSION_NETWORKING 5u
#define NET_WIFI_SESSION_RECONNECTING 6u
#define NET_WIFI_SESSION_DISABLED 7u
typedef struct NetworkWifiData {
    uint32_t version,generation,length,reserved;
    uint8_t data[1600];
} NetworkWifiData;
// Status only: deliberately omits network names, addresses and derived keys.
typedef struct NetworkWifiDataInfo {
    uint32_t version,generation,phase,dhcp_state,flags,ethernet_tx,air_tx,air_rx,ethernet_rx,dropped,error,reserved;
} NetworkWifiDataInfo;
#define NET_WIFI_DATA_MAC_READY 1u
#define NET_WIFI_DATA_QUOTA_READY 2u
#define NET_WIFI_DATA_DHCP_BOUND 4u
#define NET_WIFI_DATA_GATEWAY_READY 8u
// Owner-only readiness snapshot. Older kernels omit VALID and require polling.
#define NET_WIFI_DATA_QUEUE_VALID 16u
#define NET_WIFI_DATA_QUEUE_PENDING 32u
#define NET_WIFI_SESSION_VERSION 1u
#define NET_WIFI_SESSION_IDLE 0u
#define NET_WIFI_SESSION_SELECTING 1u
#define NET_WIFI_SESSION_RUNNING 2u
#define NET_WIFI_SESSION_FINISHED 3u
#define NET_WIFI_SESSION_FAILED 4u
#define NET_WIFI_REPORT_CAPACITY 6144u
#define NET_WIFI_ERROR_COUNTRY_MISMATCH 41u
#define NET_WIFI_ERROR_AUTH_DECLINED 42u
// Owner-only ephemeral authentication data. Never exported to a report/file.
typedef struct NetworkWifiSessionInfo {
    uint32_t version,index,generation,state,tx_acked,rx_packets,error,reserved;
    uint8_t local_address[6];
    uint16_t rsn_bytes;
    uint8_t rsn_ie[258],fallback_band,padding;
} NetworkWifiSessionInfo;
typedef struct NetworkWifiEapol {
    uint32_t version,generation,length,reserved;
    uint8_t data[1024];
} NetworkWifiEapol;
#define NET_WIFI_BSS_INITIAL_JOIN 2u
#define NET_WIFI_BSS_DECLINED 8u // temporary ranking hint for this network only
#define NET_WIFI_BSS_RECENT 4u // advisory only, never grants join permission
#define NET_WIFI_BSS_LAST_24 16u
#define NET_WIFI_BSS_LAST_5 32u
#define NET_WIFI_BSS_BAND_COOLDOWN 64u
#define NET_WIFI_BSS_DROPPED_BAND 128u
typedef struct NetworkWifiSelection {uint32_t version,index,generation,reserved;} NetworkWifiSelection;
#define NET_WIFI_SCAN_VERSION 1u
// Same layout. Opt in to a read-only first pass while state is BUSY.
#define NET_WIFI_SCAN_PREVIEW_VERSION 2u
#define NET_WIFI_SCAN_IDLE 0u
#define NET_WIFI_SCAN_BUSY 1u
#define NET_WIFI_SCAN_READY 2u
#define NET_WIFI_SCAN_FAILED 3u
#define NET_WIFI_SECURITY_OPEN 0u
#define NET_WIFI_SECURITY_LEGACY 1u
#define NET_WIFI_SECURITY_OTHER_RSN 2u
#define NET_WIFI_SECURITY_WPA2_CCMP 3u
#define NET_WIFI_SECURITY_MFP_REQUIRED 4u
#define NET_WIFI_BSS_HIDDEN 1u
typedef struct NetworkWifiScanEntry {
    uint8_t ssid[32],bssid[6],ssid_length,security;
    uint32_t channel;
    int32_t signal_dbm;
    uint32_t flags;
} NetworkWifiScanEntry;
typedef struct NetworkWifiScanQuery {
    uint32_t version,index,generation,count,state,reserved;
    NetworkWifiScanEntry entry;
} NetworkWifiScanQuery;
#define NET_WIFI_RUNTIME_VERSION 1u
typedef struct NetworkWifiRuntimeRequest {
    uint32_t version;
    uint8_t country[2],reserved[2];
} NetworkWifiRuntimeRequest;
#define NET_RUNTIME_VERSION 1u
#define NET_IRQ_POLL 0u
#define NET_IRQ_PIC 1u
#define NET_IRQ_MSI 2u
#define NET_RUNTIME_SUSPENDED 1u
#define NET_RUNTIME_RECOVERING 2u
#define NET_RUNTIME_FAILED 4u
#define NET_ADAPTER_VERSION 1u
#define NET_ADAPTER_ABSENT 0u
#define NET_ADAPTER_PROBING 1u
#define NET_ADAPTER_READY 2u
#define NET_ADAPTER_FAILED 3u
#define NET_ADAPTER_UNSUPPORTED 4u
#define NET_DEVICE_VERSION 1u
#define NET_DEVICE_MAX 16u
#define NET_DEVICES_TRUNCATED 1u
#define NET_DEVICE_ACTIVE 1u
#define NET_DEVICE_CAP_INVALID 2u
#define NET_BACKEND_NONE 0u
#define NET_BACKEND_RTL8139 1u
#define NET_BACKEND_RTL8168 2u
#define NET_BACKEND_IWL8265 3u
#define NET_PROFILE_VERSION 1u
#define NET_PROFILE_SAVED 1u
#define NET_PROFILE_INVALID 2u
#define NET_PROFILE_VOLATILE 4u
#define NET_UDP_MAX 1200u
#define NET_UDP_SLOTS 8u
#define NET_RESPONSE_MAX 4096u
// IPv4 values use network significance (10.0.2.15 == 0x0a00020f).
typedef struct NetworkRequest {
    uint32_t address,mask,gateway,destination;
    uint16_t port,length;
    uint32_t reserved;
    char data[256];
} NetworkRequest;
typedef struct NetworkInfo {
    uint32_t available,link,address,mask,gateway,state,operation,error;
    uint32_t received_bytes,elapsed_ms;
    uint64_t rx_packets,tx_packets,dropped;
    uint8_t mac[6],reserved[2];
} NetworkInfo;
// New actions leave the original status/request layouts unchanged.
typedef struct NetworkDetails {
    uint32_t automatic,dhcp_state,dns_server,lease_seconds;
    uint32_t renew_seconds,rebind_seconds,dns_queries,dns_cache_hits;
    uint32_t udp_dropped,udp_queued,configuration_generation,reserved;
} NetworkDetails;
typedef struct NetworkDatagram {
    // OPEN writes handle/port. SEND uses address/port as the destination;
    // RECV writes them as the source. RECV returns 1 even for length zero.
    uint32_t handle,address;
    uint16_t port,length;
    uint32_t reserved;
    uint8_t data[NET_UDP_MAX];
} NetworkDatagram;

// One adapter's desired boot profile. DHCP ignores the retained static fields.
// SAVE takes flags=0; GET reports saved/invalid-file/session-only status in flags.
typedef struct NetworkProfile {
    uint32_t version,automatic,address,mask,gateway,dns_server,flags;
} NetworkProfile;

// Read-only PCI configuration snapshot taken before a NIC driver initializes.
// BARs are raw values, never probed for size. No MMIO/device registers are read.
typedef struct NetworkDevice {
    uint16_t segment,vendor_id,device_id,subsystem_vendor,subsystem_device;
    uint8_t bus,slot,function,revision,base_class,subclass,prog_if,header_type;
    uint16_t command,status;
    uint8_t interrupt_line,interrupt_pin,pm_cap,msi_cap,msix_cap,pcie_cap,pm_state,flags;
    uint16_t driver;
    uint32_t bars[6];
    uint16_t pm_control,msi_control,msix_control,pcie_link_status;
} NetworkDevice;
typedef struct NetworkDeviceQuery {
    uint32_t version,index,count,flags;
    NetworkDevice device;
} NetworkDeviceQuery;
// Live selected adapter or most recent initialization attempt. Available even
// after initialization fails; error codes are defined in src/net/rtl8168.h.
typedef struct NetworkAdapterInfo {
    uint32_t version,backend,state,error,xid,mac_version,phy_id,speed_mbps;
    uint64_t tx_errors,rx_errors;
    uint32_t timeouts,resets;
    uint8_t full_duplex,reserved[7];
} NetworkAdapterInfo;
typedef struct NetworkRuntimeInfo {
    uint32_t version,interrupt_mode,vector,flags;
    uint64_t interrupts,wakeups,watchdog_polls,recoveries,recovery_failures,last_service_tick;
    uint32_t reset_requests,rx_budget_exhausted,suspend_count,resume_count;
} NetworkRuntimeInfo;
#endif

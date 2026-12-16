# Hardware targets

Updated 2026-12-14. The ThinkPad E470 is the first validation target. The additional
platforms below are future validation candidates; their order has not been fixed.
This is a target list, not a compatibility claim or a personal device inventory.

| Machine | Role | Networking inventory / first path |
| --- | --- | --- |
| Lenovo ThinkPad E470 | First physical validation target | Confirmed Ethernet: `10ec:8168`, subsystem `17aa:505b`, PCI revision `10` (hex); check runtime MAC-version/XID. Confirmed WLAN: Intel Dual Band Wireless-AC 8265, `8086:24fd`, subsystem `8086:1130`, PCI revision `88` (hex). These identify controller/board models, not unique devices. Wake/access, INIT ALIVE, paging, essential NVM reads, factory-address fallback, metadata validation and DMA shutdown passed on hardware. Calibration, operational firmware/paging, replay, regulatory discovery and DMA shutdown also passed on 2026-12-15. ABI 35 passive scanning, local results and verified DMA shutdown also passed on 2026-12-15; the ABI 36 three-pass survey also confirmed actual CA firmware/NVM active permission on channels 1–11 with 20 MHz support. ABI 37 session protection, authentication/association, all three management TX completions and verified DMA shutdown also passed on the E470. The ABI 38 masked local WPA2 trial passed on hardware, including M4, key-install confirmation and verified shutdown. The ABI 39 bounded encrypted DHCP/gateway-ARP trial also passed on the E470, including associated-MAC/quota setup, gateway access and verified shutdown. The ABI 40 persistent/rekey, shared-interface and Settings candidate is implemented; physical acceptance remains pending. See [Wi-Fi bring-up](WIFI.md). [Lenovo PSREF](https://psref.lenovo.com/syspool/Sys/PDF/ThinkPad/ThinkPad_E470/ThinkPad_E470_Spec.PDF). |
| Microsoft Surface Laptop 1 | Additional laptop target | The documented ports have no built-in RJ-45 Ethernet. Inventory the actual USB/dock Ethernet device separately from internal Wi-Fi. [Microsoft specifications](https://support.microsoft.com/en-us/surface/models/surface-laptop-1st-gen-specs-and-features). |
| Microsoft Surface Laptop 4 | Additional laptop target | Inventory USB/dock Ethernet and internal Wi-Fi; record the Intel/AMD and size variant. Microsoft lists USB-A, USB-C and Surface Connect, without built-in RJ-45. [Microsoft features](https://support.microsoft.com/en-us/surface/models/surface-laptop-4-features). Existing ZMUIPNG ZM3310 dock storage testing is recorded in [USB/input](USB_INPUT.md); its Ethernet function has not been identified. |
| MSI B850 Plus Gaming WiFi motherboard, owner wording | Additional desktop target | Treat MSI B850 GAMING PLUS WIFI as the provisional model match. MSI lists Realtek 8126VB 5G LAN and Wi-Fi 7 for that exact board. Confirm the board name/revision and installed network device IDs; distinguish other B850 variants. [MSI specifications](https://www.msi.com/Motherboard/B850-GAMING-PLUS-WIFI/Specification). |
| Acer Nitro 5 AN517-54 | Additional laptop target | Record the exact SKU and installed Ethernet/Wi-Fi PCI IDs. Acer lists Gigabit Ethernet on the AN517-54-5758, but this does not identify the owner's controller or revision. [Example Acer SKU](https://www.acer.com/za-en/laptops/nitro/nitro-5/pdp/NH.QF7EA.004). |

Manufacturer specifications identify candidates. Device IDs, subsystem IDs,
revisions, firmware requirements and actual tests determine driver support.
Retain QEMU RTL8139 as the automated regression target alongside physical tests.

## Driver approach

- Match PCI/USB drivers by device identity and supported revision/capabilities.
  Reuse a driver on other machines with matching hardware. Keep documented
  machine/firmware-specific ACPI and power quirks narrowly gated.
- Share interface/link reporting, IPv4, ARP, DHCP, DNS, sockets and the Network
  Settings UI across NIC backends. PCIe and USB Ethernet need separate discovery,
  DMA/transfer and interrupt handling; working USB storage/HID does not identify
  or implement a dock's network function.
- Treat the E470 Gigabit and MSI 5G controllers as separate driver candidates;
  matching the vendor alone does not establish compatible hardware programming.
- Keep wired Ethernet and internal Wi-Fi as separate milestones. Wi-Fi adds its
  own device/firmware, association and security work before using DHCP/DNS.
- The current implementation selects one RTL8139 or experimental RTL8168GU and stores one Ethernet boot
  profile. Interface enumeration/selection and profile association need explicit
  design when extending to multiple adapters; they are not implemented yet.

## First physical networking milestone

E470 Ethernet vendor/device, subsystem and PCI revision are confirmed above. A
physical test confirms XID `509` / MAC version 42, successful initialization and
a 1000 Mbps full-duplex link, with no reported RX/TX errors or initialization
timeouts. DHCP/DNS/TCP, reconnect and reboot acceptance remain to be recorded.
Raw diagnostics stay local; this records only the sanitized technical outcome.
PCI revision `0x10` is distinct from the controller's MAC-version/XID.

1. Retain the confirmed E470 PCI identity and capture BARs, interrupt capabilities
   and MAC-version/XID. Internal wireless IDs are now confirmed above; continue
   the separate [Wi-Fi bring-up](WIFI.md) stages.
2. Validate the implemented experimental RTL8168GU backend (XID `509`, MAC version
   42): MAC/link reporting, bounded RX/TX and DMA ownership on the E470. Other
   signatures remain inactive. The backend uses ROM PHY firmware; external
   Realtek PHY firmware loading is pending. See [Networking](NETWORKING.md#e470-wired-ethernet-validation).
3. Validate gateway ping, DHCP, DNS, concurrent stream transfers and reconnects,
   retaining the existing QEMU/host regressions.
4. Physically verify the implemented MSI worker notifications, bounded reset and
   S1/S3 stop/reconnect hooks. Host/QEMU checks do not establish E470 firmware
   power restoration. Then expand validation to additional inventoried devices.

Collect inventory on the named machine. A report from the computer hosting this
workspace is not automatically an E470 report. Windows Device Manager exposes
Hardware Ids on each network adapter's Details tab. On Linux, `lspci -nnk` and
`lsusb` provide a starting inventory. Record dock/adapter models alongside USB
IDs. Keep networking validation separate from display, audio, input, storage and
power results for each machine.

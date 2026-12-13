# Next session: Network Manager

Freeze the USB Host / Vendor Serial / ECM dependency baseline. Do not add the proposed DNS frame trace. Keep open: DNS fails after modem power cycle even though DHCP and direct external TCP work; STM32 reset restores DNS. DHCP stop/start removes and re-adds DNS but does not resolve the failure. Root cause not established; UDP path and DNS dispatcher remain candidates.

Design a multi-interface policy: Ethernet > Wi-Fi > Cellular; monitor link/IP readiness, DHCP address loss, route selection, DNS lifecycle, failover and service reconnect. Treat modem lifecycle (AT, SIM, network registration, PDP, ECM) separately. Avoid hard-coded interface indexes. Existing manager incorrectly remains READY after DHCP stop. Verify application runtime config reconnect and persistent storage/defaults separately. Keep USB lifecycle stress testing and unresolved concurrency risks as explicit regression items.

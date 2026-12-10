#!/bin/sh
# Remove personal data from CrossPoint's log and the probe report, which
# people attach to public bug reports. Edits each FILE in place:
#   IPv4 addresses        -> <ip>
#   MAC addresses (BSSID) -> <mac>
#   Wi-Fi network names   -> <network>   (the firmware's Wi-Fi log lines)
#   mDNS host names       -> <host>
# Usage: redact.sh FILE...    (busybox sed: -r, not -E)

for f in "$@"; do
    [ -f "$f" ] || continue
    sed -i -r \
        -e 's/([0-9]{1,3}\.){3}[0-9]{1,3}/<ip>/g' \
        -e 's/([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}/<mac>/g' \
        -e 's/(\(SSID: )[^)]*\)/\1<network>)/g' \
        -e 's/(\] SSID: ).*$/\1<network>/' \
        -e 's/(Added Wi-Fi network: ).*$/\1<network>/' \
        -e 's/(Attempting saved network: |Saved network failed: |credentials for: |\[SLP\] Joining ).*$/\1<network>/' \
        -e 's/(Join of ).*( timed out)/\1<network>\2/' \
        -e 's/(Using saved password for (hidden network )?)[^,]*/\1<network>/' \
        -e 's/(password for )[^(]*( \()/\1<network>\2/' \
        -e 's/(oversized password for )[^(]*$/\1<network>/' \
        -e 's#(https?://)[^ /]*(\.local)#\1<host>\2#g' \
        "$f" 2>/dev/null
done
exit 0

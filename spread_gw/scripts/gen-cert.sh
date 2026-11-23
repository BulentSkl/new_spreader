#!/usr/bin/env bash
# Self-signed TLS sertifikası üretir (VPN içi kullanım).
# Kullanım: ./gen-cert.sh [hedef_klasör] [ek_ip_veya_dns ...]
# Varsayılan olarak makinenin tüm IPv4 adresleri + localhost SAN listesine eklenir.
set -euo pipefail

OUT_DIR="${1:-$(dirname "$0")/../SpreadGW/certs}"
shift || true
mkdir -p "$OUT_DIR"

SAN="DNS:localhost,DNS:$(hostname),IP:127.0.0.1"
for ip in $(hostname -I); do
  [[ "$ip" == *:* ]] && continue   # IPv6 atla
  SAN="$SAN,IP:$ip"
done
for extra in "$@"; do
  if [[ "$extra" =~ ^[0-9.]+$ ]]; then SAN="$SAN,IP:$extra"; else SAN="$SAN,DNS:$extra"; fi
done

openssl req -x509 -newkey rsa:2048 -sha256 -days 825 -nodes \
  -keyout "$OUT_DIR/spread.key" -out "$OUT_DIR/spread.crt" \
  -subj "/CN=Spread Server" -addext "subjectAltName=$SAN" \
  -addext "keyUsage=digitalSignature,keyEncipherment" -addext "extendedKeyUsage=serverAuth"

chmod 600 "$OUT_DIR/spread.key"
echo "Sertifika: $OUT_DIR/spread.crt"
echo "SAN: $SAN"
echo "Tarayıcı uyarısını kaldırmak için spread.crt dosyasını istemci PC'lerde 'Güvenilen Kök Sertifika' olarak içe aktarın."

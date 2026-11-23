#!/usr/bin/env bash
# Engine <-> Gateway mesaj şeması: tek kaynak schema/spreadgw.fbs
# Üretilenler:
#   C++ : spread_engine/spreadgw_generated.h
#   C#  : spread_gw/SpreadGW/Engine/FlatBuffers/spreadgw/*.cs
# Şema değiştiğinde bu script çalıştırılıp her iki taraf birlikte derlenmelidir.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SCHEMA="$ROOT/schema/spreadgw.fbs"
CS_OUT="$ROOT/spread_gw/SpreadGW/Engine/FlatBuffers"

command -v flatc >/dev/null || { echo "flatc bulunamadı"; exit 1; }

flatc --cpp --no-warnings -o "$ROOT/spread_engine" "$SCHEMA"

rm -rf "$CS_OUT/spreadgw"
flatc --csharp --gen-mutable --no-warnings -o "$CS_OUT" "$SCHEMA"

# C# runtime (NuGet Google.FlatBuffers) flatc'den geride kalabiliyor; wire formatı uyumlu olduğundan
# üretilen sürüm kontrolünü projedeki NuGet sürümüne eşitliyoruz.
NUGET_VER=$(grep -oP 'Google\.FlatBuffers" Version="\K[0-9.]+' "$ROOT/spread_gw/SpreadGW/SpreadGW.csproj")
sed -i -E "s/FLATBUFFERS_[0-9]+_[0-9]+_[0-9]+\(\)/FLATBUFFERS_${NUGET_VER//./_}()/" "$CS_OUT"/spreadgw/*.cs

echo "flatc $(flatc --version | awk '{print $3}') → C++ header + $(ls "$CS_OUT/spreadgw" | wc -l) C# dosyası (runtime $NUGET_VER)"

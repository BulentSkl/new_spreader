#!/bin/bash


# Hata durumunda scriptin sonlanmasını sağlar
set -e

echo "Sprinteruygulaması başlatılıyor..."

# build klasörünün var olup olmadığını kontrol et
if [ ! -d "build" ]; then
    echo "Hata: build klasörü bulunamadı!"
    exit 1
fi

# build klasörüne git ve uygulamayı çalıştır
cd build && ./spreadeng -l 3-12 --allow=0000:01:00.0  -- -date 2026-06-29


# Uygulamanın çıkış kodu
EXIT_CODE=$?

echo "spread engine uygulaması sonlandı. Çıkış kodu: $EXIT_CODE"

# Başlangıç klasörüne geri dön (isteğe bağlı)
cd ..

exit $EXIT_CODE

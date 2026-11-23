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
cd builddir-debug && ./spreadeng --conf /etc/spread_engine/config.ini  --proc-type=primary -- --iova-mode=pa

# Uygulamanın çıkış kodu
EXIT_CODE=$?

echo "spread engine uygulaması sonlandı. Çıkış kodu: $EXIT_CODE"

# Başlangıç klasörüne geri dön (isteğe bağlı)
cd ..

exit $EXIT_CODE

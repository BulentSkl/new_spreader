#pragma once

// ---------------------------------------------------------------------------
// Loglama ana anahtarı.
//
// SPREAD_LOGGING_DISABLED tanımlıyken hem metin logger'ı (Logger/AsyncLogger)
// hem de binary logger (BinaryLogger) çağrıldıkları anda geri döner: fmt::format
// yapılmaz, string kopyalanmaz, kuyruğa eklenmez, condition_variable notify
// edilmez. Ölçümde emir başına ~15 400 cycle (sıcak yolun ~%23'ü) buradaydı.
//
// Tekrar açmak için aşağıdaki satırı yorum yapmak yeterli.
// ---------------------------------------------------------------------------
// #define SPREAD_LOGGING_DISABLED 1   // <- perf olcumu icin loglamayi tamamen kapatir

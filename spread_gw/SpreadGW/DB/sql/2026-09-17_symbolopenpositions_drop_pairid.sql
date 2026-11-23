-- symbolopenpositions artik hesabin tek sembol bazli acik pozisyon defteridir.
-- Netlestirme (market, symbol) bazinda FIFO yapildigi icin pairid kolonu anlamsiz kaldi;
-- pair kirilimi canli akista Exch_execution.PairID uzerinden ayrica islenir.
--
-- DIKKAT: Kolon dusmeden once defterin yeniden kurulmasi gerekir, cunku eski satirlar
-- pair bazinda netlestirilmisti; ayni sembolde farkli pair'lere ait ters bacaklar
-- birbirini kapatmamis halde duruyor olabilir.
--
-- Sira:
--   1) Uygulamayi durdurun.
--   2) Asagidaki iki komutu calistirin.
--   3) Uygulamayi baslatip client'tan AutoUpdateSymOpenPos tetikleyin; defter sabah
--      raporu + gunun islemlerinden sifirdan kurulacaktir.

DELETE FROM symbolopenpositions;

ALTER TABLE symbolopenpositions DROP COLUMN IF EXISTS pairid;

-- Kapanan lotlar artik siliniyor; posid uzerinden tekil olmasi gerekiyor.
-- (Zaten primary key ise bu komut hata verir, gormezden gelebilirsiniz.)
ALTER TABLE symbolopenpositions
    ADD CONSTRAINT symbolopenpositions_pkey PRIMARY KEY (posid);

CREATE INDEX IF NOT EXISTS ix_symbolopenpositions_account_symbol
    ON symbolopenpositions (accountid, market, symbol, openingtime);

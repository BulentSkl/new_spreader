-- Web arayüzü: kullanıcı bazlı ayarlar (pair emir limitleri, renk ayarları vb.). Tekrar çalıştırılabilir.
CREATE TABLE IF NOT EXISTS user_settings (
    userid      bigint      NOT NULL,
    key         text        NOT NULL,
    value       jsonb       NOT NULL,
    updated_at  timestamptz NOT NULL DEFAULT now(),
    PRIMARY KEY (userid, key)
);

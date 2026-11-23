-- Web arayüzü: kullanıcı bazlı ekran düzeni (layout) profilleri ve roller.
-- Tekrar çalıştırılabilir (idempotent).

CREATE TABLE IF NOT EXISTS user_layouts (
    id             bigserial PRIMARY KEY,
    userid         bigint      NOT NULL,
    name           text        NOT NULL,
    layout         jsonb       NOT NULL,
    is_default     boolean     NOT NULL DEFAULT false,
    screen_width   integer,
    screen_height  integer,
    updated_at     timestamptz NOT NULL DEFAULT now(),
    CONSTRAINT user_layouts_user_name_uq UNIQUE (userid, name)
);

CREATE INDEX IF NOT EXISTS user_layouts_userid_idx ON user_layouts (userid);

-- Roller: users.authority kolonu kullanılır. 'admin' => Admin, diğer her değer/NULL => Trader.
-- İlk admin kullanıcısı:
UPDATE users SET authority = 'admin' WHERE username = 'bulents' AND (authority IS NULL OR authority = '');

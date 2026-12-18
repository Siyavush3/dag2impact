-- ClickHouse warehouse: raw data, staging, marts.

CREATE TABLE raw.orders
(
    order_id    UInt64,
    customer_id UInt64,
    status      Enum8('new' = 1, 'paid' = 2, 'shipped' = 3, 'cancelled' = 4),
    amount      Decimal(18, 2),
    discount    Decimal(18, 2) DEFAULT 0,
    order_date  Date,
    updated_at  DateTime
)
ENGINE = ReplacingMergeTree(updated_at)
PARTITION BY toYYYYMM(order_date)
ORDER BY order_id;

CREATE TABLE raw.refunds
(
    refund_id  UInt64,
    order_id   UInt64,
    amount     Decimal(18, 2),
    refunded_at DateTime
)
ENGINE = MergeTree
ORDER BY refund_id;

CREATE TABLE raw.events
(
    event_time DateTime,
    user_id    UInt64,
    event_type LowCardinality(String)
)
ENGINE = MergeTree
PARTITION BY toDate(event_time)
ORDER BY (event_type, event_time);

CREATE TABLE stg.orders
(
    order_id    UInt64,
    customer_id UInt64,
    status      Enum8('new' = 1, 'paid' = 2, 'shipped' = 3, 'cancelled' = 4),
    amount      Decimal(18, 2),
    discount    Decimal(18, 2),
    order_date  Date,
    updated_at  DateTime
)
ENGINE = ReplacingMergeTree(updated_at)
PARTITION BY toYYYYMM(order_date)
ORDER BY order_id;

CREATE TABLE dm.orders
(
    order_id      UInt64,
    customer_id   UInt64,
    status        LowCardinality(String),
    net_amount    Decimal(18, 2),
    refund_amount Decimal(18, 2),
    order_date    Date,
    updated_at    DateTime
)
ENGINE = ReplacingMergeTree(updated_at)
PARTITION BY toYYYYMM(order_date)
ORDER BY order_id;

CREATE TABLE mart.daily_revenue
(
    sale_date  Date,
    orders_cnt UInt64,
    revenue    Decimal(18, 2)
)
ENGINE = ReplacingMergeTree
ORDER BY sale_date;

CREATE TABLE mart.customer_ltv
(
    customer_id UInt64,
    email       String,
    ltv         Decimal(18, 2),
    updated_at  DateTime
)
ENGINE = ReplacingMergeTree(updated_at)
ORDER BY customer_id;

CREATE TABLE mart.daily_events
(
    event_date Date,
    event_type LowCardinality(String),
    events     UInt64,
    users      UInt64
)
ENGINE = SummingMergeTree
ORDER BY (event_date, event_type);

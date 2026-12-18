-- New sales channel on orders; the old refunds table is not needed any more.
ALTER TABLE raw.orders ADD COLUMN channel LowCardinality(String) DEFAULT 'web' AFTER status;

DROP TABLE IF EXISTS raw.refunds;

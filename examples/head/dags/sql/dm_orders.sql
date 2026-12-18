INSERT INTO dm.orders (order_id, customer_id, status, net_amount, refund_amount, order_date, updated_at)
SELECT
    o.order_id,
    o.customer_id,
    toString(o.status),
    o.amount - o.discount AS net_amount,
    coalesce(r.refund_amount, 0) AS refund_amount,
    o.order_date,
    o.updated_at
FROM stg.orders AS o FINAL
LEFT JOIN
(
    SELECT order_id, sum(amount) AS refund_amount
    FROM raw.refunds
    GROUP BY order_id
) AS r USING (order_id)
WHERE o.order_date >= today() - 3
  AND o.status != 'new';

"""Orders: deduplicate raw orders and build dm.orders with refunds."""
from datetime import datetime

from airflow import DAG
from airflow.providers.common.sql.operators.sql import SQLExecuteQueryOperator

with DAG(
    dag_id="load_orders",
    schedule="0 3 * * *",
    start_date=datetime(2026, 1, 1),
    catchup=False,
    tags=["orders"],
) as dag:
    dedup = SQLExecuteQueryOperator(
        task_id="dedup_orders",
        conn_id="clickhouse",
        sql="""
            INSERT INTO stg.orders
            SELECT order_id, customer_id, status, amount, discount, order_date, updated_at
            FROM raw.orders FINAL
            WHERE order_date >= today() - 3
        """,
    )

    build = SQLExecuteQueryOperator(
        task_id="build_dm_orders",
        conn_id="clickhouse",
        sql="sql/dm_orders.sql",
    )

    dedup >> build

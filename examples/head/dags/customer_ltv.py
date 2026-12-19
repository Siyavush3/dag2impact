"""Customer lifetime value: orders joined with the CRM."""
from datetime import datetime

from airflow import DAG
from airflow.providers.common.sql.operators.sql import SQLExecuteQueryOperator

with DAG(
    dag_id="customer_ltv",
    schedule="0 4 * * 1",
    start_date=datetime(2026, 1, 1),
    catchup=False,
    tags=["crm"],
) as dag:
    ltv = SQLExecuteQueryOperator(
        task_id="build_customer_ltv",
        conn_id="clickhouse",
        sql="""
            INSERT INTO mart.customer_ltv (customer_id, email, ltv, updated_at)
            SELECT o.customer_id, c.email, sum(o.net_amount - o.refund_amount), now()
            FROM dm.orders AS o FINAL
            JOIN crm.customers AS c ON c.customer_id = o.customer_id
            GROUP BY o.customer_id, c.email
            HAVING sum(o.net_amount - o.refund_amount) > {{ params.min_ltv }}
        """,
        params={"min_ltv": 100},
    )

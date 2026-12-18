"""Daily revenue mart for the finance dashboard."""
from datetime import datetime

from airflow import DAG
from airflow.providers.common.sql.operators.sql import SQLExecuteQueryOperator
from airflow.sensors.external_task import ExternalTaskSensor

with DAG(
    dag_id="daily_revenue",
    schedule="@daily",
    start_date=datetime(2026, 1, 1),
    catchup=False,
    tags=["finance"],
) as dag:
    wait = ExternalTaskSensor(
        task_id="wait_orders",
        external_dag_id="load_orders",
        external_task_id="build_dm_orders",
    )

    revenue = SQLExecuteQueryOperator(
        task_id="build_daily_revenue",
        conn_id="clickhouse",
        sql="""
            INSERT INTO mart.daily_revenue (sale_date, orders_cnt, revenue)
            SELECT order_date, count(), sum(net_amount - refund_amount)
            FROM dm.orders FINAL
            WHERE order_date = yesterday() AND status != 'cancelled'
            GROUP BY order_date
        """,
    )

    wait >> revenue

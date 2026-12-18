"""Product events: daily counts per event type."""
from datetime import datetime

from airflow import DAG
from airflow.providers.common.sql.operators.sql import SQLExecuteQueryOperator

with DAG(
    dag_id="events_daily",
    schedule="@hourly",
    start_date=datetime(2026, 1, 1),
    catchup=False,
    tags=["product"],
) as dag:
    events = SQLExecuteQueryOperator(
        task_id="build_daily_events",
        conn_id="clickhouse",
        sql="""
            INSERT INTO mart.daily_events (event_date, event_type, events, users)
            SELECT toDate(event_time), event_type, count(), uniqExact(user_id)
            FROM raw.events
            WHERE event_time >= today()
            GROUP BY toDate(event_time), event_type
        """,
    )

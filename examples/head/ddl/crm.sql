-- PostgreSQL: the CRM source.

CREATE TABLE crm.customers (
    customer_id bigint PRIMARY KEY,
    email       varchar(255) NOT NULL,
    phone       varchar(20),
    country     char(2),
    created_at  timestamp NOT NULL DEFAULT now(),
    segment     text
);

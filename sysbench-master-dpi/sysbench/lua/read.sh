#!/bin/sh

./sysbench --db-driver=dm --dm-db=10.5.1.36:5236 --dm-user=SYSDBA --dm-password=SYSDBA_dm001 --table_size=500000 --tables=25 --events=0 --time=300 oltp_read_only cleanup --auto-inc=0 --threads=64 --percentile=95 --range-selects=0 --skip-trx=1 --report-interval=1
./sysbench --db-driver=dm --dm-db=10.5.1.36:5236 --dm-user=SYSDBA --dm-password=SYSDBA_dm001 --table_size=500000 --tables=25 --events=0 --time=300 oltp_read_only prepare --auto-inc=0
./sysbench --db-driver=dm --dm-db=10.5.1.36:5236 --dm-user=SYSDBA --dm-password=SYSDBA_dm001 --table_size=500000 --tables=25 --events=0 --time=300 oltp_read_only run --auto-inc=0 --threads=64 --percentile=95 --range-selects=0 --skip-trx=1 --report-interval=1

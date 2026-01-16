#!/bin/sh
./sysbench oltp_read_write.lua --tables=50 --table-size=500000 --db-driver=dm --dm-db=10.5.1.36:5236 --dm-user=SYSDBA --dm-password=SYSDBA_dm001 --auto-inc=0 --threads=64 --time=300 --report-interval=10 cleanup
./sysbench oltp_read_write.lua --tables=50 --table-size=500000 --db-driver=dm --dm-db=10.5.1.36:5236 --dm-user=SYSDBA --dm-password=SYSDBA_dm001 --auto-inc=0 --threads=64 --time=300 --report-interval=10 prepare
./sysbench oltp_read_write.lua --tables=50 --table-size=500000 --db-driver=dm --dm-db=10.5.1.36:5236 --dm-user=SYSDBA --dm-password=SYSDBA_dm001 --auto-inc=0 --threads=64 --time=300 --report-interval=10 run

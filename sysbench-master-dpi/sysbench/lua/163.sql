#!/bin/sh
./sysbench oltp_read_write.lua --tables=50 --table-size=500000 --db-driver=dm --dm-db=10.5.1.43:5236 --dm-user=SYSDBA --dm-password=DM@passwd2 --auto-inc=0 --threads=64 --time=300 --report-interval=10 cleanup
./sysbench oltp_read_write.lua --tables=50 --table-size=500000 --db-driver=dm --dm-db=10.5.1.43:5236 --dm-user=SYSDBA --dm-password=DM@passwd2 --auto-inc=0 --threads=64 --time=300 --report-interval=10 prepare
./sysbench oltp_read_write.lua --tables=50 --table-size=500000 --db-driver=dm --dm-db=10.5.1.43:5236 --dm-user=SYSDBA --dm-password=DM@passwd2 --auto-inc=0 --threads=64 --time=300 --report-interval=10 run

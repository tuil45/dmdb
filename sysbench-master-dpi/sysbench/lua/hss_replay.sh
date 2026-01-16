#!/bin/sh
./sysbench hss_replay.lua --db-driver=dm --dm-db=10.5.1.36:5236 --dm-user=hss --dm-password=Hss_dm001 --threads=128 --time=60 --report-interval=5 run

# 1. 先导出数据（只需执行一次）
python3 hss_export_data.py /tmp/hss_data.lua 10000

# 2. 运行测试
./sysbench hss_replay.lua --db-driver=dm --dm-db=10.5.1.36:5236 --dm-user=hss --dm-password=Hss_dm001 --threads=64 --time=300 --data-file=/tmp/hss_data.lua --report-interval=10 run

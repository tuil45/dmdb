# HSS 业务 SQL 回放测试

## 概述

`08_hss_replay.c` 是一个高性能的多线程数据库压力测试程序，模拟 HSS 业务的 SQL 查询场景。

## 功能特点

- 多线程并发测试
- 使用真实数据进行测试
- **数据按顺序循环访问**（非随机）
- **每条 SQL 算一个独立事务**（TPS = QPS）
- 统计 TPS（每秒事务数）和 QPS（每秒查询数）
- 实时监控和最终报告
- 5条 SQL 按顺序执行，模拟真实业务场景

## 测试的 SQL 语句

每条 SQL 都是一个独立的事务：

1. `SELECT id, imsu_id FROM impi WHERE "identity" = ?`
2. `SELECT id, type, barring_ind, user_state, implicit_set_id, psi_activ_ind, register_ind FROM impu WHERE "identity" = ?`
3. `SELECT id, user_state FROM impi_impu WHERE impi_id = ? AND impu_id = ?`
4. `SELECT scscf_name FROM imsu WHERE id = ?`
5. `SELECT count(a.id) FROM impu_visited_network a, visited_network b WHERE impu_id = ? AND a.visited_network_id = b.id AND b."identity" = ?`

## 数据访问模式

- **顺序访问**: 所有线程共享一个全局索引，按顺序循环访问数据文件中的记录
- **线程安全**: 使用互斥锁保证索引的原子性更新
- **循环使用**: 当索引到达数据末尾时，自动从头开始

## 使用方法

### 1. 准备数据

首先需要从数据库导出测试数据：

```bash
# 导出 10000 条记录到 /tmp/hss_data.txt
python3 sysbench/lua/hss_export_data_txt.py /tmp/hss_data.txt 10000
```

### 2. 编译程序

```bash
cd dm_dpi_wrapper
DM_HOME=/home/dmdba/dmdbms make
```

### 3. 运行测试

```bash
# 基本用法
./build/08_hss_replay [threads] [duration] [data_file]

# 参数说明：
#   threads    - 线程数（默认：64）
#   duration   - 测试时长（秒，默认：60）
#   data_file  - 数据文件路径（默认：/tmp/hss_data.txt）

# 示例：
# 64线程，测试60秒
export LD_LIBRARY_PATH=/home/dmdba/dmdbms/bin:./lib:$LD_LIBRARY_PATH
./build/08_hss_replay 64 60 /tmp/hss_data.txt

# 4线程，测试10秒
./build/08_hss_replay 4 10 /tmp/hss_data.txt

# 128线程，测试120秒
./build/08_hss_replay 128 120 /tmp/hss_data.txt
```

## 输出说明

### 实时监控输出

每5秒输出一次统计信息：

```
[   5s ] thds: 64 tps: 62719.04 qps: 62719.04 lat(ms,avg): 1.01 err/s: 0.00
```

- `thds`: 线程数
- `tps`: 每秒事务数（每条SQL算一个事务，所以 TPS = QPS）
- `qps`: 每秒查询数（实际执行的SQL数量）
- `lat(ms,avg)`: 平均延迟（毫秒，单条SQL的平均延迟）
- `err/s`: 每秒错误数

### 最终报告

测试结束后输出详细统计：

```
=== Test Results ===

SQL statistics:
  queries performed:
    read:                            3545850
    write:                           0
    other:                           0
    total:                           3545850
  transactions:                        709170 (11814.96 per sec.)
  queries:                             3545850 (59074.81 per sec.)
  ignored errors:                      0 (0.00 per sec.)

Throughput:
  events/s (eps):                      11814.9625
  time elapsed:                        60.0230s
  total number of events:              709170

Latency (ms):
  avg:                                 5.40
  sum:                                 3832123.85

Threads fairness:
  events (avg/stddev):                 11080.7812/0.00
  execution time (avg/stddev):         60.0230/0.00
```

## 性能数据

### 测试环境
- 数据库: 达梦 DM8
- 数据量: 10,000 条记录
- 测试时长: 60 秒

### 性能结果

**64线程测试:**
- TPS: ~61,340
- QPS: ~61,340（TPS = QPS，因为每条SQL算一个事务）
- 平均延迟: ~1.04ms
- 总查询数: 3,681,890

**4线程测试:**
- TPS: ~17,687
- QPS: ~17,687
- 平均延迟: ~0.22ms

## 性能对比

### C 程序 (08_hss_replay) - 当前版本
- TPS: ~61,340（每条SQL一个事务）
- QPS: ~61,340
- 平均延迟: ~1.04ms

### Sysbench Lua 脚本
- TPS: ~1,300（5条SQL一个事务）
- QPS: ~65,000
- 平均延迟: ~52ms

**结论**: C 程序的单SQL延迟约为 1ms，而 Lua 脚本的5条SQL总延迟约为 52ms。

## 配置说明

### 数据库连接

在 `08_hss_replay.c` 中修改以下常量：

```c
#define DM_HOST     "10.5.1.36:5236"
#define DM_USER     "hss"
#define DM_PASSWORD "Hss_dm001"
```

### 批处理大小

```c
#define BATCH_SIZE  10  // 每次循环执行的事务数
```

### 最大线程数和数据量

```c
#define MAX_THREADS         256     // 最大线程数
#define MAX_DATA_RECORDS    100000  // 最大数据记录数
```

## 故障排查

### 1. 连接失败

```
Thread 0: connection failed
```

**解决方法**：
- 检查数据库是否运行
- 验证连接参数（主机、端口、用户名、密码）
- 确保网络连通

### 2. 准备语句失败

```
Thread 0: prepare statement 0 failed: ...
```

**解决方法**：
- 检查表是否存在（impi, impu, impi_impu, imsu, impu_visited_network, visited_network）
- 验证字段名是否正确
- 检查用户权限

### 3. 数据文件加载失败

```
Cannot open data file: /tmp/hss_data.txt
```

**解决方法**：
- 运行数据导出脚本
- 检查文件路径和权限

### 4. 库文件找不到

```
error while loading shared libraries: libdmdpi.so
```

**解决方法**：
```bash
export LD_LIBRARY_PATH=/home/dmdba/dmdbms/bin:./lib:$LD_LIBRARY_PATH
```

## 注意事项

1. **数据准备**: 必须先运行数据导出脚本
2. **线程数**: 建议不超过 CPU 核心数的 2-4 倍
3. **测试时长**: 建议至少 60 秒以获得稳定的统计数据
4. **数据库负载**: 注意监控数据库服务器的 CPU、内存、IO 使用情况
5. **网络延迟**: 如果数据库在远程服务器，网络延迟会影响性能

## 相关文件

- `08_hss_replay.c` - 主程序
- `09_hss_test.c` - 连接和 SQL 测试程序
- `sysbench/lua/hss_export_data_txt.py` - 数据导出脚本
- `sysbench/lua/hss_replay.lua` - Sysbench Lua 版本（用于对比）

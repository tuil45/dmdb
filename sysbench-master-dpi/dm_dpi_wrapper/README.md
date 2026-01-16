# 达梦数据库 DPI 接口封装库

基于 sysbench 项目中的达梦 DPI 驱动实现，提供简洁易用的 C 语言数据库操作接口。

## ⚠️ 重要说明

**已修复的问题：**
1. ✅ 修复了 64 位系统编译问题（添加 `-DDM64` 宏定义）
2. ✅ 修复了 `07_connection_pool.c` 中的嵌套函数定义问题
3. ✅ 改进了缓冲区大小处理和错误处理

详细信息请查看 [CODE_REVIEW.md](CODE_REVIEW.md)

## 目录结构

```
dm_dpi_wrapper/
├── include/
│   ├── dm_wrapper.h      # 封装接口头文件
│   ├── DPI.h             # 达梦 DPI 原始头文件
│   ├── DPIext.h          # 达梦 DPI 扩展头文件
│   └── DPItypes.h        # 达梦 DPI 类型定义
├── src/
│   └── dm_wrapper.c      # 封装实现
├── examples/
│   ├── 00_debug_test.c         # 调试测试程序
│   ├── 01_basic_connect.c      # 基础连接示例
│   ├── 02_query_execute.c      # 查询执行示例
│   ├── 03_prepared_stmt.c      # 预处理语句示例
│   ├── 04_transaction.c        # 事务操作示例
│   ├── 05_batch_insert.c       # 批量插入示例
│   ├── 06_error_handling.c     # 错误处理示例
│   └── 07_connection_pool.c    # 连接池示例
├── Makefile
├── run_examples.sh       # 示例运行脚本
├── CODE_REVIEW.md        # 代码审查报告
└── README.md
```

## 编译

```bash
# 设置达梦安装路径（根据实际情况修改）
export DM_HOME=/home/dmdba/dmdbms

# 编译库和示例
make all

# 仅编译库
make lib

# 仅编译示例
make examples

# 清理
make clean
```

**注意：** 在 64 位系统上，Makefile 会自动添加 `-DDM64` 编译选项。

## 运行示例

### 方式一：使用运行脚本（推荐）

```bash
# 切换到 dmdba 用户
sudo -u dmdba bash

# 列出所有示例
./run_examples.sh --list

# 运行单个示例（使用编号）
./run_examples.sh 1

# 运行单个示例（使用名称）
./run_examples.sh 01_basic_connect

# 运行所有示例
./run_examples.sh --all
```

### 方式二：手动运行

```bash
# 设置库路径
export LD_LIBRARY_PATH=/home/dmdba/dmdbms/bin:./lib:$LD_LIBRARY_PATH

# 运行示例
./build/01_basic_connect
```

## 快速开始

```c
#include "dm_wrapper.h"

int main() {
    // 初始化环境
    dm_init();
    
    // 连接数据库
    dm_conn_t *conn = dm_connect("10.5.1.242:5236", "SYSDBA", "SYSDBA_dm001");
    if (!conn) {
        printf("连接失败\n");
        return 1;
    }
    
    // 执行查询
    dm_result_t *result = dm_query(conn, "SELECT * FROM test_table");
    if (result) {
        while (dm_fetch_row(result)) {
            printf("col1: %s\n", dm_get_string(result, 0));
        }
        dm_free_result(result);
    }
    
    // 断开连接
    dm_disconnect(conn);
    dm_cleanup();
    return 0;
}
```

## API 文档

### 环境初始化
- `dm_init()` - 初始化 DPI 环境
- `dm_cleanup()` - 清理 DPI 环境
- `dm_version()` - 获取库版本

### 连接管理
- `dm_connect()` - 建立数据库连接（简单方式）
- `dm_connect_with_config()` - 使用配置结构连接
- `dm_disconnect()` - 断开连接
- `dm_reconnect()` - 重新连接
- `dm_is_connected()` - 检查连接状态
- `dm_set_autocommit()` - 设置自动提交模式
- `dm_ping()` - Ping 服务器
- `dm_server_version()` - 获取服务器版本

### 查询执行
- `dm_query()` - 执行 SQL 查询（SELECT）
- `dm_execute()` - 执行非查询 SQL（INSERT/UPDATE/DELETE）

### 预处理语句
- `dm_prepare()` - 准备预处理语句
- `dm_bind_int()` - 绑定整数参数
- `dm_bind_bigint()` - 绑定长整数参数
- `dm_bind_double()` - 绑定浮点参数
- `dm_bind_string()` - 绑定字符串参数
- `dm_bind_binary()` - 绑定二进制参数
- `dm_bind_null()` - 绑定 NULL 值
- `dm_stmt_query()` - 执行预处理查询
- `dm_stmt_execute()` - 执行预处理语句
- `dm_stmt_close()` - 关闭预处理语句

### 结果处理
- `dm_fetch_row()` - 获取下一行
- `dm_num_fields()` - 获取列数
- `dm_num_rows()` - 获取行数
- `dm_get_column_info()` - 获取列信息
- `dm_get_string()` - 获取字符串值
- `dm_get_int()` - 获取整数值
- `dm_get_bigint()` - 获取长整数值
- `dm_get_double()` - 获取浮点值
- `dm_get_binary()` - 获取二进制数据
- `dm_is_null()` - 检查是否为 NULL
- `dm_free_result()` - 释放结果集

### 事务控制
- `dm_begin()` - 开始事务
- `dm_commit()` - 提交事务
- `dm_rollback()` - 回滚事务

### 批量操作
- `dm_batch_begin()` - 开始批量插入
- `dm_batch_add_row()` - 添加批量数据行
- `dm_batch_execute()` - 执行批量插入

### 错误处理
- `dm_errno()` - 获取错误码
- `dm_error()` - 获取错误信息
- `dm_get_error_info()` - 获取详细错误信息

### 工具函数
- `dm_escape_string()` - 转义字符串（防止 SQL 注入）

## 示例说明

1. **01_basic_connect** - 演示基础连接、断开、重连等操作
2. **02_query_execute** - 演示 SQL 查询和执行操作
3. **03_prepared_stmt** - 演示预处理语句的使用
4. **04_transaction** - 演示事务操作和转账场景
5. **05_batch_insert** - 演示批量插入的性能对比
6. **06_error_handling** - 演示各种错误处理场景
7. **07_connection_pool** - 演示简单连接池的实现和多线程使用

## 测试结果

所有示例程序已通过测试：

- ✅ 01_basic_connect - 基础连接测试通过
- ✅ 02_query_execute - 查询执行测试通过
- ✅ 03_prepared_stmt - 预处理语句测试通过
- ✅ 04_transaction - 事务操作测试通过
- ✅ 05_batch_insert - 批量插入测试通过
- ✅ 06_error_handling - 错误处理测试通过
- ✅ 07_connection_pool - 连接池测试通过

## 故障排除

### 编译错误：找不到 libdmdpi

确保设置了正确的 `DM_HOME` 环境变量：
```bash
export DM_HOME=/home/dmdba/dmdbms
```

### 运行时段错误

确保使用了 `-DDM64` 编译选项（Makefile 已包含）。

### 权限错误

示例程序需要以 `dmdba` 用户运行：
```bash
sudo -u dmdba bash
```

## 许可证

本项目基于 sysbench 项目，遵循 GPL-2.0 许可证。

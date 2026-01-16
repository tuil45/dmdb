/*
 * 达梦数据库 DPI 接口封装
 * 提供简洁易用的 C 语言数据库操作接口
 */

#ifndef DM_WRAPPER_H
#define DM_WRAPPER_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 错误码定义 */
typedef enum {
    DM_OK = 0,
    DM_ERR_INIT = -1,
    DM_ERR_CONNECT = -2,
    DM_ERR_QUERY = -3,
    DM_ERR_PREPARE = -4,
    DM_ERR_BIND = -5,
    DM_ERR_EXECUTE = -6,
    DM_ERR_FETCH = -7,
    DM_ERR_MEMORY = -8,
    DM_ERR_INVALID_PARAM = -9,
    DM_ERR_TRANSACTION = -10
} dm_error_t;

/* 数据类型定义 */
typedef enum {
    DM_TYPE_NULL = 0,
    DM_TYPE_INT,
    DM_TYPE_BIGINT,
    DM_TYPE_FLOAT,
    DM_TYPE_DOUBLE,
    DM_TYPE_STRING,
    DM_TYPE_BINARY,
    DM_TYPE_DATE,
    DM_TYPE_TIME,
    DM_TYPE_TIMESTAMP
} dm_data_type_t;

/* 连接配置 */
typedef struct {
    const char *host;           /* 主机地址，如 "localhost:5236" */
    const char *user;           /* 用户名 */
    const char *password;       /* 密码 */
    bool auto_commit;           /* 是否自动提交 */
    int connect_timeout;        /* 连接超时(秒)，0表示默认 */
    int read_timeout;           /* 读取超时(秒)，0表示默认 */
} dm_config_t;

/* 连接句柄 */
typedef struct dm_conn dm_conn_t;

/* 预处理语句句柄 */
typedef struct dm_stmt dm_stmt_t;

/* 结果集句柄 */
typedef struct dm_result dm_result_t;

/* 列信息 */
typedef struct {
    char name[128];
    dm_data_type_t type;
    int precision;
    int scale;
    bool nullable;
} dm_column_info_t;

/* 错误信息 */
typedef struct {
    int code;
    char message[512];
    char sql_state[16];
} dm_error_info_t;

/*============================================================================
 * 环境初始化与清理
 *============================================================================*/

/**
 * 初始化 DPI 环境
 * @return DM_OK 成功，其他值失败
 */
dm_error_t dm_init(void);

/**
 * 清理 DPI 环境
 */
void dm_cleanup(void);

/**
 * 获取库版本信息
 * @return 版本字符串
 */
const char* dm_version(void);

/*============================================================================
 * 连接管理
 *============================================================================*/

/**
 * 使用简单参数连接数据库
 * @param host 主机地址，格式 "ip:port"
 * @param user 用户名
 * @param password 密码
 * @return 连接句柄，失败返回 NULL
 */
dm_conn_t* dm_connect(const char *host, const char *user, const char *password);

/**
 * 使用配置结构连接数据库
 * @param config 连接配置
 * @return 连接句柄，失败返回 NULL
 */
dm_conn_t* dm_connect_with_config(const dm_config_t *config);

/**
 * 断开数据库连接
 * @param conn 连接句柄
 */
void dm_disconnect(dm_conn_t *conn);

/**
 * 重新连接数据库
 * @param conn 连接句柄
 * @return DM_OK 成功
 */
dm_error_t dm_reconnect(dm_conn_t *conn);

/**
 * 检查连接是否有效
 * @param conn 连接句柄
 * @return true 有效，false 无效
 */
bool dm_is_connected(dm_conn_t *conn);

/**
 * 设置自动提交模式
 * @param conn 连接句柄
 * @param auto_commit 是否自动提交
 * @return DM_OK 成功
 */
dm_error_t dm_set_autocommit(dm_conn_t *conn, bool auto_commit);

/*============================================================================
 * 直接查询执行
 *============================================================================*/

/**
 * 执行查询语句（SELECT）
 * @param conn 连接句柄
 * @param sql SQL 语句
 * @return 结果集句柄，失败返回 NULL
 */
dm_result_t* dm_query(dm_conn_t *conn, const char *sql);

/**
 * 执行非查询语句（INSERT/UPDATE/DELETE）
 * @param conn 连接句柄
 * @param sql SQL 语句
 * @return 影响的行数，失败返回 -1
 */
int64_t dm_execute(dm_conn_t *conn, const char *sql);

/*============================================================================
 * 预处理语句
 *============================================================================*/

/**
 * 准备预处理语句
 * @param conn 连接句柄
 * @param sql SQL 语句，参数使用 :1, :2 等占位符
 * @return 语句句柄，失败返回 NULL
 */
dm_stmt_t* dm_prepare(dm_conn_t *conn, const char *sql);

/**
 * 绑定整数参数
 */
dm_error_t dm_bind_int(dm_stmt_t *stmt, int index, int value);

/**
 * 绑定长整数参数
 */
dm_error_t dm_bind_bigint(dm_stmt_t *stmt, int index, int64_t value);

/**
 * 绑定浮点参数
 */
dm_error_t dm_bind_double(dm_stmt_t *stmt, int index, double value);

/**
 * 绑定字符串参数
 */
dm_error_t dm_bind_string(dm_stmt_t *stmt, int index, const char *value);

/**
 * 绑定二进制参数
 */
dm_error_t dm_bind_binary(dm_stmt_t *stmt, int index, const void *data, size_t len);

/**
 * 绑定 NULL 值
 */
dm_error_t dm_bind_null(dm_stmt_t *stmt, int index);

/**
 * 执行预处理语句（查询）
 * @return 结果集句柄
 */
dm_result_t* dm_stmt_query(dm_stmt_t *stmt);

/**
 * 执行预处理语句（非查询）
 * @return 影响的行数，失败返回 -1
 */
int64_t dm_stmt_execute(dm_stmt_t *stmt);

/**
 * 关闭预处理语句
 */
void dm_stmt_close(dm_stmt_t *stmt);

/*============================================================================
 * 结果集处理
 *============================================================================*/

/**
 * 获取下一行数据
 * @return true 成功获取，false 无更多数据
 */
bool dm_fetch_row(dm_result_t *result);

/**
 * 获取结果集列数
 */
int dm_num_fields(dm_result_t *result);

/**
 * 获取结果集行数（已获取的行数）
 */
int64_t dm_num_rows(dm_result_t *result);

/**
 * 获取列信息
 */
dm_error_t dm_get_column_info(dm_result_t *result, int index, dm_column_info_t *info);

/**
 * 获取字符串值
 * @param result 结果集
 * @param col_index 列索引（从0开始）
 * @return 字符串值，NULL 表示空值
 */
const char* dm_get_string(dm_result_t *result, int col_index);

/**
 * 获取整数值
 */
int dm_get_int(dm_result_t *result, int col_index);

/**
 * 获取长整数值
 */
int64_t dm_get_bigint(dm_result_t *result, int col_index);

/**
 * 获取浮点值
 */
double dm_get_double(dm_result_t *result, int col_index);

/**
 * 获取二进制数据
 * @param len 输出参数，返回数据长度
 * @return 数据指针
 */
const void* dm_get_binary(dm_result_t *result, int col_index, size_t *len);

/**
 * 检查值是否为 NULL
 */
bool dm_is_null(dm_result_t *result, int col_index);

/**
 * 释放结果集
 */
void dm_free_result(dm_result_t *result);

/*============================================================================
 * 事务控制
 *============================================================================*/

/**
 * 开始事务
 */
dm_error_t dm_begin(dm_conn_t *conn);

/**
 * 提交事务
 */
dm_error_t dm_commit(dm_conn_t *conn);

/**
 * 回滚事务
 */
dm_error_t dm_rollback(dm_conn_t *conn);

/*============================================================================
 * 批量操作
 *============================================================================*/

/**
 * 开始批量插入
 * @param conn 连接句柄
 * @param table 表名
 * @param columns 列名数组
 * @param num_columns 列数
 * @return 语句句柄
 */
dm_stmt_t* dm_batch_begin(dm_conn_t *conn, const char *table, 
                          const char **columns, int num_columns);

/**
 * 添加批量数据行
 */
dm_error_t dm_batch_add_row(dm_stmt_t *stmt);

/**
 * 执行批量插入
 * @return 插入的行数
 */
int64_t dm_batch_execute(dm_stmt_t *stmt);

/*============================================================================
 * 错误处理
 *============================================================================*/

/**
 * 获取最后一次错误码
 */
int dm_errno(dm_conn_t *conn);

/**
 * 获取最后一次错误信息
 */
const char* dm_error(dm_conn_t *conn);

/**
 * 获取详细错误信息
 */
dm_error_t dm_get_error_info(dm_conn_t *conn, dm_error_info_t *info);

/*============================================================================
 * 工具函数
 *============================================================================*/

/**
 * 转义字符串（防止 SQL 注入）
 * @param conn 连接句柄
 * @param src 源字符串
 * @param dst 目标缓冲区
 * @param dst_size 缓冲区大小
 * @return 转义后的字符串长度
 */
size_t dm_escape_string(dm_conn_t *conn, const char *src, char *dst, size_t dst_size);

/**
 * 获取服务器版本
 */
const char* dm_server_version(dm_conn_t *conn);

/**
 * Ping 服务器
 * @return DM_OK 连接正常
 */
dm_error_t dm_ping(dm_conn_t *conn);

#ifdef __cplusplus
}
#endif

#endif /* DM_WRAPPER_H */

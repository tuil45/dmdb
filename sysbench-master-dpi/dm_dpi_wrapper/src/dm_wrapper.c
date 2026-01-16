/*
 * 达梦数据库 DPI 接口封装实现
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "dm_wrapper.h"
#include "DPI.h"
#include "DPIext.h"
#include "DPItypes.h"

#define DM_WRAPPER_VERSION "1.0.0"
#define MAX_BIND_PARAMS 256
#define MAX_COLUMNS 256
#define DEFAULT_BUFFER_SIZE 4096

/* 内部连接结构 */
struct dm_conn {
    dhenv env;
    dhcon hdbc;
    char host[256];
    char user[128];
    char password[128];
    bool auto_commit;
    bool connected;
    dm_error_info_t last_error;
};

/* 绑定参数结构 */
typedef struct {
    dm_data_type_t type;
    union {
        int int_val;
        int64_t bigint_val;
        double double_val;
        struct {
            char *data;
            size_t len;
        } str_val;
    } value;
    slength ind;
    bool is_null;
} dm_bind_param_t;

/* 内部预处理语句结构 */
struct dm_stmt {
    dm_conn_t *conn;
    dhstmt hstmt;
    char *sql;
    dm_bind_param_t params[MAX_BIND_PARAMS];
    int num_params;
    bool is_query;
};

/* 列值结构 */
typedef struct {
    dm_data_type_t type;
    char *data;
    size_t len;
    size_t buf_size;
    slength indicator;
    bool is_null;
} dm_column_value_t;

/* 内部结果集结构 */
struct dm_result {
    dm_conn_t *conn;
    dhstmt hstmt;
    int num_fields;
    int64_t num_rows;
    dm_column_info_t *columns;
    dm_column_value_t *values;
    bool own_stmt;  /* 是否拥有语句句柄 */
};

/* 全局环境句柄 */
static dhenv g_env = NULL;
static bool g_initialized = false;

/* 内部辅助函数声明 */
static void set_error(dm_conn_t *conn, int code, const char *msg);
static void get_dpi_error(sdint2 hndl_type, dhandle hndl, dm_error_info_t *info);
static dm_data_type_t sql_type_to_dm_type(sdint2 sql_type);


/*============================================================================
 * 环境初始化与清理
 *============================================================================*/

dm_error_t dm_init(void)
{
    DPIRETURN rc;
    
    if (g_initialized) {
        return DM_OK;
    }
    
    rc = dpi_alloc_env(&g_env);
    if (rc != DSQL_SUCCESS || g_env == NULL) {
        return DM_ERR_INIT;
    }
    
    g_initialized = true;
    return DM_OK;
}

void dm_cleanup(void)
{
    if (g_initialized && g_env != NULL) {
        dpi_free_env(g_env);
        g_env = NULL;
        g_initialized = false;
    }
}

const char* dm_version(void)
{
    return DM_WRAPPER_VERSION;
}

/*============================================================================
 * 连接管理
 *============================================================================*/

dm_conn_t* dm_connect(const char *host, const char *user, const char *password)
{
    dm_config_t config = {
        .host = host,
        .user = user,
        .password = password,
        .auto_commit = false,
        .connect_timeout = 0,
        .read_timeout = 0
    };
    return dm_connect_with_config(&config);
}

dm_conn_t* dm_connect_with_config(const dm_config_t *config)
{
    DPIRETURN rc;
    dm_conn_t *conn;
    
    if (!config || !config->host || !config->user || !config->password) {
        return NULL;
    }
    
    /* 确保环境已初始化 */
    if (!g_initialized) {
        if (dm_init() != DM_OK) {
            return NULL;
        }
    }
    
    conn = (dm_conn_t *)calloc(1, sizeof(dm_conn_t));
    if (!conn) {
        return NULL;
    }
    
    strncpy(conn->host, config->host, sizeof(conn->host) - 1);
    strncpy(conn->user, config->user, sizeof(conn->user) - 1);
    strncpy(conn->password, config->password, sizeof(conn->password) - 1);
    conn->auto_commit = config->auto_commit;
    
    /* 分配连接句柄 */
    rc = dpi_alloc_con(g_env, &conn->hdbc);
    if (rc != DSQL_SUCCESS) {
        set_error(conn, DM_ERR_CONNECT, "分配连接句柄失败");
        free(conn);
        return NULL;
    }
    
    /* 设置自动提交模式 */
    if (conn->auto_commit) {
        dpi_set_con_attr(conn->hdbc, DSQL_ATTR_AUTOCOMMIT, 
                         (dpointer)DSQL_AUTOCOMMIT_ON, 0);
    } else {
        dpi_set_con_attr(conn->hdbc, DSQL_ATTR_AUTOCOMMIT, 
                         (dpointer)DSQL_AUTOCOMMIT_OFF, 0);
    }
    
    /* 登录数据库 */
    rc = dpi_login(conn->hdbc, (sdbyte *)conn->host, 
                   (sdbyte *)conn->user, (sdbyte *)conn->password);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        get_dpi_error(DSQL_HANDLE_DBC, conn->hdbc, &conn->last_error);
        dpi_free_con(conn->hdbc);
        free(conn);
        return NULL;
    }
    
    conn->connected = true;
    return conn;
}

void dm_disconnect(dm_conn_t *conn)
{
    if (!conn) return;
    
    if (conn->connected && conn->hdbc) {
        dpi_logout(conn->hdbc);
        dpi_free_con(conn->hdbc);
    }
    
    free(conn);
}

dm_error_t dm_reconnect(dm_conn_t *conn)
{
    DPIRETURN rc;
    
    if (!conn) return DM_ERR_INVALID_PARAM;
    
    /* 先断开现有连接 */
    if (conn->connected && conn->hdbc) {
        dpi_logout(conn->hdbc);
    }
    
    /* 重新设置自动提交 */
    if (conn->auto_commit) {
        dpi_set_con_attr(conn->hdbc, DSQL_ATTR_AUTOCOMMIT, 
                         (dpointer)DSQL_AUTOCOMMIT_ON, 0);
    } else {
        dpi_set_con_attr(conn->hdbc, DSQL_ATTR_AUTOCOMMIT, 
                         (dpointer)DSQL_AUTOCOMMIT_OFF, 0);
    }
    
    /* 重新登录 */
    rc = dpi_login(conn->hdbc, (sdbyte *)conn->host, 
                   (sdbyte *)conn->user, (sdbyte *)conn->password);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        get_dpi_error(DSQL_HANDLE_DBC, conn->hdbc, &conn->last_error);
        conn->connected = false;
        return DM_ERR_CONNECT;
    }
    
    conn->connected = true;
    return DM_OK;
}

bool dm_is_connected(dm_conn_t *conn)
{
    return conn && conn->connected;
}

dm_error_t dm_set_autocommit(dm_conn_t *conn, bool auto_commit)
{
    DPIRETURN rc;
    
    if (!conn || !conn->connected) return DM_ERR_INVALID_PARAM;
    
    rc = dpi_set_con_attr(conn->hdbc, DSQL_ATTR_AUTOCOMMIT,
                          auto_commit ? (dpointer)DSQL_AUTOCOMMIT_ON 
                                      : (dpointer)DSQL_AUTOCOMMIT_OFF, 0);
    if (rc != DSQL_SUCCESS) {
        get_dpi_error(DSQL_HANDLE_DBC, conn->hdbc, &conn->last_error);
        return DM_ERR_EXECUTE;
    }
    
    conn->auto_commit = auto_commit;
    return DM_OK;
}


/*============================================================================
 * 直接查询执行
 *============================================================================*/

dm_result_t* dm_query(dm_conn_t *conn, const char *sql)
{
    DPIRETURN rc;
    dm_result_t *result;
    dhstmt hstmt;
    sdint2 col_cnt;
    int i;
    
    if (!conn || !conn->connected || !sql) return NULL;
    
    /* 分配语句句柄 */
    rc = dpi_alloc_stmt(conn->hdbc, &hstmt);
    if (rc != DSQL_SUCCESS) {
        get_dpi_error(DSQL_HANDLE_DBC, conn->hdbc, &conn->last_error);
        return NULL;
    }
    
    /* 执行查询 */
    rc = dpi_exec_direct(hstmt, (sdbyte *)sql);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        get_dpi_error(DSQL_HANDLE_STMT, hstmt, &conn->last_error);
        dpi_free_stmt(hstmt);
        return NULL;
    }
    
    /* 获取列数 */
    rc = dpi_number_columns(hstmt, &col_cnt);
    if (rc != DSQL_SUCCESS) {
        get_dpi_error(DSQL_HANDLE_STMT, hstmt, &conn->last_error);
        dpi_free_stmt(hstmt);
        return NULL;
    }
    
    /* 创建结果集 */
    result = (dm_result_t *)calloc(1, sizeof(dm_result_t));
    if (!result) {
        dpi_free_stmt(hstmt);
        return NULL;
    }
    
    result->conn = conn;
    result->hstmt = hstmt;
    result->num_fields = col_cnt;
    result->num_rows = 0;
    result->own_stmt = true;
    
    /* 分配列信息和值数组 */
    result->columns = (dm_column_info_t *)calloc(col_cnt, sizeof(dm_column_info_t));
    result->values = (dm_column_value_t *)calloc(col_cnt, sizeof(dm_column_value_t));
    
    if (!result->columns || !result->values) {
        dm_free_result(result);
        return NULL;
    }
    
    /* 获取列信息并绑定 */
    for (i = 0; i < col_cnt; i++) {
        sdbyte name[128];
        sdint2 name_len, sql_type, dec_digits, nullable;
        ulength col_sz;
        
        rc = dpi_desc_column(hstmt, i + 1, name, sizeof(name), &name_len,
                             &sql_type, &col_sz, &dec_digits, &nullable);
        if (rc != DSQL_SUCCESS) {
            get_dpi_error(DSQL_HANDLE_STMT, hstmt, &conn->last_error);
            dm_free_result(result);
            return NULL;
        }
        
        strncpy(result->columns[i].name, (char *)name, sizeof(result->columns[i].name) - 1);
        result->columns[i].type = sql_type_to_dm_type(sql_type);
        result->columns[i].precision = (int)col_sz;
        result->columns[i].scale = dec_digits;
        result->columns[i].nullable = (nullable == DSQL_NULLABLE);
        
        /* 分配值缓冲区 - 确保合理的缓冲区大小 */
        result->values[i].type = result->columns[i].type;
        if (col_sz > 0 && col_sz < 65536) {
            result->values[i].buf_size = col_sz + 1;
        } else {
            result->values[i].buf_size = DEFAULT_BUFFER_SIZE;
        }
        result->values[i].data = (char *)calloc(1, result->values[i].buf_size);
        
        if (!result->values[i].data) {
            dm_free_result(result);
            return NULL;
        }
        
        /* 绑定列 */
        rc = dpi_bind_col(hstmt, i + 1, DSQL_C_NCHAR, result->values[i].data,
                          result->values[i].buf_size, &result->values[i].indicator);
        if (rc != DSQL_SUCCESS) {
            get_dpi_error(DSQL_HANDLE_STMT, hstmt, &conn->last_error);
            dm_free_result(result);
            return NULL;
        }
    }
    
    return result;
}

int64_t dm_execute(dm_conn_t *conn, const char *sql)
{
    DPIRETURN rc;
    dhstmt hstmt;
    sdint8 row_count = 0;
    
    if (!conn || !conn->connected || !sql) return -1;
    
    rc = dpi_alloc_stmt(conn->hdbc, &hstmt);
    if (rc != DSQL_SUCCESS) {
        get_dpi_error(DSQL_HANDLE_DBC, conn->hdbc, &conn->last_error);
        return -1;
    }
    
    rc = dpi_exec_direct(hstmt, (sdbyte *)sql);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        get_dpi_error(DSQL_HANDLE_STMT, hstmt, &conn->last_error);
        dpi_free_stmt(hstmt);
        return -1;
    }
    
    rc = dpi_row_count(hstmt, &row_count);
    dpi_free_stmt(hstmt);
    
    return (int64_t)row_count;
}

/*============================================================================
 * 预处理语句
 *============================================================================*/

dm_stmt_t* dm_prepare(dm_conn_t *conn, const char *sql)
{
    DPIRETURN rc;
    dm_stmt_t *stmt;
    
    if (!conn || !conn->connected || !sql) return NULL;
    
    stmt = (dm_stmt_t *)calloc(1, sizeof(dm_stmt_t));
    if (!stmt) return NULL;
    
    stmt->conn = conn;
    stmt->sql = strdup(sql);
    if (!stmt->sql) {
        free(stmt);
        return NULL;
    }
    
    /* 判断是否为查询语句 */
    const char *p = sql;
    while (*p && isspace(*p)) p++;
    stmt->is_query = (strncasecmp(p, "SELECT", 6) == 0 || 
                      strncasecmp(p, "WITH", 4) == 0);
    
    rc = dpi_alloc_stmt(conn->hdbc, &stmt->hstmt);
    if (rc != DSQL_SUCCESS) {
        get_dpi_error(DSQL_HANDLE_DBC, conn->hdbc, &conn->last_error);
        free(stmt->sql);
        free(stmt);
        return NULL;
    }
    
    rc = dpi_prepare(stmt->hstmt, (sdbyte *)sql);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        get_dpi_error(DSQL_HANDLE_STMT, stmt->hstmt, &conn->last_error);
        dpi_free_stmt(stmt->hstmt);
        free(stmt->sql);
        free(stmt);
        return NULL;
    }
    
    return stmt;
}

dm_error_t dm_bind_int(dm_stmt_t *stmt, int index, int value)
{
    DPIRETURN rc;
    
    if (!stmt || index < 1 || index > MAX_BIND_PARAMS) 
        return DM_ERR_INVALID_PARAM;
    
    int idx = index - 1;
    stmt->params[idx].type = DM_TYPE_INT;
    stmt->params[idx].value.int_val = value;
    stmt->params[idx].is_null = false;
    stmt->params[idx].ind = 0;
    
    if (index > stmt->num_params) stmt->num_params = index;
    
    rc = dpi_bind_param(stmt->hstmt, index, DSQL_PARAM_INPUT,
                        DSQL_C_SLONG, DSQL_INT, 0, 0,
                        &stmt->params[idx].value.int_val, 0, 
                        &stmt->params[idx].ind);
    
    return (rc == DSQL_SUCCESS || rc == DSQL_SUCCESS_WITH_INFO) ? DM_OK : DM_ERR_BIND;
}

dm_error_t dm_bind_bigint(dm_stmt_t *stmt, int index, int64_t value)
{
    DPIRETURN rc;
    
    if (!stmt || index < 1 || index > MAX_BIND_PARAMS) 
        return DM_ERR_INVALID_PARAM;
    
    int idx = index - 1;
    stmt->params[idx].type = DM_TYPE_BIGINT;
    stmt->params[idx].value.bigint_val = value;
    stmt->params[idx].is_null = false;
    stmt->params[idx].ind = 0;
    
    if (index > stmt->num_params) stmt->num_params = index;
    
    rc = dpi_bind_param(stmt->hstmt, index, DSQL_PARAM_INPUT,
                        DSQL_C_SBIGINT, DSQL_BIGINT, 0, 0,
                        &stmt->params[idx].value.bigint_val, 0, 
                        &stmt->params[idx].ind);
    
    return (rc == DSQL_SUCCESS || rc == DSQL_SUCCESS_WITH_INFO) ? DM_OK : DM_ERR_BIND;
}

dm_error_t dm_bind_double(dm_stmt_t *stmt, int index, double value)
{
    DPIRETURN rc;
    
    if (!stmt || index < 1 || index > MAX_BIND_PARAMS) 
        return DM_ERR_INVALID_PARAM;
    
    int idx = index - 1;
    stmt->params[idx].type = DM_TYPE_DOUBLE;
    stmt->params[idx].value.double_val = value;
    stmt->params[idx].is_null = false;
    stmt->params[idx].ind = 0;
    
    if (index > stmt->num_params) stmt->num_params = index;
    
    rc = dpi_bind_param(stmt->hstmt, index, DSQL_PARAM_INPUT,
                        DSQL_C_DOUBLE, DSQL_DOUBLE, 0, 0,
                        &stmt->params[idx].value.double_val, 0, 
                        &stmt->params[idx].ind);
    
    return (rc == DSQL_SUCCESS || rc == DSQL_SUCCESS_WITH_INFO) ? DM_OK : DM_ERR_BIND;
}

dm_error_t dm_bind_string(dm_stmt_t *stmt, int index, const char *value)
{
    DPIRETURN rc;
    
    if (!stmt || index < 1 || index > MAX_BIND_PARAMS) 
        return DM_ERR_INVALID_PARAM;
    
    int idx = index - 1;
    
    /* 释放旧的字符串 */
    if (stmt->params[idx].type == DM_TYPE_STRING && 
        stmt->params[idx].value.str_val.data) {
        free(stmt->params[idx].value.str_val.data);
    }
    
    stmt->params[idx].type = DM_TYPE_STRING;
    if (value) {
        stmt->params[idx].value.str_val.len = strlen(value);
        stmt->params[idx].value.str_val.data = strdup(value);
        stmt->params[idx].is_null = false;
        stmt->params[idx].ind = stmt->params[idx].value.str_val.len;
    } else {
        stmt->params[idx].value.str_val.data = NULL;
        stmt->params[idx].value.str_val.len = 0;
        stmt->params[idx].is_null = true;
        stmt->params[idx].ind = DSQL_NULL_DATA;
    }
    
    if (index > stmt->num_params) stmt->num_params = index;
    
    rc = dpi_bind_param(stmt->hstmt, index, DSQL_PARAM_INPUT,
                        DSQL_C_NCHAR, DSQL_CHAR, 
                        stmt->params[idx].value.str_val.len, 0,
                        stmt->params[idx].value.str_val.data,
                        stmt->params[idx].value.str_val.len, 
                        &stmt->params[idx].ind);
    
    return (rc == DSQL_SUCCESS || rc == DSQL_SUCCESS_WITH_INFO) ? DM_OK : DM_ERR_BIND;
}

dm_error_t dm_bind_binary(dm_stmt_t *stmt, int index, const void *data, size_t len)
{
    DPIRETURN rc;
    
    if (!stmt || index < 1 || index > MAX_BIND_PARAMS) 
        return DM_ERR_INVALID_PARAM;
    
    int idx = index - 1;
    
    if (stmt->params[idx].type == DM_TYPE_BINARY && 
        stmt->params[idx].value.str_val.data) {
        free(stmt->params[idx].value.str_val.data);
    }
    
    stmt->params[idx].type = DM_TYPE_BINARY;
    if (data && len > 0) {
        stmt->params[idx].value.str_val.data = malloc(len);
        if (!stmt->params[idx].value.str_val.data) return DM_ERR_MEMORY;
        memcpy(stmt->params[idx].value.str_val.data, data, len);
        stmt->params[idx].value.str_val.len = len;
        stmt->params[idx].is_null = false;
        stmt->params[idx].ind = len;
    } else {
        stmt->params[idx].value.str_val.data = NULL;
        stmt->params[idx].value.str_val.len = 0;
        stmt->params[idx].is_null = true;
        stmt->params[idx].ind = DSQL_NULL_DATA;
    }
    
    if (index > stmt->num_params) stmt->num_params = index;
    
    rc = dpi_bind_param(stmt->hstmt, index, DSQL_PARAM_INPUT,
                        DSQL_C_BINARY, DSQL_BINARY, len, 0,
                        stmt->params[idx].value.str_val.data, len, 
                        &stmt->params[idx].ind);
    
    return (rc == DSQL_SUCCESS || rc == DSQL_SUCCESS_WITH_INFO) ? DM_OK : DM_ERR_BIND;
}

dm_error_t dm_bind_null(dm_stmt_t *stmt, int index)
{
    DPIRETURN rc;
    
    if (!stmt || index < 1 || index > MAX_BIND_PARAMS) 
        return DM_ERR_INVALID_PARAM;
    
    int idx = index - 1;
    stmt->params[idx].is_null = true;
    stmt->params[idx].ind = DSQL_NULL_DATA;
    
    if (index > stmt->num_params) stmt->num_params = index;
    
    rc = dpi_bind_param(stmt->hstmt, index, DSQL_PARAM_INPUT,
                        DSQL_C_NCHAR, DSQL_CHAR, 0, 0,
                        NULL, 0, &stmt->params[idx].ind);
    
    return (rc == DSQL_SUCCESS || rc == DSQL_SUCCESS_WITH_INFO) ? DM_OK : DM_ERR_BIND;
}

dm_result_t* dm_stmt_query(dm_stmt_t *stmt)
{
    DPIRETURN rc;
    dm_result_t *result;
    sdint2 col_cnt;
    int i;
    
    if (!stmt || !stmt->conn) return NULL;
    
    rc = dpi_exec(stmt->hstmt);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        get_dpi_error(DSQL_HANDLE_STMT, stmt->hstmt, &stmt->conn->last_error);
        return NULL;
    }
    
    rc = dpi_number_columns(stmt->hstmt, &col_cnt);
    if (rc != DSQL_SUCCESS || col_cnt == 0) {
        return NULL;
    }
    
    result = (dm_result_t *)calloc(1, sizeof(dm_result_t));
    if (!result) return NULL;
    
    result->conn = stmt->conn;
    result->hstmt = stmt->hstmt;
    result->num_fields = col_cnt;
    result->own_stmt = false;  /* 不拥有语句句柄 */
    
    result->columns = (dm_column_info_t *)calloc(col_cnt, sizeof(dm_column_info_t));
    result->values = (dm_column_value_t *)calloc(col_cnt, sizeof(dm_column_value_t));
    
    if (!result->columns || !result->values) {
        dm_free_result(result);
        return NULL;
    }
    
    for (i = 0; i < col_cnt; i++) {
        sdbyte name[128];
        sdint2 name_len, sql_type, dec_digits, nullable;
        ulength col_sz;
        
        rc = dpi_desc_column(stmt->hstmt, i + 1, name, sizeof(name), &name_len,
                             &sql_type, &col_sz, &dec_digits, &nullable);
        if (rc != DSQL_SUCCESS) continue;
        
        strncpy(result->columns[i].name, (char *)name, sizeof(result->columns[i].name) - 1);
        result->columns[i].type = sql_type_to_dm_type(sql_type);
        result->columns[i].precision = (int)col_sz;
        result->columns[i].scale = dec_digits;
        result->columns[i].nullable = (nullable == DSQL_NULLABLE);
        
        result->values[i].type = result->columns[i].type;
        if (col_sz > 0 && col_sz < 65536) {
            result->values[i].buf_size = col_sz + 1;
        } else {
            result->values[i].buf_size = DEFAULT_BUFFER_SIZE;
        }
        result->values[i].data = (char *)calloc(1, result->values[i].buf_size);
        
        if (result->values[i].data) {
            dpi_bind_col(stmt->hstmt, i + 1, DSQL_C_NCHAR, result->values[i].data,
                         result->values[i].buf_size, &result->values[i].indicator);
        }
    }
    
    return result;
}

int64_t dm_stmt_execute(dm_stmt_t *stmt)
{
    DPIRETURN rc;
    sdint8 row_count = 0;
    
    if (!stmt || !stmt->conn) return -1;
    
    rc = dpi_exec(stmt->hstmt);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        get_dpi_error(DSQL_HANDLE_STMT, stmt->hstmt, &stmt->conn->last_error);
        return -1;
    }
    
    dpi_row_count(stmt->hstmt, &row_count);
    return (int64_t)row_count;
}

void dm_stmt_close(dm_stmt_t *stmt)
{
    int i;
    
    if (!stmt) return;
    
    /* 释放绑定参数中的字符串 */
    for (i = 0; i < stmt->num_params; i++) {
        if ((stmt->params[i].type == DM_TYPE_STRING || 
             stmt->params[i].type == DM_TYPE_BINARY) &&
            stmt->params[i].value.str_val.data) {
            free(stmt->params[i].value.str_val.data);
        }
    }
    
    if (stmt->hstmt) {
        dpi_free_stmt(stmt->hstmt);
    }
    
    free(stmt->sql);
    free(stmt);
}


/*============================================================================
 * 结果集处理
 *============================================================================*/

bool dm_fetch_row(dm_result_t *result)
{
    DPIRETURN rc;
    ulength row_num = 0;
    
    if (!result || !result->hstmt) return false;
    
    rc = dpi_fetch(result->hstmt, &row_num);
    if (rc == DSQL_NO_DATA) {
        return false;
    }
    
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        return false;
    }
    
    result->num_rows++;
    
    /* 更新 NULL 标志 */
    for (int i = 0; i < result->num_fields; i++) {
        result->values[i].is_null = (result->values[i].indicator == DSQL_NULL_DATA);
        if (!result->values[i].is_null && result->values[i].indicator >= 0) {
            result->values[i].len = (size_t)result->values[i].indicator;
        }
    }
    
    return true;
}

int dm_num_fields(dm_result_t *result)
{
    return result ? result->num_fields : 0;
}

int64_t dm_num_rows(dm_result_t *result)
{
    return result ? result->num_rows : 0;
}

dm_error_t dm_get_column_info(dm_result_t *result, int index, dm_column_info_t *info)
{
    if (!result || !info || index < 0 || index >= result->num_fields) {
        return DM_ERR_INVALID_PARAM;
    }
    
    *info = result->columns[index];
    return DM_OK;
}

const char* dm_get_string(dm_result_t *result, int col_index)
{
    if (!result || col_index < 0 || col_index >= result->num_fields) {
        return NULL;
    }
    
    if (result->values[col_index].is_null) {
        return NULL;
    }
    
    return result->values[col_index].data;
}

int dm_get_int(dm_result_t *result, int col_index)
{
    const char *str = dm_get_string(result, col_index);
    return str ? atoi(str) : 0;
}

int64_t dm_get_bigint(dm_result_t *result, int col_index)
{
    const char *str = dm_get_string(result, col_index);
    return str ? atoll(str) : 0;
}

double dm_get_double(dm_result_t *result, int col_index)
{
    const char *str = dm_get_string(result, col_index);
    return str ? atof(str) : 0.0;
}

const void* dm_get_binary(dm_result_t *result, int col_index, size_t *len)
{
    if (!result || col_index < 0 || col_index >= result->num_fields) {
        if (len) *len = 0;
        return NULL;
    }
    
    if (result->values[col_index].is_null) {
        if (len) *len = 0;
        return NULL;
    }
    
    if (len) *len = result->values[col_index].len;
    return result->values[col_index].data;
}

bool dm_is_null(dm_result_t *result, int col_index)
{
    if (!result || col_index < 0 || col_index >= result->num_fields) {
        return true;
    }
    return result->values[col_index].is_null;
}

void dm_free_result(dm_result_t *result)
{
    int i;
    
    if (!result) return;
    
    /* 释放列值缓冲区 */
    if (result->values) {
        for (i = 0; i < result->num_fields; i++) {
            free(result->values[i].data);
        }
        free(result->values);
    }
    
    free(result->columns);
    
    /* 如果拥有语句句柄，则关闭游标并释放 */
    if (result->own_stmt && result->hstmt) {
        dpi_close_cursor(result->hstmt);
        dpi_free_stmt(result->hstmt);
    } else if (result->hstmt) {
        dpi_close_cursor(result->hstmt);
    }
    
    free(result);
}

/*============================================================================
 * 事务控制
 *============================================================================*/

dm_error_t dm_begin(dm_conn_t *conn)
{
    /* 达梦数据库在非自动提交模式下自动开始事务 */
    if (!conn || !conn->connected) return DM_ERR_INVALID_PARAM;
    
    /* 确保关闭自动提交 */
    return dm_set_autocommit(conn, false);
}

dm_error_t dm_commit(dm_conn_t *conn)
{
    DPIRETURN rc;
    
    if (!conn || !conn->connected) return DM_ERR_INVALID_PARAM;
    
    rc = dpi_commit(conn->hdbc);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        get_dpi_error(DSQL_HANDLE_DBC, conn->hdbc, &conn->last_error);
        return DM_ERR_TRANSACTION;
    }
    
    return DM_OK;
}

dm_error_t dm_rollback(dm_conn_t *conn)
{
    DPIRETURN rc;
    
    if (!conn || !conn->connected) return DM_ERR_INVALID_PARAM;
    
    rc = dpi_rollback(conn->hdbc);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        get_dpi_error(DSQL_HANDLE_DBC, conn->hdbc, &conn->last_error);
        return DM_ERR_TRANSACTION;
    }
    
    return DM_OK;
}

/*============================================================================
 * 批量操作
 *============================================================================*/

dm_stmt_t* dm_batch_begin(dm_conn_t *conn, const char *table, 
                          const char **columns, int num_columns)
{
    char sql[4096];
    char cols[2048] = "";
    char vals[2048] = "";
    int i;
    
    if (!conn || !table || !columns || num_columns <= 0) return NULL;
    
    /* 构建 INSERT 语句 */
    for (i = 0; i < num_columns; i++) {
        if (i > 0) {
            strcat(cols, ", ");
            strcat(vals, ", ");
        }
        strcat(cols, columns[i]);
        char placeholder[16];
        snprintf(placeholder, sizeof(placeholder), ":%d", i + 1);
        strcat(vals, placeholder);
    }
    
    snprintf(sql, sizeof(sql), "INSERT INTO %s (%s) VALUES (%s)", table, cols, vals);
    
    return dm_prepare(conn, sql);
}

dm_error_t dm_batch_add_row(dm_stmt_t *stmt)
{
    DPIRETURN rc;
    
    if (!stmt) return DM_ERR_INVALID_PARAM;
    
    rc = dpi_exec_add_batch(stmt->hstmt);
    
    /* 如果失败，获取错误信息 */
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        get_dpi_error(DSQL_HANDLE_STMT, stmt->hstmt, &stmt->conn->last_error);
        return DM_ERR_EXECUTE;
    }
    
    return DM_OK;
}

int64_t dm_batch_execute(dm_stmt_t *stmt)
{
    DPIRETURN rc;
    sdint8 row_count = 0;
    
    if (!stmt) return -1;
    
    rc = dpi_exec_batch(stmt->hstmt);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        get_dpi_error(DSQL_HANDLE_STMT, stmt->hstmt, &stmt->conn->last_error);
        return -1;
    }
    
    dpi_row_count(stmt->hstmt, &row_count);
    return (int64_t)row_count;
}

/*============================================================================
 * 错误处理
 *============================================================================*/

int dm_errno(dm_conn_t *conn)
{
    return conn ? conn->last_error.code : 0;
}

const char* dm_error(dm_conn_t *conn)
{
    return conn ? conn->last_error.message : "Unknown error";
}

dm_error_t dm_get_error_info(dm_conn_t *conn, dm_error_info_t *info)
{
    if (!conn || !info) return DM_ERR_INVALID_PARAM;
    *info = conn->last_error;
    return DM_OK;
}

/*============================================================================
 * 工具函数
 *============================================================================*/

size_t dm_escape_string(dm_conn_t *conn, const char *src, char *dst, size_t dst_size)
{
    size_t i, j;
    
    (void)conn;  /* 未使用 */
    
    if (!src || !dst || dst_size == 0) return 0;
    
    for (i = 0, j = 0; src[i] && j < dst_size - 1; i++) {
        if (src[i] == '\'' || src[i] == '\\') {
            if (j + 2 >= dst_size) break;
            dst[j++] = src[i];
            dst[j++] = src[i];
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
    
    return j;
}

const char* dm_server_version(dm_conn_t *conn)
{
    static char version[128] = "Unknown";
    dm_result_t *result;
    
    if (!conn || !conn->connected) return version;
    
    /* 尝试多种方式获取版本信息 */
    result = dm_query(conn, "SELECT * FROM V$VERSION WHERE ROWNUM = 1");
    if (!result) {
        /* 如果 V$VERSION 不可用，尝试其他方式 */
        result = dm_query(conn, "SELECT BANNER FROM SYS.V$VERSION WHERE ROWNUM = 1");
    }
    if (!result) {
        /* 最后尝试简单查询 */
        result = dm_query(conn, "SELECT @@VERSION");
    }
    
    if (result) {
        if (dm_fetch_row(result)) {
            const char *v = dm_get_string(result, 0);
            if (v) {
                strncpy(version, v, sizeof(version) - 1);
                version[sizeof(version) - 1] = '\0';
            }
        }
        dm_free_result(result);
    }
    
    return version;
}

dm_error_t dm_ping(dm_conn_t *conn)
{
    dm_result_t *result;
    
    if (!conn || !conn->connected) return DM_ERR_CONNECT;
    
    result = dm_query(conn, "SELECT 1 FROM DUAL");
    if (!result) return DM_ERR_QUERY;
    
    dm_free_result(result);
    return DM_OK;
}

/*============================================================================
 * 内部辅助函数
 *============================================================================*/

static void set_error(dm_conn_t *conn, int code, const char *msg)
{
    if (!conn) return;
    conn->last_error.code = code;
    strncpy(conn->last_error.message, msg, sizeof(conn->last_error.message) - 1);
}

static void get_dpi_error(sdint2 hndl_type, dhandle hndl, dm_error_info_t *info)
{
    sdbyte err_msg[512];
    sdint2 msg_len;
    sdint4 err_code;
    
    if (!info) return;
    
    memset(info, 0, sizeof(dm_error_info_t));
    
    DPIRETURN rc = dpi_get_diag_rec(hndl_type, hndl, 1, &err_code, 
                                     err_msg, sizeof(err_msg), &msg_len);
    if (rc == DSQL_SUCCESS || rc == DSQL_SUCCESS_WITH_INFO) {
        info->code = (int)err_code;
        strncpy(info->message, (char *)err_msg, sizeof(info->message) - 1);
        snprintf(info->sql_state, sizeof(info->sql_state), "%d", (int)err_code);
    }
}

static dm_data_type_t sql_type_to_dm_type(sdint2 sql_type)
{
    switch (sql_type) {
        case DSQL_TINYINT:
        case DSQL_SMALLINT:
        case DSQL_INT:
            return DM_TYPE_INT;
        case DSQL_BIGINT:
            return DM_TYPE_BIGINT;
        case DSQL_FLOAT:
            return DM_TYPE_FLOAT;
        case DSQL_DOUBLE:
        case DSQL_DEC:
            return DM_TYPE_DOUBLE;
        case DSQL_CHAR:
        case DSQL_VARCHAR:
        case DSQL_CLOB:
            return DM_TYPE_STRING;
        case DSQL_BINARY:
        case DSQL_VARBINARY:
        case DSQL_BLOB:
            return DM_TYPE_BINARY;
        case DSQL_DATE:
            return DM_TYPE_DATE;
        case DSQL_TIME:
        case DSQL_TIME_TZ:
            return DM_TYPE_TIME;
        case DSQL_TIMESTAMP:
        case DSQL_TIMESTAMP_TZ:
            return DM_TYPE_TIMESTAMP;
        default:
            return DM_TYPE_STRING;
    }
}

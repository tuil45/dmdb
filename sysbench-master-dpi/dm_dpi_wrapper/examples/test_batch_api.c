/*
 * 测试 dpi_exec_add_batch 接口
 * 验证批量插入功能是否正常工作
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "dm_wrapper.h"

#define DM_HOST     "10.5.1.242:5236"
#define DM_USER     "SYSDBA"
#define DM_PASSWORD "SYSDBA_dm001"

#define BATCH_SIZE  100

/* 获取当前时间（毫秒） */
static long long current_time_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int main(int argc, char *argv[])
{
    dm_conn_t *conn = NULL;
    dm_stmt_t *stmt = NULL;
    dm_result_t *result = NULL;
    long long start_time, end_time;
    int i;
    dm_error_t rc;
    
    printf("=== 测试 dpi_exec_add_batch 接口 ===\n\n");
    
    srand((unsigned int)time(NULL));
    
    /* 初始化并连接 */
    if (dm_init() != DM_OK) {
        fprintf(stderr, "DPI 初始化失败\n");
        return 1;
    }
    
    conn = dm_connect(DM_HOST, DM_USER, DM_PASSWORD);
    if (!conn) {
        fprintf(stderr, "连接失败\n");
        dm_cleanup();
        return 1;
    }
    
    dm_set_autocommit(conn, false);
    printf("已连接到数据库: %s\n\n", DM_HOST);
    
    /* 1. 创建测试表 */
    printf("1. 创建测试表 test_batch_api...\n");
    dm_execute(conn, "DROP TABLE IF EXISTS test_batch_api");
    dm_execute(conn, 
        "CREATE TABLE test_batch_api ("
        "  id INT PRIMARY KEY,"
        "  name VARCHAR(50),"
        "  value INT"
        ")");
    dm_commit(conn);
    printf("   完成\n\n");
    
    /* 2. 使用 dm_batch_add_row (封装的 dpi_exec_add_batch) 进行批量插入 */
    printf("2. 测试 dm_batch_add_row (dpi_exec_add_batch) 批量插入 %d 条...\n", BATCH_SIZE);
    
    const char *columns[] = {"id", "name", "value"};
    stmt = dm_batch_begin(conn, "test_batch_api", columns, 3);
    if (!stmt) {
        fprintf(stderr, "   dm_batch_begin 失败: %s\n", dm_error(conn));
        goto cleanup;
    }
    
    start_time = current_time_ms();
    
    /* 为批量操作准备独立的内存空间 */
    char names[BATCH_SIZE][64];
    
    for (i = 0; i < BATCH_SIZE; i++) {
        /* 生成测试数据 */
        snprintf(names[i], sizeof(names[i]), "batch_user_%d", i + 1);
        
        /* 绑定参数 */
        dm_bind_int(stmt, 1, i + 1);
        dm_bind_string(stmt, 2, names[i]);
        dm_bind_int(stmt, 3, (i + 1) * 10);
        
        /* 添加到批次 */
        rc = dm_batch_add_row(stmt);
        if (rc != DM_OK) {
            fprintf(stderr, "   dm_batch_add_row 失败 (行 %d): %s\n", i + 1, dm_error(conn));
            goto cleanup;
        }
    }
    
    /* 执行批量插入 */
    int64_t rows = dm_batch_execute(stmt);
    if (rows < 0) {
        fprintf(stderr, "   dm_batch_execute 失败: %s\n", dm_error(conn));
        goto cleanup;
    }
    
    dm_commit(conn);
    
    end_time = current_time_ms();
    printf("   成功插入 %lld 行\n", (long long)rows);
    printf("   耗时: %lld ms\n", end_time - start_time);
    if (end_time > start_time) {
        printf("   速率: %.0f 行/秒\n\n", (double)BATCH_SIZE / ((end_time - start_time) / 1000.0));
    }
    
    dm_stmt_close(stmt);
    stmt = NULL;
    
    /* 3. 验证数据 */
    printf("3. 验证插入的数据...\n");
    result = dm_query(conn, "SELECT COUNT(*) FROM test_batch_api");
    if (result && dm_fetch_row(result)) {
        int count = dm_get_int(result, 0);
        printf("   总行数: %d\n", count);
        if (count == BATCH_SIZE) {
            printf("   ✓ 行数验证通过\n");
        } else {
            printf("   ✗ 行数不匹配! 期望 %d, 实际 %d\n", BATCH_SIZE, count);
        }
        dm_free_result(result);
        result = NULL;
    }
    
    /* 检查数据完整性 */
    result = dm_query(conn, "SELECT MIN(id), MAX(id), MIN(value), MAX(value) FROM test_batch_api");
    if (result && dm_fetch_row(result)) {
        printf("   ID 范围: %d - %d\n", dm_get_int(result, 0), dm_get_int(result, 1));
        printf("   Value 范围: %d - %d\n", dm_get_int(result, 2), dm_get_int(result, 3));
        dm_free_result(result);
        result = NULL;
    }
    
    /* 显示前 5 条记录 */
    printf("\n   前 5 条记录:\n");
    result = dm_query(conn, "SELECT * FROM test_batch_api WHERE ROWNUM <= 5 ORDER BY id");
    if (result) {
        while (dm_fetch_row(result)) {
            printf("   ID: %d, Name: %s, Value: %d\n",
                   dm_get_int(result, 0),
                   dm_get_string(result, 1),
                   dm_get_int(result, 2));
        }
        dm_free_result(result);
        result = NULL;
    }
    
    /* 显示最后 5 条记录 */
    printf("\n   最后 5 条记录:\n");
    result = dm_query(conn, "SELECT * FROM test_batch_api ORDER BY id DESC FETCH FIRST 5 ROWS ONLY");
    if (result) {
        while (dm_fetch_row(result)) {
            printf("   ID: %d, Name: %s, Value: %d\n",
                   dm_get_int(result, 0),
                   dm_get_string(result, 1),
                   dm_get_int(result, 2));
        }
        dm_free_result(result);
        result = NULL;
    }
    
    printf("\n=== 测试完成 ===\n");
    printf("注意: 测试表 test_batch_api 已保留，可使用 dmdba 用户验证\n");
    printf("验证命令: SELECT * FROM test_batch_api;\n");
    
cleanup:
    if (stmt) dm_stmt_close(stmt);
    if (result) dm_free_result(result);
    
    dm_disconnect(conn);
    dm_cleanup();
    
    return 0;
}

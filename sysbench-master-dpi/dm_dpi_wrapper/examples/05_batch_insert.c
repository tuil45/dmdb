/*
 * 示例 5: 批量插入
 * 演示如何高效地批量插入数据
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "dm_wrapper.h"

#define DM_HOST     "10.5.1.242:5236"
#define DM_USER     "SYSDBA"
#define DM_PASSWORD "SYSDBA_dm001"

#define BATCH_SIZE  1000
#define TOTAL_ROWS  10000

/* 获取当前时间（毫秒） */
static long long current_time_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* 生成随机字符串 */
static void random_string(char *buf, int len)
{
    static const char charset[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
    for (int i = 0; i < len - 1; i++) {
        buf[i] = charset[rand() % (sizeof(charset) - 1)];
    }
    buf[len - 1] = '\0';
}

int main(int argc, char *argv[])
{
    dm_conn_t *conn = NULL;
    dm_stmt_t *stmt = NULL;
    dm_result_t *result = NULL;
    long long start_time, end_time;
    int i;
    
    printf("=== 达梦数据库批量插入示例 ===\n\n");
    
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
    printf("已连接到数据库\n\n");
    
    /* 1. 创建测试表 */
    printf("1. 创建测试表...\n");
    dm_execute(conn, "DROP TABLE IF EXISTS test_batch");
    dm_execute(conn, 
        "CREATE TABLE test_batch ("
        "  id INT PRIMARY KEY,"
        "  name VARCHAR(50),"
        "  value INT,"
        "  description VARCHAR(200)"
        ")");
    dm_commit(conn);
    printf("   完成\n\n");
    
    /* 2. 方式一: 逐条插入（慢） */
    printf("2. 方式一: 逐条插入 (1000 条)...\n");
    
    stmt = dm_prepare(conn, "INSERT INTO test_batch (id, name, value, description) VALUES (:1, :2, :3, :4)");
    if (!stmt) {
        fprintf(stderr, "   预处理失败\n");
        goto cleanup;
    }
    
    start_time = current_time_ms();
    
    for (i = 0; i < 1000; i++) {
        char name[20], desc[100];
        random_string(name, sizeof(name));
        random_string(desc, sizeof(desc));
        
        dm_bind_int(stmt, 1, i + 1);
        dm_bind_string(stmt, 2, name);
        dm_bind_int(stmt, 3, rand() % 10000);
        dm_bind_string(stmt, 4, desc);
        
        dm_stmt_execute(stmt);
    }
    dm_commit(conn);
    
    end_time = current_time_ms();
    printf("   耗时: %lld ms\n", end_time - start_time);
    printf("   速率: %.0f 行/秒\n\n", 1000.0 / ((end_time - start_time) / 1000.0));
    
    dm_stmt_close(stmt);
    
    /* 清空表 */
    dm_execute(conn, "TRUNCATE TABLE test_batch");
    dm_commit(conn);
    
    /* 3. 方式二: 批量提交（较快） */
    printf("3. 方式二: 批量提交 (%d 条, 每 %d 条提交一次)...\n", TOTAL_ROWS, BATCH_SIZE);
    
    stmt = dm_prepare(conn, "INSERT INTO test_batch (id, name, value, description) VALUES (:1, :2, :3, :4)");
    if (!stmt) {
        fprintf(stderr, "   预处理失败\n");
        goto cleanup;
    }
    
    start_time = current_time_ms();
    
    for (i = 0; i < TOTAL_ROWS; i++) {
        char name[20], desc[100];
        random_string(name, sizeof(name));
        random_string(desc, sizeof(desc));
        
        dm_bind_int(stmt, 1, i + 1);
        dm_bind_string(stmt, 2, name);
        dm_bind_int(stmt, 3, rand() % 10000);
        dm_bind_string(stmt, 4, desc);
        
        dm_stmt_execute(stmt);
        
        /* 每 BATCH_SIZE 条提交一次 */
        if ((i + 1) % BATCH_SIZE == 0) {
            dm_commit(conn);
            printf("   已插入 %d 条...\r", i + 1);
            fflush(stdout);
        }
    }
    dm_commit(conn);  /* 提交剩余的 */
    
    end_time = current_time_ms();
    printf("   已插入 %d 条    \n", TOTAL_ROWS);
    printf("   耗时: %lld ms\n", end_time - start_time);
    printf("   速率: %.0f 行/秒\n\n", (double)TOTAL_ROWS / ((end_time - start_time) / 1000.0));
    
    dm_stmt_close(stmt);
    
    /* 不清空表，用于后续验证 */
    
    /* 4. 方式三: 使用 DPI 批量 API（注意：有限制） */
    printf("4. 方式三: 使用 DPI 批量 API\n");
    printf("   注意: dpi_exec_add_batch 需要为每行数据保持独立的内存空间\n");
    printf("   当前 wrapper 的绑定机制不适合这种方式\n");
    printf("   推荐使用方式二（批量提交），性能已经很好\n\n");
    
    /* 
     * DPI 批量 API 的限制：
     * 
     * 1. dpi_exec_add_batch 只记录指针，不复制数据
     * 2. 需要为每一行数据分配独立的内存空间
     * 3. 当前 wrapper 的 dm_bind_string 会重用内存，导致数据被覆盖
     * 
     * 要正确使用批量 API，需要：
     * - 为每行数据分配独立的缓冲区（如例子中的 unsigned char in_c2[255]）
     * - 在循环中保持所有数据的内存有效
     * - 这需要重新设计 wrapper 的绑定机制
     * 
     * 方式二（批量提交）已经足够高效，推荐使用
     */
    
    /* 5. 验证数据 */
    printf("5. 验证插入的数据...\n");
    result = dm_query(conn, "SELECT COUNT(*) FROM test_batch");
    if (result && dm_fetch_row(result)) {
        printf("   总行数: %d\n", dm_get_int(result, 0));
        dm_free_result(result);
    }
    
    result = dm_query(conn, "SELECT MIN(value), MAX(value), AVG(value) FROM test_batch");
    if (result && dm_fetch_row(result)) {
        printf("   value 最小值: %d\n", dm_get_int(result, 0));
        printf("   value 最大值: %d\n", dm_get_int(result, 1));
        printf("   value 平均值: %.2f\n", dm_get_double(result, 2));
        dm_free_result(result);
    }
    
    /* 显示前 5 条记录 */
    printf("\n   前 5 条记录:\n");
    result = dm_query(conn, "SELECT * FROM test_batch WHERE ROWNUM <= 5 ORDER BY id");
    if (result) {
        while (dm_fetch_row(result)) {
            printf("   ID: %d, Name: %s, Value: %d\n",
                   dm_get_int(result, 0),
                   dm_get_string(result, 1),
                   dm_get_int(result, 2));
        }
        dm_free_result(result);
    }
    printf("\n");
    
cleanup:
    /* 清理 */
    printf("6. 清理测试表...\n");
    dm_execute(conn, "DROP TABLE test_batch");
    dm_commit(conn);
    printf("   完成\n\n");
    
    dm_disconnect(conn);
    dm_cleanup();
    
    printf("=== 示例结束 ===\n");
    return 0;
}

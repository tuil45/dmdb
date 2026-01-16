/*
 * 批量插入测试 - 简化版
 */

#include <stdio.h>
#include <stdlib.h>
#include "dm_wrapper.h"

#define DM_HOST     "10.5.1.242:5236"
#define DM_USER     "SYSDBA"
#define DM_PASSWORD "SYSDBA_dm001"

int main(void)
{
    dm_conn_t *conn = NULL;
    dm_stmt_t *stmt = NULL;
    dm_result_t *result = NULL;
    
    printf("=== 批量插入测试 ===\n\n");
    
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
    
    /* 创建测试表 */
    printf("1. 创建测试表...\n");
    dm_execute(conn, "DROP TABLE IF EXISTS test_batch_simple");
    dm_execute(conn, 
        "CREATE TABLE test_batch_simple ("
        "  id INT,"
        "  name VARCHAR(50)"
        ")");
    dm_commit(conn);
    printf("   完成\n\n");
    
    /* 使用批量 API 插入数据 */
    printf("2. 使用批量 API 插入 10 条数据...\n");
    const char *columns[] = {"id", "name"};
    stmt = dm_batch_begin(conn, "test_batch_simple", columns, 2);
    if (!stmt) {
        fprintf(stderr, "   批量初始化失败: %s\n", dm_error(conn));
        goto cleanup;
    }
    
    for (int i = 0; i < 10; i++) {
        char name[50];
        snprintf(name, sizeof(name), "Name_%d", i + 1);
        
        dm_bind_int(stmt, 1, i + 1);
        dm_bind_string(stmt, 2, name);
        
        dm_error_t add_result = dm_batch_add_row(stmt);
        if (add_result != DM_OK) {
            printf("   添加第 %d 行失败\n", i + 1);
        }
    }
    
    printf("   执行批量插入...\n");
    int64_t affected = dm_batch_execute(stmt);
    printf("   批量执行返回: %ld\n", (long)affected);
    if (affected < 0) {
        printf("   错误: %s\n", dm_error(conn));
    }
    
    printf("   提交事务...\n");
    dm_commit(conn);
    
    dm_stmt_close(stmt);
    printf("   完成\n\n");
    
    /* 验证数据 */
    printf("3. 验证插入的数据...\n");
    result = dm_query(conn, "SELECT COUNT(*) FROM test_batch_simple");
    if (result && dm_fetch_row(result)) {
        printf("   总行数: %d\n", dm_get_int(result, 0));
        dm_free_result(result);
    } else {
        printf("   查询失败: %s\n", dm_error(conn));
    }
    
    result = dm_query(conn, "SELECT * FROM test_batch_simple ORDER BY id");
    if (result) {
        printf("   数据内容:\n");
        while (dm_fetch_row(result)) {
            printf("     ID: %d, Name: %s\n",
                   dm_get_int(result, 0),
                   dm_get_string(result, 1));
        }
        dm_free_result(result);
    }
    printf("\n");
    
cleanup:
    /* 清理 */
    printf("4. 清理测试表...\n");
    dm_execute(conn, "DROP TABLE test_batch_simple");
    dm_commit(conn);
    printf("   完成\n\n");
    
    dm_disconnect(conn);
    dm_cleanup();
    
    printf("=== 测试结束 ===\n");
    return 0;
}

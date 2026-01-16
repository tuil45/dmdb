/*
 * 示例 6: 错误处理
 * 演示如何正确处理各种数据库错误
 */

#include <stdio.h>
#include <stdlib.h>
#include "dm_wrapper.h"

#define DM_HOST     "10.5.1.36:5236"
#define DM_USER     "SYSDBA"
#define DM_PASSWORD "SYSDBA_dm001"

/* 打印错误信息 */
void print_error(dm_conn_t *conn, const char *operation)
{
    dm_error_info_t info;
    dm_get_error_info(conn, &info);
    
    printf("   [错误] %s 失败\n", operation);
    printf("   错误码: %d\n", info.code);
    printf("   SQL状态: %s\n", info.sql_state);
    printf("   错误信息: %s\n", info.message);
}

int main(int argc, char *argv[])
{
    dm_conn_t *conn = NULL;
    dm_stmt_t *stmt = NULL;
    dm_result_t *result = NULL;
    
    printf("=== 达梦数据库错误处理示例 ===\n\n");
    
    /* 初始化 */
    if (dm_init() != DM_OK) {
        fprintf(stderr, "DPI 初始化失败\n");
        return 1;
    }
    
    /* 1. 测试连接错误 - 错误的主机 */
    printf("1. 测试连接错误 - 错误的主机地址\n");
    conn = dm_connect("invalid_host:5236", DM_USER, DM_PASSWORD);
    if (!conn) {
        printf("   预期的连接失败 (无法连接到 invalid_host)\n\n");
    }
    
    /* 2. 测试连接错误 - 错误的用户名/密码 */
    printf("2. 测试连接错误 - 错误的用户名/密码\n");
    conn = dm_connect(DM_HOST, "wrong_user", "wrong_pass");
    if (!conn) {
        printf("   预期的连接失败 (认证失败)\n\n");
    }
    
    /* 正常连接 */
    printf("3. 正常连接...\n");
    conn = dm_connect(DM_HOST, DM_USER, DM_PASSWORD);
    if (!conn) {
        fprintf(stderr, "   连接失败，无法继续测试\n");
        dm_cleanup();
        return 1;
    }
    printf("   连接成功\n\n");
    
    dm_set_autocommit(conn, false);
    
    /* 创建测试表 */
    dm_execute(conn, "DROP TABLE IF EXISTS test_errors");
    dm_execute(conn, 
        "CREATE TABLE test_errors ("
        "  id INT PRIMARY KEY,"
        "  name VARCHAR(50) NOT NULL,"
        "  value INT CHECK (value >= 0)"
        ")");
    dm_execute(conn, "INSERT INTO test_errors VALUES (1, 'Test', 100)");
    dm_commit(conn);
    
    /* 4. 测试 SQL 语法错误 */
    printf("4. 测试 SQL 语法错误\n");
    result = dm_query(conn, "SELEC * FROM test_errors");  /* 故意拼错 SELECT */
    if (!result) {
        print_error(conn, "查询");
    }
    printf("\n");
    
    /* 5. 测试表不存在错误 */
    printf("5. 测试表不存在错误\n");
    result = dm_query(conn, "SELECT * FROM non_existent_table");
    if (!result) {
        print_error(conn, "查询");
    }
    printf("\n");
    
    /* 6. 测试主键冲突 */
    printf("6. 测试主键冲突\n");
    int64_t affected = dm_execute(conn, "INSERT INTO test_errors VALUES (1, 'Duplicate', 200)");
    if (affected < 0) {
        print_error(conn, "插入");
    }
    dm_rollback(conn);
    printf("\n");
    
    /* 7. 测试 NOT NULL 约束违反 */
    printf("7. 测试 NOT NULL 约束违反\n");
    affected = dm_execute(conn, "INSERT INTO test_errors (id, value) VALUES (2, 200)");
    if (affected < 0) {
        print_error(conn, "插入");
    }
    dm_rollback(conn);
    printf("\n");
    
    /* 8. 测试 CHECK 约束违反 */
    printf("8. 测试 CHECK 约束违反\n");
    affected = dm_execute(conn, "INSERT INTO test_errors VALUES (3, 'Negative', -100)");
    if (affected < 0) {
        print_error(conn, "插入");
    }
    dm_rollback(conn);
    printf("\n");
    
    /* 9. 测试预处理语句错误 */
    printf("9. 测试预处理语句错误\n");
    stmt = dm_prepare(conn, "INSERT INTO test_errors VALUES (:1, :2, :3)");
    if (stmt) {
        /* 绑定错误类型的参数 */
        dm_bind_string(stmt, 1, "not_a_number");  /* id 应该是整数 */
        dm_bind_string(stmt, 2, "Test");
        dm_bind_int(stmt, 3, 100);
        
        affected = dm_stmt_execute(stmt);
        if (affected < 0) {
            print_error(conn, "执行预处理语句");
        }
        dm_stmt_close(stmt);
    }
    dm_rollback(conn);
    printf("\n");
    
    /* 10. 测试除零错误 */
    printf("10. 测试除零错误\n");
    result = dm_query(conn, "SELECT 1/0 FROM DUAL");
    if (!result) {
        print_error(conn, "查询");
    } else {
        if (dm_fetch_row(result)) {
            printf("   结果: %s\n", dm_get_string(result, 0));
        }
        dm_free_result(result);
    }
    printf("\n");
    
    /* 11. 测试数据类型转换错误 */
    printf("11. 测试数据类型转换错误\n");
    result = dm_query(conn, "SELECT CAST('abc' AS INT) FROM DUAL");
    if (!result) {
        print_error(conn, "查询");
    }
    printf("\n");
    
    /* 12. 演示错误恢复 */
    printf("12. 演示错误恢复\n");
    printf("   尝试执行错误的 SQL...\n");
    affected = dm_execute(conn, "INSERT INTO test_errors VALUES (1, 'Duplicate', 200)");
    if (affected < 0) {
        printf("   发生错误，执行回滚...\n");
        dm_rollback(conn);
        printf("   回滚完成\n");
    }
    
    printf("   继续执行正确的 SQL...\n");
    affected = dm_execute(conn, "INSERT INTO test_errors VALUES (2, 'Valid', 200)");
    if (affected > 0) {
        printf("   插入成功\n");
        dm_commit(conn);
    }
    
    /* 验证数据 */
    printf("   验证数据:\n");
    result = dm_query(conn, "SELECT * FROM test_errors ORDER BY id");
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
    
    /* 13. 测试连接断开后的错误处理 */
    printf("13. 测试连接状态检查\n");
    if (dm_is_connected(conn)) {
        printf("   连接正常\n");
    }
    
    if (dm_ping(conn) == DM_OK) {
        printf("   Ping 成功\n");
    }
    printf("\n");
    
    /* 清理 */
    printf("14. 清理测试表...\n");
    dm_execute(conn, "DROP TABLE test_errors");
    dm_commit(conn);
    printf("    完成\n\n");
    
    dm_disconnect(conn);
    dm_cleanup();
    
    printf("=== 示例结束 ===\n");
    return 0;
}

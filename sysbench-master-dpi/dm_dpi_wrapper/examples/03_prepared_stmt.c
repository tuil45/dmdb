/*
 * 示例 3: 预处理语句
 * 演示如何使用预处理语句进行参数化查询
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dm_wrapper.h"

#define DM_HOST     "10.5.1.242:5236"
#define DM_USER     "SYSDBA"
#define DM_PASSWORD "SYSDBA_dm001"

/* 测试数据结构 */
typedef struct {
    int id;
    const char *name;
    int age;
    double salary;
} employee_t;

int main(int argc, char *argv[])
{
    dm_conn_t *conn = NULL;
    dm_stmt_t *stmt = NULL;
    dm_result_t *result = NULL;
    
    printf("=== 达梦数据库预处理语句示例 ===\n\n");
    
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
    printf("已连接到数据库\n\n");
    
    /* 1. 创建测试表 */
    printf("1. 创建测试表...\n");
    dm_execute(conn, "DROP TABLE IF EXISTS test_prepared");
    dm_execute(conn, 
        "CREATE TABLE test_prepared ("
        "  id INT PRIMARY KEY,"
        "  name VARCHAR(50),"
        "  age INT,"
        "  salary DECIMAL(10,2)"
        ")");
    dm_commit(conn);
    printf("   完成\n\n");
    
    /* 2. 使用预处理语句插入数据 */
    printf("2. 使用预处理语句插入数据...\n");
    
    stmt = dm_prepare(conn, "INSERT INTO test_prepared (id, name, age, salary) VALUES (:1, :2, :3, :4)");
    if (!stmt) {
        fprintf(stderr, "   预处理失败: %s\n", dm_error(conn));
        goto cleanup;
    }
    
    /* 测试数据 */
    employee_t employees[] = {
        {1, "Alice", 28, 8500.50},
        {2, "Bob", 35, 12000.00},
        {3, "Charlie", 42, 15000.75},
        {4, "Diana", 25, 6800.00},
        {5, "Eve", 31, 9500.25}
    };
    
    for (int i = 0; i < 5; i++) {
        dm_bind_int(stmt, 1, employees[i].id);
        dm_bind_string(stmt, 2, employees[i].name);
        dm_bind_int(stmt, 3, employees[i].age);
        dm_bind_double(stmt, 4, employees[i].salary);
        
        int64_t affected = dm_stmt_execute(stmt);
        if (affected > 0) {
            printf("   插入员工: %s\n", employees[i].name);
        } else {
            printf("   插入失败: %s\n", dm_error(conn));
        }
    }
    
    dm_stmt_close(stmt);
    dm_commit(conn);
    printf("\n");
    
    /* 3. 使用预处理语句查询 - 按年龄范围 */
    printf("3. 预处理查询 - 按年龄范围查询\n");
    
    stmt = dm_prepare(conn, "SELECT id, name, age, salary FROM test_prepared WHERE age BETWEEN :1 AND :2 ORDER BY age");
    if (!stmt) {
        fprintf(stderr, "   预处理失败: %s\n", dm_error(conn));
        goto cleanup;
    }
    
    /* 查询年龄在 25-35 之间的员工 */
    dm_bind_int(stmt, 1, 25);
    dm_bind_int(stmt, 2, 35);
    
    result = dm_stmt_query(stmt);
    if (result) {
        printf("   年龄 25-35 岁的员工:\n");
        while (dm_fetch_row(result)) {
            printf("   ID: %d, 姓名: %s, 年龄: %d, 薪资: %.2f\n",
                   dm_get_int(result, 0),
                   dm_get_string(result, 1),
                   dm_get_int(result, 2),
                   dm_get_double(result, 3));
        }
        dm_free_result(result);
    }
    dm_stmt_close(stmt);
    printf("\n");
    
    /* 4. 使用预处理语句查询 - 按姓名模糊匹配 */
    printf("4. 预处理查询 - 按姓名模糊匹配\n");
    
    stmt = dm_prepare(conn, "SELECT name, salary FROM test_prepared WHERE name LIKE :1");
    if (!stmt) {
        fprintf(stderr, "   预处理失败: %s\n", dm_error(conn));
        goto cleanup;
    }
    
    /* 查询名字以 'A' 或 'B' 开头的员工 */
    const char *patterns[] = {"A%", "B%", "C%"};
    for (int i = 0; i < 3; i++) {
        dm_bind_string(stmt, 1, patterns[i]);
        
        result = dm_stmt_query(stmt);
        if (result) {
            printf("   匹配 '%s' 的员工:\n", patterns[i]);
            int found = 0;
            while (dm_fetch_row(result)) {
                printf("     %s: %.2f\n", dm_get_string(result, 0), dm_get_double(result, 1));
                found = 1;
            }
            if (!found) {
                printf("     (无匹配)\n");
            }
            dm_free_result(result);
        }
    }
    dm_stmt_close(stmt);
    printf("\n");
    
    /* 5. 使用预处理语句更新 */
    printf("5. 预处理更新 - 按ID更新薪资\n");
    
    stmt = dm_prepare(conn, "UPDATE test_prepared SET salary = :1 WHERE id = :2");
    if (!stmt) {
        fprintf(stderr, "   预处理失败: %s\n", dm_error(conn));
        goto cleanup;
    }
    
    /* 更新 ID=1 的员工薪资 */
    dm_bind_double(stmt, 1, 10000.00);
    dm_bind_int(stmt, 2, 1);
    
    int64_t affected = dm_stmt_execute(stmt);
    printf("   更新 ID=1 的薪资为 10000.00, 影响行数: %ld\n", (long)affected);
    
    /* 更新 ID=3 的员工薪资 */
    dm_bind_double(stmt, 1, 18000.00);
    dm_bind_int(stmt, 2, 3);
    
    affected = dm_stmt_execute(stmt);
    printf("   更新 ID=3 的薪资为 18000.00, 影响行数: %ld\n", (long)affected);
    
    dm_stmt_close(stmt);
    dm_commit(conn);
    printf("\n");
    
    /* 6. 验证更新结果 */
    printf("6. 验证更新结果\n");
    result = dm_query(conn, "SELECT id, name, salary FROM test_prepared ORDER BY id");
    if (result) {
        while (dm_fetch_row(result)) {
            printf("   ID: %d, %s: %.2f\n",
                   dm_get_int(result, 0),
                   dm_get_string(result, 1),
                   dm_get_double(result, 2));
        }
        dm_free_result(result);
    }
    printf("\n");
    
    /* 7. 使用预处理语句删除 */
    printf("7. 预处理删除 - 按薪资范围删除\n");
    
    stmt = dm_prepare(conn, "DELETE FROM test_prepared WHERE salary < :1");
    if (!stmt) {
        fprintf(stderr, "   预处理失败: %s\n", dm_error(conn));
        goto cleanup;
    }
    
    dm_bind_double(stmt, 1, 8000.00);
    affected = dm_stmt_execute(stmt);
    printf("   删除薪资低于 8000 的员工, 影响行数: %ld\n", (long)affected);
    
    dm_stmt_close(stmt);
    dm_commit(conn);
    printf("\n");
    
    /* 8. 处理 NULL 值 */
    printf("8. 处理 NULL 值\n");
    
    /* 插入包含 NULL 的记录 */
    stmt = dm_prepare(conn, "INSERT INTO test_prepared (id, name, age, salary) VALUES (:1, :2, :3, :4)");
    if (stmt) {
        dm_bind_int(stmt, 1, 100);
        dm_bind_string(stmt, 2, "NullTest");
        dm_bind_null(stmt, 3);  /* age 为 NULL */
        dm_bind_double(stmt, 4, 5000.00);
        
        affected = dm_stmt_execute(stmt);
        printf("   插入包含 NULL 的记录, 影响行数: %ld\n", (long)affected);
        dm_stmt_close(stmt);
        dm_commit(conn);
    }
    
    /* 查询并检查 NULL */
    result = dm_query(conn, "SELECT id, name, age, salary FROM test_prepared WHERE id = 100");
    if (result && dm_fetch_row(result)) {
        printf("   ID: %d, 姓名: %s, 年龄: %s, 薪资: %.2f\n",
               dm_get_int(result, 0),
               dm_get_string(result, 1),
               dm_is_null(result, 2) ? "NULL" : dm_get_string(result, 2),
               dm_get_double(result, 3));
        dm_free_result(result);
    }
    printf("\n");
    
cleanup:
    /* 清理 */
    printf("9. 清理测试表...\n");
    dm_execute(conn, "DROP TABLE test_prepared");
    dm_commit(conn);
    printf("   完成\n\n");
    
    dm_disconnect(conn);
    dm_cleanup();
    
    printf("=== 示例结束 ===\n");
    return 0;
}

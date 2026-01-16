/*
 * 示例 2: 查询执行
 * 演示如何执行 SQL 查询和获取结果
 */

#include <stdio.h>
#include <stdlib.h>
#include "dm_wrapper.h"

#define DM_HOST     "10.5.1.242:5236"
#define DM_USER     "SYSDBA"
#define DM_PASSWORD "SYSDBA_dm001"

void print_separator(void)
{
    printf("----------------------------------------\n");
}

int main(int argc, char *argv[])
{
    dm_conn_t *conn = NULL;
    dm_result_t *result = NULL;
    int64_t affected;
    
    printf("=== 达梦数据库查询执行示例 ===\n\n");
    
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
    dm_execute(conn, "DROP TABLE IF EXISTS test_query");
    affected = dm_execute(conn, 
        "CREATE TABLE test_query ("
        "  id INT PRIMARY KEY,"
        "  name VARCHAR(50),"
        "  age INT,"
        "  salary DECIMAL(10,2),"
        "  created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP"
        ")");
    if (affected >= 0) {
        printf("   表创建成功\n\n");
    } else {
        printf("   表创建失败: %s\n\n", dm_error(conn));
    }
    
    /* 2. 插入数据 */
    printf("2. 插入测试数据...\n");
    const char *inserts[] = {
        "INSERT INTO test_query (id, name, age, salary) VALUES (1, '张三', 28, 8500.50)",
        "INSERT INTO test_query (id, name, age, salary) VALUES (2, '李四', 35, 12000.00)",
        "INSERT INTO test_query (id, name, age, salary) VALUES (3, '王五', 42, 15000.75)",
        "INSERT INTO test_query (id, name, age, salary) VALUES (4, '赵六', 25, 6800.00)",
        "INSERT INTO test_query (id, name, age, salary) VALUES (5, '钱七', 31, 9500.25)"
    };
    
    for (int i = 0; i < 5; i++) {
        affected = dm_execute(conn, inserts[i]);
        if (affected > 0) {
            printf("   插入第 %d 条记录成功\n", i + 1);
        }
    }
    dm_commit(conn);
    printf("\n");
    
    /* 3. 简单查询 */
    printf("3. 简单查询 - SELECT * FROM test_query\n");
    print_separator();
    
    result = dm_query(conn, "SELECT * FROM test_query ORDER BY id");
    if (result) {
        printf("列数: %d\n", dm_num_fields(result));
        
        /* 打印列名 */
        dm_column_info_t col_info;
        printf("| ");
        for (int i = 0; i < dm_num_fields(result); i++) {
            dm_get_column_info(result, i, &col_info);
            printf("%-15s | ", col_info.name);
        }
        printf("\n");
        print_separator();
        
        /* 打印数据 */
        while (dm_fetch_row(result)) {
            printf("| ");
            for (int i = 0; i < dm_num_fields(result); i++) {
                const char *val = dm_get_string(result, i);
                printf("%-15s | ", val ? val : "NULL");
            }
            printf("\n");
        }
        
        printf("共 %ld 行\n", (long)dm_num_rows(result));
        dm_free_result(result);
    }
    printf("\n");
    
    /* 4. 条件查询 */
    printf("4. 条件查询 - 年龄大于30的员工\n");
    print_separator();
    
    result = dm_query(conn, "SELECT name, age, salary FROM test_query WHERE age > 30");
    if (result) {
        while (dm_fetch_row(result)) {
            printf("姓名: %s, 年龄: %d, 薪资: %.2f\n",
                   dm_get_string(result, 0),
                   dm_get_int(result, 1),
                   dm_get_double(result, 2));
        }
        dm_free_result(result);
    }
    printf("\n");
    
    /* 5. 聚合查询 */
    printf("5. 聚合查询 - 统计信息\n");
    print_separator();
    
    result = dm_query(conn, 
        "SELECT COUNT(*) as cnt, AVG(age) as avg_age, "
        "SUM(salary) as total_salary FROM test_query");
    if (result) {
        if (dm_fetch_row(result)) {
            printf("员工总数: %d\n", dm_get_int(result, 0));
            printf("平均年龄: %.1f\n", dm_get_double(result, 1));
            printf("薪资总额: %.2f\n", dm_get_double(result, 2));
        }
        dm_free_result(result);
    }
    printf("\n");
    
    /* 6. 更新数据 */
    printf("6. 更新数据 - 给所有人加薪10%%\n");
    affected = dm_execute(conn, "UPDATE test_query SET salary = salary * 1.1");
    printf("   影响行数: %ld\n", (long)affected);
    dm_commit(conn);
    printf("\n");
    
    /* 7. 验证更新 */
    printf("7. 验证更新结果\n");
    print_separator();
    
    result = dm_query(conn, "SELECT name, salary FROM test_query ORDER BY id");
    if (result) {
        while (dm_fetch_row(result)) {
            printf("%s: %.2f\n", dm_get_string(result, 0), dm_get_double(result, 1));
        }
        dm_free_result(result);
    }
    printf("\n");
    
    /* 8. 删除数据 */
    printf("8. 删除数据 - 删除年龄小于30的记录\n");
    affected = dm_execute(conn, "DELETE FROM test_query WHERE age < 30");
    printf("   删除行数: %ld\n", (long)affected);
    dm_commit(conn);
    printf("\n");
    
    /* 9. 清理测试表 */
    printf("9. 清理测试表...\n");
    dm_execute(conn, "DROP TABLE test_query");
    dm_commit(conn);
    printf("   完成\n\n");
    
    /* 断开连接 */
    dm_disconnect(conn);
    dm_cleanup();
    
    printf("=== 示例结束 ===\n");
    return 0;
}

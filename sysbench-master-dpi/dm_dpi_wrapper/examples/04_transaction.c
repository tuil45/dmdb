/*
 * 示例 4: 事务操作
 * 演示如何使用事务进行数据操作
 */

#include <stdio.h>
#include <stdlib.h>
#include "dm_wrapper.h"

#define DM_HOST     "10.5.1.242:5236"
#define DM_USER     "SYSDBA"
#define DM_PASSWORD "SYSDBA_dm001"
/* 显示账户余额 */
void show_balances(dm_conn_t *conn)
{
    dm_result_t *result = dm_query(conn, 
        "SELECT account_id, name, balance FROM test_accounts ORDER BY account_id");
    if (result) {
        printf("   %-10s %-15s %s\n", "账户ID", "姓名", "余额");
        printf("   %-10s %-15s %s\n", "------", "----", "----");
        while (dm_fetch_row(result)) {
            printf("   %-10d %-15s %.2f\n",
                   dm_get_int(result, 0),
                   dm_get_string(result, 1),
                   dm_get_double(result, 2));
        }
        dm_free_result(result);
    }
}

/* 转账函数 - 演示事务使用 */
int transfer_money(dm_conn_t *conn, int from_id, int to_id, double amount)
{
    dm_stmt_t *stmt = NULL;
    dm_result_t *result = NULL;
    double from_balance = 0;
    int success = 0;
    
    printf("\n   执行转账: 从账户 %d 转 %.2f 到账户 %d\n", from_id, amount, to_id);
    
    /* 开始事务 */
    if (dm_begin(conn) != DM_OK) {
        printf("   错误: 无法开始事务\n");
        return 0;
    }
    
    /* 检查源账户余额 */
    stmt = dm_prepare(conn, "SELECT balance FROM test_accounts WHERE account_id = :1 FOR UPDATE");
    if (!stmt) {
        printf("   错误: 预处理失败\n");
        dm_rollback(conn);
        return 0;
    }
    
    dm_bind_int(stmt, 1, from_id);
    result = dm_stmt_query(stmt);
    
    if (result && dm_fetch_row(result)) {
        from_balance = dm_get_double(result, 0);
        dm_free_result(result);
    } else {
        printf("   错误: 源账户不存在\n");
        dm_stmt_close(stmt);
        dm_rollback(conn);
        return 0;
    }
    dm_stmt_close(stmt);
    
    /* 检查余额是否足够 */
    if (from_balance < amount) {
        printf("   错误: 余额不足 (当前: %.2f, 需要: %.2f)\n", from_balance, amount);
        dm_rollback(conn);
        return 0;
    }
    
    /* 扣减源账户 */
    stmt = dm_prepare(conn, "UPDATE test_accounts SET balance = balance - :1 WHERE account_id = :2");
    if (!stmt) {
        dm_rollback(conn);
        return 0;
    }
    
    dm_bind_double(stmt, 1, amount);
    dm_bind_int(stmt, 2, from_id);
    
    if (dm_stmt_execute(stmt) < 0) {
        printf("   错误: 扣减源账户失败\n");
        dm_stmt_close(stmt);
        dm_rollback(conn);
        return 0;
    }
    dm_stmt_close(stmt);
    
    /* 增加目标账户 */
    stmt = dm_prepare(conn, "UPDATE test_accounts SET balance = balance + :1 WHERE account_id = :2");
    if (!stmt) {
        dm_rollback(conn);
        return 0;
    }
    
    dm_bind_double(stmt, 1, amount);
    dm_bind_int(stmt, 2, to_id);
    
    int64_t affected = dm_stmt_execute(stmt);
    dm_stmt_close(stmt);
    
    if (affected <= 0) {
        printf("   错误: 目标账户不存在\n");
        dm_rollback(conn);
        return 0;
    }
    
    /* 提交事务 */
    if (dm_commit(conn) == DM_OK) {
        printf("   转账成功!\n");
        success = 1;
    } else {
        printf("   错误: 提交事务失败\n");
        dm_rollback(conn);
    }
    
    return success;
}

int main(int argc, char *argv[])
{
    dm_conn_t *conn = NULL;
    
    printf("=== 达梦数据库事务操作示例 ===\n\n");
    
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
    
    /* 关闭自动提交 */
    dm_set_autocommit(conn, false);
    printf("已连接到数据库 (自动提交: 关闭)\n\n");
    
    /* 1. 创建测试表 */
    printf("1. 创建账户表...\n");
    dm_execute(conn, "DROP TABLE IF EXISTS test_accounts");
    dm_execute(conn, 
        "CREATE TABLE test_accounts ("
        "  account_id INT PRIMARY KEY,"
        "  name VARCHAR(50),"
        "  balance DECIMAL(15,2)"
        ")");
    dm_commit(conn);
    printf("   完成\n\n");
    
    /* 2. 初始化账户数据 */
    printf("2. 初始化账户数据...\n");
    dm_execute(conn, "INSERT INTO test_accounts VALUES (1, '张三', 10000.00)");
    dm_execute(conn, "INSERT INTO test_accounts VALUES (2, '李四', 5000.00)");
    dm_execute(conn, "INSERT INTO test_accounts VALUES (3, '王五', 8000.00)");
    dm_commit(conn);
    printf("   完成\n\n");
    
    /* 3. 显示初始余额 */
    printf("3. 初始账户余额:\n");
    show_balances(conn);
    printf("\n");
    
    /* 4. 成功的转账 */
    printf("4. 测试成功的转账:\n");
    transfer_money(conn, 1, 2, 2000.00);
    printf("\n   转账后余额:\n");
    show_balances(conn);
    printf("\n");
    
    /* 5. 失败的转账 - 余额不足 */
    printf("5. 测试失败的转账 (余额不足):\n");
    transfer_money(conn, 2, 3, 10000.00);
    printf("\n   余额应保持不变:\n");
    show_balances(conn);
    printf("\n");
    
    /* 6. 失败的转账 - 目标账户不存在 */
    printf("6. 测试失败的转账 (目标账户不存在):\n");
    transfer_money(conn, 1, 999, 1000.00);
    printf("\n   余额应保持不变:\n");
    show_balances(conn);
    printf("\n");
    
    /* 7. 演示回滚 */
    printf("7. 演示手动回滚:\n");
    printf("   插入一条记录...\n");
    dm_execute(conn, "INSERT INTO test_accounts VALUES (4, '赵六', 3000.00)");
    printf("   插入后:\n");
    show_balances(conn);
    
    printf("\n   执行回滚...\n");
    dm_rollback(conn);
    printf("   回滚后:\n");
    show_balances(conn);
    printf("\n");
    
    /* 8. 演示提交 */
    printf("8. 演示手动提交:\n");
    printf("   插入一条记录...\n");
    dm_execute(conn, "INSERT INTO test_accounts VALUES (4, '赵六', 3000.00)");
    printf("   执行提交...\n");
    dm_commit(conn);
    printf("   提交后:\n");
    show_balances(conn);
    printf("\n");
    
    /* 9. 批量操作事务 */
    printf("9. 批量操作事务:\n");
    dm_begin(conn);
    
    printf("   批量更新所有账户余额 +10%%...\n");
    int64_t affected = dm_execute(conn, "UPDATE test_accounts SET balance = balance * 1.1");
    printf("   影响行数: %ld\n", (long)affected);
    
    printf("   删除余额低于 5000 的账户...\n");
    affected = dm_execute(conn, "DELETE FROM test_accounts WHERE balance < 5000");
    printf("   删除行数: %ld\n", (long)affected);
    
    dm_commit(conn);
    printf("   事务已提交\n");
    printf("   最终余额:\n");
    show_balances(conn);
    printf("\n");
    
    /* 清理 */
    printf("10. 清理测试表...\n");
    dm_execute(conn, "DROP TABLE test_accounts");
    dm_commit(conn);
    printf("    完成\n\n");
    
    dm_disconnect(conn);
    dm_cleanup();
    
    printf("=== 示例结束 ===\n");
    return 0;
}

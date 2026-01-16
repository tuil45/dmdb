/*
 * HSS 测试 - 验证连接和 SQL
 */

#include <stdio.h>
#include <stdlib.h>
#include "dm_wrapper.h"

#define DM_HOST     "10.5.1.36:5236"
#define DM_USER     "hss"
#define DM_PASSWORD "Hss_dm001"

int main(void)
{
    dm_conn_t *conn = NULL;
    dm_stmt_t *stmt = NULL;
    dm_result_t *result = NULL;
    
    printf("=== HSS 连接测试 ===\n\n");
    
    /* 初始化 */
    if (dm_init() != DM_OK) {
        fprintf(stderr, "DPI 初始化失败\n");
        return 1;
    }
    
    /* 连接 */
    printf("连接到 %s...\n", DM_HOST);
    conn = dm_connect(DM_HOST, DM_USER, DM_PASSWORD);
    if (!conn) {
        fprintf(stderr, "连接失败\n");
        dm_cleanup();
        return 1;
    }
    printf("连接成功\n\n");
    
    /* 测试简单查询 */
    printf("测试简单查询...\n");
    result = dm_query(conn, "SELECT SYSDATE FROM DUAL");
    if (result) {
        if (dm_fetch_row(result)) {
            printf("  结果: %s\n", dm_get_string(result, 0));
        }
        dm_free_result(result);
    } else {
        printf("  失败: %s\n", dm_error(conn));
    }
    printf("\n");
    
    /* 测试 impi 表 */
    printf("测试 impi 表...\n");
    result = dm_query(conn, "SELECT COUNT(*) FROM impi");
    if (result) {
        if (dm_fetch_row(result)) {
            printf("  impi 记录数: %d\n", dm_get_int(result, 0));
        }
        dm_free_result(result);
    } else {
        printf("  失败: %s\n", dm_error(conn));
    }
    printf("\n");
    
    /* 测试预处理语句 */
    printf("测试预处理语句...\n");
    stmt = dm_prepare(conn, "SELECT id, imsu_id FROM impi WHERE \"identity\" = :1");
    if (!stmt) {
        printf("  准备失败: %s\n", dm_error(conn));
    } else {
        printf("  准备成功\n");
        
        /* 绑定参数并执行 */
        dm_bind_string(stmt, 1, "+86371810500@comleader.com");
        result = dm_stmt_query(stmt);
        if (result) {
            if (dm_fetch_row(result)) {
                printf("  查询结果: id=%d, imsu_id=%d\n", 
                       dm_get_int(result, 0), dm_get_int(result, 1));
            } else {
                printf("  无结果\n");
            }
            dm_free_result(result);
        } else {
            printf("  执行失败: %s\n", dm_error(conn));
        }
        
        dm_stmt_close(stmt);
    }
    printf("\n");
    
    /* 清理 */
    dm_disconnect(conn);
    dm_cleanup();
    
    printf("=== 测试完成 ===\n");
    return 0;
}

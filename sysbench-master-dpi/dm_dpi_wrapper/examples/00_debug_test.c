/*
 * 调试测试程序
 */

#include <stdio.h>
#include <stdlib.h>
#include "dm_wrapper.h"

#define DM_HOST     "10.5.1.242:5236"
#define DM_USER     "SYSDBA"
#define DM_PASSWORD "SYSDBA_dm001"

int main(int argc, char *argv[])
{
    dm_conn_t *conn = NULL;
    dm_result_t *result = NULL;
    
    (void)argc;
    (void)argv;
    
    printf("=== 调试测试 ===\n\n");
    
    /* 初始化 DPI 环境 */
    printf("1. 初始化 DPI 环境...\n");
    if (dm_init() != DM_OK) {
        fprintf(stderr, "   错误: DPI 环境初始化失败\n");
        return 1;
    }
    printf("   成功\n\n");
    
    /* 连接数据库 */
    printf("2. 连接数据库...\n");
    conn = dm_connect(DM_HOST, DM_USER, DM_PASSWORD);
    if (!conn) {
        fprintf(stderr, "   错误: 连接失败\n");
        dm_cleanup();
        return 1;
    }
    printf("   连接成功!\n\n");
    
    /* 简单查询测试 */
    printf("3. 简单查询测试 (SELECT 1 FROM DUAL)...\n");
    result = dm_query(conn, "SELECT 1 FROM DUAL");
    if (result) {
        printf("   查询成功, 列数: %d\n", dm_num_fields(result));
        if (dm_fetch_row(result)) {
            printf("   结果: %s\n", dm_get_string(result, 0));
        }
        printf("   释放结果集...\n");
        dm_free_result(result);
        printf("   释放完成\n");
    } else {
        printf("   查询失败: %s\n", dm_error(conn));
    }
    printf("\n");
    
    /* 测试 V$VERSION */
    printf("4. 测试 V$VERSION 查询...\n");
    result = dm_query(conn, "SELECT * FROM V$VERSION WHERE ROWNUM = 1");
    if (result) {
        printf("   查询成功, 列数: %d\n", dm_num_fields(result));
        if (dm_fetch_row(result)) {
            printf("   第一列: %s\n", dm_get_string(result, 0) ? dm_get_string(result, 0) : "NULL");
        }
        dm_free_result(result);
    } else {
        printf("   查询失败: %s\n", dm_error(conn));
    }
    printf("\n");
    
    /* 断开连接 */
    printf("5. 断开连接...\n");
    dm_disconnect(conn);
    printf("   已断开\n\n");
    
    /* 清理 */
    printf("6. 清理资源...\n");
    dm_cleanup();
    printf("   完成\n\n");
    
    printf("=== 测试结束 ===\n");
    return 0;
}

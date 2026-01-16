/*
 * 示例 1: 基础数据库连接
 * 演示如何连接和断开达梦数据库
 */

#include <stdio.h>
#include <stdlib.h>
#include "dm_wrapper.h"

/* 连接配置 - 请根据实际环境修改 */
#define DM_HOST     "10.5.1.242:5236"
#define DM_USER     "SYSDBA"
#define DM_PASSWORD "SYSDBA_dm001"

int main(int argc, char *argv[])
{
    dm_conn_t *conn = NULL;
    const char *host = (argc > 1) ? argv[1] : DM_HOST;
    const char *user = (argc > 2) ? argv[2] : DM_USER;
    const char *pass = (argc > 3) ? argv[3] : DM_PASSWORD;
    
    printf("=== 达梦数据库基础连接示例 ===\n\n");
    
    /* 初始化 DPI 环境 */
    printf("1. 初始化 DPI 环境...\n");
    if (dm_init() != DM_OK) {
        fprintf(stderr, "   错误: DPI 环境初始化失败\n");
        return 1;
    }
    printf("   成功\n\n");
    
    /* 方式一: 简单连接 */
    printf("2. 使用简单方式连接数据库...\n");
    printf("   主机: %s\n", host);
    printf("   用户: %s\n", user);
    
    conn = dm_connect(host, user, pass);
    if (!conn) {
        fprintf(stderr, "   错误: 连接失败\n");
        dm_cleanup();
        return 1;
    }
    printf("   连接成功!\n\n");
    
    /* 检查连接状态 */
    printf("3. 检查连接状态...\n");
    if (dm_is_connected(conn)) {
        printf("   连接有效\n\n");
    }
    
    /* 获取服务器版本 */
    printf("4. 获取服务器版本...\n");
    printf("   %s\n\n", dm_server_version(conn));
    
    /* Ping 测试 */
    printf("5. Ping 测试...\n");
    if (dm_ping(conn) == DM_OK) {
        printf("   Ping 成功\n\n");
    }
    
    /* 断开连接 */
    printf("6. 断开连接...\n");
    dm_disconnect(conn);
    printf("   已断开\n\n");
    
    /* 方式二: 使用配置结构连接 */
    printf("7. 使用配置结构连接...\n");
    dm_config_t config = {
        .host = host,
        .user = user,
        .password = pass,
        .auto_commit = false,
        .connect_timeout = 30,
        .read_timeout = 60
    };
    
    conn = dm_connect_with_config(&config);
    if (!conn) {
        fprintf(stderr, "   错误: 连接失败\n");
        dm_cleanup();
        return 1;
    }
    printf("   连接成功!\n\n");
    
    /* 测试重连 */
    printf("8. 测试重连功能...\n");
    if (dm_reconnect(conn) == DM_OK) {
        printf("   重连成功\n\n");
    }
    
    /* 清理 */
    printf("9. 清理资源...\n");
    dm_disconnect(conn);
    dm_cleanup();
    printf("   完成\n\n");
    
    printf("=== 示例结束 ===\n");
    return 0;
}

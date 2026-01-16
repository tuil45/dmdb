/*
 * 直接使用 DPI 接口测试 dpi_exec_add_batch
 * 不使用 wrapper 封装，验证原生 API 行为
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "DPI.h"
#include "DPIext.h"
#include "DPItypes.h"

#define DM_HOST     "10.5.1.242:5236"
#define DM_USER     "SYSDBA"
#define DM_PASSWORD "SYSDBA_dm001"

#define BATCH_SIZE  100

/* 打印 DPI 错误信息 */
static void print_dpi_error(sdint2 hndl_type, dhandle hndl, const char *context)
{
    sdbyte err_msg[512];
    sdint2 msg_len;
    sdint4 err_code;
    
    DPIRETURN rc = dpi_get_diag_rec(hndl_type, hndl, 1, &err_code, 
                                     err_msg, sizeof(err_msg), &msg_len);
    if (rc == DSQL_SUCCESS || rc == DSQL_SUCCESS_WITH_INFO) {
        printf("   [%s] 错误码: %d, 信息: %s\n", context, (int)err_code, err_msg);
    } else {
        printf("   [%s] 无法获取错误信息 (rc=%d)\n", context, (int)rc);
    }
}

int main(int argc, char *argv[])
{
    dhenv henv = NULL;
    dhcon hdbc = NULL;
    dhstmt hstmt = NULL;
    DPIRETURN rc;
    int i;
    
    (void)argc;
    (void)argv;
    
    printf("=== 直接测试 DPI dpi_exec_add_batch 接口 ===\n\n");
    
    /* 1. 初始化环境 */
    printf("1. 初始化 DPI 环境...\n");
    rc = dpi_alloc_env(&henv);
    if (rc != DSQL_SUCCESS) {
        fprintf(stderr, "   dpi_alloc_env 失败\n");
        return 1;
    }
    printf("   完成\n\n");
    
    /* 2. 分配连接句柄并连接 */
    printf("2. 连接数据库...\n");
    rc = dpi_alloc_con(henv, &hdbc);
    if (rc != DSQL_SUCCESS) {
        fprintf(stderr, "   dpi_alloc_con 失败\n");
        goto cleanup;
    }
    
    /* 关闭自动提交 */
    dpi_set_con_attr(hdbc, DSQL_ATTR_AUTOCOMMIT, (dpointer)DSQL_AUTOCOMMIT_OFF, 0);
    
    rc = dpi_login(hdbc, (sdbyte *)DM_HOST, (sdbyte *)DM_USER, (sdbyte *)DM_PASSWORD);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        print_dpi_error(DSQL_HANDLE_DBC, hdbc, "dpi_login");
        goto cleanup;
    }
    printf("   已连接到: %s\n\n", DM_HOST);
    
    /* 3. 创建测试表 */
    printf("3. 创建测试表...\n");
    rc = dpi_alloc_stmt(hdbc, &hstmt);
    if (rc != DSQL_SUCCESS) {
        print_dpi_error(DSQL_HANDLE_DBC, hdbc, "dpi_alloc_stmt");
        goto cleanup;
    }
    
    rc = dpi_exec_direct(hstmt, (sdbyte *)"DROP TABLE IF EXISTS test_dpi_batch");
    dpi_free_stmt(hstmt);
    
    rc = dpi_alloc_stmt(hdbc, &hstmt);
    rc = dpi_exec_direct(hstmt, (sdbyte *)
        "CREATE TABLE test_dpi_batch ("
        "  id INT,"
        "  name VARCHAR(50),"
        "  value INT"
        ")");
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        print_dpi_error(DSQL_HANDLE_STMT, hstmt, "CREATE TABLE");
        goto cleanup;
    }
    dpi_commit(hdbc);
    dpi_free_stmt(hstmt);
    hstmt = NULL;
    printf("   完成\n\n");
    
    /* 4. 测试批量插入 - 使用数组绑定方式 */
    printf("4. 测试批量插入 (数组绑定方式)...\n");
    
    /* 分配数据数组 - 所有数据必须在内存中保持有效 */
    int *ids = (int *)malloc(BATCH_SIZE * sizeof(int));
    char (*names)[64] = (char (*)[64])malloc(BATCH_SIZE * 64);
    int *values = (int *)malloc(BATCH_SIZE * sizeof(int));
    slength *id_inds = (slength *)malloc(BATCH_SIZE * sizeof(slength));
    slength *name_inds = (slength *)malloc(BATCH_SIZE * sizeof(slength));
    slength *value_inds = (slength *)malloc(BATCH_SIZE * sizeof(slength));
    
    if (!ids || !names || !values || !id_inds || !name_inds || !value_inds) {
        fprintf(stderr, "   内存分配失败\n");
        goto cleanup;
    }
    
    /* 填充测试数据 */
    for (i = 0; i < BATCH_SIZE; i++) {
        ids[i] = i + 1;
        snprintf(names[i], 64, "batch_user_%d", i + 1);
        values[i] = (i + 1) * 10;
        id_inds[i] = 0;
        name_inds[i] = strlen(names[i]);
        value_inds[i] = 0;
    }
    
    /* 准备语句 */
    rc = dpi_alloc_stmt(hdbc, &hstmt);
    if (rc != DSQL_SUCCESS) {
        print_dpi_error(DSQL_HANDLE_DBC, hdbc, "dpi_alloc_stmt");
        goto cleanup;
    }
    
    rc = dpi_prepare(hstmt, (sdbyte *)"INSERT INTO test_dpi_batch (id, name, value) VALUES (:1, :2, :3)");
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        print_dpi_error(DSQL_HANDLE_STMT, hstmt, "dpi_prepare");
        goto cleanup;
    }
    
    /* 设置参数集大小 */
    rc = dpi_set_stmt_attr(hstmt, DSQL_ATTR_PARAMSET_SIZE, (dpointer)(ulength)BATCH_SIZE, 0);
    if (rc != DSQL_SUCCESS) {
        print_dpi_error(DSQL_HANDLE_STMT, hstmt, "DSQL_ATTR_PARAMSET_SIZE");
        printf("   警告: 设置 PARAMSET_SIZE 失败，尝试逐行添加方式\n");
    }
    
    /* 绑定参数数组 */
    rc = dpi_bind_param(hstmt, 1, DSQL_PARAM_INPUT, DSQL_C_SLONG, DSQL_INT, 
                        0, 0, ids, sizeof(int), id_inds);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        print_dpi_error(DSQL_HANDLE_STMT, hstmt, "bind param 1");
        goto cleanup;
    }
    
    rc = dpi_bind_param(hstmt, 2, DSQL_PARAM_INPUT, DSQL_C_NCHAR, DSQL_VARCHAR, 
                        64, 0, names, 64, name_inds);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        print_dpi_error(DSQL_HANDLE_STMT, hstmt, "bind param 2");
        goto cleanup;
    }
    
    rc = dpi_bind_param(hstmt, 3, DSQL_PARAM_INPUT, DSQL_C_SLONG, DSQL_INT, 
                        0, 0, values, sizeof(int), value_inds);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        print_dpi_error(DSQL_HANDLE_STMT, hstmt, "bind param 3");
        goto cleanup;
    }
    
    /* 执行批量插入 */
    printf("   执行批量插入...\n");
    rc = dpi_exec(hstmt);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        print_dpi_error(DSQL_HANDLE_STMT, hstmt, "dpi_exec");
        goto cleanup;
    }
    
    /* 获取影响行数 */
    sdint8 row_count = 0;
    dpi_row_count(hstmt, &row_count);
    printf("   成功插入 %lld 行\n", (long long)row_count);
    
    dpi_commit(hdbc);
    dpi_free_stmt(hstmt);
    hstmt = NULL;
    
    /* 5. 验证数据 */
    printf("\n5. 验证插入的数据...\n");
    rc = dpi_alloc_stmt(hdbc, &hstmt);
    rc = dpi_exec_direct(hstmt, (sdbyte *)"SELECT COUNT(*) FROM test_dpi_batch");
    if (rc == DSQL_SUCCESS || rc == DSQL_SUCCESS_WITH_INFO) {
        char buf[64];
        slength ind;
        dpi_bind_col(hstmt, 1, DSQL_C_NCHAR, buf, sizeof(buf), &ind);
        ulength row_num;
        if (dpi_fetch(hstmt, &row_num) == DSQL_SUCCESS) {
            printf("   总行数: %s\n", buf);
        }
    }
    dpi_free_stmt(hstmt);
    hstmt = NULL;
    
    /* 显示前 5 条 */
    printf("\n   前 5 条记录:\n");
    rc = dpi_alloc_stmt(hdbc, &hstmt);
    rc = dpi_exec_direct(hstmt, (sdbyte *)"SELECT * FROM test_dpi_batch WHERE ROWNUM <= 5 ORDER BY id");
    if (rc == DSQL_SUCCESS || rc == DSQL_SUCCESS_WITH_INFO) {
        char col1[32], col2[64], col3[32];
        slength ind1, ind2, ind3;
        dpi_bind_col(hstmt, 1, DSQL_C_NCHAR, col1, sizeof(col1), &ind1);
        dpi_bind_col(hstmt, 2, DSQL_C_NCHAR, col2, sizeof(col2), &ind2);
        dpi_bind_col(hstmt, 3, DSQL_C_NCHAR, col3, sizeof(col3), &ind3);
        
        ulength row_num;
        while (dpi_fetch(hstmt, &row_num) == DSQL_SUCCESS) {
            printf("   ID: %s, Name: %s, Value: %s\n", col1, col2, col3);
        }
    }
    dpi_free_stmt(hstmt);
    hstmt = NULL;
    
    printf("\n=== 测试完成 ===\n");
    printf("测试表 test_dpi_batch 已保留，可使用 dmdba 用户验证\n");
    
cleanup:
    free(ids);
    free(names);
    free(values);
    free(id_inds);
    free(name_inds);
    free(value_inds);
    
    if (hstmt) dpi_free_stmt(hstmt);
    if (hdbc) {
        dpi_logout(hdbc);
        dpi_free_con(hdbc);
    }
    if (henv) dpi_free_env(henv);
    
    return 0;
}

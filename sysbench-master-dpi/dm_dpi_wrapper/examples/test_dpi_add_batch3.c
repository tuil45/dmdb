/*
 * 测试 dpi_exec_add_batch - 尝试不同的初始化顺序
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

#define BATCH_SIZE  10

static void print_dpi_error(sdint2 hndl_type, dhandle hndl, const char *context)
{
    sdbyte err_msg[512];
    sdint2 msg_len;
    sdint4 err_code;
    
    DPIRETURN rc = dpi_get_diag_rec(hndl_type, hndl, 1, &err_code, 
                                     err_msg, sizeof(err_msg), &msg_len);
    if (rc == DSQL_SUCCESS || rc == DSQL_SUCCESS_WITH_INFO) {
        printf("   [%s] 错误码: %d, 信息: %s\n", context, (int)err_code, err_msg);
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
    
    printf("=== 测试 dpi_exec_add_batch - 不同初始化顺序 ===\n\n");
    
    /* 初始化 */
    dpi_alloc_env(&henv);
    dpi_alloc_con(henv, &hdbc);
    dpi_set_con_attr(hdbc, DSQL_ATTR_AUTOCOMMIT, (dpointer)DSQL_AUTOCOMMIT_OFF, 0);
    
    rc = dpi_login(hdbc, (sdbyte *)DM_HOST, (sdbyte *)DM_USER, (sdbyte *)DM_PASSWORD);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        print_dpi_error(DSQL_HANDLE_DBC, hdbc, "dpi_login");
        goto cleanup;
    }
    printf("已连接到: %s\n\n", DM_HOST);
    
    /* 创建测试表 */
    dpi_alloc_stmt(hdbc, &hstmt);
    dpi_exec_direct(hstmt, (sdbyte *)"DROP TABLE IF EXISTS test_add_batch3");
    dpi_free_stmt(hstmt);
    
    dpi_alloc_stmt(hdbc, &hstmt);
    dpi_exec_direct(hstmt, (sdbyte *)
        "CREATE TABLE test_add_batch3 (id INT, name VARCHAR(50), value INT)");
    dpi_commit(hdbc);
    dpi_free_stmt(hstmt);
    hstmt = NULL;
    printf("测试表已创建\n\n");
    
    /* ============================================
     * 方式: 先设置 PARAMSET_SIZE，再绑定，再 add_batch
     * ============================================ */
    printf("方式: 先设置 PARAMSET_SIZE = %d\n", BATCH_SIZE);
    
    /* 分配数组 */
    int *ids = (int *)malloc(BATCH_SIZE * sizeof(int));
    char (*names)[64] = (char (*)[64])malloc(BATCH_SIZE * 64);
    int *values = (int *)malloc(BATCH_SIZE * sizeof(int));
    slength *id_inds = (slength *)calloc(BATCH_SIZE, sizeof(slength));
    slength *name_inds = (slength *)calloc(BATCH_SIZE, sizeof(slength));
    slength *value_inds = (slength *)calloc(BATCH_SIZE, sizeof(slength));
    
    /* 填充数据 */
    for (i = 0; i < BATCH_SIZE; i++) {
        ids[i] = i + 1;
        snprintf(names[i], 64, "user_%d", i + 1);
        values[i] = (i + 1) * 10;
        name_inds[i] = strlen(names[i]);
    }
    
    dpi_alloc_stmt(hdbc, &hstmt);
    
    rc = dpi_prepare(hstmt, (sdbyte *)"INSERT INTO test_add_batch3 (id, name, value) VALUES (:1, :2, :3)");
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        print_dpi_error(DSQL_HANDLE_STMT, hstmt, "dpi_prepare");
        goto cleanup;
    }
    printf("   prepare 成功\n");
    
    /* 先设置 PARAMSET_SIZE */
    rc = dpi_set_stmt_attr(hstmt, DSQL_ATTR_PARAMSET_SIZE, (dpointer)(ulength)BATCH_SIZE, 0);
    printf("   设置 PARAMSET_SIZE = %d, 返回 %d\n", BATCH_SIZE, (int)rc);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        print_dpi_error(DSQL_HANDLE_STMT, hstmt, "set PARAMSET_SIZE");
    }
    
    /* 绑定数组参数 */
    rc = dpi_bind_param(hstmt, 1, DSQL_PARAM_INPUT, DSQL_C_SLONG, DSQL_INT, 
                        0, 0, ids, sizeof(int), id_inds);
    printf("   绑定参数1, 返回 %d\n", (int)rc);
    
    rc = dpi_bind_param(hstmt, 2, DSQL_PARAM_INPUT, DSQL_C_NCHAR, DSQL_VARCHAR, 
                        64, 0, names, 64, name_inds);
    printf("   绑定参数2, 返回 %d\n", (int)rc);
    
    rc = dpi_bind_param(hstmt, 3, DSQL_PARAM_INPUT, DSQL_C_SLONG, DSQL_INT, 
                        0, 0, values, sizeof(int), value_inds);
    printf("   绑定参数3, 返回 %d\n", (int)rc);
    
    /* 尝试 add_batch */
    printf("\n   尝试 dpi_exec_add_batch:\n");
    for (i = 0; i < 3; i++) {
        rc = dpi_exec_add_batch(hstmt);
        printf("   行 %d: dpi_exec_add_batch 返回 %d\n", i + 1, (int)rc);
        if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
            print_dpi_error(DSQL_HANDLE_STMT, hstmt, "add_batch");
        }
    }
    
    /* 直接执行 dpi_exec (因为已经设置了 PARAMSET_SIZE) */
    printf("\n   直接执行 dpi_exec (使用数组绑定):\n");
    rc = dpi_exec(hstmt);
    printf("   dpi_exec 返回 %d\n", (int)rc);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        print_dpi_error(DSQL_HANDLE_STMT, hstmt, "dpi_exec");
    } else {
        sdint8 row_count = 0;
        dpi_row_count(hstmt, &row_count);
        printf("   成功插入 %lld 行\n", (long long)row_count);
    }
    
    dpi_commit(hdbc);
    dpi_free_stmt(hstmt);
    hstmt = NULL;
    
    /* 验证 */
    printf("\n验证数据:\n");
    dpi_alloc_stmt(hdbc, &hstmt);
    rc = dpi_exec_direct(hstmt, (sdbyte *)"SELECT * FROM test_add_batch3 ORDER BY id");
    if (rc == DSQL_SUCCESS || rc == DSQL_SUCCESS_WITH_INFO) {
        char col1[32], col2[64], col3[32];
        slength ind1, ind2, ind3;
        dpi_bind_col(hstmt, 1, DSQL_C_NCHAR, col1, sizeof(col1), &ind1);
        dpi_bind_col(hstmt, 2, DSQL_C_NCHAR, col2, sizeof(col2), &ind2);
        dpi_bind_col(hstmt, 3, DSQL_C_NCHAR, col3, sizeof(col3), &ind3);
        
        ulength row_num;
        int count = 0;
        while (dpi_fetch(hstmt, &row_num) == DSQL_SUCCESS) {
            printf("   ID: %s, Name: %s, Value: %s\n", col1, col2, col3);
            count++;
        }
        printf("   共 %d 行\n", count);
    }
    dpi_free_stmt(hstmt);
    hstmt = NULL;
    
    printf("\n=== 测试完成 ===\n");
    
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

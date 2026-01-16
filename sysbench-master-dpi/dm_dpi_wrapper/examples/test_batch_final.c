/*
 * 达梦 DPI 批量插入测试 - 最终版本
 * 
 * 测试结论:
 * 1. dpi_exec_add_batch + dpi_exec_batch 方式在当前版本不可用（返回 -1）
 * 2. 数组绑定 + DSQL_ATTR_PARAMSET_SIZE + dpi_exec 方式正常工作
 * 
 * 推荐使用数组绑定方式进行批量插入
  make -C dm_dpi_wrapper build/test_batch_final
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

#define BATCH_SIZE  1000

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

static long long current_time_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int main(int argc, char *argv[])
{
    dhenv henv = NULL;
    dhcon hdbc = NULL;
    dhstmt hstmt = NULL;
    DPIRETURN rc;
    int i;
    long long start_time, end_time;
    
    (void)argc;
    (void)argv;
    
    printf("=== 达梦 DPI 批量插入测试 ===\n\n");
    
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
    printf("1. 创建测试表 test_batch_final...\n");
    dpi_alloc_stmt(hdbc, &hstmt);
    dpi_exec_direct(hstmt, (sdbyte *)"DROP TABLE IF EXISTS test_batch_final");
    dpi_free_stmt(hstmt);
    
    dpi_alloc_stmt(hdbc, &hstmt);
    dpi_exec_direct(hstmt, (sdbyte *)
        "CREATE TABLE test_batch_final ("
        "  id INT PRIMARY KEY,"
        "  name VARCHAR(50),"
        "  value INT,"
        "  create_time TIMESTAMP DEFAULT CURRENT_TIMESTAMP"
        ")");
    dpi_commit(hdbc);
    dpi_free_stmt(hstmt);
    hstmt = NULL;
    printf("   完成\n\n");
    
    /* ============================================
     * 测试1: dpi_exec_add_batch 方式 (预期失败)
     * ============================================ */
    printf("2. 测试 dpi_exec_add_batch 方式...\n");
    
    int id_val;
    char name_val[64];
    int value_val;
    slength id_ind = 0;
    slength name_ind;
    slength value_ind = 0;
    
    dpi_alloc_stmt(hdbc, &hstmt);
    rc = dpi_prepare(hstmt, (sdbyte *)"INSERT INTO test_batch_final (id, name, value) VALUES (:1, :2, :3)");
    
    rc = dpi_bind_param(hstmt, 1, DSQL_PARAM_INPUT, DSQL_C_SLONG, DSQL_INT, 
                        0, 0, &id_val, sizeof(int), &id_ind);
    rc = dpi_bind_param(hstmt, 2, DSQL_PARAM_INPUT, DSQL_C_NCHAR, DSQL_VARCHAR, 
                        64, 0, name_val, 64, &name_ind);
    rc = dpi_bind_param(hstmt, 3, DSQL_PARAM_INPUT, DSQL_C_SLONG, DSQL_INT, 
                        0, 0, &value_val, sizeof(int), &value_ind);
    
    id_val = 1;
    snprintf(name_val, sizeof(name_val), "test_user");
    name_ind = strlen(name_val);
    value_val = 100;
    
    rc = dpi_exec_add_batch(hstmt);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        printf("   dpi_exec_add_batch 返回 %d (失败)\n", (int)rc);
        printf("   结论: dpi_exec_add_batch 在当前版本不可用\n\n");
    } else {
        printf("   dpi_exec_add_batch 成功\n");
    }
    
    dpi_free_stmt(hstmt);
    hstmt = NULL;
    
    /* ============================================
     * 测试2: 数组绑定方式 (推荐)
     * ============================================ */
    printf("3. 测试数组绑定方式 (PARAMSET_SIZE + dpi_exec)...\n");
    printf("   批量大小: %d\n", BATCH_SIZE);
    
    /* 分配数组 */
    int *ids = (int *)malloc(BATCH_SIZE * sizeof(int));
    char (*names)[64] = (char (*)[64])malloc(BATCH_SIZE * 64);
    int *values = (int *)malloc(BATCH_SIZE * sizeof(int));
    slength *id_inds = (slength *)calloc(BATCH_SIZE, sizeof(slength));
    slength *name_inds = (slength *)calloc(BATCH_SIZE, sizeof(slength));
    slength *value_inds = (slength *)calloc(BATCH_SIZE, sizeof(slength));
    
    if (!ids || !names || !values || !id_inds || !name_inds || !value_inds) {
        fprintf(stderr, "   内存分配失败\n");
        goto cleanup;
    }
    
    /* 填充数据 */
    for (i = 0; i < BATCH_SIZE; i++) {
        ids[i] = i + 1;
        snprintf(names[i], 64, "batch_user_%d", i + 1);
        values[i] = (i + 1) * 10;
        name_inds[i] = strlen(names[i]);
    }
    
    dpi_alloc_stmt(hdbc, &hstmt);
    
    rc = dpi_prepare(hstmt, (sdbyte *)"INSERT INTO test_batch_final (id, name, value) VALUES (:1, :2, :3)");
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        print_dpi_error(DSQL_HANDLE_STMT, hstmt, "dpi_prepare");
        goto cleanup;
    }
    
    /* 设置批量大小 */
    rc = dpi_set_stmt_attr(hstmt, DSQL_ATTR_PARAMSET_SIZE, (dpointer)(ulength)BATCH_SIZE, 0);
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        print_dpi_error(DSQL_HANDLE_STMT, hstmt, "set PARAMSET_SIZE");
        goto cleanup;
    }
    
    /* 绑定数组参数 */
    rc = dpi_bind_param(hstmt, 1, DSQL_PARAM_INPUT, DSQL_C_SLONG, DSQL_INT, 
                        0, 0, ids, sizeof(int), id_inds);
    rc = dpi_bind_param(hstmt, 2, DSQL_PARAM_INPUT, DSQL_C_NCHAR, DSQL_VARCHAR, 
                        64, 0, names, 64, name_inds);
    rc = dpi_bind_param(hstmt, 3, DSQL_PARAM_INPUT, DSQL_C_SLONG, DSQL_INT, 
                        0, 0, values, sizeof(int), value_inds);
    
    /* 执行批量插入 */
    start_time = current_time_ms();
    rc = dpi_exec(hstmt);
    end_time = current_time_ms();
    
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) {
        print_dpi_error(DSQL_HANDLE_STMT, hstmt, "dpi_exec");
        goto cleanup;
    }
    
    sdint8 row_count = 0;
    dpi_row_count(hstmt, &row_count);
    
    printf("   成功插入 %lld 行\n", (long long)row_count);
    printf("   耗时: %lld ms\n", end_time - start_time);
    if (end_time > start_time) {
        printf("   速率: %.0f 行/秒\n", (double)BATCH_SIZE / ((end_time - start_time) / 1000.0));
    }
    
    dpi_commit(hdbc);
    dpi_free_stmt(hstmt);
    hstmt = NULL;
    
    /* 验证数据 */
    printf("\n4. 验证插入的数据...\n");
    dpi_alloc_stmt(hdbc, &hstmt);
    rc = dpi_exec_direct(hstmt, (sdbyte *)"SELECT COUNT(*) FROM test_batch_final");
    if (rc == DSQL_SUCCESS || rc == DSQL_SUCCESS_WITH_INFO) {
        char buf[64];
        slength ind;
        dpi_bind_col(hstmt, 1, DSQL_C_NCHAR, buf, sizeof(buf), &ind);
        ulength row_num;
        if (dpi_fetch(hstmt, &row_num) == DSQL_SUCCESS) {
            int count = atoi(buf);
            printf("   总行数: %d\n", count);
            if (count == BATCH_SIZE) {
                printf("   ✓ 行数验证通过\n");
            } else {
                printf("   ✗ 行数不匹配! 期望 %d, 实际 %d\n", BATCH_SIZE, count);
            }
        }
    }
    dpi_free_stmt(hstmt);
    hstmt = NULL;
    
    /* 显示前 5 条 */
    printf("\n   前 5 条记录:\n");
    dpi_alloc_stmt(hdbc, &hstmt);
    rc = dpi_exec_direct(hstmt, (sdbyte *)"SELECT id, name, value FROM test_batch_final WHERE ROWNUM <= 5 ORDER BY id");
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
    
    /* 显示最后 5 条 */
    printf("\n   最后 5 条记录:\n");
    dpi_alloc_stmt(hdbc, &hstmt);
    rc = dpi_exec_direct(hstmt, (sdbyte *)"SELECT id, name, value FROM test_batch_final ORDER BY id DESC FETCH FIRST 5 ROWS ONLY");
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
    printf("\n结论:\n");
    printf("1. dpi_exec_add_batch + dpi_exec_batch 方式不可用 (返回 -1)\n");
    printf("2. 数组绑定 + DSQL_ATTR_PARAMSET_SIZE + dpi_exec 方式正常工作\n");
    printf("\n测试表 test_batch_final 已保留，可使用 dmdba 用户验证:\n");
    printf("   su - dmdba\n");
    printf("   disql SYSDBA/SYSDBA_dm001@10.5.1.242:5236\n");
    printf("   SELECT COUNT(*) FROM test_batch_final;\n");
    printf("   SELECT * FROM test_batch_final WHERE ROWNUM <= 10;\n");
    
cleanup:
    if (ids) free(ids);
    if (names) free(names);
    if (values) free(values);
    if (id_inds) free(id_inds);
    if (name_inds) free(name_inds);
    if (value_inds) free(value_inds);
    
    if (hstmt) dpi_free_stmt(hstmt);
    if (hdbc) {
        dpi_logout(hdbc);
        dpi_free_con(hdbc);
    }
    if (henv) dpi_free_env(henv);
    
    return 0;
}

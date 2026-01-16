/*
 * 示例 7: 连接池
 * 演示如何实现简单的连接池管理
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include "dm_wrapper.h"

#define DM_HOST     "10.5.1.242:5236"
#define DM_USER     "SYSDBA"
#define DM_PASSWORD "SYSDBA_dm001"

#define POOL_SIZE       5
#define NUM_THREADS     10
#define OPERATIONS      20

/*============================================================================
 * 简单连接池实现
 *============================================================================*/

typedef struct {
    dm_conn_t *connections[POOL_SIZE];
    int in_use[POOL_SIZE];
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    int initialized;
} dm_pool_t;

static dm_pool_t g_pool = {0};

/* 初始化连接池 */
int pool_init(const char *host, const char *user, const char *password)
{
    int i;
    
    pthread_mutex_init(&g_pool.mutex, NULL);
    pthread_cond_init(&g_pool.cond, NULL);
    
    for (i = 0; i < POOL_SIZE; i++) {
        g_pool.connections[i] = dm_connect(host, user, password);
        if (!g_pool.connections[i]) {
            fprintf(stderr, "创建连接 %d 失败\n", i);
            return -1;
        }
        g_pool.in_use[i] = 0;
    }
    
    g_pool.initialized = 1;
    return 0;
}

/* 从连接池获取连接 */
dm_conn_t* pool_get_connection(void)
{
    int i;
    dm_conn_t *conn = NULL;
    
    pthread_mutex_lock(&g_pool.mutex);
    
    while (1) {
        for (i = 0; i < POOL_SIZE; i++) {
            if (!g_pool.in_use[i] && g_pool.connections[i]) {
                g_pool.in_use[i] = 1;
                conn = g_pool.connections[i];
                break;
            }
        }
        
        if (conn) break;
        
        /* 没有可用连接，等待 */
        pthread_cond_wait(&g_pool.cond, &g_pool.mutex);
    }
    
    pthread_mutex_unlock(&g_pool.mutex);
    return conn;
}

/* 归还连接到连接池 */
void pool_release_connection(dm_conn_t *conn)
{
    int i;
    
    pthread_mutex_lock(&g_pool.mutex);
    
    for (i = 0; i < POOL_SIZE; i++) {
        if (g_pool.connections[i] == conn) {
            g_pool.in_use[i] = 0;
            break;
        }
    }
    
    pthread_cond_signal(&g_pool.cond);
    pthread_mutex_unlock(&g_pool.mutex);
}

/* 销毁连接池 */
void pool_destroy(void)
{
    int i;
    
    pthread_mutex_lock(&g_pool.mutex);
    
    for (i = 0; i < POOL_SIZE; i++) {
        if (g_pool.connections[i]) {
            dm_disconnect(g_pool.connections[i]);
            g_pool.connections[i] = NULL;
        }
    }
    
    g_pool.initialized = 0;
    
    pthread_mutex_unlock(&g_pool.mutex);
    pthread_mutex_destroy(&g_pool.mutex);
    pthread_cond_destroy(&g_pool.cond);
}

/* 获取连接池状态 */
void pool_status(void)
{
    int i, used = 0;
    
    pthread_mutex_lock(&g_pool.mutex);
    for (i = 0; i < POOL_SIZE; i++) {
        if (g_pool.in_use[i]) used++;
    }
    pthread_mutex_unlock(&g_pool.mutex);
    
    printf("连接池状态: %d/%d 使用中\n", used, POOL_SIZE);
}

/*============================================================================
 * 多线程测试
 *============================================================================*/

typedef struct {
    int thread_id;
    int success_count;
    int error_count;
} thread_data_t;

/* 插入线程函数 - 必须定义在 main 外部 */
void* insert_worker(void *arg)
{
    thread_data_t *data = (thread_data_t *)arg;
    dm_conn_t *conn;
    dm_stmt_t *stmt;
    int j;
    
    conn = pool_get_connection();
    if (!conn) return NULL;
    
    stmt = dm_prepare(conn, "INSERT INTO test_pool (id, thread_id) VALUES (:1, :2)");
    if (stmt) {
        for (j = 0; j < 10; j++) {
            dm_bind_int(stmt, 1, data->thread_id * 100 + j);
            dm_bind_int(stmt, 2, data->thread_id);
            dm_stmt_execute(stmt);
        }
        dm_commit(conn);
        dm_stmt_close(stmt);
    }
    
    pool_release_connection(conn);
    return NULL;
}

void* worker_thread(void *arg)
{
    thread_data_t *data = (thread_data_t *)arg;
    dm_conn_t *conn;
    dm_result_t *result;
    int i;
    
    for (i = 0; i < OPERATIONS; i++) {
        /* 获取连接 */
        conn = pool_get_connection();
        if (!conn) {
            data->error_count++;
            continue;
        }
        
        /* 执行查询 */
        result = dm_query(conn, "SELECT SYSDATE FROM DUAL");
        if (result) {
            if (dm_fetch_row(result)) {
                data->success_count++;
            }
            dm_free_result(result);
        } else {
            data->error_count++;
        }
        
        /* 模拟一些处理时间 */
        usleep(10000);  /* 10ms */
        
        /* 归还连接 */
        pool_release_connection(conn);
    }
    
    return NULL;
}

int main(int argc, char *argv[])
{
    pthread_t threads[NUM_THREADS];
    thread_data_t thread_data[NUM_THREADS];
    int i;
    int total_success = 0, total_error = 0;
    
    printf("=== 达梦数据库连接池示例 ===\n\n");
    
    /* 初始化 DPI */
    if (dm_init() != DM_OK) {
        fprintf(stderr, "DPI 初始化失败\n");
        return 1;
    }
    
    /* 1. 初始化连接池 */
    printf("1. 初始化连接池 (大小: %d)...\n", POOL_SIZE);
    if (pool_init(DM_HOST, DM_USER, DM_PASSWORD) != 0) {
        fprintf(stderr, "   连接池初始化失败\n");
        dm_cleanup();
        return 1;
    }
    printf("   完成\n\n");
    
    /* 2. 测试单线程使用 */
    printf("2. 测试单线程使用连接池...\n");
    {
        dm_conn_t *conn = pool_get_connection();
        if (conn) {
            printf("   获取连接成功\n");
            pool_status();
            
            dm_result_t *result = dm_query(conn, "SELECT 'Hello from pool!' FROM DUAL");
            if (result && dm_fetch_row(result)) {
                printf("   查询结果: %s\n", dm_get_string(result, 0));
                dm_free_result(result);
            }
            
            pool_release_connection(conn);
            printf("   归还连接\n");
            pool_status();
        }
    }
    printf("\n");
    
    /* 3. 创建测试表 */
    printf("3. 创建测试表...\n");
    {
        dm_conn_t *conn = pool_get_connection();
        if (conn) {
            dm_execute(conn, "DROP TABLE IF EXISTS test_pool");
            dm_execute(conn, 
                "CREATE TABLE test_pool ("
                "  id INT,"
                "  thread_id INT,"
                "  created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP"
                ")");
            dm_commit(conn);
            pool_release_connection(conn);
        }
    }
    printf("   完成\n\n");
    
    /* 4. 多线程并发测试 */
    printf("4. 多线程并发测试 (%d 线程, 每线程 %d 操作)...\n", NUM_THREADS, OPERATIONS);
    
    /* 初始化线程数据 */
    for (i = 0; i < NUM_THREADS; i++) {
        thread_data[i].thread_id = i;
        thread_data[i].success_count = 0;
        thread_data[i].error_count = 0;
    }
    
    /* 创建线程 */
    for (i = 0; i < NUM_THREADS; i++) {
        pthread_create(&threads[i], NULL, worker_thread, &thread_data[i]);
    }
    
    /* 等待所有线程完成 */
    for (i = 0; i < NUM_THREADS; i++) {
        pthread_join(threads[i], NULL);
    }
    
    /* 统计结果 */
    for (i = 0; i < NUM_THREADS; i++) {
        total_success += thread_data[i].success_count;
        total_error += thread_data[i].error_count;
        printf("   线程 %d: 成功 %d, 失败 %d\n", 
               i, thread_data[i].success_count, thread_data[i].error_count);
    }
    printf("   总计: 成功 %d, 失败 %d\n\n", total_success, total_error);
    
    /* 5. 并发插入测试 */
    printf("5. 并发插入测试...\n");
    {
        pthread_t insert_threads[NUM_THREADS];
        
        for (i = 0; i < NUM_THREADS; i++) {
            thread_data[i].thread_id = i;
        }
        
        for (i = 0; i < NUM_THREADS; i++) {
            pthread_create(&insert_threads[i], NULL, insert_worker, &thread_data[i]);
        }
        
        for (i = 0; i < NUM_THREADS; i++) {
            pthread_join(insert_threads[i], NULL);
        }
        
        /* 验证插入结果 */
        dm_conn_t *conn = pool_get_connection();
        if (conn) {
            dm_result_t *result = dm_query(conn, 
                "SELECT thread_id, COUNT(*) FROM test_pool GROUP BY thread_id ORDER BY thread_id");
            if (result) {
                printf("   各线程插入统计:\n");
                while (dm_fetch_row(result)) {
                    printf("   线程 %d: %d 条\n", dm_get_int(result, 0), dm_get_int(result, 1));
                }
                dm_free_result(result);
            }
            
            result = dm_query(conn, "SELECT COUNT(*) FROM test_pool");
            if (result && dm_fetch_row(result)) {
                printf("   总计: %d 条\n", dm_get_int(result, 0));
                dm_free_result(result);
            }
            
            pool_release_connection(conn);
        }
    }
    printf("\n");
    
    /* 6. 连接池状态 */
    printf("6. 最终连接池状态:\n");
    pool_status();
    printf("\n");
    
    /* 7. 清理 */
    printf("7. 清理...\n");
    {
        dm_conn_t *conn = pool_get_connection();
        if (conn) {
            dm_execute(conn, "DROP TABLE test_pool");
            dm_commit(conn);
            pool_release_connection(conn);
        }
    }
    
    pool_destroy();
    dm_cleanup();
    printf("   完成\n\n");
    
    printf("=== 示例结束 ===\n");
    return 0;
}

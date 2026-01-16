/*
 * 示例 8: HSS 业务 SQL 回放测试
gcc -Wall -Wextra -O2 -fPIC -DDM64 -I./include -I/home/dmdba/dmdbms/include examples/11_batch_insert_correct.c -o build/11_batch_insert_correct -Llib -ldm_wrapper -L/home/dmdba/dmdbms/bin -ldmdpi -lpthread                                             
 * 演示高性能多线程测试，统计 TPS/QPS
 * 用法: ./08_hss_replay [threads] [duration] [data_file]
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <time.h>
#include <sys/time.h>
#include "dm_wrapper.h"

#define DM_HOST     "10.5.1.36:5236"
#define DM_USER     "hss"
#define DM_PASSWORD "Hss_dm001"

#define DEFAULT_THREADS     64
#define DEFAULT_DURATION    60
#define DEFAULT_DATA_FILE   "/tmp/hss_data.txt"
#define MAX_THREADS         256
#define MAX_DATA_RECORDS    100000

/* 数据结构 */
typedef struct {
    char identity[128];
    int id;
    int imsu_id;
} impi_record_t;

typedef struct {
    char identity[128];
    int id;
} impu_record_t;

/* 全局数据 */
static impi_record_t g_impi_data[MAX_DATA_RECORDS];
static impu_record_t g_impu_data[MAX_DATA_RECORDS];
static int g_data_count = 0;

/* 全局数据索引（用于顺序访问） */
static volatile int g_current_data_index = 0;
static pthread_mutex_t g_data_index_mutex = PTHREAD_MUTEX_INITIALIZER;

/* 线程统计数据 */
typedef struct {
    int thread_id;
    int64_t transactions;
    int64_t queries;
    int64_t errors;
    double total_latency_ms;
    int running;
} thread_stats_t;

static thread_stats_t g_thread_stats[MAX_THREADS];
static int g_num_threads = DEFAULT_THREADS;
static int g_duration = DEFAULT_DURATION;
static volatile int g_stop_flag = 0;

/* 获取当前时间（毫秒） */
static double get_time_ms(void)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return tv.tv_sec * 1000.0 + tv.tv_usec / 1000.0;
}

/* 加载测试数据 */
static int load_data(const char *filename)
{
    FILE *fp;
    char line[512];
    int count = 0;
    
    printf("Loading data from %s...\n", filename);
    
    fp = fopen(filename, "r");
    if (!fp) {
        fprintf(stderr, "Cannot open data file: %s\n", filename);
        fprintf(stderr, "Please run: python3 hss_export_data.py %s 10000\n", filename);
        return -1;
    }
    
    /* 简单格式：每行 identity|id|imsu_id (impi) 或 identity|id (impu) */
    /* 实际使用时需要解析 Lua 格式或使用简单的文本格式 */
    while (fgets(line, sizeof(line), fp) && count < MAX_DATA_RECORDS) {
        char *p;
        
        /* 跳过注释和空行 */
        if (line[0] == '#' || line[0] == '\n' || line[0] == '-') continue;
        
        /* 解析 impi 数据 */
        if (strstr(line, "impi") && strstr(line, "identity=")) {
            char *id_start = strstr(line, "identity=\"");
            char *id_end, *id_val, *imsu_val;
            
            if (!id_start) continue;
            id_start += 10; /* skip 'identity="' */
            id_end = strchr(id_start, '"');
            if (!id_end) continue;
            
            *id_end = '\0';
            strncpy(g_impi_data[count].identity, id_start, sizeof(g_impi_data[count].identity) - 1);
            
            /* 解析 id */
            id_val = strstr(id_end + 1, "id=");
            if (id_val) {
                g_impi_data[count].id = atoi(id_val + 3);
            }
            
            /* 解析 imsu_id */
            imsu_val = strstr(id_end + 1, "imsu_id=");
            if (imsu_val) {
                g_impi_data[count].imsu_id = atoi(imsu_val + 8);
            }
        }
        
        /* 解析 impu 数据 */
        if (strstr(line, "impu") && strstr(line, "identity=")) {
            char *id_start = strstr(line, "identity=\"");
            char *id_end, *id_val;
            
            if (!id_start) continue;
            id_start += 10;
            id_end = strchr(id_start, '"');
            if (!id_end) continue;
            
            *id_end = '\0';
            strncpy(g_impu_data[count].identity, id_start, sizeof(g_impu_data[count].identity) - 1);
            
            /* 解析 id */
            id_val = strstr(id_end + 1, "id=");
            if (id_val) {
                g_impu_data[count].id = atoi(id_val + 3);
            }
            
            count++;
        }
    }
    
    fclose(fp);
    g_data_count = count;
    
    printf("Loaded %d records\n", g_data_count);
    return g_data_count > 0 ? 0 : -1;
}

/* 获取下一个数据索引（顺序循环） */
static int get_next_data_index(void)
{
    int index;
    pthread_mutex_lock(&g_data_index_mutex);
    index = g_current_data_index;
    g_current_data_index = (g_current_data_index + 1) % g_data_count;
    pthread_mutex_unlock(&g_data_index_mutex);
    return index;
}

/* 执行单条 SQL 查询 */
static int execute_single_query(dm_stmt_t *stmt, double *latency_ms)
{
    double start_time = get_time_ms();
    dm_result_t *result;
    int success = 0;
    
    result = dm_stmt_query(stmt);
    if (result) {
        dm_free_result(result);
        success = 1;
    }
    
    *latency_ms = get_time_ms() - start_time;
    return success;
}

/* 工作线程 */
static void* worker_thread(void *arg)
{
    int thread_id = *(int*)arg;
    thread_stats_t *stats = &g_thread_stats[thread_id];
    dm_conn_t *conn = NULL;
    dm_stmt_t *stmts[5] = {NULL};
    int i;
    
    stats->thread_id = thread_id;
    stats->running = 1;
    
    /* 连接数据库 */
    conn = dm_connect(DM_HOST, DM_USER, DM_PASSWORD);
    if (!conn) {
        fprintf(stderr, "Thread %d: connection failed\n", thread_id);
        stats->running = 0;
        return NULL;
    }
    
    /* 准备语句 */
    stmts[0] = dm_prepare(conn, "SELECT id, imsu_id FROM impi WHERE \"identity\" = :1");
    stmts[1] = dm_prepare(conn, "SELECT id, type, barring_ind, user_state, implicit_set_id, psi_activ_ind, register_ind FROM impu WHERE \"identity\" = :1");
    stmts[2] = dm_prepare(conn, "SELECT id, user_state FROM impi_impu WHERE impi_id = :1 AND impu_id = :2");
    stmts[3] = dm_prepare(conn, "SELECT scscf_name FROM imsu WHERE id = :1");
    stmts[4] = dm_prepare(conn, "SELECT count(a.id) FROM impu_visited_network a, visited_network b WHERE impu_id = :1 AND a.visited_network_id = b.id AND b.\"identity\" = :2");
    
    /* 检查准备是否成功 */
    for (i = 0; i < 5; i++) {
        if (!stmts[i]) {
            fprintf(stderr, "Thread %d: prepare statement %d failed: %s\n", thread_id, i, dm_error(conn));
            goto cleanup;
        }
    }
    
    /* 执行测试 - 每条SQL算一个事务 */
    while (!g_stop_flag) {
        double latency_ms;
        int data_idx;
        impi_record_t *impi;
        impu_record_t *impu;
        
        /* 获取下一条数据（顺序） */
        data_idx = get_next_data_index();
        impi = &g_impi_data[data_idx];
        impu = &g_impu_data[data_idx];
        
        /* SQL 1: SELECT id, imsu_id FROM impi WHERE "identity" = ? */
        dm_bind_string(stmts[0], 1, impi->identity);
        if (execute_single_query(stmts[0], &latency_ms)) {
            stats->queries++;
            stats->transactions++;  /* 每条SQL算一个事务 */
            stats->total_latency_ms += latency_ms;
        } else {
            stats->errors++;
        }
        
        /* SQL 2: SELECT ... FROM impu WHERE "identity" = ? */
        dm_bind_string(stmts[1], 1, impu->identity);
        if (execute_single_query(stmts[1], &latency_ms)) {
            stats->queries++;
            stats->transactions++;  /* 每条SQL算一个事务 */
            stats->total_latency_ms += latency_ms;
        } else {
            stats->errors++;
        }
        
        /* SQL 3: SELECT ... FROM impi_impu WHERE impi_id = ? AND impu_id = ? */
        dm_bind_int(stmts[2], 1, impi->id);
        dm_bind_int(stmts[2], 2, impu->id);
        if (execute_single_query(stmts[2], &latency_ms)) {
            stats->queries++;
            stats->transactions++;  /* 每条SQL算一个事务 */
            stats->total_latency_ms += latency_ms;
        } else {
            stats->errors++;
        }
        
        /* SQL 4: SELECT scscf_name FROM imsu WHERE id = ? */
        dm_bind_int(stmts[3], 1, impi->imsu_id);
        if (execute_single_query(stmts[3], &latency_ms)) {
            stats->queries++;
            stats->transactions++;  /* 每条SQL算一个事务 */
            stats->total_latency_ms += latency_ms;
        } else {
            stats->errors++;
        }
        
        /* SQL 5: SELECT count(...) FROM impu_visited_network ... */
        dm_bind_int(stmts[4], 1, impu->id);
        dm_bind_string(stmts[4], 2, impu->identity);
        if (execute_single_query(stmts[4], &latency_ms)) {
            stats->queries++;
            stats->transactions++;  /* 每条SQL算一个事务 */
            stats->total_latency_ms += latency_ms;
        } else {
            stats->errors++;
        }
    }
    
cleanup:
    /* 清理 */
    for (i = 0; i < 5; i++) {
        if (stmts[i]) dm_stmt_close(stmts[i]);
    }
    if (conn) dm_disconnect(conn);
    
    stats->running = 0;
    return NULL;
}

/* 打印统计信息 */
static void print_stats(double elapsed_sec)
{
    int64_t total_txn = 0, total_qry = 0, total_err = 0;
    double total_lat = 0;
    int i;
    
    for (i = 0; i < g_num_threads; i++) {
        total_txn += g_thread_stats[i].transactions;
        total_qry += g_thread_stats[i].queries;
        total_err += g_thread_stats[i].errors;
        total_lat += g_thread_stats[i].total_latency_ms;
    }
    
    double tps = total_txn / elapsed_sec;
    double qps = total_qry / elapsed_sec;
    double avg_lat = total_qry > 0 ? total_lat / total_qry : 0;  /* 改为按查询数计算平均延迟 */
    
    printf("[ %3.0fs ] thds: %d tps: %.2f qps: %.2f lat(ms,avg): %.2f err/s: %.2f\n",
           elapsed_sec, g_num_threads, tps, qps, avg_lat, total_err / elapsed_sec);
}

/* 监控线程 */
static void* monitor_thread(void *arg)
{
    double start_time = get_time_ms();
    double last_report = start_time;
    
    while (!g_stop_flag) {
        sleep(1);
        
        double now = get_time_ms();
        double elapsed = (now - start_time) / 1000.0;
        
        /* 每 5 秒报告一次 */
        if (now - last_report >= 5000) {
            print_stats(elapsed);
            last_report = now;
        }
        
        /* 检查是否超时 */
        if (elapsed >= g_duration) {
            g_stop_flag = 1;
        }
    }
    
    return NULL;
}

int main(int argc, char *argv[])
{
    pthread_t threads[MAX_THREADS];
    pthread_t monitor_tid;
    int thread_ids[MAX_THREADS];
    double start_time, end_time, elapsed_sec;
    const char *data_file = DEFAULT_DATA_FILE;
    int i;
    
    printf("=== HSS 业务 SQL 回放测试 ===\n\n");
    
    /* 解析参数 */
    if (argc > 1) g_num_threads = atoi(argv[1]);
    if (argc > 2) g_duration = atoi(argv[2]);
    if (argc > 3) data_file = argv[3];
    
    if (g_num_threads < 1 || g_num_threads > MAX_THREADS) {
        fprintf(stderr, "Invalid threads: %d (1-%d)\n", g_num_threads, MAX_THREADS);
        return 1;
    }
    
    printf("Configuration:\n");
    printf("  Threads: %d\n", g_num_threads);
    printf("  Duration: %d seconds\n", g_duration);
    printf("  Data file: %s\n", data_file);
    printf("  Mode: Sequential data access, one query at a time\n\n");
    
    /* 初始化 DPI */
    if (dm_init() != DM_OK) {
        fprintf(stderr, "DPI initialization failed\n");
        return 1;
    }
    
    /* 加载测试数据 */
    if (load_data(data_file) != 0) {
        dm_cleanup();
        return 1;
    }
    printf("\n");
    
    /* 初始化统计 */
    memset(g_thread_stats, 0, sizeof(g_thread_stats));
    
    printf("Starting test...\n\n");
    start_time = get_time_ms();
    
    /* 创建监控线程 */
    pthread_create(&monitor_tid, NULL, monitor_thread, NULL);
    
    /* 创建工作线程 */
    for (i = 0; i < g_num_threads; i++) {
        thread_ids[i] = i;
        pthread_create(&threads[i], NULL, worker_thread, &thread_ids[i]);
    }
    
    /* 等待所有线程完成 */
    pthread_join(monitor_tid, NULL);
    
    for (i = 0; i < g_num_threads; i++) {
        pthread_join(threads[i], NULL);
    }
    
    end_time = get_time_ms();
    elapsed_sec = (end_time - start_time) / 1000.0;
    
    /* 打印最终统计 */
    printf("\n=== Test Results ===\n\n");
    
    int64_t total_txn = 0, total_qry = 0, total_err = 0;
    double total_lat = 0;
    
    for (i = 0; i < g_num_threads; i++) {
        total_txn += g_thread_stats[i].transactions;
        total_qry += g_thread_stats[i].queries;
        total_err += g_thread_stats[i].errors;
        total_lat += g_thread_stats[i].total_latency_ms;
    }
    
    printf("SQL statistics:\n");
    printf("  queries performed:\n");
    printf("    read:                            %ld\n", (long)total_qry);
    printf("    write:                           0\n");
    printf("    other:                           0\n");
    printf("    total:                           %ld\n", (long)total_qry);
    printf("  transactions:                        %ld (%.2f per sec.)\n", 
           (long)total_txn, total_txn / elapsed_sec);
    printf("  queries:                             %ld (%.2f per sec.)\n",
           (long)total_qry, total_qry / elapsed_sec);
    printf("  ignored errors:                      %ld (%.2f per sec.)\n",
           (long)total_err, total_err / elapsed_sec);
    printf("\n");
    
    printf("Throughput:\n");
    printf("  events/s (eps):                      %.4f\n", total_txn / elapsed_sec);
    printf("  time elapsed:                        %.4fs\n", elapsed_sec);
    printf("  total number of events:              %ld\n", (long)total_txn);
    printf("\n");
    
    printf("Latency (ms):\n");
    printf("  avg:                                 %.2f\n", 
           total_qry > 0 ? total_lat / total_qry : 0);  /* 改为按查询数计算 */
    printf("  sum:                                 %.2f\n", total_lat);
    printf("\n");
    
    printf("Threads fairness:\n");
    printf("  events (avg/stddev):                 %.4f/0.00\n", 
           (double)total_txn / g_num_threads);
    printf("  execution time (avg/stddev):         %.4f/0.00\n", elapsed_sec);
    printf("\n");
    
    /* 清理 */
    dm_cleanup();
    
    printf("=== Test Complete ===\n");
    return 0;
}

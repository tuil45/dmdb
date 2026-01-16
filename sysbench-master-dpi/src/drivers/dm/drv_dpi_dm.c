/* Copyright (C) 2005 DM DATABASE

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 2 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with this program; if not, write to the Free Software
   Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 
*/

#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#ifdef HAVE_STRING_H
# include <string.h>
#endif
#ifdef HAVE_STRINGS_H
# include <strings.h>
#endif

#include "DPIext.h"
#include "DPI.h"
#include "DPItypes.h"
#include <ctype.h>

#include "sb_options.h"
#include "db_driver.h"

#define CHECKERR(hndl_type, hndl, sb_conn)                          \
  do { \
    if (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) \
    { \
      checkerr(hndl_type, hndl, rc, sb_conn); \
      goto error; \
    } \
  } while(0);

static sb_arg_t dm_drv_args[] =
{
  SB_OPT("dm-user", "dm user", "SYSDBA", STRING),
  SB_OPT("dm-password", "dm password", "SYSDBA", STRING),
  SB_OPT("dm-db", "DM database connect url", "localhost:5236", STRING),
  SB_OPT("dm-autocommit", "AUTOCOMMIT mode", "off", BOOL),
  SB_OPT_END
};

typedef struct
{
  dhcon     hdbc;
} dm_conn_t;

typedef enum
{
  STMT_TYPE_BEGIN,
  STMT_TYPE_COMMIT,
  STMT_TYPE_SELECT,
  STMT_TYPE_UPDATE
} dm_stmt_type_t;

typedef struct
{
  dhstmt            ptr;
  dm_stmt_type_t    type;
  slength           *buf_len;
  slength           *ind_ptr;
  dpointer          *buf;
} dm_stmt_t;

typedef struct
{
  char               *user;
  char               *password;
  char                *db;
  bool               autocommit;
} dm_drv_args_t;

/* Structure used for DB-to-DM bind types map */
typedef struct
{
  db_bind_type_t   db_type;
  sdint2           dm_type;
  sdint2           c_type;
} db_dm_bind_map_t;

/* DB-to-DM bind types map */

db_dm_bind_map_t db_dm_bind_map[] =
{
  {DB_TYPE_TINYINT,   DSQL_TINYINT,     DSQL_C_STINYINT},
  {DB_TYPE_SMALLINT,  DSQL_SMALLINT,    DSQL_C_SSHORT},
  {DB_TYPE_INT,       DSQL_INT,         DSQL_C_SLONG},
  {DB_TYPE_BIGINT,    DSQL_INT,         DSQL_C_SLONG},
  //{DB_TYPE_BIGINT,    DSQL_BIGINT,         DSQL_C_SBIGINT},
  {DB_TYPE_FLOAT,     DSQL_DOUBLE,      DSQL_C_DOUBLE},
  {DB_TYPE_DOUBLE,    DSQL_DOUBLE,      DSQL_C_DOUBLE},
  {DB_TYPE_TIME,      DSQL_TIMESTAMP,   DSQL_C_TIMESTAMP},
  {DB_TYPE_DATE,      DSQL_TIMESTAMP,   DSQL_C_TIMESTAMP},
  {DB_TYPE_DATETIME,  DSQL_TIMESTAMP,   DSQL_C_TIMESTAMP},
  {DB_TYPE_TIMESTAMP, DSQL_TIMESTAMP,   DSQL_C_TIMESTAMP},
  {DB_TYPE_CHAR,      DSQL_CHAR,        DSQL_C_NCHAR},
  {DB_TYPE_VARCHAR,   DSQL_CHAR,        DSQL_C_NCHAR},
  {DB_TYPE_NONE,      0,                0}
};

/* DM driver capabilities */
static drv_caps_t dm_drv_caps =
{
  .multi_rows_insert = 1,
  .prepared_statements = 1,
  .auto_increment = 0,
  .needs_commit = 1,
  .serial = 0,
  .unsigned_int = 1
};

static dhenv    dm_env; /* DPI environmental handle */
static dm_drv_args_t args;          /* driver args */



/* DM driver operations */

static int dm_drv_init(void);
static int dm_drv_describe(drv_caps_t *);
static int dm_drv_connect(db_conn_t *);
static int dm_drv_disconnect(db_conn_t *);
static int dm_drv_reconnect(db_conn_t *);
static int dm_drv_prepare(db_stmt_t *, const char *, size_t);
static int dm_drv_bind_param(db_stmt_t *, db_bind_t *, size_t);
static int dm_drv_bind_result(db_stmt_t *, db_bind_t *, size_t);
static db_error_t dm_drv_execute(db_stmt_t *, db_result_t *);
static int dm_drv_fetch(db_result_t *);
static int dm_drv_fetch_row(db_result_t *, db_row_t *);
static db_error_t dm_drv_query(db_conn_t *, const char *, size_t, 
								db_result_t *);
static int dm_drv_free_results(db_result_t *);
static int dm_drv_close(db_stmt_t *);
static int dm_drv_store_results(db_result_t *);
static int dm_drv_done(void);

static db_dm_bind_map_t get_dm_bind_type(db_bind_type_t);
static int dm_connect_error(int);

/* DM driver definition */

static db_driver_t dm_driver =
{
  .sname = "dm",
  .lname = "dm driver",
  .args = dm_drv_args,
  .ops =
  {
    .init = dm_drv_init,
    .describe = dm_drv_describe,
    .connect = dm_drv_connect,
    .disconnect = dm_drv_disconnect,
	.reconnect = dm_drv_reconnect,
    .prepare = dm_drv_prepare,
    .bind_param = dm_drv_bind_param,
    .bind_result = dm_drv_bind_result,
    .execute = dm_drv_execute,
    .fetch = dm_drv_fetch,
    .fetch_row = dm_drv_fetch_row,
    .free_results = dm_drv_free_results,
    .close = dm_drv_close,
    .query = dm_drv_query,
    .done = dm_drv_done
  },
  .listitem = {NULL, NULL}
};

/* Local functions */
static dm_stmt_type_t get_stmt_type(const char *);
static void checkerr(sdint2, dhandle, DPIRETURN, db_conn_t *);

/* Register DM driver */
int register_driver_dm(sb_list_t *drivers)
{
  SB_LIST_ADD_TAIL(&dm_driver.listitem, drivers);

  return 0;
}


/* DM driver initialization */
int dm_drv_init(void)
{
  DPIRETURN   rc;

  args.user = sb_get_value_string("dm-user");
  args.password = sb_get_value_string("dm-password");
  args.db = sb_get_value_string("dm-db");
  args.autocommit = sb_get_value_flag("dm-autocommit");

  /* Initialize the environment */
  rc = dpi_alloc_env(&dm_env);
  if (rc != DSQL_SUCCESS || dm_env == NULL)
  {
    log_text(LOG_FATAL, "dm DPIEnvCreate failed!");
    return 1;
  }
  
  return 0;
}

/* Describe database capabilities  */
int dm_drv_describe(drv_caps_t *caps)
{
  *caps = dm_drv_caps;
  
  return 0;
}

/* Connect to the database */
int dm_drv_connect(db_conn_t *sb_conn)
{
  DPIRETURN     rc;
  dm_conn_t     *dm_con = NULL;

  dm_con = (dm_conn_t *)malloc(sizeof(dm_conn_t));
  if (dm_con == NULL)
    goto error;

  rc = dpi_alloc_con(dm_env, &dm_con->hdbc);
  if (rc != DSQL_SUCCESS)
  {
    log_text(LOG_FATAL, "dm Alloc DSQL_HANDLE_DBC failed!");
    goto error;
  }
  if(args.autocommit){
    rc = dpi_set_con_attr(dm_con->hdbc, DSQL_ATTR_AUTOCOMMIT, DSQL_AUTOCOMMIT_ON, 0);
  }else{
    rc = dpi_set_con_attr(dm_con->hdbc, DSQL_ATTR_AUTOCOMMIT, DSQL_AUTOCOMMIT_OFF, 0);
  }
  CHECKERR(DSQL_HANDLE_DBC, dm_con->hdbc, sb_conn);
  rc = dpi_login(dm_con->hdbc, (sdbyte *)args.db, (sdbyte *)args.user, (sdbyte *)args.password);
  CHECKERR(DSQL_HANDLE_DBC, dm_con->hdbc, sb_conn);
  sb_conn->ptr = dm_con;
  return 0;
  
error:
  if (dm_con != NULL)
    free(dm_con);
  
  return 1;
}

/* Disconnect from database */
int dm_drv_disconnect(db_conn_t *sb_conn)
{
  dm_conn_t *dm_con = sb_conn->ptr;
  DPIRETURN     rc;
  int           res = 0;
  
  if (dm_con == NULL)
    return 1;

  rc = dpi_logout(dm_con->hdbc);
  if (rc != DSQL_SUCCESS){
    //log_text(LOG_FATAL, "DPISessionEnd failed!");
    res = 1;
  }
  
  rc = dpi_free_con(dm_con->hdbc);
  if (rc != DSQL_SUCCESS){
    //log_text(LOG_FATAL, "dm Free DSQL_HANDLE_DBC failed!");
    res = 1;
  }
  free(dm_con);
  
  return res;
}

/* Reset connection to the server */
static int dm_drv_reconnect(db_conn_t  *sb_conn)
{
  dm_conn_t *dm_con = sb_conn->ptr;
  DPIRETURN     rc;
  sdbyte err_msg[512];
  sdint2 msg_len;
  sdint4 err_code;
  
  log_text(LOG_DEBUG, "Reconnecting");
  
  if (dm_con == NULL){  
    return 1;
  }

  if (dm_con->hdbc != NULL){
	dpi_logout(dm_con->hdbc);
  }
  if(args.autocommit){
    rc = dpi_set_con_attr(dm_con->hdbc, DSQL_ATTR_AUTOCOMMIT, DSQL_AUTOCOMMIT_ON, 0);
  }else{
    rc = dpi_set_con_attr(dm_con->hdbc, DSQL_ATTR_AUTOCOMMIT, DSQL_AUTOCOMMIT_OFF, 0);
  }
  rc = dpi_login(dm_con->hdbc, (sdbyte *)args.db, (sdbyte *)args.user, (sdbyte *)args.password);
  if (rc != DSQL_SUCCESS){
   dpi_get_diag_rec(DSQL_HANDLE_DBC, dm_con->hdbc, 1, &err_code, err_msg, sizeof(err_msg), &msg_len);
   if(dm_connect_error((int)err_code)==1){
     log_text(LOG_FATAL, "Error - DM_%d_%s", err_code, err_msg);  
   }else{
     log_text(LOG_ALERT, "Error - DM_%d_%s", err_code, err_msg);  
   }
   return 1;
  }
  
  return 0;
}

/* Prepare statement */
int dm_drv_prepare(db_stmt_t *stmt, const char *query, size_t len)
{
  dm_conn_t   *dm_con = (dm_conn_t *)stmt->connection->ptr;
  DPIRETURN   rc;
  dm_stmt_t   *dm_stmt = NULL;
  char        *buf = NULL;
  size_t vcnt;
  size_t need_realloc;
  size_t i,j;
  size_t buflen;
  int          n;
  
  if (dm_con == NULL)
    return 1;

  if (db_globals.ps_mode != DB_PS_MODE_DISABLE)
  {
    dm_stmt = (dm_stmt_t *)calloc(1, sizeof(dm_stmt_t));
    if (dm_stmt == NULL)
      goto error;
    dm_stmt->buf = NULL;
    dm_stmt->buf_len = NULL;
    dm_stmt->ind_ptr = NULL;

    /* Convert query to DM-style named placeholders */
    need_realloc = 1;
    vcnt = 1;
    buflen = 0;
    for (i = 0, j = 0; query[i] != '\0'; i++)
    {
    again:
      if (j+1 >= buflen || need_realloc)
      {
        buflen = (buflen > 0) ? buflen * 2 : 256;
        buf = realloc(buf, buflen);
        if (buf == NULL)
          goto error;
        need_realloc = 0;
      }

      if (query[i] != '?')
      {
        buf[j++] = query[i];
        continue;
      }

      n = snprintf(buf + j, buflen - j, ":%d", vcnt);
      if (n < 0 || n >= (int)(buflen - j))
      {
        need_realloc = 1;
        goto again;
      }

      j += n;
      vcnt++;
    }
    buf[j] = '\0';
    
    dm_stmt->type = get_stmt_type(buf);
	if(dm_stmt->type == STMT_TYPE_BEGIN || dm_stmt->type== STMT_TYPE_COMMIT){
		stmt->counter = SB_CNT_OTHER;
	}else if(dm_stmt->type == STMT_TYPE_SELECT){
		stmt->counter = SB_CNT_READ;
	}else if(dm_stmt->type == STMT_TYPE_UPDATE){
		stmt->counter = SB_CNT_WRITE;
	}
    
	if(dm_stmt->type != STMT_TYPE_BEGIN)
	{
	  rc = dpi_alloc_stmt(dm_con->hdbc, &dm_stmt->ptr);
	  CHECKERR(DSQL_HANDLE_DBC, dm_con->hdbc, stmt->connection);
      if (rc != DSQL_SUCCESS)
        goto error;
	}
	
    if (dm_stmt->type != STMT_TYPE_BEGIN &&
        dm_stmt->type != STMT_TYPE_COMMIT)
    {
      rc = dpi_prepare(dm_stmt->ptr, buf);
      CHECKERR(DSQL_HANDLE_STMT, dm_stmt->ptr, stmt->connection);
    }
    
    free(buf);
    
    stmt->ptr = (void *)dm_stmt;
  }
  else
  {
    /* Use client-side PS */
    stmt->emulated = 1;
  }
  stmt->query = strdup(query);
  
  return 0;
  
 error:
  if (dm_stmt != NULL)
  {
    if (dm_stmt->ptr != NULL)
      dpi_free_stmt(dm_stmt->ptr);
    free(dm_stmt);
  }
  log_text(LOG_FATAL, "Failed to prepare statement: '%s'", query);
  
  return 1;
}


/* Bind parameters for prepared statement */
int dm_drv_bind_param(db_stmt_t *stmt, db_bind_t *params, size_t len)
{
  dm_conn_t  *con = (dm_conn_t *)stmt->connection->ptr;
  dm_stmt_t  *dm_stmt = (dm_stmt_t *)stmt->ptr;
  size_t i;
  sdint2 param_scale = 0;
  DPIRETURN   rc;
  
  if (con == NULL)
    return 1;

  if (!stmt->emulated)
  {
    if (dm_stmt == NULL || dm_stmt->ptr == NULL) 
      return 1;

    dm_stmt->buf = malloc(len * sizeof(dpointer));
    dm_stmt->buf_len = malloc(len * sizeof(slength));
    dm_stmt->ind_ptr = malloc(len * sizeof(slength));
    if ( dm_stmt->buf == NULL || dm_stmt->buf_len == NULL || dm_stmt->ind_ptr == NULL)
      return 1;
    
    for (i = 0; i < len; i++)
    {
      db_dm_bind_map_t param_target = get_dm_bind_type((params+i)->type);
      if (param_target.db_type == DB_TYPE_NONE) {
        log_text(LOG_FATAL, "[query:%s] params[%d] can't get bind_type!", stmt->query, i);
        return 1;
      }
      dm_stmt->buf[i] = (params+i)->buffer;
      dm_stmt->buf_len[i] = 0;
      dm_stmt->ind_ptr[i] = 0;
      param_scale = 0;
      if(param_target.db_type == DB_TYPE_VARCHAR || param_target.db_type == DB_TYPE_CHAR){
          dm_stmt->buf_len[i] = (params+i)->max_len - 1;
          dm_stmt->ind_ptr[i] = (params+i)->max_len - 1;
      }
      if(param_target.db_type == DB_TYPE_DOUBLE || param_target.db_type == DB_TYPE_FLOAT){
          dm_stmt->buf[i] = (params+i)->buffer + sizeof(double);
      }
      //printf("[query:%s] params[%d] %d\n",stmt->query, i, (params+i)->type);
      rc = dpi_bind_param(dm_stmt->ptr, i+1, DSQL_PARAM_INPUT, param_target.c_type, param_target.dm_type, dm_stmt->buf_len[i], param_scale, dm_stmt->buf[i], dm_stmt->buf_len[i], dm_stmt->ind_ptr + i);

      if (rc != DSQL_SUCCESS)
      {
        log_text(LOG_FATAL, "[query:%s] params[%d] bind failed!", stmt->query, i);
        CHECKERR(DSQL_HANDLE_STMT, dm_stmt->ptr, stmt->connection);
        return 1;
      }
    }
    return 0;
  }

  /* Use emulation */
  if (stmt->bound_param != NULL)
    free(stmt->bound_param);
  stmt->bound_param = (db_bind_t *)malloc(len * sizeof(db_bind_t));
  if (stmt->bound_param == NULL)
    return 1;
  memcpy(stmt->bound_param, params, len * sizeof(db_bind_t));
  stmt->bound_param_len = len;
  
  return 0;
  
 error:
  return 1;
}


/* Execute prepared statement */
db_error_t dm_drv_execute(db_stmt_t *stmt, db_result_t *rs)
{
  db_conn_t      *db_con = (dm_conn_t *)stmt->connection;
  dm_stmt_t      *dm_stmt = (dm_stmt_t *)stmt->ptr;
  dm_conn_t      *dm_con;
  DPIRETURN      rc;
  sdint8         row_count = 0;
  
  db_con->sql_errno = 0;
  if(db_con->sql_state != NULL){
    free(db_con->sql_state);
    db_con->sql_state = NULL;
  }
  if(db_con->sql_errmsg != NULL){
    free(db_con->sql_errmsg);
    db_con->sql_errmsg = NULL;
  }
  
  //(void)rs; /* unused */

  if (db_con == NULL)
    return DB_ERROR_FATAL;
  dm_con = db_con->ptr;
  if (dm_con == NULL)
    return DB_ERROR_FATAL;
  
  if (!stmt->emulated)
  {
    if (stmt->ptr == NULL)
      return DB_ERROR_FATAL;

    if (dm_stmt->type == STMT_TYPE_BEGIN)
    {
      rs->counter = SB_CNT_OTHER;
      return DB_ERROR_NONE;
    }
    else if (dm_stmt->type == STMT_TYPE_COMMIT)
    {
      rc = dpi_commit(dm_con->hdbc);
      CHECKERR(DSQL_HANDLE_DBC, dm_con->hdbc, db_con);
      rs->counter = SB_CNT_OTHER;
      return DB_ERROR_NONE;
    }
    else if (dm_stmt->type == STMT_TYPE_SELECT){
	  rs->counter = SB_CNT_READ;
      rs->statement = stmt;
	}
    else{
	  rs->counter = SB_CNT_WRITE;
   }
    rc = dpi_exec(dm_stmt->ptr);
    CHECKERR(DSQL_HANDLE_STMT, dm_stmt->ptr, db_con);
     
    if(dm_stmt->type == STMT_TYPE_SELECT){
      dm_drv_fetch(rs);
      rs->counter = (rs->nrows > 0) ? SB_CNT_READ : SB_CNT_OTHER;
      rc = dpi_close_cursor(dm_stmt->ptr);
      CHECKERR(DSQL_HANDLE_STMT, dm_stmt->ptr, db_con);
    }else if(dm_stmt->type == STMT_TYPE_UPDATE){
      rc = dpi_row_count(dm_stmt->ptr, &row_count);
      rs->nrows = (uint32_t)row_count;
      rs->counter = (rs->nrows > 0) ? SB_CNT_WRITE : SB_CNT_OTHER;
      CHECKERR(DSQL_HANDLE_STMT, dm_stmt->ptr, db_con);
    }
    return DB_ERROR_NONE;
  }

 error:
  //rollback
  rc = dpi_rollback(dm_con->hdbc);
  //20230804
  log_text(LOG_DEBUG, "failed query was: '%s'", stmt->query);
  rs->counter = SB_CNT_ERROR;
  if(rc == DSQL_SUCCESS || rc == DSQL_SUCCESS_WITH_INFO){
    return DB_ERROR_IGNORABLE;
  }else{
    //rollback failed, DB_ERROR_FATAL
    return DB_ERROR_FATAL;
  }
  
}


/* Execute SQL query */
db_error_t dm_drv_query(db_conn_t *sb_conn, const char *query, size_t len,
                      db_result_t *rs)
{
  DPIRETURN   rc;
  dm_conn_t   *dm_con = NULL;
  db_stmt_t   *db_stmt = NULL;
  dm_stmt_t   *dm_stmt = NULL;
  dhstmt      hstmt = NULL;
  dm_stmt_type_t type;
  sdint8      row_count = 0;
  
  
  if (sb_conn == NULL)
    return DB_ERROR_FATAL;

  dm_con = (dm_conn_t *)sb_conn->ptr;
  
  if (dm_con == NULL || dm_con->hdbc == NULL)
    return DB_ERROR_FATAL;
  
  db_stmt = (db_stmt_t *)calloc(1, sizeof(db_stmt_t));
  dm_stmt = (dm_stmt_t *)calloc(1, sizeof(dm_stmt_t));
  db_stmt->ptr = dm_stmt;
  dm_stmt->buf = NULL;
  dm_stmt->buf_len = NULL;
  dm_stmt->ind_ptr = NULL;
  
  sb_conn->sql_errno = 0;
  if(sb_conn->sql_state != NULL){
    free(sb_conn->sql_state);
    sb_conn->sql_state = NULL;
  }
  if(sb_conn->sql_errmsg != NULL){
    free(sb_conn->sql_errmsg);
    sb_conn->sql_errmsg = NULL;
  }

  rc = dpi_alloc_stmt(dm_con->hdbc, &dm_stmt->ptr);
  hstmt = dm_stmt->ptr;
  
  if (rc != DSQL_SUCCESS)
    goto error;

  type = get_stmt_type(query);
  if(type == STMT_TYPE_BEGIN){
      rs->counter = SB_CNT_OTHER;
  }else if(type == STMT_TYPE_COMMIT){
      rs->counter = SB_CNT_OTHER;
  }else if(type == STMT_TYPE_SELECT){
      rs->counter = SB_CNT_READ;
  }else{
      rs->counter = SB_CNT_WRITE;
  }
  
  rc = dpi_exec_direct(hstmt, query);
  CHECKERR(DSQL_HANDLE_STMT, hstmt, sb_conn);
  if(type == STMT_TYPE_SELECT){
      rs->statement = db_stmt;
      dm_drv_fetch(rs);
      rs->counter = (rs->nrows > 0) ? SB_CNT_READ : SB_CNT_OTHER;
      rc = dpi_close_cursor(hstmt);
      CHECKERR(DSQL_HANDLE_STMT, hstmt, sb_conn);
  }else if(type == STMT_TYPE_UPDATE){
      rc = dpi_row_count(hstmt, &row_count);
      rs->nrows = (uint32_t)row_count;
      rs->counter = (rs->nrows > 0) ? SB_CNT_WRITE : SB_CNT_OTHER;
      CHECKERR(DSQL_HANDLE_STMT, hstmt, sb_conn);
  }
  dpi_free_stmt(hstmt);
  free(db_stmt);
  free(dm_stmt);
  return 0;
  
  error:
    if(hstmt != NULL){
      dpi_free_stmt(hstmt);
    }
    log_text(LOG_ALERT, "failed query was: '%s'", query);
    free(db_stmt);
    free(dm_stmt);
    return DB_ERROR_IGNORABLE;
}


/* Fetch row from result set */
int dm_drv_fetch(db_result_t *rs)
{
  DPIRETURN   rc;
  db_stmt_t   *db_stmt = NULL;
  dm_stmt_t   *dm_stmt = NULL;
  dhstmt      hstmt = NULL;
  sdint2      col_cnt = 0;
  ulength     row_num = 0;
  int         i = 0;
  
  sdbyte      name[10];
  sdint2      buf_len = 9;
  sdint2      name_len = 9;
  sdint2      sqltype;
  ulength     col_sz = 0;
  sdint2      dec_digits;
  sdint2      nullable;
  db_value_t *colI = NULL;
  
  if (rs == NULL )
   return DB_ERROR_FATAL;


  db_stmt = rs->statement;
  dm_stmt = (dm_conn_t *)db_stmt->ptr;
  hstmt = dm_stmt->ptr;
  
  db_stmt->connection->sql_errno = 0;
  if(db_stmt->connection->sql_state != NULL){
    free(db_stmt->connection->sql_state);
    db_stmt->connection->sql_state = NULL;
  }
  if(db_stmt->connection->sql_errmsg != NULL){
    free(db_stmt->connection->sql_errmsg);
    db_stmt->connection->sql_errmsg = NULL;
  }
  
  if(rs->row.values == NULL){
    /*  get columns numbers  */
    rc = dpi_number_columns(hstmt, &col_cnt);
    CHECKERR(DSQL_HANDLE_STMT, hstmt, db_stmt->connection);
    rs->nfields = col_cnt;
    
    rs->row.values = (db_value_t *)calloc(col_cnt, sizeof(db_value_t));
    rs->ptr = (void *)calloc(col_cnt, sizeof(slength));
    
    /*  
    //get colums info 
    for(i = 0; i < col_cnt; i++)
    {
        rc = dpi_desc_column(hstmt, i+1, name, buf_len, &name_len, &sqltype, &col_sz, &dec_digits, &nullable);
        CHECKERR(DSQL_HANDLE_STMT, hstmt, db_stmt->connection);
        colI = &(rs->row.values[i]);
        colI->len = col_sz;
        colI->ptr = (const char*)calloc(col_sz + 1, sizeof(char));
        rc = dpi_bind_col(hstmt, i+1, DSQL_C_NCHAR, colI->ptr, colI->len, &colI->len);
        CHECKERR(DSQL_HANDLE_STMT, hstmt, db_stmt->connection);
    }
    */
    
    
    for(i = 0; i < col_cnt; i++){
        rc = dpi_desc_column(hstmt, i+1, name, buf_len, &name_len, &sqltype, &col_sz, &dec_digits, &nullable);
        CHECKERR(DSQL_HANDLE_STMT, hstmt, db_stmt->connection);
        switch(sqltype){
          case DSQL_CHAR:
          case DSQL_VARCHAR:
            colI = &(rs->row.values[i]);
            colI->len = (uint32_t)col_sz;
            colI->ptr = (const char*)malloc((col_sz + 1)*sizeof(char));
            rc = dpi_bind_col(hstmt, i+1, DSQL_C_NCHAR, colI->ptr, col_sz, rs->ptr+sizeof(slength)*i);
            break;
          case DSQL_BIT:
          case DSQL_TINYINT:
          case DSQL_SMALLINT:
          case DSQL_INT:
            colI = &(rs->row.values[i]);
            colI->len = 0;
            colI->ptr = (const char*)malloc(sizeof(sdint4));
            rc = dpi_bind_col(hstmt, i+1, DSQL_C_SLONG, colI->ptr, sizeof(sdint4), rs->ptr+sizeof(slength)*i);
            break;
          case DSQL_BIGINT:
            colI = &(rs->row.values[i]);
            colI->len = 0;
            colI->ptr = (const char*)malloc(sizeof(sdint8));
            rc = dpi_bind_col(hstmt, i+1, DSQL_C_SBIGINT, colI->ptr, sizeof(sdint8), rs->ptr+sizeof(slength)*i);
            break;
          case DSQL_FLOAT:
          case DSQL_DOUBLE:
            colI = &(rs->row.values[i]);
            colI->len = 0;
            colI->ptr = (const char*)malloc(sizeof(double));
            rc = dpi_bind_col(hstmt, i+1, DSQL_C_DOUBLE, colI->ptr, sizeof(double), rs->ptr+sizeof(slength)*i);
            break;
          case DSQL_DATE:
            colI = &(rs->row.values[i]);
            colI->len = 0;
            colI->ptr = (const char*)malloc(sizeof(dpi_date_t));
            rc = dpi_bind_col(hstmt, i+1, DSQL_C_TIMESTAMP, colI->ptr, sizeof(dpi_date_t), rs->ptr+sizeof(slength)*i);
            break;
          case DSQL_TIME:
          case DSQL_TIME_TZ:
            colI = &(rs->row.values[i]);
            colI->len = 0;
            colI->ptr = (const char*)malloc(sizeof(dpi_time_t));
            rc = dpi_bind_col(hstmt, i+1, DSQL_C_TIMESTAMP, colI->ptr, sizeof(dpi_time_t), rs->ptr+sizeof(slength)*i);
            break;
          case DSQL_TIMESTAMP:
          case DSQL_TIMESTAMP_TZ:
            colI = &(rs->row.values[i]);
            colI->len = 0;
            colI->ptr = (const char*)malloc(sizeof(dpi_timestamp_t));
            rc = dpi_bind_col(hstmt, i+1, DSQL_C_TIMESTAMP, colI->ptr, sizeof(dpi_timestamp_t), rs->ptr+sizeof(slength)*i);
            break;
          case DSQL_BINARY:
          case DSQL_VARBINARY:
            colI = &(rs->row.values[i]);
            colI->len = (uint32_t)col_sz;
            colI->ptr = (const char*)malloc((col_sz + 1)*sizeof(char));
            rc = dpi_bind_col(hstmt, i+1, DSQL_C_BINARY, colI->ptr, col_sz, rs->ptr+sizeof(slength)*i);
            break;
          case DSQL_DEC:
            colI = &(rs->row.values[i]);
            colI->len = (uint32_t)col_sz;
            colI->ptr = (const char*)malloc(sizeof(dpi_numeric_t));
            rc = dpi_bind_col(hstmt, i+1, DSQL_C_NUMERIC, colI->ptr, sizeof(dpi_numeric_t), rs->ptr+sizeof(slength)*i);
            break;
          default:
            log_text(LOG_ALERT, "unsupport dm-db-type:%d, use as CHAR", sqltype);
            colI = &(rs->row.values[i]);
            colI->len = (uint32_t)col_sz;
            colI->ptr = (const char*)malloc((col_sz + 1)*sizeof(char));
            rc = dpi_bind_col(hstmt, i+1, DSQL_C_NCHAR, colI->ptr, col_sz, rs->ptr+sizeof(slength)*i);
            break;
        }
        
        CHECKERR(DSQL_HANDLE_STMT, hstmt, db_stmt->connection);
    }
    
  }
  
  
  
  /*  get rows */
  while(1)
  {
     rc = dpi_fetch(hstmt, &row_num);
     if(rc == DSQL_NO_DATA ||
        (rc != DSQL_SUCCESS && rc != DSQL_SUCCESS_WITH_INFO) )
     {
       break;
     }

     rs->nrows += row_num;
  }
  
  /* rc = DSQL_NO_DATA, meas get all rows */
  if(rc != DSQL_NO_DATA)
  {
     checkerr(DSQL_HANDLE_STMT, hstmt, rc, db_stmt->connection);
     goto error;
  }
  
  /* modify by dps @2023-07-14
     fix Segmentation fault when empty results;
     because sysbench call dm_drv_free_results only no-empty results
  */
  if(rs->nrows == 0){
    dm_drv_free_results(rs);
  }
  
  return 0;
  
  error:
    rs->counter = SB_CNT_ERROR;
    /* modify by dps @2023-07-14
       fix Segmentation fault when empty results;
       because sysbench call dm_drv_free_results only no-empty results
    */
    if(rs->nrows == 0){
      dm_drv_free_results(rs);
    }
    return DB_ERROR_IGNORABLE;
}


/* Fetch row from result set of a query */
int dm_drv_fetch_row(db_result_t *rs, db_row_t *row)
{
  /* NYI */
  (void)rs;  /* unused */
  (void)row; /* unused */
  
  return 1;
}

/* Store results from the last query */
int dm_drv_store_results(db_result_t *rs)
{
  (void)rs;  /* unused */
  
  return 1;
}

/* Free result set */
int dm_drv_free_results(db_result_t * rs)
{
  db_value_t	*colI = NULL;
  int 			i = 0;
  
  // result is NULL
  if(rs->row.values == NULL)
	return 0;
  
  for(i = 0; i < rs->nfields; i ++)
  {
    colI = &(rs->row.values[i]);
    if(colI->ptr != NULL)
    {
      free(colI->ptr);
    }
  }
  if(rs->ptr != NULL){
    free(rs->ptr);
  }
  
  /* modify by dps @2021-07-15
     fix memory leak while empty results returned by SELECT  
  */
  free(rs->row.values);
  rs->row.values = NULL;
  rs->ptr = NULL;
  
  rs->nfields = 0;
  rs->nrows = 0;
  
  return 0;
}

/* Bind results for prepared statement */
int dm_drv_bind_result(db_stmt_t *stmt, db_bind_t *params, size_t len)
{
  /* NYI */

  (void)stmt;
  (void)params;
  (void)len;
  
  return 1;
}

/* Close prepared statement */
int dm_drv_close(db_stmt_t *stmt)
{
  DPIRETURN           rc;
  dm_stmt_t *dm_stmt = stmt->ptr;
  int 			ret = 0;

  if (dm_stmt == NULL)
    return 1;
  if (dm_stmt->ptr != NULL)
  {
	rc = dpi_free_stmt(dm_stmt->ptr);
    if (rc != DSQL_SUCCESS)
    {
      //log_text(LOG_FATAL, "dm Free Hstmt failed!");
      checkerr(DSQL_HANDLE_STMT, dm_stmt->ptr, rc, stmt->connection);
      ret = 1;
    }
  }
  
  free(dm_stmt->buf);
  free(dm_stmt->buf_len);
  free(dm_stmt->ind_ptr);
  free(dm_stmt);
  
  return ret;
}

/* Uninitialize driver */
int dm_drv_done(void)
{  
  DPIRETURN           rc;
  if(dm_env == NULL){
      return 1;
  }
  
  rc = dpi_free_env(dm_env);
  return 0;
}


dm_stmt_type_t get_stmt_type(const char *query)
{
    int i = 0;
    for(; query[i] != '\0'; i++){
        if(isalpha(query[i])){
            break;
        }
    }
    
    if (!strncmp(query + i, "BEGIN", 5) || !strncmp(query + i, "begin", 5))
      return STMT_TYPE_BEGIN;
    else if (!strncmp(query + i, "COMMIT", 6) || !strncmp(query + i, "commit", 6))
      return STMT_TYPE_COMMIT;
    else if (!strncmp(query + i, "SELECT", 6) || !strncmp(query + i, "select", 6))
      return STMT_TYPE_SELECT;
    //20230804
    else if (!strncmp(query + i, "WITH", 4) || !strncmp(query + i, "with", 4))
      return STMT_TYPE_SELECT;

    return STMT_TYPE_UPDATE;
}

void checkerr(sdint2 hndl_type, dhandle hndl, DPIRETURN status, db_conn_t *sb_conn)
{
  sdbyte err_msg[512];
  sdint2 msg_len;
  sdint4 err_code = 0;

  switch (status)
  {
    case DSQL_SUCCESS:
      break;
    case DSQL_SUCCESS_WITH_INFO:
      //log_text(LOG_ALERT, "Error - DM_DPI_SUCCESS_WITH_INFO");
      //sprintf(err_msg, "DM_DPI_SUCCESS_WITH_INFO");
      break;
    case DSQL_NEED_DATA:
      log_text(LOG_ALERT, "Error - DM_OPI_NEED_DATA");
      sprintf(err_msg, "DM_OPI_NEED_DATA");
      break;
    case DSQL_NO_DATA:
      log_text(LOG_ALERT, "Error - DM_DPI_NO_DATA");
      sprintf(err_msg, "DM_DPI_NO_DATA");
      break;
    
      break;
    case DSQL_INVALID_HANDLE:
      sprintf(err_msg, "DM_DPI_INVALID_HANDLE");
      log_text(LOG_FATAL, "Error - DM_DPI_INVALID_HANDLE");
      break;
    case DSQL_STILL_EXECUTING:
      log_text(LOG_ALERT, "Error - DM_DPI_STILL_EXECUTE");
      sprintf(err_msg, "DM_DPI_STILL_EXECUTE");
      break;
    case DSQL_PARAM_DATA_AVAILABLE:
      log_text(LOG_ALERT, "Error - DM_DPI_PARAM_DATA_AVAILABLE");
      sprintf(err_msg, "DSQL_PARAM_DATA_AVAILABLE");
      break;
    case DSQL_ERROR:
    default:
      dpi_get_diag_rec(hndl_type, hndl, 1, &err_code, err_msg, sizeof(err_msg), &msg_len);
      log_text(LOG_ALERT, "Error - DM_%d_%s", err_code, err_msg);
      break;
  }
  if(status != DSQL_SUCCESS && status != DSQL_SUCCESS_WITH_INFO){  //not succ
    if(dm_connect_error((int)err_code) == 0) //not connect error, add sql_state and sql_errmsg
    {
      sb_conn->sql_errno = (int)status;
      sb_conn->sql_state = (const char*)calloc(10, sizeof(char));
      sprintf(sb_conn->sql_state, "%d", status);
      sb_conn->sql_errmsg = (const char*)calloc(msg_len+1, sizeof(char));
      sprintf(sb_conn->sql_errmsg, "%s", err_msg);
    }
  }
}

/* Map SQL data type to bind_type value in DMSQL_BIND */

db_dm_bind_map_t get_dm_bind_type(db_bind_type_t type)
{
  unsigned int i;

  for (i = 0; db_dm_bind_map[i].db_type != DB_TYPE_NONE; i++)
    if (db_dm_bind_map[i].db_type == type)
      return db_dm_bind_map[i];

  return db_dm_bind_map[i];
}

/* is connect error-code ? 
   return 
        1: connect error
        0: normal error
*/
int dm_connect_error(int errcode)
{
  if( errcode == -70019  || 
      errcode == -70028 ||
      errcode == -6007)
  {
    return 1;
  }else
  {
    return 0;
  }  
}

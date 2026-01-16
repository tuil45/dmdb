#!/usr/bin/env python3
# 导出 HSS 数据到 Lua 文件供 sysbench 使用
# 用法: python3 hss_export_data.py [output_file] [limit]

import subprocess
import sys
import re

OUTPUT_FILE = sys.argv[1] if len(sys.argv) > 1 else "/tmp/hss_data.lua"
LIMIT = int(sys.argv[2]) if len(sys.argv) > 2 else 10000

DB_CONN = "10.5.1.36:5236"
DB_USER = "hss"
DB_PASS = "Hss_dm001"
DISQL = "/home/dmdba/dmdbms/bin/disql"

def run_sql(sql):
    """执行 SQL 并返回结果"""
    script = f"""SET HEADING OFF;
SET FEEDBACK OFF;
SET PAGESIZE 0;
SET LINESIZE 1000;
{sql}
EXIT;
"""
    cmd = [DISQL, f"{DB_USER}/{DB_PASS}@{DB_CONN}"]
    result = subprocess.run(cmd, input=script, capture_output=True, text=True)
    lines = []
    for line in result.stdout.strip().split('\n'):
        line = line.strip()
        # 跳过空行和系统输出
        if line and '|' in line and not line.startswith('SQL>') and '已用时间' not in line:
            lines.append(line)
    return lines

print(f"Exporting HSS data to {OUTPUT_FILE} ...")

# 导出 impi 数据 - 使用 TRIM 去除空格，用 || 连接
print("Querying impi table...")
sql1 = f'SELECT TRIM("identity") || chr(124) || TRIM(TO_CHAR(id)) || chr(124) || TRIM(TO_CHAR(imsu_id)) FROM impi WHERE ROWNUM <= {LIMIT};'
impi_rows = run_sql(sql1)

# 导出 impu 数据  
print("Querying impu table...")
sql2 = f'SELECT TRIM("identity") || chr(124) || TRIM(TO_CHAR(id)) FROM impu WHERE ROWNUM <= {LIMIT};'
impu_rows = run_sql(sql2)

print(f"Got {len(impi_rows)} impi records, {len(impu_rows)} impu records")

# 生成 Lua 数据文件
with open(OUTPUT_FILE, 'w') as f:
    f.write("return {\n")
    f.write("  impi = {\n")
    
    idx = 1
    for row in impi_rows:
        # 格式: 行号 identity|id|imsu_id
        # 需要去掉前面的行号
        match = re.match(r'^\d+\s+(.+)$', row)
        if match:
            row = match.group(1)
        
        parts = row.split('|')
        if len(parts) >= 3:
            identity = parts[0].strip()
            id_val = parts[1].strip()
            imsu_id = parts[2].strip()
            if id_val.isdigit() and imsu_id.isdigit():
                # 转义双引号
                identity = identity.replace('"', '\\"')
                f.write(f'    [{idx}] = {{identity="{identity}", id={id_val}, imsu_id={imsu_id}}},\n')
                idx += 1
    
    impi_count = idx - 1
    f.write("  },\n")
    f.write("  impu = {\n")
    
    idx = 1
    for row in impu_rows:
        # 去掉前面的行号
        match = re.match(r'^\d+\s+(.+)$', row)
        if match:
            row = match.group(1)
        
        parts = row.split('|')
        if len(parts) >= 2:
            identity = parts[0].strip()
            id_val = parts[1].strip()
            if id_val.isdigit():
                identity = identity.replace('"', '\\"')
                f.write(f'    [{idx}] = {{identity="{identity}", id={id_val}}},\n')
                idx += 1
    
    impu_count = idx - 1
    f.write("  },\n")
    f.write("}\n")

print(f"Exported {impi_count} impi, {impu_count} impu records to {OUTPUT_FILE}")

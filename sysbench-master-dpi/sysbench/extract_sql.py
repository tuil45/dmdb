#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
从达梦慢SQL CSV文件中提取业务SQL
用法: python3 extract_sql.py <csv文件> [--output <输出文件>] [--limit <数量>]
"""

import csv
import argparse
import sys


def extract_sqls(csv_file, exclude_patterns=None):
    """从CSV文件提取去重后的业务SQL"""
    if exclude_patterns is None:
        exclude_patterns = [
            'SYSOBJECTS', 'TABLE_CAT', 'SF_GET_PARA', 
            'v$version', 'SET SCHEMA', 'set schema'
        ]
    
    sqls = set()
    with open(csv_file, 'r', encoding='utf-8') as f:
        reader = csv.DictReader(f)
        for row in reader:
            sql = row.get('TOP_SQL_TEXT', '').strip()
            if not sql:
                continue
            # 排除ODBC元数据查询和系统函数
            if not any(pattern in sql for pattern in exclude_patterns):
                sqls.add(sql)
    return sqls


def main():
    parser = argparse.ArgumentParser(description='从达梦慢SQL CSV文件中提取业务SQL')
    parser.add_argument('csv_file', help='输入的CSV文件路径')
    parser.add_argument('-o', '--output', help='输出文件路径，不指定则输出到stdout')
    parser.add_argument('-l', '--limit', type=int, default=0, help='限制输出SQL数量，0表示全部')
    parser.add_argument('--show-stats', action='store_true', help='显示统计信息')
    
    args = parser.parse_args()
    
    try:
        sqls = extract_sqls(args.csv_file)
    except FileNotFoundError:
        print(f"错误: 文件 '{args.csv_file}' 不存在", file=sys.stderr)
        sys.exit(1)
    except Exception as e:
        print(f"错误: {e}", file=sys.stderr)
        sys.exit(1)
    
    sql_list = list(sqls)
    
    if args.show_stats:
        print(f"去重后业务SQL数量: {len(sql_list)}", file=sys.stderr)
    
    if args.limit > 0:
        sql_list = sql_list[:args.limit]
    
    output = '\n'.join(sql_list)
    
    if args.output:
        with open(args.output, 'w', encoding='utf-8') as f:
            f.write(output)
        print(f"已保存 {len(sql_list)} 条SQL到 {args.output}", file=sys.stderr)
    else:
        print(output)


if __name__ == '__main__':
    main()

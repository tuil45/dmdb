#!/bin/bash
#
# 运行 DM DPI Wrapper 示例程序
# 使用方法: ./run_examples.sh [示例编号]
#

# 设置达梦数据库路径
DM_HOME=${DM_HOME:-/home/dmdba/dmdbms}
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# 设置库路径
export LD_LIBRARY_PATH="${DM_HOME}/bin:${SCRIPT_DIR}/lib:${LD_LIBRARY_PATH}"

# 示例列表
EXAMPLES=(
    "01_basic_connect:基础连接"
    "02_query_execute:查询执行"
    "03_prepared_stmt:预处理语句"
    "04_transaction:事务操作"
    "05_batch_insert:批量插入"
    "06_error_handling:错误处理"
    "07_connection_pool:连接池"
)

# 显示帮助信息
show_help() {
    echo "用法: $0 [选项] [示例编号]"
    echo ""
    echo "选项:"
    echo "  -h, --help     显示此帮助信息"
    echo "  -l, --list     列出所有示例"
    echo "  -a, --all      运行所有示例"
    echo ""
    echo "示例编号:"
    for i in "${!EXAMPLES[@]}"; do
        IFS=':' read -r num desc <<< "${EXAMPLES[$i]}"
        echo "  $((i+1)). $num - $desc"
    done
    echo ""
    echo "示例:"
    echo "  $0 1           # 运行第 1 个示例"
    echo "  $0 01          # 运行 01_basic_connect"
    echo "  $0 --all       # 运行所有示例"
}

# 列出所有示例
list_examples() {
    echo "可用示例:"
    for i in "${!EXAMPLES[@]}"; do
        IFS=':' read -r num desc <<< "${EXAMPLES[$i]}"
        echo "  $((i+1)). $num - $desc"
    done
}

# 运行单个示例
run_example() {
    local example_name=$1
    local example_path="${SCRIPT_DIR}/build/${example_name}"
    
    if [ ! -f "$example_path" ]; then
        echo "错误: 示例程序不存在: $example_path"
        echo "请先运行 'make' 编译示例程序"
        return 1
    fi
    
    echo "=========================================="
    echo "运行示例: $example_name"
    echo "=========================================="
    "$example_path"
    local ret=$?
    echo ""
    return $ret
}

# 运行所有示例
run_all() {
    local failed=0
    for example in "${EXAMPLES[@]}"; do
        IFS=':' read -r num desc <<< "$example"
        if ! run_example "$num"; then
            ((failed++))
        fi
    done
    
    echo "=========================================="
    echo "测试完成"
    echo "=========================================="
    if [ $failed -eq 0 ]; then
        echo "✓ 所有示例运行成功"
    else
        echo "✗ $failed 个示例运行失败"
    fi
    return $failed
}

# 主程序
main() {
    # 检查是否在正确的目录
    if [ ! -d "${SCRIPT_DIR}/build" ]; then
        echo "错误: build 目录不存在"
        echo "请先运行 'make' 编译示例程序"
        exit 1
    fi
    
    # 解析参数
    case "${1:-}" in
        -h|--help)
            show_help
            exit 0
            ;;
        -l|--list)
            list_examples
            exit 0
            ;;
        -a|--all)
            run_all
            exit $?
            ;;
        "")
            show_help
            exit 0
            ;;
        [0-9]|[0-9][0-9])
            # 数字索引
            local idx=$((10#$1 - 1))
            if [ $idx -ge 0 ] && [ $idx -lt ${#EXAMPLES[@]} ]; then
                IFS=':' read -r num desc <<< "${EXAMPLES[$idx]}"
                run_example "$num"
                exit $?
            else
                echo "错误: 无效的示例编号: $1"
                list_examples
                exit 1
            fi
            ;;
        *)
            # 示例名称
            run_example "$1"
            exit $?
            ;;
    esac
}

main "$@"

#!/bin/bash
# 诊断批量插入问题

set -e

echo "=== 达梦批量插入问题诊断 ==="
echo ""

# 检查是否为 dmdba 用户
CURRENT_USER=$(whoami)
if [ "$CURRENT_USER" != "dmdba" ]; then
    echo "当前用户: $CURRENT_USER"
    echo "需要切换到 dmdba 用户"
    echo "执行: sudo -u dmdba bash $0"
    echo ""
    read -p "是否现在切换？(y/n) " -n 1 -r
    echo
    if [[ $REPLY =~ ^[Yy]$ ]]; then
        exec sudo -u dmdba bash "$0" "$@"
    else
        exit 1
    fi
fi

echo "✓ 当前用户: dmdba"
echo ""

# 设置环境变量
export LD_LIBRARY_PATH=/home/dmdba/dmdbms/bin:$LD_LIBRARY_PATH
export PATH=/home/dmdba/dmdbms/bin:$PATH

# 进入项目目录
cd "$(dirname "$0")/.."
PROJECT_DIR=$(pwd)
echo "项目目录: $PROJECT_DIR"
echo ""

# 检查 DM 环境
echo "1. 检查达梦环境..."
if [ -d "/home/dmdba/dmdbms" ]; then
    echo "   ✓ DM 安装目录存在"
else
    echo "   ✗ DM 安装目录不存在"
    exit 1
fi

if [ -f "/home/dmdba/dmdbms/bin/libdmdpi.so" ]; then
    echo "   ✓ DPI 库文件存在"
else
    echo "   ✗ DPI 库文件不存在"
    exit 1
fi
echo ""

# 检查 wrapper 库
echo "2. 检查 wrapper 库..."
if [ -f "lib/libdm_wrapper.so" ]; then
    echo "   ✓ wrapper 库存在"
else
    echo "   ✗ wrapper 库不存在，需要先编译"
    echo "   执行: make"
    exit 1
fi
echo ""

# 编译测试程序
echo "3. 编译测试程序..."
mkdir -p build

# 编译原始版本
echo "   编译 11_batch_insert_correct.c..."
gcc -Wall -Wextra -O2 -fPIC -DDM64 \
    -I./include \
    -I/home/dmdba/dmdbms/include \
    examples/11_batch_insert_correct.c \
    -o build/11_batch_insert_correct \
    -Llib -ldm_wrapper \
    -L/home/dmdba/dmdbms/bin -ldmdpi -lpthread 2>&1 | head -20

if [ ${PIPESTATUS[0]} -eq 0 ]; then
    echo "   ✓ 编译成功"
else
    echo "   ✗ 编译失败"
fi

# 编译修复版本
echo "   编译 12_batch_insert_fixed.c..."
gcc -Wall -Wextra -O2 -fPIC -DDM64 \
    -I./include \
    -I/home/dmdba/dmdbms/include \
    examples/12_batch_insert_fixed.c \
    -o build/12_batch_insert_fixed \
    -L/home/dmdba/dmdbms/bin -ldmdpi -lpthread 2>&1 | head -20

if [ ${PIPESTATUS[0]} -eq 0 ]; then
    echo "   ✓ 编译成功"
else
    echo "   ✗ 编译失败"
fi
echo ""

# 测试数据库连接
echo "4. 测试数据库连接..."
cat > /tmp/test_dm_conn.c << 'EOF'
#include <stdio.h>
#include "dmdpi.h"

int main() {
    dhenv henv;
    dhcon hcon;
    DPIRETURN rc;
    
    rc = dpi_alloc_env(&henv);
    if (rc != DSQL_SUCCESS) {
        printf("   ✗ 分配环境句柄失败\n");
        return 1;
    }
    
    rc = dpi_alloc_con(henv, &hcon);
    if (rc != DSQL_SUCCESS) {
        printf("   ✗ 分配连接句柄失败\n");
        dpi_free_env(henv);
        return 1;
    }
    
    rc = dpi_login(hcon, (sdbyte *)"10.5.1.242:5236", (sdbyte *)"SYSDBA", (sdbyte *)"SYSDBA_dm001");
    if (rc != DSQL_SUCCESS) {
        sdint2 msg_len;
        sdint4 err_code;
        sdbyte err_msg[512];
        dpi_get_diag_rec(DSQL_HANDLE_DBC, hcon, 1, &err_code, err_msg, sizeof(err_msg), &msg_len);
        printf("   ✗ 连接失败: code=%d, msg=%s\n", err_code, err_msg);
        dpi_free_con(hcon);
        dpi_free_env(henv);
        return 1;
    }
    
    printf("   ✓ 连接成功\n");
    
    dpi_logout(hcon);
    dpi_free_con(hcon);
    dpi_free_env(henv);
    return 0;
}
EOF

gcc -DDM64 -I/home/dmdba/dmdbms/include /tmp/test_dm_conn.c \
    -o /tmp/test_dm_conn -L/home/dmdba/dmdbms/bin -ldmdpi -lpthread 2>/dev/null

if [ $? -eq 0 ]; then
    /tmp/test_dm_conn
    rm -f /tmp/test_dm_conn /tmp/test_dm_conn.c
else
    echo "   ✗ 编译测试程序失败"
fi
echo ""

# 运行测试
echo "5. 选择要运行的测试:"
echo "   1) 运行原始版本 (11_batch_insert_correct)"
echo "   2) 运行修复版本 (12_batch_insert_fixed)"
echo "   3) 两个都运行"
echo "   4) 跳过"
echo ""
read -p "请选择 (1-4): " -n 1 -r
echo ""

case $REPLY in
    1)
        echo ""
        echo "运行原始版本..."
        echo "========================================"
        ./build/11_batch_insert_correct
        echo "========================================"
        ;;
    2)
        echo ""
        echo "运行修复版本..."
        echo "========================================"
        ./build/12_batch_insert_fixed
        echo "========================================"
        ;;
    3)
        echo ""
        echo "运行原始版本..."
        echo "========================================"
        ./build/11_batch_insert_correct
        echo "========================================"
        echo ""
        echo "运行修复版本..."
        echo "========================================"
        ./build/12_batch_insert_fixed
        echo "========================================"
        ;;
    *)
        echo "跳过测试"
        ;;
esac

echo ""
echo "=== 诊断完成 ==="
echo ""
echo "说明："
echo "- 原始版本使用 wrapper 的 dm_bind_string，可能有内存覆盖问题"
echo "- 修复版本直接使用 DPI，为每行数据保持独立内存空间"
echo "- 如果原始版本第一句就插入错误，说明内存管理有问题"
echo ""

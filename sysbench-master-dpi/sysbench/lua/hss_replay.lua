#!/usr/bin/env sysbench
-- HSS业务SQL回放测试脚本 (达梦数据库版本) - 高性能版
-- 用法:
--   1. 先导出数据: ./hss_export_data.sh 10.5.1.36:5236 hss Hss_dm001 /tmp/hss_data.lua 10000
--   2. 再执行测试: sysbench hss_replay.lua --db-driver=dm --dm-db=... --threads=64 run

if sysbench.cmdline.command == nil then
    error("Command is required. Supported commands: run, help")
end

sysbench.cmdline.options = {
    batch_size = {"Number of SQL sequence executions per event", 10},
    data_file = {"Path to preloaded data file", "/tmp/hss_data.lua"}
}

sysbench.cmdline.commands = {
    run = {nil, sysbench.cmdline.PARALLEL_COMMAND}
}

local stmt = {}
local param = {}
local con

-- 线程本地数据
local data = nil
local data_count = 0

function thread_init()
    -- 从文件加载预处理数据
    local data_file = sysbench.opt.data_file
    local loader = loadfile(data_file)
    if loader == nil then
        error("Data file not found: " .. data_file .. "\nPlease run hss_export_data.sh first.")
    end
    data = loader()
    
    data_count = math.min(#data.impi, #data.impu)
    if data_count == 0 then
        error("No data in file!")
    end
    
    local drv = sysbench.sql.driver()
    con = drv:connect()

    -- SQL 1: select id,imsu_id from impi where "identity"=?
    stmt[1] = con:prepare([[SELECT id, imsu_id FROM impi WHERE "identity" = ?]])
    param[1] = stmt[1]:bind_create(sysbench.sql.type.VARCHAR, 100)
    stmt[1]:bind_param(param[1])

    -- SQL 2: select ... from impu where "identity"=?
    stmt[2] = con:prepare([[SELECT id, type, barring_ind, user_state, implicit_set_id, psi_activ_ind, register_ind FROM impu WHERE "identity" = ?]])
    param[2] = stmt[2]:bind_create(sysbench.sql.type.VARCHAR, 100)
    stmt[2]:bind_param(param[2])

    -- SQL 3: select ... from impi_impu where impi_id=? and impu_id=?
    stmt[3] = con:prepare([[SELECT id, user_state FROM impi_impu WHERE impi_id = ? AND impu_id = ?]])
    param[3] = {}
    param[3][1] = stmt[3]:bind_create(sysbench.sql.type.INT)
    param[3][2] = stmt[3]:bind_create(sysbench.sql.type.INT)
    stmt[3]:bind_param(param[3][1], param[3][2])

    -- SQL 4: select scscf_name from imsu where id=?
    stmt[4] = con:prepare([[SELECT scscf_name FROM imsu WHERE id = ?]])
    param[4] = stmt[4]:bind_create(sysbench.sql.type.INT)
    stmt[4]:bind_param(param[4])

    -- SQL 5: SELECT count(a.id) FROM impu_visited_network...
    stmt[5] = con:prepare([[SELECT count(a.id) FROM impu_visited_network a, visited_network b WHERE impu_id = ? AND a.visited_network_id = b.id AND b."identity" = ?]])
    param[5] = {}
    param[5][1] = stmt[5]:bind_create(sysbench.sql.type.INT)
    param[5][2] = stmt[5]:bind_create(sysbench.sql.type.VARCHAR, 100)
    stmt[5]:bind_param(param[5][1], param[5][2])
end

function thread_done()
    for i = 1, 5 do
        if stmt[i] then stmt[i]:close() end
    end
    con:disconnect()
end

-- 按顺序执行5条SQL（使用预加载的真实数据）
function execute_sequence()
    local idx = sysbench.rand.uniform(1, data_count)
    local impi = data.impi[idx]
    local impu = data.impu[idx]
    
    -- SQL 1
    param[1]:set(impi.identity)
    stmt[1]:execute()
    
    -- SQL 2
    param[2]:set(impu.identity)
    stmt[2]:execute()
    
    -- SQL 3
    param[3][1]:set(impi.id)
    param[3][2]:set(impu.id)
    stmt[3]:execute()
    
    -- SQL 4
    param[4]:set(impi.imsu_id)
    stmt[4]:execute()
    
    -- SQL 5
    param[5][1]:set(impu.id)
    param[5][2]:set(impu.identity)
    stmt[5]:execute()
end

function event()
    for i = 1, sysbench.opt.batch_size do
        execute_sequence()
    end
end

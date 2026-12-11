local timer

-- Redirected stdout is fully buffered on Windows. Use the server logger,
-- which explicitly flushes, so CI can observe real callback completion.
local function mark(message)
    tes3mp.LogMessage(1, message)
end

mark("MT_LUA_SCRIPT_LOADED")

function OnServerInit()
    assert(tes3mp.GetAttributeCount() == 8)
    assert(tes3mp.GetSkillCount() == 27)
    local expectedProtocol = 53
    local actualProtocol = tonumber(tes3mp.GetProtocolVersion())
    assert(actualProtocol == expectedProtocol,
        "Protocol mismatch: expected " .. expectedProtocol .. ", got " .. tostring(actualProtocol))
    mark("MT_LUA_INIT_OK")
end

function OnRequestDataFileList()
    tes3mp.AddDataFileRequirement("MT-test.esm", "3421780262")
    mark("MT_DATA_CALLBACK_OK")
end

function OnServerPostInit()
    mark("MT_SERVER_READY")
    timer = tes3mp.CreateTimer("RuntimeStop", 50000)
    tes3mp.StartTimer(timer)
end

function RuntimeStop()
    mark("MT_TIMER_OK")
    tes3mp.StopServer(0)
end

function OnServerExit(isError)
    assert(not isError)
    mark("MT_SERVER_EXIT_OK")
end

function OnServerScriptCrash(message)
    mark("MT_SCRIPT_CRASH " .. tostring(message))
end

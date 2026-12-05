local timer

function OnServerInit()
    assert(tes3mp.GetAttributeCount() == 8)
    assert(tes3mp.GetSkillCount() == 27)
    assert(tonumber(tes3mp.GetProtocolVersion()) == 12)
    print("MT_LUA_INIT_OK")
end

function OnRequestDataFileList()
    print("MT_DATA_CALLBACK_OK")
end

function OnServerPostInit()
    print("MT_SERVER_READY")
    timer = tes3mp.CreateTimer("RuntimeStop", 20000)
    tes3mp.StartTimer(timer)
end

function RuntimeStop()
    print("MT_TIMER_OK")
    tes3mp.StopServer(0)
end

function OnServerExit(isError)
    assert(not isError)
    print("MT_SERVER_EXIT_OK")
end

function OnServerScriptCrash(message)
    print("MT_SCRIPT_CRASH " .. tostring(message))
end

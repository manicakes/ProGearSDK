-- Prints what NG_LOG() writes. `make mame NG_DEBUG=1` runs MAME with this script.

local memory = manager.machine.devices[":maincpu"].spaces["program"]
local line = {}

-- Global, because a tap that is garbage collected stops working
ng_log_tap = memory:install_write_tap(0x0FFFF0, 0x0FFFF1, "ng_log", function(_, data)
    if data == 10 then
        print("log: " .. table.concat(line))
        line = {}
    else
        line[#line + 1] = string.char(data & 0x7F)
    end
end)

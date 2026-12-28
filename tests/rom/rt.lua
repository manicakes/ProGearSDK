-- MAME side of the ROM tests: prints what the cartridge reports, times marked
-- sections, and exits with a result line that run.py reads.
--
-- Ports (see rt.c): 0x0FFFF0 characters, 0x0FFFF2 exit code, 0x0FFFF4 marks,
-- 0x0FFFF6 questions about the YM2610.

local machine = manager.machine
local mem = machine.devices[":maincpu"].spaces["program"]
-- Only there to end a cartridge that hangs: the longest test takes 5900 frames
local max_frames = tonumber(os.getenv("RT_FRAMES") or "12000")
local press = os.getenv("RT_PRESS")      -- "frame:button,..." scripted input
local snap = os.getenv("RT_SNAP")

local CPU_HZ, PIXEL_HZ, LINE_PIXELS, LINES, FIRST_LINE = 12e6, 6e6, 384, 264, 16
local line, frame, failed, finished = "", 0, false, false
local mark_start, mark_end = 0, 0
local watch_tap, watched = nil, nil
local beam_names = {}
expect, expect_frames = nil, nil         -- text that ends the test: it did what it should
taps = {}                                -- global: a collected tap stops firing

local function out(text) print("RT " .. text) end

local function finish(result)
    if finished then return end
    finished = true
    if snap then machine.video:snapshot() end
    out("@result " .. result)
    machine:exit()
end

-- Pixels since the frame began
local screen = machine.screens[":screen"]
local function beam()
    return LINES * LINE_PIXELS - math.floor(screen:time_until_pos(0, 0) * PIXEL_HZ + 0.5)
end

local function command(text)
    local max, label = text:match("^@time (%d+) (.+)$")
    if max then
        local cycles = math.floor((mark_end - mark_start) * CPU_HZ + 0.5)
        max = tonumber(max)
        local over = max > 0 and cycles > max
        out(string.format("  time %-34s %8d cycles %6.1f lines%s", label, cycles, cycles / 768,
            over and string.format("  FAIL limit %d", max) or ""))
        failed = failed or over
        return
    end
    local address = text:match("^@watch (%d+)$")
    if address then
        address = tonumber(address)
        watch_tap = mem:install_write_tap(address, address + 1, "watch", function(_, data)
            if data ~= 0 then watched = beam() end
        end)
        return
    end
    local at, first, tolerance, name = text:match("^@beam (-?%d+) (%d+) (%d+) (.+)$")
    if at then
        local px = watched and watched - ((tonumber(at) + FIRST_LINE) * LINE_PIXELS + tonumber(first))
        local bad = not px or px < 0 or px > tonumber(tolerance)
        -- One line of output is enough for a check that is made in many places
        if bad or not beam_names[name] then
            out(string.format("  beam %-34s line %s + %s%s", name, at,
                px and string.format("%d pixels", px + tonumber(first)) or "(no write)",
                bad and string.format("  FAIL not within %s..%d", first, first + tolerance) or ""))
        end
        beam_names[name] = true
        failed = failed or bad
        watched = nil
        return
    end
    local button = text:match("^@press (%a)$")
    if button then
        press_button(button)
        return
    end
    local mask, on = text:match("^@dip (%d+) (%d)$")
    if mask then
        for _, field in pairs(machine.ioport.ports[":DSW"].fields) do
            if field.mask == tonumber(mask) then
                field.user_value = on == "1" and 0 or field.mask
            end
        end
        return
    end
    local awaited = text:match("^@expect (.+)$")
    if awaited then
        expect = awaited
        return
    end
    out("unknown command: " .. text)
    failed = true
end

taps.char = mem:install_write_tap(0x0FFFF0, 0x0FFFF1, "char", function(_, data)
    if data == 10 then
        local text = line
        line = ""
        if text:sub(1, 1) == "@" then command(text) else out(text) end
        if expect and text:sub(1, 1) ~= "@" and text:find(expect, 1, true) then
            -- The program stops here, and the screen can be looked at a bit later
            expect_frames = 3
        end
        -- The cartridge's own count is lost if the system ROM restarts it
        failed = failed or text:match("^  FAIL") ~= nil
    else
        line = line .. string.char(data & 0x7F)
    end
end)

taps.mark = mem:install_write_tap(0x0FFFF4, 0x0FFFF5, "mark", function(_, data)
    if data == 0 then mark_start = machine.time:as_double()
    else mark_end = machine.time:as_double() end
end)

taps.exit = mem:install_write_tap(0x0FFFF2, 0x0FFFF3, "exit", function(_, data)
    finish((data ~= 0 or failed) and "fail" or "pass")
end)

-- The LSPC loses VRAM accesses that follow each other too fast. MAME does not, so
-- check the limits that SNK gave, in 68000 cycles from one access to the next:
-- data to data 12, data to address 16, address to a read 16.
local vram = { data = -1, address = -1, bad = {}, count = 0 }
local cpu = machine.devices[":maincpu"]
local function vram_gap(since, least, what)
    local cycles = math.floor((machine.time:as_double() - since) * CPU_HZ + 0.5)
    if cycles >= least then return end
    local key = string.format("%s after %d cycles, at least %d are needed, pc=%06X", what, cycles,
        least, cpu.state["CURPC"].value)
    if not vram.bad[key] then
        vram.bad[key] = true
        vram.count = vram.count + 1
        if vram.count <= 10 then out("  VRAM FAIL " .. key) end
    end
    failed = true
end
taps.vram_write = mem:install_write_tap(0x3C0000, 0x3C0003, "vram_write", function(address)
    if address == 0x3C0000 then
        vram_gap(vram.data, 16, "address")
        vram.address = machine.time:as_double()
    else
        vram_gap(vram.data, 12, "data")
        vram.data = machine.time:as_double()
    end
end)
taps.vram_read = mem:install_read_tap(0x3C0002, 0x3C0003, "vram_read", function()
    vram_gap(vram.address, 16, "read")
end)

-- What the Z80 writes to the YM2610: rt_ym() asks for it and finds the answer in
-- work RAM. Banks: 0 port A, 1 port B, 2 ADPCM-A starts per channel.
local ym, ym_address = { [0] = {}, {}, {} }, { [0] = 0, 0 }
taps.ym = machine.devices[":audiocpu"].spaces["io"]:install_write_tap(0, 0xFFFF, "ym", function(port, data)
    port = port & 0xFF
    if port == 4 or port == 6 then
        ym_address[(port - 4) // 2] = data
    elseif port == 5 or port == 7 then
        local bank = (port - 5) // 2
        ym[bank][ym_address[bank]] = data
        if bank == 1 and ym_address[1] == 0 and data < 0x80 then
            for c = 0, 5 do
                if data & (1 << c) ~= 0 then ym[2][c] = (ym[2][c] or 0) + 1 end
            end
        end
    end
end)
taps.ym_ask = mem:install_write_tap(0x0FFFF6, 0x0FFFF7, "ym_ask", function(_, data)
    mem:write_u16(0x10FFE8, ym[data >> 8][data & 0xFF] or 0xFFFF)
end)

local inputs = {}
local buttons = { A = "P1 A", B = "P1 B", C = "P1 C", D = "P1 D",
                  U = "P1 Up", J = "P1 Down", L = "P1 Left", R = "P1 Right",
                  S = "1 Player Start", T = "2 Players Start", N = "Coin 1", M = "Coin 2" }
local function add_input(at, key)
    for _, port in pairs(machine.ioport.ports) do
        if port.fields[buttons[key]] then
            inputs[#inputs + 1] = { at = at, field = port.fields[buttons[key]] }
            return
        end
    end
    error("no input field for " .. key)
end
function press_button(key) add_input(frame + 1, key) end
for at, key in (press or ""):gmatch("(%d+):(%a)") do add_input(tonumber(at), key) end

emu.register_frame_done(function()
    frame = frame + 1
    for _, i in ipairs(inputs) do
        if frame == i.at then i.field:set_value(1)
        elseif frame == i.at + 4 then i.field:clear_value() end
    end
    if expect_frames then
        expect_frames = expect_frames - 1
        if expect_frames == 0 then finish(failed and "fail" or "pass") end
    end
    -- The system ROM leaves a register dump behind when the 68000 faults
    if mem:read_u16(0x10FFF4) == 0xDEAD then
        out(string.format("CRASH pc=%06X address=%06X frame=%d", mem:read_u32(0x10FFE0),
            mem:read_u32(0x10FFF0), frame))
        finish("crash")
    elseif frame >= max_frames then
        finish(not os.getenv("RT_SMOKE") and "timeout" or failed and "fail" or "pass")
    end
end)

local DNS = {["10.0.2.3"] = "127.0.0.1"}
local MODE_IDLE = 1
local MAX_SECONDS = 600
local MAX_MBPS = 12

local map = io.open("ci/SPEEDTST.map"):read("a")

local function symbol(name)
  local address = map:match("%.bss%._" .. name .. "%s+0x(%x+)")
  assert(address, "no " .. name .. " in SPEEDTST.map")
  return tonumber(address, 16)
end

local function text(calc, name, offset, size)
  return calc:memory(symbol(name) + offset, size):match("^[^%z]*")
end

local function log_lines(calc)
  local lines = {}
  for i = 0, calc:memory(symbol("log_count"), 1):byte() - 1 do
    lines[#lines + 1] = text(calc, "log_lines", i * 43, 40)
  end
  return table.concat(lines, "\n")
end

local function mbps(value)
  local whole, hundredths = value:match("^(%d+)%.(%d%d) Mbps$")
  assert(whole, "not a speed: " .. value)
  return tonumber(whole) + tonumber(hundredths) / 100
end

setup(function(calc)
  for name in io.open("ci/files.txt"):lines() do
    calc:send("ci/" .. name)
  end
  calc:launch("INSTALL")
  for _ = 1, 120 do
    calc:run{frames = 30}
    if table.concat(calc:screen_text(), "\n"):find("Successfully installed", 1, true) then
      calc:press("left", "enter")
      return
    end
  end
  error("lwIP-CE installer did not finish")
end)

for _, device in ipairs({"ethernet", "wifi"}) do
  test("speed test over " .. device, function(calc)
    calc:usb_attach(device, {aliases = DNS})
    calc:launch("SPEEDTST")
    for _ = 1, MAX_SECONDS do
      calc:run{frames = cebox.frames_per_second}
      if calc:memory(symbol("mode"), 1):byte() == MODE_IDLE then
        break
      end
    end
    local log = log_lines(calc)
    print(log)

    local status = text(calc, "status_text", 0, 48)
    local ping = text(calc, "results_text", 0, 24)
    local download = text(calc, "results_text", 24, 24)
    local upload = text(calc, "results_text", 48, 24)
    print(device, status, ping, download, upload)

    expect(status):to_be("Done.")
    expect(log):to_contain("test complete")
    expect(text(calc, "server_text", 0, 64)):to_be("CEbox, Runner (CI)")

    local average, jitter = ping:match("^(%d+) ms, jitter (%d+) ms$")
    expect(average ~= nil):to_be(true)
    expect(tonumber(average) < 1000):to_be(true)
    expect(tonumber(jitter) <= 1000):to_be(true)

    for _, speed in ipairs({mbps(download), mbps(upload)}) do
      expect(speed > 0):to_be(true)
      expect(speed <= MAX_MBPS):to_be(true)
    end
  end)
end

-- SPDX-License-Identifier: GPL-3.0-or-later
-- Runs inside the test REAPER: executes numbered Lua files from GATE_DIR and writes their results as JSON.
local dir, n = os.getenv("GATE_DIR"), 1
local function esc(s) return (tostring(s):gsub('[%c\\"]', function(c) return string.format("\\u%04x", c:byte()) end)) end
local function enc(v)
  local t = type(v)
  if t == "table" then
    local o = {}
    if #v > 0 or next(v) == nil then for i = 1, #v do o[i] = enc(v[i]) end return "[" .. table.concat(o, ",") .. "]" end
    for k, x in pairs(v) do o[#o + 1] = '"' .. esc(k) .. '":' .. enc(x) end
    return "{" .. table.concat(o, ",") .. "}"
  elseif t == "string" then return '"' .. esc(v) .. '"'
  elseif t == "number" then return (v ~= v or v == math.huge or v == -math.huge) and "null" or string.format("%.17g", v)
  elseif t == "boolean" then return tostring(v) end
  return "null"
end
local function tick()
  local f = io.open(dir .. "/" .. n .. ".lua", "r")
  if f then
    local code = f:read("a") f:close()
    local fn, err = load(code, "step" .. n)
    local ok, res = false, err
    if fn then ok, res = pcall(fn) end
    local o = assert(io.open(dir .. "/" .. n .. ".tmp", "w")) o:write(enc({ok = ok, res = res})) o:close()
    os.rename(dir .. "/" .. n .. ".tmp", dir .. "/" .. n .. ".json")
    n = n + 1
  end
  reaper.defer(tick)
end
tick()

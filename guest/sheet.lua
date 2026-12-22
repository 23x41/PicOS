#!/usr/bin/lua
-- sheet [FILE.csv]: a small spreadsheet. A cell holds text, a number, or a formula
-- such as =A1*2 or =sum(B2:B9). Files are plain CSV, formulas included.
local path = arg[1] or "/mnt/table.csv"
local cells, values = {}, {}        -- cells["B7"] = what was typed; values = worked out so far
local col, row, left, top = 1, 1, 1, 1
local changed, note = false, nil
local WIDTH, COLS, ROWS = 11, 702, 9999
local screen_w, screen_h = 80, 25

local function letters(c)
    local s = ""
    while c > 0 do
        s = string.char(65 + (c - 1) % 26) .. s
        c = (c - 1) // 26
    end
    return s
end

local function number_of(name)
    local c = 0
    for ch in name:upper():gmatch(".") do c = c * 26 + ch:byte() - 64 end
    return c
end

---- Working out formulas: a small parser, so a file from elsewhere can never run code ----

local evaluate

local function value(name)
    local v = values[name]
    if v == nil then
        values[name] = { err = "loop" } -- in case it leads back here
        v = evaluate(cells[name] or "")
        values[name] = v
    end
    if type(v) == "table" then error(v.err, 0) end
    return v
end

local function numbers(list)
    local out = {}
    for _, v in ipairs(list) do if type(v) == "number" then out[#out + 1] = v end end
    return out
end

local function total(list)
    local sum = 0
    for _, v in ipairs(numbers(list)) do sum = sum + v end
    return sum
end

local functions = {
    sum = total,
    count = function(list) return #numbers(list) end,
    average = function(list) return total(list) / #numbers(list) end,
    min = function(list) return math.min(table.unpack(numbers(list))) end,
    max = function(list) return math.max(table.unpack(numbers(list))) end,
    round = function(list) local p = 10 ^ (list[2] or 0) return math.floor(list[1] * p + 0.5) / p end,
    sqrt = function(list) return math.sqrt(list[1]) end,
    abs = function(list) return math.abs(list[1]) end,
    ["if"] = function(list) if list[1] ~= 0 and list[1] ~= "" then return list[2] end return list[3] or 0 end,
}

local function formula(text)
    local at, depth = 1, 0
    local expression

    local function take(pattern)
        local _, stop, found = text:find("^%s*(" .. pattern .. ")", at)
        if stop then at = stop + 1 return found end
    end
    local function number(v)
        if v == "" then return 0 end
        return tonumber(v) or error("not a number", 0)
    end

    local function arguments()
        local list = {}
        if take("%)") then return list end
        repeat
            local from, to = text:match("^%s*(%a+%d+)%s*:%s*(%a+%d+)", at)
            if from then
                take("%a+%d+%s*:%s*%a+%d+")
                local c1, r1 = from:match("(%a+)(%d+)")
                local c2, r2 = to:match("(%a+)(%d+)")
                c1, c2, r1, r2 = number_of(c1), number_of(c2), tonumber(r1), tonumber(r2)
                if math.abs(c2 - c1) * math.abs(r2 - r1) > 100000 then error("too large", 0) end
                for r = math.min(r1, r2), math.max(r1, r2) do
                    for c = math.min(c1, c2), math.max(c1, c2) do list[#list + 1] = value(letters(c) .. r) end
                end
            else
                list[#list + 1] = expression()
            end
        until not take("[,;]")
        if not take("%)") then error("a ) is missing", 0) end
        return list
    end

    local function atom()
        depth = depth + 1
        if depth > 100 then error("too deep", 0) end
        local result
        if take("%-") then result = -number(atom())
        elseif take("%(") then
            result = expression()
            if not take("%)") then error("a ) is missing", 0) end
        else
            local found = take("%d+%.?%d*") or take("%.%d+")
            if found then result = tonumber(found)
            else
                found = take('"[^"]*"')
                if found then result = found:sub(2, -2)
                else
                    found = take("%a+%d+")
                    if found then result = value(found:upper())
                    else
                        found = take("%a+")
                        local run = found and functions[found:lower()]
                        if not run or not take("%(") then error("what is " .. (found or "that") .. "?", 0) end
                        result = run(arguments())
                    end
                end
            end
        end
        depth = depth - 1
        if take("%^") then result = number(result) ^ number(atom()) end
        return result
    end
    local function product()
        local a = atom()
        while true do
            local op = take("[*/]")
            if not op then return a end
            local b = number(atom())
            if op == "/" and b == 0 then error("divided by 0", 0) end
            a = op == "*" and number(a) * b or number(a) / b
        end
    end
    local function plus()
        local a = product()
        while true do
            local op = take("[-+&]")
            if not op then return a end
            local b = product()
            if op == "&" then a = tostring(a) .. tostring(b)
            elseif op == "+" then a = number(a) + number(b)
            else a = number(a) - number(b) end
        end
    end
    function expression()
        local a = plus()
        local op = take("<=") or take(">=") or take("<>") or take("[<>=]")
        if not op then return a end
        local b, yes = plus(), nil
        if op == "=" then yes = a == b
        elseif op == "<>" then yes = a ~= b
        else
            a, b = number(a), number(b)
            yes = op == "<" and a < b or op == ">" and a > b or op == "<=" and a <= b or op == ">=" and a >= b
        end
        return yes and 1 or 0
    end

    local result = expression()
    if text:find("%S", at) then error("what is " .. text:sub(at, at + 5) .. "?", 0) end
    return result
end

function evaluate(text)
    if text:sub(1, 1) ~= "=" then return tonumber(text) or text end
    local ok, result = pcall(formula, text:sub(2))
    if ok and result == nil then ok, result = false, "nothing there" end
    if ok and (result ~= result or result == math.huge or result == -math.huge) then ok, result = false, "no result" end
    if ok then return result end
    return { err = tostring(result) }
end

local function shown(name)
    local v = values[name]
    if v == nil then
        local ok, result = pcall(value, name)
        v = ok and result or { err = result }
    end
    if type(v) == "table" then return "!" .. v.err, true end
    if type(v) == "number" then
        if v == math.floor(v) and math.abs(v) < 1e9 then return ("%d"):format(v), true end
        return ("%.10g"):format(tonumber(("%.6g"):format(v))), true
    end
    return v, false
end

---- Files ----

local function load_file()
    local f = io.open(path, "rb")
    if not f then return end
    local text = f:read("a"):gsub("\r\n?", "\n")
    f:close()
    local at, c, r = 1, 1, 1
    while at <= #text do
        local cell = ""
        if text:sub(at, at) == '"' then
            at = at + 1
            while at <= #text do
                local stop = text:find('"', at, true) or #text + 1
                cell = cell .. text:sub(at, stop - 1)
                at = stop + 1
                if text:sub(at, at) ~= '"' then break end
                cell = cell .. '"'
                at = at + 1
            end
        end
        local stop = text:find("[,\n]", at) or #text + 1
        cell = (cell .. text:sub(at, stop - 1)):gsub("%c", " ")
        if cell ~= "" and c <= COLS and r <= ROWS then cells[letters(c) .. r] = cell end
        if text:sub(stop, stop) == "," then c = c + 1 else c, r = 1, r + 1 end
        at = stop + 1
    end
end

local function save_file()
    local last_c, last_r = 0, 0
    for name in pairs(cells) do
        local c, r = name:match("(%a+)(%d+)")
        last_c, last_r = math.max(last_c, number_of(c)), math.max(last_r, tonumber(r))
    end
    local f, why = io.open(path .. ".new", "wb")
    if not f then return nil, why end
    for r = 1, last_r do
        local line = {}
        for c = 1, last_c do
            local text = cells[letters(c) .. r] or ""
            line[c] = text:find('[,"]') and '"' .. text:gsub('"', '""') .. '"' or text
        end
        f:write(table.concat(line, ","):gsub(",+$", ""), "\n")
    end
    local ok
    ok, why = f:close()
    if ok then ok, why = os.rename(path .. ".new", path) end
    if ok then changed = false end
    return ok, why
end

---- The screen ----

local function draw(typed)
    local across, down = (screen_w - 5) // WIDTH, screen_h - 4
    if col < left then left = col elseif col >= left + across then left = col - across + 1 end
    if row < top then top = row elseif row >= top + down then top = row - down + 1 end
    local here = letters(col) .. row
    io.write("\27[H\27[0;30;46m", (" %s%s"):format(path, changed and " *" or ""):sub(1, screen_w - 1), "\27[K\27[0m\r\n")
    io.write(("\27[1m%s\27[0m "):format(here), typed and typed:sub(-(screen_w - 12)) .. "\27[7m \27[0m" or (cells[here] or ""):sub(1, screen_w - 12), "\27[K\r\n\27[90m     ")
    for c = left, left + across - 1 do io.write(("%" .. WIDTH .. "s"):format(letters(c) .. "    ")) end
    io.write("\27[0m\27[K\r\n")
    for r = top, top + down - 1 do
        io.write(("\27[90m%4d \27[0m"):format(r))
        for c = left, left + across - 1 do
            local text, right = shown(letters(c) .. r)
            text = text:sub(1, WIDTH - 1)
            text = right and (" "):rep(WIDTH - 1 - #text) .. text .. " " or text .. (" "):rep(WIDTH - #text)
            if text:find("^%s*!") then text = "\27[31m" .. text .. "\27[0m" end
            io.write(c == col and r == row and "\27[7m" .. text .. "\27[0m" or text)
        end
        io.write("\27[K\r\n")
    end
    io.write("\27[90m", note or "Type to fill a cell. = starts a formula: =A1*2, =sum(A1:A9)  Ctrl+S saves, Esc leaves", "\27[0m\27[K")
    io.flush()
end

local function key()
    local c = io.read(1)
    if c ~= "\27" then return c end
    -- Esc alone, or the start of an arrow key? The rest of one follows at once.
    os.execute("stty min 0 time 1")
    local rest = io.read(1)
    if rest == "[" then
        repeat
            local more = io.read(1)
            rest = rest .. (more or "")
        until not more or more:match("[%a~]")
    end
    os.execute("stty min 1 time 0")
    return ({ ["[A"] = "up", ["[B"] = "down", ["[C"] = "right", ["[D"] = "left", ["[3~"] = "delete", ["[5~"] = "pageup", ["[6~"] = "pagedown",
              ["[H"] = "home", ["[1~"] = "home" })[rest] or "esc"
end

local function move(k)
    if k == "up" then row = math.max(1, row - 1)
    elseif k == "down" then row = math.min(ROWS, row + 1)
    elseif k == "right" or k == "\t" then col = math.min(COLS, col + 1)
    elseif k == "left" then col = math.max(1, col - 1)
    elseif k == "pageup" then row = math.max(1, row - screen_h + 4)
    elseif k == "pagedown" then row = math.min(ROWS, row + screen_h - 4)
    elseif k == "home" then col, row = 1, 1
    else return false end
    return true
end

local function put(text)
    cells[letters(col) .. row] = text ~= "" and text or nil
    values = {}
    changed = true
end

local function edit(typed)
    while true do
        draw(typed)
        local k = key()
        if k == "\r" or k == "\n" then put(typed) move("down") return
        elseif k == "up" or k == "down" or k == "\t" then put(typed) move(k) return
        elseif k == "esc" or k == nil then return
        elseif k == "\127" or k == "\8" then typed = typed:sub(1, -2)
        elseif #k == 1 and k >= " " then typed = typed .. k end
    end
end

local function main()
    while true do
        draw()
        local k = key()
        note = nil
        if k == nil then return
        elseif move(k) then -- done
        elseif k == "\r" or k == "\n" then edit(cells[letters(col) .. row] or "")
        elseif k == "delete" or k == "\127" or k == "\8" then put("")
        elseif k == "\19" then
            local ok, why = save_file()
            note = ok and "Saved." or "Could not save: " .. tostring(why)
        elseif k == "esc" or k == "\3" or k == "\24" then
            if not changed then return end
            note = "Keep the changes? Y keeps them, N drops them, any other key goes on."
            draw()
            local answer = (key() or "n"):lower()
            note = nil
            if answer == "n" then return end
            if answer == "y" then
                local ok, why = save_file()
                if ok then return end
                note = "Could not save: " .. tostring(why)
            end
        elseif #k == 1 and k >= " " then edit(k) end
    end
end

load_file()
if arg[2] == "--print" then -- for scripts and tests: the results as CSV
    local r = 1
    for line in (function() local n = 0 for name in pairs(cells) do n = math.max(n, tonumber(name:match("%d+"))) end
        return function() if r <= n then r = r + 1 return r - 1 end end end)() do
        local out = {}
        for c = 1, 26 do out[c] = shown(letters(c) .. line) end
        print((table.concat(out, ","):gsub(",+$", "")))
    end
    return
end
local size = io.popen("stty size")
local h, w = (size:read("a") or ""):match("(%d+) (%d+)")
size:close()
if tonumber(h or 0) > 5 then screen_h, screen_w = tonumber(h), tonumber(w) end
io.stdout:setvbuf("full")
io.stdin:setvbuf("no")
os.execute("stty raw -echo")
io.write("\27[?25l\27[2J")
local ok, why = xpcall(main, debug.traceback)
os.execute("stty sane")
io.write("\27[0m\27[?25h\27[2J\27[H")
if not ok then io.stderr:write(why, "\n") os.exit(1) end

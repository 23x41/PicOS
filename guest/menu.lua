#!/usr/bin/lua
-- The PicOS menu. Arrow keys or letters, Enter to choose, q for the shell.
-- Programs only show up when they are installed. "menu --list" prints them for the desktop.
local function has(program)
    for dir in ("/usr/bin:/bin:/usr/sbin:/sbin"):gmatch("[^:]+") do
        local f = io.open(dir .. "/" .. program)
        if f then f:close() return true end
    end
end

-- { title, { label, command, what it needs, pause afterwards } ... }
local pages = dofile("/usr/share/picos/menu.conf")

if arg[1] == "--list" then
    for _, page in ipairs(pages) do
        for _, item in ipairs(page[2]) do
            if not item[3] or has(item[3]) then
                print(table.concat({ page[1], item[1], item[2], (item.full and "f" or "") .. (item[4] and "w" or ""),
                    table.concat(item.files or {}, ","), table.concat(item.folders or {}, ",") }, "\t"))
            end
        end
    end
    return
end

local function draw(title, items, chosen)
    io.write("\27[0m\27[2J\27[H\27[?25l\n  \27[1;36m", title, "\27[0m\n\n")
    for i, item in ipairs(items) do
        io.write("  ", i == chosen and "\27[30;46m" or "", ("  %-34s"):format(item[1]), "\27[0m\n")
    end
    io.write("\n  \27[90mArrows move, Enter chooses, ", title == "PicOS menu" and "q opens the shell" or "q goes back", "\27[0m\n")
end

local function key()
    local c = io.read(1)
    if c ~= "\27" then return c end
    if io.read(1) ~= "[" then return "q" end
    return ({ A = "up", B = "down", C = "\r", D = "q" })[io.read(1)]
end

-- "opost" keeps each new line starting at the left edge, which "raw" would turn off.
local function raw(on) os.execute(on and "stty raw opost -echo" or "stty sane") end

local function run(item)
    raw(false)
    io.write("\27[?25h\27[2J\27[H")
    io.flush()
    os.execute(item[2])
    if item[4] then
        io.write("\n\27[90mPress Enter to go back.\27[0m")
        io.flush()
        io.read("l")
    end
    raw(true)
end

-- The files a menu line offers, as lines of their own.
local function choices(item)
    local found = {}
    for _, folder in ipairs(item.folders) do
        local list = io.popen("ls '" .. folder .. "' 2>/dev/null")
        for name in list:lines() do
            for _, ending in ipairs(item.files) do
                if name:lower():match("%." .. ending .. "$") then
                    local quoted = "'" .. (folder .. "/" .. name):gsub("'", "'\\''") .. "'"
                    found[#found + 1] = { name:gsub("%c", "?"):sub(1, 34), item[2] .. " " .. quoted, nil, item[4] }
                end
            end
        end
        list:close()
    end
    return found
end

local function show(title, items)
    local chosen = 1
    if #items == 0 then
        draw(title, { { "Nothing here yet" } })
        io.write("\n  Drop a file on the page, or put one in /mnt.\n")
        io.flush()
        key()
        return
    end
    while true do
        draw(title, items, chosen)
        io.flush()
        local k = key()
        if k == "up" then chosen = (chosen - 2) % #items + 1
        elseif k == "down" then chosen = chosen % #items + 1
        elseif k == "q" or k == nil then return
        elseif k == "\r" or k == "\n" then
            local item = items[chosen]
            if item.shell then return
            elseif item.items then show(item[1], item.items)
            elseif item.files then show(item[1], choices(item))
            else run(item) end
        end
    end
end

local top = {}
for _, page in ipairs(pages) do
    local items = {}
    for _, item in ipairs(page[2]) do
        if not item[3] or has(item[3]) then items[#items + 1] = item end
    end
    if #items > 0 then top[#top + 1] = { page[1], items = items } end
end
if has("desktop") then top[#top + 1] = { "Desktop", "desktop" } end
top[#top + 1] = { "Shell", shell = true }

io.stdout:setvbuf("full")
raw(true)
pcall(show, "PicOS menu", top)
raw(false)
io.write("\27[0m\27[?25h\27[2J\27[H")

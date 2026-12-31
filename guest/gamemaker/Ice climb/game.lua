-- Ice climb: jump to the flag, and take the stars along.
-- Look for: levels made of letters, gravity, and how not to walk through walls.
-- Make a level of your own: 20 letters wide and 12 lines high.
--   = snow   # ice   v icicles   T tree   * star   F flag   P where you start

levels = {
  {
    "                    ",
    "            *       ",
    "            F       ",
    "       #######      ",
    "  *                 ",
    " ####               ",
    "        *           ",
    "       ####         ",
    "              *     ",
    "             ####   ",
    " P       T        T ",
    "=====  =====  ======",
  },
  {
    "                    ",
    " F        *         ",
    "####                ",
    "      ######        ",
    "      vv         *  ",
    "              ##### ",
    "  *                 ",
    " ###   ##   ##      ",
    "                    ",
    "    ##          #   ",
    " P     T   *T   #T  ",
    "=======  ====  =====",
  },
  {
    " F     v   v       *",
    "###  #   #   #   ## ",
    "     v   v   v      ",
    "                ### ",
    "   *                ",
    "  ###       ##      ",
    "                    ",
    "       ###          ",
    "                 *  ",
    "            ##      ",
    "P             T     ",
    "====  ==  ==  ===  =",
  },
}

SOLID = { ["="] = 10, ["#"] = 9 }                             -- letter, and its sprite
LOOKS = { ["="] = 10, ["#"] = 9, v = 15, T = 11, F = 14, ["*"] = 13 }
TOP = 8

function open_level(number)
  level = number
  map = {}
  for row, line in ipairs(levels[number]) do
    map[row] = {}
    for column = 1, #line do
      local letter = line:sub(column, column)
      if letter == "P" then home = { x = (column - 1) * 16, y = (row - 1) * 16 + TOP } end
      map[row][column] = letter
    end
  end
  go_home()
end

function go_home()
  penguin = { x = home.x, y = home.y, falling = 0, ground = false }
end

function start()
  stars = 0
  falls = 0
  done = false
  open_level(1)
  music()
end

-- The letter at a place on the screen, and its row and column
function at(x, y)
  local row, column = (y - TOP) // 16 + 1, x // 16 + 1
  local line = map[row]
  return line and line[column] or " ", row, column
end

-- The penguin is a bit smaller than its picture: 10 wide and 15 high.
function blocked(x, y)
  for _, dx in ipairs({ 3, 12 }) do
    for _, dy in ipairs({ 1, 8, 15.9 }) do
      if SOLID[at(x + dx, y + dy)] then return true end
    end
  end
  return x < -3 or x > WIDTH - 13
end

function update(time)
  if done then
    if pressed("enter") then start() end
    return
  end

  -- To the side, unless there is a wall
  local step = 0
  if key("left") then step = -100 * time; penguin.flip = true end
  if key("right") then step = 100 * time; penguin.flip = false end
  if not blocked(penguin.x + step, penguin.y) then penguin.x = penguin.x + step end

  -- Down, faster and faster, until there is ground
  if penguin.ground and (pressed("space") or pressed("up")) then
    penguin.falling = -215
    beep(300, 0.12, 600, "soft")
  end
  penguin.falling = math.min(penguin.falling + 520 * time, 300)
  local fall = penguin.falling * time
  penguin.ground = false
  if not blocked(penguin.x, penguin.y + fall) then
    penguin.y = penguin.y + fall
  else
    if fall > 0 then
      penguin.ground = true
      penguin.y = (penguin.y + fall - TOP) // 16 * 16 + TOP
    end
    penguin.falling = 0
  end

  local letter, row, column = at(penguin.x + 8, penguin.y + 8)
  if letter == "*" then
    map[row][column] = " "
    stars = stars + 1
    beep(880, 0.15, 1320)
  elseif letter == "F" then
    beep(520, 0.4, 1040)
    if level < #levels then open_level(level + 1)
    else done = true; music(false); best(stars) end
  elseif letter == "v" or penguin.y > HEIGHT then
    falls = falls + 1
    beep(200, 0.3, 70)
    go_home()
  end
end

function draw()
  clear(colour(20, 40, 90))
  sprite(16, 30, 24, false, 2)
  sprite(16, 200, 60)
  for row, line in ipairs(map) do
    for column, letter in ipairs(line) do
      if LOOKS[letter] then sprite(LOOKS[letter], (column - 1) * 16, (row - 1) * 16 + TOP) end
    end
  end
  local walking = (key("left") or key("right")) and penguin.x // 8 % 2 == 0
  sprite(not penguin.ground and 3 or walking and 2 or 1, penguin.x, penguin.y, penguin.flip)
  small("Level " .. level .. "   Stars " .. stars .. "   Falls " .. falls, 4, 1, white)
  if done then
    box(50, 56, 220, 80, navy)
    big(62, "The top!", yellow)
    middle(98, stars .. " stars, best: " .. best(), white)
    middle(116, "Enter climbs again", grey)
  end
end

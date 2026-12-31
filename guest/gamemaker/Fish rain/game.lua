-- Fish rain: catch the fish, and mind the rocks.
-- Look for: a list of things that fall, and hearts that run out.

function start()
  penguin = { x = 152, y = 168 }
  falling = {}       -- everything that is in the air
  wait = 0           -- seconds until the next one
  score = 0
  hearts = 3
  playing = true
  music()
end

function drop()
  local thing = { x = random(0, WIDTH - 16), y = -16, speed = random(50, 80) + score }
  local dice = random(1, 10)
  if dice <= 6 then thing.kind = 4        -- a fish
  elseif dice <= 7 then thing.kind = 5    -- a gold one
  else thing.kind = 6 end                 -- a rock
  table.insert(falling, thing)
end

function hurt()
  hearts = hearts - 1
  beep(200, 0.4, 60, "noise")
  if hearts == 0 then
    playing = false
    music(false)
    best(score)
  end
end

function update(time)
  if not playing then
    if pressed("enter") or pressed("space") then start() end
    return
  end

  if key("left") then penguin.x = penguin.x - 150 * time; penguin.flip = true end
  if key("right") then penguin.x = penguin.x + 150 * time; penguin.flip = false end
  penguin.x = math.max(0, math.min(WIDTH - 16, penguin.x))

  wait = wait - time
  if wait < 0 then
    drop()
    wait = math.max(0.3, 1 - score / 60)
  end

  -- From the last to the first, because some are taken out on the way.
  for i = #falling, 1, -1 do
    local thing = falling[i]
    thing.y = thing.y + thing.speed * time
    if touching(thing, penguin) then
      table.remove(falling, i)
      if thing.kind == 6 then hurt()
      elseif thing.kind == 5 then score = score + 5; beep(660, 0.2, 1320)
      else score = score + 1; beep(440, 0.1, 660) end
    elseif thing.y > HEIGHT then
      table.remove(falling, i)
    end
  end
end

function draw()
  clear(sky)
  sprite(16, 40, 30)
  sprite(16, 220, 50, false, 2)
  for x = 0, WIDTH, 16 do sprite(10, x, 184) end
  for _, thing in ipairs(falling) do sprite(thing.kind, thing.x, thing.y) end

  local walking = key("left") or key("right")
  sprite(walking and penguin.x // 8 % 2 == 0 and 2 or 1, penguin.x, penguin.y, penguin.flip)

  write("Fish " .. score, 8, 2, white)
  for i = 1, hearts do sprite(12, WIDTH - 18 * i, 2) end

  if not playing then
    box(60, 60, 200, 76, navy)
    big(66, "The end", yellow)
    middle(100, "Best: " .. best(), white)
    middle(116, "Enter plays again", grey)
  end
end

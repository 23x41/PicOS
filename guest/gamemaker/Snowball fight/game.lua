-- Snowball fight: keep the bears away from the fish.
-- Look for: two lists that meet, waves that get harder, and snow that is only for looks.

function start()
  penguin = { x = 20, y = 100 }
  balls = {}
  bears = {}
  score = 0
  wave = 0
  fish = 5
  over = false
end

function new_wave()
  wave = wave + 1
  for i = 1, wave + 2 do
    table.insert(bears, { x = WIDTH + i * 40, y = random(24, HEIGHT - 20), speed = 18 + wave * 3, hits = 0 })
  end
  beep(330, 0.3, 660, "soft")
end

snow = {}
for i = 1, 60 do snow[i] = { x = random(0, WIDTH), y = random(0, HEIGHT), speed = random(10, 40) } end

function update(time)
  for _, flake in ipairs(snow) do
    flake.y = (flake.y + flake.speed * time) % HEIGHT
    flake.x = (flake.x - 8 * time) % WIDTH
  end

  if over then
    if pressed("enter") then start() end
    return
  end

  if key("up") then penguin.y = math.max(18, penguin.y - 110 * time) end
  if key("down") then penguin.y = math.min(HEIGHT - 16, penguin.y + 110 * time) end
  if (pressed("space") or pressed("ctrl")) and #balls < 4 then
    table.insert(balls, { x = penguin.x + 14, y = penguin.y, w = 12, h = 12 })
    beep(500, 0.08, 900, "soft")
  end

  if #bears == 0 then new_wave() end

  for i = #balls, 1, -1 do
    local ball = balls[i]
    ball.x = ball.x + 220 * time
    if ball.x > WIDTH then table.remove(balls, i) end
  end

  for i = #bears, 1, -1 do
    local bear = bears[i]
    bear.x = bear.x - bear.speed * time
    for j = #balls, 1, -1 do
      if touching(bear, balls[j]) then
        table.remove(balls, j)
        bear.hits = bear.hits + 1
        bear.x = bear.x + 12
        beep(150, 0.15, 80, "noise")
      end
    end
    if bear.hits == 2 then
      table.remove(bears, i)
      score = score + 10
    elseif bear.x < 0 then
      table.remove(bears, i)
      fish = fish - 1
      beep(220, 0.5, 70)
      if fish == 0 then over = true; best(score) end
    end
  end
end

function draw()
  clear(navy)
  for _, flake in ipairs(snow) do dot(flake.x, flake.y, flake.speed > 25 and white or grey) end
  for y = 24, HEIGHT - 24, 40 do sprite(11, 296, y) end
  for i = 1, fish do sprite(4, 0, 10 + i * 30) end
  sprite(#balls > 0 and 3 or 1, penguin.x, penguin.y)
  for _, ball in ipairs(balls) do sprite(7, ball.x - 2, ball.y - 2) end
  for _, bear in ipairs(bears) do sprite(8, bear.x, bear.y, bear.x // 6 % 2 == 0) end
  write("Score " .. score, 8, 0, white)
  write("Wave " .. wave, 240, 0, yellow)
  if over then
    box(60, 60, 200, 76, dark)
    big(66, "All gone!", yellow)
    middle(100, "Best: " .. best(), white)
    middle(116, "Enter plays again", grey)
  end
end

start()

-- My game
-- F5 plays it, and Esc comes back here. F1 explains all the words.

penguin = { x = 150, y = 150 }
fish = { x = 80, y = 60 }
score = 0

-- This happens 50 times a second. "time" is how long the last one took.
function update(time)
  if key("left") then penguin.x = penguin.x - 100 * time end
  if key("right") then penguin.x = penguin.x + 100 * time end
  if key("up") then penguin.y = penguin.y - 100 * time end
  if key("down") then penguin.y = penguin.y + 100 * time end

  if touching(penguin, fish) then
    score = score + 1
    beep(440, 0.1, 880)
    fish.x = random(0, WIDTH - 16)
    fish.y = random(20, HEIGHT - 16)
  end
end

-- After that, this draws the whole picture again.
function draw()
  clear(navy)
  sprite(4, fish.x, fish.y)
  sprite(1, penguin.x, penguin.y)
  write("Fish: " .. score, 8, 2, white)
end

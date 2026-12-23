-- Keeps the camera on the entity named `target`, easing towards it, and stops at the edges of the
-- `bounds` tilemap so the view never shows the empty void beyond the maze (a camera confiner).
local Follow = {}
Follow.target = "Hero"
Follow.bounds = "Walls"
Follow.sharpness = 8
Follow.half_height = 4.5 -- half the camera's ortho_height
Follow.aspect = 16 / 9

-- World-space rectangle covered by the tilemap's painted tiles, or nil.
local function tile_rect(map)
    local x0, y0, x1, y1 = map:tile_bounds()
    if not x0 then return nil end
    local a, b = map:tile_to_world(x0, y0), map:tile_to_world(x1, y1)
    local c = map:tile_to_world(x0 + 1, y0 + 1)
    local hx, hy = math.abs(c.x - a.x) * 0.5, math.abs(c.y - a.y) * 0.5
    return math.min(a.x, b.x) - hx, math.min(a.y, b.y) - hy, math.max(a.x, b.x) + hx, math.max(a.y, b.y) + hy
end

-- Clamps v so [v - half, v + half] stays inside [lo, hi]; centres when the range is smaller.
local function confine(v, half, lo, hi)
    if hi - lo <= half * 2 then return (lo + hi) * 0.5 end
    return math.clamp(v, lo + half, hi - half)
end

function Follow:update(dt)
    local t = scene.find(self.target)
    if not t then return end
    local p, goal = self.entity.position, t.position
    local gx, gy = goal.x, goal.y
    local map = self.bounds ~= "" and scene.find(self.bounds)
    if map then
        local x0, y0, x1, y1 = tile_rect(map)
        if x0 then
            gx = confine(gx, self.half_height * self.aspect, x0, x1)
            gy = confine(gy, self.half_height, y0, y1)
        end
    end
    local k = 1 - math.exp(-self.sharpness * dt)
    self.entity.position = vector.create(p.x + (gx - p.x) * k, p.y + (gy - p.y) * k, p.z)
end

return Follow

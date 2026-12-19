-- Drifts this object slowly to the left and wraps it back to where it started,
-- so the sky never stands still. Fields at the top show up in the Inspector.
local Drift = {}
Drift.speed = 0.6 -- metres per second
Drift.span = 40   -- how far it travels before it wraps round

function Drift:start()
    self.home = self.entity.position
end

function Drift:update(dt)
    local p = self.entity.position - vector.create(self.speed * dt, 0, 0)
    if p.x < self.home.x - self.span then
        p = vector.create(self.home.x, p.y, p.z)
    end
    self.entity.position = p
end

return Drift

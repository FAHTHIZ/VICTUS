-- Hello Vix: plays the mascot through assets/anim/vix.vanim. The controller loops Idle (the
-- Idle_Hover clip); this script fires its "wave" and "celebrate" triggers, and the controller
-- plays the one-shot and returns to Idle by itself when the clip ends.
-- With `autoplay` on (scenes/autoplay.vscene) Vix waves and celebrates in turn every few seconds.
local Vix = {}
Vix.autoplay = false
Vix.autoplay_every = 3.5 -- seconds between autoplay gestures
Vix.status = "Status Text"

function Vix:start()
    self.waves = 0
    self.celebrations = 0
    self.state = nil
    self.clock = 0
    self.next_gesture = 1
    self.gestures = 0
end

function Vix:gesture(name)
    self.entity:anim_trigger(name)
end

function Vix:update(dt)
    if input.action_pressed("wave") then self:gesture("wave") end
    if input.action_pressed("celebrate") then self:gesture("celebrate") end

    if self.autoplay then
        self.clock += dt
        if self.clock >= self.next_gesture then
            self:gesture(if self.gestures % 2 == 0 then "wave" else "celebrate")
            self.gestures += 1
            self.next_gesture += self.autoplay_every
        end
    end

    -- Count the gestures the controller actually played, by watching its state change.
    local state = self.entity:anim_state()
    if state ~= self.state then
        if state == "Wave" then self.waves += 1 end
        if state == "Celebrate" then self.celebrations += 1 end
        self.state = state
    end

    local t = scene.find(self.status)
    if t then
        t:set_text(string.format("Vix: %s    Waves %d    Celebrations %d", tostring(state or "-"), self.waves,
            self.celebrations))
    end
end

return Vix

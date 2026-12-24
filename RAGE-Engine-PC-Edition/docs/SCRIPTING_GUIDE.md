# RAGE Engine Lua scripting

RAGE uses **Lua 5.4** for gameplay behaviours. A script is a normal text file stored in the project under **Assets/Scripts/**. Attach it to an entity with the **Script Component** in the Inspector. The editor can create a starter behaviour, open an assigned file, save/reload it, and reload changed files while the project simulation is running.

## Lifecycle

```lua
function on_create()
    rage.log("Player behaviour ready")
end

function on_update(dt)
    -- dt is the frame delta in seconds.
end

function on_destroy()
    rage.log("Player behaviour stopped")
end
```

Callbacks are optional. on_update(dt) runs once per simulation update. Use the supplied dt instead of assuming a fixed frame rate.

## Input

```lua
if rage.input.key_down(rage.input.KEY_W) then
    rage.entity.translate(0, 0, -4.0 * dt)
end

if rage.input.key_pressed(rage.input.KEY_SPACE) then
    rage.log("Jump pressed")
end

local mouseX, mouseY = rage.input.mouse_position()
```

Available keyboard constants include KEY_W/A/S/D, KEY_Q/E, KEY_SPACE, KEY_ESCAPE, KEY_ENTER, KEY_TAB, KEY_LEFT_SHIFT, KEY_LEFT_CONTROL, and the arrow keys. Use key_down, key_pressed, and key_released. Mouse queries include mouse_down, mouse_pressed, mouse_released, and mouse_position. Gamepad functions include gamepad_connected, gamepad_button_down(button), and gamepad_axis(axis).

Key and button values use GLFW integer constants. Input queries return false (or zero for positions/axes) when no input snapshot is available.

## Entities and scenes

```lua
local x, y, z = rage.entity.get_position()
rage.entity.set_position(x, y + 1, z)
rage.entity.translate(0, 0, -2 * dt)

local pickupId = rage.scene.create_entity("Pickup")
local foundId = rage.scene.find_by_name("Pickup")
if foundId then
    rage.scene.destroy_entity(foundId)
end
```

The entity API also exposes get_id, get_name, set_name, rotation and scale getters/setters, visibility, velocity and impulse helpers. Rigidbody functions require a Rigidbody component. Scene lookup returns an entity ID or nil; creation makes an Empty entity.

## Time and math

- rage.delta_time() and rage.time.delta_time(): frame delta in seconds.
- rage.time.elapsed_seconds(): time elapsed by this behaviour since it was loaded.
- rage.time.frame_index(): update count since the behaviour was loaded.
- rage.math.clamp(value, min, max) and rage.math.lerp(a, b, t).

## Logging and diagnostics

Use rage.log(message) or rage.log("WARN", message). Messages and runtime errors are shown in **Window → Script Console**. The console retains the most recent 500 entries. Errors disable that behaviour until it is reloaded or re-enabled.

## Sky controls

rage.sky exposes set_zenith_color, set_horizon_color, set_conditions, set_location, use_time_palette, use_local_time, set_time, and schedule_local. See SKY_ATMOSPHERE_SCRIPTING.md for details.

## Runtime safety

Each Lua behaviour has a 16 MiB memory budget and a 100,000-instruction callback budget. File, OS, package, debug, coroutine, dynamic-load and garbage-collector APIs are unavailable to gameplay scripts. Scripts execute on the engine simulation thread and should do short per-frame work. Long-running loops will be stopped by the instruction budget.

## Example: a simple WASD controller

```lua
local speed = 4.0

function on_update(dt)
    local x, z = 0.0, 0.0
    if rage.input.key_down(rage.input.KEY_W) then z = z - 1 end
    if rage.input.key_down(rage.input.KEY_S) then z = z + 1 end
    if rage.input.key_down(rage.input.KEY_A) then x = x - 1 end
    if rage.input.key_down(rage.input.KEY_D) then x = x + 1 end

    local length = math.sqrt(x*x + z*z)
    if length > 0 then
        rage.entity.translate(x/length * speed * dt, 0, z/length * speed * dt)
    end
end
```

# Dynamic Sky Color and Atmospheric Controls

The upper sky uses display-referred sRGB swatches converted to linear HDR and compensated for the ACES tone-map. The horizon edge defaults to `#DFECF7`. The daily zenith palette is:

| Approximate true solar time | Zenith |
|---|---|
| 05:30 | `#4179AF` |
| 07:30 | `#93B4D7` |
| 09:30 | `#89CFF0` |
| 12:00 | `#87CEEB` |
| 15:00 | `#AEC6D2` |
| 18:30 | `#8DA4BC` |

Swatches are interpolated in linear-light space and the palette is evaluated in true solar time, not civil clock time. The solar-time conversion uses the equation of time, solar declination, hour angle, east-positive longitude and the operating system's current UTC offset. A NOAA-style approximation moves sunrise, sunset, dawn and twilight through the seasons based on project latitude and longitude. Dawn/dusk warmth, a dark night sky, altitude-dependent thinning and humidity-modulated aerosol haze are layered on top. This is a real-time approximation, not a full astronomical ephemeris or spectral radiative-transfer solver.

## Lua API

Lua is the user-script runtime currently shipped in this PC branch. The scene API keeps the settings language-neutral, so future script runtimes can expose the same operations without duplicating renderer behavior.

```lua
function on_create()
    rage.sky.use_time_palette(false)
    rage.sky.set_zenith_color("#87CEEB", 3.0)
    rage.sky.set_horizon_color("#DFECF7")
    rage.sky.set_conditions(120.0, 0.68, 0.12) -- metres, humidity 0..1, aerosol load 0..1
    rage.sky.set_location(-3.0, -60.0) -- latitude, longitude; north/east positive
    rage.sky.schedule_local("18:15", "#4179AF", 12.0)
end
```

Available calls:
- `rage.sky.set_zenith_color("#RRGGBB", transitionSeconds)`
- `rage.sky.set_horizon_color("#RRGGBB")`
- `rage.sky.set_conditions(altitudeMetres, relativeHumidity01, aerosolLoad01)`
- `rage.sky.set_location(latitudeDegrees, longitudeDegrees)` (north/east positive; latitude -90..90, longitude -180..180)
- `rage.sky.use_time_palette(trueOrFalse)`
- `rage.sky.use_local_time(trueOrFalse)`
- `rage.sky.set_time(hour, minute)` (civil local/manual time; solar correction is applied once for the selected location)
- `rage.sky.schedule_local("HH:MM", "#RRGGBB", transitionSeconds)`

Schedules use the operating system's civil local timezone, cross midnight and fire once per local day per registration. They run while the Lua script is enabled and the scene runtime is active; they are not background OS tasks when the editor is closed. Script reload calls `on_create` and registers them again. Solar-position calculations automatically use the current UTC offset, including daylight saving changes. The stored manual clock remains civil time; the renderer converts it to true solar time exactly once using the project's location. For deterministic previews, disable local time and set the manual civil time in the Inspector.

## Scientific model and limits

Molecular Rayleigh scattering scales approximately as `1 / wavelength^4`, favoring short visible wavelengths. Both blue and violet scatter efficiently; the sky is perceived as blue because human vision is more sensitive to blue, while atmospheric absorption reduces some violet contribution. The horizon becomes paler because sunlight traverses a longer atmospheric path and undergoes repeated scattering. Larger aerosols and droplets add Mie scattering and absorption, affecting haze and sunset colors.

Humidity is not treated as a direct Rayleigh scatterer. It modulates aerosol haze to approximate hygroscopic particle growth. Altitude reduces effective atmospheric density and progressively darkens the upper sky. Humidity and aerosol sliders are normalized artistic controls, not measured aerosol optical depth.

A production spectral solver would need wavelength-dependent molecular profiles, aerosol size/composition distributions, ozone absorption, solar elevation/irradiance, observer altitude and spectral integration. This implementation keeps controls deterministic and inexpensive for a real-time editor.

## Validation

Tests cover sRGB parsing, the noon palette stop, local-time parsing, same-day and midnight schedule boundaries, smooth transition endpoints, atmospheric condition clamping, equinox solar elevation, seasonal declination and longitude-to-solar-time conversion. Real Vulkan GPU validation is still needed for tonemapping, cloud blending and performance.

# ESPHome Configs

Device firmware configurations for residential climate control, lighting, presence sensing, media, and appliance monitoring.

## Thermostat

**Thermostat Controller**:
The basement device next to the furnace that actuates heating, cooling, and fan relays.
_Avoid_: Thermostat (unqualified), base station, furnace controller

**Thermostat Headunit**:
The wall-mounted upstairs display and input device for viewing and adjusting climate settings.
_Avoid_: Thermostat (unqualified), wall panel, display unit

**Active Area**:
The upstairs room or zone currently governing comfort in Home Assistant.
_Avoid_: Target room, active room, primary zone

**Active Area Temperature**:
The measured air temperature of the Active Area supplied by Home Assistant.
_Avoid_: Target room temperature, upstairs temperature

**Controller Ambient Temperature**:
The local air temperature measured at the Thermostat Controller next to the furnace.
_Avoid_: Internal temperature, basement temperature, onboard temperature

**Ambient Temperature Offset**:
The signed temperature difference (`Active Area Temperature − Controller Ambient Temperature`) added to Controller Ambient Temperature to estimate the Active Area Temperature.
_Avoid_: Delta, calibration offset, room offset

**Estimated Active Area Temperature**:
The synthetic Active Area Temperature derived by adding the Ambient Temperature Offset to the Controller Ambient Temperature.
_Avoid_: Synthetic temperature, adjusted temperature, compensated temperature

**Offline Fallback**:
The operating mode in which the Thermostat Controller regulates heating and cooling autonomously using Estimated Active Area Temperature while Active Area Temperature from Home Assistant is unavailable.
_Avoid_: Local mode, degraded mode, failsafe mode

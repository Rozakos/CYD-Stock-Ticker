# Battery sense wiring

Optional. Lets the ticker show a rough charge level when it runs from a single
Li-ion or LiPo cell. Off until you turn on "Battery monitor" on the web page.
**Designed from the schematic; not yet tried on a board.**

## Where the wire goes

Connector **P3** (4-pin, 1.25 mm) on the board edge, pin **IO35**.

| P3 schematic pin | Signal | Use |
|---|---|---|
| 1 | IO21 | do not use (screen backlight) |
| 2 | IO22 | not used |
| **3** | **IO35** | **battery sense** |
| **4** | **GND** | **battery minus** |

So IO35 and GND are next to each other, at the end away from pin 1. Read the
silkscreen on your own board before connecting, and check with a meter which
wire of your cable is which: cable colours differ between sellers.

IO35 is an input-only ADC1 pin and nothing else on the board is connected to it.
(ADC2 cannot be read while Wi-Fi is on.)

Sources:

- Vendor schematic of the ESP32-2432S028 (V0.1), sheet "ESP32":
  <https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/OriginalDocumentation/5-Schematic/ESP32-2432S028-LCM.jpg>
- <https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/PINS.md>
- <https://randomnerdtutorials.com/esp32-cheap-yellow-display-cyd-pinout-esp32-2432s028r/>

The schematic is of the single-USB board. The sources above report the same P3
connector on the dual-USB board, but no dual-USB schematic was found.

## Circuit

```
battery +  ---[ R1 100k ]---+---> P3 IO35
                            |
                 [ R2 100k ]   [ C1 100 nF ]
                            |        |
battery -  -----------------+--------+---> P3 GND
```

- Use 1 % resistors. Put R2 and C1 close to the connector.
- Pin voltage is half the battery: 1.50 V at 3.0 V, **2.10 V at 4.2 V**. The
  pin's limit is 3.6 V and the ADC range used here is about 0.15 to 2.45 V.
- Drain: 21 uA at 4.2 V (about 15 mAh a month), also while the board is off.
- C1 gives the ADC a low-impedance source and filters Wi-Fi noise.
- **Never** connect battery plus to IO35 directly. Solder R2 before R1: with R2
  missing the pin sees the whole battery through 100k.
- Battery minus and board ground must be the same.

This wire only measures. It does not power or charge anything: the board still
needs 5 V, for example from a charger and boost module.

## Calibration

The ADC and the resistors are a few percent off. With the monitor on, wait a few
seconds, measure the battery with a multimeter and type that voltage into
"Calibration" on the web page. Enter 0 to go back to no correction. Corrections
beyond 15 % are refused: that means the wiring is wrong.

## What the number means

The percent is estimated from the voltage and shown in steps of 5. It is not a
fuel gauge: it reads high while charging, and drops under load and in the cold.
At 15 % or less the screen and page show a low-battery warning. "No reading"
(`?` on the screen) means the voltage is impossible for one cell or the signal
is noisy, usually because the wire is off. A completely unconnected IO35 floats
and may not always be recognised, so leave the monitor off without the wire.

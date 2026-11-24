/* dtc_text.c - short meanings for the fault codes a 2AZ-FE is most likely to store.
 * Generic OBD-II (SAE J2012) wording, shortened to fit one 28 px line. */
#include "screens.h"

static const struct { uint16_t code; const char *text; } s_dtc[] = {
    { 0x0100, "AIR FLOW METER // CIRCUIT" },
    { 0x0110, "INTAKE AIR TEMP SENSOR // CIRCUIT" },
    { 0x0115, "COOLANT TEMP SENSOR // CIRCUIT" },
    { 0x0116, "COOLANT TEMP SENSOR // RANGE" },
    { 0x0120, "THROTTLE POSITION SENSOR // CIRCUIT" },
    { 0x0121, "THROTTLE POSITION SENSOR // RANGE" },
    { 0x0125, "COOLANT TOO COLD FOR CLOSED LOOP" },
    { 0x0130, "OXYGEN SENSOR // BANK 1 SENSOR 1" },
    { 0x0133, "OXYGEN SENSOR SLOW // BANK 1 SENSOR 1" },
    { 0x0135, "OXYGEN SENSOR HEATER // BANK 1 SENSOR 1" },
    { 0x0136, "OXYGEN SENSOR // BANK 1 SENSOR 2" },
    { 0x0141, "OXYGEN SENSOR HEATER // BANK 1 SENSOR 2" },
    { 0x0155, "OXYGEN SENSOR HEATER // BANK 2 SENSOR 1" },
    { 0x0171, "SYSTEM TOO LEAN // BANK 1" },
    { 0x0172, "SYSTEM TOO RICH // BANK 1" },
    { 0x0300, "RANDOM MISFIRE // SEVERAL CYLINDERS" },
    { 0x0301, "MISFIRE // CYLINDER 1" },
    { 0x0302, "MISFIRE // CYLINDER 2" },
    { 0x0303, "MISFIRE // CYLINDER 3" },
    { 0x0304, "MISFIRE // CYLINDER 4" },
    { 0x0325, "KNOCK SENSOR // CIRCUIT" },
    { 0x0335, "CRANKSHAFT POSITION SENSOR // CIRCUIT" },
    { 0x0340, "CAMSHAFT POSITION SENSOR // CIRCUIT" },
    { 0x0420, "CATALYST EFFICIENCY LOW // BANK 1" },
    { 0x0440, "FUEL VAPOUR SYSTEM // LEAK" },
    { 0x0500, "VEHICLE SPEED SENSOR // CIRCUIT" },
    { 0x0505, "IDLE CONTROL SYSTEM" },
    { 0x1349, "VALVE TIMING (VVT) SYSTEM // BANK 1" },
};

const char *dtc_meaning(uint16_t code)
{
    for (unsigned i = 0; i < sizeof s_dtc / sizeof s_dtc[0]; i++) if (s_dtc[i].code == code) return s_dtc[i].text;
    return "CODE NOT IN TABLE // LOOK IT UP";
}

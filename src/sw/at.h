// The AT firmware of the module at 115200: AT+GMR -> its AT and SDK versions.
#pragma once
#include <stdint.h>

// waits for "ready" up to ready_ms (0: no wait), sends AT+GMR, reads lines until OK / ERROR or timeout_ms;
// at / sdk get "1.2.0.0" / "1.5.4" (cut at '(' or '-'). 0: OK with an AT version, -1 no answer
int at_gmr(char *at, char *sdk, int max, uint32_t ready_ms, uint32_t timeout_ms);

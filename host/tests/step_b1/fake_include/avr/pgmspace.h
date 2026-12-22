/* Host-side stub of <avr/pgmspace.h> for compiling the pure fixed-point
 * gameplay headers with the native PC compiler in Step B1 tests. */
#ifndef DOOM_AVR_HOST_FAKE_PGMSPACE_H
#define DOOM_AVR_HOST_FAKE_PGMSPACE_H
#include <stdint.h>
#include <string.h>
#define PROGMEM
#define PSTR(s) (s)
#define pgm_read_word(addr) (*(const uint16_t *)(addr))
#define pgm_read_byte(addr) (*(const uint8_t *)(addr))
#define memcpy_P memcpy
#endif

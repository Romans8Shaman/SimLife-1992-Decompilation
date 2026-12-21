// FILE_MOD (segment 7) pure helpers, lifted.  Species/world loaders
// themselves are documented as pseudocode in notes/lifting.md; these
// are the supportable pure pieces that unblock bring-your-own-data
// loading (MacBinary identification, icon conversion, string unescape).


#ifndef SIMLIFE_FILE_IO_H
#define SIMLIFE_FILE_IO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// _gCvtPascalToCStr 7:0x7162: despite the name, this unescapes a C
// string in place: \\ -> \, \n -> LF, \r -> CR, \t -> TAB; an unknown
// escape keeps both characters.  Returns the same buffer (NULL in,
// NULL out in the original).
char *cvt_pascal_to_c_str(char *s);

// _gCvtSpeciesColorIcon2Mono 7:0x1920: 128 bytes of 4bpp (256 pixels)
// to 32 bytes of 1bpp; a pixel bit is set iff its nibble is nonzero.
// Destination bits not covered are preserved by the original's
// read-modify-write; here dst is fully overwritten equivalently
// because every dst bit is written exactly once.
void cvt_species_color_icon2mono(const uint8_t src[128], uint8_t dst[32]);

// _gCvtSpeciesMonoIcon2Color 7:0x1982: inverse; set bit -> nibble 0xf,
// clear bit -> nibble 0.
void cvt_species_mono_icon2color(const uint8_t src[32], uint8_t dst[128]);

// _IsSimLifeFile 7:0x026e core check: the file's first 0x49 bytes are
// read and the MacBinary creator field (offset 69..72) must equal
// "SMLS" (DGROUP:0x91e).  The original also requires the read to
// return exactly 0x49 bytes.
bool is_simlife_file_header(const uint8_t *data, size_t size);

#endif /* SIMLIFE_FILE_IO_H */

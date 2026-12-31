#include "engine.h"

#include <string.h>


static void adjust_species_g(uint8_t (*genes)[8], int16_t deleted,
                      int16_t num_species, bool require_bit20) {
    for (int gi = 0; gi < 8; ++gi) {
        uint8_t *b = &(*genes)[gi];
        bool bit20 = (*b & 0x20) != 0;
        if (bit20 != require_bit20) continue;
        int16_t idx = (int16_t)(*b & 0x1f);
        if (idx == deleted) {
            *b = 0;
        } else if (deleted < idx) {
            --idx;
            if (num_species <= idx || idx < 0)
                *b = 0;
            else
                *b = (uint8_t)((*b & 0xe0) | (idx & 0x1f));
        }
    }
}

static int16_t read_word(const uint8_t* p) {
    int16_t v;
    memcpy(&v, p, 2);
    return v;
}
static void write_word(uint8_t* p, int16_t v) { memcpy(p, &v, 2); }


void adjust_animal_species_g(uint8_t (*genes)[8],
                             int16_t deleted, int16_t num_animal_species) {
    adjust_species_g(genes, deleted, num_animal_species, true);
}

void adjust_plant_species_g(uint8_t (*genes)[8],
                            int16_t deleted, int16_t num_plant_species) {
    adjust_species_g(genes, deleted, num_plant_species, false);
}

void delete_all_species(const SimState *s, bool animals,
                        const DeleteASpeciesFn *delete_a_species) {
    int16_t count = animals ? s->gNumAnimalSpecies : s->gNumPlantSpecies;
    int16_t kind = animals ? 1 : 2;
    for (int16_t i = (int16_t)(count - 1); i >= 0; --i)
        if (delete_a_species && delete_a_species->fn) delete_a_species->fn(delete_a_species->ctx, i, kind);
}

void make_animal_larger(const AnimalGrowthIO *io) {
    if (io->stage == 0) {
        uint32_t product = (uint32_t)((io->height_gene_val.fn ? io->height_gene_val.fn(io->height_gene_val.ctx) : 0)) *
                                io->species[3];
        int32_t factor = 256 - (io->gest_size_pct_gene_val.fn
             ? io->gest_size_pct_gene_val.fn(io->gest_size_pct_gene_val.ctx)
             : 0);
        // Original: __aFNaulmul then __aFuldiv by _gSimDailyFertileAge,
        // take bits 8..23, add 1.  A zero divisor would fault in the
        // original; guard here and flag it rather than crash the port.
        uint32_t scaled = 0;
        if (io->fertile_age != 0) {
            scaled = (uint32_t)(
                ((uint64_t)(product) *
                 (uint32_t)(factor)) /
                (uint32_t)(io->fertile_age));
        }
        int16_t growth = (int16_t)((scaled >> 8) + 1);
        write_word(io->animal + 0x14,
                   (int16_t)(read_word(io->animal + 0x14) + growth));
        io->species[3] = 0;
        uint8_t height = (io->height_gene_val.fn ? io->height_gene_val.fn(io->height_gene_val.ctx) : 0);
        if (io->animal[0x15] > height)
            write_word(io->animal + 0x14, (int16_t)(height << 8));
    }
    write_word(io->animal + 0x0e, (io->compute_weight.fn ? io->compute_weight.fn(io->compute_weight.ctx) : 0));
}

void run_sim_life_engine(SimState *s, const EngineHooks *hooks) {
    // _lastBirthErr = 0 at entry (4:0x0013); early exit skips redraw.
    // (Field not yet in SimState; hooks return false for that path.)
    if (hooks->cell_loop.fn && !hooks->cell_loop.fn(hooks->cell_loop.ctx)) return;
    if (s->gTimeOfDay != 0) {
        if (hooks->clear_cell_bits.fn) hooks->clear_cell_bits.fn(hooks->clear_cell_bits.ctx);
        if (hooks->animal_tick_loop.fn && !hooks->animal_tick_loop.fn(hooks->animal_tick_loop.ctx)) return;
    } else {
        if (hooks->animal_daily_loop.fn && !hooks->animal_daily_loop.fn(hooks->animal_daily_loop.ctx)) return;
    }
    s->gEditNeedsRedraw = 1;  // 4:0x1235
    s->gMapNeedsRedraw = 1;   // 4:0x1240
}


// --- Session 3 lifts (see engine.h for evidence) ----------------------

static int16_t wrap16(int32_t v) {
    return (int16_t)((uint16_t)(v));
}

// DGROUP:0x1e2 sine table, extracted from the file and verified
// T[j] == round(65536 * cos(pi * j / 100)) for all 51 entries.
static const int32_t kSineTable[51] = {
    65536, 65504, 65407, 65245, 65019, 64729, 64375, 63958, 63477,
    62934, 62328, 61662, 60934, 60146, 59299, 58393, 57430, 56410,
    55334, 54204, 53020, 51784, 50496, 49159, 47774, 46341, 44862,
    43340, 41774, 40167, 38521, 36837, 35116, 33361, 31572, 29753,
    27904, 26027, 24125, 22200, 20252, 18284, 16298, 14296, 12280,
    10252, 8214,  6167,  4115,  2059,  0};

static uint8_t cell_byte(const uint8_t* p, size_t n,
                       int64_t i) {
    if (i < 0 || (uint64_t)(i) >= n) return 0;
    return p[(size_t)(i)];
}


int32_t lookup_sine(int32_t angle) {
    const int32_t kTwoPi = 0x1921fb;  // 2*pi * 2^18
    const int32_t kPi = 0xc90fe;      // pi * 2^18
    if (angle < 0) {
        angle = (int32_t)(
            (uint32_t)(angle) + (uint32_t)kTwoPi);
    } else if (angle > kTwoPi) {
        angle = (int32_t)(
            (uint32_t)(angle) - (uint32_t)kTwoPi);
    }
    // index = (angle * 100) / pi, 32-bit wrap multiply, signed
    // truncating divide (__aFlmul/__aFldiv at 5:0x79eb/0x79f2).
    int32_t index = (int32_t)(
        (uint32_t)(angle) * 100u) / kPi;
    if (index < 0 || index >= 200) return 0;
    if (index < 50) return kSineTable[50 - index];
    if (index < 100) return kSineTable[index - 50];
    if (index < 150) return -kSineTable[150 - index];
    return -kSineTable[index - 150];
}

int32_t seasonal_angle(uint8_t peak, int32_t day,
                            int16_t days_per_year_m1) {
    int32_t offset = 0;
    switch (peak) {
        case 0x00: offset = 0x6487f; break;    // +pi/2
        case 0x40: offset = 0; break;
        case 0x80: offset = -0x6487f; break;   // -pi/2 (0xfff9b781)
        case 0xc0: offset = 0xc90fe; break;    // pi
        default: offset = 0; break;  // original: uninitialised local
    }
    if (days_per_year_m1 == 0) return offset;  // original faults
    uint32_t product =
        (uint32_t)(day) * 0x1921fbu;
    uint32_t phase =
        product / (uint16_t)(days_per_year_m1);
    return (int32_t)((uint32_t)(offset) +
                                     phase);
}

int16_t get_percent_daylight(uint8_t peak, uint8_t var,
                                  int32_t day,
                                  int16_t days_per_year_m1) {
    // Angle is computed even when var == 0 in the original (the
    // divide happens before the var test at 5:0x0606).
    int32_t angle = seasonal_angle(peak, day, days_per_year_m1);
    if (var == 0) return 64;
    int32_t scaled = (int32_t)(
        (uint32_t)(lookup_sine(angle)) * var);
    return wrap16(64 + scaled / -261120);
}

int16_t get_percent_daylight_state(const SimState *s) {
    return get_percent_daylight(
        (uint8_t)(s->gYearDayLenPeak),
        (uint8_t)(s->gYearDayLenVar), s->gDay,
        s->gDaysPerYearM1);
}

int16_t get_rain_temp_factor(uint8_t var, uint8_t peak,
                                  int32_t day,
                                  int16_t days_per_year_m1) {
    int32_t angle = seasonal_angle(peak, day, days_per_year_m1);
    if (var == 0) return 0;
    int32_t scaled = (int32_t)(
        (uint32_t)(lookup_sine(angle)) * var);
    return wrap16((scaled / -4000000) * 8);
}

int16_t get_rain_temp_factor_state(const SimState *s, int16_t var,
                                  int16_t peak) {
    return get_rain_temp_factor((uint8_t)(var),
                                (uint8_t)(peak), s->gDay,
                                s->gDaysPerYearM1);
}

static int16_t cell_climate_value(const uint8_t *cell_lo,
                                  size_t cell_lo_size, int64_t i,
                                  int16_t factor) {
    int16_t bits =
        (int16_t)((cell_byte(cell_lo, cell_lo_size, i) & 0x38) >> 3);
    /* Signed-byte addition in the original (add al, factor byte). */
    int8_t sum = (int8_t)(bits + (int8_t)(factor));
    return clamp_cell_climate(sum);
}

CellClimate compute_cell_climate(const uint8_t* cell_lo,
                                 size_t cell_lo_size,
                                 int32_t cell, int32_t row,
                                 int32_t cols,
                                 int16_t shifted_temp_factor,
                                 int16_t shifted_rain_factor) {
    int64_t base = cell;
    if (row & 1) base -= cols;
    CellClimate out;
    CellClimate_init(&out);
    out.temp = cell_climate_value(cell_lo, cell_lo_size, base | 1,
                                  shifted_temp_factor);
    out.moist = cell_climate_value(cell_lo, cell_lo_size,
                                   base & ~(int64_t)1,
                                   shifted_rain_factor);
    return out;
}

bool trail_decay_step(uint8_t *trail_byte, uint8_t *cell_lo_byte,
                      uint8_t trail_redraw, SimRng *rng) {
    if (*trail_byte == 0) return false;
    if ((SimRng_q_random(rng) & 3) != 3) return false;
    *trail_byte = 0;
    *cell_lo_byte = (uint8_t)(*cell_lo_byte | trail_redraw);
    return true;
}

bool sun_krill_step(uint8_t* cell_lo, size_t cell_lo_size,
                    int32_t cell, int32_t cols,
                    int16_t year_temp_factor,
                    int16_t year_rain_factor) {
    if (cell < 0 || (size_t)(cell) >= cell_lo_size)
        return false;
    int64_t above = (int64_t)(cell) - cols;
    // si: moisture bits of cell above-left + year rain factor.
    int32_t target =
        (cell_byte(cell_lo, cell_lo_size, above - 1) & 0x38) +
        year_rain_factor;
    // Temperature byte: bits of cell above + low byte of temp factor,
    // as a signed byte (cbw at 4:0x076a/0x07a0).
    int8_t temp = (int8_t)(
        (cell_byte(cell_lo, cell_lo_size, above) & 0x38) +
        (uint8_t)(year_temp_factor));
    bool water = (cell_lo[cell] & 0x40) != 0;
    int32_t adjust = water ? 8 : 0x10;  // switch default
    if ((temp & 7) == 0) {
        // Index is (uint16)temp >> 2; only even indices 0..6 are
        // reachable with sane factors (temp 0..24).  8..14 jump
        // through non-code table words in the original: guarded to
        // the default here.
        uint16_t index =
            (uint16_t)((int16_t)(temp)) >> 2;
        if (index <= 6 && (index & 1) == 0) {
            static const int32_t kWater[4] = {0x20, 0x10, 8, 0x18};
            static const int32_t kDry[4] = {0x28, 0x18, 0x10, 0x20};
            adjust = water ? kWater[index / 2] : kDry[index / 2];
        }
    }
    target -= adjust;
    if (target > 0x38) target = 0x38;
    if (target < 0) target = 0;
    int32_t current = cell_lo[cell] & 0x38;
    if (current == target) return false;
    uint8_t bits = (uint8_t)(
        current < target ? current + 8 : target);
    cell_lo[cell] =
        (uint8_t)((cell_lo[cell] & 0xc7) | bits);
    return true;
}

void clear_cell_lo_bits(uint8_t* cell_lo, size_t cell_lo_size,
                        int32_t num_cells) {
    size_t count =
        (uint16_t)(num_cells) & ~(size_t)3;
    if (count > cell_lo_size) count = cell_lo_size;
    for (size_t i = 0; i < count; ++i) cell_lo[i] &= 0xfc;
}

void get_new_weather(SimState *s, SimRng *rng, WeatherFactors *out) {
    out->sun_factor = get_percent_daylight_state(s);
    // _gSunKrillOdds = (_gKrillOdds * _gSunFactor) >> 6, low word.
    out->sun_krill_odds = wrap16(
        ((int32_t)(s->gKrillOdds) * out->sun_factor) >> 6);
    // _gWaterSunFactor = (uint16)(sun << 1) / 3, unsigned division.
    out->water_sun_factor = wrap16(
        (uint16_t)(out->sun_factor << 1) / 3);
    int32_t rain =
        get_rain_temp_factor_state(s, s->gYearRainfallVar, s->gYearRainfallPeak);
    if (s->gDroughtInProgress != 0) {
        uint16_t r =
            (uint16_t)(SimRng_q_random(rng)) & 3;
        rain -= (r < 2) ? 8 : (r == 2 ? 0x10 : 0x18);
    }
    out->year_rain_factor = wrap16(rain);
    out->shifted_rain = wrap16(rain >> 3);
    int32_t temp =
        get_rain_temp_factor_state(s, s->gYearTempVar, s->gYearTempPeak);
    if (s->gHeatWaveInProgress != 0) {
        uint16_t r =
            (uint16_t)(SimRng_q_random(rng)) & 3;
        temp += (r < 2) ? 8 : (r == 2 ? 0x10 : 0x18);
    } else if (s->gColdWaveInProgress != 0) {
        uint16_t r =
            (uint16_t)(SimRng_q_random(rng)) & 3;
        temp -= (r < 2) ? 8 : (r == 2 ? 0x10 : 0x18);
    }
    out->year_temp_factor = wrap16(temp);
    out->shifted_temp = wrap16(temp >> 3);
    if (s->gMapMoistOn != 0 || s->gMapTempOn != 0)
        out->draw_all_map_cells = 1;
    if (s->gTempEditOnBool != 0 || s->gMoistEditOnBool != 0)
        out->draw_all_edit_tiles = 1;
    // Mirror into SimState fields that already exist.
    s->gSunFactor = out->sun_factor;
    s->gSunKrillOdds = out->sun_krill_odds;
    s->gYearRainFactor = out->year_rain_factor;
    s->gYearTempFactor = out->year_temp_factor;
}


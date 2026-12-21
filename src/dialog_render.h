/* Dialog rendering + DIALOG/BIOLAB/CENSUS pure helpers (session 6
 * slice C).  Rendering itself lives in the shim
 * (shim_render_dialog_template); this header adds the
 * framebuffer-facing wrapper plus small pure functions lifted from
 * the DIALOG_MOD (seg 9), BIOLAB_MOD (seg 8) and CENSUS_MOD (seg 10)
 * decompiled bodies.  Evidence/status per helper:
 * notes/dialog_rendering.md.  Nothing here is oracle-verified.
 *
 * C17 conversion: stays header-only with static inline
 * implementations.  Assumes the shim conversion keeps Win16Surface
 * {width, height, pixels vec}, Win16DialogTemplate {cx, cy, ...},
 * Win16DialogRenderOptions with Win16DialogRenderOptions_init, and
 * shim_dialog_pixels / shim_render_dialog_template.  render_dialog
 * takes options == NULL for the C++ default argument, and an
 * initialised Win16Surface out-parameter (previous pixels freed). */
#ifndef SIMLIFE_DIALOG_RENDER_H
#define SIMLIFE_DIALOG_RENDER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "c_util.h"
#include "shim/win16_shim.h"
#include "sim_state.h"

#ifndef SIMLIFE_SL_SPAN_TYPES
#define SIMLIFE_SL_SPAN_TYPES
typedef struct { const uint8_t *data; size_t size; } SlConstByteSpan;
typedef struct { uint8_t *data; size_t size; } SlByteSpan;
typedef struct { const char *data; size_t size; } SlStringView;
typedef struct { bool has; uint8_t value; } SlOptionalU8;
static inline SlConstByteSpan sl_const_byte_span(const uint8_t *data,
                                                 size_t size) {
    SlConstByteSpan s; s.data = data; s.size = size; return s;
}
static inline SlStringView sl_string_view_n(const char *data, size_t size) {
    SlStringView s; s.data = data; s.size = size; return s;
}
static inline SlStringView sl_string_view(const char *data) {
    return sl_string_view_n(data, data ? strlen(data) : 0);
}
static inline SlOptionalU8 sl_optional_u8_none(void) {
    SlOptionalU8 o; o.has = false; o.value = 0; return o;
}
static inline SlOptionalU8 sl_optional_u8_some(uint8_t value) {
    SlOptionalU8 o; o.has = true; o.value = value; return o;
}
#endif /* SIMLIFE_SL_SPAN_TYPES */

/* Render a parsed template into a surface sized exactly to the
 * dialog (cx*scale_x by cy*scale_y).  Empty surface for a
 * degenerate template.  options may be NULL (defaults). */
static inline void render_dialog(const Win16DialogTemplate *templ,
                                 const Win16DialogRenderOptions *options,
                                 Win16Surface *out) {
    Win16DialogRenderOptions defaults;
    if (!options) {
        Win16DialogRenderOptions_init(&defaults);
        options = &defaults;
    }
    SL_VEC_FREE(out->pixels);
    out->width = shim_dialog_pixels(templ->cx, options->scale_x);
    out->height = shim_dialog_pixels(templ->cy, options->scale_y);
    if (out->width <= 0 || out->height <= 0) {
        if (options == &defaults) Win16DialogRenderOptions_free(&defaults);
        return;
    }
    SL_VEC_RESIZE(out->pixels, (size_t)out->width * (size_t)out->height);
    for (size_t i = 0; i < out->pixels.size; ++i)
        out->pixels.data[i] = options->face;
    /* Shallow copy: only origin is changed, controls are read (not
     * owned) by the shim renderer, and the copy is never freed --
     * matching the C++ value copy's observable behaviour. */
    Win16DialogRenderOptions opts = *options;
    opts.origin_x = 0;
    opts.origin_y = 0;
    shim_render_dialog_template(out, templ, &opts);
    if (options == &defaults) Win16DialogRenderOptions_free(&defaults);
}

/* Deterministic FNV-1a checksum over surface geometry + pixels,
 * for headless regression tests.  Note the offset basis differs
 * from Framebuffer_checksum (preserved from the C++ original). */
static inline uint64_t surface_checksum(const Win16Surface *s) {
    uint64_t h = 1469598103934665603ull;
    uint64_t vals[2];
    vals[0] = (uint64_t)(uint32_t)s->width;
    vals[1] = (uint64_t)(uint32_t)s->height;
    for (int k = 0; k < 2; ++k) {
        for (int i = 0; i < 8; ++i) {
            h ^= (vals[k] >> (i * 8)) & 0xff;
            h *= 1099511628211ull;
        }
    }
    for (size_t p = 0; p < s->pixels.size; ++p) {
        const uint64_t v = s->pixels.data[p];
        for (int i = 0; i < 8; ++i) {
            h ^= (v >> (i * 8)) & 0xff;
            h *= 1099511628211ull;
        }
    }
    return h;
}

/* Count pixels that differ from a colour (rendering evidence). */
static inline size_t count_not_color(const Win16Surface *s, DWord color) {
    size_t n = 0;
    for (size_t i = 0; i < s->pixels.size; ++i)
        if (s->pixels.data[i] != color) ++n;
    return n;
}

/* ---- BIOLAB_MOD (seg 8) pure helpers ---- */
/* _IsClipboardFull (8:0x25c0). */
static inline bool is_clipboard_full(int16_t flag) { return flag != 0; }
/* _IsSpeciesLab (8:0x1894): true iff both identity words match. */
static inline bool is_species_lab(int current_a, int current_b, int a,
                                  int b) {
    return current_a == a && current_b == b;
}
/* Window ids closed by the one-line _Close* functions (win_ id =
 * _DoEvent kind << 8). */
static const int kWinBiologyLab = 0x0c00;    /* _CloseBiologyLab */
static const int kWinSpeciesLab = 0x0d00;    /* _CloseSpeciesLab */
static const int kWinAnimalGenome = 0x0e00;  /* _CloseAnimalGenome */
static const int kWinRename = 0x2900;        /* _CloseRenameDlg */
static const int kWinClimateLab = 0x1300;    /* _CloseClimateLab */
static const int kWinVariables = 0x1e00;     /* _CloseVariableWindow */
static const int kWinPhenotypeAnimal = 0x0700;
static const int kWinPhenotypePlant = 0x0800;
static const int kWinCensusDiversity = 0x1100;
static const int kWinCensusGraph = 0x1400;
static const int kWinEvaluation = 0x1500;
static const int kWinCensusMortality = 0x1800;
static const int kWinCensusHistory = 0x1c00;

/* ---- DIALOG_MOD (seg 9) pure helpers ---- */
/* _CloseGeneOrder (9:0x63a8): closing with param == 0 restores the
 * saved gene-order state; param != 0 keeps the edited values.  The
 * _win_Close itself is the caller's. */
typedef struct {
    int16_t use_alternate_ga;
    uint8_t meat_gene_order[32];
    uint8_t leaf_gene_order[9];
    uint8_t num_cross_overs;
} GeneOrderSaved;
static inline void GeneOrderSaved_init(GeneOrderSaved *self) {
    memset(self, 0, sizeof *self);
}
static inline void close_gene_order_restore(SimState *s,
                                            const GeneOrderSaved *saved,
                                            int param) {
    if (param != 0) return;
    s->gUseAlternateGA = saved->use_alternate_ga;
    memcpy(s->gMeatGeneOrder, saved->meat_gene_order,
           sizeof s->gMeatGeneOrder);
    memcpy(s->gLeafGeneOrder, saved->leaf_gene_order,
           sizeof s->gLeafGeneOrder);
    s->gNumCrossOvers = saved->num_cross_overs;
}

/* _GetStatusString (9:0x7146) bit selection: starting from a random
 * bit (caller supplies QRandom() & 31), scan upward (wrapping) for
 * the first set bit, then map bit -> status-string index.  Bits 3
 * and 4 and any unmapped bit yield the default index 14.
 * Divergence: mask == 0 returns -1 here; the original loops forever
 * (unreachable there). */
static inline int status_string_index_for_bit(int bit) {
    switch (bit) {
        case 0: return 1;  case 1: return 2;  case 2: return 4;
        case 5: return 8;  case 6: return 9;  case 7: return 10;
        case 8: return 11; case 9: return 15; case 10: return 3;
        case 11: return 5; case 12: return 6; case 13: return 7;
        case 14: return 16; case 15: return 17; case 16: return 18;
        case 17: return 19; case 18: return 20;
        default: return 14;
    }
}
static inline int status_string_index(uint32_t mask, int start_bit) {
    if (mask == 0) return -1;
    for (int i = 0; i < 32; ++i) {
        const int bit = (start_bit + i) & 31;
        if (mask & (1u << bit)) return status_string_index_for_bit(bit);
    }
    return 14; /* unreachable with mask != 0 */
}
/* Immediate-status branch: bit 0 -> 12, bit 1 -> 13, else 14. */
static inline int immediate_status_string_index(uint32_t mask,
                                                int start_bit) {
    if (mask == 0) return -1;
    for (int i = 0; i < 32; ++i) {
        const int bit = (start_bit + i) & 31;
        if (mask & (1u << bit))
            return bit == 0 ? 12 : bit == 1 ? 13 : 14;
    }
    return 14;
}

/* _SetPhenoString (9:0x85a8) first animal trait bucketing: grouped
 * in threes; group index 4..9, sub-index 1..3 from the remainder.
 * Values >= 15 land in group 9 with remainder value-15 (sub-index
 * -1 where the original read an uninitialised local). */
typedef struct { int group, sub; } PhenoBucket;
static inline PhenoBucket pheno_animal_first_bucket(int value) {
    PhenoBucket b;
    b.group = -1;
    b.sub = -1;
    int rem = value;
    if (value < 3) b.group = 4;
    else if (value < 6) { b.group = 5; rem = value - 3; }
    else if (value < 9) { b.group = 6; rem = value - 6; }
    else if (value < 12) { b.group = 7; rem = value - 9; }
    else if (value < 15) { b.group = 8; rem = value - 12; }
    else { b.group = 9; rem = value - 15; }
    if (rem >= 0 && rem <= 2) b.sub = rem + 1;
    return b;
}

/* ---- CENSUS_MOD (seg 10) pure helpers ---- */
/* _HistoryMessagePresent (10:0xd980): scan up to min(count, 200)
 * history entries for a matching (a, b) byte pair. */
static inline bool history_message_present(SlConstByteSpan a,
                                           SlConstByteSpan b,
                                           uint8_t want_a, uint8_t want_b,
                                           uint32_t count) {
    if (count > 200) count = 200;
    size_t n = count;
    if (n > a.size) n = a.size;
    if (n > b.size) n = b.size;
    for (size_t i = 0; i < n; ++i)
        if (a.data[i] == want_a && b.data[i] == want_b) return true;
    return false;
}
/* _DoSingleDayBioMass / _DoSingleYearBioMass slot arithmetic:
 * slot = species_offset_byte + base + 1, wrapped by -50 when it
 * exceeds 0x31 (single wrap, as written). */
static inline int biomass_slot(int species_offset_byte, int base) {
    const int v = species_offset_byte + base;
    int slot = v + 1;
    if (slot > 0x31) slot = v - 0x31;
    return slot;
}
/* Accumulation half: add the 32-bit slot value into the 64-bit
 * total; when selected, also copy it out. */
static inline void biomass_accumulate(uint32_t slot_value, uint64_t *total,
                                      uint32_t *selected_out,
                                      bool is_selected) {
    if (total) *total += slot_value;
    if (is_selected && selected_out) *selected_out = slot_value;
}

/* ---- Presentation dialogs (session 13 slice 7) ---- */
/* _ShowGeneralDialog 5:0xa968 decision body.  The caller stops the
 * simulation, patches the message string (_win_PatchString with
 * the top window), shows MessageBox with caption at seg14:0x0210
 * and the style below, then applies the result mapping.
 * Ids 0x3eb/0x40b return 1 immediately when the main window is
 * iconic (no stop, no box); otherwise style 0x40.  Id 0x3ec style
 * 0x10, id 0x3f0 style 0x14, any other id style 0.  Result
 * mapping, quirks preserved: 7 restarts and returns 0; 1 and 6
 * restart and return 1; every other result (including 0 and
 * values above 7) is returned unchanged with no restart, leaving
 * the simulation stopped. */
typedef struct {
    bool early_return; /* iconic: return 1, nothing shown */
    int style;         /* MessageBox type word */
    bool stop_first;   /* _StopSimulation before the box */
} GeneralDialogPlan;
static inline GeneralDialogPlan general_dialog_plan(int dialog_id,
                                                    bool iconic) {
    GeneralDialogPlan plan;
    plan.early_return = false;
    plan.style = 0;
    plan.stop_first = true;
    if (dialog_id == 0x3eb || dialog_id == 0x40b) {
        if (iconic) {
            plan.early_return = true;
            plan.stop_first = false;
            return plan;
        }
        plan.style = 0x40;
    } else if (dialog_id == 0x3ec) {
        plan.style = 0x10;
    } else if (dialog_id == 0x3f0) {
        plan.style = 0x14;
    }
    return plan;
}
typedef struct {
    int return_value;
    bool restart; /* _RestartSimulation */
} GeneralDialogResult;
static inline GeneralDialogResult general_dialog_result(int box_result) {
    GeneralDialogResult result;
    result.return_value = box_result;
    result.restart = false;
    if (box_result == 7) {
        result.return_value = 0;
        result.restart = true;
    } else if (box_result == 1 || box_result == 6) {
        result.return_value = 1;
        result.restart = true;
    }
    return result;
}
/* _ShowGeneralStopDialog 5:0xa9f4: stop, MessageBox style 0x30
 * with the same caption, restart unconditionally, void. */
static const int kGeneralStopDialogStyle = 0x30;

/* ---- Disaster dialog / disaster-over news (session 15) ---- */
/* _ShowDisasterDialog 5:0xada0 and _DisasterOver 5:0xae54 share
 * the DISASTERDLG proc 5:0xaa24 through DialogBoxIndirect with a
 * template from _AllocateDisasterTemplate 5:0xac4e (100x100
 * dialog units, one OK button 30x15 at ((100-30)/2, 100-20),
 * caption at seg14:0x0210 -- user data, not embedded here).
 * Both are gated on !IsIconic(main) && _gMessagesOn
 * (seg14:0xa934); when gated out nothing is shown and the
 * simulation is NOT stopped.  When shown: _StopSimulation
 * 11:0xabcc first (kill timer 1 + drain WM_TIMER, depth++),
 * modal DialogBoxIndirect, then _RestartSimulation 11:0xac0a
 * (depth--; at zero SetTimer 340 ms when DGROUP 0x1fcc==0 else
 * 34 ms, dawdle tick reset).  DISASTERDLG: WM_INITDIALOG shows/
 * tops/focuses and SetTimer(1, 15000); WM_TIMER, WM_COMMAND
 * IDOK (1) and WM_SYSCOMMAND SC_CLOSE all KillTimer+EndDialog(1)
 * -- so the box auto-dismisses after 15 s.  WM_PAINT fills
 * white, draws bitmap DGROUP 0x1cc0 centred at y=10 (the dialog
 * code for _ShowDisasterDialog, 0x3f8 for _DisasterOver, whose
 * text string is built in DGROUP 0x1cc2), then the styled text
 * when a string pointer is present.  _NewsFlash 5:0x0580 is a
 * 1-byte retf stub; the news presentation is _DisasterOver. */
static const int kDisasterDialogTimerMs = 15000;
static const int kDisasterOverBitmapId = 0x3f8;
typedef struct {
    bool show;       /* gate passed: box is presented */
    bool stop_first; /* _StopSimulation before the box */
    int timer_ms;    /* DISASTERDLG auto-dismiss timer */
    int bitmap_id;   /* DGROUP 0x1cc0 paint bitmap */
} DisasterDialogPlan;
static inline DisasterDialogPlan disaster_dialog_plan(int code,
                                                      bool iconic,
                                                      bool messages_on) {
    DisasterDialogPlan plan;
    plan.show = !iconic && messages_on;
    plan.stop_first = plan.show;
    plan.timer_ms = kDisasterDialogTimerMs;
    plan.bitmap_id = code;
    return plan;
}
static inline DisasterDialogPlan disaster_over_plan(bool iconic,
                                                    bool messages_on) {
    return disaster_dialog_plan(kDisasterOverBitmapId, iconic,
                                messages_on);
}
/* MessageBox button sets by style low nibble (Win16 MB_*):
 * fills up to 3 result ids (IDOK 1, IDCANCEL 2, IDABORT 3,
 * IDRETRY 4, IDIGNORE 5, IDYES 6, IDNO 7), returns the count.
 * DISASTERDLG has the single template OK button regardless. */
static inline int modal_button_results(int style, int results[3]) {
    switch (style & 0xf) {
        case 1: results[0] = 1; results[1] = 2; return 2;
        case 2: results[0] = 3; results[1] = 4; results[2] = 5;
            return 3;
        case 3: results[0] = 6; results[1] = 7; results[2] = 2;
            return 3;
        case 4: results[0] = 6; results[1] = 7; return 2;
        case 5: results[0] = 4; results[1] = 2; return 2;
        default: results[0] = 1; return 1; /* MB_OK */
    }
}

/* _win_DrawHelpWindow 5:0x8ef2 plan: only when (flags & 2).
 * Clears DGROUP 0x771a, sets DGROUP 0x7608 to 8, then prints the
 * styled help text (_theHelpText seg14:0xb4a6, loaded by
 * _DoHelpText 5:0x8f42 from WINGALF type-10 record) into object
 * 0x1b01's rect shifted right by 2, with print arguments
 * (0, 0, 2, 0) after the rect. */
typedef struct {
    bool draw;
    int window_id;      /* 0x1b00 */
    int text_object_id; /* 0x1b01 */
    int rect_dx;        /* +2 */
    int clear_word;     /* DGROUP 0x771a = 0 */
    int set_word;       /* DGROUP 0x7608 = 8 */
} HelpWindowDrawPlan;
static inline HelpWindowDrawPlan help_window_draw_plan(int flags) {
    HelpWindowDrawPlan plan;
    plan.draw = (flags & 2) != 0;
    plan.window_id = 0x1b00;
    plan.text_object_id = 0x1b01;
    plan.rect_dx = 2;
    plan.clear_word = 0;
    plan.set_word = 8;
    return plan;
}

#endif /* SIMLIFE_DIALOG_RENDER_H */

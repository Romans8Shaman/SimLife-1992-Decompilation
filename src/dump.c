/* Data-log dump writers; see dump.h and notes/session12_dump.md
 * for the recovered format and its evidence chain. */
#include "dump.h"

#include <time.h>

/* ---- string tables -------------------------------------------- */
void DumpStringTable_init(DumpStringTable *self) {
    memset(self, 0, sizeof *self);
}
void DumpStringTable_free(DumpStringTable *self) {
    if (!self) return;
    for (size_t i = 0; i < self->strings.size; ++i)
        free(self->strings.data[i]);
    SL_VEC_FREE(self->strings);
    DumpStringTable_init(self);
}
void DumpTables_init(DumpTables *self) {
    DumpStringTable_init(&self->tags);
    DumpStringTable_init(&self->formats);
}
void DumpTables_free(DumpTables *self) {
    if (!self) return;
    DumpStringTable_free(&self->tags);
    DumpStringTable_free(&self->formats);
}

/* _gOpenDataLog in-place unescape, applied while copying. */
static char *unescape_copy(const uint8_t *src, size_t len) {
    char *dst = (char *)sl_malloc(len + 1);
    size_t w = 0;
    for (size_t r = 0; r < len; ++r) {
        if (src[r] == '\\' && r + 1 < len) {
            char next = (char)src[++r];
            if (next == 't') dst[w++] = '\t';
            else if (next == 'n') dst[w++] = '\n';
            else if (next == 'r') dst[w++] = '\r';
            else dst[w++] = next; /* \\ and unknown: char kept */
        } else {
            dst[w++] = (char)src[r];
        }
    }
    dst[w] = '\0';
    return dst;
}

bool dump_string_table_parse(SlConstByteSpan payload,
                             DumpStringTable *out) {
    DumpStringTable_free(out);
    if (!payload.data || payload.size < 2) return false;
    size_t count = payload.data[1];
    size_t pos = 2;
    for (size_t i = 0; i < count; ++i) {
        if (pos >= payload.size) {
            DumpStringTable_free(out);
            return false;
        }
        size_t len = payload.data[pos++];
        if (len > payload.size - pos) {
            DumpStringTable_free(out);
            return false;
        }
        char *s = unescape_copy(payload.data + pos, len);
        pos += len;
        SL_VEC_PUSH(out->strings, s);
    }
    return true;
}

bool dump_tables_parse(SlConstByteSpan tags_payload,
                       SlConstByteSpan formats_payload,
                       DumpTables *out) {
    DumpTables_free(out);
    if (!dump_string_table_parse(tags_payload, &out->tags) ||
        !dump_string_table_parse(formats_payload, &out->formats) ||
        out->tags.strings.size < 16 ||
        out->formats.strings.size < 29) {
        DumpTables_free(out);
        return false;
    }
    return true;
}

const char *dump_tables_creator_code(const DumpTables *tables) {
    return tables ? dump_string_table_get(&tables->formats, 0)
                  : NULL;
}
const char *dump_tables_type_code(const DumpTables *tables) {
    return tables ? dump_string_table_get(&tables->formats, 1)
                  : NULL;
}

/* ---- formatter -------------------------------------------------- */
typedef struct {
    bool zero_pad;
    int width;      /* -1 = none */
    bool is_long;
    char conv;      /* s, u, d, % */
} Conversion;

/* Parse one conversion at *pp (pointing just past '%').
 * Advances *pp past it.  False if unsupported. */
static bool parse_conversion(const char **pp, Conversion *out) {
    const char *p = *pp;
    memset(out, 0, sizeof *out);
    out->width = -1;
    for (;;) {
        if (*p == '#') { ++p; continue; } /* inert for our set */
        if (*p == '0' && out->width < 0) {
            out->zero_pad = true;
            ++p;
            continue;
        }
        break;
    }
    if (sl_ascii_isdigit((unsigned char)*p)) {
        int width = 0;
        while (sl_ascii_isdigit((unsigned char)*p)) {
            width = width * 10 + (*p - '0');
            if (width > 64) return false;
            ++p;
        }
        out->width = width;
    }
    if (*p == 'l') {
        out->is_long = true;
        ++p;
    }
    if (*p == 's' || *p == 'u' || *p == 'd' || *p == 'i' ||
        *p == '%') {
        out->conv = (*p == 'i') ? 'd' : *p;
        ++p;
        *pp = p;
        return true;
    }
    return false;
}

int dump_format_conversion_count(const char *format) {
    if (!format) return -1;
    int count = 0;
    const char *p = format;
    while (*p) {
        if (*p++ != '%') continue;
        Conversion c;
        if (!parse_conversion(&p, &c)) return -1;
        if (c.conv != '%') ++count;
    }
    return count;
}

static void append_padded_number(SlString *out, const char *digits,
                                 bool negative, const Conversion *c) {
    size_t len = strlen(digits) + (negative ? 1u : 0u);
    int pad = (c->width > 0 && (size_t)c->width > len)
                  ? c->width - (int)len
                  : 0;
    if (!c->zero_pad)
        for (int i = 0; i < pad; ++i) sl_string_push(out, ' ');
    if (negative) sl_string_push(out, '-');
    if (c->zero_pad)
        for (int i = 0; i < pad; ++i) sl_string_push(out, '0');
    sl_string_append(out, digits);
}

bool dump_format(SlString *out, const char *format,
                 const DumpArg *args, size_t arg_count) {
    if (!out || !format) return false;
    size_t next = 0;
    const char *p = format;
    while (*p) {
        if (*p != '%') {
            sl_string_push(out, *p++);
            continue;
        }
        ++p;
        Conversion c;
        if (!parse_conversion(&p, &c)) return false;
        if (c.conv == '%') {
            sl_string_push(out, '%');
            continue;
        }
        if (next >= arg_count) return false;
        const DumpArg *arg = &args[next++];
        char digits[32];
        if (c.conv == 's') {
            if (arg->kind != DUMP_ARG_STRING) return false;
            const char *s = arg->s ? arg->s : "";
            size_t len = strlen(s);
            if (c.width > 0 && (size_t)c.width > len)
                for (size_t i = len; i < (size_t)c.width; ++i)
                    sl_string_push(out, ' ');
            sl_string_append(out, s);
        } else if (c.conv == 'u') {
            if (arg->kind != DUMP_ARG_UINT &&
                arg->kind != DUMP_ARG_ULONG)
                return false;
            /* %u in the original reads a 16-bit word; every
             * caller already supplies a word/byte value. */
            snprintf(digits, sizeof digits, "%lu",
                     (unsigned long)arg->u);
            append_padded_number(out, digits, false, &c);
        } else { /* d */
            if (arg->kind != DUMP_ARG_INT) return false;
            int64_t v = arg->i;
            bool negative = v < 0;
            uint64_t mag = negative ? (uint64_t)(-v) : (uint64_t)v;
            snprintf(digits, sizeof digits, "%llu",
                     (unsigned long long)mag);
            append_padded_number(out, digits, negative, &c);
        }
    }
    return next == arg_count;
}

/* ---- helpers ---------------------------------------------------- */
void DumpLog_init(DumpLog *self) {
    memset(self, 0, sizeof *self);
    self->options = DUMP_OPT_ALL;
}

static uint16_t proto_word(const uint8_t *proto, size_t off) {
    return (uint16_t)(proto[off] | (proto[off + 1] << 8));
}
static uint32_t proto_dword(const uint8_t *proto, size_t off) {
    return (uint32_t)proto_word(proto, off) |
           ((uint32_t)proto_word(proto, off + 2) << 16);
}
static const char *format_at(const DumpTables *tables, size_t i) {
    return tables ? dump_string_table_get(&tables->formats, i)
                  : NULL;
}
static const char *tag_at(const DumpTables *tables, size_t i) {
    return tables ? dump_string_table_get(&tables->tags, i)
                  : NULL;
}

bool dump_timestamp(const DumpTables *tables, int32_t year,
                    int32_t day, int32_t time_of_day,
                    SlString *out) {
    const char *fmt = format_at(tables, 12);
    if (!fmt) return false;
    DumpArg args[3] = {dump_arg_ulong((uint32_t)year),
                       dump_arg_ulong((uint32_t)day),
                       dump_arg_ulong((uint32_t)time_of_day)};
    return dump_format(out, fmt, args, 3);
}

bool dump_species_id(const DumpTables *tables, uint32_t kind,
                     uint32_t index, uint32_t generation,
                     SlString *out) {
    const char *fmt = format_at(tables, 13);
    if (!fmt) return false;
    DumpArg args[3] = {dump_arg_uint(kind), dump_arg_uint(index),
                       dump_arg_uint(generation)};
    return dump_format(out, fmt, args, 3);
}

bool dump_orgot_id(const DumpTables *tables,
                   const uint8_t *proto, const uint8_t *member,
                   SlString *out) {
    if (!proto || !member) return true; /* empty id */
    const char *fmt = format_at(tables, 14);
    if (!fmt) return false;
    uint32_t kind = proto_dword(member, 0) == 0
                        ? DUMP_KIND_PLANT
                        : DUMP_KIND_ANIMAL;
    DumpArg args[4] = {dump_arg_uint(kind),
                       dump_arg_uint(proto[1000]),
                       dump_arg_uint(proto_word(proto, 0x3e4)),
                       dump_arg_ulong(proto_dword(member, 4))};
    return dump_format(out, fmt, args, 4);
}

bool dump_orgot_gene_string(const DumpTables *tables,
                            const uint8_t *member,
                            const uint8_t *inner, SlString *out) {
    const char *fmt = format_at(tables, 25);
    if (!fmt || !member) return false;
    DumpArg args[24];
    for (int i = 0; i < 10; ++i)
        args[i] = dump_arg_uint(member[0x1c + i]);
    if (!dump_format(out, fmt, args, 10)) return false;
    if (proto_dword(member, 0) != 0) {
        const char *fmt2 = format_at(tables, 26);
        if (!fmt2 || !inner) return false;
        for (int i = 0; i < 24; ++i)
            args[i] = dump_arg_uint(inner[0x1e + i]);
        if (!dump_format(out, fmt2, args, 24)) return false;
    }
    return true;
}

/* Common gate + line emission.  Builds timestamp, then the
 * caller-supplied outer format with tag/timestamp prepended
 * to its argument list by construction at each call site. */
static bool log_ready(const DumpLog *log, uint32_t gate) {
    return log && log->on && log->out && log->tables &&
           (gate == 0 || (log->options & gate) != 0);
}
static int emit_line(DumpLog *log, const SlString *line) {
    size_t len = line->size;
    if (len == 0 || fwrite(line->data, 1, len, log->out) != len ||
        fflush(log->out) != 0) {
        log->on = false; /* original shuts the log down */
        log->write_failed = true;
        log->write_errno = errno;
        return -1;
    }
    return 1;
}
/* Render outer format index with args; -1 on format error. */
static int write_record(DumpLog *log, size_t outer_index,
                        const DumpArg *args, size_t arg_count) {
    const char *fmt = format_at(log->tables, outer_index);
    if (!fmt) return -1;
    SlString line;
    sl_string_init(&line);
    bool ok = dump_format(&line, fmt, args, arg_count);
    int result = ok ? emit_line(log, &line) : -1;
    sl_string_free(&line);
    return result;
}
/* tag + timestamp + id prefix strings for the common shapes.
 * Caller frees the three strings.  False on format error. */
static bool record_prefix(DumpLog *log, size_t tag_index,
                          SlString *timestamp) {
    sl_string_init(timestamp);
    return tag_at(log->tables, tag_index) != NULL &&
           dump_timestamp(log->tables, log->year, log->day,
                          log->time_of_day, timestamp);
}

/* ---- writers ---------------------------------------------------- */
int dump_log_note(DumpLog *log, int note, const char *ctime_text) {
    static const size_t kMessage[7] = {3, 2, 4, 5, 6, 7, 8};
    if (note < 0 || note > 6) return 0;
    if (!log_ready(log, DUMP_OPT_NOTE)) return 0;
    const char *message = format_at(log->tables, kMessage[note]);
    if (!message) return -1;
    SlString timestamp, ctime_copy;
    if (!record_prefix(log, 0, &timestamp)) {
        sl_string_free(&timestamp);
        return -1;
    }
    sl_string_init(&ctime_copy);
    sl_string_assign(&ctime_copy, ctime_text ? ctime_text : "");
    /* Original overwrites the ctime trailing LF with NUL. */
    if (ctime_copy.size > 0 &&
        ctime_copy.data[ctime_copy.size - 1] == '\n') {
        ctime_copy.data[--ctime_copy.size] = '\0';
    }
    DumpArg args[4] = {
        dump_arg_string(tag_at(log->tables, 0)),
        dump_arg_string(sl_string_cstr(&timestamp)),
        dump_arg_string(sl_string_cstr(&ctime_copy)),
        dump_arg_string(message)};
    int result = write_record(log, 15, args, 4);
    sl_string_free(&timestamp);
    sl_string_free(&ctime_copy);
    return result;
}

int dump_history_event(DumpLog *log, uint8_t species_code,
                       const uint8_t *proto, uint32_t event_index,
                       const char *history_text) {
    if (!log_ready(log, DUMP_OPT_HIST)) return 0;
    SlString timestamp, id, payload;
    sl_string_init(&id);
    sl_string_init(&payload);
    bool ok = record_prefix(log, 1, &timestamp);
    uint32_t kind = species_code == 0xff
                        ? DUMP_KIND_NONE
                        : (species_code & 0x80) ? DUMP_KIND_ANIMAL
                                                : DUMP_KIND_PLANT;
    uint32_t index = proto ? proto[1000] : 0;
    uint32_t generation = proto ? proto_word(proto, 0x3e4) : 0;
    ok = ok && dump_species_id(log->tables, kind, index,
                               generation, &id);
    if (ok && species_code == 0xff) {
        const char *fmt = format_at(log->tables, 9);
        DumpArg args[1] = {dump_arg_string(history_text)};
        ok = fmt && dump_format(&payload, fmt, args, 1);
    } else if (ok) {
        const char *fmt = format_at(log->tables, 10);
        char name[32];
        memset(name, 0, sizeof name);
        if (proto) memcpy(name, proto + 0xc, 31);
        DumpArg args[2] = {dump_arg_string(name),
                           dump_arg_string(history_text)};
        ok = fmt && dump_format(&payload, fmt, args, 2);
    }
    int result = -1;
    if (ok) {
        DumpArg args[5] = {
            dump_arg_string(tag_at(log->tables, 1)),
            dump_arg_string(sl_string_cstr(&timestamp)),
            dump_arg_string(sl_string_cstr(&id)),
            dump_arg_uint(event_index),
            dump_arg_string(sl_string_cstr(&payload))};
        result = write_record(log, 16, args, 5);
    }
    sl_string_free(&timestamp);
    sl_string_free(&id);
    sl_string_free(&payload);
    return result;
}

int dump_populate(DumpLog *log, const uint8_t *proto,
                  uint32_t kind, bool kill) {
    if (!log_ready(log, kill ? DUMP_OPT_KILL : DUMP_OPT_POPU))
        return 0;
    SlString timestamp, id;
    sl_string_init(&id);
    bool ok = record_prefix(log, kill ? 8 : 9, &timestamp) &&
              dump_species_id(
                  log->tables, kind, proto ? proto[1000] : 0,
                  proto ? proto_word(proto, 0x3e4) : 0, &id);
    int result = -1;
    if (ok) {
        DumpArg args[4] = {
            dump_arg_string(tag_at(log->tables, kill ? 8 : 9)),
            dump_arg_string(sl_string_cstr(&timestamp)),
            dump_arg_string(sl_string_cstr(&id)),
            dump_arg_ulong(proto ? proto_dword(proto, 4) : 0)};
        result = write_record(log, 17, args, 4);
    }
    sl_string_free(&timestamp);
    sl_string_free(&id);
    return result;
}

int dump_orgot_gene(DumpLog *log, const uint8_t *proto,
                    const uint8_t *member_a,
                    const uint8_t *inner_a,
                    const uint8_t *member_b) {
    if (!log_ready(log, DUMP_OPT_GENE)) return 0;
    SlString timestamp, id_a, id_b, genes;
    sl_string_init(&id_a);
    sl_string_init(&id_b);
    sl_string_init(&genes);
    bool ok = record_prefix(log, 15, &timestamp) &&
              dump_orgot_id(log->tables, proto, member_a, &id_a) &&
              dump_orgot_id(log->tables, proto, member_b, &id_b) &&
              member_a &&
              dump_orgot_gene_string(log->tables, member_a,
                                     inner_a, &genes);
    int result = -1;
    if (ok) {
        DumpArg args[5] = {
            dump_arg_string(tag_at(log->tables, 15)),
            dump_arg_string(sl_string_cstr(&timestamp)),
            dump_arg_string(sl_string_cstr(&id_a)),
            dump_arg_string(sl_string_cstr(&id_b)),
            dump_arg_string(sl_string_cstr(&genes))};
        result = write_record(log, 27, args, 5);
    }
    sl_string_free(&timestamp);
    sl_string_free(&id_a);
    sl_string_free(&id_b);
    sl_string_free(&genes);
    return result;
}

int dump_orgot(DumpLog *log, const uint8_t *proto,
               const uint8_t *member, const uint8_t *inner,
               const uint8_t *partner,
               const uint8_t *partner_inner, int mode) {
    static const uint32_t kGate[4] = {DUMP_OPT_DIED, DUMP_OPT_LIVE,
                                      DUMP_OPT_BORN, DUMP_OPT_SEED};
    if (mode < 0 || mode > 3) return 0;
    if (!log_ready(log, kGate[mode])) return 0;
    SlString timestamp, id;
    sl_string_init(&id);
    bool ok = record_prefix(log, (size_t)(2 + mode), &timestamp) &&
              dump_orgot_id(log->tables, proto, member, &id);
    int result = -1;
    if (ok) {
        DumpArg args[4] = {
            dump_arg_string(tag_at(log->tables, (size_t)(2 + mode))),
            dump_arg_string(sl_string_cstr(&timestamp)),
            dump_arg_string(sl_string_cstr(&id)),
            dump_arg_ulong(proto ? proto_dword(proto, 4) : 0)};
        result = write_record(log, 18, args, 4);
    }
    sl_string_free(&timestamp);
    sl_string_free(&id);
    if (result != 1 || mode == 0) return result;
    /* Second line: GENE for member/partner (partner_inner is
     * unused by the original; the gene string is member's). */
    (void)partner_inner;
    if (!(log->options & DUMP_OPT_GENE)) return 1;
    int gene = dump_orgot_gene(log, proto, member, inner, partner);
    return gene == 1 ? 1 : gene;
}

int dump_orgot_sex(DumpLog *log, const uint8_t *proto,
                   const uint8_t *member_a,
                   const uint8_t *member_b, bool asexual) {
    if (!log_ready(log, asexual ? DUMP_OPT_ASEX : DUMP_OPT_MATE))
        return 0;
    SlString timestamp, id_a, id_b;
    sl_string_init(&id_a);
    sl_string_init(&id_b);
    bool ok = record_prefix(log, asexual ? 7 : 6, &timestamp) &&
              dump_orgot_id(log->tables, proto, member_a, &id_a) &&
              dump_orgot_id(log->tables, proto, member_b, &id_b);
    int result = -1;
    if (ok) {
        DumpArg args[4] = {
            dump_arg_string(tag_at(log->tables, asexual ? 7 : 6)),
            dump_arg_string(sl_string_cstr(&timestamp)),
            dump_arg_string(sl_string_cstr(&id_a)),
            dump_arg_string(sl_string_cstr(&id_b))};
        result = write_record(log, 19, args, 4);
    }
    sl_string_free(&timestamp);
    sl_string_free(&id_a);
    sl_string_free(&id_b);
    return result;
}

void dump_species_fields_from_proto(
    const uint8_t *proto, bool daily, uint8_t index,
    const uint8_t *const census_byte_buffers[7],
    const uint8_t *weight_buffer, DumpSpeciesFields *out) {
    memset(out, 0, sizeof *out);
    if (!proto) return;
    out->population = proto_dword(proto, 4);
    out->seeds = proto_dword(proto, 8);
    out->snapshot = proto_word(
        proto, (daily ? 0x2b4 : 0x188) + (size_t)index * 2);
    out->biomass = proto_word(
        proto, (daily ? 0x318 : 0x1ec) + (size_t)index * 2);
    out->selected_biomass = proto_word(
        proto, (daily ? 0x37c : 0x250) + (size_t)index * 2);
    for (int i = 0; i < 7; ++i) {
        if (census_byte_buffers && census_byte_buffers[i])
            out->census[i] = census_byte_buffers[i][index];
    }
    if (weight_buffer) {
        const uint8_t *w = weight_buffer + (size_t)index * 4;
        out->weight = (uint32_t)w[0] | ((uint32_t)w[1] << 8) |
                      ((uint32_t)w[2] << 16) |
                      ((uint32_t)w[3] << 24);
    }
}

int dump_species_data(DumpLog *log, const uint8_t *proto,
                      uint32_t kind, int mode,
                      const DumpSpeciesFields *fields) {
    static const uint32_t kGate[4] = {DUMP_OPT_DATA, DUMP_OPT_YEAR,
                                      DUMP_OPT_DELE, DUMP_OPT_CREA};
    if (mode < 0 || mode > 3) return 0;
    if (!log_ready(log, kGate[mode])) return 0;
    SlString timestamp, id, payload;
    sl_string_init(&id);
    sl_string_init(&payload);
    bool ok = record_prefix(log, (size_t)(10 + mode), &timestamp) &&
              dump_species_id(
                  log->tables, kind, proto ? proto[1000] : 0,
                  proto ? proto_word(proto, 0x3e4) : 0, &id);
    if (ok && mode < 2) {
        const char *fmt = format_at(log->tables,
                                    mode == 0 ? 20 : 21);
        DumpSpeciesFields zero;
        memset(&zero, 0, sizeof zero);
        const DumpSpeciesFields *f = fields ? fields : &zero;
        DumpArg args[13] = {
            dump_arg_ulong(f->population),
            dump_arg_ulong(f->seeds),
            dump_arg_uint(f->snapshot),
            dump_arg_uint(f->biomass),
            dump_arg_uint(f->selected_biomass),
            dump_arg_uint(f->census[0]),
            dump_arg_uint(f->census[1]),
            dump_arg_uint(f->census[2]),
            dump_arg_uint(f->census[3]),
            dump_arg_uint(f->census[4]),
            dump_arg_uint(f->census[5]),
            dump_arg_uint(f->census[6]),
            dump_arg_ulong(f->weight)};
        ok = fmt && dump_format(&payload, fmt, args, 13);
    } else if (ok) {
        const char *fmt = format_at(log->tables,
                                    mode == 2 ? 22 : 23);
        char name[32];
        memset(name, 0, sizeof name);
        if (proto) memcpy(name, proto + 0xc, 31);
        DumpArg args[1] = {dump_arg_string(name)};
        ok = fmt && dump_format(&payload, fmt, args, 1);
    }
    int result = -1;
    if (ok) {
        DumpArg args[4] = {
            dump_arg_string(tag_at(log->tables, (size_t)(10 + mode))),
            dump_arg_string(sl_string_cstr(&timestamp)),
            dump_arg_string(sl_string_cstr(&id)),
            dump_arg_string(sl_string_cstr(&payload))};
        result = write_record(log, 24, args, 4);
    }
    sl_string_free(&timestamp);
    sl_string_free(&id);
    sl_string_free(&payload);
    return result;
}

int dump_species_legend_one(DumpLog *log, const uint8_t *proto,
                            uint32_t kind) {
    if (!log_ready(log, 0)) return 0;
    SlString id;
    sl_string_init(&id);
    bool ok = tag_at(log->tables, 14) != NULL &&
              dump_species_id(
                  log->tables, kind, proto ? proto[1000] : 0,
                  proto ? proto_word(proto, 0x3e4) : 0, &id);
    int result = -1;
    if (ok) {
        char name[32];
        memset(name, 0, sizeof name);
        if (proto) memcpy(name, proto + 0xc, 31);
        DumpArg args[3] = {
            dump_arg_string(tag_at(log->tables, 14)),
            dump_arg_string(sl_string_cstr(&id)),
            dump_arg_string(name)};
        result = write_record(log, 28, args, 3);
    }
    sl_string_free(&id);
    return result;
}

int dump_species_legend(DumpLog *log,
                        const uint8_t *const zoo[32],
                        const uint8_t *const leaf[32]) {
    if (!log_ready(log, DUMP_OPT_LEGN)) return 0;
    int written = 0;
    for (int i = 0; i < 64; ++i) {
        const uint8_t *proto;
        uint32_t kind;
        if (i < 32) {
            proto = zoo ? zoo[i] : NULL;
            kind = DUMP_KIND_ANIMAL;
            if (!proto) {
                i = 31; /* original jumps to the plant pass */
                continue;
            }
        } else {
            proto = leaf ? leaf[i - 32] : NULL;
            kind = DUMP_KIND_PLANT;
            if (!proto) break; /* first empty plant slot ends it */
        }
        int result = dump_species_legend_one(log, proto, kind);
        if (result < 0) return -1;
        written += result;
    }
    return written;
}

/* ---- main-facing lifecycle (session 13) ----------------------- */

void DumpDataLog_init(DumpDataLog *self) {
    memset(self, 0, sizeof *self);
    DumpLog_init(&self->log);
    DumpTables_init(&self->tables);
    DumpStringTable_init(&self->history_texts);
    sl_string_init(&self->filename);
}
void DumpDataLog_free(DumpDataLog *self) {
    if (!self) return;
    if (self->owned_file) fclose(self->owned_file);
    DumpTables_free(&self->tables);
    DumpStringTable_free(&self->history_texts);
    sl_string_free(&self->filename);
    DumpDataLog_init(self);
}
bool dump_data_log_load_tables(DumpDataLog *self,
                               SlConstByteSpan tags_payload,
                               SlConstByteSpan formats_payload) {
    if (!self) return false;
    if (!dump_tables_parse(tags_payload, formats_payload,
                           &self->tables)) {
        self->tables_loaded = false;
        self->log.tables = NULL;
        return false;
    }
    self->tables_loaded = true;
    self->log.tables = &self->tables;
    return true;
}
bool dump_data_log_load_history_texts(DumpDataLog *self,
                                      SlConstByteSpan payload) {
    if (!self) return false;
    self->history_loaded =
        dump_string_table_parse(payload, &self->history_texts);
    return self->history_loaded;
}
const char *dump_data_log_history_text(const DumpDataLog *self,
                                       uint32_t event_index) {
    if (!self || !self->history_loaded || event_index == 0)
        return NULL;
    return dump_string_table_get(&self->history_texts,
                                 event_index - 1);
}
void dump_data_log_set_timestamp(DumpDataLog *self, int32_t year,
                                 int32_t day,
                                 int32_t time_of_day) {
    if (!self) return;
    self->log.year = year;
    self->log.day = day;
    self->log.time_of_day = time_of_day;
}
bool dump_data_log_sanitise_filename(const char *input,
                                     const char *extension,
                                     SlString *out) {
    if (!input || !*input || !out) return false;
    sl_string_clear(out);
    /* _AddFileExt 7:0x0000: ctype & 7 == 0 (not alnum) and
     * not '.' ':' '\\' -> '_'.  '/' therefore becomes '_',
     * as on DOS; exact paths use open_path instead. */
    for (const char *p = input; *p; ++p) {
        unsigned char c = (unsigned char)*p;
        bool keep = (c >= '0' && c <= '9') ||
                    (c >= 'A' && c <= 'Z') ||
                    (c >= 'a' && c <= 'z') || c == '.' ||
                    c == ':' || c == '\\';
        sl_string_push(out, keep ? (char)c : '_');
    }
    /* _AddFileExt branches [V]: a '.' cuts the name there
     * with no truncation; no '.' truncates the name to 8
     * chars (name[8] store).  A leading drive/path prefix
     * (':'/'\\') counts from the name start, as in the
     * original. */
    char *dot = strchr(out->data, '.');
    if (dot) {
        out->size = (size_t)(dot - out->data);
        out->data[out->size] = '\0';
    } else if (out->size > 8) {
        out->size = 8;
        out->data[8] = '\0';
    }
    if (!extension) extension = DUMP_DATA_LOG_EXTENSION;
    if (*extension) {
        if (extension[0] != '.') sl_string_push(out, '.');
        sl_string_append(out, extension);
    }
    return true;
}
static const char *note_ctime(const char *ctime_text,
                              char *buf, size_t buf_size) {
    if (ctime_text) return ctime_text;
    time_t now = time(NULL);
    const char *text = ctime(&now);
    if (!text) return "";
    snprintf(buf, buf_size, "%s", text);
    return buf;
}
int dump_data_log_note(DumpDataLog *self, int note,
                       const char *ctime_text) {
    if (!self) return -1;
    char buf[64];
    int result = dump_log_note(
        &self->log, note,
        note_ctime(ctime_text, buf, sizeof buf));
    if (result < 0) self->menu_on = false;
    return result;
}
int dump_data_log_close(DumpDataLog *self,
                        const char *ctime_text) {
    if (!self || !self->owned_file) {
        if (self) {
            self->menu_on = false;
            self->log.on = false;
            self->log.out = NULL;
        }
        return 0;
    }
    int note_rc = 0;
    if (self->log.on)
        note_rc = dump_data_log_note(self, DUMP_NOTE_CLOSED,
                                     ctime_text);
    /* Hunt 5: buffered write failures surface at fclose.
     * Item 7: a latched mid-run failure also fails the
     * close, even if the final note/fclose succeed. */
    if (fclose(self->owned_file) != 0 || note_rc < 0 ||
        self->log.write_failed) {
        self->owned_file = NULL;
        self->log.out = NULL;
        self->log.on = false;
        self->menu_on = false;
        return -1;
    }
    self->owned_file = NULL;
    self->log.out = NULL;
    self->log.on = false;
    self->menu_on = false;
    return 1;
}
int dump_data_log_open_path(DumpDataLog *self, const char *path,
                            uint32_t options, int32_t sim_speed,
                            const uint8_t *const zoo[32],
                            const uint8_t *const leaf[32],
                            const char *ctime_text) {
    if (!self || !path || !*path || !self->tables_loaded)
        return -1;
    if (self->owned_file)
        (void)dump_data_log_close(self, ctime_text);
    /* _gCreateOrReopenDataLogs 7:0x8d52: append bit reopens
     * at end (creating if absent); clear recreates. */
    const bool append = (options & DUMP_OPT_APPEND) != 0;
    FILE *file = sl_fopen(path, append ? "ab" : "wb");
    if (!file) {
        self->menu_on = false;
        self->log.on = false;
        self->log.out = NULL;
        return -1;
    }
    setvbuf(file, NULL, _IONBF, 0); /* _setbuf(NULL) */
    self->owned_file = file;
    self->log.out = file;
    self->log.on = true;
    self->log.options = options & 0xffffffu;
    self->log.tables = &self->tables;
    sl_string_assign(&self->filename, path);
    /* NOTE started, then paused/in-progress by sim speed
     * (7:0x8f44/7:0x8f65), then the legend.  Gated-off
     * notes (0) do not fail the open, as in the original. */
    if (dump_data_log_note(self, DUMP_NOTE_STARTED,
                           ctime_text) < 0 ||
        dump_data_log_note(
            self,
            sim_speed == 0 ? DUMP_NOTE_PAUSED
                           : DUMP_NOTE_IN_PROGRESS,
            ctime_text) < 0 ||
        dump_species_legend(&self->log, zoo, leaf) < 0) {
        fclose(file);
        self->owned_file = NULL;
        self->log.out = NULL;
        self->log.on = false;
        self->menu_on = false;
        return -1;
    }
    self->menu_on = true;
    return 1;
}
int dump_data_log_open(DumpDataLog *self, const char *dialog_name,
                       const char *extension, uint32_t options,
                       int32_t sim_speed,
                       const uint8_t *const zoo[32],
                       const uint8_t *const leaf[32],
                       const char *ctime_text) {
    if (!self) return -1;
    SlString name;
    sl_string_init(&name);
    int result = -1;
    if (dump_data_log_sanitise_filename(dialog_name, extension,
                                        &name))
        result = dump_data_log_open_path(
            self, sl_string_cstr(&name), options, sim_speed, zoo,
            leaf, ctime_text);
    sl_string_free(&name);
    return result;
}
int dump_data_log_toggle(DumpDataLog *self,
                         const char *dialog_name,
                         const char *extension, uint32_t options,
                         int32_t sim_speed,
                         const uint8_t *const zoo[32],
                         const uint8_t *const leaf[32],
                         const char *ctime_text) {
    if (!self) return -1;
    if (self->menu_on) {
        (void)dump_data_log_close(self, ctime_text);
        return 0;
    }
    return dump_data_log_open(self, dialog_name, extension,
                              options, sim_speed, zoo, leaf,
                              ctime_text) == 1
               ? 1
               : -1;
}

/* ---- Session 28 item 2: Data Log options dialog ---------- */
static const char *const kDumpLogLabels[16] = {
    "NOTE", "HIST", "DIED", "LIVE", "BORN", "SEED",
    "MATE", "ASEX", "KILL", "POPU", "DATA", "YEAR",
    "DELE", "CREA", "LEGN", "GENE"};
uint32_t DumpLogDialog_checkbox_bit(int control_id) {
    if (control_id == 0x82) return DUMP_OPT_APPEND;
    if (control_id >= 0x6d && control_id <= 0x7c)
        return 1u << (control_id - 0x6d + 1);
    return 0;
}
const char *DumpLogDialog_checkbox_label(int control_id) {
    if (control_id == 0x82) return "Append To Existing File";
    if (control_id >= 0x6d && control_id <= 0x7c)
        return kDumpLogLabels[control_id - 0x6d];
    return NULL;
}
void DumpLogDialog_init(DumpLogDialog *self, uint32_t options,
                        const char *filename) {
    if (!self) return;
    memset(self, 0, sizeof *self);
    /* Only bits 0..16 are dialog-owned; higher bits of the
     * 24-bit word pass through untouched, as in the original
     * (its writes never touch byte 2 above bit 0). */
    self->options = options & 0xffffffu;
    self->saved = self->options;
    if (filename)
        snprintf(self->filename, sizeof self->filename, "%s",
                 filename);
}
DumpLogDialogResult DumpLogDialog_click(DumpLogDialog *self,
                                        int control_id, bool ctrl) {
    if (!self || self->finished) return DumpLogDialog_None;
    if (control_id == 1) { /* Make It So */
        if (self->filename[0] == '\0')
            return DumpLogDialog_NeedName;
        self->finished = true;
        self->accepted = true;
        return DumpLogDialog_Ok;
    }
    if (control_id == 2) { /* Never Mind: restore snapshot */
        self->options = self->saved;
        self->filename[0] = '\0';
        self->finished = true;
        self->accepted = false;
        return DumpLogDialog_Cancel;
    }
    if (control_id == 0x80) { /* Select All */
        self->options |= 0x1fffeu;
        return DumpLogDialog_Changed;
    }
    if (control_id == 0x81) { /* Unselect All (append kept) */
        self->options &= ~0x1fffeu;
        return DumpLogDialog_Changed;
    }
    const uint32_t bit = DumpLogDialog_checkbox_bit(control_id);
    if (!bit) return DumpLogDialog_None;
    self->options ^= bit;
    if (ctrl && control_id != 0x82) {
        /* Ctrl arm [V]: bit ended set -> set every record
         * bit; ended clear -> clear every record bit.  The
         * append bit and bits above 16 are preserved. */
        if (self->options & bit)
            self->options |= 0x1fffeu;
        else
            self->options &= ~0x1fffeu;
    }
    return DumpLogDialog_Changed;
}

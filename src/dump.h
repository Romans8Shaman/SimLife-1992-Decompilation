/* Data-log dump format recovery (session 12 slice C).
 *
 * The original species/world "dump" is the Data Log: nine
 * _gDump* functions in seg 7 (FILE_MOD) writing tab-separated
 * text lines to a user-named file.  No format string is a DGROUP
 * literal: _gOpenDataLog (7:0x9ea0) loads two WINGALF type-4
 * string tables with _db_LoadStrings (12:0x727a) --
 *   id 2501 (0x9c5) -> far ptr seg14:0xbb56 (_gData+0x92): tags
 *   id 2502 (0x9c6) -> far ptr seg14:0xbb5a (_gData+0x96): formats
 * -- then unescapes \t \n \r \\ in place in every string.
 * _db_LoadStrings builds a far-pointer table whose entry 0 is
 * null in the running game, so string i sits at arena+4*(i+1);
 * every dump-function offset below was decoded that way and
 * cross-checked against the tag/format it selects.
 *
 * Bring-your-own-data: the tag/format text itself is NOT
 * reproduced here.  The caller loads the two type-4 payloads
 * from the user's own WINGALF.DAT/.NDX (e.g. via
 * WingalfArchive_find_payload(archive, 2501, 4, ...) and 2502)
 * and hands the payload bytes to dump_tables_parse().  All
 * writers then apply the loaded formats with a small formatter
 * covering exactly the conversions the recovered formats use
 * (%s, %#s, %u, %lu, %d and zero-padded widths such as %02u,
 * %03lu, %04lu, %02d).  %#s is the Mac-era Pascal-string
 * spelling carried in the resource; the arguments are C strings
 * (proto name at +0xc, _db_LoadStrings history text) and the
 * MS CRT __output treats the # flag as inert for %s, so it is
 * formatted as %s here.
 *
 * Line shape (every record): the outer format is one of
 * formats[15..19,24,27,28], i.e. TAG, sim timestamp
 * (formats[12]: gYear.gDay.gTimeOfDay, zero-padded), an id
 * string (species formats[13] / orgot formats[14]), then a
 * payload, tab-separated, LF-terminated, some payloads quoted.
 * Full spec table: notes/session12_dump.md.
 *
 * Return convention for writers: 1 = line written, 0 = gated
 * off / log off / invalid mode (original returns NULL),
 * -1 = write or format error.  On a write error the original
 * shuts the log down (closes file, clears _gDataLogOn, warns);
 * here the log is marked off and the caller owns closing the
 * FILE and any warning dialog.
 */
#ifndef SIMLIFE_DUMP_H
#define SIMLIFE_DUMP_H

#include "c_util.h"

/* Shared span types, same guard as render.h/menu_model.h. */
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
static inline SlStringView sl_string_view_n(const char *data,
                                            size_t size) {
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
#endif

/* Option bits, seg14:0xc978..0xc97a (3 bytes; _InitBioFile
 * 7:0x7142 defaults all three bytes to 0xff).  Bit 0 is the
 * append/reopen choice consumed by _gCreateOrReopenDataLogs,
 * not a record gate.  The remaining bits gate one record kind
 * each, in tag-table order. */
enum {
    DUMP_OPT_APPEND = 0x000001, /* reopen+append vs recreate */
    DUMP_OPT_NOTE   = 0x000002, /* tags[0]  log notes */
    DUMP_OPT_HIST   = 0x000004, /* tags[1]  history events */
    DUMP_OPT_DIED   = 0x000008, /* tags[2]  orgot died */
    DUMP_OPT_LIVE   = 0x000010, /* tags[3]  orgot loaded/live */
    DUMP_OPT_BORN   = 0x000020, /* tags[4]  orgot born */
    DUMP_OPT_SEED   = 0x000040, /* tags[5]  seed brought to life */
    DUMP_OPT_MATE   = 0x000080, /* tags[6]  mating pair */
    DUMP_OPT_ASEX   = 0x000100, /* tags[7]  asexual gestation */
    DUMP_OPT_KILL   = 0x000200, /* tags[8]  populate-kill */
    DUMP_OPT_POPU   = 0x000400, /* tags[9]  populate */
    DUMP_OPT_DATA   = 0x000800, /* tags[10] species daily data */
    DUMP_OPT_YEAR   = 0x001000, /* tags[11] species yearly data */
    DUMP_OPT_DELE   = 0x002000, /* tags[12] species deleted */
    DUMP_OPT_CREA   = 0x004000, /* tags[13] species created */
    DUMP_OPT_LEGN   = 0x008000, /* tags[14] species legend */
    DUMP_OPT_GENE   = 0x010000, /* tags[15] orgot gene lines */
    DUMP_OPT_ALL    = 0xffffff
};

/* WINGALF type-4 ids loaded by _gOpenDataLog. */
enum {
    DUMP_TAGS_WINGALF_ID = 2501,
    DUMP_FORMATS_WINGALF_ID = 2502,
    /* History texts: _InitStrings loads id 1000 to
     * seg14:0xaf6e; _gDumpHistoryEventData (7:0x7434) indexes
     * that arena at event*4, i.e. parsed string event-1 under
     * the shifted _db_LoadStrings indexing (entry 0 null). */
    DUMP_HISTORY_WINGALF_ID = 1000,
    DUMP_WINGALF_TYPE = 4,
    /* DATALOGDLGPROC (7:0x97d0) passes file type 5 to
     * _AddFileExt (7:0x0000); menu command toggling the log
     * is 0x870 (_DoCommandB -> _gShowDataLogDLOG 7:0xa3c0). */
    DUMP_DATA_LOG_FILE_TYPE = 5,
    DUMP_DATA_LOG_MENU_COMMAND = 0x870
};

/* Recovered data-log extension (session 15, supersedes the
 * session-12/13 ".LOG" hypothesis): DATALOGDLGPROC pushes
 * file type 5 at 7:0x98e0 and calls _AddFileExt 7:0x0000,
 * which builds "." (DGROUP:0x90b/0x90d) + table[type] from
 * the far-pointer table at DGROUP:0x892 (type*4, loaded at
 * 7:0x006c..0x0076 / 7:0x00bd..0x00c7).  In the supplied
 * SIMLIFEW.EXE DGROUP (NE segment 15) entry 5 points to
 * DGROUP:0x8d8, whose bytes are the three letters DTL;
 * entries 0..4 are the game/animal/plant/zoo extensions and
 * 6..11 the matching labels, entry 11 being the data-log
 * label -- a coherent table, not a coincidental string.
 * _GetDefaultFileName 7:0x0152 reads the same table's first
 * three bytes per type.  Evidence strength: direct binary
 * table read + disassembled call site; static only, not
 * oracle-verified.  See notes/session15_census_dump.md. */
#define DUMP_DATA_LOG_EXTENSION ".DTL"

/* One parsed _db_LoadStrings table: payload byte 1 is the
 * string count, strings follow at +2 as length-prefixed bytes
 * (byte 0 is unused by the loader).  Strings are owned,
 * NUL-terminated, escape-decoded copies. */
typedef struct {
    struct { char **data; size_t size, cap; } strings;
} DumpStringTable;
void DumpStringTable_init(DumpStringTable *self);
void DumpStringTable_free(DumpStringTable *self);
/* Parse one type-4 payload.  False (table left empty) on a
 * truncated/malformed payload.  Escape decoding matches
 * _gOpenDataLog exactly: \t \n \r \\ become TAB/LF/CR/backslash;
 * a backslash before any other character is dropped (the
 * character is kept); a trailing backslash is kept. */
bool dump_string_table_parse(SlConstByteSpan payload,
                             DumpStringTable *out);
static inline const char *dump_string_table_get(
    const DumpStringTable *table, size_t index) {
    if (!table || index >= table->strings.size) return NULL;
    return table->strings.data[index];
}

typedef struct {
    DumpStringTable tags;    /* id 2501, 16 strings on disc */
    DumpStringTable formats; /* id 2502, 29 strings on disc */
} DumpTables;
void DumpTables_init(DumpTables *self);
void DumpTables_free(DumpTables *self);
/* Parse both payloads and check the tables are long enough for
 * every index the writers use (tags >= 16, formats >= 29).
 * False leaves *out empty. */
bool dump_tables_parse(SlConstByteSpan tags_payload,
                       SlConstByteSpan formats_payload,
                       DumpTables *out);
/* Mac creator/type four-character codes the original copies
 * from formats[0]/formats[1] to seg14:0xc970/0xc974 for
 * _QReOpenOutputFile.  Borrowed pointers, NULL if absent. */
const char *dump_tables_creator_code(const DumpTables *tables);
const char *dump_tables_type_code(const DumpTables *tables);

/* ---- formatter ------------------------------------------------ */
/* Tagged argument for dump_format().  Only the conversions in
 * the recovered formats are supported; anything else (or an
 * argument-count/type mismatch) fails cleanly. */
typedef enum { DUMP_ARG_STRING, DUMP_ARG_UINT, DUMP_ARG_ULONG,
               DUMP_ARG_INT } DumpArgKind;
typedef struct {
    DumpArgKind kind;
    const char *s;
    uint32_t u;
    int32_t i;
} DumpArg;
static inline DumpArg dump_arg_string(const char *s) {
    DumpArg a; a.kind = DUMP_ARG_STRING; a.s = s ? s : "";
    a.u = 0; a.i = 0; return a;
}
static inline DumpArg dump_arg_uint(uint32_t u) {
    DumpArg a; a.kind = DUMP_ARG_UINT; a.s = NULL; a.u = u;
    a.i = 0; return a;
}
static inline DumpArg dump_arg_ulong(uint32_t u) {
    DumpArg a; a.kind = DUMP_ARG_ULONG; a.s = NULL; a.u = u;
    a.i = 0; return a;
}
static inline DumpArg dump_arg_int(int32_t i) {
    DumpArg a; a.kind = DUMP_ARG_INT; a.s = NULL; a.u = 0;
    a.i = i; return a;
}
/* Append format(args) to *out (initialised SlString).
 * Supports literal text, %%, %s, %#s, %u, %lu, %d, %ld and
 * zero/space-padded decimal widths (%02u, %03lu, %04lu, %02d).
 * False on an unsupported conversion or arg mismatch; *out may
 * then hold a partial prefix. */
bool dump_format(SlString *out, const char *format,
                 const DumpArg *args, size_t arg_count);
/* Count conversions dump_format would consume, or -1 if the
 * format uses an unsupported conversion.  For validating a
 * loaded table without rendering it. */
int dump_format_conversion_count(const char *format);

/* ---- log state ------------------------------------------------ */
typedef struct {
    FILE *out;               /* borrowed; NULL = no file */
    bool on;                 /* seg14:0xbdda data-log active */
    /* Latched write failure (session 23 item 7): the original
     * shuts the log down on a write error; without the latch
     * a mid-run disk-full was forgiven at close, which then
     * reported success over a truncated log. */
    bool write_failed;
    int write_errno;
    uint32_t options;        /* DUMP_OPT_* (0xc978..0xc97a) */
    const DumpTables *tables; /* borrowed, must outlive log */
    int32_t year;            /* _gYear 14:0xb41a */
    int32_t day;             /* _gDay 14:0xa948 */
    int32_t time_of_day;     /* _gTimeOfDay 14:0xa924 */
} DumpLog;
void DumpLog_init(DumpLog *self);

/* Species kind as printed in id strings: 0 = animal (zoo),
 * 1 = plant (leaf), 2 = no species (history only). */
enum { DUMP_KIND_ANIMAL = 0, DUMP_KIND_PLANT = 1,
       DUMP_KIND_NONE = 2 };

/* Render the sim timestamp (formats[12]) into *out. */
bool dump_timestamp(const DumpTables *tables, int32_t year,
                    int32_t day, int32_t time_of_day,
                    SlString *out);
/* Species id (formats[13]): kind, proto[1000] index,
 * proto+0x3e4 generation.  proto NULL renders kind/index/
 * generation as supplied with index/generation 0 -- callers
 * pass the original's zeroed values; see writers. */
bool dump_species_id(const DumpTables *tables, uint32_t kind,
                     uint32_t index, uint32_t generation,
                     SlString *out);
/* Orgot id (formats[14]) from raw records: kind is
 * (member inner dword at +0 == 0) ? plant : animal, then
 * proto index/generation, then member id dword at +4.
 * Empty string when proto or member is NULL (original). */
bool dump_orgot_id(const DumpTables *tables,
                   const uint8_t *proto, const uint8_t *member,
                   SlString *out);
/* Gene string (_gGetOrgotGeneString 7:0x83be): formats[25]
 * over member bytes +0x1c..+0x25 (10 genes), plus, when the
 * member inner pointer dword at +0 is nonzero, formats[26]
 * appended over inner bytes +0x1e..+0x35 (24 genes).
 * inner may be NULL only when the member dword is zero. */
bool dump_orgot_gene_string(const DumpTables *tables,
                            const uint8_t *member,
                            const uint8_t *inner, SlString *out);

/* ---- record writers ------------------------------------------- */
/* _gDumpLogNoteData 7:0x86ec.  note: 0 closed, 1 started,
 * 2 paused, 3 resumed, 4 in progress, 5 time reset,
 * 6 new world (formats[3..8] in that order).  ctime_text is
 * the caller's ctime() string; a trailing LF is stripped as
 * the original strips it.  Gate DUMP_OPT_NOTE. */
int dump_log_note(DumpLog *log, int note, const char *ctime_text);

/* _gDumpHistoryEventData 7:0x7434.  species_code is the
 * _RecordHistory code (0xff = no species, bit 7 = animal,
 * else plant, low 7 bits = slot); proto is the resolved
 * species proto or NULL for 0xff.  event_index is printed
 * verbatim; history_text is the loaded history string.
 * Gate DUMP_OPT_HIST. */
int dump_history_event(DumpLog *log, uint8_t species_code,
                       const uint8_t *proto, uint32_t event_index,
                       const char *history_text);

/* _gDumpPopulateData 7:0x76f4.  kill=false -> POPU record
 * (gate DUMP_OPT_POPU), kill=true -> KILL record (gate
 * DUMP_OPT_KILL).  Payload is proto population dword at +4. */
int dump_populate(DumpLog *log, const uint8_t *proto,
                  uint32_t kind, bool kill);

/* _gDumpOrgotData 7:0x78f2.  mode: 0 died, 1 live,
 * 2 born, 3 seed (gates DUMP_OPT_DIED/LIVE/BORN/SEED).
 * Payload is proto population dword at +4.  When mode != 0
 * and DUMP_OPT_GENE is set, a GENE line for member/partner
 * follows (the original's second QFPrintf); partner may be
 * NULL, rendering an empty second id.  inner/partner_inner
 * are the members' inner records for the gene string. */
int dump_orgot(DumpLog *log, const uint8_t *proto,
               const uint8_t *member, const uint8_t *inner,
               const uint8_t *partner,
               const uint8_t *partner_inner, int mode);

/* _gDumpOrgotSexData 7:0x7d06.  asexual=false -> MATE
 * (gate DUMP_OPT_MATE), true -> ASEX (gate DUMP_OPT_ASEX).
 * Ids are member_a then member_b. */
int dump_orgot_sex(DumpLog *log, const uint8_t *proto,
                   const uint8_t *member_a,
                   const uint8_t *member_b, bool asexual);

/* _gDumpOrgotGeneData 7:0x8530.  Gate DUMP_OPT_GENE.
 * Ids are member_a then member_b; the gene string is built
 * from member_a (+ its inner). */
int dump_orgot_gene(DumpLog *log, const uint8_t *proto,
                    const uint8_t *member_a,
                    const uint8_t *inner_a,
                    const uint8_t *member_b);

/* _gDumpSpeciesData 7:0x7f96 payload fields, in printed
 * order.  census bytes are health, ratio0, ratio1, ratio2,
 * sex, age, ratio3 (buffer fields 0x154/158/15c/160/150/
 * 148/14c yearly, +0x1c daily). */
typedef struct {
    uint32_t population;       /* proto dword +4 */
    uint32_t seeds;            /* proto dword +8 */
    uint32_t snapshot;         /* proto word 0x188/0x2b4 + 2*idx */
    uint32_t biomass;          /* proto word 0x1ec/0x318 + 2*idx */
    uint32_t selected_biomass; /* proto word 0x250/0x37c + 2*idx */
    uint8_t census[7];
    uint32_t weight;           /* census dword buffer 0x180/0x184 */
} DumpSpeciesFields;
/* mode: 0 daily DATA, 1 yearly YEAR, 2 deleted DELE,
 * 3 created CREA (gates DUMP_OPT_DATA/YEAR/DELE/CREA).
 * Modes 2/3 ignore fields (may be NULL) and print the proto
 * name (proto+0xc) in the quoted message payload.  An
 * out-of-range mode writes nothing (original falls through
 * with a stale payload buffer; not reproduced). */
int dump_species_data(DumpLog *log, const uint8_t *proto,
                      uint32_t kind, int mode,
                      const DumpSpeciesFields *fields);
/* Extract fields from a raw proto plus census buffers.
 * census_byte_buffers[i] is the byte buffer for census field
 * i in printed order (NULL buffer -> 0, a documented
 * deviation: the original dereferences the far pointer);
 * weight_buffer is the dword buffer (NULL -> 0).  daily
 * selects the daily proto word arrays. */
void dump_species_fields_from_proto(
    const uint8_t *proto, bool daily, uint8_t index,
    const uint8_t *const census_byte_buffers[7],
    const uint8_t *weight_buffer, DumpSpeciesFields *out);

/* _gDumpOneSpeciesLegendData 7:0x8a32: LEGN line with the
 * species id and quoted proto name.  No option gate in the
 * original (the caller gates); log must still be on. */
int dump_species_legend_one(DumpLog *log, const uint8_t *proto,
                            uint32_t kind);
/* _gDumpSpeciesLegendData 7:0x8b7c: legend lines for the
 * animal then plant proto arrays (32 slots each), gate
 * DUMP_OPT_LEGN.  Faithful early-stop: the first NULL animal
 * slot ends the animal pass; the first NULL plant slot ends
 * the whole dump.  Returns lines written, 0 if gated off,
 * -1 on error. */
int dump_species_legend(DumpLog *log,
                        const uint8_t *const zoo[32],
                        const uint8_t *const leaf[32]);

/* ---- main-facing data-log lifecycle (session 13) -------------- */
/* _gDumpLogNoteData (7:0x86ec) note codes, formats[3..8] in
 * the order closed/started/paused/resumed/in-progress/
 * time-reset/new-world as mapped in dump.c. */
enum {
    DUMP_NOTE_CLOSED = 0,
    DUMP_NOTE_STARTED = 1,
    DUMP_NOTE_PAUSED = 2,
    DUMP_NOTE_RESUMED = 3,
    DUMP_NOTE_IN_PROGRESS = 4,
    DUMP_NOTE_TIME_RESET = 5,
    DUMP_NOTE_NEW_WORLD = 6
};

/* Owning lifecycle wrapper for main/world adoption:
 * _gOpenDataLog (7:0x9ea0) + _gCreateOrReopenDataLogs
 * (7:0x8d52) + _gCloseDataLog (7:0x89aa) + _gShowDataLogDLOG
 * (7:0xa3c0).  Tables/history texts are loaded from payloads
 * the caller fetched from the user's WINGALF (type 4, ids
 * 2501/2502/1000); nothing original is embedded.  menu_on is
 * _gDataLogOn (seg14:0xb46e, the menu toggle state); log.on
 * is the active flag (seg14:0xbdda).  owned_file is closed
 * by dump_data_log_close()/free; log.out borrows it. */
typedef struct {
    DumpLog log;
    DumpTables tables;
    bool tables_loaded;
    DumpStringTable history_texts; /* id 1000 */
    bool history_loaded;
    FILE *owned_file;
    bool menu_on;
    SlString filename; /* last opened (sanitised or path) */
} DumpDataLog;
void DumpDataLog_init(DumpDataLog *self);
void DumpDataLog_free(DumpDataLog *self);
/* Parse + own the 2501/2502 payloads.  False (nothing kept)
 * on a malformed payload.  Safe to call before every open;
 * the original loads once and reuses. */
bool dump_data_log_load_tables(DumpDataLog *self,
                               SlConstByteSpan tags_payload,
                               SlConstByteSpan formats_payload);
/* Parse + own the id-1000 history payload (for HIST lines;
 * without it history records cannot be rendered and are
 * skipped by the daily wiring, never fabricated). */
bool dump_data_log_load_history_texts(DumpDataLog *self,
                                      SlConstByteSpan payload);
/* History text for an event code (parsed string event-1),
 * or NULL when not loaded / out of range / event 0. */
const char *dump_data_log_history_text(const DumpDataLog *self,
                                       uint32_t event_index);
void dump_data_log_set_timestamp(DumpDataLog *self, int32_t year,
                                 int32_t day,
                                 int32_t time_of_day);
/* _AddFileExt (7:0x0000) filename sanitise, portable form
 * [V disassembly]: every character that is not alphanumeric
 * and not '.', ':' or '\\' becomes '_'.  Then exactly one
 * of two branches: no '.' in the name -- the name is
 * truncated to 8 chars (name[8] = 0 at 7:0x00a9) and the
 * extension appended; a '.' present -- the name is cut at
 * the FIRST '.' (7:0x00b3) with NO 8-char truncation, and
 * the extension appended (so a long dotted base stays
 * long).  `extension` may carry or omit the leading dot;
 * NULL selects the recovered type-5 default
 * DUMP_DATA_LOG_EXTENSION, empty string appends nothing
 * (port option, not an original mode).  The original also
 * prefixes the cwd (sprintf formats DGROUP:0x90f/0x916);
 * the port opens relative to its cwd instead.  False on
 * empty input/output (the dialog rejects an empty name
 * before _AddFileExt; a name like ".x" yields just the
 * extension, as in the original). */
bool dump_data_log_sanitise_filename(const char *input,
                                     const char *extension,
                                     SlString *out);
/* Open at an exact path (no sanitise; CLI/headless route).
 * Requires loaded tables.  options is the 24-bit word
 * (seg14:0xc978..0xc97a, default DUMP_OPT_ALL); bit 0
 * DUMP_OPT_APPEND reopens an existing file at its end
 * (creating it if absent), clear recreates/truncates
 * (_gCreateOrReopenDataLogs 7:0x8d52).  Binary mode,
 * unbuffered, as the original's _setmode(0x4000)/_setbuf.
 * On success: NOTE started, then NOTE paused (sim_speed 0)
 * or NOTE in-progress (nonzero), then the LEGN legend for
 * zoo/leaf (either may be NULL for no species).  An already
 * open log is closed first (NOTE closed), matching
 * _gOpenDataLog.  ctime_text NULL uses time()/ctime() as
 * _gDumpLogNoteData does.  Returns 1 opened, -1 error
 * (log left off). */
int dump_data_log_open_path(DumpDataLog *self, const char *path,
                            uint32_t options, int32_t sim_speed,
                            const uint8_t *const zoo[32],
                            const uint8_t *const leaf[32],
                            const char *ctime_text);
/* Open a dialog-typed name: sanitise (above) then open.
 * This is the DATALOGDLGPROC OK route minus the cwd prefix
 * (the port opens relative to its own cwd as-is). */
int dump_data_log_open(DumpDataLog *self, const char *dialog_name,
                       const char *extension, uint32_t options,
                       int32_t sim_speed,
                       const uint8_t *const zoo[32],
                       const uint8_t *const leaf[32],
                       const char *ctime_text);
/* _gCloseDataLog (7:0x89aa): NOTE closed when active, close
 * the file, clear menu_on/active.  Returns 1 if a file was
 * closed, 0 if already closed. */
int dump_data_log_close(DumpDataLog *self, const char *ctime_text);
/* Menu command 0x870 semantics (_gShowDataLogDLOG 7:0xa3c0
 * via _DoCommandB): menu_on -> close, else open the dialog
 * name.  Returns 1 now on, 0 now off, -1 open error. */
int dump_data_log_toggle(DumpDataLog *self,
                         const char *dialog_name,
                         const char *extension, uint32_t options,
                         int32_t sim_speed,
                         const uint8_t *const zoo[32],
                         const uint8_t *const leaf[32],
                         const char *ctime_text);
/* NOTE line through the wrapper (pause/resume/time-reset/
 * new-world call sites); ctime_text NULL = time()/ctime().
 * A write error marks the log inactive and clears menu_on
 * (the original's _gShutDataLogFile path, minus its warning
 * dialog/pause, which remain the caller's). */
int dump_data_log_note(DumpDataLog *self, int note,
                       const char *ctime_text);

/* ---- Session 28 item 2: Data Log options dialog -------------
 * DATALOGDLGPROC (7:0x97d0) over NE dialog template 100
 * (170x190 dialog units, 26 items; labels/geometry read from
 * the supplied EXE resource at runtime evidence time, not
 * bundled).  Control map [V decompiled body + template]:
 *   0x65 "Path:" static, 0x68 path text, 0x69 file listbox,
 *   0x6b "Save Data Log File As:", 0x7f filename edit
 *   (EM_LIMITTEXT 0x7f), 0x82 "Append To Existing File"
 *   (bit 0), checkboxes 0x6d..0x7c = bits 1..16 in tag order
 *   NOTE HIST DIED LIVE / BORN SEED MATE ASEX /
 *   KILL POPU DATA YEAR / DELE CREA LEGN GENE,
 *   0x80 "Select All", 0x81 "Unselect All",
 *   1 "Make It So", 2 "Never Mind".
 * Semantics [V]: WM_INITDIALOG snapshots the 24-bit option
 * word (seg14:0xc978..0xc97a); a checkbox click toggles its
 * bit in place; Ctrl-click (ms_CheckKeyState(0x11)) instead
 * sets ALL record bits when the toggled bit ended set, or
 * clears all record bits when it ended clear (append bit
 * preserved either way -- the original quirk); Select All =
 * word |= 0xfffe, byte2 |= 1; Unselect All = word &= 1,
 * byte2 &= 0xfe; Append toggles bit 0 (no Ctrl arm);
 * Make It So rejects an empty filename (message box
 * "Please specify filename or Never Mind"), else sanitises
 * via _AddFileExt type 5 and ends with result 1; Never Mind
 * restores the snapshot, clears the filename and ends 0. */
typedef enum {
    DumpLogDialog_None = 0,   /* unhandled control */
    DumpLogDialog_Changed,    /* option word changed */
    DumpLogDialog_Ok,         /* Make It So, filename valid */
    DumpLogDialog_Cancel,     /* Never Mind, snapshot restored */
    DumpLogDialog_NeedName    /* Make It So, empty filename */
} DumpLogDialogResult;
typedef struct {
    uint32_t options;  /* live word (bits 0..16 used) */
    uint32_t saved;    /* WM_INITDIALOG snapshot */
    char filename[128]; /* edit 0x7f, EM_LIMITTEXT 0x7f */
    bool finished;
    bool accepted;
} DumpLogDialog;
void DumpLogDialog_init(DumpLogDialog *self, uint32_t options,
                        const char *filename);
/* One WM_COMMAND control id; ctrl = Ctrl/Option held. */
DumpLogDialogResult DumpLogDialog_click(DumpLogDialog *self,
                                        int control_id, bool ctrl);
/* Checkbox label for control 0x6d..0x7c / 0x82, else NULL.
 * Labels are the template captions (tag names). */
const char *DumpLogDialog_checkbox_label(int control_id);
/* Option bit for a checkbox control, or 0. */
uint32_t DumpLogDialog_checkbox_bit(int control_id);

#endif /* SIMLIFE_DUMP_H */

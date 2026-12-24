/* Original WINGALF type-4 string-table registry (session 29
 * item 5).  _InitStrings (decompiled) loads tables 1000-1011,
 * 1015-1018, 1021 and 14001 (_gFileIOStringPtrs; the obscured
 * immediate s_vocStopVoice+7 = 0x36b1 = 14001, contents are the
 * file-dialog strings) into _g*StringPtrs globals; other proven
 * loaders: _PickMapColor 19, _OpenCensusGraph 1012,
 * _OpenCensusGenePool 1013, _OpenEvaluation 1020,
 * _OpenGeneOrder 1022, _SelectScenarioDialog 1019,
 * _AboutDialog 1700, _gOpenDataLog 2501/2502, _QCvtErr2PStr
 * 20001, _QWarnDialog 13002 (titles) + 12001 (system/program
 * error), and the 11001/13001/13003 file-error families named
 * by _QWarnDialog's code ranges.  Table 1014 (climate labels)
 * has no loader xref found; it is registered so the climate
 * panel can use it, and the inventory keeps that caveat.
 *
 * Indexing: _db_LoadStrings builds a far-pointer table whose
 * entry 0 is NULL and entry i (i >= 1) is parsed string i-1
 * (proven shift, session 28 item 4).  orig_string() takes the
 * original ptr index.  Strings come from the user's own data
 * at runtime; nothing is baked in.  Without data every lookup
 * returns NULL and callers keep their readable fallback. */
#ifndef SIMLIFE_ORIG_STRINGS_H
#define SIMLIFE_ORIG_STRINGS_H

#include <stdbool.h>
#include <stddef.h>

#include "dump.h" /* DumpStringTable, SlConstByteSpan */

#define ORIG_STRINGS_MAX_TABLES 40

typedef struct {
    struct {
        int table_id;
        DumpStringTable table;
        bool loaded;
    } slots[ORIG_STRINGS_MAX_TABLES];
    int loaded_count; /* tables successfully parsed */
    int entry_count;  /* entries across loaded tables */
} OrigStrings;

void OrigStrings_init(OrigStrings *self);
void OrigStrings_free(OrigStrings *self);

/* Provider: fetch WINGALF payload (type, index); false when
 * absent.  Same shape as the scenario/gDefs provider. */
typedef bool (*OrigStringsProvider)(void *ctx, int type, int index,
                                    SlConstByteSpan *out);

/* Load every proven table the provider can supply.  Returns
 * the number of tables loaded.  Safe to call again (reloads). */
int OrigStrings_load(OrigStrings *self, OrigStringsProvider provider,
                     void *ctx);

/* Original ptr-index lookup: ptr_index >= 1 reads parsed
 * string ptr_index-1.  NULL when the table/entry is absent. */
const char *OrigStrings_get(const OrigStrings *self, int table_id,
                            int ptr_index);
/* Lookup with readable fallback when data is absent/empty. */
const char *OrigStrings_or(const OrigStrings *self, int table_id,
                           int ptr_index, const char *fallback);
/* Parsed entry count for a table, -1 when not loaded. */
int OrigStrings_count(const OrigStrings *self, int table_id);
/* True when table_id is a proven original string table. */
bool OrigStrings_is_proven_table(int table_id);

#endif /* SIMLIFE_ORIG_STRINGS_H */

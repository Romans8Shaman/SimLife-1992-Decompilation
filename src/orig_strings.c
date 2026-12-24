/* Session 29 item 5: see orig_strings.h. */
#include "orig_strings.h"

#include <string.h>

/* Proven type-4 tables and their original loaders:
 * 19 _PickMapColor; 1000 _gHistoryStringPtrs; 1001
 * _gNewsFlashStringPtrs; 1002 _gErrStringPtrs; 1003
 * _gPhysicsStringPtrs; 1004 _gStatusStringPtrs; 1005/1006
 * unnamed _InitStrings globals (0x0c54/0x0c58, phenotype
 * description fragments); 1007 _gBlabStringPtrs; 1008
 * _gMiscStringPtrs; 1009 _gWorldStringPtrs; 1010
 * _gWebStringPtrs; 1011 _gAnGeneStringPtrs; 1012
 * _OpenCensusGraph; 1013 _OpenCensusGenePool; 1014 climate
 * labels (no loader xref found -- registered, caveated);
 * 1015 _gPlGeneStringPtrs; 1016 _gMortStringPtrs; 1017
 * _gPopStringPtrs; 1018 _gVarStringPtrs; 1019
 * _SelectScenarioDialog; 1020 _OpenEvaluation; 1021 tool
 * names (_InitStrings 0x0c5c global); 1022 _OpenGeneOrder;
 * 1700 _AboutDialog credits; 2501/2502 _gOpenDataLog;
 * 11001/12001/13001/13002/13003 _QWarnDialog families;
 * 14001 _gFileIOStringPtrs; 20001 _QCvtErr2PStr. */
static const int kProvenTables[] = {
    19,    1000,  1001,  1002,  1003,  1004,  1005,  1006,
    1007,  1008,  1009,  1010,  1011,  1012,  1013,  1014,
    1015,  1016,  1017,  1018,  1019,  1020,  1021,  1022,
    1700,  2501,  2502,  11001, 12001, 13001, 13002, 13003,
    14001, 20001,
};

bool OrigStrings_is_proven_table(int table_id) {
    for (size_t i = 0; i < sizeof kProvenTables / sizeof kProvenTables[0];
         ++i)
        if (kProvenTables[i] == table_id) return true;
    return false;
}

void OrigStrings_init(OrigStrings *self) {
    memset(self, 0, sizeof *self);
    for (int i = 0; i < ORIG_STRINGS_MAX_TABLES; ++i)
        DumpStringTable_init(&self->slots[i].table);
}

void OrigStrings_free(OrigStrings *self) {
    for (int i = 0; i < ORIG_STRINGS_MAX_TABLES; ++i) {
        DumpStringTable_free(&self->slots[i].table);
        self->slots[i].table_id = 0;
        self->slots[i].loaded = false;
    }
    self->loaded_count = 0;
    self->entry_count = 0;
}

int OrigStrings_load(OrigStrings *self, OrigStringsProvider provider,
                     void *ctx) {
    if (!self || !provider) return 0;
    OrigStrings_free(self);
    for (int i = 0; i < ORIG_STRINGS_MAX_TABLES; ++i)
        DumpStringTable_init(&self->slots[i].table);
    int slot = 0;
    for (size_t t = 0;
         t < sizeof kProvenTables / sizeof kProvenTables[0] &&
         slot < ORIG_STRINGS_MAX_TABLES;
         ++t) {
        SlConstByteSpan payload;
        if (!provider(ctx, 4, kProvenTables[t], &payload)) continue;
        DumpStringTable table;
        DumpStringTable_init(&table);
        if (!dump_string_table_parse(payload, &table)) {
            DumpStringTable_free(&table);
            continue;
        }
        self->slots[slot].table_id = kProvenTables[t];
        self->slots[slot].table = table;
        self->slots[slot].loaded = true;
        ++slot;
        ++self->loaded_count;
        self->entry_count += (int)table.strings.size;
    }
    return self->loaded_count;
}

static const DumpStringTable *find_table(const OrigStrings *self,
                                         int table_id) {
    if (!self) return NULL;
    for (int i = 0; i < ORIG_STRINGS_MAX_TABLES; ++i)
        if (self->slots[i].loaded &&
            self->slots[i].table_id == table_id)
            return &self->slots[i].table;
    return NULL;
}

const char *OrigStrings_get(const OrigStrings *self, int table_id,
                            int ptr_index) {
    if (ptr_index < 1) return NULL;
    const DumpStringTable *table = find_table(self, table_id);
    if (!table) return NULL;
    return dump_string_table_get(table, (size_t)(ptr_index - 1));
}

const char *OrigStrings_or(const OrigStrings *self, int table_id,
                           int ptr_index, const char *fallback) {
    const char *s = OrigStrings_get(self, table_id, ptr_index);
    return s && s[0] ? s : fallback;
}

int OrigStrings_count(const OrigStrings *self, int table_id) {
    const DumpStringTable *table = find_table(self, table_id);
    return table ? (int)table->strings.size : -1;
}

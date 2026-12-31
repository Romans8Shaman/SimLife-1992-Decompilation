/* See help_viewer.h for provenance, format recovery, and limits. */
#include "help_viewer.h"

#include <stdlib.h>
#include <string.h>

static uint16_t rd16(SlConstByteSpan b, size_t o) {
    return (uint16_t)(b.data[o] | (b.data[o + 1] << 8));
}
static uint32_t rd32(SlConstByteSpan b, size_t o) {
    return (uint32_t)rd16(b, o) | ((uint32_t)rd16(b, o + 2) << 16);
}
static bool fail(SlString *error, const char *msg) {
    if (error) sl_string_assign(error, msg);
    return false;
}

void WinHelpEntry_init(WinHelpEntry *self) {
    sl_string_init(&self->name);
    self->offset = 0;
    self->reserved = 0;
    self->used = 0;
    self->flags = 0;
}
void WinHelpEntry_free(WinHelpEntry *self) {
    sl_string_free(&self->name);
    WinHelpEntry_init(self);
}
void WinHelpFile_init(WinHelpFile *self) {
    sl_bytes_init(&self->data);
    SL_VEC_INIT(self->entries);
    self->directory_offset = 0;
}
void WinHelpFile_free(WinHelpFile *self) {
    for (size_t i = 0; i < self->entries.size; ++i)
        WinHelpEntry_free(&self->entries.data[i]);
    SL_VEC_FREE(self->entries);
    sl_bytes_free(&self->data);
    WinHelpFile_init(self);
}

/* B-tree header fields shared by the directory and |CONTEXT. */
typedef struct {
    size_t page_size;
    uint16_t total_pages;
    uint16_t levels;
    uint32_t total_entries;
    char structure[17];
} BTreeHeader;

static bool btree_header(SlConstByteSpan data, BTreeHeader *out) {
    if (data.size < 38) return false;
    if (rd16(data, 0) != WINHELP_BTREE_MAGIC) return false;
    out->page_size = (size_t)data.data[5] * 256u;
    if (out->page_size == 0) return false;
    memcpy(out->structure, data.data + 6, 16);
    out->structure[16] = '\0';
    out->total_pages = rd16(data, 30);
    out->levels = rd16(data, 32);
    out->total_entries = rd32(data, 34);
    if (out->total_pages == 0) return false;
    if (38 + (size_t)out->total_pages * out->page_size > data.size)
        return false;
    return true;
}

/* Internal-file header at `offset` in the whole file. */
static bool internal_header(SlConstByteSpan file, size_t offset,
                            uint32_t *reserved, uint32_t *used,
                            uint8_t *flags) {
    /* 64-bit compares: offset + 9 + used wraps size_t on
     * 32-bit hosts for lying fields (sweep 4). */
    if ((uint64_t)offset + 9 > file.size) return false;
    *reserved = rd32(file, offset);
    *used = rd32(file, offset + 4);
    *flags = file.data[offset + 8];
    if ((uint64_t)offset + 9 + *used > file.size) return false;
    return true;
}

bool winhelp_parse(SlConstByteSpan bytes, WinHelpFile *out,
                   SlString *error) {
    if (bytes.size < 16) return fail(error, "help file too small");
    if (rd32(bytes, 0) != WINHELP_MAGIC)
        return fail(error, "bad WinHelp magic");
    const uint32_t dir_off = rd32(bytes, 4);
    if (rd32(bytes, 12) != bytes.size)
        return fail(error, "WinHelp size field mismatch");
    uint32_t reserved = 0, used = 0;
    uint8_t flags = 0;
    if (!internal_header(bytes, dir_off, &reserved, &used, &flags))
        return fail(error, "directory offset out of range");
    const SlConstByteSpan dir_data =
        sl_const_byte_span(bytes.data + dir_off + 9, used);
    BTreeHeader hdr;
    if (!btree_header(dir_data, &hdr))
        return fail(error, "bad directory B-tree header");
    if (strcmp(hdr.structure, "z4") != 0)
        return fail(error, "unexpected directory B-tree structure");

    WinHelpFile result;
    WinHelpFile_init(&result);
    result.directory_offset = dir_off;
    sl_bytes_append(&result.data, bytes.data, bytes.size);

    for (uint16_t pg = 0; pg < hdr.total_pages; ++pg) {
        const size_t p = 38 + (size_t)pg * hdr.page_size;
        const uint16_t unused = rd16(dir_data, p);
        const uint16_t count = rd16(dir_data, p + 2);
        size_t q = p + 8;
        /* Tentative leaf parse; commit only if the page proves to
         * be a leaf (entries fit, consumed + unused == page size,
         * every offset a valid internal-file header). */
        WinHelpEntry *tentative = NULL;
        size_t tentative_size = 0, tentative_cap = 0;
        bool leaf = true;
        for (uint16_t i = 0; i < count && leaf; ++i) {
            size_t end = q;
            while (end < p + hdr.page_size && dir_data.data[end] != 0)
                ++end;
            if (end >= p + hdr.page_size || end == q ||
                end + 5 > p + hdr.page_size) {
                leaf = false;
                break;
            }
            for (size_t c = q; c < end; ++c) {
                if (dir_data.data[c] < 0x20 || dir_data.data[c] > 0x7e) {
                    leaf = false;
                    break;
                }
            }
            if (!leaf) break;
            WinHelpEntry entry;
            WinHelpEntry_init(&entry);
            sl_string_assign_n(&entry.name, (const char *)dir_data.data + q,
                               end - q);
            entry.offset = rd32(dir_data, end + 1);
            if (!internal_header(bytes, entry.offset, &entry.reserved,
                                 &entry.used, &entry.flags)) {
                WinHelpEntry_free(&entry);
                leaf = false;
                break;
            }
            if (tentative_size == tentative_cap) {
                tentative_cap = tentative_cap ? tentative_cap * 2 : 16;
                tentative = (WinHelpEntry *)sl_realloc(
                    tentative, tentative_cap * sizeof *tentative);
            }
            tentative[tentative_size++] = entry;
            q = end + 5;
        }
        if (leaf && (q - p) + unused != hdr.page_size) leaf = false;
        if (leaf) {
            for (size_t i = 0; i < tentative_size; ++i)
                SL_VEC_PUSH(result.entries, tentative[i]);
        } else {
            for (size_t i = 0; i < tentative_size; ++i)
                WinHelpEntry_free(&tentative[i]);
        }
        free(tentative);
    }
    if (result.entries.size != hdr.total_entries) {
        WinHelpFile_free(&result);
        return fail(error, "directory entry count mismatch");
    }
    if (out) {
        WinHelpFile_free(out);
        *out = result;
    } else {
        WinHelpFile_free(&result);
    }
    return true;
}

const WinHelpEntry *winhelp_find(const WinHelpFile *self,
                                 const char *name) {
    for (size_t i = 0; i < self->entries.size; ++i)
        if (sl_string_eq(&self->entries.data[i].name, name))
            return &self->entries.data[i];
    return NULL;
}

SlConstByteSpan winhelp_entry_data(const WinHelpFile *self,
                                   const WinHelpEntry *entry) {
    if (!self || !entry ||
        (uint64_t)entry->offset + 9 + entry->used > self->data.size)
        return sl_const_byte_span(NULL, 0);
    return sl_const_byte_span(self->data.data + entry->offset + 9,
                              entry->used);
}

static bool lz77_run(SlConstByteSpan in, size_t target, bool exact,
                     SlBytes *out, size_t *consumed) {
    SlBytes result;
    sl_bytes_init(&result);
    size_t i = 0;
    while (i < in.size && (target == 0 || result.size < target)) {
        const uint8_t ctrl = in.data[i++];
        for (int bit = 0; bit < 8; ++bit) {
            if (target != 0 && result.size >= target) break;
            if (i >= in.size) {
                /* Input exhausted mid-control-byte: only valid
                 * when the exact target was already reached, or
                 * when no exact size was demanded (block form:
                 * the stream simply ends). */
                if (!exact || (target != 0 && result.size == target))
                    goto done;
                sl_bytes_free(&result);
                return false;
            }
            if (((ctrl >> bit) & 1u) == 0) {
                sl_bytes_push(&result, in.data[i++]);
            } else {
                if (i + 2 > in.size) {
                    sl_bytes_free(&result);
                    return false;
                }
                const uint8_t b1 = in.data[i];
                const uint8_t b2 = in.data[i + 1];
                i += 2;
                const size_t length = (size_t)(b2 >> 4) + 3;
                /* Session-15 correction: distance is the
                 * 12-bit field plus one. */
                const size_t distance =
                    (((size_t)(b2 & 0x0f) << 8) | b1) + 1;
                if (distance > result.size) {
                    sl_bytes_free(&result);
                    return false;
                }
                for (size_t k = 0; k < length; ++k) {
                    if (target != 0 && result.size >= target) break;
                    sl_bytes_push(&result,
                                  result.data[result.size - distance]);
                }
            }
        }
    }
done:
    if (exact) {
        if (result.size != target) {
            sl_bytes_free(&result);
            return false;
        }
        if (i != in.size) {
            sl_bytes_free(&result);
            return false;
        }
    }
    if (consumed) *consumed = i;
    if (out) {
        sl_bytes_free(out);
        *out = result;
    } else {
        sl_bytes_free(&result);
    }
    return true;
}

bool winhelp_lz77_decompress(SlConstByteSpan in, size_t expected_size,
                             SlBytes *out) {
    return lz77_run(in, expected_size, true, out, NULL);
}

bool winhelp_lz77_decompress_prefix(SlConstByteSpan in,
                                    size_t target_size, SlBytes *out,
                                    size_t *consumed) {
    if (target_size == 0) return false;
    return lz77_run(in, target_size, false, out, consumed);
}

/* Decompress a whole block payload (input may end mid-group). */
static bool lz77_decompress_block(SlConstByteSpan in, SlBytes *out) {
    return lz77_run(in, 0, false, out, NULL);
}

bool winhelp_fonts(const WinHelpFile *self, WinHelpFonts *out) {
    const WinHelpEntry *entry;
    SlConstByteSpan data;
    size_t faces, descriptors, names_off, desc_off, i;
    if (!self || !out) return false;
    entry = winhelp_find(self, "|FONT");
    if (!entry) return false;
    data = winhelp_entry_data(self, entry);
    if (data.size < 8) return false;
    faces = rd16(data, 0);
    descriptors = rd16(data, 2);
    names_off = rd16(data, 4);
    desc_off = rd16(data, 6);
    if (faces > WINHELP_MAX_FONT_FACES ||
        descriptors > WINHELP_MAX_FONT_DESCRIPTORS ||
        names_off + faces * 20 > data.size ||
        desc_off + descriptors * 11 > data.size)
        return false;
    memset(out, 0, sizeof *out);
    out->face_count = faces;
    out->descriptor_count = descriptors;
    for (i = 0; i < faces; ++i) {
        memcpy(out->faces[i], data.data + names_off + i * 20,
               20);
        out->faces[i][19] = '\0';
    }
    for (i = 0; i < descriptors; ++i) {
        const uint8_t *d = data.data + desc_off + i * 11;
        memcpy(out->descriptors[i].raw, d, 11);
        out->descriptors[i].face_index = d[0];
        out->descriptors[i].size_halfpoints = d[1];
    }
    return true;
}
bool winhelp_system_info(const WinHelpFile *self,
                         WinHelpSystemInfo *out) {
    const WinHelpEntry *entry = winhelp_find(self, "|SYSTEM");
    if (!entry || entry->used < 8) return false;
    const SlConstByteSpan data = winhelp_entry_data(self, entry);
    if (rd16(data, 0) != WINHELP_SYSTEM_MAGIC) return false;
    WinHelpSystemInfo info;
    memset(&info, 0, sizeof info);
    info.word0 = rd16(data, 0);
    info.word1 = rd16(data, 2);
    info.used = entry->used;
    info.minor = info.word1;
    info.major = rd16(data, 4);
    if (info.minor > 16 && data.size >= 12) {
        info.flags = rd16(data, 10);
        size_t o = 12;
        while (o + 4 <= data.size) {
            const uint16_t type = rd16(data, o);
            const uint16_t size = rd16(data, o + 2);
            if (o + 4 + size > data.size) break;
            if (type == 3 && size >= 4) {
                info.has_contents = true;
                info.contents_offset = rd32(data, o + 4);
            }
            o += 4 + (size_t)size;
        }
    }
    *out = info;
    return true;
}

bool winhelp_system_title(const WinHelpFile *self, SlString *out) {
    const WinHelpEntry *entry = winhelp_find(self, "|SYSTEM");
    if (!entry || entry->used < 12) return false;
    const SlConstByteSpan data = winhelp_entry_data(self, entry);
    if (rd16(data, 0) != WINHELP_SYSTEM_MAGIC) return false;
    const uint16_t minor = rd16(data, 2);
    if (minor <= 16) {
        size_t end = 12;
        while (end < data.size && data.data[end] != 0) ++end;
        sl_string_assign_n(out, (const char *)data.data + 12,
                           end - 12);
        return true;
    }
    size_t o = 12;
    while (o + 4 <= data.size) {
        const uint16_t type = rd16(data, o);
        const uint16_t size = rd16(data, o + 2);
        if (o + 4 + size > data.size) return false;
        if (type == 1) {
            size_t len = size;
            if (len > 0 && data.data[o + 4 + len - 1] == 0) --len;
            sl_string_assign_n(out, (const char *)data.data + o + 4,
                               len);
            return true;
        }
        o += 4 + (size_t)size;
    }
    return false;
}

void WinHelpContextMap_init(WinHelpContextMap *self) {
    SL_VEC_INIT(self->entries);
}
void WinHelpContextMap_free(WinHelpContextMap *self) {
    SL_VEC_FREE(self->entries);
    WinHelpContextMap_init(self);
}

bool winhelp_ctxomap_parse(const WinHelpFile *self,
                           WinHelpContextMap *out) {
    const WinHelpEntry *entry = winhelp_find(self, "|CTXOMAP");
    if (!entry || entry->used < 2) return false;
    const SlConstByteSpan data = winhelp_entry_data(self, entry);
    const uint16_t count = rd16(data, 0);
    if (entry->used != 2 + (size_t)count * 8) return false;
    WinHelpContextMap result;
    WinHelpContextMap_init(&result);
    for (uint16_t i = 0; i < count; ++i) {
        WinHelpContextEntry e;
        e.context_id = rd32(data, 2 + (size_t)i * 8);
        e.topic_raw_offset = rd32(data, 6 + (size_t)i * 8);
        SL_VEC_PUSH(result.entries, e);
    }
    if (out) {
        WinHelpContextMap_free(out);
        *out = result;
    } else {
        WinHelpContextMap_free(&result);
    }
    return true;
}

int64_t winhelp_ctxomap_lookup(const WinHelpContextMap *map,
                               uint32_t context_id) {
    for (size_t i = 0; i < map->entries.size; ++i)
        if (map->entries.data[i].context_id == context_id)
            return (int64_t)map->entries.data[i].topic_raw_offset;
    return -1;
}

void WinHelpContextBTree_init(WinHelpContextBTree *self) {
    SL_VEC_INIT(self->entries);
}
void WinHelpContextBTree_free(WinHelpContextBTree *self) {
    SL_VEC_FREE(self->entries);
    WinHelpContextBTree_init(self);
}

bool winhelp_context_btree_parse(const WinHelpFile *self,
                                 WinHelpContextBTree *out) {
    const WinHelpEntry *entry = winhelp_find(self, "|CONTEXT");
    if (!entry) return false;
    const SlConstByteSpan data = winhelp_entry_data(self, entry);
    BTreeHeader hdr;
    if (!btree_header(data, &hdr)) return false;
    if (strcmp(hdr.structure, "L4") != 0) return false;
    WinHelpContextBTree result;
    WinHelpContextBTree_init(&result);
    for (uint16_t pg = 0; pg < hdr.total_pages; ++pg) {
        const size_t p = 38 + (size_t)pg * hdr.page_size;
        const uint16_t unused = rd16(data, p);
        const uint16_t count = rd16(data, p + 2);
        const size_t consumed = 8 + (size_t)count * 8;
        if (consumed > hdr.page_size ||
            consumed + unused != hdr.page_size)
            continue; /* index page */
        for (uint16_t i = 0; i < count; ++i) {
            WinHelpContextBTreeEntry e;
            e.key = rd32(data, p + 8 + (size_t)i * 8);
            e.topic_raw_offset = rd32(data, p + 12 + (size_t)i * 8);
            SL_VEC_PUSH(result.entries, e);
        }
    }
    if (result.entries.size != hdr.total_entries) {
        WinHelpContextBTree_free(&result);
        return false;
    }
    if (out) {
        WinHelpContextBTree_free(out);
        *out = result;
    } else {
        WinHelpContextBTree_free(&result);
    }
    return true;
}

WinHelpTopicOffset winhelp_topic_offset_decode(uint32_t raw) {
    WinHelpTopicOffset o;
    o.block = raw / WINHELP_TOPICOFFSET_STRIDE;
    o.char_count = raw % WINHELP_TOPICOFFSET_STRIDE;
    return o;
}

bool winhelp_context_name_hash(const char *name, uint32_t *out) {
    if (!name || !out) return false;
    if (name[0] == '\0') {
        *out = 1;
        return true;
    }
    uint32_t hash = 0;
    for (const unsigned char *p = (const unsigned char *)name; *p;
         ++p) {
        uint32_t value;
        if (*p >= '1' && *p <= '9') value = (uint32_t)(*p - '0');
        else if (*p == '0') value = 10;
        else if (*p == '.') value = 12;
        else if (*p == '_') value = 13;
        else if (*p >= 'A' && *p <= 'Z')
            value = 17u + (uint32_t)(*p - 'A');
        else if (*p >= 'a' && *p <= 'z')
            value = 17u + (uint32_t)(*p - 'a');
        else return false;
        hash = hash * 43u + value;
    }
    *out = hash;
    return true;
}

void WinHelpPhrases_init(WinHelpPhrases *self) {
    SL_VEC_INIT(self->phrases);
    self->lz77 = false;
}
void WinHelpPhrases_free(WinHelpPhrases *self) {
    for (size_t i = 0; i < self->phrases.size; ++i)
        sl_string_free(&self->phrases.data[i]);
    SL_VEC_FREE(self->phrases);
    WinHelpPhrases_init(self);
}

/* Try one phrases layout: header_words u16s after the count, then
 * count+1 offsets.  Plain: strings in place.  LZ77: header word 1
 * is the decompressed size, header word 2 is zero, and the area
 * after the offset table decompresses to that size. */
static bool phrases_try(SlConstByteSpan data, bool lz77,
                        WinHelpPhrases *result) {
    if (data.size < 4) return false;
    const uint16_t count = rd16(data, 0);
    if (rd16(data, 2) != 256) return false;
    const size_t header_words = lz77 ? 3 : 1;
    const size_t table_off = 2 + header_words * 2;
    const size_t table_end = table_off + ((size_t)count + 1) * 2;
    if (table_end > data.size) return false;
    const uint16_t first = rd16(data, table_off);
    const uint16_t last = rd16(data, table_off + (size_t)count * 2);
    for (uint16_t i = 0; i < count; ++i) {
        if (rd16(data, table_off + (size_t)i * 2) >
            rd16(data, table_off + ((size_t)i + 1) * 2))
            return false;
    }
    SlBytes area;
    sl_bytes_init(&area);
    size_t area_base = 0; /* offset value that maps to area[0] */
    if (lz77) {
        const uint16_t decompressed_size = rd16(data, 4);
        if (rd16(data, 6) != 0) return false;
        if ((size_t)(last - first) != decompressed_size) return false;
        if (table_end - 8 != first) return false;
        if (!winhelp_lz77_decompress(
                sl_const_byte_span(data.data + table_end,
                                   data.size - table_end),
                decompressed_size, &area))
            return false;
        area_base = first;
    } else {
        if ((size_t)last + 4 != data.size) return false;
        if (table_end - 4 != first) return false;
        sl_bytes_append(&area, data.data, data.size);
        /* Plain offsets are relative to data-4 (see header). */
        area_base = (size_t)-4;
    }
    for (uint16_t i = 0; i < count; ++i) {
        const size_t a = (size_t)rd16(data, table_off + (size_t)i * 2) -
                         area_base;
        const size_t b =
            (size_t)rd16(data, table_off + ((size_t)i + 1) * 2) -
            area_base;
        if (a > b || b > area.size) {
            sl_bytes_free(&area);
            return false;
        }
        SlString phrase;
        sl_string_init(&phrase);
        sl_string_assign_n(&phrase, (const char *)area.data + a, b - a);
        SL_VEC_PUSH(result->phrases, phrase);
    }
    sl_bytes_free(&area);
    result->lz77 = lz77;
    return true;
}

bool winhelp_phrases_parse(const WinHelpFile *self,
                           WinHelpPhrases *out) {
    const WinHelpEntry *entry = winhelp_find(self, "|Phrases");
    if (!entry) return false;
    const SlConstByteSpan data = winhelp_entry_data(self, entry);
    for (int form = 0; form < 2; ++form) {
        WinHelpPhrases result;
        WinHelpPhrases_init(&result);
        if (phrases_try(data, form == 1, &result)) {
            if (out) {
                WinHelpPhrases_free(out);
                *out = result;
            } else {
                WinHelpPhrases_free(&result);
            }
            return true;
        }
        WinHelpPhrases_free(&result);
    }
    return false;
}

bool winhelp_phrase_expand(const WinHelpPhrases *phrases,
                           SlConstByteSpan stored,
                           size_t expected_size, SlBytes *out) {
    /* Decompression-bomb cap (sweep 4): a 4 KB stored stream of
     * 2-byte codes naming one 60 KB phrase expanded to 120 MB,
     * bounded only by the file-controlled expected_size.  A
     * single topic record's text is far below 16 MiB in any
     * real help file (both disc files: whole |TOPIC < 240 KB). */
    if (expected_size > 16u * 1024u * 1024u) {
        sl_bytes_clear(out);
        return false;
    }
    SlBytes result;
    sl_bytes_init(&result);
    size_t i = 0;
    while (i < stored.size) {
        const uint8_t c = stored.data[i++];
        if (c == 0 || c >= 15) {
            if (result.size >= expected_size) {
                sl_bytes_free(&result);
                return false;
            }
            sl_bytes_push(&result, c);
        } else {
            if (i >= stored.size || !phrases) {
                sl_bytes_free(&result);
                return false;
            }
            const size_t code =
                (size_t)(c - 1) * 256u + stored.data[i++];
            const size_t index = code / 2;
            if (index >= phrases->phrases.size) {
                sl_bytes_free(&result);
                return false;
            }
            const SlString *phrase = &phrases->phrases.data[index];
            /* Reject before appending: expected_size is file-
             * controlled, and a long phrase repeated by short
             * codes must not expand unboundedly past it. */
            if (phrase->size > expected_size - result.size ||
                (code % 2 != 0 &&
                 phrase->size == expected_size - result.size)) {
                sl_bytes_free(&result);
                return false;
            }
            sl_bytes_append(&result, phrase->data, phrase->size);
            if (code % 2 != 0) sl_bytes_push(&result, ' ');
        }
        if (result.size > expected_size) {
            sl_bytes_free(&result);
            return false;
        }
    }
    if (result.size != expected_size) {
        sl_bytes_free(&result);
        return false;
    }
    if (out) {
        sl_bytes_free(out);
        *out = result;
    } else {
        sl_bytes_free(&result);
    }
    return true;
}

bool winhelp_topic_record_header(SlConstByteSpan topic_stream,
                                 size_t offset,
                                 WinHelpTopicRecordHeader *out) {
    if (offset + 20 > topic_stream.size) return false;
    for (int i = 0; i < 5; ++i)
        out->word[i] = rd32(topic_stream, offset + (size_t)i * 4);
    return true;
}

/* Topic geometry from |SYSTEM: block size and compression. */
static bool topic_geometry(const WinHelpFile *self, bool *hc30,
                           uint32_t *block_size, bool *lz77) {
    WinHelpSystemInfo sys;
    if (!winhelp_system_info(self, &sys)) return false;
    if (sys.minor <= 16) {
        *hc30 = true;
        *block_size = 2048;
        *lz77 = false;
        return true;
    }
    *hc30 = false;
    switch (sys.flags) {
    case 0: *block_size = 4096; *lz77 = false; return true;
    case 4: *block_size = 4096; *lz77 = true; return true;
    case 8: *block_size = 2048; *lz77 = true; return true;
    default: return false;
    }
}

bool winhelp_topic_first_block(const WinHelpFile *self, bool lz77_arg,
                               SlBytes *out) {
    (void)lz77_arg; /* legacy; form comes from |SYSTEM */
    const WinHelpEntry *entry = winhelp_find(self, "|TOPIC");
    if (!entry || entry->used < 12) return false;
    bool hc30 = false, lz77 = false;
    uint32_t block_size = 0;
    if (!topic_geometry(self, &hc30, &block_size, &lz77))
        return false;
    const SlConstByteSpan data = winhelp_entry_data(self, entry);
    size_t payload = data.size - 12;
    if (payload > block_size - 12) payload = block_size - 12;
    const SlConstByteSpan block =
        sl_const_byte_span(data.data + 12, payload);
    if (lz77) return lz77_decompress_block(block, out);
    SlBytes result;
    sl_bytes_init(&result);
    sl_bytes_append(&result, block.data, block.size);
    if (out) {
        sl_bytes_free(out);
        *out = result;
    } else {
        sl_bytes_free(&result);
    }
    return true;
}

/* --- Document ------------------------------------------------ */

void WinHelpHotspot_init(WinHelpHotspot *self) {
    memset(self, 0, sizeof *self);
    sl_string_init(&self->macro);
    sl_string_init(&self->file_name);
    sl_string_init(&self->window_name);
}
void WinHelpHotspot_free(WinHelpHotspot *self) {
    sl_string_free(&self->macro);
    sl_string_free(&self->file_name);
    sl_string_free(&self->window_name);
    WinHelpHotspot_init(self);
}
void WinHelpPicture_init(WinHelpPicture *self) {
    memset(self, 0, sizeof *self);
    self->picture_number = -1;
    sl_string_init(&self->internal_name);
    sl_string_init(&self->object_text);
    sl_string_init(&self->object_dll);
    sl_string_init(&self->object_verb);
    sl_string_init(&self->object_params);
    sl_string_init(&self->block_text);
}
void WinHelpPicture_free(WinHelpPicture *self) {
    sl_string_free(&self->internal_name);
    sl_string_free(&self->object_text);
    sl_string_free(&self->object_dll);
    sl_string_free(&self->object_verb);
    sl_string_free(&self->object_params);
    sl_string_free(&self->block_text);
    WinHelpPicture_init(self);
}
void WinHelpTopic_init(WinHelpTopic *self) {
    memset(self, 0, sizeof *self);
    sl_string_init(&self->title);
    sl_string_init(&self->plain_text);
    SL_VEC_INIT(self->macros);
    SL_VEC_INIT(self->hotspots);
    SL_VEC_INIT(self->pictures);
    SL_VEC_INIT(self->record_refs);
    SL_VEC_INIT(self->record_plain_offsets);
    self->browse_prev = -1;
    self->browse_next = -1;
}
void WinHelpTopic_free(WinHelpTopic *self) {
    sl_string_free(&self->title);
    sl_string_free(&self->plain_text);
    for (size_t i = 0; i < self->macros.size; ++i)
        sl_string_free(&self->macros.data[i]);
    SL_VEC_FREE(self->macros);
    for (size_t i = 0; i < self->hotspots.size; ++i)
        WinHelpHotspot_free(&self->hotspots.data[i]);
    SL_VEC_FREE(self->hotspots);
    for (size_t i = 0; i < self->pictures.size; ++i)
        WinHelpPicture_free(&self->pictures.data[i]);
    SL_VEC_FREE(self->pictures);
    SL_VEC_FREE(self->record_refs);
    SL_VEC_FREE(self->record_plain_offsets);
    WinHelpTopic_init(self);
}
void WinHelpKeyword_init(WinHelpKeyword *self) {
    sl_string_init(&self->keyword);
    SL_VEC_INIT(self->topic_refs);
    self->set = -1;
}
void WinHelpKeyword_free(WinHelpKeyword *self) {
    sl_string_free(&self->keyword);
    SL_VEC_FREE(self->topic_refs);
    WinHelpKeyword_init(self);
}
void WinHelpDocument_init(WinHelpDocument *self) {
    memset(self, 0, sizeof *self);
    WinHelpFile_init(&self->file);
    sl_bytes_init(&self->joined);
    WinHelpPhrases_init(&self->phrases);
    WinHelpContextMap_init(&self->ctxomap);
    WinHelpContextBTree_init(&self->context);
    SL_VEC_INIT(self->tomap);
    SL_VEC_INIT(self->keywords);
    SL_VEC_INIT(self->topics);
    SL_VEC_INIT(self->config_macros);
    SL_VEC_INIT(self->keyword_list_names);
    SL_VEC_INIT(self->window_names);
    SL_VEC_INIT(self->catalog_offsets);
    SL_VEC_INIT(self->titles);
    SL_VEC_INIT(self->keyword_maps);
    SL_VEC_INIT(self->mvindex_directory);
    SL_VEC_INIT(self->tabs);
    SL_VEC_INIT(self->print_topics);
    self->index_show = -1;
}
void WinHelpDocument_free(WinHelpDocument *self) {
    WinHelpFile_free(&self->file);
    sl_bytes_free(&self->joined);
    WinHelpPhrases_free(&self->phrases);
    WinHelpContextMap_free(&self->ctxomap);
    WinHelpContextBTree_free(&self->context);
    SL_VEC_FREE(self->tomap);
    for (size_t i = 0; i < self->keywords.size; ++i)
        WinHelpKeyword_free(&self->keywords.data[i]);
    SL_VEC_FREE(self->keywords);
    for (size_t i = 0; i < self->topics.size; ++i)
        WinHelpTopic_free(&self->topics.data[i]);
    SL_VEC_FREE(self->topics);
    for (size_t i = 0; i < self->config_macros.size; ++i)
        sl_string_free(&self->config_macros.data[i]);
    SL_VEC_FREE(self->config_macros);
    for (size_t i = 0; i < self->keyword_list_names.size; ++i)
        sl_string_free(&self->keyword_list_names.data[i]);
    SL_VEC_FREE(self->keyword_list_names);
    for (size_t i = 0; i < self->window_names.size; ++i)
        sl_string_free(&self->window_names.data[i]);
    SL_VEC_FREE(self->window_names);
    SL_VEC_FREE(self->catalog_offsets);
    for (size_t i = 0; i < self->titles.size; ++i)
        WinHelpTitleEntry_free(&self->titles.data[i]);
    SL_VEC_FREE(self->titles);
    SL_VEC_FREE(self->keyword_maps);
    for (size_t i = 0; i < self->mvindex_directory.size; ++i)
        WinHelpMvIndexDirEntry_free(&self->mvindex_directory.data[i]);
    SL_VEC_FREE(self->mvindex_directory);
    for (size_t i = 0; i < self->tabs.size; ++i)
        WinHelpTab_free(&self->tabs.data[i]);
    SL_VEC_FREE(self->tabs);
    SL_VEC_FREE(self->print_topics);
    WinHelpDocument_init(self);
}

/* Compressed integers in LinkData1 (see header comment). */
static bool rd_cushort(SlConstByteSpan d, size_t *pos, uint32_t *out) {
    if (*pos >= d.size) return false;
    const uint8_t b = d.data[(*pos)++];
    if ((b & 1u) == 0) {
        *out = b / 2u;
        return true;
    }
    if (*pos >= d.size) return false;
    *out = b / 2u + 128u * d.data[(*pos)++];
    return true;
}
static bool rd_cshort(SlConstByteSpan d, size_t *pos, int32_t *out) {
    uint32_t v = 0;
    const size_t save = *pos;
    if (*pos >= d.size) return false;
    const bool odd = (d.data[*pos] & 1u) != 0;
    if (!rd_cushort(d, pos, &v)) {
        *pos = save;
        return false;
    }
    *out = (int32_t)v - (odd ? 16384 : 64);
    return true;
}
static bool rd_clong(SlConstByteSpan d, size_t *pos, int64_t *out) {
    if (*pos + 2 > d.size) return false;
    const uint16_t w = rd16(d, *pos);
    *pos += 2;
    if ((w & 1u) == 0) {
        *out = (int64_t)(w / 2u) - 16384;
        return true;
    }
    if (*pos + 2 > d.size) return false;
    const uint16_t hi = rd16(d, *pos);
    *pos += 2;
    *out = (int64_t)(w / 2u) + (int64_t)32768 * hi - 67108864;
    return true;
}

/* Paragraph-info block; optional fields are validated and
 * skipped (alignment/metrics are the renderer's, and no disc
 * record sets any flag bit). */
static bool parse_paragraph_info(SlConstByteSpan d, size_t *pos) {
    if (*pos + 6 > d.size) return false;
    const uint16_t bits = rd16(d, *pos + 4);
    *pos += 6;
    /* Bits 0x2000/0x4000 are MediaView paragraph flags with no
     * optional field (session 29 item 6: every MVB paragraph
     * carries one or both, and the standard optional fields
     * for the low bits then consume exactly).  0x1000/0x8000
     * remain undocumented and rejected. */
    if (bits & 0x9000u) return false;
    int64_t lv = 0;
    int32_t sv = 0;
    uint32_t uv = 0;
    if ((bits & 0x0001u) && !rd_clong(d, pos, &lv)) return false;
    for (uint16_t bit = 0x0002u; bit <= 0x0040u; bit <<= 1) {
        if ((bits & bit) && !rd_cshort(d, pos, &sv)) return false;
    }
    if (bits & 0x0100u) { /* border: flags + i16 width */
        if (*pos + 3 > d.size) return false;
        *pos += 3;
    }
    if (bits & 0x0200u) { /* tab stops */
        if (!rd_cshort(d, pos, &sv) || sv < 0) return false;
        for (int32_t i = 0; i < sv; ++i) {
            if (!rd_cushort(d, pos, &uv)) return false;
            if ((uv & 0x4000u) && !rd_cushort(d, pos, &uv))
                return false;
        }
    }
    return true;
}

/* ---- Session 30 item 3: MVB completion parsers ---- */

void WinHelpTitleEntry_init(WinHelpTitleEntry *self) {
    memset(self, 0, sizeof *self);
    sl_string_init(&self->title);
}
void WinHelpTitleEntry_free(WinHelpTitleEntry *self) {
    sl_string_free(&self->title);
    WinHelpTitleEntry_init(self);
}
void WinHelpMvIndexDirEntry_init(WinHelpMvIndexDirEntry *self) {
    memset(self, 0, sizeof *self);
    sl_string_init(&self->word);
    self->block_id = -1;
}
void WinHelpMvIndexDirEntry_free(WinHelpMvIndexDirEntry *self) {
    sl_string_free(&self->word);
    WinHelpMvIndexDirEntry_init(self);
}
void WinHelpTab_init(WinHelpTab *self) {
    memset(self, 0, sizeof *self);
    sl_string_init(&self->label);
    sl_string_init(&self->macro);
    sl_string_init(&self->tooltip);
}
void WinHelpTab_free(WinHelpTab *self) {
    sl_string_free(&self->label);
    sl_string_free(&self->macro);
    sl_string_free(&self->tooltip);
    WinHelpTab_init(self);
}

/* Trim spaces/tabs/CR/LF at both ends of a span into out. */
static void assign_trimmed(SlString *out, const char *s, size_t n) {
    while (n > 0 && (s[0] == ' ' || s[0] == '\t' || s[0] == '\r' ||
                     s[0] == '\n')) {
        ++s;
        --n;
    }
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t' ||
                     s[n - 1] == '\r' || s[n - 1] == '\n'))
        --n;
    sl_string_assign_n(out, s, n);
}

/* Classify a type-5 embedded-object command:
 * "dll, verb, `params'" (params may be empty).  Disc forms:
 * VERMONT1 DBB001 bitmaps, VERMONT1 LINE rules, VRX1 BLOCK
 * headings, simlife_toc contents.  Anything else is OTHER
 * with its parts still recorded; nothing is executed. */
static void classify_object(WinHelpPicture *pic) {
    pic->object_kind = WINHELP_OBJECT_OTHER;
    const char *cmd = sl_string_cstr(&pic->object_text);
    const char *comma1 = strchr(cmd, ',');
    if (!comma1) {
        assign_trimmed(&pic->object_dll, cmd, strlen(cmd));
        return;
    }
    assign_trimmed(&pic->object_dll, cmd, (size_t)(comma1 - cmd));
    const char *rest = comma1 + 1;
    const char *comma2 = strchr(rest, ',');
    if (!comma2) {
        assign_trimmed(&pic->object_verb, rest, strlen(rest));
        return;
    }
    assign_trimmed(&pic->object_verb, rest,
                   (size_t)(comma2 - rest));
    const char *params = comma2 + 1;
    while (*params == ' ' || *params == '\t') ++params;
    if (*params == '`') {
        ++params;
        const char *end = strchr(params, '\'');
        if (end)
            sl_string_assign_n(&pic->object_params, params,
                               (size_t)(end - params));
        else
            sl_string_assign(&pic->object_params, params);
    } else {
        assign_trimmed(&pic->object_params, params,
                       strlen(params));
    }
    const char *verb = sl_string_cstr(&pic->object_verb);
    const char *dll = sl_string_cstr(&pic->object_dll);
    if (strcmp(verb, "simlife_toc") == 0) {
        pic->object_kind = WINHELP_OBJECT_TOC;
    } else if (strcmp(verb, "LINE") == 0) {
        pic->object_kind = WINHELP_OBJECT_LINE;
        /* Params: 0,thickness,R,G,B,percent,0,0/10 (disc). */
        int fields[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        const char *p = sl_string_cstr(&pic->object_params);
        for (int i = 0; i < 8 && *p; ++i) {
            char *end = NULL;
            const long v = strtol(p, &end, 10);
            if (end == p) break;
            fields[i] = (int)v;
            p = end;
            if (*p == ',') ++p;
        }
        pic->line_thickness = fields[1] > 0 ? fields[1] : 1;
        for (int i = 0; i < 3; ++i) {
            int c = fields[2 + i];
            if (c < 0) c = 0;
            if (c > 255) c = 255;
            pic->line_rgb[i] = (uint8_t)c;
        }
        pic->line_percent = fields[5];
    } else if (strcmp(verb, "BLOCK") == 0) {
        pic->object_kind = WINHELP_OBJECT_BLOCK;
        /* Params: level, heading text (disc: "1, TEXT "). */
        const char *p = sl_string_cstr(&pic->object_params);
        const char *comma = strchr(p, ',');
        if (comma)
            assign_trimmed(&pic->block_text, comma + 1,
                           strlen(comma + 1));
        else
            assign_trimmed(&pic->block_text, p, strlen(p));
    } else if (pic->internal_name.size > 0 ||
               strncmp(verb, "DBB", 3) == 0) {
        pic->object_kind = WINHELP_OBJECT_BITMAP;
    }
    (void)dll;
}

/* |SYSTEM extras: type-4 config macros, type-14 keyword
 * list names, type-8 secondary window names, type-6 main
 * window name.  Tolerant: a malformed record stops the
 * scan, it does not reject the document (the records are
 * text data; structural entries below are strict). */
static void parse_system_extras(WinHelpDocument *doc) {
    const WinHelpEntry *entry = winhelp_find(&doc->file, "|SYSTEM");
    if (!entry) return;
    const SlConstByteSpan data = winhelp_entry_data(&doc->file, entry);
    if (data.size < 12 || rd16(data, 2) <= 16) return;
    size_t o = 12;
    while (o + 4 <= data.size) {
        const uint16_t type = rd16(data, o);
        const uint16_t size = rd16(data, o + 2);
        if (o + 4 + size > data.size) break;
        const uint8_t *rec = data.data + o + 4;
        if (type == 4 && size > 0) {
            SlString macro;
            sl_string_init(&macro);
            size_t len = size;
            if (len > 0 && rec[len - 1] == 0) --len;
            sl_string_assign_n(&macro, (const char *)rec, len);
            if (macro.size > 0)
                SL_VEC_PUSH(doc->config_macros, macro);
            else
                sl_string_free(&macro);
        } else if (type == 14) {
            /* |nKWBTREE\0 |nKWMAP\0 u16 |nKWDATA\0 u8 name\0
             * (name field is a reused fixed buffer on disc;
             * the first NUL string is the list name). */
            size_t q = 0;
            int set = -1;
            for (int part = 0; part < 3 && q < size; ++part) {
                size_t end = q;
                while (end < size && rec[end] != 0) ++end;
                if (part == 0 && end - q >= 2 && rec[q] == '|' &&
                    rec[q + 1] >= '0' && rec[q + 1] <= '4')
                    set = rec[q + 1] - '0';
                q = end + 1;
                if (part == 1) q += 2; /* u16 between names */
            }
            if (set >= 0 && q < size) {
                ++q; /* u8 before the name */
                size_t end = q;
                while (end < size && rec[end] != 0) ++end;
                while ((int)doc->keyword_list_names.size <= set) {
                    SlString empty;
                    sl_string_init(&empty);
                    SL_VEC_PUSH(doc->keyword_list_names, empty);
                }
                sl_string_assign_n(
                    &doc->keyword_list_names.data[set],
                    (const char *)rec + q, end - q);
            }
        } else if ((type == 8 || type == 6) && size > 2) {
            /* u16 id, NUL-terminated window name. */
            size_t end = 2;
            while (end < size && rec[end] != 0) ++end;
            if (end > 2 && end < size) {
                SlString name;
                sl_string_init(&name);
                sl_string_assign_n(&name, (const char *)rec + 2,
                                   end - 2);
                SL_VEC_PUSH(doc->window_names, name);
            }
        }
        o += 4 + (size_t)size;
    }
}

/* |CATALOG: 44-byte header + monotonic u32 TOPICOFFSETs. */
static bool parse_catalog(WinHelpDocument *doc, SlString *error) {
    const WinHelpEntry *entry = winhelp_find(&doc->file, "|CATALOG");
    if (!entry) return true;
    const SlConstByteSpan data = winhelp_entry_data(&doc->file, entry);
    if (data.size < 44 || (data.size - 44) % 4 != 0)
        return fail(error, "bad |CATALOG size");
    for (int i = 0; i < 4; ++i)
        doc->catalog_header[i] = rd16(data, (size_t)i * 2);
    uint32_t prev = 0;
    for (size_t o = 44; o + 4 <= data.size; o += 4) {
        const uint32_t off = rd32(data, o);
        if (doc->catalog_offsets.size > 0 && off <= prev)
            return fail(error, "|CATALOG offsets not increasing");
        prev = off;
        SL_VEC_PUSH(doc->catalog_offsets, off);
    }
    doc->has_catalog = true;
    return true;
}

/* |TTLBTREE: "Lz" B-tree, leaf {u32 offset, NUL title}. */
static bool parse_titles(WinHelpDocument *doc, SlString *error) {
    const WinHelpEntry *entry = winhelp_find(&doc->file, "|TTLBTREE");
    if (!entry) return true;
    const SlConstByteSpan data = winhelp_entry_data(&doc->file, entry);
    BTreeHeader hdr;
    if (!btree_header(data, &hdr) ||
        strcmp(hdr.structure, "Lz") != 0)
        return fail(error, "bad |TTLBTREE header");
    for (uint16_t pg = 0; pg < hdr.total_pages; ++pg) {
        const size_t p = 38 + (size_t)pg * hdr.page_size;
        const uint16_t unused = rd16(data, p);
        const uint16_t count = rd16(data, p + 2);
        size_t q = p + 8;
        size_t tentative = 0;
        bool leaf = true;
        for (uint16_t i = 0; i < count && leaf; ++i) {
            if (q + 5 > p + hdr.page_size) { leaf = false; break; }
            size_t end = q + 4;
            while (end < p + hdr.page_size && data.data[end] != 0)
                ++end;
            if (end >= p + hdr.page_size) { leaf = false; break; }
            q = end + 1;
            ++tentative;
        }
        if (!leaf || (q - p) + unused != hdr.page_size)
            continue; /* index page */
        q = p + 8;
        for (size_t i = 0; i < tentative; ++i) {
            WinHelpTitleEntry te;
            WinHelpTitleEntry_init(&te);
            te.offset = rd32(data, q);
            size_t end = q + 4;
            while (data.data[end] != 0) ++end;
            sl_string_assign_n(&te.title,
                               (const char *)data.data + q + 4,
                               end - (q + 4));
            SL_VEC_PUSH(doc->titles, te);
            q = end + 1;
        }
    }
    if (doc->titles.size != hdr.total_entries)
        return fail(error, "|TTLBTREE entry count mismatch");
    return true;
}

/* |nKWMAP: u16 count + {u32 first keyword index, u16 page}. */
static bool parse_keyword_maps(WinHelpDocument *doc,
                               SlString *error) {
    for (int set = 0; set < 5; ++set) {
        char name[16];
        snprintf(name, sizeof name, "|%dKWMAP", set);
        const WinHelpEntry *entry = winhelp_find(&doc->file, name);
        if (!entry) continue;
        const SlConstByteSpan data =
            winhelp_entry_data(&doc->file, entry);
        if (data.size < 2) return fail(error, "bad |nKWMAP size");
        const uint16_t count = rd16(data, 0);
        if (data.size != 2 + (size_t)count * 6)
            return fail(error, "bad |nKWMAP size");
        uint32_t prev = 0;
        for (uint16_t i = 0; i < count; ++i) {
            WinHelpKeywordMapEntry e;
            e.set = set;
            e.first_index = rd32(data, 2 + (size_t)i * 6);
            e.page = rd16(data, 6 + (size_t)i * 6);
            if (i > 0 && e.first_index <= prev)
                return fail(error, "|nKWMAP not increasing");
            if (e.page != i)
                return fail(error, "|nKWMAP page sequence");
            prev = e.first_index;
            SL_VEC_PUSH(doc->keyword_maps, e);
        }
    }
    return true;
}

/* |MVINDEX header + sparse directory page (see header
 * comment).  The directory page is the first page starting
 * with u16 2 followed by a front-coded entry chain that
 * consumes the page up to FF padding; on disc that is
 * page 3.  Posting bitstreams are not decoded. */
static bool parse_mvindex(WinHelpDocument *doc, SlString *error) {
    const WinHelpEntry *entry = winhelp_find(&doc->file, "|MVINDEX");
    if (!entry) return true;
    const SlConstByteSpan data = winhelp_entry_data(&doc->file, entry);
    if (data.size == 0 || data.size % 2048 != 0)
        return fail(error, "bad |MVINDEX size");
    doc->has_mvindex = true;
    doc->mvindex_pages = data.size / 2048;
    for (int i = 0; i < 18; ++i)
        doc->mvindex_header[i] = rd16(data, (size_t)i * 2);
    for (size_t pg = 1; pg < doc->mvindex_pages; ++pg) {
        const size_t base = pg * 2048;
        if (rd16(data, base) != 2) continue;
        /* Tentative directory parse for this page. */
        struct { WinHelpMvIndexDirEntry *data; size_t size, cap; }
            tentative;
        SL_VEC_INIT(tentative);
        SlString prev;
        sl_string_init(&prev);
        size_t q = base + 2;
        bool ok = true;
        int prev_id = -1;
        while (q < base + 2048 && data.data[q] != 0xff) {
            const uint8_t fc = data.data[q];
            if ((fc & 0x80u) == 0) { ok = false; break; }
            const size_t prefix = (fc >> 4) & 7u;
            const size_t suffix = fc & 0x0fu;
            if (suffix == 0 || prefix > prev.size ||
                q + 1 + suffix + 2 > base + 2048 ||
                data.data[q + 1 + suffix] != 0) {
                ok = false;
                break;
            }
            WinHelpMvIndexDirEntry de;
            WinHelpMvIndexDirEntry_init(&de);
            sl_string_append_n(&de.word, sl_string_cstr(&prev),
                               prefix);
            sl_string_append_n(
                &de.word, (const char *)data.data + q + 1, suffix);
            de.block_id = data.data[q + 2 + suffix];
            if (de.block_id <= prev_id ||
                (tentative.size > 0 &&
                 strcmp(sl_string_cstr(&de.word),
                        sl_string_cstr(
                            &tentative.data[tentative.size - 1]
                                 .word)) <= 0)) {
                WinHelpMvIndexDirEntry_free(&de);
                ok = false;
                break;
            }
            prev_id = de.block_id;
            sl_string_assign(&prev, sl_string_cstr(&de.word));
            SL_VEC_PUSH(tentative, de);
            q += 3 + suffix;
        }
        sl_string_free(&prev);
        /* Directory page: entries then FF padding to page end,
         * at least a handful of entries. */
        if (ok && tentative.size >= 8) {
            while (q < base + 2048 && data.data[q] == 0xff) ++q;
            if (q == base + 2048) {
                for (size_t i = 0; i < tentative.size; ++i)
                    SL_VEC_PUSH(doc->mvindex_directory,
                                tentative.data[i]);
                SL_VEC_FREE(tentative);
                return true;
            }
        }
        for (size_t i = 0; i < tentative.size; ++i)
            WinHelpMvIndexDirEntry_free(&tentative.data[i]);
        SL_VEC_FREE(tentative);
    }
    return fail(error, "|MVINDEX directory page not found");
}

/* words.txt: CRLF word list; count non-empty lines. */
static void parse_fts_words(WinHelpDocument *doc) {
    const WinHelpEntry *entry = winhelp_find(&doc->file, "words.txt");
    if (!entry) return;
    const SlConstByteSpan data = winhelp_entry_data(&doc->file, entry);
    size_t count = 0;
    bool in_line = false;
    for (size_t i = 0; i < data.size; ++i) {
        if (data.data[i] == '\n') {
            if (in_line) ++count;
            in_line = false;
        } else if (data.data[i] != '\r') {
            in_line = true;
        }
    }
    if (in_line) ++count;
    doc->fts_word_count = count;
}

/* init INI text: [Tabs] TabN="label","macro","tooltip",
 * [Toc] StartAtLevel, [Index] Show, [Print Topics] List.
 * Tolerant text parse; unknown lines are ignored. */
static bool ini_quoted(const char **pp, SlString *out) {
    const char *p = *pp;
    while (*p == ' ' || *p == '\t' || *p == ',') ++p;
    if (*p != '"') return false;
    ++p;
    const char *end = strchr(p, '"');
    if (!end) return false;
    sl_string_assign_n(out, p, (size_t)(end - p));
    *pp = end + 1;
    return true;
}
static void parse_init(WinHelpDocument *doc) {
    const WinHelpEntry *entry = winhelp_find(&doc->file, "init");
    if (!entry) return;
    const SlConstByteSpan data = winhelp_entry_data(&doc->file, entry);
    if (data.size == 0) return;
    SlString text;
    sl_string_init(&text);
    sl_string_assign_n(&text, (const char *)data.data, data.size);
    char section[32] = "";
    /* Owned text, mutated in place below (line splitting). */
    char *cursor = text.data;
    while (cursor && *cursor) {
        char *line = cursor;
        char *nl = strchr(line, '\n');
        if (nl) { *nl = '\0'; cursor = nl + 1; }
        else cursor = NULL;
        const size_t llen = strlen(line);
        if (llen > 0 && line[llen - 1] == '\r')
            line[llen - 1] = '\0';
        while (*line == ' ' || *line == '\t') ++line;
        if (line[0] == '[') {
            const char *end = strchr(line, ']');
            if (end && (size_t)(end - line - 1) < sizeof section) {
                memcpy(section, line + 1,
                       (size_t)(end - line - 1));
                section[end - line - 1] = '\0';
            }
            continue;
        }
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char *value = eq + 1;
        if (strcmp(section, "Tabs") == 0 &&
            strncmp(line, "Tab", 3) == 0 && line[3] >= '1' &&
            line[3] <= '9') {
            WinHelpTab tab;
            WinHelpTab_init(&tab);
            const char *p = value;
            if (ini_quoted(&p, &tab.label) &&
                ini_quoted(&p, &tab.macro)) {
                ini_quoted(&p, &tab.tooltip);
                SL_VEC_PUSH(doc->tabs, tab);
            } else {
                WinHelpTab_free(&tab);
            }
        } else if (strcmp(section, "Toc") == 0 &&
                   strcmp(line, "StartAtLevel") == 0) {
            doc->toc_start_level = sl_atoi_clamped(value);
        } else if (strcmp(section, "Index") == 0 &&
                   strcmp(line, "Show") == 0) {
            doc->index_show = sl_atoi_clamped(value);
        } else if (strcmp(section, "Print Topics") == 0 &&
                   strcmp(line, "List") == 0) {
            const char *p = value;
            while (*p) {
                char *end = NULL;
                const long v = strtol(p, &end, 10);
                if (end == p) break;
                SL_VEC_PUSH(doc->print_topics, (int)v);
                p = end;
                if (*p == ',') ++p;
            }
        }
    }
    sl_string_free(&text);
}

typedef struct {
    WinHelpDocument *doc;
    WinHelpTopic *topic;
    SlConstByteSpan data1;
    size_t pos1;
    SlConstByteSpan data2; /* expanded strings */
    size_t str_pos;
    size_t strings_total;
    size_t strings_used;
    int64_t open_hotspot; /* index into topic->hotspots, or -1 */
    size_t picture_hotspots;
} RecordParse;

static void close_hotspot(RecordParse *rp) {
    if (rp->open_hotspot >= 0) {
        WinHelpHotspot *h =
            &rp->topic->hotspots.data[(size_t)rp->open_hotspot];
        h->text_end = rp->topic->plain_text.size;
        rp->open_hotspot = -1;
    }
}

static bool next_string(RecordParse *rp) {
    if (rp->strings_used >= rp->strings_total) return false;
    size_t end = rp->str_pos;
    while (end < rp->data2.size && rp->data2.data[end] != 0) ++end;
    sl_string_append_n(&rp->topic->plain_text,
                       (const char *)rp->data2.data + rp->str_pos,
                       end - rp->str_pos);
    rp->str_pos = end < rp->data2.size ? end + 1 : end;
    ++rp->strings_used;
    return true;
}

static void start_hotspot(RecordParse *rp, uint8_t code,
                          WinHelpHotspotKind kind, bool external,
                          bool underlined, uint32_t target) {
    close_hotspot(rp);
    WinHelpHotspot h;
    WinHelpHotspot_init(&h);
    h.kind = kind;
    h.code = code;
    h.external = external;
    h.underlined = underlined;
    h.target = target;
    h.text_start = rp->topic->plain_text.size;
    h.text_end = h.text_start;
    SL_VEC_PUSH(rp->topic->hotspots, h);
    rp->open_hotspot = (int64_t)rp->topic->hotspots.size - 1;
    ++rp->doc->hotspot_count;
}

/* Command stream until 0xFF; strings and commands alternate. */
static bool parse_command_stream(RecordParse *rp) {
    for (;;) {
        if (!next_string(rp)) return false;
        if (rp->pos1 >= rp->data1.size) return false;
        const uint8_t code = rp->data1.data[rp->pos1++];
        const size_t avail = rp->data1.size - rp->pos1;
        switch (code) {
        case 0xff:
            close_hotspot(rp);
            return true;
        case 0x20: /* vfld marker */
            if (avail < 4) return false;
            rp->pos1 += 4;
            break;
        case 0x21: /* dtype marker */
            if (avail < 2) return false;
            rp->pos1 += 2;
            break;
        case 0x80: /* font change */
            if (avail < 2) return false;
            rp->pos1 += 2;
            ++rp->doc->font_change_count;
            break;
        case 0x81:
            close_hotspot(rp);
            sl_string_push(&rp->topic->plain_text, '\n');
            break;
        case 0x82:
            close_hotspot(rp);
            sl_string_append(&rp->topic->plain_text, "\n\n");
            ++rp->doc->paragraph_end_count;
            break;
        case 0x83:
            sl_string_push(&rp->topic->plain_text, '\t');
            break;
        case 0x86:
        case 0x87:
        case 0x88: { /* picture / embedded object */
            if (avail < 1) return false;
            WinHelpPicture pic;
            WinHelpPicture_init(&pic);
            pic.code = code;
            pic.type = rp->data1.data[rp->pos1++];
            pic.text_offset = rp->topic->plain_text.size;
            int64_t size = 0;
            if (!rd_clong(rp->data1, &rp->pos1, &size) || size < 0)
                goto pic_fail;
            if (pic.type == 0x22) {
                uint32_t nh = 0;
                if (!rd_cushort(rp->data1, &rp->pos1, &nh) ||
                    nh > 0xffffu)
                    goto pic_fail;
                pic.hotspot_count = (uint16_t)nh;
                rp->picture_hotspots += nh;
            }
            if ((size_t)size > rp->data1.size - rp->pos1)
                goto pic_fail;
            if (pic.type == 3 || pic.type == 0x22) {
                if (size < 2) goto pic_fail;
                const int16_t embedded = (int16_t)rd16(
                    rp->data1, rp->pos1);
                pic.embedded = embedded != 0;
                if (!pic.embedded) {
                    if (size < 4) goto pic_fail;
                    pic.picture_number =
                        (int32_t)rd16(rp->data1, rp->pos1 + 2);
                    char name[24];
                    snprintf(name, sizeof name, "%sbm%d",
                             rp->doc->hc30 ? "" : "|",
                             (int)pic.picture_number);
                    sl_string_assign(&pic.internal_name, name);
                    pic.internal_exists =
                        winhelp_find(&rp->doc->file, name) != NULL;
                }
            } else if (pic.type == 5) {
                pic.embedded = true;
                /* MediaView embedded object: 6 zero bytes then
                 * an ASCII object command, NUL-terminated
                 * (disc-exact on all 448 MVB objects).  Bitmap
                 * objects name a .bmp internal file; record the
                 * first such name so the viewer can draw it. */
                const uint8_t *obj = rp->data1.data + rp->pos1;
                const size_t text_at =
                    size >= 6 && obj[0] == 0 && obj[1] == 0 &&
                            obj[2] == 0 && obj[3] == 0 &&
                            obj[4] == 0 && obj[5] == 0
                        ? 6
                        : 0;
                size_t obj_len = text_at;
                while (obj_len < (size_t)size &&
                       obj[obj_len] != 0)
                    ++obj_len;
                if (obj_len > text_at)
                    sl_string_assign_n(
                        &pic.object_text,
                        (const char *)obj + text_at,
                        obj_len - text_at);
                const char *cmd = sl_string_cstr(&pic.object_text);
                for (size_t i = 0; cmd[i]; ++i) {
                    if ((cmd[i] == '.' ) &&
                        (cmd[i + 1] == 'b' || cmd[i + 1] == 'B') &&
                        (cmd[i + 2] == 'm' || cmd[i + 2] == 'M') &&
                        (cmd[i + 3] == 'p' || cmd[i + 3] == 'P')) {
                        size_t begin = i;
                        while (begin > 0 &&
                               ((cmd[begin - 1] >= 'a' &&
                                 cmd[begin - 1] <= 'z') ||
                                (cmd[begin - 1] >= 'A' &&
                                 cmd[begin - 1] <= 'Z') ||
                                (cmd[begin - 1] >= '0' &&
                                 cmd[begin - 1] <= '9') ||
                                cmd[begin - 1] == '_'))
                            --begin;
                        if (begin < i) {
                            sl_string_assign_n(
                                &pic.internal_name, cmd + begin,
                                i + 4 - begin);
                            pic.internal_exists =
                                winhelp_find(&rp->doc->file,
                                             sl_string_cstr(
                                                 &pic.internal_name)) !=
                                NULL;
                        }
                        break;
                    }
                }
            } else {
                goto pic_fail;
            }
            if (pic.type == 5) classify_object(&pic);
            rp->pos1 += (size_t)size;
            SL_VEC_PUSH(rp->topic->pictures, pic);
            ++rp->doc->picture_count;
            break;
        pic_fail:
            WinHelpPicture_free(&pic);
            return false;
        }
        case 0x89:
            close_hotspot(rp);
            break;
        case 0x8b: /* non-breaking space, not in LinkData2 */
            sl_string_push(&rp->topic->plain_text, ' ');
            break;
        case 0x8c: /* non-breaking hyphen, hyphen is in LinkData2 */
            break;
        case 0xc8:
        case 0xcc: { /* macro hotspot */
            if (avail < 2) return false;
            const uint16_t len = rd16(rp->data1, rp->pos1);
            rp->pos1 += 2;
            if (len < 3 || (size_t)(len - 3) >
                               rp->data1.size - rp->pos1)
                return false;
            start_hotspot(rp, code, WINHELP_HOTSPOT_MACRO, false,
                          code == 0xc8, 0);
            WinHelpHotspot *h = &rp->topic->hotspots.data[
                (size_t)rp->open_hotspot];
            sl_string_assign_n(&h->macro,
                               (const char *)rp->data1.data +
                                   rp->pos1,
                               len - 3);
            rp->pos1 += len - 3;
            break;
        }
        case 0xe0:
        case 0xe1:
        case 0xe2:
        case 0xe3:
        case 0xe6:
        case 0xe7: { /* popup (even) / jump (odd) */
            if (avail < 4) return false;
            const uint32_t target = rd32(rp->data1, rp->pos1);
            rp->pos1 += 4;
            start_hotspot(rp, code,
                          (code & 1u) ? WINHELP_HOTSPOT_JUMP
                                      : WINHELP_HOTSPOT_POPUP,
                          false, code < 0xe6, target);
            break;
        }
        case 0xea:
        case 0xeb:
        case 0xee:
        case 0xef: { /* external file / window */
            if (avail < 2) return false;
            const uint16_t len = rd16(rp->data1, rp->pos1);
            rp->pos1 += 2;
            if ((size_t)len > rp->data1.size - rp->pos1 ||
                len < 5)
                return false;
            const size_t end = rp->pos1 + len;
            const uint8_t type = rp->data1.data[rp->pos1];
            const uint32_t target = rd32(rp->data1, rp->pos1 + 1);
            size_t q = rp->pos1 + 5;
            start_hotspot(rp, code,
                          (code & 1u) ? WINHELP_HOTSPOT_JUMP
                                      : WINHELP_HOTSPOT_POPUP,
                          true, code < 0xee, target);
            WinHelpHotspot *h = &rp->topic->hotspots.data[
                (size_t)rp->open_hotspot];
            if (type == 1) {
                if (q >= end) return false;
                ++q; /* window number */
            } else if (type == 4 || type == 6) {
                size_t e = q;
                while (e < end && rp->data1.data[e] != 0) ++e;
                if (e >= end) return false;
                sl_string_assign_n(
                    &h->file_name,
                    (const char *)rp->data1.data + q, e - q);
                q = e + 1;
                if (type == 6) {
                    e = q;
                    while (e < end && rp->data1.data[e] != 0) ++e;
                    if (e >= end) return false;
                    sl_string_assign_n(
                        &h->window_name,
                        (const char *)rp->data1.data + q, e - q);
                }
            } else if (type != 0) {
                return false;
            }
            rp->pos1 = end;
            break;
        }
        default:
            return false;
        }
    }
}

/* One text (1 / 0x20) or table (0x23) record.  data2 is the
 * phrase-expanded LinkData2.  *topic_length receives the
 * TopicLength field (0 for HC30 records). */
static bool parse_text_record(WinHelpDocument *doc,
                              WinHelpTopic *topic, uint8_t type,
                              SlConstByteSpan data1,
                              SlConstByteSpan data2,
                              uint32_t *topic_length) {
    RecordParse rp;
    memset(&rp, 0, sizeof rp);
    rp.doc = doc;
    rp.topic = topic;
    rp.data1 = data1;
    rp.data2 = data2;
    rp.open_hotspot = -1;
    /* NUL-separated string segments; a trailing NUL does not
     * add an empty segment. */
    if (data2.size > 0) {
        size_t nuls = 0;
        for (size_t i = 0; i < data2.size; ++i)
            if (data2.data[i] == 0) ++nuls;
        rp.strings_total =
            nuls + (data2.data[data2.size - 1] == 0 ? 0 : 1);
    }
    int64_t rest_size = 0;
    if (!rd_clong(data1, &rp.pos1, &rest_size)) return false;
    *topic_length = 0;
    if (type == 0x20 || type == 0x23) {
        if (!rd_cushort(data1, &rp.pos1, topic_length))
            return false;
    }
    if (rest_size != (int64_t)(data1.size - rp.pos1))
        ++doc->rest_size_mismatches;
    if (type == 0x23) {
        /* Table header, then cells.  No disc file has a table;
         * this follows the documented grammar only. */
        if (rp.pos1 + 2 > data1.size) return false;
        const uint8_t columns = data1.data[rp.pos1];
        const uint8_t table_type = data1.data[rp.pos1 + 1];
        rp.pos1 += 2;
        if (table_type == 0 || table_type == 2) {
            if (rp.pos1 + 2 > data1.size) return false;
            rp.pos1 += 2; /* minimum width */
        }
        if (rp.pos1 + (size_t)columns * 4 > data1.size)
            return false;
        rp.pos1 += (size_t)columns * 4;
        int32_t prev_column = -2;
        for (;;) {
            /* Cell header: i16 column + 3 bytes.  MediaView
             * cells carry u8 1 + a clong cell length there
             * (disc-exact on all 6867 MVB cells) and the
             * terminator is a bare i16 -1 at the record end;
             * the documented HC31 form pads the terminator to
             * the full 5-byte header.  Accept both, and when
             * the length form is present require the cell
             * content to consume it exactly. */
            if (rp.pos1 + 2 > data1.size) return false;
            const int16_t column =
                (int16_t)rd16(data1, rp.pos1);
            if (column < 0) {
                if (rp.pos1 + 2 == data1.size) {
                    rp.pos1 += 2;
                    break;
                }
                if (rp.pos1 + 5 > data1.size) return false;
                rp.pos1 += 5;
                break;
            }
            if (rp.pos1 + 5 > data1.size) return false;
            const bool length_form = data1.data[rp.pos1 + 2] == 1;
            int64_t cell_length = -1;
            size_t cell_end = 0;
            if (length_form) {
                size_t lp = rp.pos1 + 3;
                if (!rd_clong(data1, &lp, &cell_length) ||
                    lp != rp.pos1 + 5 || cell_length < 0 ||
                    (uint64_t)cell_length >
                        data1.size - (rp.pos1 + 5))
                    return false;
                cell_end = rp.pos1 + 5 + (size_t)cell_length;
            }
            rp.pos1 += 5;
            if (prev_column != -2)
                sl_string_push(&topic->plain_text,
                               column <= prev_column ? '\n'
                                                     : '\t');
            prev_column = column;
            if (!parse_paragraph_info(data1, &rp.pos1))
                return false;
            if (!parse_command_stream(&rp)) return false;
            if (length_form && rp.pos1 != cell_end) return false;
        }
        if (rp.pos1 != data1.size) return false;
    } else {
        if (!parse_paragraph_info(data1, &rp.pos1)) return false;
        if (!parse_command_stream(&rp)) return false;
        if (rp.pos1 != data1.size) return false;
    }
    if (rp.strings_used != rp.strings_total) return false;
    if (type == 0x20 || type == 0x23) {
        if ((size_t)*topic_length !=
            data2.size + rp.picture_hotspots)
            ++doc->topic_length_mismatches;
    }
    return true;
}

/* One keyword index set: |KWBTREE/|KWDATA (HLP, set -1) or
 * |nKWBTREE/|nKWDATA (MVB sets 0..4).  Same i24 grammar;
 * refs are TOPICOFFSETs (HC31/MVB) or TOPICPOS (HC30). */
static bool parse_keyword_set(WinHelpDocument *doc, int set,
                              SlString *error) {
    char btree_name[24], data_name[24];
    if (set < 0) {
        snprintf(btree_name, sizeof btree_name, "|KWBTREE");
        snprintf(data_name, sizeof data_name, "|KWDATA");
    } else {
        snprintf(btree_name, sizeof btree_name, "|%dKWBTREE", set);
        snprintf(data_name, sizeof data_name, "|%dKWDATA", set);
    }
    const WinHelpEntry *btree = winhelp_find(&doc->file, btree_name);
    if (!btree) return true;
    const WinHelpEntry *kwdata = winhelp_find(&doc->file, data_name);
    if (!kwdata) return fail(error, "keyword btree without data");
    const SlConstByteSpan data = winhelp_entry_data(&doc->file, btree);
    const SlConstByteSpan refs = winhelp_entry_data(&doc->file, kwdata);
    BTreeHeader hdr;
    if (!btree_header(data, &hdr) ||
        strcmp(hdr.structure, "i24") != 0)
        return fail(error, "bad keyword btree header");
    size_t parsed = 0;
    for (uint16_t pg = 0; pg < hdr.total_pages; ++pg) {
        const size_t p = 38 + (size_t)pg * hdr.page_size;
        const uint16_t unused = rd16(data, p);
        const uint16_t count = rd16(data, p + 2);
        size_t q = p + 8;
        size_t tentative = 0;
        bool leaf = true;
        for (uint16_t i = 0; i < count && leaf; ++i) {
            size_t end = q;
            while (end < p + hdr.page_size && data.data[end] != 0)
                ++end;
            if (end >= p + hdr.page_size || end == q ||
                end + 7 > p + hdr.page_size) {
                leaf = false;
                break;
            }
            q = end + 7;
            ++tentative;
        }
        if (!leaf || (q - p) + unused != hdr.page_size)
            continue; /* index page */
        q = p + 8;
        for (size_t i = 0; i < tentative; ++i) {
            size_t end = q;
            while (data.data[end] != 0) ++end;
            WinHelpKeyword kw;
            WinHelpKeyword_init(&kw);
            kw.set = set;
            sl_string_assign_n(&kw.keyword,
                               (const char *)data.data + q, end - q);
            const uint16_t nrefs = rd16(data, end + 1);
            const uint32_t off = rd32(data, end + 3);
            if ((size_t)off + (size_t)nrefs * 4 > refs.size) {
                WinHelpKeyword_free(&kw);
                return fail(error, "keyword data out of range");
            }
            for (uint16_t r = 0; r < nrefs; ++r)
                SL_VEC_PUSH(kw.topic_refs,
                            rd32(refs, off + (size_t)r * 4));
            SL_VEC_PUSH(doc->keywords, kw);
            ++parsed;
            q = end + 7;
        }
    }
    if (parsed != hdr.total_entries)
        return fail(error, "keyword count mismatch");
    ++doc->keyword_set_count;
    return true;
}

static bool parse_keywords(WinHelpDocument *doc, SlString *error) {
    if (!parse_keyword_set(doc, -1, error)) return false;
    for (int set = 0; set < 5; ++set)
        if (!parse_keyword_set(doc, set, error)) return false;
    return true;
}

bool winhelp_document_open(SlConstByteSpan bytes,
                           WinHelpDocument *out, SlString *error) {
    WinHelpDocument doc;
    WinHelpDocument_init(&doc);
    if (!winhelp_parse(bytes, &doc.file, error)) goto fail;
    if (winhelp_find(&doc.file, "|PhrIndex") ||
        winhelp_find(&doc.file, "|PhrImage")) {
        fail(error, "Hall phrase compression not supported");
        goto fail;
    }
    WinHelpSystemInfo sys;
    if (!winhelp_system_info(&doc.file, &sys)) {
        fail(error, "bad |SYSTEM");
        goto fail;
    }
    doc.minor = sys.minor;
    doc.flags = sys.flags;
    doc.is_mvb = sys.minor == 27 ||
                 winhelp_find(&doc.file, "|MVINDEX") != NULL;
    if (!topic_geometry(&doc.file, &doc.hc30, &doc.block_size,
                        &doc.lz77)) {
        fail(error, "unsupported |SYSTEM compression flags");
        goto fail;
    }
    if (winhelp_find(&doc.file, "|Phrases")) {
        if (!winhelp_phrases_parse(&doc.file, &doc.phrases)) {
            fail(error, "bad |Phrases");
            goto fail;
        }
        doc.has_phrases = true;
    }
    if (winhelp_find(&doc.file, "|CTXOMAP")) {
        if (!winhelp_ctxomap_parse(&doc.file, &doc.ctxomap)) {
            fail(error, "bad |CTXOMAP");
            goto fail;
        }
        doc.has_ctxomap = true;
    }
    if (winhelp_find(&doc.file, "|CONTEXT")) {
        if (!winhelp_context_btree_parse(&doc.file, &doc.context)) {
            fail(error, "bad |CONTEXT");
            goto fail;
        }
        doc.has_context = true;
    }
    const WinHelpEntry *tomap = winhelp_find(&doc.file, "|TOMAP");
    if (tomap) {
        const SlConstByteSpan data =
            winhelp_entry_data(&doc.file, tomap);
        if (data.size % 4 != 0) {
            fail(error, "bad |TOMAP size");
            goto fail;
        }
        for (size_t i = 0; i < data.size / 4; ++i)
            SL_VEC_PUSH(doc.tomap, rd32(data, i * 4));
    }
    if (!parse_keywords(&doc, error)) goto fail;
    /* Session 30 item 3: MVB completion entries.  Structural
     * entries (|CATALOG/|TTLBTREE/|nKWMAP/|MVINDEX) reject
     * cleanly when malformed; text entries (config macros,
     * init, words.txt) are tolerant. */
    parse_system_extras(&doc);
    if (!parse_catalog(&doc, error)) goto fail;
    if (!parse_titles(&doc, error)) goto fail;
    if (!parse_keyword_maps(&doc, error)) goto fail;
    if (!parse_mvindex(&doc, error)) goto fail;
    parse_fts_words(&doc);
    parse_init(&doc);
    for (size_t i = 0; i < doc.keyword_maps.size; ++i) {
        const WinHelpKeywordMapEntry *e =
            &doc.keyword_maps.data[i];
        size_t set_count = 0;
        for (size_t k = 0; k < doc.keywords.size; ++k)
            if (doc.keywords.data[k].set == e->set) ++set_count;
        if (e->first_index >= set_count && set_count > 0) {
            fail(error, "|nKWMAP first index out of range");
            goto fail;
        }
    }

    const WinHelpEntry *topic_entry = winhelp_find(&doc.file, "|TOPIC");
    if (!topic_entry) {
        fail(error, "no |TOPIC");
        goto fail;
    }
    const SlConstByteSpan topic_data =
        winhelp_entry_data(&doc.file, topic_entry);
    /* Join block payloads; remember each block's joined offset
     * and length for TOPICPOS mapping. */
    struct { size_t *data; size_t size, cap; } block_off;
    struct { size_t *data; size_t size, cap; } block_len;
    SL_VEC_INIT(block_off);
    SL_VEC_INIT(block_len);
    for (size_t o = 0; o < topic_data.size; o += doc.block_size) {
        const size_t remaining = topic_data.size - o;
        if (remaining < 12) {
            SL_VEC_FREE(block_off);
            SL_VEC_FREE(block_len);
            fail(error, "truncated |TOPIC block header");
            goto fail;
        }
        size_t payload = remaining - 12;
        if (payload > doc.block_size - 12)
            payload = doc.block_size - 12;
        const SlConstByteSpan block =
            sl_const_byte_span(topic_data.data + o + 12, payload);
        SL_VEC_PUSH(block_off, doc.joined.size);
        if (doc.lz77) {
            SlBytes dec;
            sl_bytes_init(&dec);
            if (!lz77_decompress_block(block, &dec) ||
                dec.size > WINHELP_TOPICPOS_STRIDE - 12) {
                sl_bytes_free(&dec);
                SL_VEC_FREE(block_off);
                SL_VEC_FREE(block_len);
                fail(error, "bad LZ77 |TOPIC block");
                goto fail;
            }
            SL_VEC_PUSH(block_len, dec.size);
            sl_bytes_append(&doc.joined, dec.data, dec.size);
            sl_bytes_free(&dec);
        } else {
            SL_VEC_PUSH(block_len, block.size);
            sl_bytes_append(&doc.joined, block.data, block.size);
        }
        ++doc.block_count;
    }

    /* Walk the TOPICLINK chain. */
    {
        uint32_t pos = 12;
        uint32_t prev_field = doc.hc30 ? 0 : 0xffffffffu;
        uint32_t cur_block = 0;
        uint32_t char_cum = 0;
        bool have_block = false;
        for (;;) {
            size_t joined_off = 0;
            uint32_t block = 0;
            if (doc.hc30) {
                block = pos / doc.block_size;
                if (block >= block_off.size ||
                    pos % doc.block_size < 12) {
                    fail(error, "TOPICPOS out of range");
                    goto walk_fail;
                }
                joined_off = block_off.data[block] +
                             (pos % doc.block_size - 12);
            } else {
                if (pos < 12) {
                    fail(error, "TOPICPOS out of range");
                    goto walk_fail;
                }
                block = (pos - 12) / WINHELP_TOPICPOS_STRIDE;
                const uint32_t off =
                    (pos - 12) % WINHELP_TOPICPOS_STRIDE;
                if (block >= block_off.size ||
                    off >= block_len.data[block]) {
                    fail(error, "TOPICPOS out of range");
                    goto walk_fail;
                }
                joined_off = block_off.data[block] + off;
            }
            if (!have_block || block != cur_block) {
                cur_block = block;
                char_cum = 0;
                have_block = true;
            }
            const SlConstByteSpan joined =
                sl_const_byte_span(doc.joined.data, doc.joined.size);
            if (joined_off + 21 > joined.size) {
                fail(error, "truncated TOPICLINK");
                goto walk_fail;
            }
            const uint32_t block_size = rd32(joined, joined_off);
            const uint32_t data_len2 = rd32(joined, joined_off + 4);
            const uint32_t prev = rd32(joined, joined_off + 8);
            const uint32_t next = rd32(joined, joined_off + 12);
            const uint32_t data_len1 = rd32(joined, joined_off + 16);
            const uint8_t type = joined.data[joined_off + 20];
            if (prev != prev_field || block_size < 21 ||
                data_len1 < 21 || data_len1 > block_size ||
                joined_off + block_size > joined.size) {
                fail(error, "bad TOPICLINK header");
                goto walk_fail;
            }
            ++doc.link_count;
            if (doc.link_count > joined.size / 21 + 1) {
                fail(error, "TOPICLINK chain does not terminate");
                goto walk_fail;
            }
            const SlConstByteSpan data1 = sl_const_byte_span(
                joined.data + joined_off + 21, data_len1 - 21);
            const SlConstByteSpan stored2 = sl_const_byte_span(
                joined.data + joined_off + data_len1,
                block_size - data_len1);
            SlBytes data2;
            sl_bytes_init(&data2);
            if (data_len2 > stored2.size) {
                if (!winhelp_phrase_expand(
                        doc.has_phrases ? &doc.phrases : NULL,
                        stored2, data_len2, &data2)) {
                    sl_bytes_free(&data2);
                    fail(error, "phrase expansion failed");
                    goto walk_fail;
                }
            } else {
                sl_bytes_append(&data2, stored2.data, data_len2);
            }
            const SlConstByteSpan data2_span =
                sl_const_byte_span(data2.data, data2.size);
            bool ok = true;
            if (type == 2) {
                WinHelpTopic topic;
                WinHelpTopic_init(&topic);
                topic.topic_pos = pos;
                topic.topic_offset =
                    doc.hc30 ? pos
                             : block * WINHELP_TOPICOFFSET_STRIDE +
                                   char_cum;
                if (doc.hc30) {
                    if (data1.size < 12) ok = false;
                    else {
                        topic.topic_size = rd32(data1, 0);
                        topic.browse_prev =
                            (int32_t)rd32(data1, 4);
                        topic.browse_next =
                            (int32_t)rd32(data1, 8);
                    }
                } else {
                    if (data1.size < 28) ok = false;
                    else {
                        topic.topic_size = rd32(data1, 0);
                        const uint32_t bp = rd32(data1, 4);
                        const uint32_t bn = rd32(data1, 8);
                        topic.browse_prev =
                            bp == 0xffffffffu ? -1 : (int64_t)bp;
                        topic.browse_next =
                            bn == 0xffffffffu ? -1 : (int64_t)bn;
                        topic.topic_number = rd32(data1, 12);
                        topic.has_topic_number = true;
                    }
                }
                if (ok) {
                    /* Title, then entry macros, NUL-separated. */
                    size_t start = 0;
                    bool first = true;
                    while (start < data2.size) {
                        size_t end = start;
                        while (end < data2.size &&
                               data2.data[end] != 0)
                            ++end;
                        if (first) {
                            sl_string_assign_n(
                                &topic.title,
                                (const char *)data2.data + start,
                                end - start);
                            first = false;
                        } else if (end > start) {
                            SlString macro;
                            sl_string_init(&macro);
                            sl_string_assign_n(
                                &macro,
                                (const char *)data2.data + start,
                                end - start);
                            SL_VEC_PUSH(topic.macros, macro);
                        }
                        start = end + 1;
                    }
                    SL_VEC_PUSH(doc.topics, topic);
                } else {
                    WinHelpTopic_free(&topic);
                }
            } else if (type == 1 || type == 0x20 || type == 0x23) {
                if (doc.topics.size == 0) {
                    ok = false;
                } else {
                    WinHelpTopic *topic =
                        &doc.topics.data[doc.topics.size - 1];
                    if (topic->record_count == 0 && !doc.hc30) {
                        /* Topic offset is taken at its first
                         * text record (block-boundary topics). */
                        topic->topic_offset =
                            block * WINHELP_TOPICOFFSET_STRIDE +
                            char_cum;
                    }
                    uint32_t topic_length = 0;
                    /* Record start reference for keyword /
                     * context navigation into the topic. */
                    SL_VEC_PUSH(topic->record_refs,
                                doc.hc30
                                    ? pos
                                    : block *
                                              WINHELP_TOPICOFFSET_STRIDE +
                                          char_cum);
                    SL_VEC_PUSH(topic->record_plain_offsets,
                                topic->plain_text.size);
                    ok = parse_text_record(&doc, topic, type, data1,
                                           data2_span,
                                           &topic_length);
                    if (ok) {
                        ++topic->record_count;
                        if (type == 0x23)
                            ++doc.table_record_count;
                        else
                            ++doc.text_record_count;
                        char_cum += topic_length;
                    }
                }
            } else {
                ok = false;
            }
            sl_bytes_free(&data2);
            if (!ok) {
                fail(error, "bad TOPICLINK record");
                goto walk_fail;
            }
            if (doc.hc30) {
                if (next == 0) break;
                const uint64_t next_pos = (uint64_t)pos + next;
                if (next_pos >= topic_data.size) break;
                prev_field = next;
                pos = (uint32_t)next_pos;
            } else {
                if (next == 0 || next == 0xffffffffu) break;
                if (next <= pos) {
                    fail(error, "TOPICLINK chain goes backwards");
                    goto walk_fail;
                }
                prev_field = pos;
                pos = next;
            }
        }
    }
    SL_VEC_FREE(block_off);
    SL_VEC_FREE(block_len);
    /* Catalog/title offsets must resolve into the topic
     * stream (HC31 TOPICOFFSET space). */
    if (!doc.hc30) {
        const uint64_t limit = (uint64_t)doc.block_count *
                               WINHELP_TOPICOFFSET_STRIDE;
        for (size_t i = 0; i < doc.catalog_offsets.size; ++i) {
            if (doc.catalog_offsets.data[i] >= limit) {
                fail(error, "|CATALOG offset out of range");
                goto fail;
            }
        }
        for (size_t i = 0; i < doc.titles.size; ++i) {
            if (doc.titles.data[i].offset >= limit) {
                fail(error, "|TTLBTREE offset out of range");
                goto fail;
            }
        }
    }
    if (out) {
        WinHelpDocument_free(out);
        *out = doc;
    } else {
        WinHelpDocument_free(&doc);
    }
    return true;
walk_fail:
    SL_VEC_FREE(block_off);
    SL_VEC_FREE(block_len);
fail:
    WinHelpDocument_free(&doc);
    return false;
}

const WinHelpTopic *winhelp_document_topic_by_ref(
    const WinHelpDocument *self, uint32_t topic_ref) {
    for (size_t i = 0; i < self->topics.size; ++i) {
        if (self->topics.data[i].topic_offset == topic_ref)
            return &self->topics.data[i];
    }
    if (!self->hc30 &&
        (uint64_t)topic_ref <
            (uint64_t)self->block_count *
                WINHELP_TOPICOFFSET_STRIDE) {
        /* A reference into the middle of a topic (keyword or
         * context data) opens the containing topic:
         * topic_offsets are monotonic in document order, so
         * the greatest offset not past the reference is the
         * container.  MVB chapters span many blocks, so the
         * container may start in an earlier block; references
         * past the whole |TOPIC stream resolve to nothing. */
        const WinHelpTopic *best = NULL;
        for (size_t i = 0; i < self->topics.size; ++i) {
            const WinHelpTopic *t = &self->topics.data[i];
            if (t->topic_offset <= topic_ref &&
                (!best || t->topic_offset > best->topic_offset))
                best = t;
        }
        return best;
    }
    return NULL;
}

static char ascii_lower(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}
static bool contains_ci(const char *haystack, size_t hay_size,
                        const char *needle, size_t needle_size,
                        size_t *offset_out) {
    if (needle_size == 0 || needle_size > hay_size) return false;
    for (size_t i = 0; i + needle_size <= hay_size; ++i) {
        size_t j = 0;
        while (j < needle_size &&
               ascii_lower(haystack[i + j]) ==
                   ascii_lower(needle[j]))
            ++j;
        if (j == needle_size) {
            if (offset_out) *offset_out = i;
            return true;
        }
    }
    return false;
}
size_t winhelp_document_search(const WinHelpDocument *self,
                               const char *query,
                               WinHelpSearchHit *out, size_t cap) {
    if (!self || !query || !query[0]) return 0;
    const size_t qlen = strlen(query);
    size_t total = 0;
    for (size_t t = 0; t < self->topics.size; ++t) {
        const WinHelpTopic *topic = &self->topics.data[t];
        if (contains_ci(sl_string_cstr(&topic->title),
                        topic->title.size, query, qlen, NULL)) {
            if (out && total < cap) {
                out[total].topic_index = t;
                out[total].plain_offset = 0;
            }
            ++total;
        }
        size_t from = 0;
        for (;;) {
            size_t at = 0;
            if (from > topic->plain_text.size ||
                !contains_ci(
                    sl_string_cstr(&topic->plain_text) + from,
                    topic->plain_text.size - from, query, qlen,
                    &at))
                break;
            if (out && total < cap) {
                out[total].topic_index = t;
                out[total].plain_offset = from + at;
            }
            ++total;
            from += at + 1;
        }
    }
    return total;
}


/* ---- Session 30 item 3: lookups + macro parsing ---- */

const WinHelpTopic *winhelp_document_catalog_topic(
    const WinHelpDocument *self, size_t index) {
    if (!self || index >= self->catalog_offsets.size) return NULL;
    return winhelp_document_topic_by_ref(
        self, self->catalog_offsets.data[index]);
}
const WinHelpTopic *winhelp_document_title_topic(
    const WinHelpDocument *self, size_t index) {
    if (!self || index >= self->titles.size) return NULL;
    return winhelp_document_topic_by_ref(
        self, self->titles.data[index].offset);
}
int winhelp_mvindex_block_for_term(const WinHelpDocument *self,
                                   const char *term) {
    if (!self || !term || !term[0]) return -1;
    int best = -1;
    for (size_t i = 0; i < self->mvindex_directory.size; ++i) {
        const WinHelpMvIndexDirEntry *de =
            &self->mvindex_directory.data[i];
        const char *key = sl_string_cstr(&de->word);
        size_t k = 0;
        while (key[k] && term[k] &&
               ascii_lower(key[k]) == ascii_lower(term[k]))
            ++k;
        const bool key_le_term =
            key[k] == '\0' ||
            (term[k] != '\0' &&
             ascii_lower(key[k]) < ascii_lower(term[k]));
        if (key_le_term) best = de->block_id;
        else break;
    }
    return best;
}
const char *winhelp_document_keyword_list_name(
    const WinHelpDocument *self, int set) {
    if (!self || set < 0 ||
        (size_t)set >= self->keyword_list_names.size)
        return "";
    return sl_string_cstr(&self->keyword_list_names.data[set]);
}

void WinHelpMacroCall_init(WinHelpMacroCall *self) {
    memset(self, 0, sizeof *self);
    sl_string_init(&self->verb);
    SL_VEC_INIT(self->args);
}
void WinHelpMacroCall_free(WinHelpMacroCall *self) {
    sl_string_free(&self->verb);
    for (size_t i = 0; i < self->args.size; ++i)
        sl_string_free(&self->args.data[i]);
    SL_VEC_FREE(self->args);
    WinHelpMacroCall_init(self);
}
void WinHelpMacroList_init(WinHelpMacroList *self) {
    SL_VEC_INIT(*self);
}
void WinHelpMacroList_free(WinHelpMacroList *self) {
    for (size_t i = 0; i < self->size; ++i)
        WinHelpMacroCall_free(&self->data[i]);
    SL_VEC_FREE(*self);
    WinHelpMacroList_init(self);
}


/* Scan a backquote-quoted string at p (p[0] == '`'): pairs
 * nest (a macro argument may itself contain quoted args,
 * disc: `JumpID(`file', `ID')').  Returns pointer just past
 * the closing single quote, or NULL when unbalanced. */
static const char *macro_scan_backquote(const char *p) {
    int depth = 0;
    while (*p) {
        if (*p == '`') ++depth;
        else if (*p == '\'') {
            --depth;
            if (depth == 0) return p + 1;
        }
        ++p;
    }
    return NULL;
}
static bool macro_is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}
/* Parse one argument at *pp: quoted string (`...' or "..."),
 * nested call (kept raw), or bare token up to ',' / ')'.
 * Advances *pp past the argument (not the delimiter). */
static bool macro_parse_arg(const char **pp, SlString *out) {
    const char *p = *pp;
    while (macro_is_space(*p)) ++p;
    if (*p == '`') {
        const char *end = macro_scan_backquote(p);
        if (!end) return false;
        sl_string_assign_n(out, p + 1,
                           (size_t)(end - p - 2));
        *pp = end;
        return true;
    }
    if (*p == '"') {
        ++p;
        const char *end = strchr(p, '"');
        if (!end) return false;
        sl_string_assign_n(out, p, (size_t)(end - p));
        *pp = end + 1;
        return true;
    }
    if (*p == '\0' || *p == ',' || *p == ')') return false;
    const char *start = p;
    int depth = 0;
    while (*p) {
        if (*p == '`') {
            const char *end = macro_scan_backquote(p);
            if (!end) return false;
            p = end;
            continue;
        }
        if (*p == '"') {
            const char *end = strchr(p + 1, '"');
            if (!end) return false;
            p = end + 1;
            continue;
        }
        if (*p == '(') ++depth;
        else if (*p == ')') {
            if (depth == 0) break;
            --depth;
        } else if (*p == ',' && depth == 0) {
            break;
        }
        ++p;
    }
    if (depth != 0) return false;
    assign_trimmed(out, start, (size_t)(p - start));
    *pp = p;
    return out->size > 0;
}

bool winhelp_macro_parse(const char *text, WinHelpMacroCall *out) {
    if (!text || !out) return false;
    WinHelpMacroCall call;
    WinHelpMacroCall_init(&call);
    const char *p = text;
    while (macro_is_space(*p)) ++p;
    const char *verb_start = p;
    if (!((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
          *p == '_'))
        goto fail;
    while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
           (*p >= '0' && *p <= '9') || *p == '_')
        ++p;
    sl_string_assign_n(&call.verb, verb_start,
                       (size_t)(p - verb_start));
    while (macro_is_space(*p)) ++p;
    if (*p == '(') {
        ++p;
        while (macro_is_space(*p)) ++p;
        if (*p == ')') {
            ++p;
        } else {
            for (;;) {
                SlString arg;
                sl_string_init(&arg);
                if (!macro_parse_arg(&p, &arg)) {
                    sl_string_free(&arg);
                    goto fail;
                }
                SL_VEC_PUSH(call.args, arg);
                while (macro_is_space(*p)) ++p;
                if (*p == ',') { ++p; continue; }
                if (*p == ')') { ++p; break; }
                goto fail;
            }
        }
    }
    while (macro_is_space(*p) || *p == ';') ++p;
    if (*p != '\0') goto fail;
    WinHelpMacroCall_free(out);
    *out = call;
    return true;
fail:
    WinHelpMacroCall_free(&call);
    return false;
}

bool winhelp_macro_parse_sequence(const char *text,
                                  WinHelpMacroList *out) {
    if (!text || !out) return false;
    WinHelpMacroList list;
    WinHelpMacroList_init(&list);
    const char *p = text;
    for (;;) {
        while (macro_is_space(*p) || *p == ';') ++p;
        if (*p == '\0') break;
        /* Find the end of this call: ';' at paren depth 0
         * outside quotes. */
        const char *start = p;
        int depth = 0;
        bool bad = false;
        while (*p) {
            if (*p == '`') {
                const char *end = macro_scan_backquote(p);
                if (!end) { bad = true; break; }
                p = end;
                continue;
            }
            if (*p == '"') {
                const char *end = strchr(p + 1, '"');
                if (!end) { bad = true; break; }
                p = end + 1;
                continue;
            }
            if (*p == '(') ++depth;
            else if (*p == ')') {
                if (depth == 0) { bad = true; break; }
                --depth;
            } else if (*p == ';' && depth == 0) {
                break;
            }
            ++p;
        }
        if (bad || depth != 0) goto fail;
        SlString part;
        sl_string_init(&part);
        sl_string_assign_n(&part, start, (size_t)(p - start));
        WinHelpMacroCall call;
        WinHelpMacroCall_init(&call);
        const bool ok =
            winhelp_macro_parse(sl_string_cstr(&part), &call);
        sl_string_free(&part);
        if (!ok) {
            WinHelpMacroCall_free(&call);
            goto fail;
        }
        SL_VEC_PUSH(list, call);
        if (*p == ';') ++p;
    }
    for (size_t i = 0; i < list.size; ++i)
        SL_VEC_PUSH(*out, list.data[i]);
    SL_VEC_FREE(list);
    return true;
fail:
    WinHelpMacroList_free(&list);
    return false;
}

const WinHelpTopic *winhelp_document_contents(
    const WinHelpDocument *self) {
    if (!self->hc30) {
        WinHelpSystemInfo sys;
        if (winhelp_system_info(&self->file, &sys) &&
            sys.has_contents) {
            const WinHelpTopic *t = winhelp_document_topic_by_ref(
                self, sys.contents_offset);
            if (t) return t;
        }
    } else if (self->tomap.size > 0 && self->tomap.data[0] != 0) {
        const WinHelpTopic *t =
            winhelp_document_topic_by_ref(self, self->tomap.data[0]);
        if (t) return t;
    }
    return self->topics.size > 0 ? &self->topics.data[0] : NULL;
}

const WinHelpTopic *winhelp_document_topic_by_context_id(
    const WinHelpDocument *self, uint32_t context_id) {
    if (!self->has_ctxomap) return NULL;
    const int64_t ref =
        winhelp_ctxomap_lookup(&self->ctxomap, context_id);
    if (ref < 0) return NULL;
    return winhelp_document_topic_by_ref(self, (uint32_t)ref);
}

const WinHelpTopic *winhelp_document_topic_by_hash(
    const WinHelpDocument *self, uint32_t hash) {
    if (!self->has_context) return NULL;
    for (size_t i = 0; i < self->context.entries.size; ++i) {
        if (self->context.entries.data[i].key == hash)
            return winhelp_document_topic_by_ref(
                self, self->context.entries.data[i].topic_raw_offset);
    }
    return NULL;
}

const WinHelpTopic *winhelp_document_topic_by_context_name(
    const WinHelpDocument *self, const char *name) {
    uint32_t hash = 0;
    if (!winhelp_context_name_hash(name, &hash)) return NULL;
    return winhelp_document_topic_by_hash(self, hash);
}

static bool ascii_ieq(const char *a, const char *b) {
    for (;;) {
        unsigned char ca = (unsigned char)*a++;
        unsigned char cb = (unsigned char)*b++;
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char)(ca + 32);
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char)(cb + 32);
        if (ca != cb) return false;
        if (ca == 0) return true;
    }
}

size_t winhelp_document_keyword_topics(
    const WinHelpDocument *self, const char *keyword,
    const WinHelpTopic **out, size_t cap) {
    size_t total = 0;
    if (!keyword) return 0;
    for (size_t i = 0; i < self->keywords.size; ++i) {
        const WinHelpKeyword *kw = &self->keywords.data[i];
        if (!ascii_ieq(sl_string_cstr(&kw->keyword), keyword))
            continue;
        for (size_t r = 0; r < kw->topic_refs.size; ++r) {
            const WinHelpTopic *t = winhelp_document_topic_by_ref(
                self, kw->topic_refs.data[r]);
            if (!t) continue;
            if (out && total < cap) out[total] = t;
            ++total;
        }
    }
    return total;
}

const WinHelpTopic *winhelp_document_follow_hotspot(
    const WinHelpDocument *self, const WinHelpTopic *topic,
    size_t hotspot_index) {
    if (!topic || hotspot_index >= topic->hotspots.size)
        return NULL;
    const WinHelpHotspot *h = &topic->hotspots.data[hotspot_index];
    if (h->kind == WINHELP_HOTSPOT_MACRO || h->external)
        return NULL;
    if (self->hc30) {
        if (h->target >= self->tomap.size) return NULL;
        const uint32_t pos = self->tomap.data[h->target];
        if (pos == 0) return NULL;
        return winhelp_document_topic_by_ref(self, pos);
    }
    return winhelp_document_topic_by_hash(self, h->target);
}

static const WinHelpTopic *browse_resolve(
    const WinHelpDocument *self, int64_t raw) {
    if (raw < 0 || raw == 0xffff) return NULL;
    if (self->hc30) {
        if ((uint64_t)raw >= self->tomap.size) return NULL;
        const uint32_t pos = self->tomap.data[(size_t)raw];
        if (pos == 0) return NULL;
        return winhelp_document_topic_by_ref(self, pos);
    }
    return winhelp_document_topic_by_ref(self, (uint32_t)raw);
}
const WinHelpTopic *winhelp_document_browse_prev(
    const WinHelpDocument *self, const WinHelpTopic *topic) {
    return topic ? browse_resolve(self, topic->browse_prev) : NULL;
}
const WinHelpTopic *winhelp_document_browse_next(
    const WinHelpDocument *self, const WinHelpTopic *topic) {
    return topic ? browse_resolve(self, topic->browse_next) : NULL;
}

/* --- View ---------------------------------------------------- */

void WinHelpView_init(WinHelpView *self) {
    memset(self, 0, sizeof *self);
    SL_VEC_INIT(self->lines);
    SL_VEC_INIT(self->line_offsets);
}
void WinHelpView_free(WinHelpView *self) {
    for (size_t i = 0; i < self->lines.size; ++i)
        sl_string_free(&self->lines.data[i]);
    SL_VEC_FREE(self->lines);
    SL_VEC_FREE(self->line_offsets);
    WinHelpView_init(self);
}
void winhelp_view_close(WinHelpView *self) {
    WinHelpView_free(self);
}

static void view_push_line(WinHelpView *self, const char *data,
                           size_t size, size_t plain_offset) {
    while (size > 0 && data[size - 1] == ' ') --size;
    SlString line;
    sl_string_init(&line);
    sl_string_assign_n(&line, data, size);
    SL_VEC_PUSH(self->lines, line);
    SL_VEC_PUSH(self->line_offsets, plain_offset);
}

/* Wrap one logical line (no '\n') into view lines.
 * plain_base is the plain_text offset of data[0]. */
static void view_wrap_line(WinHelpView *self, const char *data,
                           size_t size, size_t width,
                           size_t plain_base) {
    /* Expand tabs to the next multiple-of-8 column, keeping a
     * map from expanded index to plain_text offset. */
    SlString expanded;
    sl_string_init(&expanded);
    struct { size_t *data; size_t size, cap; } map;
    SL_VEC_INIT(map);
    for (size_t i = 0; i < size; ++i) {
        if (data[i] == '\t') {
            const size_t next = (expanded.size / 8 + 1) * 8;
            while (expanded.size < next) {
                sl_string_push(&expanded, ' ');
                SL_VEC_PUSH(map, plain_base + i);
            }
        } else {
            sl_string_push(&expanded, data[i]);
            SL_VEC_PUSH(map, plain_base + i);
        }
    }
    if (width == 0 || expanded.size <= width) {
        view_push_line(self, sl_string_cstr(&expanded),
                       expanded.size, plain_base);
        SL_VEC_FREE(map);
        sl_string_free(&expanded);
        return;
    }
    size_t i = 0;
    while (i < expanded.size) {
        while (i < expanded.size && expanded.data[i] == ' ') ++i;
        if (i >= expanded.size) break;
        size_t line_end = i; /* end of last word that fits */
        size_t scan = i;
        while (scan < expanded.size) {
            size_t word_end = scan;
            while (word_end < expanded.size &&
                   expanded.data[word_end] != ' ')
                ++word_end;
            if (word_end - i > width) break;
            line_end = word_end;
            scan = word_end;
            while (scan < expanded.size && expanded.data[scan] == ' ')
                ++scan;
        }
        if (line_end == i) {
            /* Single word longer than the width: hard-split. */
            view_push_line(self, expanded.data + i, width,
                           map.data[i]);
            i += width;
        } else {
            view_push_line(self, expanded.data + i, line_end - i,
                           map.data[i]);
            i = line_end;
        }
    }
    SL_VEC_FREE(map);
    sl_string_free(&expanded);
}

bool winhelp_view_open_topic(WinHelpView *self,
                             const WinHelpDocument *doc,
                             const WinHelpTopic *topic,
                             size_t wrap_width) {
    if (!doc || !topic) return false;
    bool belongs = false;
    for (size_t i = 0; i < doc->topics.size; ++i) {
        if (&doc->topics.data[i] == topic) {
            belongs = true;
            break;
        }
    }
    if (!belongs) return false;
    WinHelpView_free(self);
    self->doc = doc;
    self->topic = topic;
    self->wrap_width = wrap_width;
    self->scroll_line = 0;
    const char *text = sl_string_cstr(&topic->plain_text);
    const size_t size = topic->plain_text.size;
    size_t start = 0;
    for (size_t i = 0; i <= size; ++i) {
        if (i == size || text[i] == '\n') {
            view_wrap_line(self, text + start, i - start,
                           wrap_width, start);
            start = i + 1;
        }
    }
    /* A trailing paragraph break leaves a final empty logical
     * line; drop trailing blank lines, keep interior ones. */
    while (self->lines.size > 1 &&
           self->lines.data[self->lines.size - 1].size == 0) {
        sl_string_free(&self->lines.data[self->lines.size - 1]);
        --self->lines.size;
        --self->line_offsets.size;
    }
    if (self->lines.size == 0) view_push_line(self, "", 0, 0);
    return true;
}

bool winhelp_view_open_contents(WinHelpView *self,
                                const WinHelpDocument *doc,
                                size_t wrap_width) {
    if (!doc) return false;
    return winhelp_view_open_topic(
        self, doc, winhelp_document_contents(doc), wrap_width);
}
bool winhelp_view_open_context_id(WinHelpView *self,
                                  const WinHelpDocument *doc,
                                  uint32_t context_id,
                                  size_t wrap_width) {
    if (!doc) return false;
    return winhelp_view_open_topic(
        self, doc,
        winhelp_document_topic_by_context_id(doc, context_id),
        wrap_width);
}
bool winhelp_view_open_topic_at(WinHelpView *self,
                                const WinHelpDocument *doc,
                                const WinHelpTopic *topic,
                                size_t plain_offset,
                                size_t wrap_width) {
    if (!winhelp_view_open_topic(self, doc, topic, wrap_width))
        return false;
    /* The last line starting at or before the offset
     * contains it. */
    size_t line = 0;
    for (size_t i = 0; i < self->line_offsets.size; ++i) {
        if (self->line_offsets.data[i] <= plain_offset) line = i;
        else break;
    }
    self->scroll_line = line;
    return true;
}
bool winhelp_view_open_ref(WinHelpView *self,
                           const WinHelpDocument *doc,
                           uint32_t topic_ref, size_t wrap_width) {
    if (!doc) return false;
    const WinHelpTopic *topic =
        winhelp_document_topic_by_ref(doc, topic_ref);
    if (!topic) return false;
    /* Scroll to the last record starting at or before the
     * reference (chapter-interior keyword/context target). */
    size_t plain_offset = 0;
    for (size_t i = 0; i < topic->record_refs.size; ++i) {
        if (topic->record_refs.data[i] <= topic_ref)
            plain_offset = topic->record_plain_offsets.data[i];
        else
            break;
    }
    return winhelp_view_open_topic_at(self, doc, topic,
                                      plain_offset, wrap_width);
}

void winhelp_view_scroll(WinHelpView *self, int delta_lines,
                         size_t page_lines) {
    const size_t count = self->lines.size;
    if (count == 0) {
        self->scroll_line = 0;
        return;
    }
    const size_t page = page_lines > 0 ? page_lines : 1;
    const size_t max_scroll = count > page ? count - page : 0;
    int64_t next = (int64_t)self->scroll_line + delta_lines;
    if (next < 0) next = 0;
    if (next > (int64_t)max_scroll) next = (int64_t)max_scroll;
    self->scroll_line = (size_t)next;
}
size_t winhelp_view_line_count(const WinHelpView *self) {
    return self->lines.size;
}
const char *winhelp_view_line(const WinHelpView *self, size_t index) {
    if (index >= self->lines.size) return "";
    return sl_string_cstr(&self->lines.data[index]);
}
size_t winhelp_view_line_plain_offset(const WinHelpView *self,
                                      size_t index) {
    if (index >= self->line_offsets.size) return 0;
    return self->line_offsets.data[index];
}


/* --- MRB picture decode (session 18) -------------------------- */
void WinHelpBitmap_init(WinHelpBitmap *self) {
    memset(self, 0, sizeof *self);
    sl_bytes_init(&self->pixels);
}
void WinHelpBitmap_free(WinHelpBitmap *self) {
    sl_bytes_free(&self->pixels);
    WinHelpBitmap_init(self);
}
static uint16_t mrb_u16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
static uint32_t mrb_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
/* MVB .bmp internal files: Windows DIB (BITMAPFILEHEADER +
 * BITMAPINFOHEADER), 4bpp BI_RGB or 8bpp BI_RGB/BI_RLE8,
 * bottom-up (negative height = top-down, accepted). */
static bool dib_bitmap_decode(SlConstByteSpan dib,
                              WinHelpBitmap *out) {
    if (dib.size < 54 || dib.data[0] != 'B' || dib.data[1] != 'M')
        return false;
    const uint32_t data_off = mrb_u32(dib.data + 10);
    const uint32_t header_size = mrb_u32(dib.data + 14);
    if (header_size != 40) return false;
    const int32_t width = (int32_t)mrb_u32(dib.data + 18);
    const int32_t raw_height = (int32_t)mrb_u32(dib.data + 22);
    const int planes = mrb_u16(dib.data + 26);
    const int bit_count = mrb_u16(dib.data + 28);
    const uint32_t compression = mrb_u32(dib.data + 30);
    const uint32_t colors_used = mrb_u32(dib.data + 46);
    if (width <= 0 || width > 8192 || raw_height == 0 ||
        raw_height > 8192 || raw_height < -8192 || planes != 1)
        return false;
    const int height = raw_height < 0 ? -raw_height : raw_height;
    const bool top_down = raw_height < 0;
    if (bit_count != 4 && bit_count != 8) return false;
    if (compression != 0 && !(bit_count == 8 && compression == 1))
        return false;
    const size_t palette_count =
        colors_used ? colors_used : (size_t)1 << bit_count;
    if (palette_count > 256) return false;
    const size_t palette_off = 14 + header_size;
    if (palette_off + palette_count * 4 > dib.size ||
        data_off < palette_off + palette_count * 4 ||
        data_off > dib.size)
        return false;
    WinHelpBitmap result;
    WinHelpBitmap_init(&result);
    result.width = width;
    result.height = height;
    result.stored_width = width;
    result.stored_height = height;
    result.data_size_field = mrb_u32(dib.data + 34);
    result.bit_count = bit_count;
    result.palette_count = palette_count;
    for (size_t i = 0; i < palette_count; ++i) {
        const uint8_t *e = dib.data + palette_off + i * 4;
        result.palette[i][0] = e[2];
        result.palette[i][1] = e[1];
        result.palette[i][2] = e[0];
    }
    sl_bytes_resize(&result.pixels, (size_t)width * (size_t)height);
    bool ok = true;
    if (compression == 0) {
        const size_t stride =
            (((size_t)width * (size_t)bit_count + 31) / 32) * 4;
        if (data_off + stride * (size_t)height > dib.size)
            ok = false;
        else {
            for (int y = 0; y < height; ++y) {
                const int src_y = top_down ? y : height - 1 - y;
                const uint8_t *row =
                    dib.data + data_off + (size_t)src_y * stride;
                for (int x = 0; x < width; ++x) {
                    uint8_t v;
                    if (bit_count == 8) {
                        v = row[x];
                    } else {
                        const uint8_t byte = row[x / 2];
                        v = (x & 1) ? (byte & 0x0f) : (byte >> 4);
                    }
                    result.pixels.data[(size_t)y * (size_t)width + (size_t)x] = v;
                }
            }
        }
    } else {
        /* BI_RLE8: rows are addressed bottom-up; the cursor
         * starts at the bottom row.  Disc streams end with
         * 0,0 (end of line) 0,1 (end of bitmap) and a zero
         * pad pair, all accepted. */
        size_t i = data_off;
        int x = 0, y = height - 1;
        bool done = false;
        while (ok && !done) {
            if (i + 2 > dib.size) { ok = false; break; }
            const uint8_t count = dib.data[i];
            const uint8_t value = dib.data[i + 1];
            i += 2;
            if (count > 0) {
                if (y < 0 || x + count > width) { ok = false; break; }
                for (int k = 0; k < count; ++k)
                    result.pixels.data[(size_t)y * (size_t)width + (size_t)(x++)] =
                        value;
            } else if (value == 0) {
                x = 0;
                --y;
            } else if (value == 1) {
                done = true;
            } else if (value == 2) {
                if (i + 2 > dib.size) { ok = false; break; }
                x += dib.data[i];
                y -= dib.data[i + 1];
                i += 2;
                if (x > width || y < -1) ok = false;
            } else {
                if (y < 0 || x + value > width ||
                    i + value > dib.size) {
                    ok = false;
                    break;
                }
                for (int k = 0; k < value; ++k)
                    result.pixels.data[(size_t)y * (size_t)width + (size_t)(x++)] =
                        dib.data[i + (size_t)k];
                i += value + (value & 1);
            }
        }
        if (ok && top_down) ok = false; /* RLE is bottom-up */
    }
    if (!ok) {
        WinHelpBitmap_free(&result);
        return false;
    }
    WinHelpBitmap_free(out);
    *out = result;
    return true;
}

bool winhelp_bitmap_decode(SlConstByteSpan mrb, WinHelpBitmap *out) {
    if (!out) return false;
    if (mrb.size >= 2 && mrb.data[0] == 'B' && mrb.data[1] == 'M')
        return dib_bitmap_decode(mrb, out);
    if (mrb.size < 100) return false;
    const uint16_t magic = mrb_u16(mrb.data);
    if (magic != 0x506c && magic != 0x706c) return false;
    if (mrb.data[2] != 1) return false;
    const uint32_t image_off = mrb_u32(mrb.data + 4);
    if (image_off + 28 > mrb.size) return false;
    const uint8_t *im = mrb.data + image_off;
    if (im[0] != 6) return false; /* DIB-type image */
    const int xdpi = mrb_u16(im + 2), ydpi = mrb_u16(im + 4);
    const int stored_w = mrb_u16(im + 8);
    const int stored_h = mrb_u16(im + 10);
    if (xdpi <= 0 || ydpi <= 0 || stored_w <= 0 || stored_h <= 0)
        return false;
    const int width = stored_w * 96 / xdpi;
    const int height = stored_h * 96 / ydpi;
    if (width <= 0 || height <= 0 || width > 8192 ||
        height > 8192)
        return false;
    /* HLP form: bitCount byte 8, 16-entry palette, 4bpp.
     * MVB |bm form: bitCount byte 0x10, 256-entry palette,
     * 8bpp.  Pixel data starts at image_off + the u32 at
     * image+20 in both forms (0x5c / 0x41c on disc), which
     * also bounds the palette. */
    const bool eight_bpp = im[7] == 0x10;
    if (im[7] != 8 && !eight_bpp) return false;
    const size_t palette_count = eight_bpp ? 256 : 16;
    const size_t palette_off = image_off + 28;
    const size_t data_off = image_off + mrb_u32(im + 20);
    if (data_off < palette_off + palette_count * 4 ||
        data_off > mrb.size)
        return false;
    /* DIB rows are 4-byte aligned. */
    const size_t stride =
        (((size_t)width * (eight_bpp ? 8 : 4) + 31) / 32) * 4;
    SlBytes packed;
    sl_bytes_init(&packed);
    const size_t packed_size = stride * (size_t)height;
    bool decoded = false;
    if (im[1] == 2) {
        /* LZ77; hotspot records may trail the stream. */
        decoded = winhelp_lz77_decompress_prefix(
            sl_const_byte_span(mrb.data + data_off,
                               mrb.size - data_off),
            packed_size, &packed, NULL);
    } else if (im[1] == 1) {
        /* HC30 RLE: byte <0x80 repeats the next byte that many
         * times; byte >=0x80 copies (byte&0x7f) literals.
         * Verified exact on SL30 bm0 (47000 bytes). */
        size_t i = data_off;
        decoded = true;
        while (packed.size < packed_size) {
            if (i >= mrb.size) { decoded = false; break; }
            const uint8_t b = mrb.data[i++];
            if (b < 0x80) {
                if (i >= mrb.size ||
                    packed.size + b > packed_size) {
                    decoded = false;
                    break;
                }
                const size_t at = packed.size;
                sl_bytes_resize(&packed, at + b);
                memset(packed.data + at, mrb.data[i++], b);
            } else {
                const size_t n = b & 0x7f;
                if (i + n > mrb.size ||
                    packed.size + n > packed_size) {
                    decoded = false;
                    break;
                }
                const size_t at = packed.size;
                sl_bytes_resize(&packed, at + n);
                memcpy(packed.data + at, mrb.data + i, n);
                i += n;
            }
        }
    }
    if (!decoded || packed.size != packed_size) {
        sl_bytes_free(&packed);
        return false;
    }
    WinHelpBitmap result;
    WinHelpBitmap_init(&result);
    result.width = width;
    result.height = height;
    result.stored_width = stored_w;
    result.stored_height = stored_h;
    result.data_size_field = mrb_u32(im + 16);
    result.bit_count = eight_bpp ? 8 : 4;
    result.palette_count = palette_count;
    for (size_t i = 0; i < palette_count; ++i) {
        const uint8_t *e = mrb.data + palette_off + i * 4;
        result.palette[i][0] = e[2];
        result.palette[i][1] = e[1];
        result.palette[i][2] = e[0];
    }
    sl_bytes_resize(&result.pixels, (size_t)width * (size_t)height);
    for (int y = 0; y < height; ++y) {
        /* Stored bottom-up. */
        const uint8_t *row =
            packed.data + (size_t)(height - 1 - y) * stride;
        for (int x = 0; x < width; ++x) {
            uint8_t v;
            if (eight_bpp) {
                v = row[x];
            } else {
                const uint8_t byte = row[x / 2];
                v = (x & 1) ? (byte & 0x0f) : (byte >> 4);
            }
            result.pixels.data[(size_t)y * (size_t)width + (size_t)x] = v;
        }
    }
    sl_bytes_free(&packed);
    WinHelpBitmap_free(out);
    *out = result;
    return true;
}

/* WinHelp (.HLP) viewer data path (session 13 slice 7 container;
 * session 15 slice B |TOPIC body grammar).
 *
 * Bring-your-own-data: parses the user's own SL30.HLP / SL31.HLP at
 * runtime; no help text, topic text, or phrase text is embedded in
 * the port.  This is the data path behind the original's WinHelp
 * calls (_ProcMenuHelp 11:0xbf90, _HelpKeyDown 11:0xb22a, both
 * USER.171 WinHelp with the help filename at seg14:0xad04); the
 * tutor popup (_PopUpHelpWin 11:0x03b8) is NOT WinHelp -- it is
 * WINGALF type-10 text, see lifetutor.h.  _gDrawHelp (seg14:0xa940)
 * is a data word, not a function.
 *
 * Format recovery (static + structural validation against both
 * user-supplied files, aggregates only; oracle-unverified).  The
 * grammar below is the documented HC30/HC31 WinHelp format; every
 * rule marked "disc" was additionally verified exactly on both
 * SL30.HLP (Minor 15, HC30) and SL31.HLP (Minor 21, HC31), see
 * notes/session15_help.md for counts.
 *  - File header 16 B: magic 0x00035f3f, directory offset, -1,
 *    file size (exact in both files).
 *  - Internal files: 9 B header (reserved u32, used u32, flags u8)
 *    then `used` bytes.  Directory is itself an internal file
 *    holding a B-tree (magic 0x293b, 38 B header, page size =
 *    header byte 5 * 256, structure string at +6, total pages /
 *    levels / entries at +30/+32/+34).  Leaf pages: 8 B header
 *    (unused, count, prev, next); a page is a leaf iff its entries
 *    parse inside the page and consumed + unused == page size
 *    (this rejects the index page in both multi-level trees).
 *    Directory entries: NUL name + u32 offset (106 in SL30,
 *    104 in SL31, every offset a valid internal-file header).
 *  - |SYSTEM: u16 magic 0x036c, u16 Minor (15 = HC30, 21 = HC31),
 *    u16 Major (1), u32 generation date.  HC31 then has u16 Flags
 *    at +10 (0 = plain 4 KiB topic blocks, 4 = LZ77 4 KiB blocks,
 *    8 = LZ77 2 KiB blocks) and (type u16, size u16, data) records
 *    from +12 (1 = title, 2 = copyright, 3 = contents TOPICOFFSET,
 *    4 = config macros).  HC30 is never compressed, uses 2 KiB
 *    topic blocks, and stores the title as a NUL string at +12.
 *  - |CTXOMAP: u16 count + count * {u32 context id, u32 topic
 *    reference} (545 entries, byte-exact size in both files).  The
 *    reference is a TOPICPOS in HC30, a TOPICOFFSET in HC31.
 *  - |CONTEXT (SL31 only): B-tree, structure "L4", 545 leaf
 *    entries {u32 context-name hash, u32 TOPICOFFSET}.
 *  - |TOMAP (SL30 only): u32 TOPICPOS array indexed by topic
 *    number (numbers start at 16; index 0 is the contents topic).
 *  - |KWBTREE/|KWDATA: keyword B-tree (structure "i24", leaf
 *    entries {NUL keyword, u16 count, u32 offset into |KWDATA});
 *    |KWDATA is a u32 array of topic references (TOPICPOS in HC30,
 *    TOPICOFFSET in HC31).  Disc: 166 keywords, 462 references,
 *    all resolving to topics in both files.
 *  - |Phrases: u16 count, u16 256, then count+1 u16 offsets.
 *    Plain form (SL30): phrase i at data+4+offsets[i], length
 *    offsets[i+1]-offsets[i], offsets[count]+4 == used size.
 *    LZ77 form (SL31): extra u16 decompressed size + u16 zero
 *    before the offsets; phrase area after the table is LZ77,
 *    decompressing to exactly that size, and
 *    offsets[count]-offsets[0] == decompressed size.
 *  - WinHelp LZ77: control byte, bits LSB-first; bit 0 = literal
 *    byte, bit 1 = 2-byte match {b1, b2}: length (b2>>4)+3,
 *    distance (((b2&0x0f)<<8)|b1) + 1, copy from
 *    output[-distance].  (Session 15 correction: the +1 was
 *    missing in session 13; without it the SL31 topic chain
 *    disintegrates after the first block and phrase text is
 *    silently wrong, with it every link, phrase expansion and
 *    command stream in both files parses exactly.)
 *  - |TOPIC is a sequence of fixed-size blocks (2 KiB HC30,
 *    4 KiB HC31 here), each with a 12 B header {LastTopicLink,
 *    FirstTopicLink, LastTopicHeader} followed by plain or LZ77
 *    data.  Joining the block payloads (decompressed where LZ77)
 *    end to end gives one stream of TOPICLINK records; a record
 *    may cross a block boundary, continuing at the next block's
 *    first data byte.  Disc: 57 blocks / 115920 joined bytes in
 *    SL30, 25 blocks / 124343 joined bytes in SL31.
 *  - TOPICPOS addresses a record: HC30 counts bytes of the
 *    |TOPIC payload including the 12 B block headers (first
 *    record at 12); HC31 is 12 + block*16384 + offset into the
 *    block's decompressed data, whatever the on-disk block size.
 *  - TOPICOFFSET (HC31 topic references) is block*32768 +
 *    character count, where the count accumulates the
 *    TopicLength of the text/table records starting in that
 *    block before the referenced position.  A topic's offset is
 *    taken at its first text record (this matters for the four
 *    disc topics whose header ends one block and whose text
 *    starts the next: their offset is block*32768 exactly).
 *  - TOPICLINK: 21 B header {u32 BlockSize (whole record),
 *    u32 DataLen2 (LinkData2 length after phrase expansion),
 *    u32 PrevBlock, u32 NextBlock, u32 DataLen1 (offset of
 *    LinkData2 from the record start), u8 RecordType}, then
 *    LinkData1 (formatting) and LinkData2 (strings).  Prev/Next
 *    are byte deltas in HC30 (Next 0 or pointing past the end
 *    terminates) and absolute TOPICPOS in HC31 (Next -1 or 0
 *    terminates).  RecordType 2 = topic header, 1 = HC30 text,
 *    0x20 = HC31 text, 0x23 = HC31 table (none on disc).
 *    Disc: 1113 links in SL30 (547 headers, 566 text), 1112 in
 *    SL31 (547 headers, 565 text); Prev/Next consistent at
 *    every link in both.
 *  - LinkData2 phrase compression: when DataLen2 exceeds the
 *    stored size (BlockSize-DataLen1) the stored bytes are
 *    phrase-coded: a byte 0 or >= 15 is literal, a byte 1..15
 *    starts a two-byte code (byte-1)*256+next; emit phrase
 *    code/2 and append a space when code is odd.  Expansion
 *    must yield exactly DataLen2 bytes.  Disc: exact at all
 *    2225 records.
 *  - Topic header LinkData1: HC30 {u32 topic size, i32 browse
 *    prev topic number, i32 browse next topic number} (12 B);
 *    HC31 {u32 topic size, u32 browse prev TOPICOFFSET, u32
 *    browse next TOPICOFFSET, u32 topic number, u32 non-scroll
 *    TOPICPOS or -1, u32 scroll TOPICPOS, u32 next-topic
 *    TOPICPOS} (28 B).  LinkData2 is the title string, then any
 *    entry macros, NUL-separated (no NUL and no macros on disc;
 *    the title is then the whole of LinkData2).
 *  - Text record LinkData1: clong rest-size (bytes of LinkData1
 *    after the clong and, for 0x20/0x23, after the following
 *    cushort TopicLength; exact on disc), then for 0x20/0x23 a
 *    cushort TopicLength (== DataLen2 + picture hotspot count,
 *    exact on disc), then a paragraph-info block, then the
 *    formatting command stream.  Compressed integers: cshort /
 *    cushort are 1 byte when even (value byte/2, cshort biased
 *    by -64) and 2 bytes when odd (byte/2 + 128*next, cshort
 *    biased by -16384); clong / culong are the same idea over
 *    2/4 bytes with biases -16384 / -67108864 for clong.
 *  - Paragraph info: u8 unknown (0 on disc), i8 biased byte
 *    (0x80 on disc), u16 id, u16 flag bits; set bits add fields
 *    in order: 0x0001 clong unknown, 0x0002 cshort space above,
 *    0x0004 cshort space below, 0x0008 cshort line spacing,
 *    0x0010 cshort left indent, 0x0020 cshort right indent,
 *    0x0040 cshort first-line indent, 0x0100 border (u8 flags +
 *    i16 width), 0x0200 tab stops (cshort count, then cushort
 *    stops, each followed by a cushort tab type when the stop
 *    has bit 0x4000); 0x0400 right-aligns, 0x0800 centres.
 *    Disc: flag bits are 0 in all 1131 text records, so the
 *    optional fields are implemented from the documented
 *    grammar and synthetic-tested only (labelled unverified).
 *  - Command stream: strings and commands alternate -- output
 *    the next NUL-separated string from LinkData2, then read
 *    one command byte from LinkData1 -- until 0xFF.  Both
 *    streams are consumed exactly (disc: all 1131 records).
 *    Codes: 0x20 vfld marker (u32), 0x21 dtype marker (u16),
 *    0x80 font change (u16 descriptor index), 0x81 line break,
 *    0x82 end of paragraph, 0x83 tab, 0x86/0x87/0x88 picture
 *    or embedded object inline/left/right (u8 type, clong
 *    size, cushort hotspot count when type is 0x22, then size
 *    bytes; type 3/0x22 starts i16 embedded flag + u16 picture
 *    number when not embedded, type 5 is an embedded object),
 *    0x89 end of hotspot, 0x8B non-breaking space (not stored
 *    in LinkData2), 0x8C non-breaking hyphen (hyphen stored),
 *    0xC8/0xCC macro hotspot (u16 length, length-3 macro
 *    bytes), 0xE0..0xE3/0xE6/0xE7 popup (even) / jump (odd) to
 *    a topic (u32 target: topic number in HC30, context-name
 *    hash in HC31), 0xEA/0xEB/0xEE/0xEF popup/jump to another
 *    file or window (u16 struct size, then u8 type, u32 hash,
 *    and by type a u8 window number (1), a NUL file name (4),
 *    or file and window names (6)), 0xFF end of commands.
 *    Disc codes: 0x80, 0x82, 0x83, 0x86, 0x87, 0x89, 0xE0/0xE1
 *    (SL30) / 0xE2/0xE3 (SL31), 0xFF; every jump/popup target
 *    resolves (798/798 in each file) and every picture number
 *    names an existing bmN / |bmN internal file (100/100).
 *  - Context-name hash (HC31): hash = hash*43 + value(c) over
 *    the legal alphabet, value 1..9 for '1'..'9', 10 for '0',
 *    12 for '.', 13 for '_', 17..42 for 'A'..'Z'/'a'..'z';
 *    the empty name hashes to 1.  No context name is stored in
 *    either disc file, so the hash itself is documented-only
 *    (labelled unverified); hash -> topic resolution through
 *    |CONTEXT is disc-verified.
 *
 * Multimedia Viewer title (SIMLIFE.MVB, session 29 item 6):
 * |SYSTEM Minor 27, flags 4 (LZ77 4 KiB topic blocks, HC31
 * geometry).  The same TOPICLINK grammar carries the manual:
 * 11 chapter topics (browse prev/next are exact TOPICOFFSETs,
 * contents offset 0), 18 text + 2395 table records.  Disc-proven
 * MediaView differences, all consumed exactly: paragraph flag
 * bits 0x2000/0x4000 occur with no optional field (the standard
 * optional fields for the low bits follow as documented);
 * table cells are {i16 column, u8 1, clong cell length,
 * paragraph, commands} and the table terminator is a bare
 * i16 -1 at the record end; keyword indexes are five sets
 * |0KWBTREE..|4KWBTREE with matching |nKWDATA (same i24
 * grammar, refs are TOPICOFFSETs into a chapter, resolved to
 * the containing topic); |CONTEXT hash entries resolve the
 * same way; embedded-object pictures (type 5) carry a
 * 6-byte zero prefix + an ASCII object command naming a
 * .bmp internal file for the bitmap objects; type-0x22
 * pictures name |bm0..|bm2, which are the 8bpp MRB variant
 * below.  |MVINDEX (full-text index), |CATALOG, |TTLBTREE,
 * |nKWMAP, init/words.txt and the .pal entries are classified
 * container entries only: their internal grammar is not
 * decoded (search below runs over the parsed topic text and
 * the keyword sets, not |MVINDEX).
 *
 * Limits (labelled, not faked): macro/external hotspots and
 * the 0x20/0x21/0x81/0x8B/0x8C codes do not occur in the HLP
 * files (0x81 occurs in the MVB); they are implemented from
 * the documented grammar and covered by synthetic fixtures.
 * Hall phrase compression (|PhrIndex/|PhrImage, WinHelp 4)
 * is not supported and is rejected.  Font descriptors
 * (|FONT) are parsed by winhelp_fonts (sweep 2); rendering
 * with them remains the caller's.  Rendering (fonts, colours,
 * hotspot underline) is the caller's; the view API below
 * supplies wrapped text lines and scrolling.
 *
 * Ownership: WinHelpFile / WinHelpDocument / WinHelpView own
 * their contents; out-parameters must be initialised and are
 * reset on success, untouched on failure.  Pointers returned by
 * the document lookups borrow from the document and stay valid
 * until it is freed or reopened. */
#ifndef SIMLIFE_HELP_VIEWER_H
#define SIMLIFE_HELP_VIEWER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "c_util.h"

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

#define WINHELP_MAGIC 0x00035f3fu
#define WINHELP_BTREE_MAGIC 0x293bu
#define WINHELP_SYSTEM_MAGIC 0x036cu
/* HC31 TOPICPOS block stride in the decompressed address space. */
#define WINHELP_TOPICPOS_STRIDE 16384u
/* HC31 TOPICOFFSET block stride in character-count space. */
#define WINHELP_TOPICOFFSET_STRIDE 32768u
/* Legacy name: the session-13 first-block prefix size. */
#define WINHELP_TOPIC_BLOCK_SIZE 4096u

typedef struct {
    SlString name;      /* internal name, e.g. "|TOPIC" (user data) */
    uint32_t offset;    /* internal-file header offset in file */
    uint32_t reserved;  /* header word 0 */
    uint32_t used;      /* header word 1: payload byte count */
    uint8_t flags;      /* header byte 8 */
} WinHelpEntry;
void WinHelpEntry_init(WinHelpEntry *self);
void WinHelpEntry_free(WinHelpEntry *self);

typedef struct {
    SlBytes data; /* owned copy of the whole .HLP */
    struct { WinHelpEntry *data; size_t size, cap; } entries;
    uint32_t directory_offset;
} WinHelpFile;
void WinHelpFile_init(WinHelpFile *self);
void WinHelpFile_free(WinHelpFile *self);

/* Parse header + directory B-tree.  error may be NULL. */
bool winhelp_parse(SlConstByteSpan bytes, WinHelpFile *out,
                   SlString *error);
const WinHelpEntry *winhelp_find(const WinHelpFile *self,
                                 const char *name);
/* Payload span of an entry (into self->data; do not free). */
SlConstByteSpan winhelp_entry_data(const WinHelpFile *self,
                                   const WinHelpEntry *entry);

/* WinHelp LZ77 (see header comment; distance field + 1).
 * expected_size 0 = any size; otherwise the output must be
 * exactly that size and the input must be consumed exactly
 * (trailing control bits in the final control byte are allowed
 * only once the size is reached).  out is reset on success,
 * untouched on failure. */
bool winhelp_lz77_decompress(SlConstByteSpan in, size_t expected_size,
                             SlBytes *out);
/* Decompress at most target_size bytes from the start of a stream
 * (TOPIC block form); *consumed (may be NULL) receives input bytes
 * used.  A match crossing the target is truncated, as the block
 * boundary requires. */
bool winhelp_lz77_decompress_prefix(SlConstByteSpan in,
                                    size_t target_size, SlBytes *out,
                                    size_t *consumed);

/* |SYSTEM header.  word0 is the magic, word1 the Minor version
 * (kept from session 13).  flags is meaningful only when
 * minor > 16; contents_offset is the HC31 contents TOPICOFFSET
 * (SYSTEM record 3) when has_contents is true. */
typedef struct {
    uint16_t word0;
    uint16_t word1;
    uint32_t used;
    uint16_t minor;
    uint16_t major;
    uint16_t flags;
    bool has_contents;
    uint32_t contents_offset;
} WinHelpSystemInfo;
/* |FONT (sweep 2, disc-verified SL30/SL31): header u16
 * face-name count (69), u16 descriptor count (2/6), u16
 * names offset (8), u16 descriptors offset (1388); face
 * names are 20-byte NUL-padded fields; descriptors are
 * 11 bytes: face index, size in half-points, then 9 raw
 * bytes (weight/italic/colour fields unlabelled). */
#define WINHELP_MAX_FONT_FACES 256
#define WINHELP_MAX_FONT_DESCRIPTORS 256
typedef struct {
    uint8_t face_index;
    uint8_t size_halfpoints;
    uint8_t raw[11];
} WinHelpFontDescriptor;
typedef struct {
    size_t face_count;
    char faces[WINHELP_MAX_FONT_FACES][20];
    size_t descriptor_count;
    WinHelpFontDescriptor
        descriptors[WINHELP_MAX_FONT_DESCRIPTORS];
} WinHelpFonts;
bool winhelp_fonts(const WinHelpFile *self, WinHelpFonts *out);
bool winhelp_system_info(const WinHelpFile *self,
                         WinHelpSystemInfo *out);
/* Help title from |SYSTEM (user data), reset into out. */
bool winhelp_system_title(const WinHelpFile *self, SlString *out);

/* |CTXOMAP context index.  topic_raw_offset is a TOPICPOS in
 * HC30 files and a TOPICOFFSET in HC31 files. */
typedef struct {
    uint32_t context_id;
    uint32_t topic_raw_offset;
} WinHelpContextEntry;
typedef struct {
    struct { WinHelpContextEntry *data; size_t size, cap; } entries;
} WinHelpContextMap;
void WinHelpContextMap_init(WinHelpContextMap *self);
void WinHelpContextMap_free(WinHelpContextMap *self);
bool winhelp_ctxomap_parse(const WinHelpFile *self,
                           WinHelpContextMap *out);
/* Raw topic reference for a context id, or -1 when absent. */
int64_t winhelp_ctxomap_lookup(const WinHelpContextMap *map,
                               uint32_t context_id);

/* |CONTEXT B-tree ("L4") entries: context-name hash ->
 * TOPICOFFSET. */
typedef struct {
    uint32_t key;
    uint32_t topic_raw_offset;
} WinHelpContextBTreeEntry;
typedef struct {
    struct {
        WinHelpContextBTreeEntry *data;
        size_t size, cap;
    } entries;
} WinHelpContextBTree;
void WinHelpContextBTree_init(WinHelpContextBTree *self);
void WinHelpContextBTree_free(WinHelpContextBTree *self);
/* False when |CONTEXT is absent (SL30) or malformed. */
bool winhelp_context_btree_parse(const WinHelpFile *self,
                                 WinHelpContextBTree *out);

/* TOPICOFFSET decode (HC31; session-15 correction of the
 * session-13 hypothesis, which used the wrong stride). */
typedef struct {
    uint32_t block;
    union {
        uint32_t char_count;
        uint32_t in_block; /* legacy alias of char_count */
    };
} WinHelpTopicOffset;
WinHelpTopicOffset winhelp_topic_offset_decode(uint32_t raw);
/* Context-name hash over the HC31 legal alphabet (see header
 * comment).  False when the name contains another character. */
bool winhelp_context_name_hash(const char *name, uint32_t *out);

/* |Phrases table, both plain and LZ77 forms.  Phrase strings are
 * user data extracted at runtime. */
typedef struct {
    struct { SlString *data; size_t size, cap; } phrases;
    bool lz77; /* true for the SL31 form */
} WinHelpPhrases;
void WinHelpPhrases_init(WinHelpPhrases *self);
void WinHelpPhrases_free(WinHelpPhrases *self);
bool winhelp_phrases_parse(const WinHelpFile *self,
                           WinHelpPhrases *out);
/* Phrase-expand stored LinkData2 bytes; the result must be
 * exactly expected_size bytes.  phrases may be NULL only when
 * no phrase token occurs.  out is reset on success. */
bool winhelp_phrase_expand(const WinHelpPhrases *phrases,
                           SlConstByteSpan stored,
                           size_t expected_size, SlBytes *out);

/* Plain topic-record header words at a record start in the
 * joined |TOPIC stream (see WinHelpDocument).  Kept from
 * session 13; the full grammar is in the document API below. */
typedef struct {
    uint32_t word[5];
} WinHelpTopicRecordHeader;
bool winhelp_topic_record_header(SlConstByteSpan topic_stream,
                                 size_t offset,
                                 WinHelpTopicRecordHeader *out);

/* First |TOPIC block's data (after its 12 B header),
 * decompressed when the file is LZ77-compressed.  The form is
 * derived from |SYSTEM; the lz77 argument is legacy and ignored
 * (session-15 correction: this used to return a fixed 4096-byte
 * prefix spanning block headers in plain files). */
bool winhelp_topic_first_block(const WinHelpFile *self, bool lz77,
                               SlBytes *out);

/* --- Document: whole |TOPIC grammar, topics extracted ------- */

typedef enum {
    WINHELP_HOTSPOT_JUMP = 0,   /* 0xE1/0xE3/0xE7, 0xEB/0xEF ext */
    WINHELP_HOTSPOT_POPUP = 1,  /* 0xE0/0xE2/0xE6, 0xEA/0xEE ext */
    WINHELP_HOTSPOT_MACRO = 2   /* 0xC8/0xCC */
} WinHelpHotspotKind;

typedef struct {
    WinHelpHotspotKind kind;
    uint8_t code;        /* raw command byte */
    bool external;       /* 0xEA/0xEB/0xEE/0xEF form */
    bool underlined;     /* green-underline form (not 0xE6/0xE7…) */
    uint32_t target;     /* HC30 topic number / HC31 name hash */
    size_t text_start;   /* byte range in the topic plain_text */
    size_t text_end;
    SlString macro;      /* macro hotspots only (user data) */
    SlString file_name;  /* external only, may be empty */
    SlString window_name;/* external only, may be empty */
} WinHelpHotspot;
void WinHelpHotspot_init(WinHelpHotspot *self);
void WinHelpHotspot_free(WinHelpHotspot *self);

typedef enum {
    WINHELP_OBJECT_NONE = 0,  /* plain picture reference */
    WINHELP_OBJECT_BITMAP,    /* VERMONT1 DBB001 .bmp object */
    WINHELP_OBJECT_LINE,      /* VERMONT1 LINE rule */
    WINHELP_OBJECT_BLOCK,     /* VRX1 BLOCK heading block */
    WINHELP_OBJECT_TOC,       /* simlife_toc contents object */
    WINHELP_OBJECT_OTHER      /* unrecognised object command */
} WinHelpObjectKind;

typedef struct {
    uint8_t code;          /* 0x86 inline, 0x87 left, 0x88 right */
    uint8_t type;          /* 3 / 0x22 picture, 5 embedded object */
    bool embedded;         /* picture data inline in LinkData1 */
    int32_t picture_number;/* -1 when embedded / not a picture */
    uint16_t hotspot_count;/* type 0x22 only, else 0 */
    size_t text_offset;    /* position in the topic plain_text */
    SlString internal_name;/* "bmN" (HC30) / "|bmN" (HC31), the
                              .bmp file an embedded bitmap object
                              names (MVB type 5), or "" */
    bool internal_exists;  /* internal_name is in the directory */
    SlString object_text;  /* type 5 embedded-object command
                              (user data), or "" */
    WinHelpObjectKind object_kind;
    SlString object_dll;   /* parsed object command parts */
    SlString object_verb;
    SlString object_params; /* inside the backquote pair */
    int line_thickness;    /* LINE: params field 1, else 0 */
    uint8_t line_rgb[3];   /* LINE: params fields 2-4 */
    int line_percent;      /* LINE: params field 5 */
    SlString block_text;   /* BLOCK: heading text (user data) */
} WinHelpPicture;
void WinHelpPicture_init(WinHelpPicture *self);
void WinHelpPicture_free(WinHelpPicture *self);

typedef struct {
    SlString title;      /* user data */
    /* Body as plain text: strings in order, 0x82 -> "\n\n",
     * 0x81 -> "\n", 0x83 -> "\t", 0x8B -> " ", pictures and
     * font changes contribute nothing.  Hotspot text is inline
     * at [text_start, text_end). */
    SlString plain_text;
    struct { SlString *data; size_t size, cap; } macros;
    struct { WinHelpHotspot *data; size_t size, cap; } hotspots;
    struct { WinHelpPicture *data; size_t size, cap; } pictures;
    uint32_t topic_pos;    /* TOPICPOS of the header record */
    uint32_t topic_offset; /* TOPICOFFSET (HC31) / TOPICPOS (HC30) */
    uint32_t topic_size;   /* header BlockSize field (raw) */
    int64_t browse_prev;   /* raw; -1 / 0xffff = none (HC30 topic
                              number, HC31 TOPICOFFSET) */
    int64_t browse_next;
    uint32_t topic_number; /* HC31 header field; HC30 sequence
                              index + 16 is NOT stored here */
    bool has_topic_number; /* true only for HC31 */
    size_t record_count;   /* text/table records in this topic */
    /* Per-record start positions, parallel arrays: the record's
     * TOPICOFFSET-form reference (block*32768 + char count at
     * its start; HC30: TOPICPOS) and the plain_text byte offset
     * where its text begins.  Keyword/context references into
     * the middle of a chapter resolve through these. */
    struct { uint32_t *data; size_t size, cap; } record_refs;
    struct { size_t *data; size_t size, cap; }
        record_plain_offsets;
} WinHelpTopic;
void WinHelpTopic_init(WinHelpTopic *self);
void WinHelpTopic_free(WinHelpTopic *self);

typedef struct {
    SlString keyword; /* user data, as stored */
    struct { uint32_t *data; size_t size, cap; } topic_refs;
    int set; /* -1 = |KWBTREE (HLP); 0..4 = MVB |nKWBTREE set */
} WinHelpKeyword;
void WinHelpKeyword_init(WinHelpKeyword *self);
void WinHelpKeyword_free(WinHelpKeyword *self);

typedef struct {
    uint32_t offset;   /* TOPICOFFSET */
    SlString title;    /* user data */
} WinHelpTitleEntry;
void WinHelpTitleEntry_init(WinHelpTitleEntry *self);
void WinHelpTitleEntry_free(WinHelpTitleEntry *self);

typedef struct {
    int set;           /* keyword set 0..4 */
    uint32_t first_index; /* first keyword on the leaf page */
    uint16_t page;     /* leaf page number within |nKWBTREE */
} WinHelpKeywordMapEntry;

typedef struct {
    SlString word;     /* sparse directory key (user data) */
    int block_id;
} WinHelpMvIndexDirEntry;
void WinHelpMvIndexDirEntry_init(WinHelpMvIndexDirEntry *self);
void WinHelpMvIndexDirEntry_free(WinHelpMvIndexDirEntry *self);

typedef struct {
    SlString label;    /* tab label (user data) */
    SlString macro;    /* tab macro text (user data) */
    SlString tooltip;  /* user data, may be empty */
} WinHelpTab;
void WinHelpTab_init(WinHelpTab *self);
void WinHelpTab_free(WinHelpTab *self);

typedef struct {
    WinHelpFile file;
    bool hc30;
    bool is_mvb; /* Multimedia Viewer title (|MVINDEX present
                    or Minor 27); grammar notes above */
    size_t keyword_set_count; /* keyword index sets parsed */
    uint16_t minor;
    uint16_t flags;
    uint32_t block_size; /* on-disk |TOPIC block size */
    bool lz77;           /* topic blocks are LZ77-compressed */
    SlBytes joined;      /* joined block payloads (record stream) */
    size_t block_count;
    WinHelpPhrases phrases;
    bool has_phrases;
    WinHelpContextMap ctxomap;
    bool has_ctxomap;
    WinHelpContextBTree context;
    bool has_context;
    struct { uint32_t *data; size_t size, cap; } tomap;
    struct { WinHelpKeyword *data; size_t size, cap; } keywords;
    struct { WinHelpTopic *data; size_t size, cap; } topics;
    /* Verification aggregates (disc values in the note). */
    size_t link_count;
    size_t text_record_count;
    size_t table_record_count;
    size_t hotspot_count;
    size_t picture_count;
    size_t font_change_count;
    size_t paragraph_end_count;
    size_t topic_length_mismatches; /* TopicLength != DataLen2 +
                                       picture hotspots */
    size_t rest_size_mismatches;    /* clong rest-size inexact */
    /* Session 30 item 3: MVB completion data (empty/absent
     * in plain HLP files). */
    struct { SlString *data; size_t size, cap; } config_macros;
    struct { SlString *data; size_t size, cap; }
        keyword_list_names; /* per set 0..4, may be empty */
    struct { SlString *data; size_t size, cap; } window_names;
    bool has_catalog;
    uint16_t catalog_header[4];
    struct { uint32_t *data; size_t size, cap; } catalog_offsets;
    struct { WinHelpTitleEntry *data; size_t size, cap; } titles;
    struct { WinHelpKeywordMapEntry *data; size_t size, cap; }
        keyword_maps;
    bool has_mvindex;
    size_t mvindex_pages;
    uint16_t mvindex_header[18];
    struct { WinHelpMvIndexDirEntry *data; size_t size, cap; }
        mvindex_directory;
    size_t fts_word_count; /* words.txt lines, 0 when absent */
    struct { WinHelpTab *data; size_t size, cap; } tabs;
    int toc_start_level;   /* init [Toc], 0 when absent */
    int index_show;        /* init [Index] Show, -1 absent */
    struct { int *data; size_t size, cap; } print_topics;
} WinHelpDocument;
void WinHelpDocument_init(WinHelpDocument *self);
void WinHelpDocument_free(WinHelpDocument *self);
/* Parse a whole .HLP and extract every topic.  Rejects Hall
 * compression and any record the grammar cannot consume
 * exactly.  error may be NULL. */
bool winhelp_document_open(SlConstByteSpan bytes,
                           WinHelpDocument *out, SlString *error);

/* Lookups; NULL when absent.  Borrowed pointers (see ownership). */
const WinHelpTopic *winhelp_document_contents(
    const WinHelpDocument *self);
const WinHelpTopic *winhelp_document_topic_by_context_id(
    const WinHelpDocument *self, uint32_t context_id);
/* HC31 TOPICOFFSET / HC30 TOPICPOS reference. */
const WinHelpTopic *winhelp_document_topic_by_ref(
    const WinHelpDocument *self, uint32_t topic_ref);
/* HC31 context-name hash (|CONTEXT); NULL in HC30 files. */
const WinHelpTopic *winhelp_document_topic_by_hash(
    const WinHelpDocument *self, uint32_t hash);
const WinHelpTopic *winhelp_document_topic_by_context_name(
    const WinHelpDocument *self, const char *name);
/* ASCII case-insensitive keyword match; fills up to cap topic
 * pointers (out may be NULL) and returns the total match count. */
size_t winhelp_document_keyword_topics(
    const WinHelpDocument *self, const char *keyword,
    const WinHelpTopic **out, size_t cap);
/* Resolve a jump/popup hotspot of a topic in this document;
 * NULL for macro/external hotspots and unresolvable targets. */
const WinHelpTopic *winhelp_document_follow_hotspot(
    const WinHelpDocument *self, const WinHelpTopic *topic,
    size_t hotspot_index);
const WinHelpTopic *winhelp_document_browse_prev(
    const WinHelpDocument *self, const WinHelpTopic *topic);
const WinHelpTopic *winhelp_document_browse_next(
    const WinHelpDocument *self, const WinHelpTopic *topic);

/* Full-text search over topic titles and plain text (ASCII
 * case-insensitive substring; the MVB |MVINDEX grammar is not
 * decoded, see above).  Hits are in document order; a title
 * hit reports plain_offset 0.  Fills up to cap hits (out may
 * be NULL) and returns the total hit count.  Empty query
 * matches nothing. */
typedef struct {
    size_t topic_index;
    size_t plain_offset; /* byte offset into topic plain_text */
} WinHelpSearchHit;
size_t winhelp_document_search(const WinHelpDocument *self,
                               const char *query,
                               WinHelpSearchHit *out, size_t cap);

/* Session 30 item 3 lookups.  Catalog/title entries resolve
 * to the containing topic (NULL when out of range).  The
 * MVINDEX block for a term is the directory entry with the
 * greatest key not past the term (ASCII case-insensitive),
 * or -1 when there is no directory / the term sorts before
 * the first key.  Keyword list name is "" when unnamed. */
const WinHelpTopic *winhelp_document_catalog_topic(
    const WinHelpDocument *self, size_t index);
const WinHelpTopic *winhelp_document_title_topic(
    const WinHelpDocument *self, size_t index);
int winhelp_mvindex_block_for_term(const WinHelpDocument *self,
                                   const char *term);
const char *winhelp_document_keyword_list_name(
    const WinHelpDocument *self, int set);

/* Macro call parsing (config/entry/tab/hotspot macro text).
 * A call is Verb(arg, ...) where args are backquote- or
 * double-quote-delimited strings, numbers, or nested calls
 * kept as raw text.  Parsing never executes anything; the
 * viewer interprets a safe verb subset.  Malformed text
 * (unbalanced quotes/parens, empty verb) is rejected. */
typedef struct {
    SlString verb;
    struct { SlString *data; size_t size, cap; } args;
} WinHelpMacroCall;
void WinHelpMacroCall_init(WinHelpMacroCall *self);
void WinHelpMacroCall_free(WinHelpMacroCall *self);
bool winhelp_macro_parse(const char *text, WinHelpMacroCall *out);
/* Split a macro sequence on ';' outside quotes/parens and
 * parse each call; appends to out (initialised by caller).
 * False when any part is malformed. */
typedef struct {
    WinHelpMacroCall *data;
    size_t size, cap;
} WinHelpMacroList;
void WinHelpMacroList_init(WinHelpMacroList *self);
void WinHelpMacroList_free(WinHelpMacroList *self);
bool winhelp_macro_parse_sequence(const char *text,
                                  WinHelpMacroList *out);

/* --- View: one open topic, wrapped lines, scrolling --------- */

typedef struct {
    const WinHelpDocument *doc;   /* borrowed */
    const WinHelpTopic *topic;    /* borrowed; NULL = closed */
    size_t wrap_width;            /* columns; 0 = unwrapped */
    size_t scroll_line;           /* first visible line */
    struct { SlString *data; size_t size, cap; } lines;
    /* plain_text byte offset of each line's first character,
     * for hotspot hit-testing against WinHelpHotspot ranges. */
    struct { size_t *data; size_t size, cap; } line_offsets;
} WinHelpView;
void WinHelpView_init(WinHelpView *self);
void WinHelpView_free(WinHelpView *self);
/* Open a topic: word-wrap its plain_text to wrap_width columns
 * (0 keeps paragraph lines whole; tabs expand to the next
 * multiple-of-8 column, a presentation choice).  Title is not
 * included; the caller draws topic->title separately.  Resets
 * scroll_line to 0.  False (view unchanged) when topic is NULL
 * or belongs to another document. */
bool winhelp_view_open_topic(WinHelpView *self,
                             const WinHelpDocument *doc,
                             const WinHelpTopic *topic,
                             size_t wrap_width);
bool winhelp_view_open_contents(WinHelpView *self,
                                const WinHelpDocument *doc,
                                size_t wrap_width);
bool winhelp_view_open_context_id(WinHelpView *self,
                                  const WinHelpDocument *doc,
                                  uint32_t context_id,
                                  size_t wrap_width);
/* Open the topic containing a TOPICOFFSET/TOPICPOS reference
 * and scroll to the record the reference falls in (keyword /
 * context navigation into a chapter).  False when the
 * reference resolves to no topic. */
bool winhelp_view_open_ref(WinHelpView *self,
                           const WinHelpDocument *doc,
                           uint32_t topic_ref, size_t wrap_width);
/* Open a topic and scroll so the line containing plain_offset
 * (a search hit) is first visible. */
bool winhelp_view_open_topic_at(WinHelpView *self,
                                const WinHelpDocument *doc,
                                const WinHelpTopic *topic,
                                size_t plain_offset,
                                size_t wrap_width);
void winhelp_view_close(WinHelpView *self);
/* Scroll by delta lines (negative = up), clamped so the last
 * page of page_lines lines stays full when possible. */
void winhelp_view_scroll(WinHelpView *self, int delta_lines,
                         size_t page_lines);
size_t winhelp_view_line_count(const WinHelpView *self);
/* Borrowed line text, "" when out of range. */
const char *winhelp_view_line(const WinHelpView *self, size_t index);
/* plain_text offset of a line's first character (0 when out of
 * range).  A hotspot covers a line when its [text_start,
 * text_end) range intersects [offset(line), offset(line+1)). */
size_t winhelp_view_line_plain_offset(const WinHelpView *self,
                                      size_t index);

/* --- Picture pixels: MRB (bmN) and MVB .bmp DIBs -------------
 * Session 18 recovery, verified on both HLP files: header
 * {u16 magic 0x506c (SL31) / 0x706c (SL30), u8 type 1, u8 0,
 * u32 image offset 8}; image {u8 type 6, u8 compression,
 * u16 xDpi, u16 yDpi, u8 planes 2, u8 bitCount, u16 width,
 * u16 height, u32 colors, u32 dataSize, u32 dataOffset,
 * u32 hotspotSize, u32 0, u32 0} then a BGRA palette then
 * compressed pixels.  HLP form: bitCount 8, 16-entry palette
 * (standard VGA colours), 4bpp packed pixels high nibble
 * first; compression 1 = HC30 RLE (byte <0x80 repeats the
 * next byte, >=0x80 copies byte&0x7f literals), 2 = LZ77
 * (same grammar as phrases; hotspot records may trail).
 * MVB |bm form (session 29 item 6, exact on all three):
 * bitCount 0x10, 256-entry palette, 8bpp pixels, LZ77
 * consuming the entry exactly to its end.  In both forms
 * pixel data starts at image_offset + dataOffset (the field
 * session 18 called hotspotOffset: 0x5c HLP, 0x41c MVB) and
 * rows are bottom-up, 4-byte aligned.  Pixel dimensions are
 * width*96/xDpi by height*96/yDpi (disc xDpi=yDpi=192, so
 * half the stored dimensions).  dataSize is not the
 * decompressed size and is reported raw.  Picture hotspots
 * are not decoded.
 * MVB .bmp internal files are plain Windows DIBs: BITMAPFILE
 * + BITMAPINFOHEADER, 8bpp (296 BI_RLE8, 5 BI_RGB) or 4bpp
 * BI_RGB (1), 256/16-entry BGRA palette; all 302 disc files
 * decode exactly (RLE8 streams end 0,0 0,1 plus a zero pad
 * pair).  winhelp_bitmap_decode accepts either container. */
typedef struct {
    int width;        /* pixels */
    int height;       /* pixels */
    int stored_width; /* header fields (dpi-scaled) */
    int stored_height;
    uint32_t data_size_field;
    int bit_count;          /* 4 (HLP MRB / DIB) or 8 */
    size_t palette_count;   /* 16 or 256 */
    uint8_t palette[256][3]; /* RGB */
    SlBytes pixels;   /* width*height palette indices, top-down */
} WinHelpBitmap;
void WinHelpBitmap_init(WinHelpBitmap *self);
void WinHelpBitmap_free(WinHelpBitmap *self);
/* Decode one bmN MRB or .bmp DIB entry payload.  False on
 * any structural mismatch (magic, type, palette bounds,
 * compressed size). */
bool winhelp_bitmap_decode(SlConstByteSpan mrb, WinHelpBitmap *out);

#endif /* SIMLIFE_HELP_VIEWER_H */

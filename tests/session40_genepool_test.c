/* Session 40: Gene Pool blank dropdowns/species box.
 * _DrawAllGeneStrings (10:0xaa54) + helper 10:0xa800 and
 * _DrawAlleleStrings (10:0xabe6) lifted as pure string-source
 * mappings (census_graph.h); main.c feeds the resolved
 * WINGALF type-4 strings as text overrides.  These checks pin
 * the disassembly-derived table/ptr for every switch case the
 * defaults exercise, plus range guards. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "test_compat.h"
#include "census_graph.h"

static int g_checks, g_failures;
#define CHECK(c, ...) do { ++g_checks; if (!(c)) { ++g_failures; \
    printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); \
    printf("\n"); } } while (0)

static void check_cont(bool animal, int sel, int table, int ptr) {
    CensusGeneString gs;
    CHECK(census_genepool_continuous_string(animal, sel, &gs),
          "cont %d/%d resolves", animal, sel);
    CHECK(gs.table == table && gs.ptr == ptr,
          "cont %d/%d = %d/%d, want %d/%d", animal, sel,
          gs.table, gs.ptr, table, ptr);
}

static void check_allele(bool animal, int sel, int idx, int table,
                         int ptr, const char *literal) {
    CensusGeneString out[7];
    CHECK(census_genepool_allele_strings(animal, sel, out),
          "allele %d/%d resolves", animal, sel);
    if (table) {
        CHECK(out[idx].table == table && out[idx].ptr == ptr,
              "allele %d/%d[%d] = %d/%d, want %d/%d", animal, sel,
              idx, out[idx].table, out[idx].ptr, table, ptr);
    } else {
        CHECK(out[idx].table == 0 && out[idx].literal &&
                  strcmp(out[idx].literal, literal) == 0,
              "allele %d/%d[%d] literal, want \"%s\"", animal, sel,
              idx, literal);
    }
}

int main(void) {
    /* SIMINIT defaults (sim_init.c): animal rows
     * 14,15,17,18,19,1,5,8,11; plant rows 1,2,3,4,5,6,7,8,9. */
    check_cont(true, 14, 1008, 20);
    check_cont(true, 15, 1013, 10);
    check_cont(true, 17, 1013, 12);
    check_cont(true, 18, 1011, 20);
    check_cont(true, 19, 1008, 21);
    check_cont(true, 1, 1011, 12);
    check_cont(true, 5, 1013, 1);
    check_cont(true, 8, 1013, 4);
    check_cont(true, 11, 1013, 7);
    check_cont(false, 1, 1013, 13);
    check_cont(false, 2, 1013, 14);
    check_cont(false, 3, 1013, 15);
    check_cont(false, 4, 1013, 1);
    check_cont(false, 5, 1013, 4);
    check_cont(false, 6, 1013, 7);
    check_cont(false, 7, 1008, 21);
    check_cont(false, 8, 1011, 12);
    check_cont(false, 9, 1008, 20);
    /* Every switch case resolves to a proven table. */
    for (int sel = 1; sel <= 23; ++sel) {
        CensusGeneString gs;
        CHECK(census_genepool_continuous_string(true, sel, &gs) &&
                  (gs.table == 1008 || gs.table == 1011 ||
                   gs.table == 1013) && gs.ptr >= 1,
              "animal cont sel %d proven table", sel);
    }
    for (int sel = 1; sel <= 9; ++sel) {
        CensusGeneString gs;
        CHECK(census_genepool_continuous_string(false, sel, &gs) &&
                  gs.ptr >= 1,
              "plant cont sel %d resolves", sel);
    }
    /* Out-of-switch bytes draw blank in the original. */
    CensusGeneString gs;
    CHECK(!census_genepool_continuous_string(true, 0, &gs),
          "animal cont 0 blank");
    CHECK(!census_genepool_continuous_string(true, 24, &gs),
          "animal cont 24 blank");
    CHECK(!census_genepool_continuous_string(false, 10, &gs),
          "plant cont 10 blank");
    CHECK(!census_genepool_continuous_string(true, 1, NULL),
          "cont NULL out rejected");

    /* Allele defaults: animal dgene 1, plant dgene 2. */
    check_allele(true, 1, 0, 1018, 8, NULL);
    check_allele(true, 1, 1, 1011, 26, NULL);
    check_allele(true, 1, 4, 1011, 35, NULL);
    check_allele(true, 1, 5, 0, 0, "");
    check_allele(false, 2, 0, 1015, 15, NULL);
    check_allele(false, 2, 1, 1015, 3, NULL);
    /* Numeric gene: DGROUP digit literals. */
    check_allele(true, 5, 0, 1011, 22, NULL);
    check_allele(true, 5, 1, 0, 0, "1");
    check_allele(true, 5, 2, 0, 0, "2");
    check_allele(true, 5, 3, 0, 0, "4");
    check_allele(true, 5, 4, 0, 0, "8");
    /* Cross-table cases. */
    check_allele(true, 3, 0, 1009, 20, NULL);
    check_allele(true, 3, 2, 1015, 10, NULL);
    check_allele(true, 8, 1, 1003, 13, NULL);
    check_allele(true, 6, 0, 1013, 20, NULL);
    check_allele(false, 5, 1, 1008, 37, NULL);
    check_allele(false, 6, 0, 1015, 17, NULL);
    CensusGeneString out[7];
    CHECK(!census_genepool_allele_strings(true, 0, out),
          "animal allele 0 blank");
    CHECK(!census_genepool_allele_strings(true, 10, out),
          "animal allele 10 blank");
    CHECK(!census_genepool_allele_strings(false, 7, out),
          "plant allele 7 blank");
    CHECK(!census_genepool_allele_strings(true, 1, NULL),
          "allele NULL out rejected");

    printf("session40_genepool_test: %d checks, %d failures\n",
           g_checks, g_failures);
    return g_failures ? 1 : 0;
}

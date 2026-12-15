/* SPDX-License-Identifier: Apache-2.0
 * Tiny same-ISA guest module used to self-test the AOT carrier in nx_aot/.
 * Deliberately depends on nothing (no libc calls, no data relocations beyond
 * what the linker emits) so a loader failure points at the carrier itself.
 */
__attribute__((visibility("default"))) int guest_answer(void) {
    return 42;
}

__attribute__((visibility("default"))) int guest_sum(int n) {
    int total = 0;
    for (int i = 1; i <= n; ++i) {
        total += i;
    }
    return total;
}

__attribute__((visibility("default"))) const char* guest_name(void) {
    return "nx-guest-test";
}

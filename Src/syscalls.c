/* Minimal stubs so newlib nano can link with -nostartfiles (GCC).
 * Arm Compiler 6 / Keil uses its own C library via __main — this file
 * is not added to the uVision project.
 */
#if defined(__GNUC__) && !defined(__ARMCC_VERSION)

void _init(void) {} /* newlib startup hook; nothing to run */
void _fini(void) {} /* newlib exit hook; the firmware never exits */

#endif

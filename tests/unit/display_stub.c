/* display.h for the old DisplayD-backend unit tests (displayd_test, assistreply_test): no display.c linked there,
 * display_present() 0 so the retired backend's fake path is taken, as before. */
#include "display.h"
int display_present(void) { return 0; }
int display_text_valid(const char *t) { (void)t; return 0; }
int display_text_show(const char *t, int s, int u) { (void)t; (void)s; (void)u; return -1; }
int display_assist_show(const char *t, int s) { (void)t; (void)s; return -1; }
void display_assist_clear(void) {}

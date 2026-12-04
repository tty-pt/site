#include <hyle-bud/hyle-bud.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "site_ui.h"

#include "list.c"
bud_node *idx_home_layout(
        const char *user, const char **mod_names, const char **mod_titles,
        const char **mod_subtitles, size_t mod_count);

EXTRA_LDLIBS = -lbud -lhyle-bud -lz
SRC = forge.c forge_acl.c forge_git.c forge_hl.c forge_collab.c ../software/markdown.c ux/forge_views.cx ux/forge_collab_views.cx
USE_SITE_UI = 1
DIRS = var/forge var/forge/state var/git var/releases

include ../../build.mk

FORGE_BINS = forge-git-worker ttypt-ssh-keys ttypt-git-shell
FORGE_BIN_CFLAGS = -std=c99 -Wall -Wextra -Werror -O2 -I. -I../auth

all: $(FORGE_BINS)

forge-git-worker: forge_git_worker.c forge_acl.c forge_acl.h ../auth/auth_cred.c ../auth/auth_cred.h
	$(ECHO_V) "  CC      $@"
	$(Q)$(CC) $(FORGE_BIN_CFLAGS) -o $@ forge_git_worker.c forge_acl.c ../auth/auth_cred.c

ttypt-ssh-keys: ttypt_ssh_keys.c ../auth/auth_cred.c ../auth/auth_cred.h
	$(ECHO_V) "  CC      $@"
	$(Q)$(CC) $(FORGE_BIN_CFLAGS) -o $@ ttypt_ssh_keys.c ../auth/auth_cred.c

ttypt-git-shell: ttypt_git_shell.c forge_acl.c forge_acl.h ../auth/auth_cred.c ../auth/auth_cred.h
	$(ECHO_V) "  CC      $@"
	$(Q)$(CC) $(FORGE_BIN_CFLAGS) -o $@ ttypt_git_shell.c forge_acl.c ../auth/auth_cred.c

clean: clean-forge-bins

clean-forge-bins:
	rm -f $(FORGE_BINS)

test: all
	sh ./test.sh

.PHONY: clean-forge-bins test

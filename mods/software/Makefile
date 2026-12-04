EXTRA_LDLIBS += -lbud -lhyle-bud
EXTRA_LDLIBS-OpenBSD += -liconv

SRC = software.c markdown.c man.c ux/detail.cx

USE_SITE_UI = 1

include ../../build.mk

$(TARGET): markdown.c markdown.h man.c man.h

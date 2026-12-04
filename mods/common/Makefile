EXTRA_LDLIBS += -lbud -llemma -lhyle-bud -lhyle-source

include ../../build.mk

VERSION_GEN = ux/version.gen.h
../../htdocs/styles.css ../../htdocs/hyle.css ../../htdocs/stele-client.js ../../htdocs/bud-cap.js ../../htdocs/hyle-cap.js:
	$(MAKE) -C ../.. stage-assets

$(VERSION_GEN): ../../htdocs/styles.css ../../htdocs/hyle.css ../../htdocs/stele-client.js ../../htdocs/bud-cap.js ../../htdocs/hyle-cap.js ../../scripts/gen-asset-version.sh
	sh ../../scripts/gen-asset-version.sh

$(TARGET): $(VERSION_GEN) $(SITE_UI_DEPS) common_encoding.c common_response.c common_storage.c common_strlist.c lib/libsite_ui.so

lib/libsite_ui.so: $(VERSION_GEN) $(SITE_UI_DEPS)
	@mkdir -p lib
	$(CC) $(CFLAGS) -shared -fPIC ux/site_ui.c $(LDFLAGS) -o $@ $(LDLIBS)

# Optional Node.js bindings
NPM ?= npm

npm-build:
	@if command -v $(NPM) >/dev/null 2>&1; then \
		(cd npm && $(NPM) run build); \
	else \
		echo "Skipping npm build — $(NPM) not found"; \
	fi

npm-test: npm-build
	@if command -v $(NPM) >/dev/null 2>&1; then \
		(cd npm && $(NPM) test); \
	fi

.PHONY: npm-build npm-test

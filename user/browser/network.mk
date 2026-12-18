# Decoder-only C backend and the HTTP message headers from libsoup.
WEBP_OBJ := $(patsubst third_party/libwebp/%.c,build/browser/webp/%.o,$(wildcard third_party/libwebp/src/*/*.c))
SOUP_OBJ := $(patsubst third_party/libsoup/libsoup/%.c,build/browser/soup/%.o,$(wildcard third_party/libsoup/libsoup/*.c))
$(WEBP_OBJ): build/browser/webp/%.o: third_party/libwebp/%.c user/browser/network.mk
	@mkdir -p $(@D)
	$(CC) $(PORT_C) -Ithird_party/libwebp -U__SSE2__ -U__SSE4_1__ -c $< -o $@
$(SOUP_OBJ): build/browser/soup/%.o: third_party/libsoup/libsoup/%.c user/browser/network.mk
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(FOUNDATION_INC) -DG_DISABLE_CHECKS -DG_DISABLE_ASSERT -c $< -o $@
build/browser/media.o: PORT_C += -Ithird_party/libwebp
build/browser/libnetwork.a: $(WEBP_OBJ) $(SOUP_OBJ)
	$(AR) rcs $@ $^
build/browser.elf build/browser/probe.elf: build/browser/libnetwork.a
-include $(WEBP_OBJ:.o=.d) $(SOUP_OBJ:.o=.d)
build/browser/network.o: user/browser/network.c user/browser/network.mk
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(FOUNDATION_INC) -Ithird_party/libsoup -c $< -o $@
build/browser.elf build/browser/probe.elf: build/browser/network.o
-include build/browser/network.d
build/browser/socket_ops.o: user/browser/socket_ops.c
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(FOUNDATION_INC) -c $< -o $@
build/browser.elf build/browser/probe.elf: build/browser/socket_ops.o
-include build/browser/socket_ops.d
build/browser/glib/ghostutils.o: ENGINE_C += -DHOST_NAME_MAX=253
SERVICE_OBJ = build/browser/cookies.o build/browser/resolver.o build/browser/backend.o
$(SERVICE_OBJ): build/browser/%.o: user/browser/%.c
	@mkdir -p $(@D)
	$(CC) $(ENGINE_C) $(FOUNDATION_INC) -Ithird_party/libsoup -c $< -o $@
build/browser.elf build/browser/probe.elf: $(SERVICE_OBJ)
build/browser.elf build/browser/probe.elf: build/browser/secure.o
-include $(SERVICE_OBJ:.o=.d) build/browser/secure.d

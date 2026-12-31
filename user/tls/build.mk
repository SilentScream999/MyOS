TLS_ROOT := third_party/mbedtls
TLS_CRYPTO := $(TLS_ROOT)/tf-psa-crypto
TLS_INC := -I. -I$(TLS_ROOT)/include -I$(TLS_ROOT)/library -I$(TLS_CRYPTO)/include -I$(TLS_CRYPTO)/core -I$(TLS_CRYPTO)/platform -I$(TLS_CRYPTO)/utilities -I$(TLS_CRYPTO)/extras -I$(TLS_CRYPTO)/dispatch -I$(TLS_CRYPTO)/drivers/builtin/include -I$(TLS_CRYPTO)/drivers/builtin/src
TLS_CONFIG := -DMBEDTLS_CONFIG_FILE='"user/tls/config.h"' -DTF_PSA_CRYPTO_CONFIG_FILE='"user/tls/crypto_config.h"'
TLS_SRC := $(wildcard $(TLS_ROOT)/library/*.c $(TLS_CRYPTO)/core/*.c $(TLS_CRYPTO)/platform/*.c $(TLS_CRYPTO)/utilities/*.c $(TLS_CRYPTO)/extras/*.c $(TLS_CRYPTO)/dispatch/*.c $(TLS_CRYPTO)/drivers/builtin/src/*.c)
TLS_OBJ := $(patsubst %.c,build/tls/%.o,$(TLS_SRC))
$(TLS_OBJ) build/tls/platform.o build/tls/runtime.o build/tls/https.o: .storage-test/user-config
build/tls/%.o: %.c user/tls/config.h user/tls/crypto_config.h user/tls/build.mk
	@mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -O2 -std=c11 -nostdlibinc -Iuser/tls/libc $(TLS_INC) $(TLS_CONFIG) -MMD -MP -c $< -o $@
build/tls/libmbedtls.a: $(TLS_OBJ)
	$(AR) rcs $@ $^
build/tls/platform.o: user/tls/platform.cpp user/tls/platform.h user/native_platform.h user/native_memory.h user/tls/crypto_config.h
	@mkdir -p $(@D)
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -nostdlibinc -Iuser/tls/libc $(TLS_INC) $(TLS_CONFIG) -MMD -MP -c $< -o $@
build/tls/runtime.o: user/tls/runtime.c user/tls/crypto_config.h
	@mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -O2 -std=c11 -nostdlibinc -Iuser/tls/libc -I. -MMD -MP -c $< -o $@
-include build/tls/platform.d build/tls/runtime.d
build/tls/roots.h: assets/security/cacert.pem assets/security/UPSTREAM.json tools/embed_tls_roots.py
	python3 tools/embed_tls_roots.py
build/tls/https.o: user/https.cpp user/native_save_dialog.h user/native_file_dialog.h user/native_dialog.h user/tls/client.h user/tls/download.h user/tls/http.h user/tls/build.mk build/tls/roots.h
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -nostdlibinc -Iuser/tls/libc $(TLS_INC) $(TLS_CONFIG) -MMD -MP -c $< -o $@
build/https.elf: build/tls/https.o build/tls/platform.o build/tls/runtime.o build/tls/libmbedtls.a
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 $^ -o $@
-include build/tls/https.d
.PHONY: test-https
test-https:
	@mkdir -p .storage-test
	$(CC) -std=c11 -O1 -g -fno-builtin -fsanitize=address,undefined -DWYZAR_TLS_HOST -I. -c user/tls/runtime.c -o .storage-test/tls-runtime-host.o
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined -I. tests/https_test.cpp .storage-test/tls-runtime-host.o -o .storage-test/https-test
	.storage-test/https-test
.PHONY: test-https-qemu
test-https-qemu: all
	python3 tests/qemu_tls_test.py
.PHONY: test-time-image
test-time-image: all
	python3 tests/time_image_preservation_test.py
-include $(TLS_OBJ:.o=.d)

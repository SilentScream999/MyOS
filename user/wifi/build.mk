WIFI_CRYPTO_CONFIG := -DMBEDTLS_CONFIG_FILE='"user/wifi/crypto_config.h"' -DTF_PSA_CRYPTO_CONFIG_FILE='"user/wifi/crypto_config.h"'
WIFI_CRYPTO_SRC := $(wildcard $(TLS_CRYPTO)/core/*.c $(TLS_CRYPTO)/platform/*.c $(TLS_CRYPTO)/utilities/*.c $(TLS_CRYPTO)/extras/*.c $(TLS_CRYPTO)/dispatch/*.c $(TLS_CRYPTO)/drivers/builtin/src/*.c)
WIFI_HOST_OBJ := $(patsubst %.c,.storage-test/wifi-crypto/%.o,$(WIFI_CRYPTO_SRC))
WIFI_NATIVE_OBJ := $(patsubst %.c,build/wifi/%.o,$(WIFI_CRYPTO_SRC))
$(WIFI_NATIVE_OBJ): build/wifi/%.o: %.c user/wifi/crypto_config.h user/wifi/build.mk .storage-test/user-config
	@mkdir -p $(@D)
	$(CC) $(USER_CFLAGS) -O2 -std=c11 -nostdlibinc -Iuser/tls/libc $(TLS_INC) $(WIFI_CRYPTO_CONFIG) -MMD -MP -c $< -o $@
build/wifi/platform.o: user/wifi/platform.cpp user/wifi/crypto_config.h user/native_memory.h user/native_platform.h
	@mkdir -p $(@D)
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -nostdlibinc -Iuser/tls/libc $(TLS_INC) $(WIFI_CRYPTO_CONFIG) -MMD -MP -c $< -o $@
build/wifi/native-probe.o: tests/wifi_native_probe.cpp user/wifi/crypto.h user/wifi/frames.h user/wifi/handshake.h
	@mkdir -p $(@D)
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -nostdlibinc -Iuser/tls/libc $(TLS_INC) $(WIFI_CRYPTO_CONFIG) -MMD -MP -c $< -o $@
build/wifi/libcrypto.a: $(WIFI_NATIVE_OBJ)
	$(AR) rcs $@ $^
build/wifi-security-probe.elf: build/wifi/native-probe.o build/wifi/platform.o build/tls/runtime.o build/wifi/libcrypto.a
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 $^ -o $@
-include $(WIFI_NATIVE_OBJ:.o=.d) build/wifi/platform.d build/wifi/native-probe.d
build/wifi/check.o: user/wifi_check.cpp user/wifi_client.h user/native_platform.h src/core/platform_abi.h user/wifi/crypto.h user/wifi/handshake.h user/wifi/frames.h user/wifi/passphrase.h
	@mkdir -p $(@D)
	$(CXX) $(USER_CFLAGS) -O2 -std=c++20 -fno-exceptions -fno-rtti -nostdlibinc -Iuser/tls/libc $(TLS_INC) $(WIFI_CRYPTO_CONFIG) -MMD -MP -c $< -o $@
build/wifi_check.elf: build/wifi/check.o build/wifi/platform.o build/tls/runtime.o build/wifi/libcrypto.a
	$(LD) -nostdlib -z max-page-size=0x1000 -Ttext=0x400000 $^ -o $@
-include build/wifi/check.d
$(WIFI_HOST_OBJ): .storage-test/wifi-crypto/%.o: %.c user/wifi/crypto_config.h user/wifi/build.mk
	@mkdir -p $(@D)
	$(CC) -std=c11 -O1 -g -fno-builtin -fsanitize=address,undefined $(TLS_INC) $(WIFI_CRYPTO_CONFIG) -c $< -o $@
.PHONY: test-wifi-security
test-wifi-security: $(WIFI_HOST_OBJ)
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined $(TLS_INC) $(WIFI_CRYPTO_CONFIG) tests/wifi_crypto_test.cpp $(WIFI_HOST_OBJ) -o .storage-test/wifi-crypto-test
	.storage-test/wifi-crypto-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined $(TLS_INC) $(WIFI_CRYPTO_CONFIG) tests/wifi_client_test.cpp $(WIFI_HOST_OBJ) -o .storage-test/wifi-client-test
	.storage-test/wifi-client-test
	$(CXX) -std=c++20 -O1 -g -no-pie -fsanitize=address,undefined $(TLS_INC) $(WIFI_CRYPTO_CONFIG) -DWYZAR_WIFI_UI tests/wifi_client_test.cpp $(WIFI_HOST_OBJ) -o .storage-test/wifi-picker-test
	.storage-test/wifi-picker-test
.PHONY: test-wifi-security-qemu
test-wifi-security-qemu: build/wifi-security-probe.elf
	python3 tests/qemu_wifi_security_test.py

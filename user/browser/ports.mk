# Native x86-64 static objects. C library declarations for third-party code
# come from the build system, overrides and runtime implementations are local.
PORT_FLAGS = -O2 -ffreestanding -fno-stack-protector -fno-pic -fno-pie -mno-red-zone -fno-builtin -ffunction-sections -fdata-sections -fno-unwind-tables -fno-asynchronous-unwind-tables -I.
PORT_INC = -Iuser/browser/sdk -Ithird_party/zlib -Ithird_party/libpng -Ithird_party/sqlite
PORT_C = $(PORT_FLAGS) $(PORT_INC) -std=c11 -DNDEBUG -D_DEFAULT_SOURCE -MMD -MP
SQL_FLAGS = -DSQLITE_OS_OTHER=1 -DSQLITE_THREADSAFE=0 -DSQLITE_TEMP_STORE=3 -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OMIT_WAL -DSQLITE_OMIT_LOCALTIME -DSQLITE_OMIT_DEPRECATED -DSQLITE_OMIT_SHARED_CACHE -DSQLITE_DQS=0 -DSQLITE_MAX_MMAP_SIZE=0 -DSQLITE_MAX_LENGTH=1048576 -DSQLITE_MAX_SQL_LENGTH=65536 -DSQLITE_DEFAULT_MEMSTATUS=0
Z_OBJECTS := $(patsubst third_party/zlib/%.c,build/browser/zlib/%.o,$(wildcard third_party/zlib/*.c))
PNG_OBJECTS := $(patsubst third_party/libpng/%.c,build/browser/libpng/%.o,$(wildcard third_party/libpng/png*.c))
PORT_OBJS := $(Z_OBJECTS) $(PNG_OBJECTS) build/browser/sqlite/sqlite3.o
build/browser/sqlite/sqlite3.o: PORT_C += $(SQL_FLAGS)
build/browser/libpng/%.o: PORT_C += -DPNG_INTEL_SSE_OPT=0
$(PORT_OBJS): build/browser/%.o: third_party/%.c user/browser/ports.mk
	@mkdir -p $(@D)
	$(CC) $(PORT_C) -c $< -o $@
build/browser/context.o: user/browser/context.S
	@mkdir -p $(@D)
	$(CC) -target x86_64-elf -c $< -o $@
build/browser/threads.o: user/browser/threads.c user/browser/ports.mk
	@mkdir -p $(@D)
	$(CC) $(PORT_C) -target x86_64-elf -nostdlibinc -Iuser/browser/freestanding -Iuser/tls/libc -c $< -o $@
build/browser/libports.a: $(PORT_OBJS)
	$(AR) rcs $@ $^
-include $(PORT_OBJS:.o=.d) build/browser/threads.d

PORT_RUNTIME = build/browser/threads.o build/browser/context.o build/browser/media.o build/browser/document_decode.o
build/browser/media.o build/browser/document_decode.o build/browser/sqlite_os.o: build/browser/%.o: user/browser/%.c user/browser/ports.mk
	@mkdir -p $(@D)
	$(CC) $(PORT_C) -c $< -o $@
-include build/browser/media.d build/browser/document_decode.d build/browser/sqlite_os.d

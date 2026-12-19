# Standalone compile check. The reader archive deliberately excludes this
# object until JSC has a native heap, interpreter and runtime.
.PHONY: webkit-vm
webkit-vm: build/browser/jsc/VM.o
	@nm -C $< | grep -q ' T JSC::VM::'
	@echo "JavaScriptCore VM object compiled (link and execution pending)"

JSC_VM_DIRS := API assembler dfg domjit jit tools wasm
build/browser/jsc/VM.o: $(WK_ROOT)/JavaScriptCore/runtime/VM.cpp user/browser/jsc.mk user/browser/webkit.mk | check-webkit-sdk
	@mkdir -p $(@D)
	@$(WK_CXX) $(WK_FLAGS) $(addprefix -I$(WK_ROOT)/JavaScriptCore/,$(JSC_VM_DIRS)) -c $< -o $@

-include build/browser/jsc/VM.d

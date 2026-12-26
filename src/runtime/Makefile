# Native runtime build: one static archive per variant, plus C and Python
# tests. Builds require GNU make 4.x and clang; tests also require Python 3.
# Run from the repository root with -C:
#
#   make -C runtime                  default VARIANTS
#   make -C runtime host-O2          build/host-O2/libvambas_rt.a
#   make -C runtime check            run C and Python tests per CHECK_VARIANTS
#   make -C runtime generate         rewrite generated tests (needs Go; see tests/generate)
#   make -C runtime check-generated  fail if a generated test is stale
#   make -C runtime clean
#
# Variant names are <platform>-<level>[-alloc]:
#   platform  host, linux32 (i686 Linux), wasi (wasm32), mingw (Windows x64), or mingw32 (Windows x86; set
#             VBA_WINDOWS_SYSROOT and VBA_WINDOWS_GCC_LIBDIR when cross-compiling)
#   level     O0, O1, O2, O3, Os or Oz
#   alloc     force-include tests/alloc_hooks.h, routing runtime malloc/free
#             through vba_test_malloc/vba_test_free; the linking program defines them
#
# Rebuilds follow clang dependency files for sources and headers. Each variant
# also has a settings file holding its flags and tool identity. It is rewritten
# only when that content changes, so a changed flag, compiler or sysroot
# rebuilds the variant. Do not run two makes on the same BUILD directory at once.

.DELETE_ON_ERROR:
.SECONDARY:
.SECONDEXPANSION:
.SUFFIXES:
MAKEFLAGS += --no-builtin-rules

BUILD ?= build
TEST_DIR ?= tests
ALLOC_HOOKS ?= tests/alloc_hooks.h
TEST_TIMEOUT ?= 120
PYTHON ?= python3
PYTHON_TEST_CASES ?= 20000

# sources.txt is the shared manifest; a Windows checkout may use CRLF.
SOURCES := $(shell tr -d '\r' < sources.txt)
LAYER_00_SOURCES := $(filter layer_00/%,$(SOURCES))
LAYER_01_SOURCES := $(filter layer_01/%,$(SOURCES))
LAYER_02_SOURCES := $(filter layer_02/%,$(SOURCES))
LAYER_03_SOURCES := $(filter layer_03/%,$(SOURCES))
LAYER_04_SOURCES := $(filter layer_04/%,$(SOURCES))
LAYER_TESTS := layer_00 layer_01 layer_02 layer_03 layer_04
C_TESTS := $(sort $(patsubst $(TEST_DIR)/%.c,%,$(wildcard $(TEST_DIR)/*.c $(TEST_DIR)/layer_[0-9][0-9]/*.c)))
PYTHON_TESTS := $(sort $(basename $(notdir $(wildcard $(TEST_DIR)/*.py))))
TESTS := $(sort $(C_TESTS) $(PYTHON_TESTS))
SUPPORT_DIR ?= tests/support
SUPPORT := $(sort $(basename $(notdir $(wildcard $(SUPPORT_DIR)/*.c))))
WINDOWS_HOST := $(filter Windows_NT,$(OS))

# Prefer the versioned LLVM 20 tool names, as the Go tests do.
find-tool = $(firstword $(foreach n,$1-20 $1,$(shell command -v $n 2>/dev/null)))
define default-tool
ifeq ($$(origin $1),undefined)
$1 := $$(call find-tool,$2)
endif
endef
$(eval $(call default-tool,CLANG,clang))
$(eval $(call default-tool,LLVM_AR,llvm-ar))
$(eval $(call default-tool,LD_LLD,ld.lld))
require = $(if $($1),,$(error $1 is not set and no $2 executable was found on PATH))

# Source distributions omit the tests and their allocation hooks.
VARIANTS ?= host-O0 host-O2 \
	$(if $(wildcard $(ALLOC_HOOKS)),host-O0-alloc host-O2-alloc \
		$(if $(VBA_WINDOWS_SYSROOT),mingw-O0-alloc mingw-O2-alloc))
CHECK_VARIANTS ?= host-O0-alloc host-O2-alloc

all: $$(foreach v,$$(VARIANTS),$$(call variant-output,$$v))

# Variant names --------------------------------------------------------------

LEVELS := O0 O1 O2 O3 Os Oz
variant-words = $(subst -, ,$1)
variant-platform = $(firstword $(call variant-words,$1))
variant-level = $(word 2,$(call variant-words,$1))
variant-options = $(wordlist 3,9,$(call variant-words,$1))
variant-has = $(filter $2,$(call variant-options,$1))
check-variant = $(if $(and $(filter host linux32 wasi mingw mingw32,$(call variant-platform,$1)),$(filter $(LEVELS),$(call variant-level,$1)),$(if $(filter-out alloc,$(call variant-options,$1)),,valid)),,$(error unknown runtime variant '$1'; expected <host|linux32|wasi|mingw|mingw32>-<$(subst $() ,|,$(LEVELS))>[-alloc]))
variant-output = $(BUILD)/$1/libvambas_rt.a
layer-output = $(BUILD)/$1/libvambas_$2.a
test-layer = $(filter $(LAYER_TESTS),$(firstword $(subst /, ,$1)))
test-runtime = $(if $(call test-layer,$2),$(call layer-output,$1,$(call test-layer,$2)),$(call variant-output,$1))
test-lower-runtime = $(if $(filter layer_04,$(call test-layer,$2)),$(call layer-output,$1,layer_03) $(call layer-output,$1,layer_02) $(call layer-output,$1,layer_01) $(call layer-output,$1,layer_00),$(if $(filter layer_03,$(call test-layer,$2)),$(call layer-output,$1,layer_02) $(call layer-output,$1,layer_01) $(call layer-output,$1,layer_00),$(if $(filter layer_02,$(call test-layer,$2)),$(call layer-output,$1,layer_01) $(call layer-output,$1,layer_00),$(if $(filter layer_01,$(call test-layer,$2)),$(call layer-output,$1,layer_00)))))
exe-suffix = $(if $(filter wasi,$(call variant-platform,$1)),.wasm,$(if $(or $(filter mingw mingw32,$(call variant-platform,$1)),$(WINDOWS_HOST)),.exe))

# Flags ----------------------------------------------------------------------

STD_FLAGS := -std=c11
WARN_FLAGS := -Wall -Wextra -Werror
TARGET_FLAGS_host = $(if $(WINDOWS_HOST),-ffunction-sections -fdata-sections)
TARGET_FLAGS_linux32 = --target=i686-unknown-linux-gnu -msse2 -mfpmath=sse -DVBA_RUNTIME_POINTER_BITS=32
TARGET_FLAGS_wasi = --target=wasm32-wasi -DVBA_RUNTIME_POINTER_BITS=32 \
	$(if $(VBA_WASI_SYSROOT),--sysroot=$(VBA_WASI_SYSROOT))
TARGET_FLAGS_mingw = --target=x86_64-w64-windows-gnu -DVBA_RUNTIME_POINTER_BITS=64 -D_WIN32_WINNT=0x0601 \
	-ffunction-sections -fdata-sections -fno-stack-protector \
	$(if $(VBA_WINDOWS_SYSROOT),--sysroot=$(VBA_WINDOWS_SYSROOT))
# x86 uses separate SDK/CRT paths; never borrow the x64 libraries implicitly.
TARGET_FLAGS_mingw32 = --target=i686-w64-windows-gnu -msse2 -mfpmath=sse -DVBA_RUNTIME_POINTER_BITS=32 -D_WIN32_WINNT=0x0601 \
	-ffunction-sections -fdata-sections -fno-stack-protector \
	$(if $(VBA_WINDOWS32_SYSROOT),--sysroot=$(VBA_WINDOWS32_SYSROOT))
COM_LIBS := -lole32 -loleaut32 -luuid -luser32 -lgdi32
LINK_FLAGS_host = $(if $(WINDOWS_HOST),$(COM_LIBS) -Wl$(comma)--gc-sections) -lm
LINK_FLAGS_linux32 = -rtlib=compiler-rt $(if $(LD_LLD),--ld-path=$(LD_LLD)) -lm
LINK_FLAGS_wasi = $(if $(VBA_WASI_BUILTINS_DIR),-nodefaultlibs -lc $(VBA_WASI_BUILTINS_DIR)/libclang_rt.builtins-wasm32.a) -lm
LINK_FLAGS_mingw = $(if $(LD_LLD),--ld-path=$(LD_LLD)) \
	$(if $(VBA_WINDOWS_GCC_LIBDIR),-B$(VBA_WINDOWS_GCC_LIBDIR) -L$(VBA_WINDOWS_GCC_LIBDIR)) \
	$(COM_LIBS) $(if $(WINDOWS_HOST),,-lmingwex -lmsvcrt -lkernel32 -lgcc) -Wl,--gc-sections
LINK_FLAGS_mingw32 = $(if $(LD_LLD),--ld-path=$(LD_LLD)) \
	$(if $(VBA_WINDOWS32_GCC_LIBDIR),-B$(VBA_WINDOWS32_GCC_LIBDIR) -L$(VBA_WINDOWS32_GCC_LIBDIR)) \
	$(COM_LIBS) $(if $(WINDOWS_HOST),,-lmingwex -lmsvcrt -lkernel32 -lgcc) -Wl,--gc-sections

# Test programs use the variant's flags without the allocation hooks: their
# own callbacks must reach the real allocator.
program-flags = $(STD_FLAGS) $(WARN_FLAGS) -$(call variant-level,$1) \
	$(TARGET_FLAGS_$(call variant-platform,$1)) $(EXTRA_CFLAGS)
runtime-flags = $(call program-flags,$1) $(if $(call variant-has,$1,alloc),-include $(ALLOC_HOOKS))
link-flags = $(LINK_FLAGS_$(call variant-platform,$1))

# Wine runs cross-compiled tests on POSIX hosts; one prefix per variant.
RUN_host ?=
RUN_linux32 ?=
RUN_wasi ?= wasmtime
RUN_mingw ?= $(if $(WINDOWS_HOST),,env WINEPREFIX=$(abspath $(BUILD))/$1/wine \
	WINEDEBUG=-all WINEARCH=win64 WINEDLLOVERRIDES=mscoree,mshtml= wine)
RUN_mingw32 ?= $(if $(WINDOWS_HOST),,env WINEPREFIX=$(abspath $(BUILD))/$1/wine \
	WINEDEBUG=-all WINEARCH=win32 WINEDLLOVERRIDES=mscoree,mshtml= wine)
# Tests that open windows. Each gets a private Xvfb display, and a Wine prefix
# of its own so that no Wine desktop outlives its display. VBA_UI_TEST_REQUIRED
# selects the display that the caller has prepared.
comma := ,
UI_TESTS := ui_form_surface ui_native_controls ui_native_dialogs
XVFB ?= $(if $(WINDOWS_HOST),,$(shell command -v Xvfb 2>/dev/null))
is-ui-test = $(filter $(UI_TESTS),$1)
ui-runner = $(if $(VBA_UI_TEST_REQUIRED),,$(PYTHON) ../tools/ui_display.py --xvfb $(XVFB) --)
ui-skip = $(if $(call is-ui-test,$2),$(if $(filter host mingw mingw32,$(call variant-platform,$1)),$(if $(VBA_UI_TEST_REQUIRED)$(XVFB),,requires Xvfb),no window support on this target))
ui-skipped = $(strip $(foreach v,$(CHECK_VARIANTS),$(foreach t,$(TESTS),$(if $(call ui-skip,$v,$t),$v/$t))))
TIMEOUT := $(if $(shell command -v timeout 2>/dev/null),timeout $(TEST_TIMEOUT))

# Settings -------------------------------------------------------------------

$(BUILD)/%/settings: FORCE
	$(call check-variant,$*)
	$(call require,CLANG,clang)
	@mkdir -p $(@D)
	@new=$@.$$$$.tmp; { \
	  echo 'runtime flags: $(call runtime-flags,$*)'; \
	  echo 'program flags: $(call program-flags,$*)'; \
	  echo 'link flags: $(call link-flags,$*)'; \
	  echo 'clang: $(CLANG) $(shell $(CLANG) --version)'; \
	  echo 'archiver: $(LLVM_AR)'; \
	} > $$new && if cmp -s $$new $@; then rm -f $$new; else mv -f $$new $@; fi

# Runtime --------------------------------------------------------------------

object-variant = $(firstword $(subst /, ,$*))
object-source = $(patsubst $(object-variant)/%,%,$*).c

$(BUILD)/%.o: $$(object-source) $(BUILD)/$$(object-variant)/settings
	@mkdir -p $(@D)
	$(CLANG) $(call runtime-flags,$(object-variant)) -MD -MP -MF $(@:.o=.d) -c $< -o $@

# Rebuilt from scratch, so sources removed from the manifest leave no members.
$(BUILD)/%/libvambas_rt.a: $(addprefix $(BUILD)/%/,$(SOURCES:.c=.o)) sources.txt
	$(call require,LLVM_AR,llvm-ar)
	@rm -f $@
	$(LLVM_AR) rcs $@ $(filter %.o,$^)

$(BUILD)/%/libvambas_layer_00.a: $(addprefix $(BUILD)/%/,$(LAYER_00_SOURCES:.c=.o)) sources.txt
	$(call require,LLVM_AR,llvm-ar)
	@rm -f $@
	$(LLVM_AR) rcs $@ $(filter %.o,$^)

$(BUILD)/%/libvambas_layer_01.a: $(addprefix $(BUILD)/%/,$(LAYER_01_SOURCES:.c=.o)) sources.txt
	$(call require,LLVM_AR,llvm-ar)
	@rm -f $@
	$(LLVM_AR) rcs $@ $(filter %.o,$^)

$(BUILD)/%/libvambas_layer_02.a: $(addprefix $(BUILD)/%/,$(LAYER_02_SOURCES:.c=.o)) sources.txt
	$(call require,LLVM_AR,llvm-ar)
	@rm -f $@
	$(LLVM_AR) rcs $@ $(filter %.o,$^)

$(BUILD)/%/libvambas_layer_03.a: $(addprefix $(BUILD)/%/,$(LAYER_03_SOURCES:.c=.o)) sources.txt
	$(call require,LLVM_AR,llvm-ar)
	@rm -f $@
	$(LLVM_AR) rcs $@ $(filter %.o,$^)

$(BUILD)/%/libvambas_layer_04.a: $(addprefix $(BUILD)/%/,$(LAYER_04_SOURCES:.c=.o)) sources.txt
	$(call require,LLVM_AR,llvm-ar)
	@rm -f $@
	$(LLVM_AR) rcs $@ $(filter %.o,$^)

layer_00: $(foreach v,$(VARIANTS),$(call layer-output,$v,layer_00))
layer_01: $(foreach v,$(VARIANTS),$(call layer-output,$v,layer_01) $(call layer-output,$v,layer_00))
layer_02: $(foreach v,$(VARIANTS),$(call layer-output,$v,layer_02) $(call layer-output,$v,layer_01) $(call layer-output,$v,layer_00))

layer_03: $(foreach v,$(VARIANTS),$(call layer-output,$v,layer_03) $(call layer-output,$v,layer_02) $(call layer-output,$v,layer_01) $(call layer-output,$v,layer_00))

layer_04: $(foreach v,$(VARIANTS),$(call layer-output,$v,layer_04) $(call layer-output,$v,layer_03) $(call layer-output,$v,layer_02) $(call layer-output,$v,layer_01) $(call layer-output,$v,layer_00))

# Short names: `make host-O2` builds that variant's output.
host-%: $$(call check-variant,$$@)$$(call variant-output,$$@) ;
linux32-%: $$(call check-variant,$$@)$$(call variant-output,$$@) ;
wasi-%: $$(call check-variant,$$@)$$(call variant-output,$$@) ;
mingw-%: $$(call check-variant,$$@)$$(call variant-output,$$@) ;
mingw32-%: $$(call check-variant,$$@)$$(call variant-output,$$@) ;

# Tests ----------------------------------------------------------------------

ifneq ($(wildcard $(TEST_DIR)),)

# Test programs link the support archive after the runtime. Its default
# allocator callbacks only fill references a test leaves open, so a test's own
# vba_test_malloc/vba_test_free (for example from vba_test.h) take precedence.
support-archive = $(BUILD)/$1/tests/libvambas_test_support.a
com-mock-archive = $(BUILD)/$1/tests/liblayer3_com_mock.a
test-com-mock = $(if $(filter layer_02,$(call test-layer,$2)),$(call com-mock-archive,$1))

define support-rules
$(call com-mock-archive,$1): $(BUILD)/$1/tests/mocks/layer3_com.o
	$$(call require,LLVM_AR,llvm-ar)
	@rm -f $$@
	$$(LLVM_AR) rcs $$@ $$^

$(BUILD)/$1/tests/mocks/%.o: $(TEST_DIR)/mocks/%.c $(BUILD)/$1/settings
	@mkdir -p $$(@D)
	$$(CLANG) $$(call program-flags,$1) -I . -MD -MP -MF $$(@:.o=.d) -c $$< -o $$@

$(call support-archive,$1): $(addprefix $(BUILD)/$1/tests/support/,$(SUPPORT:=.o))
	$$(call require,LLVM_AR,llvm-ar)
	@rm -f $$@
	$$(LLVM_AR) rcs $$@ $$^

$(BUILD)/$1/tests/support/%.o: $(SUPPORT_DIR)/%.c $(BUILD)/$1/settings
	@mkdir -p $$(@D)
	$$(CLANG) $$(call program-flags,$1) -I . -MD -MP -MF $$(@:.o=.d) -c $$< -o $$@
endef
$(foreach v,$(CHECK_VARIANTS),$(eval $(call support-rules,$v)))

test-executable = $(BUILD)/$1/tests/cases/$(if $(findstring /,$2),$2,root/$2)$(call exe-suffix,$1)

# Layer 02 mocks and Layer 03/04 services call lower-layer implementations,
# so their archive groups need rescanning when those references are introduced.
define test-rules
$(call test-executable,$1,$2): $(TEST_DIR)/$2.c $(if $(findstring /,$2),../tools/check-runtime-test-includes.py) $(call test-runtime,$1,$2) $(call test-lower-runtime,$1,$2) $(call test-com-mock,$1,$2) $(call support-archive,$1) $(BUILD)/$1/settings
	@mkdir -p $$(@D)
	$$(CLANG) $$(call program-flags,$1) -I . -I $(TEST_DIR) -MD -MP -MF $$(basename $$@).d $$< $(if $(filter $(LAYER_TESTS) layer_02/linkage,$2),-Xlinker --whole-archive) $(if $(filter layer_02 layer_03 layer_04,$(call test-layer,$2)),-Xlinker --start-group) $(call test-runtime,$1,$2) $(call test-lower-runtime,$1,$2) $(call test-com-mock,$1,$2) $(if $(filter layer_02 layer_03 layer_04,$(call test-layer,$2)),-Xlinker --end-group) $(if $(filter $(LAYER_TESTS) layer_02/linkage,$2),-Xlinker --no-whole-archive) $(call support-archive,$1) $$(call link-flags,$1) -o $$@
	$(if $(findstring /,$2),$$(PYTHON) ../tools/check-runtime-test-includes.py $(call test-layer,$2) $$(basename $$@).d)

endef

define test-run
run/$1/$2: $(call test-executable,$1,$2) FORCE
	@if $(TIMEOUT) $(call RUN_$(call variant-platform,$1),$1) $$(abspath $$<) > $$<.log 2>&1; then \
	  echo "PASS $1 $2"; \
	else \
	  status=$$$$?; cat $$<.log; echo "FAIL $1 $2 (exit $$$$status)"; exit 1; \
	fi
endef

define ui-test-run
run/$1/$2: $(call test-executable,$1,$2) FORCE
	@mkdir -p $(BUILD)/$1/$2
	@if $(ui-runner) $(TIMEOUT) $(call RUN_$(call variant-platform,$1),$1/$2) $$(abspath $$<) > $$<.log 2>&1; then \
	  echo "PASS $1 $2"; \
	else \
	  status=$$$$?; cat $$<.log; echo "FAIL $1 $2 (exit $$$$status)"; exit 1; \
	fi
endef

define ui-test-skip
run/$1/$2: $(call test-executable,$1,$2) FORCE
	@echo "SKIP $1 $2 ($(call ui-skip,$1,$2))"
endef

# Each Python reference test has a C driver in tests/python/. The driver links
# the same archive as the C tests and runs through the variant's usual runner;
# Python stays on the host, including for Wine and 32-bit executables.
define python-test-rules
$(BUILD)/$1/tests/$2$(call exe-suffix,$1): $(TEST_DIR)/python/$2.c $(call variant-output,$1) $(call support-archive,$1) $(BUILD)/$1/settings
	@mkdir -p $$(@D)
	$$(CLANG) $$(call program-flags,$1) -I . -I $(TEST_DIR) -MD -MP -MF $$(basename $$@).d $$< $(call variant-output,$1) $(call support-archive,$1) $$(call link-flags,$1) -o $$@

run/$1/$2: $(BUILD)/$1/tests/$2$(call exe-suffix,$1) $(TEST_DIR)/$2.py FORCE
	@if $(TIMEOUT) $(PYTHON) $(TEST_DIR)/$2.py --cases $(PYTHON_TEST_CASES) -- $(call RUN_$(call variant-platform,$1),$1) $$(abspath $$<) > $$<.log 2>&1; then \
	  echo "PASS $1 $2"; \
	else \
	  status=$$$$?; cat $$<.log; echo "FAIL $1 $2 (exit $$$$status)"; exit 1; \
	fi
endef
$(foreach v,$(CHECK_VARIANTS),$(call check-variant,$v)$(foreach t,$(TESTS),$(if $(filter $t,$(PYTHON_TESTS)),$(eval $(call python-test-rules,$v,$t)),$(eval $(call test-rules,$v,$t))$(eval $(call $(if $(call ui-skip,$v,$t),ui-test-skip,$(if $(call is-ui-test,$t),ui-test-run,test-run)),$v,$t)))))

check: $(foreach v,$(CHECK_VARIANTS),$(addprefix run/$v/,$(TESTS)))
	@echo "runtime check: $(words $(TESTS)) tests x $(words $(CHECK_VARIANTS)) variants passed$(if $(ui-skipped),$(comma) except $(words $(ui-skipped)) skipped)"

# Runtime classes use the main compiler; numeric C test generation remains a
# separate Go module. Ordinary builds consume checked-in generated outputs.
GO ?= go
GENERATOR_DIR ?= tests/generate
generate:
	cd .. && $(GO) run ./tools/locale-data
	cd .. && $(GO) run ./tools/runtime-classes
	cd $(GENERATOR_DIR) && $(GO) run . -dir $(abspath $(TEST_DIR))

check-generated:
	cd .. && $(GO) run ./tools/locale-data -check
	cd .. && $(GO) run ./tools/runtime-classes -check
	cd $(GENERATOR_DIR) && $(GO) run . -dir $(abspath $(TEST_DIR)) -check

else
check generate check-generated:
	$(error runtime tests and development generators are not included in this source tree)
endif

clean:
	rm -rf $(BUILD)

.PHONY: all layer_00 layer_01 layer_02 layer_03 layer_04 check check-generated clean generate FORCE
FORCE:

-include $(wildcard $(BUILD)/*/*.d $(BUILD)/*/layer_*/*.d $(BUILD)/*/tests/*.d $(BUILD)/*/tests/cases/*/*.d $(BUILD)/*/tests/support/*.d $(BUILD)/*/tests/mocks/*.d)

## Makefile
## Summary: Build, test and package Funes for supported targets.
##
## Author:  KaisarCode
## Website: https://kaisarcode.com
## License: https://www.gnu.org/licenses/lgpl-3.0.html

.DEFAULT_GOAL := native

CMAKE ?= cmake
WINE ?= wine
VALGRIND ?= valgrind
VALGRIND_FLAGS ?= --tool=memcheck --leak-check=full \
    --show-leak-kinds=definite,indirect,possible \
    --errors-for-leak-kinds=definite,indirect,possible \
    --track-origins=yes --error-exitcode=99 --trace-children=yes \
    --fair-sched=try --scheduling-quantum=10000
TARGETS := linux/x86_64 linux/i686 linux/aarch64 linux/armv7 linux/armv7hf \
    linux/riscv64 linux/powerpc64le linux/mips linux/mipsel linux/mips64el \
    linux/s390x linux/loongarch64 windows/x86_64 windows/i686 \
    macos/x86_64 macos/aarch64 ios/aarch64 iossim/aarch64 iossim/x86_64 \
    android/aarch64 android/armv7 wasm/wasm32
LIBEMB_JOBS ?= 4
WASM_EMCMAKE ?= emcmake
WASM_NODE ?= node
OSXCROSS_ROOT ?= $(HOME)/.local/share/osxcross/target
MACOSX_DEPLOYMENT_TARGET ?= 11.0
IOS_DEPLOYMENT_TARGET ?= 13.0
IPHONEOS_SDK ?= $(lastword $(sort $(wildcard $(OSXCROSS_ROOT)/SDK/iPhoneOS*.sdk)))
IPHONESIMULATOR_SDK ?= $(lastword $(sort $(wildcard $(OSXCROSS_ROOT)/SDK/iPhoneSimulator*.sdk)))
ANDROID_HOME ?= $(HOME)/.local/share/android-sdk
NDK_VERSION ?= 27.2.12479018
ANDROID_API ?= 21
ANDROID_TOOLCHAIN := $(ANDROID_HOME)/ndk/$(NDK_VERSION)/build/cmake/android.toolchain.cmake

UNAME_SYSTEM := $(shell uname -s)
UNAME_ARCH := $(shell uname -m)
NATIVE_ARCH := $(if $(filter amd64,$(UNAME_ARCH)),x86_64,$(if $(filter arm64,$(UNAME_ARCH)),aarch64,$(if $(filter armv7l,$(UNAME_ARCH)),armv7hf,$(UNAME_ARCH))))
NATIVE_OS := $(if $(filter Darwin,$(UNAME_SYSTEM)),macos,$(if $(filter MINGW% MSYS% CYGWIN%,$(UNAME_SYSTEM)),windows,linux))
NATIVE_TARGET := $(filter $(NATIVE_OS)/$(NATIVE_ARCH),$(TARGETS))

KC_VERSION := $(shell sed -n 's/.*"version"[[:space:]]*:[[:space:]]*"\([^"]*\)".*/\1/p' manifest.json)
ifeq ($(strip $(KC_VERSION)),)
$(error Missing version in manifest.json)
endif

.PHONY: native all test wine valgrind clean dist pack wasm deps $(TARGETS)

native:
	@test -n "$(NATIVE_TARGET)" || { printf 'funes: unsupported native target\n' >&2; exit 1; }
	@$(MAKE) -s --no-print-directory "$(NATIVE_TARGET)"

ifneq ($(filter dist,$(MAKECMDGOALS)),)
all:
	@:
else
all: $(TARGETS)
endif

define toolchain
$(1): KC_TOOLCHAIN := $(2)
KC_TOOLCHAIN_$(1) := $(2)
endef

define compiler
$(eval $(call toolchain,$(1),-DCMAKE_SYSTEM_NAME=$(2) \
    -DCMAKE_SYSTEM_PROCESSOR=$(3) -DCMAKE_C_COMPILER="$(4)" \
    -DCMAKE_CXX_COMPILER="$(5)" $(6)))
endef

$(call compiler,linux/x86_64,Linux,x86_64,gcc,g++)
$(call compiler,linux/i686,Linux,i686,i686-linux-gnu-gcc,i686-linux-gnu-g++)
$(call compiler,linux/aarch64,Linux,aarch64,aarch64-linux-gnu-gcc,aarch64-linux-gnu-g++)
$(call compiler,linux/armv7,Linux,armv7,arm-linux-gnueabi-gcc,arm-linux-gnueabi-g++)
$(call compiler,linux/armv7hf,Linux,armv7,arm-linux-gnueabihf-gcc,arm-linux-gnueabihf-g++)
$(call compiler,linux/riscv64,Linux,riscv64,riscv64-linux-gnu-gcc,riscv64-linux-gnu-g++)
$(call compiler,linux/powerpc64le,Linux,powerpc64le,powerpc64le-linux-gnu-gcc,powerpc64le-linux-gnu-g++)
$(call compiler,linux/mips,Linux,mips,mips-linux-gnu-gcc,mips-linux-gnu-g++)
$(call compiler,linux/mipsel,Linux,mipsel,mipsel-linux-gnu-gcc-13,mipsel-linux-gnu-g++-13)
$(call compiler,linux/mips64el,Linux,mips64el,mips64el-linux-gnuabi64-gcc,mips64el-linux-gnuabi64-g++)
$(call compiler,linux/s390x,Linux,s390x,s390x-linux-gnu-gcc,s390x-linux-gnu-g++)
$(call compiler,linux/loongarch64,Linux,loongarch64,loongarch64-linux-gnu-gcc,loongarch64-linux-gnu-g++)
$(call compiler,windows/x86_64,Windows,x86_64,x86_64-w64-mingw32-gcc,x86_64-w64-mingw32-g++)
$(call compiler,windows/i686,Windows,i686,i686-w64-mingw32-gcc,i686-w64-mingw32-g++)

APPLE_AR = $(lastword $(sort $(wildcard $(OSXCROSS_ROOT)/bin/$(1)-apple-darwin*-ar)))

define apple
$(call compiler,$(1)/$(2),$(3),$(4),$(OSXCROSS_ROOT)/bin/$(5),$(OSXCROSS_ROOT)/bin/$(5)++, \
    -DCMAKE_AR="$(call APPLE_AR,$(2))" \
    -DCMAKE_RANLIB="$(patsubst %-ar,%-ranlib,$(call APPLE_AR,$(2)))" \
    -DCMAKE_OSX_ARCHITECTURES=$(4) $(6))
endef

ifeq ($(UNAME_SYSTEM),Darwin)
$(eval $(call toolchain,macos/x86_64,-DCMAKE_SYSTEM_NAME=Darwin -DCMAKE_SYSTEM_PROCESSOR=x86_64 -DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$(MACOSX_DEPLOYMENT_TARGET)))
$(eval $(call toolchain,macos/aarch64,-DCMAKE_SYSTEM_NAME=Darwin -DCMAKE_SYSTEM_PROCESSOR=arm64 -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=$(MACOSX_DEPLOYMENT_TARGET)))
$(eval $(call toolchain,ios/aarch64,-DCMAKE_SYSTEM_NAME=iOS -DCMAKE_SYSTEM_PROCESSOR=arm64 -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_SYSROOT=iphoneos -DCMAKE_OSX_DEPLOYMENT_TARGET=$(IOS_DEPLOYMENT_TARGET)))
$(eval $(call toolchain,iossim/aarch64,-DCMAKE_SYSTEM_NAME=iOS -DCMAKE_SYSTEM_PROCESSOR=arm64 -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_DEPLOYMENT_TARGET=$(IOS_DEPLOYMENT_TARGET)))
$(eval $(call toolchain,iossim/x86_64,-DCMAKE_SYSTEM_NAME=iOS -DCMAKE_SYSTEM_PROCESSOR=x86_64 -DCMAKE_OSX_ARCHITECTURES=x86_64 -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_DEPLOYMENT_TARGET=$(IOS_DEPLOYMENT_TARGET)))
else
$(call apple,macos,x86_64,Darwin,x86_64,o64-clang,-DCMAKE_OSX_DEPLOYMENT_TARGET=$(MACOSX_DEPLOYMENT_TARGET))
$(call apple,macos,aarch64,Darwin,arm64,oa64-clang,-DCMAKE_OSX_DEPLOYMENT_TARGET=$(MACOSX_DEPLOYMENT_TARGET))
$(call apple,ios,aarch64,iOS,arm64,ios64-clang,-DCMAKE_OSX_SYSROOT="$(IPHONEOS_SDK)" -DCMAKE_OSX_DEPLOYMENT_TARGET=$(IOS_DEPLOYMENT_TARGET))
$(call apple,iossim,aarch64,iOS,arm64,iossim64-clang,-DCMAKE_OSX_SYSROOT="$(IPHONESIMULATOR_SDK)" -DCMAKE_OSX_DEPLOYMENT_TARGET=$(IOS_DEPLOYMENT_TARGET))
$(call apple,iossim,x86_64,iOS,x86_64,iossimx64-clang,-DCMAKE_OSX_SYSROOT="$(IPHONESIMULATOR_SDK)" -DCMAKE_OSX_DEPLOYMENT_TARGET=$(IOS_DEPLOYMENT_TARGET))
endif

$(eval $(call toolchain,android/aarch64,-DCMAKE_TOOLCHAIN_FILE="$(ANDROID_TOOLCHAIN)" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-$(ANDROID_API)))
$(eval $(call toolchain,android/armv7,-DCMAKE_TOOLCHAIN_FILE="$(ANDROID_TOOLCHAIN)" -DANDROID_ABI=armeabi-v7a -DANDROID_PLATFORM=android-$(ANDROID_API)))

.build/dependencies.mk: manifest.json deps.cmake
	@$(CMAKE) -DDEPS_METADATA=ON -P deps.cmake

ifneq ($(MAKECMDGOALS),clean)
include .build/dependencies.mk
endif

deps:
	@$(CMAKE) $(if $(filter deps,$(MAKECMDGOALS)),-DDEPS_VERBOSE=ON) -P deps.cmake

BUILD_ROOT = .build/$@
EMB_VARIANT = $(if $(filter wasm/%,$@),emb_wasm_static,$(if $(filter ios/% iossim/%,$@),emb_static,emb_shared))
CONFIGURE = $(if $(filter wasm/%,$@),$(WASM_EMCMAKE)) $(CMAKE)

$(TARGETS): deps
	@printf '==> funes %s\n' "$@"
	@mkdir -p "$(BUILD_ROOT)"
	@rm -f "$(BUILD_ROOT)/package.ready"
	@set -e; \
		case "$(UNAME_SYSTEM):$@" in \
			Darwin:*) ;; \
			*:macos/*|*:ios/*|*:iossim/*) \
				export PATH="$(OSXCROSS_ROOT)/bin:$$PATH"; \
				export LD_LIBRARY_PATH="$(OSXCROSS_ROOT)/lib:$$LD_LIBRARY_PATH" ;; \
		esac; \
		$(MAKE) -s --no-print-directory -C "$(DEP_PATH_embdex)" "$@" \
			>"$(BUILD_ROOT)/embdex.log" 2>&1 || \
			{ cat "$(BUILD_ROOT)/embdex.log" >&2; exit 1; }; \
		($(CONFIGURE) -S "$(DEP_PATH_libemb)" -B ".build/deps/$@/libemb" -G Ninja \
			-DCMAKE_BUILD_TYPE=Release $(KC_TOOLCHAIN) && \
			$(CMAKE) --build ".build/deps/$@/libemb" --target "$(EMB_VARIANT)" \
				--parallel "$(LIBEMB_JOBS)") >"$(BUILD_ROOT)/libemb.log" 2>&1 || \
			{ cat "$(BUILD_ROOT)/libemb.log" >&2; exit 1; }; \
		($(CONFIGURE) -S . -B "$(BUILD_ROOT)" -G Ninja \
			-DCMAKE_BUILD_TYPE=Release -DKC_TARGET="$@" \
			$(KC_TOOLCHAIN) && \
			$(CMAKE) --build "$(BUILD_ROOT)") >"$(BUILD_ROOT)/build.log" 2>&1 || \
			{ cat "$(BUILD_ROOT)/build.log" >&2; exit 1; }
	@touch "$(BUILD_ROOT)/package.ready"
	@printf 'OK funes %s\n' "$@"

wasm:
	@if [ -z "$(filter test,$(MAKECMDGOALS))" ]; then \
		printf "Use 'make wasm/wasm32' to build or 'make test wasm' to validate WASM.\n" >&2; \
		exit 1; \
	fi

wine:
	@:

valgrind:
	@if [ -z "$(filter test,$(MAKECMDGOALS))" ]; then \
		printf "Use 'make test valgrind' to run tests through Valgrind.\n" >&2; \
		exit 1; \
	fi

ifneq ($(filter wine,$(MAKECMDGOALS)),)
test: TEST_TARGET := windows/x86_64
test: TEST_EXT := .exe
test: TEST_RUNNER := $(WINE)
else
test: TEST_TARGET := $(NATIVE_TARGET)
test: TEST_EXT := $(if $(filter windows/%,$(NATIVE_TARGET)),.exe)
endif
ifneq ($(filter wasm,$(MAKECMDGOALS)),)
test:
	@test -f bin/wasm/wasm32/libfunes.wasm || \
		{ printf "funes: missing WASM artifacts; run make wasm/wasm32 first\n" >&2; exit 1; }
	@printf '==> funes tests wasm/wasm32\n'
	@$(WASM_NODE) src/test-wasm.mjs
else
test:
	@if [ -n "$(filter valgrind,$(MAKECMDGOALS))" ] && \
		{ [ -z "$(filter linux/%,$(TEST_TARGET))" ] || [ -n "$(TEST_RUNNER)" ]; }; then \
		printf 'funes: Valgrind requires native Linux tests\n' >&2; exit 1; \
	fi
	@test -f "bin/$(TEST_TARGET)/libfunes.a" && \
		test -x "bin/$(TEST_TARGET)/funes$(TEST_EXT)" || \
		{ printf 'funes: missing native artifacts; run make %s first\n' "$(TEST_TARGET)" >&2; exit 1; }
	@printf '==> funes tests %s\n' "$(TEST_TARGET)"
	@$(CMAKE) -S . -B ".build/test/$(TEST_TARGET)" -G Ninja \
		-DCMAKE_BUILD_TYPE=Release -DKC_TARGET="$(TEST_TARGET)" \
		-DKC_TEST_ONLY=ON $(KC_TOOLCHAIN_$(TEST_TARGET)) >/dev/null
	@$(CMAKE) --build ".build/test/$(TEST_TARGET)" --target funes_test
	@set -e; scratch=$$(mktemp -d ".build/test/$(TEST_TARGET)/probe.XXXXXX"); \
		trap 'rm -rf "$$scratch"' EXIT; \
		if [ -n "$(filter valgrind,$(MAKECMDGOALS))" ]; then \
			command -v "$(VALGRIND)" >/dev/null || \
				{ printf 'funes: Valgrind unavailable\n' >&2; exit 1; }; \
			logs=$$(mktemp -d "$$PWD/.build/test/$(TEST_TARGET)/valgrind.XXXXXX"); \
			result=0; \
			(cd "bin/$(TEST_TARGET)" && "$(VALGRIND)" $(VALGRIND_FLAGS) \
				--log-file="$$logs/%p.log" \
				"../../../.build/test/$(TEST_TARGET)/funes-test$(TEST_EXT)" \
				"../../../$$scratch/memory.db") || result=$$?; \
			if grep -l 'ERROR SUMMARY: [1-9][0-9]* errors' "$$logs"/*.log; then \
				grep -E 'Command:|ERROR SUMMARY:' "$$logs"/*.log >&2; result=99; \
			fi; \
			printf 'Valgrind logs: %s\n' "$$logs"; exit "$$result"; \
		elif [ -n "$(TEST_RUNNER)" ]; then \
			(cd "bin/$(TEST_TARGET)" && $(TEST_RUNNER) \
				"../../../.build/test/$(TEST_TARGET)/funes-test$(TEST_EXT)" \
				"../../../$$scratch/memory.db") 2>"$$scratch/wine.log" || \
			{ result=$$?; cat "$$scratch/wine.log" >&2; exit "$$result"; }; \
		else \
			(cd "bin/$(TEST_TARGET)" && \
				"../../../.build/test/$(TEST_TARGET)/funes-test$(TEST_EXT)" \
				"../../../$$scratch/memory.db"); \
		fi

endif

ifeq ($(filter all,$(MAKECMDGOALS)),all)
DIST_TARGETS := $(foreach target,$(TARGETS),$(if $(wildcard .build/$(target)/package.ready),$(target)))
else
DIST_TARGETS := $(NATIVE_TARGET)
endif

dist:
	@test -n "$(strip $(DIST_TARGETS))" || { printf 'funes: no distribution artifacts; run make all first\n' >&2; exit 1; }
	@set -e; for target in $(DIST_TARGETS); do \
		$(MAKE) -s --no-print-directory pack TARGET="$$target"; \
	done

pack:
	@test "$(filter $(TARGET),$(TARGETS))" = "$(TARGET)" && test -n "$(TARGET)"
	@test -f ".build/$(TARGET)/package.ready" || \
		{ printf 'funes: missing distribution artifacts; run make %s first\n' "$(TARGET)" >&2; exit 1; }
	@set -e; package=$$(mktemp -d "$(CURDIR)/.build/package.XXXXXX"); \
		trap 'rm -rf "$$package"' EXIT; \
		out="$$package/funes"; \
		mkdir -p "$$out/licenses/embdex" "$$out/licenses/libemb" dist; \
		while IFS= read -r file; do cp "bin/$(TARGET)/$$file" "$$out/"; done \
			< ".build/$(TARGET)/package.files"; \
		cp src/libfunes.h "$$out/"; \
		cp LICENSE COPYING "$$out/"; \
		cp "$(DEP_PATH_embdex)/LICENSE" "$(DEP_PATH_embdex)/COPYING" "$$out/licenses/embdex/"; \
		cp "$(DEP_PATH_libemb)/LICENSE" "$(DEP_PATH_libemb)/COPYING" "$$out/licenses/libemb/"; \
		for dep in libhnsw libkv libmmap; do \
			source="$(DEP_PATH_embdex)/lib/kaisarcode/$$dep.c"; \
			mkdir -p "$$out/licenses/$$dep"; \
			cp "$$source/LICENSE" "$$source/COPYING" "$$out/licenses/$$dep/"; \
		done; \
		(cd "$$package" && zip -0qr funes.zip funes); \
		mv "$$package/funes.zip" "dist/funes-$(subst /,-,$(TARGET)).zip"
	@printf 'OK dist/funes-%s.zip\n' "$(subst /,-,$(TARGET))"

clean:
	@$(CMAKE) -DDEPS_CLEAN=ON -P deps.cmake
	@rm -rf .build bin dist
	@printf 'OK clean\n'

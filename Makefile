BLOOD ?= $(shell command -v blood 2>/dev/null || echo $(HOME)/.blood/bin/blood)
UNAME_S := $(shell uname -s)

ifeq ($(UNAME_S),Darwin)
  SHLIB_EXT := dylib
  VK_PREFIX := $(shell brew --prefix 2>/dev/null || echo /opt/homebrew)
  VK_INC := -I$(VK_PREFIX)/include
  VK_LIB := -L$(VK_PREFIX)/lib -lvulkan -Wl,-rpath,$(VK_PREFIX)/lib
  WASM_CC := $(shell brew --prefix llvm@22 2>/dev/null || echo /opt/homebrew/opt/llvm@22)/bin/clang
  WASM_LD := $(shell brew --prefix lld@22 2>/dev/null || echo /opt/homebrew/opt/lld@22)/bin/wasm-ld
else
  SHLIB_EXT := so
  VK_INC :=
  VK_LIB := -lvulkan
  WASM_CC := clang
  WASM_LD := wasm-ld
endif

ICD_LIB := $(CURDIR)/target/libvulkan_brooom.$(SHLIB_EXT)
ICD_JSON := $(CURDIR)/target/brooom_icd.json

.PHONY: all check test build shader icd vulkaninfo vk-app bench bench-100k still wasm clean

all: check test build shader icd wasm

target:
	mkdir -p target

check:
	$(BLOOD) check

test:
	$(BLOOD) test --release

build: target
	$(BLOOD) build --release -o target/brooom

shader: target
	glslangValidator -V shaders/reactor.vert -o target/reactor.vert.spv
	glslangValidator -V shaders/reactor.frag -o target/reactor.frag.spv
	spirv-val target/reactor.vert.spv
	spirv-val target/reactor.frag.spv

icd: target
	$(BLOOD) build --release --emit cdylib -o $(ICD_LIB)
	printf '{\n  "file_format_version": "1.0.0",\n  "ICD": {\n    "library_path": "%s",\n    "api_version": "1.4.0"\n  }\n}\n' "$(ICD_LIB)" > $(ICD_JSON)

vulkaninfo: icd
	VK_DRIVER_FILES=$(ICD_JSON) vulkaninfo --summary

vk-app: icd shader
	clang -O2 examples/real_vk_app.c $(VK_INC) $(VK_LIB) -o target/real_vk_app
	VK_DRIVER_FILES=$(ICD_JSON) ./target/real_vk_app

bench: build
	clang -O3 -mcpu=native bench/c_rast_bench.c -lm -o target/c_rast_bench
	./target/brooom bench
	./target/brooom bench-compare
	./target/c_rast_bench

bench-100k: build
	./target/brooom bench-100k

still: build shader
	./target/brooom still

wasm:
	cp src/math.blood src/vk.blood src/tex.blood src/shadow.blood src/spirv.blood src/rast.blood src/scene.blood web/src/
	cd web && BLOOD_CC=$(WASM_CC) BLOOD_WASM_LD=$(WASM_LD) \
		$(BLOOD) build brooom.brooom_wasm_render --release --target wasm32-unknown-unknown --emit cdylib -o dist/brooom.wasm
	@printf "wasm raw:  %s bytes\n" "$$(wc -c < web/dist/brooom.wasm | tr -d ' ')"
	@printf "wasm gzip: %s bytes\n" "$$(gzip -c web/dist/brooom.wasm | wc -c | tr -d ' ')"

clean:
	rm -rf target .blood web/.blood

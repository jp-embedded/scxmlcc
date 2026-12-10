# uSCXML's upstream README notes that it has no published installers/releases.
# This adapter therefore builds the pinned source revision directly.
USCXML_SOURCE ?= $(BUILD)/uscxml-source
USCXML_BUILD ?= $(BUILD)/uscxml-build
# Optional prefix searched for CURL, Xerces-C and LibEvent (e.g. a local Xerces SDK).
USCXML_SDK ?=
USCXML_REPOSITORY := https://github.com/tklab-tud/uscxml.git

ifneq ($(strip $(USCXML_SDK)),)
USCXML_CMAKE_PREFIX_ARG := -DCMAKE_PREFIX_PATH="$(USCXML_SDK)"
endif

.PHONY: fetch-uscxml build-uscxml build-uscxml-large build-uscxml-fast build-uscxml-library

fetch-uscxml:
	@mkdir -p "$(dir $(USCXML_SOURCE))"
	@if test ! -d "$(USCXML_SOURCE)/.git"; then \
		if test -e "$(USCXML_SOURCE)"; then \
			echo "USCXML_SOURCE exists but is not a git checkout: $(USCXML_SOURCE)" >&2; exit 1; \
		fi; \
		git clone --filter=blob:none --depth 1 --no-checkout "$(USCXML_REPOSITORY)" "$(USCXML_SOURCE)"; \
	fi
	@if test "$$(git -C "$(USCXML_SOURCE)" rev-parse HEAD 2>/dev/null || true)" != "$(USCXML_REF)" || \
	   test ! -f "$(USCXML_SOURCE)/CMakeLists.txt"; then \
		if ! git -C "$(USCXML_SOURCE)" cat-file -e "$(USCXML_REF)^{commit}" 2>/dev/null; then \
			git -C "$(USCXML_SOURCE)" fetch --depth 1 origin "$(USCXML_REF)"; \
		fi; \
		git -C "$(USCXML_SOURCE)" checkout --detach "$(USCXML_REF)"; \
	else \
		echo "Using cached uSCXML $(USCXML_REF) at $(USCXML_SOURCE)"; \
	fi
	@test "$$(git -C "$(USCXML_SOURCE)" rev-parse HEAD)" = "$(USCXML_REF)"

build-uscxml-library: fetch-uscxml
	@mkdir -p "$(USCXML_BUILD)"
	$(CMAKE) -S "$(ROOT)/adapters/uscxml" -B "$(BUILD)/uscxml-dependency-check" \
		-DUSCXML_SOURCE="$(USCXML_SOURCE)" -DCMAKE_CXX_COMPILER="$(CXX)" \
		$(USCXML_CMAKE_PREFIX_ARG)
	$(CMAKE) -S "$(USCXML_SOURCE)" -B "$(USCXML_BUILD)" \
		-DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_CXX_COMPILER="$(CXX)" \
		-DCMAKE_CXX_FLAGS="$(CXXFLAGS)" \
		$(USCXML_CMAKE_PREFIX_ARG) \
		-DBUILD_SHARED_LIBS=ON \
		-DBUILD_BINDING_JAVA=OFF -DBUILD_BINDING_LUA=OFF \
		-DBUILD_BINDING_CSHARP=OFF -DBUILD_BINDING_PYTHON=OFF \
		-DWITH_DM_ECMA_JSC=OFF -DWITH_DM_ECMA_V8=OFF \
		-DWITH_DM_LUA=OFF -DWITH_DM_PYTHON=OFF -DWITH_DM_PROMELA=OFF \
		-DBUILD_MINIMAL=ON
	$(CMAKE) --build "$(USCXML_BUILD)" --parallel "$(JOBS)" --target uscxml

$(BUILD)/bin/uscxml-large $(BUILD)/bin/uscxml-fast: $(BUILD)/bin/uscxml-%: $(ROOT)/adapters/uscxml.cpp $(ROOT)/benchmark.hpp build-uscxml-library
	@mkdir -p "$(@D)"
	$(CXX) $(CXXFLAGS) -std=c++11 -I"$(ROOT)" \
		-I"$(USCXML_SOURCE)/src" -I"$(USCXML_SOURCE)/contrib/src" -I"$(USCXML_BUILD)" \
		'-DUSCXML_MICROSTEPPER="$*"' "$<" -L"$(USCXML_BUILD)/lib" \
		-Wl,-rpath,"$(USCXML_BUILD)/lib" -luscxml -o "$@"

build-uscxml: build-uscxml-large
build-uscxml-large: $(BUILD)/bin/uscxml-large
build-uscxml-fast: $(BUILD)/bin/uscxml-fast

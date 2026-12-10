# Build uSCXML's generated C state machine with a small named-event host bridge.
# This is kept separate from uscxml.mk so the ordinary interpreter adapter does
# not need to build the transformer unless this engine is selected.
USCXML_C_BUILD ?= $(BUILD)/uscxml-c-build
USCXML_C_TRANSFORM ?= $(USCXML_C_BUILD)/bin/uscxml-transform
USCXML_C_GENERATED_DIR ?= $(BUILD)/generated
USCXML_C_OBJECT_DIR ?= $(BUILD)/obj

.PHONY: build-uscxml-c
build-uscxml-c: $(addprefix $(BUILD)/bin/uscxml-c-,$(CHARTS))

# Keep the transformer's CMake tree separate: the interpreter configuration
# disables Promela, while the upstream transform shared library has a link-time
# dependency on its parser. Enabling it in this tree avoids changing the
# interpreter build's configuration.
$(USCXML_C_TRANSFORM): build-uscxml-library
	$(CMAKE) -S "$(USCXML_SOURCE)" -B "$(USCXML_C_BUILD)" \
		-DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="$(CXX)" \
		-DCMAKE_CXX_FLAGS="$(CXXFLAGS)" $(USCXML_CMAKE_PREFIX_ARG) \
		-DBUILD_SHARED_LIBS=ON \
		-DBUILD_BINDING_JAVA=OFF -DBUILD_BINDING_LUA=OFF \
		-DBUILD_BINDING_CSHARP=OFF -DBUILD_BINDING_PYTHON=OFF \
		-DWITH_DM_ECMA_JSC=OFF -DWITH_DM_ECMA_V8=OFF \
		-DWITH_DM_LUA=OFF -DWITH_DM_PYTHON=OFF -DWITH_DM_PROMELA=ON \
		-DBUILD_MINIMAL=ON
	$(CMAKE) --build "$(USCXML_C_BUILD)" --parallel "$(JOBS)" --target uscxml-transform
	@test -x "$@"

$(USCXML_C_GENERATED_DIR)/uscxml-c-%.c: $(ROOT)/charts/%.scxml $(USCXML_C_TRANSFORM)
	@mkdir -p "$(@D)"
	"$(USCXML_C_TRANSFORM)" -t c -i "$<" -o "$@"

$(USCXML_C_OBJECT_DIR)/uscxml-c-%.o: $(ROOT)/adapters/uscxml-c-bridge.c $(USCXML_C_GENERATED_DIR)/uscxml-c-%.c
	@mkdir -p "$(@D)"
	$(CC) $(CPPFLAGS) $(CFLAGS) $(CXXFLAGS) -std=c89 \
		'-DUSCXML_C_GENERATED="$(abspath $(USCXML_C_GENERATED_DIR)/uscxml-c-$*.c)"' \
		-c "$(ROOT)/adapters/uscxml-c-bridge.c" -o "$@"

$(BUILD)/bin/uscxml-c-%: $(ROOT)/adapters/uscxml-c.cpp $(ROOT)/benchmark.hpp $(USCXML_C_OBJECT_DIR)/uscxml-c-%.o
	@mkdir -p "$(@D)"
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -I"$(ROOT)" '-DBENCHMARK_CHART="$*"' \
		"$(ROOT)/adapters/uscxml-c.cpp" "$(USCXML_C_OBJECT_DIR)/uscxml-c-$*.o" \
		$(LDFLAGS) -o "$@" $(LDLIBS)

.PRECIOUS: $(USCXML_C_GENERATED_DIR)/uscxml-c-%.c $(USCXML_C_OBJECT_DIR)/uscxml-c-%.o

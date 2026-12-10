.DEFAULT_GOAL := help
.DELETE_ON_ERROR:

ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
BUILD ?= $(ROOT)/build
override BUILD := $(abspath $(BUILD))
CMAKE ?= cmake
PYTHON ?= python3
JOBS ?= 4
CXXFLAGS ?= -O3 -DNDEBUG
ENGINES ?= scxmlcc scxmlcc-string uscxml-large uscxml-fast uscxml-c qt
CHARTS ?= flat controller
CHART_DIR ?= $(ROOT)/charts
CYCLES ?= 10000
SAMPLES ?= 5
TIMEOUT ?= 30
STRESS_SIZES ?= 4 16 64
STRESS_SECONDS ?= 5
STRESS_BUILD_TIMEOUT ?= 600
PARALLEL_REGIONS ?= 2 4 8 16
PARALLEL_WORKLOADS ?= toggle_one toggle_all
PARALLEL_ENGINES ?= scxmlcc
PARALLEL_CYCLES ?= 10000
PARALLEL_SAMPLES ?= 7
PARALLEL_BUILD := $(BUILD)/parallel
parallel_chart_names = $(foreach workload,$(PARALLEL_WORKLOADS),parallel_r$(1)_$(workload))
PARALLEL_CHARTS := $(foreach regions,$(PARALLEL_REGIONS),$(call parallel_chart_names,$(regions)))

include $(ROOT)/versions.mk
include $(ROOT)/uscxml.mk
include $(ROOT)/uscxml-c.mk

unknown_engines := $(filter-out scxmlcc scxmlcc-string uscxml uscxml-large uscxml-fast uscxml-c qt,$(ENGINES))
ifneq ($(strip $(unknown_engines)),)
$(error Unknown engines: $(unknown_engines))
endif

SCXMLCC ?= $(BUILD)/compiler/src/scxmlcc
QT_SOURCE := $(BUILD)/sources/qtscxml-$(QT_REF)
QT_SDK ?=
QT_PREFIX := $(BUILD)/qt-prefix
QT_SYSTEM_SCXML ?= 0

.PHONY: help fetch build smoke run stress parallel parallel-generate conformance \
	build-scxmlcc build-scxmlcc-string fetch-qt build-qt
help:
	@echo 'make fetch | build | smoke | run | stress'
	@echo 'make parallel (PARALLEL_REGIONS, PARALLEL_WORKLOADS, PARALLEL_ENGINES, PARALLEL_CYCLES, PARALLEL_SAMPLES)'
	@echo 'make conformance (strict SCXML transition and action-order probes)'
	@echo 'See README.md for prerequisites and benchmark settings.'

fetch: $(if $(filter uscxml uscxml-%,$(ENGINES)),fetch-uscxml) $(if $(filter qt,$(ENGINES)),fetch-qt)
build: $(addprefix build-,$(ENGINES))

smoke: build
	$(PYTHON) "$(ROOT)/results.py" smoke --root "$(ROOT)" --chart-dir "$(CHART_DIR)" --build "$(BUILD)" --engines $(ENGINES) --charts $(CHARTS) --timeout $(TIMEOUT)

run: build
	$(PYTHON) "$(ROOT)/results.py" run --root "$(ROOT)" --chart-dir "$(CHART_DIR)" --build "$(BUILD)" --engines $(ENGINES) --charts $(CHARTS) --timeout $(TIMEOUT) \
		--cycles $(CYCLES) --samples $(SAMPLES) --cxx "$(CXX)" --cxxflags="$(CXXFLAGS)" --scxmlcc "$(SCXMLCC)" \
		--cc "$(CC)" --cflags="$(CFLAGS)" \
		--uscxml-ref "$(USCXML_REF)" --qt-ref "$(if $(filter 1,$(QT_SYSTEM_SCXML)),system Qt 6.4.2,$(QT_REF))"

parallel: parallel-generate
	$(MAKE) --no-print-directory run BUILD="$(PARALLEL_BUILD)" CHART_DIR="$(PARALLEL_BUILD)/charts" \
		CHARTS="$(PARALLEL_CHARTS)" ENGINES="$(PARALLEL_ENGINES)" \
		CYCLES="$(PARALLEL_CYCLES)" SAMPLES="$(PARALLEL_SAMPLES)" TIMEOUT="$(TIMEOUT)"

parallel-generate:
	$(PYTHON) "$(ROOT)/parallel.py" --output-dir "$(PARALLEL_BUILD)/charts" \
		--regions $(PARALLEL_REGIONS) --workloads $(PARALLEL_WORKLOADS)

build-scxmlcc: $(addprefix $(BUILD)/bin/scxmlcc-pointer-,$(CHARTS))
build-scxmlcc-string: $(addprefix $(BUILD)/bin/scxmlcc-string-,$(CHARTS))

ifeq ($(SCXMLCC),$(BUILD)/compiler/src/scxmlcc)
.PHONY: compiler
compiler:
	$(CMAKE) -S "$(ROOT)/.." -B "$(BUILD)/compiler" -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER="$(CXX)"
	$(CMAKE) --build "$(BUILD)/compiler" --target scxmlcc --parallel $(JOBS)
$(SCXMLCC): compiler
	@test -x "$@"
endif

$(BUILD)/generated/%-pointer.h: $(CHART_DIR)/%.scxml $(SCXMLCC)
	@mkdir -p "$(@D)"
	"$(SCXMLCC)" -o "$@" "$<"

$(BUILD)/generated/%-string.h: $(CHART_DIR)/%.scxml $(SCXMLCC)
	@mkdir -p "$(@D)"
	"$(SCXMLCC)" --stringevents -o "$@" "$<"

$(BUILD)/generated/%.inc: $(CHART_DIR)/%.scxml $(ROOT)/state-checks.py
	@mkdir -p "$(@D)"
	$(PYTHON) "$(ROOT)/state-checks.py" "$<" "$@"

$(BUILD)/generated/%.events.inc: $(CHART_DIR)/%.scxml $(ROOT)/state-checks.py
	@mkdir -p "$(@D)"
	$(PYTHON) "$(ROOT)/state-checks.py" "$<" "$@" events

.PRECIOUS: $(BUILD)/generated/%-pointer.h $(BUILD)/generated/%-string.h $(BUILD)/generated/%.inc

scxmlcc_adapter_flags = $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -I"$(ROOT)" -I"$(BUILD)/generated" \
	'-DBENCHMARK_STATES="$*.inc"' '-DBENCHMARK_CHART="$*"' -DBENCHMARK_CLASS=sc_$*

$(BUILD)/bin/scxmlcc-pointer-%: $(ROOT)/adapters/scxmlcc.cpp $(ROOT)/benchmark.hpp $(BUILD)/generated/%-pointer.h $(BUILD)/generated/%.inc $(BUILD)/generated/%.events.inc
	@mkdir -p "$(@D)"
	$(CXX) $(scxmlcc_adapter_flags) '-DBENCHMARK_HEADER="$*-pointer.h"' '-DBENCHMARK_EVENTS="$*.events.inc"' \
		"$<" $(LDFLAGS) -o "$@" $(LDLIBS)

$(BUILD)/bin/scxmlcc-string-%: $(ROOT)/adapters/scxmlcc.cpp $(ROOT)/benchmark.hpp $(BUILD)/generated/%-string.h $(BUILD)/generated/%.inc
	@mkdir -p "$(@D)"
	$(CXX) $(scxmlcc_adapter_flags) '-DBENCHMARK_HEADER="$*-string.h"' \
		"$<" $(LDFLAGS) -o "$@" $(LDLIBS)

ifeq ($(QT_SYSTEM_SCXML),1)
fetch-qt:
	@echo 'Using the supplied Qt 6.4.2 SCXML SDK.'
build-qt: fetch-qt
else
fetch-qt: $(QT_SOURCE)/.fetched

$(QT_SOURCE)/.fetched:
	git init "$(QT_SOURCE)"
	git -C "$(QT_SOURCE)" fetch --depth 1 $(QT_URL) $(QT_REF)
	git -C "$(QT_SOURCE)" -c advice.detachedHead=false checkout --detach FETCH_HEAD
	touch "$@"

$(QT_PREFIX)/.installed: $(QT_SOURCE)/.fetched
	$(CMAKE) -S "$(QT_SOURCE)" -B "$(BUILD)/qt-module" -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_CXX_COMPILER="$(CXX)" -DCMAKE_INSTALL_PREFIX="$(QT_PREFIX)" -DCMAKE_PREFIX_PATH="$(QT_SDK)" \
		-DQT_BUILD_TESTS=OFF -DQT_BUILD_EXAMPLES=OFF
	$(CMAKE) --build "$(BUILD)/qt-module" --parallel $(JOBS)
	$(CMAKE) --install "$(BUILD)/qt-module"
	touch "$@"

build-qt: $(QT_PREFIX)/.installed
endif
build-qt:
	$(CMAKE) -S "$(ROOT)/adapters/qt" -B "$(BUILD)/qt-adapter" -DCMAKE_BUILD_TYPE=Release \
		-DCMAKE_CXX_COMPILER="$(CXX)" -DCMAKE_CXX_FLAGS_RELEASE="$(CXXFLAGS)" \
		-DCMAKE_RUNTIME_OUTPUT_DIRECTORY="$(BUILD)/bin" \
		-DCMAKE_PREFIX_PATH="$(QT_SDK)" -DBENCHMARK_QT_PREFIX="$(if $(filter 1,$(QT_SYSTEM_SCXML)),,$(QT_PREFIX))"
	$(CMAKE) --build "$(BUILD)/qt-adapter" --parallel $(JOBS)

# Upstream infinite eventless fixtures have a separate, bounded capacity runner.
stress: fetch-uscxml $(SCXMLCC)
	$(PYTHON) "$(ROOT)/stress.py" --source "$(USCXML_SOURCE)" --build "$(BUILD)" \
		--scxmlcc "$(SCXMLCC)" --cxx "$(CXX)" --cxxflags="$(CXXFLAGS)" \
		--timeout $(TIMEOUT) --build-timeout $(STRESS_BUILD_TIMEOUT) \
		--seconds $(STRESS_SECONDS) --sizes $(STRESS_SIZES)

conformance: $(SCXMLCC)
	$(PYTHON) "$(ROOT)/conformance/run.py" --scxmlcc "$(SCXMLCC)" --cxx "$(CXX)" \
		--build "$(BUILD)/conformance" --timeout $(TIMEOUT)

# SPDX-License-Identifier: MIT
CXX ?= c++
PYTHON ?= python3
QMAKE6 ?= qmake6
LRELEASE6 ?= lrelease6
PREFIX ?= /usr
BINDIR ?= $(PREFIX)/bin
DATADIR ?= $(PREFIX)/share
BUILD_DIR ?= build
SOURCE_DATE_EPOCH ?= 1
FACADE ?= /usr/bin/synapse-video

PKGS = Qt6Core Qt6Gui Qt6Widgets Qt6Multimedia
TEST_PKGS = $(PKGS) Qt6Test
QT_LIBEXECS := $(shell $(QMAKE6) -query QT_HOST_LIBEXECS 2>/dev/null)
MOC ?= $(QT_LIBEXECS)/moc
RCC ?= $(QT_LIBEXECS)/rcc
CXXFLAGS_BASE = -O2 -g -std=c++17 -Wall -Wextra -Wpedantic -Werror -fstack-protector-strong -fPIC -march=x86-64 -mtune=generic
CXX_COMPAT = $(if $(findstring clang,$(shell $(CXX) --version 2>/dev/null)),-Wno-c++26-extensions -Wno-c++20-attribute-extensions,) $(if $(findstring GCC,$(shell $(CXX) --version 2>/dev/null)),-Wno-sfinae-incomplete,)
LDFLAGS_BASE = -Wl,-z,relro,-z,now -pie
REPRO = -ffile-prefix-map=$(CURDIR)=. -fdebug-prefix-map=$(CURDIR)=. -fmacro-prefix-map=$(CURDIR)=.
SOURCES = gui/main.cpp gui/contract_client.cpp gui/cut_review_model.cpp gui/localization.cpp gui/main_window.cpp gui/preview_session_client.cpp gui/timeline_overview_widget.cpp
LIB_SOURCES = gui/contract_client.cpp gui/cut_review_model.cpp gui/localization.cpp gui/main_window.cpp gui/preview_session_client.cpp gui/timeline_overview_widget.cpp
HEADERS = gui/contract_client.h gui/cut_review_model.h gui/localization.h gui/main_window.h gui/preview_session_client.h gui/timeline_overview_widget.h
MOCS = $(BUILD_DIR)/moc_contract_client.cpp $(BUILD_DIR)/moc_cut_review_model.cpp $(BUILD_DIR)/moc_main_window.cpp $(BUILD_DIR)/moc_preview_session_client.cpp $(BUILD_DIR)/moc_timeline_overview_widget.cpp
LOCALES := $(shell tr '\n' ' ' < gui/i18n/locales.txt)
QM := $(addprefix $(BUILD_DIR)/i18n/synapse-video-gui_,$(addsuffix .qm,$(LOCALES)))
TARGET = $(BUILD_DIR)/synapse-video-gui
TEST_TARGET = $(BUILD_DIR)/test-contract-client
PREVIEW_TEST_TARGET = $(BUILD_DIR)/test-preview-e2e
GUIDED_TEST_TARGET = $(BUILD_DIR)/test-guided-e2e

.PHONY: all test test-preview-e2e test-guided-e2e check install clean
all: check $(TARGET)

check:
	$(PYTHON) tools/check-i18n.py
	$(PYTHON) tools/check-source.py

$(BUILD_DIR):
	install -d -m 0755 $@

$(BUILD_DIR)/moc_%.cpp: gui/%.h | $(BUILD_DIR)
	$(MOC) -f $*.h -o $@ $<

$(BUILD_DIR)/i18n/synapse-video-gui_en_US.qm: gui/i18n/synapse-video-gui_en_US.ts | $(BUILD_DIR)
	install -d -m 0755 $(BUILD_DIR)/i18n
	$(LRELEASE6) -silent -fail-on-unfinished -fail-on-invalid $< -qm $@

$(BUILD_DIR)/i18n/synapse-video-gui_%.qm: gui/i18n/locales.txt gui/i18n/synapse-video-gui_en_US.ts tools/generate-fallback-catalog.py | $(BUILD_DIR)
	install -d -m 0755 $(BUILD_DIR)/i18n/ts
	$(PYTHON) tools/generate-fallback-catalog.py --locale $* --base gui/i18n/synapse-video-gui_en_US.ts --output $(BUILD_DIR)/i18n/ts/synapse-video-gui_$*.ts
	$(LRELEASE6) -silent -fail-on-invalid $(BUILD_DIR)/i18n/ts/synapse-video-gui_$*.ts -qm $@

$(BUILD_DIR)/resources.qrc: gui/i18n/locales.txt $(QM) | $(BUILD_DIR)
	{ printf '%s\n' '<!DOCTYPE RCC><RCC version="1.0"><qresource prefix="/i18n">'; \
	  printf '%s\n' '<file alias="locales.txt">$(abspath gui/i18n/locales.txt)</file>'; \
	  for locale in $(LOCALES); do printf '%s\n' "<file alias=\"synapse-video-gui_$$locale.qm\">$(abspath $(BUILD_DIR))/i18n/synapse-video-gui_$$locale.qm</file>"; done; \
	  printf '%s\n' '</qresource></RCC>'; } > $@

$(BUILD_DIR)/qrc_resources.cpp: $(BUILD_DIR)/resources.qrc
	SOURCE_DATE_EPOCH=$(SOURCE_DATE_EPOCH) $(RCC) -o $@ $<

$(TARGET): $(SOURCES) $(HEADERS) $(MOCS) $(BUILD_DIR)/qrc_resources.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS_BASE) $(CXX_COMPAT) $(CXXFLAGS) $(REPRO) -Igui $(shell pkg-config --cflags $(PKGS)) -o $@ $(SOURCES) $(MOCS) $(BUILD_DIR)/qrc_resources.cpp $(LDFLAGS_BASE) $(LDFLAGS) $(shell pkg-config --libs $(PKGS))

$(BUILD_DIR)/test_contract_client.moc: tests/test_contract_client.cpp | $(BUILD_DIR)
	$(MOC) -o $@ $<

$(BUILD_DIR)/test_preview_e2e.moc: tests/test_preview_e2e.cpp | $(BUILD_DIR)
	$(MOC) -o $@ $<

$(BUILD_DIR)/test_guided_e2e.moc: tests/test_guided_e2e.cpp | $(BUILD_DIR)
	$(MOC) -o $@ $<

$(TEST_TARGET): tests/test_contract_client.cpp $(LIB_SOURCES) $(HEADERS) $(MOCS) $(BUILD_DIR)/qrc_resources.cpp $(BUILD_DIR)/test_contract_client.moc | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS_BASE) $(CXX_COMPAT) $(CXXFLAGS) $(REPRO) -Igui -I$(BUILD_DIR) $(shell pkg-config --cflags $(TEST_PKGS)) -o $@ tests/test_contract_client.cpp $(LIB_SOURCES) $(MOCS) $(BUILD_DIR)/qrc_resources.cpp $(LDFLAGS_BASE) $(LDFLAGS) $(shell pkg-config --libs $(TEST_PKGS))

$(PREVIEW_TEST_TARGET): tests/test_preview_e2e.cpp gui/contract_client.cpp gui/contract_client.h gui/preview_session_client.cpp gui/preview_session_client.h $(BUILD_DIR)/moc_contract_client.cpp $(BUILD_DIR)/moc_preview_session_client.cpp $(BUILD_DIR)/test_preview_e2e.moc | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS_BASE) $(CXX_COMPAT) $(CXXFLAGS) $(REPRO) -Igui -I$(BUILD_DIR) $(shell pkg-config --cflags $(TEST_PKGS)) -o $@ tests/test_preview_e2e.cpp gui/contract_client.cpp gui/preview_session_client.cpp $(BUILD_DIR)/moc_contract_client.cpp $(BUILD_DIR)/moc_preview_session_client.cpp $(LDFLAGS_BASE) $(LDFLAGS) $(shell pkg-config --libs $(TEST_PKGS))

$(GUIDED_TEST_TARGET): tests/test_guided_e2e.cpp $(LIB_SOURCES) $(HEADERS) $(MOCS) $(BUILD_DIR)/qrc_resources.cpp $(BUILD_DIR)/test_guided_e2e.moc | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS_BASE) $(CXX_COMPAT) $(CXXFLAGS) $(REPRO) -Igui -I$(BUILD_DIR) $(shell pkg-config --cflags $(TEST_PKGS)) -o $@ tests/test_guided_e2e.cpp $(LIB_SOURCES) $(MOCS) $(BUILD_DIR)/qrc_resources.cpp $(LDFLAGS_BASE) $(LDFLAGS) $(shell pkg-config --libs $(TEST_PKGS))

test-preview-e2e: $(PREVIEW_TEST_TARGET)
	QT_QPA_PLATFORM=offscreen $(PREVIEW_TEST_TARGET)

test-guided-e2e: $(GUIDED_TEST_TARGET)
	QT_QPA_PLATFORM=offscreen $(GUIDED_TEST_TARGET)

test: check $(TARGET) $(TEST_TARGET)
	rm -f $(BUILD_DIR)/provider-lock.json $(BUILD_DIR)/provider-lock.json.registry.json
	$(FACADE) provider-lock create --output $(abspath $(BUILD_DIR))/provider-lock.json >/dev/null
	QT_QPA_PLATFORM=offscreen SYNAPSE_VIDEO_FACADE=$(FACADE) SYNAPSE_VIDEO_PROVIDER_LOCK=$(abspath $(BUILD_DIR))/provider-lock.json $(TEST_TARGET)
	QT_QPA_PLATFORM=offscreen $(TARGET) --facade $(FACADE) --locale ar --smoke-test
	QT_QPA_PLATFORM=offscreen $(TARGET) --facade $(FACADE) --locale invalid_LOCALE --smoke-test

install: $(TARGET)
	install -D -m 0755 "$(TARGET)" "$(DESTDIR)$(BINDIR)/synapse-video-gui"
	install -D -m 0644 gui/plugin.json "$(DESTDIR)$(DATADIR)/synapse/plugins/synapse-video-gui/plugin.json"
	install -D -m 0644 LICENSE "$(DESTDIR)$(DATADIR)/licenses/synapse-video-gui/LICENSE"

clean:
	rm -rf $(BUILD_DIR)

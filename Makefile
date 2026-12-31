# =============================================================================
#  Makefile for "TurboGate"
# =============================================================================
#
#  USAGE
#    make                 Show the help text (builds nothing)
#    make linux           Build the Linux executable   "TurboGate"
#    make windows         Build the Windows executable "TurboGate.exe"
#    make tests           Build and run the tests of the simulator
#    make benchmark       Build and run the speed test of the simulator
#    make clean           Delete all executables and the build/ folder
#
#    make linux JOBS=4    Same as "make linux", but use exactly 4 parallel jobs
#                         (by default, one job per CPU core is used)
#
#  HOW IT WORKS (short version)
#    1. Every .cpp file (plus glad.c) is compiled into its own .o object file.
#       Linux objects go to build/linux/, Windows objects to build/windows/.
#    2. All object files are linked together into the final executable.
#    3. Next time you run make, only files that changed (or that include a
#       changed header) are recompiled. This is what the ".d" files are for.
#    4. Compiling runs in PARALLEL (several files at the same time), which is
#       the biggest speed-up for a project with many source files.
#
#  NOTE: Lines that belong to a rule ("recipe lines") MUST start with a TAB
#        character, not with spaces. Make is picky about that.
# =============================================================================


# -----------------------------------------------------------------------------
# 1. Default target
# -----------------------------------------------------------------------------
# When you just type "make", the first target would normally be built. We
# explicitly say that the default is "help", so a plain "make" only prints the
# help text and never starts a long build by accident.

.DEFAULT_GOAL := help


# -----------------------------------------------------------------------------
# 2. Parallel compilation
# -----------------------------------------------------------------------------
# Make can run several compile commands at once (that is what "make -j8" does).
# Here we switch it on automatically, so you never have to type -j yourself.
#
# JOBS = how many compile commands may run at the same time.
#   - If you pass JOBS yourself (make linux JOBS=4), that value is used.
#   - Otherwise we use the number of CPU cores:
#       Linux:   `nproc` (falls back to 4 if that command is not available)
#       Windows: the NUMBER_OF_PROCESSORS environment variable (falls back to 4)

ifndef JOBS
  ifeq ($(OS),Windows_NT)
    JOBS := $(if $(NUMBER_OF_PROCESSORS),$(NUMBER_OF_PROCESSORS),4)
  else
    JOBS := $(shell nproc 2>/dev/null || echo 4)
  endif
endif

MAKEFLAGS += -j$(JOBS)

# With parallel jobs, warnings/errors of different files could get mixed up in
# the output. "output-sync=target" makes make print everything belonging to one
# file in one piece. (Only enabled if your make version supports it: 4.0+.)
ifneq ($(filter output-sync,$(.FEATURES)),)
  MAKEFLAGS += --output-sync=target
endif


# -----------------------------------------------------------------------------
# 3. Compilers and compiler flags
# -----------------------------------------------------------------------------
# CC     = the compiler program
# CFLAGS = options for the compiler:
#            -O2         optimize the code (faster program at run-time)
#            -g          add debug information, so breakpoints work in VS Code
#            -Wall -Wextra   show useful warnings
#            -std=c++23  use the C++23 language standard
#            -isystem include   look for header files in the "include" folder, but do not
#                               show warnings about them, because it is not our code

# --- Linux ---
LINUX_CC     = g++
LINUX_CFLAGS = -O2 -g -Wall -Wextra -std=c++23 -isystem include

# FreeType (font library): ask pkg-config where its headers/libs are.
# (Skipped on Windows, where pkg-config is usually not set up this way.)
ifneq ($(OS),Windows_NT)
  LINUX_FT_CFLAGS := $(shell pkg-config --cflags freetype2 2>/dev/null)
  LINUX_FT_LIBS   := $(shell pkg-config --libs freetype2 2>/dev/null)
endif

# --- Windows (MinGW-w64) ---
WIN_CC     = x86_64-w64-mingw32-g++
WIN_CFLAGS = -O2 -g -Wall -Wextra -Wno-stringop-overflow -std=c++23 -isystem include
MSYS2 := $(if $(filter MINGW% MSYS% UCRT% CLANG%,$(MSYSTEM)),yes,)

# FreeType paths for MSYS2 / MinGW-w64. Adjust them if yours are elsewhere.
WIN_FT_CFLAGS := -IC:/msys64/mingw64/include/freetype2
WIN_FT_LIBS   := -LC:/msys64/mingw64/lib -lfreetype

# Alternative (if FreeType lives somewhere else), for example:
# WIN_FT_CFLAGS := -I/mingw64/include
# WIN_FT_LIBS   := -L/mingw64/lib -lfreetype


# -----------------------------------------------------------------------------
# 4. Source files and object files
# -----------------------------------------------------------------------------
# rwildcard = "recursive wildcard": finds files matching a pattern in a folder
# AND all its sub-folders. Usage: $(call rwildcard,<folder>,<pattern>)

rwildcard = $(foreach dir,$(wildcard $(1)/*),$(call rwildcard,$(dir),$(2)) $(filter $(subst *,%,$(2)),$(dir)))

# SRC = every .cpp file in the project, plus glad.c (the OpenGL loader, plain C)
# old_project/ is only there to look things up, so it is never compiled.
SRC         := $(filter-out ./old_project/%,$(call rwildcard,.,*.cpp)) glad.c
TOTAL_FILES := $(words $(SRC))

# ASSETS = the files the program loads at run-time. If you change one (for example
# a sprite), the assets folder is copied to output/ again. The example projects are
# not in this list, because make can not handle spaces in the names of their files.
ASSETS := $(foreach type,png ttf glsl,$(call rwildcard,assets,*.$(type)))

# Where does the object file of a source file go?
#   foo/bar.cpp  ->  build/linux/foo/bar.o      (Linux)
#                    build/windows/foo/bar.o    (Windows)
linux_object   = build/linux/$(patsubst %.cpp,%.o,$(patsubst %.c,%.o,$(1)))
windows_object = build/windows/$(patsubst %.cpp,%.o,$(patsubst %.c,%.o,$(1)))

# There are three programs, and each one has its own main(). So every program
# only gets the files it needs:
#   TurboGate           everything except the folders of the other two
#   tests, benchmark    their own folder, test_circuits/, circuit/, simulation/, editor/ and utilities/
# tests and benchmark need no window, so they are also linked without OpenGL.
# The tests also get the part of renderer/ that decides what is drawn (SCENE_SRC). It mentions OpenGL
# functions, so glad.c is needed too, but nothing of it is ever called there.
APP_SRC       := $(filter-out ./tests/% ./benchmark/% ./test_circuits/%,$(SRC))
HEADLESS_SRC  := $(filter ./circuit/% ./simulation/% ./editor/% ./utilities/% ./test_circuits/%,$(SRC))
SCENE_SRC     := ./renderer/scene_builder.cpp ./renderer/cable_labels.cpp ./renderer/component_painter.cpp ./renderer/live_scene.cpp ./renderer/colors.cpp ./renderer/sprites.cpp ./renderer/image.cpp ./glad.c
TESTS_SRC     := $(filter ./tests/%,$(SRC)) $(HEADLESS_SRC) $(SCENE_SRC)
BENCHMARK_SRC := $(filter ./benchmark/%,$(SRC)) $(HEADLESS_SRC)

LINUX_OBJECTS   := $(foreach source,$(APP_SRC),$(call linux_object,$(source)))
WINDOWS_OBJECTS := $(foreach source,$(APP_SRC),$(call windows_object,$(source)))

# tests and benchmark are always built for the system you are working on
ifeq ($(OS),Windows_NT)
  host_object = $(call windows_object,$(1))
  HOST_LINK   = $(WIN_CC) $(WIN_CFLAGS)
  HOST_LIBS   = -static
  EXE         = .exe
else
  host_object = $(call linux_object,$(1))
  HOST_LINK   = $(LINUX_CC) $(LINUX_CFLAGS)
  HOST_LIBS   = -ldl -lpthread
  EXE         =
endif
TESTS_OBJECTS     := $(foreach source,$(TESTS_SRC),$(call host_object,$(source)))
BENCHMARK_OBJECTS := $(foreach source,$(BENCHMARK_SRC),$(call host_object,$(source)))

# The ".d" files are written by the compiler (see -MMD below). They list which
# headers each source file includes, so make knows what to rebuild when a
# header changes. They are loaded at the very end of this file.
LINUX_DEPENDENCIES   := $(foreach source,$(SRC),$(patsubst %.o,%.d,$(call linux_object,$(source))))
WINDOWS_DEPENDENCIES := $(foreach source,$(SRC),$(patsubst %.o,%.d,$(call windows_object,$(source))))


# -----------------------------------------------------------------------------
# 5. Names of the executables
# -----------------------------------------------------------------------------
# The name contains spaces, so there are two spellings:
#   *_TARGET  = how make wants to see the name as a target (spaces escaped)
#   *_OUTPUT  = how the shell wants to see the name (in quotes)

LINUX_TARGET   = output/TurboGate
WINDOWS_TARGET = output/TurboGate.exe
LINUX_OUTPUT   = "output/TurboGate"
WINDOWS_OUTPUT = "output/TurboGate.exe"


# -----------------------------------------------------------------------------
# 6. Libraries to link against
# -----------------------------------------------------------------------------
LINUX_LIBS   = -lglfw -lGL -ldl -lpthread $(LINUX_FT_LIBS)
# -mwindows: a program with a window, so Windows opens no console next to it. Messages go to log.txt anyway.
# (Only for TurboGate itself. The tests and the benchmark keep their console, because they print their results.)
WINDOWS_LIBS = -lglfw3 -lopengl32 -lole32 -luuid $(WIN_FT_LIBS) -static-libgcc -static-libstdc++ -lwinpthread -mwindows
WINDOWS_RUNTIME_DLL_DIR = C:/msys64/mingw64/bin
WINDOWS_RUNTIME_DLLS = libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll libfreetype-6.dll libbrotlidec.dll libbrotlicommon.dll libbz2-1.dll libharfbuzz-0.dll libpng16-16.dll zlib1.dll libglib-2.0-0.dll libgraphite2.dll libintl-8.dll libiconv-2.dll libpcre2-8-0.dll

# The command to copy one DLL with cmd.exe. "copy" only understands paths with \ and not with /.
# The empty line at the end is important: every DLL gets its own line in the recipe.
define COPY_DLL
@copy /Y "$(subst /,\,$(WINDOWS_RUNTIME_DLL_DIR))\$(dll)" "output\$(dll)" >nul 2>nul || echo Warning: $(dll) was not copied

endef


# -----------------------------------------------------------------------------
# 7. User-facing targets
# -----------------------------------------------------------------------------
# "Phony" targets are commands, not files. Make must always run them, even if
# a file with the same name happens to exist.

.PHONY: help linux windows tests benchmark clean

# --- make (help) ---
# NOTE: Keep the text lines below simple (no quotes, no apostrophes, no
# semicolons, no parentheses), so they print the same on Linux and on Windows.
help:
	@echo ===== TurboGate - build help =====
	@echo make linux - build the Linux executable
	@echo make windows - build the Windows executable
	@echo make tests - build and run the tests of the simulator
	@echo make benchmark - build and run the speed test of the simulator
	@echo make clean - delete the executables and the build folder
	@echo make - show this help
	@echo Compiling runs in parallel with $(JOBS) jobs.
	@echo Use JOBS=N to change that, for example: make linux JOBS=4

# --- make linux ---
# Step 1: all Linux object files get built (rules in section 9).
# Step 2: the link rule below combines them into the executable.
linux: $(LINUX_TARGET) compile_commands.json
	@mkdir -p output
	@rm -rf output/assets
	@cp -R assets output/

# --- make windows ---
windows: $(WINDOWS_TARGET) compile_commands.json

# --- make tests / make benchmark ---
# These programs are inside the build folder, because nobody needs them in output/.
tests: build/tests$(EXE)
	"./build/tests$(EXE)"

benchmark: build/benchmark$(EXE)
	"./build/benchmark$(EXE)"


# -----------------------------------------------------------------------------
# 8. Linking: object files -> executable
# -----------------------------------------------------------------------------
# $(LINUX_TARGET) depends on all Linux objects. If any object is newer than
# the executable, this command runs and links everything again.

$(LINUX_TARGET): $(LINUX_OBJECTS) $(ASSETS) Makefile
	@mkdir -p output
	$(LINUX_CC) $(LINUX_CFLAGS) $(LINUX_FT_CFLAGS) $(LINUX_OBJECTS) -o $(LINUX_OUTPUT) $(LINUX_LIBS)
	@rm -rf output/assets
	@cp -R assets output/

$(WINDOWS_TARGET): $(WINDOWS_OBJECTS) $(ASSETS) Makefile
ifneq ($(MSYS2),)
	@C:/msys64/usr/bin/mkdir.exe -p output
else ifeq ($(OS),Windows_NT)
	@if not exist "output" mkdir "output" >nul
else
	@mkdir -p output
endif
	$(WIN_CC) $(WIN_CFLAGS) $(WIN_FT_CFLAGS) $(WINDOWS_OBJECTS) -o $(WINDOWS_OUTPUT) $(WINDOWS_LIBS)
ifneq ($(MSYS2),)
	@C:/msys64/usr/bin/cp.exe -f glfw3.dll output/glfw3.dll
	@for dll in $(WINDOWS_RUNTIME_DLLS); do C:/msys64/usr/bin/cp.exe -f $(WINDOWS_RUNTIME_DLL_DIR)/$$dll output/$$dll 2>/dev/null || true; done
	@C:/msys64/usr/bin/rm.exe -rf output/assets
	@C:/msys64/usr/bin/cp.exe -R assets output/
else ifeq ($(OS),Windows_NT)
	@copy /Y "glfw3.dll" "output\glfw3.dll" >nul
	$(foreach dll,$(WINDOWS_RUNTIME_DLLS),$(COPY_DLL))
	@if exist assets xcopy /E /I /Y assets output\assets >nul
else
	@cp -f glfw3.dll output/glfw3.dll
	@for dll in $(WINDOWS_RUNTIME_DLLS); do cp -f $(WINDOWS_RUNTIME_DLL_DIR)/$$dll output/$$dll 2>/dev/null || true; done
	@rm -rf output/assets
	@cp -R assets output/
endif


build/tests$(EXE): $(TESTS_OBJECTS) Makefile
	$(HOST_LINK) $(TESTS_OBJECTS) -o $@ $(HOST_LIBS)

build/benchmark$(EXE): $(BENCHMARK_OBJECTS) Makefile
	$(HOST_LINK) $(BENCHMARK_OBJECTS) -o $@ $(HOST_LIBS)


# -----------------------------------------------------------------------------
# 9. Compiling: one rule per source file (source -> object file)
# -----------------------------------------------------------------------------
# Two small helpers whose commands differ between Windows (cmd.exe) and
# Linux (sh):
#   MAKE_BUILD_DIRECTORY    creates the target folder of an object file
#   PRINT_COMPILE_PROGRESS  prints "[3/42] Compiling foo.cpp"
#
# (The doubled dollar signs, like $$(@D), are on purpose: they are only
#  evaluated later, when the rule actually runs.)

ifneq ($(MSYS2),)
define MAKE_BUILD_DIRECTORY
	@C:/msys64/usr/bin/mkdir.exe -p "$$(@D)"
endef
define PRINT_COMPILE_PROGRESS
	@printf "[%d/%d] Compiling %s\n" $(2) $(TOTAL_FILES) "$(1)"
endef
else ifeq ($(OS),Windows_NT)
# "|| ver >nul" ignores the harmless "folder already exists" error that can
# happen when two parallel jobs try to create the same folder at the same time.
define MAKE_BUILD_DIRECTORY
	@if not exist "$$(@D)" mkdir "$$(@D)" 2>nul || ver >nul
endef
define PRINT_COMPILE_PROGRESS
	@echo [$(2)/$(TOTAL_FILES)] Compiling $(1)
endef
else
define MAKE_BUILD_DIRECTORY
	@mkdir -p "$$(@D)"
endef
define PRINT_COMPILE_PROGRESS
	@printf "[%d/%d] Compiling %s\\n" $(2) $(TOTAL_FILES) "$(1)"
endef
endif

# The compile command itself:
#   -c      only compile, do not link yet (we get an .o file)
#   -MMD -MP  also write a .d file with the list of included headers, so
#           changes to headers trigger the right recompilations
#   $<      the source file     $@      the object file we are creating
#
# The block below is a "template": it is expanded once per source file, and
# the numbers in the progress output ([3/42]) come from the position of the
# file in the SRC list. They stay correct even when compiling in parallel;
# the lines just may appear in a slightly different order.

LINUX_COMPILED_SOURCES :=
define LINUX_COMPILE_RULE
$(call linux_object,$(1)): $(1) Makefile
	$(MAKE_BUILD_DIRECTORY)
	$(call PRINT_COMPILE_PROGRESS,$(1),$(2))
	$(LINUX_CC) $(LINUX_CFLAGS) $(LINUX_FT_CFLAGS) $(if $(filter ./include/%,$(1)),-w) -MMD -MP -c "$$<" -o "$$@"
endef
$(foreach source,$(SRC),$(eval LINUX_COMPILED_SOURCES += $(source))$(eval $(call LINUX_COMPILE_RULE,$(source),$(words $(LINUX_COMPILED_SOURCES)))))

WINDOWS_COMPILED_SOURCES :=
define WINDOWS_COMPILE_RULE
$(call windows_object,$(1)): $(1) Makefile
	$(MAKE_BUILD_DIRECTORY)
	$(call PRINT_COMPILE_PROGRESS,$(1),$(2))
	$(WIN_CC) $(WIN_CFLAGS) $(WIN_FT_CFLAGS) $(if $(filter ./include/%,$(1)),-w) -MMD -MP -c "$$<" -o "$$@"
endef
$(foreach source,$(SRC),$(eval WINDOWS_COMPILED_SOURCES += $(source))$(eval $(call WINDOWS_COMPILE_RULE,$(source),$(words $(WINDOWS_COMPILED_SOURCES)))))


# -----------------------------------------------------------------------------
# 10. compile_commands.json
# -----------------------------------------------------------------------------
# Tells VS Code (IntelliSense, SonarLint) how each source file is compiled.
# It is written again whenever a source file or this Makefile changed, so it
# can not get out of date. $(file ...) is built into make, so this works the
# same on Windows and on Linux.

ifeq ($(OS),Windows_NT)
  EDITOR_COMMAND = $(WIN_CC) $(WIN_CFLAGS) $(WIN_FT_CFLAGS)
else
  EDITOR_COMMAND = $(LINUX_CC) $(LINUX_CFLAGS) $(LINUX_FT_CFLAGS)
endif

comma := ,

compile_commands.json: $(SRC) Makefile
	$(file >$@,[)
	$(foreach source,$(SRC),$(file >>$@,  {"directory": "$(CURDIR)", "command": "$(EDITOR_COMMAND) -c $(source)", "file": "$(source)"}$(if $(filter $(lastword $(SRC)),$(source)),,$(comma))))
	$(file >>$@,])
	@echo Updated compile_commands.json


# -----------------------------------------------------------------------------
# 11. make clean
# -----------------------------------------------------------------------------
# Removes both executables and the whole build/ folder (all object files).
# Afterwards the next build compiles everything from scratch.

clean:
ifneq ($(MSYS2),)
	C:/msys64/usr/bin/rm.exe -f "output/TurboGate" "output/TurboGate.exe"
	C:/msys64/usr/bin/rm.exe -rf output build
else ifeq ($(OS),Windows_NT)
	if exist "output\TurboGate" del /Q "output\TurboGate"
	if exist "output\TurboGate.exe" del /Q "output\TurboGate.exe"
	if exist "output" rmdir /S /Q "output"
	if exist "build" rmdir /S /Q "build"
else
	rm -f $(LINUX_OUTPUT) $(WINDOWS_OUTPUT)
	rm -rf output
	rm -rf build
endif


# -----------------------------------------------------------------------------
# 12. Header dependencies
# -----------------------------------------------------------------------------
# Load the .d files written by the compiler (the leading "-" means: do not
# complain if they do not exist yet, e.g. on the very first build).

-include $(LINUX_DEPENDENCIES) $(WINDOWS_DEPENDENCIES)

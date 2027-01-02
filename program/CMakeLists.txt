# The `gazpacho` program (stream S11): the executor around the core's node and
# runner, and the adapters that connect its actions to the ports. See
# docs/notes/program.md. POSIX only. Built against main's core only
# (contract-v2.md section 14: no probes).
#
# Two builds of the same sources:
#   gazpacho       release: the transport without test kinds, no --test-* hooks
#   gazpacho-test  test build: GZ_TEST_KINDS in the transport (kind 32767 carries
#                  the placeholder's bytes until P4), and the --test-* hooks
# The release binary's symbols are checked (program_release_build, T12).

set(GZP_SOURCES options.c datadir.c store_journal.c store_unlock.c keys.c net.c pchain.c notify.c executor.c exitport.c rsigner.c api_recover.c api_close.c testping.c
                pfile.c bunset.c lwatch.c view.c api.c api_lobby.c api_calls.c activity.c factories.c wport.c sweep.c faults.c idlelock.c csrc.c api_chain.c spendver.c
                chan_port.c   # the production channel port (SL2-B9 B9-4), release and test builds
                disc.c        # discovery's glue (disc.h), both roles
                disc_coins.c  # discovery's coin desk (disc_coins.h): its chain view, memory only
                diag.c diag_types.c diag_exec.c diag_prog.c diag_file.c diag_wallet.c diag_net.c diag_chain.c secrets_test.c diag_cli.c diag_export.c diag_rules.c)

# The commit the program is built from, for the export manifest (12.3). The script is not named build*:
# the mutation runners copy the tree without build* (their build folders).
add_custom_target(gzp_build_commit
  COMMAND ${CMAKE_COMMAND} -DSRC=${CMAKE_SOURCE_DIR} -DOUT=${CMAKE_CURRENT_BINARY_DIR}/gzp_build_commit.h
          -P ${CMAKE_CURRENT_SOURCE_DIR}/gzp_commit.cmake
  BYPRODUCTS ${CMAKE_CURRENT_BINARY_DIR}/gzp_build_commit.h
  COMMENT "" VERBATIM)

set(GZP_VARIANTS release test off28 solo)
if(GZ_DIAG_COMPILED_OUT_VARIANT)
  list(APPEND GZP_VARIANTS diagout)
endif()
foreach(variant ${GZP_VARIANTS})
  if(variant STREQUAL "release")
    set(lib gazpacho_program)
    set(net gazpacho_net)
    set(node gazpacho_node)
  elseif(variant STREQUAL "off28")
    # The test build with the node's rule 28 off (row 234): its test only.
    set(lib gazpacho_program_test_off28)
    set(net gazpacho_net_testkinds)
    set(node gazpacho_node_test_off28)
  elseif(variant STREQUAL "solo")
    # The test build of the solo tree (docs/design-2026-12/SOLO-SWITCHES.md 7, step 7; D-switch1-3 (b), the owner's
    # answer of 2027-01-01): the same sources over the test builds' node of the solo tree and the test builds' own
    # copies of the libraries that hold its locks (top-level CMakeLists.txt, "The solo tree's switch"). Its program,
    # gazpacho-test-solo, is the one program that opens a solo factory; gazpacho and gazpacho-test link the
    # libraries people install and refuse one at every lock (tests/exit/check_solo_unreachable.py).
    set(lib gazpacho_program_test_solo)
    set(net gazpacho_net_testkinds)
    set(node gazpacho_node_test_solo)
  elseif(variant STREQUAL "diagout")
    # The test build with every trace hook compiled out (GZP_DIAG_OUT,
    # diag.h): DG-T6a's reference, the same sources and node as the test build.
    set(lib gazpacho_program_test_diagout)
    set(net gazpacho_net_testkinds)
    set(node gazpacho_node_test)
  else()
    set(lib gazpacho_program_test)
    set(net gazpacho_net_testkinds)
    set(node gazpacho_node_test)
  endif()
  if(variant STREQUAL "release")
    set(sc gazpacho_storage_crypto)
    add_library(${lib} STATIC ${GZP_SOURCES})
  else()
    # The journal stand-in stays for the tests that read its files
    # (--test-standin-store); the release program has only the real store.
    # The test build links the storage library's test entry point (the
    # parameter floor of --test-kdf-floor); the release build never does.
    set(sc gazpacho_storage_crypto_test)
    # The stand-ins of the test build's channel command (CHP_CMD_OPEN) over the
    # production port: K, the payout script and the stand-in hold (MT-54),
    # until the opening runs inside the creation round (SL2-B9 B9-5).
    add_library(${lib} STATIC ${GZP_SOURCES} journal_standin.c store_powercut.c keys_standin.c chan_signer.c test_work.c runclock.c)
    target_link_libraries(${lib} PUBLIC gazpacho_signer_pick gazpacho_signer_test_hold)
  endif()
  target_include_directories(${lib} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
  target_include_directories(${lib} PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
  add_dependencies(${lib} gzp_build_commit)
  target_link_libraries(${lib} PUBLIC gazpacho_discovery)
  target_link_libraries(${lib} PUBLIC ${node} ${net} gazpacho_wallet_keys gazpacho_chain gazpacho_journal ${sc} gazpacho_api gazpacho_tree_import gazpacho_wallet_tx gazpacho_funding_pick gazpacho_signer_pick OpenSSL::Crypto)
  if(variant STREQUAL "solo")
    gz_solo_copies(${lib})
  endif()
  target_compile_options(${lib} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  if(NOT variant STREQUAL "release")
    target_compile_definitions(${lib} PUBLIC GZP_TEST_BUILD=1)
  endif()
  if(variant STREQUAL "diagout")
    target_compile_definitions(${lib} PUBLIC GZP_DIAG_OUT=1)
  endif()
  # Discovery's signature hook (disc.h): the test program only, never the
  # release program, until the signer has a purpose for listings (D-disc1-1).
  if(variant STREQUAL "test" OR variant STREQUAL "solo")
    target_compile_definitions(${lib} PRIVATE GZP_DISC_SIG_INPUT=1)
  endif()
  if(GZ_DIAG_DEFAULT_ON)
    target_compile_definitions(${lib} PRIVATE GZ_DIAG_DEFAULT_ON=1)
  else()
    target_compile_definitions(${lib} PRIVATE GZ_DIAG_DEFAULT_ON=0)
  endif()
  # The chain servers are reached over HTTPS through libcurl. Without it (the
  # MemorySanitizer job builds without curl) the program still builds and
  # runs with --no-chain only.
  if(TARGET gazpacho_chain_curl)
    target_link_libraries(${lib} PUBLIC gazpacho_chain_curl gazpacho_chain_source)
    target_compile_definitions(${lib} PUBLIC GZP_HAVE_CURL=1)
  endif()
endforeach()

# The bundle and the locked watcher for a solo tree's factory (solo-4 part 2b): bunset.c and lwatch.c over the exit
# tests' pretend chain. The test build's program pays the member; the release program's refuses the entry and carries it.
foreach(b test release)
  set(_lib gazpacho_program)
  if(b STREQUAL "test")
    set(_lib gazpacho_program_test)
  endif()
  add_executable(test_solo_locked_${b} ${CMAKE_SOURCE_DIR}/tests/program/test_solo_locked.c
                 ${CMAKE_SOURCE_DIR}/tests/program/lwatch_probe.c)   # lwatch.c: included by the probe
  target_link_libraries(test_solo_locked_${b} PRIVATE ${_lib})
  target_compile_options(test_solo_locked_${b} PRIVATE ${GZ_NEW_CODE_WARNINGS})
  add_test(NAME program_solo_locked_${b} COMMAND test_solo_locked_${b} ${CMAKE_CURRENT_BINARY_DIR})
endforeach()

# Discovery in the program and its coin desk (program/disc.c, disc_coins.c; review of #404): disc.c over
# stand-ins for the transport, the chain adapter and the clock. Its mutants: tools/mutate-discovery.py.
add_executable(test_disc_program ${CMAKE_SOURCE_DIR}/tests/discovery/test_disc_program.c disc_coins.c)   # disc.c: included by the test
target_link_libraries(test_disc_program PRIVATE gazpacho_program_test)
target_compile_options(test_disc_program PRIVATE ${GZ_NEW_CODE_WARNINGS})
add_test(NAME disc_program COMMAND test_disc_program)
if(GZ_MEMCHECK)
  add_test(NAME valgrind_disc_program COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_disc_program>)
endif()

add_executable(gazpacho main.c)
target_link_libraries(gazpacho PRIVATE gazpacho_program)
target_compile_options(gazpacho PRIVATE ${GZ_NEW_CODE_WARNINGS})

add_executable(gazpacho-test main.c)
target_link_libraries(gazpacho-test PRIVATE gazpacho_program_test)
target_compile_options(gazpacho-test PRIVATE ${GZ_NEW_CODE_WARNINGS})

add_executable(gazpacho-test-solo main.c)
target_link_libraries(gazpacho-test-solo PRIVATE gazpacho_program_test_solo)
target_compile_options(gazpacho-test-solo PRIVATE ${GZ_NEW_CODE_WARNINGS})
gz_solo_copies(gazpacho-test-solo)

add_executable(gazpacho-test-off28 main.c)
target_link_libraries(gazpacho-test-off28 PRIVATE gazpacho_program_test_off28)
target_compile_options(gazpacho-test-off28 PRIVATE ${GZ_NEW_CODE_WARNINGS})

if(GZ_DIAG_COMPILED_OUT_VARIANT)
  add_executable(gazpacho-test-diagout main.c)
  target_link_libraries(gazpacho-test-diagout PRIVATE gazpacho_program_test_diagout)
  target_compile_options(gazpacho-test-diagout PRIVATE ${GZ_NEW_CODE_WARNINGS})
endif()

# DG-T6a's deterministic guard (test_work.h): the two executables it compares
# count, per thread, the log and format calls, hashes, heap allocations and
# system calls their own code makes, through link-time wrappers
# (tests/program/test_wrap.c), the same in both. Test executables only.
set(GZP_WRAPPED vprintf vfprintf vsnprintf putchar puts fputc fputs fwrite fflush __vprintf_chk __vfprintf_chk
    __vsnprintf_chk printf fprintf snprintf __printf_chk __fprintf_chk __snprintf_chk
    SHA256 EVP_Digest EVP_DigestInit_ex EVP_DigestUpdate EVP_DigestFinal_ex HMAC PKCS5_PBKDF2_HMAC
    EVP_CipherInit_ex EVP_CipherUpdate EVP_CipherFinal_ex RAND_bytes
    malloc calloc realloc aligned_alloc posix_memalign strdup mmap
    read write pread pwrite __read_chk __pread_chk __poll_chk poll recv send sendto connect accept4 socket close
    fsync fdatasync fstat stat lstat lseek ftruncate rename unlink mkdir access fopen fclose fread opendir readdir
    getrandom nanosleep usleep open
    sigaction signal __sysv_signal) # handlers through trampolines: their work is not the interrupted hook's
set(GZP_WRAP_FLAGS "")
foreach(w ${GZP_WRAPPED})
  list(APPEND GZP_WRAP_FLAGS "-Wl,--wrap=${w}")
endforeach()
foreach(exe gazpacho-test gazpacho-test-diagout)
  if(TARGET ${exe})
    target_sources(${exe} PRIVATE ${CMAKE_SOURCE_DIR}/tests/program/test_wrap.c)
    target_link_options(${exe} PRIVATE ${GZP_WRAP_FLAGS})
  endif()
endforeach()

# DG-T6a's catch table (never in CI): a CPU loop in the OFF path of the step
# hook, set at run time by GZP_INJECT=PERIOD:ITERS (test_work.c).
option(GZ_DIAG_OFF_COST_INJECT "DG-T6a's deliberate OFF cost, for its catch table" OFF)
if(GZ_DIAG_OFF_COST_INJECT)
  target_compile_definitions(gazpacho_program_test PUBLIC GZP_TEST_INJECT)
endif()

# DG-T6a's code placement variants, for its wall-clock report (nightly; not a
# merge gate since D-chat-38: diag_off_cost.py --timing=report): the two
# executables it compares, each again three times with all code after main.c
# moved by 1040, 2080 and 3120 bytes (layout_pad.c.in: a quarter page apart,
# and 16, 32 and 48 bytes into a cache line). Where code sits moves a step's
# time by a few per cent with no change to the code, and the two builds share
# every library but the program's own, so what a round compares is the shared
# code at two offsets. The report pairs the placements in eight ways, OFF's
# pad against compiled out's: (0,0) (1,0) (2,0) (3,0) (1,1) (0,1) (0,2) (0,3),
# so the offset between the two builds' shared code takes seven values (+-1040,
# +-2080, +-3120 and 0, twice) and the larger pad falls on each build in three
# pairings of eight: an effect that tracks the pad's size cancels instead of
# landing on one side (rev416a M2). Every process logs where its shared code
# sits (diag-layout), and the test checks the rotation. The report draws one
# of the eight pairs a round, each pair once in every eight rounds, in an
# order drawn from a seed it prints (D-offcost-21 merged with D-offreg-8:
# D-offm1-5).
set(GZP_LAYOUT_TEST "")
set(GZP_LAYOUT_DIAGOUT "")
if(GZ_DIAG_COMPILED_OUT_VARIANT)
  set(GZP_LAYOUT_EXE_TEST0 $<TARGET_FILE:gazpacho-test>)
  set(GZP_LAYOUT_EXE_DIAGOUT0 $<TARGET_FILE:gazpacho-test-diagout>)
  foreach(i 1 2 3)
    math(EXPR GZP_PAD "${i} * 1040")
    configure_file(layout_pad.c.in ${CMAKE_CURRENT_BINARY_DIR}/layout_pad_${i}.c @ONLY)
    foreach(base gazpacho-test gazpacho-test-diagout)
      if(base STREQUAL "gazpacho-test")
        set(lib gazpacho_program_test)
      else()
        set(lib gazpacho_program_test_diagout)
      endif()
      add_executable(${base}-layout${i} main.c ${CMAKE_CURRENT_BINARY_DIR}/layout_pad_${i}.c
                     ${CMAKE_SOURCE_DIR}/tests/program/test_wrap.c)
      target_link_libraries(${base}-layout${i} PRIVATE ${lib})
      target_compile_options(${base}-layout${i} PRIVATE ${GZ_NEW_CODE_WARNINGS})
      target_link_options(${base}-layout${i} PRIVATE ${GZP_WRAP_FLAGS})
    endforeach()
    set(GZP_LAYOUT_EXE_TEST${i} $<TARGET_FILE:gazpacho-test-layout${i}>)
    set(GZP_LAYOUT_EXE_DIAGOUT${i} $<TARGET_FILE:gazpacho-test-diagout-layout${i}>)
  endforeach()
  set(GZP_PAIRS "0:0" "1:0" "2:0" "3:0" "1:1" "0:1" "0:2" "0:3")
  set(sep "")
  foreach(pair ${GZP_PAIRS})
    string(REPLACE ":" ";" pq ${pair})
    list(GET pq 0 po)
    list(GET pq 1 pd)
    string(APPEND GZP_LAYOUT_TEST "${sep}${GZP_LAYOUT_EXE_TEST${po}}")
    string(APPEND GZP_LAYOUT_DIAGOUT "${sep}${GZP_LAYOUT_EXE_DIAGOUT${pd}}")
    set(sep ",")
  endforeach()
  # The placement check's negative test pairs the OFF build with itself at the same pads.
  set(GZP_LAYOUT_SAME "")
  set(sep "")
  foreach(i 0 1 2 3 0 1 2 3)
    string(APPEND GZP_LAYOUT_SAME "${sep}${GZP_LAYOUT_EXE_TEST${i}}")
    set(sep ",")
  endforeach()
endif()

# DG-T6a's deterministic guard, its negative test (ENGINEERING-CHECKLIST 6):
# wrong hooks in the test itself, each doing one kind of counted work with
# the mode off, are counted in the test build and never run compiled out.
gz_add_test(program_off_work ${CMAKE_SOURCE_DIR}/tests/program/test_off_work.c gazpacho_program_test)
set(GZP_OFF_WORK_TESTS program_off_work)
if(GZ_DIAG_COMPILED_OUT_VARIANT)
  gz_add_test(program_off_work_diagout ${CMAKE_SOURCE_DIR}/tests/program/test_off_work.c
              gazpacho_program_test_diagout)
  list(APPEND GZP_OFF_WORK_TESTS program_off_work_diagout)
endif()
# The reviewer's case (review of PR 407): a log call and a system call placed
# in the inline step hook gzpd_step_end are counted and named; nothing
# compiled out.
gz_add_test(program_off_work_step ${CMAKE_SOURCE_DIR}/tests/program/test_off_work_step.c gazpacho_program_test)
list(APPEND GZP_OFF_WORK_TESTS program_off_work_step)
if(GZ_DIAG_COMPILED_OUT_VARIANT)
  gz_add_test(program_off_work_step_diagout ${CMAKE_SOURCE_DIR}/tests/program/test_off_work_step.c
              gazpacho_program_test_diagout)
  list(APPEND GZP_OFF_WORK_TESTS program_off_work_step_diagout)
endif()
foreach(t ${GZP_OFF_WORK_TESTS})
  target_sources(test_${t} PRIVATE ${CMAKE_SOURCE_DIR}/tests/program/test_wrap.c)
  target_link_options(test_${t} PRIVATE ${GZP_WRAP_FLAGS})
endforeach()

# DG-T6a's merge gate (tests/program/diag_off_icount.py): the instructions an
# event takes with the mode off, counted (callgrind) in one deterministic
# single-process run of the ping workload (test_off_icount.c), the test build
# against the build with every hook compiled out. Its controls, OFF side only:
# a loop in the step hook's OFF path (cost), a helper called before its test
# of the mode (helper, on one step in 64), a loop at gzd_begin's entry
# (begin, a link-time wrapper), the hooks around the step's per-hook ceilings
# (submit: the driver linked with its own copy of diag_exec.c, where
# gzpd_submit_begin clears passed[] with the mode off again; the archive's
# diag_exec.o is then never pulled in), and the same OFF driver with 1040
# bytes of code linked before the rest (pad: must count exactly the same). The journal append is counted on
# the journal tests' file system in memory (gazpacho_journal_testfs).
if(GZ_DIAG_COMPILED_OUT_VARIANT)
  set(GZP_ICOUNT_SRC ${CMAKE_SOURCE_DIR}/tests/program/test_off_icount.c)
  set(GZP_PAD 1040)
  configure_file(layout_pad.c.in ${CMAKE_CURRENT_BINARY_DIR}/layout_pad_icount.c @ONLY)
  add_executable(test_program_off_icount ${GZP_ICOUNT_SRC})
  target_link_libraries(test_program_off_icount PRIVATE gazpacho_program_test)
  add_executable(test_program_off_icount_diagout ${GZP_ICOUNT_SRC})
  target_link_libraries(test_program_off_icount_diagout PRIVATE gazpacho_program_test_diagout)
  add_executable(test_program_off_icount_pad ${CMAKE_CURRENT_BINARY_DIR}/layout_pad_icount.c ${GZP_ICOUNT_SRC})
  target_link_libraries(test_program_off_icount_pad PRIVATE gazpacho_program_test)
  foreach(c cost helper begin)
    add_executable(test_program_off_icount_${c} ${GZP_ICOUNT_SRC})
    target_link_libraries(test_program_off_icount_${c} PRIVATE gazpacho_program_test)
  endforeach()
  target_compile_definitions(test_program_off_icount_cost PRIVATE OFFICOUNT_PLANT_COST=1)
  target_compile_definitions(test_program_off_icount_helper PRIVATE OFFICOUNT_PLANT_HELPER=1)
  target_compile_definitions(test_program_off_icount_begin PRIVATE OFFICOUNT_PLANT_BEGIN=1)
  target_link_options(test_program_off_icount_begin PRIVATE -Wl,--wrap=gzd_begin)
  add_executable(test_program_off_icount_submit ${GZP_ICOUNT_SRC} ${CMAKE_SOURCE_DIR}/tests/program/off_icount_submit.c)
  target_link_libraries(test_program_off_icount_submit PRIVATE gazpacho_program_test)
  foreach(t off_icount off_icount_diagout off_icount_pad off_icount_cost off_icount_helper off_icount_begin
          off_icount_submit)
    target_compile_options(test_program_${t} PRIVATE ${GZ_NEW_CODE_WARNINGS})
    target_link_libraries(test_program_${t} PRIVATE gazpacho_journal_testfs)
    target_include_directories(test_program_${t} PRIVATE ${CMAKE_SOURCE_DIR}/tests/journal)
  endforeach()
endif()

# DG-T6a's OFF-path check (tests/program/diag_hooks.py offpath): the hook
# sources compiled with the mode OFF a constant (GZP_DIAG_OFFPATH, diag.h) and
# a probe that makes each inline hook a function of its own, as objects that
# are never linked; what is left of each hook is its OFF path. At -O2 whatever
# the build type, with no sanitizer, coverage or stack-protector code and the
# frame pointer omitted (the sanitizer builds keep it, and with it gcc lays a
# loop out with more back edges), so what is read is the code a release build
# runs, in every CI job alike. No jump tables: a switch becomes compares the
# check can follow (never cheaper than the table a release build has).
set(GZP_OFFPATH_FLAGS -O2 -fno-sanitize=all -fno-stack-protector -fno-profile-arcs -fno-test-coverage
    -U_FORTIFY_SOURCE -fcf-protection=none -fomit-frame-pointer -fno-jump-tables -g0 -w)
set(GZP_OFFPATH_DEPS gazpacho_node gazpacho_net gazpacho_wallet_keys gazpacho_chain gazpacho_journal
    gazpacho_storage_crypto gazpacho_api gazpacho_tree_import gazpacho_wallet_tx gazpacho_funding gazpacho_signer
    OpenSSL::Crypto)
if(TARGET gazpacho_chain_curl)
  list(APPEND GZP_OFFPATH_DEPS gazpacho_chain_curl)
endif()
set(GZP_OFFPATH_SOURCES diag_exec.c diag_wallet.c diag_chain.c diag_net.c diag_file.c diag_prog.c diag.c)
# gzp_offpath_lib(NAME DEFINITIONS SOURCES...): one set of the check's objects.
function(gzp_offpath_lib name defs)
  add_library(${name} OBJECT ${ARGN})
  target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}
                             ${CMAKE_SOURCE_DIR}/tests/program)
  target_link_libraries(${name} PRIVATE ${GZP_OFFPATH_DEPS})
  add_dependencies(${name} gzp_build_commit)
  target_compile_definitions(${name} PRIVATE ${defs} GZ_DIAG_DEFAULT_ON=1)
  target_compile_options(${name} PRIVATE ${GZP_OFFPATH_FLAGS})
endfunction()
# The model: the mode OFF a constant, every inline hook a function of its own.
gzp_offpath_lib(gazpacho_offpath GZP_DIAG_OFFPATH=1 ${GZP_OFFPATH_SOURCES}
                ${CMAKE_SOURCE_DIR}/tests/program/offpath_probe.c)
# The real mode check: diag.c's gzd_begin and diag.h's gzd_on as every build
# compiles them (the model replaces both), read by the check whole.
gzp_offpath_lib(gazpacho_offpath_real "" diag.c ${CMAKE_SOURCE_DIR}/tests/program/offpath_probe_real.c)
# The reference: the same sources compiled out (GZP_DIAG_OUT), for the hooks
# that run in both builds (GZD_HOOK_SCOPE): what OFF adds is measured.
gzp_offpath_lib(gazpacho_offpath_out GZP_DIAG_OUT=1 ${GZP_OFFPATH_SOURCES}
                ${CMAKE_SOURCE_DIR}/tests/program/offpath_probe.c)
# Its negative test: the probe again with work placed in gzpd_step_end (the
# reviewer's CPU loop on one step in 64; straight-line work on every step; a
# clock read on every step; a call to an unlisted function; a loop in an
# out-of-line helper), and the real mode check with work planted in it (the
# reviewers' loop in gzd_begin, a system call in gzd_begin, a loop in gzd_on;
# offpath_plant.cmake, from copies of the real sources).
foreach(neg loop line clock call helper)
  gzp_offpath_lib(gazpacho_offpath_${neg} GZP_DIAG_OFFPATH=1 ${CMAKE_SOURCE_DIR}/tests/program/offpath_probe_${neg}.c)
endforeach()
foreach(plant begin_loop begin_syscall on_loop)
  set(dir ${CMAKE_CURRENT_BINARY_DIR}/offpath_plant/${plant})
  if(plant STREQUAL "on_loop")
    set(in ${CMAKE_CURRENT_SOURCE_DIR}/diag.h)
    set(planted ${dir}/diag.h)
    set(srcs diag.c ${CMAKE_SOURCE_DIR}/tests/program/offpath_probe_real.c)
  else()
    set(in ${CMAKE_CURRENT_SOURCE_DIR}/diag.c)
    set(planted ${dir}/diag.c)
    set(srcs ${planted} ${CMAKE_SOURCE_DIR}/tests/program/offpath_probe_real.c)
  endif()
  add_custom_command(OUTPUT ${planted}
    COMMAND ${CMAKE_COMMAND} -DIN=${in} -DOUT=${planted} -DWHAT=${plant}
            -P ${CMAKE_SOURCE_DIR}/tests/program/offpath_plant.cmake
    DEPENDS ${in} ${CMAKE_SOURCE_DIR}/tests/program/offpath_plant.cmake VERBATIM)
  gzp_offpath_lib(gazpacho_offpath_${plant} "" ${srcs})
  target_include_directories(gazpacho_offpath_${plant} BEFORE PRIVATE ${dir})
  if(plant STREQUAL "on_loop")
    target_sources(gazpacho_offpath_${plant} PRIVATE ${planted})
    set_source_files_properties(${planted} PROPERTIES HEADER_FILE_ONLY TRUE)
  endif()
endforeach()
# main.c's own calls into the hook surface (the symbol table's boundary).
add_library(gazpacho_main_obj OBJECT main.c)
target_link_libraries(gazpacho_main_obj PRIVATE gazpacho_program_test)

# DG-T6a's measurements mean nothing under a sanitizer: the instruction count
# (the merge gate, diag_off_icount.py --count) would count the sanitizer's
# instrumentation, and the wall-clock report (nightly) its time. Both are
# skipped there, decided by the build's own flags, never by the environment;
# everywhere else the count is required (and needs valgrind), and the guard
# and the placement check run (diag_off_cost.py --timing=skip:nightly), the
# wall clock in the nightly report only (--timing=report).
if(GZ_SANITIZE OR CMAKE_C_FLAGS MATCHES "-fsanitize")
  set(GZP_OFF_COST_TIMING "skip:sanitizer")
  set(GZP_OFF_ICOUNT "skip:sanitizer")
  foreach(lib gazpacho_program_test gazpacho_program_test_diagout)
    if(TARGET ${lib})
      target_compile_definitions(${lib} PRIVATE GZP_TEST_SANITIZED=1)
    endif()
  endforeach()
else()
  set(GZP_OFF_COST_TIMING "skip:nightly")
  set(GZP_OFF_ICOUNT "required")
endif()

# A BOLT 8 client that completes the handshake and then never sends init
# (T6). Uses conn.h, which the program itself never does.
add_executable(gzp_silent_peer ${CMAKE_SOURCE_DIR}/tests/program/silent_peer.c)
target_link_libraries(gzp_silent_peer PRIVATE gazpacho_net)
target_compile_options(gzp_silent_peer PRIVATE ${GZ_NEW_CODE_WARNINGS})

# The trace's mapping of the core's enumerations: every switch lists every
# value, so a new event, action, chain kind or status fails the build until
# it is mapped (spec/diagnostics.md 6.4, DG-R13).
set_source_files_properties(diag.c diag_types.c diag_exec.c diag_prog.c diag_file.c diag_wallet.c diag_net.c diag_chain.c
                            diag_cli.c diag_export.c PROPERTIES COMPILE_OPTIONS "-Wswitch-enum;-Werror=switch-enum")

# --- tests ---------------------------------------------------------------------
# The diagnostic trace's writer and reader (spec/diagnostics.md DG-1): crash
# safety, never blocking, writer failure, held entries, forged segments,
# rotation, the build default.
gz_add_test(program_diag ${CMAKE_SOURCE_DIR}/tests/program/test_diag.c gazpacho_program_test)
gz_add_test(program_net_close ${CMAKE_SOURCE_DIR}/tests/program/test_net_close.c gazpacho_program_test)
gz_add_test(program_diag_wallet ${CMAKE_SOURCE_DIR}/tests/program/test_diag_wallet.c gazpacho_program_test)
gz_add_test(program_diag_chain_early ${CMAKE_SOURCE_DIR}/tests/program/test_diag_chain_early.c gazpacho_program_test)
gz_add_test(program_diag_vsize ${CMAKE_SOURCE_DIR}/tests/program/test_diag_vsize.c gazpacho_program_test)
gz_add_test(program_diag_tree ${CMAKE_SOURCE_DIR}/tests/program/test_diag_tree.c gazpacho_program_test)
# The hooks around a step with the mode turned off and on in one run (D-offm1-1): what they no longer
# clear with the mode off is never read stale; the held actions are released in order.
gz_add_test(program_diag_offon ${CMAKE_SOURCE_DIR}/tests/program/test_diag_offon.c gazpacho_program_test)
gz_add_test(program_diag_export ${CMAKE_SOURCE_DIR}/tests/program/test_diag_export.c gazpacho_program_test)
# DG-T11: every CI run prints the build default.
add_executable(diag_default_report ${CMAKE_SOURCE_DIR}/tests/program/diag_default_report.c)
target_link_libraries(diag_default_report PRIVATE gazpacho_program)
add_test(NAME diag_default_report COMMAND diag_default_report)
gz_add_test(program_store ${CMAKE_SOURCE_DIR}/tests/program/test_store.c gazpacho_program_test)
gz_add_test(program_options ${CMAKE_SOURCE_DIR}/tests/program/test_options.c gazpacho_program_test)
gz_add_test(program_net ${CMAKE_SOURCE_DIR}/tests/program/test_net.c gazpacho_program_test)
# The chain worker and its guards on the real clock, beside servers that hold back, hang and lie (HH-30, HH-31): two
# minutes a scene, nearly all of it waiting for a guard's next look. Every scene starts the program's own worker
# against loopback servers over HTTP, so it needs the libcurl transport, as program_chain_stub does: a build without
# it (the clang, MemorySanitizer and valgrind jobs) compiles the file and registers no scene, since there the program
# refuses any chain server at its start and a scene could only fail, or pass by doing nothing. The gcc builds (OFF
# and ON) and the nightly sanitizer builds run all fourteen.
add_executable(test_program_chain_real ${CMAKE_SOURCE_DIR}/tests/program/test_chain_real.c)
target_link_libraries(test_program_chain_real PRIVATE gazpacho_program_test)
target_compile_options(test_program_chain_real PRIVATE ${GZ_NEW_CODE_WARNINGS})
if(TARGET gazpacho_chain_curl)
  add_test(NAME program_chain_real_tip COMMAND test_program_chain_real tip)
  add_test(NAME program_chain_real_bytes COMMAND test_program_chain_real bytes)
  add_test(NAME program_chain_real_hang COMMAND test_program_chain_real hang)
  add_test(NAME program_chain_real_decoy COMMAND test_program_chain_real decoy)
  add_test(NAME program_chain_real_early COMMAND test_program_chain_real early)
  add_test(NAME program_chain_real_two-slow COMMAND test_program_chain_real two-slow)
  add_test(NAME program_chain_real_edges COMMAND test_program_chain_real edges)
  add_test(NAME program_chain_real_backlog COMMAND test_program_chain_real backlog)
  add_test(NAME program_chain_real_rows COMMAND test_program_chain_real rows)
  # The last lane of the backlog at the real limits: 880 penalties sent again, a confirmed breach's 44 (pchain.h,
  # THE LAST LANE; spec/channel.md 10.3b rule 9; reviews e and f of #427).
  add_test(NAME program_chain_real_resends COMMAND test_program_chain_real resends)
  # A change of chain servers while the last lane is full (gzp_chain_swap; reviews g and h of #427, Medium).
  add_test(NAME program_chain_real_swap COMMAND test_program_chain_real swap)
  add_test(NAME program_chain_real_crowd1 COMMAND test_program_chain_real crowd1)
  add_test(NAME program_chain_real_crowd2 COMMAND test_program_chain_real crowd2)
  add_test(NAME program_chain_real_crowd3 COMMAND test_program_chain_real crowd3)
  set_tests_properties(program_chain_real_tip program_chain_real_bytes program_chain_real_hang program_chain_real_decoy
                       program_chain_real_early program_chain_real_two-slow program_chain_real_edges
                       program_chain_real_backlog program_chain_real_rows program_chain_real_resends program_chain_real_swap program_chain_real_crowd1
                       program_chain_real_crowd2 program_chain_real_crowd3 PROPERTIES TIMEOUT 400)
endif()
# One pace per chain server for all the program's clients (signet run 2's preparation).
gz_add_test(program_chain_pace ${CMAKE_SOURCE_DIR}/tests/program/test_chain_pace.c gazpacho_program_test)
# The funding engine's wallet port (wport.c): holds across a publish, change
# only once buried, can_plan as plan does (review of PR 80, N-1).
gz_add_test(program_wport ${CMAKE_SOURCE_DIR}/tests/program/test_wport.c gazpacho_program_test)
# The chain sources' settings store (csrc.h, D-chainwire-5).
gz_add_test(program_csrc ${CMAKE_SOURCE_DIR}/tests/program/test_csrc.c gazpacho_program_test)
# The verifier of a spend one chain source reports alone (spendver.h; fix round 3, D-chainwire-17, -18).
gz_add_test(program_spendver ${CMAKE_SOURCE_DIR}/tests/program/test_spendver.c gazpacho_program_test)
# The host's exit port over the real signer: nine factories live and ended in one run, every one held
# (an ended factory's tree given back; rev2nd181 M2).
gz_add_test(program_exitport ${CMAKE_SOURCE_DIR}/tests/program/test_exitport.c gazpacho_program_test)
# The channel port's node-key ECDH and its secret-scan record (8.3; rev211m M1).
gz_add_test(program_chan_port ${CMAKE_SOURCE_DIR}/tests/program/test_chan_port.c gazpacho_program_test)
target_link_libraries(test_program_chan_port PRIVATE gazpacho_signer_fake_node_keys)
# The round signer (S1-A A1a part 2, piece 3): a member's ready by the signer only; the signer made again at a
# new epoch or freeze, its slots registered at a lobby's first ready and dropped with the lobby.
gz_add_test(program_rsigner ${CMAKE_SOURCE_DIR}/tests/program/test_rsigner.c gazpacho_program_test)
# The round signer's key uses in the trace (signer.key, B7) and the secret scan (8.3), with the key port's count
# (DG-T1 (6), DG-T2): the same entries the key port made before S1-A A1a moved the creation round's keys.
gz_add_test(program_rsigner_diag ${CMAKE_SOURCE_DIR}/tests/program/test_rsigner_diag.c gazpacho_program_test)
# P8, the key port (docs/notes/keys.md 10): vectors, policy, the scoped table;
# BIP 32's rare cases forced and the wipes recorded (HMAC and gzw_wipe
# wrapped at link time); a randomized run of the interface; under valgrind;
# and the constant-time check (memcheck with the seed marked secret).
gz_add_test(program_keys ${CMAKE_SOURCE_DIR}/tests/program/test_keys.c gazpacho_program_test)
# G35 (B0-5): keys for one lobby only. One wallet in two lobbies shares no member key
# (key port and signer), a lobby's key signs only in its lobby, the same words give the
# same keys and a restore's epoch only new ones (docs/notes/lobby-keys-check.md).
gz_add_test(program_lobby_keys ${CMAKE_SOURCE_DIR}/tests/program/test_lobby_keys.c gazpacho_program_test)
target_link_libraries(test_program_lobby_keys PRIVATE gazpacho_signer_lobby_test_keys)
add_executable(test_program_keys_rare ${CMAKE_SOURCE_DIR}/tests/program/test_keys_rare.c)
target_link_libraries(test_program_keys_rare PRIVATE gazpacho_program_test)
target_link_options(test_program_keys_rare PRIVATE -Wl,--wrap=HMAC,--wrap=gzw_wipe)
add_test(NAME program_keys_rare COMMAND test_program_keys_rare)
add_executable(fuzz_keys ${CMAKE_SOURCE_DIR}/tests/program/fuzz_keys.c)
target_link_libraries(fuzz_keys PRIVATE gazpacho_program_test)
add_test(NAME program_keys_fuzz COMMAND fuzz_keys 20000)
if(GZ_MEMCHECK)
  add_test(NAME valgrind_program_keys COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:test_program_keys>)
  add_test(NAME valgrind_program_keys_fuzz COMMAND ${GZ_MEMCHECK} $<TARGET_FILE:fuzz_keys> 1500)
  find_path(GZP_VALGRIND_INCLUDE valgrind/memcheck.h)
  if(GZP_VALGRIND_INCLUDE)
    # Its own build of the code under test (keys.c and the wallet's key code),
    # with line information whatever the build type, so that ct_keys.py
    # triages every report by function and line in every build (integration
    # B10: a Release build had no lines, and nothing could be triaged).
    add_executable(ct_keys ${CMAKE_SOURCE_DIR}/tests/program/ct_keys.c ${CMAKE_CURRENT_SOURCE_DIR}/keys.c
                   ${CMAKE_SOURCE_DIR}/wallet/src/address.c ${CMAKE_SOURCE_DIR}/tests/program/ct_bip32.c
                   ${CMAKE_SOURCE_DIR}/wallet/src/phrase.c ${CMAKE_SOURCE_DIR}/wallet/src/taproot.c)
    target_include_directories(ct_keys PRIVATE ${GZP_VALGRIND_INCLUDE} ${CMAKE_CURRENT_SOURCE_DIR}
                               ${CMAKE_SOURCE_DIR}/wallet/include ${CMAKE_SOURCE_DIR}/core/superscalar/src)
    target_compile_options(ct_keys PRIVATE -g)
    target_link_libraries(ct_keys PRIVATE gazpacho_superscalar secp256k1 OpenSSL::Crypto)
  endif()
endif()
gz_add_test(program_view ${CMAKE_SOURCE_DIR}/tests/program/test_view.c gazpacho_program_test)
gz_add_test(program_activity ${CMAKE_SOURCE_DIR}/tests/program/test_activity.c gazpacho_program_test)
# The factories (local-api.md 16.1): from the journal's records, the same after a rebuild, nothing secret
gz_add_test(program_factories ${CMAKE_SOURCE_DIR}/tests/program/test_factories.c gazpacho_program_test)
# The same where they reach the API: the status call's watching facts and GET /factories with its query, in
# the real program code, with no node (both reviews of #426)
gz_add_test(program_factories_api ${CMAKE_SOURCE_DIR}/tests/program/test_factories_api.c gazpacho_program_test)
# its allocator can be made to fail (the list with no memory, both reviews of #426)
# and its draw of randomness is counted (the index's salt comes through the program's own draw: diagnostics.md 6.3)
target_link_options(test_program_factories PRIVATE -Wl,--wrap=realloc -Wl,--wrap=calloc -Wl,--wrap=gzp_os_random)
# the node's answers are the test's (the watch duties by factory: the program's own code asks, the test answers)
target_link_options(test_program_factories_api PRIVATE -Wl,--wrap=gz_node_duties -Wl,--wrap=gz_node_funding_read
                    -Wl,--wrap=gz_node_lobby_id)
gz_add_test(program_leave_kind_a ${CMAKE_SOURCE_DIR}/tests/program/test_leave_kind_a.c gazpacho_program_test)
# OD-16 (b): the exit-cost display in the lobby's exit_cost object (local-api.md 14.1)
gz_add_test(program_exit_cost_json ${CMAKE_SOURCE_DIR}/tests/program/test_exit_cost_json.c gazpacho_program_test)
# Kind 0xffff (the signing engine's SEND bridge until P4.3) never reaches a
# program, and the lobby's bridge, deleted in P4.2, stays deleted
# (composite-node.md, tasks T-P42-1, T-P43-1).
add_test(NAME program_send_whole_unlinked
  COMMAND sh ${CMAKE_SOURCE_DIR}/tools/check-send-whole.sh ${CMAKE_SOURCE_DIR} $<TARGET_FILE:gazpacho>
          $<TARGET_FILE:gazpacho-test>)
add_test(NAME lobby_send_whole_gone
  COMMAND sh ${CMAKE_SOURCE_DIR}/tools/check-send-whole.sh ${CMAKE_SOURCE_DIR})

find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
  set(GZP_PY ${Python3_EXECUTABLE} -I)
  set(GZP_T ${CMAKE_SOURCE_DIR}/tests/program)
  # A host and two members as separate processes over the lobby transport on
  # loopback, through their real runners and the journal stand-in.
  # P5: the local API server in the program's loop, first run to lock through
  # the API, the event stream, and the release program without the stand-in.
  add_test(NAME program_api
    COMMAND ${GZP_PY} ${GZP_T}/api_program.py ${CMAKE_BINARY_DIR})
  # The API server under load: the network and the API in one poll set, and
  # clients that never read (review of PR 51).
  add_test(NAME program_api_limits
    COMMAND ${GZP_PY} ${GZP_T}/api_limits.py ${CMAKE_BINARY_DIR})
  # The idle lock (local-api.md 4.10, T-B0-5 items 1, 2, 3, 5): the timer,
  # use, the locked shape, the setting and its restart, the manual lock.
  add_test(NAME program_idle_lock
    COMMAND ${GZP_PY} ${GZP_T}/idle_lock.py ${CMAKE_BINARY_DIR})
  # The idle lock's holds (local-api.md 4.10 IL-4 to IL-6; B0-4, B0-13): it waits while a
  # signing round has partial signatures out (H1) and while a released payment is unsettled
  # (H3 a), and locks within the bound of the hold's end. No chain.
  add_test(NAME program_idle_lock_holds
    COMMAND ${GZP_PY} ${GZP_T}/idle_lock_holds.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/idle_lock_holds)
  set_tests_properties(program_idle_lock_holds PROPERTIES TIMEOUT 300)
  # Finding D-idlereg-1, red until fixed: a released payment that settles leaves its B10 entry in the
  # bundle, and the idle lock drops with it (IL-8, IL-5 step 4). Passes only on its EXPECTED-RED line;
  # it fails once the entry is removed. The fix removes the pass expression and asserts it in H3.
  add_test(NAME program_idle_lock_b10_settled
    COMMAND ${GZP_PY} ${GZP_T}/idle_lock_holds.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/idle_lock_b10 b10)
  set_tests_properties(program_idle_lock_b10_settled PROPERTIES TIMEOUT 300
                       PASS_REGULAR_EXPRESSION "EXPECTED-RED D-idlereg-1: ")
  add_test(NAME program_two_process
    COMMAND ${GZP_PY} ${GZP_T}/two_process.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/two_process)
  # The diagnostic trace on a multi-process run (spec/diagnostics.md DG-T1
  # and DG-T2 in part): every journal batch, carried action, held action and
  # step against the journal file; no key, passphrase or payload in it.
  add_test(NAME program_diag_trace
    COMMAND ${GZP_PY} ${GZP_T}/diag_trace.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/diag_trace)
  # The secret scan (spec/diagnostics.md 8.3, DG-T2) and the secrets flag's
  # guards (DG-T18): every secret a regtest host and member handled, in every
  # encoding and 8-byte window, in no trace, output or raw folder; both
  # planted controls found. Its channel leg (chan_port.c's secrets) always runs; its exit leg (the exit
  # signer's draws) runs with GZ_BITCOIN_BIN, as the nightly regtest job gives it.
  add_test(NAME program_diag_secrets
    COMMAND ${GZP_PY} ${GZP_T}/diag_secrets.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/diag_secrets)
  set_tests_properties(program_diag_secrets PROPERTIES TIMEOUT 1200)
  # DG-T6b's trend recorder (spec/diagnostics.md 10.4): the ping workload's
  # per-step overhead, sync time and ns per entry with the mode on; it passes
  # whenever it measures (no figure is pass or fail). Slow. The end-to-end
  # report runs nightly in deep-checks.yml (diag_overhead.py --e2e).
  add_test(NAME program_diag_overhead
    COMMAND ${GZP_PY} ${GZP_T}/diag_overhead.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/diag_overhead)
  set_tests_properties(program_diag_overhead PROPERTIES TIMEOUT 1800 LABELS "slow")
  # DG-T6a, OFF COSTS NOTHING (spec/diagnostics.md 10.4 rule 1; owner, 2026-12-20; D-chat-38). The
  # merge gate is deterministic: the instructions of the engine step with the mode OFF against the
  # trace compiled out, counted exactly (callgrind) in one single-process run of the ping workload,
  # at most 1 % more, and nothing new run (program_diag_off_icount), with its controls; the guard
  # over every hook and the placement check (program_diag_off_cost, the wall clock skipped); and the
  # machine-code check (program_diag_offpath, below). The wall clock runs nightly as a report
  # (program_diag_off_cost_wallclock, labels slow and nightly: deep-checks.yml).
  if(GZ_DIAG_COMPILED_OUT_VARIANT)
    # The compiler keys the per-hook ceilings (D-offm1-2); the sources give the L1 check (D-offm1-3).
    set(GZP_ICOUNT_ARGS --count=${GZP_OFF_ICOUNT} --compiler=${CMAKE_C_COMPILER_ID}-${CMAKE_C_COMPILER_VERSION})
    if(GZ_VALGRIND)
      list(APPEND GZP_ICOUNT_ARGS --valgrind=${GZ_VALGRIND})
    endif()
    set(GZP_ICOUNT_EXES $<TARGET_FILE:test_program_off_icount> $<TARGET_FILE:test_program_off_icount_diagout>)
    add_test(NAME program_diag_off_icount
      COMMAND ${GZP_PY} ${GZP_T}/diag_off_icount.py ${GZP_ICOUNT_ARGS} --source=${CMAKE_SOURCE_DIR}
              ${GZP_ICOUNT_EXES} ${CMAKE_CURRENT_BINARY_DIR}/diag_off_icount)
    set_tests_properties(program_diag_off_icount PROPERTIES TIMEOUT 300)
    # Its rules on their own (the 1 % exactly, nothing new, the parser), in every build.
    add_test(NAME program_diag_off_icount_selftest COMMAND ${GZP_PY} ${GZP_T}/diag_off_icount.py --selftest)
    if(GZP_OFF_ICOUNT STREQUAL "required")
      # Its controls (ENGINEERING-CHECKLIST 6), each failing the gate for its own reason and no other
      # (cost, helper, submit); and two that must count exactly the same as the OFF build: a change of
      # code placement alone (pad), and a loop at gzd_begin's entry, which no counted hook reaches with
      # the mode off (begin, D-offm1-1).
      set(GZP_ICOUNT_OTHER "FAIL the same workload;: the counted run of;FAIL exact;the callgrind output read")
      foreach(c cost helper submit begin pad)
        add_test(NAME program_diag_off_icount_control_${c}
          COMMAND ${GZP_PY} ${GZP_T}/diag_off_icount.py ${GZP_ICOUNT_ARGS} --control=${c}
                  --control-exe=$<TARGET_FILE:test_program_off_icount_${c}> ${GZP_ICOUNT_EXES}
                  ${CMAKE_CURRENT_BINARY_DIR}/diag_off_icount_${c})
        set_tests_properties(program_diag_off_icount_control_${c} PROPERTIES TIMEOUT 300)
      endforeach()
      set_tests_properties(program_diag_off_icount_control_cost PROPERTIES
        PASS_REGULAR_EXPRESSION "FAIL instructions per step \\(B1\\), the control \\(cost\\) over compiled out: \\+[1-9]"
        FAIL_REGULAR_EXPRESSION "${GZP_ICOUNT_OTHER};FAIL nothing runs")
      set_tests_properties(program_diag_off_icount_control_helper PROPERTIES
        PASS_REGULAR_EXPRESSION "FAIL nothing runs in the control \\(helper\\)'s steps that compiled out's steps never run: off_icount_planted_helper"
        FAIL_REGULAR_EXPRESSION "${GZP_ICOUNT_OTHER};FAIL instructions per step;FAIL nothing runs in the control \\(helper\\)'s hooks around;FAIL nothing runs in the control \\(helper\\)'s journal append")
      # A memset of passed[] planted back in gzpd_submit_begin's OFF path: a function compiled out never
      # runs there, and over the submit group's ceiling.
      set_tests_properties(program_diag_off_icount_control_submit PROPERTIES
        PASS_REGULAR_EXPRESSION "FAIL nothing runs in the control \\(submit\\)'s hooks around the step that compiled out never runs there: [^\n]*off_icount_submit_clear.*FAIL the hooks around the step, group submit: the control \\(submit\\) over compiled out \\+[0-9.]+ instructions a unit"
        FAIL_REGULAR_EXPRESSION "${GZP_ICOUNT_OTHER};FAIL instructions per step;FAIL nothing runs in the control \\(submit\\)'s steps;FAIL nothing runs in the control \\(submit\\)'s journal append;FAIL instructions per journal append;FAIL the hooks around the step, group (carry|confirm|timer|other|summary|batch|append): ;no ceiling for this group;an unknown compiler")
      foreach(c begin pad)
        set_tests_properties(program_diag_off_icount_control_${c} PROPERTIES
          PASS_REGULAR_EXPRESSION "ok the OFF build [^\n]* counts exactly the same, function by function"
          FAIL_REGULAR_EXPRESSION "${GZP_ICOUNT_OTHER};FAIL the OFF build;FAIL the control's gzd_begin wrapper")
      endforeach()
    endif()
    # The guard over every hook (exact) and the placement check, on the eight placement pairs, the wall
    # clock skipped (nightly) or, under a sanitizer, meaningless.
    add_test(NAME program_diag_off_cost
      COMMAND ${GZP_PY} ${GZP_T}/diag_off_cost.py --timing=${GZP_OFF_COST_TIMING} ${GZP_LAYOUT_TEST}
              ${GZP_LAYOUT_DIAGOUT} ${CMAKE_CURRENT_BINARY_DIR}/diag_off_cost)
    set_tests_properties(program_diag_off_cost PROPERTIES TIMEOUT 300)
    # The wall clock, as a report (nightly, deep-checks.yml; never a merge gate): per placement pair and
    # quantity, the median excess and the spread across placements, written to diag_off_cost_report.json
    # and .md; it fails only on a gross effect (diag_off_cost.py: every placement's median above +5 % for
    # both step quantities).
    if(GZP_OFF_COST_TIMING STREQUAL "skip:nightly")
      add_test(NAME program_diag_off_cost_wallclock
        COMMAND ${GZP_PY} ${GZP_T}/diag_off_cost.py --timing=report ${GZP_LAYOUT_TEST} ${GZP_LAYOUT_DIAGOUT}
                ${CMAKE_CURRENT_BINARY_DIR}/diag_off_cost_wallclock)
      set_tests_properties(program_diag_off_cost_wallclock PROPERTIES TIMEOUT 1800 RUN_SERIAL TRUE
                           LABELS "slow;nightly")
    endif()
    # Its placement check's negative test (ENGINEERING-CHECKLIST 6): both lists the OFF build's
    # placements, so the two sides move together and the offset between them stays 0, as when both
    # builds took the same pads at every pairing; the test must report it (the guard's rounds only).
    add_test(NAME program_diag_off_cost_fixed_placement
      COMMAND ${GZP_PY} ${GZP_T}/diag_off_cost.py --timing=skip:negative-test ${GZP_LAYOUT_SAME} ${GZP_LAYOUT_SAME}
              ${CMAKE_CURRENT_BINARY_DIR}/diag_off_cost_fixed)
    set_tests_properties(program_diag_off_cost_fixed_placement PROPERTIES TIMEOUT 300
      PASS_REGULAR_EXPRESSION "FAIL the code placements rotate the offset between the two builds' shared code: 0, 0, 0, 0, 0, 0, 0, 0 bytes \\(in a page\\) at placements 0 to 7, 1 of them different")
    # Its decision rule on its own: the sign test's bound, the stated false-failure rate and the power,
    # by simulation; no program run (the nightly report's statistic).
    add_test(NAME program_diag_off_cost_stats COMMAND ${GZP_PY} ${GZP_T}/diag_off_cost_stats.py)
    set_tests_properties(program_diag_off_cost_stats PROPERTIES TIMEOUT 300)
  endif()
  # DG-T6a's hook surface (diag_hooks.py): enumerated from the symbol table,
  # the hook headers and the diagnostics sources; every hook opens the guard's
  # scope (coverage), the checker names each planted omission (selftest), and
  # each hook's OFF path is straight-line, calls only hooks and is a few
  # instructions (offpath). Under every build type and sanitizer.
  set(GZP_HOOK_ARGS ${CMAKE_CURRENT_SOURCE_DIR} $<TARGET_FILE:gazpacho_program_test> $<TARGET_OBJECTS:gazpacho_main_obj>
      --release $<TARGET_FILE:gazpacho_program>)
  add_test(NAME program_diag_hooks COMMAND ${GZP_PY} ${GZP_T}/diag_hooks.py coverage ${GZP_HOOK_ARGS})
  add_test(NAME program_diag_hooks_selftest COMMAND ${GZP_PY} ${GZP_T}/diag_hooks.py selftest ${GZP_HOOK_ARGS})
  set(GZP_SYMTAB ${CMAKE_CURRENT_SOURCE_DIR} $<TARGET_FILE:gazpacho_program_test> $<TARGET_OBJECTS:gazpacho_main_obj>)
  # The compiled-out program's symbol table: which hooks it runs (GZD_HOOK_SCOPE).
  if(GZ_DIAG_COMPILED_OUT_VARIANT)
    set(GZP_OUT_LIB $<TARGET_FILE:gazpacho_program_test_diagout>)
  else()
    set(GZP_OUT_LIB $<TARGET_FILE:gazpacho_program>)
  endif()
  set(GZP_OFFPATH_ARGS ${GZP_SYMTAB} --out-lib ${GZP_OUT_LIB} -- $<TARGET_OBJECTS:gazpacho_offpath>
      -- $<TARGET_OBJECTS:gazpacho_offpath_real> -- $<TARGET_OBJECTS:gazpacho_offpath_out>)
  add_test(NAME program_diag_offpath COMMAND ${GZP_PY} ${GZP_T}/diag_hooks.py offpath ${GZP_OFFPATH_ARGS})
  set(GZP_OFFPATH_NEG "")
  foreach(neg loop line clock call helper begin_loop begin_syscall on_loop)
    list(APPEND GZP_OFFPATH_NEG -- ${neg} $<TARGET_OBJECTS:gazpacho_offpath_${neg}>)
  endforeach()
  add_test(NAME program_diag_offpath_neg COMMAND ${GZP_PY} ${GZP_T}/diag_hooks.py offpath-neg ${GZP_OFFPATH_ARGS}
           ${GZP_OFFPATH_NEG})
  # T6: slow and silent clients hold only their own slots.
  add_test(NAME program_slow_peers
    COMMAND ${GZP_PY} ${GZP_T}/slow_peers.py $<TARGET_FILE:gazpacho-test> $<TARGET_FILE:gzp_silent_peer>
            ${CMAKE_CURRENT_BINARY_DIR}/slow_peers)
  # T8: the start counter keeps a restored journal from reusing an incarnation.
  add_test(NAME program_restore_counter
    COMMAND ${GZP_PY} ${GZP_T}/restore_counter.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/restore_counter)
  # T15: one network per folder; signet and testnet4 never meet; mainnet refused.
  add_test(NAME program_networks
    COMMAND ${GZP_PY} ${GZP_T}/networks.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/networks)
  # The run's clock (runclock.h): regtest only, never back, the lobby draft judged by it.
  add_test(NAME program_run_clock
    COMMAND ${GZP_PY} ${GZP_T}/run_clock.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/run_clock)
  # T12 (second half) and the release build: no seeded source, no test hooks,
  # kind 32767 never delivered.
  add_test(NAME program_release_build
    COMMAND ${GZP_PY} ${GZP_T}/release_build.py $<TARGET_FILE:gazpacho> $<TARGET_FILE:gazpacho-test>
            ${CMAKE_CURRENT_BINARY_DIR}/release_build $<TARGET_FILE:test_signer_vectors>
            $<TARGET_FILE:gazpacho-test-solo>)
  # Payments are opened in a test build alone (docs/notes/d2-open.md 10): the release program refuses in every layer.
  add_test(NAME program_release_payments
    COMMAND ${GZP_PY} ${GZP_T}/release_payments.py $<TARGET_FILE:gazpacho> $<TARGET_FILE:gazpacho-test>
            ${CMAKE_SOURCE_DIR} ${CMAKE_C_COMPILER} "$<TARGET_PROPERTY:gazpacho_node,INTERFACE_INCLUDE_DIRECTORIES>")
  set_tests_properties(program_release_payments PROPERTIES TIMEOUT 300)
  # Signer purpose 0x0612 is off (MT-84): no product source names the member's sweep and neither program holds a
  # symbol of it, so no exit of theirs can ask for one; the two tests that do use it show that the look would see it.
  add_test(NAME sweep_unreachable
    COMMAND ${GZP_PY} ${PROJECT_SOURCE_DIR}/tests/exit/check_sweep_unreachable.py ${PROJECT_SOURCE_DIR}
            --program $<TARGET_FILE:gazpacho> $<TARGET_FILE:gazpacho-test>
            --holds $<TARGET_FILE:test_exit_sweep> $<TARGET_FILE:test_signer_msweep_off>)
  # Storage and node failures, the in-process restart (review of PR 27: H1, M5).
  add_test(NAME program_storage_failure
    COMMAND ${GZP_PY} ${GZP_T}/storage_failure.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/storage_failure)
  # A flooding peer, an idle loop's timers, listening after the start, SIGPIPE (M1, M4, M5).
  # Its discovery case (5) needs a chain source: a build without libcurl says so, and that case alone is not run.
  set(GZP_LIVENESS_NO_CHAIN --no-chain-client)
  if(TARGET gazpacho_chain_curl)
    set(GZP_LIVENESS_NO_CHAIN)
  endif()
  add_test(NAME program_loop_liveness
    COMMAND ${GZP_PY} ${GZP_T}/liveness.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/liveness
            ${GZP_LIVENESS_NO_CHAIN})
  # Review B of PR 27: its own tests, copied as written. The start queue under
  # load (4,100 x 200 bytes, the 64-byte overhead), a timer due during a held
  # start, and a restart's timers; an in-process restart with members connected
  # (stale connection slots); the tip told at every start, against a loopback
  # Esplora stub (plain HTTP on 127.0.0.1, which ports/chain allows: needs curl).
  add_test(NAME program_start_queue
    COMMAND ${GZP_PY} ${GZP_T}/start_queue.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/start_queue)
  add_test(NAME program_restart_slots
    COMMAND ${GZP_PY} ${GZP_T}/restart_slots.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/restart_slots)
  set_tests_properties(program_start_queue program_restart_slots PROPERTIES TIMEOUT 300)
  # D-chainwire-2, -3, -6: an own node and an Electrum server compared (a made-up regtest chain, no bitcoind):
  # one lies about a confirmation, goes away, or is pruned. In the hostile suite, whose manifest
  # (tests/hostile/ctest-manifest.json) wants each of its ctests registered the same way in every build: so not
  # behind the libcurl test below. A program built without libcurl opens no chain source at all; the case then
  # skips (77, the suite's one skip code) on the program's own refusal and nothing else (D-chainwire-23).
  add_test(NAME hostile_chain_sources
    COMMAND ${GZP_PY} ${GZP_T}/chain_sources.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/chain_sources)
  set_tests_properties(hostile_chain_sources PROPERTIES TIMEOUT 300 LABELS "hostile" SKIP_RETURN_CODE 77)
  if(TARGET gazpacho_chain_curl)
    add_test(NAME program_chain_stub
      COMMAND ${GZP_PY} ${GZP_T}/chain_stub.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/chain_stub)
    set_tests_properties(program_chain_stub PROPERTIES TIMEOUT 300)
    # P7: the chain worker in two processes (watches, restarts, BUSY, mainnet).
    add_test(NAME program_chain_watch
      COMMAND ${GZP_PY} ${GZP_T}/chain_watch.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/chain_watch)
    # RUN_SERIAL: its step that waits for the worker's BUSY answer flaked under
    # load (review of PR 58, L1); running it alone keeps the wait as it is.
    set_tests_properties(program_chain_watch PROPERTIES TIMEOUT 300 RUN_SERIAL TRUE)
    # The chain source calls of the API (20.3.1) on the program over the same fakes: refusals naming their field,
    # the key call, a change pending and then in use, the store.
    add_test(NAME program_api_chain
      COMMAND ${GZP_PY} ${GZP_T}/api_chain.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/api_chain)
    set_tests_properties(program_api_chain PROPERTIES TIMEOUT 600)
    # gz-chain --node and --electrum over the same fakes: compared answers, a password refused, mainnet refused,
    # and the Electrum key asked for (D-chainwire-7). Skipped without the openssl command.
    if(TARGET gz-chain-test)
      add_test(NAME chain_tool_sources
        COMMAND ${GZP_PY} ${GZP_T}/chain_tool_sources.py $<TARGET_FILE:gz-chain-test>
                ${CMAKE_CURRENT_BINARY_DIR}/chain_tool_sources)
      set_tests_properties(chain_tool_sources PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
    endif()
    # B16, B17: the chain hooks against the same stub, checked against what it served.
    add_test(NAME program_diag_chain
      COMMAND ${GZP_PY} ${GZP_T}/diag_chain.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/diag_chain)
    set_tests_properties(program_diag_chain PROPERTIES TIMEOUT 300)
    # BROADCAST_PACKAGE through the adapter: a package, the fallback to two
    # broadcasts, a refused package (action.h, PACKAGES; review of #104, M6).
    add_executable(test_pchain_package ${CMAKE_SOURCE_DIR}/tests/program/test_pchain_package.c)
    target_link_libraries(test_pchain_package PRIVATE gazpacho_program_test)
    target_compile_options(test_pchain_package PRIVATE ${GZ_NEW_CODE_WARNINGS})
    add_test(NAME program_pchain_package
      COMMAND ${GZP_PY} ${GZP_T}/pchain_package.py $<TARGET_FILE:test_pchain_package>)
    set_tests_properties(program_pchain_package PROPERTIES TIMEOUT 300)
    # The last lane under a flood of penalties sent again, with one server: they wait behind everything else,
    # none is kept twice, a full lane says what it leaves out (pchain.h, THE LAST LANE; channel.md 10.3b rule 9;
    # reviews e and f of #427).
    add_test(NAME program_chain_backlog
      COMMAND ${GZP_PY} ${GZP_T}/chain_backlog.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/chain_backlog)
    set_tests_properties(program_chain_backlog PROPERTIES TIMEOUT 300)
  endif()
  # The restart window and a stop during a restart (M6); the start queue's
  # messages under the right connection, after its connected, and the queue's
  # total cap (B41, B42, B5); smaller refusals and the reconnect delay (B7).
  add_test(NAME program_restart_policy
    COMMAND ${GZP_PY} ${GZP_T}/restart_policy.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/restart_policy)
  add_test(NAME program_queue_peers
    COMMAND ${GZP_PY} ${GZP_T}/queue_peers.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/queue_peers)
  add_test(NAME program_refusals
    COMMAND ${GZP_PY} ${GZP_T}/refusals.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/refusals)
  set_tests_properties(program_restart_policy program_queue_peers program_refusals PROPERTIES TIMEOUT 300)
  # The composite node, P4.1 (docs/notes/composite-node.md 15): two test
  # engines, hand-off batches, node errors, routing gates, slot generations,
  # the watch registry; contract v2's T1, T2 (steps 1 and 2) and T7.
  foreach(t composite resend_on_connect links envelope)
    set(_extra)
    if(t STREQUAL "composite")
      # case 16 (design 2 W3): the driver that writes a design-2 factory's bundle
      set(_extra $<TARGET_FILE:exit_regtest>)
    endif()
    add_test(NAME program_${t}
      COMMAND ${GZP_PY} ${GZP_T}/${t}.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/${t} ${_extra})
    set_tests_properties(program_${t} PROPERTIES TIMEOUT 300)
  endforeach()
  # Row 234 (SL2-E2b) with its rule off: the penalty and the channel's view
  # before the spend is on record.
  add_test(NAME program_composite_off28
    COMMAND ${GZP_PY} ${GZP_T}/composite.py $<TARGET_FILE:gazpacho-test-off28> ${CMAKE_CURRENT_BINARY_DIR}/composite_off28
            --rule-off 28)
  set_tests_properties(program_composite_off28 PROPERTIES TIMEOUT 300)
  # rev206b M-2: a real payment end to end through three programs, payer,
  # host and payee (--test-pay-live), across the host's second channel, a
  # host restart and the members' restarts.
  add_test(NAME program_pay_live
    COMMAND ${GZP_PY} ${GZP_T}/pay_live.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/pay_live)
  set_tests_properties(program_pay_live PROPERTIES TIMEOUT 300)
  # Journal step 1 (spec/journal.md 5 and 9.5; JOURNAL-STEP1 T1.2, T1.4, T1.6): whole journals of an older build
  # opened by this one byte for byte, another build's records stopping the start with version_mismatch and nothing
  # touched, a crash after every kind of save a payment makes, the journals mixing both forms.
  # One scenario whose six steps each start from the journals the step before left (tests/program/journal_sparse.py),
  # so it cannot be split: its own limit from its measurement (tools/ctest-weights-*.json, tools/msan-weights.json,
  # to 2026-12-24): 386 s gcc plain, 307 s clang plain, 288 s gcc ASan+UBSan, 292 s clang ASan+UBSan, 300 s
  # MemorySanitizer. The slowest is a plain build (64 % of the 600 s it had), not a sanitizer's, so 900 s in every
  # build: 43 % at most, 32 % under the sanitizers.
  add_test(NAME program_journal_sparse
    COMMAND ${GZP_PY} ${GZP_T}/journal_sparse.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/journal_sparse)
  set_tests_properties(program_journal_sparse PROPERTIES TIMEOUT 900)
  # J-1, the release journaled (CLAIM-SAFETY 9.7; spec/journal.md 9.2a): the payee's release batch holds its
  # claim ladder; the payee stopped at every save point of the release (a crash once the ladder is durable, a
  # kill after the fulfil, SIGKILL and a power cut before every storage call, a failing append and sync), then
  # started again: never a release without its ladder, the payment arriving exactly; damaged, duplicated and
  # reordered ladders replayed, refused. In CI the kill and power-cut sweeps take every fifth save point past
  # the start (about 10 minutes on the build server); every one on the build server (slow, about 30 minutes).
  add_test(NAME program_j1_release
    COMMAND ${GZP_PY} ${GZP_T}/j1_release.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/j1_release 5 16)
  add_test(NAME program_j1_release_full
    COMMAND ${GZP_PY} ${GZP_T}/j1_release.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/j1_release_full)
  set_tests_properties(program_j1_release PROPERTIES TIMEOUT 2400)
  set_tests_properties(program_j1_release_full PROPERTIES TIMEOUT 3600 LABELS "slow")
  # SL2-E5, SL2-E4: the payments harness (tests/program/payments_harness.py): a host and three members as
  # their own processes, ten payments in mixed directions, a failed one (--test-final-cltv-short), a crash and
  # restarts, the payee killed after its fulfil (--test-kill-after-send); balances and journals agree after
  # each step. The regtest form follows a chain of its own (CI only: skipped without bitcoind).
  add_test(NAME program_slice2
    COMMAND ${GZP_PY} ${GZP_T}/slice2.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/slice2)
  set_tests_properties(program_slice2 PROPERTIES TIMEOUT 600)
  add_test(NAME program_slice2_regtest
    COMMAND ${GZP_PY} ${GZP_T}/slice2.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/slice2_regtest
            --regtest)
  set_tests_properties(program_slice2_regtest PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # The host pays a member's invoice (payment.md 15a): a host and three members opened at zero, the first balances
  # given by the host's own payments (0 to 600 to the satoshi on both ends and in both journals), the refusals with
  # nothing saved, the host killed after its add and the member after its fulfil, two at once, beside a forward.
  # The regtest form follows a chain of its own (CI only: skipped without bitcoind).
  add_test(NAME program_hostpay
    COMMAND ${GZP_PY} ${GZP_T}/hostpay.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/hostpay)
  set_tests_properties(program_hostpay PROPERTIES TIMEOUT 600)
  add_test(NAME program_hostpay_regtest
    COMMAND ${GZP_PY} ${GZP_T}/hostpay.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/hostpay_regtest
            --regtest)
  set_tests_properties(program_hostpay_regtest PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # The copy the harness takes of a running program's folder: a file of diag/ renamed in the middle of it does no
  # harm, a file of the journal that vanishes still fails it. The order is forced; no program is run.
  add_test(NAME program_copy_running COMMAND ${GZP_PY} ${GZP_T}/copy_running.py ${CMAKE_CURRENT_BINARY_DIR}/copy_running)
  set_tests_properties(program_copy_running PROPERTIES TIMEOUT 60)
  # Slice 3, piece S3-4 (docs/SLICE-3-PLAN.md 7.2, 7.3): the member's close request and watch duty through the
  # programs: S3-T9 and S3-T10 in-host, S3-T6, S3-T4b, S3-T7's kill points K-M1 to K-M3, S3-T4's two branches, and
  # the host's hostile answers. The regtest form (CI only: skipped without bitcoind) runs the first three on a chain.
  add_test(NAME program_close_request
    COMMAND ${GZP_PY} ${GZP_T}/close_request.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/close_request)
  set_tests_properties(program_close_request PROPERTIES TIMEOUT 600)
  add_test(NAME program_close_request_regtest
    COMMAND ${GZP_PY} ${GZP_T}/close_request.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/close_request_regtest
            --regtest)
  set_tests_properties(program_close_request_regtest PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # Job invslots (#300's LP-2; payment.md PM-3a): a member receives more payments than its invoice table holds,
  # each new invoice taking the oldest paid one's slot and withdrawing its object, across the payee's and the
  # host's restarts; a late duplicate of a taken invoice is not credited.
  add_test(NAME program_pay_slots
    COMMAND ${GZP_PY} ${GZP_T}/pay_slots.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/pay_slots)
  set_tests_properties(program_pay_slots PROPERTIES TIMEOUT 300)
  # spec/exit.md C-9 (register row 232): payments stop when a Live funding is reorganised out, across a restart,
  # resume once it is buried again, and stop for good when it is void, with the amount lost.
  add_test(NAME program_pay_reorg
    COMMAND ${GZP_PY} ${GZP_T}/pay_reorg.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/pay_reorg)
  set_tests_properties(program_pay_reorg PROPERTIES TIMEOUT 300)
  # B10, the sealed deadline list (local-api.md 4.10 IL-8): a released payment's entry written with its
  # release, and read by the locked watcher after a crash (T-B0-5's restart variant).
  # SL2-B9 B9-4 (docs/notes/d2-open.md 4.1): the channel_index record, the node's allocator and the
  # signer's register, a host and a member program
  add_test(NAME program_chan_index
    COMMAND ${GZP_PY} ${GZP_T}/chan_index.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/chan_index)
  set_tests_properties(program_chan_index PROPERTIES TIMEOUT 300)
  add_test(NAME program_b10_restart
    COMMAND ${GZP_PY} ${GZP_T}/b10_restart.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/b10_restart)
  set_tests_properties(program_b10_restart PROPERTIES TIMEOUT 300)
  # spec/journal.md 5 step 7: a member stopped on version_mismatch with no key store (every release build)
  # runs the locked watcher from its journal's penalties, in the test build and in the release program
  # (reviews A and B of #315, re-check 1). Its release runs give the release program --chain-url (the penalty
  # must reach the loopback Esplora stub's POST /tx), so it needs curl, as program_chain_stub does: a build
  # without it (the clang jobs) refuses --chain-url at the start. The gcc builds (OFF and ON) run it.
  if(TARGET gazpacho_chain_curl)
    add_test(NAME program_version_watch
      COMMAND ${GZP_PY} ${GZP_T}/version_watch.py $<TARGET_FILE:gazpacho> $<TARGET_FILE:gazpacho-test>
              ${CMAKE_CURRENT_BINARY_DIR}/version_watch)
    set_tests_properties(program_version_watch PROPERTIES TIMEOUT 600)
  endif()
  # S5 and S6 in the program: the start order (locked until unlocked), the
  # passphrase layer's attempts, a damaged key file, the release program
  # staying locked without the local interface; kill -9 before every storage
  # write, sync or rename from set-up to an anchored batch, then a restart;
  # damaged files refused and never half-applied; a restore from an older
  # backup never reusing an epoch or a key index.
  add_test(NAME program_unlock
    COMMAND ${GZP_PY} ${GZP_T}/unlock.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/unlock
            $<TARGET_FILE:gazpacho>)
  add_test(NAME program_journal_kill
    COMMAND ${GZP_PY} ${GZP_T}/journal_kill.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/journal_kill 3)
  add_test(NAME program_journal_kill_full
    COMMAND ${GZP_PY} ${GZP_T}/journal_kill.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/journal_kill_full)
  set_tests_properties(program_journal_kill_full PROPERTIES TIMEOUT 3600 LABELS "slow")
  # The same with power cuts (review A of PR 54, M3): every sixth call in CI,
  # every call on the build server (slow).
  add_test(NAME program_journal_powercut
    COMMAND ${GZP_PY} ${GZP_T}/journal_kill.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/journal_powercut 6 power)
  add_test(NAME program_journal_powercut_full
    COMMAND ${GZP_PY} ${GZP_T}/journal_kill.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/journal_powercut_full 1 power)
  set_tests_properties(program_journal_powercut PROPERTIES TIMEOUT 2400)
  set_tests_properties(program_journal_powercut_full PROPERTIES TIMEOUT 3600 LABELS "slow")
  add_test(NAME program_storage_damage
    COMMAND ${GZP_PY} ${GZP_T}/storage_damage.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/storage_damage)
  add_test(NAME program_journal_restore
    COMMAND ${GZP_PY} ${GZP_T}/journal_restore.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/journal_restore)
  # The host's change mark through restarts, a power cut between keeping the
  # mark and using its index, and a lost change.gzm (follow-ups of the review
  # of PR 91).
  add_test(NAME program_change_mark
    COMMAND ${GZP_PY} ${GZP_T}/change_mark.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/change_mark)
  set_tests_properties(program_unlock program_storage_damage program_journal_restore program_change_mark
                       PROPERTIES TIMEOUT 600)
  set_tests_properties(program_journal_kill PROPERTIES TIMEOUT 2400)
  # They pick ports with free_port() (see the lock above): one at a time.
  set_tests_properties(program_unlock program_journal_kill program_journal_kill_full program_journal_powercut
                       program_journal_powercut_full program_storage_damage program_journal_restore
                       program_change_mark PROPERTIES RESOURCE_LOCK gzp_free_port)
  # The lobby in the composite, P4.2 (docs/notes/composite-node.md 15): a host
  # with two lobbies and its members as separate processes, the signing
  # stand-in behind the hand-off; crashes, a storage failure, the gates.
  add_test(NAME program_lobby
    COMMAND ${GZP_PY} ${GZP_T}/lobby.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/lobby)
  set_tests_properties(program_lobby PROPERTIES TIMEOUT 900)
  # The multi-process interface test (tests/web/multiprocess.spec.mjs) cannot
  # stay off once the core emits lobby views: this reads the lobby run's logs,
  # where the test build prints every view it receives (review of PR 51, M3).
  set_tests_properties(program_lobby PROPERTIES FIXTURES_SETUP lobby_run)
  add_test(NAME program_p6a_views
    COMMAND ${GZP_PY} ${CMAKE_SOURCE_DIR}/tests/web/check_p6a_fixme.py ${CMAKE_SOURCE_DIR} --views ${CMAKE_CURRENT_BINARY_DIR}/lobby)
  set_tests_properties(program_p6a_views PROPERTIES FIXTURES_REQUIRED lobby_run)
  # The person's conditions on a joined lobby and the host's early start
  # (local-api.md 13.2, 15.2): a host and four members.
  add_test(NAME program_conditions_start
    COMMAND ${GZP_PY} ${GZP_T}/conditions_start.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/conditions_start)
  set_tests_properties(program_conditions_start PROPERTIES TIMEOUT 300)
  # The signing engine in the composite, P4.3: a host and four members sign
  # a real tree from the terms (one member's chain view makes it refuse);
  # every process restarted.
  add_test(NAME program_signing
    COMMAND ${GZP_PY} ${GZP_T}/signing.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/signing)
  set_tests_properties(program_signing PROPERTIES TIMEOUT 900)
  # P4.6: Slice 1 end to end on the local test chain, a real Bitcoin Core regtest node
  # (GZ_BITCOIN_BIN: the folder holding bitcoind and bitcoin-cli; skipped without it).
  add_test(NAME program_slice1
    COMMAND ${GZP_PY} ${GZP_T}/slice1.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/slice1)
  set_tests_properties(program_slice1 PROPERTIES TIMEOUT 1500 SKIP_RETURN_CODE 77)
  # The same against a look-alike with no package endpoint (404 at both package paths, as
  # servers without package relay answer): the program's paths still work end to end.
  add_test(NAME program_slice1_nopackage
    COMMAND ${GZP_PY} ${GZP_T}/slice1.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/slice1_nopackage)
  set_tests_properties(program_slice1_nopackage PROPERTIES TIMEOUT 1500 SKIP_RETURN_CODE 77
    ENVIRONMENT "GZ_ESPLORA_NO_PACKAGE=1")
  # Slice 1's done-when, the automated half (docs/SLICES.md; docs/notes/integration.md 11): a host and four
  # members from clean folders, every step through the local API only (wallets, the backup check, conditions,
  # the lobby found by address, join, sign, fund, live), two factories in a row on the same processes, a member
  # refused with the API's reason, then every process restarted (locked, then signed in). Every factory is seen
  # through GET /factories (16.1) on every process, live, with its tree and confirmations, before and after the
  # restart, and the words check through GET /backup. It passes only on its plain PASS line.
  add_test(NAME program_slice1_life
    COMMAND ${GZP_PY} ${GZP_T}/slice1_life.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/slice1_life)
  set_tests_properties(program_slice1_life PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77
                       PASS_REGULAR_EXPRESSION "PASS: the life run through the local API")
  # The other half: the same walkthrough clicked in the interface in Chromium (tests/web/slice1-walkthrough.spec.mjs
  # through tools/slice1-run.py), a screenshot of each stage kept in its folder. Skipped without bitcoind or
  # without Playwright (npm ci in tests/web). The Factories screen and each factory's screen show the lobby that
  # became a factory, the tree with this member's path and the confirmations, before and after a restart.
  add_test(NAME program_slice1_walkthrough
    COMMAND ${GZP_PY} ${GZP_T}/slice1_walkthrough.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/slice1_walkthrough)
  set_tests_properties(program_slice1_walkthrough PROPERTIES TIMEOUT 3600 SKIP_RETURN_CODE 77 LABELS "slow"
                       PASS_REGULAR_EXPRESSION "PASS: the walkthrough in the interface")
  # Both pick their ports by binding port 0 and letting go, as the tests above do: one such test at a time,
  # or another test's client can reach a party on a port it picked first (a wallet made on a fresh folder).
  set_tests_properties(program_slice1_life program_slice1_walkthrough PROPERTIES RESOURCE_LOCK gzp_free_port)
  # The host's timeout sweep of a Live factory (exit.md 3.2, H15; the signet run's recovery), on regtest.
  add_test(NAME program_sweep
    COMMAND ${GZP_PY} ${GZP_T}/sweep.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/sweep)
  set_tests_properties(program_sweep PROPERTIES TIMEOUT 1200 SKIP_RETURN_CODE 77)
  add_test(NAME program_recovery
    COMMAND ${GZP_PY} ${GZP_T}/recovery.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/recovery)
  set_tests_properties(program_recovery PROPERTIES TIMEOUT 1200 SKIP_RETURN_CODE 77)
  # rev2nd181 M1: a restart before Live with the lobby cancelled still plans the factory (exit_hold at the check).
  add_test(NAME program_recovery_restart
    COMMAND ${GZP_PY} ${GZP_T}/recovery_restart.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/recovery_restart)
  set_tests_properties(program_recovery_restart PROPERTIES TIMEOUT 1200 SKIP_RETURN_CODE 77)
  add_test(NAME program_recover_api
    COMMAND ${GZP_PY} ${GZP_T}/recover_api.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/recover_api)
  set_tests_properties(program_recover_api PROPERTIES TIMEOUT 1200 SKIP_RETURN_CODE 77)
  # Slice 1.5 P6a, S5's program half: --test-never-fund holds the funding and its spend-backs;
  # members are abandoned at their deadline, and dead once the test's spend of the input is buried.
  add_test(NAME program_never_fund
    COMMAND ${GZP_PY} ${GZP_T}/never_fund.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/never_fund)
  set_tests_properties(program_never_fund PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # Slice 1.5 P6b, S6's program half: --test-fund-after-blocks sends the funding 40 blocks after
  # the last ack; members are abandoned at their deadline, then see it buried late.
  add_test(NAME program_fund_late
    COMMAND ${GZP_PY} ${GZP_T}/fund_late.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/fund_late)
  set_tests_properties(program_fund_late PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # Slice 1.5 P6d, S8's program half: --test-replace-funding replaces the funding right after it is
  # queued; the replacement confirms and every member reports the creation dead.
  add_test(NAME program_replace_funding
    COMMAND ${GZP_PY} ${GZP_T}/replace_funding.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/replace_funding)
  set_tests_properties(program_replace_funding PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # Slice 1.5 P6c, S7's program half: --test-funding-rate below the relay floor is refused alone and
  # with a child (--test-funding-child); at the floor, the package with the child confirms the funding.
  add_test(NAME program_funding_package
    COMMAND ${GZP_PY} ${GZP_T}/funding_package.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/funding_package)
  set_tests_properties(program_funding_package PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # Slice 1.5 P9, S7 runs b, b2, c and d: the host's speed-up handle on fundings (auto at the floor:
  # its change, which only the host's key spends; the host's child confirms the same txid), and
  # "never" with no change: the warning reads the higher of two servers' minimum fees and never blocks.
  add_test(NAME program_stuck_funding
    COMMAND ${GZP_PY} ${GZP_T}/stuck_funding.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/stuck_funding)
  set_tests_properties(program_stuck_funding PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # Slice 1.5 P6f, S10 part 2's program half: a member with --test-withhold-ack signs and never acks;
  # the host does not fund that attempt and starts again without it, on a new outpoint.
  add_test(NAME program_withhold_ack
    COMMAND ${GZP_PY} ${GZP_T}/withhold_ack.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/withhold_ack)
  set_tests_properties(program_withhold_ack PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # Slice 1.5 P6g, S11's program half: a member restored from a backup taken before a round is sent
  # that round's proposal again (--test-replay-propose) and refuses it.
  add_test(NAME program_replay_propose
    COMMAND ${GZP_PY} ${GZP_T}/replay_propose.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/replay_propose)
  set_tests_properties(program_replay_propose PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # Slice 1.5 P6e, S9's program half: every member has sent its partial signatures; the host's node
  # cancels the round before combining (--test-abort-after-partials) and reports Retry; the members are
  # Unfinished, then Abandoned; attempt 2 spends the old input 0 (H11) and goes Live.
  add_test(NAME program_abort_partials
    COMMAND ${GZP_PY} ${GZP_T}/abort_partials.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/abort_partials)
  set_tests_properties(program_abort_partials PROPERTIES TIMEOUT 1200 SKIP_RETURN_CODE 77)
  # B16 (review B of PR 52, M1): a member restarted between its partial signatures and
  # round_complete judges its ack at its real depth in the tree.
  add_test(NAME program_ack_depth
    COMMAND ${GZP_PY} ${GZP_T}/ack_depth.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/ack_depth)
  set_tests_properties(program_ack_depth PROPERTIES TIMEOUT 600)
  # The hostile-host suite, first cut (docs/design-2026-12/THREAT-MODEL-2.md section 5; tests/hostile/hh.py):
  # a misbehaving host against three honest members on regtest, each case asserting the members' outcome
  # from the chain alone (tests/hostile/oracle.py) and their journals.
  foreach(c never_fund replace_funding fund_late withhold_tier withhold_complete crash reorg_unburied reorg_buried)
    add_test(NAME hostile_${c}
      COMMAND ${GZP_PY} ${CMAKE_SOURCE_DIR}/tests/hostile/hh.py $<TARGET_FILE:gazpacho-test>
              ${CMAKE_CURRENT_BINARY_DIR}/hostile_${c} ${c})
    set_tests_properties(hostile_${c} PROPERTIES TIMEOUT 1500 SKIP_RETURN_CODE 77 LABELS "hostile")
  endforeach()
  # Three worlds in one case (a kill at each step), about 15 minutes: out of CI's per-PR runs (-LE slow);
  # the nightly deep checks run every hostile case (ctest -L hostile, .github/workflows/deep-checks.yml).
  set_tests_properties(hostile_crash PROPERTIES LABELS "hostile;slow")
  # The regtest fee-market driver (tests/hostile/feemarket.py): its own node with compressed blocks; in every
  # step (5, then 1 sat/vB) every block is full and holds nothing under the step's rate: probes below it (a
  # 65-vB anchor spend among them) are held out, one above it is taken at once.
  add_test(NAME hostile_feemarket
    COMMAND ${GZP_PY} ${CMAKE_SOURCE_DIR}/tests/hostile/feemarket.py selftest - ${CMAKE_CURRENT_BINARY_DIR}/hostile_feemarket)
  set_tests_properties(hostile_feemarket PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77 LABELS "hostile")
  # HH-12's oracle (tests/hostile/hh_claim.py): the claim ladder and the case's outcomes, from the documents'
  # formulas alone, checked against the numbers PR #354 publishes. No node.
  add_test(NAME hostile_claim_oracle COMMAND ${GZP_PY} ${CMAKE_SOURCE_DIR}/tests/hostile/hh_claim.py oracle)
  set_tests_properties(hostile_claim_oracle PROPERTIES TIMEOUT 120 LABELS "hostile")
  # HH-18 (spec/safety-rule.md 3b; owner ruling 9): a restored journal asking for an automatic spend of a family the
  # register does not admit (an unknown label, a planned one): never acted on (tests/hostile/hh_auto.py).
  add_test(NAME hostile_hh18_auto_unregistered
    COMMAND ${GZP_PY} ${CMAKE_SOURCE_DIR}/tests/hostile/hh_auto.py $<TARGET_FILE:gazpacho-test>
            ${CMAKE_CURRENT_BINARY_DIR}/hostile_hh18)
  set_tests_properties(hostile_hh18_auto_unregistered PROPERTIES TIMEOUT 600 LABELS "hostile")
  # HH-22 (spec/channel.md 10.3b; reviews rev421c M-1, rev421d finding 1): a second spender of the channel output
  # named to cancel a penalty (a lying chain source, a made-up spender): nothing less than CHP_BURY deep drops a
  # breach's penalty watches, and the breach survives a start (tests/hostile/hh_spender.py). No chain node needed.
  add_test(NAME hostile_hh22_spender_lie
    COMMAND ${GZP_PY} ${CMAKE_SOURCE_DIR}/tests/hostile/hh_spender.py $<TARGET_FILE:gazpacho-test>
            ${CMAKE_CURRENT_BINARY_DIR}/hostile_hh22)
  set_tests_properties(hostile_hh22_spender_lie PROPERTIES TIMEOUT 900 LABELS "hostile")
  # HH-24 and HH-25 (spec/channel.md 10.3b rules 7 and 8; the reviews of #423, M-2 and M-1): reorganisations fed to
  # strip a penalty that rested on its own confirmation (it is sent again at the next tip), and unconfirmed revoked
  # commitments flooded so that the one that confirms finds no place (it is answered at every tip all the same)
  # (tests/hostile/hh_resend.py). No chain node needed.
  add_test(NAME hostile_hh24_penalty_reorg
    COMMAND ${GZP_PY} ${CMAKE_SOURCE_DIR}/tests/hostile/hh_resend.py $<TARGET_FILE:gazpacho-test>
            ${CMAKE_CURRENT_BINARY_DIR}/hostile_hh24 reorg)
  set_tests_properties(hostile_hh24_penalty_reorg PROPERTIES TIMEOUT 900 LABELS "hostile")
  add_test(NAME hostile_hh25_breach_flood
    COMMAND ${GZP_PY} ${CMAKE_SOURCE_DIR}/tests/hostile/hh_resend.py $<TARGET_FILE:gazpacho-test>
            ${CMAKE_CURRENT_BINARY_DIR}/hostile_hh25 flood)
  set_tests_properties(hostile_hh25_breach_flood PROPERTIES TIMEOUT 900 LABELS "hostile")
  # HH-32 (spec/terms.md 9 "The join rule"): two hosts and a member as processes, through their local APIs: the
  # join under the minimum R refused with both rates, the one at the minimum seated (tests/hostile/hh_rate.py).
  add_test(NAME hostile_hh32_join_refusal
    COMMAND ${GZP_PY} ${CMAKE_SOURCE_DIR}/tests/hostile/hh_rate.py $<TARGET_FILE:gazpacho-test>)
  set_tests_properties(hostile_hh32_join_refusal PROPERTIES TIMEOUT 300 LABELS "hostile")
  # HH-38 (spec/terms.md 9 "The claim delay"): three hosts and a member as processes: the joins under the floor and
  # over the cap refused with both values, the one at the floor seated (tests/hostile/hh_delay.py).
  add_test(NAME hostile_hh38_claim_refusal
    COMMAND ${GZP_PY} ${CMAKE_SOURCE_DIR}/tests/hostile/hh_delay.py $<TARGET_FILE:gazpacho-test>)
  set_tests_properties(hostile_hh38_claim_refusal PROPERTIES TIMEOUT 300 LABELS "hostile")
  # HH-12, the withheld fulfil: EXPECTED RED until its features land (tests/hostile/expected-red.txt). It checks
  # it was given the test build and this tree, runs its oracle, probes the sources and the test build for each
  # feature, writes its ran-marker (hostile_hh12/ran) and passes only on its EXPECTED-RED line naming what is
  # missing; once F1 to F4 are found (or P6q is built) it fails. The PR that turns it green removes the pass
  # expression and the list line. Its command and properties are fixed in tests/hostile/ctest-manifest.json:
  # it checks its own effective registration against it before it runs (and refuses WILL_FAIL), and
  # tools/check-hostile-cases.py refuses any difference, any ignore list (CTestCustom) and any inverted case.
  add_test(NAME hostile_hh12_withheld_fulfil
    COMMAND ${GZP_PY} ${CMAKE_SOURCE_DIR}/tests/hostile/hh_claim.py case $<TARGET_FILE:gazpacho-test>
            ${CMAKE_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR}/hostile_hh12)
  set_tests_properties(hostile_hh12_withheld_fulfil PROPERTIES TIMEOUT 1500 LABELS "hostile;expected-red"
                       PASS_REGULAR_EXPRESSION "EXPECTED-RED HH-12: "
                       FIXTURES_SETUP hostile_hh12_withheld_fulfil_ran)
  # The threat-coverage check (the hostile-first rule): every HH case of THREAT-MODEL-2 5.2 in the test map,
  # green ones registered, red ones listed and passing only on their EXPECTED-RED line. With --build it reads
  # ctest's own effective configuration (ctest --show-only=json-v1, the whole build) and compares every hostile
  # ctest, this one included, with tests/hostile/ctest-manifest.json: any added, missing or changed test,
  # command or property (WILL_FAIL, DISABLED, a skip, a pass expression, a label, ...) fails it. It requires
  # each red case as a fixture and reads and deletes the case's ran-marker. CI also runs it outside ctest, as a
  # plain step (.github/workflows/ci.yml, "The hostile cases outside ctest"), so no ctest property can drop it.
  # Its command and properties are in the manifest. Cheap; every PR.
  add_test(NAME hostile_cases_listed
    COMMAND ${GZP_PY} ${CMAKE_SOURCE_DIR}/tools/check-hostile-cases.py --selftest --build ${CMAKE_BINARY_DIR})
  set_tests_properties(hostile_cases_listed PROPERTIES TIMEOUT 600 LABELS "hostile"
                       FIXTURES_REQUIRED hostile_hh12_withheld_fulfil_ran)
  # B17, Slice 1 blocker C1: with partial signatures out, a leave is refused and a pause holds;
  # the host can still fund the factory.
  add_test(NAME program_partials_hold
    COMMAND ${GZP_PY} ${GZP_T}/partials_hold.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/partials_hold)
  set_tests_properties(program_partials_hold PROPERTIES TIMEOUT 600)
  # The host's funds check asks the host's own wallet (P4.6, #55's can_plan from the wallet port):
  # an empty wallet is refused funds_short, a funded one opens; never no_wallet.
  add_test(NAME program_host_funds
    COMMAND ${GZP_PY} ${GZP_T}/host_funds.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/host_funds)
  set_tests_properties(program_host_funds PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77)
  # B9-1 (docs/notes/d2-open.md 2 item 5): a design-2 lobby's payout indexes and record 64 on regtest,
  # kept over a restart; the round refused until B9-2; an INTERIM lobby takes none.
  add_test(NAME program_d2_ready_regtest
    COMMAND ${GZP_PY} ${GZP_T}/d2_ready_regtest.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/d2_ready)
  set_tests_properties(program_d2_ready_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  # B9b (docs/notes/d2-open.md 6): the first channels opened inside the creation round, O1 to O4, by separate programs
  # with their real signers; a member killed in the middle; no funding until the host's design-2 recovery (M4).
  add_test(NAME program_d2_open_regtest
    COMMAND ${GZP_PY} ${GZP_T}/d2_open_regtest.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/d2_open)
  set_tests_properties(program_d2_open_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  # spec/local-api.md 18 and 11.2: what a member's program shows of its own wallet, before its payout wallet is open, once
  # it is, after a restart and over a reorganisation that takes the coin back.
  # Needs the real transport: no chain is read without it.
  if(TARGET gazpacho_chain_curl)
    add_test(NAME program_member_wallet_regtest
      COMMAND ${GZP_PY} ${GZP_T}/member_wallet_regtest.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/member_wallet)
    set_tests_properties(program_member_wallet_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  endif()
  # The same, over two attempts of a lobby: the first fails with commitments 0 stored (an ack withheld; a member stopped
  # and killed), and the next is opened and acked by the others.
  add_test(NAME program_d2_attempts_regtest
    COMMAND ${GZP_PY} ${GZP_T}/d2_attempts_regtest.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/d2_attempts)
  set_tests_properties(program_d2_attempts_regtest PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # The first real factory of a solo tree, at zero balance, its whole life (docs/design-2026-12/SOLO-SWITCHES.md 7, step 7,
  # and 10): opened, Live, its end date with the host there and with the host gone, every output counted to the satoshi,
  # by gazpacho-test-solo, the one program that forms one (D-switch1-3 (b)).
  # It needs the real chain transport: a build without libcurl has no such test.
  if(TARGET gazpacho_chain_curl)
    # Each of its two endings is a test of its own. One line each, which tests/exit/check_solo_unreachable.py knows whole.
    add_test(NAME program_solo_factory_stays_regtest COMMAND ${GZP_PY} ${GZP_T}/solo_factory_regtest.py $<TARGET_FILE:gazpacho-test-solo> ${CMAKE_CURRENT_BINARY_DIR}/solo_factory_stays --ending=stays --release-libs $<TARGET_FILE:gazpacho-test> --release $<TARGET_FILE:gazpacho>)
    set_tests_properties(program_solo_factory_stays_regtest PROPERTIES TIMEOUT 1800 SKIP_RETURN_CODE 77)
    add_test(NAME program_solo_factory_gone_regtest COMMAND ${GZP_PY} ${GZP_T}/solo_factory_regtest.py $<TARGET_FILE:gazpacho-test-solo> ${CMAKE_CURRENT_BINARY_DIR}/solo_factory_gone --ending=gone --release-libs $<TARGET_FILE:gazpacho-test> --release $<TARGET_FILE:gazpacho>)
    set_tests_properties(program_solo_factory_gone_regtest PROPERTIES TIMEOUT 1800 SKIP_RETURN_CODE 77)
  endif()
  # The stage 1 run: payments over that factory, two ledgers (docs/design-2026-12/SOLO-PAYMENT-RUN.md). Each of its two
  # endings is a test of its own, some 290 blocks, by gazpacho-test-solo, the one program that forms such a factory, with
  # payments on as every test build has them. One line each, which tests/exit/check_solo_unreachable.py knows whole.
  if(TARGET gazpacho_chain_curl)
    add_test(NAME program_solo_payments_stays_regtest COMMAND ${GZP_PY} ${GZP_T}/solo_payments_regtest.py $<TARGET_FILE:gazpacho-test-solo> ${CMAKE_CURRENT_BINARY_DIR}/solo_payments_stays --ending=stays)
    set_tests_properties(program_solo_payments_stays_regtest PROPERTIES TIMEOUT 3600 SKIP_RETURN_CODE 77)
    add_test(NAME program_solo_payments_gone_regtest COMMAND ${GZP_PY} ${GZP_T}/solo_payments_regtest.py $<TARGET_FILE:gazpacho-test-solo> ${CMAKE_CURRENT_BINARY_DIR}/solo_payments_gone --ending=gone)
    set_tests_properties(program_solo_payments_gone_regtest PROPERTIES TIMEOUT 3600 SKIP_RETURN_CODE 77)
    # What the run asks of each party's own wallet, on a node and real programs, with no factory.
    add_test(NAME program_pay_wallet_regtest
      COMMAND ${GZP_PY} ${GZP_T}/pay_wallet_regtest.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/pay_wallet)
    set_tests_properties(program_pay_wallet_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  endif()
  # What of it needs no node: its payment steps over the stand-in factory, its ledger against planted errors, its
  # two endings over a made-up factory, its dates.
  add_test(NAME program_solo_payments_rehearsal
    COMMAND ${GZP_PY} ${GZP_T}/solo_payments_rehearsal.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/solo_rehearsal)
  set_tests_properties(program_solo_payments_rehearsal PROPERTIES TIMEOUT 600)
  # The two long ones in three tests each: their cases are many, and a slow machine took most of the limit for them.
  add_test(NAME program_pay_ledger
    COMMAND ${GZP_PY} ${GZP_T}/pay_ledger_test.py ${CMAKE_CURRENT_BINARY_DIR}/pay_ledger --part=payments)
  set_tests_properties(program_pay_ledger PROPERTIES TIMEOUT 120)
  add_test(NAME program_pay_ledger_keys
    COMMAND ${GZP_PY} ${GZP_T}/pay_ledger_test.py ${CMAKE_CURRENT_BINARY_DIR}/pay_ledger_keys --part=keys)
  set_tests_properties(program_pay_ledger_keys PROPERTIES TIMEOUT 120)
  add_test(NAME program_pay_ledger_chain
    COMMAND ${GZP_PY} ${GZP_T}/pay_ledger_test.py ${CMAKE_CURRENT_BINARY_DIR}/pay_ledger_chain --part=chain)
  set_tests_properties(program_pay_ledger_chain PROPERTIES TIMEOUT 120)
  add_test(NAME program_solo_payments_dry
    COMMAND ${GZP_PY} ${GZP_T}/solo_payments_dry.py ${CMAKE_CURRENT_BINARY_DIR}/solo_dry --part=steps)
  set_tests_properties(program_solo_payments_dry PROPERTIES TIMEOUT 120)
  add_test(NAME program_solo_payments_dry_stays
    COMMAND ${GZP_PY} ${GZP_T}/solo_payments_dry.py ${CMAKE_CURRENT_BINARY_DIR}/solo_dry_stays --part=stays)
  set_tests_properties(program_solo_payments_dry_stays PROPERTIES TIMEOUT 120)
  add_test(NAME program_solo_payments_dry_gone
    COMMAND ${GZP_PY} ${GZP_T}/solo_payments_dry.py ${CMAKE_CURRENT_BINARY_DIR}/solo_dry_gone --part=gone)
  set_tests_properties(program_solo_payments_dry_gone PROPERTIES TIMEOUT 120)
  add_test(NAME program_run_dates COMMAND ${GZP_PY} ${GZP_T}/run_dates.py ${CMAKE_SOURCE_DIR})
  set_tests_properties(program_run_dates PROPERTIES TIMEOUT 60)
  # The opt-in host reserve through the interface's own calls (terms.md 4.2a; tests 35 to 38 up to the opening), a host
  # and three members, setting on and off, in a design-2 lobby on regtest. Skipped without bitcoind.
  add_test(NAME program_host_reserve_regtest
    COMMAND ${GZP_PY} ${GZP_T}/host_reserve_regtest.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/host_reserve)
  set_tests_properties(program_host_reserve_regtest PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77 RESOURCE_LOCK gzp_free_port)
  # Discovery's wiring (program/disc.h; spec/discovery.md design C): one honest host, five lying hosts
  # and two members over the real transport on the local test chain; the host's signatures through the
  # test program's hook only (D-disc1-1).
  # A hostile case (tests/hostile/ctest-manifest.json; THREAT-MODEL-2 DS-2).
  add_test(NAME hostile_disc_wiring
    COMMAND ${GZP_PY} ${GZP_T}/disc_wiring_regtest.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/disc_wiring)
  set_tests_properties(hostile_disc_wiring PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77 LABELS "hostile")
  # B22, F22: a chain server that throttles (429, as public servers do) still gives the host its coins.
  add_test(NAME program_chain_throttle
    COMMAND ${GZP_PY} ${GZP_T}/chain_throttle.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/chain_throttle)
  set_tests_properties(program_chain_throttle PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  # The helper that moves the run's clock (regtest_kit.py, RunClock) with real blocks: a host and a member, unlocked and
  # locked; the clock stops at the first block a program does not see.
  if(TARGET gazpacho_chain_curl)
    add_test(NAME program_run_clock_regtest
      COMMAND ${GZP_PY} ${GZP_T}/run_clock_regtest.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/run_clock_regtest)
    set_tests_properties(program_run_clock_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  endif()
  # Slice 1.5 plan, P7: the regtest helpers (peered nodes at chosen floors and Core versions,
  # reorganisations, the mempool filler, the look-alike's package, hide, freeze and minimum
  # options, operator names) each do what they claim. Core versions from GZ_BITCOIN_BIN and
  # GZ_BITCOIN_BIN_<version>; skipped with none.
  add_test(NAME program_regtest_helpers
    COMMAND ${GZP_PY} ${GZP_T}/regtest_helpers.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/regtest_helpers)
  set_tests_properties(program_regtest_helpers PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # SL2-D1 (R2-9, R2-16 without payments): the member's locked watcher against a real chain;
  # the breach mined while the chain server refuses posts, the penalty sent again the next
  # block, confirmed to the sat, then recorded in the journal at unlock and checked.
  add_test(NAME program_locked_regtest
    COMMAND ${GZP_PY} ${GZP_T}/locked_regtest.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/locked_regtest)
  set_tests_properties(program_locked_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  # The idle lock on regtest (local-api.md 4.10, 4.7; B0-4's R-B0-5 cases the program can run):
  # a member whose channel is on the chain; a request just before N restarts the timer; engine
  # work (an update_fee, blocks) is not use; locked and wiped; locked, its watcher answers the
  # breach to the sat while its node, signing and calls stop; the setting survives a restart.
  add_test(NAME program_idle_lock_regtest
    COMMAND ${GZP_PY} ${GZP_T}/idle_lock_regtest.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/idle_lock_regtest)
  set_tests_properties(program_idle_lock_regtest PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  # Finding D-idlereg-2, red until fixed: right after an unlock, a breach whose penalty was buried while
  # locked still holds the idle lock (fee_short) until the node has followed B more blocks (IL-4 (c) ends
  # at the burial). Passes only on its EXPECTED-RED line; it fails once nothing holds at the unlock.
  add_test(NAME program_idle_lock_after_breach
    COMMAND ${GZP_PY} ${GZP_T}/idle_lock_regtest.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/idle_lock_breach
            breach)
  set_tests_properties(program_idle_lock_after_breach PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77
                       PASS_REGULAR_EXPRESSION "EXPECTED-RED D-idlereg-2: ")
  # SL2-B6c, the ladder profile: the same breach against a market (blocks take nothing below it),
  # member locked: the rung the market lets through is mined exactly at its lock, never before,
  # the member paid that rung's swept value less its fee; "40late": a watcher started 100 blocks late.
  foreach(m 5 15 40 150 40late)
    add_test(NAME program_locked_regtest_m${m}
      COMMAND ${GZP_PY} ${GZP_T}/locked_regtest.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/locked_regtest_m${m} ${m})
    set_tests_properties(program_locked_regtest_m${m} PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  endforeach()
  # Slice 1.5 plan, the cases on regtest that need no program switch (S13: a member's chain
  # servers lie about the funding, or one of two hides it); the others join as their pieces land.
  add_test(NAME program_slice15
    COMMAND ${GZP_PY} ${GZP_T}/slice15.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/slice15)
  set_tests_properties(program_slice15 PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77)
  # Slice 1.5 plan S1 and S4 on regtest (P5): the host's recovery by its command and by itself at each
  # timeout, killed in the middle, a sweep taken away by a reorganisation, an owed member's output
  # never spent (H15); every amount from the chain by tools/chain-ledger.py.
  foreach(case s1 s4 s4_owed)
    add_test(NAME program_slice15_${case}
      COMMAND ${GZP_PY} ${GZP_T}/slice15_host.py $<TARGET_FILE:gazpacho-test>
              ${CMAKE_CURRENT_BINARY_DIR}/slice15_${case} ${case})
    set_tests_properties(program_slice15_${case} PROPERTIES TIMEOUT 1200 SKIP_RETURN_CODE 77)
  endforeach()
  # Slice 1.5's S14 on regtest (spec/close.md 12.2): the cooperative close. All sign and close; a member
  # refuses; a member silent mid-round; kills at the journal points; a 1-sat underpay refused by every
  # member; a close racing the root kickoff already on chain; the close reorganised. Who ends with which
  # sats, from the chain.
  foreach(case s14a s14b s14c s14c2 s14d s14e s14f s14g)
    add_test(NAME program_slice15_${case}
      COMMAND ${GZP_PY} ${GZP_T}/slice15_close.py $<TARGET_FILE:gazpacho-test>
              ${CMAKE_CURRENT_BINARY_DIR}/slice15_${case} ${case})
    set_tests_properties(program_slice15_${case} PROPERTIES TIMEOUT 1200 SKIP_RETURN_CODE 77)
  endforeach()
  set_tests_properties(program_slice15_s14d PROPERTIES TIMEOUT 3600)   # ten crash points, a factory each
  # The large factory (docs/notes/big-factory.md): the program ramped 16, its ceiling, 32, 64
  # and 127 members as separate processes (Live, two exits at the deepest leaves, the host's
  # sweeps, the ledger; or a clean refusal where its limits say so), then 64 and 127 members
  # in one process with the test keys. Nightly only (deep checks, regtest): label slow.
  add_test(NAME program_big_factory
    COMMAND ${GZP_PY} ${GZP_T}/big_factory.py $<TARGET_FILE:gazpacho-test> $<TARGET_FILE:tree_massexit>
            ${CMAKE_CURRENT_BINARY_DIR}/big_factory)
  set_tests_properties(program_big_factory PROPERTIES TIMEOUT 3600 SKIP_RETURN_CODE 77 LABELS "slow")
  # An idle node's peak memory (tests/program/idle_memory.py): what program_big_factory bounds a
  # process at, checked in seconds with no node; not in sanitizer builds (their shadow memory).
  if(NOT GZ_SANITIZE AND NOT CMAKE_C_FLAGS MATCHES "-fsanitize")
    add_test(NAME program_idle_memory
      COMMAND ${GZP_PY} ${GZP_T}/idle_memory.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/idle_memory)
    set_tests_properties(program_idle_memory PROPERTIES TIMEOUT 120 SKIP_RETURN_CODE 77)
  endif()
  # S13's check of its checks: no member reads the lying servers, so no member read is counted there.
  add_test(NAME program_slice15_blind
    COMMAND ${GZP_PY} ${GZP_T}/slice15.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/slice15_blind "" --blind)
  set_tests_properties(program_slice15_blind PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  # Slice 1.5 plan S2 (depths 2 and 3) and S3 on regtest: a member leaves alone with the host
  # stopped, its sibling after it; the host's root sweep at E - 5 through the test tool until
  # P5's recover command lands; every satoshi through tools/chain-ledger.py.
  add_test(NAME program_slice15_s23
    COMMAND ${GZP_PY} ${GZP_T}/slice15_s23.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/slice15_s23)
  set_tests_properties(program_slice15_s23 PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77)
  # Slice 1.5 plan S12 on regtest (X-2): the package-endpoint probe; a zero-fee version-3 parent
  # refused alone and accepted with its anchor-only child; the host's signed root kickoff sent
  # with its anchor-only child as one package to a 1 sat/vB node. Through gz-chain-test.
  if(TARGET gz-chain-test)
    add_test(NAME program_packages
      COMMAND ${GZP_PY} ${GZP_T}/packages.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/packages
              $<TARGET_FILE:gz-chain-test>)
    set_tests_properties(program_packages PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
    # docs/runbooks/slice-1.5-signet.md: the signet milestone set's dry run on regtest, through
    # the same driver (tools/signet-milestones.py), with the signet run's terms and timelocks.
    add_test(NAME program_signet_dryrun
      COMMAND ${GZP_PY} ${GZP_T}/signet_dryrun.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/signet_dryrun
              $<TARGET_FILE:gz-chain-test>)
    set_tests_properties(program_signet_dryrun PROPERTIES TIMEOUT 3600 SKIP_RETURN_CODE 77 LABELS "slow")
    # The driver survives a chain server going away (D-signetrun-18, -19): a host's start refused
    # (a server gone between the driver's check and the program's own), the lobby open answered
    # coins_unknown, a ledger server that hangs; S1 still ends to the satoshi, the coin paid once.
    add_test(NAME program_driver_retry
      COMMAND ${GZP_PY} ${GZP_T}/driver_retry.py regtest $<TARGET_FILE:gazpacho-test>
              ${CMAKE_CURRENT_BINARY_DIR}/driver_retry $<TARGET_FILE:gz-chain-test>)
    set_tests_properties(program_driver_retry PROPERTIES TIMEOUT 2400 SKIP_RETURN_CODE 77)
  endif()
  # The signet driver's retries without a chain: --server lists, a refused start, the lobby open's
  # coins_unknown, --start-gap-s (tests/program/driver_retry.py unit).
  add_test(NAME program_driver_retry_unit
    COMMAND ${GZP_PY} ${GZP_T}/driver_retry.py unit ${CMAKE_CURRENT_BINARY_DIR}/driver_retry_unit)
  set_tests_properties(program_driver_retry_unit PROPERTIES TIMEOUT 300)
  # This host's signet settings (tools/signet_host.py, docs/runbooks/signet-new-host.md): the node's
  # RPC, the run area and the phrase file's place, and how the driver takes them. No chain, no network.
  add_test(NAME program_signet_host
    COMMAND ${GZP_PY} ${GZP_T}/signet_host_unit.py ${CMAKE_CURRENT_BINARY_DIR}/signet_host)
  set_tests_properties(program_signet_host PROPERTIES TIMEOUT 300)
  # Signet run 3's ledger and coin-wait findings on regtest: a stranger's sweeper takes our 240-sat
  # anchor with another party's (the ledger counts only our inputs, the anchor as taken); the signet
  # backend's coin wait asks /scripthash/, as the programs' chain port does.
  add_test(NAME program_ledger_stranger_anchor
    COMMAND ${GZP_PY} ${GZP_T}/ledger_stranger_anchor.py ${CMAKE_CURRENT_BINARY_DIR}/ledger_stranger_anchor)
  set_tests_properties(program_ledger_stranger_anchor PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  # docs/CHAIN-SERVERS.md "Our own signet server": the driver's --own-esplora (our mempool-electrs
  # first, operator this-machine, the public servers after it), down to the real gz-chain's probe of
  # look-alikes on this machine. No chain, no network.
  if(TARGET gz-chain)
    add_test(NAME program_signet_own_server
      COMMAND ${GZP_PY} ${GZP_T}/signet_own_server.py $<TARGET_FILE:gz-chain>
              ${CMAKE_CURRENT_BINARY_DIR}/signet_own_server)
    set_tests_properties(program_signet_own_server PROPERTIES TIMEOUT 300)
  endif()
  # F13 (H3): the key routing follows the signing setting in force, not --member-signing; real signing.
  add_test(NAME program_keys_setting
    COMMAND ${GZP_PY} ${GZP_T}/keys_setting.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/keys_setting)
  set_tests_properties(program_keys_setting PROPERTIES TIMEOUT 600)
  # POST /wallet/address and the coins without a restart (local-api.md 18; storage 10.5), on regtest:
  # every address new, also after a restart; a coin paid after the start is seen at the next
  # block and when asked (POST /wallet/refresh).
  add_test(NAME program_wallet_address
    COMMAND ${GZP_PY} ${GZP_T}/wallet_address.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/wallet_address)
  set_tests_properties(program_wallet_address PROPERTIES TIMEOUT 600 SKIP_RETURN_CODE 77)
  # B17: chain.reorg and chain.tip on a real reorganisation (spec/diagnostics.md), on regtest.
  add_test(NAME program_diag_chain_reorg
    COMMAND ${GZP_PY} ${GZP_T}/diag_chain_reorg.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/diag_chain_reorg)
  set_tests_properties(program_diag_chain_reorg PROPERTIES TIMEOUT 300 SKIP_RETURN_CODE 77)
  # DG-T1's planted-bypass mutants: a message below gzp_net_send and a batch without do_save
  # must each fail exactly the check that exists to find it.
  # DG-T14: diag/ left, deleted, cut or replaced between two runs gives the same journal records,
  # factory messages and engine actions.
  add_test(NAME program_diag_not_input
    COMMAND ${GZP_PY} ${GZP_T}/diag_not_input.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/diag_not_input)
  set_tests_properties(program_diag_not_input PROPERTIES TIMEOUT 300)
  add_test(NAME program_diag_bypass
    COMMAND ${GZP_PY} ${GZP_T}/diag_bypass.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/diag_bypass)
  set_tests_properties(program_diag_bypass PROPERTIES TIMEOUT 300)
  # DG-T1 on a multi-process regtest run (slice 1: lobby, signing, funding, burial): the trace
  # against the journal files, bitcoind and the frame logs, with the cause chains and the key port.
  add_test(NAME program_diag_complete
    COMMAND ${GZP_PY} ${GZP_T}/diag_complete.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/diag_complete)
  set_tests_properties(program_diag_complete PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
  # Slice 1 on signet, against public servers: opt in (GZ_LIVE_TESTS=1 and GZ_SIGNET_DIR, a folder
  # kept between runs); skipped otherwise, and when the host's address holds no coin.
  add_test(NAME program_slice1_signet
    COMMAND ${GZP_PY} ${GZP_T}/slice1_signet.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/slice1_signet)
  set_tests_properties(program_slice1_signet PROPERTIES TIMEOUT 14400 SKIP_RETURN_CODE 77)
  # Every program test may start gazpacho-test with a launcher of its own:
  # the passphrase file's path and the Argon2id floor come through the
  # environment (gazpacho-test only; the harness passes the options itself).
  file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/test-passphrase "gazpacho test wallet passphrase, signet only")
  if(NOT CMAKE_VERSION VERSION_LESS 3.19)
    file(CHMOD ${CMAKE_CURRENT_BINARY_DIR}/test-passphrase PERMISSIONS OWNER_READ OWNER_WRITE)
  endif()
  # P8: the vectors header is what tools/keys_ref.py computes; T13 and T2
  # step 3, keys derived from the seed end to end (docs/notes/keys.md 10).
  add_test(NAME program_keys_join_window COMMAND ${GZP_PY} ${GZP_T}/join_window.py ${CMAKE_SOURCE_DIR})
  add_test(NAME program_keys_vectors
    COMMAND ${GZP_PY} ${CMAKE_SOURCE_DIR}/tools/keys-vectors.py --check ${GZP_T}/keys_vectors.h)
  add_test(NAME program_derived_keys
    COMMAND ${GZP_PY} ${GZP_T}/derived_keys.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/derived_keys)
  set_tests_properties(program_derived_keys PROPERTIES TIMEOUT 300)
  if(TARGET ct_keys)
    add_test(NAME program_keys_ct COMMAND ${GZP_PY} ${GZP_T}/ct_keys.py ${GZ_VALGRIND} $<TARGET_FILE:ct_keys>)
  endif()
  # The signing setting saved through the local API is in force from the next
  # start over --member-signing (review A of PR 55, H3): host and members.
  add_test(NAME program_signing_setting
    COMMAND ${GZP_PY} ${GZP_T}/signing_setting.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/signing_setting)
  set_tests_properties(program_signing_setting PROPERTIES TIMEOUT 300)
  # T14: no core probes and no old names left.
  add_test(NAME program_no_probes
    COMMAND ${GZP_PY} ${GZP_T}/no_probes.py ${CMAKE_SOURCE_DIR})
  set_tests_properties(program_api program_api_limits program_idle_lock program_two_process program_slow_peers program_restore_counter program_networks program_run_clock
                       program_release_build program_storage_failure program_loop_liveness PROPERTIES TIMEOUT 300)
  # CI runs ctest in parallel (docs/notes/ci.md). These tests pick a port with
  # free_port() (tests/program/gzp_harness.py and two copies of it): it binds
  # port 0, reads the number and closes the socket, and the program listens on
  # that number later, and again after each restart. Two such tests side by
  # side could be handed the same number in between, so they hold one lock and
  # run one after another. program_two_process holds it too: its host listens
  # on port 0, crashes, and three later hosts listen again on the number it
  # was given. The other program tests listen on port 0 and keep the socket
  # the kernel gave them, so they need no lock.
  set_tests_properties(program_envelope program_links program_loop_liveness program_lobby program_queue_peers
                       program_refusals program_resend_on_connect program_restart_slots program_start_queue
                       program_two_process program_api program_api_limits program_idle_lock program_run_clock program_conditions_start
                       PROPERTIES RESOURCE_LOCK gzp_free_port)
  if(GZ_LIVE_TESTS AND TARGET gazpacho_chain_curl)
    # Read-only: the public signet servers' block 0 and tip, the wallet's
    # first address, and a refusal of a mainnet server. Needs the network.
    add_test(NAME program_signet_check
      COMMAND ${GZP_PY} ${GZP_T}/signet_check.py $<TARGET_FILE:gazpacho-test> ${CMAKE_CURRENT_BINARY_DIR}/signet_check)
    set_tests_properties(program_signet_check PROPERTIES TIMEOUT 300 LABELS "live")
  endif()
endif()

# The unlock for every program test (see test-passphrase above).
get_property(_gzp_tests DIRECTORY PROPERTY TESTS)
foreach(_t ${_gzp_tests})
  if(_t MATCHES "^program_")
    set_property(TEST ${_t} APPEND PROPERTY ENVIRONMENT
      "GZP_TEST_PASSPHRASE_FILE=${CMAKE_CURRENT_BINARY_DIR}/test-passphrase" "GZP_TEST_KDF_FLOOR=1")
  endif()
endforeach()

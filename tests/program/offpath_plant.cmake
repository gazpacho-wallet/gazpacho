# DG-T6a's OFF-path check, its negative test (program_diag_offpath_neg): the
# plants in the real objects, made from a copy of the real source with work
# inserted at one place. -DIN=source -DOUT=copy -DWHAT=begin_loop|begin_syscall|on_loop.
# A source that no longer has the place fails the build: a plant that is
# not planted would make its case vacuous.
file(READ "${IN}" text)
if(WHAT STREQUAL "begin_loop")
  # The reviewers' plant (re-checks of PR 407): a loop of 2 M iterations on
  # 1 call in 1024, before the mode test.
  set(at "int gzd_begin(gzd_entry_t *e, gzd_type_t type, gzd_ref_t cause)\n{\n")
  set(work "    { static unsigned gzp_plant_n_; if ((++gzp_plant_n_ & 1023u) == 0) for (volatile unsigned i_ = 0; i_ < 2000000u; i_++) { } }\n")
elseif(WHAT STREQUAL "begin_syscall")
  # A system call (getpid, by its instruction) on every call, before the
  # mode test.
  set(at "int gzd_begin(gzd_entry_t *e, gzd_type_t type, gzd_ref_t cause)\n{\n")
  set(work "    { long r_ = 39; __asm__ volatile(\"syscall\" : \"+a\"(r_) : : \"rcx\", \"r11\", \"memory\"); (void)r_; }\n")
elseif(WHAT STREQUAL "on_loop")
  set(at "static inline int gzd_on(void) { ")
  set(work "for (volatile int i_ = 0; i_ < 64; i_++) { } ")
else()
  message(FATAL_ERROR "offpath_plant: unknown plant ${WHAT}")
endif()
string(FIND "${text}" "${at}" pos)
if(pos LESS 0)
  message(FATAL_ERROR "offpath_plant ${WHAT}: ${IN} no longer has the place to plant at; update offpath_plant.cmake")
endif()
string(REPLACE "${at}" "${at}${work}" text "${text}")
file(WRITE "${OUT}.tmp" "${text}")
file(COPY_FILE "${OUT}.tmp" "${OUT}" ONLY_IF_DIFFERENT)

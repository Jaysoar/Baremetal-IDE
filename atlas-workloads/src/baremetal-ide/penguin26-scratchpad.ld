/**
  * @file penguin26-scratchpad.ld
  * @brief Scratchpad-only linker variant for penguin26: everything lives in the 64 KiB MBUS scratchpad.
  *
  * Selected with -D LINKER=scratchpad (platform/<chip>/<chip>-<LINKER>.ld, see the top-level
  * CMakeLists.txt). Derived from penguin26.ld in this folder; only the memory region and the
  * default stack/heap sizes differ:
  *   - The taped-out chip has no DRAM port (WithNoMemPort); 0x80000000 is a SerialTL window that
  *     is empty when no DRAM is attached. The on-chip MBUS scratchpad is 64 KiB at 0x08000000
  *     (WithMbusScratchpad(base = 0x08000000, size = 64 * 1024) in chipyard's AbstractConfig),
  *     a cacheable, executable TLRAM, so code, data, heap and stack all go there.
  *   - Default stack 8 KiB and heap 2 KiB (penguin26.ld: 128 KiB and 1 MiB, which cannot fit).
  *     Override per target with -Wl,--defsym=__stack_size=... / __heap_size=...
  *   - The BootROM jumps to BootAddrReg (0x1000, resets to 0x80000000), so the loader must write
  *     0x08000000 there before raising MSIP.
  * The linker errors out if the program does not fit in 64 KiB.
  */

OUTPUT_ARCH("riscv")

/* Program entry point */
ENTRY(_start)

MEMORY {
  SPAD     (rwx): ORIGIN = 0x08000000, LENGTH = 64K
}

SECTIONS {
  /* Default boot hart */
  PROVIDE(__boot_hart = 0);

  /* Default stack size */
  __stack_size = DEFINED(__stack_size) ? __stack_size : 8K;
  PROVIDE(__stack_size = __stack_size);

  /* Default heap size */
  __heap_size = DEFINED(__heap_size) ? __heap_size : 2K;
  PROVIDE(__heap_size = __heap_size);
  
  /* Section containing the program */
  .text : ALIGN(4) {
    PROVIDE(__text_start = .);
    *(.text.init)
    *(.text.trap_vector)
    *(.text.unlikely .text.unlikely.*)
    *(.text.startup .text.startup.*)
    *(.text .text.*)
    *(.gnu.linkonce.t.*)
    PROVIDE(__text_end = .);
  }> SPAD
  PROVIDE(__text_load_start = LOADADDR(.text));

  /* Section containing read-only data */
  .rodata : {
    . = ALIGN(4);
    *(.rodata .rodata.*)
    *(.gnu.linkonce.r.*)
    . = ALIGN(8);
    *(.srodata.cst16)
    *(.srodata.cst8)
    *(.srodata.cst4)
    *(.srodata.cst2)
    *(.srodata .srodata.*)
  }> SPAD

  /* Section for initialized data */
  .data : ALIGN(8) {
    PROVIDE(__data_start = .);
    *(.data)
    *(.gnu.linkonce.d.*)
  }> SPAD
  
  PROVIDE(__data_load_start = LOADADDR(.data));

  /* Section for initialized small data */
  .sdata : {
    PROVIDE(__global_pointer$ = . + 0x800);
    *(.sdata .sdata.*)
    *(.gnu.linkonce.s.*)
  }> SPAD

  /* Section for initialized thread-local small data */
  .tdata : {
    PROVIDE_HIDDEN(__tdata_start = .);
    *(.tdata .tdata.*)
    *(.gnu.linkonce.td.*)
    PROVIDE_HIDDEN(__tdata_end = .);
    PROVIDE(__data_end = .);
  }> SPAD
  PROVIDE(__tdata_size = SIZEOF(.tdata));

  /* Section for zero-initialized thread-local uninitialized data */
  .tbss (NOLOAD) : ALIGN(8) {
    PROVIDE_HIDDEN(__tbss_start = .);
    PROVIDE_HIDDEN(__tbss_offset = ABSOLUTE(__tbss_start - __tdata_start));
    *(.tbss .tbss.*)
    *(.gnu.linkonce.tb.*)
    *(.tcommon)
    PROVIDE_HIDDEN(__tbss_end = .);
  }> SPAD
  PROVIDE(__tbss_size = SIZEOF(.tbss));
  
  /* Section for uninitialized data */
  .bss : ALIGN (8) {
    PROVIDE_HIDDEN(__bss_start = .);
    *(.sbss .sbss.*)
    *(.gnu.linkonce.sb.*)
    *(.bss .bss.*)
    *(.gnu.linkonce.b.*)
    *(COMMON)
    PROVIDE_HIDDEN(__bss_end = .);
  }> SPAD

  . = ALIGN (8);
  PROVIDE(__end = .);

  /* Reserve heap space */
  .heap (NOLOAD) : ALIGN(8) {
    PROVIDE_HIDDEN(__heap_start = .);
    . += __heap_size;
    PROVIDE_HIDDEN(__heap_end = .);
  }> SPAD

  /* Reserve stack space */
  .stack (NOLOAD) : ALIGN(16) {
    PROVIDE_HIDDEN(__stack_start = .);
    . += __stack_size;
    PROVIDE(__sp = .);
    PROVIDE_HIDDEN(__stack_end = .);
  }> SPAD

  PROVIDE(__stack_shift = LOG2CEIL(__stack_size));

  ASSERT(__stack_end <= 0x08010000, "penguin26-scratchpad.ld: program/heap/stack do not fit in the 64 KiB scratchpad")
  
  /* C++ exception handling information is
   * not useful with our current runtime environment,
   * and it consumes flash space. Discard it until
   * we have something that can use it
   */
  /DISCARD/ : {
    *(.eh_frame .eh_frame.*)
  }
}

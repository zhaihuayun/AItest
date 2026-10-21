MEMORY
{
  RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 2M
}

ENTRY(Reset_Handler)

SECTIONS
{
  .text :
  {
    KEEP(*(.vectors*))
    *(.text*)
    *(.rodata*)
    . = ALIGN(8);
  } > RAM

  .data :
  {
    *(.data*)
    . = ALIGN(8);
  } > RAM

  .bss :
  {
    __bss_start = .;
    *(.bss*)
    *(COMMON)
    . = ALIGN(8);
    __bss_end = .;
  } > RAM

  PROVIDE(end = __bss_end);
  ASSERT(__bss_end <= 0x201E0000, "bss overlaps stack")
}

#pragma once
#include <stdint.h>

/* Host address of address zero in a 32-bit client: a Wine for hosts that map nothing below 4GB keeps the
 * 32-bit address space in a 4GB window, elsewhere it is 0. */
extern uintptr_t client_base;

/* A pointer read from a call's arguments. The client writes its own 32-bit address. */
static inline void *
ClientPtr(const void *ptr) {
  uintptr_t address = (uintptr_t)ptr;
  if (address && !(address >> 32))
    address += client_base;
  return (void *)address;
}

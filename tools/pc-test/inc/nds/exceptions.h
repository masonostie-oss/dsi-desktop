#pragma once
typedef void (*VoidFn)(void);
void setExceptionHandler(VoidFn h);
extern s32 exceptionRegisters[];
#define CPSR_MODE_MASK 0x1F
#define CPSR_MODE_ABORT 0x17
#define CPSR_MODE_UNDEFINED 0x1B
#define getCPSR() CPSR_MODE_ABORT

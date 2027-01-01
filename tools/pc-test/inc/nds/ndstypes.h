#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
typedef volatile u8 vu8; typedef volatile u16 vu16; typedef volatile u32 vu32;
#define BIT(n) (1u << (n))
#define ALIGN(n) __attribute__((aligned(n)))
#define PACKED __attribute__((packed))
#define ITCM_CODE
#define ITCM_DATA
#define ITCM_BSS
#define DTCM_DATA
#define DTCM_BSS
#define TWL_CODE
#define TWL_BSS
#define ARM_CODE

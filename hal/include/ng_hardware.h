/*
 * This file is part of ProGearSDK.
 * Copyright (c) 2024-2025 ProGearSDK contributors
 * SPDX-License-Identifier: MIT
 */

/**
 * @file ng_hardware.h
 * @brief NeoGeo hardware register definitions and low-level access.
 *
 * Include this header to access hardware registers, VRAM macros,
 * BIOS variables, and 68000 optimization helpers.
 *
 * @section memmap Memory Map
 * - P-ROM: 0x000000 - 0x0FFFFF (1MB, banked beyond)
 * - Work RAM: 0x100000 - 0x10FFFF (64KB)
 * - BIOS RAM: 0x10F000 - 0x10FFFF (reserved)
 */

#ifndef NG_HARDWARE_H
#define NG_HARDWARE_H

#include <ng_types.h>
#include <ng_math.h>
#include <ng_color.h>
#include <ng_palette.h>

/**
 * @defgroup hardware Hardware Access
 * @ingroup hal
 * @brief NeoGeo hardware registers, VRAM, and 68000 optimizations.
 * @{
 */

/** @name Screen Dimensions */
/** @{ */

#define SCREEN_WIDTH  320 /**< Screen width in pixels */
#define SCREEN_HEIGHT 224 /**< Screen height in pixels */
/** @} */

/**
 * @name Overscan
 * A TV with a picture tube cuts off the edges of the picture, and no two of them do it alike.
 * About 5% on each side are usual. The 320 pixels fill a line of the TV and more, so the left and
 * right lose the most. Of its 240 lines the NeoGeo uses only 224, so that little is missing at the
 * top and bottom.
 *
 * - The background fills the whole screen. Others see all of it.
 * - What has to be read belongs into the safe area: text, gauges, portraits. ng_fix.h has it in
 *   tiles.
 * - Decoration at the edge has to reach further into the picture than NG_OVERSCAN_X.
 *
 * `make mame TV=1` shows a game as on such a TV.
 * @{
 */
#define NG_OVERSCAN_X 16 /**< So many pixels are usually missing at the left, and at the right */
#define NG_OVERSCAN_Y 4  /**< The same at the top, and at the bottom */

#define NG_SAFE_LEFT   24                                /**< First column of the safe area */
#define NG_SAFE_TOP    8                                 /**< First line of the safe area */
#define NG_SAFE_WIDTH  (SCREEN_WIDTH - 2 * NG_SAFE_LEFT) /**< Width of the safe area: 272 */
#define NG_SAFE_HEIGHT (SCREEN_HEIGHT - 2 * NG_SAFE_TOP) /**< Height of the safe area: 208 */
/** @} */

/** @name Hardware Registers */
/** @{ */

/* Video / LSPC registers */
#define NG_REG_LSPCMODE (*(vu16 *)0x3C0006) /**< LSPC mode (W) / raster counter (R) */
#define NG_REG_IRQACK   (*(vu16 *)0x3C000C) /**< IRQ acknowledge */

/* LSPCMODE write bits (NG_REG_LSPCMODE is write-only for mode; maintain shadow) */
#define NG_LSPC_AUTOANIM_DISABLE    0x0008 /**< Disable hardware auto-animation */
#define NG_LSPC_TIMER_ENABLE        0x0010 /**< Enable raster timer interrupt */
#define NG_LSPC_TIMER_RELOAD_WRITE  0x0020 /**< Reload timer on TIMERLOW write */
#define NG_LSPC_TIMER_RELOAD_VBLANK 0x0040 /**< Reload timer at start of VBlank */
#define NG_LSPC_TIMER_RELOAD_ZERO   0x0080 /**< Auto-reload timer when it reaches 0 */
#define NG_LSPC_TIMER_MASK          0x00F0 /**< All timer control bits */

/* System registers */
#define NG_REG_WATCHDOG (*(vu8 *)0x300001) /**< Watchdog kick (W) */
#define NG_REG_DIPSW    (*(vu8 *)0x300001) /**< DIP switches (R, active-low) */

/* System control latches (0x3A0000-0x3A001F, odd byte writes, data ignored) */
#define NG_REG_NOSHADOW   (*(vu8 *)0x3A0001) /**< Disable global screen shadow */
#define NG_REG_SHADOW     (*(vu8 *)0x3A0011) /**< Enable global screen shadow (darken) */
#define NG_REG_CRDUNLOCK1 (*(vu8 *)0x3A0005) /**< Memory card write unlock 1 */
#define NG_REG_CRDLOCK1   (*(vu8 *)0x3A0015) /**< Memory card write lock 1 */
#define NG_REG_CRDLOCK2   (*(vu8 *)0x3A0007) /**< Memory card write lock 2 */
#define NG_REG_CRDUNLOCK2 (*(vu8 *)0x3A0017) /**< Memory card write unlock 2 */
#define NG_REG_SRAMLOCK   (*(vu8 *)0x3A000D) /**< MVS Backup RAM write lock */
#define NG_REG_SRAMUNLOCK (*(vu8 *)0x3A001D) /**< MVS Backup RAM write unlock */
#define NG_REG_PALBANK1   (*(vu8 *)0x3A000F) /**< Select Palette RAM Bank 1 */
#define NG_REG_PALBANK0   (*(vu8 *)0x3A001F) /**< Select Palette RAM Bank 0 (default) */

/* MVS NEO-I0 coin counter & lockout registers (odd byte writes, data ignored) */
#define NG_REG_RESETCC1 (*(vu8 *)0x380061) /**< Deactivate coin counter 1 */
#define NG_REG_RESETCC2 (*(vu8 *)0x380063) /**< Deactivate coin counter 2 */
#define NG_REG_RESETCL1 (*(vu8 *)0x380065) /**< Disable coin lockout 1 */
#define NG_REG_RESETCL2 (*(vu8 *)0x380067) /**< Disable coin lockout 2 */
#define NG_REG_SETCC1   (*(vu8 *)0x3800E1) /**< Activate coin counter 1 */
#define NG_REG_SETCC2   (*(vu8 *)0x3800E3) /**< Activate coin counter 2 */
#define NG_REG_SETCL1   (*(vu8 *)0x3800E5) /**< Enable coin lockout 1 */
#define NG_REG_SETCL2   (*(vu8 *)0x3800E7) /**< Enable coin lockout 2 */

/* Input registers (directly mapped, active-low) */
#define NG_REG_P1CNT    (*(vu8 *)0x300000) /**< Player 1 controller: UDLRABCD */
#define NG_REG_P2CNT    (*(vu8 *)0x340000) /**< Player 2 controller: UDLRABCD */
#define NG_REG_STATUS_A (*(vu8 *)0x320001) /**< Status A: Coin1, Coin2, Service */
#define NG_REG_STATUS_B (*(vu8 *)0x380000) /**< Status B: Start/Select, MemCard, MVS */

/* Audio registers (68k/Z80 communication) */
#define NG_REG_SOUND       (*(vu8 *)0x320000) /**< Sound cmd (W) / reply (R) */
#define NG_REG_SOUND_REPLY (*(vu8 *)0x320001) /**< Z80 reply (read only) */

/* Palette RAM */
#define NG_REG_BACKDROP (*(vu16 *)0x401FFE) /**< Backdrop color */
/** @} */

/** @name VRAM Optimization
 *
 *  These macros implement the optimization from the NeoGeo dev wiki:
 *  Using indexed addressing with a base register is faster than
 *  absolute long addressing for consecutive VRAM operations.
 *
 *  "move.w X,d(An)" loads faster than "move.w X,xxx.L"
 *
 *  Usage:
 *  @code
 *  NG_VRAM_DECLARE_BASE();              // Declare and load base register
 *  NG_VRAM_SET_MOD_FAST(1);             // Set auto-increment
 *  NG_VRAM_SET_ADDR_FAST(0x7000);       // Set address
 *  NG_VRAM_WRITE_FAST(tile_data);       // Write data (auto-increments)
 *  @endcode
 */
/** @{ */

/** Base address of VRAM registers (VRAMADDR at +0, VRAMDATA at +2, VRAMMOD at +4) */
#define NG_VRAM_BASE 0x3C0000

/**
 * Declare and initialize the VRAM base register.
 * Call once at the start of a function that does multiple VRAM operations.
 * GCC allocates an address register (preferring caller-saved a0/a1 when free)
 * for indexed VRAM accesses.
 */
#ifdef __CPPCHECK__
#define NG_VRAM_DECLARE_BASE() volatile u16 *_ng_vram_base = (volatile u16 *)NG_VRAM_BASE
#else
#define NG_VRAM_DECLARE_BASE()   \
    volatile u16 *_ng_vram_base; \
    __asm__("lea 0x3C0000, %0" : "=a"(_ng_vram_base))
#endif

/**
 * Set VRAM address using indexed addressing (faster than absolute).
 * Requires NG_VRAM_DECLARE_BASE() to be called first.
 */
#define NG_VRAM_SET_ADDR_FAST(addr) (_ng_vram_base[0] = (u16)(addr))

/**
 * Write to VRAM data register using indexed addressing.
 * Address auto-increments by VRAMMOD after each write.
 */
#define NG_VRAM_WRITE_FAST(data) (_ng_vram_base[1] = (u16)(data))

/**
 * Read from VRAM data register using indexed addressing.
 */
#define NG_VRAM_READ_FAST() (_ng_vram_base[1])

/**
 * Set VRAM auto-increment modifier using indexed addressing.
 */
#define NG_VRAM_SET_MOD_FAST(mod) (_ng_vram_base[2] = (u16)(mod))

/**
 * Combined: set address and modifier in sequence (common pattern).
 */
#define NG_VRAM_SETUP_FAST(addr, mod)   \
    do {                                \
        _ng_vram_base[0] = (u16)(addr); \
        _ng_vram_base[2] = (u16)(mod);  \
    } while (0)

/**
 * Write N consecutive zero words to VRAM (optimized clear).
 * Uses DBF loop for minimal overhead.
 * @param count Number of words to write (1-65536)
 */
#ifdef __CPPCHECK__
/* cppcheck-compatible fallback */
#define NG_VRAM_CLEAR_FAST(count)              \
    do {                                       \
        for (u16 _i = 0; _i < (count); _i++) { \
            _ng_vram_base[1] = 0;              \
        }                                      \
    } while (0)
#else
/* Avoid CLR.W on 68000 VRAM: CLR performs a dummy read before writing 0,
 * wasting bus cycles and issuing a spurious read to VRAMDATA. */
#define NG_VRAM_CLEAR_FAST(count)                                    \
    do {                                                             \
        u16 _ng_n = (u16)(count);                                    \
        if (_ng_n) { /* count 0 would underflow dbf to 65536 */      \
            u16 _cnt = (u16)(_ng_n - 1);                             \
            u16 _zero;                                               \
            __asm__ volatile("moveq #0, %[zero]\n\t"                 \
                             "1:\n\t"                                \
                             "    move.w %[zero], 2(%[base])\n\t"    \
                             "    dbf %[cnt], 1b\n\t"                \
                             : [cnt] "+d"(_cnt), [zero] "=&d"(_zero) \
                             : [base] "a"(_ng_vram_base)             \
                             : "memory");                            \
        }                                                            \
    } while (0)
#endif

/**
 * Write N consecutive copies of a value to VRAM (optimized fill).
 * Uses DBF loop for minimal overhead.
 * @param value Word value to write
 * @param count Number of words to write (1-65536)
 */
#ifdef __CPPCHECK__
/* cppcheck-compatible fallback */
#define NG_VRAM_FILL_FAST(value, count)        \
    do {                                       \
        u16 _val = (u16)(value);               \
        for (u16 _i = 0; _i < (count); _i++) { \
            _ng_vram_base[1] = _val;           \
        }                                      \
    } while (0)
#else
#define NG_VRAM_FILL_FAST(value, count)                                   \
    do {                                                                  \
        u16 _ng_n = (u16)(count);                                         \
        if (_ng_n) { /* count 0 would underflow dbf to 65536 */           \
            u16 _val = (u16)(value);                                      \
            u16 _cnt = (u16)(_ng_n - 1);                                  \
            __asm__ volatile("1:\n\t"                                     \
                             "    move.w %[val], 2(%[base])\n\t"          \
                             "    dbf %[cnt], 1b\n\t"                     \
                             : [cnt] "+d"(_cnt)                           \
                             : [base] "a"(_ng_vram_base), [val] "d"(_val) \
                             : "memory");                                 \
        }                                                                 \
    } while (0)
#endif
/** @} */

/** @name BIOS Variables */
/** @{ */

#define NG_BIOS_SYSTEM_MODE (*(vu8 *)0x10FD80) /**< System mode */
#define NG_BIOS_MVS_FLAG    (*(vu8 *)0x10FD82) /**< 0=AES, 0x80=MVS */
#define NG_BIOS_COUNTRY     (*(vu8 *)0x10FD83) /**< 0=Japan, 1=USA, 2=Europe */
/** @} */

/** @name System Functions */
/** @{ */

/**
 * Wait for the start of the next vertical blank.
 *
 * If a VBlank already passed since the last call, the frame took too long.
 * That counts as one lag frame, and the wait is for the following VBlank, so
 * the caller always resumes at the start of the blanking period.
 */
void NGWaitVBlank(void);

/** Set by the VBlank interrupt, cleared by NGWaitVBlank() */
extern volatile u8 ng_vblank_flag;

/** Number of times NGWaitVBlank() was called too late */
extern volatile u32 ng_lag_count;

/**
 * Get how many frames missed their VBlank since boot.
 * @return Lag frame count
 */
static inline u32 NGGetLagCount(void) {
    return ng_lag_count;
}

/** Monotonic 32-bit VBlank counter (incremented every VBlank in crt0.s) */
extern volatile u32 ng_frame_count;

/**
 * Get monotonic VBlank frame counter.
 * @return Total VBlank interrupts since boot
 */
static inline u32 NGGetFrameCount(void) {
    return ng_frame_count;
}

/** VBlanks since the program last showed that it is still running */
extern volatile u8 ng_unattended_frames;

/**
 * Kick the watchdog timer, which resets the console if the program hangs.
 *
 * NGWaitVBlank() does it, and the VBlank interrupt goes on for about 4 seconds
 * after that. Only code that runs longer without waiting for a VBlank, such as a
 * long calculation while loading, must call this now and then.
 */
static inline void NGWatchdogKick(void) {
    ng_unattended_frames = 0;
    NG_REG_WATCHDOG = 0;
}

/**
 * Read current LSPC raster line counter (0-511).
 * Bits 15-7 of REG_LSPCMODE read return the current vertical beam position
 * (visible active area on NTSC starts around line 0x110 = 272).
 * @return 9-bit hardware raster line counter
 */
static inline u16 NGSystemGetRasterLine(void) {
    return (u16)(NG_REG_LSPCMODE >> 7);
}

/**
 * Check if the NeoGeo LSPC is running in PAL (50Hz) mode.
 * @return 1 if PAL (50Hz), 0 if NTSC (60Hz)
 */
static inline u8 NGSystemIsPAL(void) {
    return (u8)((NG_REG_LSPCMODE >> 3) & 1);
}

/**
 * Read current hardware auto-animation counter (0-7).
 * @return 3-bit hardware auto-animation frame index
 */
static inline u8 NGAutoAnimGetCounter(void) {
    return (u8)(NG_REG_LSPCMODE & 7);
}

/**
 * Set hardware auto-animation speed (frames per step, 0-255).
 * Writes through the LSPCMODE software shadow so timer bits are preserved.
 * @param speed Number of frames minus 1 per auto-animation step (0 = fastest)
 */
void NGAutoAnimSetSpeed(u8 speed);

/**
 * Enable or disable hardware sprite auto-animation.
 * Writes through the LSPCMODE software shadow so timer bits are preserved.
 * @param disabled 1 to freeze auto-animation, 0 to run normally
 */
void NGAutoAnimSetDisable(u8 disabled);
/** @} */

/** @name 68000 Optimization Helpers
 *
 *  These helpers implement optimizations from the NeoGeo dev wiki:
 *  - MOVEQ #0,Dn is faster than CLR.L Dn (saves 2 cycles)
 *  - SUB.L An,An is faster than MOVE.L #0,An (saves 4 cycles)
 *  - ADD.W Dn,Dn is faster than LSL.W #1,Dn (saves 4 cycles)
 *  - `LEA d(An),An` is faster than `ADDA.W #d,An` for small constants
 */
/** @{ */

/**
 * Clear a data register to zero using MOVEQ (faster than CLR).
 * Saves 2 cycles compared to clr.l.
 */
#ifdef __CPPCHECK__
#define NG_CLEAR_D(reg) ((reg) = 0)
#else
#define NG_CLEAR_D(reg) __asm__ volatile("moveq #0, %0" : "=d"(reg))
#endif

/**
 * Clear an address register to zero using SUB (faster than MOVE #0).
 * Saves 4 cycles compared to move.l #0,An.
 */
#ifdef __CPPCHECK__
#define NG_CLEAR_A(reg) ((reg) = 0)
#else
#define NG_CLEAR_A(reg) __asm__ volatile("sub.l %0, %0" : "=a"(reg))
#endif

/**
 * Multiply by 2 using ADD (faster than LSL #1).
 * Saves 4 cycles compared to lsl.w #1.
 */
#ifdef __CPPCHECK__
#define NG_MUL2_W(val) ((val) = (val) * 2)
#else
#define NG_MUL2_W(val) __asm__ volatile("add.w %0, %0" : "+d"(val))
#endif

/**
 * Multiply by 2 for 32-bit value using ADD (faster than LSL #1).
 * Saves 4 cycles compared to lsl.l #1.
 */
#ifdef __CPPCHECK__
#define NG_MUL2_L(val) ((val) = (val) * 2)
#else
#define NG_MUL2_L(val) __asm__ volatile("add.l %0, %0" : "+d"(val))
#endif

/**
 * Multiply by 4 using two ADDs (faster than LSL #2).
 * Saves 2 cycles compared to lsl.w #2.
 */
#ifdef __CPPCHECK__
#define NG_MUL4_W(val) ((val) = (val) * 4)
#else
#define NG_MUL4_W(val)                  \
    __asm__ volatile("add.w %0, %0\n\t" \
                     "add.w %0, %0"     \
                     : "+d"(val))
#endif

/**
 * Fast 16-bit unsigned multiply using hardware MULU.
 * The 68000 MULU takes 38-70 cycles but is faster than
 * software multiplication for larger values.
 * Result is 32-bit (low word in d0, high word preserved).
 */
#ifdef __CPPCHECK__
#define NG_MULU16(a, b, result) ((result) = (u32)(a) * (u32)(b))
#else
#define NG_MULU16(a, b, result) \
    __asm__ volatile("mulu.w %2, %0" : "=d"(result) : "0"((u16)(a)), "d"((u16)(b)))
#endif

/**
 * Fast 16-bit unsigned divide using hardware DIVU.
 * The 68000 DIVU takes 38-140 cycles.
 * @param dividend 32-bit dividend
 * @param divisor 16-bit divisor
 * @param quotient Result: 16-bit quotient
 * @param remainder Result: 16-bit remainder (in upper word)
 */
#ifdef __CPPCHECK__
#define NG_DIVU16(dividend, divisor, quotient, remainder) \
    do {                                                  \
        quotient = (u16)((dividend) / (divisor));         \
        remainder = (u16)((dividend) % (divisor));        \
    } while (0)
#else
#define NG_DIVU16(dividend, divisor, quotient, remainder)                     \
    do {                                                                      \
        u32 _tmp = (u32)(dividend);                                           \
        __asm__ volatile("divu.w %1, %0" : "+d"(_tmp) : "d"((u16)(divisor))); \
        quotient = (u16)_tmp;                                                 \
        remainder = (u16)(_tmp >> 16);                                        \
    } while (0)
#endif
/** @} */

/** @name Optimization Guidelines */
/** @{ */
/**
 *  ## VRAM Access
 *  - Use NG_VRAM_DECLARE_BASE() and NG_VRAM_*_FAST macros for multiple
 *    consecutive VRAM operations. Indexed addressing (d(An)) is faster
 *    than absolute long addressing (xxx.L).
 *  - Batch VRAM writes when possible. Set VRAMMOD once, then write
 *    multiple values without re-setting the address.
 *
 *  ## Register Operations
 *  - Use MOVEQ #0,Dn instead of CLR.L Dn (2 cycles faster)
 *  - Use SUB.L An,An instead of MOVE.L #0,An (4 cycles faster)
 *  - Use ADD Dn,Dn instead of LSL #1,Dn (4 cycles faster)
 *  - Post-increment (An)+ is faster than pre-decrement -(An) except for MOVE
 *
 *  ## Loops
 *  - Use DBF for countdown loops (decrement and branch if not -1)
 *  - Unroll tight loops when iteration count is small and known
 *  - Move invariant calculations outside loops
 *
 *  ## Comparisons
 *  - For small constants (-128 to +127), load into register first
 *  - Use SUBQ/ADDQ (-8 to +8) instead of CMP when value can be modified
 *
 *  ## Multiplication
 *  - 68000 MULU.W takes 38-70 cycles (faster for larger multiplicands)
 *  - For power-of-2 multiplies, use shifts or ADD chains
 *  - For multiply by 3: ADD + original (x*3 = x*2 + x)
 *
 *  ## Memory Access
 *  - Word/long access must be aligned to even addresses
 *  - First element access is faster than subsequent elements
 *  - Use MOVEM for saving/restoring multiple registers
 */
/** @} */

/** @} */ /* end of hardware group */

#endif /* NG_HARDWARE_H */

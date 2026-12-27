/** @file

  Copyright (c) 2011-2017, ARM Limited. All rights reserved.

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/

#include <PiPei.h>

#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugAgentLib.h>
#include <Library/PrePiLib.h>
#include <Library/PrintLib.h>
#include <Library/PrePiHobListPointerLib.h>
#include <Library/TimerLib.h>
#include <Library/PerformanceLib.h>

#include <Ppi/GuidedSectionExtraction.h>
#include <Ppi/ArmMpCoreInfo.h>
#include <Ppi/SecPerformance.h>

#include <Configuration/OppoA31BootInfo.h>

#include "PrePi.h"

#define MTK_WDT_MODE         0x10007000ULL
#define MTK_WDT_MODE_KEY     0x22000000U
#define MTK_WDT_MODE_ENABLE  0x00000001U

/* Verified from Oppo A31 kernel-4.9 mt6765.dts + ddp_reg_ovl.h */
#define DISP_OVL0_BASE          0x1400B000ULL
#define DISP_OVL0_2L_BASE       0x1400C000ULL
#define DISP_REG_OVL_SRC_CON    0x02CUL
#define DISP_REG_OVL_L0_CON     0x030UL
#define DISP_REG_OVL_L0_SIZE    0x038UL
#define DISP_REG_OVL_L0_PITCH   0x044UL
#define DISP_REG_OVL_L0_ADDR    0xF40UL
#define DISP_OVL_LAYER_STRIDE   0x020UL

#define OVL_L_CON_APHA_MASK     0x000000FFU
#define OVL_L_CON_AEN           (1U << 8)
#define OVL_L_CON_SKEN          (1U << 30)
#define OVL_L_CON_DKEN          (1U << 31)

#define FDT_MAGIC       0xD00DFEEDU
#define FDT_BEGIN_NODE  1U
#define FDT_END_NODE    2U
#define FDT_PROP        3U
#define FDT_NOP         4U
#define FDT_END         9U

#define DEFAULT_FB_WIDTH   720U
#define DEFAULT_FB_HEIGHT  1600U
#define DEFAULT_FB_STRIDE  736U

#define STOCK_TAGS_ADDR    0x47880000ULL

VOID EFIAPI ProcessLibraryConstructorList(VOID);

STATIC UINT32 Be32(CONST UINT8 *P)
{
  return ((UINT32)P[0] << 24) | ((UINT32)P[1] << 16) |
         ((UINT32)P[2] << 8)  | (UINT32)P[3];
}

STATIC UINT32 Le32(CONST UINT8 *P)
{
  return (UINT32)P[0] | ((UINT32)P[1] << 8) |
         ((UINT32)P[2] << 16) | ((UINT32)P[3] << 24);
}

STATIC UINT64 Le64(CONST UINT8 *P)
{
  return (UINT64)Le32(P) | ((UINT64)Le32(P + 4) << 32);
}

STATIC BOOLEAN StrEq(CONST CHAR8 *A, CONST CHAR8 *B)
{
  while (*A && *B) {
    if (*A != *B) {
      return FALSE;
    }
    A++;
    B++;
  }
  return (*A == '\0' && *B == '\0');
}

STATIC UINT32 Align4(UINT32 V)
{
  return (V + 3U) & ~3U;
}

STATIC BOOLEAN IsValidDram(UINT64 Addr)
{
  return (Addr >= 0x40000000ULL && Addr < 0x1C0000000ULL && (Addr & 3ULL) == 0);
}

/*
 * Priority 1: Read the live active framebuffer directly from MT6765 OVL0 / OVL0_2L.
 * LK has M4U/IOMMU disabled, so Lx_ADDR holds the exact physical DRAM address being scanned out.
 */
STATIC BOOLEAN ProbeOvl(
  UINT64 Base,
  UINT32 SourceId,
  UINT32 *OutSrcCon,
  UINT64 *OutFbBase,
  UINT32 *OutFbSize,
  UINT32 *OutW,
  UINT32 *OutH,
  UINT32 *OutStride
  )
{
  UINT32 SrcCon = *(volatile UINT32 *)(UINTN)(Base + DISP_REG_OVL_SRC_CON);
  *OutSrcCon = SrcCon;

  for (UINT32 Layer = 0; Layer < 4; Layer++) {
    if ((SrcCon & (1U << Layer)) == 0) {
      continue;
    }
    UINT32 SizeReg  = *(volatile UINT32 *)(UINTN)(Base + DISP_REG_OVL_L0_SIZE  + Layer * DISP_OVL_LAYER_STRIDE);
    UINT32 PitchReg = *(volatile UINT32 *)(UINTN)(Base + DISP_REG_OVL_L0_PITCH + Layer * DISP_OVL_LAYER_STRIDE);
    UINT32 AddrReg  = *(volatile UINT32 *)(UINTN)(Base + DISP_REG_OVL_L0_ADDR  + Layer * DISP_OVL_LAYER_STRIDE);

    UINT32 W = SizeReg & 0x1FFFU;
    UINT32 H = (SizeReg >> 16) & 0x1FFFU;
    UINT32 PitchBytes = PitchReg & 0xFFFFU;

    if (IsValidDram((UINT64)AddrReg) && W >= 320 && H >= 480 && PitchBytes >= W * 4U && PitchBytes <= 8192U) {
      /*
       * Force opaque BGRX/RGBX scanout: LK leaves L0..L3 enabled (SRC_CON=0xF) and may leave
       * per-pixel alpha (AEN=1) enabled on L0. Windows GDI/conhost/setup.exe often leaves
       * GOP byte 3 (Reserved) as 0x00, which OVL0 then renders as transparent -> PURE BLACK!
       */
      volatile UINT32 *ConReg = (volatile UINT32 *)(UINTN)(Base + DISP_REG_OVL_L0_CON + Layer * DISP_OVL_LAYER_STRIDE);
      UINT32 Con = *ConReg;
      Con &= ~(OVL_L_CON_AEN | OVL_L_CON_SKEN | OVL_L_CON_DKEN | OVL_L_CON_APHA_MASK);
      Con |= 0xFFU;
      *ConReg = Con;
      *(volatile UINT32 *)(UINTN)(Base + DISP_REG_OVL_SRC_CON) = (1U << Layer);

      *OutFbBase = (UINT64)AddrReg;
      *OutW      = W;
      *OutH      = H;
      *OutStride = PitchBytes / 4U;
      *OutFbSize = PitchBytes * H;
      (VOID)SourceId;
      return TRUE;
    }
  }
  return FALSE;
}

/*
 * Priority 2/3: Parse MediaTek LK's /chosen framebuffer properties:
 *   - atag,videolfb (little-endian struct tag_video_lfb: u64 fb_base, u32 islcmfound, u32 fps, u32 vram)
 *   - atag,videolfb-fb_base_l / fb_base_h / vramSize (big-endian u32s)
 */
STATIC UINT32 ReadLkFbFromFdt(UINT64 FdtBase, UINT64 *OutFbBase, UINT32 *OutFbSize)
{
  *OutFbBase = 0;
  *OutFbSize = 0;

  if (!IsValidDram(FdtBase)) {
    return 0;
  }

  CONST UINT8 *Fdt = (CONST UINT8 *)(UINTN)FdtBase;
  if (Be32(Fdt) != FDT_MAGIC) {
    return 0;
  }

  UINT32 TotalSize   = Be32(Fdt + 4);
  UINT32 OffStruct   = Be32(Fdt + 8);
  UINT32 OffStrings  = Be32(Fdt + 12);
  UINT32 SizeStruct  = Be32(Fdt + 36);
  UINT32 SizeStrings = Be32(Fdt + 32);

  if (TotalSize < 64 || TotalSize > 0x01000000U ||
      OffStruct + SizeStruct > TotalSize ||
      OffStrings + SizeStrings > TotalSize) {
    return 0;
  }

  CONST UINT8 *Dt  = Fdt + OffStruct;
  CONST CHAR8 *Str = (CONST CHAR8 *)(Fdt + OffStrings);
  UINT32 Pos = 0;
  INT32 Depth = 0;
  INT32 ChosenDepth = -1;
  UINT32 FbLow = 0, FbHigh = 0, Vram = 0;
  UINT64 StructFb = 0;
  UINT32 StructVram = 0;

  while (Pos + 4 <= SizeStruct) {
    UINT32 Token = Be32(Dt + Pos);
    Pos += 4;
    if (Token == FDT_BEGIN_NODE) {
      CONST CHAR8 *Name = (CONST CHAR8 *)(Dt + Pos);
      UINT32 Len = 0;
      while (Pos + Len < SizeStruct && Name[Len] != '\0') {
        Len++;
      }
      if (Depth == 1 && StrEq(Name, "chosen")) {
        ChosenDepth = Depth;
      }
      Depth++;
      Pos += Align4(Len + 1);
    } else if (Token == FDT_END_NODE) {
      Depth--;
      if (Depth == ChosenDepth) {
        ChosenDepth = -1;
      }
    } else if (Token == FDT_PROP) {
      if (Pos + 8 > SizeStruct) {
        break;
      }
      UINT32 PropLen = Be32(Dt + Pos);
      UINT32 NameOff = Be32(Dt + Pos + 4);
      Pos += 8;
      if (Pos + PropLen > SizeStruct) {
        break;
      }
      if (ChosenDepth >= 0 && NameOff < SizeStrings) {
        CONST CHAR8 *PropName = Str + NameOff;
        if (StrEq(PropName, "atag,videolfb") && PropLen >= 20) {
          StructFb   = Le64(Dt + Pos);
          StructVram = Le32(Dt + Pos + 16);
        } else if (PropLen == 4) {
          if (StrEq(PropName, "atag,videolfb-fb_base_l")) {
            FbLow = Be32(Dt + Pos);
          } else if (StrEq(PropName, "atag,videolfb-fb_base_h")) {
            FbHigh = Be32(Dt + Pos);
          } else if (StrEq(PropName, "atag,videolfb-vramSize")) {
            Vram = Be32(Dt + Pos);
          }
        }
      }
      Pos += Align4(PropLen);
    } else if (Token == FDT_NOP) {
      continue;
    } else {
      break;
    }
  }

  if (IsValidDram(StructFb)) {
    *OutFbBase = StructFb;
    *OutFbSize = (StructVram >= 0x00400000U && StructVram <= 0x04000000U) ? StructVram : 0x01000000U;
    return 3;
  }

  UINT64 Base = ((UINT64)FbHigh << 32) | (UINT64)FbLow;
  if (IsValidDram(Base)) {
    *OutFbBase = Base;
    *OutFbSize = (Vram >= 0x00400000U && Vram <= 0x04000000U) ? Vram : 0x01000000U;
    return 4;
  }
  return 0;
}

STATIC VOID BusyDelay(UINT64 Loops)
{
  volatile UINT64 I;
  for (I = 0; I < Loops; I++) {
  }
}

STATIC VOID DrawBand(volatile OPPO_A31_BOOT_INFO *Info, UINT32 BandIndex, UINT32 BgraColor)
{
  if (Info->FbBase == 0 || Info->FbStride == 0 || Info->FbHeight < 4) {
    return;
  }
  UINT32 BandH  = Info->FbHeight / 4U;
  UINT32 StartY = BandIndex * BandH;
  UINT32 EndY   = (BandIndex == 3U) ? Info->FbHeight : (StartY + BandH);
  UINT32 *Base  = (UINT32 *)(UINTN)Info->FbBase;

  for (UINT32 Y = StartY; Y < EndY; Y++) {
    UINT32 *Row = Base + (Y * Info->FbStride);
    for (UINT32 X = 0; X < Info->FbWidth; X++) {
      Row[X] = BgraColor;
    }
  }
  WriteBackInvalidateDataCacheRange(
      (VOID *)(Base + (StartY * Info->FbStride)),
      (EndY - StartY) * Info->FbStride * sizeof(UINT32));
}

STATIC VOID DisableMtkWdt(UINT32 *OutBefore)
{
  volatile UINT32 *WdtMode = (volatile UINT32 *)(UINTN)MTK_WDT_MODE;
  UINT32 Val = *WdtMode;
  *OutBefore = Val;
  *WdtMode = (Val & ~MTK_WDT_MODE_ENABLE) | MTK_WDT_MODE_KEY;
}

VOID UartInit(VOID)
{
  SerialPortInitialize();

  DEBUG((EFI_D_INFO, "\nEDK II on MediaTek MT6765 (Oppo A31 CPH2015)\n"));
  DEBUG(
      (EFI_D_INFO, "Firmware version %s built %a %a\n\n",
       (CHAR16 *)PcdGetPtr(PcdFirmwareVersionString), __TIME__, __DATE__));
}

VOID Main (IN  UINT64  StartTimeStamp)
{
  EFI_HOB_HANDOFF_INFO_TABLE  *HobList;
  EFI_STATUS                  Status;
  volatile OPPO_A31_BOOT_INFO *Info = OPPO_A31_BOOT_INFO_PTR;

  UINTN MemoryBase     = 0;
  UINTN MemorySize     = 0;
  UINTN UefiMemoryBase = 0;
  UINTN UefiMemorySize = 0;
  UINTN StacksBase     = 0;
  UINTN StacksSize     = 0;

  ArmEnableVFP();
  ArmEnableBranchPrediction();

  MemoryBase     = FixedPcdGet64(PcdSystemMemoryBase);
  MemorySize     = FixedPcdGet64(PcdSystemMemorySize);
  UefiMemoryBase = FixedPcdGet64(PcdUefiMemPoolBase);
  UefiMemorySize = FixedPcdGet32(PcdUefiMemPoolSize);
  StacksSize     = FixedPcdGet32(PcdPrePiStackSize);
  StacksBase     = UefiMemoryBase + UefiMemorySize - StacksSize;

  // Stage 2: Entering MemoryPeim / MMU setup (no full-screen color stripe)
  Info->Stage = 2;

  HobList = HobConstructor(
      (VOID *)UefiMemoryBase, UefiMemorySize, (VOID *)UefiMemoryBase,
      (VOID *)StacksBase);
  PrePeiSetHobList (HobList);

  InvalidateDataCacheRange(
      (VOID *)(UINTN)PcdGet64(PcdFdBaseAddress), PcdGet32(PcdFdSize));

  Status = MemoryPeim(UefiMemoryBase, UefiMemorySize);
  if (EFI_ERROR(Status)) {
    CpuDeadLoop();
  }

  // Stage 3: MMU configured cleanly!
  Info->Stage = 3;

  UartInit();

  BuildStackHob ((UINTN)StacksBase, StacksSize);
  BuildCpuHob (40, PcdGet8 (PcdPrePiCpuIoSize));
  SetBootMode (BOOT_WITH_FULL_CONFIGURATION);

  Status = PlatformPeim ();
  ASSERT_EFI_ERROR (Status);

  ProcessLibraryConstructorList ();

  Status = DecompressFirstFv ();
  ASSERT_EFI_ERROR (Status);

  // Stage 4: FV decompressed, jumping to DXE Core!
  Info->Stage = 4;

  Status = LoadDxeCoreFromFv (NULL, 0);
  ASSERT_EFI_ERROR (Status);
}

VOID
CEntryPoint (IN UINT64 FdtBase)
{
  UINT32 WdtBefore = 0;
  UINT32 Ovl0SrcCon = 0, Ovl02lSrcCon = 0;
  UINT64 FbBase = 0;
  UINT32 FbSize = 0;
  UINT32 FbW = DEFAULT_FB_WIDTH;
  UINT32 FbH = DEFAULT_FB_HEIGHT;
  UINT32 FbStride = DEFAULT_FB_STRIDE;
  UINT32 FbSource = 0;
  UINT64 CurrentEl = 0;

  // 1. Disable MediaTek WDT immediately.
  DisableMtkWdt(&WdtBefore);

  // 2. Discover live framebuffer: OVL0 -> OVL0_2L -> FDT(x0) -> FDT(tags_addr).
  if (ProbeOvl(DISP_OVL0_BASE, 1, &Ovl0SrcCon, &FbBase, &FbSize, &FbW, &FbH, &FbStride)) {
    FbSource = 1;
  } else if (ProbeOvl(DISP_OVL0_2L_BASE, 2, &Ovl02lSrcCon, &FbBase, &FbSize, &FbW, &FbH, &FbStride)) {
    FbSource = 2;
  } else {
    FbSource = ReadLkFbFromFdt(FdtBase, &FbBase, &FbSize);
    if (FbSource == 0) {
      FbSource = ReadLkFbFromFdt(STOCK_TAGS_ADDR, &FbBase, &FbSize);
    }
  }

  __asm__ volatile ("mrs %0, CurrentEL" : "=r"(CurrentEl));

  // 3. Record diagnostics in reserved ram_console (0x47C80000).
  volatile OPPO_A31_BOOT_INFO *Info = OPPO_A31_BOOT_INFO_PTR;
  Info->Magic       = OPPO_A31_BOOT_INFO_MAGIC;
  Info->Stage       = 1;
  Info->FdtBase     = FdtBase;
  Info->FbBase      = FbBase;
  Info->FbSize      = FbSize;
  Info->FbWidth     = FbW;
  Info->FbHeight    = FbH;
  Info->FbStride    = FbStride;
  Info->FbSource    = FbSource;
  Info->CurrentEl   = (UINT32)(CurrentEl >> 2);
  Info->WdtBefore   = WdtBefore;
  Info->Ovl0SrcCon  = Ovl0SrcCon;
  Info->Ovl02lSrcCon = Ovl02lSrcCon;
  Info->GopReady    = 0;

  // Stage 1: Clear live framebuffer to crisp black instead of red/yellow bands.
  if (Info->FbBase != 0 && Info->FbStride != 0 && Info->FbHeight > 0) {
    UINTN FbBytes = (UINTN)Info->FbStride * (UINTN)Info->FbHeight * sizeof(UINT32);
    SetMem((VOID *)(UINTN)Info->FbBase, FbBytes, 0);
    WriteBackInvalidateDataCacheRange((VOID *)(UINTN)Info->FbBase, FbBytes);
  }
  (VOID)DrawBand;
  (VOID)BusyDelay;

  Main(0);
}

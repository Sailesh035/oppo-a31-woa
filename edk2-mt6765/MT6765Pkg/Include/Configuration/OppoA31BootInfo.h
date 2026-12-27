#ifndef _OPPO_A31_BOOT_INFO_H_
#define _OPPO_A31_BOOT_INFO_H_

#include <Base.h>

/* Stored in stock-reserved ram_console region (0x47C80000..0x47C90000). */
#define OPPO_A31_BOOT_INFO_ADDR   0x47C80000ULL
#define OPPO_A31_BOOT_INFO_MAGIC  0xA31B0070U

typedef struct {
  UINT32 Magic;
  UINT32 Stage;
  UINT64 FdtBase;
  UINT64 FbBase;
  UINT32 FbSize;
  UINT32 FbWidth;
  UINT32 FbHeight;
  UINT32 FbStride;      /* pixels per row */
  UINT32 FbSource;      /* 1=OVL0, 2=OVL0_2L, 3=atag,videolfb, 4=videolfb-fb_base_l */
  UINT32 CurrentEl;
  UINT32 WdtBefore;
  UINT32 Ovl0SrcCon;
  UINT32 Ovl02lSrcCon;
  UINT32 GopReady;      /* Set to 1 by SimpleFbDxe so FrameBufferSerialPortLib yields screen */
} OPPO_A31_BOOT_INFO;

STATIC_ASSERT(sizeof(OPPO_A31_BOOT_INFO) <= 0x1000, "Boot info must fit in ram_console");

#define OPPO_A31_BOOT_INFO_PTR ((volatile OPPO_A31_BOOT_INFO *)(UINTN)OPPO_A31_BOOT_INFO_ADDR)

#endif

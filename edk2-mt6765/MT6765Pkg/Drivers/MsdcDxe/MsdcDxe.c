/** @file
 *  Minimal read-only PIO EFI_BLOCK_IO_PROTOCOL driver for MediaTek MT6765 MSDC.
 *
 *  Register offsets & bitfields verified directly from Oppo A31 kernel-4.9:
 *    drivers/mmc/host/mediatek/ComboA/msdc_reg.h
 *
 *  Targets:
 *    - MSDC0 (0x11230000): internal eMMC (already powered, clocked & initialized by LK)
 *    - MSDC1 (0x11240000): microSD (probed safely only if clock is already enabled)
 */

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>

#define MSDC0_BASE             0x11230000ULL
#define MSDC1_BASE             0x11240000ULL

/* Register offsets (msdc_reg.h) */
#define OFFSET_MSDC_CFG        0x00
#define OFFSET_MSDC_PS         0x08
#define OFFSET_MSDC_INT        0x0C
#define OFFSET_MSDC_INTEN      0x10
#define OFFSET_MSDC_FIFOCS     0x14
#define OFFSET_MSDC_RXDATA     0x1C
#define OFFSET_SDC_CMD         0x34
#define OFFSET_SDC_ARG         0x38
#define OFFSET_SDC_STS         0x3C
#define OFFSET_SDC_RESP0       0x40
#define OFFSET_SDC_BLK_NUM     0x50

/* Bit definitions (msdc_reg.h) */
#define MSDC_CFG_CKPDN         (1U << 1)
#define MSDC_CFG_PIO           (1U << 3)
#define MSDC_CFG_CKSTB         (1U << 7)

#define MSDC_INT_CMDRDY        (1U << 8)
#define MSDC_INT_CMDTMO        (1U << 9)
#define MSDC_INT_RSPCRCERR     (1U << 10)
#define MSDC_INT_XFER_COMPL    (1U << 12)
#define MSDC_INT_DATTMO        (1U << 14)
#define MSDC_INT_DATCRCERR     (1U << 15)
#define MSDC_INT_CMD_ERR       (MSDC_INT_CMDTMO | MSDC_INT_RSPCRCERR)
#define MSDC_INT_DAT_ERR       (MSDC_INT_DATTMO | MSDC_INT_DATCRCERR)

#define MSDC_FIFOCS_RXCNT_MASK 0xFFU
#define MSDC_FIFOCS_CLR        (1U << 31)

#define SDC_STS_SDCBUSY        (1U << 0)
#define SDC_STS_CMDBUSY        (1U << 1)

#define SDC_CMD_RSPTYP_R1      (1U << 7)
#define SDC_CMD_RSPTYP_R1B     (7U << 7)
#define SDC_CMD_DTYP_SINGLE    (1U << 11)
#define SDC_CMD_DTYP_MULTI     (2U << 11)
#define SDC_CMD_STOP           (1U << 14)
#define SDC_CMD_BLKLEN_SHIFT   16
#define SDC_CMD_AUTO_CMD12     (1U << 28)

#define MSDC_BLOCK_SIZE        512U
#define MSDC_MAX_MULTI_BLOCKS  128U
#define MSDC_TIMEOUT_LOOPS     2000000U

STATIC UINT64 mTotalBytesRead = 0;
STATIC UINT64 mNextProgressMb = 64;

typedef struct {
  VENDOR_DEVICE_PATH       Vendor;
  EFI_DEVICE_PATH_PROTOCOL End;
} MSDC_DEVICE_PATH;

typedef struct {
  UINT64                   Base;
  UINT32                   MediaId;
  BOOLEAN                  Removable;
  EFI_BLOCK_IO_MEDIA       Media;
  EFI_BLOCK_IO_PROTOCOL    BlockIo;
  MSDC_DEVICE_PATH         DevicePath;
} MSDC_DEVICE;

STATIC EFI_GUID mMsdc0DpGuid = { 0x11230000, 0x1958, 0x4c7d, { 0x9a, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 } };
#ifdef ENABLE_MSDC1_PROBE
STATIC EFI_GUID mMsdc1DpGuid = { 0x11240000, 0x1958, 0x4c7d, { 0x9a, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02 } };
#endif

STATIC VOID MsdcClearFifo(UINT64 Base)
{
  MmioOr32(Base + OFFSET_MSDC_FIFOCS, MSDC_FIFOCS_CLR);
  UINT32 Tmo = 100000;
  while ((MmioRead32(Base + OFFSET_MSDC_FIFOCS) & MSDC_FIFOCS_CLR) != 0 && --Tmo) {
  }
}

STATIC EFI_STATUS MsdcWaitIdle(UINT64 Base, BOOLEAN CheckData)
{
  UINT32 Mask = SDC_STS_CMDBUSY | (CheckData ? SDC_STS_SDCBUSY : 0);
  UINT32 Tmo = MSDC_TIMEOUT_LOOPS;
  while ((MmioRead32(Base + OFFSET_SDC_STS) & Mask) != 0 && --Tmo) {
  }
  return Tmo ? EFI_SUCCESS : EFI_TIMEOUT;
}

STATIC EFI_STATUS MsdcReadSingleBlock(UINT64 Base, UINT32 CmdIndex, UINT32 Arg, UINT8 *Buf)
{
  EFI_STATUS Status = MsdcWaitIdle(Base, TRUE);
  if (EFI_ERROR(Status)) {
    return Status;
  }

  /* Ensure PIO mode enabled (keep LK's clock divider & bus width untouched!). */
  MmioOr32(Base + OFFSET_MSDC_CFG, MSDC_CFG_PIO);
  MmioWrite32(Base + OFFSET_MSDC_INTEN, 0);
  MmioWrite32(Base + OFFSET_MSDC_INT, MmioRead32(Base + OFFSET_MSDC_INT));
  MsdcClearFifo(Base);

  MmioWrite32(Base + OFFSET_SDC_BLK_NUM, 1);
  MmioWrite32(Base + OFFSET_SDC_ARG, Arg);

  UINT32 Cmd = (CmdIndex & 0x3FU)
             | SDC_CMD_RSPTYP_R1
             | SDC_CMD_DTYP_SINGLE
             | (MSDC_BLOCK_SIZE << SDC_CMD_BLKLEN_SHIFT);
  MmioWrite32(Base + OFFSET_SDC_CMD, Cmd);

  UINT32 Tmo = MSDC_TIMEOUT_LOOPS;
  UINT32 Int;
  do {
    Int = MmioRead32(Base + OFFSET_MSDC_INT);
    if (Int & MSDC_INT_CMD_ERR) {
      MmioWrite32(Base + OFFSET_MSDC_INT, Int);
      return EFI_DEVICE_ERROR;
    }
    if (--Tmo == 0) {
      return EFI_TIMEOUT;
    }
  } while ((Int & MSDC_INT_CMDRDY) == 0);
  MmioWrite32(Base + OFFSET_MSDC_INT, MSDC_INT_CMDRDY);

  UINT32 Left = MSDC_BLOCK_SIZE;
  UINT32 *Dst = (UINT32 *)Buf;
  while (Left > 0) {
    UINT32 Fifo = MmioRead32(Base + OFFSET_MSDC_FIFOCS);
    UINT32 RxCnt = Fifo & MSDC_FIFOCS_RXCNT_MASK;
    if (RxCnt >= 4) {
      *Dst++ = MmioRead32(Base + OFFSET_MSDC_RXDATA);
      Left -= 4;
    } else {
      Int = MmioRead32(Base + OFFSET_MSDC_INT);
      if (Int & MSDC_INT_DAT_ERR) {
        MmioWrite32(Base + OFFSET_MSDC_INT, Int);
        return EFI_DEVICE_ERROR;
      }
    }
  }

  Tmo = MSDC_TIMEOUT_LOOPS;
  do {
    Int = MmioRead32(Base + OFFSET_MSDC_INT);
    if (Int & MSDC_INT_DAT_ERR) {
      MmioWrite32(Base + OFFSET_MSDC_INT, Int);
      return EFI_DEVICE_ERROR;
    }
    if (--Tmo == 0) {
      break;
    }
  } while ((Int & MSDC_INT_XFER_COMPL) == 0);
  MmioWrite32(Base + OFFSET_MSDC_INT, Int);

  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI MsdcReset(IN EFI_BLOCK_IO_PROTOCOL *This, IN BOOLEAN ExtendedVerification)
{
  return EFI_SUCCESS;
}

STATIC EFI_STATUS MsdcReadMultiBlocks(UINT64 Base, UINT32 Lba, UINT32 BlockCount, UINT8 *Buf)
{
  EFI_STATUS Status = MsdcWaitIdle(Base, TRUE);
  if (EFI_ERROR(Status)) {
    return Status;
  }

  MmioOr32(Base + OFFSET_MSDC_CFG, MSDC_CFG_PIO);
  MmioWrite32(Base + OFFSET_MSDC_INTEN, 0);
  MmioWrite32(Base + OFFSET_MSDC_INT, MmioRead32(Base + OFFSET_MSDC_INT));
  MsdcClearFifo(Base);

  MmioWrite32(Base + OFFSET_SDC_BLK_NUM, BlockCount);
  MmioWrite32(Base + OFFSET_SDC_ARG, Lba);

  UINT32 Cmd = 18U
             | SDC_CMD_RSPTYP_R1
             | SDC_CMD_DTYP_MULTI
             | SDC_CMD_AUTO_CMD12
             | (MSDC_BLOCK_SIZE << SDC_CMD_BLKLEN_SHIFT);
  MmioWrite32(Base + OFFSET_SDC_CMD, Cmd);

  UINT32 Tmo = MSDC_TIMEOUT_LOOPS;
  UINT32 Int;
  do {
    Int = MmioRead32(Base + OFFSET_MSDC_INT);
    if (Int & MSDC_INT_CMD_ERR) {
      MmioWrite32(Base + OFFSET_MSDC_INT, Int);
      return EFI_DEVICE_ERROR;
    }
    if (--Tmo == 0) {
      return EFI_TIMEOUT;
    }
  } while ((Int & MSDC_INT_CMDRDY) == 0);
  MmioWrite32(Base + OFFSET_MSDC_INT, MSDC_INT_CMDRDY);

  UINT32 Left = BlockCount * MSDC_BLOCK_SIZE;
  UINT32 *Dst = (UINT32 *)Buf;
  Tmo = MSDC_TIMEOUT_LOOPS * 4U;
  while (Left > 0) {
    UINT32 Fifo = MmioRead32(Base + OFFSET_MSDC_FIFOCS);
    UINT32 RxCnt = Fifo & MSDC_FIFOCS_RXCNT_MASK;
    if (RxCnt >= 4) {
      UINT32 Words = RxCnt / 4U;
      if (Words > Left / 4U) {
        Words = Left / 4U;
      }
      for (UINT32 W = 0; W < Words; W++) {
        *Dst++ = MmioRead32(Base + OFFSET_MSDC_RXDATA);
      }
      Left -= Words * 4U;
      Tmo = MSDC_TIMEOUT_LOOPS * 4U;
    } else {
      Int = MmioRead32(Base + OFFSET_MSDC_INT);
      if (Int & MSDC_INT_DAT_ERR) {
        MmioWrite32(Base + OFFSET_MSDC_INT, Int);
        return EFI_DEVICE_ERROR;
      }
      if (--Tmo == 0) {
        return EFI_TIMEOUT;
      }
    }
  }

  Tmo = MSDC_TIMEOUT_LOOPS;
  do {
    Int = MmioRead32(Base + OFFSET_MSDC_INT);
    if (Int & MSDC_INT_DAT_ERR) {
      MmioWrite32(Base + OFFSET_MSDC_INT, Int);
      return EFI_DEVICE_ERROR;
    }
    if (--Tmo == 0) {
      break;
    }
  } while ((Int & MSDC_INT_XFER_COMPL) == 0);
  MmioWrite32(Base + OFFSET_MSDC_INT, Int);

  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI MsdcReadBlocks(
  IN  EFI_BLOCK_IO_PROTOCOL *This,
  IN  UINT32                 MediaId,
  IN  EFI_LBA                Lba,
  IN  UINTN                  BufferSize,
  OUT VOID                  *Buffer
  )
{
  MSDC_DEVICE *Dev = BASE_CR(This, MSDC_DEVICE, BlockIo);
  if (MediaId != Dev->Media.MediaId) {
    return EFI_MEDIA_CHANGED;
  }
  if (Buffer == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  if (BufferSize == 0) {
    return EFI_SUCCESS;
  }
  if ((BufferSize % MSDC_BLOCK_SIZE) != 0) {
    return EFI_BAD_BUFFER_SIZE;
  }
  UINTN Count = BufferSize / MSDC_BLOCK_SIZE;
  if (Lba + Count > Dev->Media.LastBlock + 1) {
    return EFI_INVALID_PARAMETER;
  }

  UINT8 *Ptr = (UINT8 *)Buffer;
  UINTN Done = 0;
  while (Done < Count) {
    UINTN Chunk = Count - Done;
    if (Chunk > MSDC_MAX_MULTI_BLOCKS) {
      Chunk = MSDC_MAX_MULTI_BLOCKS;
    }
    EFI_STATUS Status;
    if (Chunk > 1) {
      Status = MsdcReadMultiBlocks(Dev->Base, (UINT32)(Lba + Done), (UINT32)Chunk, Ptr);
      if (EFI_ERROR(Status)) {
        /* Fallback to single-block CMD17 if AUTO_CMD12 stalls */
        Chunk = 1;
        Status = MsdcReadSingleBlock(Dev->Base, 17, (UINT32)(Lba + Done), Ptr);
      }
    } else {
      Status = MsdcReadSingleBlock(Dev->Base, 17, (UINT32)(Lba + Done), Ptr);
    }
    if (EFI_ERROR(Status)) {
      return Status;
    }
    Ptr  += Chunk * MSDC_BLOCK_SIZE;
    Done += Chunk;
  }

  mTotalBytesRead += BufferSize;
  UINT64 Mb = mTotalBytesRead / (1024ULL * 1024ULL);
  if (Mb >= mNextProgressMb) {
    DEBUG((DEBUG_ERROR, "[MsdcDxe] Read %llu MiB\n", Mb));
    mNextProgressMb = Mb + 64ULL;
  }
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI MsdcWriteBlocks(
  IN EFI_BLOCK_IO_PROTOCOL *This,
  IN UINT32                 MediaId,
  IN EFI_LBA                Lba,
  IN UINTN                  BufferSize,
  IN VOID                  *Buffer
  )
{
  return EFI_WRITE_PROTECTED;
}

STATIC EFI_STATUS EFIAPI MsdcFlushBlocks(IN EFI_BLOCK_IO_PROTOCOL *This)
{
  return EFI_SUCCESS;
}

STATIC VOID ProbeController(UINT64 Base, UINT32 MediaId, BOOLEAN Removable, CONST CHAR8 *Name, EFI_GUID *DpGuid)
{
  UINT32 Cfg = MmioRead32(Base + OFFSET_MSDC_CFG);
  /* If clock is powered down (CKPDN=1) or register reads all 0xFFFFFFFF, skip safely. */
  if (Cfg == 0xFFFFFFFFU || (Cfg & MSDC_CFG_CKPDN) != 0) {
    DEBUG((DEBUG_ERROR, "[MsdcDxe] %a clock off (CFG=0x%08x)\n", Name, Cfg));
    return;
  }

  UINT8 *Sec0 = AllocatePool(MSDC_BLOCK_SIZE);
  UINT8 *Sec1 = AllocatePool(MSDC_BLOCK_SIZE);
  if (Sec0 == NULL || Sec1 == NULL) {
    return;
  }

  EFI_STATUS St = MsdcReadSingleBlock(Base, 17, 0, Sec0);
  if (EFI_ERROR(St)) {
    DEBUG((DEBUG_ERROR, "[MsdcDxe] %a CMD17 LBA0 failed: %r (CFG=0x%08x)\n", Name, St, Cfg));
    FreePool(Sec0);
    FreePool(Sec1);
    return;
  }

  UINT64 LastBlock = (64ULL * 1024 * 1024 * 1024) / MSDC_BLOCK_SIZE - 1;
  /* Parse GPT Header at LBA 1 to get exact LastUsableLBA / AlternateLBA if present. */
  if (!EFI_ERROR(MsdcReadSingleBlock(Base, 17, 1, Sec1)) &&
      CompareMem(Sec1, "EFI PART", 8) == 0) {
    UINT64 AltLba = *(UINT64 *)(Sec1 + 32);
    if (AltLba > 1024 && AltLba < (1ULL << 32)) {
      LastBlock = AltLba;
    }
  } else {
    /* Try eMMC SEND_EXT_CSD (CMD8) for exact SEC_COUNT (bytes 212..215). */
    if (!EFI_ERROR(MsdcReadSingleBlock(Base, 8, 0, Sec1))) {
      UINT32 SecCount = *(UINT32 *)(Sec1 + 212);
      if (SecCount > 1024) {
        LastBlock = (UINT64)SecCount - 1;
      }
    }
  }

  FreePool(Sec0);
  FreePool(Sec1);

  MSDC_DEVICE *Dev = AllocateZeroPool(sizeof(MSDC_DEVICE));
  if (Dev == NULL) {
    return;
  }

  Dev->Base      = Base;
  Dev->MediaId   = MediaId;
  Dev->Removable = Removable;

  Dev->Media.MediaId          = MediaId;
  Dev->Media.RemovableMedia   = Removable;
  Dev->Media.MediaPresent     = TRUE;
  Dev->Media.LogicalPartition = FALSE;
  Dev->Media.ReadOnly         = TRUE;
  Dev->Media.WriteCaching     = FALSE;
  Dev->Media.BlockSize        = MSDC_BLOCK_SIZE;
  Dev->Media.IoAlign          = 4;
  Dev->Media.LastBlock        = LastBlock;

  Dev->BlockIo.Revision    = EFI_BLOCK_IO_PROTOCOL_REVISION;
  Dev->BlockIo.Media       = &Dev->Media;
  Dev->BlockIo.Reset       = MsdcReset;
  Dev->BlockIo.ReadBlocks  = MsdcReadBlocks;
  Dev->BlockIo.WriteBlocks = MsdcWriteBlocks;
  Dev->BlockIo.FlushBlocks = MsdcFlushBlocks;

  Dev->DevicePath.Vendor.Header.Type      = HARDWARE_DEVICE_PATH;
  Dev->DevicePath.Vendor.Header.SubType   = HW_VENDOR_DP;
  Dev->DevicePath.Vendor.Header.Length[0] = (UINT8)sizeof(VENDOR_DEVICE_PATH);
  Dev->DevicePath.Vendor.Header.Length[1] = (UINT8)(sizeof(VENDOR_DEVICE_PATH) >> 8);
  CopyGuid(&Dev->DevicePath.Vendor.Guid, DpGuid);
  Dev->DevicePath.End.Type      = END_DEVICE_PATH_TYPE;
  Dev->DevicePath.End.SubType   = END_ENTIRE_DEVICE_PATH_SUBTYPE;
  Dev->DevicePath.End.Length[0] = (UINT8)sizeof(EFI_DEVICE_PATH_PROTOCOL);
  Dev->DevicePath.End.Length[1] = 0;

  EFI_HANDLE Handle = NULL;
  St = gBS->InstallMultipleProtocolInterfaces(
    &Handle,
    &gEfiDevicePathProtocolGuid, &Dev->DevicePath,
    &gEfiBlockIoProtocolGuid, &Dev->BlockIo,
    NULL
  );
  if (!EFI_ERROR(St)) {
    DEBUG((DEBUG_ERROR, "[MsdcDxe] %a ONLINE (%llu MiB, PIO read-only)\n",
      Name, (LastBlock + 1) / 2048ULL));
  }
}

EFI_STATUS EFIAPI MsdcDxeInitialize(
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  /* Probe MSDC0 (eMMC - already clocked/powered/initialized by LK). */
  ProbeController(MSDC0_BASE, 1, FALSE, "MSDC0-eMMC", &mMsdc0DpGuid);
#ifdef ENABLE_MSDC1_PROBE
  /* Guard MSDC1 (microSD) until PMIC VMCH/VMC + infracfg clock gate are enabled. */
  ProbeController(MSDC1_BASE, 2, TRUE,  "MSDC1-SD",   &mMsdc1DpGuid);
#endif
  return EFI_SUCCESS;
}

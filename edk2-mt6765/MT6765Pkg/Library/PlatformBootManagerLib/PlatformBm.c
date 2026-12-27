/** @file
  Implementation for PlatformBootManagerLib library class interfaces.

  Copyright (C) 2015-2016, Red Hat, Inc.
  Copyright (c) 2014, ARM Ltd. All rights reserved.
  Copyright (c) 2004 - 2016, Intel Corporation. All rights reserved.
  Copyright (c) 2016, Linaro Ltd. All rights reserved.
  Copyright (c), 2017, Andrei Warkentin <andrey.warkentin@gmail.com>

  This program and the accompanying materials are licensed and made available
  under the terms and conditions of the BSD License which accompanies this
  distribution. The full text of the license may be found at
  http://opensource.org/licenses/bsd-license.php

  THE PROGRAM IS DISTRIBUTED UNDER THE BSD LICENSE ON AN "AS IS" BASIS, WITHOUT
  WARRANTIES OR REPRESENTATIONS OF ANY KIND, EITHER EXPRESS OR IMPLIED.

**/

#include <Library/BootLogoLib.h>
#include <Library/CapsuleLib.h>
#include <Library/DevicePathLib.h>
#include <Library/HobLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Protocol/DevicePath.h>
#include <Protocol/EsrtManagement.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>
#include <Guid/EventGroup.h>
#include <Guid/TtyTerm.h>
#include <Configuration/BootDevices.h>

#include "PlatformBm.h"

#define DP_NODE_LEN(Type) { (UINT8)sizeof (Type), (UINT8)(sizeof (Type) >> 8) }

#pragma pack (1)
typedef struct {
  VENDOR_DEVICE_PATH         SerialDxe;
  UART_DEVICE_PATH           Uart;
  VENDOR_DEFINED_DEVICE_PATH TermType;
  EFI_DEVICE_PATH_PROTOCOL   End;
} PLATFORM_SERIAL_CONSOLE;
#pragma pack ()

typedef struct {
  VENDOR_DEVICE_PATH            Custom;
  USB_DEVICE_PATH               Hub;
  USB_DEVICE_PATH               Dev;
  EFI_DEVICE_PATH_PROTOCOL      EndDevicePath;
} PLATFORM_USB_DEV;

#define DW_USB_DXE_FILE_GUID { \
          0x4bf1704c, 0x03f4, 0x46d5, \
          { 0xbc, 0xa6, 0x82, 0xfa, 0x58, 0x0b, 0xad, 0xfd } \
          }

STATIC PLATFORM_USB_DEV mUsbHubPort = {
  //
  // VENDOR_DEVICE_PATH DwUsbHostDxe
  //
  {
    { HARDWARE_DEVICE_PATH, HW_VENDOR_DP, DP_NODE_LEN (VENDOR_DEVICE_PATH) },
    DW_USB_DXE_FILE_GUID
  },

  //
  // USB_DEVICE_PATH Hub
  //
  {
    { MESSAGING_DEVICE_PATH, MSG_USB_DP, DP_NODE_LEN (USB_DEVICE_PATH) },
    0, 0
  },

  //
  // USB_DEVICE_PATH Dev
  //
  {
    { MESSAGING_DEVICE_PATH, MSG_USB_DP, DP_NODE_LEN (USB_DEVICE_PATH) },
    1, 0
  },

  //
  // EFI_DEVICE_PATH_PROTOCOL End
  //
  {
    END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE,
    DP_NODE_LEN (EFI_DEVICE_PATH_PROTOCOL)
  }
};

#define SERIAL_DXE_FILE_GUID { \
          0xD3987D4B, 0x971A, 0x435F, \
          { 0x8C, 0xAF, 0x49, 0x67, 0xEB, 0x62, 0x72, 0x41 } \
          }

STATIC PLATFORM_SERIAL_CONSOLE mSerialConsole = {
  //
  // VENDOR_DEVICE_PATH SerialDxe
  //
  {
    { HARDWARE_DEVICE_PATH, HW_VENDOR_DP, DP_NODE_LEN (VENDOR_DEVICE_PATH) },
    SERIAL_DXE_FILE_GUID
  },

  //
  // UART_DEVICE_PATH Uart
  //
  {
    { MESSAGING_DEVICE_PATH, MSG_UART_DP, DP_NODE_LEN (UART_DEVICE_PATH) },
    0,                                      // Reserved
    FixedPcdGet64 (PcdUartDefaultBaudRate), // BaudRate
    FixedPcdGet8 (PcdUartDefaultDataBits),  // DataBits
    FixedPcdGet8 (PcdUartDefaultParity),    // Parity
    FixedPcdGet8 (PcdUartDefaultStopBits)   // StopBits
  },

  //
  // VENDOR_DEFINED_DEVICE_PATH TermType
  //
  {
    {
      MESSAGING_DEVICE_PATH, MSG_VENDOR_DP,
      DP_NODE_LEN (VENDOR_DEFINED_DEVICE_PATH)
    }
    //
    // Guid to be filled in dynamically
    //
  },

  //
  // EFI_DEVICE_PATH_PROTOCOL End
  //
  {
    END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE,
    DP_NODE_LEN (EFI_DEVICE_PATH_PROTOCOL)
  }
};


#pragma pack (1)
typedef struct {
  USB_CLASS_DEVICE_PATH    Keyboard;
  EFI_DEVICE_PATH_PROTOCOL End;
} PLATFORM_USB_KEYBOARD;
#pragma pack ()

STATIC PLATFORM_USB_KEYBOARD mUsbKeyboard = {
  //
  // USB_CLASS_DEVICE_PATH Keyboard
  //
  {
    {
      MESSAGING_DEVICE_PATH, MSG_USB_CLASS_DP,
      DP_NODE_LEN (USB_CLASS_DEVICE_PATH)
    },
    0xFFFF, // VendorId: any
    0xFFFF, // ProductId: any
    3,      // DeviceClass: HID
    1,      // DeviceSubClass: boot
    1       // DeviceProtocol: keyboard
  },

  //
  // EFI_DEVICE_PATH_PROTOCOL End
  //
  {
    END_DEVICE_PATH_TYPE, END_ENTIRE_DEVICE_PATH_SUBTYPE,
    DP_NODE_LEN (EFI_DEVICE_PATH_PROTOCOL)
  }
};


/**
  Check if the handle satisfies a particular condition.

  @param[in] Handle      The handle to check.
  @param[in] ReportText  A caller-allocated string passed in for reporting
                         purposes. It must never be NULL.

  @retval TRUE   The condition is satisfied.
  @retval FALSE  Otherwise. This includes the case when the condition could not
                 be fully evaluated due to an error.
**/
typedef
BOOLEAN
(EFIAPI *FILTER_FUNCTION) (
  IN EFI_HANDLE   Handle,
  IN CONST CHAR16 *ReportText
  );


/**
  Process a handle.

  @param[in] Handle      The handle to process.
  @param[in] ReportText  A caller-allocated string passed in for reporting
                         purposes. It must never be NULL.
**/
typedef
VOID
(EFIAPI *CALLBACK_FUNCTION)  (
  IN EFI_HANDLE   Handle,
  IN CONST CHAR16 *ReportText
  );

/**
  Locate all handles that carry the specified protocol, filter them with a
  callback function, and pass each handle that passes the filter to another
  callback.

  @param[in] ProtocolGuid  The protocol to look for.

  @param[in] Filter        The filter function to pass each handle to. If this
                           parameter is NULL, then all handles are processed.

  @param[in] Process       The callback function to pass each handle to that
                           clears the filter.
**/
STATIC
VOID
FilterAndProcess (
  IN EFI_GUID          *ProtocolGuid,
  IN FILTER_FUNCTION   Filter         OPTIONAL,
  IN CALLBACK_FUNCTION Process
  )
{
  EFI_STATUS Status;
  EFI_HANDLE *Handles;
  UINTN      NoHandles;
  UINTN      Idx;

  Status = gBS->LocateHandleBuffer (ByProtocol, ProtocolGuid,
                  NULL /* SearchKey */, &NoHandles, &Handles);
  if (EFI_ERROR (Status)) {
    //
    // This is not an error, just an informative condition.
    //
    DEBUG ((EFI_D_VERBOSE, "%a: %g: %r\n", __FUNCTION__, ProtocolGuid,
      Status));
    return;
  }

  ASSERT (NoHandles > 0);
  for (Idx = 0; Idx < NoHandles; ++Idx) {
    CHAR16        *DevicePathText;
    STATIC CHAR16 Fallback[] = L"<device path unavailable>";

    //
    // The ConvertDevicePathToText() function handles NULL input transparently.
    //
    DevicePathText = ConvertDevicePathToText (
                       DevicePathFromHandle (Handles[Idx]),
                       FALSE, // DisplayOnly
                       FALSE  // AllowShortcuts
                       );
    if (DevicePathText == NULL) {
      DevicePathText = Fallback;
    }

    if (Filter == NULL || Filter (Handles[Idx], DevicePathText)) {
      Process (Handles[Idx], DevicePathText);
    }

    if (DevicePathText != Fallback) {
      FreePool (DevicePathText);
    }
  }
  gBS->FreePool (Handles);
}

/**
  This CALLBACK_FUNCTION retrieves the EFI_DEVICE_PATH_PROTOCOL from the
  handle, and adds it to ConOut and ErrOut.
**/
STATIC
VOID
EFIAPI
AddOutput (
  IN EFI_HANDLE   Handle,
  IN CONST CHAR16 *ReportText
  )
{
  EFI_STATUS               Status;
  EFI_DEVICE_PATH_PROTOCOL *DevicePath;

  DevicePath = DevicePathFromHandle (Handle);
  if (DevicePath == NULL) {
    DEBUG ((EFI_D_ERROR, "%a: %s: handle %p: device path not found\n",
      __FUNCTION__, ReportText, Handle));
    return;
  }

  Status = EfiBootManagerUpdateConsoleVariable (ConOut, DevicePath, NULL);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "%a: %s: adding to ConOut: %r\n", __FUNCTION__,
      ReportText, Status));
    return;
  }

  Status = EfiBootManagerUpdateConsoleVariable (ErrOut, DevicePath, NULL);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "%a: %s: adding to ErrOut: %r\n", __FUNCTION__,
      ReportText, Status));
    return;
  }

  DEBUG ((EFI_D_VERBOSE, "%a: %s: added to ConOut and ErrOut\n", __FUNCTION__,
    ReportText));
}

STATIC
VOID
EFIAPI
AddInput (
  IN EFI_HANDLE   Handle,
  IN CONST CHAR16 *ReportText
  )
{
  EFI_STATUS               Status;
  EFI_DEVICE_PATH_PROTOCOL *DevicePath;

  DevicePath = DevicePathFromHandle (Handle);
  if (DevicePath == NULL) {
    DEBUG ((EFI_D_ERROR, "%a: %s: handle %p: device path not found\n",
      __FUNCTION__, ReportText, Handle));
    return;
  }

  Status = EfiBootManagerUpdateConsoleVariable (ConIn, DevicePath, NULL);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "%a: %s: adding to ConIn: %r\n", __FUNCTION__,
      ReportText, Status));
    return;
  }

  DEBUG ((EFI_D_VERBOSE, "%a: %s: added to ConOut and ErrOut\n", __FUNCTION__,
    ReportText));
}

STATIC
INTN
PlatformRegisterBootOption (
  EFI_DEVICE_PATH_PROTOCOL *DevicePath,
  CHAR16                   *Description,
  UINT32                   Attributes
  )
{
  EFI_STATUS                        Status;
  INTN                              OptionIndex;
  EFI_BOOT_MANAGER_LOAD_OPTION      NewOption;
  EFI_BOOT_MANAGER_LOAD_OPTION      *BootOptions;
  UINTN                             BootOptionCount;

  Status = EfiBootManagerInitializeLoadOption (
             &NewOption,
             LoadOptionNumberUnassigned,
             LoadOptionTypeBoot,
             Attributes,
             Description,
             DevicePath,
             NULL,
             0
             );
  ASSERT_EFI_ERROR (Status);

  BootOptions = EfiBootManagerGetLoadOptions (
                  &BootOptionCount, LoadOptionTypeBoot
                  );

  OptionIndex = EfiBootManagerFindLoadOption (
                  &NewOption, BootOptions, BootOptionCount
                  );

  if (OptionIndex == -1) {
    Status = EfiBootManagerAddLoadOptionVariable (&NewOption, MAX_UINTN);
    ASSERT_EFI_ERROR (Status);
    OptionIndex = BootOptionCount;
  }

  EfiBootManagerFreeLoadOption (&NewOption);
  EfiBootManagerFreeLoadOptions (BootOptions, BootOptionCount);

  return OptionIndex;
}

STATIC
INTN
PlatformRegisterFvBootOption (
  CONST EFI_GUID                   *FileGuid,
  CHAR16                           *Description,
  UINT32                           Attributes
  )
{
  EFI_STATUS                        Status;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH FileNode;
  EFI_LOADED_IMAGE_PROTOCOL         *LoadedImage;
  EFI_DEVICE_PATH_PROTOCOL          *DevicePath;
  INTN OptionIndex;

  Status = gBS->HandleProtocol (
                  gImageHandle,
                  &gEfiLoadedImageProtocolGuid,
                  (VOID **) &LoadedImage
                  );
  ASSERT_EFI_ERROR (Status);

  EfiInitializeFwVolDevicepathNode (&FileNode, FileGuid);
  DevicePath = DevicePathFromHandle (LoadedImage->DeviceHandle);
  ASSERT (DevicePath != NULL);
  DevicePath = AppendDevicePathNode (
                 DevicePath,
                 (EFI_DEVICE_PATH_PROTOCOL *) &FileNode
                 );
  ASSERT (DevicePath != NULL);

  OptionIndex = PlatformRegisterBootOption (DevicePath,
                                            Description,
                                            Attributes);
  FreePool (DevicePath);

  return OptionIndex;
}


STATIC
VOID
PlatformRegisterOptionsAndKeys (
  VOID
  )
{
  INTN ShellOption;

  ShellOption = PlatformRegisterFvBootOption(
      &gUefiShellFileGuid, 
      L"UEFI Shell",
      LOAD_OPTION_ACTIVE
  );
}

STATIC
VOID
PlatformRegisterSetupKey(
  VOID
)
{
  EFI_STATUS                   Status;
  EFI_INPUT_KEY                PowerBtn;
  EFI_BOOT_MANAGER_LOAD_OPTION BootOption;

  //
  // Map Power to Boot Manager Menu
  //
  PowerBtn.ScanCode    = SCAN_NULL;
  PowerBtn.UnicodeChar = CHAR_CARRIAGE_RETURN;
  Status = EfiBootManagerGetBootManagerMenu(&BootOption);
  ASSERT_EFI_ERROR(Status);
  Status = EfiBootManagerAddKeyOptionVariable(
      NULL, 
      (UINT16) BootOption.OptionNumber, 
      0, 
      &PowerBtn, 
      NULL
  );
  ASSERT (Status == EFI_SUCCESS || Status == EFI_ALREADY_STARTED);
}


//
// BDS Platform Functions
//
/**
  Do the platform init, can be customized by OEM/IBV
  Possible things that can be done in PlatformBootManagerBeforeConsole:
  > Update console variable: 1. include hot-plug devices;
  >                          2. Clear ConIn and add SOL for AMT
  > Register new Driver#### or Boot####
  > Register new Key####: e.g.: F12
  > Signal ReadyToLock event
  > Authentication action: 1. connect Auth devices;
  >                        2. Identify auto logon user.
**/
VOID
EFIAPI
PlatformBootManagerBeforeConsole (
  VOID
  )
{
  EFI_STATUS                    Status;
  ESRT_MANAGEMENT_PROTOCOL      *EsrtManagement;

  if (GetBootModeHob() == BOOT_ON_FLASH_UPDATE) {
    DEBUG ((DEBUG_INFO, "ProcessCapsules Before EndOfDxe ......\n"));
    Status = ProcessCapsules ();
    DEBUG ((DEBUG_INFO, "ProcessCapsules returned %r\n", Status));
  } else {
    Status = gBS->LocateProtocol (&gEsrtManagementProtocolGuid, NULL,
                    (VOID **)&EsrtManagement);
    if (!EFI_ERROR (Status)) {
      EsrtManagement->SyncEsrtFmp ();
    }
  }

  //
  // Now add the device path of all handles with GOP on them to ConOut and
  // ErrOut.
  //
  FilterAndProcess (&gEfiGraphicsOutputProtocolGuid, NULL, AddOutput);

  //
  // Add the hardcoded short-form USB keyboard device path to ConIn.
  //
  EfiBootManagerUpdateConsoleVariable (ConIn,
    (EFI_DEVICE_PATH_PROTOCOL *)&mUsbKeyboard, NULL);

  //
  // Now add the device path of all handles with QcomKeypadDeviceProtocolGuid
  // on them to ConIn.
  //
  FilterAndProcess (&gEFIDroidKeypadDeviceProtocolGuid, NULL, AddInput);
  // Register setup key then
  PlatformRegisterSetupKey();

  //
  // Add the hardcoded serial console device path to ConIn, ConOut, ErrOut.
  //
  ASSERT (FixedPcdGet8 (PcdDefaultTerminalType) == 4);
  CopyGuid (&mSerialConsole.TermType.Guid, &gEfiTtyTermGuid);

  EfiBootManagerUpdateConsoleVariable (ConIn,
    (EFI_DEVICE_PATH_PROTOCOL *)&mSerialConsole, NULL);
  EfiBootManagerUpdateConsoleVariable (ConOut,
    (EFI_DEVICE_PATH_PROTOCOL *)&mSerialConsole, NULL);
  EfiBootManagerUpdateConsoleVariable (ErrOut,
    (EFI_DEVICE_PATH_PROTOCOL *)&mSerialConsole, NULL);

  //
  // Signal EndOfDxe PI Event
  //
  EfiEventGroupSignal (&gEfiEndOfDxeEventGroupGuid);

  //
  // Dispatch deferred images after EndOfDxe event and ReadyToLock installation.
  //
  EfiBootManagerDispatchDeferredImages ();
}

/**
  Do the platform specific action after the console is ready
  Possible things that can be done in PlatformBootManagerAfterConsole:
  > Console post action:
    > Dynamically switch output mode from 100x31 to 80x25 for certain senarino
    > Signal console ready platform customized event
  > Run diagnostics like memory testing
  > Connect certain devices
  > Dispatch aditional option roms
  > Special boot: e.g.: USB boot, enter UI
**/
VOID
EFIAPI
PlatformBootManagerAfterConsole (
  VOID
  )
{
  ESRT_MANAGEMENT_PROTOCOL      *EsrtManagement;
  EFI_STATUS                    Status;

  //
  // Show the splash screen.
  //
  Status = BootLogoEnableLogo ();

  //
  // Connect the rest of the devices.
  //
  EfiBootManagerConnectAll ();

  Status = gBS->LocateProtocol (&gEsrtManagementProtocolGuid, NULL,
                  (VOID **)&EsrtManagement);
  if (!EFI_ERROR (Status)) {
    EsrtManagement->SyncEsrtFmp ();
  }

  if (GetBootModeHob() == BOOT_ON_FLASH_UPDATE) {
    DEBUG((DEBUG_INFO, "ProcessCapsules After EndOfDxe ......\n"));
    Status = ProcessCapsules ();
    DEBUG((DEBUG_INFO, "ProcessCapsules returned %r\n", Status));
  }

  EfiBootManagerRefreshAllBootOption ();

  PlatformRegisterOptionsAndKeys ();

  /* Novatek NF_NT36525B live firmware upload + 15s touch coordinate test (reads FS0:\tp_fw\nvt_*.bin). */
  {
    volatile UINT32 *SpiBase = (volatile UINT32 *)(UINTN)0x11013000ULL;
    volatile UINT32 *GpioO178= (volatile UINT32 *)(UINTN)0x10005150ULL;
    volatile UINT32 *GpioD178= (volatile UINT32 *)(UINTN)0x10005050ULL;
    volatile UINT32 *GpioM178= (volatile UINT32 *)(UINTN)0x10005460ULL;
    volatile UINT32 *IfraClr = (volatile UINT32 *)(UINTN)0x100010A8ULL;

    *IfraClr = (1U << 10);
    *GpioM178 &= ~(0xFU << 8);
    *GpioD178 |= (1U << 18);
    *GpioO178 |= (1U << 18);
    gBS->Stall (5000);

    /* Configure SPI3 FIFO mode (~6.5 MHz safe clock, CPOL=0, CPHA=0, CS active low, MSB first). */
    SpiBase[0x18 / 4] = (1U << 2); /* RST */
    gBS->Stall (100);
    SpiBase[0x18 / 4] = (1U << 12) | (1U << 13) | (1U << 16) | (1U << 17);
    SpiBase[0x24 / 4] = 0;
    SpiBase[0x00 / 4] = (25U << 16) | 25U;
    SpiBase[0x28 / 4] = (8U << 16) | 8U;

    #define NVT_XFER(TxArr, RxArr, Len) do { \
      UINTN _L = (Len); \
      SpiBase[0x04 / 4] = 15U | ((UINT32)(_L - 1U) << 16); \
      for (UINTN _I = 0; _I < _L; _I += 4) { \
        UINT32 _W = 0; \
        for (UINTN _B = 0; _B < 4 && (_I + _B) < _L; _B++) { \
          _W |= ((UINT32)(TxArr)[_I + _B]) << (_B * 8); \
        } \
        SpiBase[0x10 / 4] = _W; \
      } \
      SpiBase[0x18 / 4] |= 1U; \
      UINT32 _T = 200000; \
      while (((SpiBase[0x1C / 4]) & 1U) == 0 && --_T) {} \
      for (UINTN _I = 0; _I < _L; _I += 4) { \
        UINT32 _W = SpiBase[0x14 / 4]; \
        if ((RxArr) != NULL) { \
          for (UINTN _B = 0; _B < 4 && (_I + _B) < _L; _B++) { \
            (RxArr)[_I + _B] = (UINT8)((_W >> (_B * 8)) & 0xFFU); \
          } \
        } \
      } \
    } while (0)

    #define NVT_WR(Buf, Len) do { (Buf)[0] |= 0x80U; NVT_XFER((Buf), (UINT8 *)NULL, (Len)); } while (0)
    #define NVT_PAGE(Addr) do { \
      UINT8 _Pg[3] = { 0xFFU, (UINT8)(((Addr) >> 15) & 0xFFU), (UINT8)(((Addr) >> 7) & 0xFFU) }; \
      NVT_WR(_Pg, 3); \
    } while (0)
    #define NVT_WADDR(Addr, Val) do { \
      NVT_PAGE(Addr); \
      UINT8 _W2[2] = { (UINT8)((Addr) & 0x7FU), (UINT8)(Val) }; \
      NVT_WR(_W2, 2); \
    } while (0)
    #define NVT_RD(Off, Out, Len) do { \
      UINT8 _Tx[32]; UINT8 _Rx[32]; \
      SetMem (_Tx, sizeof(_Tx), 0); \
      _Tx[0] = (UINT8)((Off) & 0x7FU); \
      NVT_XFER(_Tx, _Rx, (Len) + 1U); \
      CopyMem((Out), _Rx + 2, (Len) - 1U); \
    } while (0)
    #define NVT_U32(P) ((UINT32)(P)[0] | ((UINT32)(P)[1]<<8) | ((UINT32)(P)[2]<<16) | ((UINT32)(P)[3]<<24))

    /* Detect exact LCD panel (boe / djn / hlt) from LK FDT cmdline at 0x47880000. */
    UINT8 PanelOrder[3] = { 0, 1, 2 }; /* default BOE, DJN, HLT */
    {
      CONST UINT8 *Fdt = (CONST UINT8 *)(UINTN)0x47880000ULL;
      if (Fdt[0] == 0xD0 && Fdt[1] == 0x0D && Fdt[2] == 0xFE && Fdt[3] == 0xED) {
        UINT32 FdtSz = ((UINT32)Fdt[4]<<24)|((UINT32)Fdt[5]<<16)|((UINT32)Fdt[6]<<8)|Fdt[7];
        if (FdtSz > 0x20000) FdtSz = 0x20000;
        for (UINT32 K = 0; K + 20 < FdtSz; K++) {
          if (Fdt[K]=='n' && Fdt[K+1]=='t' && Fdt[K+2]=='3' && Fdt[K+3]=='6' &&
              Fdt[K+4]=='5' && Fdt[K+5]=='2' && Fdt[K+6]=='5' && Fdt[K+7]=='b') {
            CHAR8 Snip[40];
            UINTN L = 0;
            while (L < 38 && K + L < FdtSz && Fdt[K+L] >= 32 && Fdt[K+L] < 127 && Fdt[K+L] != ' ') {
              Snip[L] = (CHAR8)Fdt[K+L]; L++;
            }
            Snip[L] = 0;
            DEBUG ((DEBUG_ERROR, "[NVT] FDT LCM: %a\n", Snip));
            for (UINTN J = 0; J + 3 <= L; J++) {
              if (Snip[J]=='d' && Snip[J+1]=='j' && Snip[J+2]=='n') { PanelOrder[0]=1; PanelOrder[1]=0; PanelOrder[2]=2; break; }
              if (Snip[J]=='h' && Snip[J+1]=='l' && Snip[J+2]=='t') { PanelOrder[0]=2; PanelOrder[1]=0; PanelOrder[2]=1; break; }
            }
            break;
          }
        }
      }
    }

    /* Locate nvt_boe/djn/hlt.bin on SimpleFileSystem and upload matching panel FW first! */
    CONST CHAR16 *FwNames[3] = {
      L"\\tp_fw\\nvt_boe.bin",
      L"\\tp_fw\\nvt_djn.bin",
      L"\\tp_fw\\nvt_hlt.bin"
    };
    EFI_HANDLE *FsH = NULL;
    UINTN FsN = 0;
    BOOLEAN Booted = FALSE;
    UINT8 FwIdx;
    if (!EFI_ERROR (gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &FsN, &FsH))) {
      for (UINTN Fi = 0; Fi < FsN && !Booted; Fi++) {
        EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
        EFI_FILE_PROTOCOL *Root = NULL;
        if (EFI_ERROR (gBS->HandleProtocol (FsH[Fi], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs)) || Fs == NULL) continue;
        if (EFI_ERROR (Fs->OpenVolume (Fs, &Root)) || Root == NULL) continue;

        for (UINTN Ord = 0; Ord < 3 && !Booted; Ord++) {
          FwIdx = PanelOrder[Ord];
          EFI_FILE_PROTOCOL *F = NULL;
          if (EFI_ERROR (Root->Open (Root, &F, (CHAR16 *)FwNames[FwIdx], EFI_FILE_MODE_READ, 0)) || F == NULL) {
            continue;
          }
          UINTN FwSize = 118784;
          UINT8 *Fw = AllocatePool (FwSize);
          if (Fw != NULL && !EFI_ERROR (F->Read (F, &FwSize, Fw)) && FwSize >= 0x1000) {
            /* Parse header: ILM(0), DLM(1), Info(0x30..hdr_end), Overlay(ovly_num at DLM BIN_addr). */
            UINT32 HdrEnd = NVT_U32(Fw);
            UINT32 InfoNum = (HdrEnd > 0x30 && HdrEnd <= 0x400) ? ((HdrEnd - 0x30) / 0x10) : 0;
            UINT32 OvlyNum = (Fw[0x28] & 0x10) ? (Fw[0x28] & 0x0F) : 0;
            UINT32 DlmBin  = NVT_U32(Fw + 12);

            /* Hardware reset + SW bootloader reset */
            *GpioO178 &= ~(1U << 18);
            gBS->Stall (10000);
            *GpioO178 |= (1U << 18);
            gBS->Stall (20000);
            NVT_WADDR(0x03F0FE, 0x69);
            gBS->Stall (5000);

            UINT32 PartTotal = 2 + InfoNum + OvlyNum;
            UINT32 IlmSram = NVT_U32(Fw + 4),  IlmSize = NVT_U32(Fw + 8),  IlmCrc = NVT_U32(Fw + 0x18);
            UINT32 DlmSram = NVT_U32(Fw + 16), DlmSize = NVT_U32(Fw + 20), DlmCrc = NVT_U32(Fw + 0x1C);
            for (UINT32 P = 0; P < PartTotal; P++) {
              UINT32 Sram = 0, Sz = 0, Bin = 0;
              if (P == 0)      { Bin = NVT_U32(Fw);      Sram = IlmSram; Sz = IlmSize; }
              else if (P == 1) { Bin = DlmBin;           Sram = DlmSram; Sz = DlmSize; }
              else if (P < 2 + InfoNum) {
                UINT32 O = 0x30 + (P - 2) * 0x10;
                Sram = NVT_U32(Fw + O); Sz = NVT_U32(Fw + O + 4); Bin = NVT_U32(Fw + O + 8);
              } else {
                UINT32 O = DlmBin + (P - 2 - InfoNum) * 0x10;
                if (O + 16 <= FwSize) { Sram = NVT_U32(Fw + O); Sz = NVT_U32(Fw + O + 4); Bin = NVT_U32(Fw + O + 8); }
              }
              if (Sz == 0 || Bin + Sz + 1 > FwSize) continue;
              UINT32 Left = Sz + 1;
              while (Left > 0) {
                UINT32 PageLeft = 0x80U - (Sram & 0x7FU);
                UINT32 Chunk = (Left > 30U) ? 30U : Left;
                if (Chunk > PageLeft) Chunk = PageLeft;
                UINT8 Pkt[32];
                NVT_PAGE(Sram);
                Pkt[0] = (UINT8)(Sram & 0x7FU);
                CopyMem (Pkt + 1, Fw + Bin, Chunk);
                NVT_WR(Pkt, Chunk + 1);
                Sram += Chunk;
                Bin  += Chunk;
                Left -= Chunk;
              }
            }

            /* Set BLD HW CRC banks for ILM & DLM */
            #define NVT_CRC_BANK(Da, Sr, La, Sz, Ga, Cr) do { \
              UINT8 _C[5]; \
              NVT_PAGE(Da); _C[0] = (UINT8)((Da)&0x7F); _C[1]=(UINT8)(Sr); _C[2]=(UINT8)((Sr)>>8); _C[3]=(UINT8)((Sr)>>16); NVT_WR(_C, 4); \
              NVT_PAGE(La); _C[0] = (UINT8)((La)&0x7F); _C[1]=(UINT8)(Sz); _C[2]=(UINT8)((Sz)>>8); NVT_WR(_C, 3); \
              NVT_PAGE(Ga); _C[0] = (UINT8)((Ga)&0x7F); _C[1]=(UINT8)(Cr); _C[2]=(UINT8)((Cr)>>8); _C[3]=(UINT8)((Cr)>>16); _C[4]=(UINT8)((Cr)>>24); NVT_WR(_C, 5); \
            } while (0)
            NVT_CRC_BANK(0x3F128, IlmSram, 0x3F118, IlmSize, 0x3F100, IlmCrc);
            NVT_CRC_BANK(0x3F12C, DlmSram, 0x3F130, DlmSize, 0x3F104, DlmCrc);
            #undef NVT_CRC_BANK

            /* Enable BLD CRC + FW CRC + Boot Ready */
            UINT8 CrcEn = 0;
            NVT_PAGE(0x3F30E);
            NVT_RD(0x3F30E, &CrcEn, 2);
            NVT_WADDR(0x3F30E, CrcEn | 0x80U);
            NVT_WADDR(0x21C60, 0x00);
            NVT_WADDR(0x21C50, 0xAE);
            NVT_WADDR(0x3F10D, 0x01);
            gBS->Stall (5000);
            NVT_PAGE(0x21C00);

            UINT8 Rst = 0;
            for (UINTN Poll = 0; Poll < 40; Poll++) {
              NVT_RD(0x60, &Rst, 2);
              if (Rst >= 0xA0 && Rst <= 0xAF) { Booted = TRUE; break; }
              gBS->Stall (10000);
            }
            UINT8 CrcFlag = 0, DmaFlag = 0;
            UINT8 RIlm[4] = {0}, RDlm[4] = {0};
            NVT_PAGE(0x3F133);
            NVT_RD(0x3F133, &CrcFlag, 2);
            NVT_PAGE(0x3F134);
            NVT_RD(0x3F134, &DmaFlag, 2);
            NVT_PAGE(0x3F120);
            NVT_RD(0x3F120, RIlm, 5);
            NVT_PAGE(0x3F124);
            NVT_RD(0x3F124, RDlm, 5);
            /* Verify FWINFO checksum (ver + ~ver == 0xFF) to confirm firmware is truly running. */
            UINT8 Fi[18];
            SetMem (Fi, sizeof(Fi), 0);
            NVT_PAGE(0x21C78);
            NVT_RD(0x78, Fi, 17);
            NVT_PAGE(0x21C00);
            BOOLEAN FiOk = ((UINT8)(Fi[0] + Fi[1]) == 0xFF);
            DEBUG ((DEBUG_ERROR, "[NVT] %s rst=%02x crc=%02x dma=%02x ver=%02x/%02x sub=%02x\n",
              FwNames[FwIdx], Rst, CrcFlag, DmaFlag, Fi[0], Fi[1], Fi[13]));
            DEBUG ((DEBUG_ERROR, "[NVT] ILM g=%08x r=%08x | DLM g=%08x r=%08x\n",
              IlmCrc, NVT_U32(RIlm), DlmCrc, NVT_U32(RDlm)));
            if (Booted && !FiOk) {
              Booted = FALSE; /* Try next panel FW (HLT -> BOE -> DJN) */
            }
          }
          if (Fw != NULL) FreePool (Fw);
          F->Close (F);
        }
        Root->Close (Root);
      }
      gBS->FreePool (FsH);
    }

    if (Booted) {
      DEBUG ((DEBUG_ERROR, "[NVT] Touch FW ready for Windows 10 ARM64 (mtk_nvt_touch.sys)\n"));
    } else {
      DEBUG ((DEBUG_ERROR, "[NVT] Touch FW pre-load skipped (Windows driver will retry).\n"));
    }

    #undef NVT_U32
    #undef NVT_RD
    #undef NVT_WADDR
    #undef NVT_PAGE
    #undef NVT_WR
    #undef NVT_XFER
  }

  /* Direct diagnostic launch of Windows 10 ARM64 BOOTAA64.EFI from FAT32 partition. */
  {
    EFI_HANDLE *FsHandles = NULL;
    UINTN       FsCount   = 0;
    Status = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &FsCount, &FsHandles);
    DEBUG ((DEBUG_ERROR, "[WIN10] SimpleFileSystem handles: %u (%r)\n", (UINT32)FsCount, Status));
    if (!EFI_ERROR (Status)) {
      for (UINTN I = 0; I < FsCount; I++) {
        EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *Fs = NULL;
        EFI_FILE_PROTOCOL *Root = NULL;
        EFI_FILE_PROTOCOL *File = NULL;
        Status = gBS->HandleProtocol (FsHandles[I], &gEfiSimpleFileSystemProtocolGuid, (VOID **)&Fs);
        if (EFI_ERROR (Status) || Fs == NULL) {
          continue;
        }
        Status = Fs->OpenVolume (Fs, &Root);
        if (EFI_ERROR (Status) || Root == NULL) {
          continue;
        }
        Status = Root->Open (Root, &File, L"\\EFI\\BOOT\\BOOTAA64.EFI", EFI_FILE_MODE_READ, 0);
        if (!EFI_ERROR (Status) && File != NULL) {
          File->Close (File);
          Root->Close (Root);
          DEBUG ((DEBUG_ERROR, "[WIN10] FS%u: Found \\EFI\\BOOT\\BOOTAA64.EFI\n", (UINT32)I));
          EFI_DEVICE_PATH_PROTOCOL *Dp = FileDevicePath (FsHandles[I], L"\\EFI\\BOOT\\BOOTAA64.EFI");
          EFI_HANDLE ImgHandle = NULL;
          Status = gBS->LoadImage (TRUE, gImageHandle, Dp, NULL, 0, &ImgHandle);
          DEBUG ((DEBUG_ERROR, "[WIN10] LoadImage: %r\n", Status));
          if (!EFI_ERROR (Status)) {
            DEBUG ((DEBUG_ERROR, "[WIN10] StartImage: launching Microsoft Boot Manager...\n"));
            gBS->Stall (1000000); /* 1s so status line is readable before handoff */
            Status = gBS->StartImage (ImgHandle, NULL, NULL);
            DEBUG ((DEBUG_ERROR, "[WIN10] BOOTAA64.EFI returned: %r\n", Status));
          }
          if (Dp != NULL) {
            FreePool (Dp);
          }
          gBS->FreePool (FsHandles);
          CpuDeadLoop ();
        }
        Root->Close (Root);
      }
      gBS->FreePool (FsHandles);
    }
    DEBUG ((DEBUG_ERROR, "[WIN10] BOOTAA64.EFI not found on any FS, falling through to Shell.\n"));
  }
}

/**
  This function is called each second during the boot manager waits the
  timeout.

  @param TimeoutRemain  The remaining timeout.
**/
VOID
EFIAPI
PlatformBootManagerWaitCallback (
  UINT16          TimeoutRemain
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL_UNION Black;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL_UNION White;
  UINT16                              Timeout;
  EFI_STATUS                          Status;

  Timeout = PcdGet16 (PcdPlatformBootTimeOut);

  Black.Raw = 0x00000000;
  White.Raw = 0x00FFFFFF;

  Status = BootLogoUpdateProgress (
             White.Pixel,
             Black.Pixel,
             L"Press Power Button for Setup Utility\n",
             White.Pixel,
             (Timeout - TimeoutRemain) * 100 / Timeout,
             0
             );
  if (EFI_ERROR (Status)) {
    Print (L".");
  }
}

/**
  The function is called when no boot option could be launched,
  including platform recovery options and options pointing to applications
  built into firmware volumes.

  If this function returns, BDS attempts to enter an infinite loop.
**/
VOID
EFIAPI
PlatformBootManagerUnableToBoot (
  VOID
  )
{
  EFI_STATUS                   Status;
  EFI_INPUT_KEY                Key;
  EFI_BOOT_MANAGER_LOAD_OPTION BootManagerMenu;
  UINTN                        Index;

  //
  // BootManagerMenu doesn't contain the correct information when return status
  // is EFI_NOT_FOUND.
  //
  Status = EfiBootManagerGetBootManagerMenu (&BootManagerMenu);
  if (EFI_ERROR (Status)) {
    return;
  }
  //
  // Normally BdsDxe does not print anything to the system console, but this is
  // a last resort -- the end-user will likely not see any DEBUG messages
  // logged in this situation.
  //
  // AsciiPrint() will NULL-check gST->ConOut internally. We check gST->ConIn
  // here to see if it makes sense to request and wait for a keypress.
  //
  if (gST->ConIn != NULL) {
    AsciiPrint (
      "%a: No bootable option or device was found.\n"
      "%a: Press any key to enter the Boot Manager Menu.\n",
      gEfiCallerBaseName,
      gEfiCallerBaseName
      );
    Status = gBS->WaitForEvent (1, &gST->ConIn->WaitForKey, &Index);
    ASSERT_EFI_ERROR (Status);
    ASSERT (Index == 0);

    //
    // Drain any queued keys.
    //
    while (!EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
      //
      // just throw away Key
      //
    }
  }

  for (;;) {
    DEBUG((DEBUG_ERROR, "[PlatformBm] UnableToBoot reached - halting instead of UiApp.\n"));
    CpuDeadLoop ();
  }
}

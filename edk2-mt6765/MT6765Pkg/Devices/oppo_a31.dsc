[Defines]
  PLATFORM_NAME                  = MT6765Pkg
  PLATFORM_GUID                  = 9c6e2f40-4a31-4d67-865a-c201504c7d01
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010019
  OUTPUT_DIRECTORY               = Build/$(PLATFORM_NAME)
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = DEBUG|RELEASE
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = MT6765Pkg/MT6765Pkg.fdf

  # Optional build flags (pass with -D KEY=VALUE):
  #   MT6765_SMP=TRUE        Enable 8 Cortex-A53 cores (default FALSE = 1 core safe bring-up)
  #   EXTENDED_RAM=TRUE      Expose DRAM above 0x50200000 for WinPE/Windows (verify DTB first!)
  #   USE_UART_SERIAL=TRUE   Route SerialPortLib to UART0 (0x11002000) instead of framebuffer
  DEFINE FB_ADDR   = 0x7B2B0000
  DEFINE FB_STRIDE = 736

!include MT6765Pkg/MT6765Pkg.dsc

[BuildOptions]
  # Ubuntu 26.04 GCC 15 emits __stack_chk_fail calls under LTO/EDK2; disable SSP for clean EDK2 behavior.
!if ($(EXTENDED_RAM) == TRUE) && ($(MT6765_SMP) == TRUE)
  GCC:*_*_*_CC_FLAGS    = -fno-stack-protector -DOPPO_A31_EXTENDED_RAM -DOPPO_A31_SMP
  GCC:*_*_*_ASLPP_FLAGS = -DOPPO_A31_SMP
!elseif $(EXTENDED_RAM) == TRUE
  GCC:*_*_*_CC_FLAGS    = -fno-stack-protector -DOPPO_A31_EXTENDED_RAM
!elseif $(MT6765_SMP) == TRUE
  GCC:*_*_*_CC_FLAGS    = -fno-stack-protector -DOPPO_A31_SMP
  GCC:*_*_*_ASLPP_FLAGS = -DOPPO_A31_SMP
!else
  GCC:*_*_*_CC_FLAGS    = -fno-stack-protector
!endif

[PcdsFixedAtBuild.common]
  gEfiMdeModulePkgTokenSpaceGuid.PcdFirmwareVersionString|L"OPPO-A31-UEFI-0.1"

  #
  # DRAM Layout (Oppo A31 2020: 4 GB default = 0x100000000; 6 GB = 0x180000000)
  #
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x40000000
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x100000000

  gEmbeddedTokenSpaceGuid.PcdPrePiStackBase|0x40C00000
  gEmbeddedTokenSpaceGuid.PcdPrePiStackSize|0x00040000
  gMT6765PkgTokenSpaceGuid.PcdUefiMemPoolBase|0x40D00000
  gMT6765PkgTokenSpaceGuid.PcdUefiMemPoolSize|0x03300000
  gArmTokenSpaceGuid.PcdCpuVectorBaseAddress|0x40C40000

  #
  # CPU topology: 1 core for initial bring-up, 8 cores (4+4 Cortex-A53) with -D MT6765_SMP=TRUE
  #
!if $(MT6765_SMP) == TRUE
  gArmPlatformTokenSpaceGuid.PcdCoreCount|8
  gArmPlatformTokenSpaceGuid.PcdClusterCount|2
!else
  gArmPlatformTokenSpaceGuid.PcdCoreCount|1
  gArmPlatformTokenSpaceGuid.PcdClusterCount|1
!endif

  # Keep console clean (errors + warnings only; avoids noisy InstallProtocolInterface spam over Shell>)
  gEfiMdePkgTokenSpaceGuid.PcdDebugPrintErrorLevel|0x80000002

  #
  # Display Panel: Oppo A31 (CPH2015 / OP4C7D) - 6.5" IPS LCD, 720x1600, 32 bpp
  # NOTE: MediaTek LK often aligns horizontal stride to 32 pixels (ALIGN_TO_32(720) = 736).
  # Override FB_ADDR / FB_STRIDE from your stock LK/DTB dump if screen is blank or sheared!
  #
  gMT6765PkgTokenSpaceGuid.PcdMipiFrameBufferAddress|$(FB_ADDR)
  gMT6765PkgTokenSpaceGuid.PcdMipiFrameBufferWidth|720
  gMT6765PkgTokenSpaceGuid.PcdMipiFrameBufferHeight|1600
  gMT6765PkgTokenSpaceGuid.PcdMipiFrameBufferVisibleWidth|720
  gMT6765PkgTokenSpaceGuid.PcdMipiFrameBufferVisibleHeight|1600
  gMT6765PkgTokenSpaceGuid.PcdMipiFrameBufferPixelBpp|32
  gMT6765PkgTokenSpaceGuid.PcdMipiFrameBufferStride|$(FB_STRIDE)
  gMT6765PkgTokenSpaceGuid.PcdMipiFrameBufferUseBgra|TRUE

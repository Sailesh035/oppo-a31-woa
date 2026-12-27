#ifndef _DEVICE_MEMORY_MAP_H_
#define _DEVICE_MEMORY_MAP_H_

#include <Library/ArmLib.h>

#define MAX_ARM_MEMORY_REGION_DESCRIPTOR_COUNT 128

/* Below flag is used for system memory */
#define SYSTEM_MEMORY_RESOURCE_ATTR_CAPABILITIES                               \
  EFI_RESOURCE_ATTRIBUTE_PRESENT | EFI_RESOURCE_ATTRIBUTE_INITIALIZED |        \
      EFI_RESOURCE_ATTRIBUTE_TESTED | EFI_RESOURCE_ATTRIBUTE_UNCACHEABLE |     \
      EFI_RESOURCE_ATTRIBUTE_WRITE_COMBINEABLE |                               \
      EFI_RESOURCE_ATTRIBUTE_WRITE_THROUGH_CACHEABLE |                         \
      EFI_RESOURCE_ATTRIBUTE_WRITE_BACK_CACHEABLE |                            \
      EFI_RESOURCE_ATTRIBUTE_EXECUTION_PROTECTABLE

typedef enum { NoHob, AddMem, AddDev, HobOnlyNoCacheSetting, MaxMem } DeviceMemoryAddHob;

#define MEMORY_REGION_NAME_MAX_LENGTH 32

typedef struct {
  CHAR8                        Name[MEMORY_REGION_NAME_MAX_LENGTH];
  EFI_PHYSICAL_ADDRESS         Address;
  UINT64                       Length;
  DeviceMemoryAddHob           HobOption;
  EFI_RESOURCE_TYPE            ResourceType;
  EFI_RESOURCE_ATTRIBUTE_TYPE  ResourceAttribute;
  EFI_MEMORY_TYPE              MemoryType;
  ARM_MEMORY_REGION_ATTRIBUTES ArmAttributes;
} ARM_MEMORY_REGION_DESCRIPTOR_EX, *PARM_MEMORY_REGION_DESCRIPTOR_EX;

#define MEM_RES EFI_RESOURCE_MEMORY_RESERVED
#define MMAP_IO EFI_RESOURCE_MEMORY_MAPPED_IO
#define SYS_MEM EFI_RESOURCE_SYSTEM_MEMORY

#define SYS_MEM_CAP SYSTEM_MEMORY_RESOURCE_ATTR_CAPABILITIES
#define INITIALIZED EFI_RESOURCE_ATTRIBUTE_INITIALIZED
#define WRITE_COMBINEABLE EFI_RESOURCE_ATTRIBUTE_WRITE_COMBINEABLE
#define UNCACHEABLE EFI_RESOURCE_ATTRIBUTE_UNCACHEABLE

#define Reserv EfiReservedMemoryType
#define Conv EfiConventionalMemory
#define BsData EfiBootServicesData
#define BsCode EfiBootServicesCode
#define RtData EfiRuntimeServicesData
#define RtCode EfiRuntimeServicesCode
#define MmIO EfiMemoryMappedIO

#define NS_DEVICE ARM_MEMORY_REGION_ATTRIBUTE_NONSECURE_DEVICE
#define DEVICE ARM_MEMORY_REGION_ATTRIBUTE_NONSECURE_DEVICE
#define WRITE_THROUGH ARM_MEMORY_REGION_ATTRIBUTE_WRITE_THROUGH
#define WRITE_THROUGH_XN ARM_MEMORY_REGION_ATTRIBUTE_WRITE_THROUGH
#define WRITE_BACK ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK
#define WRITE_BACK_XN ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK
#define UNCACHED_UNBUFFERED ARM_MEMORY_REGION_ATTRIBUTE_UNCACHED_UNBUFFERED
#define UNCACHED_UNBUFFERED_XN ARM_MEMORY_REGION_ATTRIBUTE_UNCACHED_UNBUFFERED

/*
 * Oppo A31 (CPH2015 / OP4C7D) - MediaTek MT6765 (Helio P35) Memory Map
 *
 * IMPORTANT:
 * - Split non-overlapping layout: upstream edk2-mt6765 had HLOS 1 overlapping
 *   ATF Reserved (0x47D80000..0x47DD0000), which corrupts TrustZone/ATF!
 * - Reserved addresses below are based on MT6765 reference map (edk2-mt6765).
 *   BEFORE enabling extended RAM / booting Windows, dump your phone's real
 *   DTB / /proc/iomem using tools/extract_mtk_params.py and verify:
 *     * ATF Reserved, SPM, TEE, SSPM, SCP, Display Reserved
 *     * Any Oppo-specific regions (ramoops/pstore, md1img modem, consys, etc.)
 */
static ARM_MEMORY_REGION_DESCRIPTOR_EX gDeviceMemoryDescriptorEx[] = {
/*                                                    EFI_RESOURCE_ EFI_RESOURCE_ATTRIBUTE_ EFI_MEMORY_TYPE ARM_REGION_ATTRIBUTE_
     MemLabel(32 Char.),  MemBase,    MemSize, BuildHob, ResourceType, ResourceAttribute, MemoryType, CacheAttributes
*/

//--------------------- Peripherals / MMIO ---------------------
    /* Covers GIC (0x0C000000), WDT (0x10007000), UART0 (0x11002000), MSDC0/eMMC (0x11230000), USB, etc.
     * MUST be MMAP_IO / MmIO (not MEM_RES / RtCode) so Windows winload.efi SetVirtualAddressMap() succeeds!
     */
    {"Periphs",           0x00000000, 0x1B000000, AddMem, MMAP_IO, UNCACHEABLE,  MmIO,   NS_DEVICE},

//--------------------- DRAM (Base 0x40000000) -----------------
    {"HLOS 0",            0x40000000, 0x00C00000, AddMem, SYS_MEM, SYS_MEM_CAP,  Conv,   WRITE_BACK_XN},
    {"UEFI Stack",        0x40C00000, 0x00040000, AddMem, SYS_MEM, SYS_MEM_CAP,  BsData, WRITE_BACK},
    {"CPU Vectors",       0x40C40000, 0x00010000, AddMem, SYS_MEM, SYS_MEM_CAP,  BsCode, WRITE_BACK},
    {"HLOS 1A",           0x40C50000, 0x07030000, AddMem, SYS_MEM, SYS_MEM_CAP,  Conv,   WRITE_BACK},
    /* Verified directly from stock Oppo A31 boot.img DTB (extracted_0.dtb): */
    {"ram_console",       0x47C80000, 0x00010000, AddMem, MEM_RES, SYS_MEM_CAP,  Reserv, WRITE_BACK},
    {"pstore",            0x47C90000, 0x000E0000, AddMem, MEM_RES, SYS_MEM_CAP,  Reserv, WRITE_BACK},
    {"minirdump",         0x47D70000, 0x00010000, AddMem, MEM_RES, SYS_MEM_CAP,  Reserv, WRITE_BACK},
    {"ATF Reserved",      0x47D80000, 0x00050000, AddMem, MEM_RES, SYS_MEM_CAP,  Reserv, WRITE_BACK}, /* TODO_VERIFY_FROM_DUMP */
    {"HLOS 1B",           0x47DD0000, 0x08230000, AddMem, SYS_MEM, SYS_MEM_CAP,  Conv,   WRITE_BACK},
    {"UEFI FD",           0x50000000, 0x00200000, AddMem, SYS_MEM, SYS_MEM_CAP,  BsCode, WRITE_BACK},

#ifdef OPPO_A31_EXTENDED_RAM
    /* Extended RAM regions for WinPE / Windows 10 ARM64 boot.
     * VERIFY against Oppo A31 /proc/iomem and stock DTB reserved-memory first!
     */
    {"HLOS 2",            0x50200000, 0x27DF0000, AddMem, SYS_MEM, SYS_MEM_CAP,  Conv,   WRITE_BACK},
#endif
    {"SPM Reserved",      0x77FF0000, 0x00010000, AddMem, MEM_RES, SYS_MEM_CAP,  Reserv, WRITE_BACK}, /* TODO_VERIFY_FROM_DUMP */
#ifdef OPPO_A31_EXTENDED_RAM
    {"HLOS 3",            0x78000000, 0x03200000, AddMem, SYS_MEM, SYS_MEM_CAP,  Conv,   WRITE_BACK},
#endif
    /* Verified from real Oppo A31 (CPH2015) DISP_OVL0: fb=0x7B2B0000, sz=0x47E000 (720x1600, stride 736).
     * Cover 0x7B200000..0x7CD00000 (27 MiB) for triple-buffered display + LK logo buffer.
     */
    {"Display Reserved",  0x7B200000, 0x01B00000, AddMem, MEM_RES, SYS_MEM_CAP,  Reserv, UNCACHED_UNBUFFERED_XN},
    {"TEE Reserved",      0x7CD00000, 0x03200000, AddMem, MEM_RES, SYS_MEM_CAP,  Reserv, WRITE_BACK}, /* TODO_VERIFY_FROM_DUMP */
    {"SSPM Reserved",     0x7FF00000, 0x000C0000, AddMem, MEM_RES, SYS_MEM_CAP,  Reserv, WRITE_BACK}, /* TODO_VERIFY_FROM_DUMP */
#ifdef OPPO_A31_EXTENDED_RAM
    {"HLOS 4",            0x80000000, 0x1F900000, AddMem, SYS_MEM, SYS_MEM_CAP,  Conv,   WRITE_BACK},
#endif
    {"SCP Reserved",      0x9F900000, 0x00600000, AddMem, MEM_RES, SYS_MEM_CAP,  Reserv, WRITE_BACK}, /* TODO_VERIFY_FROM_DUMP */
#ifdef OPPO_A31_EXTENDED_RAM
    /* Remainder of 4 GB DRAM (0x40000000..0x140000000) above SCP.
     * For 6 GB variant (CPH2015/2073/2081 6GB), extend upper bound after DTB check.
     */
    {"HLOS 5 (4GB)",      0xA0000000, 0xA0000000, AddMem, SYS_MEM, SYS_MEM_CAP,  Conv,   WRITE_BACK},
#endif

    /* Terminator for MMU */
    { "Terminator", 0, 0, 0, 0, 0, 0, 0}};

#endif

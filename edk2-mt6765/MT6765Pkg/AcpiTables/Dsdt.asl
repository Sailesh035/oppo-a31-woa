/** @file
  Differentiated System Description Table (DSDT) for Oppo A31 (CPH2015 / MT6765)

  Defines CPU clusters/cores matching Madt.aslc.
  NOTE: Peripheral devices (MSDC0 eMMC, USB, I2C, GPIO, UART, PowerVR GPU)
  cannot be bound until corresponding Windows ARM64 KMDF/WDDM drivers exist.
**/

#include "ArmPlatform.h"

DefinitionBlock("DsdtTable.aml", "DSDT", 2, "OPPO  ", "OPPOA31 ", EFI_ACPI_ARM_OEM_REVISION) {
  Scope(_SB) {
    Method (_OSC, 4, Serialized) {
      CreateDWordField (Arg3, 0x00, STS0)
      CreateDWordField (Arg3, 0x04, CAP0)
      Return (Arg3)
    }

    // Cluster 0: 4x Cortex-A53 @ 2.3 GHz (MPIDR 0x000..0x003)
    Device (CLU0) {
      Name (_HID, "ACPI0010")
      Name (_UID, 0)

      Device (CPU0) {
        Name (_HID, "ACPI0007")
        Name (_UID, 0)
      }
#ifdef OPPO_A31_SMP
      Device (CPU1) {
        Name (_HID, "ACPI0007")
        Name (_UID, 1)
      }
      Device (CPU2) {
        Name (_HID, "ACPI0007")
        Name (_UID, 2)
      }
      Device (CPU3) {
        Name (_HID, "ACPI0007")
        Name (_UID, 3)
      }
#endif
    }

#ifdef OPPO_A31_SMP
    // Cluster 1: 4x Cortex-A53 @ 1.8 GHz (MPIDR 0x100..0x103)
    Device (CLU1) {
      Name (_HID, "ACPI0010")
      Name (_UID, 1)

      Device (CPU4) {
        Name (_HID, "ACPI0007")
        Name (_UID, 4)
      }
      Device (CPU5) {
        Name (_HID, "ACPI0007")
        Name (_UID, 5)
      }
      Device (CPU6) {
        Name (_HID, "ACPI0007")
        Name (_UID, 6)
      }
      Device (CPU7) {
        Name (_HID, "ACPI0007")
        Name (_UID, 7)
      }
    }
#endif

    // Novatek NF_NT36525B (HLT) SPI touchscreen on SPI3 (0x11013000).
    // Uses Windows 10 ARM64 KMDF + VHF driver (mtk_nvt_touch.sys).
    Device (TCHP) {
      Name (_HID, "NVT3652")
      Name (_UID, 0)
      Method (_STA, 0, NotSerialized) {
        Return (0x0F)
      }
      Name (_CRS, ResourceTemplate () {
        Memory32Fixed (ReadWrite, 0x11013000, 0x1000) // SPI3 controller
        Memory32Fixed (ReadWrite, 0x10005000, 0x1000) // GPIO (TP_RST=178, IRQ=0)
        Memory32Fixed (ReadWrite, 0x10001000, 0x1000) // INFRACFG_AO (CLK_IFR_SPI3)
      })
    }
  }
}

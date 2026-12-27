/*
 * mtk_nvt_touch.c - Windows 10 ARM64 KMDF + VHF Multi-Touch Driver
 * Target: Oppo A31 (CPH2015 / MT6765) - Novatek NF_NT36525B (HLT) on SPI3
 *
 * Uses the exact verified register layout and wire protocol from:
 *   - MT6765 kernel-4.9: drivers/spi/spi-mt65xx.c
 *   - MT6765 kernel-4.9: drivers/input/touchscreen/oppo_touchscreen/Novatek/NT36525B_noflash/
 *   - Verified live on Oppo A31 hardware in EDK2 UEFI v22.
 *
 * Exposes a standard Windows HID Multi-Touch Digitizer (up to 5 contacts, 720x1600)
 * via Virtual HID Framework (VHF / vhf.sys).
 */

#include <ntddk.h>
#include <wdf.h>
#include <hidport.h>
#include <vhf.h>

#define MTK_NVT_POOL_TAG        'tvNM'

/* Verified physical MMIO bases (Oppo A31 / MT6765) */
#define SPI3_PHYS_BASE          0x11013000ULL
#define GPIO_PHYS_BASE          0x10005000ULL
#define INFRA_PHYS_BASE         0x10001000ULL
#define MMIO_MAP_SIZE           0x1000UL

/* MT6765 SPI3 register offsets (spi-mt65xx.c, enhance_timing=true) */
#define SPI_CFG0_REG            (0x00 / 4)
#define SPI_CFG1_REG            (0x04 / 4)
#define SPI_TX_DATA_REG         (0x10 / 4)
#define SPI_RX_DATA_REG         (0x14 / 4)
#define SPI_CMD_REG             (0x18 / 4)
#define SPI_STATUS0_REG         (0x1C / 4)
#define SPI_PAD_SEL_REG         (0x24 / 4)
#define SPI_CFG2_REG            (0x28 / 4)

/* MT6765 GPIO offsets (pinctrl-mtk-mt6765.h) */
#define GPIO_DIR_178            (0x050 / 4)
#define GPIO_DOUT_178           (0x150 / 4)
#define GPIO_DIN_0              (0x200 / 4)
#define GPIO_MODE_178           (0x460 / 4)
#define GPIO_MODE_21_23         (0x320 / 4)
#define GPIO_MODE_24            (0x330 / 4)

/* INFRACFG_AO CLK_IFR_SPI3 clear register (bit 10) */
#define INFRA_IFR4_CG_CLR       (0x0A8 / 4)

/* Novatek NT36525B registers (NT36672A_memory_map) */
#define NVT_EVENT_BUF_ADDR      0x21C00U
#define NVT_SWRST_N8_ADDR       0x3F0FEU
#define NVT_BOOT_RDY_ADDR       0x3F10DU
#define NVT_BLD_CRC_EN_ADDR     0x3F30EU
#define NVT_BLD_CRC_FLAG_ADDR   0x3F133U
#define NVT_ILM_DES_ADDR        0x3F128U
#define NVT_ILM_LEN_ADDR        0x3F118U
#define NVT_ILM_GCRC_ADDR       0x3F100U
#define NVT_DLM_DES_ADDR        0x3F12CU
#define NVT_DLM_LEN_ADDR        0x3F130U
#define NVT_DLM_GCRC_ADDR       0x3F104U

#define PANEL_WIDTH             720
#define PANEL_HEIGHT            1600
#define MAX_CONTACTS            5
#define REPORT_ID_TOUCH         1
#define REPORT_ID_MAX_COUNT     2
#define POLL_INTERVAL_MS        10

/*
 * Standard Windows Multi-Touch Digitizer HID Report Descriptor
 * (Report ID 1: up to 5 contacts with TipSwitch, ContactId, X[0..719], Y[0..1599], ContactCount)
 * (Report ID 2: Feature report returning Maximum Contact Count = 5)
 */
static const UCHAR g_HidReportDescriptor[] = {
    0x05, 0x0D,                         // Usage Page (Digitizer)
    0x09, 0x04,                         // Usage (Touch Screen)
    0xA1, 0x01,                         // Collection (Application)
    0x85, REPORT_ID_TOUCH,              //   Report ID (1)

    /* Finger 1..5 logical collections */
    #define FINGER_COLLECTION \
    0x09, 0x22,                         /*   Usage (Finger) */ \
    0xA1, 0x02,                         /*   Collection (Logical) */ \
    0x09, 0x42,                         /*     Usage (Tip Switch) */ \
    0x15, 0x00,                         /*     Logical Minimum (0) */ \
    0x25, 0x01,                         /*     Logical Maximum (1) */ \
    0x75, 0x01,                         /*     Report Size (1) */ \
    0x95, 0x01,                         /*     Report Count (1) */ \
    0x81, 0x02,                         /*     Input (Data, Var, Abs) */ \
    0x09, 0x47,                         /*     Usage (Confidence) */ \
    0x75, 0x01,                         /*     Report Size (1) */ \
    0x95, 0x01,                         /*     Report Count (1) */ \
    0x81, 0x02,                         /*     Input (Data, Var, Abs) */ \
    0x75, 0x06,                         /*     Report Size (6) - padding */ \
    0x95, 0x01,                         /*     Report Count (1) */ \
    0x81, 0x03,                         /*     Input (Const, Var, Abs) */ \
    0x09, 0x51,                         /*     Usage (Contact Identifier) */ \
    0x75, 0x08,                         /*     Report Size (8) */ \
    0x95, 0x01,                         /*     Report Count (1) */ \
    0x25, 0x0F,                         /*     Logical Maximum (15) */ \
    0x81, 0x02,                         /*     Input (Data, Var, Abs) */ \
    0x05, 0x01,                         /*     Usage Page (Generic Desktop) */ \
    0x09, 0x30,                         /*     Usage (X) */ \
    0x75, 0x10,                         /*     Report Size (16) */ \
    0x95, 0x01,                         /*     Report Count (1) */ \
    0x15, 0x00,                         /*     Logical Minimum (0) */ \
    0x26, 0xCF, 0x02,                   /*     Logical Maximum (719) */ \
    0x81, 0x02,                         /*     Input (Data, Var, Abs) */ \
    0x09, 0x31,                         /*     Usage (Y) */ \
    0x26, 0x3F, 0x06,                   /*     Logical Maximum (1599) */ \
    0x81, 0x02,                         /*     Input (Data, Var, Abs) */ \
    0x05, 0x0D,                         /*     Usage Page (Digitizer) */ \
    0xC0                                /*   End Collection */

    FINGER_COLLECTION,
    FINGER_COLLECTION,
    FINGER_COLLECTION,
    FINGER_COLLECTION,
    FINGER_COLLECTION,
    #undef FINGER_COLLECTION

    /* Actual contact count */
    0x05, 0x0D,                         //   Usage Page (Digitizer)
    0x09, 0x54,                         //   Usage (Contact Count)
    0x15, 0x00,                         //   Logical Minimum (0)
    0x25, MAX_CONTACTS,                 //   Logical Maximum (5)
    0x75, 0x08,                         //   Report Size (8)
    0x95, 0x01,                         //   Report Count (1)
    0x81, 0x02,                         //   Input (Data, Var, Abs)

    /* Scan Time (100us units, wrapping 16-bit) */
    0x09, 0x56,                         //   Usage (Scan Time)
    0x15, 0x00,                         //   Logical Minimum (0)
    0x27, 0xFF, 0xFF, 0x00, 0x00,       //   Logical Maximum (65535)
    0x75, 0x10,                         //   Report Size (16)
    0x95, 0x01,                         //   Report Count (1)
    0x81, 0x02,                         //   Input (Data, Var, Abs)

    /* Feature report: Contact Count Maximum */
    0x85, REPORT_ID_MAX_COUNT,          //   Report ID (2)
    0x09, 0x55,                         //   Usage (Contact Count Maximum)
    0x25, MAX_CONTACTS,                 //   Logical Maximum (5)
    0x75, 0x08,                         //   Report Size (8)
    0x95, 0x01,                         //   Report Count (1)
    0xB1, 0x02,                         //   Feature (Data, Var, Abs)

    0xC0                                // End Collection
};

#pragma pack(push, 1)
typedef struct _TOUCH_CONTACT {
    UCHAR  Flags;     /* bit0 = TipSwitch, bit1 = Confidence */
    UCHAR  ContactId;
    USHORT X;
    USHORT Y;
} TOUCH_CONTACT;

typedef struct _TOUCH_INPUT_REPORT {
    UCHAR         ReportId;
    TOUCH_CONTACT Contacts[MAX_CONTACTS];
    UCHAR         ContactCount;
    USHORT        ScanTime;
} TOUCH_INPUT_REPORT;
#pragma pack(pop)

typedef struct _DEVICE_CONTEXT {
    volatile ULONG* SpiBase;
    volatile ULONG* GpioBase;
    volatile ULONG* InfraBase;
    VHFHANDLE       VhfHandle;
    WDFTIMER        PollTimer;
    WDFSPINLOCK     SpiLock;
    WDFWORKITEM     DiagWorkItem;
    ULONG           PrevMask;
    USHORT          ScanTime;
    BOOLEAN         FwRecoveryTried;
    BOOLEAN         MappedSpi;
    BOOLEAN         MappedGpio;
    BOOLEAN         MappedInfra;
    /* Live diagnostic counters exported to HKLM\SOFTWARE\MtkNvtDiag */
    ULONG           InitVer;
    ULONG           InitRst;
    ULONG           FwReload;
    ULONG           AfterVer;
    ULONG           AfterRst;
    ULONG           Polls;
    ULONG           Irq;
    ULONG           LiveRst;
    ULONG           Pd0;
    ULONG           Pd4;
    ULONG           Touches;
    ULONG           VhfSubmits;
    ULONG           VhfStatus;
    ULONG           LastX;
    ULONG           LastY;
    ULONG           LastB0;
    ULONG           DiagBusy;
} DEVICE_CONTEXT, *PDEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, GetDeviceContext);

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD EvtDeviceAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE EvtPrepareHardware;
EVT_WDF_DEVICE_RELEASE_HARDWARE EvtReleaseHardware;
EVT_WDF_TIMER EvtPollTimer;
EVT_WDF_WORKITEM EvtDiagWorkItem;
EVT_VHF_ASYNC_OPERATION EvtVhfGetFeature;

static VOID RegWriteDword(HANDLE Key, PCWSTR Name, ULONG Val)
{
    UNICODE_STRING ValName;
    RtlInitUnicodeString(&ValName, Name);
    ZwSetValueKey(Key, &ValName, 0, REG_DWORD, &Val, sizeof(Val));
}

static VOID WriteDiagToRegistry(PDEVICE_CONTEXT Ctx)
{
    UNICODE_STRING KeyPath;
    OBJECT_ATTRIBUTES Oa;
    HANDLE Key = NULL;
    ULONG Disp = 0;

    RtlInitUnicodeString(&KeyPath, L"\\Registry\\Machine\\SOFTWARE\\MtkNvtDiag");
    InitializeObjectAttributes(&Oa, &KeyPath, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (!NT_SUCCESS(ZwCreateKey(&Key, KEY_SET_VALUE, &Oa, 0, NULL, REG_OPTION_VOLATILE, &Disp))) {
        return;
    }

    RegWriteDword(Key, L"InitVer",    Ctx->InitVer);
    RegWriteDword(Key, L"InitRst",    Ctx->InitRst);
    RegWriteDword(Key, L"FwReload",   Ctx->FwReload);
    RegWriteDword(Key, L"AfterVer",   Ctx->AfterVer);
    RegWriteDword(Key, L"AfterRst",   Ctx->AfterRst);
    RegWriteDword(Key, L"Polls",      Ctx->Polls);
    RegWriteDword(Key, L"Irq",        Ctx->Irq);
    RegWriteDword(Key, L"LiveRst",    Ctx->LiveRst);
    RegWriteDword(Key, L"Pd0",        Ctx->Pd0);
    RegWriteDword(Key, L"Pd4",        Ctx->Pd4);
    RegWriteDword(Key, L"Touches",    Ctx->Touches);
    RegWriteDword(Key, L"VhfSubmits", Ctx->VhfSubmits);
    RegWriteDword(Key, L"VhfStatus",  Ctx->VhfStatus);
    RegWriteDword(Key, L"LastX",      Ctx->LastX);
    RegWriteDword(Key, L"LastY",      Ctx->LastY);
    RegWriteDword(Key, L"LastB0",     Ctx->LastB0);
    ZwClose(Key);
}

VOID EvtDiagWorkItem(IN WDFWORKITEM WorkItem)
{
    WDFDEVICE Device = (WDFDEVICE)WdfWorkItemGetParentObject(WorkItem);
    PDEVICE_CONTEXT Ctx = GetDeviceContext(Device);
    WriteDiagToRegistry(Ctx);
    Ctx->DiagBusy = 0;
}

static VOID DelayUs(ULONG Us)
{
    KeStallExecutionProcessor(Us);
}

static VOID Spi3Init(PDEVICE_CONTEXT Ctx)
{
    WRITE_REGISTER_ULONG((PULONG)&Ctx->InfraBase[INFRA_IFR4_CG_CLR], (1U << 10));
    ULONG M2 = READ_REGISTER_ULONG((PULONG)&Ctx->GpioBase[GPIO_MODE_21_23]);
    ULONG M3 = READ_REGISTER_ULONG((PULONG)&Ctx->GpioBase[GPIO_MODE_24]);
    WRITE_REGISTER_ULONG((PULONG)&Ctx->GpioBase[GPIO_MODE_21_23], (M2 & 0x000FFFFFU) | 0x11100000U);
    WRITE_REGISTER_ULONG((PULONG)&Ctx->GpioBase[GPIO_MODE_24],    (M3 & 0xFFFFFFF0U) | 0x00000001U);

    /* Ensure TP_RST (GPIO 178) is output high - NEVER touch LCD reset GPIO 45! */
    ULONG M178 = READ_REGISTER_ULONG((PULONG)&Ctx->GpioBase[GPIO_MODE_178]);
    WRITE_REGISTER_ULONG((PULONG)&Ctx->GpioBase[GPIO_MODE_178], M178 & ~(0xFU << 8));
    WRITE_REGISTER_ULONG((PULONG)&Ctx->GpioBase[GPIO_DIR_178],
        READ_REGISTER_ULONG((PULONG)&Ctx->GpioBase[GPIO_DIR_178]) | (1U << 18));
    WRITE_REGISTER_ULONG((PULONG)&Ctx->GpioBase[GPIO_DOUT_178],
        READ_REGISTER_ULONG((PULONG)&Ctx->GpioBase[GPIO_DOUT_178]) | (1U << 18));

    WRITE_REGISTER_ULONG((PULONG)&Ctx->SpiBase[SPI_CMD_REG], (1U << 2));
    DelayUs(100);
    WRITE_REGISTER_ULONG((PULONG)&Ctx->SpiBase[SPI_CMD_REG],
        (1U << 12) | (1U << 13) | (1U << 16) | (1U << 17));
    WRITE_REGISTER_ULONG((PULONG)&Ctx->SpiBase[SPI_PAD_SEL_REG], 0);
    WRITE_REGISTER_ULONG((PULONG)&Ctx->SpiBase[SPI_CFG0_REG], (25U << 16) | 25U);
    WRITE_REGISTER_ULONG((PULONG)&Ctx->SpiBase[SPI_CFG2_REG], (8U << 16) | 8U);
}

static VOID Spi3Xfer(PDEVICE_CONTEXT Ctx, const UCHAR* Tx, UCHAR* Rx, ULONG Len)
{
    ULONG i, b, w, tmo;

    WRITE_REGISTER_ULONG((PULONG)&Ctx->SpiBase[SPI_CFG1_REG], 15U | ((Len - 1U) << 16));
    for (i = 0; i < Len; i += 4) {
        w = 0;
        for (b = 0; b < 4 && (i + b) < Len; b++) {
            w |= ((ULONG)Tx[i + b]) << (b * 8);
        }
        WRITE_REGISTER_ULONG((PULONG)&Ctx->SpiBase[SPI_TX_DATA_REG], w);
    }

    WRITE_REGISTER_ULONG((PULONG)&Ctx->SpiBase[SPI_CMD_REG],
        READ_REGISTER_ULONG((PULONG)&Ctx->SpiBase[SPI_CMD_REG]) | 1U);

    tmo = 200000;
    while ((READ_REGISTER_ULONG((PULONG)&Ctx->SpiBase[SPI_STATUS0_REG]) & 1U) == 0 && --tmo) {
    }

    for (i = 0; i < Len; i += 4) {
        w = READ_REGISTER_ULONG((PULONG)&Ctx->SpiBase[SPI_RX_DATA_REG]);
        if (Rx != NULL) {
            for (b = 0; b < 4 && (i + b) < Len; b++) {
                Rx[i + b] = (UCHAR)((w >> (b * 8)) & 0xFFU);
            }
        }
    }
}

static VOID NvtWrite(PDEVICE_CONTEXT Ctx, UCHAR* Buf, ULONG Len)
{
    Buf[0] |= 0x80U;
    Spi3Xfer(Ctx, Buf, NULL, Len);
}

static VOID NvtSetPage(PDEVICE_CONTEXT Ctx, ULONG Addr)
{
    UCHAR Pg[3] = {
        0xFFU,
        (UCHAR)((Addr >> 15) & 0xFFU),
        (UCHAR)((Addr >> 7) & 0xFFU)
    };
    NvtWrite(Ctx, Pg, 3);
}

static VOID NvtWriteAddr(PDEVICE_CONTEXT Ctx, ULONG Addr, UCHAR Val)
{
    UCHAR W[2] = { (UCHAR)(Addr & 0x7FU), Val };
    NvtSetPage(Ctx, Addr);
    NvtWrite(Ctx, W, 2);
}

static VOID NvtRead(PDEVICE_CONTEXT Ctx, UCHAR Off, UCHAR* Out, ULONG Len)
{
    UCHAR Tx[32] = { 0 };
    UCHAR Rx[32] = { 0 };
    Tx[0] = Off & 0x7FU;
    Spi3Xfer(Ctx, Tx, Rx, Len + 1U);
    RtlCopyMemory(Out, Rx + 2, Len - 1U);
}

static ULONG ReadLe32(const UCHAR* P)
{
    return (ULONG)P[0] | ((ULONG)P[1] << 8) | ((ULONG)P[2] << 16) | ((ULONG)P[3] << 24);
}

static VOID NvtSetCrcBank(PDEVICE_CONTEXT Ctx, ULONG Da, ULONG Sr, ULONG La, ULONG Sz, ULONG Ga, ULONG Cr)
{
    UCHAR B[5];
    NvtSetPage(Ctx, Da);
    B[0] = (UCHAR)(Da & 0x7F); B[1] = (UCHAR)Sr; B[2] = (UCHAR)(Sr >> 8); B[3] = (UCHAR)(Sr >> 16);
    NvtWrite(Ctx, B, 4);
    NvtSetPage(Ctx, La);
    B[0] = (UCHAR)(La & 0x7F); B[1] = (UCHAR)Sz; B[2] = (UCHAR)(Sz >> 8);
    NvtWrite(Ctx, B, 3);
    NvtSetPage(Ctx, Ga);
    B[0] = (UCHAR)(Ga & 0x7F); B[1] = (UCHAR)Cr; B[2] = (UCHAR)(Cr >> 8); B[3] = (UCHAR)(Cr >> 16); B[4] = (UCHAR)(Cr >> 24);
    NvtWrite(Ctx, B, 5);
}

/*
 * Optional firmware reload from \SystemRoot\System32\drivers\nvt_hlt.bin
 * (Only needed if NT36525B reset after UEFI pre-load.)
 */
static BOOLEAN NvtTryReloadFirmware(PDEVICE_CONTEXT Ctx)
{
    UNICODE_STRING Path;
    OBJECT_ATTRIBUTES Oa;
    HANDLE FileHandle = NULL;
    IO_STATUS_BLOCK Iosb;
    FILE_STANDARD_INFORMATION Fsi;
    NTSTATUS Status;
    UCHAR* Fw = NULL;
    BOOLEAN Ok = FALSE;

    RtlInitUnicodeString(&Path, L"\\SystemRoot\\System32\\drivers\\nvt_hlt.bin");
    InitializeObjectAttributes(&Oa, &Path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);

    Status = ZwCreateFile(&FileHandle, GENERIC_READ, &Oa, &Iosb, NULL,
        FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, FILE_OPEN,
        FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0);
    if (!NT_SUCCESS(Status)) {
        return FALSE;
    }

    Status = ZwQueryInformationFile(FileHandle, &Iosb, &Fsi, sizeof(Fsi), FileStandardInformation);
    if (!NT_SUCCESS(Status) || Fsi.EndOfFile.QuadPart < 0x1000 || Fsi.EndOfFile.QuadPart > 0x40000) {
        ZwClose(FileHandle);
        return FALSE;
    }

    ULONG FwSize = Fsi.EndOfFile.LowPart;
    Fw = (UCHAR*)ExAllocatePool2(POOL_FLAG_NON_PAGED, FwSize, MTK_NVT_POOL_TAG);
    if (Fw == NULL) {
        ZwClose(FileHandle);
        return FALSE;
    }

    Status = ZwReadFile(FileHandle, NULL, NULL, NULL, &Iosb, Fw, FwSize, NULL, NULL);
    ZwClose(FileHandle);
    if (!NT_SUCCESS(Status)) {
        ExFreePoolWithTag(Fw, MTK_NVT_POOL_TAG);
        return FALSE;
    }

    ULONG HdrEnd  = ReadLe32(Fw);
    ULONG InfoNum = (HdrEnd > 0x30 && HdrEnd <= 0x400) ? ((HdrEnd - 0x30) / 0x10) : 0;
    ULONG OvlyNum = (Fw[0x28] & 0x10) ? (Fw[0x28] & 0x0F) : 0;
    ULONG DlmBin  = ReadLe32(Fw + 12);
    ULONG IlmSram = ReadLe32(Fw + 4),  IlmSize = ReadLe32(Fw + 8),  IlmCrc = ReadLe32(Fw + 0x18);
    ULONG DlmSram = ReadLe32(Fw + 16), DlmSize = ReadLe32(Fw + 20), DlmCrc = ReadLe32(Fw + 0x1C);
    ULONG PartTotal = 2 + InfoNum + OvlyNum;

    /* Reset TP_RST + SW bootloader reset */
    ULONG DOut = READ_REGISTER_ULONG((PULONG)&Ctx->GpioBase[GPIO_DOUT_178]);
    WRITE_REGISTER_ULONG((PULONG)&Ctx->GpioBase[GPIO_DOUT_178], DOut & ~(1U << 18));
    DelayUs(10000);
    WRITE_REGISTER_ULONG((PULONG)&Ctx->GpioBase[GPIO_DOUT_178], DOut | (1U << 18));
    DelayUs(20000);
    NvtWriteAddr(Ctx, NVT_SWRST_N8_ADDR, 0x69);
    DelayUs(5000);

    for (ULONG P = 0; P < PartTotal; P++) {
        ULONG Sram = 0, Sz = 0, Bin = 0;
        if (P == 0)      { Bin = HdrEnd; Sram = IlmSram; Sz = IlmSize; }
        else if (P == 1) { Bin = DlmBin; Sram = DlmSram; Sz = DlmSize; }
        else if (P < 2 + InfoNum) {
            ULONG O = 0x30 + (P - 2) * 0x10;
            Sram = ReadLe32(Fw + O); Sz = ReadLe32(Fw + O + 4); Bin = ReadLe32(Fw + O + 8);
        } else {
            ULONG O = DlmBin + (P - 2 - InfoNum) * 0x10;
            if (O + 16 <= FwSize) {
                Sram = ReadLe32(Fw + O); Sz = ReadLe32(Fw + O + 4); Bin = ReadLe32(Fw + O + 8);
            }
        }
        if (Sz == 0 || Bin + Sz + 1 > FwSize) continue;

        ULONG Left = Sz + 1;
        while (Left > 0) {
            /* Critical: clamp every SPI write to Novatek's 128-byte (0x80) page boundary! */
            ULONG PageLeft = 0x80U - (Sram & 0x7FU);
            ULONG Chunk = (Left > 30U) ? 30U : Left;
            if (Chunk > PageLeft) Chunk = PageLeft;
            UCHAR Pkt[32];
            NvtSetPage(Ctx, Sram);
            Pkt[0] = (UCHAR)(Sram & 0x7FU);
            RtlCopyMemory(Pkt + 1, Fw + Bin, Chunk);
            NvtWrite(Ctx, Pkt, Chunk + 1U);
            Sram += Chunk;
            Bin  += Chunk;
            Left -= Chunk;
        }
    }

    NvtSetCrcBank(Ctx, NVT_ILM_DES_ADDR, IlmSram, NVT_ILM_LEN_ADDR, IlmSize, NVT_ILM_GCRC_ADDR, IlmCrc);
    NvtSetCrcBank(Ctx, NVT_DLM_DES_ADDR, DlmSram, NVT_DLM_LEN_ADDR, DlmSize, NVT_DLM_GCRC_ADDR, DlmCrc);

    UCHAR CrcEn = 0;
    NvtSetPage(Ctx, NVT_BLD_CRC_EN_ADDR);
    NvtRead(Ctx, (UCHAR)(NVT_BLD_CRC_EN_ADDR & 0x7F), &CrcEn, 2);
    NvtWriteAddr(Ctx, NVT_BLD_CRC_EN_ADDR, CrcEn | 0x80U);
    NvtWriteAddr(Ctx, NVT_EVENT_BUF_ADDR | 0x60, 0x00);
    NvtWriteAddr(Ctx, NVT_EVENT_BUF_ADDR | 0x50, 0xAE);
    NvtWriteAddr(Ctx, NVT_BOOT_RDY_ADDR, 0x01);
    DelayUs(5000);
    NvtSetPage(Ctx, NVT_EVENT_BUF_ADDR);

    UCHAR Rst = 0;
    for (ULONG i = 0; i < 40; i++) {
        NvtRead(Ctx, 0x60, &Rst, 2);
        if (Rst >= 0xA0 && Rst <= 0xAF) { Ok = TRUE; break; }
        DelayUs(10000);
    }

    ExFreePoolWithTag(Fw, MTK_NVT_POOL_TAG);
    return Ok;
}

VOID EvtVhfGetFeature(
    IN PVOID                VhfClientContext,
    IN VHFOPERATIONHANDLE   VhfOperationHandle,
    IN PVOID                VhfOperationContext,
    IN PHID_XFER_PACKET     HidTransferPacket
    )
{
    UNREFERENCED_PARAMETER(VhfClientContext);
    UNREFERENCED_PARAMETER(VhfOperationContext);

    if (HidTransferPacket->reportId == REPORT_ID_MAX_COUNT &&
        HidTransferPacket->reportBufferLen >= 2) {
        HidTransferPacket->reportBuffer[0] = REPORT_ID_MAX_COUNT;
        HidTransferPacket->reportBuffer[1] = MAX_CONTACTS;
        VhfAsyncOperationComplete(VhfOperationHandle, STATUS_SUCCESS);
    } else {
        VhfAsyncOperationComplete(VhfOperationHandle, STATUS_INVALID_PARAMETER);
    }
}

VOID EvtPollTimer(IN WDFTIMER Timer)
{
    WDFDEVICE Device = (WDFDEVICE)WdfTimerGetParentObject(Timer);
    PDEVICE_CONTEXT Ctx = GetDeviceContext(Device);

    if (Ctx->SpiBase == NULL || Ctx->GpioBase == NULL || Ctx->VhfHandle == NULL) {
        return;
    }

    Ctx->Polls++;
    Ctx->ScanTime = (USHORT)(Ctx->ScanTime + (POLL_INTERVAL_MS * 10U));

    /* Record live GPIO 0 (IRQ active low), but poll SPI3 anyway so a missed edge cannot stall touch. */
    ULONG Irq = READ_REGISTER_ULONG((PULONG)&Ctx->GpioBase[GPIO_DIN_0]) & 1U;
    Ctx->Irq = Irq;

    UCHAR Pd[32] = { 0 };
    UCHAR LiveRst = 0;
    WdfSpinLockAcquire(Ctx->SpiLock);
    NvtSetPage(Ctx, NVT_EVENT_BUF_ADDR);
    if ((Ctx->Polls % 25U) == 1U) {
        NvtRead(Ctx, 0x60, &LiveRst, 2);
        Ctx->LiveRst = LiveRst;
    }
    NvtRead(Ctx, 0x00, Pd, 30);
    WdfSpinLockRelease(Ctx->SpiLock);

    Ctx->Pd0 = ((ULONG)Pd[0] << 24) | ((ULONG)Pd[1] << 16) | ((ULONG)Pd[2] << 8) | (ULONG)Pd[3];
    Ctx->Pd4 = ((ULONG)Pd[4] << 24) | ((ULONG)Pd[5] << 16) | ((ULONG)Pd[6] << 8) | (ULONG)Pd[7];

    /* Skip Novatek recovery/init patterns (0x77 / 0xFE / 0xFD). */
    BOOLEAN ValidFrame = !((Pd[0] == 0x77 && Pd[1] == 0x77) ||
                           (Pd[0] == 0xFE && Pd[1] == 0xFE) ||
                           (Pd[0] == 0xFD && Pd[1] == 0xFD));

    if (ValidFrame) {
        TOUCH_INPUT_REPORT Report;
        RtlZeroMemory(&Report, sizeof(Report));
        Report.ReportId = REPORT_ID_TOUCH;
        Report.ScanTime = Ctx->ScanTime;

        ULONG CurMask = 0;
        UCHAR Count = 0;
        for (ULONG i = 0; i < MAX_CONTACTS; i++) {
            ULONG pos = i * 6;
            if (pos + 4 >= 29) break;
            UCHAR b0 = Pd[pos];
            UCHAR pid = (UCHAR)((b0 >> 3) - 1);
            UCHAR status = b0 & 0x07;
            if (pid < MAX_CONTACTS && (status == 0x01 || status == 0x02)) {
                USHORT x = (USHORT)(((ULONG)Pd[pos + 1] << 4) | (Pd[pos + 3] >> 4));
                USHORT y = (USHORT)(((ULONG)Pd[pos + 2] << 4) | (Pd[pos + 3] & 0x0F));
                if (x < PANEL_WIDTH && y < PANEL_HEIGHT) {
                    Report.Contacts[Count].Flags     = 0x03; /* TipSwitch=1, Confidence=1 */
                    Report.Contacts[Count].ContactId = pid;
                    Report.Contacts[Count].X         = x;
                    Report.Contacts[Count].Y         = y;
                    CurMask |= (1U << pid);
                    Ctx->LastX  = x;
                    Ctx->LastY  = y;
                    Ctx->LastB0 = b0;
                    Count++;
                }
            }
        }

        if (Count > 0) {
            Ctx->Touches += Count;
        }

        /* Submit report on any contact active OR on final lift-up (PrevMask != 0 -> CurMask == 0). */
        if (Count > 0 || Ctx->PrevMask != 0) {
            Report.ContactCount = Count;
            HID_XFER_PACKET Xfer;
            Xfer.reportBuffer    = (PUCHAR)&Report;
            Xfer.reportBufferLen = sizeof(Report);
            Xfer.reportId        = REPORT_ID_TOUCH;
            Ctx->VhfStatus = (ULONG)VhfReadReportSubmit(Ctx->VhfHandle, &Xfer);
            Ctx->VhfSubmits++;
            Ctx->PrevMask = CurMask;
        }
    }

    if (Ctx->DiagWorkItem && ((Ctx->Polls % 25U) == 1U || Ctx->PrevMask != 0) && Ctx->DiagBusy == 0) {
        Ctx->DiagBusy = 1;
        WdfWorkItemEnqueue(Ctx->DiagWorkItem);
    }
}

NTSTATUS EvtPrepareHardware(
    IN WDFDEVICE    Device,
    IN WDFCMRESLIST ResourcesRaw,
    IN WDFCMRESLIST ResourcesTranslated
    )
{
    UNREFERENCED_PARAMETER(ResourcesRaw);
    UNREFERENCED_PARAMETER(ResourcesTranslated);

    PDEVICE_CONTEXT Ctx = GetDeviceContext(Device);
    PHYSICAL_ADDRESS Pa;

    Pa.QuadPart = SPI3_PHYS_BASE;
    Ctx->SpiBase = (volatile ULONG*)MmMapIoSpaceEx(Pa, MMIO_MAP_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
    if (!Ctx->SpiBase) return STATUS_INSUFFICIENT_RESOURCES;
    Ctx->MappedSpi = TRUE;

    Pa.QuadPart = GPIO_PHYS_BASE;
    Ctx->GpioBase = (volatile ULONG*)MmMapIoSpaceEx(Pa, MMIO_MAP_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
    if (!Ctx->GpioBase) return STATUS_INSUFFICIENT_RESOURCES;
    Ctx->MappedGpio = TRUE;

    Pa.QuadPart = INFRA_PHYS_BASE;
    Ctx->InfraBase = (volatile ULONG*)MmMapIoSpaceEx(Pa, MMIO_MAP_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
    if (!Ctx->InfraBase) return STATUS_INSUFFICIENT_RESOURCES;
    Ctx->MappedInfra = TRUE;

    Spi3Init(Ctx);

    /* If UEFI did not pre-load NT36525B firmware (or chip reset), try loading nvt_hlt.bin. */
    UCHAR Fi[4] = { 0 };
    UCHAR Rst = 0;
    NvtSetPage(Ctx, NVT_EVENT_BUF_ADDR | 0x78);
    NvtRead(Ctx, 0x78, Fi, 3);
    NvtSetPage(Ctx, NVT_EVENT_BUF_ADDR);
    NvtRead(Ctx, 0x60, &Rst, 2);
    Ctx->InitVer = ((ULONG)Fi[0] << 8) | (ULONG)Fi[1];
    Ctx->InitRst = Rst;

    if ((UCHAR)(Fi[0] + Fi[1]) != 0xFFU || Rst < 0xA0 || Rst > 0xAF) {
        Ctx->FwReload = NvtTryReloadFirmware(Ctx) ? 1U : 2U;
        Fi[0] = Fi[1] = 0;
        Rst = 0;
        NvtSetPage(Ctx, NVT_EVENT_BUF_ADDR | 0x78);
        NvtRead(Ctx, 0x78, Fi, 3);
        NvtSetPage(Ctx, NVT_EVENT_BUF_ADDR);
        NvtRead(Ctx, 0x60, &Rst, 2);
    }
    Ctx->AfterVer = ((ULONG)Fi[0] << 8) | (ULONG)Fi[1];
    Ctx->AfterRst = Rst;
    NvtSetPage(Ctx, NVT_EVENT_BUF_ADDR);
    WriteDiagToRegistry(Ctx);

    VHF_CONFIG VhfCfg;
    VHF_CONFIG_INIT(&VhfCfg,
        WdfDeviceWdmGetDeviceObject(Device),
        sizeof(g_HidReportDescriptor),
        (PUCHAR)g_HidReportDescriptor);
    VhfCfg.VhfClientContext = Ctx;
    VhfCfg.EvtVhfAsyncOperationGetFeature = EvtVhfGetFeature;
    VhfCfg.VendorID  = 0x0603; /* Novatek */
    VhfCfg.ProductID = 0x525B; /* NT36525B */
    VhfCfg.VersionNumber = 0x0100;

    NTSTATUS Status = VhfCreate(&VhfCfg, &Ctx->VhfHandle);
    if (!NT_SUCCESS(Status)) return Status;

    Status = VhfStart(Ctx->VhfHandle);
    if (!NT_SUCCESS(Status)) return Status;

    WdfTimerStart(Ctx->PollTimer, WDF_REL_TIMEOUT_IN_MS(POLL_INTERVAL_MS));
    return STATUS_SUCCESS;
}

NTSTATUS EvtReleaseHardware(
    IN WDFDEVICE    Device,
    IN WDFCMRESLIST ResourcesTranslated
    )
{
    UNREFERENCED_PARAMETER(ResourcesTranslated);
    PDEVICE_CONTEXT Ctx = GetDeviceContext(Device);

    if (Ctx->PollTimer) WdfTimerStop(Ctx->PollTimer, TRUE);
    if (Ctx->VhfHandle) {
        VhfDelete(Ctx->VhfHandle, TRUE);
        Ctx->VhfHandle = NULL;
    }
    if (Ctx->MappedSpi && Ctx->SpiBase)     { MmUnmapIoSpace((PVOID)Ctx->SpiBase, MMIO_MAP_SIZE);   Ctx->MappedSpi = FALSE; }
    if (Ctx->MappedGpio && Ctx->GpioBase)   { MmUnmapIoSpace((PVOID)Ctx->GpioBase, MMIO_MAP_SIZE);  Ctx->MappedGpio = FALSE; }
    if (Ctx->MappedInfra && Ctx->InfraBase) { MmUnmapIoSpace((PVOID)Ctx->InfraBase, MMIO_MAP_SIZE); Ctx->MappedInfra = FALSE; }
    return STATUS_SUCCESS;
}

NTSTATUS EvtDeviceAdd(
    IN WDFDRIVER       Driver,
    IN PWDFDEVICE_INIT DeviceInit
    )
{
    UNREFERENCED_PARAMETER(Driver);

    WDF_PNPPOWER_EVENT_CALLBACKS Pnp;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&Pnp);
    Pnp.EvtDevicePrepareHardware = EvtPrepareHardware;
    Pnp.EvtDeviceReleaseHardware = EvtReleaseHardware;
    WdfDeviceInitSetPnpPowerEventCallbacks(DeviceInit, &Pnp);

    WDF_OBJECT_ATTRIBUTES Attr;
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&Attr, DEVICE_CONTEXT);

    WDFDEVICE Device;
    NTSTATUS Status = WdfDeviceCreate(&DeviceInit, &Attr, &Device);
    if (!NT_SUCCESS(Status)) return Status;

    PDEVICE_CONTEXT Ctx = GetDeviceContext(Device);
    RtlZeroMemory(Ctx, sizeof(*Ctx));

    WDF_OBJECT_ATTRIBUTES LockAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&LockAttr);
    LockAttr.ParentObject = Device;
    Status = WdfSpinLockCreate(&LockAttr, &Ctx->SpiLock);
    if (!NT_SUCCESS(Status)) return Status;

    WDF_TIMER_CONFIG TimerCfg;
    WDF_TIMER_CONFIG_INIT_PERIODIC(&TimerCfg, EvtPollTimer, POLL_INTERVAL_MS);
    WDF_OBJECT_ATTRIBUTES TimerAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&TimerAttr);
    TimerAttr.ParentObject = Device;
    Status = WdfTimerCreate(&TimerCfg, &TimerAttr, &Ctx->PollTimer);
    if (!NT_SUCCESS(Status)) return Status;

    WDF_WORKITEM_CONFIG WiCfg;
    WDF_WORKITEM_CONFIG_INIT(&WiCfg, EvtDiagWorkItem);
    WDF_OBJECT_ATTRIBUTES WiAttr;
    WDF_OBJECT_ATTRIBUTES_INIT(&WiAttr);
    WiAttr.ParentObject = Device;
    Status = WdfWorkItemCreate(&WiCfg, &WiAttr, &Ctx->DiagWorkItem);
    return Status;
}

NTSTATUS DriverEntry(
    IN PDRIVER_OBJECT  DriverObject,
    IN PUNICODE_STRING RegistryPath
    )
{
    WDF_DRIVER_CONFIG Cfg;
    WDF_DRIVER_CONFIG_INIT(&Cfg, EvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &Cfg, WDF_NO_HANDLE);
}

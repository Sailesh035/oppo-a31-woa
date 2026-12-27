$iso = "C:\Users\Unrealmac\Downloads\en-us_windows_10_iot_enterprise_ltsc_2021_arm64_dvd_e8d4fc46\en-us_windows_10_iot_enterprise_ltsc_2021_arm64_dvd_e8d4fc46\en-us_windows_10_iot_enterprise_ltsc_2021_arm64_dvd_e8d4fc46.iso"
Write-Host "ISO size:" ((Get-Item -LiteralPath $iso).Length / 1MB) "MiB"
$img = Mount-DiskImage -ImagePath $iso -PassThru -StorageType ISO
try {
    $vol = $img | Get-Volume
    $drv = "$($vol.DriveLetter):\"
    Write-Host "Mounted at $drv"
    foreach ($rel in @("efi\boot\bootaa64.efi","efi\microsoft\boot\bcd","efi\microsoft\boot\boot.sdi","boot\boot.sdi","sources\boot.wim","sources\install.wim")) {
        $p = Join-Path $drv $rel
        if (Test-Path $p) {
            $len = (Get-Item $p).Length
            Write-Host ("  OK  {0,-28} {1,10:N2} MiB ({2} bytes)" -f $rel, ($len/1MB), $len)
        } else {
            Write-Host ("  --  {0}" -f $rel)
        }
    }
    Write-Host "Top-level:"
    Get-ChildItem $drv | Select-Object Name,Length | Format-Table -AutoSize
} finally {
    Dismount-DiskImage -ImagePath $iso | Out-Null
}

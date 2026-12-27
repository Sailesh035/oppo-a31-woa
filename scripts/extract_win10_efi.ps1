$iso = "C:\Users\Unrealmac\Downloads\en-us_windows_10_iot_enterprise_ltsc_2021_arm64_dvd_e8d4fc46\en-us_windows_10_iot_enterprise_ltsc_2021_arm64_dvd_e8d4fc46\en-us_windows_10_iot_enterprise_ltsc_2021_arm64_dvd_e8d4fc46.iso"
$out = "C:\Users\Unrealmac\oppo-a31-woa\win10_efi"
New-Item -ItemType Directory -Force -Path "$out\efi\boot","$out\efi\microsoft\boot","$out\boot","$out\sources" | Out-Null
$img = Mount-DiskImage -ImagePath $iso -PassThru -StorageType ISO
try {
    $drv = "$((Get-Volume -DiskImage $img).DriveLetter):\"
    Copy-Item -LiteralPath "$drv\efi\boot\bootaa64.efi" -Destination "$out\efi\boot\bootaa64.efi" -Force
    Copy-Item -LiteralPath "$drv\efi\microsoft\boot\bcd" -Destination "$out\efi\microsoft\boot\bcd" -Force
    Copy-Item -LiteralPath "$drv\efi\microsoft\boot\resources" -Destination "$out\efi\microsoft\boot\resources" -Recurse -Force -ErrorAction SilentlyContinue
    Copy-Item -LiteralPath "$drv\boot\boot.sdi" -Destination "$out\boot\boot.sdi" -Force
    Copy-Item -LiteralPath "$drv\sources\boot.wim" -Destination "$out\sources\boot.wim" -Force
    Set-Content -Path "$out\startup.nsh" -Value "FS0:\EFI\BOOT\BOOTAA64.EFI" -NoNewline
    Write-Host "Extracted Win10 ARM64 EFI + WinPE payload OK:"
    Get-ChildItem -Recurse -File $out | Select-Object FullName,Length | Format-Table -AutoSize
} finally {
    Dismount-DiskImage -ImagePath $iso | Out-Null
}

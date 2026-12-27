$iso = "C:\Users\Unrealmac\Downloads\en-us_windows_10_iot_enterprise_ltsc_2021_arm64_dvd_e8d4fc46\en-us_windows_10_iot_enterprise_ltsc_2021_arm64_dvd_e8d4fc46\en-us_windows_10_iot_enterprise_ltsc_2021_arm64_dvd_e8d4fc46.iso"
$out = "C:\Users\Unrealmac\oppo-a31-woa\win10_efi"
$img = Mount-DiskImage -ImagePath $iso -PassThru -StorageType ISO
Start-Sleep -Seconds 2
try {
    $vol = Get-Volume -DiskImage $img
    $drv = "$($vol.DriveLetter):\"
    Write-Host "Mounted at $drv"
    Write-Host "=== ISO \efi\microsoft\boot\ ==="
    Get-ChildItem -Recurse "$drv\efi\microsoft\boot" | Select-Object FullName,Length | Format-Table -AutoSize
    if (Test-Path "$drv\efi\microsoft\boot\fonts") {
        Copy-Item -LiteralPath "$drv\efi\microsoft\boot\fonts" -Destination "$out\efi\microsoft\boot\fonts" -Recurse -Force
    }
    if (Test-Path "$drv\efi\microsoft\boot\en-us") {
        Copy-Item -LiteralPath "$drv\efi\microsoft\boot\en-us" -Destination "$out\efi\microsoft\boot\en-us" -Recurse -Force
    }
    Write-Host "=== Also checking \boot\ ==="
    Get-ChildItem "$drv\boot" | Select-Object Name,Length | Format-Table -AutoSize
    Write-Host "=== Copied to win10_efi ==="
    Get-ChildItem -Recurse -File "$out\efi\microsoft\boot" | Select-Object FullName,Length | Format-Table -AutoSize
} finally {
    Dismount-DiskImage -ImagePath $iso | Out-Null
}

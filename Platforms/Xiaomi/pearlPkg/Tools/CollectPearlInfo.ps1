<#
  Pearl (Xiaomi Redmi Note 12T Pro, MT6895/MT6896) read-only hardware info collector.

  This script only reads Windows/CIM/PnP/driver-file state and writes the
  resulting text report to -OutFile.  It does not install/remove drivers,
  restart devices, write firmware, change registry values or touch hardware.

  Run from an elevated Windows PowerShell prompt for complete PnP/CIM data:
    powershell -NoProfile -ExecutionPolicy Bypass -File CollectPearlInfo.ps1
    powershell -NoProfile -ExecutionPolicy Bypass -File CollectPearlInfo.ps1 -OutFile C:\pearl-info.txt
#>
[CmdletBinding()]
param(
  [string]$OutFile = ""
)

if ([string]::IsNullOrWhiteSpace($OutFile)) {
  $OutFile = Join-Path (Get-Location) ("pearl-info-" + (Get-Date -Format "yyyyMMdd-HHmmss") + ".txt")
}
$OutFile = [System.IO.Path]::GetFullPath($OutFile)
$script:Lines = New-Object System.Collections.Generic.List[string]

function Add-Line {
  param([string]$Text = "")
  $script:Lines.Add($Text)
  Write-Host $Text
}

function Add-Header {
  param([string]$Title)
  Add-Line ""
  Add-Line ("=" * 78)
  Add-Line ("== " + $Title)
  Add-Line ("=" * 78)
}

function Add-CommandOutput {
  param([string]$Title, [scriptblock]$Block)
  Add-Line ""
  Add-Line ("--- " + $Title + " ---")
  try {
    $out = & $Block 2>&1 | Out-String -Width 240
    if ([string]::IsNullOrWhiteSpace($out)) {
      Add-Line "(no output)"
    } else {
      Add-Line $out.TrimEnd()
    }
  } catch {
    Add-Line ("ERROR: " + $_.Exception.Message)
  }
}

function Add-FileInfo {
  param([string]$Path)
  try {
    if (-not (Test-Path -LiteralPath $Path)) {
      Add-Line ("MISSING: " + $Path)
      return
    }
    $item = Get-Item -LiteralPath $Path -Force -ErrorAction Stop
    if ($item.PSIsContainer) {
      Add-Line ("DIRECTORY: " + $item.FullName)
      Get-ChildItem -LiteralPath $Path -Force -ErrorAction Stop |
        Select-Object Name, Length, LastWriteTime |
        Sort-Object Name |
        Format-Table -AutoSize |
        Out-String -Width 240 |
        ForEach-Object { Add-Line $_.TrimEnd() }
    } else {
      $hash = ""
      try { $hash = (Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256 -ErrorAction Stop).Hash } catch { $hash = "n/a" }
      Add-Line ("FILE: " + $item.FullName + " length=" + $item.Length +
                " lastwrite=" + $item.LastWriteTime + " sha256=" + $hash)
    }
  } catch {
    Add-Line ("ERROR reading " + $Path + ": " + $_.Exception.Message)
  }
}

function Add-TailFile {
  param([string]$Path, [int]$Tail = 200)
  Add-Line ""
  Add-Line ("--- TAIL " + $Path + " (last " + $Tail + " lines) ---")
  try {
    if (-not (Test-Path -LiteralPath $Path)) {
      Add-Line ("MISSING: " + $Path)
      return
    }
    $lines = @(Get-Content -LiteralPath $Path -ErrorAction Stop)
    $shown = [Math]::Min($Tail, $lines.Count)
    Add-Line ("lines=" + $lines.Count + " shown=" + $shown)
    if ($lines.Count -gt $Tail) {
      $lines = $lines[($lines.Count - $Tail)..($lines.Count - 1)]
    }
    foreach ($line in $lines) { Add-Line $line }
  } catch {
    Add-Line ("ERROR: " + $_.Exception.Message)
  }
}

function Add-PnpFilter {
  param([string]$Title, [string]$Pattern)
  Add-CommandOutput $Title {
    Get-PnpDevice -ErrorAction Stop |
      Where-Object {
        ($_.InstanceId -match $Pattern) -or ($_.FriendlyName -match $Pattern)
      } |
      Select-Object Status, Class, FriendlyName, InstanceId, Problem, ProblemDescription |
      Sort-Object InstanceId |
      Format-Table -AutoSize
  }
}

Add-Header "PEARL READ-ONLY HARDWARE REPORT"
Add-Line ("Generated: " + (Get-Date).ToString("yyyy-MM-dd HH:mm:ss zzz"))
Add-Line ("Computer : " + $env:COMPUTERNAME)
Add-Line ("User     : " + $env:USERNAME)
Add-Line ("Output   : " + $OutFile)
Add-Line "READ-ONLY collector: no driver install/removal, no device restart, no firmware/registry/hardware writes."

Add-Header "SYSTEM / SMBIOS / CPU"
Add-CommandOutput "Win32_ComputerSystem" {
  Get-CimInstance Win32_ComputerSystem |
    Select-Object Manufacturer, Model, SystemFamily, SystemSKUNumber,
                  NumberOfLogicalProcessors, TotalPhysicalMemory |
    Format-List
}
Add-CommandOutput "Win32_BIOS" {
  Get-CimInstance Win32_BIOS |
    Select-Object Manufacturer, SMBIOSBIOSVersion, Version, ReleaseDate, SerialNumber |
    Format-List
}
Add-CommandOutput "Win32_BaseBoard" {
  Get-CimInstance Win32_BaseBoard |
    Select-Object Manufacturer, Product, Version, SerialNumber |
    Format-List
}
Add-CommandOutput "Win32_Processor" {
  Get-CimInstance Win32_Processor |
    Select-Object Name, Manufacturer, Description, NumberOfCores,
                  NumberOfLogicalProcessors, MaxClockSpeed, Architecture,
                  Family, ProcessorId |
    Format-List
}
Add-CommandOutput "HKLM BIOS registry strings" {
  Get-ItemProperty -Path "HKLM:\HARDWARE\DESCRIPTION\System\BIOS" -ErrorAction Stop |
    Select-Object *Manufacturer, *ProductName, *Version, *Family, *SKU, *BIOSVersion |
    Format-List
}
Add-CommandOutput "OS version" {
  Get-CimInstance Win32_OperatingSystem |
    Select-Object Caption, Version, BuildNumber, OSArchitecture, InstallDate |
    Format-List
}

Add-Header "ACPI / PNP DEVICES (PEARL EXPECTED HARDWARE IDS)"
Add-Line "Expected on pearl: ARMG0610 (GPU), MTKU0001 (UFS 3.1), MTKK0001 (buttons),"
Add-Line "MTKB6375 (BQ28Z610 + MT6375), NVT36672 (Novatek NT36672E touch),"
Add-Line "LM362730 (LM36273 backlight), PNP0D10 (XHCI).  SYNA3907 is yuechu-only."
Add-PnpFilter "Known pearl ACPI IDs" "ACPI\\(ARMG0610|MTKU0001|MTKK0001|MTKB6375|NVT36672|LM362730|PNP0D10|SYNA3907)"
Add-PnpFilter "All ACPI PnP devices" "^ACPI\\"
Add-CommandOutput "ACPI Enum registry keys" {
  Get-ChildItem -Path "HKLM:\SYSTEM\CurrentControlSet\Enum\ACPI" -ErrorAction Stop |
    Select-Object -ExpandProperty PSChildName |
    Sort-Object
}

Add-Header "DISPLAY / GPU"
Add-CommandOutput "Win32_VideoController" {
  Get-CimInstance Win32_VideoController |
    Select-Object Name, DriverVersion, DriverDate, Status,
                  CurrentHorizontalResolution, CurrentVerticalResolution,
                  VideoProcessor, AdapterCompatibility |
    Format-List
}
Add-PnpFilter "Display class PnP devices" "Display|ARMG0610|Mali"
Add-CommandOutput "Display PnP properties for ARMG0610" {
  Get-PnpDevice -ErrorAction Stop |
    Where-Object { $_.InstanceId -like "ACPI\ARMG0610*" } |
    ForEach-Object {
      $id = $_.InstanceId
      $_.InstanceId
      Get-PnpDeviceProperty -InstanceId $id -ErrorAction SilentlyContinue |
        Where-Object {
          $_.KeyName -in @(
            "DEVPKEY_Device_Status",
            "DEVPKEY_Device_ProblemCode",
            "DEVPKEY_Device_DriverVersion",
            "DEVPKEY_Device_DriverProvider",
            "DEVPKEY_Device_Class"
          )
        } |
        Select-Object KeyName, Data |
        Format-Table -AutoSize
    }
}
Add-FileInfo "C:\gpu_probe.txt"
Add-FileInfo "C:\mtkmali.log"
Add-TailFile "C:\gpu_probe.txt" 200
Add-TailFile "C:\mtkmali.log" 200

Add-Header "BATTERY / FUEL GAUGE"
Add-CommandOutput "Win32_Battery" {
  Get-CimInstance Win32_Battery |
    Select-Object Name, DeviceID, Status, EstimatedChargeRemaining,
                  BatteryStatus, DesignVoltage, EstimatedRunTime, Chemistry |
    Format-List
}
Add-CommandOutput "WMI BatteryStaticData / FullChargedCapacity / Status" {
  foreach ($cls in @("BatteryStaticData", "BatteryFullChargedCapacity", "BatteryStatus")) {
    "[" + $cls + "]"
    Get-CimInstance -Namespace root/WMI -ClassName $cls -ErrorAction Continue |
      Format-List *
  }
}
Add-PnpFilter "Battery class PnP devices" "Battery|MTKB6375|BQ28Z610|MT6375"
Add-FileInfo "C:\Windows\System32\drivers\mtkbat.sys"

Add-Header "TOUCH / BACKLIGHT"
Add-CommandOutput "Win32_PointingDevice" {
  Get-CimInstance Win32_PointingDevice |
    Select-Object Name, Manufacturer, Description, Status, PNPDeviceID |
    Format-List
}
Add-PnpFilter "Touch-related PnP devices (HID / Novatek / NVT)" "Touch|Novatek|NVT|NVT36672"
Add-PnpFilter "Backlight-related PnP devices (LM362730)" "LM362730|LM36273"
Add-CommandOutput "WmiMonitorBrightness" {
  Get-CimInstance -Namespace root/WMI -ClassName WmiMonitorBrightness -ErrorAction Stop |
    Select-Object InstanceName, CurrentBrightness, BrightnessLevel |
    Format-List
}
Add-CommandOutput "Win32_DesktopMonitor" {
  Get-CimInstance Win32_DesktopMonitor |
    Select-Object Name, DeviceID, ScreenWidth, ScreenHeight, Status |
    Format-List
}
Add-CommandOutput "Backlight / display driver files" {
  Get-ChildItem "C:\Windows\System32\drivers" -ErrorAction Stop |
    Where-Object { $_.Name -match "lm3627|backlight|bl_|nvt|novatek" } |
    Select-Object Name, Length, LastWriteTime |
    Format-Table -AutoSize
}

Add-Header "STORAGE / UFS / USB"
Add-CommandOutput "Win32_DiskDrive" {
  Get-CimInstance Win32_DiskDrive |
    Select-Object Model, Manufacturer, InterfaceType, Size, SerialNumber, PNPDeviceID |
    Format-List
}
Add-CommandOutput "Get-Disk / Get-PhysicalDisk" {
  Get-Disk -ErrorAction Continue | Format-Table -AutoSize
  Get-PhysicalDisk -ErrorAction Continue | Format-Table -AutoSize
}
Add-PnpFilter "UFS ACPI device" "MTKU0001|UFS"
Add-FileInfo "C:\Windows\System32\drivers\mtkufs.sys"
Add-CommandOutput "Win32_USBController" {
  Get-CimInstance Win32_USBController |
    Select-Object Name, Manufacturer, PNPDeviceID, Status |
    Format-List
}
Add-CommandOutput "Win32_USBHub (present)" {
  Get-CimInstance Win32_USBHub |
    Select-Object DeviceID, Name, Status |
    Format-Table -AutoSize
}
Add-PnpFilter "USB PnP devices" "PNP0D10|USB\\"
Add-CommandOutput "USB PnP device tree (selected)" {
  Get-PnpDevice -PresentOnly -ErrorAction Stop |
    Where-Object { $_.Class -in @("USB", "USBDevice", "HIDClass") } |
    Select-Object Status, Class, FriendlyName, InstanceId, Problem |
    Sort-Object Class, InstanceId |
    Format-Table -AutoSize
}

Add-Header "KEYS / INPUT"
Add-PnpFilter "Buttons ACPI device (MTKK0001)" "MTKK0001"
Add-CommandOutput "Win32_Keyboard" {
  Get-CimInstance Win32_Keyboard |
    Select-Object Name, Description, PNPDeviceID, Status |
    Format-List
}
Add-FileInfo "C:\Windows\System32\drivers\mtkkeys.sys"

Add-Header "WI-FI"
Add-CommandOutput "Get-NetAdapter" {
  Get-NetAdapter -IncludeHidden -ErrorAction Stop |
    Select-Object Name, InterfaceDescription, Status, MacAddress, LinkSpeed,
                  DriverFileName, DriverVersion, PnPDeviceID |
    Format-Table -AutoSize
}
Add-CommandOutput "Win32_NetworkAdapter (physical)" {
  Get-CimInstance Win32_NetworkAdapter |
    Where-Object { $_.PhysicalAdapter -eq $true } |
    Select-Object Name, Manufacturer, ProductName, ServiceName, PNPDeviceID,
                  MACAddress, NetConnectionStatus, Speed |
    Format-List
}
Add-CommandOutput "Service mtkwifi" {
  Get-Service -Name mtkwifi -ErrorAction Stop |
    Select-Object Name, DisplayName, Status, StartType |
    Format-List
}
Add-FileInfo "C:\Windows\System32\drivers\mtkwifi.sys"
Add-FileInfo "C:\mtkwifi.exe"
Add-FileInfo "C:\Windows\System32\drivers\mtkwifi"
Add-TailFile "C:\mtkwifi.log" 300

Add-Header "RELEVANT DRIVER FILES / STORE (FILTERED)"
Add-CommandOutput "Driver files under System32\drivers" {
  Get-ChildItem "C:\Windows\System32\drivers" -ErrorAction Stop |
    Where-Object { $_.Name -match "mtkwifi|mtkmali|mtkufs|mtkbat|mtkkeys|syna3907|nvt|lm3627" } |
    Select-Object Name, Length, LastWriteTime |
    Sort-Object Name |
    Format-Table -AutoSize
}
Add-CommandOutput "pnputil /enum-drivers (filtered, read-only)" {
  & pnputil.exe /enum-drivers 2>&1 |
    Select-String -Pattern "mtkwifi|mtkmali|mtkufs|mtkbat|mtkkeys|syna3907|novatek|nvt|lm3627|Mali|Synaptics" -Context 0,6
}

Add-Header "NOTES"
Add-Line "Pearl hardware expectations from stock DT / Pearl-XNU (read-only reference):"
Add-Line "  SoC      : MT6896 (Dimensity 8200-Ultra), SMBIOS model should not be Dimensity 8100 (rubens)."
Add-Line "  Display  : 1080x2460 IPS LCD, 1088px pitch/4352B stride, FB base 0xfe14f000, 0x1eb0000 reserved."
Add-Line "  Backlight: LM36273 on I2C6 0x11281000 addr 0x11; brightness regs 0x04/0x05."
Add-Line "  Touch    : Novatek NT36672E/NT36672C on SPI2 0x11012000, GPIO109..112, IRQ GPIO135."
Add-Line "  Battery  : BQ28Z610 on I2C7 0x11D04000 addr 0x55 + MT6375 on I2C5 0x11280000 addr 0x34."
Add-Line "  Wi-Fi    : CONNSYS EMI 0x8e500000/8MiB, WLAN DMA 0xbd000000/20MiB, MT6635-class combo."
Add-Line "  Buttons  : KPD bit0 = Volume Down; MT6363 TOPSTATUS bit3 = Volume Up, bit1 = Power."
Add-Line "  Note     : shared soc/mt6895/mtkkeys.sys uses yuechu polarity; use pearl/rubens polarity for Windows."
Add-Line ""
Add-Line "Report generation finished. No system state was modified."

try {
  Set-Content -LiteralPath $OutFile -Value $script:Lines -Encoding UTF8 -ErrorAction Stop
  Write-Host ""
  Write-Host ("Report saved: " + $OutFile)
} catch {
  Write-Host ("Failed to write report: " + $_.Exception.Message)
  exit 1
}

#Requires -Version 5.1
<#
.SYNOPSIS
    安全诊断并修复刚接入的 Windows 移动硬盘（不格式化、不删分区）。

.DESCRIPTION
    针对 U 盘 / USB 移动硬盘的常见问题做只读诊断 + 安全修复：
      - 磁盘脱机 -> 联机
      - 只读属性 -> 清除
      - 缺少盘符 -> 分配空闲盘符
      - NTFS/exFAT/FAT32 有脏标记 -> chkdsk /f
    遇到 RAW、未初始化、BitLocker 未解锁时只报告，不自动破坏数据。

    必须在「本机 Windows」以管理员身份运行。云端 Agent 看不到你电脑上的 USB 硬盘。

.EXAMPLE
    右键「以管理员身份运行」Fix-ExternalDisk.bat
#>
[CmdletBinding()]
param(
    [switch]$SkipChkdsk,
    [string]$LogPath
)

$ErrorActionPreference = 'Continue'
$OutputEncoding = [System.Text.Encoding]::UTF8
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
chcp 65001 | Out-Null

function Test-Administrator {
    $id = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($id)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Write-Step {
    param([string]$Message, [string]$Level = 'INFO')
    $color = switch ($Level) {
        'OK'    { 'Green' }
        'WARN'  { 'Yellow' }
        'ERROR' { 'Red' }
        default { 'Cyan' }
    }
    $line = '[{0}] {1}  {2}' -f (Get-Date -Format 'HH:mm:ss'), $Level, $Message
    Write-Host $line -ForegroundColor $color
}

function Get-FreeDriveLetter {
    $used = Get-Volume | Where-Object { $_.DriveLetter } | ForEach-Object { $_.DriveLetter }
    foreach ($c in [char[]](68..90)) {  # D: .. Z:
        if ($used -notcontains $c) { return [string]$c }
    }
    return $null
}

function Get-ExternalDisks {
    $script:NeedsManualConfirm = $false
    $disks = @(Get-Disk | Where-Object { $_.Number -ne $null })
    $external = @($disks | Where-Object {
        $_.BusType -eq 'USB' -or
        $_.BusType -eq '1394' -or
        $_.BusType -eq 'SD' -or
        $_.BusType -eq 'MMC'
    })
    if ($external.Count -eq 0) {
        # 有些硬盘盒走 UAS，会被报成 SCSI/SAS。只把「非系统盘」列为候选，后面会请用户确认。
        $external = @($disks | Where-Object {
            -not $_.IsBoot -and -not $_.IsSystem -and (
                $_.BusType -in @('USB', 'SCSI', 'SAS', 'SD', 'MMC') -or
                $_.FriendlyName -match 'USB|External|Portable|WD |Seagate|Toshiba|Samsung T5|T7|Elements|My Passport'
            )
        })
        if ($external.Count -gt 0) {
            $script:NeedsManualConfirm = $true
        }
    }
    return $external
}

if (-not (Test-Administrator)) {
    Write-Step '请右键本脚本或 Fix-ExternalDisk.bat，选择「以管理员身份运行」。' 'ERROR'
    exit 1
}

if (-not $LogPath) {
    $stamp = Get-Date -Format 'yyyyMMdd-HHmmss'
    $LogPath = Join-Path $env:USERPROFILE "Desktop\Fix-ExternalDisk-$stamp.log"
}

Start-Transcript -Path $LogPath -Force | Out-Null
Write-Step "日志: $LogPath"
Write-Host ''
Write-Host '======== 移动硬盘安全修复 ========' -ForegroundColor White
Write-Host '不会格式化、不会删除分区。' -ForegroundColor White
Write-Host ''

Write-Step '1/5 枚举即插即用存储设备'
$storagePnP = @()
foreach ($cls in @('DiskDrive', 'USB', 'USBDevice', 'WPD', 'SCSIAdapter')) {
    $storagePnP += @(Get-PnpDevice -Class $cls -ErrorAction SilentlyContinue |
        Where-Object { $_.FriendlyName -match 'Disk|USB|Card|Storage|Mass|HDD|SSD|Portable|UAS' })
}
if ($storagePnP) {
    $storagePnP | Select-Object Status, Class, FriendlyName, InstanceId |
        Format-Table -AutoSize | Out-String | Write-Host
} else {
    Write-Step '即插即用列表里没有明显的 USB 存储设备。' 'WARN'
}

Write-Step '2/5 枚举磁盘 / 分区 / 卷'
$allDisks = @(Get-Disk)
$allDisks | Select-Object Number, FriendlyName, SerialNumber, BusType, PartitionStyle,
    OperationalStatus, HealthStatus, IsOffline, IsReadOnly, IsSystem, IsBoot,
    @{N='SizeGB';E={[math]::Round($_.Size/1GB,2)}} |
    Format-Table -AutoSize | Out-String | Write-Host

Get-Partition -ErrorAction SilentlyContinue |
    Select-Object DiskNumber, PartitionNumber, DriveLetter, Type, GptType, IsActive, IsHidden, IsOffline,
    @{N='SizeGB';E={[math]::Round($_.Size/1GB,2)}} |
    Format-Table -AutoSize | Out-String | Write-Host

Get-Volume -ErrorAction SilentlyContinue |
    Select-Object DriveLetter, FileSystemLabel, FileSystem, DriveType, HealthStatus,
    OperationalStatus, @{N='SizeGB';E={[math]::Round($_.Size/1GB,2)}},
    @{N='FreeGB';E={[math]::Round($_.SizeRemaining/1GB,2)}} |
    Format-Table -AutoSize | Out-String | Write-Host

Write-Step '3/5 识别移动硬盘'
$targets = @(Get-ExternalDisks)
if ($targets.Count -eq 0) {
    Write-Step '没有识别到 USB/外置硬盘。' 'ERROR'
    Write-Host ''
    Write-Host '请先在本机确认硬件，再重跑本脚本：' -ForegroundColor Yellow
    Write-Host '  1. 换机箱后面的 USB 口（优先 USB 2.0），避免只供电的前置口。'
    Write-Host '  2. 看硬盘盒指示灯是否亮；换数据线 / 换供电。'
    Write-Host '  3. Win + X -> 磁盘管理：是否出现「脱机 / 没有盘符 / RAW / 未初始化」。'
    Write-Host '     - 未初始化：不要初始化，先备份或专业恢复。'
    Write-Host '     - RAW：不要格式化，先用本脚本以外的恢复工具。'
    Write-Host '  4. 设备管理器 -> 通用串行总线控制器：有黄色感叹号则卸载后「扫描检测硬件改动」。'
    Write-Host '  5. 服务：确保 PlugPlay、USBSTOR 相关服务未禁用。'
    Write-Host ''

    Write-Step '尝试重启 USB 大容量存储服务（不影响已识别的系统盘）' 'WARN'
    foreach ($svcName in @('usbstor', 'UASPStor')) {
        $svc = Get-Service -Name $svcName -ErrorAction SilentlyContinue
        if ($svc) {
            try {
                Restart-Service -Name $svcName -Force -ErrorAction Stop
                Write-Step "已重启服务 $svcName" 'OK'
            } catch {
                Write-Step "无法重启 ${svcName}: $($_.Exception.Message)" 'WARN'
            }
        }
    }

    Write-Step '扫描即插即用硬件改动'
    try {
        pnputil /scan-devices | Out-Host
        Write-Step '已请求扫描硬件。' 'OK'
    } catch {
        Write-Step "扫描硬件失败: $($_.Exception.Message)" 'WARN'
    }

    $targets = @(Get-ExternalDisks)
}

if ($targets.Count -eq 0) {
    Write-Step '仍未发现外置盘。脚本不能修复「电脑根本没枚举到」的硬盘。' 'ERROR'
    Write-Step "完整日志已保存: $LogPath"
    Stop-Transcript | Out-Null
    exit 2
}

Write-Step ("找到 {0} 块候选外置盘。" -f $targets.Count) 'OK'
if ($script:NeedsManualConfirm) {
    Write-Step '这些盘不是标准 USB 总线（常见于 USB 硬盘盒/UAS）。请核对是不是你刚插入的移动硬盘：' 'WARN'
    $targets | Select-Object Number, FriendlyName, BusType, @{N='SizeGB';E={[math]::Round($_.Size/1GB,2)}} |
        Format-Table -AutoSize | Out-String | Write-Host
    $answer = Read-Host '输入 Y 继续修复，其他键退出'
    if ($answer -notmatch '^[Yy]$') {
        Write-Step '已取消。' 'WARN'
        Stop-Transcript | Out-Null
        exit 0
    }
}
$repaired = 0
$blocked = 0

Write-Step '4/5 安全修复每一块外置盘'
foreach ($disk in $targets) {
    Write-Host ''
    Write-Host ("---- Disk {0}: {1}  {2} GB  Bus={3}  Status={4} ----" -f `
        $disk.Number, $disk.FriendlyName, ([math]::Round($disk.Size/1GB,2)), $disk.BusType, $disk.OperationalStatus) `
        -ForegroundColor White

    if ($disk.IsBoot -or $disk.IsSystem) {
        Write-Step '跳过系统盘。' 'WARN'
        continue
    }

    if ($disk.PartitionStyle -eq 'Raw' -or $disk.PartitionStyle -eq 'RAW') {
        Write-Step '分区表为 RAW/未知。可能未初始化或分区表损坏。本脚本不会初始化或格式化，以免丢数据。' 'ERROR'
        Write-Step '请把磁盘管理截图发回，或改用本机 Cursor Agent 继续处理。' 'ERROR'
        $blocked++
        continue
    }

    if ($disk.IsOffline) {
        try {
            Set-Disk -Number $disk.Number -IsOffline $false -ErrorAction Stop
            Write-Step '已将磁盘联机。' 'OK'
            $repaired++
        } catch {
            Write-Step "联机失败: $($_.Exception.Message)" 'ERROR'
            $blocked++
            continue
        }
    }

    if ($disk.IsReadOnly) {
        try {
            Set-Disk -Number $disk.Number -IsReadOnly $false -ErrorAction Stop
            Write-Step '已清除磁盘只读。' 'OK'
            $repaired++
        } catch {
            Write-Step "清除只读失败（可能是物理写保护开关）: $($_.Exception.Message)" 'WARN'
        }
    }

    $parts = @(Get-Partition -DiskNumber $disk.Number -ErrorAction SilentlyContinue)
    if ($parts.Count -eq 0) {
        Write-Step '没有分区。本脚本不会新建分区或格式化。' 'ERROR'
        $blocked++
        continue
    }

    foreach ($part in $parts) {
        if ($part.Type -in @('Reserved', 'System', 'Recovery')) {
            continue
        }
        if ($part.Type -eq 'Unknown' -and $part.Size -lt 1GB) {
            continue
        }
        if ($part.IsHidden -and -not $part.DriveLetter -and $part.Size -lt 1GB) {
            continue
        }

        $vol = $null
        try {
            $vol = $part | Get-Volume -ErrorAction SilentlyContinue
        } catch {}

        if ($vol -and ($vol.FileSystem -eq 'Unknown' -or $vol.FileSystem -eq 'RAW')) {
            Write-Step ("分区 {0} 文件系统为 RAW/未知，不自动格式化。" -f $part.PartitionNumber) 'ERROR'
            $blocked++
            continue
        }

        if ($vol -and $vol.FileSystem -eq 'BitLocker') {
            Write-Step '该卷是 BitLocker 加密状态，请先解锁后再访问。' 'WARN'
            $blocked++
            continue
        }

        if (-not $part.DriveLetter) {
            $letter = Get-FreeDriveLetter
            if (-not $letter) {
                Write-Step '没有空闲盘符可分配。' 'ERROR'
                $blocked++
                continue
            }
            try {
                Set-Partition -DiskNumber $disk.Number -PartitionNumber $part.PartitionNumber -NewDriveLetter $letter -ErrorAction Stop
                Write-Step ("已分配盘符 {0}:" -f $letter) 'OK'
                $repaired++
                Start-Sleep -Seconds 1
                $vol = Get-Volume -DriveLetter $letter -ErrorAction SilentlyContinue
            } catch {
                Write-Step "分配盘符失败: $($_.Exception.Message)" 'ERROR'
                $blocked++
                continue
            }
        } else {
            Write-Step ("当前盘符 {0}:" -f $part.DriveLetter) 'OK'
        }

        if ($vol -and -not $SkipChkdsk -and $vol.DriveLetter -and $vol.FileSystem -in @('NTFS', 'exFAT', 'FAT32', 'FAT', 'ReFS')) {
            $drive = '{0}:' -f $vol.DriveLetter
            Write-Step ("对 {0} 做只读 chkdsk 预检..." -f $drive)
            $readonlyOut = & chkdsk.exe $drive 2>&1 | Out-String
            $readonlyOut | Write-Host
            $needsFix = $readonlyOut -match 'found in the file system|需要进行|found problems|Windows has found problems|dirty|chkdsk /F'
            if ($needsFix) {
                Write-Step ("{0} 需要修复，开始 chkdsk /f（可能需要几分钟到几十分钟）..." -f $drive) 'WARN'
                $fixOut = & chkdsk.exe $drive /f 2>&1 | Out-String
                $fixOut | Write-Host
                if ($LASTEXITCODE -eq 0) {
                    Write-Step ("{0} chkdsk /f 完成。" -f $drive) 'OK'
                    $repaired++
                } else {
                    Write-Step ("{0} chkdsk 退出码 {1}。" -f $drive, $LASTEXITCODE) 'WARN'
                    $blocked++
                }
            } else {
                Write-Step ("{0} 文件系统预检未发现必须立即修复的错误。" -f $drive) 'OK'
            }
        }
    }
}

Write-Host ''
Write-Step '5/5 修复后状态'
Get-Disk | Where-Object { $_.Number -in $targets.Number } |
    Select-Object Number, FriendlyName, BusType, OperationalStatus, HealthStatus, IsOffline, IsReadOnly,
    @{N='SizeGB';E={[math]::Round($_.Size/1GB,2)}} |
    Format-Table -AutoSize | Out-String | Write-Host

Get-Partition -ErrorAction SilentlyContinue |
    Where-Object { $_.DiskNumber -in $targets.Number } |
    Select-Object DiskNumber, PartitionNumber, DriveLetter, @{N='SizeGB';E={[math]::Round($_.Size/1GB,2)}} |
    Format-Table -AutoSize | Out-String | Write-Host

Write-Host ''
Write-Step ("完成。安全修复动作: {0}，需要人工处理: {1}" -f $repaired, $blocked)
Write-Step "日志: $LogPath"
Write-Host '请打开资源管理器，看移动硬盘是否已出现盘符。' -ForegroundColor White
Write-Host '若仍不可用，把桌面上的日志和「磁盘管理」截图发给本机 Cursor Agent。' -ForegroundColor White

Stop-Transcript | Out-Null
if ($blocked -gt 0 -and $repaired -eq 0) { exit 3 }
exit 0

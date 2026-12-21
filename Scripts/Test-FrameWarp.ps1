[CmdletBinding(DefaultParameterSetName = 'Live')]
param(
    [string] $PresentMonPath,
    [Parameter(ParameterSetName = 'Live')]
    [string] $ProcessName = 'Discovery-d.exe',
    [Parameter(ParameterSetName = 'Live')]
    [ValidateRange(1,3600)]
    [int] $Seconds = 30,
    [Parameter(Mandatory, ParameterSetName = 'Replay')]
    [string] $EtlPath
)

$ErrorActionPreference = 'Stop'
if (!$PresentMonPath) {
    $binaries = @(Get-ChildItem -LiteralPath $PSScriptRoot -Filter 'PresentMon-*-x64.exe' -File)
    if ($binaries.Count -ne 1) {
        throw 'Specify -PresentMonPath or place the script next to one x64 PresentMon console executable.'
    }
    $PresentMonPath = $binaries[0].FullName
}
$exe = (Resolve-Path -LiteralPath $PresentMonPath).Path
$session = "CX-PCL-$PID-$(Get-Date -Format yyyyMMdd-HHmmssfff)"
$csv = Join-Path (Split-Path -Parent $exe) "$session.csv"
$options = @('--session_name', $session, '--output_file', $csv, '--write_pcl_markers',
    '--qpc_time', '--track_frame_type', '--no_console_stats')

if ($PSCmdlet.ParameterSetName -eq 'Replay') {
    $options += @('--etl_file', (Resolve-Path -LiteralPath $EtlPath).Path)
} else {
    $name = $ProcessName -replace '\.exe$', ''
    $game = @(Get-Process -Name $name -ErrorAction SilentlyContinue)
    if ($game.Count -ne 1) {
        throw "Expected one running $name process. Start the game or specify -ProcessName."
    }
    $options += @('--process_id', $game[0].Id, '--timed', $Seconds, '--terminate_after_timed')
    Write-Host "Capturing $name for $Seconds seconds. Return to gameplay and rotate the camera."
}

& $exe @options
if ($LASTEXITCODE -ne 0) { throw "PresentMon exited with code $LASTEXITCODE." }
if (!(Test-Path -LiteralPath $csv)) { throw 'No CSV produced. Check the game process and ETW permissions.' }
Write-Host "CSV $csv"
$rows = Import-Csv -LiteralPath $csv
if (!$rows) { throw 'No frame rows were recorded.' }
$rows | Group-Object Application, ProcessID | ForEach-Object {
    $group = $_.Group
    [pscustomobject]@{
        Application = $group[0].Application
        ProcessID = $group[0].ProcessID
        Rows = $group.Count
        WarpDetected = @($group.Where({ $_.PCLFrameWarpDetected -eq '1' })).Count
        NoWarpMarker = @($group.Where({ $_.PCLFrameWarpDetected -eq '0' })).Count
        Unmatched = @($group.Where({ $_.PCLFrameWarpDetected -eq 'NA' })).Count
        CameraMarker = @($group.Where({ $_.PCLCameraConstructedQPC -ne 'NA' })).Count
    }
} | Format-Table -AutoSize

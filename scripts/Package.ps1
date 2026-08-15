[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet('Win32', 'x64')]
    [string] $Platform,

    [string] $Configuration = 'Release',
    [string] $Version = 'dev'
)

$ErrorActionPreference = 'Stop'

$repositoryRoot = Split-Path -Parent $PSScriptRoot
$architecture = if ($Platform -eq 'Win32') { 'x86' } else { 'x64' }
$stageRoot = Join-Path $repositoryRoot "dist/stage-$architecture"
$pluginSource = Join-Path $repositoryRoot "bin/$Platform/$Configuration/plugins/PowerMonitor.dll"
$librarySource = Join-Path $repositoryRoot ".deps/runtimes/win-$architecture/LibreHardwareMonitorLib.dll"
$runtimeSource = Join-Path $repositoryRoot '.deps/runtime'
$archivePath = Join-Path $repositoryRoot "dist/TrafficMonitorPowerMonitor_${Version}_${architecture}.zip"

if (!(Test-Path -LiteralPath $pluginSource)) {
    throw "Plugin output not found: $pluginSource"
}
if (!(Test-Path -LiteralPath $librarySource)) {
    throw "LibreHardwareMonitor library not found: $librarySource"
}

if (Test-Path -LiteralPath $stageRoot) {
    Remove-Item -LiteralPath $stageRoot -Recurse -Force
}
New-Item -ItemType Directory -Path (Join-Path $stageRoot 'plugins') -Force | Out-Null

Copy-Item -LiteralPath $pluginSource -Destination (Join-Path $stageRoot 'plugins/PowerMonitor.dll')
Copy-Item -LiteralPath $librarySource -Destination (Join-Path $stageRoot 'LibreHardwareMonitorLib.dll')
Copy-Item -Path (Join-Path $runtimeSource '*') -Destination $stageRoot
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'THIRD-PARTY-NOTICES.md') -Destination $stageRoot
Copy-Item -LiteralPath (Join-Path $repositoryRoot 'README.md') -Destination $stageRoot

if (Test-Path -LiteralPath $archivePath) {
    Remove-Item -LiteralPath $archivePath -Force
}
Compress-Archive -Path (Join-Path $stageRoot '*') -DestinationPath $archivePath -Force
Write-Output $archivePath

[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'

$repositoryRoot = Split-Path -Parent $PSScriptRoot
$manifest = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'dependencies.json') -Raw | ConvertFrom-Json
$destinationRoot = Join-Path $repositoryRoot '.deps'
$downloadRoot = Join-Path ([System.IO.Path]::GetTempPath()) "TrafficMonitorPowerMonitor-$([guid]::NewGuid().ToString('N'))"

function Get-VerifiedFile {
    param(
        [Parameter(Mandatory = $true)] [object] $Artifact,
        [Parameter(Mandatory = $true)] [string] $OutputPath
    )

    $directory = Split-Path -Parent $OutputPath
    New-Item -ItemType Directory -Path $directory -Force | Out-Null
    Invoke-WebRequest -Uri $Artifact.url -OutFile $OutputPath

    $actual = (Get-FileHash -LiteralPath $OutputPath -Algorithm SHA256).Hash.ToLowerInvariant()
    $expected = ([string] $Artifact.sha256).ToLowerInvariant()
    if ($actual -ne $expected) {
        throw "SHA-256 mismatch for $($Artifact.url). Expected $expected, got $actual."
    }
}

function Copy-ZipEntry {
    param(
        [Parameter(Mandatory = $true)] [System.IO.Compression.ZipArchive] $Archive,
        [Parameter(Mandatory = $true)] [string] $EntryPath,
        [Parameter(Mandatory = $true)] [string] $DestinationPath
    )

    $entry = $Archive.GetEntry($EntryPath)
    if ($null -eq $entry) {
        throw "Archive entry not found: $EntryPath"
    }

    $outputPath = Join-Path $destinationRoot $DestinationPath
    $directory = Split-Path -Parent $outputPath
    New-Item -ItemType Directory -Path $directory -Force | Out-Null
    $input = $entry.Open()
    $output = [System.IO.File]::Open($outputPath, [System.IO.FileMode]::Create, [System.IO.FileAccess]::Write)
    try {
        $input.CopyTo($output)
    }
    finally {
        $output.Dispose()
        $input.Dispose()
    }
}

try {
    if (Test-Path -LiteralPath $destinationRoot) {
        Remove-Item -LiteralPath $destinationRoot -Recurse -Force
    }
    New-Item -ItemType Directory -Path $destinationRoot -Force | Out-Null
    New-Item -ItemType Directory -Path $downloadRoot -Force | Out-Null
    Add-Type -AssemblyName System.IO.Compression.FileSystem

    $libraryArchivePath = Join-Path $downloadRoot 'LibreHardwareMonitor.nupkg'
    Get-VerifiedFile -Artifact $manifest.libreHardwareMonitor -OutputPath $libraryArchivePath
    $libraryArchive = [System.IO.Compression.ZipFile]::OpenRead($libraryArchivePath)
    try {
        foreach ($file in $manifest.libreHardwareMonitor.files) {
            Copy-ZipEntry -Archive $libraryArchive -EntryPath $file.source -DestinationPath $file.destination
        }
    }
    finally {
        $libraryArchive.Dispose()
    }

    $runtimeArchivePath = Join-Path $downloadRoot 'LibreHardwareMonitor.zip'
    Get-VerifiedFile -Artifact $manifest.runtimeDependencies -OutputPath $runtimeArchivePath
    $runtimeArchive = [System.IO.Compression.ZipFile]::OpenRead($runtimeArchivePath)
    try {
        foreach ($file in $manifest.runtimeDependencies.files) {
            Copy-ZipEntry -Archive $runtimeArchive -EntryPath $file -DestinationPath "runtime/$file"
        }
    }
    finally {
        $runtimeArchive.Dispose()
    }

    Get-VerifiedFile -Artifact $manifest.pawnIO -OutputPath (Join-Path $destinationRoot $manifest.pawnIO.destination)
    foreach ($notice in $manifest.notices) {
        Get-VerifiedFile -Artifact $notice -OutputPath (Join-Path $destinationRoot $notice.destination)
    }
    Write-Host "Dependencies restored to $destinationRoot"
}
finally {
    if (Test-Path -LiteralPath $downloadRoot) {
        Remove-Item -LiteralPath $downloadRoot -Recurse -Force
    }
}

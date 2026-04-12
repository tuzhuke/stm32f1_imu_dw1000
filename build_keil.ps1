param(
    [ValidateSet("f1", "f4")]
    [string]$Project = "f1",

    [string]$Uv4Path = ""
)

$ErrorActionPreference = "Stop"

if (-not $Uv4Path) {
    $candidates = @(
        "C:\Keil_v5\UV4\UV4.exe",
        "D:\Keil_v5\UV4\UV4.exe"
    )

    foreach ($candidate in $candidates) {
        if (Test-Path -LiteralPath $candidate) {
            $Uv4Path = $candidate
            break
        }
    }
}

if (-not $Uv4Path -or -not (Test-Path -LiteralPath $Uv4Path)) {
    throw "UV4.exe not found. Pass -Uv4Path explicitly."
}

$root = Split-Path -Parent $MyInvocation.MyCommand.Path

switch ($Project) {
    "f1" {
        $projectFile = Join-Path $root "BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0\STM32F1_UWB\MDK-ARM\51UWB_F1.uvprojx"
        $targetName = "51UWB_F1"
    }
    "f4" {
        $projectFile = Join-Path $root "BPHero_UWB_STM32F1_STM32F4IMU_Location_SourceCode_HV2.0\STM32F4_UWB_PA\MDK-ARM\STM32F4_UWB.uvprojx"
        $targetName = "STM32F4_UWB"
    }
}

if (-not (Test-Path -LiteralPath $projectFile)) {
    throw "Project file not found: $projectFile"
}

Write-Host "Building project: $projectFile"
Write-Host "Target: $targetName"

& $Uv4Path -b $projectFile -t $targetName

if ($LASTEXITCODE -ne 0) {
    throw "Keil build failed with exit code $LASTEXITCODE"
}

Write-Host "Build completed."

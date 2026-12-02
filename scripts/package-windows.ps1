$ErrorActionPreference = 'Stop'

function Invoke-CMake {
    & cmake @args
    if ($LASTEXITCODE -ne 0) {
        throw "CMake failed with exit code $LASTEXITCODE"
    }
}

$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root 'build'
$dist = Join-Path $root 'dist'
$stage = Join-Path ([IO.Path]::GetTempPath()) ([IO.Path]::GetRandomFileName())
New-Item -ItemType Directory -Path $stage | Out-Null
try {
    Invoke-CMake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release
    Invoke-CMake --build "$build" --config Release --parallel
    Invoke-CMake --install "$build" --config Release --prefix "$stage"

    New-Item -ItemType Directory -Force -Path $dist | Out-Null
    Compress-Archive -LiteralPath (Join-Path $stage 'vofa_lite_host.exe') `
        -DestinationPath (Join-Path $dist 'vofa-lite-host-windows.zip') -Force
} finally {
    Remove-Item -LiteralPath $stage -Recurse -Force
}

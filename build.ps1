$ErrorActionPreference = 'Stop'
Push-Location $PSScriptRoot

try {
    $deps = Join-Path $PSScriptRoot '.deps'
    $zig = Join-Path $deps 'zig-x86_64-windows-0.15.2/zig.exe'
    $interfaces = Join-Path $deps 'pluginterfaces'
    $bundle = Join-Path $PSScriptRoot 'dist/MASSA.vst3'
    $binaryFolder = Join-Path $bundle 'Contents/x86_64-win'
    $resources = Join-Path $bundle 'Contents/Resources'
    $buildFolder = Join-Path $PSScriptRoot 'build'
    $binary = Join-Path $buildFolder 'MASSA.vst3'

    function Get-VerifiedArchive($Url, $Name, $Sha256) {
        $archive = Join-Path $deps $Name
        if (-not (Test-Path -LiteralPath $archive)) {
            & curl.exe -fL --retry 2 -o $archive $Url
            if ($LASTEXITCODE -ne 0) { throw "Download failed for $Url" }
        }
        if ((Get-FileHash -LiteralPath $archive).Hash -ne $Sha256) {
            throw "Unexpected SHA-256 for $archive"
        }
        & tar.exe -xf $archive -C $deps
        if ($LASTEXITCODE -ne 0) { throw "Extraction failed for $archive" }
    }

    New-Item -ItemType Directory -Force $deps, $buildFolder, $binaryFolder, $resources | Out-Null
    if (-not (Test-Path -LiteralPath $zig)) {
        Get-VerifiedArchive 'https://ziglang.org/download/0.15.2/zig-x86_64-windows-0.15.2.zip' 'zig-sdk.zip' `
            '3A0ED1E8799A2F8CE2A6E6290A9FF22E6906F8227865911FB7DDEDC3CC14CB0C'
    }
    if (-not (Test-Path -LiteralPath $interfaces)) {
        Get-VerifiedArchive 'https://codeload.github.com/steinbergmedia/vst3_pluginterfaces/zip/refs/tags/v3.8.0_build_66' 'vst3-sdk.zip' `
            'D75D2DE37152AD70F0E9AF92D11E22BD8B01D74FF827C81D5B48E75D1B6F1153'
        Move-Item -LiteralPath (Join-Path $deps 'vst3_pluginterfaces-3.8.0_build_66') -Destination $interfaces
    }

    $previousCache = $env:ZIG_GLOBAL_CACHE_DIR
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $deps 'zig-cache'
    try {
        $options = @(
            'c++', '-target', 'x86_64-windows-gnu', '-std=c++20', '-shared', '-O2', '-DNDEBUG',
            '-DUNICODE', '-D_UNICODE', '-Wall', '-Wextra', '-isystem', $deps,
            'src/Plugin.cpp', 'src/Instrument.cpp', 'src/Editor.cpp',
            '-luser32', '-lgdi32', '-s', '-o', $binary
        )
        & $zig @options
        if ($LASTEXITCODE -ne 0) { throw "VST3 build failed with exit code $LASTEXITCODE" }
    } finally {
        $env:ZIG_GLOBAL_CACHE_DIR = $previousCache
    }
    Copy-Item -LiteralPath $binary -Destination $binaryFolder -Force
    Copy-Item -LiteralPath (Join-Path $interfaces 'LICENSE.txt') -Destination (Join-Path $resources 'Steinberg-MIT.txt')
    & tar.exe -a -cf 'dist/MASSA-Windows-x64.zip' -C (Join-Path $PSScriptRoot 'dist') 'MASSA.vst3' -C $PSScriptRoot 'README.md'
    if ($LASTEXITCODE -ne 0) { throw 'VST3 packaging failed' }
    Write-Output "Built $bundle"
} finally {
    Pop-Location
}

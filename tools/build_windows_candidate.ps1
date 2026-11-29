# Private local Windows candidate builder. Requires VS 2022 C++/Windows SDK,
# CMake, Python, and the verified cached JUCE 8.0.12 source. No network fetch.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$JucePath,
    [string]$BuildDir = 'build-win-candidate',
    [string]$PluginValPath = ''
)
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
function Run([string]$Exe, [string[]]$Arguments) {
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Exe failed: $LASTEXITCODE" }
}
$root = Split-Path -Parent $PSScriptRoot
$juce = (Resolve-Path -LiteralPath $JucePath).Path
if (!(Test-Path -LiteralPath (Join-Path $juce 'CMakeLists.txt'))) { throw 'Missing offline JUCE source' }
Push-Location $root
try {
    Run 'python' @('tools/verify_native_sources.py')
    Run 'cmake' @('-S','.','-B',$BuildDir,'-G','Visual Studio 17 2022','-A','x64',"-DJUCE_PATH=$juce",'-DFETCHCONTENT_FULLY_DISCONNECTED=ON','-DSKELLFLANG_BUILD_UI_SMOKE=ON')
    Run 'cmake' @('--build',$BuildDir,'--config','Release','--parallel','2','--target','SkellFlang_VST3','SkellFlangUiSmoke','SkellFlangMultiBench')
    $smoke = Join-Path $BuildDir 'SkellFlangUiSmoke_artefacts/Release/SkellFlangUiSmoke.exe'
    $bench = Join-Path $BuildDir 'SkellFlangMultiBench_artefacts/Release/SkellFlangMultiBench.exe'
    $vst = Join-Path $BuildDir 'SkellFlang_artefacts/Release/VST3/Skell-Flang.vst3'
    $binary = Join-Path $vst 'Contents/x86_64-win/Skell-Flang.vst3'
    if (!(Test-Path -LiteralPath $binary -PathType Leaf)) { throw 'Windows VST3 binary not found' }
    Run $smoke @('--full','--output',(Join-Path $BuildDir 'ui-full'))
    Run $smoke @('--native','--no-capture')
    Run $smoke @('--live','--output',(Join-Path $BuildDir 'ui-live'))
    Run $smoke @('--monitor')
    & $bench --quick | Tee-Object -FilePath (Join-Path $BuildDir 'multi-quick.csv')
    if ($LASTEXITCODE -ne 0) { throw 'Multi-instance functional regression failed' }
    if ($PluginValPath) { Run (Resolve-Path -LiteralPath $PluginValPath).Path @('--strictness-level','5','--validate-in-process','--validate',$vst) }
    else { Write-Warning 'pluginval not run; this remains a development candidate.' }
    Get-FileHash -Algorithm SHA256 -LiteralPath $binary | Format-List | Out-File (Join-Path $BuildDir 'vst3-sha256.txt')
    $dist = Join-Path $BuildDir 'Skell-Flang-Windows-Candidate.zip'
    Compress-Archive -LiteralPath $vst -DestinationPath $dist -Force
    Write-Host "Candidate archive: $dist (FL Studio and physical audio tests still required)"
} finally { Pop-Location }

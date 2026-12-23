# Builds the unsigned Windows plugin, as the Build and Test workflow does.
#
# Output: Write/Write-test/Plugins/Write/Contents/Windows64/Write.4DX

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Invoke-Checked([string] $What, [scriptblock] $Command) {
    & $Command
    if ($LASTEXITCODE -ne 0) { throw "$What failed with exit code $LASTEXITCODE" }
}

Set-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)

Invoke-Checked 'Submodule checkout' { git -c core.autocrlf=false submodule update --init --recursive }
Invoke-Checked 'Configure' { cmake -S Write -B Write/build -A x64 }
Invoke-Checked 'Build' { cmake --build Write/build --config Release --parallel --target Write }

$plugin = 'Write/Write-test/Plugins/Write/Contents/Windows64/Write.4DX'
if (-not (Test-Path -LiteralPath $plugin -PathType Leaf)) { throw "Missing build output: $plugin" }
$hash = (Get-FileHash -LiteralPath $plugin -Algorithm SHA256).Hash.ToLowerInvariant()
Write-Output "Built $plugin ($((Get-Item -LiteralPath $plugin).Length) bytes, sha256 $hash)"

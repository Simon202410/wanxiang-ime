param([Parameter(Mandatory=$true)][string]$Installer)
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true') { throw 'This integration test is for a disposable CI runner only.' }
$Installer = (Resolve-Path $Installer).Path
$root = Join-Path $env:ProgramFiles 'wanxiang-ime'
if (Test-Path $root) { throw 'CI runner already contains a Wanxiang installation' }
$oldReg = 'HKCU:\Software\Rime\Weasel'
$oldDir = Join-Path $env:APPDATA 'Rime'
$oldFile = Join-Path $oldDir 'wanxiang-ci-coexistence-sentinel.txt'
$ourFile = Join-Path $env:APPDATA 'wanxiang-ime/wanxiang-ci-preserve.txt'
$token = [guid]::NewGuid().ToString()
New-Item -ItemType Directory -Force -Path $oldDir | Out-Null
New-Item -Path $oldReg -Force | Out-Null
New-ItemProperty -Path $oldReg -Name 'WanxiangCISentinel' -Value $token -PropertyType String -Force | Out-Null
Set-Content -LiteralPath $oldFile -Value $token
function Check-Original {
    if ((Get-ItemPropertyValue $oldReg 'WanxiangCISentinel') -ne $token -or
        (Get-Content -LiteralPath $oldFile -Raw).Trim() -ne $token) {
        throw 'The original input method namespace was modified.'
    }
}
function Check-Payload {
    # The installed data must match every byte of the locked scheme, not just
    # a few sentinel files. Keep generated build files in the user directory.
    $manifestPath = Join-Path $root 'wanxiang-scheme-manifest.json'
    $expectedManifest = Join-Path $PSScriptRoot '../output/wanxiang-scheme-manifest.json'
    if ((Get-FileHash -LiteralPath $manifestPath).Hash -ne (Get-FileHash -LiteralPath $expectedManifest).Hash) {
        throw 'Installed scheme manifest differs from staged manifest'
    }
    $manifest = Get-Content -LiteralPath $manifestPath -Encoding utf8 -Raw | ConvertFrom-Json
    $dataRoot = Join-Path $root 'data'
    $expected = @($manifest.file_hashes.PSObject.Properties.Name)
    $actual = @(Get-ChildItem -LiteralPath $dataRoot -Recurse -File | ForEach-Object {
        $_.FullName.Substring($dataRoot.Length + 1).Replace('\','/')
    })
    if (Compare-Object $expected $actual) { throw 'Installed shared scheme file list differs from manifest' }
    foreach ($keys in @(9,14,17,18)) {
        $name = "wanxiang_${keys}key.schema.yaml"
        if ($name -in $actual) { throw "Mobile-only schema shipped on Windows: $name" }
    }
    foreach ($name in @('wanxiang.schema.yaml','wanxiang_english.schema.yaml')) {
        if ($name -notin $actual) { throw "Desktop schema missing: $name" }
    }
    foreach ($file in $manifest.file_hashes.PSObject.Properties) {
        $p = Join-Path $dataRoot $file.Name
        if ((Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash -ne $file.Value.sha256) {
            throw "Installed scheme hash mismatch: $($file.Name)"
        }
    }
    $receipt = Get-Content -LiteralPath (Join-Path $root 'evo-sdk-receipt.json') -Raw | ConvertFrom-Json
    $expectedReceipt = Join-Path $PSScriptRoot '../output/evo-sdk-receipt.json'
    if ((Get-FileHash -LiteralPath (Join-Path $root 'evo-sdk-receipt.json')).Hash -ne (Get-FileHash -LiteralPath $expectedReceipt).Hash) {
        throw 'Installed SDK receipt differs from staged receipt'
    }
    if ((Get-FileHash -LiteralPath (Join-Path $root 'rime.dll') -Algorithm SHA256).Hash -ne $receipt.dlls.x64) {
        throw 'Installed engine does not match locked x64 SDK'
    }
    Write-Host "Verified all $($expected.Count) installed scheme files and engine SHA-256."
}
function Run-Silent([string]$exe) {
    $process = Start-Process -FilePath $exe -ArgumentList '/S' -Wait -PassThru
    if ($process.ExitCode -ne 0) { throw "Installer/uninstaller exit code $($process.ExitCode): $exe" }
}
try {
    Run-Silent $Installer
    Check-Original
    foreach ($name in @('WanxiangServer.exe','WanxiangDeployer.exe','WanxiangSetup.exe',
                         'wanxiang.dll','wanxiangx64.dll','rime.dll','data/wanxiang.schema.yaml',
                         'data/dicts/jichu.dict.yaml','data/data/charset.txt','data/lua/wanxiang/user_predict.lua',
                         'uninstall.exe')) {
        if (-not (Test-Path (Join-Path $root $name) -PathType Leaf)) { throw "Installed resource missing: $name" }
    }
    $reg = 'HKLM:\SOFTWARE\WOW6432Node\Wanxiang\IME'
    if ((Get-ItemPropertyValue $reg 'WanxiangRoot') -ne $root) { throw 'Wrong registered installation root' }
    if (-not (Test-Path "$env:APPDATA/wanxiang-ime/build/wanxiang.schema.yaml")) { throw 'EVO scheme was not deployed' }
    Check-Payload
    & (Join-Path $PSScriptRoot 'TestEvoModules.ps1') -Dll (Join-Path $root 'rime.dll') -ExpectedBits 64
    Set-Content -LiteralPath $ourFile -Value $token
    # Reinstall must preserve both products' user data and use the same identity.
    Run-Silent $Installer
    Check-Original
    Check-Payload
    if ((Get-Content -LiteralPath $ourFile -Raw).Trim() -ne $token) { throw 'Upgrade removed user data' }
    Run-Silent (Join-Path $root 'uninstall.exe')
    Check-Original
    if (Test-Path $reg) { throw 'Product registration remains after uninstall' }
    if ((Get-Content -LiteralPath $ourFile -Raw).Trim() -ne $token) { throw 'Uninstall removed user data' }
    Write-Host 'Install, redeploy, reinstall, uninstall and original namespace isolation passed.'
} finally {
    # Remove just the test sentinels, not existing input-method data.
    Remove-ItemProperty -Path $oldReg -Name 'WanxiangCISentinel' -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $oldFile,$ourFile -Force -ErrorAction SilentlyContinue
}

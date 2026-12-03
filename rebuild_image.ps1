$ErrorActionPreference='Stop'
$registered=(& (Join-Path $env:ProgramFiles 'Oracle\VirtualBox\VBoxManage.exe') list vms|Out-String)
if($registered -match '(?m)^"PatientFence-PUBLIC-'){throw 'R2 derivative remains registered; refuse rebuild'}
('PatientFence-PUBLIC-SECURE-'+(Get-Date -Format yyyyMMdd-HHmmss))|Set-Content -LiteralPath (Join-Path $PSScriptRoot 'machine-name.txt')
& (Join-Path $PSScriptRoot 'build_image.ps1')
if($LASTEXITCODE -ne 0){throw 'Fresh image rebuild failed'}

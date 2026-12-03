$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'tools\env.ps1')
$name=(Get-Content -LiteralPath (Join-Path $PSScriptRoot 'machine-name.txt') -Raw).Trim()
$log=(Join-Path $env:USERPROFILE 'Downloads\PatientFence-PUBLIC-IMAGE-')+(Get-Date -Format yyyyMMdd-HHmmss)+'.txt'
Push-Location -LiteralPath (Join-Path $PSScriptRoot 'native-image')
try{
 & (Join-Path $env:PF_QNX_SDK 'host\common\bin\mkqnximage.bat') --type=vbox --arch=x86_64 "--hostname=$name" --macaddr=generate --secpol=secure ("--policy="+(Join-Path $PSScriptRoot 'patientfence.policy').Replace('\','/')) --clean --build 2>&1|Tee-Object -FilePath $log
 if($LASTEXITCODE -ne 0){throw 'Secure image build failed'}
}finally{Pop-Location}

param([string]$SdkRoot=$env:PF_QNX_SDK)
$ErrorActionPreference='Stop';. (Join-Path $PSScriptRoot 'tools\env.ps1') -SdkRoot $SdkRoot
$D=Join-Path $env:USERPROFILE 'Downloads';$stamp=Get-Date -Format yyyyMMdd-HHmmss;$log=Join-Path $D "PatientFence-PUBLIC-NATIVE-BUILD-$stamp.txt"
$src=Join-Path $PSScriptRoot 'native\src';$out=Join-Path $PSScriptRoot 'build';New-Item -ItemType Directory -Path $out -Force|Out-Null
$qcc=Join-Path $env:QNX_HOST 'usr\bin\qcc.exe';$flags=@('-Vgcc_ntox86_64','-std=c11','-D_QNX_SOURCE','-Wall','-Wextra','-Werror','-O2',"-I$src")
function Compile([string]$name,[string[]]$files,[string[]]$extra=@()){
 $sources=@($files|ForEach-Object {Join-Path $src $_});& $qcc @flags @extra @sources -lsecpol -lsocket -o (Join-Path $out $name) 2>&1|Tee-Object -FilePath $log -Append
 if($LASTEXITCODE -ne 0){throw "Native compile failed: $name"};"NATIVE_BUILD=PASS $name"|Tee-Object -FilePath $log -Append
}
Compile 'pf5a_r3_server' @('patientfence_r5_server.c','pf4_r20_owner.c','pf4_r25_epoch_anchored.c','pf4_r25_witness.c','pf4_r22_ledger_evidence.c') @('-DPF_R4_EVIDENCE','-DPF5A_R3_QUIET','-DPF_R5_AUDIT','-DPF_R5_EVIDENCE')
Compile 'pf5a_r4_client' @('r4_client.c');Compile 'pf5a_r2_client' @('r2_client.c')
Compile 'pf5a_r2_admin' @('pf4_r21_admin.c','pf4_r19_epoch.c','pf4_r22_ledger.c');Compile 'pf5a_r2_operator' @('pf4_r22_operator.c')
Compile 'ham_register' @('ham_register.c') @('-lham');Compile 'ha_inspect' @('ha_inspect.c');Compile 'sdk_probe' @('sdk_probe.c') @('-lham')
$hashes=@(Get-ChildItem $out -File|Get-FileHash|Select-Object @{Name='file';Expression={Split-Path $_.Path -Leaf}},Hash)
@{result='PASS';architecture='x86_64';QNX_HOST=$env:QNX_HOST;QNX_TARGET=$env:QNX_TARGET;flags=$flags;files=$hashes}|ConvertTo-Json -Depth 6|Set-Content -LiteralPath (Join-Path $D "PatientFence-PUBLIC-NATIVE-BUILD-$stamp.json")

param([string]$SdkRoot=$env:PF_QNX_SDK)
if(!$SdkRoot){$SdkRoot=Join-Path $env:USERPROFILE 'qnx806'}
$batch=Join-Path $SdkRoot 'qnxsdp-env.bat';if(!(Test-Path -LiteralPath $batch)){throw 'Install licensed QNX SDP8 with HAM, or pass -SdkRoot / PF_QNX_SDK. No SDK is bundled.'}
$lines=& cmd.exe /d /s /c ('"'+$batch+'" && set');if($LASTEXITCODE -ne 0){throw 'QNX environment initialization failed'}
foreach($line in $lines){if($line -match '^([^=]+)=(.*)$'){Set-Item -Path "Env:$($Matches[1])" -Value $Matches[2]}}
$env:PF_QNX_SDK=[IO.Path]::GetFullPath($SdkRoot)

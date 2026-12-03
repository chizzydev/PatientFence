param([switch]$Verify,[switch]$Recovery,[string]$SdkRoot=$env:PF_QNX_SDK)
$ErrorActionPreference='Stop'
$stamp=Get-Date -Format yyyyMMdd-HHmmss;$D=Join-Path $env:USERPROFILE 'Downloads';$log=Join-Path $D "PatientFence-PUBLIC-RUNTIME-$stamp.txt"
$W=Split-Path $PSScriptRoot;$image=Join-Path $PSScriptRoot 'native-image';$private=Join-Path $PSScriptRoot ".private\session-$stamp"
$vbox=Join-Path $env:ProgramFiles 'Oracle\VirtualBox\VBoxManage.exe';$name=(Get-Content (Join-Path $PSScriptRoot 'machine-name.txt') -Raw).Trim()
$registered=$false;$witnessProcess=$null;$tunnel=$null;$bridge=$null;$exitCode=1
function Log([string]$s){$s|Tee-Object -FilePath $log -Append|Write-Host}
function Run([string]$exe,[string[]]$arguments,[bool]$required=$true){Log ('COMMAND='+$exe+' '+($arguments|ConvertTo-Json -Compress));$out=(& $exe @arguments 2>&1|Out-String);$rc=$LASTEXITCODE;Log $out;Log "EXIT=$rc";if($required -and $rc -ne 0){throw "$exe failed rc=$rc"};return $out}
try{
 . (Join-Path $PSScriptRoot 'tools\env.ps1') -SdkRoot $SdkRoot
 foreach($n in @('ham','hamctrl')){if(!(Test-Path (Join-Path $env:QNX_TARGET ('x86_64\usr\sbin\'+$n)))){throw 'Install official HAM separately'}}
 if($name -notmatch '^PatientFence-PUBLIC-SECURE-\d{8}-\d{6}$'){throw 'Unowned VM identity'}
 $budget=@{start_free_bytes=(Get-PSDrive C).Free;image_bytes=(Get-ChildItem $image -File -Recurse|Measure-Object Length -Sum).Sum;VM=$name;max_VM_count=1;source='Clean source build + approved secure policy; no historical artifact or R18 dependency'}
 if($budget.start_free_bytes -lt 8GB){throw 'Disk headroom below reserved8GiB'}
 $budget|ConvertTo-Json|Set-Content (Join-Path $D "PatientFence-PUBLIC-STORAGE-$stamp.json")
 $vmBefore=Run $vbox @('list','vms');$vmBefore|Set-Content (Join-Path $D "PatientFence-PUBLIC-VMS-BEFORE-$stamp.txt")
 New-Item -ItemType Directory -Path $private|Out-Null
 Push-Location $image
 try{Run (Join-Path $env:PF_QNX_SDK 'host\common\bin\mkqnximage.bat') @('--type=vbox','--run=-h')|Out-Null;$registered=$true}finally{Pop-Location}
 $info=Run $vbox @('showvminfo',$name,'--machinereadable')
 if($info -notmatch '(?m)^macaddress1="([A-Fa-f0-9]{12})"'){throw 'Derivative MAC absent'};$mac=$Matches[1] -replace '..(?!$)','$0:'
 if($info -notmatch '(?m)^hostonlyadapter1="([^"]+)"'){throw 'Host-only adapter absent'};$adapter=$Matches[1]
 $ip='';for($i=0;$i -lt 35;$i++){Start-Sleep -Seconds 2;$lease=(& $vbox dhcpserver findlease "--interface=$adapter" "--mac-address=$mac" 2>&1|Out-String);if($LASTEXITCODE -eq 0 -and $lease -match '(?im)^State:\s*acked\s*$' -and $lease -match '(?im)^IP Address:\s*(192\.168\.56\.\d+)\s*$'){$ip=$Matches[1];break}}
 if(!$ip){throw 'No matching derivative DHCP lease'}
 $key=Join-Path $PSScriptRoot '.private\operator_ed25519';$known=Join-Path $private 'known_hosts'
 $scan=@();for($i=0;$i -lt 10;$i++){$scan=@(& ssh-keyscan.exe -T 5 -t ed25519 $ip 2>$null);if($scan.Count){break};Start-Sleep -Seconds 2}
 if(!$scan.Count){throw 'Derivative SSH host key not ready'};$scan|Set-Content -LiteralPath $known -Encoding ascii
 $sshArgs=@('-m','hmac-sha2-256','-i',$key,'-o','IdentitiesOnly=yes','-o','BatchMode=yes','-o','StrictHostKeyChecking=yes','-o',"UserKnownHostsFile=$known",'-o','ConnectTimeout=8',"root@$ip")
 Run 'ssh.exe' ($sshArgs+@('uname -a'))|Out-Null
 foreach($file in @('pf5a_r4_client','pf5a_r2_client','pf5a_r2_admin','pf5a_r2_operator')){Run 'scp.exe' @('-O','-i',$key,'-o','MACs=hmac-sha2-256','-o','IdentitiesOnly=yes','-o','BatchMode=yes','-o','StrictHostKeyChecking=yes','-o',"UserKnownHostsFile=$known",(Join-Path $PSScriptRoot "build\$file"),"root@${ip}:/tmp/$file")|Out-Null}
 foreach($item in @(@((Join-Path $PSScriptRoot 'build\ha_inspect'),'ha_inspect'),@((Join-Path $PSScriptRoot 'build\sdk_probe'),'sdk_probe'))){Run 'scp.exe' @('-O','-i',$key,'-o','MACs=hmac-sha2-256','-o','IdentitiesOnly=yes','-o','BatchMode=yes','-o','StrictHostKeyChecking=yes','-o',"UserKnownHostsFile=$known",$item[0],"root@${ip}:/tmp/$($item[1])")|Out-Null}
 $witness=Join-Path $PSScriptRoot 'tools\witness.py';$witnessRoot=Join-Path $private 'witness';$python=(Get-Command python.exe).Source
 Run $python @('-B',$witness,'--root',$witnessRoot,'--enroll','1')|Out-Null
 $witnessProcess=Start-Process -FilePath $python -ArgumentList @('-B',$witness,'--root',$witnessRoot,'--serve','--listen','127.0.0.1','--port','49322') -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $D "PatientFence-PUBLIC-WITNESS-$stamp.stdout.txt") -RedirectStandardError (Join-Path $D "PatientFence-PUBLIC-WITNESS-$stamp.stderr.txt")
 $tunnel=Start-Process -FilePath (Get-Command ssh.exe).Source -ArgumentList (@('-N','-o','ExitOnForwardFailure=yes','-R','127.0.0.1:49322:127.0.0.1:49322')+$sshArgs) -WindowStyle Hidden -PassThru -RedirectStandardError (Join-Path $D "PatientFence-PUBLIC-TUNNEL-$stamp.stderr.txt")
 Start-Sleep -Seconds 2;if($witnessProcess.HasExited -or $tunnel.HasExited){throw 'Loopback witness transport unavailable'}
 Run 'ssh.exe' ($sshArgs+@('chmod 755 /tmp/pf5a_r* /tmp/ha_inspect /tmp/sdk_probe; on -T patientfence_server_t /tmp/sdk_probe; on -T patientfence_server_t /tmp/pf5a_r2_admin provision; on -T patientfence_ha_observer_t /system/bin/secpolmonitor -apn >/tmp/pfc-monitor.log 2>&1 &'))|Out-Null
 Run 'ssh.exe' ($sshArgs+@('on -u1660:1660 -T patientfence_ham_t /proc/boot/ham -G1660 -s /proc/boot/secpollaunch -vvv -f /tmp/pfc-ham.log >/tmp/pfc-ham-server.log 2>&1'))|Out-Null
 Run 'ssh.exe' ($sshArgs+@('on -u1661:1660 -T patientfence_ham_helper_t /proc/boot/ham_register launch PatientFence_PUBLIC'))|Out-Null
 Start-Sleep -Seconds 1
 $initial=Run 'ssh.exe' ($sshArgs+@('on -T registrar_t /tmp/pf5a_r4_client status; on -T meter_t /tmp/pf5a_r2_client deny-open; on -T registrar_t /tmp/pf5a_r2_client deny-acquisition; on -T patientfence_ha_observer_t /tmp/ha_inspect; on -T patientfence_ha_observer_t secpol -t patientfence_ham_t -f reference'))
 if($initial -notmatch 'gate=0 state=0 context=NONE session=0' -or $initial -notmatch 'METER_CONTROL_OPEN_DENIED'){throw 'Native initial/security checks failed'}
 $config=Join-Path $private 'native.json';@{guestIP=$ip;vmName=$name;key=$key;knownHosts=$known;stateFile=(Join-Path $private 'demo-state.json');python=$python;witnessScript=$witness;witnessRoot=$witnessRoot}|ConvertTo-Json|Set-Content -LiteralPath $config
 $env:PF_RECOVERY_TEST=$(if($Recovery){'1'}else{'0'});$env:PF_EVIDENCE_DIR=$D;$env:PF_NATIVE_CONFIG=$config;$env:PF_PORT='45143';$env:PF_RUNTIME_STAMP=$stamp
 $env:PF_HOST_BROWSER_CAP=[Convert]::ToHexString([Security.Cryptography.RandomNumberGenerator]::GetBytes(32));$env:PF_HOST_CONTROL_KEY=[Convert]::ToHexString([Security.Cryptography.RandomNumberGenerator]::GetBytes(32));$env:PF_HOST_PIPE='\\.\pipe\PatientFence-PUBLIC-'+$stamp+'-'+[Convert]::ToHexString([Security.Cryptography.RandomNumberGenerator]::GetBytes(8))
 $bridge=Start-Process -FilePath (Get-Command node.exe).Source -ArgumentList @((Join-Path $PSScriptRoot 'server.mjs')) -WorkingDirectory $PSScriptRoot -WindowStyle Hidden -PassThru -RedirectStandardOutput (Join-Path $D "PatientFence-PUBLIC-BRIDGE-$stamp.stdout.txt") -RedirectStandardError (Join-Path $D "PatientFence-PUBLIC-BRIDGE-$stamp.stderr.txt")
 Start-Sleep -Seconds 1
 if(!$Verify){& (Get-Command node.exe).Source (Join-Path $PSScriptRoot 'operator.mjs');if($LASTEXITCODE -ne 0){throw 'Authenticated operator browser failed'}}else{Run (Get-Command node.exe).Source @((Join-Path $PSScriptRoot 'tests\native.e2e.mjs'))|Out-Null}
 $exitCode=0
}catch{Log ('R4_RUNTIME_ATTEMPT=FAIL reason='+$_.Exception.Message)}
finally{
 if($registered -and $sshArgs){Run 'ssh.exe' ($sshArgs+@('on -T patientfence_ha_observer_t /tmp/ha_inspect; cat /tmp/pfc-ham.log /tmp/pfc-monitor.log; on -T registrar_t /tmp/pf5a_r2_operator summary')) $false|Out-Null;Run 'ssh.exe' ($sshArgs+@('on -T patientfence_ham_helper_t /proc/boot/ham_register stop')) $false|Out-Null}
 foreach($proc in @($bridge,$tunnel,$witnessProcess)){if($proc -and !$proc.HasExited){$proc|Stop-Process -Force}}
 Remove-Item Env:PF_RECOVERY_TEST,Env:PF_NATIVE_CONFIG,Env:PF_RUNTIME_STAMP,Env:PF_HOST_BROWSER_CAP,Env:PF_HOST_CONTROL_KEY,Env:PF_HOST_PIPE -ErrorAction SilentlyContinue
 if($registered){Run $vbox @('controlvm',$name,'poweroff') $false|Out-Null;$state=Run $vbox @('showvminfo',$name,'--machinereadable');if($state -notmatch '(?m)^CfgFile="([^"]+)"'){throw 'Derivative cleanup path missing'};$target=[IO.Path]::GetFullPath($Matches[1]);$allowed=[IO.Path]::GetFullPath((Join-Path $image 'local\vbox_files')).TrimEnd('\')+'\';if(!$target.StartsWith($allowed,[StringComparison]::OrdinalIgnoreCase)){throw 'Refuse cleanup outside owned release derivative'};Run $vbox @('unregistervm',$name,'--delete')|Out-Null}
 $after=Run $vbox @('list','vms');$after|Set-Content (Join-Path $D "PatientFence-PUBLIC-VMS-AFTER-$stamp.txt")
 Log ('END_FREE_BYTES='+(Get-PSDrive C).Free);Log 'OWNED_DERIVATIVE_REMOVED; NO_UNRELATED_VM_MUTATIONS; NO_FIREWALL_CHANGES'
}
exit $exitCode

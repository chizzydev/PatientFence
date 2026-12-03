param([string]$SdkRoot=$env:PF_QNX_SDK)
$ErrorActionPreference='Stop';. (Join-Path $PSScriptRoot 'tools\env.ps1') -SdkRoot $SdkRoot
$image=Join-Path $PSScriptRoot 'native-image';if(Test-Path -LiteralPath $image){throw 'Use rebuild_image.ps1 after an owned run; refuse image overwrite'}
if((Get-PSDrive C).Free -lt 8GB){throw 'Reserve at least8GiB host headroom'}
$build=Join-Path $PSScriptRoot 'build';foreach($n in @('pf5a_r3_server','ham_register')){if(!(Test-Path (Join-Path $build $n))){throw 'Run build_native.ps1 first'}}
$private=Join-Path $PSScriptRoot '.private';New-Item -ItemType Directory -Path $private -Force|Out-Null
$key=Join-Path $private 'operator_ed25519';if(Test-Path -LiteralPath $key){throw 'Fresh image preparation requires a new operator key; refusing existing key overwrite'}
$keyInfo=[Diagnostics.ProcessStartInfo]::new();$keyInfo.FileName=(Get-Command ssh-keygen.exe).Source;$keyInfo.UseShellExecute=$false;$keyInfo.CreateNoWindow=$true
foreach($arg in @('-q','-t','ed25519','-N','','-f',$key,'-C','PatientFence-disposable-operator')){$keyInfo.ArgumentList.Add($arg)}
$proc=[Diagnostics.Process]::Start($keyInfo);$proc.WaitForExit();if($proc.ExitCode -ne 0){throw 'Fresh key generation failed'}
$local=Join-Path $image 'local';$payload=Join-Path $local 'misc_files\patientfence';$snippets=Join-Path $local 'snippets';New-Item -ItemType Directory -Path $payload,$snippets|Out-Null
foreach($n in @('pf5a_r3_server','ham_register')){Copy-Item -LiteralPath (Join-Path $build $n) -Destination $payload}
$repo=Join-Path $env:QNX_TARGET 'x86_64';foreach($pair in @(@('usr\sbin\ham','ham'),@('usr\sbin\hamctrl','hamctrl'),@('usr\lib\libham.so.2','libham.so.2'))){$p=Join-Path $repo $pair[0];if(!(Test-Path $p)){throw 'Official HAM GA8.0.2 package must be installed separately'};Copy-Item -LiteralPath $p -Destination (Join-Path $payload $pair[1])}
$config=(Get-Content (Join-Path $PSScriptRoot 'native\secpollaunch-patientfence_ham_t.cfg') -Raw).Replace('set_env = PATH=/proc/boot:/system/bin','set_env = PATH=/proc/boot:/system/bin PF_R4_STAGE=C1');$config|Set-Content (Join-Path $payload 'secpollaunch-patientfence_ham_t.cfg') -Encoding ascii
@'
[+raw uid=0 gid=0 perms=0555] ham=local/misc_files/patientfence/ham
[+raw uid=0 gid=0 perms=0555] hamctrl=local/misc_files/patientfence/hamctrl
[+raw uid=0 gid=0 perms=0444] libham.so.2=local/misc_files/patientfence/libham.so.2
[+raw uid=0 gid=0 perms=0555] ham_register=local/misc_files/patientfence/ham_register
[+raw uid=0 gid=0 perms=0555] pf5a_r3_server=local/misc_files/patientfence/pf5a_r3_server
[+raw uid=0 gid=0 perms=0444] secpollaunch-patientfence_ham_t.cfg=local/misc_files/patientfence/secpollaunch-patientfence_ham_t.cfg
'@|Set-Content (Join-Path $snippets 'ifs_files.patientfence') -Encoding ascii
$pub=(Get-Content -LiteralPath ($key+'.pub') -Raw).Trim()
@('[type=dir uid=0 gid=0 dperms=0700] home/root/.ssh','[uid=0 gid=0 perms=0600] home/root/.ssh/authorized_keys = {',$pub,'}')|Set-Content (Join-Path $snippets 'data_files.patientfence_ssh') -Encoding ascii
'procmgr_symlink /system/bin/sshd-auth /usr/libexec/sshd-auth'|Set-Content (Join-Path $snippets 'ifs_env.patientfence_ssh') -Encoding ascii
'bin/sshd-auth=usr/libexec/sshd-auth'|Set-Content (Join-Path $snippets 'system_files.patientfence_ssh') -Encoding ascii
@'
if [ -f /data/home/root/.ssh/authorized_keys ]; then
    setfacl -m user:47:x /data/home/root && setfacl -m user:47:x /data/home/root/.ssh && setfacl -m user:47:r /data/home/root/.ssh/authorized_keys
fi
'@|Set-Content (Join-Path $snippets 'post_start.patientfence_ssh') -Encoding ascii
Copy-Item (Join-Path $PSScriptRoot 'native\patientfence.policy') (Join-Path $PSScriptRoot 'patientfence.policy')
('PatientFence-PUBLIC-SECURE-'+(Get-Date -Format yyyyMMdd-HHmmss))|Set-Content (Join-Path $PSScriptRoot 'machine-name.txt')
& (Join-Path $PSScriptRoot 'build_image.ps1');if($LASTEXITCODE -ne 0){throw 'Image build failed'}

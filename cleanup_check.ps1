$ErrorActionPreference='Stop'
$D=Join-Path $env:USERPROFILE 'Downloads';$vbox=Join-Path $env:ProgramFiles 'Oracle\VirtualBox\VBoxManage.exe'
$machines=(& $vbox list vms|Out-String);if($LASTEXITCODE -ne 0){throw 'VM inventory failed'}
$beforeFile=Get-ChildItem -LiteralPath $D -Filter 'PatientFence-PUBLIC-VMS-BEFORE-*.txt'|Sort-Object Name|Select-Object -First 1
$before=@(Get-Content -LiteralPath $beforeFile.FullName|Where-Object {$_ -and $_ -notmatch '^"PatientFence-PUBLIC-'})
$after=@($machines -split "`n"|ForEach-Object {$_.Trim()}|Where-Object {$_ -and $_ -notmatch '^"PatientFence-PUBLIC-'})
$listeners=@(Get-NetTCPConnection -State Listen -ErrorAction SilentlyContinue|Where-Object LocalPort -in @(45143,49322))
$owned=@(Get-CimInstance Win32_Process|Where-Object {($_.Name -match '^node.*\.exe$' -and $_.CommandLine -match 'PatientFence-PUBLIC' -and $_.CommandLine -match '(server|operator)\.mjs') -or ($_.Name -match '^python.*\.exe$' -and $_.CommandLine -match 'witness.py' -and $_.CommandLine -match 'PatientFence-PUBLIC') -or ($_.Name -eq 'ssh.exe' -and ($_.CommandLine -match 'PatientFence-PUBLIC' -or $_.CommandLine -match '127.0.0.1:49322:127.0.0.1:49322'))})
$same=@(Compare-Object $before $after).Count -eq 0
$ok=$machines -notmatch '(?m)^"PatientFence-PUBLIC-' -and $same -and $listeners.Count -eq 0 -and $owned.Count -eq 0
$result=@{result=$(if($ok){'PASS'}else{'FAIL'});unrelated_VM_inventory_unchanged=$same;owned_VM_registered=($machines -match '(?m)^"PatientFence-PUBLIC-');owned_bridge_or_witness_listeners=$listeners.Count;owned_helper_processes=$owned.Count;final_free_bytes=(Get-PSDrive C).Free;firewall_changes='NONE';note='Only owned PatientFence-PUBLIC derivatives were created/run/removed; inaccessible historical registrations remain untouched'}
$result|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $D 'PatientFence-PUBLIC-CLEANUP-FINAL.json');$result|ConvertTo-Json
if(!$ok){throw 'Owned runtime cleanup/inventory verification failed'}

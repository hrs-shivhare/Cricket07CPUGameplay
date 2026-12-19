param(
    [Parameter(Mandatory=$true)][string]$GameDirectory,
    [string]$Zig,
    [switch]$Install,
    [switch]$SkipTests
)
$ErrorActionPreference='Stop'
$version='1.3'
$root=$PSScriptRoot
if(-not $Zig){$Zig=(Get-Command zig.exe -CommandType Application | Select-Object -First 1).Source}
$Zig=(Resolve-Path -LiteralPath $Zig).Path
$src=Join-Path $root 'src';$dist=Join-Path $root 'dist';$bin=Join-Path $root 'tests\bin'
New-Item -ItemType Directory -Force -Path $dist,$bin|Out-Null
$exe=Join-Path $GameDirectory 'Cricket07.exe';$before=(Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
if($before -ne 'D776DBA0CC506B968F7D228E036CF42AEB4ABE45A8D1AD0D7226CDEBF91553A2'){Write-Warning 'Executable hash differs from reference; runtime routine signatures decide compatibility.'}
$asi=Join-Path $dist 'Cricket07CPUGameplay.asi'
$common=@('-target','x86-windows-gnu','-std=c11','-O2','-Wall','-Wextra','-Werror')
& $Zig cc @common -shared (Join-Path $src 'plugin.c') (Join-Path $src 'patch.c') (Join-Path $src 'logic.c') (Join-Path $src 'exports.def') -ladvapi32 -lkernel32 -o $asi
if($LASTEXITCODE){throw 'ASI compilation failed.'}
Copy-Item -LiteralPath (Join-Path $root 'Cricket07CPUGameplay.ini'),(Join-Path $root 'README.md') -Destination $dist -Force
if(-not $SkipTests){
    $test=Join-Path $bin 'native_test.exe'
    & $Zig cc @common (Join-Path $root 'tests\native_test.c') (Join-Path $src 'patch.c') (Join-Path $src 'logic.c') -lkernel32 -o $test
    if($LASTEXITCODE){throw 'Native test compilation failed.'}
    & $test $asi $exe|Tee-Object -FilePath (Join-Path $bin 'results.txt')
    if($LASTEXITCODE){throw 'Native tests failed.'}
}
if((Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -ne $before){throw 'Cricket07.exe changed during build or validation.'}
Get-FileHash -LiteralPath $asi -Algorithm SHA256
if($Install){
    if(Get-Process Cricket07 -ErrorAction SilentlyContinue){throw 'Close Cricket07 before installing Cricket07CPUGameplay.'}
    $names=@('Cricket07CPUGameplay.asi','Cricket07CPUGameplay.ini')
    $backup=Join-Path $root ('releases\before-install-'+(Get-Date -Format 'yyyyMMdd-HHmmss'))
    New-Item -ItemType Directory -Force -Path $backup|Out-Null
    foreach($name in $names){
        $dst=Join-Path $GameDirectory $name
        if(Test-Path -LiteralPath $dst){Copy-Item -LiteralPath $dst -Destination (Join-Path $backup $name)}
        if($name -eq 'Cricket07CPUGameplay.ini' -and (Test-Path -LiteralPath $dst)){
            $originalText=[IO.File]::ReadAllText($dst)
            # Version 1.1 uses per-format AccelerationPercent; preserve all user
            # values while removing the obsolete key and its old comment.
            $text=[regex]::Replace($originalText,'(?m)^; During acceleration: t = truncate\(t / this value\)\. Stock value is 4\.\r?\n','')
            $text=[regex]::Replace($text,'(?m)^[ \t]*RunDistributionDivisor[ \t]*=.*(?:\r?\n|$)','')
            $lineEnd=if($text.Contains("`r`n")){"`r`n"}else{"`n"}
            $pacingComment='; 1 uses runs per over for live CPU chase intent and the phase RunRate directly for ordinary first-innings intent. 0 restores both original calculations.'
            $text=$text.Replace('; 1 converts the live CPU chase target to runs per over for ordinary and lofted intent. 0 uses the original calculation.',$pacingComment)
            $pacingSection=[regex]::Match($text,'(?im)^[ \t]*\[CPUPacing\][ \t]*(?:;[^\r\n]*)?\r?$')
            $pacingSetting=$pacingComment+$lineEnd+'FixChaseRunRate=1'
            if(-not $pacingSection.Success){
                $text += $lineEnd+$lineEnd+'[CPUPacing]'+$lineEnd+$pacingSetting+$lineEnd
            }else{
                $sectionEnd=$pacingSection.Index+$pacingSection.Length
                if($text[$sectionEnd-1] -eq [char]13){$sectionEnd--}
                $body=([regex]::new('(?m)^[ \t]*\[').Split($text.Substring($sectionEnd),2))[0]
                if($body -notmatch '(?im)^[ \t]*FixChaseRunRate[ \t]*='){
                    $text=$text.Insert($sectionEnd,$lineEnd+$pacingSetting)
                }
            }
            if($text -cne $originalText){[IO.File]::WriteAllText($dst,$text,[Text.UTF8Encoding]::new($false))}
        }else{Copy-Item -LiteralPath (Join-Path $dist $name) -Destination $dst -Force}
    }
    $readme=Join-Path $GameDirectory 'README-CPUGameplay.md';if(Test-Path -LiteralPath $readme){Copy-Item -LiteralPath $readme -Destination (Join-Path $backup 'README-CPUGameplay.md')};Copy-Item -LiteralPath (Join-Path $dist 'README.md') -Destination $readme -Force
    if((Get-FileHash -LiteralPath (Join-Path $GameDirectory 'Cricket07CPUGameplay.asi')).Hash -ne (Get-FileHash -LiteralPath $asi).Hash){throw 'Installed ASI hash mismatch.'}
    $log=Join-Path $GameDirectory 'Cricket07CPUGameplay.log'
    Add-Content -LiteralPath $log -Value "[$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss')] INSTALL SUCCESS: Cricket07CPUGameplay $version installed. Runtime signature checks and INITIALIZATION SUCCESS will be logged when Cricket07 next starts."
    [pscustomobject]@{Version=$version;ExeSha256=$before;Plugin=(Join-Path $GameDirectory 'Cricket07CPUGameplay.asi');Ini=(Join-Path $GameDirectory 'Cricket07CPUGameplay.ini');Log=$log;Backup=$backup;TestsSkipped=[bool]$SkipTests;RuntimeInitialized=$false}|ConvertTo-Json|Set-Content -LiteralPath (Join-Path $bin 'installation.json') -Encoding utf8
    Write-Output "Installed Cricket07CPUGameplay $version to $GameDirectory"
}

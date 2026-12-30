param([string]$Engine = 'D:\Epic Games\UE_5.9', [switch]$BuildOnly, [switch]$VerifyFem, [switch]$VerifyGpu)
$ErrorActionPreference = 'Stop'
$project = Join-Path $PSScriptRoot 'EvolvedBra.uproject'
$python = Join-Path $PSScriptRoot '../.venv/Scripts/python.exe'
if (!(Test-Path "$PSScriptRoot/Meshes/portrait.mesh") -or
    @(Get-ChildItem "$PSScriptRoot/Meshes" -Filter '*.mesh').Count -lt 41) {
    & $python -X utf8 "$PSScriptRoot/mesh.py"
    if ($LASTEXITCODE) { throw 'Mesh preparation failed' }
}
& "$Engine/Engine/Build/BatchFiles/Build.bat" EvolvedBraEditor Win64 Development "-Project=$project" -WaitMutex
if ($LASTEXITCODE) { throw "Build failed ($LASTEXITCODE)" }
if ($BuildOnly) { return }

# Build a local cache only when Creator Core Data is installed. Never sign in
# or send character data to Epic as part of normal startup.
$creator = "$Engine/Engine/Plugins/MetaHuman/MetaHumanCharacter/Content/Optional"
$rin = "$PSScriptRoot/Content/RunnerCreator/MH_Rin.uasset"
$cache = "$PSScriptRoot/Saved/Rin.bin"
if ((Test-Path "$creator/Presets/Aoi.uasset") -and
    (Test-Path "$creator/Grooms/Bindings/Hair/WI_Hair_S_LowPonytail.uasset")) {
    foreach ($stage in 'CreateRunner','BakeRunner') {
        if ($stage -eq 'CreateRunner' -and (Test-Path $rin)) { continue }
        if ($stage -eq 'BakeRunner' -and (Test-Path $cache) -and
            (Get-Item $cache).LastWriteTimeUtc -gt (Get-Item $rin).LastWriteTimeUtc -and
            (Get-Item $cache).LastWriteTimeUtc -gt (Get-Item "$PSScriptRoot/Source/EvolvedBra/BakeRunner.cpp").LastWriteTimeUtc) { continue }
        $script = "$PSScriptRoot/$stage.py"
        $process = Start-Process "$Engine/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" -ArgumentList "`"$project`" -run=pythonscript -script=`"$script`" -nullrhi -nop4 -unattended -nosound -log=$stage.log" -WindowStyle Hidden -PassThru
        $process.WaitForExit()
        if ($process.ExitCode) { throw "MetaHuman stage $stage failed. See Saved/Logs/$stage.log" }
    }
} else {
    Write-Warning "Creator Core Data missing. Using the available local character or template."
}
$models = foreach ($size in 's','m','l') {
    foreach ($type in 'none','sports_standard','sports_evolved','regular_standard','regular_evolved') {
        "$size-$type"
    }
}
if (@($models | Where-Object { !(Test-Path "$PSScriptRoot/States/$_.fem") -or !(Test-Path "$PSScriptRoot/States/$_.check") }).Count) {
    Write-Host 'Preparing dressed FEM states. The first run can take several minutes per model.'
    & $python -X utf8 -u "$PSScriptRoot/prepare.py"
    if ($LASTEXITCODE) { throw 'FEM preparation failed' }
}
if ($VerifyGpu) {
    $log = "$PSScriptRoot/Saved/Logs/EvolvedBra.log"
    $report = "$PSScriptRoot/Saved/NonlinearBenchmark.txt"
    foreach ($mode in 'GpuCheck','GpuBench') {
        $process = Start-Process "$Engine/Engine/Binaries/Win64/UnrealEditor.exe" -ArgumentList "`"$project`" -game -windowed -ResX=1400 -ResY=820 -$mode -Unattended -NoSplash -NoSound -NoVSync -ExecCmds=`"t.MaxFPS 120`"" -WindowStyle Hidden -Wait -PassThru
        $result = (Select-String $log -Pattern 'GPU FEM benchmark wall|GPU nonlinear check|GPU nonlinear total').Line
        if ($process.ExitCode -or !$result) { throw "GPU $mode failed. See $log" }
        if ($mode -eq 'GpuCheck') {
            $result | Tee-Object -FilePath $report
            $passed = $result -match 'GPU nonlinear total 15/15'
        } else {
            $result | Tee-Object -FilePath $report -Append
            if (!($result -match 'GPU FEM benchmark wall')) { throw 'Benchmark incomplete' }
        }
    }
    if (!$passed) { throw 'At least one GPU comparison exceeded tolerance or was incomplete' }
} elseif ($VerifyFem) {
    $process = Start-Process "$Engine/Engine/Binaries/Win64/UnrealEditor.exe" -ArgumentList "`"$project`" -game -windowed -ResX=800 -ResY=520 -VerifyFem -Unattended -NoSound -ExecCmds=`"t.MaxFPS 10`"" -WindowStyle Hidden -Wait -PassThru
    $results = (Select-String "$PSScriptRoot/Saved/Logs/EvolvedBra.log" -Pattern 'FEM check').Line
    $results
    if ($process.ExitCode -or !($results -match 'FEM check total 15/15')) { throw 'FEM verification failed or inputs missing' }
} elseif (!$BuildOnly) {
    Start-Process "$Engine/Engine/Binaries/Win64/UnrealEditor.exe" -ArgumentList "`"$project`" -game -windowed -ResX=1440 -ResY=900" -WindowStyle Normal
}




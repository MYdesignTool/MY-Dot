[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$SupportFiles,
    [string]$Binary = "$PSScriptRoot\..\..\build\Release\MY Dot.aex",
    [string]$Python = "python",
    [ValidateRange(30,900)][int]$TimeoutSeconds = 180,
    [switch]$Execute,
    [switch]$Installed,
    [switch]$Interactive,
    [switch]$QA,
    [switch]$Acceleration,
    [switch]$Performance,
    [switch]$Composite,
    [switch]$Profile4K,
    [switch]$Latency,
    [switch]$IdleStars,
    [switch]$Throughput,
    [switch]$ThroughputQueue,
    [switch]$Cuda,
    [switch]$PanelProbe
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath "$PSScriptRoot\..\..").Path
$runId = [Guid]::NewGuid().ToString('N')
$folder = Join-Path $root "artifacts\host\$runId"
$hostExe = Get-Item -LiteralPath (Join-Path $SupportFiles 'AfterFX.exe')
$plugins = (Resolve-Path -LiteralPath (Join-Path $SupportFiles 'Plug-ins')).Path
$binaryFile = Get-Item -LiteralPath $Binary
$matchName = if ($QA) { 'MY Dot QA' } else { 'MY Dot' }
$fileName = if ($QA) { 'DotQA.aex' } else { 'MY Dot.aex' }
if ($binaryFile.Name -ne $fileName) { throw "Expected $fileName for this test identity" }
$hash = (Get-FileHash -LiteralPath $binaryFile.FullName).Hash
if ($Acceleration -and (!$QA -or $PanelProbe -or $Interactive)) { throw 'Acceleration tests require QA only.' }
if ($Cuda -and (!$QA -or $PanelProbe -or $Interactive)) { throw 'CUDA tests require QA only.' }
if ($ThroughputQueue) { $Throughput=$true }
if ($Latency -or $IdleStars) {
    if ($Profile4K -or $Throughput -or ($Latency -and $IdleStars)) { throw 'Each latency test requires a separate process.' }
    $Performance=$true
}
if ($Profile4K -and $Throughput) { throw 'Choose either a CUDA diagnostic or normal throughput.' }
if ($Profile4K -or $Throughput) { $Performance=$true }
if ($Performance -and (!$Cuda -or $Acceleration)) { throw 'Performance tests require -QA -Cuda without -Acceleration.' }
if ($Interactive -and $PanelProbe) { throw 'Choose either interactive or automated panel verification.' }
if ($Composite -and (!$QA -or $Performance -or $Interactive -or $PanelProbe -or $Acceleration)) { throw 'Composite tests require QA only.' }
$useViewer = $Interactive -or $PanelProbe
$fixture = if ($useViewer) { 'interactive.jsx' } else { 'entry.jsx' }
$verifier = if ($PanelProbe) { 'probe.py' } else { 'verify.py' }
if ($Acceleration) { $fixture='acceleration.jsx'; $verifier='accelerate.py' }
if ($Performance) { $fixture='performance.jsx'; $verifier='performance.py' }
if ($Composite) { $fixture='composite.jsx'; $verifier='composite.py' }
$testLink = Join-Path $plugins "MyDotTest-$runId"
$testPlugin = Join-Path $testLink $fileName
$before = @(Get-Process -Name AfterFX -ErrorAction SilentlyContinue | ForEach-Object { $_.Id })
$paths = @($plugins, "$env:ProgramFiles\Adobe\Common\Plug-ins\7.0\MediaCore")
function Get-OtherInstallations {
    foreach ($dir in $paths) {
        if (Test-Path -LiteralPath $dir) {
            Get-ChildItem -LiteralPath $dir -Recurse -File -Filter '*.aex' |
                Where-Object { $_.Name -match '^(MY[ _-]*Dot|DotQA)' -and $_.FullName -ne $testPlugin } |
                Get-FileHash | Select-Object Path, Hash
        }
    }
}
$record = [ordered]@{
    runId=$runId; folder=$folder; hostPath=$hostExe.FullName; version=$hostExe.VersionInfo.ProductVersion
    priorPids=$before; timeoutSeconds=$TimeoutSeconds; matchName=$matchName; originalInstalls=@(Get-OtherInstallations)
    binary=$binaryFile.FullName; sha256=$hash; temporaryPath=$testPlugin
    fixture=$fixture; scriptHash=(Get-FileHash -LiteralPath "$PSScriptRoot\$fixture").Hash
    verifier=$verifier; verifierHash=(Get-FileHash -LiteralPath "$PSScriptRoot\$verifier").Hash
    ownedPid=$null; cleaned=$false; verified=$false
}
if ($useViewer) { $record.interactionFinished = $false }
if ($QA) { $record.cudaRequested = [bool]$Cuda }
if ($Profile4K) { $record.profile4k = $true }
if ($Latency) { $record.latency = $true }
if ($IdleStars) { $record.idleStars = $true }
if ($Throughput) { $record.throughput = $true }
if ($ThroughputQueue) { $record.throughputQueue = $true }
if ($PanelProbe) { $record.panelProbeVerified = $false }
if ($Installed -and ($QA -or $useViewer -or $record.originalInstalls.Count -ne 1 -or
    $record.originalInstalls[0].Hash -ne $hash -or
    [IO.Path]::GetFileName($record.originalInstalls[0].Path) -ne $fileName)) {
    throw 'Installed verification requires exactly one matching production AEX and no QA installation.'
}
if ($Installed) { $record.installedVerification = $true }
$record | ConvertTo-Json -Depth 4
if (!$Execute) { return }
$conflicts = @($record.originalInstalls | Where-Object { !$QA -or [IO.Path]::GetFileName($_.Path) -match '^(DotQA|MY[ _-]*Dot[ _-]*QA)' })
if ((!$Installed -and $conflicts.Count) -or (Test-Path -LiteralPath $testLink)) {
    throw "Existing MY Dot installation or stage conflict. Use a clean test host."
}
if (!$useViewer) {
    & $Python -c 'import PIL.Image'
    if ($LASTEXITCODE) { throw 'Verifier requires Python 3 and Pillow.' }
}
New-Item -ItemType Directory -Path $folder | Out-Null
$package = New-Item -ItemType Directory -Path (Join-Path $folder 'package')
New-Item -ItemType Directory -Path (Join-Path $folder 'frames') | Out-Null
$stage = Join-Path $package.FullName $fileName
$localFixture = Join-Path $folder $fixture
$localVerifier = Join-Path $folder $verifier
Copy-Item -LiteralPath "$PSScriptRoot\$fixture" -Destination $localFixture
Copy-Item -LiteralPath "$PSScriptRoot\$verifier" -Destination $localVerifier
if ($Composite -or $Throughput) {
    & $Python $localVerifier $folder --prepare
    if ($LASTEXITCODE) { throw 'Cannot generate RGBA fixtures' }
}
function Assert-RunScripts {
    if ((Get-FileHash -LiteralPath $localFixture).Hash -ne $record.scriptHash -or
        (Get-FileHash -LiteralPath $localVerifier).Hash -ne $record.verifierHash -or
        (Get-FileHash -LiteralPath $localEntry).Hash -ne $record.bootstrapHash) {
        throw 'Run script hash mismatch. See launch.json.'
    }
}
$jsFolder = ConvertTo-Json -InputObject ($folder.Replace('\','/') + '/') -Compress -EscapeHandling EscapeNonAscii
$bootstrap = @'
(function (root) {
    function record(name, msg) {
        var marker = new File(root + name);
        if (marker.open("w")) { marker.write(msg); marker.close(); }
    }
    app.exitAfterLaunchAndEval = !__INTERACTIVE__;
    record("started.txt", app.version);
    $.global.myDotRun = root;
    $.global.myDotName = "__MATCH_NAME__";
    $.global.myDotCuda = __CUDA__;
    $.global.myDotIdle = __IDLE__;
    $.global.myDotLatency = __LATENCY__;
    $.global.myDotProfile = __PROFILE__;
    $.global.myDotThroughput = __THROUGHPUT__;
    $.global.myDotQueue = __THROUGHPUT_QUEUE__;
    try { $.evalFile(new File(root + "__FIXTURE__")); }
    catch (e) { record("error.txt", e.toString() + " line " + e.line); }
    finally { if (!__INTERACTIVE__) record("finished.txt", app.version); }
})(__ROOT__);
'@
$localEntry = Join-Path $folder 'start.jsx'
$bootstrap = $bootstrap.Replace('__THROUGHPUT_QUEUE__', $ThroughputQueue.ToString().ToLowerInvariant())
$bootstrap = $bootstrap.Replace('__THROUGHPUT__', $Throughput.ToString().ToLowerInvariant())
$bootstrap = $bootstrap.Replace('__IDLE__', $IdleStars.ToString().ToLowerInvariant())
$bootstrap = $bootstrap.Replace('__LATENCY__', $Latency.ToString().ToLowerInvariant())
$bootstrap = $bootstrap.Replace('__PROFILE__', $Profile4K.ToString().ToLowerInvariant())
$bootstrap = $bootstrap.Replace('__CUDA__', $Cuda.ToString().ToLowerInvariant())
$bootstrap = $bootstrap.Replace('__INTERACTIVE__', $useViewer.ToString().ToLowerInvariant()).Replace('__FIXTURE__',$fixture).Replace('__MATCH_NAME__',$matchName)
[IO.File]::WriteAllText($localEntry, $bootstrap.Replace('__ROOT__',$jsFolder), [Text.Encoding]::ASCII)
$record.bootstrapHash = (Get-FileHash -LiteralPath $localEntry).Hash
Copy-Item -LiteralPath $binaryFile.FullName -Destination $stage
if ((Get-FileHash -LiteralPath $stage).Hash -ne $hash) { throw 'Stage hash mismatch' }
function Save-Run {
    $record | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $folder 'launch.json') -Encoding utf8
}
Save-Run
$proc = $null
$placed = $false
try {
    Assert-RunScripts
    if ($Installed) {
        if ((Get-FileHash -LiteralPath $record.originalInstalls[0].Path).Hash -ne $hash) {
            throw 'The installed AEX changed before launch.'
        }
    } else {
        New-Item -ItemType Junction -Path $testLink -Target $package.FullName | Out-Null
        $placed = $true
        if ((Get-FileHash -LiteralPath $testPlugin).Hash -ne $hash) { throw 'Plugin hash mismatch' }
    }
    $start = Get-Date
    $scriptPath = $localEntry.Replace('\','/').Replace("'", "\'")
    $style = if ($Interactive) { 'Normal' } else { 'Hidden' }
    $options = @{}
    if ($QA -or $PanelProbe) { $options.Environment = @{} }
    if ($QA) { $options.Environment.MYDOT_RENDER_LOG = Join-Path $folder 'render.tsv' }
    if ($Profile4K) { $options.Environment.MYDOT_PROFILE_GPU = '1' }
    if ($PanelProbe) { $options.Environment.MYDOT_PANEL_LOG = Join-Path $folder 'panel.jsonl' }
    $proc = Start-Process -FilePath $hostExe.FullName -WorkingDirectory $hostExe.DirectoryName -ArgumentList "-m -s ""$.evalFile(new File('$scriptPath'));""" -PassThru -WindowStyle $style @options
    # The image path may not be available immediately after CreateProcess.
    for ($attempt=0; $attempt -lt 60 -and !$proc.HasExited; ++$attempt) {
        $proc.Refresh()
        if ($proc.Path -eq $hostExe.FullName) { break }
        Start-Sleep -Milliseconds 50
    }
    if ($proc.HasExited -or $before -contains $proc.Id -or $proc.StartTime -lt $start.AddSeconds(-1) -or
        $proc.Path -ne $hostExe.FullName) { throw 'Cannot verify ownership of AE process' }
    $record.ownedPid = $proc.Id
    Save-Run
    if ($PanelProbe) {
        & $Python $localVerifier $folder $TimeoutSeconds
        $probeExit = $LASTEXITCODE
    }
    while (!(Test-Path -LiteralPath (Join-Path $folder 'finished.txt'))) {
        if (Test-Path -LiteralPath (Join-Path $folder 'error.txt')) { break }
        if ($proc.HasExited) { throw "AE exited before finishing the fixture. Exit code $($proc.ExitCode)" }
        if ((Get-Date) -gt $start.AddSeconds($TimeoutSeconds)) { throw 'AE host timeout' }
        Start-Sleep -Milliseconds 350
    }
    if (Test-Path -LiteralPath (Join-Path $folder 'error.txt')) { throw (Get-Content -Raw -LiteralPath (Join-Path $folder 'error.txt')) }
    if (!$proc.WaitForExit(20000) -or $proc.ExitCode -ne 0) { throw 'AE did not exit normally' }
    Assert-RunScripts
    if ($useViewer) {
        # No automatic pass: human-visible handles and real drag/readback evidence are required.
        if (Test-Path -LiteralPath (Join-Path $folder 'errors.tsv')) { throw 'Interactive command failed. See errors.tsv.' }
        $events = Join-Path $folder 'events.tsv'
        if (!(Test-Path -LiteralPath (Join-Path $folder 'ready.txt')) -or
            !(Test-Path -LiteralPath $events) -or
            (Get-Content -LiteralPath $events -Tail 1) -notmatch '^\d+\tquit\t' -or
            (Get-Content -LiteralPath (Join-Path $folder 'finished.txt') -Raw).Trim() -ne 'Closed test project') {
            throw 'Incomplete interactive session. See events.tsv and finished.txt.'
        }
        $record.interactionFinished = $true
        if ($PanelProbe) {
            if ($probeExit -ne 0) { throw 'Panel geometry verification failed. See panel-results.json.' }
            $record.panelProbeVerified = $true
        }
        return
    }
    $steps = Join-Path $folder 'steps.tsv'
    if (!(Test-Path -LiteralPath $steps) -or (Get-Content -LiteralPath $steps -Tail 1) -ne 'complete') {
        if (Test-Path -LiteralPath $steps) { Get-Content -LiteralPath $steps -Tail 5 }
        throw 'Incomplete fixture. See steps.tsv.'
    }
    & $Python $localVerifier $folder
    if ($LASTEXITCODE) { throw 'Host evidence validation failed' }
    $record.verified = $true
} finally {
    try {
        if ($proc -and !$proc.HasExited -and $record.ownedPid -eq $proc.Id) {
            $null = $proc.CloseMainWindow()
            if (!$proc.WaitForExit(15000)) { $record.forcedExit = $true; $proc.Kill(); $null = $proc.WaitForExit(15000) }
        }
        if ($proc -and $proc.HasExited) { $record.exitCode = $proc.ExitCode }
        if ($placed -and (!$proc -or $proc.HasExited)) {
            $item = Get-Item -LiteralPath $testLink
            if ($item.FullName -ne $testLink -or $item.LinkType -ne 'Junction' -or
                @($item.Target).Count -ne 1 -or [IO.Path]::GetFullPath(@($item.Target)[0]) -ne $package.FullName -or
                (Get-FileHash -LiteralPath $testPlugin).Hash -ne $hash) { throw 'Stage changed. Check launch.json.' }
            [IO.Directory]::Delete($testLink, $false)
        }
        $record.installsAfter = @(Get-OtherInstallations)
        $record.cleaned = !(Test-Path -LiteralPath $testLink) -and
            ($record.originalInstalls.Count -eq $record.installsAfter.Count) -and
            !(Compare-Object -ReferenceObject $record.originalInstalls -DifferenceObject $record.installsAfter -Property Path,Hash)
        if (!$record.cleaned) { throw 'Check launch.json for installation changes' }
    } finally { Save-Run }
}

[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$SupportFiles,
    [string]$Binary = "$PSScriptRoot\..\..\build\Release\MY Dot.aex",
    [string]$Python = "python",
    [ValidateRange(30,900)][int]$TimeoutSeconds = 180,
    [switch]$Execute
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath "$PSScriptRoot\..\..").Path
$runId = [Guid]::NewGuid().ToString('N')
$folder = Join-Path $root "artifacts\host\$runId"
$hostExe = Get-Item -LiteralPath (Join-Path $SupportFiles 'AfterFX.exe')
$plugins = (Resolve-Path -LiteralPath (Join-Path $SupportFiles 'Plug-ins')).Path
$binaryFile = Get-Item -LiteralPath $Binary
$hash = (Get-FileHash -LiteralPath $binaryFile.FullName).Hash
$testLink = Join-Path $plugins "MyDotTest-$runId"
$testPlugin = Join-Path $testLink 'MY Dot.aex'
$before = @(Get-Process -Name AfterFX -ErrorAction SilentlyContinue | ForEach-Object { $_.Id })
$paths = @($plugins, "$env:ProgramFiles\Adobe\Common\Plug-ins\7.0\MediaCore")
function Get-OtherInstallations {
    foreach ($dir in $paths) {
        if (Test-Path -LiteralPath $dir) {
            Get-ChildItem -LiteralPath $dir -Recurse -File -Filter '*.aex' |
                Where-Object { $_.Name -match '^MY[ _-]*Dot' -and $_.FullName -ne $testPlugin } |
                Get-FileHash | Select-Object Path, Hash
        }
    }
}
$record = [ordered]@{
    runId=$runId; folder=$folder; hostPath=$hostExe.FullName; version=$hostExe.VersionInfo.ProductVersion
    priorPids=$before; timeoutSeconds=$TimeoutSeconds; matchName='MY Dot'; originalInstalls=@(Get-OtherInstallations)
    binary=$binaryFile.FullName; sha256=$hash; temporaryPath=$testPlugin
    scriptHash=(Get-FileHash -LiteralPath "$PSScriptRoot\entry.jsx").Hash
    verifierHash=(Get-FileHash -LiteralPath "$PSScriptRoot\verify.py").Hash
    ownedPid=$null; cleaned=$false; verified=$false
}
$record | ConvertTo-Json -Depth 4
if (!$Execute) { return }
if ($record.originalInstalls.Count -or (Test-Path -LiteralPath $testLink)) {
    throw "Existing MY Dot installation or stage conflict. Use a clean test host."
}
& $Python -c 'import PIL.Image'
if ($LASTEXITCODE) { throw 'Verifier requires Python 3 and Pillow.' }
New-Item -ItemType Directory -Path $folder | Out-Null
$package = New-Item -ItemType Directory -Path (Join-Path $folder 'package')
New-Item -ItemType Directory -Path (Join-Path $folder 'frames') | Out-Null
$stage = Join-Path $package.FullName 'MY Dot.aex'
Copy-Item -LiteralPath "$PSScriptRoot\entry.jsx" -Destination (Join-Path $folder 'entry.jsx')
$jsFolder = ConvertTo-Json -InputObject ($folder.Replace('\','/') + '/') -Compress -EscapeHandling EscapeNonAscii
$bootstrap = @'
(function (root) {
    function record(name, msg) {
        var marker = new File(root + name);
        if (marker.open("w")) { marker.write(msg); marker.close(); }
    }
    app.exitAfterLaunchAndEval = true;
    record("started.txt", app.version);
    $.global.myDotRun = root;
    try { $.evalFile(new File(root + "entry.jsx")); }
    catch (e) { record("error.txt", e.toString() + " line " + e.line); }
    finally { record("finished.txt", app.version); }
})(__ROOT__);
'@
$localEntry = Join-Path $folder 'start.jsx'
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
    New-Item -ItemType Junction -Path $testLink -Target $package.FullName | Out-Null
    $placed = $true
    if ((Get-FileHash -LiteralPath $testPlugin).Hash -ne $hash) { throw 'Plugin hash mismatch' }
    $start = Get-Date
    $scriptPath = $localEntry.Replace('\','/').Replace("'", "\'")
    $proc = Start-Process -FilePath $hostExe.FullName -WorkingDirectory $hostExe.DirectoryName -ArgumentList "-m -s ""$.evalFile(new File('$scriptPath'));""" -PassThru -WindowStyle Hidden
    if ($before -contains $proc.Id -or $proc.StartTime -lt $start.AddSeconds(-1) -or
        $proc.Path -ne $hostExe.FullName) { throw 'Cannot verify ownership of AE process' }
    $record.ownedPid = $proc.Id
    Save-Run
    while (!(Test-Path -LiteralPath (Join-Path $folder 'finished.txt'))) {
        if ($proc.HasExited) { throw "AE exited before finishing the fixture. Exit code $($proc.ExitCode)" }
        if ((Get-Date) -gt $start.AddSeconds($TimeoutSeconds)) { throw 'AE host timeout' }
        Start-Sleep -Milliseconds 350
    }
    if (Test-Path -LiteralPath (Join-Path $folder 'error.txt')) { throw (Get-Content -Raw -LiteralPath (Join-Path $folder 'error.txt')) }
    $steps = Join-Path $folder 'steps.tsv'
    if (!(Test-Path -LiteralPath $steps) -or (Get-Content -LiteralPath $steps -Tail 1) -ne 'complete') {
        if (Test-Path -LiteralPath $steps) { Get-Content -LiteralPath $steps -Tail 5 }
        throw 'Incomplete fixture. See steps.tsv.'
    }
    & $Python "$PSScriptRoot\verify.py" $folder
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
        $record.cleaned = !(Test-Path -LiteralPath $testLink) -and !$record.installsAfter.Count
        if (!$record.cleaned) { throw 'Check launch.json for installation changes' }
    } finally { Save-Run }
}

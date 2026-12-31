# Makes the folder to copy to the memory card, from your own Android copy of the game.
#
# Put the APK in the "apk" folder, open PowerShell in the folder that contains it, and run:
#   powershell -ExecutionPolicy Bypass -File .\tools\prepare.ps1
# The result goes to "for-the-vita".
# With your own paths:
#   powershell -ExecutionPolicy Bypass -File prepare.ps1 -Apk "C:\path\to\game.apk" -Out "C:\ib2-vita"
#
# The APK is only read. Nothing is downloaded. An interrupted run goes on where it stopped.
# The four movies need ffmpeg (ffmpeg.exe in the folder "tools", or installed). Without it the game skips them.
param([string]$Apk, [string]$Out, [int]$Threads = [Math]::Max(1, [Environment]::ProcessorCount - 1))
# Started with a click, the window would close before anyone can read it: wait for a key press.
function Wait-Reader {
    $up = try { (Get-Process -Id (Get-CimInstance Win32_Process -Filter "ProcessId=$PID").ParentProcessId -ErrorAction Stop).ProcessName } catch { '' }
    if ($up -notmatch '^(powershell|powershell_ise|pwsh|cmd|bash)$') { try { [void](Read-Host "`nPress Enter to close / Appuyez sur Entree pour fermer") } catch { } }
}
trap { Write-Host ''; Write-Host "STOPPED: $($_.Exception.Message)" -ForegroundColor Red; Wait-Reader; exit 1 }
$ErrorActionPreference = 'Stop'
$known = 'E7516E98CAEE866E8F5395E22D89EDC258B474E9B6C5A1980E308CD74833358D'
$known_size = 1556112952
$archive = 130416            # where the game's own archive starts in this APK; the places in its list count from there
$archive_size = 1428931785
$directory = 1556111360      # the list of the APK's files, at its end
$root = Split-Path -Parent $PSScriptRoot; $click = -not $Out
if (-not $Apk) {
    # several files in the folder: the one with the right size first
    $Apk = Get-ChildItem -LiteralPath "$root\apk" -Filter *.apk -File -ErrorAction SilentlyContinue | Sort-Object { $_.Length -ne $known_size } | Select-Object -First 1 -ExpandProperty FullName
    if (-not $Apk) { throw "there is no APK in the folder  $root\apk`n  Put your Infinity Blade II APK in it, then start again.`n  (FR) Mettez votre APK dans ce dossier, puis recommencez." }
}
if (-not $Out) { $Out = "$root\for-the-vita" }
$Apk = (Resolve-Path -LiteralPath $Apk).ProviderPath
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)
$work = Join-Path $Out 'work'; $card = Join-Path $Out 'ib2'; $files = Join-Path $card 'files'
[void][IO.Directory]::CreateDirectory($work); [void][IO.Directory]::CreateDirectory($files)
[Diagnostics.Process]::GetCurrentProcess().PriorityClass = 'BelowNormal'
$clock = [Diagnostics.Stopwatch]::StartNew()

"1/5  Checking the APK...  $Apk"
$hash = (Get-FileHash -LiteralPath $Apk -Algorithm SHA256).Hash
if ($hash -ne $known) { throw "This is not the version this port was made for.`n  expected SHA-256 $known`n  yours            $hash" }
if ((New-Object IO.DriveInfo ([IO.Path]::GetPathRoot($Out))).AvailableFreeSpace -lt 5GB) { throw 'Not enough free space: 5 GB are needed.' }

'2/5  Listing the pictures of the game...'
if (-not ('Levels' -as [type])) {
    # one source text: every "using" line first
    $using = @(); $code = @()
    foreach ($f in Get-ChildItem -LiteralPath "$PSScriptRoot\convert" -Filter *.cs) { foreach ($l in [IO.File]::ReadAllLines($f.FullName)) { if ($l -match '^using [A-Z]') { $using += $l -split '(?<=;)' | ForEach-Object Trim | Where-Object { $_ } } else { $code += $l } } }
    $c = New-Object CodeDom.Compiler.CompilerParameters; $c.GenerateInMemory = $true; $c.CompilerOptions = '/optimize+'
    [void]$c.ReferencedAssemblies.AddRange([string[]]('System.dll', 'System.Core.dll', 'System.IO.Compression.dll', 'System.IO.Compression.FileSystem.dll'))
    Add-Type -TypeDefinition ((($using | Select-Object -Unique) + $code) -join "`n") -CompilerParameters $c
}
# The archive's list: "UE3AndroidOBB", how many files, then for each its name, place and size.
$list = New-Object Collections.Generic.List[object]
$r = New-Object IO.BinaryReader ([IO.File]::OpenRead($Apk))
try {
    [void]$r.BaseStream.Seek($archive, 'Begin')
    if ([Text.Encoding]::ASCII.GetString($r.ReadBytes(13)) -ne 'UE3AndroidOBB') { throw 'the archive of the game is not where it should be' }
    for ($n = $r.ReadInt32(); $n -gt 0; $n--) {
        $name = [Text.Encoding]::ASCII.GetString($r.ReadBytes($r.ReadInt32())).TrimEnd([char]0)
        $list.Add([pscustomobject]@{ Name = $name; At = $archive + $r.ReadInt64(); Size = $r.ReadInt32() })
    }
} finally { $r.Close() }
foreach ($e in $list) { if ($e.Name -match '/(\w+)\.tfc$') { [Levels]::Base[$Matches[1]] = $e.At } }
$tsv = "$work\pictures.tsv"
if (-not (Test-Path -LiteralPath $tsv)) {
    $p = @($list | Where-Object Name -like '*.xxx' | Sort-Object Size -Descending)
    $all = [Tex]::ScanObb($Apk, 0, [string[]]$p.Name, [long[]]$p.At, [int[]]$p.Size, [Math]::Min(4, $Threads))
    # three entries of the engine named Default__ are models without a picture
    $bad = @($all | Where-Object { $_.Err -and $_.Path -notlike 'Default__*' }); $all = @($all | Where-Object { -not $_.Err })
    if ($bad.Count) { $bad | Select-Object -First 5 | ForEach-Object { "     $($_.Pkg) $($_.Path): $($_.Err)" }; throw 'Some packages could not be read.' }
    $w = New-Object IO.StreamWriter "$tsv.tmp"
    $w.WriteLine("package`tpath`tclass`tformat`tgroup`tcache`tw`th`tmips`tbytes`tlevels")
    foreach ($t in $all | Sort-Object Pkg, Path) {
        $lv = ($t.Levels | ForEach-Object { "$($_[2])x$($_[3]):$('{0:X}' -f $_[4]):$($_[5]):$($_[1]):$($_[6])" }) -join ' '
        $w.WriteLine((($t.Pkg, $t.Path, $t.Entry, $t.Fmt, $t.Group, $t.Tfc, $t.W, $t.H, $t.Mips, $t.Total, $lv) -join "`t"))
    }
    $w.Close(); [IO.File]::Move("$tsv.tmp", $tsv)
}

'3/5  Converting them (the Vita cannot read the ones of the phone version). This is the long part...'
$run = [PowerShell]::Create().AddScript({ param($a, $t, $o, $c, $n) [Levels]::Run($a, $t, $null, $o, $c, $n) }).AddArgument($Apk).AddArgument($tsv).AddArgument($files).AddArgument("$work\cache").AddArgument($Threads)
$h = $run.BeginInvoke()
while (-not $h.AsyncWaitHandle.WaitOne(15000)) { '     {0,5:n0} s   {1} of {2} pictures' -f $clock.Elapsed.TotalSeconds, [Levels]::Done, [Levels]::Count }
[void]$run.EndInvoke($h)
$bad = @([Levels]::Notes | Where-Object { $_ -like 'ERROR*' })
if ($bad.Count) { $bad | Select-Object -First 10; throw 'Some pictures could not be converted.' }

'4/5  Writing the game files...'
# What the console never reads is left out: the movies, the PC's effects, the engines and the Android program.
$drop = New-Object Collections.Generic.List[long]
foreach ($e in $list) { if ($e.Name -like '*.mp4' -or $e.Name -like '*PCShader*') { $drop.Add($e.At); $drop.Add($e.Size) } }
$drop.Add($archive + $archive_size); $drop.Add($directory - $archive - $archive_size)
"     $([Archive]::Run($Apk, $tsv, "$files\textures.tbl", "$card\ib2.dat", $drop.ToArray()))"
"     $([Archive]::Check($Apk, "$card\ib2.dat", '', ''))"
Add-Type -AssemblyName System.IO.Compression.FileSystem
$z = [IO.Compression.ZipFile]::OpenRead($Apk)
try { [IO.Compression.ZipFileExtensions]::ExtractToFile($z.GetEntry('lib/armeabi-v7a/libIB2.so'), "$card\libIB2.so", $true) } finally { $z.Dispose() }

'5/5  Fitting the movies to the screen of the Vita...'
$ffmpeg = if (Test-Path -LiteralPath "$PSScriptRoot\ffmpeg.exe") { "$PSScriptRoot\ffmpeg.exe" } else { Get-Command ffmpeg -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source }
if (-not $ffmpeg) {
    '     ffmpeg was not found: the game will skip its four movies. Everything else works.'
    '     To have them, see "The movies" in README.md, then run this program again.'
    '     (FR) ffmpeg est absent : le jeu passera ses quatre films. Voir "Les films" dans README.fr.md.'
} else {
    [void][IO.Directory]::CreateDirectory("$files\films"); [void][IO.Directory]::CreateDirectory("$work\films")
    $f = [IO.File]::OpenRead($Apk)
    try {
        foreach ($e in $list | Where-Object Name -like '*.mp4') {
            $to = "$files\films\$($e.Size).mp4"; if (Test-Path -LiteralPath $to) { continue } # the game asks for them by their first size
            $b = New-Object byte[] $e.Size; [void]$f.Seek($e.At, 'Begin'); $g = 0
            while ($g -lt $b.Length) { $k = $f.Read($b, $g, $b.Length - $g); if ($k -le 0) { throw 'end of the APK' }; $g += $k }
            $in = "$work\films\$($e.Size).mp4"; $tmp = "$work\films\$($e.Size)-vita.mp4"; [IO.File]::WriteAllBytes($in, $b)
            # the whole picture, black bands as on Android; no B-frames (-bf 0), and never "-refs 1": the console refuses such a movie
            & $ffmpeg -nostdin -v error -y -i $in -vf 'scale=960:544:force_original_aspect_ratio=decrease:force_divisible_by=2:flags=lanczos,pad=960:544:(ow-iw)/2:(oh-ih)/2,format=yuv420p' `
                -c:v libx264 -profile:v main -level 3.1 -preset slow -crf 17 -maxrate 10M -bufsize 10M -g 24 -bf 0 -colorspace bt709 -color_primaries bt709 -color_trc bt709 `
                -c:a aac -b:a 192k -ar 48000 -ac 2 -movflags +faststart $tmp
            if ($LASTEXITCODE) { throw "ffmpeg could not convert $($e.Name)" }
            [IO.File]::Move($tmp, $to); "     $($e.Name.Split('/')[-1])"
        }
    } finally { $f.Close() }
}

$m = Get-ChildItem -LiteralPath $card -Recurse -File | Measure-Object Length -Sum
''
"Done in {0:n0} minutes: {1} files, {2:n0} MB." -f $clock.Elapsed.TotalMinutes, $m.Count, ($m.Sum / 1MB)
"Afterwards the folder  $work  can be deleted (it only makes a second run faster)."
if ($click) { Start-Process explorer.exe "`"$Out`"" }
"Copy the folder  $card  to  ux0:data/  on the Vita (you get ux0:data/ib2/ib2.dat)."
"(FR) Termine. Copiez le dossier  $card  dans  ux0:data/  sur la Vita."
Wait-Reader

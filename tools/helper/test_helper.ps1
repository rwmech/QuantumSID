# test_helper.ps1
# Tests for helper.ps1 against made-up processes and made-up netsh output. Nothing real is read,
# stopped or joined: the functions of helper.ps1 that touch the system are replaced before any test.
# Status: complete.
# Requires: Windows PowerShell 5.1.
# Copyright Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Run: powershell -ExecutionPolicy Bypass -File tools\helper\test_helper.ps1 [-HelperPath x] [-StateDir y]
# Exit code: the number of failed checks.

param(
    [string]$HelperPath = '',
    [string]$StateDir = ''
)

$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
if (-not $HelperPath) { $HelperPath = Join-Path $here 'helper.ps1' }
if (-not $StateDir) { $StateDir = Join-Path (Split-Path -Parent (Split-Path -Parent $here)) '.claude\scratch\helper-test' }

. $HelperPath

# Replace everything that touches the system. From here on only fakes run.
$script:FakeProcs = @()
$script:Stopped = New-Object System.Collections.Generic.List[int]
$script:LiveShift = @{}
$script:NetshCalls = New-Object System.Collections.Generic.List[string]
$script:Net = @{}
$script:AfterConnect = $null

function Get-HelperProcessTable { return $script:FakeProcs }
function Get-HelperLiveProcess([int]$ProcId) {
    $p = @($script:FakeProcs | Where-Object { $_.ProcessId -eq $ProcId }) | Select-Object -First 1
    if ($null -eq $p) { throw "no process $ProcId" }
    $st = $p.CreationDate
    if ($script:LiveShift.ContainsKey($ProcId)) { $st = $st.AddMinutes($script:LiveShift[$ProcId]) }
    $lst = $script:Stopped
    # Like a Process object: StartTime is only right once Handle has been read.
    $state = @{ Open = $false }
    $o = [pscustomobject]@{ Id = $ProcId }
    $o | Add-Member -MemberType ScriptProperty -Name Handle -Value ({ $state.Open = $true; 1 }.GetNewClosure())
    $o | Add-Member -MemberType ScriptProperty -Name StartTime -Value ({ if ($state.Open) { $st } else { [datetime]::MinValue } }.GetNewClosure())
    $o | Add-Member -MemberType ScriptMethod -Name Kill -Value ({ if ($state.Open) { $lst.Add([int]$this.Id) } }.GetNewClosure())
    return $o
}
function Wait-HelperSeconds([int]$Seconds) { }
function Get-HelperSelfPid { return 4000 }
function Invoke-HelperNetsh([string]$Arguments) {
    $script:NetshCalls.Add($Arguments)
    if ($Arguments.StartsWith('wlan connect ')) {
        if ($null -ne $script:AfterConnect) { $script:Net['wlan show interfaces'] = $script:AfterConnect }
        return @('Connection request was completed successfully.')
    }
    if ($script:Net.ContainsKey($Arguments)) { return @($script:Net[$Arguments] -split "\r?\n") }
    return @()
}

try { Remove-TypeData -TypeName System.Array -ErrorAction Stop } catch { }
if (Test-Path -LiteralPath $StateDir) { Remove-Item -LiteralPath $StateDir -Recurse -Force }
$env:USERPROFILE = 'C:\Users\someone'
Initialize-Helper 'C:\Dev\QuantumSID' $StateDir

$script:Fails = 0
$script:Passes = 0
function Check([string]$Name, [bool]$Cond) {
    if ($Cond) { $script:Passes++; Write-Host ('ok    ' + $Name) }
    else { $script:Fails++; Write-Host ('FAIL  ' + $Name) }
}

function P([int]$ProcId, [int]$Parent, [string]$Name, [string]$Cmd, [int]$Minute) {
    return [pscustomobject]@{
        ProcessId = $ProcId; ParentProcessId = $Parent; Name = $Name; CommandLine = $Cmd
        CreationDate = (Get-Date '2026-01-01T10:00:00').AddMinutes($Minute)
    }
}

$brave = '"C:\Program Files\BraveSoftware\Brave-Browser\Application\brave.exe"'
$pio = 'C:\Users\someone\.platformio\penv\Scripts'
$script:FakeProcs = @(
    (P 3000 1 'explorer.exe' 'C:\Windows\explorer.exe' 0),
    (P 3990 3000 'python.exe' 'python.exe C:\Dev\QuantumSID\tools\start_helper.py' 1),
    (P 4000 3990 'powershell.exe' 'powershell -File C:\Dev\QuantumSID\tools\helper\helper.ps1' 2),
    (P 100 3000 'brave.exe' ($brave + ' --headless --user-data-dir=C:\Dev\QuantumSID\.claude\scratch\brave-a about:blank') 10),
    (P 101 100 'brave.exe' ($brave + ' --type=renderer --headless --user-data-dir="C:/Dev/QuantumSID/.claude/scratch/brave-a"') 11),
    (P 102 100 'brave.exe' ($brave + ' --type=gpu-process') 11),
    (P 103 101 'python.exe' 'python C:\Dev\QuantumSID\tools\x.py' 12),
    (P 104 102 'python.exe' 'python C:\Dev\QuantumSID\tools\y.py' 12),
    (P 200 3000 'brave.exe' ($brave + ' --profile-directory=Default') 5),
    (P 201 200 'brave.exe' ($brave + ' --type=renderer') 6),
    (P 202 3000 'brave.exe' ($brave + ' --single-argument C:\Dev\QuantumSID\docs\manual.pdf') 6),
    (P 203 3000 'brave.exe' ($brave + ' --headless --user-data-dir=C:\Other\x') 6),
    (P 204 3000 'brave.exe' ($brave + ' --headless=new --user-data-dir=C:\Dev\QuantumSID\docs\manuals\build\b') 6),
    (P 205 3000 'brave.exe' ($brave + ' --user-data-dir=C:\Dev\QuantumSID\.claude\scratch\brave-b') 6),
    (P 206 3000 'brave.exe' ($brave + ' --headless --user-data-dir=C:\Dev\QuantumSID\.claude\scratch\..\..\x') 6),
    (P 207 3000 'brave.exe' ($brave + ' file:///C:/Dev/QuantumSID/docs/index.html') 6),
    (P 208 3000 'brave.exe' ($brave + ' --headless --user-data-dir=C:\Dev\QuantumSID\.claude\scratch\b --single-argument C:\Other\x.html') 6),
    (P 209 3000 'brave.exe' ($brave + ' --headless --user-data-dir=C:\Dev\QuantumSID\.claude\scratch\b -- C:\Other\x.html') 6),
    (P 210 3000 'brave.exe' ($brave + ' --headless --user-data-dir=C:\Dev\QuantumSID\.claude\scratch\b -user-data-dir=C:\Other\p') 6),
    (P 211 3000 'brave.exe' ($brave + ' --headless /user-data-dir=C:\Other\p --user-data-dir=C:\Dev\QuantumSID\.claude\scratch\b') 6),
    (P 212 3000 'brave.exe' ($brave + ' --headless --user-data-dir=C:\Dev\QuantumSID\.claude\scratch\b --USER-DATA-DIR=C:\Dev\QuantumSID\.claude\scratch\c') 6),
    (P 213 3000 'brave.exe' ($brave + ' --headless /single-argument --user-data-dir=C:\Dev\QuantumSID\.claude\scratch\b') 6),
    (P 300 3000 'notepad.exe' 'notepad.exe C:\Dev\QuantumSID\README.md' 7),
    (P 400 3000 'python.exe' 'python.exe C:\Dev\QuantumSID2\x.py' 8),
    (P 401 3000 'python.exe' 'python.exe C:\Dev\QuantumSID-old\x.py' 8),
    (P 402 3000 'python.exe' 'python tools\bench\collector.py' 8),
    (P 403 3000 'python.exe' 'python -m debugpy --listen 5678 C:\Dev\QuantumSID\x.py' 8),
    (P 404 3000 'python.exe' 'python c:\Users\someone\.vscode\extensions\ms-python.debugpy\bundled\libs\debugpy\launcher 5678 -- C:\Dev\QuantumSID\x.py' 8),
    (P 405 3000 'python.exe' ($pio + '\python.exe ' + $pio + '\pio-script.py run -t upload -d C:\Dev\QuantumSID\host\esp32-web') 8),
    (P 406 3000 'python.exe' 'python -m pio run -d C:\Dev\QuantumSID\host' 8),
    (P 407 3000 'python.exe' 'python -m esptool --port COM9 write_flash 0x0 C:\Dev\QuantumSID\x.bin' 8),
    (P 408 3000 'python.exe' 'python -c "import x" C:\Dev\QuantumSID\x.py' 8),
    (P 409 3000 'python.exe' 'python -m http.server 8000 --directory C:\Dev\QuantumSID\.claude\scratch\www' 8),
    (P 410 3000 'python.exe' 'python -u -X utf8 C:\Dev\QuantumSID\tools\bench\collector.py --port 8765' 8),
    (P 411 3000 'python.exe' 'python -m http.server 8000' 8),
    (P 412 3000 'python.exe' 'python C:\Other\x.py --out C:\Dev\QuantumSID\.claude\scratch\o' 8),
    (P 413 3000 'python.exe' 'python -mhttp.server --directory=C:\Dev\QuantumSID\x' 8),
    (P 414 3000 'python.exe' '"C:\Python311\python.exe" "C:\Dev\QuantumSID\tools\x.py"' 8),
    (P 415 3000 'python.exe' 'python -m platformio run -d C:\Dev\QuantumSID\host' 8),
    (P 500 3000 'Python.EXE' 'PYTHON.EXE C:\DEV\QUANTUMSID\tools\mock_server.py' 20),
    (P 501 3000 'python.exe' 'python.exe /c/Dev/QuantumSID/tools/z.py' 20),
    (P 600 3000 'python.exe' 'python C:\Dev\QuantumSID\a.py' 30),
    (P 601 600 'python.exe' 'python C:\Dev\QuantumSID\b.py' 25),
    (P 700 3000 'pythonw.exe' '' 31),
    (P 800 3000 'python.exe' 'python C:\Dev\QuantumSID\c.py' 32)
)
$script:LiveShift[800] = 5

function StopReq([object]$ProcId) {
    $script:Stopped.Clear()
    return (Invoke-HelperStop ([pscustomobject]@{ do = 'stop'; pid = $ProcId; why = 'test' }))
}

# --- command line splitting and paths
$t = @(Split-HelperCommandLine '"C:\a b\x.exe" --u="C:\p q" plain')
Check 'split: quotes group' ($t.Count -eq 3 -and $t[0] -eq 'C:\a b\x.exe' -and $t[1] -eq '--u=C:\p q' -and $t[2] -eq 'plain')
$t = @(Split-HelperCommandLine 'a\"b x\\y')
Check 'split: backslashes' ($t.Count -eq 2 -and $t[0] -eq 'a"b' -and $t[1] -eq 'x\\y')
Check 'under: back slashes' (Test-HelperUnder 'C:\Dev\QuantumSID\a' 'C:\Dev\QuantumSID')
Check 'under: forward slashes and case' (Test-HelperUnder 'c:/DEV/quantumsid/a' 'C:\Dev\QuantumSID')
Check 'under: Git Bash form' (Test-HelperUnder '/c/Dev/QuantumSID/a' 'C:\Dev\QuantumSID')
Check 'under: not QuantumSID2' (-not (Test-HelperUnder 'C:\Dev\QuantumSID2\a' 'C:\Dev\QuantumSID'))
Check 'under: not the folder itself' (-not (Test-HelperUnder 'C:\Dev\QuantumSID' 'C:\Dev\QuantumSID'))
Check 'under: not out with ..' (-not (Test-HelperUnder 'C:\Dev\QuantumSID\..\x' 'C:\Dev\QuantumSID'))
Check 'under: not relative' (-not (Test-HelperUnder 'tools\x.py' 'C:\Dev\QuantumSID'))
Check 'short: home in all three forms' ((Get-HelperShortCommand 'x /c/Users/someone/a C:\Users\someone\b C:/Users/someone/c') -eq 'x <home>/a <home>\b <home>/c')
Check 'short: dev before home' ((Get-HelperShortCommand 'python C:\Dev\QuantumSID\x.py') -eq 'python <dev>\x.py')

# --- stop, allowed, with the child walk
$r = StopReq 100
$st = @($script:Stopped)
Check 'stop 100: ok' ($r.ok -eq $true)
Check 'stop 100: stops 100, 101, 103 and 104' ((($st | Sort-Object) -join ',') -eq '100,101,103,104')
Check 'stop 100: deepest first, 100 last' ($st.Count -eq 4 -and $st[3] -eq 100 -and $st[2] -eq 101)
Check 'stop 100: child 102 without --headless left running and reported' (-not $st.Contains(102) -and (@($r.refused | ForEach-Object { $_.pid }) -contains 102))
Check 'stop 100: said names what was left' ($r.said -match 'left running brave.exe 102')
Check 'stop 100: said that Brave children end with it' ($r.said -match 'child processes of a stopped Brave')
$r = StopReq 204
Check 'stop 204 (headless, manual build profile): ok' ($r.ok -eq $true -and ($script:Stopped -join ',') -eq '204')
$r = StopReq 500
Check 'stop 500 (upper case name and path): ok' ($r.ok -eq $true -and ($script:Stopped -join ',') -eq '500')
foreach ($ok in @(409, 410, 413, 414, 501)) {
    $r = StopReq $ok
    Check ("stop $ok (python script or module with a dev path): ok") ($r.ok -eq $true -and ($script:Stopped -join ',') -eq [string]$ok)
}
$r = StopReq 600
Check 'stop 600: older 601 with a reused parent pid is not a child' ($r.ok -eq $true -and ($script:Stopped -join ',') -eq '600')
$r = StopReq 800
Check 'stop 800: pid reused since the walk, not killed' ($r.ok -eq $false -and $script:Stopped.Count -eq 0 -and $r.said -match 'another process')

# --- stop, refused
$cases = @(
    @(200, 'no --headless'), @(202, '--single-argument'), @(203, 'user-data-dir'), @(205, 'no --headless'),
    @(206, 'user-data-dir'), @(207, 'no --headless'), @(208, '--single-argument'), @(209, 'bare --'),
    @(210, 'one dash or a slash'), @(211, 'one dash or a slash'), @(212, 'more than one'), @(213, '--single-argument'), @(300, 'is not brave.exe'), @(400, 'not a file in the dev folder'),
    @(401, 'not a file in the dev folder'), @(402, 'not a file in the dev folder'), @(403, 'debugpy'), @(404, 'debugpy'),
    @(405, 'platformio'), @(406, 'module pio'), @(407, 'esptool'), @(408, '-c'), @(411, 'no path'), @(412, 'not a file in the dev folder'),
    @(415, 'platformio'), @(4000, 'helper itself'), @(3990, 'helper itself'), @(700, 'cannot be read')
)
foreach ($c in $cases) {
    $r = StopReq $c[0]
    Check ('stop ' + $c[0] + ' refused: ' + $c[1]) ($r.ok -eq $false -and $script:Stopped.Count -eq 0 -and $r.said.Contains($c[1]))
}
$r = StopReq 9999
Check 'stop 9999 (missing): not ok' ($r.ok -eq $false -and $script:Stopped.Count -eq 0)
foreach ($bad in @('abc', '100', -5, 1.5)) {
    $r = StopReq $bad
    Check ('stop pid ' + $bad + ': refused') ($r.ok -eq $false -and $script:Stopped.Count -eq 0)
}

# --- list
$r = Invoke-HelperList
$pids = @($r.list | ForEach-Object { $_.pid })
Check 'list: exactly the processes stop accepts' ((($pids | Sort-Object) -join ',') -eq '100,101,103,104,204,409,410,413,414,500,501,600,601,800')
$json = ConvertTo-Json -InputObject $r -Depth 6
$cmds = @($r.list | ForEach-Object { $_.cmd })
Check 'list: dev path shortened' ($json -notmatch 'QuantumSID' -and @($cmds | Where-Object { $_.Contains('<dev>') }).Count -eq $pids.Count)
Check 'list: owner brave not shown' ($json -notmatch 'profile-directory')

# --- Wi-Fi fakes
$ifDisc = @'
There is 1 interface on the system:

    Name                   : Wi-Fi
    Description            : Some adapter
    GUID                   : 00000000-0000-0000-0000-000000000000
    Physical address       : 00:00:00:00:00:00
    State                  : disconnected
    Radio status           : Hardware On
                             Software On

    Hosted network status  : Not available
'@
$ifAuth = @'
There is 1 interface on the system:

    Name                   : Wi-Fi
    State                  : authenticating
    SSID                   : HomeNet
'@
$ifBand = @'
There is 1 interface on the system:

    Name                   : Wi-Fi
    Physical address       : 00:00:00:00:00:00
    State                  : connected
    SSID                   : QuantumBand-1A2B
    BSSID                  : 00:00:00:00:00:01
    Profile                : QuantumBand-1A2B
'@
$ifHome = @'
There are 2 interfaces on the system:

    Name                   : Wi-Fi
    State                  : connected
    SSID                   : HomeNet
    BSSID                  : 00:00:00:00:00:01
    Profile                : HomeNet

    Name                   : Wi-Fi 2
    State                  : connected
    SSID                   : HomeNet5
    Profile                : HomeNet5
'@
$ifTwo = @'
There are 2 interfaces on the system:

    Name                   : Wi-Fi
    State                  : connected
    SSID                   : HomeNet
    Profile                : HomeNet

    Name                   : Wi-Fi 2
    State                  : disconnected
'@
$ifTwoBand = @'
There are 2 interfaces on the system:

    Name                   : Wi-Fi
    State                  : connected
    SSID                   : HomeNet
    Profile                : HomeNet

    Name                   : Wi-Fi 2
    State                  : connected
    SSID                   : QuantumBand-1A2B
    Profile                : QuantumBand-1A2B
'@
$profWith = @'

Profiles on interface Wi-Fi:

Group policy profiles (read only)
---------------------------------
    <None>

User profiles
-------------
    All User Profile     : HomeNet
    All User Profile     : QuantumBand-1A2B

Profiles on interface Wi-Fi 2:

User profiles
-------------
    All User Profile     : HomeNet5
    All User Profile     : QuantumBand-1A2B
'@
$profWithout = @'

Profiles on interface Wi-Fi:

User profiles
-------------
    All User Profile     : HomeNet
    All User Profile     : QuantumBand-9999
'@
$netsSeen = @'

Interface name : Wi-Fi
There are 2 networks currently visible.

SSID 1 : HomeNet
    Network type            : Infrastructure
    Authentication          : WPA2-Personal

SSID 2 : QuantumBand-1A2B
    Network type            : Infrastructure
    Authentication          : Open

Interface name : Wi-Fi 2
There is 1 network currently visible.

SSID 1 : QuantumBand-1A2B
    Network type            : Infrastructure
'@
$netsOnly2 = @'

Interface name : Wi-Fi
There is 1 network currently visible.

SSID 1 : HomeNet
    Network type            : Infrastructure

Interface name : Wi-Fi 2
There is 1 network currently visible.

SSID 1 : QuantumBand-1A2B
    Network type            : Infrastructure
'@
$netsNone = @'

Interface name : Wi-Fi
There is 1 network currently visible.

SSID 1 : HomeNet
    Network type            : Infrastructure
'@

function SetNet($Ifs, $Profs, $Nets, $After) {
    $script:Net = @{ 'wlan show interfaces' = $Ifs; 'wlan show profiles' = $Profs; 'wlan show networks' = $Nets }
    $script:AfterConnect = $After
    $script:NetshCalls.Clear()
}
function Connects { return @($script:NetshCalls | Where-Object { $_.StartsWith('wlan connect') }) }

# ssid pattern
SetNet $ifDisc $profWith $netsSeen $ifBand
foreach ($bad in @('HomeNet', 'QuantumBand-1A2', 'QuantumBand-1A2BC', 'QuantumBand-1A2G', 'quantumband-1A2B', "QuantumBand-1A2B`n", 'QuantumBand-1A2B" interface="x', 'QuantumX-1A2B')) {
    $r = Invoke-HelperWifi $bad $null
    Check ('ssid refused: ' + $bad.Replace("`n", '\n')) ($r.ok -eq $false)
}
Check 'ssid refusals ran no netsh' ($script:NetshCalls.Count -eq 0)
Check 'ssid QuantumSID-12ab accepted by the pattern' ('QuantumSID-12ab' -cmatch $script:SsidRe)
Check 'id with a trailing newline refused by the pattern' (-not ("abc`n" -cmatch $script:IdRe))

# connect from disconnected
SetNet $ifDisc $profWith $netsSeen $ifBand
$r = Invoke-HelperWifi 'QuantumBand-1A2B' $null
Check 'wifi: connects' ($r.ok -eq $true -and $r.said -eq 'connected')
$c = @(Connects)
Check 'wifi: one connect with name, ssid and interface' ($c.Count -eq 1 -and $c[0] -eq 'wlan connect name="QuantumBand-1A2B" ssid="QuantumBand-1A2B" interface="Wi-Fi"')

# already connected
SetNet $ifBand $profWith $netsSeen $null
$r = Invoke-HelperWifi 'QuantumBand-1A2B' $null
Check 'wifi: already' ($r.ok -eq $true -and $r.said -eq 'already' -and @(Connects).Count -eq 0)
SetNet $ifTwoBand $profWith $netsSeen $null
$r = Invoke-HelperWifi 'QuantumBand-1A2B' $null
Check 'wifi: already on the second interface' ($r.ok -eq $true -and $r.said -eq 'already' -and $r.interface -eq 'Wi-Fi 2')

# profile missing
SetNet $ifDisc $profWithout $netsSeen $ifBand
$r = Invoke-HelperWifi 'QuantumBand-1A2B' $null
Check 'wifi: no profile refused, no connect' ($r.ok -eq $false -and $r.said -match 'no saved profile' -and @(Connects).Count -eq 0)

# busy interfaces are not taken unless named
SetNet $ifHome $profWith $netsSeen $null
$r = Invoke-HelperWifi 'QuantumBand-1A2B' $null
Check 'wifi: does not switch an interface on another network unless named' ($r.ok -eq $false -and @(Connects).Count -eq 0)
$json = ConvertTo-Json -InputObject $r -Depth 6
Check 'wifi: answer names no other network' ($json -notmatch 'HomeNet')
SetNet $ifAuth $profWith $netsSeen $null
$r = Invoke-HelperWifi 'QuantumBand-1A2B' $null
Check 'wifi: an authenticating interface counts as busy' ($r.ok -eq $false -and @(Connects).Count -eq 0)

# named interface on another network is switched by a one-shot wifi
$after = $ifHome -replace 'SSID                   : HomeNet\r?\n', "SSID                   : QuantumBand-1A2B`r`n"
SetNet $ifHome $profWith $netsSeen $after
$r = Invoke-HelperWifi 'QuantumBand-1A2B' 'Wi-Fi'
$c = @(Connects)
Check 'wifi: named interface is used' ($r.ok -eq $true -and $c.Count -eq 1 -and $c[0].EndsWith('interface="Wi-Fi"'))

# two interfaces, the free one is picked
$afterTwo = $ifTwo -replace '(?s)(Name\s+: Wi-Fi 2\s+State\s+: )disconnected', "`$1connected`r`n    SSID                   : QuantumBand-1A2B"
SetNet $ifTwo $profWith $netsSeen $afterTwo
$r = Invoke-HelperWifi 'QuantumBand-1A2B' $null
$c = @(Connects)
Check 'wifi: picks the free interface' ($r.ok -eq $true -and $c.Count -eq 1 -and $c[0].EndsWith('interface="Wi-Fi 2"'))

# unknown or odd interface names
SetNet $ifDisc $profWith $netsSeen $ifBand
$r = Invoke-HelperWifi 'QuantumBand-1A2B' 'Ethernet'
Check 'wifi: unknown interface refused' ($r.ok -eq $false -and @(Connects).Count -eq 0)
$r = Invoke-HelperWifi 'QuantumBand-1A2B' 'Wi-Fi" name="x'
Check 'wifi: interface with a quote refused' ($r.ok -eq $false -and @(Connects).Count -eq 0)

# never connects
SetNet $ifDisc $profWith $netsSeen $null
$r = Invoke-HelperWifi 'QuantumBand-1A2B' $null
Check 'wifi: not connected after 15 s reported' ($r.ok -eq $false -and $r.said -match 'not connected')

# visible networks, filtered by interface
SetNet $ifDisc $profWith $netsOnly2 $null
$v = @(Get-HelperVisible 'QuantumBand-1A2B')
Check 'visible: only the interface that sees it' ($v.Count -eq 1 -and $v[0] -eq 'Wi-Fi 2')
$v = @(Get-HelperVisible 'HomeNet9')
Check 'visible: nothing for a network not in sight' ($v.Count -eq 0)

# --- keep
SetNet $ifDisc $profWith $netsSeen $ifBand
$r = Invoke-HelperKeep ([pscustomobject]@{ do = 'keep'; ssid = 'QuantumBand-1A2B'; on = $true })
Check 'keep on: ok' ($r.ok -eq $true)
$script:H.Keep = $null
Read-HelperKeep
Check 'keep: remembered in keep.json' ($null -ne $script:H.Keep -and $script:H.Keep.ssid -eq 'QuantumBand-1A2B' -and $script:H.Keep.on)
Invoke-HelperKeepTick
Check 'keep tick: in sight, joins' (@(Connects).Count -eq 1)
SetNet $ifBand $profWith $netsSeen $null
Invoke-HelperKeepTick
Check 'keep tick: connected, nothing done' (@(Connects).Count -eq 0)
SetNet $ifDisc $profWith $netsNone $ifBand
Invoke-HelperKeepTick
Check 'keep tick: not in sight, no connect' (@(Connects).Count -eq 0)

# keep with a named interface
$r = Invoke-HelperKeep ([pscustomobject]@{ do = 'keep'; ssid = 'QuantumBand-1A2B'; on = $true; interface = 'Wi-Fi' })
SetNet $ifHome $profWith $netsSeen $after
Invoke-HelperKeepTick
Check 'keep, named interface on another network: never switched' (@(Connects).Count -eq 0)
SetNet $ifAuth $profWith $netsSeen $ifBand
Invoke-HelperKeepTick
Check 'keep, named interface authenticating: never switched' (@(Connects).Count -eq 0)
SetNet $ifDisc $profWith $netsOnly2 $ifBand
Invoke-HelperKeepTick
Check 'keep, named interface does not see it (only Wi-Fi 2 does): no connect' (@(Connects).Count -eq 0)
$r = Invoke-HelperKeep ([pscustomobject]@{ do = 'keep'; ssid = 'QuantumBand-1A2B'; on = $true; interface = 'Wi-Fi 2' })
SetNet $ifTwo $profWith $netsOnly2 $afterTwo
Invoke-HelperKeepTick
$c = @(Connects)
Check 'keep, named interface free and in sight: joins on it' ($c.Count -eq 1 -and $c[0].EndsWith('interface="Wi-Fi 2"'))

$r = Invoke-HelperKeep ([pscustomobject]@{ do = 'keep'; ssid = 'HomeNet'; on = $true })
Check 'keep: other ssid refused' ($r.ok -eq $false)
$r = Invoke-HelperKeep ([pscustomobject]@{ do = 'keep'; ssid = 'QuantumBand-1A2B'; on = 'yes' })
Check 'keep: on must be a bool' ($r.ok -eq $false)
$r = Invoke-HelperKeep ([pscustomobject]@{ do = 'keep'; on = $false })
Read-HelperKeep
Check 'keep off: stays off after a restart' ($r.ok -eq $true -and $null -eq $script:H.Keep)
SetNet $ifDisc $profWith $netsSeen $ifBand
Invoke-HelperKeepTick
Check 'keep off: tick does nothing' ($script:NetshCalls.Count -eq 0)
# keep.json as the quick version writes it
[System.IO.File]::WriteAllText($script:H.KeepFile, '{"ssid":"QuantumSID-12ab","on":true,"interface":""}')
Read-HelperKeep
Check 'keep: reads keep.json of the quick version' ($null -ne $script:H.Keep -and $script:H.Keep.ssid -eq 'QuantumSID-12ab' -and $null -eq $script:H.Keep.interface)
$script:H.Keep = $null

# --- inbox end to end
function Drop([string]$Name, [string]$Text) {
    $tmp = Join-Path $script:H.Inbox ($Name + '.tmp')
    [System.IO.File]::WriteAllText($tmp, $Text)
    Move-Item -LiteralPath $tmp -Destination (Join-Path $script:H.Inbox $Name)
}
function Answer([string]$Id) {
    $p = Join-Path $script:H.Outbox ($Id + '.json')
    if (-not (Test-Path -LiteralPath $p)) { return $null }
    return ([System.IO.File]::ReadAllText($p) | ConvertFrom-Json)
}
$script:Stopped.Clear()
Drop 'req-stop.json' '{"do":"stop","pid":100,"why":"test brave"}'
Drop 'req-list.json' '{"do":"list"}'
Drop 'bad id!.json' '{"do":"stop","pid":100}'
Drop 'badjson.json' '{"do":"stop", pid: }'
Drop 'notobj.json' '[1,2]'
Drop 'unknown.json' '{"do":"format-disk"}'
Drop 'big.json' ('{"do":"list","pad":"' + ('x' * 70000) + '"}')
Drop 'waiting.tmp.part' '{"do":"list"}'
Invoke-HelperInboxOnce
$a = Answer 'req-stop'
Check 'inbox: stop answered ok' ($null -ne $a -and $a.ok -eq $true -and $a.id -eq 'req-stop' -and $a.do -eq 'stop' -and $a.time)
Check 'inbox: stop answer lists what was stopped' (@($a.stopped | ForEach-Object { $_.pid }) -contains 100)
$a = Answer 'req-list'
Check 'inbox: list answered' ($null -ne $a -and $a.ok -eq $true -and @($a.list).Count -eq 14)
$a = Answer 'badjson'
Check 'inbox: bad JSON refused' ($null -ne $a -and $a.ok -eq $false)
$a = Answer 'notobj'
Check 'inbox: JSON that is not an object refused' ($null -ne $a -and $a.ok -eq $false)
$a = Answer 'unknown'
Check 'inbox: unknown do refused' ($null -ne $a -and $a.ok -eq $false -and $a.said -match 'unknown')
$a = Answer 'big'
Check 'inbox: request over 64 KB refused, moved to done' ($null -ne $a -and $a.ok -eq $false -and $a.said -match '64 KB' -and (Test-Path -LiteralPath (Join-Path $script:H.Done 'big.json')))
$bad = @(Get-ChildItem -LiteralPath $script:H.Outbox -Filter 'bad-id-*.json')
Check 'inbox: bad id answered as bad-id-*' ($bad.Count -eq 1 -and ([System.IO.File]::ReadAllText($bad[0].FullName) | ConvertFrom-Json).ok -eq $false)
Check 'inbox: bad id did not stop anything twice' ((@($script:Stopped | Where-Object { $_ -eq 100 })).Count -eq 1)
$left = @(Get-ChildItem -LiteralPath $script:H.Inbox -File | ForEach-Object { $_.Name })
Check 'inbox: handled files left the inbox, others stay' (($left -join ',') -eq 'waiting.tmp.part')
Check 'inbox: handled files in done' ((Test-Path -LiteralPath (Join-Path $script:H.Done 'req-stop.json')) -and (Test-Path -LiteralPath (Join-Path $script:H.Done 'badjson.json')))
Check 'inbox: no .tmp left in outbox' (@(Get-ChildItem -LiteralPath $script:H.Outbox -Filter '*.tmp').Count -eq 0)
$logText = [System.IO.File]::ReadAllText($script:H.Log)
Check 'inbox: log has a line per request' (([regex]::Matches($logText, '(?m)^\d{4}-\d\d-\d\d \d\d:\d\d:\d\d ')).Count -ge 7)
$raw = [System.IO.File]::ReadAllBytes((Join-Path $script:H.Outbox 'req-list.json'))
Check 'inbox: answers have no byte order mark' (-not ($raw[0] -eq 0xEF -and $raw[1] -eq 0xBB))
$before = $script:Stopped.Count
Invoke-HelperInboxOnce
Check 'inbox: second round does nothing' ($script:Stopped.Count -eq $before)

# a move to done that fails: the request is deleted, answered once
New-Item -ItemType Directory -Path (Join-Path $script:H.Done 'movefail.json') | Out-Null
Drop 'movefail.json' '{"do":"list"}'
Invoke-HelperInboxOnce
$a = Answer 'movefail'
Check 'inbox: move fails, request answered and gone from the inbox' ($null -ne $a -and $a.ok -eq $true -and -not (Test-Path -LiteralPath (Join-Path $script:H.Inbox 'movefail.json')))
[System.IO.File]::Delete((Join-Path $script:H.Outbox 'movefail.json'))
Invoke-HelperInboxOnce
Check 'inbox: move failure not handled again' ($null -eq (Answer 'movefail'))

# a request still open by its writer waits for the next round
Drop 'locked.json' '{"do":"list"}'
$fs = [System.IO.File]::Open((Join-Path $script:H.Inbox 'locked.json'), 'Open', 'Read', 'None')
Invoke-HelperInboxOnce
Check 'inbox: locked request waits' ($null -eq (Answer 'locked') -and (Test-Path -LiteralPath (Join-Path $script:H.Inbox 'locked.json')))
$fs.Close()
Invoke-HelperInboxOnce
Check 'inbox: locked request handled once free' ($null -ne (Answer 'locked'))

# --- Start-Helper refusals and one round. Last: it sets up the helper again.
$script:MutexName = 'Local\QuantumSID-helper-test'
$script:MaxRounds = 1
$roots = Join-Path $StateDir 'roots'
foreach ($n in @('r0', 'r1', 'r2', 'r3')) { New-Item -ItemType Directory -Force -Path (Join-Path $roots $n) | Out-Null }
foreach ($n in @('r1', 'r2', 'r3')) { [System.IO.File]::WriteAllText((Join-Path $roots "$n\CLAUDE.md"), 'x') }
[System.IO.File]::WriteAllText((Join-Path $roots 'r2\.git'), 'gitdir: elsewhere')
New-Item -ItemType Directory -Force -Path (Join-Path $roots 'r3\.git') | Out-Null
$o = Start-Helper (Join-Path $roots 'r0') 6>$null
Check 'start: refused without CLAUDE.md' ([string]$o -match 'no CLAUDE.md')
$o = Start-Helper (Join-Path $roots 'r1') 6>$null
Check 'start: refused without .git' ([string]$o -match 'No .git folder')
$o = Start-Helper (Join-Path $roots 'r2') 6>$null
Check 'start: refused where .git is a file (a worktree)' ([string]$o -match 'No .git folder')
$o = Start-Helper (Join-Path $roots 'r3') 6>$null
$log3 = Join-Path $roots 'r3\.claude\scratch\helper\helper.log'
Check 'start: a checkout starts, runs a round and stops' (([string]$o -eq 'stopped') -and (Test-Path -LiteralPath $log3) -and ([System.IO.File]::ReadAllText($log3) -match 'helper stopped'))

Write-Host ''
Write-Host ('{0} passed, {1} failed' -f $script:Passes, $script:Fails)
exit $script:Fails

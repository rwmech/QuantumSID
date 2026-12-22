# helper.ps1
# Owner-run helper for Claude sessions and lanes. It carries out requests dropped as JSON files in
# .claude/scratch/helper/inbox under the dev folder and writes the answers to outbox. It stops, by pid and
# never by name, only a headless brave.exe with its profile in the dev folder's scratch or manual build
# folder, and a python.exe or pythonw.exe that runs a script of the dev folder. It joins only a
# QuantumBand- or QuantumSID- network that already has a saved profile.
# Status: complete.
# Requires: Windows PowerShell 5.1 (netsh, CIM), nothing else.
# Copyright Robert Mech
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Start, from the main checkout:
#   powershell -ExecutionPolicy Bypass -File tools\helper\helper.ps1
# The test script dot-sources this file: then only the functions are defined and nothing runs.

param([string]$DevRoot = '')

Set-StrictMode -Version 2

$script:Allowed = @('brave.exe', 'python.exe', 'pythonw.exe')
$script:SsidRe = '^Quantum(Band|SID)-[0-9A-Fa-f]{4}\z'
$script:IdRe = '^[A-Za-z0-9_-]{1,64}\z'
$script:DeniedPython = @('debugpy', 'platformio', 'esptool')
$script:DeniedModules = @('debugpy', 'platformio', 'pio', 'esptool')
$script:MaxRounds = 0
$script:MutexName = 'Local\QuantumSID-helper'
$script:MaxRequestBytes = 65536
$script:Utf8 = New-Object System.Text.UTF8Encoding $false
$script:H = $null

# ---------------------------------------------------------------------------
# The only functions that touch the system. The test script replaces them.

function Get-HelperProcessTable {
    # Every process with name, pid, parent, command line and start time. One CIM query.
    Get-CimInstance -ClassName Win32_Process -Property ProcessId, ParentProcessId, Name, CommandLine, CreationDate |
        ForEach-Object {
            [pscustomobject]@{
                ProcessId       = [int]$_.ProcessId
                ParentProcessId = [int]$_.ParentProcessId
                Name            = [string]$_.Name
                CommandLine     = [string]$_.CommandLine
                CreationDate    = $_.CreationDate
            }
        }
}

function Get-HelperLiveProcess([int]$ProcId) {
    # The running process of that pid, as an object with StartTime and Kill().
    return (Get-Process -Id $ProcId -ErrorAction Stop)
}

function Invoke-HelperNetsh([string]$Arguments) {
    # Runs netsh.exe with an exact argument string and returns its output as lines.
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = Join-Path $env:SystemRoot 'System32\netsh.exe'
    $psi.Arguments = $Arguments
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.CreateNoWindow = $true
    $p = [System.Diagnostics.Process]::Start($psi)
    $out = $p.StandardOutput.ReadToEnd()
    if (-not $p.WaitForExit(15000)) {
        try { $p.Kill() } catch { }
        throw 'netsh did not answer within 15 s'
    }
    return @($out -split "\r?\n")
}

function Stop-HelperPid([int]$ProcId, $Expected) {
    # Kills the process object itself, and only if it is still the one the walk saw: same start time.
    $p = Get-HelperLiveProcess $ProcId
    if (-not ($Expected -is [datetime])) { throw 'its start time is not known, not stopped' }
    # Open the handle first, so the start time and Kill() are of the same process.
    $null = $p.Handle
    $st = $p.StartTime
    if (-not ($st -is [datetime]) -or [math]::Abs(($st - $Expected).TotalSeconds) -gt 1) {
        throw 'the pid belongs to another process now, not stopped'
    }
    $p.Kill()
}

function Wait-HelperSeconds([int]$Seconds) {
    Start-Sleep -Seconds $Seconds
}

function Get-HelperSelfPid {
    return $PID
}

# ---------------------------------------------------------------------------
# Setup, log and answers.

function Initialize-Helper([string]$Root, [string]$StateDir) {
    $norm = $Root.Replace('/', '\').TrimEnd('\')
    $fwd = $norm.Replace('\', '/')
    $msys = ''
    if ($norm -match '^([A-Za-z]):\\(.*)$') { $msys = '/' + $Matches[1].ToLower() + '/' + $Matches[2].Replace('\', '/') }
    $script:H = @{
        Dev      = $norm
        DevFwd   = $fwd
        DevMsys  = $msys
        State    = $StateDir
        Inbox    = Join-Path $StateDir 'inbox'
        Outbox   = Join-Path $StateDir 'outbox'
        Done     = Join-Path $StateDir 'done'
        Log      = Join-Path $StateDir 'helper.log'
        KeepFile = Join-Path $StateDir 'keep.json'
        Keep     = $null
        KeepLast = ''
        Skip     = New-Object 'System.Collections.Generic.HashSet[string]'
    }
    foreach ($d in @($script:H.Inbox, $script:H.Outbox, $script:H.Done)) {
        if (-not (Test-Path -LiteralPath $d)) { New-Item -ItemType Directory -Force -Path $d | Out-Null }
    }
}

function Write-HelperLog([string]$Text) {
    $line = '{0} {1}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss'), $Text
    Write-Host $line
    try { [System.IO.File]::AppendAllText($script:H.Log, $line + "`r`n", $script:Utf8) } catch { }
}

function Save-HelperJson([string]$Path, $Obj) {
    # Written to .tmp first and renamed, so a reader never sees half a file.
    $tmp = $Path + '.tmp'
    [System.IO.File]::WriteAllText($tmp, (ConvertTo-Json -InputObject $Obj -Depth 6), $script:Utf8)
    if (Test-Path -LiteralPath $Path) { [System.IO.File]::Delete($Path) }
    [System.IO.File]::Move($tmp, $Path)
}

function New-HelperResult([bool]$Ok, [string]$Said) {
    return [ordered]@{ ok = $Ok; said = $Said }
}

function Get-ReqValue($Req, [string]$Name) {
    if ($null -eq $Req -or -not ($Req -is [System.Management.Automation.PSCustomObject])) { return $null }
    $p = $Req.PSObject.Properties[$Name]
    if ($null -eq $p) { return $null }
    return $p.Value
}

# ---------------------------------------------------------------------------
# Processes.

function Split-HelperCommandLine([string]$Line) {
    # Splits a command line the way Windows programs do (CommandLineToArgvW): quotes group, and
    # backslashes count only in front of a quote.
    $out = New-Object System.Collections.Generic.List[string]
    $sb = New-Object System.Text.StringBuilder
    $inQ = $false
    $have = $false
    $i = 0
    $n = $Line.Length
    while ($i -lt $n) {
        $ch = $Line[$i]
        if ($ch -eq [char]'\') {
            $j = $i
            while ($j -lt $n -and $Line[$j] -eq [char]'\') { $j++ }
            $count = $j - $i
            if ($j -lt $n -and $Line[$j] -eq [char]'"') {
                if ($count -ge 2) { [void]$sb.Append([char]'\', [int][math]::Floor($count / 2)) }
                if ($count % 2 -eq 1) { [void]$sb.Append([char]'"'); $i = $j + 1 } else { $i = $j }
            } else {
                [void]$sb.Append([char]'\', $count)
                $i = $j
            }
            $have = $true
            continue
        }
        if ($ch -eq [char]'"') { $inQ = -not $inQ; $have = $true; $i++; continue }
        if (-not $inQ -and ($ch -eq [char]' ' -or $ch -eq [char]"`t")) {
            if ($have) { $out.Add($sb.ToString()); [void]$sb.Clear(); $have = $false }
            $i++
            continue
        }
        [void]$sb.Append($ch)
        $have = $true
        $i++
    }
    if ($have) { $out.Add($sb.ToString()) }
    return $out.ToArray()
}

function Test-HelperUnder([string]$Path, [string]$Base) {
    # True when the absolute path lies inside the folder Base. Relative paths never count.
    if ([string]::IsNullOrEmpty($Path)) { return $false }
    $q = $Path.Trim()
    if ($q -match '^/([A-Za-z])/(.*)$') { $q = $Matches[1] + ':\' + $Matches[2] }
    $q = $q.Replace('/', '\')
    if (-not ($q -match '^[A-Za-z]:\\')) { return $false }
    try { $full = [System.IO.Path]::GetFullPath($q) } catch { return $false }
    $b = $Base.TrimEnd('\') + '\'
    return $full.StartsWith($b, [System.StringComparison]::OrdinalIgnoreCase)
}

function Get-HelperBraveRefusal($Argv) {
    # Chromium on Windows takes switches with -, -- or /, the last value wins, and everything after a
    # bare -- is a plain argument. So a line that could mean something else than it seems is refused.
    $headless = $false
    $udd = $null
    $uddCount = 0
    for ($i = 1; $i -lt $Argv.Count; $i++) {
        $a = [string]$Argv[$i]
        if ($a -eq '--') { return 'has a bare --, after which Brave reads plain arguments' }
        if ($a -match '(?i)^(--|-|/)single-argument(=|$)') { return 'has --single-argument' }
        if ($a -match '(?i)^(--|-|/)user-data-dir(=|$)') {
            $uddCount++
            if ($Matches[1] -ne '--') { return 'has a user-data-dir switch written with one dash or a slash' }
            $udd = ''
            if ($a.Length -gt 16) { $udd = $a.Substring(16) }
        }
        if ($a -eq '--headless' -or $a.StartsWith('--headless=')) { $headless = $true }
    }
    if ($uddCount -gt 1) { return 'has more than one user-data-dir switch' }
    if (-not $headless) { return 'is a Brave with a window (no --headless)' }
    if ($null -eq $udd) { return 'has no --user-data-dir' }
    $scratch = Join-Path $script:H.Dev '.claude\scratch'
    $manual = Join-Path $script:H.Dev 'docs\manuals\build'
    if (-not ((Test-HelperUnder $udd $scratch) -or (Test-HelperUnder $udd $manual))) {
        return 'its --user-data-dir is not under .claude\scratch or docs\manuals\build of the dev folder'
    }
    return $null
}

function Get-HelperPythonRefusal($Argv, [string]$CommandLine) {
    $low = $CommandLine.ToLowerInvariant()
    foreach ($bad in $script:DeniedPython) { if ($low.Contains($bad)) { return ('its command line names ' + $bad) } }
    $scriptPath = $null
    $module = $null
    $rest = 0
    $i = 1
    $n = $Argv.Count
    while ($i -lt $n) {
        $a = [string]$Argv[$i]
        if ($a -eq '--') { if ($i + 1 -lt $n) { $scriptPath = [string]$Argv[$i + 1] }; break }
        if ($a.StartsWith('--')) {
            if ($a -eq '--check-hash-based-pycs') { $i++ }
            $i++
            continue
        }
        if ($a.StartsWith('-') -and $a.Length -gt 1) {
            $stop = $false
            for ($k = 1; $k -lt $a.Length; $k++) {
                $ch = $a[$k]
                $tail = $a.Substring($k + 1)
                if ($ch -ceq [char]'c') { return 'runs code given on the command line (-c)' }
                if ($ch -ceq [char]'m') {
                    if ($tail) { $module = $tail } elseif ($i + 1 -lt $n) { $i++; $module = [string]$Argv[$i] }
                    $rest = $i + 1
                    $stop = $true
                    break
                }
                if ($ch -ceq [char]'W' -or $ch -ceq [char]'X') {
                    if (-not $tail) { $i++ }
                    break
                }
            }
            if ($stop) { break }
            $i++
            continue
        }
        $scriptPath = $a
        break
    }
    if ($null -ne $module) {
        $root = $module.ToLowerInvariant().Split('.')[0]
        if ($script:DeniedModules -contains $root) { return ('runs the module ' + $module) }
        for ($j = $rest; $j -lt $n; $j++) {
            $a = [string]$Argv[$j]
            if (Test-HelperUnder $a $script:H.Dev) { return $null }
            $eq = $a.IndexOf('=')
            if ($eq -ge 0 -and (Test-HelperUnder $a.Substring($eq + 1) $script:H.Dev)) { return $null }
        }
        return 'runs a module with no path in the dev folder'
    }
    if ($null -eq $scriptPath) { return 'runs no script file' }
    if (-not (Test-HelperUnder $scriptPath $script:H.Dev)) { return 'its script is not a file in the dev folder, given with its full path' }
    return $null
}

function Get-HelperShortCommand([string]$CommandLine) {
    $c = [string]$CommandLine
    foreach ($p in @($script:H.Dev, $script:H.DevFwd, $script:H.DevMsys)) {
        if ($p) { $c = [regex]::Replace($c, '(?i)' + [regex]::Escape($p), '<dev>') }
    }
    $userHome = [string]$env:USERPROFILE
    if ($userHome) {
        $c = [regex]::Replace($c, '(?i)' + [regex]::Escape($userHome), '<home>')
        $c = [regex]::Replace($c, '(?i)' + [regex]::Escape($userHome.Replace('\', '/')), '<home>')
        if ($userHome -match '^([A-Za-z]):\\(.*)$') {
            $m = '/' + $Matches[1].ToLower() + '/' + $Matches[2].Replace('\', '/')
            $c = [regex]::Replace($c, '(?i)' + [regex]::Escape($m), '<home>')
        }
    }
    return $c
}

function Get-HelperProtected($Table) {
    # The helper itself and every process above it.
    $set = New-Object 'System.Collections.Generic.HashSet[int]'
    $byPid = @{}
    foreach ($p in $Table) { $byPid[[int]$p.ProcessId] = $p }
    $cur = [int](Get-HelperSelfPid)
    for ($i = 0; $i -lt 64; $i++) {
        if (-not $set.Add($cur)) { break }
        if (-not $byPid.ContainsKey($cur)) { break }
        $par = [int]$byPid[$cur].ParentProcessId
        if ($par -le 0) { break }
        $cur = $par
    }
    return , $set
}

function Get-HelperRefusal($Proc, $Protected) {
    # $null when the process may be stopped, otherwise the reason.
    if ($Protected.Contains([int]$Proc.ProcessId)) { return 'is the helper itself or a process above it' }
    $name = ([string]$Proc.Name).ToLowerInvariant()
    if ($script:Allowed -notcontains $name) { return ('name ' + $Proc.Name + ' is not brave.exe, python.exe or pythonw.exe') }
    $cmd = [string]$Proc.CommandLine
    if ([string]::IsNullOrEmpty($cmd)) { return 'its command line cannot be read' }
    $argv = @(Split-HelperCommandLine $cmd)
    if ($name -eq 'brave.exe') { return (Get-HelperBraveRefusal $argv) }
    return (Get-HelperPythonRefusal $argv $cmd)
}

function Get-HelperStartText($Proc) {
    $d = $Proc.CreationDate
    if ($d -is [datetime]) { return $d.ToString('s') }
    return [string]$d
}

function Invoke-HelperStop($Req) {
    $raw = Get-ReqValue $Req 'pid'
    if (-not ($raw -is [int] -or $raw -is [long]) -or $raw -le 0 -or $raw -gt [int]::MaxValue) {
        $r = New-HelperResult $false 'refused: pid must be a positive whole number'
        return $r
    }
    $target = [int]$raw
    $table = @(Get-HelperProcessTable)
    $byPid = @{}
    foreach ($p in $table) { $byPid[[int]$p.ProcessId] = $p }
    if (-not $byPid.ContainsKey($target)) { return (New-HelperResult $false "no process with pid $target") }
    $prot = Get-HelperProtected $table
    $top = $byPid[$target]
    $why = Get-HelperRefusal $top $prot
    if ($why) {
        $r = New-HelperResult $false ('refused: ' + $top.Name + ' ' + $target + ' ' + $why)
        $r.stopped = @()
        $r.refused = @([ordered]@{ pid = $target; name = [string]$top.Name; why = $why })
        return $r
    }
    # Walk the children by ParentProcessId. A child must be younger than its parent, so a pid that
    # was reused after the parent ended is not taken for a child.
    $order = New-Object System.Collections.Generic.List[object]
    $seen = New-Object 'System.Collections.Generic.HashSet[int]'
    [void]$seen.Add($target)
    $queue = New-Object System.Collections.Generic.List[object]
    $queue.Add([pscustomobject]@{ P = $top; D = 0 })
    $qi = 0
    while ($qi -lt $queue.Count -and $qi -lt 4096) {
        $par = $queue[$qi].P
        $depth = [int]$queue[$qi].D
        $qi++
        foreach ($c in $table) {
            if ([int]$c.ParentProcessId -ne [int]$par.ProcessId) { continue }
            if ($seen.Contains([int]$c.ProcessId)) { continue }
            if (($c.CreationDate -is [datetime]) -and ($par.CreationDate -is [datetime]) -and ($c.CreationDate -lt $par.CreationDate)) { continue }
            [void]$seen.Add([int]$c.ProcessId)
            $node = [pscustomobject]@{ P = $c; D = ($depth + 1) }
            $queue.Add($node)
            $order.Add($node)
        }
    }
    $stopped = New-Object System.Collections.Generic.List[object]
    $refused = New-Object System.Collections.Generic.List[object]
    $failed = New-Object System.Collections.Generic.List[object]
    # Deepest first, the requested process last.
    $kids = @($order | Sort-Object -Property D -Descending)
    foreach ($k in $kids) {
        $c = $k.P
        $cwhy = Get-HelperRefusal $c $prot
        if ($cwhy) { $refused.Add([ordered]@{ pid = [int]$c.ProcessId; name = [string]$c.Name; why = $cwhy }); continue }
        try { Stop-HelperPid ([int]$c.ProcessId) $c.CreationDate; $stopped.Add([ordered]@{ pid = [int]$c.ProcessId; name = [string]$c.Name }) }
        catch { $failed.Add([ordered]@{ pid = [int]$c.ProcessId; name = [string]$c.Name; why = $_.Exception.Message }) }
    }
    $ok = $true
    try { Stop-HelperPid $target $top.CreationDate; $stopped.Add([ordered]@{ pid = $target; name = [string]$top.Name }) }
    catch { $ok = $false; $failed.Add([ordered]@{ pid = $target; name = [string]$top.Name; why = $_.Exception.Message }) }
    $parts = @()
    if ($stopped.Count) { $parts += ('stopped ' + (($stopped | ForEach-Object { $_.name + ' ' + $_.pid }) -join ', ')) }
    if ($refused.Count) { $parts += ('left running ' + (($refused | ForEach-Object { $_.name + ' ' + $_.pid + ' (' + $_.why + ')' }) -join ', ')) }
    if ($failed.Count) { $parts += ('could not stop ' + (($failed | ForEach-Object { $_.name + ' ' + $_.pid + ' (' + $_.why + ')' }) -join ', ')) }
    if ($ok -and ([string]$top.Name).ToLowerInvariant() -eq 'brave.exe') {
        $parts += 'the child processes of a stopped Brave normally end with it within seconds; ask for a list to see what is left'
    }
    $r = New-HelperResult $ok ($parts -join '; ')
    $r.stopped = @($stopped.ToArray())
    $r.refused = @($refused.ToArray())
    $r.failed = @($failed.ToArray())
    return $r
}

function Invoke-HelperList {
    $table = @(Get-HelperProcessTable)
    $prot = Get-HelperProtected $table
    $rows = New-Object System.Collections.Generic.List[object]
    foreach ($p in $table) {
        if ($null -ne (Get-HelperRefusal $p $prot)) { continue }
        $rows.Add([ordered]@{
                pid     = [int]$p.ProcessId
                parent  = [int]$p.ParentProcessId
                name    = [string]$p.Name
                started = (Get-HelperStartText $p)
                cmd     = (Get-HelperShortCommand ([string]$p.CommandLine))
            })
    }
    $r = New-HelperResult $true ([string]$rows.Count + ' processes')
    $r.list = @($rows.ToArray())
    return $r
}

# ---------------------------------------------------------------------------
# Wi-Fi. Parses the English output of netsh.

function Get-HelperWlanInterfaces {
    $list = New-Object System.Collections.Generic.List[object]
    $cur = $null
    foreach ($l in @(Invoke-HelperNetsh 'wlan show interfaces')) {
        if (-not ($l -match '^\s*([^:]+?)\s*:\s?(.*)$')) { continue }
        $k = $Matches[1].Trim()
        $v = $Matches[2].Trim()
        if ($k -eq 'Name') { $cur = @{ Name = $v; State = ''; Ssid = '' }; $list.Add($cur); continue }
        if ($null -eq $cur) { continue }
        if ($k -eq 'State') { $cur.State = $v }
        elseif ($k -eq 'SSID') { $cur.Ssid = $v }
    }
    return $list.ToArray()
}

function Get-HelperWlanProfiles {
    # Profile names with the interface they are saved on.
    $list = New-Object System.Collections.Generic.List[object]
    $iface = ''
    foreach ($l in @(Invoke-HelperNetsh 'wlan show profiles')) {
        if ($l -match '^\s*Profiles on interface (.+?):\s*$') { $iface = $Matches[1]; continue }
        if ($l -match '^\s*(All User Profile|Current User Profile)\s*:\s*(.*?)\s*$') {
            $list.Add(@{ Interface = $iface; Name = $Matches[2] })
        }
    }
    return $list.ToArray()
}

function Get-HelperVisible([string]$Ssid) {
    # Names of the interfaces that see this ssid now. Other networks are not kept.
    $seen = New-Object System.Collections.Generic.List[string]
    $iface = ''
    foreach ($l in @(Invoke-HelperNetsh 'wlan show networks')) {
        if ($l -match '^\s*Interface name\s*:\s*(.*?)\s*$') { $iface = $Matches[1]; continue }
        if ($l -match '^\s*SSID \d+\s*:\s*(.*?)\s*$') {
            if ($Matches[1] -ceq $Ssid -and -not $seen.Contains($iface)) { $seen.Add($iface) }
        }
    }
    return $seen.ToArray()
}

function Test-HelperIsConnected($If) {
    return ($If.State -eq 'connected')
}

function Test-HelperIsFree($If) {
    # Only a disconnected interface is free. Connecting, authenticating and the like count as busy.
    return ($If.State -eq 'disconnected')
}

function Get-HelperIfaceView($If, [string]$Ssid) {
    # Only the state of that interface. Another network is never named.
    $net = ''
    if (Test-HelperIsConnected $If) {
        if ($If.Ssid -ceq $Ssid) { $net = $Ssid } else { $net = 'another network' }
    }
    return [ordered]@{ interface = [string]$If.Name; state = [string]$If.State; network = $net }
}

function Test-HelperIfaceName($Value) {
    if ($null -eq $Value) { return $true }
    if (-not ($Value -is [string])) { return $false }
    if ($Value.Length -gt 64 -or $Value.Contains('"')) { return $false }
    return $true
}

function Invoke-HelperWifi([string]$Ssid, $Iface, [bool]$NoSwitch = $false) {
    # NoSwitch, for keep: never touch an interface that is not disconnected, even a named one.
    if (-not ($Ssid -cmatch $script:SsidRe)) { return (New-HelperResult $false 'refused: not a band network name') }
    if (-not (Test-HelperIfaceName $Iface)) { return (New-HelperResult $false 'refused: interface is not a plain name') }
    if ($Iface -eq '') { $Iface = $null }
    $ifs = @(Get-HelperWlanInterfaces)
    if ($ifs.Count -eq 0) { return (New-HelperResult $false 'no Wi-Fi interface found, or netsh output not understood') }
    foreach ($i in $ifs) {
        if ((Test-HelperIsConnected $i) -and $i.Ssid -ceq $Ssid) {
            $r = New-HelperResult $true 'already'
            $r.interface = [string]$i.Name
            $r.wifi = Get-HelperIfaceView $i $Ssid
            return $r
        }
    }
    $profiles = @(Get-HelperWlanProfiles | Where-Object { $_.Name -ceq $Ssid })
    if ($profiles.Count -eq 0) { return (New-HelperResult $false "refused: no saved profile for $Ssid") }
    $use = $null
    if ($null -ne $Iface) {
        $use = @($ifs | Where-Object { $_.Name -eq $Iface }) | Select-Object -First 1
        if ($null -eq $use) { return (New-HelperResult $false 'refused: netsh lists no interface of that name') }
        if (-not @($profiles | Where-Object { $_.Interface -eq $use.Name }).Count) {
            return (New-HelperResult $false "refused: no saved profile for $Ssid on that interface")
        }
        if ($NoSwitch -and -not (Test-HelperIsFree $use)) {
            $r = New-HelperResult $false 'refused: the interface is busy and keep never switches one'
            $r.wifi = Get-HelperIfaceView $use $Ssid
            return $r
        }
    } else {
        $withProf = @($ifs | Where-Object { $n = $_.Name; @($profiles | Where-Object { $_.Interface -eq $n }).Count -gt 0 })
        if ($withProf.Count -eq 0) { return (New-HelperResult $false "refused: no interface has a saved profile for $Ssid") }
        $free = @($withProf | Where-Object { Test-HelperIsFree $_ })
        if ($free.Count -eq 0) {
            $r = New-HelperResult $false 'refused: every interface with that profile is busy; a "wifi" request that names the interface can switch it'
            $r.interfaces = @($withProf | ForEach-Object { Get-HelperIfaceView $_ $Ssid })
            return $r
        }
        $use = $free[0]
    }
    $name = [string]$use.Name
    $said = ''
    try {
        $said = ((@(Invoke-HelperNetsh ('wlan connect name="' + $Ssid + '" ssid="' + $Ssid + '" interface="' + $name + '"')) -join ' ').Trim())
    } catch { $said = $_.Exception.Message }
    if ($said.Length -gt 200) { $said = $said.Substring(0, 200) }
    $last = $use
    for ($t = 0; $t -lt 15; $t++) {
        Wait-HelperSeconds 1
        $now = @(Get-HelperWlanInterfaces | Where-Object { $_.Name -eq $name }) | Select-Object -First 1
        if ($null -eq $now) { continue }
        $last = $now
        if ((Test-HelperIsConnected $now) -and $now.Ssid -ceq $Ssid) {
            $r = New-HelperResult $true 'connected'
            $r.interface = $name
            $r.wifi = Get-HelperIfaceView $now $Ssid
            return $r
        }
    }
    $r = New-HelperResult $false ('not connected after 15 s; netsh said: ' + $said)
    $r.interface = $name
    $r.wifi = Get-HelperIfaceView $last $Ssid
    return $r
}

function Read-HelperKeep {
    $script:H.Keep = $null
    if (-not (Test-Path -LiteralPath $script:H.KeepFile)) { return }
    try {
        $k = [System.IO.File]::ReadAllText($script:H.KeepFile) | ConvertFrom-Json
        $ss = [string](Get-ReqValue $k 'ssid')
        $on = Get-ReqValue $k 'on'
        $if = Get-ReqValue $k 'interface'
        if ($on -is [bool] -and -not $on) { return }
        if ($ss -cmatch $script:SsidRe -and $on -is [bool] -and (Test-HelperIfaceName $if)) {
            if ($if -eq '') { $if = $null }
            $script:H.Keep = @{ ssid = $ss; on = $on; interface = $if }
        } else { Write-HelperLog 'keep.json not understood, keep is off' }
    } catch { Write-HelperLog ('keep.json not readable, keep is off: ' + $_.Exception.Message) }
}

function Invoke-HelperKeep($Req) {
    $on = Get-ReqValue $Req 'on'
    if (-not ($on -is [bool])) { return (New-HelperResult $false 'refused: on must be true or false') }
    $ss = Get-ReqValue $Req 'ssid'
    $if = Get-ReqValue $Req 'interface'
    if (-not (Test-HelperIfaceName $if)) { return (New-HelperResult $false 'refused: interface is not a plain name') }
    if ($if -eq '') { $if = $null }
    if ($on) {
        if (-not ($ss -is [string]) -or -not ($ss -cmatch $script:SsidRe)) { return (New-HelperResult $false 'refused: not a band network name') }
        $script:H.Keep = @{ ssid = [string]$ss; on = $true; interface = $if }
        $script:H.KeepLast = ''
        Save-HelperJson $script:H.KeepFile ([ordered]@{ ssid = [string]$ss; on = $true; interface = $if })
        return (New-HelperResult $true "keeping $ss")
    }
    $script:H.Keep = $null
    $script:H.KeepLast = ''
    Save-HelperJson $script:H.KeepFile ([ordered]@{ ssid = ''; on = $false; interface = $null })
    return (New-HelperResult $true 'keep off')
}

function Invoke-HelperKeepTick {
    $k = $script:H.Keep
    if ($null -eq $k -or -not $k.on) { return }
    $ifs = @(Get-HelperWlanInterfaces)
    foreach ($i in $ifs) {
        if ((Test-HelperIsConnected $i) -and $i.Ssid -ceq $k.ssid) {
            if ($script:H.KeepLast -ne 'connected') { Write-HelperLog ('keep ' + $k.ssid + ': connected on ' + $i.Name) }
            $script:H.KeepLast = 'connected'
            return
        }
    }
    $vis = @(Get-HelperVisible $k.ssid)
    if ($null -ne $k.interface) { $vis = @($vis | Where-Object { $_ -eq $k.interface }) }
    if ($vis.Count -eq 0) {
        if ($script:H.KeepLast -ne 'away') { Write-HelperLog ('keep ' + $k.ssid + ': not in sight, waiting') }
        $script:H.KeepLast = 'away'
        return
    }
    $r = Invoke-HelperWifi $k.ssid $k.interface $true
    Write-HelperLog ('keep ' + $k.ssid + ': ' + $r.said)
    if ($r.ok) { $script:H.KeepLast = 'connected' } else { $script:H.KeepLast = 'failed' }
}

# ---------------------------------------------------------------------------
# Requests.

function New-HelperAnswer([string]$What, $Result) {
    return [pscustomobject]@{ What = $What; Result = $Result }
}

function Invoke-HelperRequest([string]$Text) {
    $req = $null
    try { $req = ConvertFrom-Json -InputObject $Text } catch { return (New-HelperAnswer '' (New-HelperResult $false 'refused: not valid JSON')) }
    if (-not ($req -is [System.Management.Automation.PSCustomObject])) { return (New-HelperAnswer '' (New-HelperResult $false 'refused: not a JSON object')) }
    $what = Get-ReqValue $req 'do'
    if (-not ($what -is [string])) { return (New-HelperAnswer '' (New-HelperResult $false 'refused: no "do"')) }
    switch -CaseSensitive ($what) {
        'stop' { return (New-HelperAnswer $what (Invoke-HelperStop $req)) }
        'list' { return (New-HelperAnswer $what (Invoke-HelperList)) }
        'wifi' {
            $ss = Get-ReqValue $req 'ssid'
            if (-not ($ss -is [string])) { return (New-HelperAnswer $what (New-HelperResult $false 'refused: not a band network name')) }
            return (New-HelperAnswer $what (Invoke-HelperWifi $ss (Get-ReqValue $req 'interface')))
        }
        'keep' { return (New-HelperAnswer $what (Invoke-HelperKeep $req)) }
    }
    if ($what.Length -gt 32) { $what = $what.Substring(0, 32) }
    return (New-HelperAnswer $what (New-HelperResult $false 'refused: unknown "do"'))
}

function Complete-HelperFile($File, [string]$Id, [string]$What, $Result) {
    $ans = [ordered]@{ id = $Id; do = $What; ok = [bool]$Result.ok; said = [string]$Result.said; time = (Get-Date -Format 's') }
    foreach ($k in @($Result.Keys)) { if ($k -ne 'ok' -and $k -ne 'said') { $ans[$k] = $Result[$k] } }
    try { Save-HelperJson (Join-Path $script:H.Outbox ($Id + '.json')) $ans }
    catch { Write-HelperLog ('could not write the answer ' + $Id + ': ' + $_.Exception.Message) }
    Write-HelperLog ($Id + ' ' + $What + ': ' + $ans.ok + ', ' + $ans.said)
    $dest = Join-Path $script:H.Done ($Id + '.json')
    try {
        if (Test-Path -LiteralPath $dest) { [System.IO.File]::Delete($dest) }
        [System.IO.File]::Move($File.FullName, $dest)
    } catch {
        try { [System.IO.File]::Delete($File.FullName) } catch { [void]$script:H.Skip.Add($File.FullName) }
    }
}

function Invoke-HelperInboxOnce {
    $files = @(Get-ChildItem -LiteralPath $script:H.Inbox -File -ErrorAction SilentlyContinue |
            Where-Object { $_.Extension -eq '.json' -and -not $script:H.Skip.Contains($_.FullName) } |
            Sort-Object LastWriteTime | Select-Object -First 20)
    foreach ($f in $files) {
        $id = $f.BaseName
        if (-not ($id -cmatch $script:IdRe)) {
            $id = 'bad-id-' + (Get-Date -Format 'yyyyMMddHHmmssfff')
            Complete-HelperFile $f $id '' (New-HelperResult $false 'refused: the file name is not a valid id')
            continue
        }
        if ($f.Length -gt $script:MaxRequestBytes) {
            Complete-HelperFile $f $id '' (New-HelperResult $false 'refused: request larger than 64 KB')
            continue
        }
        $text = $null
        try { $text = [System.IO.File]::ReadAllText($f.FullName) }
        catch [System.IO.IOException] { continue }
        catch {
            Complete-HelperFile $f $id '' (New-HelperResult $false ('error: ' + $_.Exception.Message))
            continue
        }
        $what = ''
        $res = $null
        try {
            $a = Invoke-HelperRequest $text
            $what = [string]$a.What
            $res = $a.Result
        } catch { $res = New-HelperResult $false ('error: ' + $_.Exception.Message) }
        Complete-HelperFile $f $id $what $res
    }
}

# ---------------------------------------------------------------------------
# Main.

function Start-Helper([string]$Root) {
    # Returns why it did not start, or 'stopped' after the loop ends.
    if (-not $Root) { $Root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot) }
    $Root = [System.IO.Path]::GetFullPath($Root).TrimEnd('\')
    if (-not (Test-Path -LiteralPath (Join-Path $Root 'CLAUDE.md') -PathType Leaf)) {
        $why = "Not the QuantumSID checkout, no CLAUDE.md in $Root. Stopping."
        Write-Host $why
        return $why
    }
    if (-not (Test-Path -LiteralPath (Join-Path $Root '.git') -PathType Container)) {
        $why = "No .git folder in ${Root}: a worktree or not a checkout. Start the helper from the main checkout. Stopping."
        Write-Host $why
        return $why
    }
    try { Remove-TypeData -TypeName System.Array -ErrorAction Stop } catch { }
    $mutex = New-Object System.Threading.Mutex($false, $script:MutexName)
    $own = $false
    try { $own = $mutex.WaitOne(0) } catch [System.Threading.AbandonedMutexException] { $own = $true }
    if (-not $own) {
        $mutex.Dispose()
        $why = 'Another helper is running already. Stopping.'
        Write-Host $why
        return $why
    }
    try {
        Initialize-Helper $Root (Join-Path $Root '.claude\scratch\helper')
        Read-HelperKeep
        Write-HelperLog ('helper started, pid ' + (Get-HelperSelfPid) + ', dev folder ' + $script:H.Dev)
        Write-HelperLog ('watching ' + $script:H.Inbox + ' every 2 s, answers in ' + $script:H.Outbox + ', Ctrl+C stops')
        Write-HelperLog 'stops only a headless Brave with its profile in .claude\scratch or docs\manuals\build, and Python running a script of the dev folder'
        if ($null -ne $script:H.Keep -and $script:H.Keep.on) { Write-HelperLog ('keep is on for ' + $script:H.Keep.ssid) }
        $nextKeep = Get-Date
        $rounds = 0
        while ($true) {
            $rounds++
            if ($script:MaxRounds -gt 0 -and $rounds -gt $script:MaxRounds) { break }
            try { Invoke-HelperInboxOnce } catch { Write-HelperLog ('inbox error: ' + $_.Exception.Message) }
            if ((Get-Date) -ge $nextKeep) {
                try { Invoke-HelperKeepTick } catch { Write-HelperLog ('keep error: ' + $_.Exception.Message) }
                $nextKeep = (Get-Date).AddSeconds(20)
            }
            Wait-HelperSeconds 2
        }
    } finally {
        if ($null -ne $script:H) { Write-HelperLog 'helper stopped' }
        try { $mutex.ReleaseMutex() } catch { }
        $mutex.Dispose()
    }
    return 'stopped'
}

if ($MyInvocation.InvocationName -eq '.') { return }
$null = Start-Helper $DevRoot

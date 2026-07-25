# mosh.ps1 -- Windows equivalent of the `mosh` wrapper script.
#
# Bootstraps mosh-server on the remote host over SSH, then launches
# mosh-client.exe with the negotiated UDP port and session key.
#
# Usage:
#   .\mosh.ps1 [-p Port] [-PredictMode adaptive|always|never] [-Server mosh-server]
#              user@host [remote-command ...]
#
# Examples:
#   .\mosh.ps1 spark@192.168.0.217
#   .\mosh.ps1 spark@192.168.0.217 tmux attach
#   .\mosh.ps1 spark@192.168.0.217 bash -c "echo hi; exec bash"
#
# NOTE: arguments are parsed manually (not via a param() block) so that
# flags belonging to the REMOTE command (e.g. -c, -l) are never mistaken
# for mosh.ps1's own parameters.

$ErrorActionPreference = "Continue"

# ---------------- manual argument parsing ----------------
$Destination = $null
$Port = 0
$Server = "mosh-server"
$PredictMode = "adaptive"
$Cmd = @()

$i = 0
while ($i -lt $args.Length) {
    $a = $args[$i]
    if ($null -eq $Destination) {
        switch -Regex ($a) {
            '^-p$'           { $i++; if ($i -ge $args.Length) { Write-Error "-p requires a port number"; exit 1 }
                               $Port = [int]$args[$i]; break }
            '^-PredictMode$' { $i++; if ($i -ge $args.Length) { Write-Error "-PredictMode requires a value"; exit 1 }
                               $PredictMode = $args[$i]; break }
            '^-Server$'      { $i++; if ($i -ge $args.Length) { Write-Error "-Server requires a path"; exit 1 }
                               $Server = $args[$i]; break }
            '^--help$'       { Get-Content $PSCommandPath -TotalCount 18 | Write-Host; exit 0 }
            '^-'             { Write-Error "unknown option: $a"; exit 1 }
            default          { $Destination = $a }
        }
    } else {
        $Cmd += $a
    }
    $i++
}

if ($null -eq $Destination) {
    Write-Host "Usage: mosh.ps1 [-p Port] [-PredictMode adaptive|always|never] user@host [remote-command ...]"
    exit 1
}

# ---------------- locate mosh-client.exe ----------------
$Client = Join-Path $PSScriptRoot "mosh-client.exe"
if (-not (Test-Path $Client)) {
    Write-Error "mosh-client.exe not found at $Client"
    exit 1
}

# split user@host
$sshDest = $Destination
$hostOnly = $Destination
if ($Destination -match "@") {
    $hostOnly = $Destination.Substring($Destination.LastIndexOf('@') + 1)
}

# resolve the host to a numeric IP for the UDP client
$ip = $hostOnly
if ($hostOnly -notmatch '^\d{1,3}(\.\d{1,3}){3}$' -and $hostOnly -notmatch ':') {
    try {
        $addrs = [System.Net.Dns]::GetHostAddresses($hostOnly)
        $v4 = $addrs | Where-Object { $_.AddressFamily -eq 'InterNetwork' } | Select-Object -First 1
        if ($v4) {
            $ip = $v4.IPAddressToString
        } elseif ($addrs.Length -gt 0) {
            $ip = $addrs[0].IPAddressToString
        }
    } catch {
        Write-Error "Could not resolve host $hostOnly : $_"
        exit 1
    }
}

# build the remote bootstrap command
$remoteCmd = "$Server new"
if ($Port -ne 0) {
    $remoteCmd += " -p $Port"
}
if ($Cmd.Length -gt 0) {
    # quote each argument for the remote shell so multi-word commands survive
    $quoted = $Cmd | ForEach-Object { "'" + ($_ -replace "'", "'\''") + "'" }
    $remoteCmd += " -- " + ($quoted -join " ")
}

# start mosh-server over SSH (banner goes to stderr, MOSH CONNECT to stdout)
$sshOutput = & ssh $sshDest $remoteCmd 2>$null
if ($LASTEXITCODE -ne 0) {
    Write-Error "ssh to $sshDest failed (exit $LASTEXITCODE)"
    exit 1
}

$connectLine = $sshOutput | Where-Object { $_ -match '^MOSH CONNECT\s+(\d+)\s+(\S+)\s*$' } | Select-Object -First 1
if (-not $connectLine) {
    Write-Error "Did not get MOSH CONNECT from server. SSH output was:`n$($sshOutput -join "`n")"
    exit 1
}

if ($connectLine -match '^MOSH CONNECT\s+(\d+)\s+(\S+)\s*$') {
    $udpPort = $Matches[1]
    $key = $Matches[2]
} else {
    Write-Error "Could not parse server response: $connectLine"
    exit 1
}

$env:MOSH_KEY = $key
$env:MOSH_PREDICTION_DISPLAY = $PredictMode
try {
    & $Client $ip $udpPort
    $exitCode = $LASTEXITCODE
} finally {
    Remove-Item Env:MOSH_KEY -ErrorAction SilentlyContinue
    Remove-Item Env:MOSH_PREDICTION_DISPLAY -ErrorAction SilentlyContinue
}
exit $exitCode

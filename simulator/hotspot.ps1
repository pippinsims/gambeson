# Turns Windows' Mobile Hotspot on (or off) for Gambeson: named, and with the
# password, from pixel_config.h (HOTSPOT_NAME, HOTSPOT_PASSWORD), on 2.4 GHz where
# Windows lets it choose (the ESP32 can't see 5 GHz). PlayOnComputer.bat runs this
# when you pick the hotspot. By hand:  powershell -ExecutionPolicy Bypass -File hotspot.ps1 on
# (or off). It uses the same part of Windows that Settings > Mobile hotspot uses.
#
# Windows' hotspot shares one of this computer's connections (WiFi or Ethernet), so it
# needs one. If WiFi is off, this turns it on and waits for it to connect.
# If another connection has the hotspot's addresses (phones join it but never get an
# address), it offers to fix that, with your permission: 'hotspot.ps1 repair' does the fix.
# Everything it says also goes in simulator\build\hotspot_log.txt.
param([string]$Action = 'on')
$ErrorActionPreference = 'Stop'

$log = Join-Path $PSScriptRoot 'build\hotspot_log.txt'
New-Item -ItemType Directory -Force -Path (Split-Path $log) | Out-Null
$start = "$(Get-Date)  hotspot.ps1 $Action  (Windows $([Environment]::OSVersion.Version))"
if ($Action -eq 'repair') { Add-Content $log $start } else { Set-Content $log $start }   # (repair: part of an 'on')
function Say([string]$text) {
    Write-Host $text
    Add-Content $log $text
}
function Note([string]$text) {           # for the log only
    Add-Content $log $text
}

$config = Get-Content -Raw (Join-Path $PSScriptRoot '..\pixel_game\pixel_config.h')
$name = [regex]::Match($config, '#define HOTSPOT_NAME\s+"([^"]*)"').Groups[1].Value
$password = [regex]::Match($config, '#define HOTSPOT_PASSWORD\s+"([^"]*)"').Groups[1].Value

# ---------- Reaching Windows' hotspot (WinRT) from PowerShell ----------
Add-Type -AssemblyName System.Runtime.WindowsRuntime
$asTaskOperation = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
    $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' } |
    Select-Object -First 1
$asTaskAction = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object {
    $_.Name -eq 'AsTask' -and $_.GetParameters().Count -eq 1 -and $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncAction' } |
    Select-Object -First 1
function Wait-Operation($operation, [Type]$resultType) {
    $task = $asTaskOperation.MakeGenericMethod($resultType).Invoke($null, @($operation))
    $task.Wait(-1) | Out-Null
    $task.Result
}
function Wait-Action($action) {
    $task = $asTaskAction.Invoke($null, @($action))
    $task.Wait(-1) | Out-Null
}

$NetworkInformation = [Windows.Networking.Connectivity.NetworkInformation,Windows.Networking.Connectivity,ContentType=WindowsRuntime]
$Tethering = [Windows.Networking.NetworkOperators.NetworkOperatorTetheringManager,Windows.Networking.NetworkOperators,ContentType=WindowsRuntime]
$TetheringResult = [Windows.Networking.NetworkOperators.NetworkOperatorTetheringOperationResult,Windows.Networking.NetworkOperators,ContentType=WindowsRuntime]

# Turns WiFi on if it's off (like its switch in Windows' quick settings). Not being able to
# is only worth a note: the steps after it say what's really wrong.
function Enable-WiFi {
    try {
        $Radio = [Windows.Devices.Radios.Radio,Windows.System.Devices,ContentType=WindowsRuntime]
        $AccessStatus = [Windows.Devices.Radios.RadioAccessStatus,Windows.System.Devices,ContentType=WindowsRuntime]
        $RadioState = [Windows.Devices.Radios.RadioState,Windows.System.Devices,ContentType=WindowsRuntime]
        Wait-Operation ($Radio::RequestAccessAsync()) $AccessStatus | Out-Null
        $radios = Wait-Operation ($Radio::GetRadiosAsync()) ([System.Collections.Generic.IReadOnlyList[Windows.Devices.Radios.Radio]])
        foreach ($radio in $radios) {
            if ("$($radio.Kind)" -ne 'WiFi' -or "$($radio.State)" -eq 'On') { continue }
            Say 'WiFi was off: turning it on.'
            Wait-Operation ($radio.SetStateAsync($RadioState::On)) $AccessStatus | Out-Null
        }
    } catch {
        Say "(Couldn't check whether WiFi is on: $(Describe $_))"
    }
}

# The hotspot for a connection Windows lets this computer share, or $null. The internet
# connection first; then any other connected one (a VPN or a virtual adapter, like WSL's,
# can be the "internet" one without being shareable).
function Find-Tethering {
    $connections = @($NetworkInformation::GetInternetConnectionProfile()) + @($NetworkInformation::GetConnectionProfiles())
    foreach ($connection in $connections) {
        if (-not $connection -or "$($connection.GetNetworkConnectivityLevel())" -eq 'None') { continue }
        try {
            if ("$($Tethering::GetTetheringCapabilityFromConnectionProfile($connection))" -eq 'Enabled') {
                return @{ Manager = $Tethering::CreateFromConnectionProfile($connection); Shares = $connection.ProfileName }
            }
        } catch { }
    }
    return $null
}

# What went wrong, in Windows' own words, from the innermost error
function Describe($errorRecord) {
    $e = $errorRecord.Exception
    while ($e.InnerException) { $e = $e.InnerException }
    return "$($e.Message.Trim()) [$($e.GetType().Name), 0x$('{0:X8}' -f $e.HResult)]"
}

# ---------- The hotspot's addresses ----------
# Windows gives the hotspot 192.168.137.1 and hands the addresses after it to phones that
# join. The hotspot is a "Wi-Fi Direct Virtual Adapter" connection, up while it's on.
function Get-HotspotIndexes {
    @(Get-NetAdapter -IncludeHidden -ErrorAction Stop |
        Where-Object { $_.InterfaceDescription -like '*Wi-Fi Direct Virtual Adapter*' -and "$($_.Status)" -eq 'Up' } |
        ForEach-Object { $_.ifIndex })
}

# Other connections holding the hotspot's addresses (192.168.137.x). Then phones join the
# hotspot but never get an address. It's usually left over from Internet Connection Sharing
# turned on by hand (a connection's Properties > Sharing), or an address typed in.
function Find-AddressTakers {
    $hotspot = @(Get-HotspotIndexes)
    if ($hotspot.Count -eq 0) { return }    # (can't tell which connection is the hotspot)
    Get-NetIPAddress -AddressFamily IPv4 -ErrorAction Stop |
        Where-Object { $_.IPAddress -like '192.168.137.*' -and $hotspot -notcontains $_.InterfaceIndex }
}

function Test-HotspotAddress {
    $hotspot = @(Get-HotspotIndexes)
    @(Get-NetIPAddress -AddressFamily IPv4 -ErrorAction Stop |
        Where-Object { $_.IPAddress -eq '192.168.137.1' -and $hotspot -contains $_.InterfaceIndex }).Count -gt 0
}

# The connections Internet Connection Sharing is set up on, each as @{ Name; Config }
function Get-Sharing {
    $share = New-Object -ComObject HNetCfg.HNetShare
    foreach ($connection in @($share.EnumEveryConnection)) {
        $config = $share.INetSharingConfigurationForINetConnection.Invoke($connection)
        if ($config.SharingEnabled) { @{ Name = $share.NetConnectionProps.Invoke($connection).Name; Config = $config } }
    }
}

# The fix (needs administrator rights; the hotspot is off meanwhile): turns off Internet
# Connection Sharing set up by hand, and takes every 192.168.137.x address off whatever
# has it, which then gets its address automatically again. Turned back on, the hotspot
# is set up fresh by Windows, and gets 192.168.137.1 itself.
function Repair-Addresses {
    try {
        foreach ($shared in @(Get-Sharing)) {
            Say "Turning off Internet Connection Sharing on `"$($shared.Name)`"."
            $shared.Config.DisableSharing()
        }
    } catch {
        Say "(Couldn't check Internet Connection Sharing: $(Describe $_))"
    }
    foreach ($address in @(Get-NetIPAddress -AddressFamily IPv4 -ErrorAction Stop | Where-Object { $_.IPAddress -like '192.168.137.*' })) {
        Say "Taking $($address.IPAddress) off `"$($address.InterfaceAlias)`": it gets its address automatically again."
        Remove-NetIPAddress -InterfaceIndex $address.InterfaceIndex -IPAddress $address.IPAddress -Confirm:$false
        Set-NetIPInterface -InterfaceIndex $address.InterfaceIndex -AddressFamily IPv4 -Dhcp Enabled
    }
}

# Runs the fix with administrator rights: Windows asks you first. True if it worked.
function Invoke-Repair {
    $me = [Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()
    if ($me.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
        Repair-Addresses
        return $true
    }
    try {
        $fixer = Start-Process powershell -Verb RunAs -Wait -PassThru `
            -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$PSCommandPath`"", 'repair'
        return $fixer.ExitCode -eq 0
    } catch {
        Say "(Windows didn't run the fix: $(Describe $_))"
        return $false
    }
}

function Say-FixByHand {
    Say 'To fix it by hand: press Windows+R and run ncpa.cpl. For each connection there, open'
    Say 'Properties > Sharing and untick "Allow other network users to connect". Then, for each connection'
    Say 'named above: Properties > Internet Protocol Version 4 > Obtain an IP address automatically.'
    Say 'Then run PlayOnComputer again and pick H.'
}

# For working out what's wrong next time: what the hotspot depends on, in the log
function Write-Details {
    try {
        foreach ($address in @(Get-NetIPAddress -AddressFamily IPv4 -ErrorAction Stop)) {
            Note "  address $($address.IPAddress) on $($address.InterfaceAlias)"
        }
        Note "  the hotspot's connection numbers: $(@(Get-HotspotIndexes) -join ', ')"
    } catch {
        Note "  (couldn't list this computer's addresses: $(Describe $_))"
    }
    try {
        foreach ($shared in @(Get-Sharing)) {
            Note "  Internet Connection Sharing on `"$($shared.Name)`", as $(('the one shared', 'the one sharing it')[$shared.Config.SharingConnectionType])"
        }
    } catch { }
    foreach ($service in 'SharedAccess', 'icssvc') {
        try {
            $found = Get-Service $service -ErrorAction Stop
            Note "  service $service ($($found.DisplayName)): $($found.Status), starts $($found.StartType)"
        } catch {
            Note "  service ${service}: not found"
        }
    }
    foreach ($kind in 'FirewallProduct', 'AntiVirusProduct') {   # (another firewall can block phones)
        try {
            foreach ($product in @(Get-CimInstance -Namespace root/SecurityCenter2 -ClassName $kind -ErrorAction Stop)) {
                Note "  $kind`: $($product.displayName)"
            }
        } catch { }
    }
    try {                                    # (whether Windows' firewall lets phones reach the game)
        foreach ($rule in @(Get-NetFirewallApplicationFilter -ErrorAction Stop | Where-Object { $_.Program -like '*Gambeson*' } | Get-NetFirewallRule)) {
            Note "  firewall rule `"$($rule.DisplayName)`": $($rule.Direction) $($rule.Action), on $($rule.Profile) networks, enabled $($rule.Enabled)"
        }
        foreach ($network in @(Get-NetConnectionProfile -ErrorAction Stop)) {
            Note "  network `"$($network.Name)`" on $($network.InterfaceAlias): $($network.NetworkCategory)"
        }
    } catch { }
}

# Starts the hotspot, if it isn't on already (waiting out a moment of turning off)
function Start-Tethering($tether) {
    for ($i = 0; $i -lt 10 -and "$($tether.TetheringOperationalState)" -eq 'InTransition'; $i++) { Start-Sleep -Milliseconds 500 }
    if ("$($tether.TetheringOperationalState)" -eq 'On') { return }
    $result = Wait-Operation ($tether.StartTetheringAsync()) $TetheringResult
    $status = "$($result.Status)"
    if ($status -ne 'Success') {
        $why = if ($meanings.ContainsKey($status)) { $meanings[$status] } else { "Windows said $status" }
        throw "$why $($result.AdditionalErrorMessage)".Trim()
    }
}

# What Windows' answers mean (the rest are shown as they are)
$meanings = @{
    'WiFiDeviceOff'              = "this computer's WiFi is off"
    'OperationInProgress'        = 'Windows was already turning the hotspot on or off: try again in a moment'
    'EntitlementCheckFailure'    = 'Windows (or whoever manages this computer) does not allow sharing this connection'
    'EntitlementCheckTimeout'    = 'Windows could not check whether this connection may be shared'
    'NetworkLimitedConnectivity' = "the connection it would share isn't working right now"
    'ServiceUnavailable'         = "Windows' hotspot service isn't running"
}

# ---------- Repair (run by 'on', with administrator rights) ----------
if ($Action -eq 'repair') {
    try {
        Repair-Addresses
        exit 0
    } catch {
        Say "Couldn't fix it: $(Describe $_)"
        Start-Sleep -Seconds 5                 # (time to read it: this window closes by itself)
        exit 1
    }
}

# ---------- Off ----------
if ($Action -eq 'off') {
    try {
        $found = Find-Tethering
        if ($found -and "$($found.Manager.TetheringOperationalState)" -eq 'On') {
            Wait-Operation ($found.Manager.StopTetheringAsync()) $TetheringResult | Out-Null
        }
        Say 'The hotspot is off.'
        exit 0
    } catch {
        Say "Couldn't turn the hotspot off: $(Describe $_). Settings > Network & internet > Mobile hotspot turns it off."
        exit 1
    }
}

# ---------- On ----------
try {
    Enable-WiFi
    $found = Find-Tethering
    for ($second = 0; -not $found -and $second -lt 15; $second++) {   # (WiFi just turned on: give it time to connect)
        if ($second -eq 0) { Say 'Waiting for this computer to connect to a network, for the hotspot to share...' }
        Start-Sleep -Seconds 1
        $found = Find-Tethering
    }
    if (-not $found) {
        throw "this computer isn't connected to a network Windows can share (WiFi or Ethernet), and Windows' hotspot needs one"
    }
    Say "Sharing: $($found.Shares)"
    $tether = $found.Manager
    $settings = $tether.GetCurrentAccessPointConfiguration()
    $settings.Ssid = $name
    $settings.Passphrase = $password
    try {                                    # (older Windows can't choose a band; then it picks)
        if ($settings.IsBandSupported('TwoPointFourGigahertz')) { $settings.Band = 'TwoPointFourGigahertz' }
    } catch { }
    Wait-Action ($tether.ConfigureAccessPointAsync($settings))
    Start-Tethering $tether
    Say "The hotspot is on: `"$name`", password $password."
    Start-Sleep -Seconds 3                   # (Windows takes a moment to give the hotspot its address)
    $takers = @(Find-AddressTakers)
    if ($takers.Count -gt 0) {
        $names = ($takers | ForEach-Object { "`"$($_.InterfaceAlias)`" ($($_.IPAddress))" } | Select-Object -Unique) -join ', '
        Say "Problem: $names has the hotspot's address, so phones can join the hotspot but never get an address."
        Say "(It's usually left over from Windows' Internet Connection Sharing, turned on by hand some time.)"
        Say 'The fix gives the address back to the hotspot: those connections get theirs automatically again,'
        Say "and that old Internet Connection Sharing is turned off. Your WiFi isn't changed."
        if ((Read-Host 'Fix it now? Windows will ask for permission first. (Y/N)') -match '^[Yy]') {
            Wait-Operation ($tether.StopTetheringAsync()) $TetheringResult | Out-Null
            $fixed = Invoke-Repair
            Start-Tethering $tether
            Start-Sleep -Seconds 3
            $takers = @(Find-AddressTakers)
            if ($fixed -and $takers.Count -eq 0 -and (Test-HotspotAddress)) { Say 'Fixed: the hotspot has its address back.' }
            else { Say "That didn't fix it."; Say-FixByHand }
        } else {
            Say-FixByHand
        }
    } elseif (@(Get-HotspotIndexes).Count -gt 0 -and -not (Test-HotspotAddress)) {
        Say "Warning: Windows didn't give the hotspot its address (192.168.137.1), so phones that join it can't get one."
    }
    Write-Details
    exit 0
} catch {
    $why = if ($_.Exception -is [System.Management.Automation.RuntimeException] -and -not $_.Exception.InnerException) { $_.Exception.Message } else { Describe $_ }
    Say "Couldn't turn the hotspot on by itself: $why."
    Say "By hand: Settings > Network & internet > Mobile hotspot. Name it `"$name`", set the password"
    Say "to $password and the band to 2.4 GHz (or Any), and turn it on. The game runs either way."
    Say "(What happened is saved in $log)"
    exit 1
}

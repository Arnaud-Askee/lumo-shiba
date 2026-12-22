# Installe l'appli Vulc sur un téléphone Android branché en USB et règle ses
# autorisations. À placer avec adb.exe et vulc.apk dans le même dossier.
# -Verifier : contrôle seulement, sans rien installer ni changer.
param([switch]$Verifier)

$App      = 'fr.vulc.app'
$Listener = "$App/$App.VulcListener"
$Here     = Split-Path -Parent $MyInvocation.MyCommand.Path
$Apk      = Join-Path $Here 'vulc.apk'
$Adb      = Join-Path $Here 'adb.exe'
if (-not (Test-Path $Adb)) { $Adb = Join-Path $env:LOCALAPPDATA 'Android\Sdk\platform-tools\adb.exe' }

function Write-Step($t) { Write-Host "`n$t" -ForegroundColor Cyan }
function Stop-Here($t) { Write-Host "`n$t" -ForegroundColor Yellow; exit 1 }
function Invoke-Phone { (& $Adb -s $script:Phone @args 2>$null | Out-String).Trim() }

if (-not (Test-Path $Adb)) { Stop-Here "Il manque adb.exe à côté de ce script." }
if (-not $Verifier -and -not (Test-Path $Apk)) { Stop-Here "Il manque vulc.apk à côté de ce script." }

# --- Trouver le téléphone ---
Write-Step 'Je cherche le téléphone…'
$ErrorActionPreference = 'SilentlyContinue'
& $Adb start-server 2>$null | Out-Null
$Phone = $null
$told  = ''
for ($i = 0; $i -lt 90 -and -not $Phone; $i++) {
    $rows  = @(& $Adb devices 2>$null | Select-Object -Skip 1 | Where-Object { $_ -match '\S' })
    $ready = @($rows | Where-Object { $_ -match '\sdevice$' })
    if ($ready.Count -gt 1) { Stop-Here 'Plusieurs téléphones sont branchés : garde seulement le bon, puis relance.' }
    if ($ready.Count -eq 1) { $Phone = ($ready[0] -split '\s+')[0]; break }
    $msg = 'Rien trouvé pour l''instant. Vérifie le câble et le « débogage USB » (voir LISEZ-MOI). J''attends…'
    if ($rows -match 'unauthorized') { $msg = 'Regarde le téléphone et accepte « Autoriser le débogage USB ? ». J''attends…' }
    if ($msg -ne $told) { Write-Host $msg; $told = $msg }
    Start-Sleep 2
}
if (-not $Phone) { Stop-Here 'Pas de téléphone au bout de 3 minutes. Relance quand il est prêt.' }

function Assert-Plugged {
    if ((Invoke-Phone get-state) -ne 'device') { Stop-Here 'Le téléphone s''est débranché. Rebranche-le et relance : rien n''est perdu.' }
}
Assert-Plugged
$sdk = [int](Invoke-Phone shell getprop ro.build.version.sdk)
Write-Host ("Trouvé : {0} {1}, Android {2}" -f (Invoke-Phone shell getprop ro.product.manufacturer),
    (Invoke-Phone shell getprop ro.product.model), (Invoke-Phone shell getprop ro.build.version.release))

if (-not $Verifier) {
    # --- Installer ---
    Write-Step "J'installe l'appli… (regarde le téléphone, il peut demander une confirmation)"
    $out = (& $Adb -s $Phone install -r $Apk 2>&1 | Out-String)
    if ($out -notmatch 'Success') {
        Write-Host $out
        Assert-Plugged
        if ($out -match 'UPDATE_INCOMPATIBLE') { Stop-Here 'Une autre version de Vulc est déjà installée : désinstalle-la, puis relance.' }
        if ($out -match 'USER_RESTRICTED|VERIFICATION') { Stop-Here 'Le téléphone a refusé. Sur Samsung : coupe le « blocage automatique » (Sécurité et confidentialité), puis relance.' }
        Stop-Here "L'installation a échoué (message ci-dessus)."
    }

    # --- Autorisations ---
    Write-Step 'Je règle les autorisations…'
    $perms = @('READ_CALENDAR', 'ACCESS_COARSE_LOCATION')
    if ($sdk -ge 31) { $perms += 'BLUETOOTH_SCAN', 'BLUETOOTH_CONNECT' } else { $perms += 'ACCESS_FINE_LOCATION' }
    if ($sdk -ge 33) { $perms += 'POST_NOTIFICATIONS' }
    foreach ($p in $perms) { Invoke-Phone shell pm grant $App "android.permission.$p" | Out-Null }
    Invoke-Phone shell appops set $App ACCESS_RESTRICTED_SETTINGS allow | Out-Null
    Invoke-Phone shell cmd notification allow_listener $Listener | Out-Null
    Invoke-Phone shell cmd deviceidle whitelist "+$App" | Out-Null
}

# --- Contrôle : on relit le téléphone, on ne suppose rien ---
Write-Step 'Contrôle :'
$pkg   = Invoke-Phone shell dumpsys package $App
$bad   = 0
Assert-Plugged
function Show-Check($name, $ok) {
    if ($ok) { Write-Host "  [OK]  $name" -ForegroundColor Green }
    else     { Write-Host "  [NON] $name" -ForegroundColor Red; $script:bad++ }
}
$ver = if ($pkg -match 'versionName=(\S+)') { $Matches[1] } else { '' }
Show-Check "Appli installée $ver" ($ver -ne '')
if ($sdk -ge 31) { Show-Check 'Bluetooth' ($pkg -match 'BLUETOOTH_CONNECT: granted=true' -and $pkg -match 'BLUETOOTH_SCAN: granted=true') }
Show-Check 'Agenda' ($pkg -match 'READ_CALENDAR: granted=true')
Show-Check 'Position approximative (météo)' ($pkg -match 'ACCESS_COARSE_LOCATION: granted=true')
Show-Check 'Mails et musique (accès aux notifications)' ((Invoke-Phone shell settings get secure enabled_notification_listeners) -match [regex]::Escape($App))
Show-Check 'Toujours actif (batterie)' ((Invoke-Phone shell cmd deviceidle whitelist) -match [regex]::Escape($App))

Assert-Plugged
if ($bad) { Stop-Here "$bad point(s) à régler à la main dans l'appli, au premier lancement." }
if (-not $Verifier) { Invoke-Phone shell monkey -p $App -c android.intent.category.LAUNCHER 1 | Out-Null }
Write-Host "`nTout est prêt. Pense à désactiver le débogage USB, et à remettre le blocage automatique." -ForegroundColor Green

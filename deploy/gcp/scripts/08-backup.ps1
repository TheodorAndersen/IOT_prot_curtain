param(
    [string]$OutputDir = "",
    [switch]$Extract,
    [switch]$KeepRemote,
    [switch]$AllowTracked
)

. (Join-Path $PSScriptRoot "_load-env.ps1")

Assert-Gcloud
$cfg = Import-DeployEnv
Assert-EnvKeys -EnvMap $cfg -Keys @(
    "GCP_PROJECT",
    "GCP_ZONE",
    "GCP_VM_NAME",
    "DEPLOY_APP_DIR"
)

$project = $cfg["GCP_PROJECT"]
$zone = $cfg["GCP_ZONE"]
$vmName = $cfg["GCP_VM_NAME"]
$appDir = $cfg["DEPLOY_APP_DIR"]
$repoRoot = Get-RepoRoot

if ([string]::IsNullOrWhiteSpace($OutputDir)) {
    $OutputDir = Join-Path $repoRoot "backups"
}

$repoRootFull = ([System.IO.Path]::GetFullPath($repoRoot)).TrimEnd('\', '/') + [System.IO.Path]::DirectorySeparatorChar
$outFull = ([System.IO.Path]::GetFullPath($OutputDir)).TrimEnd('\', '/') + [System.IO.Path]::DirectorySeparatorChar
if (-not $AllowTracked -and $outFull.StartsWith($repoRootFull, [System.StringComparison]::OrdinalIgnoreCase)) {
    if (Get-Command git -ErrorAction SilentlyContinue) {
        $probePath = Join-Path ([System.IO.Path]::GetFullPath($OutputDir)) "curtain-backup.tar.gz"
        $prevPref = $ErrorActionPreference
        $ErrorActionPreference = "Continue"
        try {
            & git -C $repoRoot check-ignore -q --no-index $probePath *> $null
            $ignoredCode = $LASTEXITCODE
        } finally {
            $ErrorActionPreference = $prevPref
        }
        if ($ignoredCode -ne 0) {
            throw "OutputDir '$OutputDir' is inside the repository ($repoRoot) and is NOT gitignored. Use the default 'backups/' folder, add it to .gitignore, or pass -AllowTracked."
        }
    }
}

New-Item -ItemType Directory -Path $OutputDir -Force | Out-Null

$ts = Get-Date -Format "yyyyMMdd-HHmmss"
$archiveName = "curtain-backup-$ts.tar.gz"
$remoteArchive = "/tmp/$archiveName"
$localArchive = Join-Path $OutputDir $archiveName

# Escape single quotes for safe assignment in bash
$appDirEsc = $appDir -replace "'", "'\''"

$remoteHeader = @"
set -euo pipefail
APP_DIR='$appDirEsc'
TS='$ts'
"@

$remoteBody = @'
if [[ ! -d "$APP_DIR" ]]; then
  echo "ERROR: App directory not found at $APP_DIR" >&2
  exit 1
fi

STAGE="/tmp/curtain-backup-$TS"
ARCHIVE="/tmp/curtain-backup-$TS.tar.gz"
rm -rf "$STAGE" "$ARCHIVE"
mkdir -p "$STAGE/db/csv" "$STAGE/logs" "$STAGE/meta"

cd "$APP_DIR"
DC="sudo docker compose -f docker-compose.yml -f deploy/gcp/docker-compose.prod.yml --profile usb-debug"

echo "Recording container status and PostgreSQL row counts..."
$DC ps -a > "$STAGE/meta/docker-compose-ps.txt" 2>&1 || true

$DC exec -T postgres sh -c 'PGPASSWORD="$POSTGRES_PASSWORD" pg_dump -U "$POSTGRES_USER" "$POSTGRES_DB"' > "$STAGE/db/curtain.sql"
if [[ ! -s "$STAGE/db/curtain.sql" ]]; then
  echo "ERROR: pg_dump produced an empty SQL file." >&2
  exit 1
fi

for tbl in devices device_settings device_commands device_events downlink_transmissions light_telemetry; do
  $DC exec -T -e TBL="$tbl" postgres sh -c 'PGPASSWORD="$POSTGRES_PASSWORD" psql -U "$POSTGRES_USER" -d "$POSTGRES_DB" -c "COPY $TBL TO STDOUT WITH CSV HEADER"' > "$STAGE/db/csv/${tbl}.csv"
done

$DC exec -T postgres sh -c 'PGPASSWORD="$POSTGRES_PASSWORD" psql -U "$POSTGRES_USER" -d "$POSTGRES_DB" -At' <<'SQL' > "$STAGE/meta/row-counts.txt"
SELECT table_name || ': ' || cnt FROM (
  SELECT 'users' AS table_name, COUNT(*) AS cnt FROM users
  UNION ALL SELECT 'auth_tokens', COUNT(*) FROM auth_tokens
  UNION ALL SELECT 'devices', COUNT(*) FROM devices
  UNION ALL SELECT 'device_settings', COUNT(*) FROM device_settings
  UNION ALL SELECT 'device_commands', COUNT(*) FROM device_commands
  UNION ALL SELECT 'device_events', COUNT(*) FROM device_events
  UNION ALL SELECT 'light_telemetry', COUNT(*) FROM light_telemetry
  UNION ALL SELECT 'downlink_transmissions', COUNT(*) FROM downlink_transmissions
) t ORDER BY table_name;
SQL
cat "$STAGE/meta/row-counts.txt"

echo "Collecting container and VM host logs..."
for svc in backend nginx postgres certbot mosquitto; do
  $DC logs --timestamps --no-color "$svc" > "$STAGE/logs/${svc}.log" 2>&1 || true
done

if [[ -f /var/log/curtain-bootstrap.log ]]; then
  sudo cp /var/log/curtain-bootstrap.log "$STAGE/logs/curtain-bootstrap.log"
fi
sudo journalctl -u curtain-backend.service --no-pager > "$STAGE/logs/systemd-curtain-backend.log" 2>&1 || true
$DC exec -T backend cat /data/link_state.json > "$STAGE/meta/link_state.json" 2>/dev/null || rm -f "$STAGE/meta/link_state.json"

tar -czf "$ARCHIVE" -C /tmp "curtain-backup-$TS"
sudo chown "$(id -un):$(id -gn)" "$ARCHIVE"
rm -rf "$STAGE"
ls -lh "$ARCHIVE"
'@

Write-Host "==> [1/3] Creating database & log backup on VM '$vmName' ($project / $zone)..."
[void](Invoke-GcloudSshScript -VmName $vmName -Project $project -Zone $zone -Script ($remoteHeader + "`n" + $remoteBody))

Write-Host "`n==> [2/3] Downloading backup archive to '$localArchive'..."
[void](Invoke-Gcloud -Arguments @(
    "compute", "scp", "${vmName}:$remoteArchive", $localArchive,
    "--project=$project", "--zone=$zone"
))

if (-not (Test-Path -LiteralPath $localArchive)) {
    throw "Download finished but archive was not found at '$localArchive'."
}
$item = Get-Item -LiteralPath $localArchive
if ($item.Length -le 0) {
    throw "Downloaded archive '$localArchive' is empty."
}

$tarCmd = Get-Command tar -ErrorAction SilentlyContinue
if ($tarCmd) {
    Write-Host "`n--- Archive Contents ---"
    & tar -tzf $localArchive | Out-Host
    if ($Extract) {
        $extractDir = Join-Path $OutputDir "curtain-backup-$ts"
        New-Item -ItemType Directory -Path $extractDir -Force | Out-Null
        & tar -xzf $localArchive -C $OutputDir
        Write-Host "Extracted backup to '$extractDir'" -ForegroundColor Cyan
    }
}

Write-Host "`n==> [3/3] Cleaning up temporary remote archive..."
if (-not $KeepRemote) {
    [void](Invoke-GcloudSshScript -VmName $vmName -Project $project -Zone $zone -Script "rm -f '$remoteArchive'")
    Write-Host "Removed remote temp archive '$remoteArchive'."
} else {
    Write-Host "Kept remote archive '$remoteArchive' (-KeepRemote specified)."
}

$sizeDisplay = if ($item.Length -ge 1MB) {
    "{0:N2} MB" -f ($item.Length / 1MB)
} else {
    "{0:N1} KB" -f ($item.Length / 1KB)
}

Write-Host ""
Write-Host "Backup complete (no GCP resources were modified or torn down)." -ForegroundColor Green
Write-Host "  Archive : $localArchive ($sizeDisplay)"
Write-Host "  Verify  : inspect CSVs/logs above before tearing down"
Write-Host "  Teardown: .\deploy\gcp\scripts\99-teardown.ps1 [-ConfirmTeardown]"

#!/usr/bin/env bash
set -euo pipefail

# Nightly backup script for Smart Home Energy Monitoring stack.
# Add to crontab: 0 2 * * * /path/to/repo/scripts/backup.sh >> /var/log/energy-backup.log 2>&1

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(dirname "$SCRIPT_DIR")"
cd "$PROJECT_ROOT"

if [ -f .env ]; then
  # shellcheck disable=SC1091
  source .env
fi

BACKUP_BASE="${BACKUP_ROOT:-./backups}"
STAMP="$(date +%F_%H-%M-%S)"
DEST="$BACKUP_BASE/$STAMP"
mkdir -p "$DEST/influxdb"

echo "[$STAMP] Starting InfluxDB v2 hot backup..."
docker exec energy-influxdb influx backup /tmp/influx_bak --token "${INFLUXDB_TOKEN}"
docker cp energy-influxdb:/tmp/influx_bak/. "$DEST/influxdb/"
docker exec energy-influxdb rm -rf /tmp/influx_bak

echo "[$STAMP] Archiving Mosquitto, Telegraf, Grafana, and Home Assistant configs/data..."
tar -czf "$DEST/configs_and_state.tar.gz" \
  docker/mosquitto/config \
  docker/telegraf \
  docker/grafana/provisioning \
  docker/grafana/data \
  homeassistant/configuration.yaml \
  homeassistant/automations.yaml

# Prune backups older than 14 days
find "$BACKUP_BASE" -maxdepth 1 -mindepth 1 -type d -mtime +14 -exec rm -rf {} +
echo "[$STAMP] Backup complete: $DEST"

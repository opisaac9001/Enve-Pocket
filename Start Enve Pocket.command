#!/bin/zsh
set -eu
cd -- "${0:A:h}"
export PATH="/opt/homebrew/bin:/usr/local/bin:$PATH"
url=http://127.0.0.1:4317
if curl -fsS "$url/" 2>/dev/null | grep -q '<title>Enve Pocket'; then
  open "$url"
  exit 0
fi
if [[ ! -d node_modules ]]; then
  npm ci
fi
node server.js &
server=$!
trap 'kill "$server" 2>/dev/null || true' EXIT
for attempt in {1..60}; do
  if curl -fsS "$url/" 2>/dev/null | grep -q '<title>Enve Pocket'; then
    open "$url"
    break
  fi
  sleep 0.2
done
wait "$server"

# Sourced by every script (". scripts/lib.sh"): repo root, project identity, helpers. FRAMEWORK FILE (synced).
set -eu
cd "$(dirname "$0")/.."
ROOT=$PWD
. ./project.conf
APP_VERSION=$(cat VERSION)
# gh always talks to github.com as the project's account: the machine may also carry an enterprise login (default host) and a
# stale GITHUB_TOKEN export, neither of which belongs to these repos.
gh() { env -u GITHUB_TOKEN GH_HOST=github.com gh "$@"; }
# Proxy for docker builds: containers cannot resolve the proxy host name, so it is passed by IP (empty when there is none).
proxy_url() {
  ip=$(getent hosts wsl-proxy 2>/dev/null | awk '{print $1}')
  [ -n "$ip" ] && echo "http://$ip:3129" || echo "${HTTPS_PROXY:-${https_proxy:-}}"
}
U="$(id -u):$(id -g)"

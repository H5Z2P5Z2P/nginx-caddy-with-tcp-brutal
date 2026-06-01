#!/usr/bin/env bash
set -euo pipefail

if [[ $# -ne 1 ]]; then
    echo "Usage: $0 <ssh-target>" >&2
    echo "Example: $0 root@HOST" >&2
    exit 2
fi

target=$1
script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
workspace=${WORKSPACE:-$(cd -- "$script_dir/../../../.." && pwd)}
project_dir="$workspace/tcp-brutal-web-modules"

remote_info=$(ssh -o StrictHostKeyChecking=accept-new -o ConnectTimeout=10 "$target" 'set -e; arch=$(uname -m); . /etc/os-release; nginx_v=$(nginx -V 2>&1); printf "ARCH=%s\nID=%s\nVERSION_ID=%s\n" "$arch" "$ID" "$VERSION_ID"; printf "%s\n" "$nginx_v" | sed -n "s/^nginx version: nginx\///p" | awk "{print \"NGINX_VERSION=\" \$1}"')

arch=$(printf '%s\n' "$remote_info" | sed -n 's/^ARCH=//p')
os_id=$(printf '%s\n' "$remote_info" | sed -n 's/^ID=//p')
version_id=$(printf '%s\n' "$remote_info" | sed -n 's/^VERSION_ID=//p')
nginx_version=$(printf '%s\n' "$remote_info" | sed -n 's/^NGINX_VERSION=//p')

case "$arch" in
    x86_64|amd64) ;;
    *) echo "unsupported remote arch: $arch" >&2; exit 1 ;;
esac

case "$os_id" in
    debian|ubuntu) ;;
    *) echo "unsupported remote OS: $os_id" >&2; exit 1 ;;
esac

if [[ -z "$nginx_version" ]]; then
    echo "failed to parse remote nginx version" >&2
    exit 1
fi

"$project_dir/scripts/build-nginx-module-docker.sh" "$nginx_version" "$os_id" "$version_id"

safe_tag=${version_id//./}
dist_dir="$project_dir/dist/nginx-${os_id}${safe_tag}-x86_64-${nginx_version}"

printf 'remote=%s\n' "$target"
printf 'os=%s %s\n' "$os_id" "$version_id"
printf 'arch=%s\n' "$arch"
printf 'nginx_version=%s\n' "$nginx_version"
printf 'http_module=%s/ngx_http_tcp_brutal_module.so\n' "$dist_dir"
printf 'stream_module=%s/ngx_stream_tcp_brutal_module.so\n' "$dist_dir"

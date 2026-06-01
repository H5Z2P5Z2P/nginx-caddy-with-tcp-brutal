#!/usr/bin/env bash
set -euo pipefail

if [[ $# -lt 2 || $# -gt 3 ]]; then
    cat >&2 <<'USAGE'
Usage: scripts/build-nginx-module-docker.sh <nginx-version> <debian|ubuntu> [image-tag]

Examples:
  scripts/build-nginx-module-docker.sh 1.22.1 debian 12
  scripts/build-nginx-module-docker.sh 1.24.0 ubuntu 22.04

The build runs locally in Docker and writes modules to:
  dist/nginx-<image>-x86_64-<nginx-version>/
USAGE
    exit 2
fi

nginx_version=$1
image_name=$2
image_tag=${3:-}

case "$image_name" in
    debian)
        image_tag=${image_tag:-12}
        packages=(ca-certificates curl build-essential libpcre3-dev zlib1g-dev)
        ;;
    ubuntu)
        image_tag=${image_tag:-22.04}
        packages=(ca-certificates curl build-essential libpcre3-dev zlib1g-dev)
        ;;
    *)
        echo "unsupported image: $image_name" >&2
        exit 2
        ;;
esac

script_dir=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
project_dir=$(cd -- "$script_dir/.." && pwd)
safe_tag=${image_tag//./}
dist_dir="$project_dir/dist/nginx-${image_name}${safe_tag}-x86_64-${nginx_version}"

mkdir -p "$dist_dir"

docker run --rm \
    -v "$project_dir:/work" \
    -w /tmp \
    "${image_name}:${image_tag}" \
    bash -lc "set -euo pipefail; \
        apt-get update >/dev/null; \
        DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends ${packages[*]} >/dev/null; \
        curl -fsSL https://nginx.org/download/nginx-${nginx_version}.tar.gz -o nginx-${nginx_version}.tar.gz; \
        tar xf nginx-${nginx_version}.tar.gz; \
        cd nginx-${nginx_version}; \
        ./configure --with-compat --with-stream --add-dynamic-module=/work/nginx; \
        make modules; \
        cp objs/ngx_http_tcp_brutal_module.so /work/dist/nginx-${image_name}${safe_tag}-x86_64-${nginx_version}/; \
        cp objs/ngx_stream_tcp_brutal_module.so /work/dist/nginx-${image_name}${safe_tag}-x86_64-${nginx_version}/"

ls -l "$dist_dir"

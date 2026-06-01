#ifndef NGX_TCP_BRUTAL_COMMON_H
#define NGX_TCP_BRUTAL_COMMON_H

#include <ngx_config.h>
#include <ngx_core.h>

#if defined(__linux__)
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#endif

#define NGX_TCP_BRUTAL_DEFAULT_ALGORITHM "brutal"
#define NGX_TCP_BRUTAL_MAX_ALGORITHM_LEN 63
#define NGX_TCP_BRUTAL_PARAMS 23301
#define NGX_TCP_BRUTAL_UNSET_RATE ((uint64_t) -1)
#define NGX_TCP_BRUTAL_DEFAULT_CWND_GAIN 15
#define NGX_TCP_BRUTAL_MIN_CWND_GAIN 5
#define NGX_TCP_BRUTAL_MAX_CWND_GAIN 80

typedef struct __attribute__((packed)) {
    uint64_t  rate;
    uint32_t  cwnd_gain;
} ngx_tcp_brutal_params_t;


static ngx_inline ngx_int_t
ngx_tcp_brutal_mul_checked(uint64_t value, uint64_t multiplier,
    uint64_t *result)
{
    if (value != 0 && multiplier > UINT64_MAX / value) {
        return NGX_ERROR;
    }

    *result = value * multiplier;
    return NGX_OK;
}


static ngx_inline ngx_int_t
ngx_tcp_brutal_parse_rate(ngx_conf_t *cf, ngx_str_t *value, uint64_t *rate)
{
    u_char    *p, *suffix;
    size_t     i, suffix_len;
    uint64_t   number, scaled;

    p = value->data;
    number = 0;

    for (i = 0; i < value->len; i++) {
        if (p[i] < '0' || p[i] > '9') {
            break;
        }

        if (number > (UINT64_MAX - (uint64_t) (p[i] - '0')) / 10) {
            ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                               "tcp_brutal_rate is too large: \"%V\"", value);
            return NGX_ERROR;
        }

        number = number * 10 + (uint64_t) (p[i] - '0');
    }

    if (i == 0) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "tcp_brutal_rate must start with a number: \"%V\"",
                           value);
        return NGX_ERROR;
    }

    suffix = p + i;
    suffix_len = value->len - i;

    if (suffix_len == 0) {
        *rate = number;
        return NGX_OK;
    }

    if (suffix_len == 3
        && ngx_strncasecmp(suffix, (u_char *) "bps", 3) == 0)
    {
        *rate = number / 8;
        return NGX_OK;
    }

    if (suffix_len == 4
        && ngx_strncasecmp(suffix, (u_char *) "kbps", 4) == 0)
    {
        if (ngx_tcp_brutal_mul_checked(number, 1000, &scaled) != NGX_OK) {
            goto too_large;
        }

        *rate = scaled / 8;
        return NGX_OK;
    }

    if (suffix_len == 4
        && ngx_strncasecmp(suffix, (u_char *) "mbps", 4) == 0)
    {
        if (ngx_tcp_brutal_mul_checked(number, 1000 * 1000, &scaled)
            != NGX_OK)
        {
            goto too_large;
        }

        *rate = scaled / 8;
        return NGX_OK;
    }

    if (suffix_len == 4
        && ngx_strncasecmp(suffix, (u_char *) "gbps", 4) == 0)
    {
        if (ngx_tcp_brutal_mul_checked(number, 1000 * 1000 * 1000, &scaled)
            != NGX_OK)
        {
            goto too_large;
        }

        *rate = scaled / 8;
        return NGX_OK;
    }

    ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                       "tcp_brutal_rate has unsupported suffix: \"%V\"", value);
    return NGX_ERROR;

too_large:

    ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                       "tcp_brutal_rate is too large: \"%V\"", value);
    return NGX_ERROR;
}


static ngx_inline char *
ngx_tcp_brutal_set_rate_slot(ngx_conf_t *cf, ngx_command_t *cmd, void *conf)
{
    char      *p;
    ngx_str_t *value;
    uint64_t *rate;

    p = conf;
    rate = (uint64_t *) (p + cmd->offset);

    if (*rate != NGX_TCP_BRUTAL_UNSET_RATE) {
        return "is duplicate";
    }

    value = cf->args->elts;

    if (ngx_tcp_brutal_parse_rate(cf, &value[1], rate) != NGX_OK) {
        return NGX_CONF_ERROR;
    }

    if (*rate < 62500) {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "tcp_brutal_rate must be at least 500kbps");
        return NGX_CONF_ERROR;
    }

    return NGX_CONF_OK;
}


static ngx_inline char *
ngx_tcp_brutal_set_cwnd_gain_slot(ngx_conf_t *cf, ngx_command_t *cmd,
    void *conf)
{
    char       *p;
    ngx_int_t   gain;
    ngx_str_t  *value;
    ngx_uint_t *cwnd_gain;

    p = conf;
    cwnd_gain = (ngx_uint_t *) (p + cmd->offset);

    if (*cwnd_gain != NGX_CONF_UNSET_UINT) {
        return "is duplicate";
    }

    value = cf->args->elts;
    gain = ngx_atoi(value[1].data, value[1].len);

    if (gain == NGX_ERROR
        || gain < NGX_TCP_BRUTAL_MIN_CWND_GAIN
        || gain > NGX_TCP_BRUTAL_MAX_CWND_GAIN)
    {
        ngx_conf_log_error(NGX_LOG_EMERG, cf, 0,
                           "tcp_brutal_cwnd_gain must be an integer from %d to %d",
                           NGX_TCP_BRUTAL_MIN_CWND_GAIN,
                           NGX_TCP_BRUTAL_MAX_CWND_GAIN);
        return NGX_CONF_ERROR;
    }

    *cwnd_gain = (ngx_uint_t) gain;

    return NGX_CONF_OK;
}

static ngx_inline ngx_int_t
ngx_tcp_brutal_set_congestion(ngx_log_t *log, ngx_socket_t fd,
    ngx_str_t *algorithm, uint64_t rate, ngx_uint_t cwnd_gain)
{
#if defined(__linux__) && defined(TCP_CONGESTION)
    int                       type;
    u_char                    value[NGX_TCP_BRUTAL_MAX_ALGORITHM_LEN + 1];
    socklen_t                 type_len;
    ngx_tcp_brutal_params_t   params;

    if (fd == (ngx_socket_t) -1 || algorithm == NULL || algorithm->len == 0) {
        return NGX_DECLINED;
    }

    type = 0;
    type_len = sizeof(type);

    if (getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &type_len) == 0
        && type != SOCK_STREAM)
    {
        return NGX_DECLINED;
    }

    if (algorithm->len > NGX_TCP_BRUTAL_MAX_ALGORITHM_LEN) {
        ngx_log_error(NGX_LOG_ERR, log, 0,
                      "tcp_brutal: congestion algorithm name is too long: \"%V\"",
                      algorithm);
        return NGX_ERROR;
    }

    ngx_memcpy(value, algorithm->data, algorithm->len);
    value[algorithm->len] = '\0';

    if (setsockopt(fd, IPPROTO_TCP, TCP_CONGESTION, value,
                   (socklen_t) (algorithm->len + 1)) == -1)
    {
        ngx_log_error(NGX_LOG_ERR, log, ngx_socket_errno,
                      "tcp_brutal: setsockopt(TCP_CONGESTION, \"%V\") failed",
                      algorithm);
        return NGX_ERROR;
    }

    if (rate != 0 && rate != NGX_TCP_BRUTAL_UNSET_RATE) {
        params.rate = rate;
        params.cwnd_gain = (uint32_t) cwnd_gain;

        if (setsockopt(fd, IPPROTO_TCP, NGX_TCP_BRUTAL_PARAMS, &params,
                       (socklen_t) sizeof(params)) == -1)
        {
            ngx_log_error(NGX_LOG_ERR, log, ngx_socket_errno,
                          "tcp_brutal: setsockopt(TCP_BRUTAL_PARAMS, "
                          "rate:%uL, cwnd_gain:%ui) failed",
                          rate, cwnd_gain);
            return NGX_ERROR;
        }
    }

    return NGX_OK;
#else
    ngx_log_error(NGX_LOG_ERR, log, 0,
                  "tcp_brutal: TCP_CONGESTION is only supported on Linux");
    return NGX_ERROR;
#endif
}

#endif /* NGX_TCP_BRUTAL_COMMON_H */

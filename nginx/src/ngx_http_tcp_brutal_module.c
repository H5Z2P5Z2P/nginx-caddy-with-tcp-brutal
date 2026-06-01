#include <ngx_config.h>
#include <ngx_core.h>
#include <ngx_http.h>

#include "ngx_tcp_brutal_common.h"


typedef struct {
    ngx_flag_t  enable;
    ngx_flag_t  strict;
    ngx_str_t   algorithm;
    uint64_t    rate;
    ngx_uint_t  cwnd_gain;
} ngx_http_tcp_brutal_conf_t;


static ngx_int_t ngx_http_tcp_brutal_init(ngx_conf_t *cf);
static ngx_int_t ngx_http_tcp_brutal_handler(ngx_http_request_t *r);
static void *ngx_http_tcp_brutal_create_loc_conf(ngx_conf_t *cf);
static char *ngx_http_tcp_brutal_merge_loc_conf(ngx_conf_t *cf, void *parent,
    void *child);

extern ngx_module_t ngx_http_tcp_brutal_module;


static ngx_command_t  ngx_http_tcp_brutal_commands[] = {

    { ngx_string("tcp_brutal"),
      NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_FLAG,
      ngx_conf_set_flag_slot,
      NGX_HTTP_LOC_CONF_OFFSET,
      offsetof(ngx_http_tcp_brutal_conf_t, enable),
      NULL },

    { ngx_string("tcp_brutal_algorithm"),
      NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
      ngx_conf_set_str_slot,
      NGX_HTTP_LOC_CONF_OFFSET,
      offsetof(ngx_http_tcp_brutal_conf_t, algorithm),
      NULL },

    { ngx_string("tcp_brutal_strict"),
      NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_FLAG,
      ngx_conf_set_flag_slot,
      NGX_HTTP_LOC_CONF_OFFSET,
      offsetof(ngx_http_tcp_brutal_conf_t, strict),
      NULL },

    { ngx_string("tcp_brutal_rate"),
      NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
      ngx_tcp_brutal_set_rate_slot,
      NGX_HTTP_LOC_CONF_OFFSET,
      offsetof(ngx_http_tcp_brutal_conf_t, rate),
      NULL },

    { ngx_string("tcp_brutal_cwnd_gain"),
      NGX_HTTP_MAIN_CONF|NGX_HTTP_SRV_CONF|NGX_HTTP_LOC_CONF|NGX_CONF_TAKE1,
      ngx_tcp_brutal_set_cwnd_gain_slot,
      NGX_HTTP_LOC_CONF_OFFSET,
      offsetof(ngx_http_tcp_brutal_conf_t, cwnd_gain),
      NULL },

      ngx_null_command
};


static ngx_http_module_t  ngx_http_tcp_brutal_module_ctx = {
    NULL,                                  /* preconfiguration */
    ngx_http_tcp_brutal_init,             /* postconfiguration */

    NULL,                                  /* create main configuration */
    NULL,                                  /* init main configuration */

    NULL,                                  /* create server configuration */
    NULL,                                  /* merge server configuration */

    ngx_http_tcp_brutal_create_loc_conf,  /* create location configuration */
    ngx_http_tcp_brutal_merge_loc_conf    /* merge location configuration */
};


ngx_module_t  ngx_http_tcp_brutal_module = {
    NGX_MODULE_V1,
    &ngx_http_tcp_brutal_module_ctx,       /* module context */
    ngx_http_tcp_brutal_commands,          /* module directives */
    NGX_HTTP_MODULE,                       /* module type */
    NULL,                                  /* init master */
    NULL,                                  /* init module */
    NULL,                                  /* init process */
    NULL,                                  /* init thread */
    NULL,                                  /* exit thread */
    NULL,                                  /* exit process */
    NULL,                                  /* exit master */
    NGX_MODULE_V1_PADDING
};


static ngx_int_t
ngx_http_tcp_brutal_handler(ngx_http_request_t *r)
{
    ngx_http_tcp_brutal_conf_t  *conf;
    ngx_int_t                    rc;

    conf = ngx_http_get_module_loc_conf(r, ngx_http_tcp_brutal_module);

    if (conf == NULL || conf->enable != 1) {
        return NGX_DECLINED;
    }

    rc = ngx_tcp_brutal_set_congestion(r->connection->log, r->connection->fd,
                                       &conf->algorithm, conf->rate,
                                       conf->cwnd_gain);

    if (rc == NGX_ERROR && conf->strict == 1) {
        return NGX_HTTP_INTERNAL_SERVER_ERROR;
    }

    return NGX_DECLINED;
}


static ngx_int_t
ngx_http_tcp_brutal_init(ngx_conf_t *cf)
{
    ngx_http_handler_pt        *h;
    ngx_http_core_main_conf_t  *cmcf;

    cmcf = ngx_http_conf_get_module_main_conf(cf, ngx_http_core_module);

    h = ngx_array_push(&cmcf->phases[NGX_HTTP_PREACCESS_PHASE].handlers);
    if (h == NULL) {
        return NGX_ERROR;
    }

    *h = ngx_http_tcp_brutal_handler;

    return NGX_OK;
}


static void *
ngx_http_tcp_brutal_create_loc_conf(ngx_conf_t *cf)
{
    ngx_http_tcp_brutal_conf_t  *conf;

    conf = ngx_pcalloc(cf->pool, sizeof(ngx_http_tcp_brutal_conf_t));
    if (conf == NULL) {
        return NULL;
    }

    conf->enable = NGX_CONF_UNSET;
    conf->strict = NGX_CONF_UNSET;
    conf->rate = NGX_TCP_BRUTAL_UNSET_RATE;
    conf->cwnd_gain = NGX_CONF_UNSET_UINT;

    return conf;
}


static char *
ngx_http_tcp_brutal_merge_loc_conf(ngx_conf_t *cf, void *parent, void *child)
{
    ngx_http_tcp_brutal_conf_t  *prev = parent;
    ngx_http_tcp_brutal_conf_t  *conf = child;

    ngx_conf_merge_value(conf->enable, prev->enable, 0);
    ngx_conf_merge_value(conf->strict, prev->strict, 0);
    ngx_conf_merge_uint_value(conf->cwnd_gain, prev->cwnd_gain,
                              NGX_TCP_BRUTAL_DEFAULT_CWND_GAIN);

    if (conf->rate == NGX_TCP_BRUTAL_UNSET_RATE) {
        conf->rate = prev->rate == NGX_TCP_BRUTAL_UNSET_RATE ? 0 : prev->rate;
    }

    if (conf->algorithm.len == 0) {
        if (prev->algorithm.len != 0) {
            conf->algorithm = prev->algorithm;

        } else {
            ngx_str_set(&conf->algorithm, NGX_TCP_BRUTAL_DEFAULT_ALGORITHM);
        }
    }

    return NGX_CONF_OK;
}

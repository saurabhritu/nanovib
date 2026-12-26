/*
 * Wi-Fi SoftAP/STA + Coexistence Experiment HTTP Dashboard & JSON API
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "web_gateway.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"

#include "fleet_store.h"

static const char *TAG = "web_gw";
static web_gateway_cbs_t g_cbs;
static httpd_handle_t g_server;
static uint32_t g_mesh_tx;

static const char INDEX_HTML[] =
"<!doctype html><html><head><meta charset=utf-8>"
"<meta name=viewport content='width=device-width,initial-scale=1'>"
"<title>NanoVib Mesh Gateway</title><style>"
"body{font-family:ui-monospace,Menlo,monospace;background:#f5f3f2;color:#2a2624;margin:0;padding:16px}"
".card{background:#fff;border:1px solid #c7c1be;padding:16px;margin-bottom:12px}"
"h1{font-size:15px;letter-spacing:1.2px;margin:0 0 8px}"
".dot{display:inline-block;width:9px;height:9px;border-radius:50%;background:#d83a1c;margin-right:6px}"
".row{display:flex;gap:8px;flex-wrap:wrap;margin-top:10px}"
"button{background:#2a2624;color:#fff;border:0;padding:9px 12px;font-family:inherit;cursor:pointer;font-size:12px}"
"button.alt{background:#fff;color:#2a2624;border:1px solid #2a2624}"
"table{width:100%;border-collapse:collapse;font-size:12px;margin-top:8px}"
"th,td{text-align:left;padding:7px;border-bottom:1px solid #dedad8}"
".s0{color:#1f6a44;font-weight:700}.s1{color:#7d560e;font-weight:700}.s2{color:#a0240e;font-weight:700}"
"</style></head><body>"
"<div class=card><h1><span class=dot></span>NANOVIB MESH + WI-FI GATEWAY</h1>"
"<div id=meta>Loading...</div>"
"<div class=row>"
"<button onclick=\"post('/api/ping')\">PING FLEET</button>"
"<button class=alt onclick=\"post('/api/coex?mode=balance')\">COEX: BALANCE</button>"
"<button class=alt onclick=\"post('/api/coex?mode=bt')\">COEX: BLE</button>"
"<button class=alt onclick=\"post('/api/coex?mode=wifi')\">COEX: WI-FI</button>"
"</div></div>"
"<div class=card><h1>FLEET NODES (GROUP 0xC001)</h1>"
"<table><thead><tr><th>Addr</th><th>RMS mm/s</th><th>Peak Hz</th><th>Temp</th>"
"<th>State</th><th>RSSI</th><th>Rx/Gap</th><th>Age</th></tr></thead>"
"<tbody id=rows><tr><td colspan=8>Waiting for Mesh packets...</td></tr></tbody></table></div>"
"<script>"
"async function post(u){await fetch(u,{method:'POST'});refresh()}"
"async function refresh(){try{const d=await (await fetch('/api/fleet')).json();"
"document.getElementById('meta').textContent="
"`Prov:${d.prov} Addr:${d.addr} | Coex:${d.coex} | Rx:${d.rx} Gaps:${d.gaps} Tx:${d.tx} | Heap:${d.heap}B | Up:${d.up}s`;"
"const tb=document.getElementById('rows');"
"if(!d.nodes.length){tb.innerHTML='<tr><td colspan=8>No Mesh nodes heard yet.</td></tr>';return;}"
"tb.innerHTML=d.nodes.map(n=>`<tr><td>${n.addr}</td><td>${n.vel}</td><td>${n.pk}</td>"
"<td>${n.t}C</td><td class='s${n.s}'>${['OK','WARN','CRIT'][n.s]||n.s}</td>"
"<td>${n.rssi}</td><td>${n.rx}/${n.gap}</td><td>${n.age}s</td></tr>`).join('');"
"}catch(e){}}"
"refresh();setInterval(refresh,1000);</script></body></html>";

static esp_err_t index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, INDEX_HTML, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t fleet_handler(httpd_req_t *req)
{
    static fleet_entry_t snap[FLEET_MAX_NODES];
    static char json[2048];

    int count = fleet_store_snapshot(snap, FLEET_MAX_NODES);
    int64_t now_ms = esp_timer_get_time() / 1000LL;
    uint16_t addr = g_cbs.get_primary_addr ? g_cbs.get_primary_addr() : 0;
    const char *coex = g_cbs.get_coex_mode ? g_cbs.get_coex_mode() : "balance";
    bool prov = g_cbs.is_provisioned ? g_cbs.is_provisioned() : false;

    int off = snprintf(json, sizeof(json),
        "{\"prov\":%s,\"addr\":\"0x%04x\",\"coex\":\"%s\","
        "\"rx\":%lu,\"gaps\":%lu,\"tx\":%lu,\"heap\":%lu,\"up\":%lu,\"nodes\":[",
        prov ? "true" : "false", addr, coex,
        (unsigned long)fleet_store_total_rx(),
        (unsigned long)fleet_store_total_gaps(),
        (unsigned long)g_mesh_tx,
        (unsigned long)esp_get_free_heap_size(),
        (unsigned long)(now_ms / 1000LL));

    for (int i = 0; i < count && off < (int)sizeof(json) - 160; i++) {
        uint32_t age_s = (now_ms >= snap[i].last_seen_ms)
            ? (uint32_t)((now_ms - snap[i].last_seen_ms) / 1000LL) : 0U;

        off += snprintf(json + off, sizeof(json) - off,
            "%s{\"addr\":\"0x%04x\",\"vel\":%.2f,\"pk\":%.1f,\"t\":%d,"
            "\"s\":%u,\"rssi\":%d,\"rx\":%lu,\"gap\":%lu,\"age\":%lu}",
            (i == 0) ? "" : ",",
            snap[i].addr,
            (double)snap[i].health.rms_vel_x100 / 100.0,
            (double)snap[i].health.peak_freq_x10 / 10.0,
            (int)snap[i].health.temp_c,
            (unsigned)snap[i].health.state,
            (int)snap[i].rssi,
            (unsigned long)snap[i].rx_count,
            (unsigned long)snap[i].seq_gaps,
            (unsigned long)age_s);
    }

    snprintf(json + off, sizeof(json) - off, "]}");
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t ping_handler(httpd_req_t *req)
{
    if (g_cbs.on_ping_fleet) {
        g_cbs.on_ping_fleet();
    }
    return httpd_resp_sendstr(req, "{\"ok\":true}\n");
}

static esp_err_t coex_handler(httpd_req_t *req)
{
    char q[64] = {0};
    char mode[16] = "balance";

    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        (void)httpd_query_key_value(q, "mode", mode, sizeof(mode));
    }
    if (g_cbs.on_set_coex) {
        g_cbs.on_set_coex(mode);
    }
    return httpd_resp_sendstr(req, "{\"ok\":true}\n");
}

static esp_err_t thresh_handler(httpd_req_t *req)
{
    char q[96] = {0};
    char ws[16] = "2.8";
    char cs[16] = "7.1";

    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        (void)httpd_query_key_value(q, "warn", ws, sizeof(ws));
        (void)httpd_query_key_value(q, "crit", cs, sizeof(cs));
    }
    uint16_t warn_x100 = (uint16_t)(strtof(ws, NULL) * 100.0f + 0.5f);
    uint16_t crit_x100 = (uint16_t)(strtof(cs, NULL) * 100.0f + 0.5f);

    if (crit_x100 < warn_x100 + 20U) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"err\":\"crit must be >= warn + 0.2\"}\n");
    }
    if (g_cbs.on_set_thresh) {
        g_cbs.on_set_thresh(warn_x100, crit_x100);
    }
    return httpd_resp_sendstr(req, "{\"ok\":true}\n");
}

int web_gateway_start(const web_gateway_cbs_t *cbs)
{
    if (cbs) {
        g_cbs = *cbs;
    }

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 6144;

    if (httpd_start(&g_server, &cfg) != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed");
        return -1;
    }

    static const httpd_uri_t uris[] = {
        { .uri = "/",           .method = HTTP_GET,  .handler = index_handler },
        { .uri = "/api/fleet",  .method = HTTP_GET,  .handler = fleet_handler },
        { .uri = "/api/ping",   .method = HTTP_POST, .handler = ping_handler },
        { .uri = "/api/coex",   .method = HTTP_POST, .handler = coex_handler },
        { .uri = "/api/thresh", .method = HTTP_POST, .handler = thresh_handler },
    };

    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        httpd_register_uri_handler(g_server, &uris[i]);
    }

    ESP_LOGI(TAG, "HTTP dashboard ready at http://192.168.4.1/");
    return 0;
}

void web_gateway_inc_tx(void)
{
    g_mesh_tx++;
}

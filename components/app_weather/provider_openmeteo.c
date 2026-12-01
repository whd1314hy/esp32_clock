#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "app_weather_provider.h"
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"

static const char *TAG = "openmeteo";

#define RESPONSE_MAX 6144
#define URL_MAX 512

static void url_encode_slash(const char *in, char *out, size_t out_len)
{
    size_t w = 0;
    for (size_t i = 0; in[i] != '\0' && w + 4 < out_len; i++) {
        if (in[i] == '/') {
            out[w++] = '%';
            out[w++] = '2';
            out[w++] = 'F';
        } else {
            out[w++] = in[i];
        }
    }
    out[w] = '\0';
}

static esp_err_t http_get(const char *url, char **body_out)
{
    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = 15000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .user_agent = "esp32s3-desk-clock/1.0",
        .buffer_size = 1024,
    };

    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = esp_http_client_open(client, 0);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "http open failed: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        return err;
    }

    (void)esp_http_client_fetch_headers(client);
    int status = esp_http_client_get_status_code(client);
    if (status != 200) {
        ESP_LOGE(TAG, "http status %d", status);
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
        return ESP_ERR_INVALID_RESPONSE;
    }

    char *body = calloc(1, RESPONSE_MAX);
    if (body == NULL) {
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
        return ESP_ERR_NO_MEM;
    }

    int total = 0;
    while (total < RESPONSE_MAX - 1) {
        int r = esp_http_client_read(client, body + total, RESPONSE_MAX - 1 - total);
        if (r < 0) {
            err = ESP_FAIL;
            break;
        }
        if (r == 0) {
            break;
        }
        total += r;
    }
    body[total] = '\0';

    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    if (err != ESP_OK) {
        free(body);
        return err;
    }

    *body_out = body;
    return ESP_OK;
}

static cJSON *daily_item(cJSON *daily, const char *key, int index)
{
    cJSON *arr = cJSON_GetObjectItemCaseSensitive(daily, key);
    if (!cJSON_IsArray(arr)) {
        return NULL;
    }
    return cJSON_GetArrayItem(arr, index);
}

static void copy_hhmm(cJSON *item, char *dst, size_t dst_len)
{
    if (cJSON_IsString(item) && item->valuestring != NULL) {
        const char *t = strchr(item->valuestring, 'T');
        if (t != NULL && strlen(t + 1) >= 5) {
            snprintf(dst, dst_len, "%.5s", t + 1);
            return;
        }
    }
    snprintf(dst, dst_len, "--:--");
}

static const char *json_string(cJSON *obj, const char *key, const char *fallback)
{
    cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    return cJSON_IsString(item) && item->valuestring != NULL ? item->valuestring : fallback;
}

static bool json_number(cJSON *obj, const char *key, double *out)
{
    cJSON *item = cJSON_GetObjectItemCaseSensitive(obj, key);
    if (cJSON_IsNumber(item)) {
        *out = item->valuedouble;
        return true;
    }
    return false;
}

static esp_err_t openmeteo_fetch(app_weather_info_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    char tz[64];
    url_encode_slash(CONFIG_APP_WEATHER_TIMEZONE, tz, sizeof(tz));

    char url[URL_MAX];
    snprintf(url, sizeof(url),
             "https://api.open-meteo.com/v1/forecast?latitude=%s&longitude=%s"
             "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m"
             "&daily=weather_code,temperature_2m_max,temperature_2m_min,"
             "precipitation_probability_max,wind_speed_10m_max,sunrise,sunset"
             "&timezone=%s&forecast_days=2",
             CONFIG_APP_WEATHER_LAT, CONFIG_APP_WEATHER_LON, tz);

    char *body = NULL;
    esp_err_t err = http_get(url, &body);
    if (err != ESP_OK) {
        return err;
    }

    cJSON *root = cJSON_Parse(body);
    free(body);
    if (root == NULL) {
        ESP_LOGE(TAG, "json parse failed");
        return ESP_ERR_INVALID_RESPONSE;
    }

    esp_err_t result = ESP_ERR_INVALID_RESPONSE;
    cJSON *error = cJSON_GetObjectItemCaseSensitive(root, "error");
    cJSON *current = cJSON_GetObjectItemCaseSensitive(root, "current");
    cJSON *daily = cJSON_GetObjectItemCaseSensitive(root, "daily");

    if (error != NULL) {
        ESP_LOGE(TAG, "api error: %s", json_string(root, "reason", "unknown"));
        goto cleanup;
    }
    if (!cJSON_IsObject(current) || !cJSON_IsObject(daily)) {
        ESP_LOGE(TAG, "unexpected json layout");
        goto cleanup;
    }

    memset(out, 0, sizeof(*out));
    out->humidity_pct = -1;

    double value = 0;
    if (json_number(current, "temperature_2m", &value)) {
        out->temp_c = (float)value;
    }
    if (json_number(current, "relative_humidity_2m", &value)) {
        out->humidity_pct = (int)value;
    }
    if (json_number(current, "weather_code", &value)) {
        out->code = (int)value;
    }
    if (json_number(current, "wind_speed_10m", &value)) {
        out->wind_kmh = (float)value;
    }

    for (int i = 0; i < APP_WEATHER_DAYS; i++) {
        app_weather_day_t *day = &out->days[i];

        cJSON *tmax = daily_item(daily, "temperature_2m_max", i);
        cJSON *tmin = daily_item(daily, "temperature_2m_min", i);
        cJSON *code = daily_item(daily, "weather_code", i);
        cJSON *precip = daily_item(daily, "precipitation_probability_max", i);
        cJSON *wind = daily_item(daily, "wind_speed_10m_max", i);

        if (cJSON_IsNumber(tmax)) {
            day->tmax = (float)tmax->valuedouble;
        }
        if (cJSON_IsNumber(tmin)) {
            day->tmin = (float)tmin->valuedouble;
        }
        if (cJSON_IsNumber(code)) {
            day->code = code->valueint;
        }
        if (cJSON_IsNumber(precip)) {
            day->precip_prob = precip->valueint;
        }
        if (cJSON_IsNumber(wind)) {
            day->wind_max_kmh = (float)wind->valuedouble;
        }
        copy_hhmm(daily_item(daily, "sunrise", i), day->sunrise, sizeof(day->sunrise));
        copy_hhmm(daily_item(daily, "sunset", i), day->sunset, sizeof(day->sunset));
    }

    out->valid = true;
    out->fetching = false;
    out->updated_at = time(NULL);
    snprintf(out->provider, sizeof(out->provider), "open-meteo");

    ESP_LOGI(TAG, "ok: %dC code=%d today %d/%d",
             (int)(out->temp_c >= 0 ? out->temp_c + 0.5f : out->temp_c - 0.5f), out->code,
             (int)(out->days[0].tmax >= 0 ? out->days[0].tmax + 0.5f : out->days[0].tmax - 0.5f),
             (int)(out->days[0].tmin >= 0 ? out->days[0].tmin + 0.5f : out->days[0].tmin - 0.5f));
    result = ESP_OK;

cleanup:
    cJSON_Delete(root);
    return result;
}

const app_weather_provider_t app_weather_openmeteo = {
    .name = "open-meteo",
    .fetch = openmeteo_fetch,
};

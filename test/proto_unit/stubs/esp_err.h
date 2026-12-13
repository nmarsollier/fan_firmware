#pragma once

typedef int esp_err_t;

#define ESP_OK 0
#define ESP_ERR_INVALID_STATE -1
#define ESP_ERR_INVALID_CRC   -2
#define ESP_ERR_NO_MEM        -3
#define ESP_ERR_TIMEOUT       -4
#define ESP_ERR_NOT_FOUND     -5

const char *esp_err_to_name(esp_err_t err);

/* Host no-op: evaluate the expression and ignore the result. */
#define ESP_ERROR_CHECK(x) do { (void) (x); } while (0)

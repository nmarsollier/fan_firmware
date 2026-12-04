#pragma once

#include <stdbool.h>

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

/* Binary semaphore posted by the TinyUSB CDC_EVENT_RX callback; the RX task
 * blocks on it and then drains the CDC RX FIFO. */
extern SemaphoreHandle_t usb_cdc_rx_sem;

/* Mutex serialising usb_cdc_send() between the protocol RX task and the
 * telemetry task.  Also protects s_tx_failed. */
extern SemaphoreHandle_t usb_cdc_tx_mutex;

/* Start the dedicated RX task (called once by usb_cdc_init).  Returns true on
 * success. */
bool usb_cdc_rx_task_start(void);

/* Clear any partially-queued TX frame and re-arm sending.  Called on host
 * reconnect (DTR assert) so a frame abandoned mid-send never leaks its tail
 * into the new session's byte stream. */
void usb_cdc_tx_reset(void);

/* Connection-change notification from the TinyUSB callback to the RX task (A18).
 * The TinyUSB line-state callback only records the change and wakes the RX task;
 * the RX task owns the session/parser/TX reset and processes the change here,
 * never blocking on the dispatch. */
void usb_cdc_process_conn(void);

/* Quiesce the RX task so it stops touching TinyUSB, then return true on success.
 * Returns false when the RX task does not confirm within the wait — in that case
 * TinyUSB must not be uninstalled.  Called before usb_cdc_prepare_download()
 * uninstalls the TinyUSB driver (F47). */
bool usb_cdc_quiesce(void);

/* True when the RX task should stop touching TinyUSB (it has been asked to
 * quiesce).  Also acknowledges the request. */
bool usb_cdc_rx_should_quiesce(void);

/* Test hook: reset the quiesce flags (the production device never needs this —
 * a reboot clears them). */
void usb_cdc_quiesce_reset(void);




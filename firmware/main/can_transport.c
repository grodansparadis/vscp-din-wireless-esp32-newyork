/*
  can_transport.c - CAN4VSCP transport (Level I VSCP over CAN)

  The on-chip TWAI controller runs at 125 kbit/s with 29-bit identifiers,
  as on all CAN4VSCP modules. A VSCP Level I event is one CAN frame:

    bit 28-26  priority (0 = highest)
    bit 25     hard coded nickname
    bit 24-16  class (9 bits)
    bit 15-8   type
    bit 7-0    nickname of the sender
    data       0-8 bytes

  https://grodansparadis.github.io/vscp-doc-spec/#/./vscp_over_can

  This file is part of the VSCP (https://www.vscp.org)

  The MIT License (MIT)
  Copyright (C) 2022-2026 Ake Hedman, the VSCP project <info@vscp.org>
*/

#include <string.h>

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include <esp_attr.h>
#include <esp_log.h>
#include <esp_twai.h>
#include <esp_twai_onchip.h>
#include <sdkconfig.h>

#include "vscp-compiler.h"
#include "vscp-projdefs.h"

#include <vscp-firmware-helper.h>
#include <vscp.h>

#include "newyork.h"

static const char *TAG = "can";

#define CAN_BITRATE        125000 // CAN4VSCP
#define CAN_TX_SLOTS       16     // Frames waiting to be sent
#define CAN_TX_TIMEOUT_MS  0      // No waiting: called from the core task. A full queue drops the event
#define CAN_RX_QUEUE_SIZE  32
#define CAN_TASK_STACK     4096
#define CAN_TASK_PRIORITY  6
#define CAN_RECOVER_POLL   100 // ms

// A received frame (copied from the interrupt)
typedef struct {
  uint32_t id;
  uint8_t ext;
  uint8_t rtr;
  uint8_t dlc;
  uint8_t data[8];
} can_rx_msg_t;

// A frame being sent. The driver uses the frame and its data until it is
// sent, so they are kept here until the TX done callback.
typedef struct {
  twai_frame_t frame;
  uint8_t data[8];
} can_tx_slot_t;

static twai_node_handle_t s_node;
static QueueHandle_t s_rx_queue;
static SemaphoreHandle_t s_tx_free; // Number of free slots
static can_tx_slot_t s_tx[CAN_TX_SLOTS];
static uint32_t s_tx_used; // Bit per slot
static portMUX_TYPE s_tx_mux = portMUX_INITIALIZER_UNLOCKED;
static volatile int s_bus_off;

// ****************************************************************************
//                           Driver callbacks (ISR)
// ****************************************************************************

static bool IRAM_ATTR
on_rx_done(twai_node_handle_t handle, const twai_rx_done_event_data_t *edata, void *user_ctx)
{
  uint8_t buf[8];
  twai_frame_t frame = { .buffer = buf, .buffer_len = sizeof(buf) };
  BaseType_t woken   = pdFALSE;

  if (ESP_OK == twai_node_receive_from_isr(handle, &frame)) {
    can_rx_msg_t msg;
    msg.id  = frame.header.id;
    msg.ext = frame.header.ide;
    msg.rtr = frame.header.rtr;
    msg.dlc = (frame.header.dlc > 8) ? 8 : frame.header.dlc;
    memcpy(msg.data, buf, msg.dlc);
    xQueueSendFromISR(s_rx_queue, &msg, &woken);
  }
  return (pdTRUE == woken);
}

static bool IRAM_ATTR
on_tx_done(twai_node_handle_t handle, const twai_tx_done_event_data_t *edata, void *user_ctx)
{
  BaseType_t woken = pdFALSE;
  // The slot of the frame (sent or failed) is free again
  for (int i = 0; i < CAN_TX_SLOTS; i++) {
    if (edata->done_tx_frame == &s_tx[i].frame) {
      portENTER_CRITICAL_ISR(&s_tx_mux);
      s_tx_used &= ~(1u << i);
      portEXIT_CRITICAL_ISR(&s_tx_mux);
      xSemaphoreGiveFromISR(s_tx_free, &woken);
      break;
    }
  }
  return (pdTRUE == woken);
}

static bool IRAM_ATTR
on_state_change(twai_node_handle_t handle, const twai_state_change_event_data_t *edata, void *user_ctx)
{
  if (TWAI_ERROR_BUS_OFF == edata->new_sta) {
    s_bus_off = 1; // Recovered from the task
  }
  return false;
}

// ****************************************************************************
//                                  Receive
// ****************************************************************************

static void
can_rx_task(void *arg)
{
  can_rx_msg_t msg;

  for (;;) {
    if (s_bus_off) {
      s_bus_off = 0;
      ESP_LOGW(TAG, "Bus off, recovering");
      twai_node_recover(s_node);
    }

    if (pdTRUE != xQueueReceive(s_rx_queue, &msg, pdMS_TO_TICKS(CAN_RECOVER_POLL))) {
      continue;
    }

    // VSCP uses extended data frames only
    if (!msg.ext || msg.rtr) {
      continue;
    }

    vscp_event_t *pev = vscp_fwhlp_newEvent();
    if (NULL == pev) {
      continue;
    }

    pev->head = ((msg.id >> 21) & VSCP_HEADER_PRIORITY_MASK) | VSCP_HEADER16_FRAME_VERSION_UNIX_NS; // Bits 28-26
    if (msg.id & VSCP_CAN_ID_HARD_CODED) {
      pev->head |= VSCP_HEADER_HARD_CODED;
    }
    pev->vscp_class   = (msg.id >> 16) & 0x1ff;
    pev->vscp_type    = (msg.id >> 8) & 0xff;
    pev->GUID[15]     = msg.id & 0xff; // Level I: nickname of the sender
    pev->timestamp_ns = vscp_core_timestamp_ns();
    pev->sizeData     = msg.dlc;
    if (msg.dlc) {
      pev->pdata = VSCP_MALLOC(msg.dlc);
      if (NULL == pev->pdata) {
        vscp_fwhlp_deleteEvent(&pev);
        continue;
      }
      memcpy(pev->pdata, msg.data, msg.dlc);
    }

    ESP_LOGD(TAG, "Event %d/%d from 0x%02x", pev->vscp_class, pev->vscp_type, pev->GUID[15]);
    if (VSCP_ERROR_SUCCESS != vscp_core_post(pev)) {
      ESP_LOGW(TAG, "Node queue full, event dropped");
      vscp_fwhlp_deleteEvent(&pev);
    }
  }
}

// ****************************************************************************
//                                    Send
// ****************************************************************************

int
can_transport_send_event(const vscp_event_t *pev)
{
  if ((NULL == pev) || (NULL == s_node)) {
    return VSCP_ERROR_INVALID_POINTER;
  }

  // Only Level I events fit in a CAN frame
  if ((pev->vscp_class >= 512) || (pev->sizeData > 8) || (pev->sizeData && (NULL == pev->pdata))) {
    ESP_LOGW(TAG, "Event %d/%d can not be sent on CAN", pev->vscp_class, pev->vscp_type);
    return VSCP_ERROR_PARAMETER;
  }

  if (pdTRUE != xSemaphoreTake(s_tx_free, pdMS_TO_TICKS(CAN_TX_TIMEOUT_MS))) {
    ESP_LOGW(TAG, "Send queue full, event %d/%d dropped", pev->vscp_class, pev->vscp_type);
    return VSCP_ERROR_TIMEOUT;
  }

  int slot = -1;
  portENTER_CRITICAL(&s_tx_mux);
  for (int i = 0; i < CAN_TX_SLOTS; i++) {
    if (!(s_tx_used & (1u << i))) {
      s_tx_used |= (1u << i);
      slot = i;
      break;
    }
  }
  portEXIT_CRITICAL(&s_tx_mux);
  if (slot < 0) { // Can not happen (counted by the semaphore)
    xSemaphoreGive(s_tx_free);
    return VSCP_ERROR_TIMEOUT;
  }

  can_tx_slot_t *ptx = &s_tx[slot];
  memset(&ptx->frame, 0, sizeof(ptx->frame));
  memcpy(ptx->data, pev->pdata, pev->sizeData);
  ptx->frame.header.id = ((uint32_t) ((pev->head & VSCP_HEADER_PRIORITY_MASK) >> 5) << 26) |
                         ((pev->head & VSCP_HEADER_HARD_CODED) ? VSCP_CAN_ID_HARD_CODED : 0) |
                         ((uint32_t) (pev->vscp_class & 0x1ff) << 16) | ((uint32_t) (pev->vscp_type & 0xff) << 8) |
                         pev->GUID[15]; // Our nickname (vscp_frmw2_setup_event puts it here)
  ptx->frame.header.ide = 1;
  ptx->frame.header.dlc = pev->sizeData;
  ptx->frame.buffer     = ptx->data;
  ptx->frame.buffer_len = pev->sizeData;

  esp_err_t rv = twai_node_transmit(s_node, &ptx->frame, CAN_TX_TIMEOUT_MS);
  if (ESP_OK != rv) {
    portENTER_CRITICAL(&s_tx_mux);
    s_tx_used &= ~(1u << slot);
    portEXIT_CRITICAL(&s_tx_mux);
    xSemaphoreGive(s_tx_free);
    ESP_LOGW(TAG, "Send failed (%s)", esp_err_to_name(rv));
    return VSCP_ERROR_ERROR;
  }
  return VSCP_ERROR_SUCCESS;
}

// ****************************************************************************
//                                   Start
// ****************************************************************************

int
can_transport_start(void)
{
  s_rx_queue = xQueueCreate(CAN_RX_QUEUE_SIZE, sizeof(can_rx_msg_t));
  s_tx_free  = xSemaphoreCreateCounting(CAN_TX_SLOTS, CAN_TX_SLOTS);
  if ((NULL == s_rx_queue) || (NULL == s_tx_free)) {
    return -1;
  }

  twai_onchip_node_config_t cfg = {
    .io_cfg.tx                = CONFIG_NEWYORK_CAN_TX_GPIO,
    .io_cfg.rx                = CONFIG_NEWYORK_CAN_RX_GPIO,
    .io_cfg.quanta_clk_out    = -1,
    .io_cfg.bus_off_indicator = -1,
    .bit_timing.bitrate       = CAN_BITRATE,
    .fail_retry_cnt           = -1, // Retry until sent (standard CAN behaviour)
    .tx_queue_depth           = CAN_TX_SLOTS,
    .flags.no_receive_rtr     = 1,
  };

  esp_err_t rv = twai_new_node_onchip(&cfg, &s_node);
  if (ESP_OK != rv) {
    ESP_LOGE(TAG, "Failed to create the TWAI node (%s)", esp_err_to_name(rv));
    return -1;
  }

  // All extended frames
  twai_mask_filter_config_t filter = { .id = 0, .mask = 0, .is_ext = true };
  ESP_ERROR_CHECK(twai_node_config_mask_filter(s_node, 0, &filter));

  twai_event_callbacks_t cbs = {
    .on_rx_done      = on_rx_done,
    .on_tx_done      = on_tx_done,
    .on_state_change = on_state_change,
  };
  ESP_ERROR_CHECK(twai_node_register_event_callbacks(s_node, &cbs, NULL));
  ESP_ERROR_CHECK(twai_node_enable(s_node));

  xTaskCreate(can_rx_task, "can-rx", CAN_TASK_STACK, NULL, CAN_TASK_PRIORITY, NULL);
  ESP_LOGI(TAG,
           "CAN4VSCP at %d kbit/s, TX GPIO%d RX GPIO%d",
           CAN_BITRATE / 1000,
           CONFIG_NEWYORK_CAN_TX_GPIO,
           CONFIG_NEWYORK_CAN_RX_GPIO);
  return 0;
}

/*
    ChibiOS - Copyright (C) 2006..2018 Giovanni Di Sirio

    Licensed under the Apache License, Version 2.0 (the "License");
    you may not use this file except in compliance with the License.
    You may obtain a copy of the License at

        http://www.apache.org/licenses/LICENSE-2.0

    Unless required by applicable law or agreed to in writing, software
    distributed under the License is distributed on an "AS IS" BASIS,
    WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
    See the License for the specific language governing permissions and
    limitations under the License.
*/

/**
 * @file    hal_usb_lld.c
 * @brief   PLATFORM USB subsystem low level driver source.
 *
 * @addtogroup USB
 * @{
 */

#include <string.h>

#include "hal.h"

#include "hal_usb_lld.h"

#if (HAL_USE_USB == TRUE) || defined(__DOXYGEN__)

#include "mcuconf.h"

/*===========================================================================*/
/* Driver local definitions.                                                 */
/*===========================================================================*/

/**
 * @brief   Get endpoint control register.
 */
#define EP_CTRL(ep)       (USB_DPSRAM->EPCTRL[ep - 1])
/**
 * @brief   Get buffer control register for endpoint.
 */
#define BUF_CTRL(ep)      (USB_DPSRAM->BUFCTRL[ep])

/*===========================================================================*/
/* Driver exported variables.                                                */
/*===========================================================================*/

/**
 * @brief   USB1 driver identifier.
 */
#if (RP_USB_USE_USBD0 == TRUE) || defined(__DOXYGEN__)
USBDriver USBD1;
#endif

/*===========================================================================*/
/* Driver local variables and types.                                         */
/*===========================================================================*/

/**
 * @brief   EP0 state.
 * @note    It is an union because IN and OUT endpoints are never used at the
 *          same time for EP0.
 */
static struct {
  /**
   * @brief   IN EP0 state.
   */
  USBInEndpointState in;
  /**
   * @brief   OUT EP0 state.
   */
  USBOutEndpointState out;
} ep0_state;

/**
 * @brief   EP0 initialization structure.
 */
static const USBEndpointConfig ep0config = {
  USB_EP_MODE_TYPE_CTRL,
  _usb_ep0setup,
  _usb_ep0in,
  _usb_ep0out,
  0x40,
  0x40,
  &ep0_state.in,
  &ep0_state.out,
};

/*===========================================================================*/
/* Driver local functions.                                                   */
/*===========================================================================*/

/**
 * @brief   Buffer mode for isochronous in buffer control register.
 */
static uint16_t usb_isochronous_buffer_mode(uint16_t size) {
  switch (size) {
    case 128:
      return 0;
    case 256:
      return 1;
    case 512:
      return 2;
    case 1024:
      return 3;
    default:
      return 0;
  }
}

/**
 * @brief   Calculate isochronous buffer size in valid step.
 * @details Valid buffer size is one of 128, 256, 512 or 1024.
 */
static uint16_t usb_isochronous_buffer_size(uint16_t max_size) {
  uint16_t size;

  /* Double buffer offset must be one of 128, 256, 512 or 1024. */
  size = ((max_size - 1) / 128 + 1) * 128;
  if (size == 384) {
    size = 512;
  } else if (size == 640 || size == 768 || size > 1024) {
    size = 1024;
  }
  return size;
}

/**
 * @brief   Calculate next offset for buffer data, 64 bytes aligned.
 */
static uint16_t usb_buffer_next_offset(USBDriver *usbp, uint16_t size, bool is_double) {
  uint32_t offset;

  offset = usbp->noffset;
  usbp->noffset += is_double ? size * 2 : size;

  return offset;
}

/**
 * @brief   Reset endpoint 0.
 */
static void reset_ep0(USBDriver *usbp) {
  usbp->epc[0]->out_state->next_pid = 1U;
  usbp->epc[0]->in_state->next_pid = 1U;
}

#if defined(POLYKYBD_HIL)
/* TEST ONLY (hil_probes/usb_pid_race.py): switch the write order while running. */
volatile uint8_t  poly_usb_two_step;                    /* 0: one write, 1: AVAILABLE last */
volatile uint8_t  poly_usb_flip_in, poly_usb_flip_out;  /* endpoint that gets one wrong PID */
volatile uint32_t poly_usb_in_done[16], poly_usb_out_done[16];
/* One record for each IN packet of poly_usb_trace_ep, slot = packet number % 4.
   arm, done: us after the last SOF (done 0xFFFF: SOF and packet in the same interrupt).
   wait: us from the request to arm. others: IN packets of the other endpoints since the
   packet before. pid: bit 0 the mark written, bit 1 the mark in the register when done. */
typedef struct { uint16_t arm, done, wait; uint8_t others, pid; } poly_usb_rec_t;
volatile uint8_t  poly_usb_trace_ep, poly_usb_trace_out;
volatile poly_usb_rec_t poly_usb_rec[4];
volatile uint32_t poly_usb_sof_at;
static volatile uint32_t poly_usb_irq_at, poly_usb_out_at;
static volatile uint8_t  poly_usb_others;
static volatile bool     poly_usb_sof_mixed;
#define POLY_USB_NOW_US() (*(volatile uint32_t *)0x40054028U) /* TIMERAWL */
#endif

/**
 * @brief   PolyKybd: write a buffer control register, AVAILABLE last.
 */
static void usb_write_buf_ctrl(volatile uint32_t *reg, uint32_t value) {
#if defined(POLYKYBD_HIL)
  if (!poly_usb_two_step) {
    *reg = value;
    return;
  }
#endif
  const uint32_t avail = USB_BUFFER_BUFFER0_AVAILABLE | USB_BUFFER_BUFFER1_AVAILABLE;
  *reg = value & ~avail;
  __asm volatile("nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n nop\n");
  *reg = value;
}

/**
 * @brief   Prepare buffer for receiving data.
 */
uint32_t usb_prepare_out_ep_buffer(USBDriver *usbp, usbep_t ep, uint8_t buffer_index) {
    uint32_t buf_ctrl = 0;
    const USBEndpointConfig *epcp = usbp->epc[ep];
    USBOutEndpointState *oesp = usbp->epc[ep]->out_state;

    /* PID */
    buf_ctrl |= oesp->next_pid ? USB_BUFFER_BUFFER0_DATA_PID : 0;
    oesp->next_pid ^= 1U;

    uint16_t buf_len = oesp->rxsize < epcp->out_maxsize ? oesp->rxsize : epcp->out_maxsize;
    buf_ctrl |= USB_BUFFER_BUFFER0_AVAILABLE | buf_len;
    buf_ctrl &= ~USB_BUFFER_BUFFER0_FULL;

    if (oesp->rxcnt + buf_len >= oesp->rxsize) {
        /* Last buffer */
        buf_ctrl |= USB_BUFFER_BUFFER0_LAST;
    }

    if (buffer_index) {
      buf_ctrl = buf_ctrl << 16;
    }

    return buf_ctrl;
}

/**
 * @brief   Prepare for receiving data from host.
 */
static void usb_prepare_out_ep(USBDriver *usbp, usbep_t ep) {
  uint32_t buf_ctrl;
  uint32_t ep_ctrl;

  if (ep == 0) {
    ep_ctrl = USB->SIECTRL;
  } else {
    ep_ctrl = EP_CTRL(ep).OUT;
  }

  /* Fill first buffer */
  buf_ctrl = usb_prepare_out_ep_buffer(usbp, ep, 0);

  /* To avoid short packet, we use single buffered here. */
  /* Single buffered */
  ep_ctrl &= ~(USB_EP_BUFFER_DOUBLE | USB_EP_BUFFER_IRQ_DOUBLE_EN);
  ep_ctrl |= USB_EP_BUFFER_IRQ_EN;

  if (ep == 0) {
    USB->SIECTRL = ep_ctrl;
  } else {
    EP_CTRL(ep).OUT = ep_ctrl;
  }

#if defined(POLYKYBD_HIL)
  if (ep != 0 && poly_usb_flip_out == ep) {
    poly_usb_flip_out = 0;
    buf_ctrl ^= USB_BUFFER_BUFFER0_DATA_PID;
  }
#endif
  usb_write_buf_ctrl(&BUF_CTRL(ep).OUT, buf_ctrl);
}

/**
 * @brief   Prepare buffer for sending data.
 */
static uint32_t usb_prepare_in_ep_buffer(USBDriver *usbp, usbep_t ep, uint8_t buffer_index) {
    uint8_t *buff;
    uint16_t buf_len;
    uint32_t buf_ctrl = 0;
    const USBEndpointConfig *epcp = usbp->epc[ep];
    USBInEndpointState *iesp = usbp->epc[ep]->in_state;

    /* txsize - txlast gives size of data to be sent but not yet in the buffer */
    buf_len = epcp->in_maxsize < iesp->txsize - iesp->txlast ?
              epcp->in_maxsize : iesp->txsize - iesp->txlast;

    iesp->txlast += buf_len;

    /* Host only? */
    if (iesp->txsize <= iesp->txlast) {
      /* Last buffer */
      buf_ctrl |= USB_BUFFER_BUFFER0_LAST;
    }

    /* PID */
    buf_ctrl |= iesp->next_pid ? USB_BUFFER_BUFFER0_DATA_PID : 0;
    iesp->next_pid ^= 1U;

    /* Copy data into hardware buffer */
    buff = (uint8_t*)iesp->hw_buf + (buffer_index == 0 ? 0 : iesp->buf_size);
    memcpy((void *)buff, (void *)iesp->txbuf, buf_len);
    iesp->txbuf += buf_len;

    buf_ctrl |= USB_BUFFER_BUFFER0_FULL |
                USB_BUFFER_BUFFER0_AVAILABLE |
                buf_len;

    if (buffer_index) {
      buf_ctrl = buf_ctrl << 16;
    }

    return buf_ctrl;
}

/**
 * @brief   Prepare endpoint for sending data.
 */
static void usb_prepare_in_ep(USBDriver *usbp, usbep_t ep) {
  uint32_t buf_ctrl;
  uint32_t ep_ctrl;
  USBInEndpointState *iesp = usbp->epc[ep]->in_state;

  if (ep == 0) {
    ep_ctrl = USB->SIECTRL;
  } else {
    ep_ctrl = EP_CTRL(ep).IN;
  }

  /* Fill first buffer */
  buf_ctrl = usb_prepare_in_ep_buffer(usbp, ep, 0);

  /* Second buffer if required */
  /* iesp->txsize - iesp->txlast gives size even not in buffer */
  if (iesp->txsize - iesp->txlast > 0) {
    buf_ctrl |= usb_prepare_in_ep_buffer(usbp, ep, 1);
  }

  if (buf_ctrl & USB_BUFFER_BUFFER1_AVAILABLE) {
    /* Double buffered */
    ep_ctrl &= ~USB_EP_BUFFER_IRQ_EN;
    ep_ctrl |= USB_EP_BUFFER_DOUBLE | USB_EP_BUFFER_IRQ_DOUBLE_EN;
  } else {
    /* Single buffered */
    ep_ctrl &= ~(USB_EP_BUFFER_DOUBLE | USB_EP_BUFFER_IRQ_DOUBLE_EN);
    ep_ctrl |= USB_EP_BUFFER_IRQ_EN;
  }

  if (ep == 0) {
    USB->SIECTRL = ep_ctrl;
  } else {
    EP_CTRL(ep).IN = ep_ctrl;
  }

#if defined(POLYKYBD_HIL)
  if (ep != 0 && poly_usb_flip_in == ep) {
    poly_usb_flip_in = 0;
    buf_ctrl ^= USB_BUFFER_BUFFER0_DATA_PID;
  }
  if (ep != 0 && poly_usb_trace_ep == ep) {
    volatile poly_usb_rec_t *rec = &poly_usb_rec[(poly_usb_in_done[ep] + 1U) & 3U];
    const uint32_t now = POLY_USB_NOW_US(), wait = now - poly_usb_out_at;
    rec->arm  = (uint16_t)(now - poly_usb_sof_at);
    rec->wait = wait > 0xFFFFU ? 0xFFFFU : (uint16_t)wait;
    rec->pid  = (buf_ctrl & USB_BUFFER_BUFFER0_DATA_PID) ? 1U : 0U;
  }
#endif
  usb_write_buf_ctrl(&BUF_CTRL(ep).IN, buf_ctrl);
}

/**
 * @brief   Work on an endpoint after transfer.
 */
static void usb_serve_endpoint(USBDriver *usbp, usbep_t ep, bool is_in) {
  const USBEndpointConfig *epcp = usbp->epc[ep];
  USBOutEndpointState *oesp;
  USBInEndpointState *iesp;
  uint16_t n;

#if defined(POLYKYBD_HIL)
  if (is_in) {
    const uint32_t nr = ++poly_usb_in_done[ep & 15U];
    if (ep != 0 && poly_usb_trace_ep == ep) {
      volatile poly_usb_rec_t *rec = &poly_usb_rec[nr & 3U];
      rec->done   = poly_usb_sof_mixed ? 0xFFFFU : (uint16_t)(poly_usb_irq_at - poly_usb_sof_at);
      rec->others = poly_usb_others;
      rec->pid |= (BUF_CTRL(ep).IN & USB_BUFFER_BUFFER0_DATA_PID) ? 2U : 0U;
      poly_usb_others = 0;
    } else {
      poly_usb_others++;
    }
  } else {
    poly_usb_out_done[ep & 15U]++;
    if (ep != 0 && poly_usb_trace_out == ep) {
      poly_usb_out_at = poly_usb_irq_at;
    }
  }
#endif

  if (is_in) {
    /* IN endpoint */
    iesp = usbp->epc[ep]->in_state;

    /* txlast is size sent + size of last buffer */
    iesp->txcnt = iesp->txlast;
    n = iesp->txsize - iesp->txcnt;
    if (n > 0) {
      /* Transfer not completed, there are more packets to send. */
      usb_prepare_in_ep(usbp, ep);
    } else {
      /* Transfer complete */
      _usb_isr_invoke_in_cb(usbp, ep);
    }
  } else {
    /* OUT endpoint */
    oesp = usbp->epc[ep]->out_state;

    /* Length received */
    n = BUF_CTRL(ep).OUT & USB_BUFFER_BUFFER0_TRANS_LENGTH_Msk;

    /* Copy received data into user buffer */
    memcpy((void *)oesp->rxbuf, (void *)oesp->hw_buf, n);
    oesp->rxbuf += n;
    oesp->rxcnt += n;
    oesp->rxsize -= n;

    oesp->rxpkts -= 1;

    /* Short packet or all packetes have been received. */
    if (oesp->rxpkts == 0 || n < epcp->out_maxsize) {
      /* Transifer complete */
      _usb_isr_invoke_out_cb(usbp, ep);
    } else {
      /* Receive remained data */
      usb_prepare_out_ep(usbp, ep);
    }
  }
}

#if defined(POLYKYBD_USB_RACE_DIAG)
#include "poly_usb_diag.h"

volatile poly_usb_diag_t poly_usb_diag;
#if defined(POLYKYBD_USB_LEGACY_RESET_ORDER)
const uint8_t poly_usb_diag_reset_first = 0U;
#else
const uint8_t poly_usb_diag_reset_first = 1U;
#endif
volatile poly_usb_ev_t poly_usb_ev[POLY_USB_EV_MAX];
volatile uint32_t      poly_usb_ev_count;
volatile uint8_t       poly_usb_ev_frozen;
/* Logging stops this many passes after the first RESET+SETUP pass, so the race
   and what followed it survive however late in the boot it happens. */
static uint32_t        poly_usb_ev_stop_at = UINT32_MAX;

/* PolyKybd: open an event-log entry for this pass, or return NULL. */
static volatile poly_usb_ev_t *poly_usb_ev_open(USBDriver *usbp, uint32_t ints) {
  const uint32_t bufstatus = USB->BUFSTATUS;
  if (!(ints & (USB_INTS_SETUP_REQ | USB_INTS_BUS_RESET)) &&
      !((ints & USB_INTS_BUFF_STATUS) && (bufstatus & 3U))) {
    return NULL;
  }
  /* A ring: entry n lives in slot n % MAX. It stops when the printer freezes it,
     or POLY_USB_EV_AFTER_RACE passes after the first combined pass. */
  const uint32_t n = poly_usb_ev_count;
  if (poly_usb_ev_frozen || n >= poly_usb_ev_stop_at) {
    return NULL;
  }
  poly_usb_ev_count = n + 1U;
  if ((ints & (USB_INTS_SETUP_REQ | USB_INTS_BUS_RESET)) ==
          (USB_INTS_SETUP_REQ | USB_INTS_BUS_RESET) &&
      poly_usb_ev_stop_at == UINT32_MAX) {
    poly_usb_ev_stop_at = n + POLY_USB_EV_AFTER_RACE;
  }
  volatile poly_usb_ev_t *e = &poly_usb_ev[n % POLY_USB_EV_MAX];
  e->t_us      = (uint32_t)chVTGetSystemTimeX();
  e->ints      = ints;
  e->bufstatus = bufstatus;
  e->st_before = (uint8_t)usbp->ep0state;
  e->bmrt = e->breq = 0U;
  e->wvalue = e->wlength = 0U;
  if (ints & USB_INTS_SETUP_REQ) {
    e->bmrt    = USB_DPSRAM->SETUPPACKET[0];
    e->breq    = USB_DPSRAM->SETUPPACKET[1];
    e->wvalue  = (uint16_t)(USB_DPSRAM->SETUPPACKET[2] | (USB_DPSRAM->SETUPPACKET[3] << 8));
    e->wlength = (uint16_t)(USB_DPSRAM->SETUPPACKET[6] | (USB_DPSRAM->SETUPPACKET[7] << 8));
  }
  return e;
}

static void poly_usb_ev_close(USBDriver *usbp, volatile poly_usb_ev_t *e) {
  if (e != NULL) {
    e->st_after = (uint8_t)usbp->ep0state;
    e->stalls   = (uint8_t)poly_usb_diag.ep0_stalls;
    e->addr     = (uint8_t)(USB->DEVADDRCTRL & 0x7FU);
  }
}

/* PolyKybd: count what one ISR pass saw. Runs before either flag is handled. */
static void poly_usb_diag_count(uint32_t ints) {
  const uint32_t now_ms = (uint32_t)TIME_I2MS(chVTGetSystemTimeX());

  if (ints & USB_INTS_SETUP_REQ) {
    poly_usb_diag.setups++;
  }
  if (ints & USB_INTS_BUS_RESET) {
    poly_usb_diag.bus_resets++;
    if (poly_usb_diag.first_reset_ms == 0U) {
      poly_usb_diag.first_reset_ms = now_ms;
    }
    poly_usb_diag.last_reset_ms = now_ms;
  }
  if ((ints & (USB_INTS_SETUP_REQ | USB_INTS_BUS_RESET)) ==
      (USB_INTS_SETUP_REQ | USB_INTS_BUS_RESET)) {
    poly_usb_diag.reset_with_setup++;
  }
}
#endif /* POLYKYBD_USB_RACE_DIAG */

#if defined(POLYKYBD_POWER_DIAG)
#include "poly_power_diag_usb.h"

volatile poly_power_diag_usb_t poly_power_diag_usb;

/* PolyKybd: count what one ISR pass saw (power diagnostic build only). */
static void poly_power_diag_count(uint32_t ints) {
  const uint32_t now_ms = (uint32_t)TIME_I2MS(chVTGetSystemTimeX());
  volatile poly_power_diag_usb_t *d = &poly_power_diag_usb;

  d->passes++;
  if (ints & USB_INTS_BUS_RESET) {
    d->bus_resets++;
    if (d->first_reset_ms == 0U) {
      d->first_reset_ms = now_ms ? now_ms : 1U;
    }
    d->last_reset_ms = now_ms;
  }
  if (ints & USB_INTS_DEV_SUSPEND) {
    d->suspends++;
    if (d->first_suspend_ms == 0U) {
      d->first_suspend_ms = now_ms ? now_ms : 1U;
    }
    d->last_suspend_ms = now_ms;
  }
  if (ints & USB_INTS_DEV_RESUME_FROM_HOST) {
    d->resumes++;
  }
  if (ints & USB_INTS_SETUP_REQ) {
    d->setups++;
  }
}
#endif /* POLYKYBD_POWER_DIAG */

/*===========================================================================*/
/* Driver interrupt handlers and threads.                                    */
/*===========================================================================*/

#if RP_USB_USE_USBD0 || defined(__DOXYGEN__)

/**
 * @brief   USB low priority interrupt handler.
 *
 * @isr
 */
OSAL_IRQ_HANDLER(RP_USBCTRL_IRQ_HANDLER) {
  OSAL_IRQ_PROLOGUE();

  USBDriver *usbp = &USBD1;
  uint32_t ints = USB->INTS;

#if defined(POLYKYBD_HIL)
  poly_usb_irq_at    = POLY_USB_NOW_US();
  poly_usb_sof_mixed = (ints & USB_INTS_DEV_SOF) && (ints & USB_INTS_BUFF_STATUS);
  if (ints & USB_INTS_DEV_SOF) {
    poly_usb_sof_at = poly_usb_irq_at;
  }
  if (poly_usb_trace_ep) {
    USB->INTE |= USB_INTE_DEV_SOF;
  }
#endif

#if defined(POLYKYBD_POWER_DIAG)
  poly_power_diag_count(ints);
#endif

#if defined(POLYKYBD_USB_RACE_DIAG)
  poly_usb_diag_count(ints);
  volatile poly_usb_ev_t *poly_ev = poly_usb_ev_open(usbp, ints);
#endif

#if defined(POLYKYBD_USB_RACE_DIAG) && defined(POLYKYBD_USB_LEGACY_RESET_ORDER)
  /* TEST ONLY: Contrib's original order, for the rig A/B comparison. */
  if (ints & USB_INTS_SETUP_REQ) {
    USB->CLR.SIESTATUS = USB_SIE_STATUS_SETUP_REC;

    reset_ep0(usbp);

    _usb_isr_invoke_setup_cb(usbp, 0);
    ints &= ~USB_INTS_SETUP_REQ;
  }
#endif

  /* PolyKybd: bus reset BEFORE setup (ChibiOS trunk r17878). When both are
     pending in one pass -- the interrupt was masked across a host reset and the
     SETUP that follows it, as a flash erase does -- handling the SETUP first
     arms the reply and then _usb_reset() rewinds the EP0 state machine under
     it, so the IN stage completes in USB_EP0_STP_WAITING and EP0 is STALLed.
     The SETUP was sent after the reset, so it must be handled after it. */
  if (ints & USB_INTS_BUS_RESET) {
    USB->CLR.SIESTATUS = USB_SIE_STATUS_BUS_RESET;

    _usb_reset(usbp);
  }

  /* USB setup packet handling. */
  if (ints & USB_INTS_SETUP_REQ) {
    USB->CLR.SIESTATUS = USB_SIE_STATUS_SETUP_REC;

    reset_ep0(usbp);

    _usb_isr_invoke_setup_cb(usbp, 0);
  }

  /* USB bus SUSPEND condition handling.*/
  if (ints & USB_INTS_DEV_SUSPEND) {
    USB->CLR.SIESTATUS = USB_SIE_STATUS_SUSPENDED;

    _usb_suspend(usbp);
  }

  /* Resume condition handling */
  if (ints & USB_INTS_DEV_RESUME_FROM_HOST) {
    USB->CLR.SIESTATUS = USB_SIE_STATUS_RESUME;

    _usb_wakeup(usbp);
  }

  /* SOF handling.*/
  if (ints & USB_INTS_DEV_SOF) {
    /* SOF interrupt was used to detect resume of the USB bus after issuing a
     * remote wake up of the host, therefore we disable it again. */
#if defined(POLYKYBD_HIL)
    if (usbp->config->sof_cb == NULL && !poly_usb_trace_ep) {
#else
    if (usbp->config->sof_cb == NULL) {
#endif
      USB->INTE &= ~USB_INTE_DEV_SOF;
    }
    if (usbp->state == USB_SUSPENDED) {
      _usb_wakeup(usbp);
    }

    _usb_isr_invoke_sof_cb(usbp);

    /* Clear SOF flag by reading SOF_RD */
    (void)USB->SOFRD;
  }

  /* Endpoint events handling.*/
  if (ints & USB_INTS_BUFF_STATUS) {
    uint32_t buf_status = USB->BUFSTATUS;
    uint32_t bit = 1U;
    for (uint8_t i = 0; buf_status && i < 32; i++) {
      if (buf_status & bit) {
        /* Clear flag */
        USB->CLR.BUFSTATUS = bit;
        /* Finish on the endpoint or transfer remained data */
        usb_serve_endpoint(&USBD1, i >> 1U, (i & 1U) == 0);

        buf_status &= ~bit;
      }
      bit <<= 1U;
    }
  }

#if RP_USB_USE_ERROR_DATA_SEQ_INTR == TRUE
  if (ints & USB_INTE_ERROR_DATA_SEQ) {
    USB->CLR.SIESTATUS = USB_SIE_STATUS_DATA_SEQ_ERROR;
  }
#endif /* RP_USB_USE_ERROR_DATA_SEQ_INTR */

#if defined(POLYKYBD_USB_RACE_DIAG)
  poly_usb_ev_close(usbp, poly_ev);
#endif

  OSAL_IRQ_EPILOGUE();
}

#endif /* RP_USB_USE_USBD0 */

/*===========================================================================*/
/* Driver exported functions.                                                */
/*===========================================================================*/

/**
 * @brief   Low level USB driver initialization.
 *
 * @notapi
 */
void usb_lld_init(void) {
#if RP_USB_USE_USBD0 == TRUE
  /* Driver initialization.*/
  usbObjectInit(&USBD1);

  /* Reset buffer offset. */
  USBD1.noffset = 0;
#endif
}

/**
 * @brief   Configures and activates the USB peripheral.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 *
 * @notapi
 */
void usb_lld_start(USBDriver *usbp) {
#if RP_USB_USE_USBD0 == TRUE
  if (&USBD1 == usbp) {
    if (usbp->state == USB_STOP) {
      /* Reset usb controller */
      hal_lld_peripheral_reset(RESETS_ALLREG_USBCTRL);
      hal_lld_peripheral_unreset(RESETS_ALLREG_USBCTRL);

      /* Clear any previos state in dpram and hw regs */
      memset(USB, 0, sizeof(*USB));
      memset(USB_DPSRAM, 0, sizeof(*USB_DPSRAM));

      /* Mux the controller to the onboard usb phy */
      USB->MUXING = USB_USB_MUXING_SOFTCON | USB_USB_MUXING_TO_PHY;

#if RP_USB_FORCE_VBUS_DETECT == TRUE
      /* Force VBUS detect so the device thinks it is plugged into a host */
      USB->PWR = USB_USB_PWR_VBUS_DETECT_OVERRIDE_EN | USB_USB_PWR_VBUS_DETECT;
#else
#if RP_USE_EXTERNAL_VBUS_DETECT == TRUE
      /* If VBUS is detected by pin without USB VBUS DET pin,
       * define usb_vbus_detect which returns true if VBUS is enabled.
       */
      if (usb_vbus_detect()) {
        USB->PWR = USB_USB_PWR_VBUS_DETECT_OVERRIDE_EN | USB_USB_PWR_VBUS_DETECT;
      }
#endif /* RP_USE_EXTERNAL_VBUS_DETECT */
#endif /* RP_USB_FORCE_VBUS_DETECT */

      /* Reset procedure enforced on driver start.*/
      usb_lld_reset(usbp);

      /* Enable the USB controller in device mode. */
      USB->MAINCTRL = USB_MAIN_CTRL_CONTROLLER_EN;

      /* Enable an interrupt per EP0 transaction */
      USB->SIECTRL = USB_SIE_CTRL_EP0_INT_1BUF;

      /* Enable interrupts */
      USB->INTE = USB_INTE_SETUP_REQ |
                  USB_INTE_DEV_RESUME_FROM_HOST |
                  USB_INTE_DEV_SUSPEND |
                  USB_INTE_BUS_RESET |
                  USB_INTE_BUFF_STATUS;

      if (usbp->config->sof_cb != NULL) {
        USB->INTE |= USB_INTE_DEV_SOF;
      }

#if RP_USB_USE_ERROR_DATA_SEQ_INTR == TRUE
      USB->INTE |= USB_INTE_ERROR_DATA_SEQ;
#endif /* RP_USB_USE_ERROR_DATA_SEQ_INTR */

      /* Enable USB interrupt. */
      nvicEnableVector(RP_USBCTRL_IRQ_NUMBER, RP_IRQ_USB0_PRIORITY);
    }
  }
#endif
}

/**
 * @brief   Deactivates the USB peripheral.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 *
 * @notapi
 */
void usb_lld_stop(USBDriver *usbp) {
#if RP_USB_USE_USBD0 == TRUE
  if (&USBD1 == usbp) {
    if (usbp->state != USB_STOP) {
      /* Disable USB interrupt */
      USB->INTE = 0;
      nvicDisableVector(RP_USBCTRL_IRQ_NUMBER);

      /* Disable controller */
      USB->CLR.MAINCTRL = USB_MAIN_CTRL_CONTROLLER_EN;
    }
  }
#endif
}

/**
 * @brief   USB low level reset routine.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 *
 * @notapi
 */
void usb_lld_reset(USBDriver *usbp) {
    /* EP0 initialization.*/
    usbp->epc[0] = &ep0config;
    usb_lld_init_endpoint(usbp, 0U);

    /* Reset device address. */
    USB->DEVADDRCTRL = 0U;

    /* Reset USB memory */
    usbp->noffset = 0U;

    /* Clear all non control endpoint registers */
    for (int ep = 1; ep < USB_MAX_ENDPOINTS; ep++) {
        EP_CTRL(ep).IN   = 0U;
        BUF_CTRL(ep).IN  = 0U;
        EP_CTRL(ep).OUT  = 0U;
        BUF_CTRL(ep).OUT = 0U;
    }
}

/**
 * @brief   Sets the USB address.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 *
 * @notapi
 */
void usb_lld_set_address(USBDriver *usbp) {
  /* Set address to hardware here. */
  USB->DEVADDRCTRL = USB_ADDR_ENDP0_ADDRESS_Msk & (usbp->address << USB_ADDR_ENDP0_ADDRESS_Pos);
}

/**
 * @brief   Enables an endpoint.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 * @param[in] ep        endpoint number
 *
 * @notapi
 */
void usb_lld_init_endpoint(USBDriver *usbp, usbep_t ep) {
    uint16_t                 buf_size;
    uint16_t                 buf_offset;
    uint32_t                 buf_ctrl;
    const USBEndpointConfig *epcp = usbp->epc[ep];

    if (ep == 0) {
        epcp->in_state->hw_buf    = (uint8_t *)&USB_DPSRAM->EP0BUF0;
        epcp->in_state->buf_size  = 64;
        epcp->in_state->next_pid  = 0U;
        epcp->out_state->hw_buf   = (uint8_t *)&USB_DPSRAM->EP0BUF0;
        epcp->out_state->buf_size = 64;
        epcp->out_state->next_pid = 0U;
        USB->SET.SIECTRL          = USB_EP_BUFFER_IRQ_EN;
        return;
    }

    if (epcp->in_state) {
        buf_ctrl                 = 0U;
        BUF_CTRL(ep).IN          = buf_ctrl;
        epcp->in_state->next_pid = 0U;

        if (epcp->ep_mode == USB_EP_MODE_TYPE_ISOC) {
            buf_size = usb_isochronous_buffer_size(epcp->in_maxsize);
            buf_ctrl |= usb_isochronous_buffer_mode(buf_size) << USB_BUFFER_DOUBLE_BUFFER_OFFSET_Pos;
        } else {
            buf_size = 64;
        }
        buf_offset               = usb_buffer_next_offset(usbp, buf_size, true);
        epcp->in_state->hw_buf   = (uint8_t *)&USB_DPSRAM->DATA[buf_offset];
        epcp->in_state->buf_size = buf_size;

        EP_CTRL(ep).IN  = USB_EP_EN | (epcp->ep_mode << USB_EP_TYPE_Pos) | ((uint8_t *)epcp->in_state->hw_buf - (uint8_t *)USB_DPSRAM);
        BUF_CTRL(ep).IN = buf_ctrl;
    }

    if (epcp->out_state) {
        buf_ctrl                  = 0U;
        BUF_CTRL(ep).OUT          = buf_ctrl;
        epcp->out_state->next_pid = 0U;

        if (epcp->ep_mode == USB_EP_MODE_TYPE_ISOC) {
            buf_size = usb_isochronous_buffer_size(epcp->in_maxsize);
            buf_ctrl |= usb_isochronous_buffer_mode(buf_size) << USB_BUFFER_DOUBLE_BUFFER_OFFSET_Pos;
        } else {
            buf_size = 64;
        }
        buf_offset                = usb_buffer_next_offset(usbp, buf_size, false);
        epcp->out_state->hw_buf   = (uint8_t *)&USB_DPSRAM->DATA[buf_offset];
        epcp->out_state->buf_size = buf_size;

        EP_CTRL(ep).OUT  = USB_EP_EN | (epcp->ep_mode << USB_EP_TYPE_Pos) | ((uint8_t *)epcp->out_state->hw_buf - (uint8_t *)USB_DPSRAM);
        BUF_CTRL(ep).OUT = buf_ctrl;
    }
}

/**
 * @brief   Disables all the active endpoints except the endpoint zero.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 *
 * @notapi
 */
void usb_lld_disable_endpoints(USBDriver *usbp) {
  for (uint8_t ep = 1; ep <= USB_ENDOPOINTS_NUMBER; ep++) {
    EP_CTRL(ep).IN &= ~USB_EP_EN;
    EP_CTRL(ep).OUT &= ~USB_EP_EN;
  }
}

/**
 * @brief   Returns the status of an OUT endpoint.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 * @param[in] ep        endpoint number
 * @return              The endpoint status.
 * @retval EP_STATUS_DISABLED The endpoint is not active.
 * @retval EP_STATUS_STALLED  The endpoint is stalled.
 * @retval EP_STATUS_ACTIVE   The endpoint is active.
 *
 * @notapi
 */
usbepstatus_t usb_lld_get_status_out(USBDriver *usbp, usbep_t ep) {
  if (BUF_CTRL(ep).OUT & USB_BUFFER_STALL) {
    return EP_STATUS_STALLED;
  }
  if (EP_CTRL(ep).OUT & USB_EP_EN) {
    return EP_STATUS_ACTIVE;
  }
  return EP_STATUS_DISABLED;
}

/**
 * @brief   Returns the status of an IN endpoint.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 * @param[in] ep        endpoint number
 * @return              The endpoint status.
 * @retval EP_STATUS_DISABLED The endpoint is not active.
 * @retval EP_STATUS_STALLED  The endpoint is stalled.
 * @retval EP_STATUS_ACTIVE   The endpoint is active.
 *
 * @notapi
 */
usbepstatus_t usb_lld_get_status_in(USBDriver *usbp, usbep_t ep) {
  if (BUF_CTRL(ep).IN & USB_BUFFER_STALL) {
    return EP_STATUS_STALLED;
  }
  if (EP_CTRL(ep).IN & USB_EP_EN) {
    return EP_STATUS_ACTIVE;
  }
  return EP_STATUS_DISABLED;
}

/**
 * @brief   Reads a setup packet from the dedicated packet buffer.
 * @details This function must be invoked in the context of the @p setup_cb
 *          callback in order to read the received setup packet.
 * @pre     In order to use this function the endpoint must have been
 *          initialized as a control endpoint.
 * @post    The endpoint is ready to accept another packet.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 * @param[in] ep        endpoint number
 * @param[out] buf      buffer where to copy the packet data
 *
 * @notapi
 */
void usb_lld_read_setup(USBDriver *usbp, usbep_t ep, uint8_t *buf) {
  (void)usbp;
  (void)ep;
  /* Copy data from hardware buffer to user buffer */
  memcpy((void *)buf, (void *)USB_DPSRAM->SETUPPACKET, 8);
}

/**
 * @brief   Starts a receive operation on an OUT endpoint.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 * @param[in] ep        endpoint number
 *
 * @notapi
 */
void usb_lld_start_out(USBDriver *usbp, usbep_t ep) {
  USBOutEndpointState *oesp = usbp->epc[ep]->out_state;

  /* Transfer initialization.*/
  if (oesp->rxsize == 0U) {
    /* Special case for zero sized packets.*/
    oesp->rxpkts = 1U;
  } else {
    oesp->rxpkts = (uint16_t)((oesp->rxsize + usbp->epc[ep]->out_maxsize - 1) /
                             usbp->epc[ep]->out_maxsize);
  }

  usb_prepare_out_ep(usbp, ep);
}

/**
 * @brief   Starts a transmit operation on an IN endpoint.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 * @param[in] ep        endpoint number
 *
 * @notapi
 */
void usb_lld_start_in(USBDriver *usbp, usbep_t ep) {
  USBInEndpointState *iesp = usbp->epc[ep]->in_state;
  iesp->txlast = 0;

  /* Prepare IN endpoint. */
  usb_prepare_in_ep(usbp, ep);
}

/**
 * @brief   Brings an OUT endpoint in the stalled state.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 * @param[in] ep        endpoint number
 *
 * @notapi
 */
void usb_lld_stall_out(USBDriver *usbp, usbep_t ep) {
    if (ep == 0) {
        USB->SET.EPSTALLARM = USB_EP_STALL_ARM_EP0_OUT;
#if defined(POLYKYBD_USB_RACE_DIAG)
        poly_usb_diag.ep0_stalls++;
#endif
    }
    BUF_CTRL(ep).OUT |= USB_BUFFER_STALL;
}

/**
 * @brief   Brings an IN endpoint in the stalled state.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 * @param[in] ep        endpoint number
 *
 * @notapi
 */
void usb_lld_stall_in(USBDriver *usbp, usbep_t ep) {
    if (ep == 0) {
        USB->SET.EPSTALLARM = USB_EP_STALL_ARM_EP0_IN;
#if defined(POLYKYBD_USB_RACE_DIAG)
        poly_usb_diag.ep0_stalls++;
#endif
    }
    BUF_CTRL(ep).IN |= USB_BUFFER_STALL;
}

/**
 * @brief   Brings an OUT endpoint in the active state.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 * @param[in] ep        endpoint number
 *
 * @notapi
 */
void usb_lld_clear_out(USBDriver *usbp, usbep_t ep) {
    if (ep > 0) {
        BUF_CTRL(ep).OUT &= ~USB_BUFFER_STALL;
    }
    usbp->epc[ep]->out_state->next_pid = 0U;
}

/**
 * @brief   Brings an IN endpoint in the active state.
 *
 * @param[in] usbp      pointer to the @p USBDriver object
 * @param[in] ep        endpoint number
 *
 * @notapi
 */
void usb_lld_clear_in(USBDriver *usbp, usbep_t ep) {
    if (ep > 0) {
        BUF_CTRL(ep).IN &= ~USB_BUFFER_STALL;
    }
    usbp->epc[ep]->in_state->next_pid = 0U;
}

#endif /* HAL_USE_USB == TRUE */

/** @} */

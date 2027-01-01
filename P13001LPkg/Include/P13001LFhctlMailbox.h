/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef P13001L_FHCTL_MAILBOX_H
#define P13001L_FHCTL_MAILBOX_H

#include <stdint.h>
#include "P13001LClockData.h"

#define P13001L_FHCTL_GET_TRANSACTION_ID 0x2005U
#define P13001L_FHCTL_GENERAL_DFS        0x1006U
#define P13001L_MFG_POSTDIV_ADDRESS     0x1000C26CU
#define P13001L_MFG_POSTDIV_BYTES       4U

/* Name, physical base, length, and Memory32Fixed write permission. */
#define P13001L_FHCTL_RESOURCES(Resource) \
  Resource (Tx, P13001L_FHCTL_TX, 4U * P13001L_FHCTL_TX_WORDS, 1) \
  Resource (Rx, P13001L_FHCTL_RX, 4U, 0) \
  Resource (Send, P13001L_FHCTL_SEND, 4U, 0) \
  Resource (Set, P13001L_FHCTL_SET, 4U, 1) \
  Resource (Clear, P13001L_FHCTL_CLEAR, 4U, 1) \
  Resource (Receive, P13001L_FHCTL_RECEIVE, 4U, 0)

typedef struct {
  const void *Context;
  uint32_t (*Read)(const void *Context, uint32_t Address);
  void (*Write)(const void *Context, uint32_t Address, uint32_t Value);
  void (*Stall)(const void *Context, uint32_t Microseconds);
} P13001L_FHCTL_IO;

typedef enum {
  P13001LFhctlOk,
  P13001LFhctlBusy,
  P13001LFhctlIoError,
  P13001LFhctlTimeout
} P13001L_FHCTL_RESULT;

/* Only submission needs to be atomic with the caller's idle-queue check.
   The caller owns serialization and the target PLL until completion. */
static inline P13001L_FHCTL_RESULT
P13001LFhctlSubmit (
  const P13001L_FHCTL_IO *Io, const uint32_t Request[P13001L_FHCTL_TX_WORDS]
  )
{
  uint32_t Send = Io->Read (Io->Context, P13001L_FHCTL_SEND);
  uint32_t Receive = Io->Read (Io->Context, P13001L_FHCTL_RECEIVE);

  if (Send == UINT32_MAX || Receive == UINT32_MAX) {
    return P13001LFhctlIoError;
  }
  if ((Send & P13001L_FHCTL_TX_MASK) != 0 || (Receive & P13001L_FHCTL_RX_MASK) != 0) {
    return P13001LFhctlBusy;
  }

  for (uint32_t Word = 0; Word < P13001L_FHCTL_TX_WORDS; ++Word) {
    Io->Write (Io->Context, P13001L_FHCTL_TX + Word * 4U, Request[Word]);
  }
  Io->Write (Io->Context, P13001L_FHCTL_SET, P13001L_FHCTL_TX_MASK);
  return P13001LFhctlOk;
}

static inline P13001L_FHCTL_RESULT
P13001LFhctlTryReceive (const P13001L_FHCTL_IO *Io, uint32_t *Response)
{
  const uint32_t Send = Io->Read (Io->Context, P13001L_FHCTL_SEND);
  const uint32_t Receive = Io->Read (Io->Context, P13001L_FHCTL_RECEIVE);
  if (Send == UINT32_MAX || Receive == UINT32_MAX) {
    return P13001LFhctlIoError;
  }
  if ((Send & P13001L_FHCTL_TX_MASK) != 0 || (Receive & P13001L_FHCTL_RX_MASK) == 0) {
    return P13001LFhctlBusy;
  }
  const uint32_t Reply = Io->Read (Io->Context, P13001L_FHCTL_RX);
  Io->Write (Io->Context, P13001L_FHCTL_CLEAR, P13001L_FHCTL_RX_MASK);
  if (Reply > UINT8_MAX || (Io->Read (Io->Context, P13001L_FHCTL_RECEIVE) & P13001L_FHCTL_RX_MASK) != 0) {
    return P13001LFhctlIoError;
  }
  *Response = Reply;
  return P13001LFhctlOk;
}

/* A late acknowledgement still belongs to the timed-out request. */
static inline P13001L_FHCTL_RESULT
P13001LFhctlWait (const P13001L_FHCTL_IO *Io, uint32_t *Response)
{
  for (uint32_t Poll = 0; Poll < 1000U; ++Poll) {
    const P13001L_FHCTL_RESULT Result = P13001LFhctlTryReceive (Io, Response);
    if (Result != P13001LFhctlBusy) {
      return Result;
    }
    Io->Stall (Io->Context, 10U);
  }
  return P13001LFhctlTimeout;
}

static inline P13001L_FHCTL_RESULT
P13001LFhctlExchange (
  const P13001L_FHCTL_IO *Io, const uint32_t Request[P13001L_FHCTL_TX_WORDS],
  uint32_t *Response
  )
{
  const P13001L_FHCTL_RESULT Result = P13001LFhctlSubmit (Io, Request);
  return Result == P13001LFhctlOk ? P13001LFhctlWait (Io, Response) : Result;
}

#endif

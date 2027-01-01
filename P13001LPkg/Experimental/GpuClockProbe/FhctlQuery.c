/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "FhctlQuery.h"
#include "P13001LFhctlMailbox.h"

#define FHCTL_SSC_DISABLE 0x1005U

STATIC uint32_t
ReadMailbox (CONST VOID *Context, uint32_t Address)
{
  CONST GPU_CLOCK_IO *Io = Context;
  return Io->Read (Io->Context, Address);
}

STATIC VOID
WriteMailbox (CONST VOID *Context, uint32_t Address, uint32_t Value)
{
  CONST GPU_CLOCK_IO *Io = Context;
  Io->Write (Io->Context, Address, Value);
}

STATIC VOID
StallMailbox (CONST VOID *Context, uint32_t Microseconds)
{
  CONST GPU_CLOCK_IO *Io = Context;
  Io->Stall (Io->Context, Microseconds);
}

STATIC EFI_STATUS
ExchangeFhctl (
  CONST GPU_CLOCK_IO *Io,
  CONST UINT32 Request[P13001L_FHCTL_TX_WORDS],
  UINT32 *Response
  )
{
  CONST P13001L_FHCTL_IO Mailbox = { Io, ReadMailbox, WriteMailbox, StallMailbox };

  switch (P13001LFhctlExchange (&Mailbox, Request, Response)) {
    case P13001LFhctlOk:
      return EFI_SUCCESS;
    case P13001LFhctlBusy:
      return EFI_NOT_READY;
    case P13001LFhctlTimeout:
      return EFI_TIMEOUT;
    default:
      return EFI_DEVICE_ERROR;
  }
}

EFI_STATUS
P13001LQueryFhctlTransactionId (CONST GPU_CLOCK_IO *Io, UINT32 *TransactionId)
{
  CONST UINT32 Request[P13001L_FHCTL_TX_WORDS] = { P13001L_FHCTL_GET_TRANSACTION_ID };

  return ExchangeFhctl (Io, Request, TransactionId);
}

EFI_STATUS
P13001LHopFhctlMfgPcw (
  CONST GPU_CLOCK_IO *Io, UINT32 Rate, UINT8 TransactionId, UINT32 *Readback
  )
{
  UINT32 Response;
  EFI_STATUS Status;
  UINT32 Current = Io->Read (Io->Context, MFGPLL_CON1);
  CONST UINT32 Expected = (Current & PLL_POSTDIV_MASK) | (Rate & PLL_PCW_MASK);
  CONST UINT32 Request[P13001L_FHCTL_TX_WORDS] = {
    [0] = P13001L_FHCTL_GENERAL_DFS,
    [1] = P13001L_FHCTL_PLL_ID,
    [2] = Rate & PLL_PCW_MASK,
    [3] = (Rate & PLL_POSTDIV_MASK) >> PLL_POSTDIV_SHIFT,
    [8] = TransactionId,
  };

  /* Stock MCUPM dispatches only the ID and PCW. The AP owns the divider,
     so retain the divider that was active at submission. */
  if (Current == MAX_UINT32 ||
      (Rate & ~PLL_RATE_MASK) != 0 || (Rate & PLL_PCW_MASK) == 0) {
    return EFI_INVALID_PARAMETER;
  }
  Status = ExchangeFhctl (Io, Request, &Response);
  if (EFI_ERROR (Status)) {
    return Status;
  }
  Current = Io->Read (Io->Context, MFGPLL_CON1);
  if (Response != TransactionId || Current == MAX_UINT32 ||
      (Current & PLL_RATE_MASK) != Expected) {
    return EFI_PROTOCOL_ERROR;
  }
  *Readback = Current;
  return EFI_SUCCESS;
}

EFI_STATUS
P13001LDisableFhctlMfgSsc (CONST GPU_CLOCK_IO *Io, UINT8 TransactionId)
{
  CONST UINT32 Request[P13001L_FHCTL_TX_WORDS] = {
    [0] = FHCTL_SSC_DISABLE,
    [1] = P13001L_FHCTL_PLL_ID,
    [8] = TransactionId,
  };
  UINT32 Response;
  EFI_STATUS Status = ExchangeFhctl (Io, Request, &Response);
  if (EFI_ERROR (Status)) {
    return Status;
  }
  return Response == TransactionId ? EFI_SUCCESS : EFI_PROTOCOL_ERROR;
}

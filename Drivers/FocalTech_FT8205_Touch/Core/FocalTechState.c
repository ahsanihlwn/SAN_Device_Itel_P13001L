/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "FocalTechState.h"

FT8205_TOUCH_RESULT
FocalTechTouchApplyFrame(FT8205_TOUCH_STATE *State, const FT8205_TOUCH_FRAME *Frame,
                   FT8205_TOUCH_CHANGES *Changes)
{
  FT8205_TOUCH_STATE Next;
  FT8205_TOUCH_CHANGES Out = {0};
  uint16_t Seen = 0, Active = 0, Bit, Missing;
  unsigned I;

  if (State == NULL || Frame == NULL || Changes == NULL) return FT8205_TOUCH_ARGUMENT;
  if (Frame->Protocol == 0x0bu) return FT8205_TOUCH_PEN;
  if (Frame->Protocol != 0 && Frame->Protocol != 2) return FT8205_TOUCH_UNSUPPORTED;
  if (Frame->Count == 0 || Frame->Count > FT8205_TOUCH_MAX_CONTACTS ||
      Frame->HeaderCount > FT8205_TOUCH_MAX_CONTACTS ||
      (Frame->Protocol == 2 && (Frame->HeaderCount == 0 || Frame->Count != Frame->HeaderCount)) ||
      (State->ActiveMask & ~((1u << FT8205_TOUCH_MAX_CONTACTS) - 1u)) != 0)
    return FT8205_TOUCH_COUNT;
  Next = *State;
  for (I = 0; I < Frame->Count; ++I) {
    const FT8205_TOUCH_CONTACT *Contact = &Frame->Contacts[I];
    if (Contact->Id >= FT8205_TOUCH_MAX_CONTACTS) return FT8205_TOUCH_ID;
    Bit = (uint16_t)(1u << Contact->Id);
    if ((Seen & Bit) != 0) return FT8205_TOUCH_DUPLICATE;
    if (Contact->Event > 2u) return FT8205_TOUCH_EVENT;
    Seen |= Bit;
    if (Contact->Event != 1u) Active |= Bit;
  }
  if (Seen != Frame->SeenMask || Active != Frame->ActiveMask ||
      (Frame->Protocol == 0 && Frame->HeaderCount == 0 && Active != 0)) return FT8205_TOUCH_COUNT;

  for (I = 0; I < Frame->Count; ++I) {
    const FT8205_TOUCH_CONTACT *Contact = &Frame->Contacts[I];
    Bit = (uint16_t)(1u << Contact->Id);
    if (Contact->Event == 1u && (State->ActiveMask & Bit) == 0) continue;
    Out.Events[Out.Count].Kind = Contact->Event == 1u ? FT8205_TOUCH_UP :
      ((State->ActiveMask & Bit) ? FT8205_TOUCH_MOVE : FT8205_TOUCH_DOWN);
    Out.Events[Out.Count++].Contact = *Contact;
    if (Contact->Event != 1u) Next.Last[Contact->Id] = *Contact;
  }
  Missing = (uint16_t)(State->ActiveMask & ~Active & ~Seen);
  for (I = 0; I < FT8205_TOUCH_MAX_CONTACTS; ++I) {
    Bit = (uint16_t)(1u << I);
    if ((Missing & Bit) == 0) continue;
    Out.Events[Out.Count].Kind = FT8205_TOUCH_UP;
    Out.Events[Out.Count].Contact = State->Last[I];
    Out.Events[Out.Count++].Contact.Event = 1;
  }
  Next.ActiveMask = Active;
  *State = Next;
  *Changes = Out;
  return FT8205_TOUCH_OK;
}

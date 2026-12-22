/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Framing recovered from supplied mid_uart_dock.ko tr_interrupt: a length byte,
 * report ID, then payload. ID 1 carries an eight-byte USB boot keyboard report.
 * ID 2 is a pointer report; other reports are consumed without inventing keys.
 */
#include "DockKeys.h"

static int Held(const DK_U8 *Keys, DK_U8 Key) {
  unsigned I;
  for (I = 0; I < 6; ++I) if (Keys[I] == Key) return 1;
  return 0;
}

static int Translate(DOCK_KEYS *S, DK_U8 Key, DOCK_EMIT Emit, void *Context) {
  DK_U16 U = 0, Scan = 0;
  int Shift = (S->Modifiers & 0x22) != 0;
  if (Key >= 4 && Key <= 29) {
    U = (DK_U16)('a' + Key - 4);
    if (S->Modifiers & 0x11) U = (DK_U16)(Key - 3);
    else if (Shift != ((S->Toggles & 4) != 0)) U -= 'a' - 'A';
  } else if (Key >= 30 && Key <= 39) {
    U = (DK_U16)(Shift ? "!@#$%^&*()"[Key - 30] : "1234567890"[Key - 30]);
  } else if (Key >= 58 && Key <= 69) {
    Scan = (DK_U16)(0x0b + Key - 58);
  } else if (Key >= 89 && Key <= 99) {
    if (S->Toggles & 2) U = Key <= 97 ? (DK_U16)('1' + Key - 89) : Key == 98 ? '0' : '.';
    else {
      static const DK_U8 Navigation[11] = {6,2,10,4,0,3,5,1,9,7,8};
      Scan = Navigation[Key - 89];
    }
  } else {
    switch (Key) {
    case 40: case 88: U = 13; break;
    case 41: Scan = 0x17; break;
    case 42: U = 8; break;
    case 43: U = 9; break;
    case 44: U = ' '; break;
    case 45: U = Shift ? '_' : '-'; break;
    case 46: U = Shift ? '+' : '='; break;
    case 47: U = Shift ? '{' : '['; break;
    case 48: U = Shift ? '}' : ']'; break;
    case 49: U = Shift ? '|' : '\\'; break;
    case 50: U = Shift ? '~' : '#'; break;
    case 51: U = Shift ? ':' : ';'; break;
    case 52: U = Shift ? '"' : '\''; break;
    case 53: U = Shift ? '~' : '`'; break;
    case 54: U = Shift ? '<' : ','; break;
    case 55: U = Shift ? '>' : '.'; break;
    case 56: U = Shift ? '?' : '/'; break;
    case 72: Scan = 0x48; break;
    case 73: Scan = 7; break;
    case 74: Scan = 5; break;
    case 75: Scan = 9; break;
    case 76: Scan = 8; break;
    case 77: Scan = 6; break;
    case 78: Scan = 10; break;
    case 79: Scan = 3; break;
    case 80: Scan = 4; break;
    case 81: Scan = 2; break;
    case 82: Scan = 1; break;
    case 84: U = '/'; break;
    case 85: U = '*'; break;
    case 86: U = '-'; break;
    case 87: U = '+'; break;
    case 103: U = '='; break;
    default: break;
    }
  }
  if (!U && !Scan) return 0;
  Emit(Context, Scan, U, S->Modifiers, S->Toggles);
  return 1;
}

void DockKeysReset(DOCK_KEYS *S) {
  unsigned I;
  DK_U8 *B = (DK_U8 *)S;
  for (I = 0; I < sizeof(*S); ++I) B[I] = 0;
  S->Toggles = 2;
}

void DockKeysFeed(DOCK_KEYS *S, DK_U8 Byte, DK_U64 Now, DOCK_EMIT Emit, void *Context) {
  unsigned I, J;
  const DK_U8 *New;
  if (S->Count && Now - S->LastByteMs > 30) S->Count = 0;
  S->LastByteMs = Now;
  if (!S->Count && (!Byte || Byte > 9)) return;
  S->Packet[S->Count++] = Byte;
  if (S->Count != (unsigned)S->Packet[0] + 1) return;
  S->Count = 0;
  if (S->Packet[0] != 9 || S->Packet[1] != 1) return;
  ++S->Reports;
  S->Modifiers = S->Packet[2];
  New = S->Packet + 4;
  /* HID rollover reports cannot establish a new key set. */
  for (I = 0; I < 6; ++I) if (New[I] >= 1 && New[I] <= 3) return;
  if (S->Repeat && !Held(New, S->Repeat)) S->Repeat = 0;
  for (I = 0; I < 6; ++I) {
    DK_U8 K = New[I];
    if (K < 4 || Held(S->Keys, K)) continue;
    for (J = 0; J < I; ++J) if (New[J] == K) break;
    if (J != I) continue;
    if (K == 57) S->Toggles ^= 4;
    else if (K == 71) S->Toggles ^= 1;
    else if (K == 83) S->Toggles ^= 2;
    else if (Translate(S, K, Emit, Context)) {
      S->Repeat = K; S->RepeatMs = Now + 500;
    }
  }
  for (I = 0; I < 6; ++I) S->Keys[I] = New[I];
}

void DockKeysTick(DOCK_KEYS *S, DK_U64 Now, DOCK_EMIT Emit, void *Context) {
  if (S->Repeat && Now >= S->RepeatMs) {
    Translate(S, S->Repeat, Emit, Context);
    S->RepeatMs = Now + 33;
  }
}

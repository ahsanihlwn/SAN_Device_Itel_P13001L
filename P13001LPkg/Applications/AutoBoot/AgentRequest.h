/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef SAN_I_AGENT_REQUEST_H
#define SAN_I_AGENT_REQUEST_H
/* Match an explicit PC request across polls; no allocation or I/O. */
typedef struct { unsigned int Matched; } SAN_AGENT_REQUEST;
static int SanAgentFeed(SAN_AGENT_REQUEST *State, unsigned int Ch) {
  static const char Token[] = "@SAN1AGENT!";
  if (Ch == (unsigned char)Token[State->Matched]) {
    State->Matched++;
    if (Token[State->Matched] == 0) { State->Matched = 0; return 1; }
  } else {
    State->Matched = (Ch == (unsigned char)Token[0]) ? 1u : 0u;
  }
  return 0;
}
#endif

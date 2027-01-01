/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Reuse the native-tested recovery transport in this isolated candidate. */
#include "../../Applications/TouchRecover/TouchRecoverBridge.c"
#include "../../Library/FocalTechFrameLib/FocalTechFrame.h"

int TouchBootReadIdentity(int (*read)(void *,unsigned int,unsigned int *),
 int (*write)(void *,unsigned int,unsigned int),void (*stall)(void *,unsigned int),
 int (*progress)(void *),unsigned char *id,unsigned char *version) {
 CONTEXT c;
 if(!read || !write || !stall || !progress || !id || !version) return 0;
 c.Spi=(P13_SPI_PROBE_IO){read,write,stall,0};c.Progress=progress;
 c.LastCommand=0;c.Completed=0;
 c.Wire=(P13_FTS_RECOVERY_WIRE){&c,Exchange,Stall,Tx,Rx,sizeof(Tx)};
 return Read(&c,0xa3,id,1) && Read(&c,0xa6,version,1);
}

static int TouchPollProgress(void *Context) {
 (void)Context;
 return 1;
}

int TouchBootReadFrame(
 int (*read)(void *,unsigned int,unsigned int *),
 int (*write)(void *,unsigned int,unsigned int),
 void (*stall)(void *,unsigned int),
 unsigned char *outActive,
 unsigned short *outX,
 unsigned short *outY
) {
 P13_SPI_PROBE_IO io;
 uint8_t tx[P13_TOUCH_SPI_FRAME_TRANSFER];
 uint8_t rx[P13_TOUCH_SPI_FRAME_TRANSFER];
 P13_TOUCH_FRAME frame;
 P13_SPI_PROBE_RESULT sr;
 P13_TOUCH_RESULT tr;
 unsigned i;
 if (!read || !write || !stall || !outActive || !outX || !outY) return 0;
 io.Read = read;
 io.Write = write;
 io.Stall = stall;
 io.Context = 0;
 for (i = 0; i < sizeof(rx); ++i) rx[i] = 0;
 if (P13TouchBuildFrameRequest(tx, sizeof(tx)) != P13_TOUCH_OK) return 0;
 sr = P13SpiLongTransfer(&io, tx, rx, (uint32_t)sizeof(tx), TouchPollProgress);
 if (sr != P13_SPI_PROBE_OK) return 0;
 tr = P13TouchParseFrameResponse(rx, sizeof(rx), &frame);
 if (tr == P13_TOUCH_OK) {
  for (i = 0; i < frame.Count; ++i) {
   if (frame.Contacts[i].Event == 0u || frame.Contacts[i].Event == 2u) {
    *outActive = 1u;
    *outX = frame.Contacts[i].X;
    *outY = frame.Contacts[i].Y;
    return 1;
   }
  }
  *outActive = 0u;
  return 1;
 }
 if (tr == P13_TOUCH_UNSUPPORTED &&
     rx[8] == 0xffu && rx[9] == 0xffu && rx[10] == 0xffu && rx[11] == 0xffu) {
  *outActive = 0u;
  return 1;
 }
 return 0;
}

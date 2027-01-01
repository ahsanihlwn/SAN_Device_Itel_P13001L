/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include "UsbCdcDetach.h"
int P13CdcDetachDevice(const P13_CDC_DETACH_IO *io){uint8_t power;
 if(!io||!io->valid||!io->read8||!io->read16||!io->read32||!io->write8||
    !io->write16||!io->write32||!io->barrier||io->valid(io->context)!=1)return 0;
 if(io->read8(io->context,0x60)&0x04u)return 0;
 power=io->read8(io->context,1);
 if(io->valid(io->context)!=1)return 0;
 io->write8(io->context,1,(uint8_t)(power&~0x40u));
 if(io->valid(io->context)!=1)return 0;
 io->write16(io->context,6,0);io->write16(io->context,8,0);
 io->write8(io->context,0x0b,0);io->write32(io->context,0xa4,0);
 io->barrier(io->context);
 if(io->valid(io->context)!=1)return 0;
 return !(io->read8(io->context,1)&0x40u)&&!io->read16(io->context,6)&&
  !io->read16(io->context,8)&&!io->read8(io->context,0x0b)&&!io->read32(io->context,0xa4)&&
  io->valid(io->context)==1;
}

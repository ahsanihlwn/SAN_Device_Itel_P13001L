/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <Guid/Acpi.h>
#include <Guid/SmBios.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/UefiLib.h>
#include "PlatformTablesDiag.h"

STATIC UINT32 U32(CONST VOID *P) { return ReadUnaligned32((CONST UINT32 *)P); }
STATIC UINT64 U64(CONST VOID *P) { return ReadUnaligned64((CONST UINT64 *)P); }
STATIC BOOLEAN Sum(CONST UINT8 *P,UINTN N) { UINT8 S=0;while (N--) S+=*P++;return S==0; }
STATIC BOOLEAN AcpiHeader(CONST UINT8 *P) { return P!=NULL && U32(P+4)>=36 && U32(P+4)<0x100000 && Sum(P,U32(P+4)); }

EFI_STATUS EFIAPI UefiMain(EFI_HANDLE Image,EFI_SYSTEM_TABLE *Table) {
  EFI_GUID DiagGuid=P13001L_PLATFORM_TABLES_GUID;
  P13001L_PLATFORM_TABLES_DIAG *Diag;
  UINT8 *Rsdp=NULL,*Xsdt,*P,*Fadt=NULL,*Madt=NULL,*Gtdt=NULL,*Dsdt,*Sm=NULL,*End,*Next;
  UINTN I,N,Cpu=0,Types=0,Structures=0;
  UINT32 Offset,Length; UINT64 Mask=0,Mpidr; BOOLEAN Good=TRUE,Dist=FALSE,Redist=FALSE;
  EFI_STATUS Status;
  (VOID)Image;(VOID)Table;
  Print(L"P13001L core platform table check R28\r\n");
  Status=EfiGetSystemConfigurationTable(&DiagGuid,(VOID **)&Diag);
  if (EFI_ERROR(Status) || Diag->Version!=1 || Diag->Size!=sizeof(*Diag)) {
    Print(L"Platform installer diagnostic absent\r\n");return EFI_NOT_FOUND;
  }
  Print(L"CONTRACT %r ACPI %r (%u) SMBIOS %r (%u) MPIDR %lx FREQ %lu\r\n",
    Diag->Contract,Diag->Acpi,Diag->AcpiCount,Diag->Smbios,Diag->SmbiosCount,Diag->Mpidr,Diag->Frequency);
  if (EFI_ERROR(Diag->Contract) || EFI_ERROR(Diag->Acpi) || EFI_ERROR(Diag->Smbios)) return EFI_UNSUPPORTED;
  Status=EfiGetSystemConfigurationTable(&gEfiAcpiTableGuid,(VOID **)&Rsdp);
  if (EFI_ERROR(Status) || CompareMem(Rsdp,"RSD PTR ",8) || Rsdp[15]<2 || U32(Rsdp+20)!=36 ||
      !Sum(Rsdp,20) || !Sum(Rsdp,36)) {Print(L"RSDP invalid\r\n");return EFI_COMPROMISED_DATA;}
  Xsdt=(VOID *)(UINTN)U64(Rsdp+24);
  if (!AcpiHeader(Xsdt) || CompareMem(Xsdt,"XSDT",4) || U32(Xsdt+4)>4096 || ((U32(Xsdt+4)-36)%8)) return EFI_COMPROMISED_DATA;
  N=(U32(Xsdt+4)-36)/8;
  for (I=0; I<N; ++I) {
    P=(VOID *)(UINTN)U64(Xsdt+36+I*8);
    if (!AcpiHeader(P)) {Good=FALSE;continue;}
    Print(L"ACPI %c%c%c%c length %u checksum PASS\r\n",P[0],P[1],P[2],P[3],U32(P+4));
    if (!CompareMem(P,"FACP",4)) {if (Fadt) Good=FALSE;Fadt=P;}
    if (!CompareMem(P,"APIC",4)) {if (Madt) Good=FALSE;Madt=P;}
    if (!CompareMem(P,"GTDT",4)) {if (Gtdt) Good=FALSE;Gtdt=P;}
  }
  if (!Fadt || !Madt || !Gtdt || U32(Fadt+4)<276 || U32(Madt+4)<44 || U32(Gtdt+4)<96) return EFI_COMPROMISED_DATA;
  Dsdt=(VOID *)(UINTN)U64(Fadt+140);
  if (!AcpiHeader(Dsdt) || CompareMem(Dsdt,"DSDT",4) || !(U32(Fadt+112)&BIT20) ||
      !(Fadt[129]&1) || (Fadt[129]&2)) Good=FALSE;
  for (Offset=44; Offset+2<=U32(Madt+4); Offset+=Length) {
    P=Madt+Offset;Length=P[1];
    if (Length<2 || Length>U32(Madt+4)-Offset) {Good=FALSE;break;}
    if (P[0]==11) {
      if (Length<80 || !(U32(P+12)&1)) {Good=FALSE;continue;}
      Mpidr=U64(P+68);
      if ((Cpu==0 && Mpidr!=0) || (Mpidr&255) || Mpidr>0x700 || (Mask&(1ULL<<(Mpidr>>8))) || U32(P+8)!=(Mpidr>>8)) Good=FALSE;
      else Mask|=1ULL<<(Mpidr>>8);
      ++Cpu;
    } else if (P[0]==12) Dist=(BOOLEAN)(Length>=24 && U64(P+8)==0xc000000 && P[20]==3);
    else if (P[0]==14) Redist=(BOOLEAN)(Length>=16 && U64(P+4)==0xc040000 && U32(P+12)==0x200000);
  }
  if (Offset!=U32(Madt+4) || Cpu!=8 || Mask!=255 || !Dist || !Redist) Good=FALSE;
  if (U32(Gtdt+48)!=29 || U32(Gtdt+56)!=30 || U32(Gtdt+64)!=27 || U32(Gtdt+72)!=26) Good=FALSE;
  Print(L"DSDT linkage / PSCI / GICv3 CPUs %u mask %lx / timer GSIVs: %s\r\n",(UINT32)Cpu,Mask,Good ? L"PASS" : L"FAIL");
  Status=EfiGetSystemConfigurationTable(&gEfiSmbios3TableGuid,(VOID **)&Sm);
  if (EFI_ERROR(Status) || CompareMem(Sm,"_SM3_",5) || Sm[6]!=24 || !Sum(Sm,24) || U32(Sm+12)>0x100000) return EFI_COMPROMISED_DATA;
  P=(VOID *)(UINTN)U64(Sm+16);End=P+U32(Sm+12);
  while (P+4<=End && Structures<1024) {
    if (P[1]<4 || P[1]>(UINTN)(End-P)) {Good=FALSE;break;}
    if (P[0]==0) Types|=1;
    if (P[0]==1) Types|=2;
    if (P[0]==4) {Types|=4;if (P[1]<48 || P[35]!=8 || P[36]!=8 || P[37]!=8) Good=FALSE;}
    ++Structures;
    Next=P+P[1];while (Next+1<End && (Next[0] || Next[1])) ++Next;
    if (Next+1>=End) {Good=FALSE;break;}
    if (P[0]==127) break;
    P=Next+2;
  }
  if (Types!=7) Good=FALSE;
  Print(L"SMBIOS %u.%u checksum/record bounds/core records: %s (%u records)\r\n",Sm[7],Sm[8],Good ? L"PASS" : L"FAIL",(UINT32)Structures);
  Print(L"Minimal tables only. Device, power and Windows driver support remains incomplete.\r\n");
  return Good ? EFI_SUCCESS : EFI_COMPROMISED_DATA;
}

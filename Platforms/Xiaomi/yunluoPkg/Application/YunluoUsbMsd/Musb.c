/* SPDX-License-Identifier: GPL-2.0-or-later
 * MT6789 USB2 device port. Register definitions and PHY sequence adapted from
 * Xiaomi/MediaTek Linux d92da041, usb20/mtk_musb_reg.h, musb_core.c and
 * phy-mtk-tphy.c (MediaTek copyright 2017/2018). USB transfers use PIO only.
 */
#include "UsbMsd.h"
#include <Protocol/MtkClock.h>
#include <Protocol/MtkPmic.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>

#define USB 0x11200000U
#define PHY 0x11f40300U
#define FM  0x11f40100U
#define FADDR 0x00
#define POWER 0x01
#define INTRTX 0x02
#define INTRRX 0x04
#define INTRTXE 0x06
#define INTRRXE 0x08
#define INTRUSB 0x0a
#define INTRUSBE 0x0b
#define INDEX 0x0e
#define TXMAXP 0x10
#define TXCSR 0x12
#define RXMAXP 0x14
#define RXCSR 0x16
#define RXCOUNT 0x18
#define FIFO(E) (0x20+4*(E))
#define CSR_RX 0x01
#define CSR_TX 0x02
#define CSR_SENTSTALL 0x04
#define CSR_DATAEND 0x08
#define CSR_SETUPEND 0x10
#define CSR_STALL 0x20
#define CSR_ACK_RX 0x40
#define CSR_ACK_SETUP 0x80
#define TX_READY 0x0001
#define TX_FLUSH 0x0008
#define TX_STALL 0x0010
#define TX_TOGGLE 0x0040
#define TX_MODE 0x2000
#define RX_READY 0x0001
#define RX_FLUSH 0x0010
#define RX_STALL 0x0020
#define RX_TOGGLE 0x0080

STATIC UINT8 R8 (UINTN R) { return MmioRead8(USB+R); }
STATIC UINT16 R16 (UINTN R) { return MmioRead16(USB+R); }
STATIC VOID W8 (UINTN R, UINT8 V) { MmioWrite8(USB+R,V); }
STATIC VOID W16 (UINTN R, UINT16 V) { MmioWrite16(USB+R,V); }
STATIC VOID PhyBits (UINTN R, UINT32 Clear, UINT32 Set)
{ MmioWrite32(PHY+R,(MmioRead32(PHY+R)&~Clear)|Set); }

STATIC BOOLEAN Running, PhySaved, TxPending, Ep0InterruptPending;
typedef enum { UsbDetached, UsbDefault, UsbAddressed, UsbConfigured, UsbSuspended } USB_LINK_STATE;
STATIC USB_LINK_STATE LinkState, ResumeState;
STATIC UINT8 Configuration;
STATIC INTN PendingAddress;
STATIC UINT8 Control[128];
STATIC UINTN ControlLength, ControlPosition;
STATIC BOOLEAN ControlZlp;
typedef enum { EpIdle, EpDataIn, EpStatusIn, EpStatusOut } EP0_STATE;
STATIC EP0_STATE EpState;
STATIC CONST UINTN PhyOffsets[]={0,4,0x14,0x18,0x20,0x68,0x6c};
STATIC UINT32 PhyBefore[ARRAY_SIZE(PhyOffsets)];

STATIC CONST UINT8 DeviceDescriptor[]={
  18,1,0,2,0,0,0,64,0x09,0x12,0x01,0x00,0x00,0x11,1,2,0,1
};
/* pid.codes 1209:0001 is a development/test ID. No hardware serial claimed. */
STATIC CONST UINT8 QualifierDescriptor[]={10,6,0,2,0,0,0,64,1,0};
STATIC CONST UINT8 ConfigTemplate[]={
  9,2,32,0,1,1,0,0xc0,1,
  9,4,0,0,2,8,6,0x50,0,
  7,5,0x81,2,0,2,0,
  7,5,0x01,2,0,2,0
};

STATIC VOID ReadFifo (UINTN Ep, UINT8 *Data, UINTN Length)
{
  UINT32 V;
  while (Length>=4) {
    V=MmioRead32(USB+FIFO(Ep));CopyMem(Data,&V,4);Data+=4;Length-=4;
  }
  while (Length--) *Data++=R8(FIFO(Ep));
}
STATIC VOID WriteFifo (UINTN Ep, CONST UINT8 *Data, UINTN Length)
{
  UINT32 V;
  while (Length>=4) {
    CopyMem(&V,Data,4);MmioWrite32(USB+FIFO(Ep),V);Data+=4;Length-=4;
  }
  while (Length--) W8(FIFO(Ep),*Data++);
}

STATIC VOID FlushBulk (USB_MSD *M, BOOLEAN ResetToggle)
{
  UINT16 TxToggle=ResetToggle?TX_TOGGLE:0, RxToggle=ResetToggle?RX_TOGGLE:0;
  BotTxAbort(M);
  W8(INDEX,1);
  W16(TXCSR,TX_MODE|TX_FLUSH|TxToggle);
  W16(TXCSR,TX_MODE|TX_FLUSH|TxToggle);
  W16(RXCSR,RX_FLUSH|RxToggle);W16(RXCSR,RX_FLUSH|RxToggle);
  W16(TXMAXP,M->PacketSize);W16(RXMAXP,M->PacketSize);
  W8(0x62,6);W8(0x63,6); /* 512-byte FIFOs, single buffered */
  W16(0x64,8);W16(0x66,72); /* offsets: EP0[0,64), TX[64,576), RX[576,1088) */
  W16(TXCSR,TX_MODE|(M->InHalt?TX_STALL:0));
  W16(RXCSR,M->OutHalt?RX_STALL:0);
  TxPending=FALSE;W8(INDEX,0);
}

STATIC VOID StallControl (VOID)
{
  W8(INDEX,0);W16(TXCSR,CSR_ACK_RX|CSR_STALL);
  EpState=EpIdle;PendingAddress=-1;
}

STATIC VOID SendControlPacket (VOID)
{
  UINTN N=MIN(ControlLength-ControlPosition,64);
  UINT16 Csr=CSR_TX;
  WriteFifo(0,Control+ControlPosition,N);ControlPosition+=N;
  if (ControlPosition==ControlLength) {
    if (N<64 || !ControlZlp) { Csr|=CSR_DATAEND;EpState=EpStatusOut; }
    else ControlZlp=FALSE; /* next TX completion queues terminating ZLP */
  }
  W16(TXCSR,Csr);
}

STATIC VOID ControlReply (UINTN Size, UINT16 Requested)
{
  UINTN Wait;
  ControlLength=MIN(Size,Requested);ControlPosition=0;
  ControlZlp=(Size<Requested && ControlLength%64==0);
  EpState=EpDataIn;
  if (!Requested) {
    W16(TXCSR,CSR_ACK_RX|CSR_TX|CSR_DATAEND);EpState=EpStatusIn;
    return;
  }
  /* MTK musb_read_setup(): release the received SETUP and let EP0 change
   * FIFO direction before writing any IN data. ACK_RX must not be delayed
   * until the TXPKTRDY write following the FIFO payload. */
  W16(TXCSR,CSR_ACK_RX);
  for (Wait=0;Wait<500 && (R16(TXCSR)&CSR_RX);Wait++) MicroSecondDelay(1000);
  if (R16(TXCSR)&CSR_RX) { StallControl();return; }
  SendControlPacket();
}

STATIC VOID ControlAck (VOID)
{ W16(TXCSR,CSR_ACK_RX|CSR_DATAEND);EpState=EpStatusIn; }

STATIC VOID Setup (USB_MSD *M, CONST UINT8 *S)
{
  UINT8 Type=S[0],Request=S[1];
  UINT16 Value=(UINT16)(S[2]|(S[3]<<8)), IndexValue=(UINT16)(S[4]|(S[5]<<8));
  UINT16 Length=(UINT16)(S[6]|(S[7]<<8));
  UINTN N,I;
  UINT16 Packet;
  CONST CHAR8 *String;
  PendingAddress=-1;ZeroMem(Control,sizeof(Control));
  if (Type==0x80 && Request==6) { /* GET_DESCRIPTOR */
    switch (Value>>8) {
    case 1:
      if ((Value&255) || IndexValue) break;
      CopyMem(Control,DeviceDescriptor,sizeof(DeviceDescriptor));ControlReply(sizeof(DeviceDescriptor),Length);return;
    case 2: case 7:
      if ((Value&255) || IndexValue) break;
      CopyMem(Control,ConfigTemplate,sizeof(ConfigTemplate));Control[1]=(UINT8)(Value>>8);
      Packet=(Value>>8)==7?(M->PacketSize==512?64:512):M->PacketSize;
      Control[22]=(UINT8)Packet;Control[23]=(UINT8)(Packet>>8);
      Control[29]=(UINT8)Packet;Control[30]=(UINT8)(Packet>>8);
      ControlReply(sizeof(ConfigTemplate),Length);return;
    case 6:
      if ((Value&255) || IndexValue) break;
      CopyMem(Control,QualifierDescriptor,sizeof(QualifierDescriptor));ControlReply(sizeof(QualifierDescriptor),Length);return;
    case 3:
      if ((Value&255)==0 && IndexValue==0) { Control[0]=4;Control[1]=3;Control[2]=9;Control[3]=4;ControlReply(4,Length);return; }
      if (IndexValue!=0x409) break;
      if ((Value&255)==1) String="yunluo";
      else if ((Value&255)==2) String="UFS LUN2 USB Storage";
      else break;
      N=AsciiStrLen(String);Control[0]=(UINT8)(2+2*N);Control[1]=3;
      for (I=0;I<N;I++) Control[2+2*I]=(UINT8)String[I];
      ControlReply(2+2*N,Length);return;
    default:break;
    }
  } else if (Type==0 && Request==5 && Value<128 && !IndexValue && !Length) {
    PendingAddress=Value;ControlAck();return;
  } else if (Type==0 && Request==9 && Value<=1 && !IndexValue && !Length) {
    Configuration=(UINT8)Value;
    LinkState=Configuration?UsbConfigured:(R8(FADDR)?UsbAddressed:UsbDefault);
    BotReset(M);FlushBulk(M,TRUE);
    W16(INTRTXE,Configuration?3:1);W16(INTRRXE,Configuration?2:0);
    ControlAck();return;
  } else if (Type==0x80 && Request==8 && !Value && !IndexValue && Length==1) {
    Control[0]=Configuration;ControlReply(1,Length);return;
  } else if (Request==0 && Value==0 && Length==2) {
    if (Type==0x80 && IndexValue==0) { Control[0]=1;ControlReply(2,Length);return; }
    if (Type==0x81 && IndexValue==0 && Configuration) { ControlReply(2,Length);return; }
    if (Type==0x82 && (IndexValue==0 || IndexValue==0x80 ||
        (Configuration && (IndexValue==0x81 || IndexValue==1)))) {
      Control[0]=(IndexValue==0x81)?M->InHalt:(IndexValue==1?M->OutHalt:0);
      ControlReply(2,Length);return;
    }
  } else if (Type==2 && (Request==1 || Request==3) && !Value && !Length && Configuration &&
             (IndexValue==0x81 || IndexValue==1)) {
    BOOLEAN In=(IndexValue==0x81);
    if (Request==3) { if (In) M->InHalt=TRUE; else M->OutHalt=TRUE; }
    else {
      BotClearHalt(M,In);
      W8(INDEX,1);
      if (In) {
        /* Reconcile the last IN packet before clearing its FIFO. A packet
         * still marked TXPKTRDY has not completed and must be resubmitted. */
        if (TxPending && !(R16(TXCSR)&TX_READY)) BotTxComplete(M);
        else BotTxAbort(M);
        W16(TXCSR,TX_MODE|TX_FLUSH|TX_TOGGLE);W16(TXCSR,TX_MODE|TX_FLUSH|TX_TOGGLE);
        TxPending=FALSE;
      }
      else { W16(RXCSR,RX_FLUSH|RX_TOGGLE);W16(RXCSR,RX_FLUSH|RX_TOGGLE); }
      W8(INDEX,0);
    }
    ControlAck();return;
  } else if (Type==0x81 && Request==10 && !Value && !IndexValue && Length==1 && Configuration) {
    ControlReply(1,Length);return;
  } else if (Type==1 && Request==11 && !Value && !IndexValue && !Length && Configuration) {
    BotReset(M);FlushBulk(M,TRUE);ControlAck();return;
  } else if (Type==0xa1 && Request==0xfe && !Value && !IndexValue && Length==1 && Configuration) {
    ControlReply(1,Length);return; /* GET_MAX_LUN = USB LUN0 */
  } else if (Type==0x21 && Request==0xff && !Value && !IndexValue && !Length && Configuration) {
    BotClassReset(M);FlushBulk(M,FALSE);ControlAck();return;
  }
  StallControl();
}

STATIC VOID PollControl (USB_MSD *M)
{
  UINT8 S[8];UINT16 Csr,Count;
  BOOLEAN Interrupt;
  W8(INDEX,0);Csr=R16(TXCSR);
  /* DATAEND remains set until the hardware-managed status transaction ends.
   * TXPKTRDY alone is not a status-completion indication (including SET_ADDRESS).
   * Matches the first gate in stock musb_g_ep0_irq(). */
  if (Csr&CSR_DATAEND) return;
  Interrupt=Ep0InterruptPending;Ep0InterruptPending=FALSE;
  if (Csr&CSR_SENTSTALL) {
    W16(TXCSR,Csr&~CSR_SENTSTALL);EpState=EpIdle;PendingAddress=-1;
    Csr=R16(TXCSR);
  }
  if (Csr&CSR_SETUPEND) {
    W16(TXCSR,CSR_ACK_SETUP);
    EpState=(EpState==EpDataIn)?EpStatusOut:EpIdle;
    PendingAddress=-1;
    Csr=R16(TXCSR);
  }
  if ((Interrupt || (Csr&CSR_RX)) && (EpState==EpStatusIn || EpState==EpStatusOut)) {
    if (EpState==EpStatusIn && PendingAddress>=0) {
      W8(FADDR,(UINT8)PendingAddress);LinkState=PendingAddress?UsbAddressed:UsbDefault;
    }
    PendingAddress=-1;EpState=EpIdle;
    /* Hardware consumes the status ZLP. RXPKTRDY here can already refer to
     * the next SETUP: fall through and handle its eight bytes in this call. */
  }
  if (Csr&CSR_RX) {
    Count=R8(RXCOUNT); /* COUNT0 is an 8-bit register, unlike bulk RXCOUNT. */
    if (Count!=8 || EpState!=EpIdle) { StallControl();return; }
    ReadFifo(0,S,8);Setup(M,S);return;
  }
  if (Interrupt && EpState==EpDataIn && !(Csr&CSR_TX)) SendControlPacket();
}

STATIC EFI_STATUS PlatformOn (VOID)
{
  MTK_CLOCK_PROTOCOL *Clock;
  MTK_PMIC_PROTOCOL *Pmic;
  EFI_STATUS Status;
  UINT32 Id,FmValue,Calibration,BeforeCr,BeforeMon;
  UINTN I;
  CONST CHAR8 *Clocks[]={"APMIXED_USBPLL","TOP_USB_SEL","IFRAO_SSUSB"};
  Status=gBS->LocateProtocol(&gMediaTekPmicProtocolGuid,NULL,(VOID **)&Pmic);
  if (EFI_ERROR(Status)) return Status;
  Status=gBS->LocateProtocol(&gMediaTekClockProtocolGuid,NULL,(VOID **)&Clock);
  if (EFI_ERROR(Status)) return Status;
  Status=Pmic->RegulatorSetEnable("ldo_vusb",TRUE);if (EFI_ERROR(Status)) return Status;
  Status=Pmic->RegulatorSetEnable("ldo_va12",TRUE);if (EFI_ERROR(Status)) return Status;
  for (I=0;I<ARRAY_SIZE(Clocks);I++) {
    Status=Clock->GetId(Clocks[I],&Id);if (EFI_ERROR(Status)) return Status;
    Status=Clock->SetEnable(Id,TRUE);if (EFI_ERROR(Status)) return Status;
  }
  /* Preserve selected clock parents/frequencies and analog eFuse trims. */
  for (I=0;I<ARRAY_SIZE(PhyOffsets);I++) PhyBefore[I]=MmioRead32(PHY+PhyOffsets[I]);
  PhySaved=TRUE;
  PhyBits(0x68,BIT26|BIT18,1U<<4);PhyBits(0x6c,BIT16,0);
  PhyBits(0,0,BIT5);PhyBits(0x14,BIT11,0);PhyBits(0x20,BIT9|BIT8,0);
  PhyBits(0x18,BIT23|15,2);
  PhyBits(0x68,0,BIT18);PhyBits(0x68,BIT3,0);PhyBits(0x68,0,BIT3);
  MicroSecondDelay(30);
  PhyBits(0x68,BIT18|BIT3|BIT26,0);PhyBits(0x6c,BIT16,0);
  PhyBits(0x20,BIT9|BIT8,0);
  PhyBits(0x68,BIT23|BIT21|BIT20|BIT19|BIT18|BIT17|0x3c00U|BIT7|BIT6|0x30U|BIT2,0);
  PhyBits(0x18,BIT23, BIT20);
  PhyBits(0x6c,BIT4,BIT5|BIT2|BIT9|BIT1); /* peripheral role, VBUS comparator */
  PhyBits(0x18,3U<<30,1U<<30);MicroSecondDelay(800);
  /* MT6789 DT values: eye-vrt4, eye-term4, rev4=1, sqth5, discth7. */
  PhyBits(4,(7U<<12)|(7U<<8),(4U<<12)|(4U<<8));
  PhyBits(0x18,0xffU|BIT28,0x75U|BIT28);
  /* Stock high-speed slew calibration, 26 MHz source; 200us bounded wait. */
  BeforeCr=MmioRead32(FM);BeforeMon=MmioRead32(FM+0x10);
  PhyBits(0x14,0,BIT15);MicroSecondDelay(1);
  MmioWrite32(FM+0x10,BeforeMon|BIT8);
  MmioWrite32(FM,(BeforeCr&~(0xffffffU|BIT27|BIT26))|1024|BIT24);
  for (I=0;I<20 && !(MmioRead32(FM+0x10)&BIT0);I++) MicroSecondDelay(10);
  FmValue=MmioRead32(FM+0x0c);
  MmioWrite32(FM,BeforeCr&~BIT24);MmioWrite32(FM+0x10,BeforeMon&~BIT8);
  Calibration=FmValue?((26U*28U*1024U/FmValue)+500U)/1000U:4;
  PhyBits(0x14,(7U<<12)|BIT15,MIN(Calibration,7U)<<12);
  return EFI_SUCCESS;
}

EFI_STATUS MusbStart (USB_MSD *M)
{
  EFI_STATUS Status;UINTN I,J,R;UINT16 Version;
  Running=FALSE;PhySaved=FALSE;TxPending=FALSE;Ep0InterruptPending=FALSE;
  Status=PlatformOn();if (EFI_ERROR(Status)) return Status;
  Version=R16(0x6c);
  if (Version==0 || Version==MAX_UINT16) { MusbStop();return EFI_DEVICE_ERROR; }
  Running=TRUE;
  W8(POWER,R8(POWER)&~0x40U);MicroSecondDelay(20000);
  MmioWrite32(USB+0xa4,0); /* top-level IRQ masked: polling only */
  /* Stop any bootloader USB DMA/QMU before resetting the controller. */
  for (I=0;I<8;I++) {
    for (J=0;J<2;J++) {
      UINTN Offset=(J?0xa00:0x810)+16*I;
      if (MmioRead32(USB+Offset)&BIT15) {
        MmioWrite32(USB+Offset,4);
        for (R=0;R<1000 && (MmioRead32(USB+Offset)&BIT15);R++) MicroSecondDelay(1);
        if (R==1000) { MusbStop();return EFI_TIMEOUT; }
      }
    }
  }
  for (I=0;I<8;I++) {
    MmioWrite32(USB+0x204+16*I,0);MmioWrite32(USB+0x208+16*I,0);MmioWrite32(USB+0x20c+16*I,0);
  }
  W16(0x74,R16(0x74)|3);MicroSecondDelay(1000);
  MmioWrite32(USB+0xb00,0); /* QMU global queue enables off */
  W8(0x60,0);W8(0x0f,0);W8(FADDR,0);
  W16(INTRTXE,1);W16(INTRRXE,0);W8(INTRUSBE,0x27);
  W16(INTRTX,0xffff);W16(INTRRX,0xffff);W8(INTRUSB,0xff);
  M->PacketSize=64;BotReset(M);FlushBulk(M,TRUE);
  Configuration=0;PendingAddress=-1;EpState=EpIdle;
  LinkState=ResumeState=UsbDefault;
  W8(POWER,0x61); /* high-speed capable, soft connect, suspend detection */
  Print(L"USB MSD v11: MUSB %04x initialized; connect PC\n",Version);
  return EFI_SUCCESS;
}

VOID MusbPoll (USB_MSD *M)
{
  UINT8 Intr,Packet[MSD_PACKET_SIZE];UINT16 Tx,Csr,Count;UINTN N;
  if (!Running) return;
  Intr=R8(INTRUSB);Tx=R16(INTRTX);
  W8(INTRUSB,Intr);W16(INTRTX,Tx);W16(INTRRX,R16(INTRRX));
  /* MTK interrupt status is W1C. Preserve an acknowledged EP0 event until
   * PollControl consumes it: SUSPEND can share this snapshot with the
   * SET_ADDRESS status completion, and the new address must still be applied
   * after RESUME. Bulk completion remains represented by TxPending. */
  if (Tx&1) Ep0InterruptPending=TRUE;
  if (Intr&0x24) { /* reset or disconnect */
    Configuration=0;EpState=EpIdle;PendingAddress=-1;W8(FADDR,0);
    ControlLength=ControlPosition=0;ControlZlp=FALSE;Ep0InterruptPending=FALSE;
    M->PacketSize=(R8(POWER)&0x10)?512:64;BotReset(M);FlushBulk(M,TRUE);
    W16(INTRTXE,1);W16(INTRRXE,0);
    LinkState=ResumeState=(Intr&4)?UsbDefault:UsbDetached;
    if (Intr&4) ScsiUnitAttention(M,0x29,0);
    /* TX was sampled before aborting the old session. Never interpret that
     * completion as part of the new control/bulk state. */
    return;
  }
  if (Intr&1) {
    if (LinkState!=UsbSuspended) { ResumeState=LinkState;LinkState=UsbSuspended; }
  }
  if ((Intr&2) && LinkState==UsbSuspended) LinkState=ResumeState;
  if (LinkState==UsbSuspended || LinkState==UsbDetached) return;
  PollControl(M);
  if (!Configuration) return;
  W8(INDEX,1);Csr=R16(TXCSR);
  if (TxPending && !(Csr&TX_READY)) { TxPending=FALSE;BotTxComplete(M); }
  if (M->InHalt && !(Csr&TX_STALL)) W16(TXCSR,Csr|TX_STALL);
  Csr=R16(RXCSR);
  if (M->OutHalt) { if (!(Csr&RX_STALL)) W16(RXCSR,Csr|RX_STALL); }
  else if ((Csr&RX_READY) && (M->State==BotCbw || M->State==BotOut)) {
    Count=R16(RXCOUNT);
    if (Count>sizeof(Packet)) {
      M->State=BotRecovery;M->RecoveryReset=FALSE;M->InHalt=M->OutHalt=TRUE;
      W16(RXCSR,RX_FLUSH|RX_STALL);
    } else {
      ReadFifo(1,Packet,Count);W16(RXCSR,0);
      BotReceive(M,Packet,Count);
    }
  }
  W8(INDEX,1);
  if (!TxPending && !(R16(TXCSR)&TX_READY)) {
    BOOLEAN PacketReady=BotTransmit(M,Packet,&N);
    /* Block I/O can invoke callbacks. As in the vendor gadget completion
     * path, reselect the endpoint before touching indexed registers again. */
    W8(INDEX,1);
    if (PacketReady) {
      /* Block I/O inside BOT can take long enough for a bus event to arrive.
       * Leave it pending for the next poll rather than queue old data after
       * a reset/disconnect or while the bus is suspended. */
      if (R8(INTRUSB)&0x25) { BotTxAbort(M);W8(INDEX,0);return; }
      WriteFifo(1,Packet,N);W16(TXCSR,TX_MODE|TX_READY);TxPending=TRUE;
    }
  }
  /* Apply halts raised by command decoding or block I/O in this iteration. */
  if (M->InHalt) W16(TXCSR,R16(TXCSR)|TX_STALL);
  if (M->OutHalt) W16(RXCSR,R16(RXCSR)|RX_STALL);
}

VOID MusbStop (VOID)
{
  UINTN I;
  if (Running) {
    W8(POWER,R8(POWER)&~0x40U);W8(INTRUSBE,0);W16(INTRTXE,0);W16(INTRRXE,0);
    MmioWrite32(USB+0xa4,0);MmioWrite32(USB+0xb00,0);
    W8(INDEX,1);W16(TXCSR,TX_MODE|TX_FLUSH);W16(RXCSR,RX_FLUSH);
    W8(FADDR,0);W8(0x60,0);W8(INDEX,0);MicroSecondDelay(1000);
  }
  if (PhySaved) {
    for (I=0;I<ARRAY_SIZE(PhyOffsets);I++) MmioWrite32(PHY+PhyOffsets[I],PhyBefore[I]);
  }
  /* Do not recursively disable shared clock parents or power supplies. */
  Running=PhySaved=TxPending=Ep0InterruptPending=FALSE;LinkState=ResumeState=UsbDetached;
}

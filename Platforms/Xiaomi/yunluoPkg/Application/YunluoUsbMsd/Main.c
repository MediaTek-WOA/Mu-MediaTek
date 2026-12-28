/* SPDX-License-Identifier: GPL-2.0-or-later */
#include "UsbMsd.h"

EFI_STATUS
EFIAPI
UefiMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  (VOID)ImageHandle;
  (VOID)SystemTable;
  return YunluoRunUsbMassStorage ();
}

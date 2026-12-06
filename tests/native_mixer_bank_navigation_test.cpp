// SPDX-License-Identifier: AGPL-3.0-only
#include "MixerBankNavigation.h"
using namespace armix::native_mixer;
static_assert(bankCount(10,3)==4);
static_assert(bankRange(3,10,3)==BankRange{10,10});
static_assert(bankRange(100,10,3)==BankRange{10,10});
static_assert(bankRange(0,0,3)==BankRange{});
static_assert(stepBank(3,4,1)==0);
static_assert(stepBank(0,4,-1)==3);
static_assert(reflowBank(2,3,5,10)==1);
static_assert(reflowBank(1,5,3,10)==1);
static_assert(reflowBank(0,5,3,0)==0);
static_assert(comfortBankCapacity(1920)==10);
static_assert(comfortBankCapacity(1000)==5);
static_assert(comfortBankCapacity(760)==3);
static_assert(comfortBankCapacity(628)==3);
static_assert(comfortBankCapacity(0)==1);
// Minimum, actual desktop fixture widths, and wide responsive dock.
static_assert(responsiveBankGeometry(628,true).overlay);
static_assert(responsiveBankGeometry(628,true).mainBank==3);
static_assert(responsiveBankGeometry(768,true).overlay);
static_assert(responsiveBankGeometry(800,true).mainBank==3);
static_assert(responsiveBankGeometry(800,true).dockWidth==154);
static_assert(responsiveBankGeometry(1067,false).mainBank==5);
static_assert(responsiveBankGeometry(1067,true).mainBank==4);
static_assert(responsiveBankGeometry(1920,false).mainBank==10);
static_assert(responsiveBankGeometry(1920,true).dockWidth==172);
static_assert(responsiveBankGeometry(1920,true).mainBank==9);
int main(){}

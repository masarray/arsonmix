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
int main(){}

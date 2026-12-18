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
// The 1061px shell with a docked Browser leaves ~526px of mixer width.
static_assert(responsiveBankCapacity(526,false)==2);
static_assert(responsiveBankCapacity(526,true)==1);
static_assert(bankRange(0,2,responsiveBankCapacity(526,true))==BankRange{1,1});
static_assert(bankRange(1,2,responsiveBankCapacity(526,true))==BankRange{2,2});
static_assert(responsiveBankCapacity(628,true)==2);
static_assert(responsiveBankCapacity(768,true)==2);
static_assert(responsiveBankCapacity(1920,true)==9);
static_assert(responsiveBankCapacity(350,true)==1);
constexpr bool checkColumnWidths(){
    for(int shell=0;shell<=2400;++shell){
        // Probe rounding at both native and zoomed logical widths.
        for(int width:{shell,shell*4/3,shell*2}){
            const auto dry=responsiveBankCapacity(shell,false);
            const auto wet=responsiveBankCapacity(shell,true);
            const BankColumns off{width,dry,false},on{width,wet,true};
            if(on.boundary(on.mainIndex()+1)!=width)return false;
            if(dry>1){
                if(on.mainIndex()!=off.mainIndex())return false;
                for(std::size_t i=0;i<=on.mainIndex()+1;++i)
                    if(on.boundary(i)!=off.boundary(i))return false;
            }
        }
    }
    return true;
}
static_assert(checkColumnWidths());
int main(){}
